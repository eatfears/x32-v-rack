#include "ui/rack.h"
#include "math_constants.h"
#include "effects/effects.h"
#include "effects/effect_signal.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>

namespace {
using namespace x32;
// Menu order follows Rack manual section 7.6.1. Image numbers follow chapter 4.
struct RackType { const char* code; int picture; int controlFace = -1; int rows = 1; };
constexpr RackType menu[] = {
    {"HALL",7},{"PLAT",6},{"VREV",9},{"VRM",8},{"AMBI",3},{"GATE",5},{"RVRS",4},
    {"DLY",1},{"3TAP",2},{"CRS",13},{"FLNG",14},{"PHAS",15},{"FILT",22},{"ROTA",12},
    {"PAN",16},{"D/RV",23},{"CR/R",24},{"FL/R",25},{"D/CR",26},{"D/FL",27},
    {"GEQ2",28},{"GEQ",-1},{"TEQ2",29},{"TEQ",34},{"WAVD",19},{"LIM",0},
    {"ENH2",-1,0,2},{"ENH",21},{"EXC2",-1,1,2},{"EXC",20},{"IMG",11},{"AMP2",44},{"AMP",18},
    {"DRV2",45},{"DRV",10},{"PIT2",46},{"PIT",17},{"DES2",-1,4,1},{"DES",35},
    {"RPLT",-1},{"ROOM",-1},{"CHAM",-1},{"4TAP",30},{"DIMC",31},{"SUB",32},{"MODD",33},
    {"P1A",36},{"P1A2",-1,6,2},{"PQ5",37},{"PQ5S",-1,7,2},{"CMB",38},{"CMB2",-1,8,2},{"FAC",-1,2,1},
    {"FAC1M",-1,2,2},{"FAC2",39},{"LEC",40},{"LEC2",-1,5,2},{"ULC",-1,3,1},{"ULC2",42},{"EDI",41},
    {"SON",43}
};
// Knob centers on X32-Edit panels in 456 x 128 atlas row coordinates.
// A negative radius denotes a switch indicator.
struct FaceControl { int parameter, x, y, radius; };
const std::vector<FaceControl> faceControls[] = {
    {{0,102,64,13},{1,184,64,13},{2,226,64,13},{3,267,64,13},{4,309,64,13},{5,350,64,13},{6,390,64,13},{7,65,56,-4}},
    {{0,121,63,14},{1,175,63,14},{2,228,63,14},{3,281,63,14},{4,333,63,14},{5,386,63,14},{6,66,79,-4}},
    {{0,45,33,-4},{1,212,59,25},{2,292,59,25},{3,356,43,12},{4,252,95,7},{5,407,48,13},{6,330,95,7}},
    {{0,431,75,-4},{1,80,62,24},{2,177,62,24},{3,258,37,8},{4,258,96,8},{5,309,62,8}},
    {{0,76,67,13},{1,171,67,13},{2,282,67,13},{3,376,67,13},{4,125,94,-4},{5,330,94,-4}},
    {{0,65,79,-4},{1,128,80,16},{2,328,80,16},{3,392,90,-4},{4,371,39,12}},
    {{0,65,94,-4},{1,65,31,11},{2,123,31,11},{3,152,91,9},{4,183,31,11},{5,227,91,11},
     {6,270,31,11},{7,300,91,9},{8,328,31,11},{9,397,31,9},{10,402,101,-4}},
    {{0,65,94,-4},{1,66,31,11},{2,159,31,10},{3,159,92,11},{4,228,31,10},{5,228,92,11},
     {6,299,31,10},{7,299,92,11},{8,402,101,-4}},
    {{0,163,91,-3},{2,59,28,8},{3,101,28,8},{4,143,28,8},{5,163,82,-3},{6,185,28,8},{7,163,101,-3},
     {8,228,28,8},{9,152,81,-3},{10,270,28,8},{11,59,85,8},{12,101,85,8}}
};

int menuIndex(int type) {
    auto entry = std::find_if(std::begin(menu),std::end(menu),[&](const RackType& item) {
        return std::string_view(item.code)==effectTypes[type].code;
    });
    return entry==std::end(menu) ? -1 : int(entry-std::begin(menu));
}
int effectType(int index) {
    auto it=std::find_if(std::begin(effectTypes),std::end(effectTypes),[&](const EffectType& e) {
        return std::string_view(e.code)==menu[index].code;
    });
    return int(it-std::begin(effectTypes));
}
std::wstring feedName(int feed) {
    return feed==17 ? L"M/C" : feed ? L"Bus "+channelNumber(feed-1) : L"Insert";
}
void bar(lcd::Canvas& c,int x,int y,float peak) {
    c.box(x,y,44,16,c.colors.background);
    int lit=int(std::clamp((lcd::meterDb(peak)+60.f)/60.f,0.f,1.f)*10);
    for (int i=0;i<10;++i) c.box(x+2+4*i,y+2,3,12,i<lit ? (i>=8 ? c.colors.amber : c.colors.effectMeterLit) : c.colors.effectMeterUnlit);
}
void drawGraphicEq(lcd::Canvas& c,const Mixer::Effect& fx,int layer,const Spectrum* analyzer=nullptr,
                   const Mixer::RtaSettings* rta=nullptr) {
    const auto& params=effectControls(fx.type);
    bool dual=params.size()==64;
    c.panel(18,138,764,214,c.colors.background);
    for (int side=0;side<(dual ? 2 : 1);++side) {
        int y=dual ? 150+98*side : 151;
        int height=dual ? 64 : 153;
        if (analyzer && (!dual || side==int(layer*6>=32)))
            c.spectrum(44,y,31*23,height,*analyzer,rta->geqSpec,rta->gain*6,rta->autoGain,rta->opacity());
        if (dual) c.text(side ? L"B" : L"A",22,y,18,height,13,c.colors.paper,true);
        for (int k=0;k<32;++k) {
            int index=32*side+k, x=44+23*k;
            int center=y+height/2;
            c.box(x+3,y,4,height,c.colors.controlTrack);
            c.line(x,center,x+11,center,c.colors.border);
            int handle=center-int(fx.values[index]*(height-8)/30);
            bool editing=index/6==layer;
            c.box(x-2,handle-3,14,7,editing ? c.colors.amber : c.colors.paper);
            if (k%3==0 || k==31) {
                auto name=k==31 ? std::string("M") : params[k].name.substr(0,params[k].name.find(' '));
                c.text(std::wstring(name.begin(),name.end()),x-14,y+height+2,37,18,11,c.colors.paper);
            }
        }
    }
}

}

