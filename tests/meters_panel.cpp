#include "ui/rack.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace {
using namespace x32;
using namespace rackart;
void expect(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}
void press(Rack& rack,Mixer& mix,ControlId id) {
    const auto& c=controls[id];
    rack.press(c.x,c.y,mix);
    rack.release(c.x,c.y,mix);
}

void render(Gdiplus::Bitmap& image,Rack& rack,const Mixer& mix,WORD minute=48,WORD second=30) {
    Gdiplus::Graphics g(&image);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    const SYSTEMTIME clock{2026,12,3,9,21,minute,second,0};
    rack.screen(g,mix,{},clock);
}

// Only visible controls are reconstructed. The photographed scene file is unavailable.
void photographedMix(Rack& rack,Mixer& m) {
    constexpr int stripColour[]={6,6,0,0,7,7,6,6,1,1,1,1,5,5,2,2,1,1,0,0,0,0,0,0,3,3,0,0,0,0,0,3};
    constexpr int busColour[]={3,3,7,7,2,2,6,6,5,5,6,6,5,6,6,5};
    constexpr int auxColour[]={1,1,2,2,2,2,3,3};
    constexpr int fxColour[]={5,5,6,6,6,6,5,5};
    auto& tags=rack.consoleSetup().strips;
    tags[0].name="BD"; tags[0].icon=1;
    auto strip=[&](int id,int colour,bool up,bool on=true) {
        tags[id].color=colour;
        if (!up) m.level(id).fader.setStep(0);
        m.level(id).on=on;
    };
    for (int i=0;i<channelCount;++i) {
        const bool mute=i==2 || i==3 || (i>=14 && i<=17 && i!=15);
        strip(i,stripColour[i],!mute && (i<16 || i==24 || i==25),!mute);
    }
    for (int i=0;i<16;++i) strip(busStrip+i,busColour[i],i<10 || i==13 || i==14);
    for (int i=0;i<6;++i) strip(matrixStrip+i,5,false);
    for (int i=0;i<8;++i) {
        strip(auxStrip+i,auxColour[i],i>=6);
        strip(fxStrip+i,fxColour[i],i>=2 && i<=5);
    }
    strip(stereoStrip,7,false); strip(monoStrip,7,false);
    m.rta.source=1;
}

void checkProfileColors(Rack& rack,Mixer& mix) {
    const auto& palette=lcd::palette413;
    Gdiplus::Bitmap frame(800,480);
    for (auto page:{monitorKey,routingKey,metersKey}) {
        press(rack,mix,page);
        render(frame,rack,mix);
        auto rgb=[&](int x,int y) {
            Gdiplus::Color color;
            expect(frame.GetPixel(x,y,&color)==Gdiplus::Ok,"Read LCD color");
            return color.GetValue() & 0xffffffu;
        };
        expect(rgb(1,80)==palette.face,"All Preview pages use the same body color");
        // Inspect the letters inside the inactive tab, excluding its frame.
        const auto tabs=lcd::section(lcd::Profile::v4_13,page);
        const int left=page==routingKey ? 514 : 97+tabs.tabs[0].width;
        const int width=page==routingKey ? 154 : tabs.tabs[1].width;
        bool foundInk=false;
        for (int y=53;y<76;++y) for (int x=left+3;x<left+width-3;++x) {
            const auto ink=rgb(x,y);
            expect(ink!=palette.paper,"Inactive tab must not use active lettering");
            if (ink==palette.border) foundInk=true;
        }
        expect(foundInk,"Inactive tabs use PATCH POINTS lettering");
    }
}

