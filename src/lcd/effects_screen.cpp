#include "ui/rack.h"
#include "effect_layout.h"
#include "effect_face_413.h"
#include "effects/effects.h"
#include "effects/effect_signal.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace {
using namespace x32;
// Menu order follows Rack manual section 7.6.1. Nonnegative thumbnail indices select rows in fx-thumbnails.jpg.
struct RackType { const char* code; int thumbnail; };
constexpr RackType menu[] = {
    {"HALL",7},{"PLAT",6},{"VREV",9},{"VRM",8},{"AMBI",3},{"GATE",5},{"RVRS",4},
    {"DLY",1},{"3TAP",2},{"CRS",13},{"FLNG",14},{"PHAS",15},{"FILT",22},{"ROTA",12},
    {"PAN",16},{"D/RV",23},{"CR/R",24},{"FL/R",25},{"D/CR",26},{"D/FL",27},
    {"GEQ2",28},{"GEQ",-1},{"TEQ2",29},{"TEQ",34},{"WAVD",19},{"LIM",0},
    {"ENH2",-1},{"ENH",21},{"EXC2",-1},{"EXC",20},{"IMG",11},{"AMP2",44},{"AMP",18},
    {"DRV2",45},{"DRV",10},{"PIT2",46},{"PIT",17},{"DES2",-1},{"DES",35},
    {"RPLT",-1},{"ROOM",-1},{"CHAM",-1},{"4TAP",30},{"DIMC",31},{"SUB",32},{"MODD",33},
    {"P1A",36},{"P1A2",-1},{"PQ5",37},{"PQ5S",-1},{"CMB",38},{"CMB2",-1},{"FAC",-1},
    {"FAC1M",-1},{"FAC2",39},{"LEC",40},{"LEC2",-1},{"ULC",-1},{"ULC2",42},{"EDI",41},
    {"SON",43}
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
const Gdiplus::Rect classicFace(18,138,764,214), previewFace(20,169,759,212);

void drawGraphicSide(Gdiplus::Graphics& g,lcd::Canvas& c,const Mixer::Effect& fx,const Gdiplus::Rect& bounds,
                     int rows,int bank,int first,int count,const Spectrum* analyzer,const Mixer::RtaSettings& rta) {
    const auto saved=g.Save();
    const int height=previewFace.Height/rows;
    g.TranslateTransform(float(bounds.X),float(bounds.Y));
    g.ScaleTransform(float(bounds.Width)/previewFace.Width,float(bounds.Height)/height);
    g.SetClip(Gdiplus::Rect(0,0,previewFace.Width,height),Gdiplus::CombineModeIntersect);
    const auto& p=c.colors;
    const lcd::EffectLayout413 layout{fx.type};
    const bool dual=layout.layers()==2, stacked=rows==2;
    const int titleHeight=stacked ? 19 : 41;
    const int trackTop=stacked ? 22 : 48, trackHeight=stacked ? 51 : 112;
    const int capHeight=stacked ? 10 : 20;
    c.box(0,0,previewFace.Width,height,0x485d96);
    const auto side=dual ? (bank ? L"B" : L"A") : L"";
    if (stacked) c.text(side,23,0,50,titleHeight,14,p.paper,true);
    else c.text(side,23,1,50,37,lcd::type413::activeTab,p.paper);
    const bool trueEq=fx.type==fxdsp::TrueEQ || fx.type==fxdsp::DualTrueEQ;
    std::wstring title=dual ? L"DUAL " : L"STEREO ";
    c.text(title+(trueEq ? L"TRUE EQ" : L"GEQ"),100,stacked ? 0 : -1,560,titleHeight,stacked ? 16 : 33,p.paper,true,false,true);
    for (int x : {12,745}) for (int y : {trackTop+9,trackTop+trackHeight-8}) {
        const int radius=stacked ? 5 : 6;
        c.ellipse(x-radius,y-radius,2*radius,2*radius,p.ink,p.border);
        c.line(x-2,y+2,x+2,y-2,p.border);
    }
    if (analyzer)
        c.spectrum(32,trackTop,661,trackHeight+1,*analyzer,rta.geqSpec,rta.gain*6,rta.autoGain,rta.opacity());
    const auto bandX=[](int i) { return i==lcd::EffectLayout413::bands ? 715 : 44+int(i*21.2f); };
    const auto& params=effectControls(fx.type);
    for (int i=0;i<layout.sideSize;++i) {
        const int index=bank*layout.sideSize+i, x=bandX(i);
        c.box(x-9,trackTop,18,trackHeight,0x324470);
        c.box(x-3,trackTop+3,6,trackHeight-5,p.ink);
        for (int tick=0;tick<5;++tick) {
            const int y=trackTop+3+tick*(trackHeight-8)/4;
            c.line(x-9,y,x-5,y,p.paper,2);
            c.line(x+5,y,x+9,y,p.paper,2);
        }
        const int margin=stacked ? 5 : 8;
        const int y=trackTop+trackHeight-margin-int(params[index].normalized(fx.values[index])*(trackHeight-2*margin));
        c.box(x-8,y-capHeight/2,16,capHeight,p.border);
        c.box(x-8,y-capHeight/4,16,capHeight/2-1,p.paper);
        c.line(x-8,y,x+8,y,p.ink);
        const auto& name=params[i].name;
        std::wstring label(name.begin(),name.end());
        c.verticalText(label.substr(0,label.find(L' ')),x-9,height-7,stacked ? 30 : 43,20,
                       stacked ? lcd::type413::scale : lcd::type413::label,p.paper);
    }
    if (count>0) {
        const int left=bandX(first)-12,right=bandX(first+count-1)+13;
        const int top=stacked ? titleHeight-2 : 38;
        c.outline(left,top,right-left,height-top-8,p.amber);
    }
    g.Restore(saved);
}

}

