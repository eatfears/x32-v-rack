#include "monitor.h"
#include "platform/native.h"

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
    unsigned queued{};
    bool daw = physical.card.stream(queued);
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
