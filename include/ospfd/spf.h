#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "ospfd/packet.h"

namespace ospfd {

struct RouteEntry {
    uint32_t destination;
    uint32_t next_hop;
    uint32_t outgoing_neighbor;
    uint32_t cost;
};

using RoutingTable = std::map<uint32_t, RouteEntry>;

// Pure logic: no I/O. router_id is the root of the SPF tree.
RoutingTable run_spf(uint32_t router_id, const std::vector<Lsa>& lsdb);

} // namespace ospfd
