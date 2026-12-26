#!/usr/bin/env python3
"""
Integration test harness for mini-ospfd.

Spawns multiple router processes with generated configs, drives the CLI over
redirected stdin/stdout, and verifies neighbor adjacencies, the LSDB, and
the computed FIB. It can also kill a router and assert that the surviving
routers reconverge.

Run from the repo root, e.g.:
    python tools/test_topology.py --exe build/ospfd.exe
"""

import argparse
import os
import queue
import re
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Set, Tuple


@dataclass
class Router:
    rid: str
    port: int
    config_path: str
    proc: Optional[subprocess.Popen] = None
    _reader: Optional[threading.Thread] = None
    _queue: queue.Queue = field(default_factory=queue.Queue)
    _history: List[str] = field(default_factory=list)

    def start(self, exe: str, env: Dict[str, str]) -> None:
        self.proc = subprocess.Popen(
            [exe, self.config_path],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
            env=env,
        )
        self._reader = threading.Thread(target=self._reader_loop, daemon=True)
        self._reader.start()

    def _reader_loop(self) -> None:
        assert self.proc is not None
        assert self.proc.stdout is not None
        for line in self.proc.stdout:
            self._queue.put(line)
            self._history.append(line)

    def collected_output(self) -> str:
        return "".join(self._history)

    def cmd(self, command: str, wait: float = 1.0) -> str:
        assert self.proc is not None
        assert self.proc.stdin is not None
        self.proc.stdin.write(command + "\n")
        self.proc.stdin.flush()
        return self._drain(timeout=wait)

    def _drain(self, timeout: float) -> str:
        out = []
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                out.append(self._queue.get(block=True, timeout=0.05))
            except queue.Empty:
                break
        return "".join(out)

    def terminate(self) -> None:
        if self.proc is not None and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=2.0)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()

    def all_output(self) -> str:
        return self._drain(timeout=0.2)


def router_id(idx: int) -> str:
    return f"{idx}.{idx}.{idx}.{idx}"


def make_line_topology(n: int, cost: int = 10, hello: int = 1, dead: int = 4) -> Dict[str, Router]:
    """Create a line topology: 1--2--3--...--N."""
    tmpdir = tempfile.mkdtemp(prefix="ospfd_test_")
    routers: Dict[str, Router] = {}
    base_port = 19000

    for i in range(1, n + 1):
        rid = router_id(i)
        port = base_port + i
        routers[rid] = Router(rid=rid, port=port, config_path=os.path.join(tmpdir, f"r{i}.conf"))

    for i in range(1, n + 1):
        rid = router_id(i)
        router = routers[rid]
        neighbors: List[Tuple[str, int, int]] = []
        if i > 1:
            neighbors.append((router_id(i - 1), routers[router_id(i - 1)].port, cost))
        if i < n:
            neighbors.append((router_id(i + 1), routers[router_id(i + 1)].port, cost))

        lines = [
            f"router_id {rid}",
            "bind_addr 127.0.0.1",
            f"port {router.port}",
            f"hello_interval {hello}",
            f"dead_interval {dead}",
            "refresh_interval 30",
            "rxmt_interval 2",
            "max_age 60",
            "",
        ]
        for nrid, nport, ncost in neighbors:
            lines.append(f"neighbor {nrid} 127.0.0.1 {nport} {ncost}")
        with open(routers[rid].config_path, "w") as f:
            f.write("\n".join(lines) + "\n")

    return routers


def _response_section(out: str, cmd: str) -> str:
    # Return the part of the output after the last command echo.
    idx = out.rfind(cmd)
    if idx == -1:
        return out
    return out[idx + len(cmd):]


def _full_neighbors_from_output(out: str) -> Set[str]:
    section = _response_section(out, "show ip ospf neighbor")
    seen: Set[str] = set()
    for line in section.splitlines():
        m = re.match(r"(\d+\.\d+\.\d+\.\d+)\s+\S+:\d+\s+Full", line)
        if m:
            seen.add(m.group(1))
    return seen


