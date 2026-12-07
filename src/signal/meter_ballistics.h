#pragma once
#include <algorithm>
#include <cmath>

namespace x32 {

// Exponential peak envelope shared by every level indicator: the LCD meters,
// the OSC /meters stream read by X32-Edit and the rear-panel socket LEDs.
//
// Attack is instantaneous; fallback is a first-order exponential decay toward
// the newest measured peak. The fallback time constant is the single tuning
// knob and is carried over from the original socket-indicator envelope
// (Rack::socketRelease used a 20 ms time constant).
inline constexpr float meterFallbackMs = 20.f;

// Advance an envelope held in `previous` toward a freshly measured `peak`
// (linear, full scale = 1.0) over `dtMs` milliseconds of real time. Samples
// above full scale collapse onto the clip ceiling.
inline float meterEnvelope(float previous, float peak, float dtMs) {
    const float target = std::clamp(peak, 0.f, 1.f);
    if (target >= previous) return target;  // instantaneous attack
    const float k = 1.f - std::exp(-dtMs / meterFallbackMs);
    const float value = previous + (target - previous) * k;
    return target == 0.f && value < 1e-4f ? 0.f : value;
}

} // namespace x32
