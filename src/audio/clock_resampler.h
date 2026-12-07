#pragma once
#include "math_constants.h"
#include <array>
#include <cmath>

namespace xusb {
// Small, near-unity clock conversion. A centered kernel needs history and
// lookahead; callers keep both inside the existing transport latency budget.
class ClockResampler {
public:
    static constexpr int radius = 16, taps = 2 * radius;
    using Kernel = std::array<float, taps>;
    ClockResampler() { (void)table(); } // Build coefficients before audio starts.
    static Kernel kernel(double fraction) {
        const double phase = fraction * phases;
        const auto row = unsigned(phase);
        const float blend = float(phase - row);
        Kernel result;
        for (int i = 0; i < taps; ++i)
            result[i] = table()[row][i] + blend * (table()[row + 1][i] - table()[row][i]);
        return result;
    }
private:
    static constexpr unsigned phases = 1024;
    static const std::array<Kernel, phases + 1>& table() {
        static const auto coefficients = [] {
            std::array<Kernel, phases + 1> result{};
            using x32::math::pi;
            for (unsigned p = 0; p <= phases; ++p) {
                double sum = 0;
                for (int i = 0; i < taps; ++i) {
                    const double x = i - radius + 1 - double(p) / phases;
                    const double sinc = std::abs(x) < 1e-12 ? 1. : std::sin(pi<double> * x) / (pi<double> * x);
                    const double window = .42 + .5 * std::cos(pi<double> * x / radius) +
                                          .08 * std::cos(x32::math::tau<double> * x / radius);
                    result[p][i] = float(sinc * window);
                    sum += result[p][i];
                }
                for (auto& value : result[p]) value = float(value / sum);
            }
            return result;
        }();
        return coefficients;
    }
};
}
