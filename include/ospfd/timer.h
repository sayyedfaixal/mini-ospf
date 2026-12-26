#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <queue>
#include <unordered_set>
#include <vector>

namespace ospfd {

enum class TimerType {
    Hello,
    Dead,
    LsaRefresh,
    LsaAge,
    Retransmit
};

struct Timer {
    std::chrono::steady_clock::time_point expiry;
    TimerType type;
    uint32_t neighbor_id; // meaningful for Dead and Retransmit timers.
    uint64_t cookie;
};

inline bool operator==(const Timer& a, const Timer& b) {
    return a.cookie == b.cookie;
}

struct TimerCompare {
    bool operator()(const Timer& a, const Timer& b) const;
};

class TimerHeap {
public:
    // Returns a cookie that can be used to cancel the timer before it fires.
    uint64_t schedule(Timer timer);
    void cancel(uint64_t cookie);

    bool next_due(std::chrono::steady_clock::time_point now, Timer& out);
    std::chrono::steady_clock::time_point earliest() const;

private:
    uint64_t next_cookie_ = 1;
    std::priority_queue<Timer, std::vector<Timer>, TimerCompare> heap_;
    std::unordered_set<uint64_t> cancelled_;
};

} // namespace ospfd
