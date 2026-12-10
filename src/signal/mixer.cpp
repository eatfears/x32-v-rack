#include "mixer.h"
#include "math_constants.h"
#include "effects/effects.h"
#include "effects/effect_signal.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace x32 {
namespace {
auto detectorSettings(const Detector& d) {
    return std::make_tuple(d.attack, d.hold, d.release, d.source, d.filter,
                           d.filter ? d.filterType : 0, d.filter ? d.frequency : 0);
}
auto stripSettings(const Processing& p) {
    return std::make_tuple(p.trimStep, p.reverse, p.muteMask, p.lowCut, p.lowCut ? p.lowCutStep : 0,
                           p.delay, p.delay ? p.delayTenths : 0, p.insertOn ? p.insert : 0,
                           p.insertOn && p.insert && p.insertPost, p.gate, p.compressor, p.eq);
}
bool sameProcessing(const Processing& a, const Processing& b, bool listenGate, bool listenComp) {
    if (stripSettings(a) != stripSettings(b)) return false;
    if ((a.gate || listenGate) && detectorSettings(a.gateKey) != detectorSettings(b.gateKey)) return false;
    if (a.gate && std::tie(a.gateMode,a.gateThreshold,a.range) != std::tie(b.gateMode,b.gateThreshold,b.range)) return false;
    if (a.compressor || listenComp) {
        if (detectorSettings(a.dynKey) != detectorSettings(b.dynKey) || a.dynamicsPost != b.dynamicsPost) return false;
    }
    if (a.compressor) {
        auto controls = [](const Processing& p) {
            return std::tie(p.compThreshold,p.ratio,p.knee,p.makeup,p.expand,p.rms,p.logarithmic,p.autoTime,p.wetSteps);
        };
        if (controls(a) != controls(b)) return false;
    }
    if (a.eq && a.bands != b.bands) return false;
    return true;
}
}

float Oscillator::hz(int index) const {
    return 20.f * std::pow(1000.f, frequency[index] / 120.f);
}
void Mixer::setSolo(int id, bool enabled) {
    if (enabled && soloOptions[exclusive]) {
        for (auto& ch : channels) ch.solo = false;
        keySoloStrip = -1;
    }
    channel(id).solo = enabled;
}
float Mixer::RtaSettings::decaySeconds() const {
    return 0.25f * std::exp2(decay / 3.f);
}

