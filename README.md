# mini-ospfd

A simplified, OSPFv2-inspired link-state routing daemon written in C++17.
Each router runs as a single UDP daemon, discovers neighbours with Hello
packets, floods Router LSAs, ages them, acknowledges them, and runs Dijkstra
to compute a routing table.


## Simplifications vs. OSPFv2 (RFC 2328)

1. **No areas**: the whole network is treated as a single area (area 0).
2. **No DR/BDR election**: every link is modelled as a point-to-point adjacency.
3. **No authentication**: packets are accepted after version/type checks only.
4. **No OSPF checksum**: UDP already provides a checksum; we omit the OSPF-style checksum.
5. **No DB Description / Request / Loading exchange**: adjacency moves directly from 2-Way to Full; the LSDB is synchronised purely by flooding.
6. **Single LSA type**: only Router LSAs; no Network, Summary, or AS-External LSAs.
7. **One LSA per router**: each router originates exactly one Router LSA describing all active links.
8. **Manual link costs**: link metrics are statically configured; there is no auto-cost reference bandwidth.
9. **No graceful restart, opaque LSAs, NSSA, or stub areas.**
10. **Kernel routing table is read-only**: the daemon only prints its computed FIB via the CLI.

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

### Windows

The daemon includes a thin Winsock2 backend so it builds natively on Windows
without WSL or Docker. You need a C++17 compiler and CMake.

**PowerShell** (generic, if `cmake` is on PATH):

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

You should see both routers discover each other and reach the `2-Way` state.

Use the CLI command `show neighbors` to inspect neighbour state.

**Note:** The event loop uses `poll()` on Linux and `WSAPoll`/`_kbhit()` on
Windows so that stdin-based CLI input works on both platforms.

## Project Layout

- `include/ospfd/` — module headers, one per responsibility.
- `src/` — module implementations and `main.cpp`.
- `examples/` — sample router configuration files.
- `tests/` — optional GoogleTest unit tests.

## Milestones

1. Design and packet formats.
2. Sockets and Hello.
3. Neighbour states and timers.
4. LSAs and flooding.
5. SPF and routing table.
6. Failure tests with 5 routers.
7. README, diagram, measured convergence, optional visualizer.
