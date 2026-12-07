#pragma once
#include "signal/mixer.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace x32 {
struct AudioLoadReading {
    std::uint8_t current{}, peak{};
};

class AudioLoadMeter {
public:
    using Clock = std::chrono::steady_clock;

    void record(unsigned frames, Clock::time_point start, Clock::time_point end, unsigned rate = sampleRate48k) {
        if (!frames) return;
        const double seconds = std::chrono::duration<double>(end - start).count();
        const auto percent = static_cast<std::uint8_t>(std::min(100., seconds * rate * 100 / frames));
        if (percent >= peak || end >= holdUntil) {
            peak = percent;
            holdUntil = end + std::chrono::seconds(1);
        }
        reading.store({percent, peak}, std::memory_order_relaxed);
    }

    AudioLoadReading read() const { return reading.load(std::memory_order_relaxed); }
    void reset() {
        peak = 0;
        holdUntil = {};
        reading.store({}, std::memory_order_relaxed);
    }

private:
    static_assert(std::atomic<AudioLoadReading>::is_always_lock_free);
    std::atomic<AudioLoadReading> reading{AudioLoadReading{}};
    std::uint8_t peak{};
    Clock::time_point holdUntil{};
};
}
