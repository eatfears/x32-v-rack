#include "signal/mixer.h"
#include "signal/ports.h"
#include "media/wav.h"
#include "math_constants.h"
#include "effects/effect_signal.h"
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
bool near(float a, float b) { return std::abs(a - b) < 0.00001f; }

void levels() {
    x32::Fader f;
    check(f.db() == 0 && f.gain() == 1, "unity");
    for (auto [position, db] : std::array<std::pair<float, float>, 4>{{
             {0.0625f, -60.f}, {0.25f, -30.f}, {0.5f, -10.f}, {1.f, 10.f}}}) {
        f.setNormalized(position);
        check(std::abs(f.db() - db) <= 0.5f, "fader scale");
    }
    f.setStep(-1);
    check(f.gain() == 0 && std::isinf(f.db()), "fader silence");
}
void allChannels() {
    x32::Mixer mixer;
    x32::Inputs inputs;
    mixer.record.banks = {x32::Bank::card1, x32::Bank::card9, x32::Bank::card17, x32::Bank::card25};
    for (int ch = 0; ch < x32::channelCount; ++ch) {
        inputs.card[ch] = {float(ch + 1)};
        mixer.channels[ch].pan = ch % 2 ? 50 : -50;
    }
    x32::Stereo frame;
    inputs.render(mixer, 0, &frame, 1);
    check(frame.left == 256 && frame.right == 272, "32 channels, unclipped sum");
    mixer.channels[31].level.on = false;
    mixer.channels[0].mainLR = false;
    mixer.channels[15].level.fader.setStep(0);
    mixer.master.fader.setNormalized(0.5f);
    inputs.render(mixer, 0, &frame, 1);
    check(near(frame.left, 255 * mixer.master.gain()) &&
          near(frame.right, 224 * mixer.master.gain()), "channel and master levels");
    mixer.master.on = false;
    inputs.render(mixer, 0, &frame, 1);
    check(frame.left == 0 && frame.right == 0, "master mute");
}
void overlappingMuteGroups() {
    using namespace x32;
    Mixer mix;
    Inputs inputs;
    inputs.local[0] = {0.25f};
    inputs.local[1] = {0.5f};
    inputs.local[2] = {0.125f};
    mix.channel(0).pan = -50;
    mix.channel(0).processing.muteMask = 33;
    mix.channel(1).pan = 50;
    mix.channel(1).processing.muteMask = 32;
    mix.channel(2).pan = 50;
    mix.level(2).on = false;
    mix.channel(2).processing.muteMask = 33;
    auto listen = [&](unsigned groups, float left, float right) {
        mix.mutedGroups = groups;
        Stereo frame;
        inputs.render(mix, 0, &frame, 1);
        check(frame.left == left && frame.right == right, "overlapping group and local mutes on Main L/R");
    };
    listen(1, 0, 0.5f);
    listen(33, 0, 0);
    listen(32, 0, 0);
    listen(0, 0.25f, 0.5f);
}
void wavInputRouting() {
    using namespace x32;
    Inputs inputs;
    Mixer mixer;
    Connections cables;
    constexpr unsigned frames = 128;
    std::array<float, 2 * frames> device;
    auto render = [&] {
        device.fill(1);
        return renderPorts(cables, mixer, inputs, 0, 0, nullptr, device.data(), 2, frames);
    };
    auto empty = render();
    check(empty.selected == 0 && empty.main.left == 0 && empty.main.right == 0 &&
          inputs.local[0].empty() && inputs.card[0].empty(), "empty WAV inputs are silent");
    inputs.local[0].assign(frames, 0.25f);
    auto unplugged = render();
    check(unplugged.sockets[xlrIn] == .25f, "WAV input reaches its socket marker");
    check(unplugged.selected > 0 && unplugged.main.left > 0 &&
          unplugged.sockets[xlrOut + 6] == unplugged.main.left, "loaded clip reaches unplugged XLR OUT 7");
    check(std::all_of(device.begin(), device.end(), [](float v) { return v == 0; }),
          "unplugged outputs leave device silent");
    cables.channel[xlrOut + 6] = 1;
    render();
    for (unsigned i = 0; i < frames; ++i)
        check(device[i] == 0 && near(device[frames + i], inputs.local[0][i] * std::sqrt(0.5f)),
              "Local 1 through CH 01 and Main L to assigned device channel");
    mixer.channels[0].mainLR = false;
    auto unassigned = render();
    check(unassigned.selected > 0 && unassigned.main.left == 0 &&
          std::all_of(device.begin(), device.end(), [](float v) { return v == 0; }),
          "removing CH 01 from Main LR silences patched XLR output");
}
void physicalPorts() {
    using namespace x32;
    Connections pairs;
    for (int mic = xlrIn; mic < auxIn; ++mic) {
        const int first = xlrIn + (mic - xlrIn) / 2 * 2;
        pairs.assignPair(mic, 2, 4);
        check(pairs.channel[first] == 2 && pairs.channel[first + 1] == 3, "mic pair from either jack");
        pairs.assign(first + 1, -1);
        check(pairs.channel[first] == 2, "disconnecting one mic preserves its partner");
    }
    for (int first : {int(xlrOut) + 6, int(monitorL), int(auxOut) + 2, int(auxIn), int(rcaOut), int(rcaIn)}) {
        pairs.assignPair(first + 1, 1, 3);
        check(pairs.channel[first] == 1 && pairs.channel[first + 1] == 2, "pair order from second jack");
        pairs.assign(first, -1);
        check(pairs.channel[first + 1] == 2, "single jack remains independent");
    }
    pairs.assignPair(auxIn + 4, 0, 2);
    check(pairs.channel[auxIn + 4] < 0 && pairs.channel[auxIn + 5] < 0, "RCA conflict blocks entire TRS pair");
    pairs.assignPair(monitorR, 1, 2);
    check(pairs.channel[monitorL] < 0, "partial device pair rejected");
    check(jackPairFirst(talkback) < 0 && jackPairFirst(phones) < 0, "pair stays within jack bank");
    Connections patch;
    check(!patch.used(true) && !patch.used(false), "unplugged rack");
    patch.channel[phones] = 2;
    check(!patch.available(monitorR, 3, 5) && patch.available(monitorR, 4, 5), "stereo cable overlap");
    check(!patch.available(phones, 4, 5), "stereo pair boundary");
    patch.assign(monitorR, 3);
    check(patch.outputInUse(3, 1) && !patch.outputInUse(2, 1), "repatched output stays marked in use");
    check(patch.channel[phones] == -1 && patch.channel[monitorR] == 3, "mono takes right side of phones");
    patch.assign(p16Out, 2);
    patch.assign(p16Out + 1, 4);
    patch.assign(xlrIn, 3);
    patch.assign(phones, 2);
    check(patch.outputInUse(2, 2) && patch.outputInUse(1, 2), "current and overlapping phones pairs are in use");
    check(patch.channel[phones] == 2 && patch.channel[p16Out] == -1 && patch.channel[monitorR] == -1 &&
          patch.channel[p16Out + 1] == 4 && patch.channel[xlrIn] == 3, "phones takes only overlapping outputs");
    patch.assign(p16Out + 1, -1);
    patch.channel[xlrIn] = 1;
    patch.channel[talkback] = 0;
    patch.channel[monitorL] = 0;
    patch.channel[xlrOut + 7] = 1;
    patch.channel[auxOut] = 4;
    Mixer mixer;
    Inputs inputs;
    inputs.local[0] = {0.75f};
    mixer.record.banks[1] = Bank::local1;
    mixer.channels[0].pan = -50;
    mixer.channels[8].pan = 50;
    mixer.channels[8].level.on = false;
    constexpr int frames = 513;
    std::array<float, frames * 2> in{};
    std::array<float, frames * 6> out;
    out.fill(1);
    for (int i = 0; i < frames; ++i) {
        in[i] = -0.5f;
        in[frames+i] = float(i)/1024;
    }
    auto peaks = renderPorts(patch, mixer, inputs, 8, 0, in.data(), out.data(), 6, frames);
    for (int i = 0; i < frames; ++i)
        check(out[i] == in[frames+i] && out[2*frames+i] == out[i] && out[frames+i] == 0 &&
              out[3*frames+i] == 0 && out[4*frames+i] == 0 && out[5*frames+i] == 0, "planar patch");
    check(peaks.selected == 0.5f && peaks.sockets[talkback] == 0.5f, "pre-fader input meters");
    mixer.channels[0].level.on = false;
    mixer.channels[8].level.on = true;
    peaks = renderPorts(patch, mixer, inputs, 8, 0, in.data(), out.data(), 6, frames);
    check(peaks.main.right == 0.5f && out[2*frames-1] == 0.5f && out[4*frames-1] == 0.5f,
          "local port feeds independently routed channel");
    struct Recording : UsbRecordFeed {
        std::array<Stereo, frames> samples{};
        unsigned count = 0;
        void append(const float* left, const float* right, unsigned n) noexcept override {
            for (unsigned i = 0; i < n && count < samples.size(); ++i)
                samples[count++] = {left ? left[i] : 0, right ? right[i] : 0};
        }
    } recording;
    for (bool card : {false, true}) {
        mixer.usbRecordRoutes = {{{card ? usbCardOut1 : mainL}, {card ? usbCardOut1 : mainR}}};
        recording.count = 0;
        renderPorts(patch, mixer, inputs, 8, 0, in.data(), nullptr, 0, frames,
                    nullptr, nullptr, nullptr, nullptr, {}, nullptr, {}, &recording);
        check(recording.count == frames, "USB recorder receives each live frame across blocks");
        for (int i = 0; i < frames; ++i)
            check(recording.samples[i].left == (card ? in[frames+i] : 0.f) &&
                  recording.samples[i].right == in[frames+i], "USB recording follows live Main LR or Card Out 1");
    }
    mixer.usbRecordRoutes = {{{directOut,Tap::preEq},{mainL,Tap::postFader}}};
    mixer.usbTrimHalfDb[0] = -12;
    recording.count = 0;
    renderPorts(patch, mixer, inputs, 8, 0, in.data(), nullptr, 0, frames,
                nullptr, nullptr, nullptr, nullptr, {}, nullptr, {}, &recording);
    for (unsigned i=0; i<frames; ++i)
        check(near(recording.samples[i].left, in[frames+i]*std::pow(10.f,-6.f/20.f)) &&
              recording.samples[i].right==0.f, "USB channels have independent source, tap and trim");
    Connections multi;
    multi.channel.fill(3);
    multi.unplug(aesInB);
    for (int p=0; p<socketCount; ++p) {
        bool onB=(p>=aesInB && p<cardIn) || (p>=aesOutB && p<cardOut);
        check(multi.channel[p]==(onB ? -1 : 3), "unplug one AES50 cable in both directions");
    }
    multi.unplug(phones);
    check(multi.channel[phones]<0 && multi.channel[monitorR]==3, "phones detach independently");
    patch.unplug(xlrIn);
    peaks = renderPorts(patch, mixer, inputs, 8, 0, in.data(), nullptr, 0, frames);
    check(peaks.main.right == 0.75f && inputs.local[0][0] == 0.75f, "unplug restores clip");
    peaks = renderPorts({}, mixer, inputs, 8, 0, nullptr, nullptr, 0, frames);
    check(peaks.sockets[xlrOut + 7] == 0.75f && peaks.sockets[xlrOut + 6] == 0 &&
          peaks.sockets[phones] == 0.75f && peaks.sockets[cardOut] == 0.75f,
          "unplugged output meters follow routed audio without a device buffer");
}
void liveMixSelection() {
    using namespace x32;
    Mixer controls;
    LiveMix live;
    live.reset(controls);
    auto fade = std::make_unique<PortTransition>();
    ProcessingHistory history;
    controls.rta.eqPre = true;
    controls.rta.source = 5;
    controls.rta.visibility = 0;
    controls.rta.meterSpec = true;
    controls.channel(1).processing.bands[0].gain = 12;
    live.update(controls);
    live.apply(fade.get(),history);
    check(!fade->remaining, "RTA and bypassed EQ edits do not crossfade");
    check(analysisTap(controls,1,RtaView::eq)==RtaTap{1,true} &&
          analysisTap(controls,1,RtaView::meters)==RtaTap{3,false}, "meter selection independent of live mix");

    controls.channel(1).processing.eq = true;
    live.update(controls);
    live.apply(fade.get(),history);
    check(fade->remaining==PortTransition::duration && live.current().channel(1).processing.bands[0].gain==12,
          "enabling EQ fades to the latest EQ settings");
    controls.level(0).on = false;
    live.update(controls);
    live.apply(fade.get(),history);
    check(live.current().level(0).on, "audio edits wait while a fade is playing");
    controls.level(0).on = true;
    live.update(controls);
    fade->remaining = 0;
    live.apply(fade.get(),history);
    check(!fade->remaining, "undoing a queued audio edit cancels the next fade");

    controls.digital[0] = Bank::card1;
    live.update(controls);
    controls.rta.source = 1;
    live.update(controls);
    live.apply(fade.get(),history);
    check(fade->remaining==PortTransition::duration && live.current().digital[0]==Bank::card1,
          "display edits preserve pending routing changes");
    fade->remaining = 0;
    controls.level(0).fader.setStep(400);
    live.update(controls);
    live.apply(fade.get(),history);
    check(fade->remaining==PortTransition::duration, "fader edits still crossfade");
    fade->remaining = 0;
    controls.level(0).on = false;
    live.update(controls);
    live.apply(fade.get(),history);
    check(fade->remaining==PortTransition::duration, "mute edits still crossfade");
}
void liveMixChanges() {
    using namespace x32;
    Mixer mix;
    Inputs inputs;
    Connections cables;
    cables.channel[xlrIn] = 0;
    cables.channel[xlrOut + 6] = 0;
    cables.channel[phones] = 1;
    cables.channel[cardOut] = 3;
    cables.channel[xlrOut + 7] = 4;
    mix.setPan(0,-50);
    ProcessingHistory state;
    auto transition = std::make_unique<PortTransition>();
    std::size_t position = 0;
    std::array<float, 128> input;
    std::array<float, 5 * 128> out;
    auto render = [&](unsigned frames) {
        for (unsigned j = 0; j < frames; ++j)
            input[j] = 0.4f + 0.15f * std::sin(float(position + j) * 0.21f);
        renderPorts(cables, mix, inputs, 0, position, input.data(), out.data(), 5, frames,
                    nullptr, &state, transition.get());
        position += frames;
    };
    render(17);
    check(out[0] == input[0], "live startup at configured gain");
    Mixer previous = mix;
    mix.level(0).fader.setNormalized(0.5f);
    mix.setPan(0,50);
    mix.monitorLevel.setStep(0);
    mix.digital[0] = Bank::card9;
    transition->start(previous, mix, state);
    float lastGain = 1;
    for (unsigned n : {17u, 119u, 37u, 93u}) {
        render(n);
        for (unsigned j = 0; j < n; ++j) {
            float gain = out[j] / input[j];
            check(gain <= lastGain + 1e-6f && lastGain - gain < 0.007f,
                  "live level changes smoothly across callback boundaries");
            check(near(out[n+j], out[j]) && out[2*n+j] == 0 && near(out[3*n+j], out[j]),
                  "phones and raw card repatch follow the same transition");
            lastGain = gain;
        }
    }
    check(lastGain == 0 && !transition->remaining, "transition reaches exact silence");
    previous = mix;
    mix.monitorLevel = {};
    mix.level(0).on = false;
    transition->start(previous, mix, state);
    // На правом выходе проверяем фейдер, установленный во время первого перехода.
    render(blockSize);
    check(near(out[4*blockSize], input[0] * mix.level(0).fader.gain()) &&
          out[5*blockSize-1] > 0 && out[5*blockSize-1] < input[blockSize-1] * mix.level(0).fader.gain(),
          "mute fades from the current channel gain");
}

