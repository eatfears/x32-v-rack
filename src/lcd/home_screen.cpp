#include "home.h"
#include "effects/effects.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>

namespace x32 {
namespace {
using namespace lcd;
enum class Stage { input, invert, delay, lowCut, gate, eq, dynamics, insert, fader };

void symbol(Canvas& c, Stage stage, int x, int y, int w, int h, DWORD ink) {
    const auto line=[&](int a,int b,int d,int e) {
        c.line(x+a*w/16.f,y+b*h/16.f,x+d*w/16.f,y+e*h/16.f,ink,1.7f);
    };
    switch (stage) {
    case Stage::input:  line(2,2,14,8); line(14,8,2,14); line(2,14,2,2); break;
    case Stage::invert:
        c.text(L"Ø",x,y-1,w,h+2,std::min(w,h),ink,false,false,false,L"Arial");
        break;
    case Stage::delay: line(1,13,5,3); line(5,3,9,13); line(9,13,1,13);
        line(12,5,12,12); line(10,7,15,7); line(12,12,15,12); break;
    case Stage::lowCut: line(1,13,4,13); line(4,13,8,4); line(8,4,15,4); break;
    case Stage::gate: line(2,14,6,14); line(6,14,8,7); line(8,7,14,2); break;
    case Stage::eq: line(1,10,4,9); line(4,9,6,5); line(6,5,8,4);
        line(8,4,11,8); line(11,8,15,8); break;
    case Stage::dynamics: line(2,14,8,7); line(8,7,14,4); break;
    case Stage::insert:
        line(0,8,5,8); line(11,8,16,8);
        c.ellipse(x+4*w/16,y+5*h/16,w/5,h/3,c.colors.face,ink);
        c.ellipse(x+9*w/16,y+5*h/16,w/5,h/3,c.colors.face,ink); break;
    case Stage::fader: line(1,8,15,8); line(6,3,10,3); line(10,3,10,13);
        line(10,13,6,13); line(6,13,6,3); break;
    }
}

void stageTile(Canvas& c,Stage stage,int cx,int cy,int w,bool active,int height=23) {
    const auto accent=stage==Stage::lowCut ? color413::lowCut : c.colors.amber;
    c.box(cx-w/2,cy-height/2,w,height,active ? accent : c.colors.choiceField);
    symbol(c,stage,cx-w/2+2,cy-height/2+2,w-4,height-4,c.colors.ink);
}

void knob(Canvas &c, int x, int y, Encoder e, const std::wstring &caption) {
    if (e.position < 0)
        return;
    if (&c.colors==&palette413) {
        e.separateUnit();
        value413(c,x-30,y,56,e.value,e.unit);
        knob413(c,x,y+44,e);
        c.text(uppercase(caption),x-48,y+65,96,20,type413::label,c.colors.paper);
        return;
    }
    c.readout(e.value, x - 37, y, 74, e.unit);
    c.dial(x, y + 44, 20, e.position);
    c.text(caption, x - 48, y + 62, 96, 21, 15);
}
void graph(Canvas &c, int x, int w, int type, const Processing &p, int bandCount = 4,
           unsigned rate = sampleRate48k, int y = 125, int h = 87, bool lowCut = false) {
    const bool preview=&c.colors==&palette413;
    if (preview) {
        const int rim=h>100 ? 3 : 2;
        x+=2*rim; y+=2*rim;
        w-=4*rim; h-=4*rim;
        plotFrame413(c,x,y,w,h,rim);
    } else c.panel(x,y,w,h,c.colors.well,3);
    const int columns=preview && type!=1 ? 8 : 6;
    const int rows=preview ? 8 : 4;
    for (int i = 1; i < columns; ++i)
        c.line(x + i * w / columns, y + 2, x + i * w / columns, y + h - 2, c.colors.overviewGrid);
    for (int i = 1; i < rows; ++i)
        c.line(x + 2, y + i * h / rows, x + w - 2, y + i * h / rows, c.colors.overviewGrid);
    bool active = type == 0 ? p.gate : type == 1 ? p.eq : p.compressor;
    DWORD color = (active || (preview && type==1 && lowCut && p.lowCut)) ? c.colors.amber : c.colors.inactiveCurve;
    if (type == 1) {
        std::array<double, 81> curve{};
        if (lowCut && p.lowCut) {
            const auto hp = PeakingFilter::lowCut(p.lowCutHz(),rate);
            for (int i = 0; i < int(curve.size()); ++i)
                curve[i] = hp.responseDb(20 * std::pow(1000., i / 80.),rate);
        }
        for (int k = 0; k < bandCount; ++k) {
            if ((preview && !p.eq) || !bandAvailable(p.bands,k)) continue;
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
        if (preview) {
            for (int decade:{10,100,1000,10000}) for (int tick=1;tick<=9;++tick) {
                const int hz=decade*tick;
                if (hz<20 || hz>20000) continue;
                const int xx=x+2+int((w-4)*std::log10(hz/20.)/3.);
                c.line(xx,y+2,xx,y+h-2,c.colors.eqGrid);
            }
            const auto fill=active || (p.lowCut && lowCut) ? c.colors.amber : c.colors.eqFillBypassed;
            const int middle=y+h/2, samples=int(curve.size())-1;
            for (int pixel=0;pixel<w-4;++pixel) {
                const float position=pixel*float(samples)/(w-4);
                const int i=int(position);
                const int level=int(std::lround(ordinate(i)+(ordinate(i+1)-ordinate(i))*(position-i)));
                c.box(x+2+pixel,std::min(middle,level),1,std::abs(middle-level),fill);
            }
        }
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
void groups(Canvas &c, unsigned dca, unsigned mute, bool safe) {
    c.panel(5, 350, 73, 36);
    c.text(L"SAFE", 5, 350, 73, 36, 23, safe ? c.colors.amber : c.colors.border, true);
    c.panel(79, 350, 304, 36);
    c.text(L"DCA", 82, 350, 51, 36, 16);
    for (int i = 0; i < 8; ++i)
        c.badge(std::to_wstring(i + 1), 136 + i * 30, 358, 23, bool(dca & (1u << i)));
    c.panel(384, 350, 283, 36);
    c.text(L"Mute Groups", 386, 350, 110, 36, 15);
    for (int i = 0; i < 6; ++i)
        c.badge(std::to_wstring(i + 1), 498 + i * 28, 358, 22, bool(mute & (1u << i)));
}
void groupStrip(Canvas& c,int x,int w,int labelWidth,const wchar_t* name,int count,unsigned mask,int cursor) {
    constexpr int top=351,height=33;
    c.box(x,top,w,height,c.colors.tab);
    c.text(name,x,top,labelWidth,height,type413::caption,c.colors.paper);
    const int pitch=(w-labelWidth-2)/count;
    for (int i=0;i<count;++i) {
        const int left=x+labelWidth+i*pitch;
        c.box(left,top+3,pitch-1,height-6,i==cursor ? c.colors.amber : c.colors.face);
        if (i==cursor) c.box(left+1,top+4,pitch-3,height-8,c.colors.ink);
        const bool assigned=(mask & (1u<<i))!=0;
        c.box(left+2,top+5,pitch-5,height-10,assigned ? c.colors.amber : c.colors.choiceField);
        c.text(std::to_wstring(i+1),left+2,top+5,pitch-5,height-10,type413::value,c.colors.ink);
    }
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
              const MeterLevels &levels, bool safe) {
    const bool preview=view.profile==Profile::v4_13;
    const auto button=[&](const std::wstring& name,int x,int y,int w,bool on) {
        if (preview) button413(c,x,y,w,uppercase(name),on);
        else c.badge(name,x,y,w,on);
    };
    const int activeLayer=view.layer;
    view.layer = 0;
    const auto &ch = m.channel(id);
    const auto &p = ch.processing;
    bool input = id < auxStrip, aux = id >= auxStrip && id < busStrip, bus = id >= busStrip;
    int x = 7;
    auto section = [&](const wchar_t *title, int w) {
        int start = x;
        if (!preview) c.panel(start,90,w,254);
        if (view.profile == Profile::v4_13) {
            c.box(start,92,w-2,26,c.colors.tab);
            c.text(uppercase(title),start,92,w-2,26,type413::heading,c.colors.paper);
        } else c.text(title, start, 94, w, 23, 17, c.colors.textInk, true);
        x += w;
        return start;
    };
    section(bus ? L"Mix" : L"In", 103);
    inputMeter(c,18,126,22,90,id,m,levels);
    int src = m.input(id);
    if (preview && id<fxStrip) {
        const auto indicator=[&](int y,Stage stage,const wchar_t* label,bool active) {
            stageTile(c,stage,53,y+10,21,active,19);
            c.text(label,65,y,44,20,type413::scale,c.colors.paper,true);
        };
        if (src<localCount) c.text(L"48V",43,122,56,18,type413::caption,m.phantom[src] ? c.colors.amber : c.colors.paper);
        indicator(146,Stage::invert,L"INVERT",p.reverse);
        if (input) {
            c.box(42,167,65,1,c.colors.border);
            indicator(169,Stage::delay,L"DELAY",p.delay);
            c.box(42,190,65,1,c.colors.border);
            indicator(192,Stage::lowCut,L"LO CUT",p.lowCut);
        }
    } else if (id < fxStrip) {
        if (src < localCount)
            c.check(47, 122, L"48V", m.phantom[src], 42);
        c.check(47, 145, L"Ø", p.reverse, 38);
        if (input) {
            c.check(47, 169, L"Delay", p.delay, 46);
            c.check(47, 193, L"Lo Cut", p.lowCut, 49);
        }
    }
    auto gain = ui.legend(id, view, 0, m);
    button(m.linked(id) ? linkedPairName(id) : L"Link", 29, 234, 57, m.linked(id));
    knob(c, 58, 261, gain, gain.name);
    if (input) {
        int a = section(L"Gate", 110);
        graph(c, a + 4, preview ? 84 : 102, 0, p);
        if (preview) plotFrame413(c,a+92,128,11,82,1);
        c.gainReduction(a + 92, 128, 11, 82, levels.reduction[id].gate, 20, 3);
        button(L"Gate", a + 24, 234, 62, p.gate);
        knob(c, a + 55, 261, ui.legend(id, view, 1, m), L"Thresh");
    }
    auto ins = [&] {
        int a = section(L"Ins", 54);
        if (preview) {
            symbol(c,Stage::insert,a+2,150,49,26,c.colors.paper);
            for (int y=177;y<225;y+=7) c.box(a+26,y,2,3,p.insertOn ? c.colors.amber : c.colors.border);
        } else {
            c.line(a,168,a+17,168,c.colors.border,2);
            c.line(a+18,168,a+35,p.insertOn ? 168 : 157,c.colors.ink,3);
            c.line(a+35,168,a+53,168,c.colors.border,2);
        }
        button(L"Ins", a + 5, 234, 44, p.insertOn);
    };
    auto dyn = [&] {
        int a = section(L"Dynamics", 112);
        graph(c, a + 4, preview ? 86 : 104, 2, p);
        if (preview) plotFrame413(c,a+94,128,11,82,1);
        c.gainReduction(a + 94, 128, 11, 82, levels.reduction[id].compressor, 20, 1);
        button(preview ? (p.expand ? L"Exp" : L"Comp") : L"Dyn", a + 24, 234, 64, p.compressor);
        knob(c, a + 56, 261, ui.legend(id, view, 4, m), L"Thresh");
    };
    if (!aux && !p.insertPost)
        ins();
    if (!aux && !p.dynamicsPost)
        dyn();
    // Aux/FX strips have no gate, compressor or insert.
    int eq = section(L"EQ", aux ? 452 : bus ? 284 : 174);
    graph(c, eq + 5, aux ? 442 : bus ? 274 : 164, 1, p, bus ? 6 : 4, m.rate(),
          125,87,view.profile == Profile::v4_13 && input);
    button(L"EQ", eq + (aux ? 194 : bus ? 110 : 55), 234, 64, p.eq);
    const bool autoPanel=view.profile == Profile::v4_13 && id < Automix::inputs;
    if (!aux && p.dynamicsPost)
        dyn();
    if (!aux && p.insertPost)
        ins();
    int out = section(L"Out", autoPanel ? 52 : 104);
    if (autoPanel) {
        c.fader(out+3,126,46,87,m.level(id).fader.normalized(),meterDb(levels.post[id]));
        const int ax=section(L"Auto",52);
        plotFrame413(c,ax+3,126,15,51,1);
        c.gainReduction(ax+3,126,15,51,levels.automixReduction[id],12,2);
        button413(c,ax+21,126,26,L"X",m.automix.group[id]==1);
        button413(c,ax+21,150,26,L"Y",m.automix.group[id]==2);
        c.text(L"MONO",ax+2,180,47,18,type413::scale,c.colors.paper);
        button413(c,ax+2,200,47,L"SUB",ch.mono);
    } else {
        c.fader(out+63,125,36,91,m.level(id).fader.normalized(),meterDb(levels.post[id]));
        c.check(out+4,175,L"Mono",ch.mono,42);
        c.check(out+4,194,L"Mute",!m.level(id).on,42);
    }
    button(L"LR", out + 24, 234, 58, ch.mainLR);
    knob(c, out + 53, 261, ui.legend(id, view, 5, m), m.linked(id) ? L"Bal" : L"Pan");
    if (preview) {
        c.box(9,351,78,33,safe ? c.colors.amber : c.colors.choiceField);
        c.text(L"SAFE",9,351,78,33,21,c.colors.ink);
        groupStrip(c,94,283,49,L"DCAs",8,ch.dcaMask,activeLayer ? view.dca : -1);
        groupStrip(c,383,280,92,L"MUTE GROUPS",6,p.muteMask,activeLayer ? view.muteGroup : -1);
    } else groups(c,ch.dcaMask,p.muteMask,safe);
    int count = sendCount(id);
    if (preview) {
        constexpr int left=670,right=796,top=87,firstRow=112,bottom=381;
        constexpr int numberWidth=23,gutter=1;
        const int bar=left+gutter+numberWidth+gutter,barWidth=right-gutter-bar;
        const int tableBottom=firstRow+(bottom-firstRow)*count/16;
        c.box(left,top,right-left,tableBottom-top,c.colors.border);
        c.box(left+gutter,top+gutter,right-left-2*gutter,firstRow-top-2*gutter,c.colors.tab);
        c.text(bus ? L"MATRIX SENDS" : L"BUS SENDS",left,top,right-left,firstRow-top,type413::caption,c.colors.paper);
        for (int k=0;k<count;++k) {
            const int y=firstRow+(bottom-firstRow)*k/16;
            const int h=firstRow+(bottom-firstRow)*(k+1)/16-y-gutter;
            const auto& send=m.send(id,k).level;
            c.box(left+gutter,y,numberWidth,h,c.colors.choiceField);
            c.text(std::to_wstring(k+1),left+gutter,y,numberWidth,h,type413::detail,c.colors.ink);
            if (k%2 && m.linked((bus ? matrixStrip : busStrip)+k)) {
                const int pan=m.send(id,k-1).panFollow ? m.pan(id) : m.pan(id,k-1);
                c.panIndicator413(bar,y,barWidth,h,pan);
            } else {
                c.box(bar,y,barWidth,h,c.colors.well);
                if (send.on) {
                    const bool subgroup=ch.taps[k/2]==Tap::subgroup;
                    c.box(bar+1,y+1,int((barWidth-2)*(subgroup ? 1.f : send.fader.normalized())),h-2,c.colors.amber);
                }
            }
        }
        return;
    }
    c.panel(670,87,126,299);
    c.text(bus ? L"Matrix Sends" : L"Busses",672,89,121,22,16,c.colors.textInk,true);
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
        choices(c, 274, 136, L"Source", matrixStrip + 1, ui.sourceChoice(m,id), m.sourceSlot[id], slotName);
    if (bus) {
        c.text(L"Bus Configuration", 102, 109, 265, 24, 17, c.colors.textInk, true);
        int tap = int(m.channel(0).taps[(id - busStrip) / 2]);
        for (int i = 1; i < busStrip; ++i)
            if (int(m.channel(i).taps[(id - busStrip) / 2]) != tap)
                tap = -1;
        choices(c, 263, 156, L"All Channel Sends", 6, ui.tapChoice(m,id), tap, [](int i) { return tapName(Tap(i)); });
    }
    if (input || bus) {
        flow(c, 360, 149, bus, p.insertPost);
        c.badge(L"Ins", 562, 192, 48, p.insertOn);
        choices(c, 637, 151, L"Insert", maxInsertSlot + 1, ui.insertChoice(m,id), p.insert, insertName);
    }
    if (input) {
        c.badge(L"Delay", 438, 200, 58, p.delay);
        float ms = p.delayTenths / 10.f;
        c.readout(decimal(ms * 1.125f), 431, 224, 74, L"ft");
        c.readout(decimal(ms * 0.343f, 2), 431, 247, 74, L"m");
        knob(c, 468, 270, ui.legend(id, v, 3, m), L"Delay");
    }
}
void config413(Canvas& c, const HomePage& ui, int id, const rackart::PanelView& v,
               const Mixer& m, const MeterLevels& levels) {
    const auto& p=m.channel(id).processing;
    const auto heading=[&](int x,int w,const wchar_t* name) {
        c.box(x,87,w,25,c.colors.tab);
        c.text(name,x,87,w,25,type413::heading,c.colors.paper);
    };
    c.box(8,87,245,297,c.colors.well);
    heading(8,245,L"INPUT SECTION");
    heading(259,95,L"DELAY");
    heading(359,183,L"LOW CUT");
    heading(547,242,L"INSERT");
    const int first=m.linked(id) ? id&~1 : id;
    const int lane=m.linked(id) ? 9 : 19;
    c.horizontalMeter(16,123,229,lane,meterDb(levels.strips[first]),!m.linked(id));
    if (m.linked(id)) c.horizontalMeter(16,134,229,lane,meterDb(levels.strips[first+1]),true);
    constexpr int pathY=141;
    c.line(251,pathY,786,pathY,c.colors.border,2);
    stageTile(c,Stage::delay,306,pathY,30,p.delay);
    stageTile(c,Stage::lowCut,447,pathY,31,p.lowCut);
    stageTile(c,Stage::gate,500,pathY,29,p.gate);
    for (int y=156;y<202;y+=7) {
        c.box(305,y,2,3,c.colors.border);
        c.box(446,y,2,3,c.colors.border);
    }
    const auto tap=[&](int cx,const wchar_t* name,bool selected) {
        const auto color=selected ? c.colors.amber : c.colors.border;
        c.line(cx,pathY+1,cx,170,color,2);
        c.line(cx-4,164,cx,170,color,2);
        c.line(cx+4,164,cx,170,color,2);
        c.box(cx-23,173,46,19,selected ? c.colors.amber : c.colors.choiceField);
        c.text(name,cx-23,173,46,19,type413::label,c.colors.ink);
    };
    tap(551,L"PRE",!p.insertPost);
    stageTile(c,p.dynamicsPost ? Stage::eq : Stage::dynamics,615,pathY,47,p.dynamicsPost ? p.eq : p.compressor);
    stageTile(c,p.dynamicsPost ? Stage::dynamics : Stage::eq,670,pathY,34,p.dynamicsPost ? p.compressor : p.eq);
    tap(727,L"POST",p.insertPost);
    stageTile(c,Stage::fader,768,pathY,33,m.level(id).on);
    const auto gain=ui.legend(id,v,1,m);
    stageTile(c,Stage::invert,170,194,26,p.reverse);
    c.text(L"INVERT",185,183,66,22,type413::caption,c.colors.paper,true);
    button413(c,161,216,82,L"LINK",m.linked(id));
    if (m.input(id)<localCount) button413(c,161,240,82,L"+48 V",m.phantom[m.input(id)]);
    knob(c,201,282,gain,gain.name);
    const auto sourceName=[&](int slot) {
        if (slot==0 || slot>channelCount) return slotName(slot);
        const int source=m.slotInput(slot);
        std::wstring name;
        if (source<localCount) name=L"Local "+channelNumber(source);
        else if (source>=aesA && source<aesB) name=L"A"+channelNumber(source-aesA);
        else if (source>=aesB && source<cardSource) name=L"B"+channelNumber(source-aesB);
        else if (source>=cardSource && source<auxSource) name=L"C"+channelNumber(source-cardSource);
        else if (source==silentSource) name=L"Off";
        else name=patchSourceName(source+1);
        return channelNumber(slot-1)+L" : "+name;
    };
    auto list=[&](int x,int w,int top,int rows,const wchar_t* title,int total,int selected,int current,auto name) {
        bracketHeading413(c,x,top,w,title,52);
        const int firstRow=std::clamp(selected-rows/2,0,total-rows);
        for (int i=0;i<rows;++i) {
            const int item=firstRow+i,y=top+24+i*20;
            listRowFrame413(c,x,y,w,20,item==selected,item==current);
            c.text(name(item),x+6,y,w-12,20,type413::label,c.colors.paper,true);
        }
    };
    list(14,132,174,9,L"SOURCE",matrixStrip+1,ui.sourceChoice(m,id),m.sourceSlot[id],sourceName);
    button413(c,268,206,77,L"DELAY",p.delay);
    knob(c,306,281,ui.legend(id,v,2,m),L"Delay");
    const float ms=p.delayTenths/10.f;
    value413(c,274,233,54,decimal(ms*.343f,2),L"m");
    value413(c,274,254,54,decimal(ms*1.125f),L"ft");
    c.box(357,198,239,177,c.colors.tab);
    button413(c,370,204,84,L"LO CUT",p.lowCut);
    value413(c,490,204,68,decimal(p.lowCutHz(),0),L"Hz");
    graph(c,363,227,1,p,4,m.rate(),233,135,true);
    button413(c,620,173,58,L"INS",p.insertOn);
    const auto effectName=[&](int slot) {
        auto name=insertName(slot);
        if (slot>0 && slot<firstAuxInsertSlot) {
            const auto code=std::string(effectTypes[m.effects[(slot-1)/2].type].code);
            name+=L" : "+std::wstring(code.begin(),code.end());
        }
        return name;
    };
    list(609,177,200,7,L"INSERT",maxInsertSlot+1,ui.insertChoice(m,id),p.insert,effectName);
}
void rail413(Canvas& c,int x,int top,int w,int h,float position,DWORD color) {
    const int capHeight=std::max(12,w);
    const int y=top+int((1.f-position)*(h-capHeight));
    c.box(x+w/2-2,top,5,h,c.colors.background);
    c.box(x+w/2-2,y+capHeight/2,5,top+h-y-capHeight/2,color);
    c.box(x,y,w,capHeight,c.colors.paper);
    c.box(x,y+capHeight/2,w,2,c.colors.border);
}
void sends413(Canvas& c,int id,const rackart::PanelView& v,const Mixer& m,const MeterLevels& levels) {
    const int count=sendCount(id), pitch=784/count;
    const int base=id<busStrip ? busStrip : matrixStrip;
    const auto& ch=m.channel(id);
    for (int k=0;k<count;++k) {
        const int x=8+k*pitch,w=pitch-3;
        const auto& send=m.send(id,k);
        const auto tap=ch.taps[k/2];
        const int hue=v.setup.strips[base+k].color%8;
        const DWORD color=hue ? stripColors[hue] : c.colors.border;
        c.box(x,117,w,184,c.colors.tab);
        c.text(std::to_wstring(k+1),x,122,w,20,type413::label,c.colors.paper);
        const bool sub=tap==Tap::subgroup;
        if (!sub) rail413(c,x+w/4-5,152,11,88,send.level.fader.normalized(),color);
        c.meter(x+w/2,150,w/2-3,93,meterDb(levels.sends[id][k]));
        c.box(x,244,w,4,color);
        button413(c,x,274,w,L"MUTE",!send.level.on);
        if (k%2) continue;
        const int pairWidth=2*pitch-3;
        if (m.linked(base+k)) {
            bracketHeading413(c,x,89,pairWidth,L"LINKED",49);
        }
    }
    // Draw pair-wide controls after both destination columns have been painted.
    for (int k=0;k<count;k+=2) {
        const int x=8+k*pitch,w=2*pitch-3;
        if (m.linked(base+k)) {
            const int pos=m.send(id,k).panFollow ? m.pan(id) : m.pan(id,k);
            c.panIndicator413(x+3,248,w-6,19,pos);
        }
        c.box(x,301,w,19,c.colors.well);
        c.text(uppercase(tapName(ch.taps[k/2])),x,301,w,19,type413::detail,c.colors.paper);
    }
    if (count==16) {
        const int left=7+v.sendStart*pitch,right=left+4*pitch-1;
        c.line(left,115,right,115,c.colors.amber,2);
        c.line(right,115,right,322,c.colors.amber,2);
        c.line(left,322,right,322,c.colors.amber,2);
        c.line(left,115,left,322,c.colors.amber,2);
    }
    // The branch points follow the signal path, including the configurable insert and dynamics positions.
    constexpr int pathY=365;
    constexpr std::array<int,5> taps{231,337,435,543,631};
    constexpr const wchar_t* labels[]={L"IN / LC",L"PRE EQ",L"POST EQ",L"PRE FDR",L"POST FDR"};
    const auto& p=ch.processing;
    const auto selectedTap=ch.taps[v.sendStart/2];
    const bool full=id<channelCount || id>=busStrip,subgroups=id<busStrip;
    const int first=id<channelCount ? 112 : 174;
    const int end=subgroups ? 677 : taps.back()+20;
    c.line(first-16,pathY,end,pathY,c.colors.border,2);
    c.line(end-6,pathY-4,end,pathY,c.colors.border,2);
    c.line(end-6,pathY+4,end,pathY,c.colors.border,2);
    stageTile(c,Stage::input,first,pathY,24,false);
    if (id<channelCount) {
        stageTile(c,Stage::delay,first+40,pathY,26,p.delay);
        stageTile(c,Stage::lowCut,first+80,pathY,26,p.lowCut);
    }
    for (int i=0;i<int(taps.size());++i) {
        const int x=taps[i];
        const auto color=selectedTap==Tap(i) ? c.colors.amber : c.colors.border;
        c.line(x,344,x,pathY,color,2);
        c.line(x-4,350,x,344,color,2);
        c.line(x+4,350,x,344,color,2);
        c.text(labels[i],x-40,323,80,20,type413::detail,c.colors.paper);
    }
    if (subgroups) c.text(L"SUB GRP",end+4,pathY-10,73,20,type413::detail,
                          selectedTap==Tap::subgroup ? c.colors.amber : c.colors.paper,true);
    const auto between=[&](int left,bool gate,bool insert,bool dyn,bool after) {
        const int parts=int(gate)+int(insert)+int(dyn);
        int part=0;
        const auto place=[&](Stage stage,bool enabled) {
            ++part;
            const int pitch=(taps[left+1]-taps[left])/(parts+1);
            stageTile(c,stage,taps[left]+part*pitch,pathY,std::min(30,pitch-4),enabled);
        };
        if (gate) place(Stage::gate,p.gate);
        if (insert && !after) place(Stage::insert,p.insertOn);
        if (dyn) place(Stage::dynamics,p.compressor);
        if (insert && after) place(Stage::insert,p.insertOn);
    };
    between(0,id<channelCount,full && !p.insertPost,full && !p.dynamicsPost,false);
    stageTile(c,Stage::eq,(taps[1]+taps[2])/2,pathY,46,p.eq);
    between(2,false,full && p.insertPost,full && p.dynamicsPost,true);
    stageTile(c,Stage::fader,(taps[3]+taps[4])/2,pathY,40,m.level(id).on);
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
    if (v.profile==Profile::v4_13) {
        constexpr int modeX=162;
        for (int mode=0;mode<2;++mode) {
            const int y=140+mode*27;
            const bool active=bool(mode)==m.lcr;
            c.text(mode ? L"LCR" : L"LR + SUB",68,y,90,25,type413::label,c.colors.paper,true);
            c.ellipse(modeX,y+5,14,14,active ? c.colors.amber : c.colors.tab,c.colors.border);
            if (active) {
                c.line(modeX+3,y+12,modeX+6,y+15,c.colors.ink,1.5f);
                c.line(modeX+6,y+15,modeX+11,y+9,c.colors.ink,1.5f);
            }
        }
        if (id<matrixStrip) c.line(162,226,162,352,c.colors.border,2);
        for (int i=0;id<matrixStrip && i<2;++i) {
            const int x=90+i*143;
            const auto e=ui.legend(id,v,i,m);
            c.text(i ? L"M/C BUS" : L"STEREO BUS",x-56,200,112,23,type413::label,c.colors.paper);
            button413(c,x-27,228,54,uppercase(e.button),e.lit);
            knob(c,x,257,e,i ? L"Level" : e.name);
        }
        constexpr const wchar_t* names[]={L"LEFT",L"SUB",L"RIGHT"};
        for (int i=0;i<3;++i) {
            const int x=331+i*155;
            const auto& f=m.level(i==1 ? monoStrip : stereoStrip).fader;
            c.box(x,88,151,295,c.colors.well);
            c.box(x,88,151,25,c.colors.tab);
            c.text(names[i],x,88,151,25,type413::heading,c.colors.paper);
            rail413(c,x+17,132,27,222,f.normalized(),c.colors.amber);
            c.meter(x+62,125,45,244,i==1 ? meterDb(levels.mono) : mainDb[i/2]);
            c.meterLabels(x+108,125,40,244,13,c.colors.paper,false);
        }
        return;
    }
    c.text(L"Pan Mode", 141, 102, 126, 24, 16);
    c.check(165, 128, L"LCR", m.lcr);
    c.check(165, 150, L"LR/Mono", !m.lcr);
    for (int i = 0; id < matrixStrip && i < 2; ++i) {
        int x = 93 + i * 110;
        auto e = ui.legend(id, v, i, m);
        c.badge(e.button, x - 32, 195, 64, e.lit);
        knob(c, x, 224, e, i ? L"Mono (dB)" : e.name);
    }
    const wchar_t *titles[] = {L"Left",L"Mono",L"Right"};
    for (int i = 0; i < 3; ++i) {
        int x = 299 + i * 132;
        c.text(titles[i],x,95,98,24,18,c.colors.textInk,true);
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
                    const MeterLevels &levels, const std::array<int, 2> &mainDb, const Spectrum& spectrum, bool safe) const {
    const bool preview = v.profile == lcd::Profile::v4_13;
    if (preview) c.box(0,79,800,319,c.colors.face);
    else c.pageBody();
    switch (v.tab) {
    case 0:
        overview(c, *this, id, v, m, levels, preview && safe);
        break;
    case 1:
        if (preview && id < channelCount) config413(c, *this, id, v, m, levels);
        else config(c, *this, id, v, m, levels);
        break;
    case 2: case 3: case 4:
        drawProcessing(c,id,v,m,levels,spectrum);
        break;
    case 5:
        if (preview) sends413(c,id,v,m,levels);
        else sends(c, id, v, m, levels);
        break;
    case 6:
        mainPage(c, *this, id, v, m, levels, mainDb);
        break;
    }
    if (v.muteGroupsOpen) return;
    lcd::Encoders encoders{};
    for (int i = 0; i < 6; ++i) {
        encoders[i] = legend(id,v,i,m);
        if (!preview) c.encoder(i,encoders[i]);
    }
    if (preview) {
        for (int i=0; i<6; ++i) {
            auto& e=encoders[i];
            e.capitalizeLabels();
            const auto control=binding(id,v,i,m);
            if (control==HomeControl::insertPosition || control==HomeControl::dynamicsPosition ||
                control==HomeControl::dcaGroup || control==HomeControl::muteGroup) {
                e.position=-1;
                e.turnIcon=lcd::ActionIcon::horizontal;
            }
            if (control==HomeControl::source || control==HomeControl::scroll || control==HomeControl::selectStrip ||
                control==HomeControl::insertSlot || (v.tab==4 && i>=4)) e.position=-1;
            e.separateUnit();
        }
        lcd::footer413(c,encoders,{},type413::encoderCaps);
    }
    int count = layers(id,v.tab);
    if (count > 1 && !(preview && v.tab==4)) {
        for (int i = 0; i < count; ++i) {
            int x = 796 - 14*(count-i);
            c.box(x, 383, 13, 13, i == v.layer ? (preview ? c.colors.amber : c.colors.paper) : c.colors.well);
            c.text(std::to_wstring(i + 1), x, 383, 13, 13, 12,
                   i == v.layer ? c.colors.textInk : c.colors.paper);
        }
    }
}
} // namespace x32
