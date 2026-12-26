#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <conio.h>
#else
#include <sys/socket.h>
#include <sys/poll.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "ospfd/cli.h"
#include "ospfd/config.h"
#include "ospfd/logger.h"
#include "ospfd/net.h"
#include "ospfd/neighbor.h"
#include "ospfd/packet.h"
#include "ospfd/timer.h"

using namespace ospfd;

namespace {

std::string router_id_to_string(uint32_t id) {
    uint8_t octets[4];
    octets[0] = static_cast<uint8_t>((id >> 24) & 0xFF);
    octets[1] = static_cast<uint8_t>((id >> 16) & 0xFF);
    octets[2] = static_cast<uint8_t>((id >> 8) & 0xFF);
    octets[3] = static_cast<uint8_t>(id & 0xFF);
    std::ostringstream oss;
    oss << static_cast<int>(octets[0]) << '.'
        << static_cast<int>(octets[1]) << '.'
        << static_cast<int>(octets[2]) << '.'
        << static_cast<int>(octets[3]);
    return oss.str();
}

std::string state_to_string(NeighborState state) {
    switch (state) {
        case NeighborState::Down: return "Down";
        case NeighborState::Init: return "Init";
        case NeighborState::TwoWay: return "2-Way";
        case NeighborState::Full: return "Full";
    }
    return "Unknown";
}

std::vector<uint32_t> build_hello_neighbor_list(NeighborTable& table) {
    std::vector<uint32_t> result;
    for (const Neighbor* n : table.all()) {
        // Include any neighbor we have heard from (Init or higher).
        if (n->state != NeighborState::Down) {
            result.push_back(n->router_id);
        }
    }
    return result;
}

void send_hello(Socket& sock, const Config& cfg, NeighborTable& table) {
    HelloPacket pkt{};
    pkt.common.version = OSPF_VERSION;
    pkt.common.type = PACKET_TYPE_HELLO;
    pkt.common.router_id = cfg.router_id;
    pkt.hello_interval = cfg.hello_interval;
    pkt.dead_interval = cfg.dead_interval;
    pkt.neighbors = build_hello_neighbor_list(table);

    std::vector<uint8_t> buffer;
    if (!serialize_hello(pkt, buffer)) {
        log(LogLevel::Error, "failed to serialize Hello");
        return;
    }

    for (const Neighbor* n : table.all()) {
        if (!sock.send_to(n->address, n->port, buffer)) {
            log(LogLevel::Warning, "failed to send Hello to " + router_id_to_string(n->router_id));
        }
    }
}

void schedule_dead(TimerHeap& heap, uint32_t neighbor_id, uint16_t dead_interval) {
    Timer t{};
    t.expiry = std::chrono::steady_clock::now() + std::chrono::seconds(dead_interval);
    t.type = TimerType::Dead;
    t.neighbor_id = neighbor_id;
    heap.schedule(t);
}

void process_cli_command(const std::string& line, Cli& cli) {
    std::string result = cli.handle(line);
    std::cout << result << "\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << (argc > 0 ? argv[0] : "ospfd") << " <config_file>\n";
        return EXIT_FAILURE;
    }

#ifdef _WIN32
    WSAData wsa_data{};
    if (::WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        std::cerr << "error: WSAStartup failed\n";
        return EXIT_FAILURE;
    }
#endif