void digitalTransitions() {
    using namespace x32;
    struct Card : CardPort {
        std::vector<float> written;
        bool receive(CardPlanes& planes, unsigned frames) override {
            for (auto& plane : planes) std::fill_n(plane.begin(), frames, 0.f);
            return true;
        }
        void send(const CardPlanes& planes, unsigned frames) override {
            written.insert(written.end(), planes[0].begin(), planes[0].begin() + frames);
        }
    };
    struct Recording : UsbRecordFeed {
        std::vector<float> written;
        void append(const float* left, const float*, unsigned frames) noexcept override {
            written.insert(written.end(), left, left + frames);
        }
    };
    for (int rate : {0, 1}) for (bool rawRepatch : {false, true}) {
        Mixer mix;
        mix.rateIndex = rate;
        mix.setPan(0, -50);
        mix.digital[0] = rawRepatch ? Bank::local1 : Bank::out1;
        mix.xlrBanks[0] = rawRepatch ? Bank::local1 : Bank::out1;
        mix.outputs[0].signal = mainL;
        mix.usbRecordRoutes[0].signal = rawRepatch ? usbCardOut1 : mainL;
        Inputs inputs;
        inputs.local[0] = {.4f};
        if (rawRepatch) inputs.local[8] = {-.2f};
        Connections cables;
        cables.channel[xlrOut] = 0;
        ProcessingHistory history;
        history.reset();
        auto transition = std::make_unique<PortTransition>();
        renderPorts(cables, mix, inputs, 0, 0, nullptr, nullptr, 0, blockSize,
                    nullptr, &history, transition.get());
        auto previous = mix;
        if (rawRepatch) mix.digital[0] = mix.xlrBanks[0] = Bank::local9;
        else mix.level(0).on = false;
        transition->start(previous, mix, history);
        Card card;
        Recording recorder;
        std::vector<float> physical;
        std::size_t position = blockSize;
        for (unsigned frames : {17u, 119u, 37u, 93u}) {
            std::vector<float> out(frames);
            renderPorts(cables, mix, inputs, 0, position, nullptr, out.data(), 1, frames,
                        nullptr, &history, transition.get(), nullptr, {}, nullptr, {}, &recorder, nullptr, &card);
            physical.insert(physical.end(), out.begin(), out.end());
            position += frames;
        }
        check(physical.size() == card.written.size() && physical.size() == recorder.written.size(),
              "all consumers receive the complete transition");
        for (std::size_t j = 0; j < physical.size(); ++j)
            check(near(physical[j], card.written[j]) && near(physical[j], recorder.written[j]),
                  "physical output, X-USB and recording share mute and repatch smoothing at both rates");
        check(near(physical.front(), .4f) && near(physical.back(), rawRepatch ? -.2f : 0.f),
              "digital transitions preserve the old endpoint and reach the new endpoint");
    }
}
void liveDelayChange(bool outputDelay) {
    using namespace x32;
    Inputs inputs;
    inputs.local[0] = {0.1f, 0.4f, -0.3f, 0.2f, -0.15f};
    Mixer mix;
    mix.setPan(0,-50);
    auto& p = mix.channel(0).processing;
    p.delay = !outputDelay;
    p.delayTenths = 20;
    mix.outputDelays[6] = {outputDelay, 20};
    constexpr unsigned delay = 96;
    ProcessingHistory history;
    Connections cables;
    cables.channel[xlrOut + 6] = 0;
    // Чтение старой задержки пересечёт конец кольца в середине перехода.
    unsigned position = ProcessingHistory::maxDelay + delay / 2;
    renderPorts(cables, mix, inputs, 0, 0, nullptr, nullptr, 0, position, nullptr, &history);
    auto transition = std::make_unique<PortTransition>();
    Mixer previous = mix;
    p.delay = false;
    mix.outputDelays[6].on = false;
    transition->start(previous, mix, history);
    std::array<float, PortTransition::duration + 3> samples;
    renderPorts(cables, mix, inputs, 0, position, nullptr, samples.data(), 1, unsigned(samples.size()),
                nullptr, &history, transition.get());
    const auto& clip = inputs.local[0];
    for (unsigned j = 0; j < samples.size(); ++j) {
        float t = float(std::min(j, PortTransition::duration - 1)) / (PortTransition::duration - 1);
        float weight = t * t * (3.f - 2.f * t);
        float before = clip[(position + j - delay) % clip.size()];
        float after = clip[(position + j) % clip.size()];
        check(near(samples[j], before + weight * (after - before)), "delay history survives live bypass");
    }
}
void liveFilterChange() {
    using namespace x32;
    Inputs inputs;
    inputs.local[0] = {0.25f};
    Mixer mix;
    mix.setPan(0,-50);
    auto& p = mix.channel(0).processing;
    p.eq = true;
    p.bands[0].type = 5;
    p.bands[0].frequency = 200;
    ProcessingHistory history;
    Connections cables;
    cables.channel[xlrOut] = 0;
    mix.outputs[0] = {directOut, Tap::postEq};
    renderPorts(cables, mix, inputs, 0, 0, nullptr, nullptr, 0, 128, nullptr, &history);
    auto transition = std::make_unique<PortTransition>();
    Mixer previous = mix;
    p.bands[0].frequency = 0;
    transition->start(previous, mix, history);
    std::array<float, 4096> samples;
    renderPorts(cables, mix, inputs, 0, 128, nullptr, samples.data(), 1, unsigned(samples.size()),
                nullptr, &history, transition.get());
    check(near(samples.front(), 0.25f) && std::abs(samples.back() - 0.25f) < 0.001f,
          "EQ retune starts and settles at the input DC level");
    for (float sample : samples)
        check(std::abs(sample) < 0.27f, "EQ retune avoids a burst from incompatible filter state");
}
void busesAndOutputs() {
    using namespace x32;
    Mixer m;
    Inputs in;
    in.local[0] = {0.25f};
    Connections cables;
    cables.channel[rcaIn] = 0;
    cables.channel[aesInB + 47] = 1;
    cables.channel[xlrOut] = 0;
    cables.channel[auxOut + 4] = 1;
    cables.channel[rcaOut] = 2;
    cables.channel[p16Out + 15] = 3;
    cables.channel[cardOut + 31] = 4;
    cables.channel[aesOutB + 47] = 5;
    m.record.banks[3] = Bank::aesB41;
    m.sourceSlot[2] = 32;
    m.channels[0].mainLR = false;
    m.channels[2].mainLR = false;
    m.channels[31].mainLR = false;
    m.channels[auxStrip + 4].mainLR = false;
    for (int id : {0, 2, auxStrip + 4})
        m.channels[id].sends[0].level.fader = Fader{};
    m.channels[0].level.fader.setStep(0);
    m.channels[busStrip].sends[5].level.fader = Fader{};
    m.outputs[0] = {matrixOut + 5, Tap::postFader};
    m.outputs[auxPatch + 4] = {busOut, Tap::postFader};
    m.outputs[p16Patch + 15] = m.outputs[0];
    m.digital[3] = m.digital[15] = Bank::p16_9;
    constexpr int n = 137;
    std::array<float, n * 2> input;
    std::fill_n(input.begin(), n, 0.125f);
    std::fill_n(input.begin() + n, n, 0.5f);
    std::array<float, n * 6> out;
    auto run = [&] { return renderPorts(cables, m, in, 2, 7, input.data(), out.data(), 6, n); };
    auto p = run();
    for (float sample : out)
        check(sample == 0.875f, "aux, AES50 and local -> bus -> matrix -> six destinations");
    auto unplugged = cables;
    for (int port = xlrOut; port < socketCount; ++port)
        if (!captureSocket(port)) unplugged.channel[port] = -1;
    auto freeLevels = renderPorts(unplugged, m, in, 2, 7, input.data(), nullptr, 0, n);
    check(freeLevels.sockets == p.sockets, "unplugging output cables preserves all socket peaks");
    check(p.meters.strips[matrixStrip + 5] == 0.875f && p.meters.strips[2] == 0.5f &&
              p.meters.outputs[p16Patch + 15] == 0.875f,
          "matrix, P16 and input meters");
    m.channels[0].taps[0] = Tap::postFader;
    run();
    check(out[0] == 0.625f, "post fader follows silence");
    m.channels[2].sends[0].level.on = false;
    run();
    check(out[0] == 0.125f, "send mute");
    m.channels[busStrip].level.on = false;
    run();
    check(out[0] == 0 && out[n] == 0, "bus mute");
    m.outputs[0] = {directOut + 2, Tap::preFader};
    m.channels[2].level.fader.setStep(0);
    run();
    check(out[0] == 0.5f, "pre-fader direct out");
    m.outputs[0].tap = Tap::postFader;
    run();
    check(out[0] == 0, "post-fader direct out");
    m.channels[busStrip].level.on = true;
    m.channels[0].taps[0] = Tap::subgroup;
    m.channels[0].sends[0].level.fader.setStep(0);
    m.channels[0].level.fader = Fader{};
    run();
    check(out[n] == 0.375f, "subgroup ignores send fader");
    m.channels[0].dcaMask = 1;
    m.level(dcaStrip).on = false;
    run();
    check(out[n] == 0.125f, "DCA mute");
    m.channels[auxStrip + 4].mono = true;
    m.outputs[0] = {mainMono, Tap::postFader};
    run();
    check(out[0] == 0.125f, "main mono assignment");
    cables.channel[talkback] = 1;
    m.talkActive = true;
    m.talkDest[17] = true;
    run();
    check(out[0] == 0.625f, "talkback to mono");
    m.talkActive = false;
    m.level(dcaStrip).on = true;
    m.sourceSlot[5] = busStrip + 1;
    m.channels[5].pan = -50;
    m.channels[5].sends[0].level.fader = Fader{};
    m.channels[5].sends[1].level.fader = Fader{};
    m.fxFeed[0] = 2;
    p = run();
    check(p.meters.strips[5] == 0.375f && p.meters.strips[busStrip + 1] == 0.625f &&
              p.meters.fxInputs[0] == 0.625f && p.meters.strips[fxStrip] == 0,
          "bus return, cyclic send stub, FX feed without fabricated wet signal");
    m.assignInsert(5,16);
    m.channel(5).processing.insertOn=true;
    p=run();
    check(p.meters.fxInputs[15]==.375f && p.meters.fxOutputs[15]==.375f &&
          p.meters.fxInputs[14]==0,"FX8R insert meters its actual signal");
    Mixer busOnly;
    for (auto& ch : busOnly.channels)
        ch.mainLR = false;
    busOnly.channels[0].sends[2].level.fader = Fader{};
    busOnly.sourceSlot[1] = busStrip + 3;
    busOnly.channels[1].mainLR = true;
    check(in.mixLength(busOnly) == 1, "WAV length through a bus return");
    m.monitorSource = 5;
    m.monitorLevel.setStep(0);
    cables.channel[phones] = 6;
    m.outputs[0] = {listenL, Tap::postFader};
    std::array<float, n * 8> monitoring{};
    auto monitored = renderPorts(cables, m, in, 0, 0, input.data(), monitoring.data(), 8, n);
    check(monitoring[0] == 0.125f && monitoring[6 * n] == 0.f && monitored.meters.monitor.left == 0.125f,
          "digital monitor patch precedes physical monitor level");
    m.channels[2].solo = true;
    m.channels[busStrip].solo = true;
    monitored = renderPorts(cables, m, in, 2, 0, input.data(), monitoring.data(), 8, n);
    check(monitoring[0] == 0.5f, "input PFL takes priority over bus and monitor source");
    check(!cables.available(auxIn + 4, 0, 2), "RCA and TRS share one input");
}
void userPatching() {
    using namespace x32;
    Mixer m;
    Inputs in;
    in.local[0] = {0.25f};
    in.card[31] = {-0.5f};
    m.play.banks[0] = Bank::userIn25;
    m.userIn[24] = 160;
    m.play.auxRemap = 15;
    m.userIn[5] = 1;
    m.outputs[8] = {directOut, Tap::preFader};
    m.digital[0] = m.xlrBanks[1] = Bank::userOut41;
    m.userOut[40] = 177; // Out 9.
    m.userOut[44] = 160; // Card In 32 → XLR 5.
    m.userOut[47] = 0;
    Connections cables;
    cables.channel[cardOut] = 0;
    cables.channel[xlrOut + 4] = 1;
    cables.channel[xlrOut + 7] = 2;
    float samples[3]{};
    auto run = [&] { renderPorts(cables, m, in, 0, 0, nullptr, samples, 3, 1); };
    run();
    check(samples[0] == 0.25f && samples[1] == -0.5f && samples[2] == 0, "Record -> Out 9 -> User Out -> Card/XLR");
    m.playback = true;
    run();
    check(samples[0] == -0.5f && m.input(auxStrip + 5) == localSource && m.input(auxStrip + 6) == usbSource,
          "Play changes the live sample and remaps six Aux inputs without touching USB");
    m.cardMode = 5;
    run();
    check(samples[0] == 0 && samples[1] == 0, "narrow USB mode silences inaccessible card returns in user routes");
    m.playback = false;
    run();
    check(samples[0] == 0.25f && m.input(auxStrip + 5) == auxSource + 5, "return to Record restores both banks");
}
void stereoMixes() {
    using namespace x32;
    Mixer m;
    Inputs in;
    in.local[0].clear();
    int fx = busStrip - 2, bus = matrixStrip - 2, matrix = stereoStrip - 2;
    in.fxReturns.back() = {Clip{0.25f, 0.125f}, Clip{-0.5f, 0.25f}};
    m.links[bus / 2] = m.links[matrix / 2] = true;
    m.channel(fx).mainLR = false;
    m.send(fx, 14).level.fader = Fader{};
    m.channel(bus).mainLR = true;
    m.send(stereoStrip, 4).level.fader = Fader{};
    m.outputs[0] = {matrixOut + 4, Tap::postFader};
    m.outputs[1] = {matrixOut + 5, Tap::postFader};
    AudioBlock block;
    auto run = [&] { in.process(m, 0, block, 2); };
    run();
    check(block.patched[0][0] == 0.25f && block.patched[1][0] == -0.5f &&
          block.patched[1][1] == 0.25f, "FX4 to linked Bus15/16 to LR to stereo Matrix5/6");
    check(in.outputLength(m, matrixOut + 5) == 2, "stereo matrix export length");
    m.channel(bus).dcaMask = 129;
    m.level(dcaStrip).fader.setNormalized(0.5f);
    m.level(dcaStrip + 7).fader.setNormalized(0.6f);
    run();
    check(near(block.right[0], -0.5f * m.level(dcaStrip).gain() * m.level(dcaStrip+7).gain()),
          "two DCA gains on linked bus");
    m.level(dcaStrip + 7).on = false;
    run();
    check(block.patched[0][0] == 0 && block.patched[1][0] == 0, "DCA mute to both matrix outputs");
    m.channel(bus).dcaMask = 0;
    m.master.fader.setStep(0);
    run();
    check(block.patched[1][0] == 0, "LR post-fader send");
    m.channel(stereoStrip).taps[2] = Tap::preFader;
    run();
    check(block.patched[1][0] == -0.5f, "LR pre-fader send");
    m.master.on = false;
    run();
    check(block.patched[1][0] == 0, "LR mute also cuts pre-fader sends");
    m.master = {};
    m.links[matrix / 2] = false;
    run();
    check(block.patched[0][0] == -0.125f && block.patched[1][0] == 0, "LR fold to one matrix");
    m.channel(bus).solo = true;
    run();
    check(block.monitorLeft[0] == 0.25f && block.monitorRight[0] == -0.5f, "stereo bus solo");
    m.setPan(fx,-50,14);
    run();
    check(block.left[0] == -0.25f && block.right[0] == 0, "both stereo send inputs pan to the left bus");
    LiveMix live;
    live.reset(m);
    ProcessingHistory history;
    auto updateSend = [&] {
        live.update(m);
        live.apply(nullptr, history);
        in.process(live.current(), 0, block, 2);
    };
    m.send(fx,14).panFollow = true;
    updateSend();
    check(block.pre[bus][0] == 0.25f && block.pre[bus+1][0] == -0.5f,
          "LR PAN routes each input to its main pan even with Main LR unassigned");
    m.setPan(fx,50);
    updateSend();
    check(block.pre[bus][0] == 0 && block.pre[bus+1][0] == -0.25f,
          "changing the main pan moves the running send to the right bus");
    m.send(fx,14).panFollow = false;
    updateSend();
    check(block.pre[bus][0] == -0.25f && block.pre[bus+1][0] == 0,
          "disabling LR PAN restores the manual send pan");
    m.setPan(fx,0);
    m.setPan(fx,0,14);
    m.setSidePan(bus,-25);
    m.setSidePan(bus+1,25);
    m.soloOptions[busAfl]=true;
    run();
    const auto leftPan=panGains(-25), rightPan=panGains(25);
    const float left=.25f*leftPan.left-.5f*rightPan.left, right=.25f*leftPan.right-.5f*rightPan.right;
    check(near(block.left[0],left) && near(block.right[0],right) &&
          near(block.monitorLeft[0],left) && near(block.monitorRight[0],right),
          "Main LR and AFL mix each side at its own position");
    m.setPan(bus+1,50);
    run();
    check(block.left[0]==0 && near(block.right[0],-.25f), "common pan moves both signals right");
    m.setPan(bus,0);
    check(m.sidePan(bus)==-25 && m.sidePan(bus+1)==25, "common pan restores stereo width at center");

    Mixer lcr;
    in.fxReturns.back() = {};
    in.local[0] = {0.5f};
    lcr.lcr = lcr.channel(0).mono = true;
    for (int pan : {-50, 0, 50}) {
        lcr.setPan(0,pan);
        in.process(lcr, 0, block, 1);
        check(block.left[0] == (pan == -50 ? 0.5f : 0) && block.right[0] == (pan == 50 ? 0.5f : 0)
              && block.post[monoStrip][0] == (pan == 0 ? 0.5f : 0), "LCR positions");
    }
}
void homeProcessing() {
    using namespace x32;
    Mixer m;
    Inputs in;
    in.local[0] = {0.25f};
    auto& p=m.channel(0).processing;
    auto b=std::make_unique<AudioBlock>();
    ProcessingHistory history;
    auto run=[&](int pos=0, unsigned frames=1) {in.process(m,pos,*b,frames,{},&history);};
    p.reverse=true;
    m.adjustGain(0,12);
    run();
    check(near(b->pre[0][0],-0.25f*std::pow(10.f,6.f/20)),"head amp and polarity feed DSP");
    m.adjustGain(0,-12);
    p.reverse=false;
    p.delay=true;
    p.delayTenths=20;
    run(0,64);
    check(b->pre[0][63]==0,"delay starts with silence");
    run(64,64);
    check(b->pre[0][31]==0 && b->pre[0][32]==0.25f,"delay continues across callback boundary");
    p.delay=false;
    p.lowCut=true;
    for (int i=0;i<100;++i) run(i*64,64);
    check(std::abs(b->pre[0][63])<0.002f,"low cut rejects DC");
    p.lowCut=false;
    p.gate=true;
    p.gateThreshold=-30;
    run();
    check(std::abs(b->post[0][0])<0.001f,"gate attenuates below threshold");
    p.gate=false;
    p.compressor=true;
    p.compThreshold=-300;
    run();
    check(b->post[0][0]>0 && b->post[0][0]<0.15f,"compressor acts on audio");
    p.compressor=false;
    p.eq=true;
    p.bands[0].frequency=113; // Около 1 кГц.
    p.bands[0].gain=24;
    PeakingFilter filter(p.bands[0]);
    check(std::abs(filter.responseDb(p.bands[0].hz())-6)<0.001,"EQ curve and band gain agree");
    run(0,64);
    check(std::abs(b->preEq[0][0]-b->postEq[0][0])>0.001f,"EQ changes post-EQ tap");
    p.eq=false;
    run();
    check(b->preEq[0][0]==b->postEq[0][0],"EQ bypass is flat");
    p.muteMask=m.mutedGroups=1;
    run();
    check(b->pre[0][0]==0.25f && b->post[0][0]==0,"group mute leaves input meter alive");
    m.mutedGroups=0;
    p.insertOn=true;
    Plane aux{};
    aux.fill(0.125f);
    LiveInputs live{};
    for (int port : {0,5}) {
        m.assignInsert(0,17+port);
        live.fill(nullptr);
        live[auxSource+port]=aux.data();
        in.process(m,0,*b,1,live,&history);
        check(b->patched[auxPatch+port][0]==0.25f && b->post[0][0]==0.125f,"external insert send and return");
    }
    m.assignInsert(0,17);
    live[auxSource]=aux.data();
    m.outputs[auxPatch] = {directOut, Tap::postFader};
    in.process(m,0,*b,1,live,&history);
    check(b->patched[auxPatch][0]==0.125f, "explicit Aux Out assignment takes precedence over insert send");
}
void outputRouting() {
    using namespace x32;
    Mixer mix;
    Inputs inputs;
    inputs.local[0] = {0.25f, -0.5f};
    mix.outputs[8] = {directOut, Tap::input, false, true};
    mix.outputDelays[8] = {true, 20};
    mix.digital[0] = mix.digital[9] = mix.digital[15] = Bank::out9;
    mix.outputs[aesPatch+1] = {directOut, Tap::preFader, true};
    Connections cables;
    cables.channel[cardOut] = 0;
    cables.channel[aesOutA+40] = 1;
    cables.channel[aesOutB+40] = 2;
    constexpr unsigned frames = 100;
    std::array<float, frames*3> output{};
    auto levels = renderPorts(cables,mix,inputs,0,0,nullptr,output.data(),3,frames);
    for (int port = 0; port < 3; ++port)
        for (unsigned j = 0; j < frames; ++j)
            check(output[port*frames+j] == (j < 96 ? 0.f : -inputs.local[0][(j-96)%2]),
                  "delayed and inverted virtual output is mirrored to Card and both AES50 ports");
    check(levels.meters.outputs[aesPatch+1] == 0.5f, "AES/EBU patch is metered");
    mix.channel(0).processing.muteMask = mix.mutedGroups = 1;
    levels = renderPorts(cables,mix,inputs,0,0,nullptr,output.data(),3,frames);
    check(levels.meters.outputs[aesPatch+1] == 0 && levels.meters.outputs[8] == 0.5f,
          "only pre-fader taps with +M follow group mute");
    mix.userOut[0] = 177; // Тот же Out 9 через индивидуальное назначение.
    mix.digital[0] = Bank::userOut1;
    const std::filesystem::path path = "signal-routing-test.wav";
    writeCardWav(path,mix,inputs);
    auto samples = readWav(path);
    std::filesystem::remove(path);
    check(samples.size() == 98 && samples[95] == 0 && samples[96] == -0.25f && samples[97] == 0.5f,
          "Card WAV contains the entire delayed signal");
}
void auxInsertCardExport() {
    using namespace x32;
    const std::filesystem::path path = "signal-aux-insert-test.wav";
    for (int strip : {stereoStrip, monoStrip, matrixStrip+5}) {
        Mixer mix;
        Inputs inputs;
        inputs.local[0] = {.25f, -.5f};
        mix.channel(0).mono = true;
        mix.channel(0).monoLevel.setStep(767);
        mix.send(stereoStrip,5).level.fader.setStep(767);
        mix.assignInsert(strip,22);
        mix.channel(strip).processing.insertOn = true;
        mix.outputs[auxPatch+5].signal = off;
        mix.digital[0] = Bank::userOut1;
        mix.userOut[0] = 206; // AUX6 on Card 1.
        writeCardWav(path,mix,inputs);
        auto samples = readWav(path);
        std::filesystem::remove(path);
        check(samples.size()==2 && samples[0]>0 && samples[1]<0,"Card exports the AUX6 insert send");
    }
}
void detectorAndFilterResponse() {
    using namespace x32;
    Mixer m;
    Inputs in;
    auto b=std::make_unique<AudioBlock>();
    ProcessingHistory history;
    in.local[0] = {0.25f};
    in.local[1] = {1.f};
    m.channel(1).mainLR = false;
    auto& p=m.channel(0).processing;
    p.gate=true;
    p.gateMode=4;
    p.gateThreshold=-60;
    p.range=20;
    p.gateKey.source=2;
    m.keySoloStrip=0;
    m.keySoloGate=true;
    in.process(m,0,*b,blockSize,{},&history);
    check(near(b->post[0][0],0.025f) && b->monitorLeft[0]==1,"later input keys first sample");
    in.process(m,blockSize,*b,blockSize,{},&history);
    check(near(b->post[0][63],0.025f) && b->monitorLeft[63]==1 && near(b->reduction[0].gate,20),
          "duck range, external key and independent solo");
    p.gateKey.filter=true;
    p.gateKey.filterType=1; // ФВЧ 12 дБ/октаву.
    p.gate=false;
    for (int i=0;i<20;++i) in.process(m,i*blockSize,*b,blockSize,{},&history);
    check(std::abs(b->monitorLeft[63])<0.0002f && near(b->post[0][63],0.25f),"solo hears filtered key even in bypass");
    p.gateKey.filter=false;
    m.keySoloStrip=-1;
    auto& main=m.channel(stereoStrip).processing;
    main.compressor=true;
    main.compThreshold=-200;
    main.ratio=3;
    m.setPan(0,-25);
    m.outputs[0]={mainL,Tap::input};
    m.outputs[1]={mainL,Tap::preFader};
    in.process(m,0,*b,64,{},&history);
    check(b->patched[0][63]>b->patched[1][63] && near(b->patched[1][63],b->left[63]), "main processing respects output taps");
    auto balance=panGains(-25);
    check(near(b->left[63]/b->right[63],balance.left/balance.right),"stereo compressor retains panorama");
    main.compressor=false;
    p.eq=true;
    p.bands[0].type=0;
    for (int i=0;i<70;++i) in.process(m,i*blockSize,*b,blockSize,{},&history);
    check(std::abs(b->postEq[0][63])<0.0001f,"zero gain low cut still filters DC");
    EqBand band{113,24,46,1};
    check(PeakingFilter(band).responseDb(25)>5.9 && std::abs(PeakingFilter(band).responseDb(18000))<0.01,
          "low shelf response");
    band.type=4;
    check(PeakingFilter(band).responseDb(18000)>5.9 && std::abs(PeakingFilter(band).responseDb(25))<0.01,
          "high shelf response");
    for (int type=6; type<=13; ++type) {
        band.type=type;
        for (int f : {10,113,196}) {
            band.frequency=f;
            for (bool highBand : {false,true}) {
                double db=0;
                for (int stage=0; stage<filterStages(type); ++stage)
                    db+=PeakingFilter(band,highBand,stage).responseDb(band.hz());
                double expected=type==9 || type==13 ? -6.0206 : -3.0103;
                check(std::abs(db-expected)<0.001,"crossover cutoff across the frequency range");
            }
        }
    }
    check(near(p.dynKey.holdMs(),1.588656f),"hold logarithmic scale");
    Processing timed;
    timed.gate=true;
    timed.gateThreshold=-120;
    timed.gateKey.source=2;
    timed.gateKey.hold=60; // 20 мс.
    timed.gateKey.release=0;
    Plane audio{}, key{};
    auto drive = [&](unsigned frames,float detector) {
        audio.fill(1);
        key.fill(detector);
        history.dynamics(1,true,timed,audio,frames,nullptr,&key);
    };
    drive(1,1);
    for (int j=0;j<15;++j) drive(64,0);
    check(near(audio[63],1),"gate holds for exactly 960 silent samples");
    drive(64,0);
    check(audio[63]<0.8f && audio[63]>0.7f,"gate release follows hold across blocks");
    timed.gateKey.attack=120;
    drive(1,1);
    check(audio[0]<0.8f,"finite gate attack");
    Processing comp;
    comp.compressor=true; comp.compThreshold=-200; comp.rms=true;
    audio.fill(1);
    history.dynamics(2,false,comp,audio,1,nullptr);
    check(near(audio[0],1),"RMS detector ignores isolated initial peak");
    comp.rms=false;
    audio.fill(1);
    history.dynamics(2,false,comp,audio,1,nullptr);
    check(audio[0]<0.32f,"peak detector responds immediately");
    comp.knee=5;
    check(comp.reductionDb(false,-20)>0 && comp.reductionDb(false,-25)==0,"soft knee extends below threshold");
    p.expand=false; p.compThreshold=-200; p.ratio=3;
    check(near(p.reductionDb(false,-10),5),"2:1 static curve");
    p.expand=true;
    check(near(p.reductionDb(false,-30),10),"downward expander curve");
}
void processingCoefficientChanges() {
    using namespace x32;
    ProcessingHistory history;
    Processing p;
    p.bands[5] = {135,12,30,2};
    auto verifyBand = [&] {
        Plane actual{}, expected{};
        p.eq = false;
        history.equalize(busStrip,p,actual,blockSize);
        p.eq = true;
        expected[0] = actual[0] = 1;
        for (int i=0; i<filterStages(p.bands[5].type); ++i) {
            PeakingFilter filter(p.bands[5],true,i);
            FilterState state{};
            for (float& sample : expected) sample = filter.sample(sample,state);
        }
        history.equalize(busStrip,p,actual,blockSize);
        check(actual == expected,"cached EQ uses current knobs and clears bypassed signal state");
    };
    verifyBand();
    ++p.bands[5].frequency; verifyBand();
    ++p.bands[5].gain; verifyBand();
    ++p.bands[5].width; verifyBand();
    p.bands[5].type = 12; verifyBand();
    p.bands[5].type = 2; verifyBand();

    DynamicsCurve cached;
    auto verifyCurve = [&](bool gate) {
        cached.configure(p,gate);
        for (int db=-65; db<=0; ++db)
            check(cached.reductionDb(float(db)) == p.reductionDb(gate,float(db)),
                  "cached dynamics curve follows each control");
    };
    p.compThreshold = -215; verifyCurve(false);
    ++p.ratio; verifyCurve(false);
    p.knee = 4; verifyCurve(false);
    p.expand = true; verifyCurve(false);
    p.gateThreshold = -320; verifyCurve(true);
    p.range = 17; verifyCurve(true);
    p.gateMode = 4; verifyCurve(true);
}
void meterSources() {
    using namespace x32;
    Mixer m;
    Inputs in;
    Connections cables;
    m.links.fill(false);
    m.fxFeed.fill(0);
    m.record.banks={Bank::card1,Bank::card9,Bank::card17,Bank::card25};
    for (auto& ch:m.channels) ch.mainLR=false;
    ProcessingHistory history;
    const auto run=[&](const float* input=nullptr) {
        return renderPorts(cables,m,in,0,0,input,nullptr,0,1,nullptr,&history);
    };
    for (int id=0;id<busStrip;++id) {
        const float amplitude=(id%3+1)*.125f;
        const int lane=id<auxStrip ? id : id<fxStrip ? id-auxStrip : id-fxStrip;
        const float* device=nullptr;
        if (id<auxStrip) in.card[lane]={amplitude};
        else if (id<auxStrip+6) {
            cables.channel[auxIn+lane]=0; device=&amplitude;
        } else if (id<fxStrip) in.usb[lane-6]={amplitude};
        else in.fxReturns[lane/2][lane%2]={amplitude};
        auto levels=run(device).meters;
        for (int i=0;i<busStrip;++i) {
            const float expected=i==id ? amplitude : 0;
            check(levels.strips[i]==expected,"One addressed channel or FX side has signal");
            if (i<fxStrip) check(levels.inputs[i]==expected,"Routed input, Aux or USB slot before processing");
        }
        in={}; cables={};
        check(run().meters.strips[id]==0,"Removing the source clears the strip");
    }
    in.card[0]={.5f};
    m.monitorSource=4;
    m.channel(0).mainLR=true;
    m.channel(0).mono=true;
    m.channel(0).monoLevel=Fader{};
    for (int i=0;i<16;++i) {
        const int matrix=i%6,side=i%2;
        const float amplitude=(i%3+1)*.125f;
        in.card[0]={amplitude};
        m.channel(0).pan=side ? 50 : -50;
        m.channel(0).sends[i].level.fader=Fader{};
        m.channel(busStrip+i).sends[matrix].level.fader=Fader{};
        for (auto& output:m.outputs) output={off,Tap::postFader};
        for (int patch:{outPatch+i,p16Patch+i,auxPatch+matrix,aesPatch+side})
            m.outputs[patch]={matrixOut+matrix,Tap::postFader};
        auto result=run();
        for (int b=0;b<16;++b)
            check(result.meters.strips[busStrip+b]==(b==i ? amplitude : 0),"Isolated bus meter");
        for (int b=0;b<6;++b)
            check(result.meters.strips[matrixStrip+b]==(b==matrix ? amplitude : 0),"Isolated matrix meter");
        for (int p=0;p<patchCount;++p)
            check(result.meters.outputs[p]==(m.outputs[p].signal==off ? 0 : amplitude),"Isolated logical output patch");
        check(result.meters.mono==amplitude && result.main.left==(side ? 0 : amplitude) &&
              result.main.right==(side ? amplitude : 0) && result.meters.monitor.left==result.main.left &&
              result.meters.monitor.right==result.main.right,"Main S, LR and monitor stereo lanes");
        m.channel(0).sends[i].level.fader.setStep(0);
        m.channel(busStrip+i).sends[matrix].level.fader.setStep(0);
    }
}

