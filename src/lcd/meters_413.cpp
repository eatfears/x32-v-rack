#include "ui/rack.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>

namespace {
using namespace lcd;
using namespace x32;

struct MeterBank {
    int x, width, count;
    int edge(int i) const { return x + i * width / count; }
};

constexpr MeterBank inputBanks[] = {{15,370,16}, {411,371,16}};
constexpr int levelHeight = 73;
constexpr int scaleWidth = 26;

void title(Canvas& c, int x, int y, int width, const wchar_t* name) {
    c.box(x,y,width,24,c.colors.well);
    c.text(name,x,y,width,24,type413::compactHeading,c.colors.paper);
}

void scale(Canvas& c, int x, int top, bool gate = false, bool dynamics = false) {
    const auto tick = [&](int dy, const wchar_t* label) {
        c.text(label,x,top+dy-6,scaleWidth,15,type413::scale,c.colors.paper);
    };
    if (gate || dynamics) {
        tick(0,L"Thr");
        if (dynamics) { tick(15,L"-6"); tick(39,L"-12"); }
        tick(gate ? 20 : 64,L"-18");
    } else {
        tick(0,L"Clip"); tick(16,L"-6"); tick(32,L"-18"); tick(49,L"-36"); tick(65,L"-60");
    }
}

void level(Canvas& c, int center, int y, float peak) {
    // Four LED intervals between the labelled divisions on the compact meter.
    constexpr int thresholds[] = {0,-1,-2,-4,-6,-9,-12,-15,-18,-21,-24,-30,-36,-42,-48,-54,-60,-66};
    const int count = int(std::size(thresholds));
    const auto& p=c.colors;
    const float db=meterDb(peak);
    for (int i=0;i<count;++i) {
        const bool lit=db>=thresholds[i];
        const DWORD color=i==0 ? (lit?p.clipLit:p.clipUnlit) : i<9 ? (lit?p.amber:p.meterAmberUnlit)
                                                                  : (lit?p.meterGreenLit:p.meterGreenUnlit);
        c.box(center-7,y+i*levelHeight/count,14,(i+1)*levelHeight/count-i*levelHeight/count-1,color);
    }
}

void rail(Canvas& c, int center, int top, float pos, DWORD color, bool on) {
    constexpr int travel = 65;
    const int cap = top + int((1.f-pos)*travel);
    c.box(center-1,top,3,73,c.colors.background);
    c.box(center-2,cap+3,5,top+73-cap-3,color);
    c.box(center-6,cap-6,12,17,on ? c.colors.paper : c.colors.clipLit);
    c.box(center-5,cap+2,10,1,c.colors.border);
}

void label(Canvas& c,int x,int y,int width,const std::wstring& name) {
    c.text(name,x,y,width,21,type413::caption,c.colors.paper);
}

template<class Read>
void levelBank(Canvas& c, MeterBank bank, int y, Read read, int first=1, bool stereo=false) {
    for (int i=0;i<bank.count;++i) {
        const int x=bank.edge(i), w=bank.edge(i+1)-x;
        c.box(x,y-4,w-1,102,c.colors.tab);
        level(c,x+w/2,y,read(i));
        label(c,x,y+75,w,stereo ? (i ? L"R" : L"L") : std::to_wstring(first+i));
    }
}

void stripBank(Canvas& c,MeterBank bank,int base,const Mixer& m,const ConsoleSetup& setup,
               const MeterLevels& meters,bool pairs=false) {
    for (int i=0;i<bank.count;++i) {
        const int x=bank.edge(i), w=bank.edge(i+1)-x, id=base+i;
        const DWORD color=stripColors[setup.strips[id].color % 8];
        c.box(x,111,w-(pairs && i%2==0 ? 0 : 1),186,c.colors.tab);
        level(c,x+w/2,115,meters.strips[id]);
        rail(c,x+w/2,198,m.level(id).fader.normalized(),color,m.level(id).on);
        c.box(x,298,w,5,color);
        if (!pairs || i%2==1)
            label(c,pairs ? bank.edge(i-1) : x,276,pairs ? bank.edge(i+1)-bank.edge(i-1) : w,
                  std::to_wstring(pairs ? i/2+1 : base<channelCount ? id+1 : i+1));
    }
}

template<class Read>
void reduction(Canvas& c,MeterBank bank,int top,bool gate,bool numbered,Read read) {
    const int h=gate ? 28 : 73;
    for (int i=0;i<bank.count;++i) {
        const int x=bank.edge(i),w=bank.edge(i+1)-x;
        c.box(x,top-4,w-1,h+(numbered ? 28 : 9),c.colors.tab);
        const int rows=gate ? 7 : 20;
        const float db=read(i);
        for (int j=0;j<rows;++j) {
            const int y=j*h/rows;
            // Interpolate between the printed divisions of the reduction scale.
            const float threshold=gate ? 18.f*y/20 : y<15 ? 6.f*y/15 :
                y<39 ? 6.f+6.f*(y-15)/24 : 12.f+6.f*(y-39)/25;
            c.box(x+w/2-7,top+y,14,(j+1)*h/rows-y-1,
                  db>0 && db>=threshold ? c.colors.clipLit : c.colors.clipUnlit);
        }
        if (numbered) label(c,x,top+h+4,w,std::to_wstring(i+1));
    }
}
using RtaSettings = Mixer::RtaSettings;
struct RtaOption {
    const wchar_t* name;
    const wchar_t* code;
    int x,y,width;
    bool RtaSettings::*value;
};
constexpr RtaOption options[] = {
    {L"PRE EQ",L"EQp",11,369,77,&RtaSettings::eqPre},
    {L"SPECTROGRAPH",L"EQs",96,369,124,&RtaSettings::eqSpec},
    {L"USE RTA SOURCE",L"Src",235,369,132,&RtaSettings::geqSource},
    {L"POST GEQ",L"GEp",375,347,113,&RtaSettings::geqPost},
    {L"SPECTROGRAPH",L"GEs",375,369,130,&RtaSettings::geqSpec},
    {L"SOLO PRIORITY",L"Solo",516,369,132,&RtaSettings::soloPriority}
};

std::wstring sourceName(int index) {
    return index==0 ? L"Selected Ch" : index==1 ? L"Monitor" : stripName(index-2);
}

void rtaGraph(Canvas& c,const Spectrum& spectrum,const RtaSettings& r,RtaTap tap) {
    const auto& p=c.colors;
    constexpr int left=39, right=767, top=94, bottom=313, range=36;
    c.box(6,84,778,251,p.well);
    c.box(10,88,770,243,p.border);
    c.box(14,92,762,235,p.background);
    if (tap.strip>=0 && spectrum.tap==tap && spectrum.rowsWritten) {
        if (r.meterSpec) c.spectrum(left,top,right-left,bottom-top,spectrum,true,r.gain*6,r.autoGain,100,range);
        else {
            const auto& latest=spectrum.latest();
            const int gain=r.autoGain ? std::clamp(122-int(*std::max_element(latest.begin(),latest.end())),0,24) : r.gain*6;
            const auto height=[&](float value) {
                return int((bottom-top)*std::clamp((value-128+gain+range)/range,0.f,1.f));
            };
            const int rows=int(std::min<std::uint64_t>(spectrum.rowsWritten,Spectrum::rows));
            const float fallPerRow=6.f/r.decaySeconds();
            for (int band=0;band<Spectrum::bands;++band) {
                float bar=latest[band], held=bar;
                for (int age=1;age<rows;++age) {
                    const float prior=spectrum.history[(spectrum.next()+Spectrum::rows-1-age)%Spectrum::rows][band];
                    bar=std::max(bar,prior-age*fallPerRow);
                    if (age<=r.peakHold*10) held=std::max(held,prior);
                }
                const int x=left+band*(right-left)/Spectrum::bands;
                const int w=left+(band+1)*(right-left)/Spectrum::bands-x-1;
                const int h=height(bar);
                if (h) {
                    if (r.colouredBars) {
                        constexpr int zones=6;
                        for (int z=0;z<zones;++z) {
                            const int base=z*(bottom-top)/zones;
                            if (h<=base) break;
                            const int end=std::min(h,(z+1)*(bottom-top)/zones);
                            c.box(x,bottom-end,w,end-base,p.spectrum[z+1]);
                        }
                    } else c.box(x,bottom-h,w,h,p.amber);
                }
                if (r.peakHold && height(held)>h) c.box(x,bottom-height(held),w,2,p.paper);
            }
        }
    }
    for (int db=-6;db>-range;db-=6) {
        const int y=top-db*(bottom-top)/range;
        c.line(left,y,right,y,p.border);
        c.text(std::to_wstring(db),16,y-8,23,16,type413::scale,p.paper);
    }
    for (int decade : {10,100,1000,10000}) for (int n=1;n<10;++n) {
        const int hz=decade*n;
        if (hz<20 || hz>20000) continue;
        const int x=left+int(std::lround((right-left)*std::log10(hz/20.)/3));
        c.line(x,100,x,bottom,p.border);
        if (n==1 || n==2 || n==3 && hz>=300 || n==4 || n==6 || n==8 || hz==5000) {
            const auto name=hz<1000 ? std::to_wstring(hz) : std::to_wstring(hz/1000)+L"k";
            c.text(name,x-16,313,32,15,type413::scale,p.paper);
        }
    }
    c.textRight(tap.strip==dcaStrip ? L"Monitor" : tap.strip>=0 ? stripName(tap.strip) : L"",634,94,123,22,15,p.paper,true);
}
} // namespace

