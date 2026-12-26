#pragma once

#include <cstdint>
#include <vector>

#include "ospfd/spf.h"

namespace ospfd {

class RouteTable {
public:
    void update(const RoutingTable& table);
    const RouteEntry* lookup(uint32_t destination) const;
    std::vector<RouteEntry> entries() const;

private:
    RoutingTable table_;
};

} // namespace ospfd
