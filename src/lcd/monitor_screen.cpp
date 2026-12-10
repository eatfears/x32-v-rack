#include "ui/rack.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace {
using namespace lcd;
using namespace x32;
constexpr const wchar_t* sources[] = {L"OFF", L"LR Bus", L"LR+C/M", L"LR PFL", L"LR AFL", L"Aux 5/6", L"Aux 7/8"};
constexpr const wchar_t* options[] = {L"Exclusive (last)", L"Solo follows Select", L"Select follows Solo",
    L"Ch Solo AFL", L"MixBus Solo AFL", L"DCA Solo AFL", L"Use Master Fader"};
constexpr const wchar_t* shortOptions[] = {L"Excl", L"SoloSel", L"SelSolo", L"Ch AFL", L"Bus AFL", L"DCA AFL", L"Master", L"DimPFL"};
constexpr const wchar_t* shortTypes[] = {L"Sine", L"Pink", L"White"};
constexpr const wchar_t* types[] = {L"Sine Wave", L"Pink Noise", L"White Noise"};
constexpr const wchar_t* help[][3] = {
    {L"Pressing Solo on a new channel/bus will clear the previous Solo.",
     L"Press Solo on several channels concurrently to monitor them together.", L"Solo is toggled on/off per channel independently."},
    {L"Selecting a channel also routes it to the Solo bus.", L"", L"Channel selection and Solo are independent."},
    {L"Pressing Solo selects the channel for editing.", L"", L"Solo leaves the channel selection unchanged."},
    {L"Listen to input channels after the channel fader.", L"", L"Listen to input channels before the channel fader."},
    {L"Listen to mix buses after the bus fader.", L"", L"Listen to mix buses before the bus fader."},
    {L"Listen to DCA group members after their faders.", L"", L"Listen to DCA group members before their faders."},
    {L"The master fader controls the Solo/Monitor level.", L"", L"The master fader controls Main LR."},
    {L"Apply Dim attenuation to PFL solos.", L"", L"Listen to PFL solos at their normal level."}
};
std::wstring number(float value, int digits = 1) {
    wchar_t result[32];
    std::swprintf(result, 32, L"%.*f", digits, value);
    return result;
}
std::wstring levelText(const Fader& f) {
    return f.step() ? number(f.db()) : L"−∞";
}
std::wstring destination(int i) {
    if (i < oscMainL) return L"Mix Bus " + std::to_wstring(i + 1);
    if (i >= oscMatrix) return L"Matrix " + std::to_wstring(i - oscMatrix + 1);
    constexpr const wchar_t* main[] = {L"Main L", L"Main R", L"Main L+R", L"Main C/M"};
    return main[i - oscMainL];
}
constexpr float metersPerMillisecond = 0.343f;
constexpr float feetPerMillisecond = 1.12533f;
constexpr int dimPflOption = soloOptionCount;
constexpr int previewOptionOrder[] = {exclusive, soloFollowsSelect, selectFollowsSolo, channelAfl,
                                      busAfl, dcaAfl, dimPflOption, masterControl};