bool Mixer::sameAudioSettings(const Mixer& other) const {
    // RTA, emulated phantom power and Talk button mode do not affect DSP.
    auto routing = [](const Mixer& m) {
        return std::tie(m.automix.enabled,m.automix.group,m.automix.weight,m.rateIndex,m.lcr,m.cardMode,m.links,m.headAmp,m.keySoloStrip,m.mutedGroups,m.inputPatch().banks,
                        m.sourceSlot,m.inputPatch().auxRemap,m.digital,m.userIn,m.userOut,m.xlrBanks,m.fxFeed,m.talkActive,m.talkActiveB,m.monitorSource);
    };
    if (routing(*this) != routing(other) || (keySoloStrip >= 0 && keySoloGate != other.keySoloGate)) return false;
    for (int i=0;i<8;++i)
        if (effects[i].type!=other.effects[i].type || effects[i].values!=other.effects[i].values) return false;
    auto monitor = [](const Mixer& m) {
        return std::make_tuple(m.sourceTrimHalfDb, m.monitorMute, m.monitorMono, m.monitorDelay.samples(),
                               (m.monitorDim || (m.talkActive && m.talkDim[0]) || (m.talkActiveB && m.talkDim[1])) ? m.dimDb : 0,
                               m.dimPfl ? m.dimDb : 0, m.soloOptions[channelAfl], m.soloOptions[busAfl], m.soloOptions[dcaAfl],
                               m.oscillator.enabled, m.talkLevel.step());
    };
    if (monitor(*this) != monitor(other)) return false;
    if (oscillator.enabled) {
        const auto& a = oscillator;
        const auto& b = other.oscillator;
        if (a.destination != b.destination || a.type != b.type || a.level.step() != b.level.step() ||
            (!a.type && a.frequency[a.alternate] != b.frequency[b.alternate])) return false;
    }
    auto level = [](const Level& l) { return std::make_pair(l.on,l.fader.step()); };
    if (level(master) != level(other.master) || monitorLevel.step() != other.monitorLevel.step() ||
        monitorGain.step() != other.monitorGain.step()) return false;
    if (talkActive && (talkDest != other.talkDest || talkTrim[0].step() != other.talkTrim[0].step())) return false;
    if (talkActiveB && (talkDestB != other.talkDestB || talkTrim[1].step() != other.talkTrim[1].step())) return false;
    auto route = [](const OutputRoute& r) { return std::tie(r.signal,r.tap,r.followMute,r.invert); };
    if (usbTrimHalfDb != other.usbTrimHalfDb) return false;
    for (int i = 0; i < 2; ++i)
        if (route(usbRecordRoutes[i]) != route(other.usbRecordRoutes[i])) return false;
    for (size_t i = 0; i < outputs.size(); ++i)
        if (route(outputs[i]) != route(other.outputs[i])) return false;
    for (size_t i = 0; i < outputDelays.size(); ++i)
        if (outputDelays[i].samples() != other.outputDelays[i].samples()) return false;
    for (int id = 0; id < stripCount; ++id) {
        const auto& a = channel(id);
        const auto& b = other.channel(id);
        if (level(a.level) != level(b.level) || a.solo != b.solo) return false;
        if (id >= dcaStrip) continue;
        if (sidePan(id) != other.sidePan(id) ||
            std::tie(a.mainLR,a.mono,a.dcaMask,a.taps) != std::tie(b.mainLR,b.mono,b.dcaMask,b.taps) ||
            (a.mono && a.monoLevel.step() != b.monoLevel.step())) return false;
        bool listen = keySoloStrip == id;
        if (!sameProcessing(a.processing,b.processing,listen && keySoloGate,listen && !keySoloGate)) return false;
        for (int i = 0; i < sendCount(id); ++i) {
            const auto& sa = send(id,i);
            const auto& sb = other.send(id,i);
            if (level(sa.level) != level(sb.level) || sa.panFollow != sb.panFollow ||
                sidePan(id,i) != other.sidePan(id,i)) return false;
        }
    }
    return true;
}

int firstInput(Bank bank) noexcept { return int(bank) * bankSize; }

int OutputDelay::samples(unsigned rate) const noexcept {
    return on ? int(std::lround(tenths * (rate / 10000.f))) : 0;
}
float Mixer::gainDb(int strip) const noexcept {
    int src = input(strip);
    float ha = src < localCount ? headAmp[src] / 10.f : 0.f;
    if (strip < channelCount && src < localCount) return ha;
    return ha + channel(strip).processing.trimStep * 0.25f;
}
void Mixer::adjustGain(int strip, int steps) noexcept {
    int src = input(strip);
    if (strip < channelCount && src < localCount)
        headAmp[src] = std::clamp(headAmp[src] + steps * 5, -120, 600);
    else {
        auto& trim = channel(strip).processing.trimStep;
        trim = std::clamp(trim + steps, -72, 72);
    }
}
int Mixer::insertSide(int strip,bool rightMain) const noexcept {
    int selected=channel(strip).processing.insert;
    if (selected<1 || selected>=firstAuxInsertSlot) return selected;
    if (strip==stereoStrip) return 1+((selected-1)&~1)+int(rightMain);
    return linked(strip) ? 1+((selected-1)&~1)+(strip&1) : selected;
}
int Mixer::insertOwner(int slot, int exceptStrip) const noexcept {
    if (!slot) return -1;
    for (int id=0; id<dcaStrip; ++id) {
        if (id==exceptStrip) continue;
        if (insertSide(id)==slot || (id==stereoStrip && insertSide(id,true)==slot)) return id;
    }
    return -1;
}
void Mixer::assignInsert(int strip,int slot) noexcept {
    if (slot<0 || slot>maxInsertSlot) return;
    auto& p=channel(strip).processing;
    p.insert=slot;
    if (!slot) return;
    const bool paired=slot<firstAuxInsertSlot && (linked(strip) || strip==stereoStrip);
    auto reserved=[&](int side) {
        return paired ? (side>0 && (side-1)/2==(slot-1)/2) : side==slot;
    };
    for (int id=0;id<dcaStrip;++id) {
        auto& current=channel(id).processing;
        if (&current!=&p && (reserved(insertSide(id)) ||
            (id==stereoStrip && reserved(insertSide(id,true))))) current.insert=0;
    }
}
void Fader::setStep(int value) noexcept { position = std::clamp(value, 0, maxStep); }
float Fader::normalized() const noexcept { return float(position) / maxStep; }
void Fader::setNormalized(float value) noexcept {
    if (std::isfinite(value))
        setStep(int(std::clamp(value, 0.f, 1.f) * (maxStep + 0.5f)));
}
float Fader::db() const noexcept {
    if (!position) return -std::numeric_limits<float>::infinity();
    if (position == unityStep) return 0.f;
    float f = normalized();
    if (f >= 0.5f) return 40 * f - 30;
    if (f >= 0.25f) return 80 * f - 50;
    if (f >= 0.0625f) return 160 * f - 70;
    return 480 * f - 90;
}
float Fader::gain() const noexcept { return position ? std::pow(10.f, db() / 20) : 0.f; }

