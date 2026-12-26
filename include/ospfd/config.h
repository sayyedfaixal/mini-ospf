#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ospfd {

struct NeighborConfig {
    uint32_t router_id;  // IPv4-like router identifier in host byte order.
    std::string address;
    uint16_t port;
    uint16_t cost;
};

struct Config {
    uint32_t router_id;
    std::string bind_addr;
    uint16_t port;

    uint16_t hello_interval;
    uint16_t dead_interval;
    uint16_t refresh_interval;
    uint16_t rxmt_interval;
    uint16_t max_age;

    std::vector<NeighborConfig> neighbors;
};

Config load_config(const std::string& path);

} // namespace ospfd
