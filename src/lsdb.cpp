#include "ospfd/lsdb.h"

namespace ospfd {

bool LsaKey::operator<(const LsaKey& /*other*/) const {
    // TODO: lexicographic compare by (ls_type, link_state_id, advertising_router).
    return false;
}

void Lsdb::install(Lsa /*lsa*/) {
    // TODO: store keyed by LsaKey.
}

bool Lsdb::has(const LsaKey& /*key*/) const {
    // TODO: membership test.
    return false;
}

const Lsa* Lsdb::get(const LsaKey& /*key*/) const {
    // TODO: return pointer or nullptr.
    return nullptr;
}

bool Lsdb::is_newer(const Lsa& /*candidate*/) const {
    // TODO: compare sequence number, then age.
    return false;
}

void Lsdb::age_all(uint16_t /*seconds*/) {
    // TODO: increment ls_age on every stored LSA.
}

void Lsdb::remove_max_aged(uint16_t /*max_age*/) {
    // TODO: erase LSAs whose age >= max_age.
}

std::vector<Lsa> Lsdb::all_lsas() const {
    // TODO: copy all LSAs into a vector.
    return {};
}

} // namespace ospfd