int StereoPan::side(int id) const noexcept {
    const int room = 100 - std::abs(center);
    const int span = std::clamp(width, -room, room);
    const int left = (center - span) / 2;
    return id % 2 ? left + span : left;
}

void StereoPan::setSide(int id, int position) noexcept {
    if (side(id) == position) return;
    const int peer = side(id ^ 1);
    center = position + peer;
    width = id % 2 ? position - peer : peer - position;
}

void Mixer::setLinked(int id, bool enabled) {
    if (id < 0 || id >= stereoStrip || linked(id) == enabled) return;
    const int left = id & ~1;
    auto& pans = pairPans[left / 2];
    if (enabled) {
        pans = {};
    } else {
        auto unlink = [](const StereoPan& pan, int& leftPan, int& rightPan) {
            leftPan = pan.side(0);
            rightPan = pan.side(1);
            if (leftPan == -50 && rightPan == 50) leftPan = rightPan = 0;
        };
        unlink(pans.main, channels[left].pan, channels[left+1].pan);
        for (int k = 0; k < sendCount(left); k += 2)
            unlink(pans.at(k), channels[left].sends[k].pan, channels[left+1].sends[k].pan);
    }
    links[left / 2] = enabled;
    if (enabled) {
        assignInsert(left, channels[left].processing.insert);
    } else {
        auto& restored = channels[left+1].processing.insert;
        if (insertOwner(restored,left+1)>=0) restored=0;
    }
}

int Mixer::sidePan(int id, int k) const noexcept {
    if (linked(id)) return pairPans[id / 2].at(k).side(id);
    return k < 0 ? channels[id].pan : send(id,k).pan;
}

void Mixer::setSidePan(int id, int position, int k) noexcept {
    if (linked(id)) pairPans[id / 2].at(k).setSide(id,position);
    else if (k < 0) channels[id].pan = position;
    else send(id,k).pan = position;
}

int Mixer::pan(int id, int k) const noexcept {
    return linked(id) ? pairPans[id / 2].at(k).center / 2 : sidePan(id,k);
}

void Mixer::setPan(int id, int position, int k) noexcept {
    position = std::clamp(position,-50,50);
    if (linked(id)) pairPans[id / 2].at(k).center = 2 * position;
    else setSidePan(id,position,k);
}

