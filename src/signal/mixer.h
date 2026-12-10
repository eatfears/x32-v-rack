#pragma once
#include "effects/effect_settings.h"
#include "processing/channel_processing.h"
#include <array>

namespace x32 {
constexpr int channelCount = 32, localCount = 16, bankSize = 8;
constexpr int auxStrip = 32, fxStrip = 40, busStrip = 48, matrixStrip = 64;
constexpr int stereoStrip = 70, monoStrip = 71, dcaStrip = 72, stripCount = 80;
// Bank values also select groups of eight digital outputs.
enum class Bank {
    local1,
    local9,
    local17,
    local25,
    aesA1,
    aesA9,
    aesA17,
    aesA25,
    aesA33,
    aesA41,
    aesB1,
    aesB9,
    aesB17,
    aesB25,
    aesB33,
    aesB41,
    card1,
    card9,
    card17,
    card25,
    out1,
    out9,
    p16_1,
    p16_9,
    auxMonitor, auxTalk, userOut1, userOut9, userOut17, userOut25, userOut33, userOut41,
    userIn1, userIn9, userIn17, userIn25
};
constexpr int bankCount = int(Bank::out1), outputBankCount = int(Bank::userIn25) + 1;
constexpr int inputBankCount = 24;
// OSC numbers User In from 20 on inputs and 32 on outputs.
constexpr Bank inputBank(int code) {
    return code < bankCount ? Bank(code) : Bank(int(Bank::userIn1) + code - bankCount);
}
constexpr int inputBankCode(Bank bank) {
    return bank < Bank::userIn1 ? int(bank) : bankCount + int(bank) - int(Bank::userIn1);
}
struct InputPatch {
    std::array<Bank, 4> banks;
    int auxRemap = 0;
};
enum Source {
    localSource,
    aesA = 32,
    aesB = 80,
    cardSource = 128,
    auxSource = 160,
    usbSource = 166,
    fxSource = 168,
    talkSource = 176,
    busSource,
    silentSource = busSource + 16,
    sourceCount
};
int firstInput(Bank bank) noexcept;
enum class Tap { input, preEq, postEq, preFader, postFader, subgroup };
struct BusPreset {
    int pre, subgroups;
    int post() const { return 16 - pre - subgroups; }
    std::array<Tap,8> taps() const {
        std::array<Tap,8> result{};
        for (int pair = 0; pair < 8; ++pair)
            result[pair] = pair*2 < pre ? Tap::postEq : pair*2 < pre+subgroups ? Tap::subgroup : Tap::postFader;
        return result;
    }
};
inline constexpr BusPreset busPresets[] = {{8,0},{8,4},{6,6},{4,8},{10,0}};
enum OutputSignal {
    off,
    mainL,
    mainR,
    mainMono,
    busOut,
    matrixOut = busOut + 16,
    directOut = matrixOut + 6,
    listenL = directOut + busStrip,
    listenR,
    talkOut,
    signalCount
};
constexpr int usbCardOut1 = signalCount;
constexpr int outPatch = 0, auxPatch = 16, p16Patch = 22, aesPatch = 38, patchCount = 40;
constexpr int effectRackSlots = 8;
constexpr int firstAuxInsertSlot = 1 + 2 * effectRackSlots; // Off, then L/R for each rack slot.
constexpr int auxInsertCount = p16Patch - auxPatch;
constexpr int maxInsertSlot = firstAuxInsertSlot + auxInsertCount - 1;
// User Out codes through 168 select inputs, 169-206 select patches and 207/208 select Monitor L/R.
constexpr int outputPatchIndex(int code) {
    if (code < 169 || code > 206) return -1;
    return code < 185 ? outPatch + code - 169 : code < 201 ? p16Patch + code - 185 : auxPatch + code - 201;
}
struct OutputRoute {
    int signal = off;
    Tap tap = Tap::postFader;
    bool followMute = false, invert = false;
    int position() const { return 2 * int(tap) + int(followMute && tap != Tap::postFader); }
    void setPosition(int pos) { tap = Tap(pos / 2); followMute = (pos % 2) != 0; }
};
struct IqSpeaker {
    int group = 0, speaker = 0, eq = 0, model = 0;
    static constexpr int modelCount[] = {1,6,5,8,8,4,5};
};
struct OutputDelay {
    bool on = false;
    int tenths = 3;
    int samples(unsigned rate = sampleRate48k) const noexcept;
};
// Fader positions match the X32 scale. Zero means silence.
class Fader {
public:
    static constexpr int maxStep = 1023;
    int step() const noexcept { return position; }
    void setStep(int value) noexcept;
    float normalized() const noexcept;
    void setNormalized(float value) noexcept;
    float db() const noexcept;
    float gain() const noexcept;
private:
    static constexpr int unityStep = 767;
    int position = unityStep; // 0.0 dB
};

struct Level {
    Fader fader;
    bool on = true;
    float gain() const noexcept { return on ? fader.gain() : 0.f; }
};

struct Stereo { float left = 0, right = 0; };
Stereo panGains(int pan) noexcept;
struct StereoPan {
    // Doubling the center preserves the half-step between adjacent L and R positions.
    int center = 0, width = 100;
    int side(int id) const noexcept;
    void setSide(int id, int position) noexcept;
};
struct Channel {
    Processing processing;
    Level level;
    bool mainLR = true;
    int pan = 0; // -50 to +50 steps, displayed as L100 to R100 on the X32.
    bool mono = false, solo = false;
    Fader monoLevel;
    unsigned dcaMask = 0;
    struct Send {
        Send() { level.fader.setStep(0); }
        Level level;
        int pan = 0;
        bool panFollow = false;
    };
    std::array<Send, 16> sends;
    std::array<Tap, 8> taps{};
};
constexpr int sendCount(int strip) {
    return strip < busStrip ? 16
                            : (strip < matrixStrip || strip == stereoStrip || strip == monoStrip ? 6 : 0);
}
enum SoloOption { exclusive, soloFollowsSelect, selectFollowsSolo, channelAfl, busAfl, dcaAfl, masterControl, soloOptionCount };
// Oscillator destinations continue the MixBus range 0..15 with the main and matrix buses.
constexpr int oscMainL = 16, oscMainR = 17, oscMainLR = 18, oscMainMC = 19, oscMatrix = 20;
struct Oscillator {
    Fader level;
    std::array<int, 2> frequency{28, 104}; // 20 Hz to 20 kHz in 120 logarithmic intervals.
    int type = 0, destination = 0;
    bool alternate = false, enabled = false;
    float hz(int index) const;
};
struct Automix {
    static constexpr int inputs=8, groups=2, maxWeight=24; // Half-dB steps from unity.
    static constexpr const char* names[]={"OFF","X","Y"};
    std::array<bool,groups> enabled{};
    std::array<int,inputs> group{}, weight{};
    bool active(int ch) const { return group[ch] && enabled[group[ch]-1]; }
};
struct Mixer {
    Automix automix;
    Mixer();
    int rateIndex = 0;
    unsigned rate() const { return rateIndex ? sampleRate44k1 : sampleRate48k; }
    bool sameAudioSettings(const Mixer&) const;
    std::array<Channel, stripCount> channels{};
    Level master;
    bool lcr = false;
    int cardMode = 0;
    // X-USB menu directions are relative to the DAW.
    static constexpr int usbChannels[][2] = {{32,32},{16,16},{32,8},{8,32},{8,8},{2,2}};
    int availableSource(int source) const noexcept {
        return source >= cardSource + usbChannels[cardMode][1] && source < auxSource ? silentSource : source;
    }
    struct RtaSettings {
        bool eqPre = false, eqSpec = false, meterPre = false, meterSpec = false, autoGain = true;
        bool soloPriority = false, geqSource = false, geqPost = false, geqSpec = false;
        bool peakDetector = true, colouredBars = true;
        static constexpr int maxDecay = 18, maxHold = 8;
        int decay = 6, peakHold = 0;
        float decaySeconds() const;
        int options() const {
            return int(eqPre) | (eqSpec<<1) | (geqSource<<2) | (geqPost<<3) | (geqSpec<<4) | (soloPriority<<5);
        }
        void setOptions(int bits) {
            eqPre=bits&1; eqSpec=bits&2; geqSource=bits&4; geqPost=bits&8; geqSpec=bits&16; soloPriority=bits&32;
        }
        int visibility = 6, gain = 5, source = 0;
        int opacity() const { return visibility ? 20 + 5 * visibility : 0; }
    } rta;
    std::array<bool, stereoStrip / 2> links{};
    struct PairPans {
        StereoPan main;
        std::array<StereoPan, 8> sends{};
        StereoPan& at(int send) { return send < 0 ? main : sends[send / 2]; }
        const StereoPan& at(int send) const { return send < 0 ? main : sends[send / 2]; }
    };
    std::array<PairPans, stereoStrip / 2> pairPans{};
    bool linked(int id) const { return id < stereoStrip && links[id / 2]; }
    void setLinked(int id, bool enabled);
    int owner(int id) const { return linked(id) ? id & ~1 : id; }
    Channel& channel(int id) { return channels[owner(id)]; }
    const Channel& channel(int id) const { return channels[owner(id)]; }
    int pan(int id, int send = -1) const noexcept;
    void setPan(int id, int position, int send = -1) noexcept;
    int sidePan(int id, int send = -1) const noexcept;
    int effectiveSendPan(int id, int k) const noexcept {
        return send(id,k).panFollow ? sidePan(id) : sidePan(id,k);
    }
    void setSidePan(int id, int position, int send = -1) noexcept;
    int sendIndex(int id, int send) const {
        return linked((id < busStrip ? busStrip : matrixStrip) + send) ? send & ~1 : send;
    }
    Channel::Send& send(int id, int k) { return channel(id).sends[sendIndex(id, k)]; }
    const Channel::Send& send(int id, int k) const { return channel(id).sends[sendIndex(id, k)]; }

