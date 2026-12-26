#include "ospfd/timer.h"

namespace ospfd {

bool TimerCompare::operator()(const Timer& a, const Timer& b) const {
    // Earlier expiry = higher priority in std::priority_queue (max-heap by default).
    return a.expiry > b.expiry;
}

uint64_t TimerHeap::schedule(Timer timer) {
    timer.cookie = next_cookie_++;
    heap_.push(std::move(timer));
    return timer.cookie;
}

void TimerHeap::cancel(uint64_t cookie) {
    cancelled_.insert(cookie);
}

bool TimerHeap::next_due(std::chrono::steady_clock::time_point now, Timer& out) {
    while (!heap_.empty() && heap_.top().expiry <= now) {
        Timer t = heap_.top();
        heap_.pop();
        if (cancelled_.find(t.cookie) != cancelled_.end()) {
            cancelled_.erase(t.cookie);
            continue;
        }
        out = std::move(t);
        return true;
    }
    return false;
}

std::chrono::steady_clock::time_point TimerHeap::earliest() const {
    // Find the earliest non-cancelled timer. We cannot remove cancelled timers
    // from a const view, so we return the earliest scheduled expiry; cancelled
    // timers are skipped when next_due is called.
    if (heap_.empty()) {
        return std::chrono::steady_clock::time_point::max();
    }
    return heap_.top().expiry;
}

} // namespace ospfd
