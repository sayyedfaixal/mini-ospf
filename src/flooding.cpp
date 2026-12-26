#include "ospfd/flooding.h"

namespace ospfd {

void FloodingEngine::on_lsa_received(uint32_t /*from_neighbor*/, const Lsa& /*lsa*/) {
    // TODO: add to retransmission list and queue flood.
}

void FloodingEngine::originate_router_lsa(const Lsa& /*lsa*/) {
    // TODO: flood to all Full neighbors.
}

void FloodingEngine::on_ack_received(uint32_t /*from_neighbor*/, const std::vector<LsaHeader>& /*acks*/) {
    // TODO: remove acked LSAs from retransmission list.
}

std::vector<std::pair<uint32_t, LsuPacket>> FloodingEngine::pending_transmissions() {
    // TODO: return queued packets and clear queue.
    return {};
}

} // namespace ospfd
