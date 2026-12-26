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

bool read_i32(const uint8_t* data, size_t len, size_t& offset, int32_t& out) {
    uint32_t raw = 0;
    if (!read_u32(data, len, offset, raw)) return false;
    out = static_cast<int32_t>(raw);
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

void write_i32(std::vector<uint8_t>& out, int32_t value) {
    write_u32(out, static_cast<uint32_t>(value));
}

} // namespace

namespace {

uint16_t compute_checksum(const uint8_t* data, size_t len, size_t skip_offset) {
    uint32_t sum = 0;
    size_t i = 0;
    while (i + 1 < len) {
        if (i == skip_offset) {
            i += 2;
            continue;
        }
        uint16_t word = (static_cast<uint16_t>(data[i]) << 8) |
                        static_cast<uint16_t>(data[i + 1]);
        sum += word;
        i += 2;
    }
    if (i < len && i != skip_offset) {
        // Odd byte: pad with a trailing zero.
        sum += static_cast<uint16_t>(data[i]) << 8;
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    return static_cast<uint16_t>(~sum);
}

} // namespace

bool parse_common_header(const uint8_t* data, size_t len, CommonHeader& out) {
    if (len < COMMON_HEADER_SIZE) return false;

    size_t offset = 0;
    if (!read_u8(data, len, offset, out.version)) return false;
    if (!read_u8(data, len, offset, out.type)) return false;
    if (!read_u16(data, len, offset, out.length)) return false;
    if (!read_u32(data, len, offset, out.router_id)) return false;
    if (!read_u16(data, len, offset, out.checksum)) return false;

    if (out.version != OSPF_VERSION) return false;
    if (out.length > MAX_PACKET_SIZE) return false;
    if (len < out.length) return false;

    uint16_t computed = compute_checksum(data, out.length, CHECKSUM_OFFSET);
    if (out.checksum != computed) {
        return false;
    }
    return true;
}

bool serialize_common_header(const CommonHeader& hdr, std::vector<uint8_t>& out) {
    if (hdr.version != OSPF_VERSION) return false;
    if (hdr.length > MAX_PACKET_SIZE) return false;

    write_u8(out, hdr.version);
    write_u8(out, hdr.type);
    write_u16(out, hdr.length);
    write_u32(out, hdr.router_id);
    write_u16(out, hdr.checksum);
    return true;
}

namespace {

void finalize_checksum(std::vector<uint8_t>& out, size_t packet_start) {
    if (packet_start + COMMON_HEADER_SIZE > out.size()) return;
    uint16_t cksum = compute_checksum(out.data() + packet_start,
                                       out.size() - packet_start,
                                       CHECKSUM_OFFSET);
    out[packet_start + CHECKSUM_OFFSET] = static_cast<uint8_t>((cksum >> 8) & 0xFF);
    out[packet_start + CHECKSUM_OFFSET + 1] = static_cast<uint8_t>(cksum & 0xFF);
}

} // namespace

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
    hdr.checksum = 0;
    if (hdr.length > MAX_PACKET_SIZE) return false;

    size_t start = out.size();
    if (!serialize_common_header(hdr, out)) return false;
    write_u16(out, pkt.hello_interval);
    write_u16(out, pkt.dead_interval);
    for (uint32_t id : pkt.neighbors) {
        write_u32(out, id);
    }
    finalize_checksum(out, start);
    return true;
}

namespace {

bool parse_lsa_header(const uint8_t* data, size_t len, size_t& offset, LsaHeader& out) {
    if (offset + LSA_HEADER_SIZE > len) return false;

    if (!read_u8(data, len, offset, out.ls_type)) return false;
    if (!read_u32(data, len, offset, out.link_state_id)) return false;
    if (!read_u32(data, len, offset, out.advertising_router)) return false;
    if (!read_i32(data, len, offset, out.sequence_number)) return false;
    if (!read_u16(data, len, offset, out.ls_age)) return false;

    // Skip the one-byte padding used to keep the header 16-byte aligned.
    ++offset;
    return true;
}

void serialize_lsa_header(const LsaHeader& hdr, std::vector<uint8_t>& out) {
    write_u8(out, hdr.ls_type);
    write_u32(out, hdr.link_state_id);
    write_u32(out, hdr.advertising_router);
    write_i32(out, hdr.sequence_number);
    write_u16(out, hdr.ls_age);
    write_u8(out, 0); // padding
}

bool parse_link_entry(const uint8_t* data, size_t len, size_t& offset, LinkEntry& out) {
    if (offset + LINK_ENTRY_SIZE > len) return false;
    if (!read_u32(data, len, offset, out.neighbor_id)) return false;
    if (!read_u16(data, len, offset, out.cost)) return false;
    return true;
}

void serialize_link_entry(const LinkEntry& link, std::vector<uint8_t>& out) {
    write_u32(out, link.neighbor_id);
    write_u16(out, link.cost);
}

} // namespace

