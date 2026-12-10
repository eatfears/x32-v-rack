#include "effect_face_413.h"
#include "effect_face_geometry.h"
#include "effect_layout.h"
#include "signal/ports.h"
#include "ui/rack_art.h"
#include <cmath>
#include <cstdio>
#include <cwctype>

namespace lcd {
using namespace x32;
namespace {
std::wstring wide(const std::string& value) { return {value.begin(),value.end()}; }

// Physical controls are positioned in a 456 by 128 local coordinate system.
struct FaceFinish {
    DWORD light, dark, ink, cap;
};

FaceFinish faceFinish(int type) {
    using namespace fxdsp;
    switch (type) {
    case VintageRoom: case StereoDelay: return {0x899bd1,0x40568e,0xf0f2ff,0x526798};
    case Chorus: return {0xc2ecfa,0x4ab3d2,0xf3f6ff,0x536bab};
    case Flanger: return {0xcf78c8,0x833e8b,0xf7ecff,0x664a84};
    case Phaser: return {0x7db267,0x418252,0xf4f8e9,0x44594f};
    case Panner: return {0x73bcad,0x43796d,0xf2fbf6,0x3e5b57};
    case Rotary: return {0x7c584b,0x392c2e,0xffefd6,0x654e3b};
    case MoodFilter: return {0x3e8293,0x254751,0xebfcff,0x718590};
    case Suboctaver: return {0xc7a3a2,0x885d63,0xfbf1df,0x605565};
    case Enhancer: case DualEnhancer: return {0xf8dfa0,0xc0a354,0x382e23,0x5c5143};
    case Exciter: case DualExciter: case Imager: case Edison: case Limiter:
    case Leisure: case DualLeisure: case DeEsser: case DualDeEsser:
        return {0xf0eeea,0xa9abb1,0x28272c,0x73767a};
    case Xtec1: case Xtec5: case DualXtec1: case DualXtec5:
        return {0x6799a1,0x35616b,0xe3eeed,0x445255};
    case Tube: case DualTube: return {0xfff0e2,0xd7b5af,0x812d32,0x715658};
    case Fair: case FairMS: case DualFair: return {0x445867,0x233541,0xd6e0e6,0x4a4b51};
    case WaveDesigner: return {0x514f8d,0x262b54,0xf3edf5,0x4b4d80};
    case Maxer: return {0xbd5344,0x7e302b,0xffe6bf,0x664b44};
    default: return {0x484b52,0x24262c,0xe0e2e7,0x56595f};
    }
}

Gdiplus::Color opaque(DWORD color) { return Gdiplus::Color(0xff000000u|color); }

void faceMetal(Gdiplus::Graphics& g,int x,int y,int w,int h,DWORD top,DWORD bottom) {
    const Gdiplus::RectF bounds{float(x),float(y),float(w),float(h)};
    Gdiplus::LinearGradientBrush brush(bounds,opaque(top),opaque(bottom),90.f);
    g.FillRectangle(&brush,x,y,w,h);
}

void faceCap(Gdiplus::Graphics& g,int x,int y,int r,DWORD highlight,DWORD rim) {
    Gdiplus::GraphicsPath path;
    path.AddEllipse(x-r,y-r,2*r,2*r);
    Gdiplus::PathGradientBrush shade(&path);
    auto edge=opaque(rim);
    int count=1;
    shade.SetSurroundColors(&edge,&count);
    shade.SetCenterColor(opaque(highlight));
    shade.SetCenterPoint(Gdiplus::PointF(x-.28f*r,y-.32f*r));
    g.FillPath(&shade,&path);
}
void faceScrew(lcd::Canvas& c,int x,int y) {
    c.ellipse(x-4,y-4,8,8,0x6a7280,0x252835);
    c.line(x-2,y+2,x+2,y-2,0x2d3041,1.3f);
    c.line(x-2,y-2,x,y-3,0xd6dae1);
}
std::wstring faceLabel(const EffectParameter& param) {
    auto name=wide(param.name);
    if (name.size()>2 && name[name.size()-2]==L' ' && (name.back()==L'A' || name.back()==L'B'))
        name.resize(name.size()-2);
    std::transform(name.begin(),name.end(),name.begin(),[](wchar_t ch){return wchar_t(std::towupper(ch));});
    return name;
}

struct Panel413 {
    Gdiplus::Graphics& graphics;
    lcd::Canvas& c;
    const EffectSettings& fx;
    const std::vector<EffectParameter>& params;
    int offset;
    float position(int index) const {
        return params[offset+index].normalized(fx.values[offset+index]);
    }
    const FaceFinish& finish;
    void knob(int index,int x,int y,int r) const {
        const auto& param=params[offset+index];
        auto label=faceLabel(param);
        const bool chorus=fx.type==fxdsp::Chorus || fx.type==fxdsp::Flanger;
        const bool delay=fx.type==fxdsp::StereoDelay;
        if (chorus && (index==1 || index==2)) label=index==1 ? L"WIDTH L" : L"WIDTH R";
        const bool bottomLabel=delay && y>64;
        const int space=delay ? 46 : 41;
        if (delay) {
            constexpr const wchar_t* legends[]={L"Mix",L"Time",L"",L"Factor L",L"Factor R",L"Offset LR",
                L"Lo Cut",L"Hi Cut",L"Feed Lo Cut",L"Feed L",L"Feed R",L"Feed Hi Cut"};
            label=legends[index];
        }
        const int labelY=bottomLabel ? y+r+12 : y-r-17;
        c.text(label,x-space/2,labelY,space,11,7,finish.ink,true);
        const int ticks=chorus ? 7 : 9;
        for (int tick=0;tick<ticks;++tick) {
            const double a=(.375+.75*tick/(ticks-1))*math::tau<double>;
            const float dx=float(std::cos(a)),dy=float(std::sin(a));
            c.line(x+(r+3)*dx,y+(r+3)*dy,x+(r+4.5f)*dx,y+(r+4.5f)*dy,finish.ink,1);
        }
        const int scaleY=y+r+2;
        if (r>=9) {
            auto low=wide(param.display(param.low)),high=wide(param.display(param.high));
            std::wstring unit;
            if (chorus) {
                if (index==0) unit=L"Hz";
                else if (index==3 || index==4) unit=L"ms";
                else if (index==6 || index==7) unit=L"Hz";
                else if (index==9 && fx.type==fxdsp::Chorus) { low=L"Tri"; high=L"Sin"; }
                else if (index!=8) unit=L"%";
            }
            if (delay) {
                if (index==0) unit=L"%";
                if (index==1) {low=L"0.01";high=L"3.0";unit=L"s";}
                if (index==5) {low=L"−";high=L"+";}
                if (index==6 || index==8) unit=L"Hz";
                if (index==7 || index==11) {low=L"0.2";high=L"20";unit=L"kHz";}
                if (index==9 || index==10) {low=L"0";high=L"1";}
            }
            if (!unit.empty()) c.text(unit,x-8,scaleY+1,16,8,5,finish.ink);
            if (high==L"20000") high=L"20k";
            c.text(low,x-21,scaleY,20,9,6,finish.ink);
            c.text(high,x+1,scaleY,20,9,6,finish.ink);
        }
        const auto cap=finish.cap;
        c.ellipse(x-r,y-r,2*r,2*r,rackart::mixColor(cap,0,.4f),rackart::mixColor(cap,0,.65f));
        faceCap(graphics,x,y,r,rackart::mixColor(cap,0xf5f2ea,.52f),rackart::mixColor(cap,0x101825,.55f));
        const double a=(.375+.75*position(index))*math::tau<double>;
        const float dx=float(std::cos(a)),dy=float(std::sin(a));
        c.line(x+.42f*r*dx,y+.42f*r*dy,x+(r-1)*dx,y+(r-1)*dy,0xf1f1f5,2);
    }
    void lamp(int index,int x,int y,int radius=3) const {
        c.ellipse(x-radius,y-radius,2*radius,2*radius,position(index)>.5f ? c.colors.amber : c.colors.well,c.colors.ink);
    }
    void display(int index,int x,int y,int w,int h) const {
        const auto& param=params[offset+index];
        auto text=param.display(fx.values[offset+index]);
        if (param.options.empty() && text.size()>5) {
            char number[24];
            std::snprintf(number,sizeof(number),"%.3g",double(fx.values[offset+index]));
            text=number;
        }
        c.box(x,y,w,h,c.colors.controlTrack);
        c.text(wide(text),x,y,w,h,std::min(h,10),c.colors.recordTime,true);
    }
    void slider(int index,int x,int top,int bottom,int width,DWORD face) const {
        c.box(x-width/2,top,width,bottom-top+1,face);
        c.box(x-1,top,3,bottom-top+1,c.colors.ink);
        const int center=bottom-4-int(position(index)*(bottom-top-8));
        c.box(x-width/2,center-4,width,8,c.colors.border);
        c.outline(x-width/2,center-4,width,8,c.colors.tab,1);
        c.line(x-width/2+1,center,x+width/2-1,center,c.colors.paper);
    }
};

void housing413(const Panel413& panel) {
    using namespace fxdsp;
    auto& c=panel.c;
    const auto& f=panel.finish;
    const auto type=panel.fx.type;
    const auto title=effectTypes[type].name;
    faceMetal(panel.graphics,0,0,456,128,f.light,f.dark);
    for (int x : {8,448}) for (int y : {37,92}) faceScrew(c,x,y);
    switch (type) {
    case StereoDelay:
        c.text(L"Stereo",4,47,63,20,14,f.ink,true,false,true);
        c.text(L"Delay",4,64,63,21,15,f.ink,true,false,true);
        c.outline(154,35,90,67,0x25314b,2);
        c.text(L"½",304,26,12,10,6,f.ink);
        c.text(L"½",361,26,12,10,6,f.ink);
        for (int y : {15,112}) {
            c.line(156,y,240,y,f.ink);
            for (int x : {156,240}) { c.line(x,y,x,y+(y==15?8:-4),f.ink); c.box(x-2,y+(y==15?7:-5),4,4,f.ink); }
        }
        break;
    case Chorus: case Flanger: case Phaser: case Panner:
        c.panel(84,4,289,120,type==Chorus ? 0x536899 : rackart::mixColor(f.dark,0x151822,.42f),8);
        c.outline(86,7,285,114,rackart::mixColor(f.dark,0x475777,.7f),1);
        c.text(L"Stereo",1,48,49,18,11,0x274c68,true);
        c.text(type==Chorus ? L"Chorus" : type==Flanger ? L"Flanger" : type==Phaser ? L"Phaser" : L"Tremolo",
               1,62,49,18,10,0x274c68,true);
        for (int k=0;k<4;++k) {
            c.box(49,56+4*k,33,2,f.dark);
            c.box(375,56+4*k,79,2,f.dark);
        }
        break;
    case VintageRoom:
        for (const auto& frame:std::array<std::pair<int,int>,4>{{{17,80},{99,84},{267,86},{353,86}}}) {
            c.panel(frame.first,4,frame.second,120,0x465b91,4);
            c.outline(frame.first,4,frame.second,120,0xc6d4f2,1);
        }
        faceMetal(panel.graphics,190,10,71,109,0xadbde2,0x8398c8);
        c.text(L"−",193,28,21,17,13,f.ink,true);
        c.text(L"+",235,28,21,17,13,f.ink,true);
        faceCap(panel.graphics,226,66,24,0xf3f5ff,0x8093bf);
        break;
    case Vintage:
        c.text(L"Vintage Reverb / Nachhallplatte",123,0,228,16,10,f.ink,true);
        c.outline(14,32,55,64,f.ink,1);
        break;
    case FourTap:
        c.text(L"4-TAP",9,6,60,15,12,f.ink,true);
        c.outline(18,19,57,98,f.ink,1);
        c.outline(78,10,176,107,f.ink,1);
        for (int i=0;i<3;++i) c.outline(258+60*i,10,55,107,f.ink,1);
        break;
    case ThreeTap:
        c.text(L"3-TAP",7,8,62,18,12,f.ink,true);
        for (const auto& frame:std::array<std::pair<int,int>,3>{{{18,225},{248,94},{346,93}}})
            c.outline(frame.first,21,frame.second,96,f.ink,1);
        break;
    case DelayChamber: case ChorusChamber: case FlangerChamber: case Plate:
    case Gated: case Reverse: case Pitch:
        c.box(0,63,456,2,0x16171b);
        c.panel(87,12,139,39,0x171b26,3);
        c.box(91,16,131,31,0x557fb3);
        c.text(title,91,16,131,31,10,0x102542,true);
        break;
    case DelayChorus: case DelayFlanger: case ModDelay:
        c.outline(13,9,430,53,f.dark,2);
        c.text(title,25,5,378,17,10,f.ink,true);
        break;
    case Amp: case DualAmp:
        c.outline(35,25,386,76,0xdcdddf,2);
        c.text(L"GUITAR AMP",321,98,97,17,10,f.ink,true,false,true);
        break;
    case Tube: case DualTube:
        c.panel(53,5,349,116,f.light,9);
        c.text(L"Tube Stage",45,65,112,23,14,f.ink,true,false,true);
        break;
    case Dimension:
        c.box(28,0,6,128,0x141519); c.box(375,0,6,128,0x141519);
        c.text(L"Dimensional Chorus",204,69,166,32,15,0xc78b58,true,false,true);
        break;
    case MoodFilter:
        c.panel(16,6,355,114,0x2d6877,4);
        c.text(L"mood",371,27,83,27,16,f.ink,true);
        c.text(L"FILTER",376,50,73,17,8,f.ink);
        break;
    case Edison:
        c.text(L"EDISON EX1",5,26,56,36,9,f.ink,true);
        c.box(180,18,100,6,0x282e36);
        for (int i=0;i<15;++i) c.box(182+i*6,19,4,4,0x48515b);
        c.text(L"PHASE CORRELATION",176,3,111,14,7,f.ink,true);
        break;
    case Maxer:
        c.text(L"SOUND MAXER",3,47,45,33,8,f.ink,true);
        c.text(L"A",50,7,28,21,11,f.ink,true);c.text(L"B",230,7,28,21,11,f.ink,true);
        break;
    case Rotary:
        c.panel(76,8,304,112,0x594846,5);
        c.text(L"Rotary",5,43,66,21,13,f.ink,true);
        c.text(L"Speaker",5,62,66,21,12,f.ink,true);
        break;
    case Suboctaver:
        c.panel(84,6,289,116,0x56505c,8);
        c.text(L"Sub Octave",7,45,71,32,11,f.ink,true);
        c.text(L"A",115,30,18,14,9,f.ink,true);c.text(L"B",115,82,18,14,9,f.ink,true);
        break;
    case WaveDesigner: case DualPitch:
        for (int i=0;i<2;++i) {
            if (type==DualPitch) c.outline(84,6+i*60,294,54,f.ink,1);
            else c.outline(60+i*197,25,177,73,f.ink,1);
        }
        c.text(title,5,0,121,16,9,f.ink,true);
        break;
    case DeEsser: case DualDeEsser:
        for (int x : {40,246}) c.panel(x,13,170,102,0xc0c1c5,16);
        break;
    case Fair: case FairMS: case DualFair: case Leisure: case DualLeisure: case Ultimo: case DualUltimo:
        c.text(title,22,104,181,18,11,f.ink,true,false,true);
        break;
    case Xtec1: case DualXtec1: case Xtec5: case DualXtec5:
        c.text(title,13,106,129,20,9,f.ink,true);
        break;
    case Combinator: case DualCombinator:
        c.panel(28,5,266,118,f.dark,6);
        c.panel(301,5,117,118,0x14181f,5);
        c.text(L"COMBINATOR",8,111,90,14,8,f.ink,true);
        break;
    case Limiter:
        c.text(L"Precision",4,43,54,14,8,f.ink,true);
        c.text(L"Limiter",4,56,54,14,8,f.ink,true);
        break;
    default:
        c.text(title,17,4,422,21,11,f.ink,true);
        break;
    }
}

void analogMeter413(const Panel413& panel,int x,int y,int w,int h,float linearReduction) {
    auto& c=panel.c;
    c.panel(x,y,w,h,0x15181c,3);
    faceMetal(panel.graphics,x+3,y+3,w-6,h-6,0xffe6aa,0xdab878);
    const int pivotX=x+w/2,pivotY=y+h-4;
    // The GR scale reads zero on the right, with 20 dB at the left.
    const float reductionDb=-20.f*std::log10(std::max(.01f,1.f-linearReduction));
    const auto angle=[](float pos){return (-.75f+.5f*pos)*math::pi<float>;};
    for (int tick=0;tick<=10;++tick) {
        const float a=angle(tick*.1f);
        const float dx=std::cos(a)*w*.47f,dy=std::sin(a)*h*.72f;
        c.line(pivotX+dx*.84f,pivotY+dy*.84f,pivotX+dx,pivotY+dy,tick>=9 ? 0x9e422e : 0x403936);
    }
    const float needle=angle(1.f-std::clamp(reductionDb/20.f,0.f,1.f));
    c.line(pivotX,pivotY,pivotX+std::cos(needle)*w*.43f,pivotY+std::sin(needle)*h*.66f,0x482e24,1.3f);
    c.text(L"GR",pivotX-9,y+h-17,18,10,6,0x463b32,true);
}

void faceLamps413(const Panel413& panel,const lcd::FaceLayout413& layout) {
    for (const auto& lamp:layout.lamps) {
        const auto label=faceLabel(panel.params[panel.offset+lamp.parameter]);
        if (panel.fx.type==fxdsp::Dimension) {
            const int x=lamp.x,y=lamp.y;
            panel.c.panel(x-8,y-7,17,14,panel.position(lamp.parameter)>.5f ? 0xf2bc68 : 0x72583e,2);
            panel.c.text(label,x-14,y+8,28,12,6,panel.finish.ink,true);
        } else {
            panel.lamp(lamp.parameter,lamp.x,lamp.y);
            // Closely spaced switches on these modules use a shared legend.
            if (panel.fx.type!=fxdsp::Combinator && panel.fx.type!=fxdsp::DualCombinator)
                panel.c.text(label,lamp.x-21,lamp.y+4,42,10,6,panel.finish.ink,true);
        }
    }
}


void reverbSliders413(const Panel413& panel,int layer) {
    auto& c=panel.c;
    const auto& p=c.colors;
    const auto& fx=panel.fx;
    constexpr const wchar_t* labels[]={L"PRE DEL",L"DECAY",L"SIZE",L"DAMP",L"DIFF",L"LEVEL"};
    constexpr const wchar_t* programs[]={L"HALL",L"AMBIENCE",L"PLATE",L"ROOM",L"CHAMBER",L"CONCERT"};
    constexpr DWORD enamel=0xcad3ec;
    c.box(0,0,456,128,enamel);
    c.box(5,6,446,26,p.tab);
    for (int i=0;i<6;++i) {
        const int index=lcd::EffectLayout413{fx.type}.parameter(layer,0,i), x=29+i*79;
        if (index>=0) {
            auto name=wide(panel.params[index].name);
            std::transform(name.begin(),name.end(),name.begin(),[](wchar_t ch){return wchar_t(std::towupper(ch));});
            c.text(layer==0 ? labels[i] : name,x-28,8,56,22,9,p.recordTime,true);
            panel.slider(index,x,39,103,28,enamel);
        }
        if (i<5) for (int tick=0;tick<9;++tick) c.line(x+16,40+tick*7,x+62,40+tick*7,p.tab);
        c.outline(x-25,108,50,18,p.face,1);
        constexpr int programTypes[]={fxdsp::Hall,fxdsp::Ambience,fxdsp::RichPlate,fxdsp::Room,fxdsp::Chamber,-1};
        const bool active=programTypes[i]==fx.type;
        c.text(programs[i],x-25,108,50,18,8,active ? p.tab : p.face);
    }
}

void delayDisplay413(lcd::Canvas& c,int mode) {
    constexpr const wchar_t* names[]={L"Stereo Feed Mode",L"Cross Feed Mode",L"Mono Feed Mode"};
    const auto& p=c.colors;
    c.box(156,36,87,64,p.meterGreenLit);
    c.text(names[mode],157,37,85,11,7,p.ink,true);
    for (int i=0;i<2;++i) {
        const int y=62+24*i, destination=mode==1 ? 86-24*i : y;
        c.text(i ? L"R" : L"L",156,y-5,10,10,7,p.ink);
        c.line(166,y,205,y,p.ink);
        for (int x : {172,187}) {
            c.box(x,y-4,12,8,p.meterGreenLit);
            c.outline(x,y-4,12,8,p.ink,1);
            c.line(x+2,y+2,x+6,y-2,p.ink);
        }
        c.line(205,y,216,destination,p.ink);
        c.outline(216,destination-5,12,10,p.ink,1);
        c.text(i ? L"R" : L"L",216,destination-5,12,10,6,p.ink);
        c.line(228,destination,238,destination,p.ink);
        const int loopY=destination+(i ? 7 : -7);
        c.line(231,destination,231,loopY,p.ink);
        c.line(231,loopY,184,loopY,p.ink);
        c.line(184,loopY,184,y,p.ink);
    }
    c.text(L"Feed",212,69,26,10,7,p.ink);
    if (mode==2) c.line(204,62,204,86,p.ink);
}

// Seven segments and a separate decimal point on the red four-digit display.
void ledValue413(lcd::Canvas& c,std::wstring value,int x,int y) {
    constexpr unsigned masks[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    constexpr int segments[][4]={{1,0,6,0},{7,1,7,5},{7,7,7,11},{1,12,6,12},
                                 {0,7,0,11},{0,1,0,5},{1,6,6,6}};
    value.erase(std::remove(value.begin(),value.end(),L'+'),value.end());
    const int count=int(value.size()-std::count(value.begin(),value.end(),L'.'));
    int cell=4-count;
    for (int digit=0;digit<4;++digit)
        for (const auto& s:segments) c.line(x+11*digit+s[0],y+s[1],x+11*digit+s[2],y+s[3],0x592f46);
    for (const auto ch:value) {
        if (ch==L'.') {
            c.box(x+cell*11-2,y+11,2,2,c.colors.recordTime);
        } else {
            unsigned mask=ch==L'-' ? 0x40 : ch>=L'0' && ch<=L'9' ? masks[ch-L'0'] : 0;
            if (cell>=0) for (int i=0;i<7;++i) if (mask&(1u<<i)) {
                const auto& s=segments[i];
                c.line(x+11*cell+s[0],y+s[1],x+11*cell+s[2],y+s[3],c.colors.recordTime,1.8f);
            }
            ++cell;
        }
    }
}

void vintageRoom413(const Panel413& panel,const MeterLevels& meters,int slot) {
    auto& c=panel.c;
    const auto& p=c.colors;
    c.box(17,4,80,120,0x697fb7);
    for (int group=0;group<2;++group) {
        c.text(group ? L"OUTPUTS" : L"INPUTS",22+31*group,7,37,12,6,p.paper,true);
        for (int side=0;side<2;++side) {
            const int x=30+31*group+11*side;
            const auto peak=(group ? meters.fxOutputs : meters.fxInputs)[2*slot+side];
            constexpr int segments=24;
            const int lit=int(std::clamp((lcd::meterDb(peak)+60.f)/60.f,0.f,1.f)*segments);
            c.box(x-1,21,11,95,p.ink);
            for (int cell=0;cell<segments;++cell)
                c.box(x,111-4*cell,9,2,cell<lit ? p.recordTime : p.clipUnlit);
        }
    }
    constexpr int indices[]={0,1,2,3,6,7,10,11,8,9,4,5};
    constexpr const wchar_t* labels[]={L"REV DELAY",L"DECAY",L"ROOM SIZE",L"DENSITY",L"LOW",L"HIGH",
        L"ER DELAY L",L"ER DELAY R",L"LOW CUT",L"HIGH CUT",L"ER LEVEL",L"LEVEL"};
    for (int cell=0;cell<12;++cell) {
        const int x=cell<4 ? 101 : cell<8 ? 272 : 357;
        const int y=6+29*(cell%4), index=indices[cell];
        constexpr const wchar_t* units[]={L"ms",L"s",L"",L"",L"%",L"dB",L"",L"",L"Hz",L"Hz",L"ms",L"ms"};
        const float value=panel.fx.values[index];
        const bool khz=(index==8 || index==9) && value>=1000;
        const int decimals=index==1 || index==6 || index==7 ? 2 : index==5 || khz ? 1 : 0;
        wchar_t digits[16];
        std::swprintf(digits,std::size(digits),L"%.*f",decimals,double(khz ? value/1000.f : value));
        c.box(x,y,78,28,0x546aab);
        c.box(x+2,y+3,74,16,p.effectHeader);
        ledValue413(c,digits,x+7,y+5);
        c.text(khz ? L"kHz" : units[index],x+54,y+7,20,12,8,p.recordTime,true);
        c.text(labels[cell],x,y+19,78,9,6,p.paper,true);
    }
    if (panel.fx.values[12]!=0)
        c.text(L"FREEZE",188,94,77,18,9,p.recordTime,true);

}

void faceControls413(const Panel413& panel,int layer,const MeterLevels& meters,int meterSide) {
    const auto& layout=lcd::faceLayout413(panel.fx.type);
    auto& c=panel.c;
    const auto& p=c.colors;
    for (const auto& k:layout.knobs) panel.knob(k.parameter,k.x,k.y,k.radius);
    faceLamps413(panel,layout);
    switch (panel.fx.type) {
    case fxdsp::StereoDelay: delayDisplay413(c,int(panel.fx.values[2])); break;
    case fxdsp::Limiter: {
        constexpr int x[]={137,190,252,396,300,348};
        for (int i=0;i<6;++i) {
            c.outline(x[i]-11,9,22,101,p.tab,1);
            panel.slider(i,x[i],17,104,16,p.border);
            c.text(faceLabel(panel.params[i]),x[i]-26,110,52,13,7,p.ink,true);
        }
        break;
    }
    case fxdsp::Vintage: {
        constexpr int x[]={109,188,278,369};
        // This instrument has four paired faders on its printed scale.
        const lcd::EffectLayout413 layout{panel.fx.type};
        for (int i=0;i<4;++i) {
            const int index=layout.parameter(layer,0,i);
            const auto& param=panel.params[index];
            for (int tick=0;tick<6;++tick) {
                const int y=99-13*tick;
                c.line(x[i]-13,y,x[i]-7,y,p.border);
                c.text(wide(param.display(param.physical(tick/5.f))).substr(0,5),x[i]-46,y-4,32,8,6,p.paper);
            }
            panel.slider(index,x[i],30,104,13,p.tab);
            c.text(faceLabel(param),x[i]-35,107,70,14,8,p.paper,true);
        }
        c.text(L"VINTAGE",37,52,31,14,6,p.paper,true);
        c.text(L"REAR",37,69,31,14,6,p.paper,true);
        panel.lamp(3,29,60);panel.lamp(4,29,76);
        break;
    }
    case fxdsp::Suboctaver:
        for (int side=0;side<2;++side) {
            const int y=37+52*side;
            c.box(207,y-10,14,22,p.well);
            c.box(208,y+6-8*int(panel.fx.values[1+5*side]),12,4,p.paper);
        }
        break;
    case fxdsp::DualPitch:
        panel.knob(layer==0 ? 5 : 11,407,64,14);
        c.text(layer==0 ? L"MIX A" : L"MIX B",386,82,42,12,8,p.paper,true);
        break;
    case fxdsp::ModDelay:
        for (int i=0;i<4;++i) {
            const int index=std::array<int,4>{0,6,8,7}[i];
            c.text(faceLabel(panel.params[index]),203+36*i,19,35,10,6,p.paper,true);
            panel.display(index,203+i*36,30,35,20);
        }
        for (int i=0;i<4;++i) c.box(106+20*i,16,13,4,i==int(panel.fx.values[1]) ? p.recordTime : p.well);
        break;
    case fxdsp::DelayChorus: case fxdsp::DelayFlanger:
        for (int i=0;i<11;++i) {
            c.text(faceLabel(panel.params[i]),22+35*i,32,33,10,6,p.paper,true);
            panel.display(i,22+35*i,43,33,12);
        }
        break;
    case fxdsp::Edison: {
        const auto& phase=meters.fxPhase[meterSide/2];
        if (phase.leftEnergy>0 && phase.rightEnergy>0) {
            const double power=std::sqrt(double(phase.leftEnergy)*phase.rightEnergy);
            const double correlation=std::clamp(phase.cross/power,-1.,1.);
            c.box(182+6*int(std::lround((1.+correlation)*7)),19,4,4,p.amber);
        }
        break;
    }
    case fxdsp::Gated:
        c.text(L"DIFF",218,14,64,12,7,p.paper,true);
        panel.display(9,230,30,45,15);
        break;
    case fxdsp::Fair: case fxdsp::DualFair: case fxdsp::FairMS:
        analogMeter413(panel,77,24,84,66,meters.fxGainReduction[meterSide]);
        break;
    case fxdsp::Leisure: case fxdsp::DualLeisure:
        analogMeter413(panel,180,25,97,54,meters.fxGainReduction[meterSide]);
        break;
    case fxdsp::Ultimo: case fxdsp::DualUltimo:
        analogMeter413(panel,324,33,78,59,meters.fxGainReduction[meterSide]);
        break;
    case fxdsp::Combinator: case fxdsp::DualCombinator: {
        const auto bandSolo=int(panel.fx.values[panel.offset+1]);
        const int band=std::max(0,bandSolo-1);
        panel.knob(13+3*band,228,84,8);
        panel.knob(14+3*band,271,84,8);
        panel.display(28,305,105,109,14);
        for (int band=0;band<5;++band) {
            const int x=306+22*band, first=13+3*band;
            if (bandSolo==band+1) c.outline(x-2,11,26,93,p.amber,1);
            const int lit=int(std::clamp((lcd::meterDb(meters.fxBands[meterSide][band])+60.f)/60.f,0.f,1.f)*16);
            for (int cell=0;cell<16;++cell)
                c.box(x,81-4*cell,20,3,cell<lit ? p.meterGreenLit : p.controlTrack);
            for (int i=0;i<2;++i) {
                const int y=81-int(panel.position(first+i)*60);
                c.line(x+10*i,y,x+10*i+9,y,i ? p.amber : p.paper,2);
            }
            panel.lamp(first+2,x+10,96);
        }
    }
    default: break;
    }
}

} // namespace

void drawEffectFace(Gdiplus::Graphics& g,lcd::Canvas& c,const EffectSettings& fx,int layer,
                   const MeterLevels& meters,int slot,const Gdiplus::Rect& bounds) {
    using namespace fxdsp;
    const auto type=fx.type;
    const bool paired=type==DualEnhancer || type==DualExciter || type==DualFair || type==FairMS ||
        type==DualLeisure || type==DualUltimo || type==DualAmp || type==DualTube ||
        type==DualXtec1 || type==DualXtec5 || type==DualCombinator;
    const int rows=paired ? 2 : 1;
    const auto finish=faceFinish(type);
    const auto& params=effectControls(fx.type);
    const auto saved=g.Save();
    g.TranslateTransform(float(bounds.X),float(bounds.Y));
    g.ScaleTransform(bounds.Width/456.f,bounds.Height/128.f);
    g.SetClip(Gdiplus::Rect(0,0,456,128),Gdiplus::CombineModeIntersect);
    for (int row=0;row<rows;++row) {
        const auto transform=g.Save();
        const int inset=rows==2 ? 18 : 0;
        g.TranslateTransform(float(inset),float(row*128/rows));
        g.ScaleTransform((456.f-inset)/456,1.f/rows);
        const Panel413 panel{g,c,fx,params,row*int(params.size())/rows,finish};
        if (type==Hall || type==Ambience || type==RichPlate || type==Room || type==Chamber)
            reverbSliders413(panel,layer);
        else {
            housing413(panel);
            if (type==VintageRoom) vintageRoom413(panel,meters,slot);
            else faceControls413(panel,layer,meters,2*slot+row);
        }
        g.Restore(transform);
        if (rows==2) {
            c.box(0,row*64,inset,64,c.colors.tab);
            const bool ms=fx.type==fxdsp::FairMS;
            c.text(ms ? (row ? L"S" : L"M") : (row ? L"B" : L"A"),0,row*64,inset,64,11,c.colors.paper,true);
        }
    }
    g.Restore(saved);
}
} // namespace lcd
