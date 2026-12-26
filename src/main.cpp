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
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "ospfd/cli.h"
#include "ospfd/config.h"
#include "ospfd/flooding.h"
#include "ospfd/logger.h"
#include "ospfd/lsdb.h"
#include "ospfd/net.h"
#include "ospfd/neighbor.h"
#include "ospfd/packet.h"
#include "ospfd/routing.h"
#include "ospfd/spf.h"
#include "ospfd/timer.h"

using namespace ospfd;

namespace {

constexpr int32_t INITIAL_SEQUENCE_NUMBER = 0x80000001;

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

uint64_t schedule_dead(TimerHeap& heap, uint32_t neighbor_id, uint16_t dead_interval,
                       std::unordered_map<uint32_t, uint64_t>& cookies) {
    auto it = cookies.find(neighbor_id);
    if (it != cookies.end()) {
        heap.cancel(it->second);
    }

    Timer t{};
    t.expiry = std::chrono::steady_clock::now() + std::chrono::seconds(dead_interval);
    t.type = TimerType::Dead;
    t.neighbor_id = neighbor_id;
    uint64_t cookie = heap.schedule(t);
    cookies[neighbor_id] = cookie;
    return cookie;
}

uint64_t schedule_retransmit(TimerHeap& heap, uint32_t neighbor_id, uint16_t rxmt_interval,
                            std::unordered_map<uint32_t, uint64_t>& cookies) {
    auto it = cookies.find(neighbor_id);
    if (it != cookies.end()) {
        heap.cancel(it->second);
    }

    Timer t{};
    t.expiry = std::chrono::steady_clock::now() + std::chrono::seconds(rxmt_interval);
    t.type = TimerType::Retransmit;
    t.neighbor_id = neighbor_id;
    uint64_t cookie = heap.schedule(t);
    cookies[neighbor_id] = cookie;
    return cookie;
}

void cancel_retransmit(TimerHeap& heap, uint32_t neighbor_id,
                       std::unordered_map<uint32_t, uint64_t>& cookies) {
    auto it = cookies.find(neighbor_id);
    if (it != cookies.end()) {
        heap.cancel(it->second);
        cookies.erase(it);
    }
}

uint64_t schedule_lsa_refresh(TimerHeap& heap, uint16_t refresh_interval, uint64_t& cookie) {
    if (cookie != 0) {
        heap.cancel(cookie);
    }
    Timer t{};
    t.expiry = std::chrono::steady_clock::now() + std::chrono::seconds(refresh_interval);
    t.type = TimerType::LsaRefresh;
    cookie = heap.schedule(t);
    return cookie;
}

uint64_t schedule_lsa_age(TimerHeap& heap, uint64_t& cookie) {
    if (cookie != 0) {
        heap.cancel(cookie);
    }
    Timer t{};
    t.expiry = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    t.type = TimerType::LsaAge;
    cookie = heap.schedule(t);
    return cookie;
}

Lsa build_router_lsa(const Config& cfg, NeighborTable& table, int32_t sequence_number) {
    Lsa lsa{};
    lsa.header.ls_type = LSA_TYPE_ROUTER;
    lsa.header.link_state_id = cfg.router_id;
    lsa.header.advertising_router = cfg.router_id;
    lsa.header.sequence_number = sequence_number;
    lsa.header.ls_age = 0;

    for (const Neighbor* n : table.all()) {
        if (n->state != NeighborState::Down) {
            LinkEntry link{};
            link.neighbor_id = n->router_id;
            link.cost = n->cost;
            lsa.links.push_back(link);
        }
    }
    return lsa;
}

void transmit_lsu(Socket& sock, uint32_t my_router_id, const std::string& to_addr, uint16_t to_port,
                  const std::vector<Lsa>& lsas) {
    LsuPacket pkt{};
    pkt.common.version = OSPF_VERSION;
    pkt.common.type = PACKET_TYPE_LSU;
    pkt.common.router_id = my_router_id;
    pkt.lsas = lsas;

    std::vector<uint8_t> buffer;
    if (!serialize_lsu(pkt, buffer)) {
        log(LogLevel::Error, "failed to serialize LSU");
        return;
    }
    if (!sock.send_to(to_addr, to_port, buffer)) {
        log(LogLevel::Warning, "failed to send LSU to " + to_addr + ":" + std::to_string(to_port));
    }
}

void transmit_lsack(Socket& sock, uint32_t my_router_id, const std::string& to_addr, uint16_t to_port,
                    const std::vector<LsaHeader>& headers) {
    LsAckPacket pkt{};
    pkt.common.version = OSPF_VERSION;
    pkt.common.type = PACKET_TYPE_LSACK;
    pkt.common.router_id = my_router_id;
    pkt.lsa_headers = headers;

    std::vector<uint8_t> buffer;
    if (!serialize_lsack(pkt, buffer)) {
        log(LogLevel::Error, "failed to serialize LSAck");
        return;
    }
    if (!sock.send_to(to_addr, to_port, buffer)) {
        log(LogLevel::Warning, "failed to send LSAck to " + to_addr + ":" + std::to_string(to_port));
    }
}

void originate_router_lsa(const Config& cfg, NeighborTable& table, Lsdb& lsdb,
                          FloodingEngine& engine, int32_t& sequence_number,
                          bool& lsdb_changed) {
    Lsa lsa = build_router_lsa(cfg, table, sequence_number);
    if (lsdb.install(lsa)) {
        lsdb_changed = true;
        log(LogLevel::Debug, "originated Router-LSA seq=" + std::to_string(sequence_number));
    }

    // Flood to all Full neighbors.
    std::vector<uint32_t> full_ids = table.full_neighbor_ids();
    if (!full_ids.empty()) {
        engine.queue_flood(lsa, full_ids, 0);
    }

    // Increment sequence number for the next origination. In real OSPF you must
    // handle wrap-around at 0x7fffffff; for this simplified daemon we assume
    // the session is short enough that wrapping is not a concern.
    if (sequence_number < std::numeric_limits<int32_t>::max()) {
        ++sequence_number;
    }
}

void send_pending_lsus(Socket& sock, NeighborTable& table, FloodingEngine& engine) {
    auto pending = engine.take_pending_transmissions();
    for (auto& pair : pending) {
        uint32_t neighbor_id = pair.first;
        const LsuPacket& pkt = pair.second;
        const Neighbor* n = table.find(neighbor_id);
        if (!n) {
            continue;
        }

        // Send the queued LSU.
        std::vector<uint8_t> buffer;
        if (!serialize_lsu(pkt, buffer)) {
            log(LogLevel::Error, "failed to serialize queued LSU");
            continue;
        }
        if (!sock.send_to(n->address, n->port, buffer)) {
            log(LogLevel::Warning, "failed to send LSU to " + router_id_to_string(n->router_id));
        }

        // Add each LSA in this packet to the neighbor's retransmission list.
        for (const auto& lsa : pkt.lsas) {
            engine.add_to_retransmission_list(neighbor_id, lsa);
        }
    }
}

void run_spf_and_log(uint32_t router_id, Lsdb& lsdb, RouteTable& route_table) {
    RoutingTable table = run_spf(router_id, lsdb.all_lsas());
    route_table.update(table);

    log(LogLevel::Info, "SPF computed " + std::to_string(table.size()) + " routes");
}

void process_cli_command(const std::string& line, Cli& cli) {
    std::string result = cli.handle(line);
    std::cout << result << std::endl;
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

        Lsdb lsdb;
        FloodingEngine flooding(cfg.router_id);
        RouteTable route_table;
        int32_t self_sequence_number = INITIAL_SEQUENCE_NUMBER;

        TimerHeap timers;
        Timer hello_timer{};
        hello_timer.expiry = std::chrono::steady_clock::now() + std::chrono::seconds(cfg.hello_interval);
        hello_timer.type = TimerType::Hello;
        timers.schedule(hello_timer);

        std::unordered_map<uint32_t, uint64_t> dead_cookies;
        std::unordered_map<uint32_t, uint64_t> retransmit_cookies;
        uint64_t refresh_cookie = 0;
        uint64_t age_cookie = 0;

        for (const auto& nc : cfg.neighbors) {
            schedule_dead(timers, nc.router_id, cfg.dead_interval, dead_cookies);
        }
        schedule_lsa_age(timers, age_cookie);

        Cli cli;
        cli.register_command("show", [&table, &lsdb, &route_table](const std::vector<std::string>& args) -> std::string {
            if (args.size() >= 3 && args[0] == "ip" && args[1] == "ospf" && args[2] == "neighbor") {
                std::ostringstream oss;
                for (const Neighbor* n : table.all()) {
                    oss << router_id_to_string(n->router_id) << " "
                        << n->address << ":" << n->port << " "
                        << state_to_string(n->state) << "\n";
                }
                return oss.str();
            }

            if (args.size() >= 3 && args[0] == "ip" && args[1] == "ospf" && args[2] == "database") {
                std::ostringstream oss;
                for (const auto& lsa : lsdb.all_lsas()) {
                    oss << "LSA type=" << static_cast<int>(lsa.header.ls_type)
                        << " id=" << router_id_to_string(lsa.header.link_state_id)
                        << " adv=" << router_id_to_string(lsa.header.advertising_router)
                        << " seq=" << lsa.header.sequence_number
                        << " age=" << lsa.header.ls_age << "\n";
                    for (const auto& link : lsa.links) {
                        oss << "  -> " << router_id_to_string(link.neighbor_id)
                            << " cost=" << link.cost << "\n";
                    }
                }
                return oss.str();
            }

            if (args.size() >= 2 && args[0] == "ip" && args[1] == "route") {
                std::ostringstream oss;
                for (const auto& entry : route_table.entries()) {
                    oss << router_id_to_string(entry.destination)
                        << " cost=" << entry.cost
                        << " next-hops=";
                    for (size_t i = 0; i < entry.next_hops.size(); ++i) {
                        if (i > 0) oss << ",";
                        oss << router_id_to_string(entry.next_hops[i]);
                    }
                    oss << "\n";
                }
                return oss.str();
            }

            return "usage: show ip ospf neighbor|database|route";
        });

        cli.register_command("debug", [](const std::vector<std::string>& args) -> std::string {
            if (!args.empty() && args[0] == "ospf") {
                set_log_level(LogLevel::Debug);
                return "debugging enabled";
            }
            return "usage: debug ospf";
        });

        cli.register_command("no", [](const std::vector<std::string>& args) -> std::string {
            if (args.size() >= 2 && args[0] == "debug" && args[1] == "ospf") {
                set_log_level(LogLevel::Info);
                return "debugging disabled";
            }
            return "usage: no debug ospf";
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
                    dead_cookies.erase(t.neighbor_id);
                    Neighbor* n = table.find(t.neighbor_id);
                    if (n && n->state != NeighborState::Down) {
                        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - n->last_hello).count();
                        if (elapsed >= cfg.dead_interval) {
                            log(LogLevel::Warning, "neighbor " + router_id_to_string(n->router_id) + " declared dead");
                            table.mark_dead(t.neighbor_id);
                            cancel_retransmit(timers, t.neighbor_id, retransmit_cookies);
                            flooding.clear_retransmission_list(t.neighbor_id);

                            // Simplified fast convergence: flush the dead
                            // neighbor's Router-LSA from our database. In real
                            // OSPF we would wait for MaxAge, but this makes
                            // failure detection immediately useful.
                            lsdb.remove({LSA_TYPE_ROUTER, t.neighbor_id, t.neighbor_id});

                            bool changed = true; // LSDB changed because we removed the neighbor's LSA.
                            originate_router_lsa(cfg, table, lsdb, flooding, self_sequence_number, changed);
                            send_pending_lsus(sock, table, flooding);
                            if (changed) {
                                run_spf_and_log(cfg.router_id, lsdb, route_table);
                            }
                        } else {
                            int remaining = cfg.dead_interval - static_cast<int>(elapsed);
                            schedule_dead(timers, t.neighbor_id, std::max(remaining, 1), dead_cookies);
                        }
                    } else {
                        // Neighbor is down; schedule periodic check.
                        schedule_dead(timers, t.neighbor_id, cfg.dead_interval, dead_cookies);
                    }
                } else if (t.type == TimerType::LsaRefresh) {
                    refresh_cookie = 0;
                    bool changed = false;
                    originate_router_lsa(cfg, table, lsdb, flooding, self_sequence_number, changed);
                    send_pending_lsus(sock, table, flooding);
                    schedule_lsa_refresh(timers, cfg.refresh_interval, refresh_cookie);
                } else if (t.type == TimerType::LsaAge) {
                    age_cookie = 0;
                    size_t before = lsdb.all_lsas().size();
                    lsdb.age_all(1);
                    lsdb.remove_max_aged(cfg.max_age);
                    size_t after = lsdb.all_lsas().size();
                    if (after < before) {
                        log(LogLevel::Info, "aged out " + std::to_string(before - after) + " LSAs");
                        run_spf_and_log(cfg.router_id, lsdb, route_table);
                    }
                    schedule_lsa_age(timers, age_cookie);
                } else if (t.type == TimerType::Retransmit) {
                    retransmit_cookies.erase(t.neighbor_id);
                    const Neighbor* n = table.find(t.neighbor_id);
                    if (n && n->state == NeighborState::Full) {
                        auto lsas = flooding.retransmission_list(t.neighbor_id);
                        if (!lsas.empty()) {
                            transmit_lsu(sock, cfg.router_id, n->address, n->port, lsas);
                            schedule_retransmit(timers, t.neighbor_id, cfg.rxmt_interval, retransmit_cookies);
                        }
                    }
                }
            }

