#include "ospfd/spf.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <queue>

namespace ospfd {

RoutingTable run_spf(uint32_t router_id, const std::vector<Lsa>& lsdb) {
    // Build directed graph from Router LSAs. Each vertex is a router ID;
    // edges are the advertised links with their configured costs.
    std::map<uint32_t, std::vector<std::pair<uint32_t, uint16_t>>> graph;
    for (const auto& lsa : lsdb) {
        uint32_t node = lsa.header.advertising_router;
        for (const auto& link : lsa.links) {
            graph[node].emplace_back(link.neighbor_id, link.cost);
        }
    }

    // Dijkstra from router_id.
    std::map<uint32_t, uint32_t> dist;
    std::map<uint32_t, std::vector<uint32_t>> preds;
    dist[router_id] = 0;

    using QueueEntry = std::pair<uint32_t, uint32_t>; // (cost, node)
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> pq;
    pq.emplace(0, router_id);

    while (!pq.empty()) {
        auto [cost, node] = pq.top();
        pq.pop();

        auto it_dist = dist.find(node);
        if (it_dist != dist.end() && cost > it_dist->second) {
            continue; // stale entry
        }

        auto it_adj = graph.find(node);
        if (it_adj == graph.end()) {
            continue;
        }

        for (const auto& [neighbor, link_cost] : it_adj->second) {
            uint32_t new_cost = cost + link_cost;
            auto it_neighbor_dist = dist.find(neighbor);
            if (it_neighbor_dist == dist.end() || new_cost < it_neighbor_dist->second) {
                dist[neighbor] = new_cost;
                preds[neighbor] = {node};
                pq.emplace(new_cost, neighbor);
            } else if (new_cost == it_neighbor_dist->second) {
                preds[neighbor].push_back(node);
            }
        }
    }

    // Walk predecessor chains back to the root to find first-hop neighbors.
    // A node may have multiple predecessors of equal cost, giving ECMP.
    RoutingTable table;
    for (const auto& [dest, cost] : dist) {
        if (dest == router_id) {
            continue;
        }

        std::vector<uint32_t> first_hops;
        std::function<void(uint32_t)> walk = [&](uint32_t cur) {
            auto it = preds.find(cur);
            if (it == preds.end()) {
                return;
            }
            for (uint32_t pred : it->second) {
                if (pred == router_id) {
                    first_hops.push_back(cur);
                } else {
                    walk(pred);
                }
            }
        };
        walk(dest);

        std::sort(first_hops.begin(), first_hops.end());
        first_hops.erase(std::unique(first_hops.begin(), first_hops.end()), first_hops.end());

        if (first_hops.empty()) {
            continue;
        }

        RouteEntry entry{};
        entry.destination = dest;
        entry.cost = cost;
        for (uint32_t hop : first_hops) {
            entry.next_hops.push_back(hop);
            entry.outgoing_neighbors.push_back(hop);
        }
        table[dest] = std::move(entry);
    }

    return table;
}

} // namespace ospfd
