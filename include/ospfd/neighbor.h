#pragma once

#include <cstdint>
#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace ospfd {

enum class NeighborState {
    Down,
    Init,
    TwoWay,
    Full
};

struct Neighbor {
    uint32_t router_id;
    std::string address;
    uint16_t port;
    uint16_t cost;
    NeighborState state;
    std::chrono::steady_clock::time_point last_hello;
};

class NeighborTable {
public:
    explicit NeighborTable(uint32_t my_router_id);

    void add_or_update(uint32_t router_id, const std::string& address, uint16_t port, uint16_t cost);
    Neighbor* find(uint32_t router_id);
    const Neighbor* find(uint32_t router_id) const;
    std::vector<Neighbor*> all();
    std::vector<Neighbor*> full_neighbors();
    std::vector<uint32_t> full_neighbor_ids();

    void on_hello_received(uint32_t router_id, const std::vector<uint32_t>& neighbor_list);
    void mark_dead(uint32_t router_id);

private:
    uint32_t my_router_id_;
    std::map<uint32_t, Neighbor> neighbors_;
};

} // namespace ospfd
