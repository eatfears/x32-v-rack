#pragma once
#include "lcd.h"
#include "navigation.h"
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
    faderPolarity,
    autoGroupSolo,
    autoWeightMute,
    stereoSendPan,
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
        return lcd::tabAvailable(rackart::homeKey, strip, tab) && (tab != 0 || strip < matrixStrip);
    }
    static bool processingTab(int strip, int tab) {
        return tab >= 2 && tab <= 4 && lcd::tabAvailable(rackart::homeKey, strip, tab);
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
    std::optional<int> source, insert, busTap;
    int sourceChoice(const Mixer& m,int id) const { return source.value_or(m.sourceSlot[id]); }
    int insertChoice(const Mixer& m,int id) const { return insert.value_or(m.channel(id).processing.insert); }
    int tapChoice(const Mixer& m,int id) const {
        return busTap.value_or(int(m.channel(0).taps[(id-busStrip)/2]));
    }
    void resetChoices();
    HomeControl binding(int strip, const rackart::PanelView &, int encoder, const Mixer &) const;
    lcd::Encoder legend(int strip, const rackart::PanelView &, int encoder, const Mixer &) const;
    int edit(int strip, rackart::PanelView &, int encoder, int steps, bool push, Mixer &);
    void draw(lcd::Canvas &, int strip, const rackart::PanelView &, const Mixer &, const MeterLevels &,
              const std::array<int, 2> &mainDb, const Spectrum&, bool safe = false) const;
private:
    lcd::Encoder boundLegend(int strip, const rackart::PanelView &, int encoder, const Mixer &) const;
};
std::wstring insertName(int index);
std::wstring lcdPan(int position);
std::wstring decimal(float value, int precision = 1);
} // namespace x32
