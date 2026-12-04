#include "monitor.h"
#include "platform/native.h"
#include <cwchar>

std::array<std::wstring, 2> Monitor::bufferReadout() {
    std::array<std::wstring, 2> rows{L"Main: offline", L"X-USB: offline"};
    wchar_t text[128]{};
    if (physical.active() && streamRate) {
        const auto frames = physical.bufferFrames();
        const auto latency = physical.latencyMs();
        if (latency > 0)
            std::swprintf(text, 128, L"Main: %u smp  |  driver %.2f ms", frames, latency);
        else
            std::swprintf(text, 128, L"Main: %u smp  |  block %.2f ms", frames, 1000. * frames / streamRate);
        rows[0] = text;
    }
    const auto usb = physical.active() ? physical.card.stream() : usbReading;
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
        }
    }
    return rows;
}

void Monitor::start(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view) {
    streamRate = mixer.rate();
    if (physical.setup.connected()) {
        physical.start(mixer, inputs, selected, view);
        return;
    }
    history.reset();
    analyzer.configure(mixer.rate());
    position = 0;
    startTime = std::chrono::steady_clock::now();
    runningWithoutDevice = true;
}

void Monitor::stop() {
    physical.stop();
    analyzer.stop();
    remoteAnalyzer.stop();
    runningWithoutDevice = false;
    cardClock = false;
    usbReading = {};
    simulatedLoad.reset();
    levels = {};
}

void Monitor::fill(const x32::Mixer& mixer, const x32::Inputs& inputs, int selected, x32::RtaView view, x32::RtaTap remote) {
    if (physical.active()) {
        physical.selectMeters(selected,x32::analysisTap(mixer,selected,view),remote);
        physical.checkStream();
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    usbReading = physical.card.stream();
    const auto queued = usbReading.playback;
    bool daw = usbReading.rate != 0;
    if (cardClock != daw) {
        cardClock = daw;
        position = 0;
        startTime = now;
        history.reset();
        if (daw) analyzer.configure(mixer.rate());
        else levels = {};
    }
    if (!runningWithoutDevice && !daw) return;
    const std::chrono::duration<double> elapsed = now - startTime;
    // After a UI stall, render only the latest meter interval.
    const auto end = daw ? position + queued : static_cast<std::size_t>(elapsed.count() * mixer.rate());
    if (end <= position) return;
    // Recording needs every sample, including the intervals between UI calls.
    const auto frames = daw ? queued : static_cast<unsigned>(std::min<std::size_t>(end - position, recorder ? mixer.rate() * 2 : mixer.rate() / 10));
    if (recorder && end - position > frames)
        throw std::runtime_error("Recording interrupted. The emulator could not process audio in time.");
    if (end - position > frames) history.reset();
    const auto start = x32::AudioLoadMeter::Clock::now();
    levels = x32::renderPorts(physical.setup.cables, mixer, inputs, selected, end - frames,
                              nullptr, nullptr, 0, frames, nullptr, &history, nullptr, &analyzer,
                              x32::analysisTap(mixer,selected,view), &remoteAnalyzer, remote, recorder, player, &physical.card);
    position = end;
    simulatedLoad.record(frames, start, x32::AudioLoadMeter::Clock::now(), mixer.rate());
}