def wait_for_adjacencies(
    routers: Dict[str, Router],
    expected: Dict[str, Set[str]],
    timeout: float,
) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        ok = True
        for rid, router in routers.items():
            if router.proc is None:
                raise RuntimeError(f"router {rid} was never started")
            code = router.proc.poll()
            if code is not None:
                print(f"\n[DEBUG] router {rid} exited with code {code}")
                print(router.collected_output())
                raise RuntimeError(f"router {rid} exited unexpectedly")
            out = router.cmd("show ip ospf neighbor", wait=0.5)
            seen = _full_neighbors_from_output(out)
            if seen != expected.get(rid, set()):
                ok = False
        if ok:
            return
        time.sleep(0.2)

    print("\n[DEBUG] collected output:")
    for rid, router in routers.items():
        print(f"--- {rid} ---")
        print(router.collected_output() or "(empty)")
    raise TimeoutError("adjacencies did not converge in time")


def _route_destinations_from_output(out: str) -> Set[str]:
    section = _response_section(out, "show ip route")
    seen: Set[str] = set()
    for line in section.splitlines():
        m = re.match(r"(\d+\.\d+\.\d+\.\d+)\s+cost=\d+", line)
        if m:
            seen.add(m.group(1))
    return seen


def wait_for_routes(
    routers: Dict[str, Router],
    expected: Dict[str, Set[str]],
    timeout: float,
) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        ok = True
        for rid, router in routers.items():
            code = router.proc.poll()
            if code is not None:
                print(f"\n[DEBUG] router {rid} exited with code {code}")
                print(router.collected_output())
                raise RuntimeError(f"router {rid} exited unexpectedly")
            out = router.cmd("show ip route", wait=0.5)
            seen = _route_destinations_from_output(out)
            if seen != expected.get(rid, set()):
                ok = False
                break
        if ok:
            return
        time.sleep(0.2)

    print("\n[DEBUG] route table outputs:")
    for rid, router in routers.items():
        print(f"--- {rid} ---")
        print(router.collected_output()[-2000:] if router.collected_output() else "(empty)")
    raise TimeoutError("routing tables did not converge in time")


def make_ring_topology(n: int, cost: int = 10, hello: int = 1, dead: int = 4) -> Dict[str, Router]:
    """Create a ring topology where router N connects back to router 1."""
    tmpdir = tempfile.mkdtemp(prefix="ospfd_test_")
    routers: Dict[str, Router] = {}
    base_port = 18000

    for i in range(1, n + 1):
        rid = router_id(i)
        port = base_port + i
        routers[rid] = Router(rid=rid, port=port, config_path=os.path.join(tmpdir, f"r{i}.conf"))

    for i in range(1, n + 1):
        rid = router_id(i)
        router = routers[rid]
        left = router_id(((i - 2) % n) + 1)
        right = router_id((i % n) + 1)
        neighbors = [(left, routers[left].port, cost), (right, routers[right].port, cost)]

        lines = [
            f"router_id {rid}",
            "bind_addr 127.0.0.1",
            f"port {router.port}",
            f"hello_interval {hello}",
            f"dead_interval {dead}",
            "refresh_interval 10",
            "rxmt_interval 2",
            "max_age 30",
            "",
        ]
        for nrid, nport, ncost in neighbors:
            lines.append(f"neighbor {nrid} 127.0.0.1 {nport} {ncost}")
        with open(router.config_path, "w") as f:
            f.write("\n".join(lines) + "\n")

    return routers


