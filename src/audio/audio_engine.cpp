#include "audio_engine.h"
#include "platform/audio_thread.h"
#include <stdexcept>

void AudioEngine::prepare(const x32::Mixer& mixer, const x32::Inputs& inputs,
                          const x32::Connections& connections, unsigned channels,
                          int selected, x32::RtaView view, x32::CardPort* transport) {
    sources = &inputs;
    cables = pendingCables = connections;
    card = transport;
    outputChannels = channels;
    mix.reset(mixer);
    pendingMeters = activeMeters = {selected, x32::analysisTap(mixer, selected, view)};
    history.reset();
    analyzer.configure(mixer.rate());
    remoteAnalyzer.configure(mixer.rate());
    transition = std::make_unique<x32::PortTransition>();
    position = 0;
    renderFailed = stopWorker = false;
}
void AudioEngine::startInternal() {
    if (internalActive()) throw std::logic_error("Audio is already running.");
    audioThread = std::thread([this] {
        AudioThreadPriority priority;
        try {
            using Clock = std::chrono::steady_clock;
            const auto rate = mix.current().rate();
            auto epoch = Clock::now();
            std::size_t clockFrames = 0;
            while (!stopWorker.load()) {
                // The console clock never waits for a DAW or a transport lock.
                auto deadline = epoch + std::chrono::nanoseconds(clockFrames * 1000000000ull / rate);
                const auto now = Clock::now();
                if (now >= deadline) {
                    if (now - deadline > std::chrono::milliseconds(100)) {
                        if (recorder.load()) throw std::runtime_error("Internal audio clock overrun.");
                        epoch = now;
                        clockFrames = 0;
                        history.reset();
                    }
                    process(nullptr, nullptr, 128);
                    if (renderFailed) break;
                    clockFrames += 128;
                } else {
                    std::unique_lock<std::mutex> guard(wakeMutex);
                    wake.wait_until(guard, deadline, [this] { return stopWorker.load(); });
                }
            }
        } catch (...) {
            renderFailed = true;
        }
    });
}
void AudioEngine::stop() {
    stopWorker = true;
    wake.notify_all();
    if (audioThread.joinable()) audioThread.join();
    loadMeter.reset();
    transition.reset();
    meterLevels = {};
    analyzer.stop();
    remoteAnalyzer.stop();
    publishedSpectrum = {};
    for (auto& peak : peaks) peak.store(0);
    lastSocketPeaks.fill(0.f);
    left = right = 0;
}
void AudioEngine::setPlayer(x32::UsbPlaybackFeed* value) {
    player.store(value);
    // New readers see the replacement. Wait only on the control thread until
    // every callback that could still hold the old feed has returned.
    while (feedReaders.load()) std::this_thread::yield();
}
void AudioEngine::setRecorder(x32::UsbRecordFeed* value) {
    recorder.store(value);
    while (feedReaders.load()) std::this_thread::yield();
}
float AudioEngine::socketPeak(int port) {
    float value = peaks[port].exchange(-1.f, std::memory_order_relaxed);
    if (value >= 0.f) lastSocketPeaks[port] = value;
    return lastSocketPeaks[port];
}
x32::MeterLevels AudioEngine::meters(x32::Spectrum& spectrum) {
    std::lock_guard<std::mutex> guard(meterMutex);
    spectrum.updateFrom(publishedSpectrum);
    return meterLevels;
}
void AudioEngine::updateMix(const x32::Mixer& mixer) {
    std::lock_guard<std::mutex> guard(mixerMutex);
    mix.update(mixer);
}
void AudioEngine::selectMeters(int selected, x32::RtaTap tap, x32::RtaTap remote) {
    std::lock_guard<std::mutex> guard(mixerMutex);
    pendingMeters = {selected,tap,remote};
}
void AudioEngine::updateConnections(const x32::Connections& value) {
    std::lock_guard<std::mutex> guard(mixerMutex);
    pendingCables = value;
}
void AudioEngine::unplug(int port) {
    std::lock_guard<std::mutex> guard(mixerMutex);
    if (port >= x32::xlrIn && port < x32::xlrOut && pendingCables.channel[port] >= 0) {
        peaks[port].store(0.f, std::memory_order_relaxed);
        lastSocketPeaks[port] = 0.f;
    }
    pendingCables.unplug(port);
}
void AudioEngine::process(float* output, const float* input, unsigned frames) noexcept {
    const auto start = x32::AudioLoadMeter::Clock::now();
    try {
        if (renderFailed) {
            if (output) std::fill_n(output, std::size_t(outputChannels) * frames, 0.f);
            return;
        }
        render(output, input, frames);
        loadMeter.record(frames, start, x32::AudioLoadMeter::Clock::now(), mix.current().rate());
    } catch (...) {
        renderFailed = true;
        if (output) std::fill_n(output, std::size_t(outputChannels) * frames, 0.f);
    }
}
void AudioEngine::render(float* output, const float* input, unsigned frames) {
    {
        std::unique_lock<std::mutex> guard(mixerMutex, std::try_to_lock);
        if (guard.owns_lock()) {
            activeMeters = pendingMeters;
            cables = pendingCables;
            mix.apply(position ? transition.get() : nullptr, history);
        }
    }
    struct FeedRead {
        std::atomic<unsigned>& readers;
        explicit FeedRead(std::atomic<unsigned>& n) : readers(n) { readers.fetch_add(1); }
        ~FeedRead() { readers.fetch_sub(1); }
    } feedRead(feedReaders);
    auto levels = x32::renderPorts(cables, mix.current(), *sources, activeMeters.channel, position, input, output,
                                   outputChannels, frames, nullptr, &history, transition.get(), &analyzer,
                                   activeMeters.tap, &remoteAnalyzer, activeMeters.remote, recorder.load(), player.load(), card);
    position += frames;
    // Keep transients from every audio block until the UI samples this port.
    for (int p = 0; p < x32::socketCount; ++p) {
        float pending = peaks[p].load(std::memory_order_relaxed);
        float peak = levels.sockets[p];
        while (peak > pending &&
               !peaks[p].compare_exchange_weak(pending, peak, std::memory_order_relaxed)) {}
    }
    std::unique_lock<std::mutex> meters(meterMutex, std::try_to_lock);
    if (meters.owns_lock()) {
        meterLevels = levels.meters;
        publishedSpectrum.updateFrom(analyzer.spectrum());
    }
    left = levels.main.left;
    right = levels.main.right;
}
