#pragma once
#include "lcd.h"
#include "ui/panel_view.h"
#include "signal/ports.h"

namespace x32 {
enum class HomeControl {
    none,
    gain,
    gate,
    insertPosition,
    dynamicsPosition,
    compressor,
    pan,
    selectStrip,
    polarity,
    dcaGroup,
    muteGroup,
    solo,
    fader,
    lowCut,
    source,
    delay,
    insertSlot,
    busConfig,
    mono,
    sendLevel,
    sendTap,
    sendPan,
    scroll,
    link,
    eq
};
struct HomePage {
    static bool supports(int strip, int tab) {
        return processingTab(strip, tab) || (strip < matrixStrip && (tab == 0 || tab == 1)) || (tab == 5 && sendCount(strip)) || tab == 6;
    }
    static bool processingTab(int strip, int tab) {
        if (tab == 2) return strip < channelCount;
        if (tab == 3) return strip < channelCount || (strip >= busStrip && strip < dcaStrip);
        return tab == 4 && strip < dcaStrip;
    }
    static int layers(int strip, int tab) {
        if (tab == 4 && processingTab(strip,tab)) return strip < busStrip ? 4 : 6;
        if (processingTab(strip,tab) || tab == 5 || (tab == 0 && strip < stereoStrip)) return 2;
        return 1;
    }
    static int moveBand(int strip, const Processing&, int layer, int steps);
    int keyCandidate = -1;
    lcd::Encoder processingLegend(int, const rackart::PanelView&, int, const Mixer&) const;
    void editProcessing(int, const rackart::PanelView&, int, int, bool, Mixer&);
    void drawProcessing(lcd::Canvas&, int, const rackart::PanelView&, const Mixer&, const MeterLevels&, const Spectrum&) const;
    int source = 1, insert = 0, busTap = 0;
    void sync(const Mixer &, int strip);
    HomeControl binding(int strip, const rackart::PanelView &, int encoder, const Mixer &) const;
    lcd::Encoder legend(int strip, const rackart::PanelView &, int encoder, const Mixer &) const;
    int edit(int strip, rackart::PanelView &, int encoder, int steps, bool push, Mixer &);
    void draw(lcd::Canvas &, int strip, const rackart::PanelView &, const Mixer &, const MeterLevels &,
              const std::array<int, 2> &mainDb, const Spectrum&) const;
};
std::wstring insertName(int index);
std::wstring lcdPan(int position);
std::wstring decimal(float value, int precision = 1);
} // namespace x32
