#include "ospfd/packet.h"

#include <cstring>

namespace ospfd {

namespace {

bool read_u8(const uint8_t* data, size_t len, size_t& offset, uint8_t& out) {
    if (offset + sizeof(uint8_t) > len) return false;
    out = data[offset];
    offset += sizeof(uint8_t);
    return true;
}

bool read_u16(const uint8_t* data, size_t len, size_t& offset, uint16_t& out) {
    if (offset + sizeof(uint16_t) > len) return false;
    out = (static_cast<uint16_t>(data[offset]) << 8) |
          static_cast<uint16_t>(data[offset + 1]);
    offset += sizeof(uint16_t);
    return true;
}

bool read_u32(const uint8_t* data, size_t len, size_t& offset, uint32_t& out) {
    if (offset + sizeof(uint32_t) > len) return false;
    out = (static_cast<uint32_t>(data[offset]) << 24) |
          (static_cast<uint32_t>(data[offset + 1]) << 16) |
          (static_cast<uint32_t>(data[offset + 2]) << 8) |
          static_cast<uint32_t>(data[offset + 3]);
    offset += sizeof(uint32_t);
    return true;
}

void write_u8(std::vector<uint8_t>& out, uint8_t value) {
    out.push_back(value);
}

void write_u16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(value & 0xFF));
}

void write_u32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(value & 0xFF));
}

} // namespace

bool parse_common_header(const uint8_t* data, size_t len, CommonHeader& out) {
    if (len < COMMON_HEADER_SIZE) return false;

    size_t offset = 0;
    if (!read_u8(data, len, offset, out.version)) return false;
    if (!read_u8(data, len, offset, out.type)) return false;
    if (!read_u16(data, len, offset, out.length)) return false;
    if (!read_u32(data, len, offset, out.router_id)) return false;

    if (out.version != OSPF_VERSION) return false;
    if (out.length > MAX_PACKET_SIZE) return false;
    return true;
}

bool serialize_common_header(const CommonHeader& hdr, std::vector<uint8_t>& out) {
    if (hdr.version != OSPF_VERSION) return false;
    if (hdr.length > MAX_PACKET_SIZE) return false;

    write_u8(out, hdr.version);
    write_u8(out, hdr.type);
    write_u16(out, hdr.length);
    write_u32(out, hdr.router_id);
    return true;
}

bool parse_hello(const uint8_t* data, size_t len, HelloPacket& out) {
    if (!parse_common_header(data, len, out.common)) return false;
    if (out.common.type != PACKET_TYPE_HELLO) return false;
    if (out.common.length < COMMON_HEADER_SIZE + 4) return false;

    size_t offset = COMMON_HEADER_SIZE;
    if (!read_u16(data, len, offset, out.hello_interval)) return false;
    if (!read_u16(data, len, offset, out.dead_interval)) return false;

    size_t remaining = out.common.length - offset;
    if (remaining % sizeof(uint32_t) != 0) return false;
    size_t count = remaining / sizeof(uint32_t);

    out.neighbors.clear();
    out.neighbors.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        uint32_t id = 0;
        if (!read_u32(data, len, offset, id)) return false;
        out.neighbors.push_back(id);
    }

    return offset == out.common.length;
}

bool serialize_hello(const HelloPacket& pkt, std::vector<uint8_t>& out) {
    CommonHeader hdr = pkt.common;
    hdr.type = PACKET_TYPE_HELLO;
    hdr.length = static_cast<uint16_t>(COMMON_HEADER_SIZE + 4 + pkt.neighbors.size() * sizeof(uint32_t));
    if (hdr.length > MAX_PACKET_SIZE) return false;

    if (!serialize_common_header(hdr, out)) return false;
    write_u16(out, pkt.hello_interval);
    write_u16(out, pkt.dead_interval);
    for (uint32_t id : pkt.neighbors) {
        write_u32(out, id);
    }
    return true;
}

bool parse_lsu(const uint8_t* /*data*/, size_t /*len*/, LsuPacket& /*out*/) {
    // TODO: implement in Milestone 4.
    return false;
}

bool serialize_lsu(const LsuPacket& /*pkt*/, std::vector<uint8_t>& /*out*/) {
    // TODO: implement in Milestone 4.
    return false;
}

bool parse_lsack(const uint8_t* /*data*/, size_t /*len*/, LsAckPacket& /*out*/) {
    // TODO: implement in Milestone 4.
    return false;
}

bool serialize_lsack(const LsAckPacket& /*pkt*/, std::vector<uint8_t>& /*out*/) {
    // TODO: implement in Milestone 4.
    return false;
}

} // namespace ospfd