void Rack::drawMeters413(lcd::Canvas& c,const x32::Mixer& m) const {
    using namespace x32;
    c.box(0,79,800,401,c.colors.face);
    if (tab==0) {
        title(c,15,85,767,L"INPUT CHANNELS");
        title(c,15,303,767,L"GATE GAIN REDUCTION");
        title(c,15,367,767,L"DYN GAIN REDUCTION");
        scale(c,385,115); scale(c,385,332,true); scale(c,385,396,false,true);
        for (int b=0;b<2;++b) {
            const MeterBank bank=inputBanks[b];
            const int base=b*bank.count;
            stripBank(c,bank,base,m,setup,meters);
            reduction(c,bank,332,true,false,[&](int i){return meters.reduction[base+i].gate;});
            reduction(c,bank,396,false,false,[&](int i){return meters.reduction[base+i].compressor;});
        }
    } else if (tab==1) {
        constexpr MeterBank buses{38,370,16}, matrices{481,138,6}, main{672,71,3};
        const auto group=[&](MeterBank bank,int base,const wchar_t* name) {
            title(c,bank.x,85,bank.width,name);
            stripBank(c,bank,base,m,setup,meters);
            scale(c,bank.edge(bank.count),115);
            reduction(c,bank,347,false,true,[&](int i){return meters.reduction[base+i].compressor;});
            scale(c,bank.edge(bank.count),347,false,true);
        };
        group(buses,busStrip,L"MIX BUS"); group(matrices,matrixStrip,L"MATRIX");
        title(c,buses.x,317,buses.width,L"DYN GAIN REDUCTION");
        title(c,matrices.x,317,main.edge(3)-matrices.x,L"DYN GAIN REDUCTION");
        title(c,main.x,85,main.width,L"MAIN BUS");
        for (int i=0;i<3;++i) {
            const int x=main.edge(i),w=main.edge(i+1)-x;
            c.box(x,111,w,186,c.colors.tab);
            level(c,x+w/2,115,i ? std::pow(10.f,mainDb[i-1]/20.f) : meters.mono);
        }
        for (int i=0;i<2;++i) {
            const int x=main.edge(i),w=main.edge(i ? 3 : 1)-x;
            const int id=i ? stereoStrip : monoStrip;
            const auto color= lcd::stripColors[setup.strips[id].color%8];
            rail(c,x+w/2,198,m.level(id).fader.normalized(),color,m.level(id).on);
            label(c,x,276,w,i ? L"LR" : L"S");
            c.box(x,298,w,5,color);
            reduction(c,{x,w,1},347,false,false,[&](int){return meters.reduction[id].compressor;});
            c.box(x,420,w-1,25,c.colors.tab);
            label(c,x,424,w,i ? L"LR" : L"S");
        }
        scale(c,743,115); scale(c,743,347,false,true);
    } else if (tab==2) {
        constexpr MeterBank sends{75,138,6}, returns{260,185,8}, fx{518,185,8};
        title(c,sends.x,85,sends.width,L"AUX SENDS");
        title(c,returns.x,85,returns.width,L"AUX RETURNS");
        title(c,fx.x,85,fx.width,L"FX RETURNS");
        levelBank(c,sends,115,[&](int i){return meters.outputs[auxPatch+i];});
        stripBank(c,returns,auxStrip,m,setup,meters);
        stripBank(c,fx,fxStrip,m,setup,meters,true);
        for (auto bank : {sends,returns,fx}) scale(c,bank.edge(bank.count),115);
    } else if (tab==3) {
        title(c,15,85,767,L"INPUTS");
        for (int b=0;b<2;++b) {
            const MeterBank bank=inputBanks[b];
            levelBank(c,bank,115,[&](int i){return meters.inputs[b*bank.count+i];},1+b*bank.count);
            title(c,bank.x,344,bank.width,b ? L"P16 ULTRANET OUTPUTS" : L"OUTPUTS");
            levelBank(c,bank,374,[&](int i){return meters.outputs[(b ? p16Patch : outPatch)+i];});
        }
        const auto group=[&](MeterBank bank,const wchar_t* name,auto read,bool stereo=false) {
            title(c,bank.x,214,bank.width,name);
            if (bank.count==2) {
                c.box(bank.x,241,bank.width,102,c.colors.tab);
                bank.x+=(bank.width-46)/2;
                bank.width=46;
            }
            levelBank(c,bank,245,read,1,stereo);
        };
        group({15,139,6},L"AUX SENDS",[&](int i){return meters.outputs[auxPatch+i];});
        group({201,184,8},L"AUX RETURNS",[&](int i){return meters.inputs[auxStrip+i];});
        group({634,63,2},L"AES/EBU",[&](int i){return meters.outputs[aesPatch+i];});
        group({720,62,2},L"MONITOR",[&](int i){return i ? meters.monitor.right : meters.monitor.left;},true);
        for (int y : {115,245,374}) scale(c,385,y);
        scale(c,155,245); scale(c,696,245);
    } else if (tab==4) {
        using namespace lcd;
        const auto& r=m.rta;
        const auto& p=c.colors;
        rtaGraph(c,spectrum,r,analysisTap(m,displayStrip,RtaView::meters));
        title(c,15,341,201,L"CHANNEL EQ DEFAULTS");
        title(c,235,341,127,L"GEQ DEFAULTS");
        title(c,516,341,129,L"RTA SOURCE");
        for (int i=0;i<int(std::size(options));++i) {
            const auto& o=options[i];
            if (i==previewRtaOption) {
                c.box(o.x,o.y,o.width,22,p.amber);
                c.box(o.x+2,o.y+2,o.width-4,18,p.face);
            }
            c.box(o.x+3,o.y+4,14,14,p.well);
            c.box(o.x+5,o.y+6,10,10,r.*o.value ? p.amber : p.face);
            c.text(o.name,o.x+19,o.y,o.width-19,22,type413::caption,p.paper,true);
        }
        const int first=std::max(0,r.source-1);
        for (int i=0;i<2;++i) {
            int id=first+i,y=345+i*21;
            const bool active=id==r.source;
            listRowFrame413(c,675,y,110,21,active,active);
            c.text(sourceName(id),678,y,106,21,type413::label,active ? p.amber : p.paper,true);
        }
        wchar_t seconds[16];
        swprintf_s(seconds,L"%.2f",r.decaySeconds());
        Encoders e{};
        e[0]={L"Select",options[previewRtaOption].code,L"SET"};
        e[1]={L"Peak Hold",r.peakHold ? std::to_wstring(r.peakHold) : L"OFF",
              r.meterSpec ? L"SPEC" : L"BAR",float(r.peakHold)/r.maxHold,false,L"BAR",L"SPEC"};
        e[2]={L"Decay",seconds,r.peakDetector ? L"PEAK" : L"RMS",float(r.decay)/r.maxDecay,false,L"PEAK",L"RMS",L"s"};
        e[3]={r.autoGain ? L"" : L"Gain",std::to_wstring(r.gain*6),L"AUTO GAIN",r.gain/10.f,r.autoGain};
        e[4]={L"EQ Overlay",std::to_wstring(r.opacity())+L"%",r.meterPre ? L"PRE" : L"POST",
              r.visibility/12.f,false,L"PRE",L"POST"};
        e[5]={L"Source",r.source==0 ? L"Sel" : r.source==1 ? L"Mon" : sourceName(r.source),L"COLOURED BARS",-1,r.colouredBars};
        c.box(0,396,800,84,p.background);
        footer413(c,e);
    } else if (tab==5) {
        using namespace lcd;
        const auto& p=c.colors;
        const auto& a=m.automix;
        c.ellipse(15,94,18,18,p.face,p.paper);
        c.text(L"i",15,93,18,19,type413::label,p.paper);
        c.text(L"AUTOMIX INFORMATION",45,93,355,23,type413::heading,p.paper,true);
        const wchar_t* help[]={
            L"Automix is a feature that helps you control levels of",
            L"several channels without having to move any fader.",L"",
            L"The Automix algorithm detects the levels of the assigned",
            L"channels, and adjusts their volume to keep a constant",
            L"general level. The Weight parameter can be used to adjust",
            L"the priority of each channel in that group.",
            L"The meter shows the applied level reduction.",L"",
            L"This feature is available on channels 1 to 8"};
        for (int i=0;i<int(std::size(help));++i)
            c.text(help[i],45,119+19*i,370,19,type413::label,p.paper,true);
        title(c,32,329,208,L"AUTOMIX GROUP ENABLE");
        button413(c,55,362,49,L"X",a.enabled[0]);
        button413(c,167,362,49,L"Y",a.enabled[1]);
        constexpr MeterBank bank{417,364,Automix::inputs};
        title(c,bank.x,85,bank.width,L"INPUT CHANNELS");
        title(c,bank.x,237,bank.width,L"AUTOMIX GROUP/WEIGHT");
        for (int i=0;i<bank.count;++i) {
            const int x=bank.edge(i),w=bank.edge(i+1)-x;
            const auto color=stripColors[setup.strips[i].color%8];
            c.box(x,112,w-1,104,p.tab);
            rail(c,x+12,119,m.level(i).fader.normalized(),color,m.level(i).on);
            level(c,x+w-12,119,meters.strips[i]);
            label(c,x,196,w,std::to_wstring(i+1));
            c.box(x,217,w,5,color);
            c.box(x,266,w-1,86,p.tab);
            const float pos=float(a.weight[i]+a.maxWeight)/(2*a.maxWeight);
            rail(c,x+12,272,pos,p.background,true);
            constexpr int segments=12;
            const float db=meters.automixReduction[i];
            for (int j=0;j<segments;++j)
                c.box(x+w-21,271+j*4,15,3,db>2*j ? color413::routeActive : p.spectrum[2]);
            const int group=a.group[i];
            button413(c,x,352,w-1,group==1 ? L"X" : group==2 ? L"Y" : L"OFF",group!=0);
        }
        constexpr int perBank=Automix::inputs/2;
        const int first=automixBank*perBank;
        const int x=bank.edge(first)-1, right=bank.edge(first+perBank);
        c.box(x,264,right-x,3,p.amber); c.box(x,373,right-x,3,p.amber);
        c.box(x,264,3,112,p.amber); c.box(right-2,264,2,112,p.amber);
        Encoders e{};
        e[0]={L"Scroll",first ? L"5..8" : L"1..4",L"ACTIVE",-1,a.enabled[0]};
        e[1].button=L"ACTIVE"; e[1].lit=a.enabled[1];
        for (int i=0;i<perBank;++i) {
            const int ch=first+i,group=a.group[ch];
            wchar_t value[16]; swprintf_s(value,L"%+.1f",a.weight[ch]*0.5);
            e[2+i]={L"Auto Weight",value,group==1 ? L"X" : group==2 ? L"Y" : L"",
                    float(a.weight[ch]+a.maxWeight)/(2*a.maxWeight),false,L"X",L"Y",L"dB"};
        }
        c.box(0,396,800,84,p.background);
        footer413(c,e,{0,0,.5f,.5f,.5f,.5f});
    }
}