    std::array<bool, localCount> phantom{};
    std::array<int, localCount> headAmp{}; // Tenths of a dB, shared jack preamp.
    int keySoloStrip = -1;
    bool keySoloGate = false;
    unsigned mutedGroups = 0;
    float gainDb(int strip) const noexcept;
    void adjustGain(int strip, int steps) noexcept;
    void assignInsert(int strip,int slot) noexcept;
    int insertSide(int strip,bool rightMain=false) const noexcept;
    int insertOwner(int slot, int exceptStrip = -1) const noexcept;
    InputPatch record{{Bank::local1, Bank::local9, Bank::aesA1, Bank::aesA9}};
    InputPatch play{{Bank::card1, Bank::card9, Bank::card17, Bank::card25}};
    bool playback = false;
    InputPatch& inputPatch() { return playback ? play : record; }
    const InputPatch& inputPatch() const { return playback ? play : record; }
    std::array<int, 32> userIn{};
    std::array<int, 48> userOut{};
    std::array<Bank, 4> xlrBanks{Bank::out1, Bank::out1, Bank::out9, Bank::out9};
    // Shared User Out source code for the physical port and Card export.
    int bankSource(Bank bank, int lane) const noexcept;
    static int rawSource(int code) noexcept;
    // CH and AUX input patch: 0 = Off, 1..32 = In, 33..40 = Aux/USB, 41..48 = FX.
    std::array<int, fxStrip> sourceSlot{};
    std::array<OutputRoute, patchCount> outputs{};
    std::array<OutputRoute,2> usbRecordRoutes{{{mainL}, {mainR}}};
    std::array<int,2> usbTrimHalfDb{};
    bool playbackFolder = false;
    std::array<IqSpeaker,16> iq{};
    std::array<OutputDelay, auxPatch> outputDelays{};
    // Four Card, six AES50-A and six AES50-B banks of eight.
    std::array<Bank, 16> digital{};
    std::array<int, 8> fxFeed{}; // FX1L/R..FX4L/R: 0 = Insert, 1..16 = Bus, 17 = M/C.
    using Effect = EffectSettings;
    std::array<Effect,effectRackSlots> effects{};
    std::array<bool, 18> talkDest{};
    std::array<bool, 18> talkDestB{};
    std::array<Fader, 2> talkTrim;
    std::array<bool, 2> talkLatch{};
    bool talkActive = false, talkActiveB = false;
    Fader talkLevel, monitorLevel, monitorGain;
    int monitorSource = 1, sourceTrimHalfDb = 0, dimDb = -20;
    bool monitorMute = false, monitorMono = false, monitorDim = false, dimPfl = false;
    OutputDelay monitorDelay;
    std::array<bool, soloOptionCount> soloOptions{false, false, false, false, true, true, false};
    void setSolo(int strip, bool enabled);
    std::array<bool, 2> talkDim{};
    bool lampOn = false;
    int lampBrightness = 50;
    Oscillator oscillator;
    int slotInput(int slot) const noexcept;
    int input(int strip) const noexcept;
    Level& level(int strip) { return strip == stereoStrip ? master : channel(strip).level; }
    const Level& level(int strip) const { return strip == stereoStrip ? master : channel(strip).level; }
};
} // namespace x32
