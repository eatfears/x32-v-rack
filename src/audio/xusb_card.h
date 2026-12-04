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
    std::atomic<bool> connected{false};
    unsigned receivedGeneration{};
public:
    struct StreamReading {
        unsigned rate{}, hostFrames{}, playback{}, record{};
    };
    ~UsbCard() { disconnect(); }
    void configure(bool online, const x32::Mixer&);
    void disconnect();
    bool active() const { return connected.load(); }
    StreamReading stream();
    bool receive(x32::CardPlanes&, unsigned frames) override;
    void send(const x32::CardPlanes&, unsigned frames) override;
};
