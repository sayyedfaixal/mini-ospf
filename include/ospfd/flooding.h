#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "ospfd/packet.h"

namespace ospfd {

class FloodingEngine {
public:
    explicit FloodingEngine(uint32_t my_router_id);

    // Queue a single LSA to be sent to a specific neighbor.
    void queue_to(uint32_t neighbor_id, const Lsa& lsa);

    // Queue a single LSA to every neighbor in `neighbor_ids`, optionally
    // skipping `except`. This is used to re-flood an LSA we just received.
    void queue_flood(const Lsa& lsa, const std::vector<uint32_t>& neighbor_ids, uint32_t except = 0);

    // Remove acked LSAs from a neighbor's retransmission list.
    void on_ack_received(uint32_t from_neighbor, const std::vector<LsaHeader>& acks);

    // Pop all newly queued transmissions. After sending, the caller should
    // add each transmitted LSA to the per-neighbor retransmission list via
    // add_to_retransmission_list so it can be retransmitted on timeout.
    std::vector<std::pair<uint32_t, LsuPacket>> take_pending_transmissions();

    // Retransmission state: we keep the full LSA body, not just the header,
    // because a retransmission must be sent as an LSU.
    void add_to_retransmission_list(uint32_t neighbor_id, const Lsa& lsa);
    std::vector<Lsa> retransmission_list(uint32_t neighbor_id) const;
    void clear_retransmission_list(uint32_t neighbor_id);
    void clear_retransmission_list(uint32_t neighbor_id, const LsaHeader& acked);
    bool has_retransmission_list(uint32_t neighbor_id) const;

private:
    uint32_t my_router_id_;
    std::vector<std::pair<uint32_t, Lsa>> pending_;
    std::map<uint32_t, std::vector<Lsa>> retransmission_lists_;
};

} // namespace ospfd
