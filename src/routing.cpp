#include "ospfd/routing.h"

namespace ospfd {

void RouteTable::update(const RoutingTable& table) {
    table_ = table;
}

const RouteEntry* RouteTable::lookup(uint32_t /*destination*/) const {
    // TODO: find route entry.
    return nullptr;
}

std::vector<RouteEntry> RouteTable::entries() const {
    // TODO: return sorted copy.
    return {};
}

} // namespace ospfd
