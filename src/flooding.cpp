#include "ospfd/flooding.h"

#include <algorithm>

namespace ospfd {

namespace {

bool headers_equal(const LsaHeader& a, const LsaHeader& b) {
    return a.ls_type == b.ls_type &&
           a.link_state_id == b.link_state_id &&
           a.advertising_router == b.advertising_router &&
           a.sequence_number == b.sequence_number;
}

} // namespace

FloodingEngine::FloodingEngine(uint32_t my_router_id) : my_router_id_(my_router_id) {}

void FloodingEngine::queue_to(uint32_t neighbor_id, const Lsa& lsa) {
    pending_.emplace_back(neighbor_id, lsa);
}

void FloodingEngine::queue_flood(const Lsa& lsa, const std::vector<uint32_t>& neighbor_ids, uint32_t except) {
    for (uint32_t id : neighbor_ids) {
        if (id != except) {
            queue_to(id, lsa);
        }
    }
}

void FloodingEngine::on_ack_received(uint32_t from_neighbor, const std::vector<LsaHeader>& acks) {
    auto it = retransmission_lists_.find(from_neighbor);
    if (it == retransmission_lists_.end()) {
        return;
    }

    for (const auto& ack : acks) {
        auto& list = it->second;
        list.erase(std::remove_if(list.begin(), list.end(),
            [&ack](const Lsa& lsa) { return headers_equal(lsa.header, ack); }),
            list.end());
    }

    if (it->second.empty()) {
        retransmission_lists_.erase(it);
    }
}

std::vector<std::pair<uint32_t, LsuPacket>> FloodingEngine::take_pending_transmissions() {
    // Group pending LSAs by neighbor.
    std::map<uint32_t, std::vector<Lsa>> by_neighbor;
    for (const auto& p : pending_) {
        by_neighbor[p.first].push_back(p.second);
    }
    pending_.clear();

    std::vector<std::pair<uint32_t, LsuPacket>> result;
    result.reserve(by_neighbor.size());

    for (auto& pair : by_neighbor) {
        LsuPacket pkt{};
        pkt.common.version = OSPF_VERSION;
        pkt.common.type = PACKET_TYPE_LSU;
        pkt.common.router_id = my_router_id_;
        pkt.lsas = std::move(pair.second);
        result.emplace_back(pair.first, std::move(pkt));
    }

    return result;
}

void FloodingEngine::add_to_retransmission_list(uint32_t neighbor_id, const Lsa& lsa) {
    auto& list = retransmission_lists_[neighbor_id];
    // Avoid duplicates.
    auto it = std::find_if(list.begin(), list.end(),
        [&lsa](const Lsa& other) { return headers_equal(lsa.header, other.header); });
    if (it == list.end()) {
        list.push_back(lsa);
    }
}

std::vector<Lsa> FloodingEngine::retransmission_list(uint32_t neighbor_id) const {
    auto it = retransmission_lists_.find(neighbor_id);
    if (it == retransmission_lists_.end()) {
        return {};
    }
    return it->second;
}

void FloodingEngine::clear_retransmission_list(uint32_t neighbor_id) {
    retransmission_lists_.erase(neighbor_id);
}

void FloodingEngine::clear_retransmission_list(uint32_t neighbor_id, const LsaHeader& acked) {
    auto it = retransmission_lists_.find(neighbor_id);
    if (it == retransmission_lists_.end()) {
        return;
    }
    auto& list = it->second;
    list.erase(std::remove_if(list.begin(), list.end(),
        [&acked](const Lsa& lsa) { return headers_equal(lsa.header, acked); }),
        list.end());
    if (list.empty()) {
        retransmission_lists_.erase(it);
    }
}

bool FloodingEngine::has_retransmission_list(uint32_t neighbor_id) const {
    auto it = retransmission_lists_.find(neighbor_id);
    if (it == retransmission_lists_.end()) {
        return false;
    }
    return !it->second.empty();
}

} // namespace ospfd