void Rack::editMeters413(int enc,int steps,bool push,x32::Mixer& m) {
    if (tab==5) {
        auto& a=m.automix;
        if (enc<2) {
            if (push) a.enabled[enc]=!a.enabled[enc];
            else if (enc==0) automixBank=std::clamp(automixBank+steps,0,1);
        } else {
            const int ch=automixBank*(Automix::inputs/2)+enc-2;
            if (push) a.group[ch]=(a.group[ch]+1)%(Automix::groups+1);
            else a.weight[ch]=std::clamp(a.weight[ch]+steps,-a.maxWeight,a.maxWeight);
        }
        return;
    }
    if (tab!=4) return;
    auto& r=m.rta;
    auto turn=[&](int& value,int maximum){value=std::clamp(value+steps,0,maximum);};
    switch (enc) {
    case 0:
        if (push) { auto& value=r.*options[previewRtaOption].value; value=!value; }
        else turn(previewRtaOption,int(std::size(options))-1);
        break;
    case 1: if (push) r.meterSpec=!r.meterSpec; else turn(r.peakHold,r.maxHold); break;
    case 2: if (push) r.peakDetector=!r.peakDetector; else turn(r.decay,r.maxDecay); break;
    case 3: if (push) r.autoGain=!r.autoGain; else if (!r.autoGain) turn(r.gain,10); break;
    case 4: if (push) r.meterPre=!r.meterPre; else turn(r.visibility,12); break;
    case 5: if (push) r.colouredBars=!r.colouredBars; else turn(r.source,x32::dcaStrip+1); break;
    }
}
