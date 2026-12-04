#include "xusb_card.h"
#include <stdexcept>

void UsbCard::disconnect() {
    if (!connected.exchange(false)) return;
    xusb::Lock lock(bus.mutex);
    bus.data->consolePid = 0;
    bus.data->streaming = false;
    ++bus.data->generation;
    CloseHandle(owner);
    owner = nullptr;
}

void UsbCard::configure(bool online, const x32::Mixer& mix) {
    if (!online) { disconnect(); return; }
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
    auto& state = *bus.data;
    const auto& count = x32::Mixer::usbChannels[mix.cardMode];
    xusb::Lock lock(bus.mutex);
    if (connected && state.inputs == count[0] && state.outputs == count[1] && state.rate == mix.rate()) return;
    state.consolePid = GetCurrentProcessId();
    state.inputs = count[0]; state.outputs = count[1]; state.rate = mix.rate();
    ++state.generation;
    state.streaming = false;
    state.hostFrames = 0;
    state.playback.clear();
    state.record.clear();
    connected = true;
}

UsbCard::StreamReading UsbCard::stream() {
    if (!connected) return {};
    xusb::Lock lock(bus.mutex);
    if (!lock.held || !bus.data->streaming) return {};
    // The marker belongs to the DAW process and disappears even if it crashes.
    HANDLE client = OpenEventW(SYNCHRONIZE, FALSE, xusb::clientName);
    if (!client) { bus.data->streaming = false; bus.data->hostFrames = 0; return {}; }
    CloseHandle(client);
    const auto& s = *bus.data;
    return {s.rate, s.hostFrames, s.playback.count, s.record.count};
}

bool UsbCard::receive(x32::CardPlanes& planes, unsigned frames) {
    if (!connected) return false;
    xusb::Planes dst{};
    for (unsigned ch = 0; ch < dst.size(); ++ch) dst[ch] = planes[ch].data();
    xusb::Lock lock(bus.mutex);
    if (!connected) return false;
    receivedGeneration = bus.data->generation;
    if (bus.data->streaming) bus.data->playback.pop(dst, frames);
    else for (auto plane : dst) std::fill_n(plane, frames, 0.f);
    return true;
}

void UsbCard::send(const x32::CardPlanes& planes, unsigned frames) {
    if (!connected) return;
    std::array<const float*,xusb::channels> src{};
    for (unsigned ch = 0; ch < src.size(); ++ch) src[ch] = planes[ch].data();
    xusb::Lock lock(bus.mutex);
    if (connected && bus.data->streaming && bus.data->generation == receivedGeneration)
        bus.data->record.push(src, frames);
}
