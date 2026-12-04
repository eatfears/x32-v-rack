#pragma once
#include "physical_audio.h"
#include <chrono>

class Monitor {
public:
    PhysicalAudio physical;
    unsigned activeRate() const { return streamRate; }
    std::array<std::wstring, 2> bufferReadout();
    x32::AudioLoadReading loadReading() const {
        return physical.active() ? physical.loadReading() : simulatedLoad.read();
    }
    void start(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view);
    void stop();
    void setPlayer(x32::UsbPlaybackFeed* value) { physical.setPlayer(value); player = value; }
    void setRecorder(x32::UsbRecordFeed* value) { physical.setRecorder(value); recorder = value; }
    bool active() const { return runningWithoutDevice || physical.active(); }
    bool metering() const { return active() || cardClock; }
    void fill(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view, x32::RtaTap remote = {});
    x32::Stereo peak() const { return physical.active() ? physical.peak() : levels.main; }
    float socketPeak(int port) { return physical.active() ? physical.socketPeak(port) : levels.sockets[port]; }
    x32::MeterLevels meters(x32::Spectrum& spectrum) {
        if (physical.active()) return physical.meters(spectrum);
        spectrum.updateFrom(analyzer.spectrum());
        return levels.meters;
    }
    ~Monitor() { stop(); }
private:
    x32::UsbPlaybackFeed* player{};
    x32::UsbRecordFeed* recorder{};
    unsigned streamRate = 0;
    x32::AudioLoadMeter simulatedLoad;
    bool runningWithoutDevice = false;
    bool cardClock = false;
    UsbCard::StreamReading usbReading{};
    std::chrono::steady_clock::time_point startTime{};
    std::size_t position = 0;
    x32::PortLevels levels{};
    x32::ProcessingHistory history;
    x32::Analyzer analyzer, remoteAnalyzer;
};
