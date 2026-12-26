#include "ospfd/spf.h"

namespace ospfd {

RoutingTable run_spf(uint32_t /*router_id*/, const std::vector<Lsa>& /*lsdb*/) {
    // TODO: build graph from Router LSAs and run Dijkstra.
    return {};
}

} // namespace ospfd