void Rack::editEffects(int enc, int steps, bool push, x32::Mixer& m) {
    if (tab) {
        if (push && enc==5) { tab=layer=0; syncSource(m); return; }
        auto& fx=m.effects[tab-1];
        const auto& params=effectControls(fx.type);
        int index=6*layer+enc;
        if (push && index>=0 && index<int(params.size()) &&
            !params[index].options.empty() && params[index].high==1)
            changeEffectParameter(fx,index,1-fx.values[index]);
        if (!push && index>=0 && index<int(params.size())) {
            const auto& p=params[index];
            float position=p.normalized(fx.values[index]);
            float step=p.options.empty() && !p.integral ? .005f : 1.f/(p.high-p.low);
            changeEffectParameter(fx,index,p.physical(position+step*steps));
        }
        return;
    }
    if (enc==5) {
        if (push) tab=fxSlot+1;
        else fxSlot=std::clamp(fxSlot+steps,0,7);
        syncSource(m);
        return;
    }
    if (enc<2 && fxSlot<4) {
        int side=2*fxSlot+enc;
        if (push) {
            if (fxCandidates[side]) m.fxFeed[side]=*fxCandidates[side];
            fxCandidates[side].reset();
        } else fxCandidates[side]=std::clamp(fxCandidates[side].value_or(m.fxFeed[side])+steps,0,17);
    } else if (push && (enc==2 || enc==3)) {
        int side=2*fxSlot+enc-2;
        if (fxSlot<4 && m.fxFeed[side]) {
            auto& level=m.level(x32::fxStrip+side);
            level.on=!level.on;
        } else {
            int strip=m.insertOwner(side+1);
            if (strip>=0) {
                auto& p=m.channel(strip).processing;
                p.insertOn=!p.insertOn;
            }
        }
    } else if (enc==4) {
        auto& fx=m.effects[fxSlot];
        int type=fxTypeChoice.value_or(fx.type);
        if (!push) {
            int index=menuIndex(type), direction=steps>0 ? 1 : -1;
            if (index<0 && direction<0) index=int(std::size(menu));
            for (int next=index+direction; steps && next>=0 && next<int(std::size(menu)); next+=direction) {
                int candidate=effectType(next);
                if (fxSlot>=4 && !effectTypes[candidate].insertSlot) continue;
                fxTypeChoice=candidate;
                steps-=direction;
            }
        } else if (type!=fx.type) {
            x32::selectEffect(fx,type);
            fxTypeChoice.reset();
        }
    }
}

