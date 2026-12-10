#pragma once
#include "lcd.h"
#include "signal/rta.h"

namespace lcd {
inline constexpr int rtaRange413 = 36;

void drawRta413(Canvas&, const Gdiplus::Rect& plot, const x32::Spectrum&, x32::RtaTap,
                const x32::Mixer::RtaSettings&, bool spectrogram, int opacity);
}