void Rack::editEffects(int enc, int steps, bool push, x32::Mixer& m) {
    if (tab) {
        if (push && enc==5) { tab=layer=0; syncSource(m); return; }
        auto& fx=m.effects[tab-1];
        const auto& params=effectControls(fx.type);
        int index=6*layer+enc;
        if (profile==lcd::Profile::v4_13 || fx.type==fxdsp::Vintage) {
            const lcd::EffectLayout413 layout{fx.type};
            layer=std::min(layer,layout.layers()-1);
            auto& first=fxBandScroll[tab-1];
            if (layout.graphic()) {
                if (!push && enc==0) first=std::clamp(first+steps,0,layout.bands-layout.window);
                if (push && enc==0) geqOnFaders=!geqOnFaders;
                if (push && enc==1) m.rta.geqSpec=!m.rta.geqSpec;
                if (push && enc==2) m.rta.geqPost=!m.rta.geqPost;
                const int start=layer*layout.sideSize;
                if (push && enc==3 && layout.layers()==2)
                    for (int i=0;i<layout.sideSize;++i)
                        changeEffectParameter(fx,layout.sideSize-start+i,fx.values[start+i]);
                if (push && enc==4)
                    for (int i=0;i<layout.sideSize;++i) changeEffectParameter(fx,start+i,0);
                if (push || enc==0) return;
            }
            if (push && fx.type==fxdsp::Vintage && layer==0 && enc==0) {
                changeEffectParameter(fx,4,1-fx.values[4]);
                return;
            }
            if (push && fx.type==fxdsp::VintageRoom && layer==0 && enc==1) {
                const int freeze=int(params.size())-1;
                changeEffectParameter(fx,freeze,1-fx.values[freeze]);
                return;
            }
            index=layout.parameter(layer,first,enc);
        }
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

void Rack::drawEffectThumbnail(Gdiplus::Graphics& g,lcd::Canvas& c,const Mixer::Effect& fx,
                               int x,int y,int w,int h,bool preset) const {
    const Gdiplus::Rect bounds(x,y,w,h);
    const lcd::EffectLayout413 layout{fx.type};
    const int thumbnailType=fx.type==fxdsp::GEQ ? fxdsp::DualGEQ : fx.type;
    const int row=menu[menuIndex(thumbnailType)].thumbnail;
    if (preset && layout.graphic()) {
        // Preset cards show the saved fader positions, including both sides.
        for (int side=0;side<layout.layers();++side) {
            const int top=h*side/layout.layers(), bottom=h*(side+1)/layout.layers();
            drawGraphicSide(g,c,fx,{x,y+top,w,bottom-top},layout.layers(),side,0,0,nullptr,{});
        }
    } else if (row>=0) {
        constexpr int width=218,height=61;
        g.DrawImage(fxThumbnails.get(),bounds,0,row*height,width,height,Gdiplus::UnitPixel);
    } else {
        static const MeterLevels silence{};
        lcd::drawEffectFace(g,c,fx,0,silence,0,bounds);
    }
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
        const EffectLayout413 layout{type};
        if (layout.graphic()) {
            const int first=layer*layout.encoders;
            const auto view=rtaView(m,true);
            const auto* analyzer=view==RtaView::graphicEq && spectrum.tap==analysisTap(m,displayStrip,view) ? &spectrum : nullptr;
            for (int side=0;side<layout.layers();++side) {
                const int start=first-side*layout.sideSize;
                const int low=std::clamp(start,0,layout.sideSize);
                const int high=std::clamp(start+layout.encoders,0,layout.sideSize);
                const int h=classicFace.Height/layout.layers();
                drawGraphicSide(g,c,fx,{classicFace.X,classicFace.Y+h*side,classicFace.Width,h},
                                layout.layers(),side,low,high-low,side==first/layout.sideSize ? analyzer : nullptr,m.rta);
            }
        } else drawEffectFace(g,c,fx,layer,meters,tab-1,classicFace);
        const auto& params=effectControls(type);
        if (type==fxdsp::Combinator || type==fxdsp::DualCombinator) {
            for (int lr=0;lr<2;++lr) {
                int param=28+(type==fxdsp::DualCombinator ? 29*lr : 0);
                auto mode=params[param].display(fx.values[param]);
                c.text(std::wstring(mode.begin(),mode.end()),35+lr*380,355,80,22,14,c.colors.textInk,true);
                for (int k=0;k<5;++k) bar(c,120+lr*380+48*k,357,meters.fxBands[2*(tab-1)+lr][k]);
            }
        }
        for (int enc=0;enc<layout.encoders;++enc) {
            const int index=type==fxdsp::Vintage ? layout.parameter(layer,0,enc) : layout.encoders*layer+enc;
            if (index<0 || index>=int(params.size())) continue;
            const auto& p=params[index];
            auto value=p.display(fx.values[index]);
            auto button=enc!=5 && !p.options.empty() && p.high==1 ? L"Switch" : L"";
            std::wstring name(p.name.begin(),p.name.end());
            if (std::string_view(effectTypes[type].code)=="FAC1M" && name.size()>2 && name[name.size()-2]==L' ')
                name.back()=index<int(params.size()/2) ? L'M' : L'S';
            knobs[enc]={name,std::wstring(value.begin(),value.end()),button,p.normalized(fx.values[index])};
        }
        if (type==fxdsp::Vintage && !layer) knobs[0].button=fx.values[4] ? L"Rear" : L"Front";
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
            drawEffectThumbnail(g,c,m.effects[slot],x+139,y+24,142,36);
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

namespace {
std::wstring wideText(const std::string& value) { return {value.begin(),value.end()}; }

void fxMeters(lcd::Canvas& c,int x,int y,const std::array<float,16>& peaks,int slot) {
    c.box(x,y,41,51,c.colors.well);
    for (int lr=0;lr<2;++lr)
        c.levelCells413(x+4+lr*19,y+3,15,45,lcd::meterDb(peaks[2*slot+lr]),lcd::LevelScale413::effects);
}

void signalPath413(lcd::Canvas& c,int x,int y,const x32::EffectType& type) {
    const auto ink=c.colors.paper;
    c.outline(x,y,99,51,c.colors.border);
    const bool midSide=std::string_view(type.code)=="FAC1M";
    const bool split=midSide || std::wstring_view(type.name).substr(0,5)==L"Dual ";
    for (int lane=0;lane<2;++lane) {
        const int portY=y+(split ? 12+27*lane : 19+13*lane);
        for (int left : {x+6,x+76}) {
            c.line(left,portY,left+12,portY,ink,2);
            for (int i=0;i<6;++i) c.box(left+9+i,portY-4+i/2,1,9-i,ink);
        }
        const int labelY=y+12+26*lane;
        const wchar_t* label=midSide ? (lane ? L"S" : L"M") :
            split ? (lane ? L"B" : L"A") : (lane ? L"R" : L"L");
        c.text(label,x+39,labelY-10,23,20,lcd::type413::heading,ink);
        for (int end : {x+27,x+72}) {
            const int inner=end==x+27 ? x+43 : x+57;
            if (split) {
                c.line(end,labelY-4,end,labelY+4,ink,2);
                c.line(end,labelY-4,inner,labelY-4,ink,2);
                c.line(end,labelY+4,inner,labelY+4,ink,2);
            } else {
                c.line(end,labelY,inner,labelY,ink,2);
                if (lane==0) c.line(end,labelY,end,labelY+26,ink,2);
            }
        }
    }
    if (!split) {
        c.ellipse(x+43,y+23,7,6,c.colors.face,ink);
        c.ellipse(x+50,y+23,7,6,c.colors.face,ink);
    }
}

lcd::Encoder parameter413(const x32::Mixer::Effect& fx,int index) {
    const auto& param=effectControls(fx.type)[index];
    auto name=wideText(param.name);
    for (size_t i=1;i<name.size();++i)
        if (name[i-1]==L' ' || name[i-1]==L'/') name[i]=wchar_t(std::towupper(name[i]));
    lcd::Encoder e{name,wideText(param.display(fx.values[index])),{},param.normalized(fx.values[index])};
    const auto& n=param.name;
    int decimals=-1;
    if (fx.type==fxdsp::StereoDelay || fx.type==fxdsp::Chorus || fx.type==fxdsp::Hall || fx.type==fxdsp::VintageRoom) {
        if (n=="Decay") { e.unit=L"s"; decimals=2; }
        else if (n=="Level") { e.unit=L"dB"; decimals=1; }
        else if (n=="Speed") { e.unit=L"Hz"; decimals=2; }
        else if (n.find("cut")!=n.npos || n=="Damping") { e.unit=L"Hz"; decimals=0; }
        else if (n=="Time" || n.find("delay")!=n.npos || n=="Offset l/r" || n=="Er left" || n=="Er right") { e.unit=L"ms"; decimals=0; }
        else if (n=="Delay l" || n=="Delay r") { e.unit=L"ms"; decimals=1; }
        else if (n=="Mix" || n=="Er level" || n=="Feed left" || n=="Feed right" || n.find("Depth")==0) { e.unit=L"%"; decimals=0; }
        if (n=="Revb delay") e.name=L"RevrbDelay";
        if (n=="Er level") e.name=L"ER Level";
        if (n=="Feed lo cut") e.name=L"Feed LoCut";
        if (n=="Feed hi cut") e.name=L"Feed HiCut";
    }
    if (lcd::EffectLayout413{fx.type}.graphic()) {
        auto band=wideText(effectControls(fx.type)[index%32].name);
        const auto side=band.find(L' ');
        if (side!=band.npos) band.resize(side);
        if (band.find_first_of(L".k")==band.npos) band+=L".0";
        e.name=index%32==31 ? L"Level" : band+L" Hz";
        e.unit=L"dB"; decimals=1;
    }
    if (e.unit==L"Hz") e.arcOrigin=0.f;
    if (decimals>=0) {
        wchar_t buf[32]; std::swprintf(buf,std::size(buf),L"%.*f",decimals,double(fx.values[index]));
        e.value=buf;
        if (e.unit==L"Hz" && fx.values[index]>=1000) {
            const int hz=int(std::round(fx.values[index]));
            e.value=std::to_wstring(hz/1000)+L"k"+std::to_wstring(hz%1000+1000).substr(1,hz>=10000 ? 1 : 2);
        }
    }
    return e;
}
}

void Rack::drawEffects413(Gdiplus::Graphics& g,lcd::Canvas& c,const Mixer& m) const {
    using namespace lcd;
    const auto& p=c.colors;
    Encoders knobs{};
    auto slotRow=[&](int slot,int x,int y,bool detail) {
        const auto& fx=m.effects[slot];
        const int width=detail ? 760 : 384;
        const DWORD edge=!detail && slot==fxSlot ? p.amber : p.border;
        c.box(x,y,width,69,edge);
        c.box(x+2,y+2,width-4,65,p.face);
        c.box(x+1,y+1,21,21,edge);
        c.text(std::to_wstring(slot+1),x+1,y+1,21,21,type413::label,p.ink);
        const int input=x+(detail ? 418 : 28);
        for (int lr=0;lr<2;++lr) {
            const int side=slot*2+lr, row=y+10+lr*27;
            bool send=slot<4 && m.fxFeed[side]!=0;
            int owner=send ? -1 : m.insertOwner(side+1);
            auto source=send ? feedName(m.fxFeed[side]) : owner>=0 ? stripName(owner) : L"OFF";
            c.box(input,row,62,24,p.border);
            c.box(input+2,row+2,58,20,p.selectedTap);
            c.text(source,input,row,62,24,type413::label,p.paper);
            const auto action=send ? L"MUTE" : L"INSERT";
            const bool on=send ? !m.level(fxStrip+side).on : owner>=0 && m.channel(owner).processing.insertOn;
            if (send || owner>=0) button413(c,x+width-61,row+2,49,action,on);
            if (!detail && slot==fxSlot) {
                if (slot<4) {
                    const int feed=fxCandidates[side].value_or(m.fxFeed[side]);
                    knobs[lr]={L"Source",feed>0 && feed<=16 ? L"Bs"+channelNumber(feed-1) : feedName(feed),L"SELECT"};
                    knobs[lr].lit=feed!=m.fxFeed[side];
                }
                if (send || owner>=0) knobs[2+lr]={{},{},action,-1,on};
            }
            if (detail) {
                const int tx=x+250+lr*79;
                c.box(tx,y+2,77,65,p.well);
                const int strip=send ? fxStrip+side : owner;
                if (strip>=0) {
                    const auto& tag=setup.strips[strip];
                    c.stripIcon(tag.icon,Gdiplus::Rect(tx+23,y+5,31,31),true);
                    c.text(tag.name.empty()?stripName(strip):wideText(tag.name),tx,y+36,77,25,type413::heading,p.paper);
                    c.box(tx+3,y+60,70,6,stripColors[tag.color%8]);
                }
                if (EffectLayout413{fx.type}.layers()==2 && EffectLayout413{fx.type}.graphic() && lr==layer)
                    c.outline(tx,y+2,77,65,p.amber);
            }
        }
        fxMeters(c,input+69,y+9,meters.fxInputs,slot);
        fxMeters(c,x+(detail ? 649 : 274),y+9,meters.fxOutputs,slot);
        const auto& type=effectTypes[fx.type];
        if (detail) {
            const wchar_t* family=type.libraryCaption;
            if (fx.type==fxdsp::StereoDelay) family=L"Delay";
            if (fx.type==fxdsp::Chorus) family=L"Modulation";
            if (EffectLayout413{fx.type}.graphic()) family=L"Equalizer";
            if (family) c.text(family,x+38,y+3,204,29,type413::heading,p.choiceField,true);
            c.text(type.name,x+38,y+31,210,35,type413::activeTab,p.paper,true);
            signalPath413(c,x+541,y+9,type);
        } else {
            drawEffectThumbnail(g,c,fx,x+155,y+16,100,28);
            c.text(type.name,x+139,y+44,135,23,type413::caption,p.paper);
        }
    };
    if (!tab) {
        for (int group=0;group<2;++group) {
            int x=7+group*400;
            c.box(x,84,384,25,p.tab);
            c.text(group ? L"FX 5-8" : L"FX 1-4",x+8,84,80,25,type413::caption,p.paper,true);
            c.textRight(group ? L"Insert only" : L"FX Return / Insert",x+180,84,200,25,15,p.choiceField,true);
            for (int row=0;row<4;++row) slotRow(group*4+row,x,110+row*69,false);
        }
        const int type=fxTypeChoice.value_or(m.effects[fxSlot].type);
        knobs[4]={L"Type",wideText(effectTypes[type].code)};
        knobs[5]={L"Select",L"FX "+std::to_wstring(fxSlot+1),L"EDIT"};
        footer413(c,knobs);
        if (type!=m.effects[fxSlot].type) c.outline(frame413::columnLeft(4)+56,430,54,20,p.amber);
        return;
    }
    const int slot=tab-1;
    const auto& fx=m.effects[slot];
    const EffectLayout413 layout{fx.type};
    const int bank=std::clamp(layer,0,layout.layers()-1), scroll=fxBandScroll[slot];
    slotRow(slot,17,87,true);
    if (layout.graphic()) {
        const auto view=rtaView(m,true);
        const auto* analyzer=view==RtaView::graphicEq && spectrum.tap==analysisTap(m,displayStrip,view) ? &spectrum : nullptr;
        drawGraphicSide(g,c,fx,previewFace,1,bank,scroll,layout.window,analyzer,m.rta);
        knobs[0]={L"Scroll",std::to_wstring(scroll),L"GEQ ON FADERS",-1,geqOnFaders};
    } else {
        drawEffectFace(g,c,fx,bank,meters,slot,previewFace);
    }
    for (int i=0;i<6;++i) {
        int index=layout.parameter(bank,scroll,i);
        if (index<0) continue;
        knobs[i]=parameter413(fx,index);
        const auto& param=effectControls(fx.type)[index];
        if (!param.options.empty() && param.high==1 && i!=5) {
            knobs[i].button=L"SWITCH";
            knobs[i].lit=fx.values[index]!=0;
        }
    }
    if (fx.type==fxdsp::Vintage && !bank) {
        knobs[0].button=fx.values[4]!=0 ? L"REAR" : L"FRONT";
        knobs[0].lit=fx.values[4]!=0;
    }
    if (fx.type==fxdsp::VintageRoom && !bank) {
        knobs[1].button=L"FREEZE"; knobs[1].lit=fx.values[12]!=0;
    }
    if (layout.graphic()) {
        knobs[1].leftChoice=L"BAR"; knobs[1].rightChoice=L"SPEC"; knobs[1].button=m.rta.geqSpec ? L"SPEC" : L"BAR";
        knobs[2].button=L"RTA POST"; knobs[2].lit=m.rta.geqPost;
        if (layout.layers()==2) knobs[3].button=bank ? L"COPY B TO A" : L"COPY A TO B";
        knobs[4].button=L"RESET ALL";
    }
    knobs[5].button=L"FX HOME";
    footer413(c,knobs);
    if (layout.layers()>1)
        for (int i=0;i<layout.layers();++i) {
            int x=790-(layout.layers()-i)*13;
            constexpr int height=16, y=frame413::bodyBottom-height;
            c.pixelBox(x,y,12,height,i==bank ? p.amber : p.border);
            c.text(std::to_wstring(i+1),x,y,12,height,type413::scale,p.ink);
        }
}