void Rack::drawEffectPicture(Gdiplus::Graphics& g,lcd::Canvas& c,const x32::Mixer::Effect& fx,
                             int x,int y,int w,int h,int activeLayer) const {
    using namespace lcd;
    const int type=fx.type;
    const auto& params=effectControls(type);
    const int index=menuIndex(type);
    const bool graphicEq=type>=fxdsp::DualGEQ && type<=fxdsp::TrueEQ;
    if (graphicEq && activeLayer>=0) { drawGraphicEq(c,fx,activeLayer); return; }

    auto saved=g.Save();
    g.TranslateTransform(float(x),float(y));
    g.ScaleTransform(w/764.f,h/214.f);
    g.SetClip(Gdiplus::Rect(0,0,764,214),Gdiplus::CombineModeIntersect);
    const bool detail=activeLayer>=0;
    if (graphicEq) {
        g.TranslateTransform(-18.f,-138.f);
        drawGraphicEq(c,fx,0);
        g.Restore(saved);
        return;
    }
    const int bank=detail ? activeLayer : 0;
    const int picture=index>=0 ? menu[index].picture : -1;
    if (index>=0 && menu[index].controlFace>=0) {
        const auto& model=menu[index];
        const int stride=int(params.size())/model.rows;
        for (int row=0; row<model.rows; ++row) {
            auto transform=g.Save();
            int inset=model.rows==2 ? 31 : 0;
            g.TranslateTransform(float(inset),float(row*214/model.rows));
            g.ScaleTransform((764-inset)/456.f,214.f/(128*model.rows));
            g.DrawImage(fxControlFaces.get(),Gdiplus::Rect(0,0,456,128),0,model.controlFace*128,456,128,Gdiplus::UnitPixel);
            for (const auto& knob : faceControls[model.controlFace]) {
                int p=row*stride+knob.parameter;
                bool selected=detail && p/6==bank;
                float norm=params[p].normalized(fx.values[p]);
                int r=std::abs(knob.radius);
                if (knob.radius<0) {
                    c.ellipse(knob.x-r,knob.y-r,2*r,2*r,norm>.5f ? c.colors.amber : c.colors.well,c.colors.ink);
                } else {
                    double angle=(135.+270.*norm) * x32::math::pi<double> / 180.;
                    c.ellipse(knob.x-r,knob.y-r,2*r,2*r,c.colors.effectKnob,selected ? c.colors.amber : c.colors.ink);
                    c.line(knob.x,knob.y,knob.x+(r-1)*std::cos(angle),knob.y+(r-1)*std::sin(angle),c.colors.paper,2);
                }
            }
            if (model.controlFace==8 && detail) {
                for (int band=0; band<5; ++band) {
                    const float peak=meters.fxBands[(tab-1)*2+row][band];
                    const int n=int(std::clamp((lcd::meterDb(peak)+60.f)/60.f,0.f,1.f)*12);
                    for (int cell=0; cell<12; ++cell)
                        c.box(308+21*band,89-6*cell,12,5,cell<n ? c.colors.amber : c.colors.well);
                }
            }
            g.Restore(transform);
            if (model.rows==2) {
                int top=row*107;
                c.box(0,top,inset,107,c.colors.background);
                bool midSide=std::string_view(model.code)=="FAC1M";
                c.text(midSide ? (row ? L"S" : L"M") : (row ? L"B" : L"A"),0,top,inset,107,18,c.colors.paper,true);
            }
        }
        g.Restore(saved);
        return;
    }
    if (picture<0) {
        // Rich Plate, Room and Chamber share the panel with linear controls.
        c.panel(1,1,762,212,c.colors.effectFace,6);
        c.panel(12,9,740,42,c.colors.effectHeader,3);
        c.text(effectTypes[type].name,26,12,710,34,22,c.colors.effectTitle,true,true);
        for (int enc=0;enc<6 && 6*bank+enc<int(params.size());++enc) {
            int p=6*bank+enc, cx=68+enc*126;
            const auto& param=params[p];
            c.text(std::wstring(param.name.begin(),param.name.end()),cx-59,54,118,22,15,c.colors.textInk,true);
            for (int k=0;k<8;++k) c.line(cx-31,84+11*k,cx+31,84+11*k,c.colors.border);
            c.box(cx-3,81,6,83,c.colors.well);
            int handle=158-int(73*param.normalized(fx.values[p]));
            c.panel(cx-22,handle,44,10,c.colors.background,3);
            c.line(cx-17,handle+4,cx+17,handle+4,c.colors.amber);
            auto value=param.display(fx.values[p]);
            c.text(std::wstring(value.begin(),value.end()),cx-59,176,118,27,17,c.colors.textInk,true);
        }
        g.Restore(saved);
        return;
    }
    const int height=detail ? 140 : 214;
    g.DrawImage(fxPanels.get(),Gdiplus::Rect(0,0,764,height),
                0,picture*128,456,128,Gdiplus::UnitPixel);
    if (detail) {
        c.box(0,height,764,214-height,c.colors.effectFooter);
        for (int enc=0;enc<6 && 6*bank+enc<int(params.size());++enc) {
            int p=6*bank+enc, cx=68+enc*126;
            const auto& param=params[p];
            c.dial(cx,height+26,17,param.normalized(fx.values[p]));
            c.text(std::wstring(param.name.begin(),param.name.end()),cx-60,height+46,120,23,15,c.colors.paper,true);
        }
    }
    g.Restore(saved);
}
void Rack::drawEffects(Gdiplus::Graphics& g,lcd::Canvas& c,const x32::Mixer& m) const {
    using namespace lcd;
    drawTabs(c);
    c.pageBody();
    std::array<Encoder,6> knobs{};
    if (tab) {
        int type=m.effects[tab-1].type;
        c.text(effectTypes[type].name,12,93,776,34,22,c.colors.textInk,true);
        const auto& fx=m.effects[tab-1];
        const auto view=rtaView(m,true);
        if (view==RtaView::graphicEq && spectrum.tap==analysisTap(m,displayStrip,view))
            drawGraphicEq(c,fx,layer,&spectrum,&m.rta);
        else drawEffectPicture(g,c,fx,18,138,764,214,layer);
        const auto& params=effectControls(type);
        if (type==fxdsp::Combinator || type==fxdsp::DualCombinator) {
            for (int lr=0;lr<2;++lr) {
                int param=28+(type==fxdsp::DualCombinator ? 29*lr : 0);
                auto mode=params[param].display(fx.values[param]);
                c.text(std::wstring(mode.begin(),mode.end()),35+lr*380,355,80,22,14,c.colors.textInk,true);
                for (int k=0;k<5;++k) bar(c,120+lr*380+48*k,357,meters.fxBands[2*(tab-1)+lr][k]);
            }
        }
        for (int enc=0;enc<6 && 6*layer+enc<int(params.size());++enc) {
            int index=6*layer+enc;
            const auto& p=params[index];
            auto value=p.display(fx.values[index]);
            auto button=enc!=5 && !p.options.empty() && p.high==1 ? L"Switch" : L"";
            std::wstring name(p.name.begin(),p.name.end());
            if (std::string_view(effectTypes[type].code)=="FAC1M" && name.size()>2 && name[name.size()-2]==L' ')
                name.back()=index<int(params.size()/2) ? L'M' : L'S';
            knobs[enc]={name,std::wstring(value.begin(),value.end()),button,p.normalized(fx.values[index])};
        }
        knobs[5].button=L"Home";
    } else {
        for (int slot=0;slot<8;++slot) {
            int x=8+(slot/4)*393, y=113+(slot%4)*68;
            if (slot%4==0) c.text(slot ? L"FX5-8 (insert)" : L"FX1-4 (side-chain/insert)",x+3,86,380,25,16,c.colors.textInk,true,true);
            c.panel(x,y,389,65,slot==fxSlot ? c.colors.amber : c.colors.border,3);
            c.box(x+3,y+3,383,59,c.colors.face);
            c.text(std::to_wstring(slot+1),x+4,y+2,22,20,15,c.colors.textInk,true);
            int type=m.effects[slot].type;
            c.text(effectTypes[type].name,x+134,y+4,153,19,14,c.colors.textInk,true);
            drawEffectPicture(g,c,m.effects[slot],x+139,y+24,142,36);
            for (int lr=0;lr<2;++lr) {
                int side=slot*2+lr, row=y+12+lr*23;
                bool send=slot<4 && m.fxFeed[side]!=0;
                int strip=send ? -1 : m.insertOwner(side+1);
                auto source=send ? feedName(m.fxFeed[side]) : strip<0 ? L"Insert" : x32::stripName(strip);
                c.badge(source,x+24,row,66,send || strip>=0);
                bar(c,x+92,row+2,meters.fxInputs[side]);
                bar(c,x+285,row+2,meters.fxOutputs[side]);
                bool on=send ? !m.level(x32::fxStrip+side).on : strip>=0 && m.channel(strip).processing.insertOn;
                c.badge(send ? L"Mute" : L"Ins",x+332,row,52,on);
                if (slot!=fxSlot) continue;
                if (slot<4) {
                    int feed=fxCandidates[side].value_or(m.fxFeed[side]);
                    knobs[lr]={L"Source",feedName(feed),L"Select",feed/17.f};
                }
                if (send || strip>=0) knobs[2+lr]={{},{},send ? L"Mute" : L"Ins",-1,on};
            }
        }
        int type=fxTypeChoice.value_or(m.effects[fxSlot].type);
        auto code=std::string(effectTypes[type].code);
        knobs[4]={L"Type",std::wstring(code.begin(),code.end()),{},std::max(0,menuIndex(type))/float(std::size(menu)-1)};
        knobs[5]={L"Select",L"FX "+std::to_wstring(fxSlot+1),L"Edit",fxSlot/7.f};
    }
    for (int i=0;i<6;++i) c.encoder(i,knobs[i]);
}
