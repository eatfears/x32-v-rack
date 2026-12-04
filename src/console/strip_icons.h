#pragma once

namespace x32 {
// Panel settings use zero-based indices. OSC and X32 files use one-based numbers.
inline constexpr int stripIconCount = 74;
inline constexpr int stripIconNumber(int index) { return index + 1; }
inline constexpr int stripIconIndex(int number) {
    return number >= 1 && number <= stripIconCount ? number - 1 : 0;
}
}
