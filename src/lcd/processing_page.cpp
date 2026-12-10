#include "home.h"
#include "rta_413.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>
#include <type_traits>

namespace x32 {
namespace {
constexpr const wchar_t *modes[] = {L"LCut", L"LShv", L"PEQ",  L"VEQ",  L"HShv", L"HCut", L"BU6",
                                    L"BU12", L"BS12", L"LR12", L"BU18", L"BU24", L"BS24", L"LR24"};
constexpr const wchar_t *slopes[] = {L"LC6", L"LC12", L"HC6", L"HC12", L"1.0",
                                     L"2.0", L"3.0",  L"5.0", L"10.0"};
constexpr const wchar_t *gateModes[] = {L"Exp 2:1", L"Exp 3:1", L"Exp 4:1", L"Gate", L"Duck"};
int selectedBand(const Processing& p, int layer) {
    return bandAvailable(p.bands,layer) ? layer : (layer == 1 ? 0 : 5);
}
std::wstring keyName(int n) { return n ? stripName(n - 1) : L"Self"; }
std::wstring frequency(float hz) {
    if (hz < 1000)
        return decimal(hz, 1);
    int hundredths = int(std::lround(hz / 10));
    int fraction = hundredths % 100;
    return std::to_wstring(hundredths / 100) + L"k" + (fraction < 10 ? L"0" : L"") + std::to_wstring(fraction);
}
enum class Unit {
    number,
    threshold,
    range,
    attack,
    hold,
    release,
    ratio,
    makeup,
    keyHz,
    slope,
    lowCut,
    bandGain,
    bandHz,
    bandQ,
    gateMode,
    mix,
    mode
};
template <class T> struct Dial {
    const wchar_t *label = L"";
    T *field = nullptr;
    int lo = 0, hi = 1, step = 1;
    Unit unit = Unit::number;
};
template <class P>
auto dial(P &p, int id, int tab, int layer, int e) -> Dial<std::remove_reference_t<decltype((p.range))>> {
    if (tab == 4) {
        if (id < channelCount && e == 0)
            return {L"Lo Cut", &p.lowCutStep, 0, 100, 1, Unit::lowCut};
        int band = selectedBand(p,layer);
        auto &b = p.bands[band];
        if (e == 1) return {L"Frequency", &b.frequency, 0, 200, 1, Unit::bandHz};
        if (e == 2 && b.type >= 1 && b.type <= 4) return {L"Gain", &b.gain, -60, 60, 1, Unit::bandGain};
        if (e == 3 && (b.type == 2 || b.type == 3)) return {L"Q", &b.width, 0, 71, 1, Unit::bandQ};
        if (e == 4) return {L"Mode", &b.type, 0, (id >= matrixStrip && (band == 0 || band == 5)) ? 13 : 5, 1, Unit::mode};
        return {};
    }
    bool gate = tab == 2;
    auto &k = gate ? p.gateKey : p.dynKey;
    if (e == 0)
        return {L"Threshold",   gate ? &p.gateThreshold : &p.compThreshold, gate ? -800 : -600, 0, 5,
                Unit::threshold};
    if (e == 1) {
        if (gate)
            return {L"Mode", &p.gateMode, 0, 4, 1, Unit::gateMode};
        if (layer) return {L"Mix", &p.wetSteps, 0, 20, 1, Unit::mix};
        return {L"Ratio", &p.ratio, 0, 11, 1, Unit::ratio};
    }
    if (!layer) {
        if (gate && e == 5) return {L"Range", &p.range, 3, 60, 1, Unit::range};
        if (!gate && p.autoTime && e >= 2 && e <= 4) return {};
        if (e == 2)
            return {L"Attack", &k.attack, 0, 120, 1, Unit::attack};
        if (e == 3)
            return {L"Hold", &k.hold, 0, 100, 1, Unit::hold};
        if (e == 4)
            return {L"Release", &k.release, 0, 100, 1, Unit::release};
        if (!gate)
            return {L"Makeup", &p.makeup, 0, 48, 1, Unit::makeup};
    } else {
        if (e == 2 && !gate)
            return {L"Knee", &p.knee, 0, 5};
        if (e == 3)
            return {L"Frequency", &k.frequency, 0, 200, 1, Unit::keyHz};
        if (e == 4)
            return {L"Slope/Q", &k.filterType, 0, 8, 1, Unit::slope};
    }
    return {};
}
std::wstring valueText(Unit unit, int n, const Processing &p, const Detector &k) {
    switch (unit) {
    case Unit::threshold:
        return decimal(n / 10.f) + L" dB";
    case Unit::range:
        return std::to_wstring(n) + L" dB";
    case Unit::attack:
        return std::to_wstring(n) + L" ms";
    case Unit::hold:
    case Unit::release: {
        float ms = unit == Unit::hold ? k.holdMs() : k.releaseMs();
        return decimal(ms, unit == Unit::release ? 0 : ms < 10 ? 2 : ms < 100 ? 1 : 0) + L" ms";
    }
    case Unit::ratio:
        return decimal(ratios[n], ratios[n] < 2 || n == 4) + L":1";
    case Unit::makeup:
        return decimal(n / 2.f) + L" dB";
    case Unit::keyHz:
    case Unit::bandHz:
        return frequency(EqBand{n}.hz());
    case Unit::slope:
        return slopes[n];
    case Unit::lowCut:
        return frequency(p.lowCutHz());
    case Unit::bandGain:
        return decimal(n / 4.f, 2);
    case Unit::bandQ:
        return decimal(EqBand{0, 0, n}.q(), 2);
    case Unit::gateMode: return gateModes[n];
    case Unit::mix: return std::to_wstring(n * 5) + L" %";
    case Unit::mode:
        return modes[n];
    default:
        return std::to_wstring(n);
    }
}
enum class Action {
    none,
    enable,
    autoTime,
    rtaMode,
    rtaPos,
    resetBand,
    expand,
    detection,
    envelope,
    position,
    filter,
    keySolo,
    assign,
    loCut,
    reset
};
Action action(int id, const rackart::PanelView& v, int e) {
    const int tab = v.tab, layer = v.layer;
    if (tab == 4) {
        if (e == 0 && id < channelCount)
            return Action::loCut;
        if (e == 1) return Action::rtaMode;
        if (e == 2) return Action::rtaPos;
        if (e == 3) return Action::resetBand;
        if (e == 4)
            return Action::reset;
        if (e == 5)
            return Action::enable;
        return Action::none;
    }
    if (e == 0)
        return Action::enable;
    if (e == 1)
        return tab == 3 && (!layer || v.profile == lcd::Profile::v4_13) ? Action::expand : Action::none;
    if (layer) {
        if (e == 2 && tab == 3)
            return Action::position;
        if (e == 3)
            return Action::filter;
        if (e == 4)
            return Action::keySolo;
        if (e == 5 && id < matrixStrip)
            return Action::assign;
    } else if (tab == 3) {
        if (e == 2)
            return Action::detection;
        if (e == 3)
            return Action::envelope;
        if (e == 4) return Action::autoTime;
    }
    return Action::none;
}
} // namespace
int HomePage::moveBand(int id, const Processing& p, int layer, int steps) {
    std::array<int,6> choices{};
    int count = 0, current = 0;
    for (int k = 0; k < layers(id,4); ++k) {
        if (!bandAvailable(p.bands,k)) continue;
        if (k == selectedBand(p,layer)) current = count;
        choices[count++] = k;
    }
    return choices[std::clamp(current + std::clamp(steps,-6,6),0,count-1)];
}
lcd::Encoder HomePage::processingLegend(int id, const rackart::PanelView &v, int e, const Mixer &m) const {
    const auto &p = m.channel(id).processing;
    bool gate = v.tab == 2;
    const auto &key = gate ? p.gateKey : p.dynKey;
    auto d = dial(p, id, v.tab, v.layer, e);
    lcd::Encoder out;
    if (d.field) {
        out.name = d.label;
        out.value = valueText(d.unit, *d.field, p, key);
        if (d.unit == Unit::bandHz || d.unit == Unit::keyHz || d.unit == Unit::lowCut)
            out.unit = L"Hz";
        else if (d.unit == Unit::bandGain)
            out.unit = L"dB";
        out.position = float(*d.field - d.lo) / (d.hi - d.lo);
    }
    switch (action(id, v, e)) {
    case Action::enable:
        out.button = v.tab == 4 ? L"EQ" : L"Active";
        out.lit = v.tab == 4 ? p.eq : gate ? p.gate : p.compressor;
        break;
    case Action::autoTime: out.button = L"Auto"; out.lit = p.autoTime; break;
    case Action::rtaMode: out.leftChoice = L"Bar"; out.rightChoice = L"Spec"; out.button = m.rta.eqSpec ? L"Spec" : L"Bar"; break;
    case Action::rtaPos: out.leftChoice = L"Pre"; out.rightChoice = L"Post"; out.button = m.rta.eqPre ? L"Pre" : L"Post"; break;
    case Action::resetBand: out.button = L"Reset Band"; break;
    case Action::expand:
        out.button = p.expand ? L"Exp" : L"Comp";
        out.leftChoice = L"Comp";
        out.rightChoice = L"Exp";
        break;
    case Action::detection:
        out.button = p.rms ? L"RMS" : L"Peak";
        out.leftChoice = L"Peak";
        out.rightChoice = L"RMS";
        break;
    case Action::envelope:
        out.button = p.logarithmic ? L"Log" : L"Linear";
        out.leftChoice = L"Linear";
        out.rightChoice = L"Log";
        break;
    case Action::position:
        out.button = p.dynamicsPost ? L"Post EQ" : L"Pre EQ";
        out.leftChoice = L"Pre EQ";
        out.rightChoice = L"Post EQ";
        break;
    case Action::filter:
        out.button = L"Key Filter";
        out.lit = key.filter;
        break;
    case Action::keySolo:
        out.button = L"Key Solo";
        out.lit = m.keySoloStrip == id && m.keySoloGate == gate;
        break;
    case Action::assign:
        out.name = L"Key Source";
        out.value = keyName(keyCandidate < 0 ? key.source : keyCandidate);
        out.button = L"Assign";
        out.lit = keyCandidate >= 0 && keyCandidate != key.source;
        break;
    case Action::loCut:
        out.button = L"Lo Cut";
        out.lit = p.lowCut;
        break;
    case Action::reset:
        out.button = L"Reset EQ";
        break;
    default:
        break;
    }
    if (v.tab == 3 && !v.layer && p.autoTime && e >= 2 && e <= 4) {
        constexpr const wchar_t* times[] = {L"Attack",L"Hold",L"Release"};
        out.name = times[e-2];
        out.value = L"Auto";
    }
    if (v.tab == 4 && e == 5) {
        out.name = L"Band";
        out.value = std::to_wstring(selectedBand(p,v.layer) + 1);
    }
    if (v.profile == lcd::Profile::v4_13) {
        if (d.field) {
            switch (d.unit) {
            case Unit::ratio: out.value=decimal(ratios[*d.field],1); break;
            case Unit::range: out.value=decimal(float(*d.field),1); out.unit=L"dB"; break;
            case Unit::makeup: out.value=decimal(*d.field*.5f,2); out.unit=L"dB"; break;
            case Unit::bandQ: out.value=decimal(p.bands[selectedBand(p,v.layer)].q(),1); break;
            case Unit::lowCut: out.value=decimal(p.lowCutHz(),0); break;
            default: break;
            }
        }
        if (v.tab==3 && v.layer && e==2) {
            out.leftChoice.clear();
            out.rightChoice.clear();
            out.button=L"Pre EQ";
            out.lit=!p.dynamicsPost;
        }
        if (v.tab == 4 && e == 1) out.name = L"Freq";
        if (v.tab == 4 && e == 2) {
            out.button = L"RTA Pre";
            out.lit = m.rta.eqPre;
            out.leftChoice.clear();
            out.rightChoice.clear();
        }
        if (v.tab == 4 && e == 3) out.button = L"Reset";
        if (v.tab == 4 && e == 4) out.button = L"Reset All";
        if (v.tab == 4 && e == 5) out.name = L"Select";
        if (v.tab == 3 && !v.layer && e == 5) out.name = L"Gain";
        if (v.tab != 4 && v.layer && e == 3) out.name = L"Filt Freq";
        if (v.tab != 4 && v.layer && e == 5 && !out.button.empty()) out.button = L"Select";
    }
    return out;
}
void HomePage::editProcessing(int id, const rackart::PanelView &v, int e, int steps, bool push, Mixer &m) {
    auto &p = m.channel(id).processing;
    bool gate = v.tab == 2;
    auto &key = gate ? p.gateKey : p.dynKey;
    auto button = action(id, v, e);
    if (!push) {
        auto d = dial(p, id, v.tab, v.layer, e);
        if (d.field)
            *d.field = std::clamp(*d.field + steps * d.step, d.lo, d.hi);
        if (button == Action::assign)
            keyCandidate = std::clamp((keyCandidate < 0 ? key.source : keyCandidate) + steps, 0, matrixStrip);
        return;
    }
    switch (button) {
    case Action::enable: {
        bool &on = v.tab == 4 ? p.eq : gate ? p.gate : p.compressor;
        on = !on;
        break;
    }
    case Action::autoTime: p.autoTime = !p.autoTime; break;
    case Action::rtaMode: m.rta.eqSpec = !m.rta.eqSpec; break;
    case Action::rtaPos: m.rta.eqPre = !m.rta.eqPre; break;
    case Action::resetBand: {
        int band = selectedBand(p,v.layer);
        p.bands[band] = Processing{}.bands[band];
        break;
    }
    case Action::expand:
        p.expand = !p.expand;
        break;
    case Action::detection:
        p.rms = !p.rms;
        break;
    case Action::envelope:
        p.logarithmic = !p.logarithmic;
        break;
    case Action::position:
        p.dynamicsPost = !p.dynamicsPost;
        break;
    case Action::filter:
        key.filter = !key.filter;
        break;
    case Action::keySolo:
        m.keySoloStrip = m.keySoloStrip == id && m.keySoloGate == gate ? -1 : id;
        m.keySoloGate = gate;
        break;
    case Action::assign:
        if (keyCandidate >= 0)
            key.source = keyCandidate;
        keyCandidate = -1;
        break;
    case Action::loCut:
        p.lowCut = !p.lowCut;
        break;
    case Action::reset:
        p.bands = Processing{}.bands;
        break;
    default:
        break;
    }
}

namespace {
using namespace lcd;
void eqGraph(Canvas &c, int id, const Processing &p, const Mixer::RtaSettings& rta,
             const Spectrum& spectrum, unsigned rate, bool preview, int selected) {
    constexpr int previewWidth=672,classicWidth=669;
    const int x=preview ? 41 : 108,y=preview ? 95 : 108;
    const int w=preview ? previewWidth : classicWidth,h=preview ? 151 : 143;
    const int center=y+h/2;
    auto xpos = [=](double hz) { return x + int(w * std::log(hz / 20) / std::log(1000.)); };
    if (preview) c.box(8,87,711,184,c.colors.well);
    else c.panel(78, 98, 711, 180, c.colors.well, 3);
    if (preview) plotFrame413(c,x,y,w,h,2);
    int count = id < busStrip ? 4 : 6;
    std::array<PeakingFilter, 13> filters{};
    int n = 0;
    for (int k = 0; k < count; ++k)
        if ((!preview || p.eq) && bandAvailable(p.bands, k))
            for (int s = 0; s < filterStages(p.bands[k].type); ++s) {
                PeakingFilter f(p.bands[k], k == 5, s, rate);
                if (!f.identity())
                    filters[n++] = f;
            }
    auto hp = PeakingFilter::lowCut(p.lowCutHz(), rate);
    std::array<int, previewWidth / 2 + 1> trace{};
    for (int i = 0; i <= w; i += 2) {
        double hz = 20 * std::pow(1000., double(i) / w);
        double db = id < channelCount && p.lowCut ? hp.responseDb(hz, rate) : 0.;
        for (int j = 0; j < n; ++j)
            db += filters[j].responseDb(hz, rate);
        int level = center - int(std::clamp(db, -18., 18.) * h / 36);
        if (!preview) c.line(x+i,center,x+i,level,p.eq ? c.colors.eqFill : c.colors.eqFillBypassed,2);
        trace[i / 2] = level;
    }
    if (!preview && spectrum.tap == RtaTap{id,rta.eqPre,rta.peakDetector})
        c.spectrum(x,y,w,h,spectrum,rta.eqSpec,rta.gain*6,rta.autoGain,rta.opacity());
    for (int decade : {10, 100, 1000, 10000})
        for (int k = 1; k <= 9; ++k) {
            int hz = k * decade;
            if (hz < 20 || hz > 20000)
                continue;
            int xx = xpos(hz);
            c.line(xx, y, xx, y + h, c.colors.eqGrid);
            if (k == 1 || k == 2 || k == 4 || k == 8) {
                auto name = std::to_wstring(hz >= 1000 ? hz / 1000 : hz) + (hz >= 1000 ? L"k" : L"");
                c.text(name, xx - 14, 251, 29, 20, 11, c.colors.paper);
            }
        }
    for (int db = -15; db <= 15; db += 5) {
        int yy = center - db * h / 36;
        c.line(x, yy, x + w, yy, db ? c.colors.eqGrid : c.colors.tab);
        c.text(std::to_wstring(db), x-29, yy - 7, 29, 14, 11, c.colors.paper);
    }
    const bool active=p.eq || (preview && id<channelCount && p.lowCut);
    if (preview) {
        for (int i=0;i<=w;i+=2)
            c.line(x+i,center,x+i,trace[i/2],active ? c.colors.amber : c.colors.eqFillBypassed,2);
        drawRta413(c,{x,y,w,h},spectrum,{id,rta.eqPre,rta.peakDetector},rta,rta.eqSpec,rta.opacity());
    }
    const auto color=preview ? c.colors.amber : c.colors.eqCurve;
    for (int i = 2; i <= w; i += 2)
        c.line(x + i - 2, trace[i / 2 - 1], x + i, trace[i / 2], active ? color : c.colors.eqCurveBypassed, 1.5f);
    if (preview && id<channelCount && p.lowCut) {
        const int xx=xpos(p.lowCutHz());
        c.box(xx-7,y+1,15,16,color413::lowCut);
        c.box(xx-6,y+2,13,14,c.colors.background);
        c.line(xx-5,y+13,xx,y+5,color413::lowCut,2);
        c.line(xx,y+5,xx+5,y+5,color413::lowCut,2);
    }
    // Draw the focused handle last when band frequencies coincide.
    for (int i=0;i<count;++i) {
        const int k=preview && i>=selected ? (i==count-1 ? selected : i+1) : i;
        if (!bandAvailable(p.bands,k)) continue;
        int xx=xpos(p.bands[k].hz());
        if (preview) {
            const bool focus=k==selected;
            const auto ink=c.colors.eqBands[k];
            if (focus) c.line(xx,y+16,xx,y+h,ink);
            else for (int yy=y+18;yy<center;yy+=5) c.box(xx,yy,1,2,ink);
            c.box(xx-8,y+1,17,16,ink);
            if (!focus) c.box(xx-7,y+2,15,14,c.colors.background);
            c.text(std::to_wstring(k+1),xx-8,y+1,17,16,13,focus ? c.colors.ink : ink,true);
        } else {
            c.line(xx,y+15,xx,center,c.colors.eqBands[k]);
            c.text(std::to_wstring(k+1),xx-8,y,16,15,13,c.colors.eqBands[k],true);
        }
    }
}
void eqPage(Canvas &c, int id, int layer, const Processing &p, const Mixer::RtaSettings& rta,
            const Spectrum& spectrum, unsigned rate, bool preview) {
    if (!preview) {
        c.badge(L"EQ", 10, 101, 58, p.eq);
        if (id < channelCount) c.badge(L"Lo Cut", 10, 129, 58, p.lowCut);
        for (int i=0;i<(id<busStrip ? 4 : 6);++i)
            if (bandAvailable(p.bands,i)) c.badge(L"Band "+std::to_wstring(i+1),8,151+22*i,65,i==selectedBand(p,layer));
    }
    const wchar_t *four[] = {L"Low", L"Low Mid", L"High Mid", L"High"};
    const wchar_t *six[] = {L"Low", L"Low 2", L"Low Mid", L"High Mid", L"High 2", L"High"};
    const int selected=selectedBand(p,layer);
    eqGraph(c,id,p,rta,spectrum,rate,preview,selected);
    int count = id < busStrip ? 4 : 6;
    if (preview) {
        const auto bandName=[&](int k) {return uppercase(count==4 ? four[k] : six[k]);};
        button413(c,727,92,65,L"EQ",p.eq);
        for (int k=0;k<count;++k) {
            if (!bandAvailable(p.bands,k)) continue;
            const int yy=247-23*k;
            c.box(727,yy,65,21,k==selected ? c.colors.amber : c.colors.choiceField);
            c.text(bandName(k),727,yy,65,21,type413::caption,c.colors.ink);
        }
        constexpr int stride=130;
        int x=8;
        if (id<channelCount) {
            c.box(x,277,stride-3,109,c.colors.well);
            c.box(x+2,279,stride-7,22,c.colors.tab);
            c.box(x+2,279,20,22,p.lowCut ? color413::lowCut : c.colors.choiceField);
            c.box(x+2,300,stride-7,2,color413::lowCut);
            c.text(L"LOW CUT",x+19,279,stride-24,22,type413::caption,c.colors.paper);
            c.line(x+5,295,x+12,284,c.colors.ink,2);
            c.line(x+12,284,x+21,284,c.colors.ink,2);
            c.text(L"FREQ",x+2,306,39,19,type413::detail,c.colors.paper);
            value413(c,x+42,306,51,decimal(p.lowCutHz(),0),L"Hz");
            x+=stride;
        }
        for (int k=0;k<count;++k,x+=stride) {
            const auto& b=p.bands[k];
            const bool focus=k==selected;
            c.box(x,277,stride-3,109,focus ? c.colors.eqBands[k] : c.colors.well);
            c.box(x+2,279,stride-7,105,c.colors.well);
            c.box(x+2,279,stride-7,22,c.colors.tab);
            c.box(x+2,279,20,22,c.colors.eqBands[k]);
            c.box(x+2,300,stride-7,2,c.colors.eqBands[k]);
            c.text(std::to_wstring(k+1),x+2,279,20,22,type413::label,c.colors.ink);
            c.text(bandName(k),x+23,279,stride-29,22,type413::caption,c.colors.paper);
            if (!bandAvailable(p.bands,k)) {
                c.text(L"Crossover",x,321,stride-3,20,type413::value,c.colors.border);
                continue;
            }
            auto field=[&](int row,const wchar_t* name,const std::wstring& value,const wchar_t* unit=L"") {
                const int y=305+row*19;
                c.text(name,x+2,y,39,18,type413::scale,c.colors.paper);
                value413(c,x+42,y,59,value,unit);
            };
            field(0,L"FREQ",frequency(b.hz()),L"Hz");
            if (b.type>=1 && b.type<=4)
                field(1,L"GAIN",(b.gain>=0 ? L"+" : L"")+decimal(b.gain/4.f,2),L"dB");
            if (b.type==2 || b.type==3) field(2,L"Q",decimal(b.q(),1));
            field(3,L"MODE",modes[b.type]);
        }
        return;
    }
    if (id < channelCount) {
        c.panel(8, 295, 122, 81, c.colors.tab);
        c.text(L"Low Cut", 9, 297, 120, 23, 16);
        c.readout(frequency(p.lowCutHz()), 16, 337, 106, L"Hz");
    }
    for (int k = 0; k < count; ++k) {
        int x = 8 + (k + (count == 4)) * 131;
        const auto &b = p.bands[k];
        c.panel(x, 295, 122, 81, c.colors.tab);
        c.box(x + 3, 296, 116, 4, c.colors.eqBands[k]);
        c.text(std::to_wstring(k + 1) + L"   " + (count == 4 ? four[k] : six[k]), x + 2, 301, 118, 20, 14);
        if (!bandAvailable(p.bands, k)) {
            c.text(L"Crossover", x, 328, 122, 24, 14, c.colors.border);
            continue;
        }
        c.text(L"Mode", x + 2, 322, 37, 21, 13);
        c.readout(modes[b.type], x + 40, 322, 76);
        c.text(L"Freq", x + 2, 347, 37, 21, 13);
        c.readout(frequency(b.hz()), x + 40, 347, 76, L"Hz");
    }
}
void dynamicsGraph(Canvas &c, bool gate, const Processing &p, float gr, bool preview, float inputDb) {
    const int x=preview ? 118 : 143,y=preview ? 94 : 109;
    constexpr int w=208;
    const int h=preview ? w : 191;
    constexpr int grX=340,grWidth=30,scaleWidth=30;
    if (preview) {
        constexpr int rim=3,margin=3;
        const int left=x-2*rim-margin,top=y-2*rim-margin;
        c.box(left,top,grX+grWidth+scaleWidth-left,h+4*rim+2*margin,c.colors.well);
        plotFrame413(c,x,y,w,h,rim,color413::dynamicsPlot);
    }
    else c.panel(132, 99, 307, 252, c.colors.well, 4);
    int floor = gate ? -80 : -60;
    const int divisions=preview ? -floor/10 : 10;
    for (int i=0;i<=divisions;++i) {
        c.line(x+i*w/divisions,y,x+i*w/divisions,y+h,c.colors.dynamicsGrid);
        c.line(x,y+i*h/divisions,x+w,y+i*h/divisions,c.colors.dynamicsGrid);
    }
    auto ordinate = [&](int px) {
        float in = floor * (1.f - float(px) / w);
        float out = p.outputDb(gate,in);
        return y + h - int(h * std::clamp(1 - out / floor, 0.f, 1.f));
    };
    const bool active=gate ? p.gate : p.compressor;
    const auto curve=preview && !active ? c.colors.inactiveCurve : c.colors.amber;
    for (int i = 1; i <= w; ++i)
        c.line(x + i - 1, ordinate(i - 1), x + i, ordinate(i), curve, 2);
    if (preview) {
        const int px=int(std::clamp(1.f-inputDb/floor,0.f,1.f)*w);
        c.box(std::clamp(x+px-3,x,x+w-7),std::clamp(ordinate(px)-3,y,y+h-7),7,7,c.colors.amber);
        const int rows=gate ? 20 : 24,dbPerRow=gate ? 3 : 1;
        plotFrame413(c,grX,y,grWidth,h,1);
        c.gainReduction(grX,y,grWidth,h,gr,rows,dbPerRow);
        for (int db:{3,6,12,18,30,48}) {
            if ((gate && db<6) || db>=rows*dbPerRow) continue;
            const int yy=y+db*h/(rows*dbPerRow);
            c.text(L"−"+std::to_wstring(db),grX+grWidth,yy-7,scaleWidth,15,type413::scale,c.colors.paper);
        }
        auto field=[&](int left,const wchar_t* label,const std::wstring& value,const wchar_t* unit=L"") {
            c.text(uppercase(label),left,328,88,21,type413::label,c.colors.paper);
            value413(c,left+6,352,57,value,unit);
        };
        field(111,L"Thresh",decimal((gate ? p.gateThreshold : p.compThreshold)/10.f),L"dB");
        field(208,gate ? L"Range" : L"Ratio",gate ? decimal(float(p.range),1) : decimal(ratios[p.ratio],1),gate ? L"dB" : L"");
        if (!gate) field(306,L"Knee",std::to_wstring(p.knee));
        return;
    }
    int dbPerRow = gate ? 3 : 1;
    c.gainReduction(366, y, 24, 180, gr, 20, dbPerRow);
    for (int i = 0; i < 20; i += 2)
        c.text(i ? std::to_wstring(i * dbPerRow) : L"Thr", 394, y - 5 + i * 9, 38, 16, 12, c.colors.paper);
    c.text(L"Thresh", x, 304, 70, 19, 15, c.colors.paper);
    c.text(gate ? L"Range" : L"Ratio", x + 87, 304, 75, 19, 15, c.colors.paper);
    c.readout(decimal((gate ? p.gateThreshold : p.compThreshold) / 10.f) + L" dB", x, 325, 78);
    c.readout(gate ? std::to_wstring(p.range) + L" dB" : valueText(Unit::ratio, p.ratio, p, p.dynKey), x + 88,
              325, 78);
}
} // namespace
void HomePage::drawProcessing(lcd::Canvas &c, int id, const rackart::PanelView &v, const Mixer &m,
                              const MeterLevels &levels, const Spectrum& spectrum) const {
    const auto &p = m.channel(id).processing;
    if (v.tab == 4) {
        eqPage(c, id, v.layer, p, m.rta, spectrum, m.rate(),v.profile==Profile::v4_13);
        return;
    }
    bool gate = v.tab == 2;
    const auto &key = gate ? p.gateKey : p.dynKey;
    const bool preview = v.profile == Profile::v4_13;
    if (preview) {
        c.box(8,89,90,24,c.colors.tab);
        c.text(L"INPUT LEVEL",8,91,90,24,type413::caption,c.colors.paper);
        c.box(8,115,90,271,c.colors.well);
        c.meter(16,123,40,241,meterDb(levels.strips[id]));
        c.meterLabels(56,123,39,241,13,c.colors.paper,false);
    } else {
        c.panel(29,112,65,215,c.colors.well,4);
        c.meter(33,121,31,200,meterDb(levels.strips[id]));
        c.meterLabels(64,121,28,200,12,c.colors.paper,false);
    }
    dynamicsGraph(c, gate, p, gate ? levels.reduction[id].gate : levels.reduction[id].compressor,
                  preview,meterDb(levels.strips[id]));
    if (preview) {
        auto top=v,bottom=v;
        top.layer=0;
        bottom.layer=1;
        auto dial=[&](int cx,int y,int width,lcd::Encoder e,const wchar_t* caption=nullptr) {
            e.separateUnit();
            const int fieldWidth=std::min(width-8,59);
            value413(c,cx-fieldWidth/2,y,fieldWidth,e.value,{});
            if (e.position>=0) knob413(c,cx,y+43,e);
            c.text(caption ? caption : uppercase(e.name),cx-width/2,y+65,width,20,type413::label,c.colors.paper);
            c.text(e.unit,cx-width/2,y+85,width,16,type413::scale,c.colors.border);
        };
        constexpr int pitch=71;
        for (int i=2;i<(gate ? 5 : 6);++i)
            dial(429+pitch/2+(i-2)*pitch,100,pitch,processingLegend(id,top,i,m));
        if (!gate) dial(429+4*pitch+pitch/2,100,pitch,processingLegend(id,bottom,1,m));
        c.line(417,220,785,220,c.colors.border,2);
        button413(c,443,234,64,L"FILTER",key.filter);
        dial(470,264,78,processingLegend(id,bottom,3,m),L"FREQ");
        dial(605,264,77,processingLegend(id,bottom,4,m));
        for (int shape=0;shape<5;++shape) {
            const int x=533,y=267+18*shape;
            const bool selected=shape==std::min(key.filterType,4);
            c.box(x,y,21,16,selected ? c.colors.amber : c.colors.tab);
            const auto ink=selected ? c.colors.ink : c.colors.paper;
            const int middle=x+(shape%2 ? 11 : 8);
            c.line(x+3,y+(shape<2 || shape==4 ? 12 : 4),middle,y+4,ink,2);
            c.line(middle,y+4,x+18,y+(shape>=2 ? 12 : 4),ink,2);
        }
        const int candidate=keyCandidate<0 ? key.source : keyCandidate;
        const int rows=id<matrixStrip ? 6 : 1;
        const int start=std::clamp(candidate-rows/2,0,matrixStrip+1-rows);
        bracketHeading413(c,660,231,123,L"KEY SOURCE",76);
        for (int i=0;i<rows;++i) {
            const int n=start+i,y=256+i*19;
            listRowFrame413(c,660,y,123,19,n==candidate,n==key.source);
            const auto name=n>0 && n<=channelCount ? L"Channel "+std::to_wstring(n) : keyName(n);
            c.text(name,660,y,123,19,type413::value,c.colors.paper);
        }
        if (!gate) {
            c.text(p.rms ? L"RMS" : L"Peak",438,377,65,18,type413::detail,c.colors.paper);
            c.text(p.logarithmic ? L"Log" : L"Linear",509,377,65,18,type413::detail,c.colors.paper);
            c.text(p.dynamicsPost ? L"Post EQ" : L"Pre EQ",580,377,75,18,type413::detail,c.colors.paper);
        }
        return;
    }
    c.panel(465, 98, 320, 104);
    auto knob = [&](int x, int y, const lcd::Encoder &d) {
        c.readout(d.value,x-35,y,70,d.unit);
        if (d.position >= 0) c.dial(x, y + 40, 17, d.position);
        c.text(d.name, x - 45, y + 59, 90, 20, 14);
    };
    auto top = v;
    top.layer = 0;
    for (int i=2;i<(gate ? 5 : 6);++i)
        knob(505+(i-2)*78,106,processingLegend(id,top,i,m));
    c.panel(465, 211, 320, 141);
    c.text(L"Key Filter", 470, 216, 103, 23, 16);
    c.badge(L"On", 588, 219, 57, key.filter);
    auto bottom = v;
    bottom.layer = 1;
    knob(512, 257, processingLegend(id, bottom, 3, m));
    knob(611, 257, processingLegend(id, bottom, 4, m));
    int selected = std::min(key.filterType, 4);
    for (int i = 0; i < 5; ++i) {
        int x = 555, y = 263 + i * 10;
        c.box(x, y, 19, 10, i == selected ? c.colors.amber : c.colors.tab);
        int a = i < 2 || i == 4 ? y + 8 : y + 2;
        int b = i >= 2 ? y + 8 : y + 2;
        c.line(x + 2, a, x + 8, y + 2, c.colors.ink);
        c.line(x + 8, y + 2, x + 16, b, c.colors.ink);
    }
    c.text(L"Key Source", 662, 215, 119, 21, 14);
    int pending = keyCandidate < 0 ? key.source : keyCandidate;
    int start = std::clamp(pending - 3, 0, matrixStrip - 6);
    int rows = id < matrixStrip ? 7 : 1;
    for (int i = start; i < start + rows; ++i) {
        int y = 237 + (i - start) * 16;
        c.box(667, y, 108, 16, i == pending ? c.colors.amber : i == key.source ? c.colors.tab : c.colors.paper);
        c.text(keyName(i), 669, y, 105, 16, 13, c.colors.textInk, i == key.source, true);
    }
    if (!gate) {
        c.text(p.expand ? L"Expander" : L"Compressor", 135, 354, 124, 23, 15);
        c.text(p.rms ? L"RMS" : L"Peak", 264, 354, 73, 23, 15);
        c.text(p.logarithmic ? L"Log" : L"Linear", 340, 354, 79, 23, 15);
        c.text(L"Knee " + std::to_wstring(p.knee), 467, 354, 101, 23, 15);
        c.text(p.dynamicsPost ? L"Post EQ" : L"Pre EQ", 573, 354, 100, 23, 15);
    }
}
} // namespace x32