def run_line_test(exe: str, n: int = 4) -> None:
    print(f"\n=== Line topology ({n} routers) ===")
    routers = make_line_topology(n)
    env = os.environ.copy()
    # Ensure the MinGW runtime DLLs are on PATH for the spawned executables.
    mingw_bin = r"D:\winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3\mingw64\bin"
    if os.path.isdir(mingw_bin):
        env["PATH"] = mingw_bin + os.pathsep + env.get("PATH", "")

    try:
        for router in routers.values():
            router.start(exe, env)
        time.sleep(0.5)

        # Every router should see its directly connected neighbors as Full.
        adj_expected: Dict[str, Set[str]] = {
            router_id(i): set() for i in range(1, n + 1)
        }
        for i in range(1, n + 1):
            if i > 1:
                adj_expected[router_id(i)].add(router_id(i - 1))
            if i < n:
                adj_expected[router_id(i)].add(router_id(i + 1))

        wait_for_adjacencies(routers, adj_expected, timeout=15.0)
        print("[OK] all adjacencies reached Full")

        # Every router should compute a route to every other router.
        all_ids = {router_id(i) for i in range(1, n + 1)}
        route_expected = {rid: all_ids - {rid} for rid in routers}
        wait_for_routes(routers, route_expected, timeout=15.0)
        print("[OK] all routers reach every destination")
    finally:
        for router in routers.values():
            router.terminate()


def run_failure_test(exe: str, n: int = 4) -> None:
    print(f"\n=== Ring failure test ({n} routers, kill one) ===")
    routers = make_ring_topology(n)
    env = os.environ.copy()
    mingw_bin = r"D:\winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3\mingw64\bin"
    if os.path.isdir(mingw_bin):
        env["PATH"] = mingw_bin + os.pathsep + env.get("PATH", "")

    try:
        for router in routers.values():
            router.start(exe, env)
        time.sleep(0.5)

        all_ids = {router_id(i) for i in range(1, n + 1)}
        adj_expected: Dict[str, Set[str]] = {rid: set() for rid in routers}
        for i in range(1, n + 1):
            left = router_id(((i - 2) % n) + 1)
            right = router_id((i % n) + 1)
            adj_expected[router_id(i)] = {left, right}
        wait_for_adjacencies(routers, adj_expected, timeout=15.0)
        wait_for_routes(routers, {rid: all_ids - {rid} for rid in routers}, timeout=15.0)
        print("[OK] ring converged before failure")

        victim_rid = router_id(n // 2)
        victim = routers[victim_rid]
        print(f"[INFO] killing router {victim_rid}")
        victim.terminate()

        survivors = {rid: r for rid, r in routers.items() if rid != victim_rid}
        wait_for_routes(survivors, {rid: all_ids - {rid, victim_rid} for rid in survivors}, timeout=20.0)
        print("[OK] surviving routers reconverged after failure")
    finally:
        for router in routers.values():
            router.terminate()


def run_2router_test(exe: str) -> None:
    print("\n=== Two-router test ===")
    routers = make_line_topology(2, hello=1, dead=4)
    env = os.environ.copy()
    mingw_bin = r"D:\winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3\mingw64\bin"
    if os.path.isdir(mingw_bin):
        env["PATH"] = mingw_bin + os.pathsep + env.get("PATH", "")

    try:
        for router in routers.values():
            router.start(exe, env)
        time.sleep(0.5)

        r1, r2 = router_id(1), router_id(2)
        wait_for_adjacencies(routers, {r1: {r2}, r2: {r1}}, timeout=10.0)
        print("[OK] 2-Way/Full adjacency formed")

        wait_for_routes(routers, {r1: {r2}, r2: {r1}}, timeout=10.0)
        print("[OK] each router has a route to the other")
    finally:
        for router in routers.values():
            router.terminate()


def main() -> int:
    parser = argparse.ArgumentParser(description="mini-ospfd integration tests")
    parser.add_argument("--exe", default="build/ospfd.exe", help="path to ospfd executable")
    parser.add_argument("--skip-failure", action="store_true", help="skip the failure/recovery test")
    args = parser.parse_args()

    exe = os.path.abspath(args.exe)
    if not os.path.isfile(exe):
        print(f"error: executable not found: {exe}", file=sys.stderr)
        return 1

    run_2router_test(exe)
    run_line_test(exe, n=4)
    run_failure_test(exe, n=4)
    print("\nAll integration tests passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