void automixLevels() {
    using namespace x32;
    Mixer m;
    Inputs in;
    Connections cables;
    m.automix.enabled={true,true};
    m.automix.group[0]=m.automix.group[7]=1;
    in.local[0]={0.5f};
    m.channel(0).pan=-50;
    m.channel(7).pan=50;
    ProcessingHistory history;
    std::size_t sample=0;
    auto read=[&] {
        renderPorts(cables,m,in,0,sample,nullptr,nullptr,0,m.rate()/2,nullptr,&history);
        sample+=m.rate()/2;
        auto measured=renderPorts(cables,m,in,0,sample,nullptr,nullptr,0,blockSize,nullptr,&history);
        sample+=blockSize;
        return measured;
    };
    auto single=read();
    check(near(single.main.left,.5f) && single.main.right==0 && single.meters.automixReduction[0]==0,
          "Single microphone receives unity gain");
    in.local[7]={.5f};
    auto pair=read();
    check(near(pair.main.left,.25f) && near(pair.main.right,.25f) &&
          std::abs(pair.meters.automixReduction[7]-6.0206f)<.001f,"Equal microphones share a group");
    m.automix.weight[7]=12;
    auto biased=read();
    float ratio=std::pow(10.f,6.f/20);
    check(near(biased.main.right/biased.main.left,ratio) &&
          near(std::pow(10.f,-biased.meters.automixReduction[7]/20),biased.main.right/.5f),
          "Weight changes actual output and the applied gain meter");
    m.automix.group[7]=2;
    auto split=read();
    check(near(split.main.left,.5f) && near(split.main.right,.5f),"Independent groups each have unity gain");
    m.automix.group[7]=1;
    m.automix.enabled[0]=false;
    auto off=read();
    check(near(off.main.right,.5f) && off.meters.automixReduction[7]==0,"Disabled group bypasses gain sharing");
    in.local[0].clear(); in.local[7].clear(); m.automix.enabled[0]=true;
    auto silent=read();
    check(silent.main.left==0 && silent.main.right==0 && silent.meters.automixReduction[0]==0,
          "Disconnect clears channel and applied reduction");
}

