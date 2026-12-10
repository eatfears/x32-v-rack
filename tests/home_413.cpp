#include "ui/rack.h"
#include "app/settings.h"
#include "math_constants.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>

namespace {
using namespace rackart;
using namespace x32;
namespace fs=std::filesystem;

void check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Panel {
    Mixer mix;
    Rack rack;
    void press(ControlId key) {
        const auto& c=controls[key];
        rack.press(c.x,c.y,mix);
        rack.release(c.x,c.y,mix);
    }
    void turn(ControlId key,int steps) {
        const auto& c=controls[key];
        rack.turn(c.x,c.y,steps,mix);
    }
    void select(int strip) {
        if (strip==rack.panelStrip) return;
        turn(channelSelect,strip-rack.panelStrip);
        press(channelSelect);
        check(rack.panelStrip==strip,"panel strip selection");
    }
    void page(int tab) {
        press(homeKey);
        for (int i=0;i<tab;++i) press(pageRight);
        check(rack.view().tab==tab && rack.view().page==homeKey,"CH1 HOME page");
    }
    void preview() {
        rack.setLcdProfile(lcd::Profile::v4_13,mix);
        press(homeKey);
    }
};

void stripPages(Panel& p) {
    struct Strip { int id; std::vector<int> tabs; };
    for (const Strip& strip:std::vector<Strip>{{0,{0,1,2,3,4,5,6}},{auxStrip,{0,1,4,5,6}},
            {fxStrip,{0,1,4,5,6}},{busStrip,{0,1,3,4,5,6}},{matrixStrip,{0,3,4,6}},
            {stereoStrip,{0,3,4,5,6}},{monoStrip,{0,3,4,5,6}}}) {
        p.select(strip.id);
        p.press(homeKey);
        for (int tab:strip.tabs) {
            check(p.rack.view().tab==tab,"strip tab order");
            if (tab==4) {
                for (int i=0;i<6;++i) p.press(layerDown);
                check(p.rack.view().layer==(strip.id<busStrip ? 3 : 5),"strip EQ bands");
            }
            if (tab==5 && (strip.id==auxStrip || strip.id==fxStrip)) {
                p.turn(enc1,3);
                check(p.rack.view().sendStart==0 && p.mix.send(strip.id,0).level.fader.step()==15,
                      "Aux/FX retain verified send assignments");
                p.press(enc6);
                check(p.rack.view().sendStart==4,"Aux/FX send window");
            }
            if (tab==5 && strip.id>=busStrip) {
                const auto before=p.mix.send(strip.id,5).level.fader.step();
                p.turn(enc6,1);
                check(p.mix.send(strip.id,5).level.fader.step()>before,"sixth matrix send");
            }
            p.press(pageRight);
        }
        check(p.rack.view().tab==6,"right boundary");
    }
    p.select(dcaStrip);
    check(p.rack.displayStrip==monoStrip,"DCA retains the previously selected M/C strip on the LCD");
    p.press(muteKey);
    check(!p.mix.level(dcaStrip).on && p.mix.level(monoStrip).on,"DCA panel mute is independent");
    p.select(2);
    p.select(dcaStrip+1);
    check(p.rack.displayStrip==2,"DCA retains CH3 after channel selection");
    p.select(0);
}

#ifdef _WIN32
std::vector<Gdiplus::ARGB> sendReadout(Panel& p) {
    Gdiplus::Bitmap frame(800,480);
    {
        Gdiplus::Graphics g(&frame);
        p.rack.screen(g,p.mix,{},SYSTEMTIME{});
    }
    // Read encoder three's numeric field, excluding the dial and the meter.
    std::vector<Gdiplus::ARGB> result;
    for (int y=432;y<449;++y) for (int x=321;x<369;++x) {
        Gdiplus::Color pixel;
        check(frame.GetPixel(x,y,&pixel)==Gdiplus::Ok,"read send level pixels");
        result.push_back(pixel.GetValue());
    }
    return result;
}
#endif
void acceptance(Panel& p) {
    p.preview();
    stripPages(p);
    auto& ch=p.mix.channel(0);
    auto& proc=ch.processing;
    p.page(0);
    p.turn(enc1,2); p.press(enc1); check(p.mix.headAmp[0]==10 && p.mix.linked(0),"gain and link");
    p.press(enc1); p.turn(enc1,-2);
    p.turn(enc2,2); p.press(enc2);
    p.turn(enc3,1); p.press(enc3);
    p.turn(enc4,-1); p.press(enc4);
    p.turn(enc5,-2); p.press(enc5);
    p.turn(enc6,2); p.press(enc6);
    check(proc.gateThreshold==-790 && proc.gate && proc.insertPost && proc.insertOn && !proc.dynamicsPost &&
          proc.eq && proc.compThreshold==-10 && proc.compressor && p.mix.pan(0)==2 && !ch.mainLR,"overview controls");
    for (auto k:{enc2,enc3,enc4,enc5,enc6}) p.press(k);
    p.page(0); p.press(layerDown);
    p.turn(enc2,-2); p.press(enc2);
    p.turn(enc3,1); p.press(enc3); p.turn(enc4,2); p.press(enc4);
    p.turn(enc5,1); p.press(enc5); p.turn(enc6,3); p.press(enc6);
    check(proc.reverse && ch.dcaMask==2 && proc.muteMask==4 && ch.solo && !ch.level.on &&
          p.mix.automix.group[0]==1 && p.mix.automix.weight[0]==3,"overview second layer");
    p.press(enc6); p.press(enc5); p.press(enc2);
    p.page(1);
    p.turn(enc1,1);
    check(p.mix.sourceSlot[0]==1,"source selection is pending");
    p.press(enc1);
    check(p.mix.sourceSlot[0]==2,"source committed");
    p.turn(enc1,-1); p.press(enc1);
    p.turn(enc3,4); p.press(enc3); p.turn(enc4,4); p.press(enc4);
    check(proc.delayTenths==7 && proc.delay && proc.lowCutStep==4 && proc.lowCut,"delay and low cut");
    p.press(enc3); p.press(enc4);
    p.page(2); p.press(layerDown); p.turn(enc6,1);
    check(proc.gateKey.source==0,"key source candidate");
    p.press(enc6); p.press(enc4); p.press(enc5);
    check(proc.gateKey.source==1 && proc.gateKey.filter && p.mix.keySoloStrip==0,"gate key layer");
    p.page(3); p.press(layerDown); p.turn(enc2,-2); p.press(enc2);
    check(proc.wetSteps==18 && proc.expand,"dynamic mix and expand on layer 2");
    p.press(utilityKey); p.press(layerUp);
    check(p.rack.utilityOpen() && p.rack.view().layer==1,"utility retains origin");
    p.press(utilityKey);
    check(!p.rack.utilityOpen() && p.rack.view().tab==3 && p.rack.view().layer==1,"utility return");
    p.page(4); p.turn(enc6,2); p.turn(enc3,2); p.press(enc6);
    check(p.rack.view().layer==2 && proc.bands[2].gain==2 && proc.eq,"EQ band selection and gain");
    p.press(enc6);
    p.page(6);
    p.turn(enc1,-2); p.press(enc1); p.turn(enc2,-8); p.press(enc2);
    p.press(enc5); p.turn(enc6,1); p.press(enc6);
    check(p.mix.pan(0)==0 && !ch.mainLR && ch.mono && ch.monoLevel.step()<Fader{}.step() && ch.solo &&
          !ch.level.on,"Main assignments");
    p.press(enc5); p.press(enc6);
    p.page(0); p.press(utilityKey);
    p.rack.consoleSetup().strips[0].name="Copy source";
    p.press(enc5);
    p.press(utilityKey); p.select(1); p.press(utilityKey);
    auto& other=p.mix.channel(1).processing;
    other.delayTenths=100;
    p.press(enc1); // HA Config off
    p.turn(enc1,2);
    for (int i=2;i<6;++i) { p.press(enc1); p.turn(enc1,1); }
    p.press(enc6);
    check(p.rack.consoleSetup().strips[1].name=="Copy source" && other.delayTenths==100,
          "Name/Icon paste leaves the audio configuration intact");
    p.turn(enc1,-5); p.press(enc1); p.turn(enc1,1); p.press(enc1);
    p.rack.consoleSetup().strips[1].name="Keep identity";
    p.press(enc6);
    check(p.rack.consoleSetup().strips[1].name=="Keep identity" && other.delayTenths==proc.delayTenths,
          "HA Config paste preserves identity");
    p.press(utilityKey); p.select(0); p.press(utilityKey);
    p.rack.consoleSetup().preferences|=3;
    // Store a test slot in the in-memory bank, then test recall with both PAGE keys.
    p.turn(enc3,99); p.press(enc3); p.press(enc6);
    check(bool(p.rack.library()[0][99]),"HOME library store");
    p.turn(enc2,99);
    proc.delayTenths=567;
    p.press(enc2); p.press(pageRight); p.press(pageLeft); p.press(enc1);
    check(proc.delayTenths==567,"HOME library load cancelled");
    p.press(enc2); p.press(pageLeft); p.press(pageRight); p.press(enc6);
    check(proc.delayTenths==7,"HOME library load confirmed");
    p.turn(enc2,-99);
    const auto preset=p.rack.library()[0][0];
    check(bool(preset),"factory channel preset");
    p.press(enc4); p.press(pageLeft); p.press(pageRight); p.press(enc1);
    check(p.rack.utilityOpen() && p.rack.library()[0][0]==preset,"cancel preset deletion");
    p.press(enc4); p.press(pageRight); p.press(pageLeft); p.press(enc6);
    check(!p.rack.library()[0][0],"confirm preset deletion after both PAGE keys");
    p.press(utilityKey);
    p.page(5); p.mix.setLinked(busStrip,true);
    p.press(enc4);
    check(p.mix.send(0,0).panFollow,"follow LR pan");
    p.press(enc4); p.turn(enc4,4);
    check(p.mix.pan(0,0)==4,"independent send pan");
    p.press(layerDown); p.turn(enc3,1);
    check(ch.taps[0]==Tap::preFader,"stereo send pair tap");
    p.press(enc1); check(p.rack.view().sendStart==4,"jump four sends");
    p.turn(enc1,-2); p.press(layerUp);
    p.mix.setLinked(busStrip,false);
    ch.taps[0]=Tap::postEq;
    Inputs in;
    in.local[0]={.5f};
    auto block=std::make_unique<AudioBlock>();
    const auto sample=[&] {
        in.process(p.mix,0,*block,1);
        return block->post[busStrip][0];
    };
    auto& send=p.mix.send(0,0).level;
    send.fader=Fader{};
    const float before=sample();
    HomePage home;
    const auto original=home.legend(0,p.rack.view(),2,p.mix);
#ifdef _WIN32
    const auto pixels=sendReadout(p);
#endif
    p.turn(enc3,-60);
    const auto edited=home.legend(0,p.rack.view(),2,p.mix);
    const float after=sample();
#ifdef _WIN32
    check(sendReadout(p)!=pixels,"rendered send value changed");
#endif
    check(before>.49f && after>0 && after<before/2 && std::abs(after-.5f*send.fader.gain())<1.e-5f &&
          original.value!=edited.value && edited.position==send.fader.normalized(),"encoder, LCD legend and Bus 1 audio");
    p.press(enc3); check(sample()==0,"bus send mute");
    std::cout<<"Bus 1 peak "<<before<<" -> "<<after<<" -> 0\n";
    p.rack.setLcdProfile(lcd::Profile::classic,p.mix);
    p.turn(enc1,2); check(p.rack.view().sendStart==0 && send.fader.normalized()>edited.position,
                            "Classic restores send level to encoder one");
}

#ifdef _WIN32
void referenceMix(Panel& p) {
    p.mix.record.banks[0]=Bank::card1;
    auto& ch=p.mix.channel(0);
    auto& proc=ch.processing;
    auto& tag=p.rack.consoleSetup().strips[0];
    tag.name="BD"; tag.color=6; tag.icon=1;
    constexpr int busColors[]={3,3,7,7,2,2,6,6,5,5,6,6,5,4,6,5};
    for (int bus=0;bus<int(std::size(busColors));++bus)
        p.rack.consoleSetup().strips[busStrip+bus].color=busColors[bus];
    proc.eq=proc.lowCut=proc.insertPost=true;
    proc.lowCutStep=52;
    proc.bands[0]={52,0,38,2};
    proc.bands[1]={69,-17,31,2};
    proc.bands[2]={155,20,33,2};
    proc.bands[3]={180,0,46,4};
    proc.gateKey.attack=proc.dynKey.attack=10;
    proc.gateKey.hold=68; proc.dynKey.hold=54;
    proc.gateKey.release=59; proc.dynKey.release=51;
    proc.gateKey.filterType=proc.dynKey.filterType=6;
    proc.ratio=5; proc.knee=1;
    ch.dcaMask=proc.muteMask=1;
    ch.monoLevel.setStep(0);
    p.mix.level(monoStrip).fader.setStep(0);
    for (int i=0;i<12;i+=2) ch.taps[i/2]=Tap::postEq;
    for (int i=0;i<10;i+=2) {
        p.mix.setLinked(busStrip+i,true);
        auto& send=p.mix.send(0,i);
        send.level.fader=Fader{};
        send.panFollow=true;
    }
}
void frames(const fs::path& directory) {
    fs::create_directories(directory);
    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput init;
    check(Gdiplus::GdiplusStartup(&token,&init,nullptr)==Gdiplus::Ok,"GDI+");
    {
        auto host=std::make_unique<Panel>();
        auto& p=*host;
        check(p.rack.load(),"rack resources");
        UINT count=0,bytes=0;
        Gdiplus::GetImageEncodersSize(&count,&bytes);
        std::vector<BYTE> storage(bytes);
        auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(storage.data());
        Gdiplus::GetImageEncoders(count,bytes,codecs);
        auto png=std::find_if(codecs,codecs+count,[](const auto& c){return !wcscmp(c.MimeType,L"image/png");});
        check(png!=codecs+count,"PNG encoder");
        auto capture=[&](const std::string& stem,WORD minute,WORD second) {
            Gdiplus::Bitmap frame(800,480);
            {
                Gdiplus::Graphics g(&frame);
                p.rack.screen(g,p.mix,{},SYSTEMTIME{2026,12,3,9,21,minute,second,0});
            }
            check(frame.Save((directory/(stem+".png")).c_str(),&png->Clsid)==Gdiplus::Ok,"save LCD frame");
        };
        p.press(homeKey);
        for (int i=0;i<7;++i) {
            capture("classic-"+std::to_string(i),44,19);
            p.press(layerDown);capture("layer-"+std::to_string(i),44,19);p.press(layerUp);
            p.press(pageRight);
        }
        referenceMix(p);
        p.preview();
        auto settings=std::make_unique<Settings>();
        settings->view=p.rack.view();
        settings->mixer=p.mix;
        std::ofstream seed(directory/"X32Rack.settings",std::ios::binary);
        seed<<encodeSettings(*settings);
        check(bool(seed),"save comparison settings");
        constexpr const char* names[]={"214444","214448","214454","214456","214459","214502","214506"};
        constexpr WORD seconds[]={19,24,29,32,34,37,41};
        for (int tab=0;tab<7;++tab) {
            check(p.rack.view().tab==tab,"capture HOME route");
            capture(names[tab],44,seconds[tab]);
            p.press(pageRight);
        }
        for (const auto& item:std::array<std::pair<int,const char*>,4>{{{5,"214510"},{3,"214515"},{2,"214518"},{0,"214522"}}}) {
            p.page(item.first); p.press(layerDown);
            check(p.rack.view().layer==1,"capture second layer");
            capture(item.second,44,item.first==5 ? 45 : item.first==3 ? 50 : item.first==2 ? 53 : 57);
        }
        p.page(0);p.press(utilityKey);capture("214922",48,57);
        p.press(utilityKey); p.page(5);
        p.turn(enc3,-60);capture("send-after",44,37);
        p.page(4); p.turn(enc6,1);
        check(p.rack.view().layer==1,"second EQ band selected by encoder six");
        capture("eq-band-2",44,34);
        p.press(enc6);
        check(!p.mix.channel(0).processing.eq && p.mix.channel(0).processing.lowCut,"low cut remains active with EQ bypassed");
        capture("low-cut-only-eq",44,34);
        p.page(1); capture("low-cut-only-config",44,24);
        p.page(0); capture("low-cut-only-home",44,19);
        p.page(1); p.press(enc4);
        check(!p.mix.channel(0).processing.lowCut,"Config encoder four bypasses low cut");
        capture("low-cut-off-config",44,24);
        p.page(4); capture("low-cut-off-eq",44,34);
        p.press(enc1); p.press(enc6);
        Inputs tones;
        const unsigned rate=p.mix.rate();
        tones.card[0].resize(10*rate);
        for (size_t j=0;j<tones.card[0].size();++j) {
            const double phase=math::tau<double>*j/rate;
            const double second=(j/rate)%2 ? 5000. : 250.;
            tones.card[0][j]=float(.5*std::sin(1250.*phase)+.2*std::sin(second*phase));
        }
        Analyzer analyzer;
        auto history=std::make_unique<ProcessingHistory>();
        const auto tap=analysisTap(p.mix,p.rack.displayStrip,RtaView::eq);
        renderPorts({},p.mix,tones,0,0,nullptr,nullptr,0,unsigned(tones.card[0].size()),
                    nullptr,history.get(),nullptr,&analyzer,tap);
        p.rack.spectrum=analyzer.spectrum();
        const auto& row=p.rack.spectrum.latest();
        check(p.rack.spectrum.rowsWritten==Spectrum::rows && std::max_element(row.begin(),row.end())-row.begin()==60,
              "CH1 RTA peaks at 1.25 kHz after ten seconds of input");
        capture("eq-rta-bar",44,34);
        p.press(enc2);
        check(p.mix.rta.eqSpec,"EQ encoder two selects spectrogram");
        capture("eq-rta-spec",44,34);
        p.press(metersKey);
        for (int i=0;i<4;++i) p.press(pageRight);
        check(p.rack.onRta(),"METERS RTA comparison");
        capture("meters-rta-bar",44,34);
        p.mix.rta.meterSpec=true;
        capture("meters-rta-spec",44,34);
        p.page(5); p.press(enc4); p.turn(enc4,-50);
        check(!p.mix.send(0,0).panFollow && p.mix.pan(0,0)==-50,"independent send pan hard left");
        capture("sends-pan-left",44,37);
        p.page(0); capture("home-pan-left",44,19);
        p.turn(enc6,50); p.page(5); p.press(enc4);
        check(p.mix.send(0,0).panFollow && p.mix.pan(0)==50 && p.mix.pan(0,0)==-50,
              "send follows hard right while retaining its independent pan");
        capture("sends-pan-right",44,37);
        p.page(0); capture("home-pan-right",44,19);
    }
    Gdiplus::GdiplusShutdown(token);
}
#endif
}
int main(int argc,char** argv) {
    try {
#ifdef _WIN32
        if (argc==3 && std::string(argv[1])=="--frames") { frames(argv[2]); return 0; }
#endif
#ifdef _WIN32
        ULONG_PTR token{};
        Gdiplus::GdiplusStartupInput init;
        check(Gdiplus::GdiplusStartup(&token,&init,nullptr)==Gdiplus::Ok,"GDI+");
#endif
        {
            auto p=std::make_unique<Panel>();
            acceptance(*p);
        }
#ifdef _WIN32
        Gdiplus::GdiplusShutdown(token);
#endif
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
