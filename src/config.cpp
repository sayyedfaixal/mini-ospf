#include "ospfd/config.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace ospfd {

namespace {

std::string trim(const std::string& s) {
    auto start = s.begin();
    while (start != s.end() && std::isspace(static_cast<unsigned char>(*start))) {
        ++start;
    }
    auto end = s.rbegin();
    while (end != s.rend() && std::isspace(static_cast<unsigned char>(*end))) {
        ++end;
    }
    return std::string(start, end.base());
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> tokens;
    std::istringstream iss(s);
    std::string token;
    while (iss >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

uint32_t parse_router_id(const std::string& s) {
    sockaddr_in sin{};
    if (inet_pton(AF_INET, s.c_str(), &sin.sin_addr) != 1) {
        throw std::runtime_error("invalid router_id / address: " + s);
    }
    return ntohl(sin.sin_addr.s_addr);
}

uint16_t parse_uint16(const std::string& s, const std::string& field) {
    char* end = nullptr;
    long value = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0' || value < 0 || value > 65535) {
        throw std::runtime_error("invalid value for " + field + ": " + s);
    }
    return static_cast<uint16_t>(value);
}

} // namespace

Config load_config(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("cannot open config: " + path);
    }

    Config cfg{};
    std::string line;
    int line_no = 0;

    while (std::getline(file, line)) {
        ++line_no;
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }

        auto tokens = split(trimmed);
        if (tokens.empty()) {
            continue;
        }

        const std::string& key = tokens[0];
        if (key == "router_id") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": router_id <id>");
            }
            cfg.router_id = parse_router_id(tokens[1]);
        } else if (key == "bind_addr") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": bind_addr <ip>");
            }
            cfg.bind_addr = tokens[1];
        } else if (key == "port") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": port <num>");
            }
            cfg.port = parse_uint16(tokens[1], "port");
        } else if (key == "hello_interval") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": hello_interval <seconds>");
            }
            cfg.hello_interval = parse_uint16(tokens[1], "hello_interval");
        } else if (key == "dead_interval") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": dead_interval <seconds>");
            }
            cfg.dead_interval = parse_uint16(tokens[1], "dead_interval");
        } else if (key == "refresh_interval") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": refresh_interval <seconds>");
            }
            cfg.refresh_interval = parse_uint16(tokens[1], "refresh_interval");
        } else if (key == "rxmt_interval") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": rxmt_interval <seconds>");
            }
            cfg.rxmt_interval = parse_uint16(tokens[1], "rxmt_interval");
        } else if (key == "max_age") {
            if (tokens.size() != 2) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": max_age <seconds>");
            }
            cfg.max_age = parse_uint16(tokens[1], "max_age");
        } else if (key == "neighbor") {
            if (tokens.size() != 5) {
                throw std::runtime_error("line " + std::to_string(line_no) + ": neighbor <router_id> <addr> <port> <cost>");
            }
            NeighborConfig nc{};
            nc.router_id = parse_router_id(tokens[1]);
            nc.address = tokens[2];
            nc.port = parse_uint16(tokens[3], "neighbor port");
            nc.cost = parse_uint16(tokens[4], "neighbor cost");
            cfg.neighbors.push_back(nc);
        } else {
            throw std::runtime_error("line " + std::to_string(line_no) + ": unknown keyword '" + key + "'");
        }
    }

    if (cfg.router_id == 0) {
        throw std::runtime_error("router_id is required");
    }
    if (cfg.bind_addr.empty()) {
        throw std::runtime_error("bind_addr is required");
    }
    if (cfg.port == 0) {
        throw std::runtime_error("port is required");
    }
    if (cfg.hello_interval == 0) {
        cfg.hello_interval = 10;
    }
    if (cfg.dead_interval == 0) {
        cfg.dead_interval = 40;
    }
    if (cfg.refresh_interval == 0) {
        cfg.refresh_interval = 1800;
    }
    if (cfg.rxmt_interval == 0) {
        cfg.rxmt_interval = 5;
    }
    if (cfg.max_age == 0) {
        cfg.max_age = 3600;
    }

    return cfg;
}

} // namespace ospfd