bool& optionValue(Mixer& m, int option) {
    return option == dimPflOption ? m.dimPfl : m.soloOptions[option];
}
void check(Canvas& c, int x, int y, int w, const std::wstring& label, bool checked, bool cursor) {
    if (cursor) {
        c.box(x, y, w, 18, c.colors.amber);
        c.box(x + 2, y + 2, w - 4, 14, c.colors.face);
    }
    c.box(x + 4, y + 3, 13, 13, c.colors.ink);
    c.box(x + 6, y + 5, 9, 9, checked ? c.colors.amber : c.colors.face);
    if (checked) {
        c.line(x+6, y+9, x+9, y+12, c.colors.ink, 2);
        c.line(x+9, y+12, x+15, y+5, c.colors.ink, 2);
    }
    c.text(label, x + 22, y - 1, w - 22, 20, 13, c.colors.textInk, false, true);
}
void listRow(Canvas& c, int x, int y, int w, const std::wstring& name, bool current, bool cursor) {
    c.box(x, y, w, 18, c.colors.border);
    c.box(x+1, y+1, w-2, 16, cursor ? c.colors.amber : c.colors.paper);
    c.text(name, x+4, y, w-6, 18, 15, c.colors.textInk, current, true);
}
void meter(Canvas& c, int x, int y, int w, int h, float left, float right, bool stereo) {
    c.box(x, y, w, h, c.colors.well);
    int bar = (w - 30) / (stereo ? 2 : 1);
    c.meter(x + 2, y + 4, bar, h - 8, meterDb(left));
    if (stereo) c.meter(x + 2 + bar, y + 4, bar, h - 8, meterDb(right));
    c.meterLabels(x + w - 25, y + 4, 24, h - 8, 10, c.colors.paper, h < 120);
}
void dialValue(Canvas& c, int x, int y, const std::wstring& value, float pos, const wchar_t* title) {
    c.readout(value, x-25, y, 50);
    c.dial(x, y+43, 21, pos);
    c.text(title, x-60, y+63, 120, 21, 14);
}
void drawMonitor413(Canvas& c, const Mixer& m, const std::array<Encoder,6>& e, int option, int candidate,
                    Stereo peak) {
    const auto& p = c.colors;
    auto value = [&](const std::wstring& label,const std::wstring& unit,int x,int y,int w) {
        c.box(x,y,w,18,p.paper);
        c.text(label,x,y,w,18,type413::value,p.ink);
        c.text(unit,x+w+1,y,22,18,type413::detail,p.paper,true);
    };
    auto knob = [&](int x,int y,int encoder) {
        constexpr int radius=18;
        constexpr float trackWidth=4.f;
        float origin = encoder == 3 ? 1.f : encoder == 4 ? 0.5f : 0.f;
        c.dial(x,y,radius,e[encoder].position,origin,trackWidth,p.paper);
    };
    auto button = [&](const std::wstring& name,int x,int y,int w,bool on) {
        c.box(x,y,w,20,on ? p.amber : p.border);
        c.text(name,x,y,w,20,type413::value,p.ink);
    };
    c.box(0,78,800,319,p.face);
    c.box(4,88,124,305,p.well);
    // The photographed meter has sixteen segments and six labelled thresholds.
    constexpr int thresholds[] = {0,-1,-2,-4,-6,-9,-12,-18,-24,-30,-42,-48,-54,-60,-66,-72};
    for (int side=0;side<2;++side) {
        float db = meterDb(side ? peak.right : peak.left);
        for (int i=0;i<int(std::size(thresholds));++i) {
            bool lit = db >= thresholds[i];
            auto color = i==0 ? (lit?p.clipLit:p.clipUnlit) : i<8 ? (lit?p.amber:p.meterAmberUnlit) :
                                                                   (lit?p.meterGreenLit:p.meterGreenUnlit);
            int y = 103+11*i;
            c.box(18+38*side,y,31,8,color);
            if (!side && (i==0 || i==2 || i==4 || i==7 || i==10 || i==13))
                c.text(i ? std::to_wstring(thresholds[i]) : L"Clip",91,y-4,32,17,type413::scale,p.paper);
        }
    }
    value(e[0].value,e[0].unit,39,302,47);
    knob(65,345,0);
    c.text(L"MONITOR LVL",6,367,120,21,type413::caption,p.paper);
    c.box(138,88,147,25,p.tab);
    c.text(L"SOLO OPTIONS",138,88,147,25,type413::heading,p.paper);
    constexpr const wchar_t* labels[] = {L"Exclusive (last)",L"Solo follows Select",L"Select follows Solo",
        L"Channel Solo AFL",L"Mixbus Solo AFL",L"DCA Solo AFL",L"Use Master Fader",L"Use DIM for PFL"};
    for (int row=0;row<int(std::size(previewOptionOrder));++row) {
        int id = previewOptionOrder[row], y = 118 + 20*row;
        if (option==id) {
            c.box(138,y,147,21,p.amber);
            c.box(140,y+2,143,17,p.face);
        }
        c.box(144,y+4,13,13,p.ink);
        c.box(146,y+6,9,9,p.face);
        if (id==dimPflOption ? m.dimPfl : m.soloOptions[id]) {
            c.line(146,y+10,149,y+14,p.paper,2);
            c.line(149,y+14,155,y+6,p.paper,2);
        }
        c.text(labels[id],161,y,125,21,type413::label,p.paper,true);
    }
    constexpr const wchar_t* actions[] = {L"MUTE",L"SET",L"DELAY",L"DIM",L"MONO",L"SET"};
    float ms = m.monitorDelay.tenths/10.f;
    for (int i=2;i<=4;++i) {
        int x=344+(i-2)*111;
        button(actions[i],x,i==2 ? 110 : 154,48,e[i].lit);
        value(e[i].value,e[i].unit,x,180,48);
        knob(x+24,229,i);
        c.text(i==2 ? L"DELAY" : i==3 ? L"DIM" : L"SOURCE",x-18,253,84,20,type413::caption,p.paper);
        if (i==4) c.text(L"TRIM",x-18,270,84,19,type413::caption,p.paper);
    }
    value(number(ms * feetPerMillisecond),L"ft",344,135,48);
    value(number(ms * metersPerMillisecond,2),L"m",344,157,48);
    c.box(665,88,124,25,p.tab);
    c.text(L"MONITOR SOURCE",665,88,124,25,type413::compactHeading,p.paper);
    for (int i=0;i<int(std::size(sources));++i) {
        int y=120+23*i;
        bool applied=i==m.monitorSource, focus=i==candidate;
        c.box(665,y,124,23,focus ? p.amber : p.border);
        int inset=focus ? 2 : 1;
        c.box(665+inset,y+inset,124-2*inset,23-2*inset,applied ? p.selectedTap : p.tab);
        c.text(i==2 ? L"LR+M/C" : sources[i],665,y,124,23,type413::label,applied ? p.amber : p.paper);
    }
    c.ellipse(140,310,16,16,p.face,p.paper);
    c.text(L"i",140,309,16,18,type413::detail,p.paper);
    c.text(L"Solo Options",164,305,200,21,type413::label,p.paper,true);
    c.text(L"ON:",164,326,48,18,type413::label,p.paper,true);
    c.text(L"OFF:",164,357,48,18,type413::label,p.paper,true);
    for (int i=0;i<3;++i)
        c.text(help[option][i],212,326+16*i,581,19,type413::detail,p.paper,true);
    constexpr const wchar_t* shortSources[] = {L"OFF",L"LR Bus",L"LR+M/C",L"LR PF",L"LR AF",L"Aux 5/6",L"Aux 7/8"};
    for (int i=0;i<int(e.size());++i) {
        int x=i*800/6, w=(i+1)*800/6-x-2;
        c.box(x,401,w,56,p.well);
        if (i==1 || i==5) {
            constexpr int fieldLeft=57, fieldWidth=52;
            c.selectorRing(x+30,432,19);
            c.text(e[i].name,x+fieldLeft,403,fieldWidth,23,type413::label,p.paper);
            c.box(x+fieldLeft,431,fieldWidth,18,p.choiceField);
            c.text(i==5 ? shortSources[candidate] : e[i].value,x+fieldLeft,431,fieldWidth,18,type413::value,p.ink);
        } else {
            knob(x+27,432,i);
            c.text(e[i].name,x+49,403,w-49,23,type413::label,p.paper);
            value(e[i].value,e[i].unit,x+54,431,51);
        }
        button(actions[i],x,460,w,e[i].lit);
    }
}
} // namespace

