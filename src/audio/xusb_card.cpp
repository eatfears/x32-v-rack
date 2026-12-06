#include "xusb_card.h"
#include <stdexcept>
void UsbCard::disconnect() {
    if (connected.exchange(false)) {
        xusb::Lock lock(bus.mutex);
        bus.stopStream();
        bus.data->consolePid = 0;
    }
#ifdef _WIN32
    if (owner) { CloseHandle(owner); owner = nullptr; }
#else
    if (owner >= 0) {
        close(owner);
        owner = -1;
    }
#endif
}
void UsbCard::configure(bool online, const x32::Mixer &mix) {
    if (!online) {
        disconnect();
        return;
    }
#ifdef _WIN32
    if (!owner) {
        HANDLE claim = CreateEventW(nullptr, TRUE, FALSE, xusb::ownerName);
        if (!claim || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (claim) CloseHandle(claim);
            throw std::runtime_error("Another console instance is using the virtual X-USB.");
        }
        if (!bus.open(true)) {
            CloseHandle(claim);
            throw std::runtime_error("Could not open the virtual X-USB cable.");
        }
        owner = claim;
    }
#else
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
            throw std::runtime_error("Could not open virtual X-USB. " + bus.lastError);
        }
        owner = claim;
    }
#endif
    xusb::Lock lock(bus.mutex);
    if (!lock.held)
        throw std::runtime_error("Could not lock virtual X-USB.");
    auto &s = *bus.data;
    auto count = x32::Mixer::usbChannels[mix.cardMode];
    if (connected && s.inputs == count[0] && s.outputs == count[1] && s.rate == mix.rate())
        return;
    s.recoverUsers(xusb::processAlive);
    s.consolePid = GetCurrentProcessId();
    s.inputs = count[0];
    s.outputs = count[1];
    s.rate = mix.rate();
    bus.startStream(false);
    connected = true;
}
UsbCard::StreamReading UsbCard::stream(bool tryOnly) {
    if (!connected)
        return {};
    xusb::Lock lock(bus.mutex, tryOnly);
    if (!lock.held) return {0, 0, 0, 0, 0, true};
    if (!connected || !bus.data->streaming)
        return {};
#ifdef _WIN32
    // The marker belongs to the DAW process and disappears even if it crashes.
    HANDLE client = OpenEventW(SYNCHRONIZE, FALSE, xusb::clientName);
    if (!client) { bus.stopStream(); return {}; }
    CloseHandle(client);
#endif
    const auto& s = *bus.data;
    return {s.rate, s.hostFrames, s.playback.available(), s.record.available(), s.pending(), false,
            publishedGeneration == s.generation ? publishedResyncs.load() : 0,
            s.playback.missing.load(), s.record.missing.load()};
}
bool UsbCard::receive(x32::CardPlanes &planes, unsigned frames) {
    receivedBlock = false;
    if (!connected)
        return false;
    xusb::Planes dst{};
    for (unsigned i = 0; i < dst.size(); ++i)
        dst[i] = planes[i].data();
    xusb::Shared::Access access(*bus.data);
    if (!access.held) {
        for (auto p : dst) std::fill_n(p, frames, 0.f);
        return true;
    }
    if (!connected) return false;
    receivedGeneration = bus.data->generation;
    if (bus.data->streaming) {
        receivedBlock = true;
        auto& s = *bus.data;
        timeline.receive(s, dst, frames);
        publishedResyncs = timeline.resyncCount(receivedGeneration);
        publishedGeneration = receivedGeneration;
    } else {
        timeline.reset();
        for (auto p : dst) std::fill_n(p, frames, 0.f);
    }
    return true;
}
void UsbCard::send(const x32::CardPlanes &planes, unsigned frames) {
    if (!connected || !receivedBlock)
        return;
    receivedBlock = false;
    std::array<const float*, xusb::channels> src{};
    for (unsigned i = 0; i < src.size(); ++i)
        src[i] = planes[i].data();
    xusb::Shared::Access access(*bus.data);
    if (access.held && connected && bus.data->streaming && receivedGeneration == bus.data->generation)
        timeline.send(*bus.data, src, frames);
}
