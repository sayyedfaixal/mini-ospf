#include "ospfd/packet.h"

#include <cassert>
#include <iostream>
#include <vector>

using namespace ospfd;

static void test_hello_roundtrip() {
    HelloPacket pkt{};
    pkt.common.version = OSPF_VERSION;
    pkt.common.type = PACKET_TYPE_HELLO;
    pkt.common.router_id = 0x01010101;
    pkt.hello_interval = 2;
    pkt.dead_interval = 8;
    pkt.neighbors = {0x02020202, 0x03030303};

    std::vector<uint8_t> buf;
    assert(serialize_hello(pkt, buf));

    HelloPacket out{};
    assert(parse_hello(buf.data(), buf.size(), out));
    assert(out.common.version == OSPF_VERSION);
    assert(out.common.type == PACKET_TYPE_HELLO);
    assert(out.common.router_id == 0x01010101);
    assert(out.hello_interval == 2);
    assert(out.dead_interval == 8);
    assert(out.neighbors.size() == 2);
    assert(out.neighbors[0] == 0x02020202);
    assert(out.neighbors[1] == 0x03030303);
}

static void test_lsu_roundtrip() {
    LsuPacket pkt{};
    pkt.common.version = OSPF_VERSION;
    pkt.common.type = PACKET_TYPE_LSU;
    pkt.common.router_id = 0x01010101;

    Lsa lsa1{};
    lsa1.header.ls_type = LSA_TYPE_ROUTER;
    lsa1.header.link_state_id = 0x01010101;
    lsa1.header.advertising_router = 0x01010101;
    lsa1.header.sequence_number = static_cast<int32_t>(0x80000001);
    lsa1.header.ls_age = 0;
    lsa1.links.push_back({0x02020202, 10});
    lsa1.links.push_back({0x03030303, 20});

    Lsa lsa2{};
    lsa2.header.ls_type = LSA_TYPE_ROUTER;
    lsa2.header.link_state_id = 0x02020202;
    lsa2.header.advertising_router = 0x02020202;
    lsa2.header.sequence_number = static_cast<int32_t>(0x80000002);
    lsa2.header.ls_age = 5;
    lsa2.links.push_back({0x01010101, 10});

    pkt.lsas = {lsa1, lsa2};

    std::vector<uint8_t> buf;
    assert(serialize_lsu(pkt, buf));

    LsuPacket out{};
    assert(parse_lsu(buf.data(), buf.size(), out));
    assert(out.common.router_id == 0x01010101);
    assert(out.lsas.size() == 2);
    assert(out.lsas[0].header.advertising_router == 0x01010101);
    assert(out.lsas[0].links.size() == 2);
    assert(out.lsas[0].links[1].cost == 20);
    assert(out.lsas[1].header.sequence_number == static_cast<int32_t>(0x80000002));
}

static void test_lsack_roundtrip() {
    LsAckPacket pkt{};
    pkt.common.version = OSPF_VERSION;
    pkt.common.type = PACKET_TYPE_LSACK;
    pkt.common.router_id = 0x01010101;
    pkt.lsa_headers.push_back({LSA_TYPE_ROUTER, 0x01010101, 0x01010101, static_cast<int32_t>(0x80000001), 0});
    pkt.lsa_headers.push_back({LSA_TYPE_ROUTER, 0x02020202, 0x02020202, static_cast<int32_t>(0x80000003), 10});

    std::vector<uint8_t> buf;
    assert(serialize_lsack(pkt, buf));

    LsAckPacket out{};
    assert(parse_lsack(buf.data(), buf.size(), out));
    assert(out.lsa_headers.size() == 2);
    assert(out.lsa_headers[1].advertising_router == 0x02020202);
    assert(out.lsa_headers[1].ls_age == 10);
}

static void test_malformed() {
    uint8_t garbage[] = {0x01, 0x02, 0x00, 0x00};
    HelloPacket h{};
    assert(!parse_hello(garbage, sizeof(garbage), h));

    CommonHeader hdr{};
    assert(!parse_common_header(garbage, sizeof(garbage), hdr));
}

void test_packet() {
    std::cout << "  packet round-trip... ";
    test_hello_roundtrip();
    test_lsu_roundtrip();
    test_lsack_roundtrip();
    test_malformed();
    std::cout << "OK\n";
}
