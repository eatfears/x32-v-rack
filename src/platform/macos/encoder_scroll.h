#pragma once
#include <cmath>

namespace x32 {
class EncoderScroll {
    double remainder = 0;
    double lastTime = 0;
    int lastTarget = -1;
    bool wasPrecise = false;

public:
    void reset() { remainder = 0; lastTarget = -1; }

    int steps(int target, double delta, bool precise, double time, bool began, bool momentum,
              bool invertedFromDevice = false) {
        if (target < 0 || momentum) {
            reset();
            return 0;
        }
        if (began || target != lastTarget || precise != wasPrecise || time - lastTime > 0.25)
            remainder = 0;
        lastTarget = target;
        lastTime = time;
        wasPrecise = precise;
        if (!delta)
            return 0;
        // Discrete wheels report accelerated deltas; keep one step per event.
        if (!precise)
            return delta > 0 ? 1 : -1;
        // Match upward knob dragging regardless of the natural scrolling preference.
        if (invertedFromDevice)
            delta = -delta;
        // Precise deltas are in points. Preserve small movements across events.
        if ((remainder > 0 && delta < 0) || (remainder < 0 && delta > 0))
            remainder = 0;
        remainder += delta / 20.0;
        const int whole = int(std::trunc(remainder));
        remainder -= whole;
        return whole;
    }
};
} // namespace x32