void checkPageFrames(Rack& rack,Mixer& mix) {
    namespace frame=lcd::frame413;
    const auto& p=lcd::palette413;
    Gdiplus::Bitmap image(frame::width,frame::height);
    auto pixel=[&](int x,int y,DWORD expected) {
        Gdiplus::Color color;
        if (image.GetPixel(x,y,&color)!=Gdiplus::Ok || (color.GetValue() & 0xffffffu)!=expected)
            throw std::runtime_error("LCD frame at page "+std::to_string(rack.view().page)+
                " tab "+std::to_string(rack.view().tab)+" x="+std::to_string(x)+" y="+std::to_string(y));
    };
    auto footer=[&](bool mute) {
        for (int y=frame::bodyBottom;y<frame::footerTop;++y)
            for (int x=0;x<frame::width;++x) pixel(x,y,p.background);
        for (int i=0;i<frame::columns;++i) {
            const int left=frame::columnLeft(i), right=left+frame::columnWidth(i);
            pixel(left,frame::footerTop,mute ? p.recordLed : p.well);
            pixel(right-1,frame::footerTop,mute ? p.recordLed : p.well);
            if (i+1<frame::columns) pixel(right,frame::footerTop,p.background);
        }
    };
    for (auto page:{homeKey,metersKey,routingKey,libraryKey,effectsKey,setupKey,monitorKey,scenesKey,usbKey}) {
        press(rack,mix,page);
        const auto tabs=lcd::section(lcd::Profile::v4_13,page);
        for (int tab=0;tab<tabs.count;++tab) {
            expect(rack.view().tab==tab,"Visit each LCD tab");
            render(image,rack,mix);
            for (int x:{0,frame::width-1}) {
                pixel(x,frame::bodyTop,p.face);
                pixel(x,frame::bodyBottom-1,p.face);
            }
            const bool routing=page==routingKey;
            const bool block=routing && lcd::routingPage(lcd::Profile::v4_13,tab)<=lcd::RoutingPage::xlr;
            const int first=routing && !block ? 5 : 0, end=block ? 5 : tabs.count;
            int left=routing ? (block ? 170 : 346) : 97;
            for (int i=first;i<end;++i) {
                const int x=left+tabs.tabs[i].width/2;
                const DWORD active=routing ? p.amber : p.face;
                const DWORD inactive=routing ? p.face : p.tab;
                pixel(x,frame::tabBottom(false)-1,i==tab ? active : inactive);
                for (int y=frame::tabBottom(false);y<frame::bodyTop;++y)
                    pixel(x,y,i==tab ? active : p.background);
                left+=tabs.tabs[i].width;
            }
            if (page==metersKey && tab<4) pixel(0,frame::height-1,p.face);
            else footer(false);
            press(rack,mix,muteGroupKey);
            render(image,rack,mix);
            footer(true);
            press(rack,mix,muteGroupKey);
            press(rack,mix,pageRight);
        }
    }
    press(rack,mix,homeKey);
    press(rack,mix,utilityKey);
    render(image,rack,mix);
    pixel(0,frame::bodyTop,p.choiceField);
    pixel(frame::width-1,frame::bodyBottom-1,p.choiceField);
    footer(false);
    press(rack,mix,utilityKey);
    rack.select(matrixStrip,mix);
    render(image,rack,mix);
    pixel(0,frame::bodyTop,p.face);
    pixel(frame::width-1,frame::bodyBottom-1,p.face);
    footer(false);
    rack.select(0,mix);
}

