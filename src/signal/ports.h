#pragma once
#include "rta.h"
#include "signal_path.h"
#include <algorithm>
#include <optional>
#include <string>

namespace x32 {
// Order within each group matches the channel numbers on the chassis.
enum Socket : int {
    xlrIn = 0,
    auxIn = xlrIn + localCount,
    rcaIn = auxIn + 6,
    talkback = rcaIn + 2,
    xlrOut,
    auxOut = xlrOut + 8,
    rcaOut = auxOut + 6,
    monitorL = rcaOut + 2,
    monitorR,
    phones,
    aesInA,
    aesInB = aesInA + 48,
    cardIn = aesInB + 48,
    aesOutA = cardIn + 32,
    aesOutB = aesOutA + 48,
    cardOut = aesOutB + 48,
    p16Out = cardOut + 32,
    socketCount = p16Out + 16
};
inline bool captureSocket(int port) { return port < xlrOut || (port >= aesInA && port < aesOutA); }
inline int socketWidth(int port) { return port == phones ? 2 : 1; }
std::wstring socketName(int port);
int jackPairFirst(int port);

enum class PlugFinish : unsigned char { smooth, ribbed, metal };

struct Connections {
    Connections() { channel.fill(-1); }
    // First device channel index. -1 denotes an unassigned jack.
    std::array<int, socketCount> channel;
    std::array<PlugFinish, phones> rearFinish{};
    void assign(int port, int firstChannel);
    bool canAssignPair(int port, int channelIndex, int deviceChannels) const;
    void assignPair(int port, int channelIndex, int deviceChannels);
    void unplug(int port);
    bool used(bool capture) const;
    bool outputInUse(int first, int width, int exceptPort = -1) const;
    bool available(int port, int first, int count) const;
};
struct MeterLevels {
    std::array<float,Automix::inputs> automixReduction{};
    std::array<GainReduction, dcaStrip> reduction{};
    std::array<float, dcaStrip> strips{}, post{};
    std::array<std::array<float,16>, dcaStrip> sends{};
    std::array<float, patchCount> outputs{};
    std::array<float, fxStrip> inputs{};
    std::array<float, 16> fxInputs{}, fxOutputs{};
    std::array<std::array<float,5>,16> fxBands{};
    std::array<StereoProducts,effectRackSlots> fxPhase{};
    std::array<float,2*effectRackSlots> fxGainReduction{}; // Linear attenuation: zero is unity gain.
    Spectrum::Row rta{};
    RtaTap rtaTap;
    std::array<float,2> usbRecord{}, usbPlay{};
    Stereo monitor{};
    float mono{}, oscillator{}, talkLevel{}, talkReduction{};
};
struct PortLevels {
    MeterLevels meters;
    Stereo main;
    float selected{};
    std::array<float, socketCount> sockets{};
};
// Both branches process the same device input during settings changes.
struct PortTransition {
    static constexpr unsigned duration = sampleRate48k / 200; // 5 ms
    PortTransition() { history.reset(); }
    Mixer previous;
    ProcessingHistory history;
    AudioBlock block;
    unsigned remaining = 0;
    void start(const Mixer& current, const Mixer& next, ProcessingHistory& state);
};
// The UI can replace the pending mix while the audio thread finishes a transition.
class LiveMix {
public:
    const Mixer& current() const { return active; }
    void reset(const Mixer& mixer);
    void update(const Mixer& mixer);
    void apply(PortTransition* transition, ProcessingHistory& history);
private:
    Mixer active;
    std::optional<Mixer> pending;
};
struct UsbPlaybackFeed {
    virtual void read(Plane& left, Plane& right, unsigned frames) noexcept = 0;
protected:
    ~UsbPlaybackFeed() = default;
};
struct UsbRecordFeed {
    virtual void append(const float* left, const float* right, unsigned frames) noexcept = 0;
protected:
    ~UsbRecordFeed() = default;
};
using CardPlanes = std::array<Plane,channelCount>;
struct CardPort {
    virtual bool receive(CardPlanes& playback, unsigned frames) = 0;
    virtual void send(const CardPlanes& record, unsigned frames) = 0;
protected:
    ~CardPort() = default;
};
// Buffers contain contiguous channel planes of the specified frame count.
PortLevels renderPorts(const Connections& cables, const Mixer& mix, const Inputs& sources,
                       int selectedChannel, std::size_t position, const float* input, float* output,
                       unsigned outputChannels, unsigned frames, Stereo* main = nullptr,
                       ProcessingHistory* history = nullptr, PortTransition* transition = nullptr,
                       Analyzer* analyzer = nullptr, RtaTap tap = {},
                       Analyzer* remoteAnalyzer = nullptr, RtaTap remoteTap = {}, UsbRecordFeed* recorder = nullptr,
                       UsbPlaybackFeed* player = nullptr, CardPort* card = nullptr);
} // namespace x32
