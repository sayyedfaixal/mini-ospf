# mini-ospfd

A simplified, OSPFv2-inspired link-state routing daemon written in C++17.
Each router runs as a single UDP daemon, discovers neighbours with Hello
packets, floods Router LSAs with reliable flooding/LSAck, ages them, and runs
Dijkstra to compute a routing table.

## Simplifications vs. OSPFv2 (RFC 2328)

1. **No areas**: the whole network is treated as a single area (area 0).
2. **No DR/BDR election**: every link is modelled as a point-to-point adjacency.
3. **No authentication**: packets are accepted after version/type/checksum checks only.
4. **No DB Description / Request / Loading exchange**: adjacency moves directly from 2-Way to Full. To compensate, a newly Full neighbour receives a one-shot sync of every LSA already in the LSDB.
5. **Single LSA type**: only Router LSAs; no Network, Summary, or AS-External LSAs.
6. **One LSA per router**: each router originates exactly one Router LSA describing all active links.
7. **Manual link costs**: link metrics are statically configured; there is no auto-cost reference bandwidth.
8. **No graceful restart, opaque LSAs, NSSA, or stub areas.**
9. **Kernel routing table is read-only**: the daemon only prints its computed FIB via the CLI.

## Building

### Linux / macOS / WSL

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Debug
make -j
```

To build with AddressSanitizer:

```bash
cmake .. -DENABLE_ASAN=ON
make -j
```

To build and run unit tests:

```bash
cmake .. -DBUILD_TESTS=ON
make -j
./ospfd_tests
```

### Windows

The daemon includes a thin Winsock2 backend so it builds natively on Windows
without WSL or Docker. You need a C++17 compiler and CMake.

**PowerShell** (if `cmake` is on PATH; otherwise use a full path or a
developer prompt):

```powershell
mkdir build; cd build
cmake ..
cmake --build . --config Debug
```

**MSYS2 / MinGW-w64:**

```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake
mkdir build && cd build
cmake .. -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug
mingw32-make -j
```

**Visual Studio 2022** (from a Developer Command Prompt):

```cmd
mkdir build && cd build
cmake .. -G "Visual Studio 17 2022"
cmake --build . --config Debug
```

## Running

Start one router:

```powershell
.\ospfd.exe examples\router1.conf
```

In a second terminal, start the other router:

```powershell
.\ospfd.exe examples\router2.conf
```

You should see both routers discover each other and reach the `Full` state.

CLI commands (type into the running process):

- `show ip ospf neighbor` — adjacency state, address, and port.
- `show ip ospf database` — all Router LSAs with sequence number and age.
- `show ip route` — computed shortest-path FIB.
- `debug ospf` / `no debug ospf` — toggle verbose logging.
- `quit` or `exit` — stop the daemon.

## Automated tests

Unit tests cover packet serialization, the LSDB (sequence numbers, aging, MaxAge),
and SPF (line, triangle, asymmetric costs, ECMP):

```bash
cd build
cmake .. -DBUILD_TESTS=ON
make -j
./ospfd_tests
```

Integration tests spawn multiple router processes and verify adjacency
formation, full mesh reachability, and failure reconvergence:

```powershell
# On Windows, from a shell with Python and the MinGW runtime DLLs on PATH:
py tools/test_topology.py --exe build/ospfd.exe
```

```bash
# On Linux/macOS:
python3 tools/test_topology.py --exe build/ospfd
```

## Project layout

- `include/ospfd/` — module headers, one per responsibility.
- `src/` — module implementations and `main.cpp`.
- `examples/` — sample router configuration files.
- `tests/` — unit tests using a lightweight built-in runner.
- `tools/` — Python integration-test harness.

## Architecture highlights

- **Single-threaded event loop**: sockets and timers are multiplexed with
  `poll()` (POSIX) or `WSAPoll` (Windows). The Windows input path also
  supports redirected stdin so the integration harness can drive the CLI.
- **Reliable flooding**: every flooded LSA is added to a per-neighbor
  retransmission list and removed only when an LSAck arrives. Unacked LSAs are
  retransmitted on `rxmt_interval`.
- **LSDB**: LSAs are keyed by `(type, link-state-id, advertising-router)` and
  compared using RFC 2328 sequence-number rules. LSAs age every second and are
  purged at MaxAge.
- **SPF / FIB**: Dijkstra runs over the Router-LSA graph and supports ECMP
  by tracking multiple equal-cost predecessors.
- **Fast failure handling**: when a neighbour is declared dead, its Router-LSA
  is flushed locally and the router re-originates its own LSA immediately.
  This gives sub-`dead_interval` convergence in simple topologies.

See `DESIGN.md` for packet formats, state-machine notes, and data flow.