struct Column {
    int x,y;
    float* reading;
    int* mainDb;
    bool reduction;
};
void checkBanks(Rack& rack,Mixer& mix) {
    const auto& palette=lcd::palette413;
    Gdiplus::Bitmap frame(800,480);
    for (int page=0;page<4;++page) {
        std::vector<Column> columns;
        auto bank=[&](int x,int width,int count,int top,auto at,bool reduction=false) {
            for (int i=0;i<count;++i)
                columns.push_back({x+(2*i+1)*width/(2*count),top,&at(i),nullptr,reduction});
        };
        auto strips=[&](int x,int w,int count,int base) {
            bank(x,w,count,115,[&](int i)->float& {return rack.meters.strips[base+i];});
        };
        auto dyn=[&](int x,int w,int n,int id,int y) {
            bank(x,w,n,y,[&](int i)->float& {return rack.meters.reduction[id+i].compressor;},true);
        };
        auto patch=[&](int x,int w,int n,int id,int y) {
            bank(x,w,n,y,[&](int i)->float& {return rack.meters.outputs[id+i];});
        };
        if (page==0 || page==3) for (int b=0;b<2;++b) {
            const int x=b ? 411 : 15, w=b ? 371 : 370, base=16*b;
            if (page==0) {
                strips(x,w,16,base);
                bank(x,w,16,332,[&](int i)->float& {return rack.meters.reduction[base+i].gate;},true);
                dyn(x,w,16,base,396);
            } else {
                bank(x,w,16,115,[&](int i)->float& {return rack.meters.inputs[base+i];});
                patch(x,w,16,b ? p16Patch : outPatch,374);
            }
        }
        if (page==1) {
            strips(38,370,16,busStrip); strips(481,138,6,matrixStrip);
            dyn(38,370,16,busStrip,347); dyn(481,138,6,matrixStrip,347);
            columns.push_back({683,115,&rack.meters.mono});
            for (int side=0;side<2;++side) columns.push_back({707+23*side,115,nullptr,&rack.mainDb[side]});
            dyn(672,23,1,monoStrip,347); dyn(695,48,1,stereoStrip,347);
        }
        if (page==2) {
            patch(75,138,6,auxPatch,115); strips(260,185,8,auxStrip); strips(518,185,8,fxStrip);
        }
        if (page==3) {
            patch(15,139,6,auxPatch,245);
            bank(201,184,8,245,[&](int i)->float& {return rack.meters.inputs[auxStrip+i];});
            patch(642,46,2,aesPatch,245);
            columns.push_back({739,245,&rack.meters.monitor.left});
            columns.push_back({762,245,&rack.meters.monitor.right});
        }
        auto pixel=[&](int x,int y) {
            Gdiplus::Color c;
            expect(frame.GetPixel(x,y,&c)==Gdiplus::Ok,"Read native meter pixel");
            return c.GetValue() & 0xffffffu;
        };
        // Isolate every column, including the two sides of each stereo group.
        for (size_t tested=0;tested<columns.size();++tested) {
            auto& target=columns[tested];
            const int db=-(int(tested)%3)*18;
            if (target.mainDb) *target.mainDb=db;
            else *target.reading=target.reduction ? 8.f : std::pow(10.f,db/20.f);
            render(frame,rack,mix);
            for (size_t i=0;i<columns.size();++i) {
                auto& col=columns[i];
                auto clip=pixel(col.x,col.y+(col.reduction ? 2 : 1));
                expect(clip==((i==tested && (db==0 || col.reduction)) ? palette.clipLit : palette.clipUnlit),
                       "Clip or GR affects only its own column");
                if (!col.reduction)
                    expect(pixel(col.x,col.y+61)==(i==tested ? palette.meterGreenLit : palette.meterGreenUnlit),
                           "A single active source lights its column");
            }
            if (target.mainDb) *target.mainDb=-100;
            else *target.reading=0;
        }
        render(frame,rack,mix);
        for (auto col:columns) {
            expect(pixel(col.x,col.y+(col.reduction ? 2 : 1))==palette.clipUnlit,"Meter clears in silence");
            if (col.reduction) {
                // Measure the visible well from the rendered LED out to each divider.
                const int y=col.y+2;
                auto margin=[&](int direction) {
                    int x=col.x;
                    while (pixel(x,y)==palette.clipUnlit) x+=direction;
                    const int edge=x;
                    while (pixel(x,y)==palette.tab) x+=direction;
                    return std::abs(x-edge);
                };
                const int left=margin(-1), right=margin(1);
                expect(left>0 && left==right,"GR must have identical visible left and right margins");
            }
        }
        press(rack,mix,pageRight);
    }
}
void checkProcessingReduction(Rack& rack,Mixer& mix) {
    const auto& p=lcd::palette413;
    Gdiplus::Bitmap frame(800,480);
    auto column=[&](int x,int top,int height,DWORD on,DWORD off,int lit,int total) {
        render(frame,rack,mix);
        DWORD previous=0;
        int seen=0,active=0,first=-1,pitch=0;
        for (int y=top;y<top+height;++y) {
            Gdiplus::Color pixel;
            expect(frame.GetPixel(x,y,&pixel)==Gdiplus::Ok,"Read reduction LED");
            DWORD color=pixel.GetValue() & 0xffffffu;
            if (previous!=color && (color==on || color==off)) {
                expect((color==on)==(seen<lit),"Reduction lights from top to bottom");
                if (!seen) first=y;
                else if (seen==1) pitch=y-first;
                expect(y==first+seen*pitch,"All reduction rows have the same native LCD pitch");
                ++seen;
                active+=color==on;
            }
            previous=color;
        }
        if (seen!=total || active!=lit)
            throw std::runtime_error("Reduction column x="+std::to_string(x)+": "+
                std::to_string(active)+"/"+std::to_string(seen)+" lit/total, expected "+
                std::to_string(lit)+"/"+std::to_string(total));
    };
    press(rack,mix,homeKey);
    rack.meters.reduction[0]={};
    column(207,124,90,p.clipLit,p.clipUnlit,0,22);
    press(rack,mix,pageRight);
    press(rack,mix,pageRight);
    rack.meters.reduction[0].gate=18.f;
    column(354,91,216,p.clipLit,p.clipUnlit,8,24);
    press(rack,mix,pageRight);
    rack.meters.reduction[0].compressor=6.f;
    column(354,91,216,p.clipLit,p.clipUnlit,4,24);
    rack.meters.reduction[0]={};
    column(354,91,216,p.clipLit,p.clipUnlit,0,24);
    press(rack,mix,metersKey);
    for (int i=0;i<5;++i) press(rack,mix,pageRight);
    rack.meters.automixReduction[0]=6.f;
    column(447,271,48,lcd::color413::routeActive,p.spectrum[2],3,12);
    column(493,271,48,lcd::color413::routeActive,p.spectrum[2],0,12);
    rack.meters.automixReduction[0]=0.f;
}
} // namespace

