#include "audio_engine.h"
#include "signal/meter_ballistics.h"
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
        AudioThreadClock clock;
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
                    clock.waitUntil(deadline);
                }
            }
        } catch (...) {
            renderFailed = true;
        }
    });
}
void AudioEngine::stop() {
    stopWorker = true;
    if (audioThread.joinable()) audioThread.join();
    loadMeter.reset();
    transition.reset();
    meterLevels = {};
    analyzer.stop();
    remoteAnalyzer.stop();
    publishedSpectrum = {};
    for (auto& level : socketLevels) level.store(0.f, std::memory_order_relaxed);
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
    return socketLevels[port].load(std::memory_order_relaxed);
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
    if (port >= x32::xlrIn && port < x32::xlrOut && pendingCables.channel[port] >= 0)
        socketLevels[port].store(0.f, std::memory_order_relaxed);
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
    const float dtMs = 1000.f * frames / mix.current().rate();
    for (int p = 0; p < x32::socketCount; ++p)
        socketLevels[p].store(x32::meterEnvelope(socketLevels[p].load(std::memory_order_relaxed),
                                                 levels.sockets[p], dtMs), std::memory_order_relaxed);
    std::unique_lock<std::mutex> meters(meterMutex, std::try_to_lock);
    if (meters.owns_lock()) {
        publishMeters(levels.meters, dtMs);
        publishedSpectrum.updateFrom(analyzer.spectrum());
    }
    left = x32::meterEnvelope(left.load(std::memory_order_relaxed), levels.main.left, dtMs);
    right = x32::meterEnvelope(right.load(std::memory_order_relaxed), levels.main.right, dtMs);
}

void AudioEngine::publishMeters(const x32::MeterLevels& measured, float dtMs) {
    const x32::MeterLevels previous = meterLevels;
    meterLevels = measured;
    auto& state = meterLevels;
    for (int i = 0; i < x32::dcaStrip; ++i) {
        state.strips[i] = x32::meterEnvelope(previous.strips[i], measured.strips[i], dtMs);
        state.post[i] = x32::meterEnvelope(previous.post[i], measured.post[i], dtMs);
        for (int k = 0; k < x32::sendCount(i); ++k)
            state.sends[i][k] = x32::meterEnvelope(previous.sends[i][k], measured.sends[i][k], dtMs);
    }
    for (int i = 0; i < x32::patchCount; ++i)
        state.outputs[i] = x32::meterEnvelope(previous.outputs[i], measured.outputs[i], dtMs);
    for (int i = 0; i < x32::fxStrip; ++i)
        state.inputs[i] = x32::meterEnvelope(previous.inputs[i], measured.inputs[i], dtMs);
    for (int side = 0; side < 16; ++side) {
        for (int k = 0; k < 5; ++k)
            state.fxBands[side][k] = x32::meterEnvelope(previous.fxBands[side][k], measured.fxBands[side][k], dtMs);
        state.fxGainReduction[side] = x32::meterEnvelope(previous.fxGainReduction[side], measured.fxGainReduction[side], dtMs);
        state.fxInputs[side] = x32::meterEnvelope(previous.fxInputs[side], measured.fxInputs[side], dtMs);
        state.fxOutputs[side] = x32::meterEnvelope(previous.fxOutputs[side], measured.fxOutputs[side], dtMs);
    }
    for (int side = 0; side < 2; ++side) {
        state.usbRecord[side] = x32::meterEnvelope(previous.usbRecord[side], measured.usbRecord[side], dtMs);
        state.usbPlay[side] = x32::meterEnvelope(previous.usbPlay[side], measured.usbPlay[side], dtMs);
    }
    state.monitor.left = x32::meterEnvelope(previous.monitor.left, measured.monitor.left, dtMs);
    state.monitor.right = x32::meterEnvelope(previous.monitor.right, measured.monitor.right, dtMs);
    state.mono = x32::meterEnvelope(previous.mono, measured.mono, dtMs);
    state.oscillator = x32::meterEnvelope(previous.oscillator, measured.oscillator, dtMs);
    state.talkLevel = x32::meterEnvelope(previous.talkLevel, measured.talkLevel, dtMs);
}