void analyzerAndParallelDynamics() {
    using namespace x32;
    Mixer m;
    Inputs in;
    auto& p = m.channel(0).processing;
    in.local[0].resize(960);
    for (size_t j=0;j<960;++j) in.local[0][j]=0.5f*std::sin(x32::math::tau<double>*1250*j/sampleRate48k);
    Connections cables;
    Analyzer analyzer;
    ProcessingHistory history;
    p.eq=true;
    p.bands[0]={120,-48,32,2};
    auto measure = [&](int selected,std::size_t start) {
        renderPorts(cables,m,in,selected,start,nullptr,nullptr,0,9600,nullptr,&history,nullptr,&analyzer,
                    analysisTap(m,selected,RtaView::eq));
        return analyzer.spectrum();
    };
    m.rta.eqPre=true;
    auto pre=measure(0,0);
    auto& row=pre.latest();
    check(std::max_element(row.begin(),row.end())-row.begin()==60 && row[60]==122,"RTA measures 1250 Hz at -6 dBFS");
    m.rta.eqPre=false;
    auto post=measure(0,9600);
    check(post.latest()[60]+10<row[60],"post EQ RTA measures attenuation");
    auto silent=measure(1,19200);
    check(silent.rowsWritten==2 && silent.latest()==Spectrum::Row{} && silent.history[2]==Spectrum::Row{},"source change clears spectrum history");
    Spectrum screen = post;
    screen.updateFrom(silent);
    check(screen.history==silent.history && screen.tap==silent.tap,"new source reaches display");
    renderPorts(cables,m,in,0,28800,nullptr,nullptr,0,64,nullptr,&history,nullptr,&analyzer,{});
    screen.updateFrom(analyzer.spectrum());
    check(screen.tap.strip<0 && !screen.rowsWritten,"hidden analyzer clears history");
    auto resumed=measure(1,28864);
    check(resumed.generation!=silent.generation && resumed.rowsWritten==2,"returning to same source starts fresh");

    Analyzer remote;
    auto remoteFrame=renderPorts(cables,m,in,1,0,nullptr,nullptr,0,9600,nullptr,&history,nullptr,
                                 &analyzer,{1,true},&remote,{0,true});
    check(remoteFrame.meters.rta[60]==row[60] && analyzer.spectrum().latest()==Spectrum::Row{},
          "Edit measures its own strip while the panel displays silence");
    remoteFrame=renderPorts(cables,m,in,1,9600,nullptr,nullptr,0,9600,nullptr,&history,nullptr,
                            &analyzer,{},&remote,{0,false});
    check(remoteFrame.meters.rta[60]+10<row[60] && analyzer.spectrum().tap.strip<0,
          "Edit measures post-EQ with the rack display hidden");
    Mixer geq;
    geq.effects[4].type=fxdsp::GEQ;
    geq.effects[4].values.fill(0);
    geq.effects[4].values[31]=-12;
    geq.assignInsert(0,9);
    geq.channel(0).processing.insertOn=true;
    const RtaView slot{RtaView::graphicEq,8};
    for (bool after : {false,true}) {
        geq.rta.geqPost=after;
        auto fxTap=analysisTap(geq,0,slot);
        renderPorts(cables,geq,in,0,0,nullptr,nullptr,0,9600,nullptr,&history,nullptr,&analyzer,fxTap);
        check(fxTap.effectSide()==8 && analyzer.spectrum().latest()[60]==(after ? 110 : 122),
              "Graphic EQ RTA measures the input and attenuated insert output");
    }
    geq.rta.geqSource=true; geq.rta.source=3;
    check(analysisTap(geq,0,slot)==RtaTap{1,false},"GEQ can follow the independent meter source");
    m.rta.peakDetector=false;
    m.rta.eqPre=true;
    const auto rms=measure(0,0);
    check(rms.latest()[60]>=118 && rms.latest()[60]<=120,"RMS of the reference sine is 3 dB below peak");
    unsigned seed=12345;
    in.local[0].resize(9600);
    for (auto& sample:in.local[0]) {
        seed=1664525u*seed+1013904223u;
        sample=(int(seed>>16)-32768)/65536.f;
    }
    const auto noise=measure(0,0);
    check(std::count_if(noise.latest().begin(),noise.latest().end(),[](int v){return v>50;})>90,
          "Broadband noise reaches the analyzer bands");
    Spectrum producer=resumed;
    screen.updateFrom(producer);
    for (unsigned i=0;i<Spectrum::rows*3;++i) {
        producer.history[producer.next()].fill(std::uint8_t(i));
        ++producer.rowsWritten;
        if (i==Spectrum::rows-3 || i==Spectrum::rows+2 || i==Spectrum::rows*3-1) {
            screen.updateFrom(producer);
            check(screen.rowsWritten==producer.rowsWritten && screen.history==producer.history,
                  "spectrum catches up across wrap and after missing a whole ring");
        }
    }
    Processing comp;
    comp.compressor=true;
    comp.compThreshold=-200;
    Plane audio{};
    auto sample = [&](int mix,bool automatic) {
        ProcessingHistory fresh;
        audio.fill(1);
        comp.wetSteps=mix;
        comp.autoTime=automatic;
        fresh.dynamics(1,false,comp,audio,64,nullptr);
        return audio.front();
    };
    float wet=sample(20,false);
    check(near(sample(0,false),1) && near(sample(10,false),(1+wet)/2),"dry, parallel and wet paths");
    check(sample(20,true)>wet,"Auto applies an attack to a transient");
}
void monitorSignal() {
    using namespace x32;
    Mixer m;
    Inputs in;
    in.local[0] = {0.4f};
    m.setPan(0,-50);
    m.monitorMono = true;
    m.monitorDim = true;
    m.monitorDelay = {true, 10};
    ProcessingHistory history;
    auto b = std::make_unique<AudioBlock>();
    auto render = [&] { in.process(m, 0, *b, blockSize, {}, &history); };
    render();
    check(near(b->monitorRight[0], 0.02f) && near(b->monitorLeft[0], 0.02f) &&
          !b->speakerLeft[47] && near(b->speakerLeft[48], 0.02f) && near(b->left[0], 0.4f),
          "monitor mono and dim precede physical speaker delay");
    m.monitorDelay.on = m.monitorDim = m.monitorMono = false;
    m.talkActiveB = m.talkDim[1] = true;
    m.sourceTrimHalfDb = 12;
    render();
    check(near(b->monitorLeft[0], 0.04f * std::pow(10.f, 6.f/20)), "talk B auto dim and source trim");
    m.talkActiveB = false;
    m.channel(0).solo = true;
    m.level(0).fader.setStep(0);
    render();
    check(near(b->monitorRight[0], 0.4f), "PFL bypasses source trim and fader");
    m.dimPfl = true;
    m.dimDb = -20;
    render();
    check(near(b->monitorRight[0], 0.04f), "Use DIM for PFL attenuates a pre-fader solo");
    m.monitorDim = true;
    render();
    check(near(b->monitorRight[0], 0.04f), "PFL and manual dim share one attenuation");
    m.monitorDim = false;
    m.soloOptions[channelAfl] = true;
    render();
    check(!b->monitorLeft[0], "channel AFL follows the fader");
    m.level(0).fader = {};
    render();
    check(near(b->monitorLeft[0], 0.4f) && !b->monitorRight[0], "AFL includes channel pan and bypasses PFL dim");
    m.dimPfl = false;
    m.monitorMute = true;
    render();
    check(!b->speakerLeft[0] && near(b->left[0], 0.4f), "monitor mute preserves LR");

    m.channel(0).solo = false;
    in.local[0].clear();
    m.oscillator.enabled = true;
    m.oscillator.frequency[0] = 80; // 2 кГц
    m.oscillator.level = {};
    for (int d = 0; d < 26; ++d) {
        history.reset();
        m.oscillator.destination = d;
        render();
        check(near(b->oscillatorPeak, 1), "generator meter before destination");
        for (int j = 0; j < 16; ++j)
            check(near(b->post[busStrip+j][6], d == j ? 1.f : 0.f), "generator bus destination");
        for (int j = 0; j < 6; ++j)
            check(near(b->post[matrixStrip+j][6], d == j+20 ? 1.f : 0.f), "generator matrix destination");
        check(near(b->left[6], d == 16 || d == 18 ? 1.f : 0.f) &&
              near(b->right[6], d == 17 || d == 18 ? 1.f : 0.f) &&
              near(b->post[monoStrip][6], d == 19 ? 1.f : 0.f), "generator main destination");
    }
    m.oscillator.destination = 18;
    m.oscillator.alternate = true;
    m.oscillator.frequency[1] = 40; // 200 Гц
    history.reset();
    render();
    check(near(b->left[60], 1), "alternate oscillator frequency");
    render();
    check(near(b->left[0], std::sin(64 * x32::math::tau<float> * 200 / sampleRate48k)), "continuous phase between blocks");
    history.reset();
    m.oscillator.type = 1;
    render();
    auto pink = b->left;
    history.reset();
    m.oscillator.type = 2;
    render();
    check(b->oscillatorPeak > 0 && b->left != pink, "independent noise colours");
    m.oscillator.enabled = false;
    render();
    check(!b->oscillatorPeak && !b->left[6], "generator disabled");
    in.local[0].assign(blockSize,0.4f);
    m.oscillator.type=0;
    m.oscillator.alternate=false;
    m.oscillator.destination=oscMainL;
    m.oscillator.enabled=true;
    history.reset();
    render();
    check(near(b->left[0],0) && near(b->left[6],1), "Generator replaces existing LR program at the selected output");
    m.oscillator.enabled=false;
    render();
    check(near(b->left[6],0.4f), "Disabling generator restores existing program");
    in.local[0].clear();
    Plane microphone{};
    microphone.fill(1);
    LiveInputs live{};
    live[talkSource] = microphone.data();
    m.talkActiveB = true;
    m.talkDestB[17] = true;
    in.process(m, 0, *b, blockSize, live, &history);
    check(near(b->talkPeak, 0.5f) && near(b->talkReduction, 20.f*std::log10(2.f)) &&
          near(b->post[monoStrip][0], 0.5f) && !b->left[0], "talk B metering and assignment");
    m.talkActive=true;
    m.talkDest[0]=m.talkDest[1]=true;
    m.talkTrim[0].setNormalized(0.5f);
    in.process(m,0,*b,blockSize,live,&history);
    const float talkA=0.5f*m.talkTrim[0].gain();
    check(near(b->pre[busStrip][0],talkA) && near(b->pre[busStrip+1][0],talkA) &&
          near(b->pre[monoStrip][0],0.5f), "Talk A feeds both assigned buses independently of B");
    m.talkDest[0]=false;
    m.talkActiveB=false;
    in.process(m,0,*b,blockSize,live,&history);
    check(!b->pre[busStrip][0] && near(b->pre[busStrip+1][0],talkA) && !b->pre[monoStrip][0],
          "Removing an assignment and releasing B leaves the other A bus active");
}
void sampleRateSwitch() {
    using namespace x32;
    Mixer mixer;
    Inputs inputs;
    mixer.channels[0].pan = -50;
    inputs.local[0].resize(480);
    for (size_t i = 0; i < inputs.local[0].size(); ++i)
        inputs.local[0][i] = float(0.12 * std::sin(i * x32::math::tau<double> * 220 / sampleRate48k));
    mixer.rateIndex = 1;
    check(inputs.mixLength(mixer) == 441, "clip duration at 44.1 kHz");
    const auto path = std::filesystem::path("signal-rate-test.wav");
    writeMainWav(path, mixer, inputs);
    auto clip = readWav(path);
    check(clip.rate == sampleRate44k1 && clip.size() == 441, "44.1 kHz WAV header and length");
    const double phase = x32::math::tau<double> * 220 * 100 / sampleRate44k1;
    check(std::abs(clip[100] - 0.12 * std::sin(phase)) < 0.00005, "test tone retains pitch");
    inputs.local[0] = std::move(clip);
    mixer.rateIndex = 0;
    writeCardWav(path, mixer, inputs);
    clip = readWav(path);
    check(clip.rate == sampleRate48k && clip.size() == 480, "44.1 kHz source exported at 48 kHz");
    std::filesystem::remove(path);
}
void routesAndFiles() {
    x32::Inputs inputs;
    x32::Mixer mixer;
    inputs.local[0] = {0.25f, -0.5f};
    mixer.record.banks[3] = x32::Bank::card25;
    inputs.card[31] = {0.5f, -0.25f, 0.125f};
    mixer.channels[0].pan = -50;
    mixer.channels[31].pan = 50;
    std::array<x32::Stereo, 4> frames;
    inputs.render(mixer, 1, frames.data(), frames.size());
    const float left[] = {-0.5f, 0.25f, -0.5f, 0.25f};
    const float right[] = {-0.25f, 0.125f, 0.5f, -0.25f};
    for (int i = 0; i < 4; ++i)
        check(frames[i].left == left[i] && frames[i].right == right[i], "independent loops");
    check(inputs.mixLength(mixer) == 3, "export duration");
    const auto path = std::filesystem::path("signal-test.wav");
    x32::writeMainWav(path, mixer, inputs);
    check(std::filesystem::file_size(path) == 44 + 12, "stereo WAV size");
    std::ifstream wav(path, std::ios::binary);
    wav.seekg(22);
    check(wav.get() == 2, "stereo WAV header");
    wav.seekg(44);
    const std::array<unsigned char, 12> pcm{0,32,0,64, 0,192,0,224, 0,32,0,16};
    for (auto byte : pcm) check(wav.get() == byte, "stereo WAV samples");
    wav.close();
    mixer.record.banks[0] = x32::Bank::card1;
    mixer.channels[31].mainLR = false;
    inputs.card[0] = {1};
    mixer.channels[0].pan = 0;
    mixer.channels[0].level.fader.setNormalized(0.5f);
    inputs.render(mixer, 0, frames.data(), 1);
    float center = std::sqrt(0.5f) * mixer.channels[0].level.gain();
    check(near(frames[0].left, center) && near(frames[0].right, center), "pan and channel fader");
    x32::writeWav(path, inputs.local[0]);
    check(x32::readWav(path) == inputs.local[0], "direct out mono round trip");
    std::filesystem::remove(path);
    check(x32::toPcm(1.5f) == 32767 && x32::toPcm(-2.f) == -32768, "PCM clipping");
}
}
int main() {
    try {
        levels();
        allChannels();
        overlappingMuteGroups();
        wavInputRouting();
        physicalPorts();
        liveMixSelection();
        liveMixChanges();
        digitalTransitions();
        liveDelayChange(false);
        liveDelayChange(true);
        outputRouting();
        liveFilterChange();
        busesAndOutputs();
        userPatching();
        stereoMixes();
        homeProcessing();
        auxInsertCardExport();
        detectorAndFilterResponse();
        processingCoefficientChanges();
        meterSources();
        automixLevels();
        analyzerAndParallelDynamics();
        monitorSignal();
        sampleRateSwitch();
        routesAndFiles();
        std::cout << "OK\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
