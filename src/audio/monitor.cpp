#include "monitor.h"
#include "platform/native.h"
#include <cwchar>

void Monitor::refreshDriverStatus() {
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    if (driverProbe.valid() && driverProbe.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try { driverNotice = xusb::driverWarning(driverProbe.get()); }
        catch (...) { driverNotice = L"X-USB: cannot check USB driver version"; }
    }
    if (!driverProbe.valid() && now >= nextDriverProbe) {
        nextDriverProbe = now + std::chrono::seconds(2);
        try { driverProbe = std::async(std::launch::async, xusb::probeDriverStatus); }
        catch (...) { driverNotice = L"X-USB: cannot check USB driver version"; }
    }
}

std::array<std::wstring, 4> Monitor::bufferReadout() {
    refreshDriverStatus();
    std::array<std::wstring, 4> rows{L"Main: offline", L"X-USB: offline", L"", driverNotice};
    wchar_t text[128]{};
    if (physical.active() && !physical.hardwareActive()) rows[0] = L"Main: internal audio thread";
    if (physical.hardwareActive() && streamRate) {
        const auto frames = physical.bufferFrames();
        const auto latency = physical.latencyMs();
        if (latency > 0)
            std::swprintf(text, 128, L"Main: %u smp  |  driver %.2f ms", frames, latency);
        else
            std::swprintf(text, 128, L"Main: %u smp  |  block %.2f ms", frames, 1000. * frames / streamRate);
        rows[0] = text;
        if (const auto xruns = physical.xruns()) rows[0] += L" | XRUN " + std::to_wstring(xruns);
    }
    const auto usb = physical.card.stream();
    if (physical.card.active()) {
        rows[1] = L"X-USB: idle";
        if (usb.rate) {
            if (usb.hostFrames)
                std::swprintf(text, 128, L"X-USB: %u smp (%.2f ms)", usb.hostFrames, 1000. * usb.hostFrames / usb.rate);
            else
                std::swprintf(text, 128, L"X-USB: -- smp");
            rows[1] = text;
            std::swprintf(text, 128, L"  |  queue in/out %.2f / %.2f ms",
                          1000. * usb.record / usb.rate, 1000. * usb.playback / usb.rate);
            rows[1] += text;
            if (usb.resyncs) {
                std::swprintf(text, 128, L"X-USB: RESYNC %llu", static_cast<unsigned long long>(usb.resyncs));
                rows[2] = text;
            }
            if (usb.missingPlayback || usb.missingCapture) {
                if (!rows[2].empty()) rows[2] += L" | ";
                rows[2] += L"X-USB: LOST out/in " + std::to_wstring(usb.missingPlayback) +
                    L"/" + std::to_wstring(usb.missingCapture) + L" smp";
            }
        }
    }
    return rows;
}

void Monitor::start(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view) {
    if (physical.setup.connected()) physical.start(mixer, inputs, selected, view);
    else physical.startInternal(mixer, inputs, selected, view);
    streamRate = mixer.rate();
}

void Monitor::stop() {
    physical.stop();
    streamRate = 0;
}

void Monitor::fill(const x32::Mixer& mixer, const x32::Inputs&, int selected, x32::RtaView view, x32::RtaTap remote) {
    if (!physical.active()) return;
    physical.updateMix(mixer);
    physical.selectMeters(selected, x32::analysisTap(mixer, selected, view), remote);
    physical.checkStream();
}