Stereo panGains(int pan) noexcept {
    constexpr float gain = 1.f;
    if (pan <= -50) return {gain, 0};
    if (pan >= 50) return {0, gain};
    float angle = (pan + 50) * ((math::pi<float> / 2) / 100);
    return {gain * std::cos(angle), gain * std::sin(angle)};
}
Mixer::Mixer() {
    constexpr int types[] = {fxdsp::VintageRoom,fxdsp::Hall,fxdsp::StereoDelay,fxdsp::Chorus,
        fxdsp::DualGEQ,fxdsp::DualGEQ,fxdsp::DualGEQ,fxdsp::GEQ};
    constexpr const char* parameters[] = {"20 1.94 24 30 22 0 1.10 0.69 97 10k4 28 34 OFF",
        "20 1.57 60 5k74 25 0 83 7k2 0.95 25 50 30", "100 395 ST 1 1 13 10 20k0 97 30 30 20k0",
        "2.62 15 15 19.9 19.9 100 97 15k1 120 100 85"};
    std::string flatEq="0";
    for (int j=1;j<64;++j) flatEq+=" 0";
    for (int i=0;i<8;++i) {
        effects[i].type=types[i];
        setEffectParameters(effects[i],i<4 ? parameters[i] : flatEq);
    }
    oscillator.level.setStep(192); // -40.0 dB
    for (int i = 0; i < fxStrip; ++i)
        sourceSlot[i] = i + 1;
    for (int i = 0; i < stripCount; ++i) {
        auto& ch = channels[i];
        ch.mainLR = i < busStrip;
        if (i < busStrip) ch.taps = busPresets[0].taps();
        else ch.taps.fill(Tap::postFader);
    }
    for (int i = 0; i < 8; ++i) {
        channels[fxStrip + i].pan = i % 2 ? 50 : -50;
        fxFeed[i] = 13 + i / 2;
    }
    for (int id = auxStrip + 6; id < busStrip; id += 2) links[id / 2] = true;
    channels[38].pan = -50;
    channels[39].pan = 50;
    for (int i = 0; i < 16; ++i) {
        outputs[i].signal = busOut + i;
        outputs[p16Patch + i] = {directOut + i, Tap::preEq};
    }
    outputs[6].signal = outputs[14].signal = mainL;
    outputs[7].signal = outputs[15].signal = mainR;
    digital.fill(Bank::out1);
    digital[0] = Bank::local1;
    digital[1] = Bank::local9;
    digital[2] = Bank::aesA1;
    digital[3] = Bank::aesA9;
    for (int start : {4, 10}) {
        digital[start + 1] = digital[start + 3] = Bank::out9;
        digital[start + 4] = Bank::p16_1;
        digital[start + 5] = Bank::p16_9;
    }
}
int Mixer::input(int strip) const noexcept {
    if (strip >= fxStrip) return strip < busStrip ? fxSource + strip - fxStrip : silentSource;
    return slotInput(sourceSlot[strip]);
}
int Mixer::slotInput(int number) const noexcept {
    int slot = number - 1;
    if (slot >= busStrip) return busSource + slot - busStrip;
    if (slot < 0) return silentSource;
    const auto& patch = inputPatch();
    if (slot < channelCount)
        return availableSource(rawSource(bankSource(patch.banks[slot / 8], slot % 8)));
    int lane = slot - auxStrip;
    if (patch.auxRemap && lane < 2 + 2 * ((patch.auxRemap - 1) % 3)) {
        constexpr Bank starts[] = {Bank::local1, Bank::aesA1, Bank::aesB1, Bank::card1, Bank::userIn1};
        return availableSource(rawSource(bankSource(starts[(patch.auxRemap - 1) / 3], lane)));
    }
    return auxSource + slot - auxStrip;
}
int Mixer::rawSource(int code) noexcept {
    if (code > 0 && code <= 166) return code - 1;
    return code == 168 ? talkSource : silentSource; // The Rack has only external talkback.
}
int Mixer::bankSource(Bank bank, int lane) const noexcept {
    if (int(bank) < bankCount) return 1 + firstInput(bank) + lane;
    if (bank >= Bank::userIn1) return userIn[(int(bank) - int(Bank::userIn1)) * 8 + lane];
    if (bank >= Bank::userOut1) return userOut[(int(bank) - int(Bank::userOut1)) * 8 + lane];
    if (bank == Bank::auxTalk) return 161 + lane;
    // Out 1-16, P16 1-16 and Aux Out 1-6 / Monitor L/R are consecutive.
    return 169 + (int(bank) - int(Bank::out1)) * 8 + lane;
}
} // namespace x32
