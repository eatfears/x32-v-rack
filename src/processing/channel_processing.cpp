#include "channel_processing.h"
#include "math_constants.h"
#include "signal/signal_path.h"
#include <algorithm>
#include <cmath>

namespace x32 {
float Processing::lowCutHz() const noexcept {
    return 20.f * std::pow(20.f, lowCutStep / 100.f);
}
int Processing::delaySamples(unsigned rate) const noexcept {
    return int(std::lround(delayTenths * (rate / 10000.f)));
}

void ProcessingHistory::delay(int id, int delaySamples, Plane& plane, unsigned n) {
    auto& state = lines[id];
    if (delaySamples) {
        if (memory.empty())
            memory.resize(lines.size() * maxDelay);
        auto *ring = memory.data() + id * maxDelay;
        for (unsigned j = 0; j < n; ++j) {
            float input = plane[j];
            int read = (state.cursor + maxDelay - delaySamples) % maxDelay;
            plane[j] = state.valid >= delaySamples ? ring[read] : 0;
            ring[state.cursor] = input;
            state.cursor = (state.cursor + 1) % maxDelay;
            state.valid = std::min(state.valid + 1, maxDelay);
        }
    } else
        state.valid = 0;
}
void ProcessingHistory::delayOutput(int output, const OutputDelay& setting, Plane& plane, unsigned n) {
    delay(channelCount + output, setting.samples(rate), plane, n);
}
float Detector::holdMs() const { return 0.02f * std::pow(100000.f, hold/100.f); }
float Detector::releaseMs() const { return 5.f * std::pow(800.f, release/100.f); }

namespace {
// Prepare tables for both sample rates before starting the audio stream.
struct ControlCoefficients {
    struct HighPass { float b0, a1, a2; };
    std::array<HighPass,101> lowCut;
    std::array<float,121> attack;
    std::array<float,101> release;
    std::array<int,101> hold;
    std::array<float,49> makeup;
    std::array<float,61> gateGain;
    std::array<std::array<PeakingFilter,201>,9> keyFilter;

