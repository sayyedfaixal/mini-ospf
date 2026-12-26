#include "ospfd/lsdb.h"

#include <cassert>
#include <iostream>

using namespace ospfd;

static Lsa make_lsa(uint32_t seq, uint16_t age) {
    Lsa lsa{};
    lsa.header.ls_type = LSA_TYPE_ROUTER;
    lsa.header.link_state_id = 0x01010101;
    lsa.header.advertising_router = 0x01010101;
    lsa.header.sequence_number = static_cast<int32_t>(seq);
    lsa.header.ls_age = age;
    lsa.links.push_back({0x02020202, 10});
    return lsa;
}

static void test_install_and_lookup() {
    Lsdb db;
    Lsa lsa = make_lsa(0x80000001, 0);
    assert(db.install(lsa));
    assert(db.has({LSA_TYPE_ROUTER, 0x01010101, 0x01010101}));
    const Lsa* p = db.get({LSA_TYPE_ROUTER, 0x01010101, 0x01010101});
    assert(p != nullptr);
    assert(p->header.sequence_number == static_cast<int32_t>(0x80000001));
}

static void test_is_newer_sequence() {
    Lsdb db;
    db.install(make_lsa(0x80000001, 0));

    assert(db.is_newer(make_lsa(0x80000002, 0)));
    assert(!db.is_newer(make_lsa(static_cast<uint32_t>(0x80000001), 0)));
    assert(!db.is_newer(make_lsa(static_cast<uint32_t>(0x80000000), 0)));
}

static void test_is_newer_age() {
    Lsdb db;
    db.install(make_lsa(0x80000001, 100));

    // Same sequence, younger age is newer.
    assert(db.is_newer(make_lsa(0x80000001, 50)));
    // Same sequence, older age is not newer.
    assert(!db.is_newer(make_lsa(0x80000001, 200)));
}

static void test_max_age_logic() {
    Lsdb db;
    db.install(make_lsa(0x80000001, 100));

    // A non-MaxAge LSA is newer than a MaxAge LSA with the same sequence.
    assert(db.is_newer(make_lsa(0x80000001, 50)));
    assert(!db.is_newer(make_lsa(0x80000001, 0xFFFF)));
}

static void test_aging_and_purge() {
    Lsdb db;
    db.install(make_lsa(0x80000001, 0));
    db.age_all(10);
    const Lsa* p = db.get({LSA_TYPE_ROUTER, 0x01010101, 0x01010101});
    assert(p->header.ls_age == 10);

    db.age_all(3600);
    db.remove_max_aged(3600);
    assert(!db.has({LSA_TYPE_ROUTER, 0x01010101, 0x01010101}));
}

void test_lsdb() {
    std::cout << "  LSDB... ";
    test_install_and_lookup();
    test_is_newer_sequence();
    test_is_newer_age();
    test_max_age_logic();
    test_aging_and_purge();
    std::cout << "OK\n";
}
