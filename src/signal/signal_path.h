#pragma once
#include "mixer.h"
#include <cstddef>
#include <memory>
#include <vector>

namespace x32 {
constexpr unsigned blockSize = 64;
using Plane = std::array<float, blockSize>;
struct GainReduction { float gate = 0, compressor = 0; }; // dB of attenuation
// Accumulate products before normalization so callback and processing block
// boundaries do not change the correlation meter reading.
struct StereoProducts {
    float leftEnergy=0,rightEnergy=0,cross=0;
};
struct AudioBlock {
    std::array<GainReduction, dcaStrip> reduction{};
    std::array<float,Automix::inputs> automixReduction{};
    std::array<Plane, dcaStrip> pre{}, preEq{}, postEq{}, preFader{}, post{};
    std::array<std::array<float,16>, dcaStrip> sendPeaks{};
    std::array<Plane,auxInsertCount> auxInsert{};
    Plane left{}, right{}, preLeft{}, preRight{}, monitorLeft{}, monitorRight{};
    Plane speakerLeft{}, speakerRight{};
    float oscillatorPeak = 0, talkPeak = 0, talkReduction = 0;
    Plane mainPreEqRight{}, mainPostEqRight{}, geqOutput{};
    std::array<Plane, 16> fxInputs{};
    std::array<float,16> fxInsertOutputPeaks{};
    std::array<std::array<float,5>,16> fxBands{};
    std::array<StereoProducts,effectRackSlots> fxPhase{};
    std::array<float,2*effectRackSlots> fxGainReduction{}; // Linear attenuation: zero is unity gain.
    std::array<Plane,2> usbRecord{};
    std::array<Plane, patchCount> patched{};
};
using LiveInputs = std::array<const float*, sourceCount>;
// History belongs to the playback or export stream. Copying mixer settings
// must preserve filter state and keep delay histories separate.
class ProcessingHistory {
public:
    ProcessingHistory();
    ~ProcessingHistory();
    static constexpr int maxDelay = sampleRate48k / 2;
    void reset();
    void setRate(unsigned rate);
    void startTransition(const Mixer& previous, const Mixer& next, ProcessingHistory& tail, unsigned frames);
    void input(int strip, const Processing&, Plane&, unsigned frames);
    void delayOutput(int output, const OutputDelay&, Plane&, unsigned frames);
    float dynamics(int strip, bool gating, const Processing&, Plane&, unsigned frames, Plane* solo,
                   const Plane* external = nullptr, Plane* right = nullptr, Plane* soloRight = nullptr);
    void generate(const Oscillator&, Plane&, unsigned frames);
    void talkSignal(const float* input, float gain, Plane&, AudioBlock&, unsigned frames);
    void automixGains(const Mixer&,AudioBlock&,const std::array<bool,matrixStrip>& ready,
                     std::array<Plane,Automix::inputs>& gains,unsigned frames);
    void captureKeys(const AudioBlock&, unsigned frames);
    void equalize(int strip, const Processing&, Plane&, unsigned frames);
    // Read returns before computing buses. Write slot inputs after summing.
    void readEffects(const Mixer&,std::array<Plane,16>& wet,std::array<Plane,8>& dry,unsigned frames);
    void collectEffectMeters(AudioBlock&) const;
    void processGraphic(const Mixer::Effect&,int side,Plane&,unsigned frames);
    void feedEffects(const Mixer&,const std::array<Plane,16>& inputs,const std::array<Plane,16>& wet,unsigned frames);
private:
    static constexpr int effectDelaySize=sampleRate48k*10;
    struct EffectLine {
        int cursor=0,valid=0;
        float low=0,high=0,feedbackLow=0,feedbackHigh=0;
        Plane dry{};
    };
    std::array<EffectLine,8> effectLines{};
    std::vector<float> effectMemory;
    void copyEffectHistory(const Mixer&,const Mixer&,ProcessingHistory&,unsigned frames);
    struct SlotCache;
    std::unique_ptr<SlotCache[]> rackCache;
    struct FxState {
        int type=-1;
        unsigned cursor=0, valid=0;
        double phase=0,spacePhase=0;
        unsigned random=1;
        std::array<FilterState,4> tone{};
        std::array<std::array<FilterState,8>,4> split{},keySplit{};
        std::array<std::array<FilterState,2>,4> alignment{};
        float speed=0, fast=0, slow=0, envelope=0, feedback=0;
        int hold=0, octave=0;
        float previous=0;
        std::array<float,24> filter{};
        Plane output{},lookahead{};
        std::array<float,5> bandMeter{};
        bool running=false;
    };
    struct GraphicState {
        std::array<PeakingFilter,31> bands{};
        std::array<FilterState,31> state{};
        std::array<float,32> settings{};
        float gain=1;
        int type=-1;
        std::array<int,31> active{};
        int count=0;
    };
    std::vector<GraphicState> graphic=std::vector<GraphicState>(16);
    std::vector<FxState> rackState=std::vector<FxState>(16);
    std::vector<float> rackMemory;
    const float* priorEffectMemory=nullptr;
    std::array<unsigned,16> forkPosition{};
    void runSlot(const Mixer&,int,const std::array<Plane,16>&,unsigned);
    unsigned rate = sampleRate48k;
    struct Strip {
        float hp1 = 0, hp2 = 0;
        struct Envelope {
            FilterState filter;
            float gain = 1, power = 0;
            int hold = 0;
            bool active = false;
        };
        Envelope gate, dyn;
        std::array<std::array<FilterState,2>,6> eq{};

    };
    struct DelayLine { int cursor = 0, valid = 0; };
    std::array<DelayLine, channelCount + auxPatch + 2> lines{};
    double oscillatorPhase = 0;
    unsigned noiseState = 1;
    std::array<float, 3> pink{};
    float talkEnvelope = 0;
    std::array<float,Automix::inputs> micEnvelope{};
    void delay(int line, int samples, Plane&, unsigned frames);
    std::array<Strip, dcaStrip + 1> strips{}; // The last history holds the right side of Main LR.
    struct EqCoefficients {
        EqBand settings{-1}; // Console band frequency positions range from 0 to 200.
        std::array<PeakingFilter,2> stages;
    };
    struct StripCoefficients {
        std::array<EqCoefficients,6> eq;
        DynamicsCurve gate, compressor;
    };
    // Each mix branch has its own cache. Copy only signal history on transition.
    std::vector<StripCoefficients> stripCoefficients = std::vector<StripCoefficients>(dcaStrip + 1);
    std::array<Plane, matrixStrip> keys{};
    unsigned keyCursor = 0;
    std::vector<float> memory;
};
struct Clip : std::vector<float> {
    using std::vector<float>::vector;
    unsigned rate = sampleRate48k;
    std::size_t framesAt(unsigned outputRate) const noexcept;
    void readLoop(std::size_t position, unsigned outputRate, float* output, unsigned count) const;
};
struct Inputs {
    std::array<Clip, 2> usb;
    std::array<std::array<Clip, 2>, 4> fxReturns;
    std::array<Clip, localCount> local;
    std::array<Clip, channelCount> card;
    const Clip& clip(const Mixer& mixer, int channel) const noexcept;
    const Clip& sourceClip(int source) const noexcept;
    void process(const Mixer&, std::size_t position, AudioBlock&, unsigned frames,
                 const LiveInputs& live = {}, ProcessingHistory* history = nullptr, int geqSide=-1) const;
    void render(const Mixer&, std::size_t position, Stereo*, std::size_t frames,
                ProcessingHistory* history = nullptr) const;
    std::size_t outputLength(const Mixer&, int signal) const noexcept;
    std::size_t mixLength(const Mixer& mixer) const noexcept;
};
} // namespace x32
