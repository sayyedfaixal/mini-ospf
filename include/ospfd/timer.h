#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <queue>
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

struct TimerCompare {
    bool operator()(const Timer& a, const Timer& b) const;
};

class TimerHeap {
public:
    void schedule(Timer timer);
    bool next_due(std::chrono::steady_clock::time_point now, Timer& out);
    std::chrono::steady_clock::time_point earliest() const;

private:
    std::priority_queue<Timer, std::vector<Timer>, TimerCompare> heap_;
};

} // namespace ospfd
