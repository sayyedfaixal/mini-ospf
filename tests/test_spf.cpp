#include "ospfd/spf.h"

#include <cassert>
#include <iostream>

using namespace ospfd;

static Lsa router_lsa(uint32_t id, const std::vector<std::pair<uint32_t, uint16_t>>& links) {
    Lsa lsa{};
    lsa.header.ls_type = LSA_TYPE_ROUTER;
    lsa.header.link_state_id = id;
    lsa.header.advertising_router = id;
    lsa.header.sequence_number = static_cast<int32_t>(0x80000001);
    lsa.header.ls_age = 0;
    for (const auto& [nbr, cost] : links) {
        lsa.links.push_back({nbr, cost});
    }
    return lsa;
}

static void test_spf_line() {
    std::vector<Lsa> lsdb = {
        router_lsa(0x01010101, {{0x02020202, 10}}),
        router_lsa(0x02020202, {{0x01010101, 10}, {0x03030303, 10}}),
        router_lsa(0x03030303, {{0x02020202, 10}}),
    };

    RoutingTable table = run_spf(0x01010101, lsdb);
    assert(table.size() == 2);
    assert(table.at(0x02020202).cost == 10);
    assert(table.at(0x03030303).cost == 20);
}

static void test_spf_triangle() {
    std::vector<Lsa> lsdb = {
        router_lsa(0x01010101, {{0x02020202, 10}, {0x03030303, 10}}),
        router_lsa(0x02020202, {{0x01010101, 10}, {0x03030303, 10}}),
        router_lsa(0x03030303, {{0x01010101, 10}, {0x02020202, 10}}),
    };

    RoutingTable table = run_spf(0x01010101, lsdb);
    assert(table.at(0x02020202).cost == 10);
    assert(table.at(0x03030303).cost == 10);
}

static void test_spf_asymmetric() {
    std::vector<Lsa> lsdb = {
        router_lsa(0x01010101, {{0x02020202, 5}}),
        router_lsa(0x02020202, {{0x01010101, 100}, {0x03030303, 5}}),
        router_lsa(0x03030303, {{0x02020202, 5}}),
    };

    RoutingTable table = run_spf(0x01010101, lsdb);
    assert(table.at(0x02020202).cost == 5);
    assert(table.at(0x03030303).cost == 10);
}

static void test_spf_ecmp() {
    // 1 --(10)--> 2 --(10)--> 4
    // 1 --(10)--> 3 --(10)--> 4
    std::vector<Lsa> lsdb = {
        router_lsa(0x01010101, {{0x02020202, 10}, {0x03030303, 10}}),
        router_lsa(0x02020202, {{0x01010101, 10}, {0x04040404, 10}}),
        router_lsa(0x03030303, {{0x01010101, 10}, {0x04040404, 10}}),
        router_lsa(0x04040404, {{0x02020202, 10}, {0x03030303, 10}}),
    };

    RoutingTable table = run_spf(0x01010101, lsdb);
    assert(table.at(0x04040404).cost == 20);
    assert(table.at(0x04040404).next_hops.size() == 2);
}

void test_spf() {
    std::cout << "  SPF... ";
    test_spf_line();
    test_spf_triangle();
    test_spf_asymmetric();
    test_spf_ecmp();
    std::cout << "OK\n";
}