            // Send any newly queued LSU packets (e.g., from a state change or
            // from a timer that fired earlier in this iteration).
            send_pending_lsus(sock, table, flooding);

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
            std::string from_addr;
            uint16_t from_port = 0;

#ifdef _WIN32
            WSAPOLLFD pfd{};
            pfd.fd = sock.fd();
            pfd.events = POLLIN;
            int poll_result = WSAPoll(&pfd, 1, timeout_ms);
            if (poll_result > 0 && (pfd.revents & POLLIN)) {
                socket_ready = true;
            }

            // Check Windows input without blocking. Prefer PeekNamedPipe so
            // the daemon can accept CLI commands from a redirected stdin (e.g.
            // from the Python integration harness); fall back to _kbhit/_getch
            // if stdin is a real console.
            std::vector<char> pending_input;
            HANDLE hStdin = ::GetStdHandle(STD_INPUT_HANDLE);
            DWORD bytes_avail = 0;
            if (::PeekNamedPipe(hStdin, nullptr, 0, nullptr, &bytes_avail, nullptr) && bytes_avail > 0) {
                pending_input.resize(bytes_avail);
                DWORD bytes_read = 0;
                if (::ReadFile(hStdin, pending_input.data(), bytes_avail, &bytes_read, nullptr)) {
                    pending_input.resize(bytes_read);
                }
            } else {
                while (_kbhit()) {
                    pending_input.push_back(static_cast<char>(_getch()));
                }
            }

