#include "home.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>

namespace x32 {
namespace {
using namespace lcd;
void knob(Canvas &c, int x, int y, const Encoder &e, const std::wstring &caption) {
    if (e.position < 0)
        return;
    c.readout(e.value, x - 37, y, 74, e.unit);
    c.dial(x, y + 44, 20, e.position);
    c.text(caption, x - 48, y + 62, 96, 21, 15);
}
void graph(Canvas &c, int x, int w, int type, const Processing &p, int bandCount = 4, unsigned rate = sampleRate48k) {
    int y = 125, h = 87;
    c.panel(x, y, w, h, c.colors.well, 3);
    for (int i = 1; i < 6; ++i)
        c.line(x + i * w / 6, y + 2, x + i * w / 6, y + h - 2, c.colors.overviewGrid);
    for (int i = 1; i < 4; ++i)
        c.line(x + 2, y + i * h / 4, x + w - 2, y + i * h / 4, c.colors.overviewGrid);
    bool active = type == 0 ? p.gate : type == 1 ? p.eq : p.compressor;
    DWORD color = active ? c.colors.amber : c.colors.inactiveCurve;
    if (type == 1) {
        std::array<double, 81> curve{};
        for (int k = 0; k < bandCount; ++k) {
            if (!bandAvailable(p.bands,k)) continue;
            for (int stage=0; stage<filterStages(p.bands[k].type); ++stage) {
                PeakingFilter filter(p.bands[k], k==5, stage, rate);
                if (filter.identity()) continue;
                for (int i = 0; i < int(curve.size()); ++i)
                    curve[i] += filter.responseDb(20 * std::pow(1000., i / 80.), rate);
            }
        }
        auto ordinate = [&](int i) {
            return float(y + h / 2 - std::clamp(curve[i], -15., 15.) * (h - 5) / 30.);
        };
        for (int i = 1; i <= 80; ++i)
            c.line(x + 2 + (i - 1) * (w - 4) / 80.f, ordinate(i - 1), x + 2 + i * (w - 4) / 80.f, ordinate(i),
                   color, 2);
        return;
    }
    bool gate = type == 0;
    float floor = gate ? -80.f : -60.f;
    auto ordinate = [&](int i) {
        float in = floor*(1-i/80.f);
        float out = p.outputDb(gate,in);
        return y + 3 + (h-6)*std::clamp(out/floor,0.f,1.f);
    };
    for (int i=1;i<=80;++i)
        c.line(x+3+(i-1)*(w-7)/80.f,ordinate(i-1),x+3+i*(w-7)/80.f,ordinate(i),color,2);
}
void groups(Canvas &c, unsigned dca, unsigned mute) {
    c.panel(5, 350, 73, 36);
    c.text(L"SAFE", 5, 350, 73, 36, 23, c.colors.border, true);
    c.panel(79, 350, 304, 36);
    c.text(L"DCA", 82, 350, 51, 36, 16);
    for (int i = 0; i < 8; ++i)
        c.badge(std::to_wstring(i + 1), 136 + i * 30, 358, 23, bool(dca & (1u << i)));
    c.panel(384, 350, 283, 36);
    c.text(L"Mute Groups", 386, 350, 110, 36, 15);
    for (int i = 0; i < 6; ++i)
        c.badge(std::to_wstring(i + 1), 498 + i * 28, 358, 22, bool(mute & (1u << i)));
}
void inputMeter(Canvas& c, int x, int y, int w, int h, int id, const Mixer& m, const MeterLevels& levels) {
    if (!m.linked(id)) {
        c.meter(x,y,w,h,meterDb(levels.strips[id]));
        return;
    }
    int left=id & ~1;
    int lane=(w-2)/2;
    c.meter(x,y,lane,h,meterDb(levels.strips[left]));
    c.meter(x+lane+2,y,lane,h,meterDb(levels.strips[left+1]));
}
void overview(Canvas &c, const HomePage &ui, int id, rackart::PanelView view, const Mixer &m,
              const MeterLevels &levels) {
    view.layer = 0;
    const auto &ch = m.channel(id);
    const auto &p = ch.processing;
    bool input = id < auxStrip, aux = id >= auxStrip && id < busStrip, bus = id >= busStrip;
    int x = 7;
    auto section = [&](const wchar_t *title, int w) {
        int start = x;
        c.panel(start, 90, w, 254);
        c.text(title, start, 94, w, 23, 17, c.colors.textInk, true);
        x += w;
        return start;
    };
    section(bus ? L"Mix" : L"In", 103);
    inputMeter(c,18,126,22,90,id,m,levels);
    int src = m.input(id);
    if (id < fxStrip) {
        if (src < localCount)
            c.check(47, 122, L"48V", m.phantom[src], 42);
        c.check(47, 145, L"Ø", p.reverse, 38);
        if (input) {
            c.check(47, 169, L"Delay", p.delay, 46);
            c.check(47, 193, L"Lo Cut", p.lowCut, 49);
        }
    }
    auto gain = ui.legend(id, view, 0, m);
    c.badge(m.linked(id) ? linkedPairName(id) : L"Link", 29, 234, 57, m.linked(id));
    knob(c, 58, 261, gain, gain.name);
    if (input) {
        int a = section(L"Gate", 110);
        graph(c, a + 4, 102, 0, p);
        c.gainReduction(a + 92, 128, 11, 82, levels.reduction[id].gate, 20, 3);
        c.badge(L"Gate", a + 24, 234, 62, p.gate);
        knob(c, a + 55, 261, ui.legend(id, view, 1, m), L"Thresh");
    }
    auto ins = [&] {
        int a = section(L"Ins", 54);
        c.line(a, 168, a + 17, 168, c.colors.border, 2);
        c.line(a + 18, 168, a + 35, p.insertOn ? 168 : 157, c.colors.ink, 3);
        c.line(a + 35, 168, a + 53, 168, c.colors.border, 2);
        c.badge(L"Ins", a + 5, 234, 44, p.insertOn);
    };
    auto dyn = [&] {
        int a = section(L"Dynamics", 112);
        graph(c, a + 4, 104, 2, p);
        c.gainReduction(a + 94, 128, 11, 82, levels.reduction[id].compressor, 20, 1);
        c.badge(L"Dyn", a + 24, 234, 64, p.compressor);
        knob(c, a + 56, 261, ui.legend(id, view, 4, m), L"Thresh");
    };
    if (!aux && !p.insertPost)
        ins();
    if (!aux && !p.dynamicsPost)
        dyn();
    // Aux/FX strips have no gate, compressor or insert.
    int eq = section(L"EQ", aux ? 452 : bus ? 284 : 174);
    graph(c, eq + 5, aux ? 442 : bus ? 274 : 164, 1, p, bus ? 6 : 4, m.rate());
    c.badge(L"EQ", eq + (aux ? 194 : bus ? 110 : 55), 234, 64, p.eq);
    if (!aux && p.dynamicsPost)
        dyn();
    if (!aux && p.insertPost)
        ins();
    int out = section(L"Out", 104);
    c.fader(out + 63, 125, 36, 91, m.level(id).fader.normalized(), meterDb(levels.post[id]));
    c.check(out + 4, 175, L"Mono", ch.mono, 42);
    c.check(out + 4, 194, L"Mute", !m.level(id).on, 42);
    c.badge(L"LR", out + 24, 234, 58, ch.mainLR);
    knob(c, out + 53, 261, ui.legend(id, view, 5, m), m.linked(id) ? L"Bal" : L"Pan");
    groups(c, ch.dcaMask, p.muteMask);
    int count = sendCount(id);
    c.panel(670, 87, 126, 299);
    c.text(bus ? L"Matrix Sends" : L"Busses", 672, 89, 121, 22, 16, c.colors.textInk, true);
    for (int k = 0; k < count; ++k) {
        const auto &send = m.send(id, k).level;
        int y = 115 + k * 16;
        c.text(std::to_wstring(k + 1), 673, y, 25, 15, 13, c.colors.textInk, true);
        c.box(701, y + 1, 88, 12, c.colors.well);
        bool sub = ch.taps[k / 2] == Tap::subgroup;
        if (send.on)
            c.box(702, y + 2, int(86 * (sub ? 1.f : send.fader.normalized())), 10, c.colors.amber);
    }
}
template <class Name>
void choices(Canvas &c, int x, int w, const wchar_t *title, int count, int selected, int current, Name name) {
    c.panel(x, 223, w, 155);
    c.text(title, x + 1, 225, w - 2, 23, 15);
    int first = std::clamp(selected - 3, 0, std::max(0, count - 7));
    for (int i = first; i < std::min(count, first + 7); ++i) {
        int y = 249 + (i - first) * 18;
        c.box(x + 9, y, w - 18, 17, i == selected ? c.colors.amber : i == current ? c.colors.tab : c.colors.paper);
        c.text(name(i), x + 13, y, w - 24, 17, 14, c.colors.textInk, false, true);
    }
}
void flow(Canvas &c, int x, int y, bool bus, bool post) {
    c.text(bus ? L"Bus Insert Position" : L"Insert Position", x, y - 42, 380, 23, 17, c.colors.textInk, true);
    c.line(x + 13, y, x + 378, y, c.colors.border, 2);
    const wchar_t *labels[] = {bus ? L"Σ" : L"In", L"Δt", L"EQ", L"Dyn", L"Out"};
    for (int i = 0; i < 5; ++i) {
        c.panel(x + i * 80, y - 11, 44, 22);
        c.text(labels[i], x + i * 80, y - 11, 44, 22, 14);
    }
    for (int i = 0; i < 2; ++i) {
        int xx = x + (i ? 301 : 144);
        DWORD color = bool(i) == post ? c.colors.selectedTap : c.colors.border;
        c.line(xx, y + 2, xx, y + 28, color, 2);
        c.line(xx - 4, y + 22, xx, y + 28, color, 2);
        c.line(xx, y + 28, xx + 4, y + 22, color, 2);
        c.text(i ? L"Post" : L"Pre", xx - 22, y + 29, 44, 21, 14, color, true);
    }
}
void scaledMeter(Canvas &c, int x, int y, int h, float db) {
    c.panel(x, y, 60, h, c.colors.well);
    c.meter(x + 4, y + 5, 29, h - 10, db);
    c.meterLabels(x + 32, y + 5, 28, h - 10, 12, c.colors.paper, false);
}
void config(Canvas &c, const HomePage &ui, int id, const rackart::PanelView &v, const Mixer &m,
            const MeterLevels &levels) {
    bool input = id < auxStrip, bus = id >= busStrip;
    const auto &p = m.channel(id).processing;
    c.panel(20,120,60,213,c.colors.well);
    inputMeter(c,24,125,29,203,id,m,levels);
    c.meterLabels(52,125,28,203,12,c.colors.paper,false);
    if (id < fxStrip) {
        int src = m.input(id);
        if (src < localCount)
            c.check(92, 139, L"48V", m.phantom[src]);
        c.check(92, 164, L"Ø Reverse", p.reverse);
    }
    c.badge(m.linked(id) ? linkedPairName(id) : L"Link", 98, 235, 58, m.linked(id));
    auto gain = ui.legend(id, v, 0, m);
    knob(c, 127, 263, gain, gain.name);
    if (input) {
        c.badge(L"Lo Cut", 184, 235, 64, p.lowCut);
        knob(c, 217, 263, ui.legend(id, v, 1, m), L"Lo Cut");
    }
    if (id >= fxStrip && id < busStrip) {
        c.text(L"Source", 271, 215, 146, 23, 16);
        c.readout(stripName(id), 278, 243, 132);
    }
    if (id < fxStrip)
        choices(c, 274, 136, L"Source", matrixStrip + 1, ui.source, m.sourceSlot[id], slotName);
    if (bus) {
        c.text(L"Bus Configuration", 102, 109, 265, 24, 17, c.colors.textInk, true);
        int tap = int(m.channel(0).taps[(id - busStrip) / 2]);
        for (int i = 1; i < busStrip; ++i)
            if (int(m.channel(i).taps[(id - busStrip) / 2]) != tap)
                tap = -1;
        choices(c, 263, 156, L"All Channel Sends", 6, ui.busTap, tap, [](int i) { return tapName(Tap(i)); });
    }
    if (input || bus) {
        flow(c, 360, 149, bus, p.insertPost);
        c.badge(L"Ins", 562, 192, 48, p.insertOn);
        choices(c, 637, 151, L"Insert", maxInsertSlot + 1, ui.insert, p.insert, insertName);
    }
    if (input) {
        c.badge(L"Delay", 438, 200, 58, p.delay);
        float ms = p.delayTenths / 10.f;
        c.readout(decimal(ms * 1.125f), 431, 224, 74, L"ft");
        c.readout(decimal(ms * 0.343f, 2), 431, 247, 74, L"m");
        knob(c, 468, 270, ui.legend(id, v, 3, m), L"Delay");
    }
}
void sends(Canvas &c, int id, const rackart::PanelView &v, const Mixer &m, const MeterLevels &levels) {
    int count = sendCount(id);
    for (int k = 0; k < count; ++k) {
        int x = 11 + k * 49;
        const auto &send = m.send(id, k).level;
        Tap tap = m.channel(id).taps[k/2];
        bool post = tap >= Tap::postFader;
        c.panel(x,131,45,19,post ? c.colors.well : c.colors.paper,2);
        c.text(std::to_wstring(k+1),x,131,45,19,15,post ? c.colors.paper : c.colors.textInk);
        if (tap==Tap::subgroup) {
            c.panel(x,156,45,88,c.colors.well,3);
            c.meter(x+22,159,21,82,meterDb(levels.sends[id][k]));
        } else c.fader(x,156,45,88,send.fader.normalized(),meterDb(levels.sends[id][k]));
        int destination=(id<busStrip ? busStrip : matrixStrip)+k;
        if (!(k%2) && m.linked(destination)) {
            c.line(x+3,256,x+91,256,c.colors.border,2);
            int pan=x+47+m.pan(id,k)*43/50;
            c.box(pan-2,250,5,12,c.colors.ink);
        }
        c.badge(L"Mute", x, 271, 45, !send.on);
        if (!(k%2) && (count==16 || v.layer)) {
            c.panel(x,297,94,20,post ? c.colors.well : c.colors.paper,2);
            c.text(tapName(tap),x,297,94,20,14,post ? c.colors.paper : c.colors.textInk);
        }
    }
    if (count == 16) {
        int x = 9 + v.sendStart * 49;
        c.line(x, 128, x + 196, 128, c.colors.amber, 2);
        c.line(x, 128, x, 320, c.colors.amber, 2);
        c.line(x + 196, 128, x + 196, 320, c.colors.amber, 2);
        c.line(x, 320, x + 196, 320, c.colors.amber, 2);
    }
    int x = 215;
    c.line(x, 360, x + 385, 360, c.colors.tab, 2);
    for (const wchar_t *name : {L"In", L"Pre EQ", L"Post EQ", L"Fader"}) {
        c.panel(x, 350, 64, 20);
        c.text(name, x, 350, 64, 20, 13, c.colors.border);
        x += 102;
    }
}
void mainPage(Canvas &c, const HomePage &ui, int id, const rackart::PanelView &v, const Mixer &m,
              const MeterLevels &levels, const std::array<int, 2> &mainDb) {
    c.text(L"Pan Mode", 141, 102, 126, 24, 16);
    c.check(165, 128, L"LCR", m.lcr);
    c.check(165, 150, L"LR/Mono", !m.lcr);
    for (int i = 0; id < matrixStrip && i < 2; ++i) {
        int x = 93 + i * 110;
        auto e = ui.legend(id, v, i, m);
        c.badge(e.button, x - 32, 195, 64, e.lit);
        knob(c, x, 224, e, i ? L"Mono (dB)" : e.name);
    }
    const wchar_t *titles[] = {L"Left", L"Mono", L"Right"};
    for (int i = 0; i < 3; ++i) {
        int x = 299 + i * 132;
        c.text(titles[i], x, 95, 98, 24, 18, c.colors.textInk, true);
        const auto &f = m.level(i == 1 ? monoStrip : stereoStrip).fader;
        c.panel(x, 122, 33, 212, c.colors.well);
        c.box(x + 15, 141, 3, 174, c.colors.background);
        int y = 137 + int((1 - f.normalized()) * 167);
        c.box(x + 7, y, 19, 21, c.colors.paper);
        c.box(x + 7, y + 10, 19, 2, c.colors.tab);
        scaledMeter(c, x + 39, 122, 212, i == 1 ? meterDb(levels.mono) : mainDb[i / 2]);
    }
}
} // namespace
void HomePage::draw(lcd::Canvas &c, int id, const rackart::PanelView &v, const Mixer &m,
                    const MeterLevels &levels, const std::array<int, 2> &mainDb, const Spectrum& spectrum) const {
    c.pageBody();
    switch (v.tab) {
    case 0:
        overview(c, *this, id, v, m, levels);
        break;
    case 1:
        config(c, *this, id, v, m, levels);
        break;
    case 2: case 3: case 4:
        drawProcessing(c,id,v,m,levels,spectrum);
        break;
    case 5:
        sends(c, id, v, m, levels);
        break;
    case 6:
        mainPage(c, *this, id, v, m, levels, mainDb);
        break;
    }
    if (v.muteGroupsOpen) return;
    for (int i = 0; i < 6; ++i)
        c.encoder(i, legend(id, v, i, m));
    int count = layers(id,v.tab);
    if (count > 1) {
        for (int i = 0; i < count; ++i) {
            int x = 796 - 14*(count-i);
            c.box(x, 383, 13, 13, i == v.layer ? c.colors.paper : c.colors.well);
            c.text(std::to_wstring(i + 1), x, 383, 13, 13, 12,
                   i == v.layer ? c.colors.textInk : c.colors.paper);
        }
    }
}
} // namespace x32
