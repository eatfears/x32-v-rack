#include "audio/xusb_transport.h"
#include "math_constants.h"
#include "sample_rate.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void testConcurrentRing() {
    auto ring = std::make_unique<xusb::TimedRing>();
    ring->clear();
    constexpr unsigned frames = 64, total = 262144;
    std::atomic<unsigned> published{0}, consumed{0};
    std::atomic<bool> corrupt{false};
    std::thread producer([&] {
        for (unsigned sample = 0; sample < total; sample += frames) {
            while (sample > consumed.load() + 1024) std::this_thread::yield();
            ring->writeAt(frames, sample, [&](unsigned ch, unsigned f) {
                return float((sample + f) * xusb::channels + ch + 1);
            });
            published = sample + frames;
        }
    });
    std::thread consumer([&] {
        for (unsigned sample = 0; sample < total; sample += frames) {
            while (published.load() < std::min(total, sample + 2 * frames)) std::this_thread::yield();
            ring->readAt(frames, sample, [&](unsigned ch, unsigned f, float value) {
                if (value != float((sample + f) * xusb::channels + ch + 1)) corrupt = true;
            });
            consumed = sample + frames;
        }
    });
    producer.join();
    consumer.join();
    require(!corrupt && ring->missing == 0, "concurrent producer and consumer preserve every channel and sample");
    // Force ring wraps during snapshots. A returned frame must be coherent even
    // if its slot is concurrently overwritten by an entirely different time.
    ring->clear();
    std::atomic<bool> finished{false};
    unsigned verified = 0;
    std::thread overwriter([&] {
        for (unsigned sample = 0; sample < total; sample += frames)
            ring->writeAt(frames, sample, [&](unsigned ch, unsigned f) {
                return float((sample + f) * xusb::channels + ch + 1);
            });
        finished = true;
    });
    while (!finished.load()) {
        const auto time = ring->end.load() - frames;
        std::array<float, xusb::channels> frame{};
        if (time >= 0 && ring->frameAt(time, frame)) {
            for (unsigned ch = 0; ch < xusb::channels; ++ch)
                if (frame[ch] != float(time * xusb::channels + ch + 1)) corrupt = true;
            ++verified;
        }
    }
    overwriter.join();
    require(!corrupt && verified > 0, "concurrent overwrite never returns torn multichannel audio");
}
void testLifecycleGate() {
    auto state = std::make_unique<xusb::Shared>();
    state->startStream(true, 64);
    {
        xusb::Shared::Access console(*state), host(*state, true);
        require(console.held && host.held, "both audio endpoints enter without taking the control mutex");
        require(!state->tryStartStream(), "a transition cannot reset live audio storage");
    }
    auto alive = +[](std::uint32_t pid) { return pid == 1; };
    state->consolePid = 2;
    state->hostPid = 1;
    state->users = xusb::Shared::consoleUser;
    state->startStream(true, 128, alive);
    require(state->users == 0 && state->hostFrames == 128, "a crashed console cannot strand stream startup");
    state->users = std::uint64_t(2) << 32;
    state->stopStream(alive);
    require(!state->streaming && state->users == 0, "a crashed control owner cannot strand stream shutdown");
}
void testRing() {
    auto ring = std::make_unique<xusb::TimedRing>();
    ring->clear();
    ring->readAt(64, 100, [](unsigned, unsigned, float value) {
        require(value == 0.f, "empty timeline reads silence");
    });
    ring->writeAt(64, 140, [](unsigned, unsigned f) { return float(f + 1); });
    ring->readAt(64, 140, [](unsigned, unsigned f, float value) {
        require(value == (f < 24 ? 0.f : float(f + 1)), "late writes cannot resurrect consumed silence");
    });
    require(ring->available() == 0, "partial late write leaves no backlog");
    ring->clear();
    ring->writeAt(64, 0, [](unsigned, unsigned) { return 1.f; });
    ring->writeAt(64, 128, [](unsigned, unsigned) { return 2.f; });
    ring->readAt(128, 64, [](unsigned, unsigned f, float value) {
        require(value == (f < 64 ? 0.f : 2.f), "timeline gaps remain silence without shifting following audio");
    });
    ring->clear();
    ring->writeAt(xusb::capacity + 512, -100, [](unsigned, unsigned f) { return float(f); });
    require(ring->available() == xusb::capacity, "timeline overflow is bounded");
    ring->readAt(xusb::capacity, 412, [](unsigned, unsigned f, float value) {
        require(value == float(f + 512), "wrapped timeline keeps newest audio at the original sample times");
    });
    ring->clear();
    ring->writeAt(64, 0, [](unsigned ch, unsigned f) { return float(ch + f + 1); });
    for (unsigned reader = 0; reader < 2; ++reader)
        ring->readAt(64, 0, [](unsigned ch, unsigned f, float value) {
            require(value == float(ch + f + 1), "repeated timestamp reads preserve the published audio");
        });
    require(ring->missing == 0, "repeated reads do not invent missing frames");
    ring.reset();
}
void testMissingAudioDiagnostics() {
    auto state = std::make_unique<xusb::Shared>();
    state->startStream(true, 64);
    xusb::ConsoleTimeline console;
    xusb::Planes planes{};
    state->playback.writeAt(64, 0, [](unsigned, unsigned) { return .5f; });
    for (unsigned block = 0; block < 6; ++block) console.receive(*state, planes, 64);
    require(state->playback.missing == 64, "an absent playback block counts missing sample frames");
    require(console.resyncCount(state->generation) == 0, "missing audio is observable even without a timeline jump");
    state->startStream(true, 64);
    require(state->playback.missing == 0 && state->record.missing == 0, "a new stream resets loss diagnostics");
}
void testResyncDiagnostics() {
    auto state = std::make_unique<xusb::Shared>();
    state->startStream(true, 64);
    xusb::ConsoleTimeline console;
    xusb::Planes planes{};
    state->playback.writeAt(64, 0, [](unsigned, unsigned) { return .5f; });
    for (unsigned i = 0; i < 5; ++i) console.receive(*state, planes, 64);
    require(console.resyncCount(state->generation) == 0, "initial synchronization and normal blocks are not resyncs");
    state->readCapture(64, 4096, [](unsigned, unsigned, float) {});
    console.receive(*state, planes, 64);
    require(console.resyncCount(state->generation) == 1, "missed capture deadline counts one forced resync");
    console.receive(*state, planes, 64);
    require(console.resyncCount(state->generation) == 1, "the next ordinary block does not repeat the warning");
    state->readCapture(64, 8192, [](unsigned, unsigned, float) {});
    console.receive(*state, planes, 64);
    require(console.resyncCount(state->generation) == 2, "separate timeline jumps accumulate");
    state->startStream(true, 64);
    require(console.resyncCount(state->generation) == 0, "a new DAW stream hides old counts before the renderer runs");
    console.receive(*state, planes, 64);
    require(console.resyncCount(state->generation) == 0, "the new stream starts with a clear counter");
    state->playback.writeAt(64, 20000, [](unsigned, unsigned) { return .5f; });
    console.receive(*state, planes, 64);
    require(console.resyncCount(state->generation) == 1, "playback recovery across a large gap is also a resync");
    console.reset();
    require(console.resyncCount(state->generation) == 0, "disconnect resets diagnostics");
}
void testConsoleClock(unsigned hostFrames, bool asio, unsigned phase) {
    auto state = std::make_unique<xusb::Shared>();
    state->startStream(true, hostFrames);
    xusb::ConsoleTimeline console;
    std::array<std::array<float, 128>, xusb::channels> memory;
    xusb::Planes planes{};
    for (unsigned ch = 0; ch < xusb::channels; ++ch) planes[ch] = memory[ch].data();
    const auto offset = asio ? hostFrames : 0;
    unsigned delivered = 0, missing = 0;
    for (unsigned tick = 0; tick < 2400; ++tick) {
        const auto now = std::int64_t(tick) * 64;
        // A temporary DAW stall must leave the console running on its own clock.
        const bool stalled = tick >= 600 && tick < 900;
        if (now % hostFrames == 0 && !stalled) {
            // Capture is a completed device block; output may be scheduled ahead.
            state->readCapture(hostFrames, now - hostFrames, [&](unsigned ch, unsigned f, float value) {
                if (ch) return;
                const auto source = now - hostFrames + f - xusb::bridgeLatency - offset;
                const auto resumed = (900 * 64 + hostFrames - 1) / hostFrames * hostFrames;
                // A finite interpolation kernel straddles the edges of a real
                // dropout; assess timestamp preservation away from those edges.
                if (source < 64 || (source >= 600*64 - 64 && source < resumed + 64)) return;
                if (std::abs(value) > 1e-10f) {
                    if (std::abs(value - float(source + 1)) >= .1f) {
                        std::fprintf(stderr, "clock host=%u asio=%d phase=%u tick=%u source=%lld value=%g\n", hostFrames, asio, phase, tick, (long long)source, value);
                        require(false, "clocked audio keeps its declared sample latency");
                    }
                    ++delivered;
                } else if (tick > 100 && tick < 590) ++missing;
            });
            state->playback.writeAt(hostFrames, now + offset, [&](unsigned, unsigned f) {
                return float(now + f + 1);
            });
        }
        if (tick % 2 == phase) {
            console.receive(*state, planes, 128);
            console.send(*state, planes, 128);
        }
    }
    if (delivered <= x32::sampleRate48k || missing) {
        std::fprintf(stderr, "clock host=%u asio=%d phase=%u delivered=%u missing=%u\n",
                     hostFrames, asio, phase, delivered, missing);
        require(false, "independent console and DAW block clocks do not produce periodic gaps");
    }
}
void testClockDrift(unsigned hostFrames, bool asio, double drift, bool playback = true, bool recover = false,
                    unsigned jitterStep = 7, unsigned deviceFrames = 64) {
    auto state = std::make_unique<xusb::Shared>();
    state->startStream(true, hostFrames);
    xusb::ConsoleTimeline console;
    std::array<std::array<float, 64>, xusb::channels> memory{};
    xusb::Planes planes{};
    for (unsigned ch = 0; ch < xusb::channels; ++ch) planes[ch] = memory[ch].data();
    constexpr double omega = x32::math::tau<double> * 1000 / x32::sampleRate48k;
    const auto offset = asio ? hostFrames : 0u;
    std::int64_t host = 0, rendered = 0;
    float previousPlayback = 0, previousCapture = 0;
    unsigned playbackChecked = 0, captureChecked = 0;
    double loopError = 0;
    // Twelve seconds at +/-1000 ppm moves more than two playback budgets.
    // An integer trim, repeat, FIFO, or uncorrected clock must fail this test.
    while (host < 12 * x32::sampleRate48k) {
        // All 64-frame DSP slices of one physical callback arrive together.
        const auto deviceTime = rendered / deviceFrames * deviceFrames;
        const auto jitter = (deviceTime / deviceFrames % 5) * jitterStep;
        if (double(host) <= deviceTime * (1. + drift) + jitter) {
            state->readCapture(hostFrames, host - hostFrames, [&](unsigned ch, unsigned f, float value) {
                if (host < x32::sampleRate48k) return;
                if (ch == 0 && playback) {
                    const double expected = std::sin((host - hostFrames + f - xusb::bridgeLatency - offset) * omega);
                    loopError = std::max(loopError, std::abs(value - expected));
                } else if (ch == 1) {
                    require(std::abs(value - .5f) < 1e-5f, "clock drift must not insert capture silence");
                } else if (ch == 2) {
                    if (captureChecked++) require(std::abs(value - previousCapture) < .14f,
                        "clock correction must not splice or repeat capture samples");
                    previousCapture = value;
                }
            });
            if (playback)
                state->playback.writeAt(hostFrames, host + offset, [&](unsigned ch, unsigned f) {
                    return ch == 0 ? float(std::sin((host + f) * omega)) : (ch == 1 ? .5f : 0.f);
                });
            host += hostFrames;
            if (host > x32::sampleRate48k && !recover)
                require(state->playback.available() <= hostFrames + xusb::bridgeLatency + deviceFrames &&
                        state->record.available() <= hostFrames + xusb::bridgeLatency + deviceFrames,
                        "queues stay bounded throughout steady playback and capture");
        } else {
            // One console stall must recover its headroom even with a faster
            // host; running along the missed deadline causes repeated resyncs.
            if (recover && rendered >= 24000 && rendered < 25024) {
                rendered += 64;
                continue;
            }
            console.receive(*state, planes, 64);
            for (unsigned f = 0; f < 64; ++f) {
                if (rendered > x32::sampleRate48k && playback) {
                    if (std::abs(memory[1][f] - .5f) >= 1e-5f) {
                        std::fprintf(stderr, "playback host=%u asio=%d ppm=%.0f frame=%lld f=%u value=%g ring=[%lld,%lld) deadline=%lld\n",
                            hostFrames, asio, drift * 1e6, (long long)rendered, f, memory[1][f],
                            (long long)state->playback.begin, (long long)state->playback.end, (long long)state->playback.deadline);
                        require(false, "clock drift must not insert playback silence");
                    }
                    if (playbackChecked++) require(std::abs(memory[0][f] - previousPlayback) < .14f,
                        "clock correction must not splice or repeat playback samples");
                    previousPlayback = memory[0][f];
                }
                if (!playback) memory[1][f] = .5f;
                memory[2][f] = float(std::sin((rendered + f) * omega));
            }
            console.send(*state, planes, 64);
            rendered += 64;
        }
    }
    if (loopError >= .001) {
        std::fprintf(stderr, "drift host=%u asio=%d ppm=%.0f loop error=%g\n", hostFrames, asio, drift * 1e6, loopError);
        require(false, "resampled loopback retains the host sample timeline");
    }
    require((!playback || playbackChecked > 400000) && captureChecked > 400000, "drift checks cover sustained streaming");
    require(state->playback.available() < hostFrames + xusb::bridgeLatency,
            "clock correction keeps the playback queue bounded");
    require(console.resyncCount(state->generation) == (recover ? 1u : 0u),
            "one stall recovers without repeated resyncs during subsequent clock drift");
}
void testSystemClock(unsigned frames) {
    auto state = std::make_unique<xusb::Shared>();
    state->startStream(true, frames);
    xusb::ConsoleTimeline console;
    console.setClockSource(xusb::ConsoleTimeline::ClockSource::system);
    std::array<float, 128> pcm{};
    xusb::Planes planes{};
    planes[0] = pcm.data();
    for (unsigned i = 0; i < 32; ++i) {
        console.receive(*state, planes, 128);
        console.send(*state, planes, 128);
    }
    require(!state->record.primed, "a delayed host startup cannot run ahead of USB sample zero");
    unsigned host = 0;
    for (unsigned now = 0; now < x32::sampleRate48k; now += 128) {
        // The two workers share one system clock, but the host occasionally
        // publishes a period late and catches up on the next wake.
        while (host <= now && (now % 1024 != 512 || host < now)) {
            state->readCapture(frames, std::int64_t(host) - frames, [&](unsigned ch, unsigned f, float value) {
                const int source = int(host + f) - 2 * int(frames) - int(xusb::bridgeLatency);
                if (!ch && source >= 0) require(value == float(source + 1), "system-clock loopback is sample-exact");
            });
            state->playback.writeAt(frames, std::int64_t(host) + frames,
                [&](unsigned ch, unsigned f) { return ch ? 0.f : float(host + f + 1); });
            host += frames;
        }
        console.receive(*state, planes, 128);
        console.send(*state, planes, 128);
    }
    require(!state->playback.missing && !state->record.missing && !console.resyncCount(state->generation),
            "system wake jitter within headroom causes no loss or timeline jumps");
}
// Exercise the shared transport with both HAL sample times and ASIO block times.
// A sample carries its source timestamp, so a delayed FIFO cannot pass the test.
void testTransport(unsigned frames, bool asio, bool catchUp) {
    auto state = std::make_unique<xusb::Shared>();
    state->playback.clear();
    state->record.clear();
    std::vector<float> memory(size_t(frames) * xusb::channels);
    xusb::Planes planes{};
    for (unsigned ch = 0; ch < xusb::channels; ++ch) planes[ch] = memory.data() + ch * frames;
    const auto offset = asio ? frames : 0u;
    const auto reported = xusb::bridgeLatency + 2 * offset;
    bool recovered = false;
    for (unsigned block = 0; block < 160; ++block) {
        const auto position = std::int64_t(block) * frames;
        bool audio = false;
        state->readCapture(frames, position - offset, [&](unsigned ch, unsigned f, float value) {
            if (!value) return;
            const auto source = position + f - reported;
            require(source >= 0 && value == float(source + 1 + ch), "capture agrees with reported round-trip latency");
            audio = true;
        });
        if (block > 100 && audio) recovered = true;
        state->playback.writeAt(frames, position + offset, [&](unsigned ch, unsigned f) {
            return float(position + f + 1 + ch);
        });
        // Stop the renderer long enough to overflow the old FIFO, keeping the DAW running.
        if (block >= 20 && block < 80) continue;
        unsigned budget = catchUp ? xusb::capacity : frames;
        while (budget && state->pending()) {
            const auto count = std::min({budget, state->pending(), frames});
            state->expirePlayback();
            const auto sample = state->cursor();
            state->playback.popAt(planes, count, sample);
            state->record.pushAt(planes, count, sample + xusb::bridgeLatency);
            budget -= count;
        }
        if (catchUp) require(state->playback.available() == 0, "worker drains playback after a pause");
        else require(state->playback.available() <= xusb::bridgeLatency + 2 * frames,
                     "equal producer and consumer rates cannot retain an unbounded stale backlog");
    }
    require(recovered, "fresh audio resumes after a stalled renderer");
    // Capture-only clients must schedule the same DSP even without playback packets.
    state->playback.clear();
    state->record.clear();
    state->readCapture(frames, 100000, [](unsigned, unsigned, float) {});
    require(state->pending() == xusb::bridgeLatency, "capture-only demand uses the bridge budget");
}
}
int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::strcmp(argv[1], "--concurrent") == 0) {
            testConcurrentRing();
            testLifecycleGate();
            return 0;
        }
        testRing();
        testResyncDiagnostics();
        testMissingAudioDiagnostics();
        for (auto frames : {64u, 128u, 256u, 512u, 1024u, 2048u}) testSystemClock(frames);
        for (auto frames : {64u, 128u, 256u, 512u, 1024u, 2048u})
            for (bool asio : {false, true})
                for (bool catchUp : {false, true}) testTransport(frames, asio, catchUp);
        for (auto frames : {64u, 128u, 256u, 512u, 1024u, 2048u})
            for (bool asio : {false, true})
                for (unsigned phase : {0u, 1u}) testConsoleClock(frames, asio, phase);
        for (auto frames : {64u, 256u, 2048u})
            for (bool asio : {false, true})
                for (double drift : {-.001, .001}) testClockDrift(frames, asio, drift);
        for (double drift : {-.001, .001}) testClockDrift(2048, false, drift, false);
        // Two 128-frame device callbacks can be serviced together while the
        // DAW keeps publishing separate blocks. Check signal and queue bounds.
        for (double drift : {-.0001, .0001}) testClockDrift(128, true, drift, true, false, 16, 256);
        for (auto frames : {64u, 128u})
            for (bool asio : {false, true})
                for (double drift : {-.001, .001}) testClockDrift(frames, asio, drift, true, false, 16, 128);
        for (bool asio : {false, true})
            for (double drift : {-.001, .001}) testClockDrift(128, asio, drift, true, false, 24);
        for (auto frames : {64u, 128u, 256u})
            for (bool asio : {false, true})
                for (double drift : {-.001, .001}) testClockDrift(frames, asio, drift, true, true);
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
