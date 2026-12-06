#pragma once
#include "port_setup.h"
#include "xusb_card.h"
#include "audio_engine.h"
#include "channel_names.h"
#include <RtAudio.h>
#include <memory>

// Device configuration and lifecycle belong to the UI thread. DSP and its
// internal clock live in AudioEngine, shared by every platform and adapter.
class PhysicalAudio {
public:
    UsbCard card;
    PortSetup setup;
    std::vector<AudioDevice>& devices(bool asio);
    std::vector<AudioDevice>* cachedDevices(bool asio);
    static void resolveDevices(PortSetup& config, const std::vector<AudioDevice>& devices);
    void invalidateDevices() { devicesStale.fill(true); }
    x32::MeterLevels meters(x32::Spectrum& spectrum) { return engine.meters(spectrum); }
    void start(const x32::Mixer&, const x32::Inputs&, int selected, x32::RtaView);
    void startInternal(const x32::Mixer&, const x32::Inputs&, int selected, x32::RtaView);
    void stop();
    ~PhysicalAudio() { stop(); }
    bool active() const { return stream != nullptr || engine.internalActive(); }
    bool hardwareActive() const { return stream != nullptr; }
    void checkStream();
    void setPlayer(x32::UsbPlaybackFeed* value) { engine.setPlayer(value); }
    void setRecorder(x32::UsbRecordFeed* value) { engine.setRecorder(value); }
    void updateMix(const x32::Mixer& mixer) { engine.updateMix(mixer); }
    void selectMeters(int selected, x32::RtaTap tap, x32::RtaTap remote) { engine.selectMeters(selected, tap, remote); }
    void unplug(int port);
    bool canUpdateConnections(const PortSetup&) const;
    void updateConnections() { engine.updateConnections(setup.cables); }
    x32::Stereo peak() const { return engine.peak(); }
    x32::AudioLoadReading loadReading() const { return engine.loadReading(); }
    std::uint64_t xruns() const { return deviceXruns.load(); }
    unsigned bufferFrames() const { return streamFrames; }
    double latencyMs() const { return streamLatencyMs; }
    float socketPeak(int port) { return engine.socketPeak(port); }
private:
    AudioEngine engine;
    std::array<std::unique_ptr<RtAudio>, 2> drivers;
    std::array<std::vector<AudioDevice>, 2> deviceLists;
    std::array<bool, 2> devicesStale{true, true};
    RtAudio* stream{};
    unsigned streamFrames{}, streamInputs{}, streamOutputs{};
    double streamLatencyMs{};
    std::atomic<bool> failed{false};
    std::atomic<std::uint64_t> deviceXruns{0};
    static int callback(void*, void*, unsigned, double, RtAudioStreamStatus, void*);
};
