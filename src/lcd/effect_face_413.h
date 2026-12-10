#pragma once
#include "lcd.h"
namespace x32 { struct EffectSettings; struct MeterLevels; }

namespace lcd {
void drawEffectFace(Gdiplus::Graphics&,Canvas&,const x32::EffectSettings&,int layer,
                       const x32::MeterLevels&,int slot,const Gdiplus::Rect& bounds);
}
