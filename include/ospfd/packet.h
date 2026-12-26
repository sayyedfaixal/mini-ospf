#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace ospfd {

constexpr uint8_t OSPF_VERSION = 1;
constexpr uint8_t PACKET_TYPE_HELLO = 1;
constexpr uint8_t PACKET_TYPE_LSU = 2;
constexpr uint8_t PACKET_TYPE_LSACK = 3;

constexpr uint8_t LSA_TYPE_ROUTER = 1;

constexpr size_t COMMON_HEADER_SIZE = 10;
constexpr size_t CHECKSUM_OFFSET = 8;
// Wire format: type(1) + link_state_id(4) + advertising_router(4) +
//              sequence_number(4) + ls_age(2) + padding(1) = 16.
constexpr size_t LSA_HEADER_SIZE = 16;
constexpr size_t LINK_ENTRY_SIZE = 6;
constexpr size_t MAX_PACKET_SIZE = 4096;

struct CommonHeader {
    uint8_t version;
    uint8_t type;
    uint16_t length;
    uint32_t router_id;
    uint16_t checksum;
};

struct LsaHeader {
    uint8_t ls_type;
    uint32_t link_state_id;
    uint32_t advertising_router;
    int32_t sequence_number;
    uint16_t ls_age;
};

struct LinkEntry {
    uint32_t neighbor_id;
    uint16_t cost;
};

struct Lsa {
    LsaHeader header;
    std::vector<LinkEntry> links;
};

struct HelloPacket {
    CommonHeader common;
    uint16_t hello_interval;
    uint16_t dead_interval;
    std::vector<uint32_t> neighbors;
};

struct LsuPacket {
    CommonHeader common;
    std::vector<Lsa> lsas;
};

struct LsAckPacket {
    CommonHeader common;
    std::vector<LsaHeader> lsa_headers;
};

// Parsing and serialization. Return false if the buffer is malformed.
bool parse_common_header(const uint8_t* data, size_t len, CommonHeader& out);
bool serialize_common_header(const CommonHeader& hdr, std::vector<uint8_t>& out);

bool parse_hello(const uint8_t* data, size_t len, HelloPacket& out);
bool serialize_hello(const HelloPacket& pkt, std::vector<uint8_t>& out);

bool parse_lsu(const uint8_t* data, size_t len, LsuPacket& out);
bool serialize_lsu(const LsuPacket& pkt, std::vector<uint8_t>& out);

bool parse_lsack(const uint8_t* data, size_t len, LsAckPacket& out);
bool serialize_lsack(const LsAckPacket& pkt, std::vector<uint8_t>& out);

} // namespace ospfd