void Rack::editMonitor(int enc, int steps, bool push, x32::Mixer& m) {
    using namespace x32;
    auto turn = [&](int& v, int lo, int hi) { v = std::clamp(v + steps, lo, hi); };
    auto level = [&](Fader& f) { f.setStep(f.step() + steps * 5); };
    if (tab == 0) {
        switch (enc) {
        case 0: if (push) m.monitorMute = !m.monitorMute; else level(m.monitorGain); break;
        case 1:
            if (push) {
                auto& enabled = optionValue(m, soloOption);
                enabled = !enabled;
            } else if (profile == lcd::Profile::v4_13) {
                int row = int(std::find(std::begin(previewOptionOrder), std::end(previewOptionOrder), soloOption)
                              - std::begin(previewOptionOrder));
                turn(row, 0, int(std::size(previewOptionOrder)) - 1);
                soloOption = previewOptionOrder[row];
            } else turn(soloOption, 0, soloOptionCount - 1);
            break;
        case 2: if (push) m.monitorDelay.on = !m.monitorDelay.on; else turn(m.monitorDelay.tenths, 3, 5000); break;
        case 3: if (push) m.monitorDim = !m.monitorDim; else turn(m.dimDb, -40, 0); break;
        case 4: if (push) m.monitorMono = !m.monitorMono; else turn(m.sourceTrimHalfDb, -40, 40); break;
        case 5:
            if (push) {
                if (monitorCandidate) m.monitorSource = *monitorCandidate;
                monitorCandidate.reset();
            } else {
                int choice = monitorCandidate.value_or(m.monitorSource);
                turn(choice, 0, int(std::size(sources)) - 1);
                if (choice == m.monitorSource) monitorCandidate.reset();
                else monitorCandidate = choice;
            }
            break;
        }
    } else if (tab == 1 || tab == 2) {
        int path = tab - 1;
        auto& dest = path ? m.talkDestB : m.talkDest;
        auto& active = path ? m.talkActiveB : m.talkActive;
        switch (enc) {
        case 0: if (push) active = !active; break;
        case 2: if (push) m.talkDim[path] = !m.talkDim[path]; else level(m.talkTrim[path]); break;
        case 3: if (push) dest[talkTarget] = !dest[talkTarget]; else turn(talkTarget, 0, 17); break;
        case 4: if (push) m.talkLatch[path] = !m.talkLatch[path]; break;
        case 5: if (push) m.lampOn = !m.lampOn; else turn(m.lampBrightness, 0, 100); break;
        }
    } else {
        auto& osc = m.oscillator;
        switch (enc) {
        case 0: if (push) osc.enabled = !osc.enabled; else level(osc.level); break;
        case 1: if (!push) turn(osc.frequency[0], 0, 120); break;
        case 2: if (push) osc.alternate = !osc.alternate; else turn(osc.frequency[1], 0, 120); break;
        case 3: if (push) osc.type = oscillatorType; else turn(oscillatorType, 0, 2); break;
        case 5: if (push) osc.destination = oscillatorDestination; else turn(oscillatorDestination, 0, 25); break;
        }
    }
}

