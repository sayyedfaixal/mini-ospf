#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "ospfd/packet.h"

namespace ospfd {

class FloodingEngine {
public:
    void on_lsa_received(uint32_t from_neighbor, const Lsa& lsa);
    void originate_router_lsa(const Lsa& lsa);
    void on_ack_received(uint32_t from_neighbor, const std::vector<LsaHeader>& acks);

    std::vector<std::pair<uint32_t, LsuPacket>> pending_transmissions();

private:
    std::map<uint32_t, std::vector<LsaHeader>> retransmission_lists_;
};

} // namespace ospfd
