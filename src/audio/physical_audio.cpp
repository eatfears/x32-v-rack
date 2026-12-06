#include "physical_audio.h"
#include <stdexcept>

std::vector<AudioDevice>* PhysicalAudio::cachedDevices(bool asio) {
    if (!devicesStale[asio] || (stream && stream == drivers[asio].get())) return &deviceLists[asio];
    return nullptr;
}
std::vector<AudioDevice>& PhysicalAudio::devices(bool asio) {
    if (auto* cached = cachedDevices(asio)) return *cached;
    auto& list = deviceLists[asio];
    auto& d = drivers[asio];
    // Rebuild only an idle adapter; the active stream retains its driver and IDs.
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
    devicesStale[asio] = false;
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
void PhysicalAudio::start(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view) {
    if (active()) throw std::logic_error("Audio is already running.");
    resolveDevices(setup, devices(setup.asio));
    // ASIO channel-name discovery may instantiate the driver. Cache names before
    // opening its stream so the connection editor never probes a running driver.
    for (auto& device : deviceLists[setup.asio])
        if (device.ID == setup.inputDevice || device.ID == setup.outputDevice)
            device.channelNames(nullptr, setup.asio);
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
    const unsigned inputsAvailable = in.nChannels ? api.getDeviceInfo(in.deviceId).inputChannels : 0;
    const unsigned outputsAvailable = out.nChannels ? api.getDeviceInfo(out.deviceId).outputChannels : 0;
    if (in.nChannels > inputsAvailable || out.nChannels > outputsAvailable)
        throw std::runtime_error("The selected audio device does not have the assigned channel.");
    // Keep each active direction available for cable changes without reopening the device.
    in.nChannels = inputsAvailable;
    out.nChannels = outputsAvailable;
    card.setClockSource(xusb::ConsoleTimeline::ClockSource::device);
    engine.prepare(mixer, inputs, setup.cables, out.nChannels, selected, view, &card);
    streamInputs = in.nChannels;
    streamOutputs = out.nChannels;
    failed = false;
    deviceXruns = 0;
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
    streamFrames = streamInputs = streamOutputs = 0;
    streamLatencyMs = 0;
    engine.stop();
}
void PhysicalAudio::checkStream() {
    if (failed || engine.failed() || (stream && !stream->isStreamRunning())) {
        invalidateDevices();
        stop();
        throw std::runtime_error("Audio stream stopped. Check the device connection.");
    }
}
void PhysicalAudio::startInternal(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view) {
    if (active()) throw std::logic_error("Audio is already running.");
    card.setClockSource(xusb::ConsoleTimeline::ClockSource::system);
    engine.prepare(mixer, inputs, setup.cables, 0, selected, view, &card);
    failed = false;
    deviceXruns = 0;
    engine.startInternal();
}
void PhysicalAudio::unplug(int port) {
    engine.unplug(port);
    setup.cables.unplug(port);
}
int PhysicalAudio::callback(void* out, void* in, unsigned count, double, RtAudioStreamStatus status, void* self) {
    auto& audio = *static_cast<PhysicalAudio*>(self);
    if (status) audio.deviceXruns.fetch_add(1, std::memory_order_relaxed);
    audio.engine.process(static_cast<float*>(out), static_cast<float*>(in), count);
    return 0;
}

bool PhysicalAudio::canUpdateConnections(const PortSetup& next) const {
    if (!active() || next.asio != setup.asio || next.frames != setup.frames ||
        next.inputDevice != setup.inputDevice || next.outputDevice != setup.outputDevice)
        return false;
    for (int p = 0; p < x32::socketCount; ++p) {
        const auto channels = x32::captureSocket(p) ? streamInputs : streamOutputs;
        if (next.cables.channel[p] >= 0 && unsigned(next.cables.channel[p] + x32::socketWidth(p)) > channels) {
            return false;
        }
    }
    return true;
}
