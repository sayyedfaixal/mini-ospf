# mini-ospfd Design Notes

This document describes the architecture and protocol choices in
`mini-ospfd`. It is intentionally written as interview material: it explains
*what* is implemented, *why* the real protocol works that way, and *where* we
simplified.

## Overview

`mini-ospfd` is a single-process, single-threaded link-state routing daemon.
Each instance represents one router. Routers discover each other with OSPF-style
Hello packets, build a Link-State Database (LSDB), and run Dijkstra to compute a
shortest-path FIB.

The event loop multiplexes UDP sockets and timers. There are no background
threads, so the design is easy to reason about and debug.

## Packet formats

All multi-byte fields are big-endian / network byte order.

### Common header (10 bytes)

| Offset | Size | Field      | Description                        |
|--------|------|------------|------------------------------------|
| 0      | 1    | version    | Always `1` for this implementation |
| 1      | 1    | type       | 1=Hello, 2=LSU, 3=LSAck            |
| 2      | 2    | length     | Total packet length including header |
| 4      | 4    | router_id  | Sender's Router ID                 |
| 8      | 2    | checksum   | Internet checksum (RFC 1071) over the whole packet except the checksum field |

The checksum is verified on receive and recomputed on every transmit.

### Hello

```
+ Common header (10 bytes)
+ HelloInterval (2 bytes)
+ DeadInterval  (2 bytes)
+ [Neighbor Router IDs] (4 bytes each)
```

A router lists every neighbour from which it has received a Hello. When a
router sees its own Router ID in a neighbour's Hello list, it knows the link
is bidirectional.

### Link-State Update (LSU)

```
+ Common header (10 bytes)
+ #LSAs (2 bytes)
+ [LSA records]
```

Each LSA record:

```
+ LSA header (16 bytes)
  - ls_type              (1 byte)
  - link_state_id        (4 bytes)
  - advertising_router   (4 bytes)
  - sequence_number      (4 bytes, signed)
  - ls_age               (2 bytes)
  - padding              (1 byte)
+ #links (2 bytes)
+ [Link entries] (6 bytes each)
  - neighbor_id          (4 bytes)
  - cost                 (2 bytes)
```

### Link-State Acknowledgment (LSAck)

```
+ Common header (10 bytes)
+ #LSA headers (2 bytes)
+ [LSA headers] (16 bytes each)
```

LSAcks make flooding reliable. A neighbour stays on the retransmission list
until it acknowledges every LSA in the LSU.

## Neighbour state machine

Real OSPFv2 uses Down, Init, 2-Way, ExStart, Exchange, Loading, and Full. We
collapse this to a simplified model:

```
Down -> Init (first Hello received)
Init -> Full (the neighbour lists us in its Hello)
Full -> Down (DeadInterval expires with no Hello)
```

The transition to Full is the trigger to:

1. Originate our own Router-LSA (with the new link included).
2. Push every LSA already in our LSDB to the new neighbour (a mini DB sync that
   compensates for not implementing DB Description / LS Request).
3. Start a per-neighbour retransmission timer.

When a neighbour goes Down we:

1. Cancel its retransmission timer and clear its retransmission list.
2. Flush its Router-LSA from our LSDB (simplified fast convergence; real OSPF
   would wait for MaxAge).
3. Re-originate our own Router-LSA without that link.
4. Re-run SPF.

## LSDB

LSAs are stored in a `std::map` keyed by `(ls_type, link_state_id,
advertising_router)`. The "newer LSA" rules follow RFC 2328:

- A larger signed `sequence_number` is newer.
- If sequence numbers are equal, a younger `ls_age` is newer.
- An LSA with `ls_age == MaxAge` is treated as older unless both instances are
  MaxAge.

Every second every stored LSA's age is incremented. LSAs that reach `max_age`
are removed and SPF is re-run.

Each router refreshes its self-originated Router-LSA on `refresh_interval` by
originating a new instance with an incremented sequence number.

## Reliable flooding

When a router receives an LSU containing an LSA newer than the one in its
LSDB, it:

1. Installs the LSA.
2. Sends an LSAck back to the sender.
3. Re-floods the LSA to every Full neighbour except the one it came from.

When the router originates its own LSA, it floods it to every Full neighbour.
Each transmitted LSA is added to the per-neighbour retransmission list. The
retransmission timer fires every `rxmt_interval`; unacked LSAs are resent.

## SPF and FIB

Dijkstra is run over the directed graph formed by Router-LSA link entries.
The root is the local router ID. For each reachable destination we record the
shortest cost and all first-hop neighbours that begin equal-cost paths (ECMP).

The computed table is stored in `RouteTable` and printed with `show ip route`.

## Files

| File | Responsibility |
|------|----------------|
| `src/main.cpp` | Event loop, CLI, LSA origination, packet dispatch |
| `src/config.cpp` | Text configuration parser |
| `src/net.cpp` | Portable UDP socket wrapper (POSIX / Winsock2) |
| `src/packet.cpp` | Wire parse/serialize and OSPF-style checksum |
| `src/neighbor.cpp` | Neighbour table and simplified state machine |
| `src/lsdb.cpp` | Link-state database with aging |
| `src/flooding.cpp` | Reliable flooding engine and retransmission lists |
| `src/spf.cpp` | Dijkstra and ECMP first-hop computation |
| `src/routing.cpp` | Computed FIB storage |
| `src/timer.cpp` | Timer heap with cancellation |
| `src/logger.cpp` | Simple stderr logger |
| `src/cli.cpp` | Tiny command dispatcher |

## Testing strategy

- **Unit tests** (`tests/`) verify pure logic: packet round-trips, LSDB
  comparison/aging, and SPF against hand-crafted topologies.
- **Integration tests** (`tools/test_topology.py`) verify multi-process
  behaviour: Hello discovery, adjacency formation, full reachability in a
  line/ring, and reconvergence after killing a router.

## Interview talking points

1. **Why UDP for Hello?** Routing control-plane protocols need tight control
   over timing and do not want TCP's connection setup, head-of-line blocking,
   or retransmission behaviour. UDP lets OSPF implement its own reliable
   flooding on top of an unreliable transport.
2. **Single-threaded event loop**: avoids locking, race conditions, and
   nondeterministic scheduling in a daemon whose state must stay consistent
   across timers and packet arrivals.
3. **HelloInterval vs DeadInterval**: Hello is cheap and frequent so failures
   are detected quickly; DeadInterval is a multiple of HelloInterval so a few
   lost Hellos do not flapped the adjacency.
4. **LSA sequence numbers**: signed comparison plus special MaxAge handling is
   why OSPF can safely install newer information and ignore stale duplicates.
5. **ECMP**: tracking all equal-cost predecessors during Dijkstra lets the FIB
   use multiple next hops for the same destination, increasing bandwidth and
   resilience.
