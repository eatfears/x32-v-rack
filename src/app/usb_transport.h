#pragma once
#include "media/usb_recorder.h"
#include "ui/rack.h"

// Control-thread owner. The audio adapter synchronously detaches a feed before seek or destruction.
class UsbTransport {
public:
    UsbTransport(Rack& panel, UsbFeedTarget& audio) : rack(panel), feeds(audio) {}
    ~UsbTransport();
    void apply(Rack::UsbAction action,const x32::Mixer&);
    bool tick(const x32::Mixer&);
    void stop();
private:
    Rack& rack;
    UsbFeedTarget& feeds;
    std::unique_ptr<UsbRecorder> recorder;
    std::unique_ptr<UsbPlayer> player;
    void play(const std::filesystem::path&,unsigned rate);
};
