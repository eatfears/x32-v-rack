#include "scenes.h"
#include <algorithm>
#include <iterator>

namespace x32 {
std::array<unsigned, 2> SceneMidi::messages() const {
    unsigned status = unsigned(channel), data = unsigned(number) << 8, velocity = unsigned(value) << 16;
    switch (type) {
    case program: return {0xc0u | status | data, 0};
    case controller: return {0xb0u | status | data | velocity, 0};
    case note: return {0x90u | status | data | velocity, 0x80u | status | data};
    default: return {};
    }
}

std::optional<Cue> Show::cue(int index) const {
    if (independentCues) {
        auto it=cues.find(index);
        if (it!=cues.end()) return it->second;
    } else if (index>=0 && index<int(slots.size()) && slots[index].mix) {
        const auto& slot=slots[index];
        return Cue{(index+1)*Cue::mainIndex,index,-1,slot.skip,slot.name,slot.midi};
    }
    return std::nullopt;
}

void Show::detachCues() {
    if (independentCues) return;
    for (int i=0;i<int(slots.size());++i)
        if (auto item=cue(i)) cues.emplace(i,std::move(*item));
    independentCues=true;
}

int Show::adjacentCueRow(int from,int direction) const {
    if (independentCues) {
        if (direction>0) {
            auto next=cues.upper_bound(from);
            return next==cues.end() ? -1 : next->first;
        }
        auto next=cues.lower_bound(from);
        return next==cues.begin() ? -1 : std::prev(next)->first;
    }
    int start=direction>0 ? from+1 : std::min(from-1,int(slots.size())-1);
    for (int i=start;i>=0 && i<int(slots.size());i+=direction)
        if (slots[i].mix) return i;
    return -1;
}

int Show::next(int from) const {
    for (int i = from + 1; i < int(slots.size()); ++i)
        if (slots[i].mix && !slots[i].skip) return i;
    return -1;
}

namespace {
bool bit(int mask, int index) { return (mask & (1 << index)) != 0; }
void keepDynamics(Processing& p, const Processing& old) {
    p.gate = old.gate;
    p.gateKey = old.gateKey;
    p.gateMode = old.gateMode;
    p.gateThreshold = old.gateThreshold;
    p.range = old.range;
    p.compressor = old.compressor;
    p.dynKey = old.dynKey;
    p.compThreshold = old.compThreshold;
    p.ratio = old.ratio;
    p.knee = old.knee;
    p.makeup = old.makeup;
    p.expand = old.expand;
    p.rms = old.rms;
    p.logarithmic = old.logarithmic;
    p.autoTime = old.autoTime;
    p.wetSteps = old.wetSteps;
    p.dynamicsPost = old.dynamicsPost;
}
}

void Show::recall(int slot, Mixer& live, x32::ConsoleSetup& setup) const {
    const auto& scene = slots.at(slot);
    if (!scene.mix) return;
    auto next = scene.mix->mixer;
    next.usbRecordRoutes = live.usbRecordRoutes;
    next.usbTrimHalfDb = live.usbTrimHalfDb;
    next.playbackFolder = live.playbackFolder;
    auto strips = scene.mix->strips;
    auto safe = [&](SceneSafe group) { return bit(scene.safes, group); };
    auto stripSafe = [&](int id) { return bit(channels[id / 16], id % 16); };
    bool config = safe(configSafe) || bit(parameters[3], consoleConfiguration);
    bool solo = bit(parameters[3], consoleSolo);
    if (safe(routingSafe) || bit(parameters[3], consoleRouting)) {
        next.record = live.record;
        next.play = live.play;
        next.playback = live.playback;
        next.userIn = live.userIn;
        next.digital = live.digital;
        next.xlrBanks = live.xlrBanks;
    }
    if (safe(patchSafe) || bit(parameters[3], consolePatch)) {
        next.outputs = live.outputs;
        next.outputDelays = live.outputDelays;
        next.iq = live.iq;
        next.userOut = live.userOut;
    }
    if (bit(parameters[3], consoleUserIn)) next.userIn=live.userIn;
    if (bit(parameters[3], consoleUserOut)) next.userOut=live.userOut;
    if (config) {
        next.automix.enabled = live.automix.enabled;
        next.lcr = live.lcr;
        next.mutedGroups = live.mutedGroups;
    }
    if (solo || config) {
        next.monitorGain = live.monitorGain;
        next.monitorSource = live.monitorSource;
        next.sourceTrimHalfDb = live.sourceTrimHalfDb;
        next.dimDb = live.dimDb;
        next.monitorMute = live.monitorMute;
        next.monitorMono = live.monitorMono;
        next.monitorDim = live.monitorDim;
        next.dimPfl = live.dimPfl;
        next.monitorDelay = live.monitorDelay;
        next.soloOptions = live.soloOptions;
    }
    if (safe(talkSafe)) {
        next.talkDest = live.talkDest;
        next.talkDestB = live.talkDestB;
        next.talkTrim = live.talkTrim;
        next.talkLatch = live.talkLatch;
        next.talkDim = live.talkDim;
    }
    // Physical knobs, sample rate, card, indicators and held keys belong to the console.
    next.monitorLevel = live.monitorLevel;
    next.talkLevel = live.talkLevel;
    next.rateIndex = live.rateIndex;
    next.cardMode = live.cardMode;
    next.rta = live.rta;
    next.lampOn = live.lampOn;
    next.lampBrightness = live.lampBrightness;
    next.keySoloStrip = live.keySoloStrip;
    next.keySoloGate = live.keySoloGate;
    next.talkActive = live.talkActive;
    next.talkActiveB = live.talkActiveB;
    next.oscillator.enabled = live.oscillator.enabled;
    if (config) next.oscillator = live.oscillator;

    for (int i = 0; i < int(next.fxFeed.size()); ++i)
        if (safe(effectsSafe) || bit(channels[5], i/2)) next.fxFeed[i] = live.fxFeed[i];
    for (int i = 0; i < int(next.effects.size()); ++i)
        if (safe(effectsSafe) || bit(channels[5],i)) next.effects[i] = live.effects[i];
    bool protectHA = safe(preampSafe) || bit(parameters[0], scopeHeadAmpOrSends);
    if (protectHA) {
        next.headAmp = live.headAmp;
        next.phantom = live.phantom;
    }
    std::array<bool, stripCount> keepInsert{};
    for (int id = 0; id < stripCount; ++id) {
        bool input = id < busStrip;
        int mask = parameters[input ? 0 : 2];
        bool whole = stripSafe(id) || (!input && safe(busesSafe));
        if (id < stereoStrip && live.linked(id) && stripSafe(id ^ 1)) whole = true;
        bool processing = whole || (input && safe(processingSafe));
        if (id<Automix::inputs && (processing || bit(mask,scopeConfiguration))) {
            next.automix.group[id]=live.automix.group[id];
            next.automix.weight[id]=live.automix.weight[id];
        }
        auto& ch = next.channels[id];
        auto& p = ch.processing;
        const auto& old = live.channels[id];
        const auto& op = old.processing;
        if (id < stereoStrip && (whole || config || bit(mask, scopeConfiguration) || stripSafe(id ^ 1) ||
                                 scene.mix->missingLinks[id/2]))
            next.links[id/2] = live.links[id/2];
        if (whole || config || bit(mask, scopeConfiguration)) {
            strips[id] = setup.strips[id];
            if (id < fxStrip) next.sourceSlot[id] = live.sourceSlot[id];
            p.delay = op.delay;
            p.delayTenths = op.delayTenths;
        }
        if (whole || protectHA || (input && bit(mask, scopeConfiguration))) {
            p.trimStep = op.trimStep;
            p.reverse = op.reverse;
            p.lowCut = op.lowCut;
            p.lowCutStep = op.lowCutStep;
        }
        if (whole && id < channelCount) {
            // Gain belongs to the physical input, which can feed multiple strips.
            int src = live.input(id);
            if (src < localCount) {
                next.headAmp[src] = live.headAmp[src];
                next.phantom[src] = live.phantom[src];
            }
        }
        if (processing || bit(mask, scopeEqualizer)) { p.eq = op.eq; p.bands = op.bands; }
        if (processing || bit(mask, scopeDynamics)) keepDynamics(p, op);
        auto fxProtected = [&](int insert) {
            return insert > 0 && insert < firstAuxInsertSlot && (safe(effectsSafe) || bit(channels[5], (insert-1)/2));
        };
        if (processing || bit(mask, scopeInsert) || fxProtected(op.insert) || fxProtected(p.insert)) {
            p.insert = op.insert;
            p.insertPost = op.insertPost;
            p.insertOn = op.insertOn;
            keepInsert[id] = true;
        }
        if (whole || bit(mask, scopeGroups)) { p.muteMask = op.muteMask; ch.dcaMask = old.dcaMask; }
        if (whole || bit(mask, scopeFader)) {
            ch.level.fader = old.level.fader;
            ch.pan = old.pan;
            ch.monoLevel = old.monoLevel;
            if (id < stereoStrip) next.pairPans[id/2].main = live.pairPans[id/2].main;
            if (id == stereoStrip) next.master.fader = live.master.fader;
        }
        if (whole || bit(mask, scopeMute)) {
            ch.level.on = old.level.on;
            ch.mainLR = old.mainLR;
            ch.mono = old.mono;
            if (id == stereoStrip) next.master.on = live.master.on;
        }
        if (whole || solo) ch.solo = old.solo;
        for (int k = 0; k < sendCount(id); ++k) {
            bool keep = whole || (input ? bit(parameters[1], k) : bit(mask, scopeHeadAmpOrSends));
            if (keep) {
                if (id < stereoStrip) next.pairPans[id/2].sends[k/2] = live.pairPans[id/2].sends[k/2];
                ch.sends[k] = old.sends[k];
                ch.taps[k/2] = old.taps[k/2];
                int owner = live.sendIndex(id,k);
                ch.sends[owner] = old.sends[owner];
            } else if (bit(mask, scopeMute)) ch.sends[k].level.on = old.sends[k].level.on;
        }
    }
    // A recalled link shares the left insert and can claim a second FX side.
    // Keep the strips independent if linking would displace a safe assignment.
    for (int left = 0; left < stereoStrip; left += 2) {
        if (live.linked(left) || !next.linked(left)) continue;
        const int right = left + 1;
        const int rightSide = next.insertSide(right);
        const int owner = live.insertOwner(rightSide);
        const bool takesSafeSide = owner >= 0 && owner != left && owner != right && keepInsert[live.owner(owner)];
        if ((keepInsert[left] && (next.insertSide(left) != live.insertSide(left) || takesSafeSide)) ||
            (keepInsert[right] && rightSide != live.insertSide(right)))
            next.links[left/2] = false;
    }
    std::array<bool, maxInsertSlot + 1> protectedInsert{};
    for (int id = 0; id < dcaStrip; ++id) {
        if (!keepInsert[next.owner(id)]) continue;
        protectedInsert[next.insertSide(id)] = true;
        if (id == stereoStrip) protectedInsert[next.insertSide(id,true)] = true;
    }
    for (int id = 0; id < dcaStrip; ++id) {
        if (keepInsert[next.owner(id)]) continue;
        if (protectedInsert[next.insertSide(id)] ||
            (id == stereoStrip && protectedInsert[next.insertSide(id,true)]))
            next.channel(id).processing.insert = 0;
    }
    if (!config && !safe(busesSafe)) setup.busPreset = scene.mix->busPreset;
    if (!config) setup.linkPreferences = scene.mix->linkPreferences;
    if (setup.preferences & (1<<7)) {
        next.master.fader = live.master.fader;
        next.channels[monoStrip].level.fader = live.channels[monoStrip].level.fader;
    }
    setup.strips = std::move(strips);
    live = next;
}
}
