#include "ospfd/lsdb.h"

#include <limits>

namespace ospfd {

bool LsaKey::operator<(const LsaKey& other) const {
    if (ls_type != other.ls_type) return ls_type < other.ls_type;
    if (link_state_id != other.link_state_id) return link_state_id < other.link_state_id;
    return advertising_router < other.advertising_router;
}

bool Lsdb::install(Lsa lsa) {
    LsaKey key{lsa.header.ls_type, lsa.header.link_state_id, lsa.header.advertising_router};
    if (!is_newer(lsa)) {
        return false;
    }
    db_[key] = std::move(lsa);
    return true;
}

bool Lsdb::has(const LsaKey& key) const {
    return db_.find(key) != db_.end();
}

const Lsa* Lsdb::get(const LsaKey& key) const {
    auto it = db_.find(key);
    if (it == db_.end()) {
        return nullptr;
    }
    return &it->second;
}

void Lsdb::remove(const LsaKey& key) {
    db_.erase(key);
}

bool Lsdb::is_newer(const Lsa& candidate) const {
    LsaKey key{candidate.header.ls_type, candidate.header.link_state_id, candidate.header.advertising_router};
    auto it = db_.find(key);
    if (it == db_.end()) {
        return true;
    }

    const auto& stored = it->second.header;
    const int32_t cseq = candidate.header.sequence_number;
    const int32_t sseq = stored.sequence_number;

    if (cseq != sseq) {
        // RFC 2328 treats sequence numbers as signed; larger value is newer.
        return cseq > sseq;
    }

    const uint16_t cage = candidate.header.ls_age;
    const uint16_t sage = stored.ls_age;

    if (cage == sage) {
        return false;
    }

    // An LSA with MaxAge is less recent than one without, unless both are MaxAge.
    if (cage == std::numeric_limits<uint16_t>::max()) {
        return false;
    }
    if (sage == std::numeric_limits<uint16_t>::max()) {
        return true;
    }

    // Younger age is newer.
    return cage < sage;
}

void Lsdb::age_all(uint16_t seconds) {
    for (auto& pair : db_) {
        uint32_t new_age = static_cast<uint32_t>(pair.second.header.ls_age) + seconds;
        if (new_age > std::numeric_limits<uint16_t>::max()) {
            new_age = std::numeric_limits<uint16_t>::max();
        }
        pair.second.header.ls_age = static_cast<uint16_t>(new_age);
    }
}

void Lsdb::remove_max_aged(uint16_t max_age) {
    for (auto it = db_.begin(); it != db_.end(); ) {
        if (it->second.header.ls_age >= max_age) {
            it = db_.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<Lsa> Lsdb::all_lsas() const {
    std::vector<Lsa> result;
    result.reserve(db_.size());
    for (const auto& pair : db_) {
        result.push_back(pair.second);
    }
    return result;
}

} // namespace ospfd
