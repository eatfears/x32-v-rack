#pragma once
#include "clock_resampler.h"
#include <algorithm>
#include <atomic>
#include <thread>
#include <memory>
#include <stdexcept>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace xusb {
inline constexpr unsigned wireVersion = 4;
constexpr unsigned channels = 32, capacity = 8192;
using Planes = std::array<float*, channels>;

// One producer per direction; timestamp readers never consume the payload. Each slot publishes its
// absolute sample time. Atomic samples keep overwrite/read races well-defined;
// the sequence check rejects a torn frame without ever waiting for its writer.
struct TimedRing {
    static constexpr auto invalid = std::numeric_limits<std::int64_t>::min();
    std::atomic<std::int64_t> begin{0}, end{0}, deadline{invalid};
    std::atomic<std::uint64_t> missing{0};
    std::atomic<bool> primed{false};
    struct Slot {
        std::atomic<std::uint64_t> sequence{0};
        std::atomic<std::int64_t> time{invalid};
        std::array<std::atomic<float>, channels> samples{};
    };
    std::array<Slot, capacity> slots;
    static unsigned index(std::int64_t sample) { return std::uint64_t(sample) % capacity; }
    void clear() {
        begin = end = 0;
        deadline = invalid;
        missing = 0;
        primed = false;
        for (auto& slot : slots) { slot.time = invalid; slot.sequence = 0; }
    }
    static void advance(std::atomic<std::int64_t>& value, std::int64_t next) {
        auto old = value.load(std::memory_order_relaxed);
        while (old < next && !value.compare_exchange_weak(old, next, std::memory_order_relaxed)) {}
    }
    unsigned available() const {
        const auto last = end.load();
        const auto first = std::max(begin.load(), deadline.load());
        return unsigned(std::clamp<std::int64_t>(last - first, 0, capacity));
    }
    void discardBefore(std::int64_t sample) {
        advance(deadline, sample);
        advance(begin, std::min(end.load(), deadline.load()));
    }
    template<class Read> void writeAt(unsigned frames, std::int64_t sample, Read read) {
        const auto finish = sample + frames;
        const auto start = std::max({sample, deadline.load(), finish - capacity});
        if (start >= finish) return;
        const bool empty = end.load() == 0 && begin.load() == 0;
        if (empty) begin = start;
        else if (!available()) advance(begin, start);
        for (auto t = start; t < finish; ++t) {
            auto& slot = slots[index(t)];
            // A single producer owns this slot. If a reader sees any new payload,
            // the paired fences also make the odd sequence visible to validation.
            const auto sequence = slot.sequence.load(std::memory_order_relaxed);
            slot.sequence.store(sequence + 1, std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_release);
            slot.time.store(t, std::memory_order_relaxed);
            for (unsigned ch = 0; ch < channels; ++ch)
                slot.samples[ch].store(read(ch, unsigned(t - sample)), std::memory_order_relaxed);
            slot.sequence.store(sequence + 2, std::memory_order_release);
        }
        advance(end, finish);
        primed = true;
        advance(begin, finish - capacity);
    }
    bool frameAt(std::int64_t time, std::array<float, channels>& frame) const {
        if (time < end.load() - capacity) return false;
        const auto& slot = slots[index(time)];
        const auto sequence = slot.sequence.load(std::memory_order_acquire);
        if ((sequence & 1) || slot.time.load(std::memory_order_relaxed) != time) return false;
        for (unsigned ch = 0; ch < channels; ++ch) frame[ch] = slot.samples[ch].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        return slot.sequence.load(std::memory_order_relaxed) == sequence;
    }
    template<class Pointers> void pushAt(const Pointers& src, unsigned frames, std::int64_t sample) {
        writeAt(frames, sample, [&](unsigned ch, unsigned f) { return src[ch] ? src[ch][f] : 0.f; });
    }
    template<class Write> void readAt(unsigned frames, std::int64_t sample, Write write) {
        unsigned lost = 0;
        for (unsigned f = 0; f < frames; ++f) {
            std::array<float, channels> frame{};
            const auto time = sample + f;
            const bool valid = frameAt(time, frame);
            if (!valid && primed.load() && time >= begin.load()) ++lost;
            for (unsigned ch = 0; ch < channels; ++ch) write(ch, f, valid ? frame[ch] : 0.f);
        }
        missing.fetch_add(lost, std::memory_order_relaxed);
        discardBefore(sample + frames);
    }
    void popAt(const Planes& dst, unsigned frames, std::int64_t sample) {
        readAt(frames, sample, [&](unsigned ch, unsigned f, float value) { if (dst[ch]) dst[ch][f] = value; });
    }
};
static_assert(std::atomic<float>::is_always_lock_free && std::atomic<std::int64_t>::is_always_lock_free);
// Fixed console processing budget, represented by the same shift on the timeline
// and by the input latency reported to the host.
inline constexpr unsigned bridgeLatency = 512;
// Spend half the existing bridge budget buffering DAW output, leaving the
// other half to publish capture before its host deadline. No extra latency.
inline constexpr unsigned playbackBuffer = bridgeLatency / 2;
inline constexpr unsigned recoveryHeadroom = playbackBuffer + 2 * ClockResampler::radius;

