#pragma once
#include "signal/ports.h"
#include "xusb_bus.h"
#include <atomic>

class UsbCard final : public x32::CardPort {
    xusb::Mapping bus;
#ifdef _WIN32
    HANDLE owner{};
#else
    int owner = -1;
#endif
    xusb::ConsoleTimeline timeline;
    std::atomic<bool> connected{false};
    unsigned receivedGeneration{};
    std::atomic<std::uint64_t> publishedResyncs{0};
    std::atomic<unsigned> publishedGeneration{0};
    bool receivedBlock{}; // Owned by the sole audio-rendering thread.
public:
    void setClockSource(xusb::ConsoleTimeline::ClockSource source) { timeline.setClockSource(source); }
    struct StreamReading {
        unsigned rate{}, hostFrames{}, playback{}, record{}, pending{};
        bool busy{};
        std::uint64_t resyncs{}, missingPlayback{}, missingCapture{};
    };
    ~UsbCard() { disconnect(); }
    void configure(bool online, const x32::Mixer&);
    void disconnect();
    bool active() const { return connected.load(); }
    StreamReading stream(bool tryOnly = false);
    bool receive(x32::CardPlanes&, unsigned frames) override;
    void send(const x32::CardPlanes&, unsigned frames) override;
};
