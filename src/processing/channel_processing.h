#pragma once
#include "equalizer.h"

namespace x32 {
struct Detector {
    int attack = 0, hold = 38, release = 45;
    int source = 0, filterType = 3, frequency = 113;
    bool filter = false;
    float holdMs() const;
    float releaseMs() const;
};
inline constexpr float ratios[] = {1.1f, 1.3f, 1.5f, 2, 2.5f, 3, 4, 5, 7, 10, 20, 100};
struct Processing {
    Detector gateKey, dynKey;
    int gateMode = 3, range = 60, ratio = 3, knee = 0, makeup = 0;
    bool expand = false, rms = false, logarithmic = true, autoTime = false;
    int wetSteps = 20; // 0-100%, in 5% steps.
    float reductionDb(bool gating, float inputDb) const;
    float outputDb(bool gating, float inputDb) const;
    // Trim in 0.25 dB steps, thresholds in tenths of a dB, delay in tenths of a ms.
    int trimStep = 0, gateThreshold = -800, compThreshold = 0;
    int lowCutStep = 0, delayTenths = 3, insert = 0;
    bool reverse = false, lowCut = false, delay = false;
    bool gate = false, compressor = false, eq = false;
    bool insertOn = false, insertPost = false, dynamicsPost = true;
    unsigned muteMask = 0;
    std::array<EqBand,6> bands{{{41},{87},{120},{160},{174},{190}}};
    float lowCutHz() const noexcept;
    int delaySamples(unsigned rate = sampleRate48k) const noexcept;
};
class DynamicsCurve {
public:
    void configure(const Processing&, bool gating);
    float reductionDb(float inputDb) const;
private:
    int mode = -2, thresholdStep = 0, range = 0, ratio = 0, knee = 0;
    bool expand = false;
    float threshold = 0, slope = 0, width = 0;
};
} // namespace x32
