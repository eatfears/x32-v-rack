#pragma once
#include "math_constants.h"
#include <array>
#include <cmath>

namespace x32 {
class SincKernelTable {
public:
    static constexpr int radius = 16, taps = 2 * radius;
    using Kernel = std::array<float,taps>;

    // Cutoff as a fraction of the source Nyquist frequency.
    explicit SincKernelTable(double cutoff) {
        for (unsigned p = 0; p <= phases; ++p) {
            double sum = 0;
            for (int i = 0; i < taps; ++i) {
                const double x = i - radius + 1 - double(p) / phases;
                const double angle = math::pi<double> * x * cutoff;
                const double sinc = angle == 0 ? 1. : std::sin(angle) / angle;
                const double window = .42 + .5 * std::cos(math::pi<double> * x / radius) +
                                      .08 * std::cos(math::tau<double> * x / radius);
                rows[p][i] = float(sinc * window);
                sum += rows[p][i];
            }
            for (auto& value : rows[p]) value = float(value / sum);
        }
    }

    Kernel kernel(double fraction) const {
        const double phase = fraction * phases;
        const auto row = unsigned(phase);
        const float blend = float(phase - row);
        Kernel result;
        for (int i = 0; i < taps; ++i)
            result[i] = rows[row][i] + blend * (rows[row + 1][i] - rows[row][i]);
        return result;
    }

    static const SincKernelTable& fullBandwidth() {
        static const SincKernelTable table(1.);
        return table;
    }
private:
    static constexpr unsigned phases = 1024;
    std::array<Kernel,phases+1> rows;
};
} // namespace x32