bool parse_lsu(const uint8_t* data, size_t len, LsuPacket& out) {
    if (!parse_common_header(data, len, out.common)) return false;
    if (out.common.type != PACKET_TYPE_LSU) return false;
    if (out.common.length < COMMON_HEADER_SIZE + sizeof(uint16_t)) return false;

    size_t offset = COMMON_HEADER_SIZE;
    uint16_t lsa_count = 0;
    if (!read_u16(data, len, offset, lsa_count)) return false;

    out.lsas.clear();
    out.lsas.reserve(lsa_count);

    for (uint16_t i = 0; i < lsa_count; ++i) {
        Lsa lsa{};
        if (!parse_lsa_header(data, len, offset, lsa.header)) return false;

        uint16_t link_count = 0;
        if (!read_u16(data, len, offset, link_count)) return false;

        lsa.links.reserve(link_count);
        for (uint16_t j = 0; j < link_count; ++j) {
            LinkEntry link{};
            if (!parse_link_entry(data, len, offset, link)) return false;
            lsa.links.push_back(link);
        }
        out.lsas.push_back(std::move(lsa));
    }

    return offset == out.common.length;
}

bool serialize_lsu(const LsuPacket& pkt, std::vector<uint8_t>& out) {
    CommonHeader hdr = pkt.common;
    hdr.type = PACKET_TYPE_LSU;

    size_t body_size = sizeof(uint16_t);
    for (const auto& lsa : pkt.lsas) {
        body_size += LSA_HEADER_SIZE + sizeof(uint16_t) + lsa.links.size() * LINK_ENTRY_SIZE;
    }
    hdr.length = static_cast<uint16_t>(COMMON_HEADER_SIZE + body_size);
    hdr.checksum = 0;
    if (hdr.length > MAX_PACKET_SIZE) return false;

    size_t start = out.size();
    if (!serialize_common_header(hdr, out)) return false;
    write_u16(out, static_cast<uint16_t>(pkt.lsas.size()));

    for (const auto& lsa : pkt.lsas) {
        serialize_lsa_header(lsa.header, out);
        write_u16(out, static_cast<uint16_t>(lsa.links.size()));
        for (const auto& link : lsa.links) {
            serialize_link_entry(link, out);
        }
    }
    finalize_checksum(out, start);
    return true;
}

bool parse_lsack(const uint8_t* data, size_t len, LsAckPacket& out) {
    if (!parse_common_header(data, len, out.common)) return false;
    if (out.common.type != PACKET_TYPE_LSACK) return false;
    if (out.common.length < COMMON_HEADER_SIZE + sizeof(uint16_t)) return false;

    size_t offset = COMMON_HEADER_SIZE;
    uint16_t header_count = 0;
    if (!read_u16(data, len, offset, header_count)) return false;

    if (out.common.length != COMMON_HEADER_SIZE + sizeof(uint16_t) + header_count * LSA_HEADER_SIZE) {
        return false;
    }

    out.lsa_headers.clear();
    out.lsa_headers.reserve(header_count);
    for (uint16_t i = 0; i < header_count; ++i) {
        LsaHeader h{};
        if (!parse_lsa_header(data, len, offset, h)) return false;
        out.lsa_headers.push_back(h);
    }

    return offset == out.common.length;
}

bool serialize_lsack(const LsAckPacket& pkt, std::vector<uint8_t>& out) {
    CommonHeader hdr = pkt.common;
    hdr.type = PACKET_TYPE_LSACK;
    hdr.length = static_cast<uint16_t>(COMMON_HEADER_SIZE + sizeof(uint16_t) +
                                       pkt.lsa_headers.size() * LSA_HEADER_SIZE);
    hdr.checksum = 0;
    if (hdr.length > MAX_PACKET_SIZE) return false;

    size_t start = out.size();
    if (!serialize_common_header(hdr, out)) return false;
    write_u16(out, static_cast<uint16_t>(pkt.lsa_headers.size()));
    for (const auto& h : pkt.lsa_headers) {
        serialize_lsa_header(h, out);
    }
    finalize_checksum(out, start);
    return true;
}

} // namespace ospfd