    int rc = EXIT_SUCCESS;
    try {
        Config cfg = load_config(argv[1]);

        Socket sock;
        if (!sock.bind(cfg.bind_addr, cfg.port)) {
            throw std::runtime_error("failed to bind to " + cfg.bind_addr + ":" + std::to_string(cfg.port));
        }

        NeighborTable table(cfg.router_id);
        for (const auto& nc : cfg.neighbors) {
            table.add_or_update(nc.router_id, nc.address, nc.port, nc.cost);
        }

        TimerHeap timers;
        Timer hello_timer{};
        hello_timer.expiry = std::chrono::steady_clock::now() + std::chrono::seconds(cfg.hello_interval);
        hello_timer.type = TimerType::Hello;
        timers.schedule(hello_timer);

        for (const auto& nc : cfg.neighbors) {
            schedule_dead(timers, nc.router_id, cfg.dead_interval);
        }

        Cli cli;
        cli.register_command("show", [&table](const std::vector<std::string>& args) -> std::string {
            if (args.empty() || args[0] != "neighbors") {
                return "usage: show neighbors";
            }
            std::ostringstream oss;
            for (const Neighbor* n : table.all()) {
                oss << router_id_to_string(n->router_id) << " "
                    << n->address << ":" << n->port << " "
                    << state_to_string(n->state) << "\n";
            }
            return oss.str();
        });

        log(LogLevel::Info, "router " + router_id_to_string(cfg.router_id) + " listening on " + cfg.bind_addr + ":" + std::to_string(cfg.port));

        bool running = true;
        std::string cli_buffer;

        while (running) {
            auto now = std::chrono::steady_clock::now();

            // Fire any due timers.
            Timer t{};
            while (timers.next_due(now, t)) {
                if (t.type == TimerType::Hello) {
                    send_hello(sock, cfg, table);
                    hello_timer.expiry = now + std::chrono::seconds(cfg.hello_interval);
                    timers.schedule(hello_timer);
                } else if (t.type == TimerType::Dead) {
                    Neighbor* n = table.find(t.neighbor_id);
                    if (n && n->state != NeighborState::Down) {
                        // Only mark dead if we haven't heard a Hello recently.
                        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - n->last_hello).count();
                        if (elapsed >= cfg.dead_interval) {
                            log(LogLevel::Warning, "neighbor " + router_id_to_string(n->router_id) + " declared dead");
                            table.mark_dead(t.neighbor_id);
                        } else {
                            // Reschedule dead timer based on last hello.
                            int remaining = cfg.dead_interval - static_cast<int>(elapsed);
                            schedule_dead(timers, t.neighbor_id, std::max(remaining, 1));
                        }
                    } else {
                        // Neighbor is down; schedule periodic check.
                        schedule_dead(timers, t.neighbor_id, cfg.dead_interval);
                    }
                }
            }

            // Compute poll timeout.
            auto next = timers.earliest();
            int timeout_ms = 100; // default 100ms for CLI responsiveness.
            if (next != std::chrono::steady_clock::time_point::max()) {
                auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(next - now).count();
                if (diff < 0) diff = 0;
                if (diff < timeout_ms) timeout_ms = static_cast<int>(diff);
            }

            // Poll socket (and stdin on POSIX).
            bool socket_ready = false;

#ifdef _WIN32
            WSAPOLLFD pfd{};
            pfd.fd = sock.fd();
            pfd.events = POLLIN;
            int poll_result = WSAPoll(&pfd, 1, timeout_ms);
            if (poll_result > 0 && (pfd.revents & POLLIN)) {
                socket_ready = true;
            }

            // Check Windows console input without blocking.
            while (_kbhit()) {
                int ch = _getch();
                if (ch == '\r' || ch == '\n') {
                    std::cout << "\n";
                    process_cli_command(cli_buffer, cli);
                    if (cli_buffer == "quit" || cli_buffer == "exit") {
                        running = false;
                    }
                    cli_buffer.clear();
                } else if (ch == 8 || ch == 127) { // backspace
                    if (!cli_buffer.empty()) cli_buffer.pop_back();
                } else if (ch >= 32 && ch < 127) {
                    cli_buffer.push_back(static_cast<char>(ch));
                    std::cout << static_cast<char>(ch);
                }
            }
#else
            bool stdin_ready = false;
            struct pollfd fds[2];
            fds[0].fd = sock.fd();
            fds[0].events = POLLIN;
            fds[1].fd = STDIN_FILENO;
            fds[1].events = POLLIN;
            int poll_result = ::poll(fds, 2, timeout_ms);
            if (poll_result > 0) {
                if (fds[0].revents & POLLIN) socket_ready = true;
                if (fds[1].revents & POLLIN) stdin_ready = true;
            }

            if (stdin_ready) {
                std::string line;
                if (std::getline(std::cin, line)) {
                    process_cli_command(line, cli);
                    if (line == "quit" || line == "exit") {
                        running = false;
                    }
                }
            }
#endif

            if (socket_ready) {
                std::vector<uint8_t> buffer(MAX_PACKET_SIZE);
                std::string from_addr;
                uint16_t from_port = 0;
                std::ptrdiff_t received = sock.recv_from(buffer, from_addr, from_port);
                if (received > 0) {
                    buffer.resize(static_cast<size_t>(received));

                    CommonHeader hdr{};
                    if (!parse_common_header(buffer.data(), buffer.size(), hdr)) {
                        log(LogLevel::Warning, "received malformed packet");
                        continue;
                    }

                    if (hdr.router_id == cfg.router_id) {
                        // Ignore our own packets (can happen on loopback).
                        continue;
                    }

                    if (hdr.type == PACKET_TYPE_HELLO) {
                        HelloPacket hello{};
                        if (!parse_hello(buffer.data(), buffer.size(), hello)) {
                            log(LogLevel::Warning, "received malformed Hello");
                            continue;
                        }

                        // Find neighbor by source port/address or router_id.
                        Neighbor* matched = nullptr;
                        for (Neighbor* n : table.all()) {
                            if (n->router_id == hdr.router_id) {
                                matched = n;
                                break;
                            }
                        }

                        if (!matched) {
                            log(LogLevel::Debug, "Hello from unknown router " + router_id_to_string(hdr.router_id));
                            continue;
                        }

                        auto old_state = matched->state;
                        table.on_hello_received(hdr.router_id, hello.neighbors);
                        if (matched->state != old_state) {
                            log(LogLevel::Info, "neighbor " + router_id_to_string(matched->router_id) +
                                " state changed " + state_to_string(old_state) + " -> " + state_to_string(matched->state));
                        }

                        // Reset dead timer.
                        schedule_dead(timers, matched->router_id, cfg.dead_interval);
                    }
                }
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        rc = EXIT_FAILURE;
    }

#ifdef _WIN32
    ::WSACleanup();
#endif

    return rc;
}
