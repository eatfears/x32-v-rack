#pragma once
#include "physical_audio.h"
#include "media/usb_recorder.h"
#include "xusb_driver_status.h"
#include <future>

class Monitor : public UsbFeedTarget {
public:
    PhysicalAudio physical;
    unsigned activeRate() const { return streamRate; }
    std::array<std::wstring, 4> bufferReadout();
    x32::AudioLoadReading loadReading() const { return physical.loadReading(); }
    void start(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view);
    void stop();
    void setPlayer(x32::UsbPlaybackFeed* value) override { physical.setPlayer(value); }
    void setRecorder(x32::UsbRecordFeed* value) override { physical.setRecorder(value); }
    bool active() const { return physical.active(); }
    bool metering() const { return active(); }
    void fill(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view, x32::RtaTap remote = {});
    x32::Stereo peak() const { return physical.peak(); }
    float socketPeak(int port) { return physical.socketPeak(port); }
    x32::MeterLevels meters(x32::Spectrum& spectrum) { return physical.meters(spectrum); }
    ~Monitor() { stop(); }
private:
    unsigned streamRate = 0;
    std::future<xusb::DriverStatus> driverProbe;
    std::chrono::steady_clock::time_point nextDriverProbe{};
    std::wstring driverNotice;
    void refreshDriverStatus();
};
