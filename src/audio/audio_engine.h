#pragma once
#include "signal/ports.h"
#include "audio_load.h"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

// One rendering owner: a device callback or the internal clock, never both.
// Control and feed lifetime changes originate on the UI thread. Source storage
// remains immutable until the owner has stopped.
class AudioEngine {
public:
    ~AudioEngine() { stop(); }
    void prepare(const x32::Mixer&, const x32::Inputs&, const x32::Connections&,
                 unsigned outputChannels, int selected, x32::RtaView, x32::CardPort*);
    void startInternal();
    void stop(); // Call after the external device callback has stopped.
    bool internalActive() const { return audioThread.joinable(); }
    bool failed() const { return renderFailed.load(); }
    void process(float* output, const float* input, unsigned frames) noexcept;
    void updateMix(const x32::Mixer&);
    void selectMeters(int selected, x32::RtaTap, x32::RtaTap remote);
    void unplug(int port);
    void updateConnections(const x32::Connections&);
    void setPlayer(x32::UsbPlaybackFeed* value);
    void setRecorder(x32::UsbRecordFeed* value);
    x32::MeterLevels meters(x32::Spectrum&);
    x32::Stereo peak() const { return {left.load(), right.load()}; }
    x32::AudioLoadReading loadReading() const { return loadMeter.read(); }
    float socketPeak(int port);
private:
    x32::AudioLoadMeter loadMeter;
    std::atomic<x32::UsbPlaybackFeed*> player{nullptr};
    std::atomic<x32::UsbRecordFeed*> recorder{nullptr};
    std::atomic<unsigned> feedReaders{0};
    x32::CardPort* card{};
    x32::Connections cables, pendingCables;
    std::mutex mixerMutex, meterMutex;
    std::thread audioThread;
    std::mutex wakeMutex;
    std::condition_variable wake;
    std::atomic<bool> stopWorker{false}, renderFailed{false};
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
    void render(float*, const float*, unsigned);
};
