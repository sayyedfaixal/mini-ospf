#include "ospfd/neighbor.h"

#include <algorithm>

namespace ospfd {

NeighborTable::NeighborTable(uint32_t my_router_id) : my_router_id_(my_router_id) {}

void NeighborTable::add_or_update(uint32_t router_id, const std::string& address, uint16_t port, uint16_t cost) {
    auto it = neighbors_.find(router_id);
    if (it == neighbors_.end()) {
        Neighbor n{};
        n.router_id = router_id;
        n.address = address;
        n.port = port;
        n.cost = cost;
        n.state = NeighborState::Down;
        n.last_hello = std::chrono::steady_clock::time_point{};
        neighbors_.emplace(router_id, std::move(n));
    } else {
        it->second.address = address;
        it->second.port = port;
        it->second.cost = cost;
    }
}

Neighbor* NeighborTable::find(uint32_t router_id) {
    auto it = neighbors_.find(router_id);
    if (it == neighbors_.end()) {
        return nullptr;
    }
    return &it->second;
}

const Neighbor* NeighborTable::find(uint32_t router_id) const {
    auto it = neighbors_.find(router_id);
    if (it == neighbors_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::vector<Neighbor*> NeighborTable::all() {
    std::vector<Neighbor*> result;
    result.reserve(neighbors_.size());
    for (auto& pair : neighbors_) {
        result.push_back(&pair.second);
    }
    return result;
}

void NeighborTable::on_hello_received(uint32_t router_id, const std::vector<uint32_t>& neighbor_list) {
    auto it = neighbors_.find(router_id);
    if (it == neighbors_.end()) {
        return;
    }

    Neighbor& n = it->second;
    n.last_hello = std::chrono::steady_clock::now();

    if (n.state == NeighborState::Down) {
        n.state = NeighborState::Init;
    }

    bool lists_us = std::find(neighbor_list.begin(), neighbor_list.end(), my_router_id_) != neighbor_list.end();
    if (lists_us && n.state != NeighborState::TwoWay) {
        n.state = NeighborState::TwoWay;
    }
}

void NeighborTable::mark_dead(uint32_t router_id) {
    auto it = neighbors_.find(router_id);
    if (it != neighbors_.end()) {
        it->second.state = NeighborState::Down;
    }
}

} // namespace ospfd