void metersPanel(const char* output) {
    Rack rack;
    Mixer m;
    expect(rack.load(),"Load panel for meter capture");
    rack.setLcdProfile(lcd::Profile::v4_13,m);
    if (!output) {
        checkProfileColors(rack,m);
        checkPageFrames(rack,m);
    }
    press(rack,m,metersKey);
    if (!output) {checkBanks(rack,m);checkProcessingReduction(rack,m);return;}
    photographedMix(rack,m);
    UINT count=0,size=0;
    Gdiplus::GetImageEncodersSize(&count,&size);
    std::vector<BYTE> storage(size);
    auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(storage.data());
    expect(Gdiplus::GetImageEncoders(count,size,codecs)==Gdiplus::Ok,"Read image encoders");
    auto png=std::find_if(codecs,codecs+count,[](const auto& c){return !wcscmp(c.MimeType,L"image/png");});
    expect(png!=codecs+count,"Find PNG encoder");
    constexpr const char* names[]={"channel","mix-bus","aux-fx","in-out","rta","automix"};
    constexpr WORD seconds[]={3,10,12,14,28,30};
    for (int i=0;i<int(std::size(names));++i) {
        expect(rack.view().tab==i,"Capture correct meter tab");
        Gdiplus::Bitmap image(800,480);
        render(image,rack,m,45,seconds[i]);
        auto name=std::filesystem::path(output)/(std::string("meters-")+names[i]+"-413.png");
        expect(image.Save(name.c_str(),&png->Clsid)==Gdiplus::Ok,"Save meter PNG");
        press(rack,m,pageRight);
    }
}
