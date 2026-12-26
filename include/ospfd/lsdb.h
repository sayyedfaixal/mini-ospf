#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "ospfd/packet.h"

namespace ospfd {

struct LsaKey {
    uint8_t ls_type;
    uint32_t link_state_id;
    uint32_t advertising_router;

    bool operator<(const LsaKey& other) const;
};

class Lsdb {
public:
    // Returns true if the LSA was installed (it was newer than the stored copy,
    // or no copy existed).
    bool install(Lsa lsa);
    bool has(const LsaKey& key) const;
    const Lsa* get(const LsaKey& key) const;
    void remove(const LsaKey& key);

    // Returns true if candidate is newer than the stored copy (or no copy exists).
    bool is_newer(const Lsa& candidate) const;

    void age_all(uint16_t seconds);
    void remove_max_aged(uint16_t max_age);

    std::vector<Lsa> all_lsas() const;

private:
    std::map<LsaKey, Lsa> db_;
};

} // namespace ospfd
