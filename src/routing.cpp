#include "ospfd/routing.h"

#include <algorithm>

namespace ospfd {

void RouteTable::update(const RoutingTable& table) {
    table_ = table;
}

const RouteEntry* RouteTable::lookup(uint32_t destination) const {
    auto it = table_.find(destination);
    if (it == table_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::vector<RouteEntry> RouteTable::entries() const {
    std::vector<RouteEntry> result;
    result.reserve(table_.size());
    for (const auto& pair : table_) {
        result.push_back(pair.second);
    }
    return result;
}

} // namespace ospfd
