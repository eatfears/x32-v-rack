#pragma once
#include <array>

namespace x32 {
constexpr unsigned sampleRate = 48000; // Default frequency.
struct EqBand {
    int frequency = 0; // 201 logarithmic positions from 20 Hz to 20 kHz.
    int gain = 0;      // 0.25 dB steps.
    int width = 46;    // Bandwidth on the console's Q scale.
    int type = 2; // LC, LS, PEQ, VEQ, HS, HC and output strip crossovers.
    bool operator==(const EqBand& b) const {
        return frequency == b.frequency && gain == b.gain && width == b.width && type == b.type;
    }
    float hz() const;
    float q() const;
};
struct FilterState {
    double z1 = 0, z2 = 0;
};
struct PeakingFilter {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    PeakingFilter() = default;
    explicit PeakingFilter(const EqBand &, bool highBand = false, int stage = 0, unsigned rate = sampleRate);
    static PeakingFilter lowCut(double hz, unsigned rate = sampleRate);
    static PeakingFilter key(int type, int frequency, unsigned rate = sampleRate);
    float sample(float in, FilterState&) const;
    bool identity() const { return b0 == 1 && b1 == a1 && b2 == a2; }
    double responseDb(double hz, unsigned rate = sampleRate) const;
};
int filterStages(int type);
bool bandAvailable(const std::array<EqBand,6>& bands, int index);
} // namespace x32