void Rack::drawMonitor(lcd::Canvas& c, const x32::Mixer& m) const {
    using namespace lcd;
    std::array<Encoder, 6> e{};
    const int source = monitorCandidate.value_or(m.monitorSource);
    const bool preview = profile == lcd::Profile::v4_13 && tab == 0;
    if (!preview) c.pageBody();
    if (tab == 0) {
        float ms = m.monitorDelay.tenths / 10.f;
        float delayPos = (m.monitorDelay.tenths - 3) / 4997.f;
        float trimPos = (40 + m.sourceTrimHalfDb) / 80.f;
        auto gain = levelText(m.monitorGain), trim = number(m.sourceTrimHalfDb * 0.5f);
        e[0] = {L"Level", gain, L"Mute", m.monitorGain.normalized(), m.monitorMute};
        e[1] = {L"Select", shortOptions[soloOption], L"Set", soloOption/6.f};
        e[2] = {L"Delay", number(ms), L"Delay", delayPos, m.monitorDelay.on};
        e[3] = {L"Dim Atten", std::to_wstring(m.dimDb), L"Dim", (m.dimDb+40)/40.f, m.monitorDim};
        e[4] = {L"Source", trim, L"Mono", trimPos, m.monitorMono};
        e[5] = {L"Select", sources[source], L"Set", source/6.f};
        e[0].unit = e[3].unit = e[4].unit = L"dB";
        e[2].unit = L"ms";
        if (preview) {
            drawMonitor413(c,m,e,soloOption,source,meters.monitor);
            return;
        }
        meter(c, 21, 98, 96, 205, meters.monitor.left, meters.monitor.right, true);
        dialValue(c, 68, 308, gain, m.monitorGain.normalized(), L"Monitor Level");
        c.text(L"Solo Options", 133, 129, 149, 24, 15, c.colors.textInk, true);
        for (int i = 0; i < x32::soloOptionCount; ++i)
            check(c, 135, 153 + 20*i, 150, options[i], m.soloOptions[i], i == soloOption);
        c.readout(number(ms * feetPerMillisecond), 315, 131, 77, L"ft");
        c.readout(number(ms * metersPerMillisecond, 2), 315, 153, 77, L"m");
        c.readout(number(ms), 315, 175, 77, L"ms");
        c.dial(342, 221, 21, delayPos);
        c.text(L"Delay", 302, 240, 80, 21, 14);
        dialValue(c, 468, 177, std::to_wstring(m.dimDb), (m.dimDb+40)/40.f, L"Dim");
        c.text(L"Attenuation", 415, 257, 106, 19, 14);
        dialValue(c, 596, 177, trim, trimPos, L"Source Trim");
        c.badge(L"Delay", 317, 280, 50, m.monitorDelay.on);
        c.badge(L"Dim", 443, 280, 50, m.monitorDim);
        c.badge(L"Mono", 571, 280, 50, m.monitorMono);
        c.text(L"Monitor Source", 665, 153, 126, 21, 14, c.colors.textInk, true);
        for (int i = 0; i < 7; ++i)
            listRow(c, 676, 176+i*17, 103, sources[i], i == m.monitorSource, i == source);
        c.text(L"Solo Options:", 140, 309, 500, 19, 15, c.colors.helpText, false, true);
        c.text(L"[ON]", 140, 328, 45, 18, 14, c.colors.helpText);
        c.text(help[soloOption][0], 188, 328, 595, 18, 14, c.colors.helpText, false, true);
        c.text(help[soloOption][1], 188, 345, 595, 18, 14, c.colors.helpText, false, true);
        c.text(L"[OFF]", 140, 365, 45, 18, 14, c.colors.helpText);
        c.text(help[soloOption][2], 188, 365, 595, 18, 14, c.colors.helpText, false, true);
    } else if (tab == 1 || tab == 2) {
        int path = tab - 1;
        const std::wstring suffix = path ? L" B" : L" A";
        const auto& dest = path ? m.talkDestB : m.talkDest;
        bool active = path ? m.talkActiveB : m.talkActive;
        c.line(265, 90, 265, 389, c.colors.monitorOutline, 2);
        c.line(666, 90, 666, 389, c.colors.monitorOutline, 2);
        c.text(L"Talk Signal A/B", 23, 94, 212, 24, 15, c.colors.textInk, true);
        // The GR scale increases downward.
        c.box(106, 123, 23, 90, c.colors.well);
        c.gainReduction(109, 127, 17, 82, meters.talkReduction, 20, 1);
        for (int i : {0, 2, 6, 10, 14, 18})
            c.text(i ? std::to_wstring(i) : L"Thr", 77, 122 + i * 82 / 20, 28, 13, 9);
        meter(c, 144, 123, 50, 90, meters.talkLevel, 0, false);
        c.text(L"GR", 94, 214, 45, 18, 14);
        c.text(L"Out", 138, 214, 42, 18, 14);
        c.text(L"Level", 137, 231, 45, 18, 14);
        c.text(L"Talkback A/B", 12, 267, 112, 22, 14, c.colors.textInk, true);
        c.badge(L"Enable", 40, 302, 55, active);
        c.text(L"Microphone A/B", 130, 267, 132, 22, 14, c.colors.textInk, true);
        c.badge(L"Ext", 174, 302, 48, true);
        c.text(L"External", 148, 327, 100, 18, 14);
        c.text(L"Microphone", 140, 343, 116, 18, 14);
        c.dial(335, 249, 21, m.talkTrim[path].normalized());
        c.text(L"Talk Level"+suffix, 276, 270, 118, 20, 14);
        c.text(L"Talk Destination"+suffix, 396, 94, 233, 24, 15, c.colors.textInk, true, true);
        c.panel(405, 122, 254, 195, c.colors.face, 5);
        c.text(L"Buses", 421, 122, 91, 20, 14, c.colors.textInk, true);
        c.text(L"Main", 559, 245, 76, 19, 14, c.colors.textInk, true);
        for (int i = 0; i < 18; ++i) {
            int y = i < 10 ? 141+i*17 : i < 16 ? 141+(i-10)*17 : 266+(i-16)*17;
            auto name = i < 16 ? L"Mix " + std::to_wstring(i+1) + L" Sends" : i == 16 ? L"LR" : L"C/M";
            check(c, i<10 ? 411 : 541, y, i<10 ? 125 : 116, name, dest[i], talkTarget == i);
        }
        c.badge(L"Auto", 311, 332, 50, m.talkDim[path]);
        c.badge(L"Latch", 574, 332, 52, m.talkLatch[path]);
        c.text(L"Monitor Dim Mode"+suffix, 269, 357, 151, 22, 13);
        c.text(L"Button Mode"+suffix, 536, 357, 127, 22, 13);
        c.text(L"Lamp Dim", 676, 201, 111, 21, 15, c.colors.textInk, true);
        c.dial(732, 248, 20, m.lampBrightness/100.f);
        c.text(L"min      max", 682, 271, 102, 20, 14);
        c.badge(L"Lamp", 705, 302, 55, m.lampOn);
        c.text(L"12V DC", 687, 331, 91, 22, 14);
        e[0].button = L"Enable Talkback"; e[0].lit = active;
        e[2] = {L"Talk Level", levelText(m.talkTrim[path]), L"Auto Dim", m.talkTrim[path].normalized(), m.talkDim[path]};
        e[2].unit = L"dB";
        e[3] = {L"Select", talkTarget < 16 ? L"Bus "+std::to_wstring(talkTarget+1) : talkTarget == 16 ? L"LR" : L"C/M",
                L"Set", talkTarget/17.f};
        e[4].button = L"Latching"; e[4].lit = m.talkLatch[path];
        e[5] = {L"Lamp Dim", std::to_wstring(m.lampBrightness), L"Lamp On", m.lampBrightness/100.f, m.lampOn};
    } else {
        const auto& osc = m.oscillator;
        meter(c, 43, 100, 61, 190, meters.oscillator, 0, false);
        dialValue(c, 67, 298, levelText(osc.level), osc.level.normalized(), L"Oscillator Level");
        for (int i = 0; i < 2; ++i) {
            int x = 200+i*131;
            float hz = osc.hz(i);
            auto frequency = number(hz, hz < 1000 ? 1 : 0);
            dialValue(c, x, 178, frequency, osc.frequency[i]/120.f, i ? L"Frequency 2" : L"Frequency 1");
            c.badge(i ? L"F2" : L"F1", x-23, 276, 46, i == int(osc.alternate));
            e[i+1] = {L"Freq", frequency, L"", osc.frequency[i]/120.f};
            e[i+1].unit = L"Hz";
        }
        c.text(L"Oscillator Type", 404, 149, 145, 24, 16, c.colors.textInk, true);
        for (int i=0; i<3; ++i)
            listRow(c, 422, 176+i*18, 115, types[i], i == osc.type, i == oscillatorType);
        c.text(L"Destination", 626, 100, 151, 24, 16, c.colors.textInk, true);
        int start = std::clamp(oscillatorDestination-6, 0, 12);
        for (int i=start; i<start+14; ++i)
            listRow(c, 635, 128+(i-start)*18, 135, destination(i), i == osc.destination, i == oscillatorDestination);
        e[0] = {L"Level", levelText(osc.level), L"Generate", osc.level.normalized(), osc.enabled};
        e[0].unit = L"dB";
        e[2].button = osc.alternate ? L"F2" : L"F1";
        e[2].leftChoice = L"F1"; e[2].rightChoice = L"F2";
        e[3] = {L"Select", shortTypes[oscillatorType], L"Set", oscillatorType/2.f};
        e[5] = {L"Select", destination(oscillatorDestination), L"Assign", oscillatorDestination/25.f};
    }
    for (int i = 0; i < 6; ++i) c.encoder(i, e[i]);
}
