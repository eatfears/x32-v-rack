#include "audio/xusb_card.h"
#include <signal.h>
#include <stdexcept>
void UsbCard::disconnect() {
    if (connected.exchange(false)) {
        xusb::Lock lock(bus.mutex);
        bus.data->consolePid = 0;
        bus.data->streaming = false;
        ++bus.data->generation;
    }
    if (owner >= 0) {
        close(owner);
        owner = -1;
    }
}
void UsbCard::configure(bool online, const x32::Mixer &mix) {
    if (!online) {
        disconnect();
        return;
    }
    if (owner < 0) {
        auto overridePath = std::getenv("X32_XUSB_BUS_PATH");
        std::string path = std::string(overridePath ? overridePath : xusb::sharedName) + ".console";
        int claim = open(path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW, 0666);
        struct stat info{};
        if (claim < 0 || fstat(claim, &info) || !S_ISREG(info.st_mode) || info.st_nlink != 1 ||
            flock(claim, LOCK_EX | LOCK_NB)) {
            if (claim >= 0)
                close(claim);
            throw std::runtime_error(
                "Another console instance is using virtual X-USB, or its lock is unavailable.");
        }
        fchmod(claim, 0666);
        if (!bus.open(true)) {
            close(claim);
            throw std::runtime_error("Could not open virtual X-USB.");
        }
        owner = claim;
    }
    xusb::Lock lock(bus.mutex);
    if (!lock.held)
        throw std::runtime_error("Could not lock virtual X-USB.");
    auto &s = *bus.data;
    auto count = x32::Mixer::usbChannels[mix.cardMode];
    if (connected && s.inputs == count[0] && s.outputs == count[1] && s.rate == mix.rate())
        return;
    s.consolePid = getpid();
    s.inputs = count[0];
    s.outputs = count[1];
    s.rate = mix.rate();
    ++s.generation;
    s.streaming = false;
    s.hostFrames = 0;
    s.playback.clear();
    s.record.clear();
    connected = true;
}
UsbCard::StreamReading UsbCard::stream() {
    if (!connected)
        return {};
    xusb::Lock lock(bus.mutex);
    if (!lock.held || !bus.data->streaming)
        return {};
    const auto& s = *bus.data;
    return {s.rate, s.hostFrames, s.playback.count, s.record.count};
}
bool UsbCard::receive(x32::CardPlanes &planes, unsigned frames) {
    if (!connected)
        return false;
    xusb::Planes dst{};
    for (unsigned i = 0; i < dst.size(); ++i)
        dst[i] = planes[i].data();
    xusb::Lock lock(bus.mutex);
    if (!lock.held)
        return false;
    receivedGeneration = bus.data->generation;
    if (bus.data->streaming)
        bus.data->playback.pop(dst, frames);
    else
        for (auto p : dst)
            std::fill_n(p, frames, 0.f);
    return true;
}
void UsbCard::send(const x32::CardPlanes &planes, unsigned frames) {
    if (!connected)
        return;
    std::array<const float *, xusb::channels> src{};
    for (unsigned i = 0; i < src.size(); ++i)
        src[i] = planes[i].data();
    xusb::Lock lock(bus.mutex);
    if (lock.held && bus.data->streaming && receivedGeneration == bus.data->generation)
        bus.data->record.push(src, frames);
}