            for (char ch : pending_input) {
                if (ch == '\r' || ch == '\n') {
                    if (!cli_buffer.empty()) {
                        std::cout << "\n";
                        process_cli_command(cli_buffer, cli);
                        if (cli_buffer == "quit" || cli_buffer == "exit") {
                            running = false;
                        }
                        cli_buffer.clear();
                    }
                } else if (ch == 8 || ch == 127) { // backspace
                    if (!cli_buffer.empty()) cli_buffer.pop_back();
                } else if (ch >= 32 && ch < 127) {
                    cli_buffer.push_back(ch);
                    std::cout << ch;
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

                            if (matched->state == NeighborState::Full) {
                                // Start retransmit timer so we can reliably flood.
                                schedule_retransmit(timers, matched->router_id, cfg.rxmt_interval, retransmit_cookies);

                                bool changed = false;
                                originate_router_lsa(cfg, table, lsdb, flooding, self_sequence_number, changed);

                                // Simplified LSDB sync: push every LSA we already
                                // know (except our own, just originated) to the
                                // new neighbor. This compensates for not having
                                // OSPF's DB Description / Request exchange.
                                for (const auto& lsa : lsdb.all_lsas()) {
                                    if (lsa.header.advertising_router != cfg.router_id) {
                                        flooding.queue_to(matched->router_id, lsa);
                                    }
                                }

                                send_pending_lsus(sock, table, flooding);
                                run_spf_and_log(cfg.router_id, lsdb, route_table);
                            }
                        }

                        // Reset dead timer.
                        schedule_dead(timers, matched->router_id, cfg.dead_interval, dead_cookies);
                    } else if (hdr.type == PACKET_TYPE_LSU) {
                        LsuPacket lsu{};
                        if (!parse_lsu(buffer.data(), buffer.size(), lsu)) {
                            log(LogLevel::Warning, "received malformed LSU");
                            continue;
                        }

                        bool lsdb_changed = false;
                        std::vector<LsaHeader> ack_headers;
                        std::vector<Lsa> to_flood;

                        for (const auto& lsa : lsu.lsas) {
                            ack_headers.push_back(lsa.header);
                            if (lsdb.is_newer(lsa)) {
                                lsdb.install(lsa);
                                lsdb_changed = true;
                                to_flood.push_back(lsa);
                            }
                        }

                        // Always acknowledge the LSU so the sender can clear
                        // its retransmission list.
                        transmit_lsack(sock, cfg.router_id, from_addr, from_port, ack_headers);

                        if (!to_flood.empty()) {
                            std::vector<uint32_t> full_ids = table.full_neighbor_ids();
                            for (const auto& lsa : to_flood) {
                                flooding.queue_flood(lsa, full_ids, hdr.router_id);
                            }
                            send_pending_lsus(sock, table, flooding);
                        }

                        if (lsdb_changed) {
                            run_spf_and_log(cfg.router_id, lsdb, route_table);
                        }
                    } else if (hdr.type == PACKET_TYPE_LSACK) {
                        LsAckPacket ack{};
                        if (!parse_lsack(buffer.data(), buffer.size(), ack)) {
                            log(LogLevel::Warning, "received malformed LSAck");
                            continue;
                        }
                        flooding.on_ack_received(hdr.router_id, ack.lsa_headers);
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
