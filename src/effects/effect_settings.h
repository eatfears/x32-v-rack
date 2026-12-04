#pragma once
#include <array>

namespace x32 {
struct EffectSettings {
    int type = 0;
    // X32node /par arguments include numbers with units and enum values.
    std::array<char,1024> parameters{}; // Up to 64 floats with spaces and exponent signs.
    std::array<float,64> values{};
    std::array<std::array<std::array<float,31>,2>,2> trueEq{};
    struct Delay {
        std::array<float,2> timeMs{}, feedback{};
        float mix=1,lowCut=10,highCut=20000,feedbackLow=10,feedbackHigh=20000;
        int mode=0;
    } delay;
};
} // namespace x32
