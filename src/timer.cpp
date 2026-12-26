#include "ospfd/timer.h"

namespace ospfd {

bool TimerCompare::operator()(const Timer& a, const Timer& b) const {
    // Earlier expiry = higher priority in std::priority_queue (max-heap by default).
    return a.expiry > b.expiry;
}

void TimerHeap::schedule(Timer timer) {
    heap_.push(std::move(timer));
}

bool TimerHeap::next_due(std::chrono::steady_clock::time_point now, Timer& out) {
    if (heap_.empty() || heap_.top().expiry > now) {
        return false;
    }
    out = heap_.top();
    heap_.pop();
    return true;
}

std::chrono::steady_clock::time_point TimerHeap::earliest() const {
    if (heap_.empty()) {
        return std::chrono::steady_clock::time_point::max();
    }
    return heap_.top().expiry;
}

} // namespace ospfd