    float rmsWeight, talkRelease;
    explicit ControlCoefficients(unsigned rate) {
        rmsWeight = -std::expm1(-100.f / rate);
        talkRelease = std::exp(-10.f / rate);
        Processing p;
        for (int i = 0; i < int(lowCut.size()); ++i) {
            p.lowCutStep = i;
            float k = std::tan(math::pi<float> * p.lowCutHz() / rate);
            float b0 = 1.f / (1 + math::sqrt2<float> * k + k * k);
            lowCut[i] = {b0, 2 * (k * k - 1) * b0, (1 - math::sqrt2<float> * k + k * k) * b0};
        }
        for (int i = 0; i < int(attack.size()); ++i)
            attack[i] = i ? -std::expm1(-1000.f / (i * rate)) : 1.f;
        Detector d;
        for (int i = 0; i < int(hold.size()); ++i) {
            d.release = d.hold = i;
            release[i] = -std::expm1(-1000.f / (d.releaseMs() * rate));
            hold[i] = int(std::lround(d.holdMs() * rate / 1000.f));
        }
        for (int i = 0; i < int(makeup.size()); ++i) makeup[i] = std::pow(10.f, i / 40.f);
        for (int i = 0; i < int(gateGain.size()); ++i) gateGain[i] = std::pow(10.f, -i / 20.f);
        for (int type = 0; type < int(keyFilter.size()); ++type)
            for (int i = 0; i < int(keyFilter[type].size()); ++i)
                keyFilter[type][i] = PeakingFilter::key(type,i,rate);
    }
};
const ControlCoefficients coefficients48(sampleRate48k), coefficients44(sampleRate44k1);
const ControlCoefficients& controls(unsigned rate) { return rate == sampleRate48k ? coefficients48 : coefficients44; }
}

void ProcessingHistory::input(int id, const Processing &p, Plane &plane, unsigned n) {
    delay(id, p.delay ? p.delaySamples(rate) : 0, plane, n);
    auto &state = strips[id];
    if (p.lowCut) {
        const auto [b0,a1,a2] = controls(rate).lowCut[p.lowCutStep];
        for (unsigned j = 0; j < n; ++j) {
            float input = plane[j], out = b0 * input + state.hp1;
            state.hp1 = -2 * b0 * input - a1 * out + state.hp2;
            state.hp2 = b0 * input - a2 * out;
            plane[j] = out;
        }
    } else
        state.hp1 = state.hp2 = 0;
}
void DynamicsCurve::configure(const Processing& p, bool gating) {
    const int nextMode = gating ? p.gateMode : -1;
    const int nextThreshold = gating ? p.gateThreshold : p.compThreshold;
    if (mode == nextMode && thresholdStep == nextThreshold &&
        (gating ? range == p.range : ratio == p.ratio && knee == p.knee && expand == p.expand)) return;
    mode = nextMode;
    thresholdStep = nextThreshold;
    threshold = thresholdStep / 10.f;
    if (gating) {
        range = p.range;
    } else {
        ratio = p.ratio;
        knee = p.knee;
        expand = p.expand;
        slope = expand ? ratios[ratio]-1 : 1-1/ratios[ratio];
        width = knee*2.f;
    }
}
float DynamicsCurve::reductionDb(float inputDb) const {
    if (mode >= 0) {
        float below = threshold - inputDb;
        if (mode == 4) return below < 0 ? float(range) : 0.f;
        if (mode == 3) return below > 0 ? float(range) : 0.f;
        return std::clamp(below * (mode + 1), 0.f, float(range));
    }
    float over = inputDb - threshold;
    if (expand) over = -over;
    if (width && std::abs(over) < width/2)
        return slope*(over+width/2)*(over+width/2)/(2*width);
    return slope*std::max(over, 0.f);
}
float Processing::reductionDb(bool gating, float inputDb) const {
    DynamicsCurve curve;
    curve.configure(*this,gating);
    return curve.reductionDb(inputDb);
}
float Processing::outputDb(bool gating, float inputDb) const {
    float reduced = inputDb - reductionDb(gating,inputDb);
    if (gating) return reduced;
    float wet = wetSteps / 20.f;
    float wetGain = std::pow(10.f,(reduced - inputDb + makeup/2.f)/20);
    return inputDb + 20*std::log10(std::max(1e-8f,1.f - wet + wet*wetGain));
}
float ProcessingHistory::dynamics(int id, bool gating, const Processing &p, Plane &audio,
                                  unsigned n, Plane* solo, const Plane* external, Plane* right, Plane* soloRight) {
    auto &env = gating ? strips[id].gate : strips[id].dyn;
    bool enabled = gating ? p.gate : p.compressor;
    if (!enabled && !solo) { env = {}; return 0; }
    const auto &key = gating ? p.gateKey : p.dynKey;
    auto& curve = gating ? stripCoefficients[id].gate : stripCoefficients[id].compressor;
    curve.configure(p,gating);
    const auto& coefficients = controls(rate);
    const PeakingFilter* filter = key.filter ? &coefficients.keyFilter[key.filterType][key.frequency] : nullptr;
    if (!filter) {
        env.filter = {};
        if (right) strips[dcaStrip].dyn.filter = {};
    }
    float attack = coefficients.attack[key.attack];
    float release = coefficients.release[key.release];
    int holdSamples = coefficients.hold[key.hold];
    float makeup = gating ? 1.f : coefficients.makeup[p.makeup];
    const bool automatic = !gating && p.autoTime;
    const float wet = gating ? 1.f : p.wetSteps / 20.f;
    float minGain = 1;
    for (unsigned j = 0; j < n; ++j) {
        float detector = audio[j];
        if (key.source)
            detector = external ? (*external)[j] : keys[key.source-1][(keyCursor+j)%blockSize];
        if (filter) detector = filter->sample(detector, env.filter);
        if (solo) (*solo)[j] = detector;
        float other = detector;
        if (right) {
            other = (*right)[j];
            if (filter) other = filter->sample(other,strips[dcaStrip].dyn.filter);
            if (soloRight) (*soloRight)[j] = other;
        }
        if (!enabled) continue;
        float magnitude = std::max(std::abs(detector),std::abs(other));
        if (!gating && p.rms) {
            env.power += coefficients.rmsWeight*((detector*detector+other*other)*0.5f-env.power);
            magnitude = std::sqrt(env.power);
        }
        float db = 20*std::log10(std::max(1e-8f,magnitude));
        float reduction = curve.reductionDb(db);
        float target;
        if (reduction == 0) target = 1.f;
        else if (gating && reduction == p.range) target = coefficients.gateGain[p.range];
        else target = std::pow(10.f, -std::min(reduction, 160.f)/20);
        if (automatic) {
            // Auto mode speeds up attack and lengthens release for deeper attenuation.
            const float depth = 1.f - std::min(target, env.gain);
            attack = 1.f / (1.f + (12.f - 11.f * depth) * (rate / 1000.f));
            release = 1.f / (1.f + (60.f + 440.f * depth) * (rate / 1000.f));
            holdSamples = int((2.f + 18.f * depth) * (rate / 1000.f));
        }
        bool opens = gating && p.gateMode != 4;
        if (!env.active) {
            env.gain = opens ? coefficients.gateGain[p.range] : 1.f;
            env.active = true;
        }
        bool trigger = opens ? target > env.gain : target < env.gain;
        if (trigger || (opens ? target == 1.f : target < 1.f && target == env.gain))
            env.hold = holdSamples;
        else if (env.hold > 0) { --env.hold; target = env.gain; }
        float speed = trigger ? attack : release;
        float delta = target - env.gain;
        if (!gating && !p.logarithmic)
            env.gain += std::clamp(delta, -speed, speed);
        else
            env.gain += speed*delta;
        minGain = std::min(minGain, env.gain);
        float gain = (1.f - wet) + wet * env.gain * makeup;
        audio[j] *= gain;
        if (right) (*right)[j] *= gain;
    }
    if (!enabled) env.active = false;
    return -20*std::log10(std::max(1e-8f,minGain));
}
void ProcessingHistory::captureKeys(const AudioBlock& b, unsigned n) {
    // A fixed external detector delay breaks the channel-to-bus-to-key feedback loop.
    for (int id=0; id<matrixStrip; ++id)
        for (unsigned j=0; j<n; ++j) keys[id][(keyCursor+j)%blockSize]=b.pre[id][j];
    keyCursor=(keyCursor+n)%blockSize;
}
void ProcessingHistory::equalize(int id, const Processing &p, Plane &plane, unsigned n) {
    auto &states = strips[id].eq;
    if (!p.eq) { states = {}; return; }
    int bands = id < busStrip ? 4 : 6;
    for (int k = 0; k < bands; ++k) {
        if (!bandAvailable(p.bands,k)) { states[k] = {}; continue; }
        const auto& band = p.bands[k];
        int stages = filterStages(band.type);
        auto& cached = stripCoefficients[id].eq[k];
        if (!(cached.settings == band)) {
            for (int stage = 0; stage < stages; ++stage)
                cached.stages[stage] = PeakingFilter(band, k == 5, stage, rate);
            cached.settings = band;
        }
        if (stages == 1) states[k][1] = {};
        for (int stage=0; stage<stages; ++stage) {
            const auto& filter = cached.stages[stage];
            auto& state = states[k][stage];
            if (filter.identity()) { state = {}; continue; }
            for (unsigned j=0; j<n; ++j) plane[j]=filter.sample(plane[j],state);
        }
    }
}
void ProcessingHistory::generate(const Oscillator& osc, Plane& out, unsigned n) {
    const double increment = osc.hz(osc.alternate) / rate;
    const float gain = osc.level.gain();
    for (unsigned j = 0; j < n; ++j) {
        float value;
        if (osc.type == 0) {
            value = float(std::sin(math::tau<double> * oscillatorPhase));
            oscillatorPhase += increment;
            if (oscillatorPhase >= 1) oscillatorPhase -= 1;
        } else {
            noiseState ^= noiseState << 13;
            noiseState ^= noiseState >> 17;
            noiseState ^= noiseState << 5;
            value = float(noiseState >> 8) / 8388608.f - 1.f;
            if (osc.type == 1) {
                pink[0] = 0.99765f * pink[0] + value * 0.099046f;
                pink[1] = 0.96300f * pink[1] + value * 0.2965164f;
                pink[2] = 0.57000f * pink[2] + value * 1.0526913f;
                value = (pink[0] + pink[1] + pink[2] + value * 0.1848f) * 0.2f;
            }
        }
        out[j] = value * gain;
    }
}
void ProcessingHistory::talkSignal(const float* input, float gain, Plane& out, AudioBlock& b, unsigned n) {
    // Automatic talkback limiting with a release time of about 100 ms.
    float minGain = 1;
    for (unsigned j = 0; j < n; ++j) {
        float sample = input ? input[j] * gain : 0;
        talkEnvelope = std::max(std::abs(sample), talkEnvelope * controls(rate).talkRelease);
        float attenuation = talkEnvelope > 0.5f ? 0.5f / talkEnvelope : 1.f;
        out[j] = sample * attenuation;
        minGain = std::min(minGain, attenuation);
        b.talkPeak = std::max(b.talkPeak, std::abs(out[j]));
    }
    b.talkReduction = -20.f * std::log10(minGain);
}
} // namespace x32
