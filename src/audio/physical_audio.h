#pragma once
#include "port_setup.h"
#include "xusb_card.h"
#include "audio_load.h"
#include "channel_names.h"
#include <RtAudio.h>
#include <atomic>
#include <memory>
#include <mutex>

class PhysicalAudio {
  public:
    UsbCard card;
    PortSetup setup;
    std::vector<AudioDevice>& devices(bool asio);
    static void resolveDevices(PortSetup& config, const std::vector<AudioDevice>& devices);
    void preloadDevices(HWND owner);
    void invalidateDevices() { devicesStale.fill(true); }
    x32::MeterLevels meters(x32::Spectrum& spectrum);
    void start(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view);
    void stop();
    ~PhysicalAudio() { stop(); }
    bool active() const { return stream != nullptr; }
    void checkStream();
    void setPlayer(x32::UsbPlaybackFeed* value) {
        std::lock_guard<std::mutex> guard(clipMutex);
        player = value;
    }
    void setRecorder(x32::UsbRecordFeed* value) {
        std::lock_guard<std::mutex> guard(clipMutex);
        recorder = value;
    }
    void updateMix(const x32::Mixer& mixer);
    void selectMeters(int selected, x32::RtaTap tap, x32::RtaTap remote);
    void unplug(int port);
    x32::Stereo peak() const { return {left.load(), right.load()}; }
    x32::AudioLoadReading loadReading() const { return loadMeter.read(); }
    unsigned bufferFrames() const { return streamFrames; }
    double latencyMs() const { return streamLatencyMs; }
    float socketPeak(int port) {
        float peak = peaks[port].exchange(-1.f, std::memory_order_relaxed);
        if (peak >= 0.f) lastSocketPeaks[port] = peak;
        return lastSocketPeaks[port];
    }

  private:
    x32::AudioLoadMeter loadMeter;
    std::array<std::unique_ptr<RtAudio>, 2> drivers;
    std::array<std::vector<AudioDevice>, 2> deviceLists;
    std::array<bool, 2> devicesStale{true, true};
    RtAudio* stream{};
    unsigned streamFrames{};
    double streamLatencyMs{};
    std::atomic<bool> failed{false};
    x32::UsbPlaybackFeed* player{};
    x32::UsbRecordFeed* recorder{};
    std::mutex mixerMutex, clipMutex, meterMutex;
    x32::MeterLevels meterLevels{};
    x32::ProcessingHistory history;
    std::unique_ptr<x32::PortTransition> transition;
    struct MeterSelection {
        int channel{};
        x32::RtaTap tap, remote;
    } pendingMeters, activeMeters;
    x32::Spectrum publishedSpectrum;
    x32::Analyzer analyzer, remoteAnalyzer;
    const x32::Inputs* sources{};
    x32::LiveMix mix;
    unsigned outputChannels{};
    std::size_t position{};
    std::atomic<float> left{0}, right{0};
    std::array<std::atomic<float>, x32::socketCount> peaks{};
    std::array<float, x32::socketCount> lastSocketPeaks{};
    static int callback(void*, void*, unsigned, double, RtAudioStreamStatus, void*);
    void process(float* output, const float* input, unsigned frames);
};