struct Shared {
    std::atomic<std::uint32_t> consolePid{0};
    std::atomic<unsigned> generation{0}, inputs{0}, outputs{0}, rate{0};
    std::atomic<bool> streaming{false};
    std::atomic<std::uint16_t> hostFrames{0};
    std::atomic<std::uint64_t> users{0};
    std::atomic<std::uint32_t> hostPid{0};
    TimedRing playback, record;

    // Lower words count the two endpoints independently. Upper word names the
    // process doing a control transition, so a crashed endpoint cannot strand
    // the shared gate forever. Liveness checks run only on control threads.
    static constexpr std::uint64_t consoleUser = 1, hostUser = 1u << 16;
    static constexpr std::uint64_t consoleMask = 0xffff, hostMask = 0xffff0000;
    using Alive = bool (*)(std::uint32_t);
    struct Access {
        Shared& state;
        std::uint64_t increment;
        bool held;
        explicit Access(Shared& s, bool host = false) : state(s),
            increment(host ? hostUser : consoleUser), held(false) {
            auto n = s.users.load();
            while (!(n >> 32)) {
                if (s.users.compare_exchange_weak(n, n + increment)) { held = true; break; }
            }
        }
        ~Access() { if (held) state.users.fetch_sub(increment); }
        Access(const Access&) = delete;
    };
    void recoverUsers(Alive alive) {
        if (!alive) return;
        auto old = users.load();
        for (;;) {
            auto next = old;
            if ((old & consoleMask) && !alive(consolePid.load())) next &= ~consoleMask;
            if ((old & hostMask) && !alive(hostPid.load())) next &= ~hostMask;
            if ((old >> 32) && !alive(std::uint32_t(old >> 32))) next &= 0xffffffffull;
            if (next == old || users.compare_exchange_weak(old, next)) return;
        }
    }
    void enterControl(Alive alive, std::uint32_t pid) {
        std::uint64_t expected = 0;
        while (!users.compare_exchange_weak(expected, std::uint64_t(pid) << 32)) {
            recoverUsers(alive);
            expected = 0;
            std::this_thread::yield();
        }
    }
    void startStream(bool online, unsigned frames = 0, Alive alive = nullptr, std::uint32_t pid = 1) {
        enterControl(alive, pid);
        initializeStream(online, frames);
        users = 0;
    }
    bool tryStartStream(std::uint32_t pid = 1, const std::atomic<unsigned>* active = nullptr) {
        std::uint64_t expected = 0;
        if (!users.compare_exchange_strong(expected, std::uint64_t(pid) << 32)) return false;
        if (active && !active->load()) { users = 0; return false; }
        if (!streaming) initializeStream(true, 0);
        users = 0;
        return true;
    }
    void initializeStream(bool online, unsigned frames) {
        ++generation;
        playback.clear();
        record.clear();
        hostFrames = static_cast<std::uint16_t>(frames);
        streaming = online;
    }
    void stopStream(Alive alive = nullptr, std::uint32_t pid = 1) {
        enterControl(alive, pid);
        streaming = false;
        hostFrames = 0;
        ++generation;
        users = 0;
    }
    std::int64_t cursor() const {
        return playback.available() ? playback.begin.load() : std::max(playback.end.load(), playback.deadline.load());
    }
    unsigned pending() const {
        const auto next = cursor();
        const auto capture = record.deadline > next
            ? unsigned(std::min<std::int64_t>(record.deadline - next, capacity)) : 0u;
        return std::max(playback.available(), capture);
    }
    void expirePlayback() {
        if (record.deadline != std::numeric_limits<std::int64_t>::min())
            playback.discardBefore(record.deadline - bridgeLatency);
    }
    template<class Write> void readCapture(unsigned frames, std::int64_t sample, Write write) {
        record.readAt(frames, sample, write);
        expirePlayback();
    }
};
// Audio-owner state, never shared across processes. Clocked rendering reserves
// playback headroom within the bridge budget instead of reading future packets.
class ConsoleTimeline {
public:
    enum class ClockSource { device, system };
    void setClockSource(ClockSource source) {
        if (clockSource != source) {
            clockSource = source;
            reset();
        }
    }
    void reset() {
        ready = captureReady = false;
        syncJumps = 0;
        speed = previousSpeed = targetSpeed = 1.;
        observedPlayback = observedCapture = std::numeric_limits<std::int64_t>::min();
    }
    std::int64_t receive(Shared& state, const Planes& destination, unsigned frames) {
        state.expirePlayback();
        const bool continuing = ready && generation == state.generation;
        if (!continuing) {
            reset();
            // Stream creation can precede the first host callback by several
            // periods. Only USB waits for its epoch; the console DSP keeps running.
            if (clockSource == ClockSource::system && !state.playback.primed &&
                state.record.deadline == TimedRing::invalid) {
                for (auto plane : destination) if (plane) std::fill_n(plane, frames, 0.f);
                return 0;
            }
            next = double(state.cursor() - playbackBuffer);
        }
        auto sample = next;
        if (state.playback.available() && state.playback.begin > sample + capacity)
            sample = state.playback.begin - playbackBuffer;
        // A genuine missed deadline still loses audio. Ordinary clock drift is
        // corrected *before* this boundary, without dropping/repeating samples.
        if (sample < double(state.playback.deadline.load())) {
            // Recover inside the bridge budget, not on the missed deadline.
            // Otherwise a faster host forces another jump before clock control
            // can rebuild capture headroom. Reserve the capture interpolation
            // window too; its output trails the direct path by one radius.
            const double deadline = double(state.playback.deadline.load());
            sample = deadline + (continuing ? recoveryHeadroom : 0);
            // Do not recover past the audio already supplied by a just-in-time
            // host. Capture-only clients instead use their capture clock.
            if (state.playback.available())
                sample = std::max(deadline, std::min(sample, double(state.playback.end.load()) - frames));
        }
        if (sample != next) {
            if (continuing) ++syncJumps;
            captureReady = false;
            speed = 1.;
        }
        if (clockSource == ClockSource::device) adjustForDeviceClock(state, sample, frames);
        const auto windowBegin = std::int64_t(std::floor(sample)) - ClockResampler::radius;
        const auto windowEnd = std::int64_t(std::ceil(sample + frames * speed)) + ClockResampler::radius;
        if (windowEnd - windowBegin > capacity) throw std::length_error("X-USB render block exceeds transport capacity");
        for (auto t = windowBegin; t < windowEnd; ++t) {
            std::array<float, channels> frame{};
            const bool valid = state.playback.frameAt(t, frame);
            for (unsigned ch = 0; ch < channels; ++ch) {
                float value = valid ? frame[ch] : 0.f;
                (*playbackWindow)[TimedRing::index(t)][ch] = value;
            }
            if (!valid && state.playback.primed.load() && t >= std::int64_t(std::floor(sample)) &&
                t < std::int64_t(std::floor(sample + frames * speed)) && t >= state.playback.begin.load())
                state.playback.missing.fetch_add(1, std::memory_order_relaxed);
        }
        blockStart = sample;
        blockSpeed = speed;
        for (unsigned f = 0; f < frames; ++f) {
            const double position = sample + f * speed;
            const auto base = std::int64_t(std::floor(position));
            const double fraction = position - base;
            if (fraction == 0.) {
                for (unsigned ch = 0; ch < channels; ++ch)
                    if (destination[ch]) destination[ch][f] = playbackAt(ch, base);
            } else {
                const auto weights = ClockResampler::kernel(fraction);
                std::array<float, channels> frame{};
                for (int i = 0; i < ClockResampler::taps; ++i) {
                    const auto& tap = (*playbackWindow)[TimedRing::index(base + i - ClockResampler::radius + 1)];
                    for (unsigned ch = 0; ch < channels; ++ch) frame[ch] += weights[i] * tap[ch];
                }
                for (unsigned ch = 0; ch < channels; ++ch)
                    if (destination[ch]) destination[ch][f] = frame[ch];
            }
        }
        next = sample + frames * speed;
        state.playback.discardBefore(std::int64_t(std::floor(next)));
        generation = state.generation;
        ready = true;
        return std::int64_t(std::floor(sample));
    }
    std::uint64_t resyncCount(unsigned streamGeneration) const {
        return ready && generation == streamGeneration ? syncJumps : 0;
    }
    template<class Pointers> void send(Shared& state, const Pointers& source, unsigned frames) {
        if (!ready) return;
        if (!captureReady) {
            captureNext = std::int64_t(std::ceil(blockStart)) + bridgeLatency;
            previous.fill({});
        }
        // Inverse conversion keeps capture on the same host timeline as playback.
        // At unity integer phase, preserve the original bit-exact path and latency.
        const bool direct = blockSpeed == 1. && blockStart == std::floor(blockStart);
        const auto finish = std::int64_t(std::ceil(next - (direct ? 0 : ClockResampler::radius) * blockSpeed)) + bridgeLatency;
        const auto start = std::max(captureNext, state.record.deadline.load());
        if (finish > start) {
            int base = 0;
            int firstTap = 0, historyBegin = 0, currentBegin = 0, tapEnd = 0;
            bool integer = false;
            ClockResampler::Kernel weights{};
            state.record.writeAt(unsigned(finish - start), start, [&](unsigned ch, unsigned f) {
                if (!ch) {
                    const double host = double(start + f - bridgeLatency) - blockStart;
                    const double position = host / (host < 0 ? previousSpeed : blockSpeed);
                    base = int(std::floor(position));
                    integer = position == base;
                    if (!integer) {
                        weights = ClockResampler::kernel(position - base);
                        // Split history and current input once for all channels.
                        firstTap = base - ClockResampler::radius + 1;
                        historyBegin = std::clamp(-historySize - firstTap, 0, ClockResampler::taps);
                        currentBegin = std::clamp(-firstTap, 0, ClockResampler::taps);
                        tapEnd = std::clamp(int(frames) - firstTap, 0, ClockResampler::taps);
                    }
                }
                if (integer) {
                    if (base >= 0) return base < int(frames) && source[ch] ? source[ch][base] : 0.f;
                    return base >= -historySize ? previous[ch][historySize + base] : 0.f;
                }
                float value = 0;
                for (int i = historyBegin; i < currentBegin; ++i)
                    value += weights[i] * previous[ch][historySize + firstTap + i];
                if (source[ch]) {
                    for (int i = currentBegin; i < tapEnd; ++i)
                        value += weights[i] * source[ch][firstTap + i];
                }
                return value;
            });
        }
        for (unsigned ch = 0; ch < channels; ++ch) {
            for (int i = 0; i < historySize; ++i) {
                const int index = int(frames) - historySize + i;
                previous[ch][i] = index < 0 ? previous[ch][historySize + index] :
                    (source[ch] ? source[ch][index] : 0.f);
            }
        }
        captureNext = finish;
        previousSpeed = blockSpeed;
        captureReady = true;
    }
private:
    ClockSource clockSource = ClockSource::device;
    void adjustForDeviceClock(const Shared& state, double sample, unsigned frames) {
        // Observe queue depth only when the host advances, at the same phase of
        // its block cycle. Measuring every console block mistakes the host's
        // normal packet sawtooth for clock drift, especially at large buffers.
        double error = 0.;
        bool observation = false;
        const auto playbackEnd = state.playback.end.load();
        if (state.playback.available() && playbackEnd != observedPlayback) {
            const auto hostFrames = state.hostFrames.load();
            const auto advance = observedPlayback == TimedRing::invalid ? hostFrames : playbackEnd - observedPlayback;
            // A device wake can see several newly published host blocks. Discount
            // the extra burst from queue depth, bounded by the playback reserve.
            // A gap larger than the bridge budget belongs to deadline recovery.
            const auto expected = std::max<unsigned>(frames, hostFrames);
            const auto extra = advance > expected + bridgeLatency ? 0
                : std::clamp<std::int64_t>(advance - expected, 0, playbackBuffer);
            observedPlayback = playbackEnd;
            error = double(playbackEnd) - sample - hostFrames - extra - playbackBuffer;
            observation = true;
        } else if (observedPlayback == std::numeric_limits<std::int64_t>::min() &&
                   state.record.deadline != std::numeric_limits<std::int64_t>::min() &&
                   state.record.deadline != observedCapture) {
            if (observedCapture == std::numeric_limits<std::int64_t>::min())
                captureOffset = double(state.record.deadline.load()) - sample;
            observedCapture = state.record.deadline;
            error = double(state.record.deadline.load()) - sample - captureOffset;
            observation = true;
        }
        if (observation) {
            constexpr double deadband = playbackBuffer / 4;
            targetSpeed = error > deadband ? 1.002 : (error < -deadband ? .998 : 1.);
        }
        // Limit slew as well as ratio: callback jitter must not modulate pitch.
        const double slew = frames * 1e-7;
        speed += std::clamp(targetSpeed - speed, -slew, slew);
        // After a real stall there may be no interpolation headroom left.
        // Re-establish the direct timeline; clock control resumes once packets
        // again arrive before their capture deadline.
        if (state.record.deadline != std::numeric_limits<std::int64_t>::min() &&
            sample <= double(state.record.deadline - bridgeLatency) + ClockResampler::radius)
            speed = targetSpeed = 1.;
    }
    float playbackAt(unsigned ch, std::int64_t sample) const {
        return (*playbackWindow)[TimedRing::index(sample)][ch];
    }
    using PlaybackWindow = std::array<std::array<float, channels>, capacity>;
    std::unique_ptr<PlaybackWindow> playbackWindow = std::make_unique<PlaybackWindow>();
    static constexpr int historySize = 2 * ClockResampler::radius + 2;
    ClockResampler resampler;
    std::array<std::array<float, historySize>, channels> previous{};
    double next{}, blockStart{}, speed = 1., blockSpeed = 1., previousSpeed = 1., targetSpeed = 1., captureOffset{};
    std::int64_t observedPlayback = std::numeric_limits<std::int64_t>::min(),
                 observedCapture = std::numeric_limits<std::int64_t>::min();
    std::int64_t captureNext{};
    std::uint64_t syncJumps{};
    unsigned generation{};
    bool ready = false, captureReady = false;
};
static_assert(std::atomic<unsigned>::is_always_lock_free);
// Freeze this released ABI. Layout changes require a new wire version, shared
// object names and driver revision; never resize a possibly mapped old file.
static_assert(sizeof(Shared) == 2359416 && offsetof(Shared, consolePid) == 0 &&
              offsetof(Shared, generation) == 4 && offsetof(Shared, inputs) == 8 &&
              offsetof(Shared, outputs) == 12 && offsetof(Shared, rate) == 16 &&
              offsetof(Shared, streaming) == 20 && offsetof(Shared, hostFrames) == 22 &&
              offsetof(Shared, users) == 24 && offsetof(Shared, hostPid) == 32 &&
              offsetof(Shared, playback) == 40 && offsetof(Shared, record) == 1179728 &&
              offsetof(TimedRing, begin) == 0 && offsetof(TimedRing, end) == 8 &&
              offsetof(TimedRing, deadline) == 16 && offsetof(TimedRing, missing) == 24 &&
              offsetof(TimedRing, primed) == 32 && offsetof(TimedRing, slots) == 40 &&
              sizeof(TimedRing::Slot) == 144 && offsetof(TimedRing::Slot, sequence) == 0 &&
              offsetof(TimedRing::Slot, time) == 8 && offsetof(TimedRing::Slot, samples) == 16,
              "X-USB wire v4 layout changed: introduce a new wire version before shipping.");
}
