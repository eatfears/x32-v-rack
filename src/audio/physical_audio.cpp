#include "physical_audio.h"
#include <cmath>
#include <stdexcept>

std::vector<AudioDevice>& PhysicalAudio::devices(bool asio) {
    auto& list = deviceLists[asio];
    if (!devicesStale[asio]) return list;
    auto& d = drivers[asio];
    // Called on the UI thread, before opening a stream or after it has closed.
    d.reset();
#ifdef __APPLE__
    constexpr auto api = RtAudio::MACOSX_CORE;
#else
    auto api = asio ? RtAudio::WINDOWS_ASIO : RtAudio::WINDOWS_WASAPI;
#endif
    d = std::make_unique<RtAudio>(api,
                                  [this](RtAudioErrorType type, const std::string&) {
                                      if (type == RTAUDIO_DEVICE_DISCONNECT || type == RTAUDIO_SYSTEM_ERROR)
                                          failed.store(true);
                                  });
    std::vector<AudioDevice> available;
    for (auto id : d->getDeviceIds()) {
        auto info = d->getDeviceInfo(id);
#ifdef __APPLE__
        if (info.name != "X32 Rack Emulator: X-USB (Virtual)" && info.name != "X-USB (Virtual)")
#else
        if (!asio || info.name != "X-USB ASIO Driver (Virtual)")
#endif
            available.push_back({std::move(info)});
    }
    list = std::move(available);
    devicesStale[asio] = list.empty();
    return list;
}
void PhysicalAudio::resolveDevices(PortSetup& config, const std::vector<AudioDevice>& devices) {
    auto resolve = [&](const std::string& name, unsigned current, bool input) {
        unsigned match = 0;
        bool ambiguous = false;
        for (const auto& d : devices) {
            if (d.name != name || !(input ? d.inputChannels : d.outputChannels)) continue;
            if (d.ID == current) return current;
            ambiguous |= match != 0;
            match = d.ID;
        }
        return ambiguous ? 0u : match;
    };
    config.inputDevice = resolve(config.inputName, config.inputDevice, true);
    config.outputDevice = resolve(config.outputName, config.outputDevice, false);
}
void PhysicalAudio::preloadDevices(HWND owner) {
    if (active()) return;
    auto& available = devices(setup.asio);
    auto saved = setup;
    resolveDevices(saved, available);
    for (auto& device : available)
        if (device.ID == saved.inputDevice || device.ID == saved.outputDevice)
            device.channelNames(owner, saved.asio);
}
x32::MeterLevels PhysicalAudio::meters(x32::Spectrum& spectrum) {
    std::lock_guard<std::mutex> guard(meterMutex);
    spectrum.updateFrom(publishedSpectrum);
    return meterLevels;
}
void PhysicalAudio::start(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view) {
    resolveDevices(setup, devices(setup.asio));
    auto& api = *drivers[setup.asio];
    RtAudio::StreamParameters in{}, out{};
    in.deviceId = setup.inputDevice;
    out.deviceId = setup.outputDevice;
    for (int p = 0; p < x32::socketCount; ++p) {
        int first = setup.cables.channel[p];
        if (first < 0) continue;
        auto& param = x32::captureSocket(p) ? in : out;
        param.nChannels = std::max(param.nChannels, unsigned(first + x32::socketWidth(p)));
    }
    if ((in.nChannels && !in.deviceId) || (out.nChannels && !out.deviceId)) {
        invalidateDevices();
        throw std::runtime_error("Saved audio device unavailable. Check connections in F4.");
    }
    if ((in.nChannels && in.nChannels > api.getDeviceInfo(in.deviceId).inputChannels) ||
        (out.nChannels && out.nChannels > api.getDeviceInfo(out.deviceId).outputChannels))
        throw std::runtime_error("The selected audio device does not have the assigned channel.");
    sources = &inputs;
    mix.reset(mixer);
    pendingMeters = activeMeters = {selected, x32::analysisTap(mixer,selected,view)};
    history.reset();
    analyzer.configure(mixer.rate());
    remoteAnalyzer.configure(mixer.rate());
    if (out.nChannels) transition = std::make_unique<x32::PortTransition>();
    position = 0;
    failed = false;
    outputChannels = out.nChannels;
    unsigned frames = setup.frames;
    RtAudio::StreamOptions opts{};
    opts.flags = RTAUDIO_NONINTERLEAVED;
    stream = &api;
    if (api.openStream(out.nChannels ? &out : nullptr, in.nChannels ? &in : nullptr, RTAUDIO_FLOAT32,
                       mixer.rate(), &frames, callback, this, &opts) != RTAUDIO_NO_ERROR ||
        api.startStream() != RTAUDIO_NO_ERROR) {
        auto error = api.getErrorText();
        invalidateDevices();
        stop();
        throw std::runtime_error("Could not start audio at " + std::to_string(mixer.rate()) + " Hz. " + error);
    }
    streamFrames = frames;
    const long latency = api.getStreamLatency();
    streamLatencyMs = 1000. * latency / mixer.rate();
#ifdef _WIN32
    // This RtAudio WASAPI backend stores latency in 100 ns units instead of frames.
    if (!setup.asio) streamLatencyMs = latency / 10000.;
#endif
}
void PhysicalAudio::stop() {
    if (stream && stream->isStreamOpen()) stream->closeStream();
    stream = nullptr;
    streamFrames = 0;
    streamLatencyMs = 0;
    loadMeter.reset();
    transition.reset();
    meterLevels = {};
    analyzer.stop();
    publishedSpectrum = {};
    for (auto& peak : peaks)
        peak.store(0);
    lastSocketPeaks.fill(0.f);
    left = right = 0;
}
void PhysicalAudio::checkStream() {
    if (failed || !stream->isStreamRunning()) {
        invalidateDevices();
        stop();
        throw std::runtime_error("Audio stream stopped. Check the device connection.");
    }
}
void PhysicalAudio::updateMix(const x32::Mixer& mixer) {
    std::lock_guard<std::mutex> guard(mixerMutex);
    mix.update(mixer);
}
void PhysicalAudio::selectMeters(int selected, x32::RtaTap tap, x32::RtaTap remote) {
    std::lock_guard<std::mutex> guard(mixerMutex);
    pendingMeters = {selected,tap,remote};
}
void PhysicalAudio::unplug(int port) {
    std::lock_guard<std::mutex> guard(clipMutex);
    if (port >= x32::xlrIn && port < x32::xlrOut && setup.cables.channel[port] >= 0) {
        peaks[port].store(0.f, std::memory_order_relaxed);
        lastSocketPeaks[port] = 0.f;
    }
    setup.cables.unplug(port);
}
int PhysicalAudio::callback(void* out, void* in, unsigned count, double, RtAudioStreamStatus, void* self) {
    auto& audio = *static_cast<PhysicalAudio*>(self);
    const auto start = x32::AudioLoadMeter::Clock::now();
    audio.process(static_cast<float*>(out), static_cast<float*>(in), count);
    audio.loadMeter.record(count, start, x32::AudioLoadMeter::Clock::now(), audio.mix.current().rate());
    return 0;
}
void PhysicalAudio::process(float* output, const float* input, unsigned frames) {
    {
        std::unique_lock<std::mutex> guard(mixerMutex, std::try_to_lock);
        if (guard.owns_lock()) {
            activeMeters = pendingMeters;
            mix.apply(position ? transition.get() : nullptr, history);
        }
    }
    std::unique_lock<std::mutex> guard(clipMutex, std::try_to_lock);
    if (!guard.owns_lock()) {
        if (output) std::fill_n(output, std::size_t(outputChannels) * frames, 0.f);
        position += frames;
        return;
    }
    auto levels = x32::renderPorts(setup.cables, mix.current(), *sources, activeMeters.channel, position, input, output,
                                   outputChannels, frames, nullptr, &history, transition.get(), &analyzer,
                                   activeMeters.tap, &remoteAnalyzer, activeMeters.remote, recorder, player, &card);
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
