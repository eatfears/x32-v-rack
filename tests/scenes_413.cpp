#include "app/show_store.h"
#include "lcd/scene_labels.h"
#include "ui/rack.h"
#include <algorithm>
#include <chrono>
#include <iostream>

namespace {
using namespace x32;
using namespace rackart;
namespace fs=std::filesystem;
void check(bool value,const char* why) { if (!value) throw std::runtime_error(why); }
struct Panel {
    Rack rack;
    Mixer mix;
    Inputs in;
    Stereo output{};
    Panel() {
        rack.setLcdProfile(lcd::Profile::v4_13,mix);
        rack.consoleSetup().preferences|=4;
        rack.consoleSetup().preferences&=~(1<<6);
        in.local[0]={.5f};
        mix.level(0).on=true;
        mix.level(0).fader.setStep(767);
        mix.master.on=true;
        mix.master.fader.setStep(767);
        press(scenesKey);
    }
    void press(int key) {
        const auto& c=controls[key];
        rack.press(c.x,c.y,mix);
        rack.release(c.x,c.y,mix);
    }
    void turn(int key,int count) {
        const auto& c=controls[key];
        rack.turn(c.x,c.y,count,mix);
    }
    void tab(int index) {
        press(scenesKey);
        for (int i=0;i<index;++i) press(pageRight);
        check(rack.view().tab==index && rack.remoteStatus().tab==index,"Preview tab ID");
    }
    float signal() {
        output={};
        in.render(mix,0,&output,1);
        return output.left;
    }
    void cue(int index) {
        tab(0);turn(enc1,-Show::cueCount);turn(enc1,index);press(enc1);
    }
    void addCue(int row,int scene,int snippet) {
        tab(0);turn(enc1,-Show::cueCount);turn(enc1,row);
        press(enc3);press(enc6);
        turn(enc4,-100);turn(enc4,scene+1);press(enc4);
        turn(enc5,-100);turn(enc5,snippet+1);press(enc5);
    }
};
void replay(Panel& p) {
    p.cue(0);
    float base=p.signal();
    check(base>.2f && p.rack.scenes().current==0,"cue 0 loads audible scene");
    p.cue(1);
    check(p.signal()==0 && p.rack.scenes().current==0 && p.rack.scenes().currentCue==1,
          "second cue recalls same scene then its mute snippet");
    p.cue(1);check(p.signal()==0,"repeat");
    p.cue(2);float other=p.signal();
    check(other>0 && other<base/2,"different scene");
    p.cue(0);check(p.signal()==base,"return to first cue");
    std::cout<<"Main L, local input 0.5: scene 0 = "<<base<<", cue 1 + snippet = 0, scene 1 = "<<other<<'\n';
}
void cueIndexEditing() {
    auto panel=std::make_unique<Panel>();
    auto& p=*panel;
    p.rack.storeScene(0,"Scene","",p.mix);
    p.turn(enc1,499);
    p.turn(enc4,1);p.press(enc4);
    p.press(enc3);p.press(enc1);
    check(!p.rack.scenes().cue(0),"cancel adding first cue");
    p.press(enc3);p.press(enc5);p.press(pageRight);p.press(pageLeft);
    check(!p.rack.scenes().cue(0) && p.rack.view().tab==0,"PAGE keys leave the Cue name pending");
    p.press(enc6);
    check(bool(p.rack.scenes().cue(0)),"encoder confirms after both PAGE keys");
    check(p.rack.scenes().cue(0)->number==100 && p.rack.scenes().cue(0)->name=="A" &&
          p.rack.scenes().cue(0)->scene==0 && p.rack.scenes().cue(0)->snippet==-1,"first named cue and targets");
    p.press(enc3);p.press(enc6);p.press(enc1);
    check(p.rack.scenes().currentCue==1 && p.rack.scenes().cue(1)->number==200,"next whole cue is 2");
    p.turn(enc1,-1);p.press(enc3);p.press(enc6);
    const auto& show=p.rack.scenes();
    check(show.cue(1)->number==110 && show.currentCue==2 && show.cue(2)->number==200,"insert 1.1 ahead of loaded cue 2");
    p.turn(enc3,-1);p.press(enc3);p.press(enc6);
    check(show.cue(2)->number==111 && show.currentCue==3 && show.cue(0)->name=="A","insert 1.1.1 without overwriting neighbors");
    check(lcd::cueIndexLabel(101)==L"1.0.1" && lcd::cueIndexLabel(110)==L"1.1" &&
          lcd::cueIndexLabel(Cue::maxNumber)==L"500.9.9","cue labels preserve internal zeros");
    p.press(enc1);p.turn(enc1,-2);p.press(enc3);p.press(enc1);
    p.press(enc6);
    check(show.currentCue==3 && show.cues.size()==4,"cancel insert and undo recall preserve loaded cue");
    Show tail;
    tail.independentCues=true;
    tail.cues.emplace(498,Cue{49900});
    tail.cues.emplace(499,Cue{Cue::maxNumber-1});
    tail.currentCue=498;
    p.rack.restoreShow(std::move(tail),true);
    p.press(enc3);p.press(enc6);
    check(show.currentCue==497 && show.cue(498)->number==50000,"insertion reuses a preceding gap at end of storage");
    p.turn(enc1,1);p.press(enc3);p.press(enc6);
    check(show.cue(499)->number==Cue::maxNumber,"last available subindex");
    p.press(enc3);p.press(enc6);
    check(show.cues.size()==4,"cannot add beyond 500.9.9");
    Show full;
    full.independentCues=true;
    for (int i=0;i<Show::cueCount;++i) full.cues.emplace(i,Cue{(i+1)*Cue::mainIndex});
    p.rack.restoreShow(std::move(full),false);
    p.press(enc3);p.press(enc6);
    check(show.cue(1)->number==200 && show.cues.size()==Show::cueCount,"full list cannot overwrite a cue");
}
#ifdef _WIN32
void frames(const fs::path& directory) {
    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput init;
    check(Gdiplus::GdiplusStartup(&token,&init,nullptr)==Gdiplus::Ok,"GDI+");
    {
        auto host=std::make_unique<Panel>();
        auto& p=*host;
        check(p.rack.load(),"load rack resources");
        fs::create_directories(directory);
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
        p.rack.setLcdProfile(lcd::Profile::classic,p.mix);p.press(scenesKey);
        for (int i=0;i<4;++i) { capture("classic-"+std::to_string(i),48,50);p.press(pageRight); }
        p.rack.setLcdProfile(lcd::Profile::v4_13,p.mix);p.press(scenesKey);
        auto& tag=p.rack.consoleSetup().strips[0];
        tag.name="BD";tag.color=6;tag.icon=1;
        p.rack.storeScene(0,"","",p.mix);
        constexpr WORD seconds[]={25,26,28,29,31,32};
        for (int i=0;i<6;++i) {
            check(p.rack.remoteStatus().tab==i,"capture tab");
            capture("preview-"+std::to_string(i),48,seconds[i]);p.press(pageRight);
        }
        p.press(muteGroupKey);capture("mute-midi",48,38);p.press(muteGroupKey);
        p.tab(1);p.turn(enc1,1);capture("scene-01",53,34);
        p.turn(enc1,3);capture("scene-04",53,37);
        p.press(enc4);capture("usb-warning",53,40);p.press(enc6);
        p.turn(enc1,-4);p.rack.renameScene(0,"VRANAC","");p.press(enc1);capture("load-scene",56,56);
    }
    Gdiplus::GdiplusShutdown(token);
}
#endif
void confirmationKeys() {
    auto panel=std::make_unique<Panel>();
    auto& p=*panel;
    p.press(setupKey);p.press(pageRight);
    p.mix.headAmp[0]=75;
    p.press(enc1);p.press(pageRight);p.press(pageLeft);
    check(p.rack.view().tab==1 && p.mix.headAmp[0]==75,"PAGE keys leave initialization pending");
    p.press(enc1);p.press(enc1);p.press(enc6);
    check(p.mix.headAmp[0]==0,"initializer accepts encoder confirmation");
    p.press(libraryKey);
    p.rack.restoreLibrary({});
    p.rack.consoleSetup().preferences|=2;
    p.press(enc3);p.press(enc6);
    p.press(enc4);p.press(pageRight);p.press(pageLeft);
    check(p.rack.view().tab==0 && p.rack.library()[0][0],"PAGE keys leave preset deletion pending");
    p.press(enc1);p.press(enc4);p.press(enc6);
    check(!p.rack.library()[0][0],"preset delete accepts encoder confirmation");
}
void acceptance(const fs::path& dir) {
    confirmationKeys();
    cueIndexEditing();
    auto host=std::make_unique<Panel>();
    auto& p=*host;
    for (int i=0;i<6;++i) {
        p.tab(i);p.press(layerUp);p.press(layerDown);
        check(p.rack.view().tab==i && p.rack.view().layer==0,"single SCENES layer");
        p.press(utilityKey);p.press(utilityKey);
        check(p.rack.view().tab==i && !p.rack.utilityOpen(),"utility return");
        p.press(pageRight);p.press(pageLeft);
        check(p.rack.view().tab==std::min(i,4),"PAGE boundary");
    }
    p.tab(0);p.press(pageLeft);check(p.rack.remoteStatus().tab==0,"first PAGE boundary");
    p.tab(5);
    p.rack.setLcdProfile(lcd::Profile::classic,p.mix);
    check(p.rack.view().tab==1 && p.rack.remoteStatus().tab==5,"MIDI stable ID in Classic");
    p.rack.setLcdProfile(lcd::Profile::v4_13,p.mix);
    check(p.rack.view().tab==5,"MIDI stable ID in Preview");
    p.tab(1);
    p.press(enc2);p.press(enc6);
    p.mix.level(0).fader.setStep(480);
    p.turn(enc3,1);p.press(enc2);p.press(enc6);
    check(p.rack.scenes().slots[1].mix && !p.rack.scenes().cue(0),"saving scenes alone leaves cue list empty");
    p.turn(enc1,-1);p.press(enc3);p.press(enc2);p.press(enc5);p.press(enc6);
    check(p.rack.scenes().slots[0].notes=="A","Name/Note changes notes independently");
    p.press(enc2);p.press(enc1);
    check(p.rack.scenes().slots[0].mix->mixer.level(0).fader.step()==767,"overwrite cancelled");
    p.press(enc1);p.press(pageRight);p.press(pageLeft);p.press(enc1);
    check(p.rack.scenes().current==-1 && p.mix.level(0).fader.step()==480,"load cancelled by encoder 1");
    p.press(enc1);p.press(homeKey);
    check(p.rack.scenes().current==-1 && p.mix.level(0).fader.step()==480,"leaving cancels load");
    p.tab(2);
    p.mix.level(0).on=false;
    p.turn(enc3,scopeMute);p.press(enc3);p.press(enc4); // Mute and CH1
    p.press(enc2);p.press(enc6);
    p.mix.level(0).on=true;p.mix.level(1).on=false;p.mix.level(0).fader.setStep(660);
    p.press(enc1);
    check(!p.mix.level(0).on && !p.mix.level(1).on && p.mix.level(0).fader.step()==660,
          "standalone snippet touches one parameter on one channel");
    p.addCue(0,0,-1);p.addCue(1,0,0);p.addCue(2,1,-1);
    p.rack.setCue(Show::cueCount-1,Cue{500*Cue::mainIndex,1});
    p.cue(Show::cueCount-1);
    check(p.rack.scenes().currentCue==499,"last selectable cue");
    p.turn(enc1,-1);p.press(enc1);
    check(p.rack.scenes().currentCue==2,"scroll skips empty storage positions");
    replay(p);
    p.tab(0);p.turn(enc1,1);p.press(enc2);p.turn(enc1,-1);
    p.rack.consoleSetup().preferences|=1<<6;p.press(enc1);p.press(enc1);
    check(p.rack.scenes().currentCue==2,"advance skips flagged cue");
    p.rack.consoleSetup().preferences&=~(1<<6);
    p.cue(0);
    p.tab(3);p.turn(enc1,scopeFader);p.press(enc1);
    p.tab(4);p.turn(enc1,1);p.press(enc1);
    p.mix.level(1).on=false;
    p.tab(1);p.turn(enc1,1);p.press(enc1);p.press(enc6);
    auto safeLevel=p.signal();
    check(safeLevel>.2f && !p.mix.level(1).on,"parameter and channel masks combine");
    std::cout<<"Main L, scene 1 with Fader/Pan safe = "<<safeLevel<<'\n';
    p.tab(3);p.press(enc1);p.tab(4);p.press(enc1);
    p.tab(1);p.press(enc1);p.press(enc6);
    check(p.signal()<safeLevel/2 && p.mix.level(1).on,"unprotected recall");
    p.tab(0);p.press(enc6);check(p.signal()==safeLevel && !p.mix.level(1).on,"undo restores actual mix");
    p.cue(1);p.tab(5);
    p.turn(enc3,2);p.turn(enc4,100);p.turn(enc5,200);p.turn(enc6,200);
    p.press(muteGroupKey);
    for (int i=0;i<6;++i) {
        p.turn(enc1+i,4);p.press(enc1+i);
        check(p.mix.mutedGroups==(1u<<i),"mute group bit");
        p.press(enc1+i);
    }
    p.press(enc1);p.press(muteGroupKey);
    check(p.mix.mutedGroups==1 && p.rack.view().tab==5 && !p.rack.view().muteGroupsOpen,"Mute Group overlay return");
    p.cue(1);check(p.rack.takeSceneMidi()[0]==0x7f7fbf,"CC 16/127/127");
    p.tab(5);p.turn(enc3,1);p.turn(enc4,-100);p.turn(enc5,-200);p.turn(enc6,-200);
    p.cue(1);check(p.rack.takeSceneMidi()==std::array<unsigned,2>{0x90,0x80},"Note on/off channel 1, note and velocity zero");
    p.tab(5);p.turn(enc3,-2);p.turn(enc5,127);
    p.cue(1);check(p.rack.takeSceneMidi()[0]==0x7fc0,"program channel 1/127");
    p.tab(1);p.press(enc4);p.press(enc6);check(p.rack.takeSceneFile()==Rack::SceneFile::none,"no USB warning consumes confirm");
    p.rack.mountUsb(dir);
    p.rack.setShowMask(4,2);
    p.rack.setShowMask(3,1<<consoleUserIn);
    p.press(utilityKey);p.turn(enc6,1);p.press(enc6);
    check(p.rack.takeSceneFile()==Rack::SceneFile::saveShow,"Preview export");
    p.rack.sceneFile(Rack::SceneFile::saveShow,dir/"Control.shw",p.mix);
    p.rack.setLcdProfile(lcd::Profile::classic,p.mix);
    p.rack.sceneFile(Rack::SceneFile::loadShow,dir/"Control.shw",p.mix);
    p.rack.sceneFile(Rack::SceneFile::saveShow,dir/"Classic.shw",p.mix);
    p.rack.setLcdProfile(lcd::Profile::v4_13,p.mix);
    p.rack.sceneFile(Rack::SceneFile::loadShow,dir/"Classic.shw",p.mix);
    check(p.rack.scenes().channels[0]==2 && p.rack.scenes().parameters[3]==(1<<consoleUserIn) &&
          p.rack.scenes().cue(1)->skip && p.rack.scenes().cue(1)->number==200 &&
          p.rack.scenes().cue(1)->midi.number==127,"Classic export preserves masks and cue metadata");
    replay(p);
    fs::create_directory(dir/"Xshow");
    p.rack.sceneFile(Rack::SceneFile::saveShow,dir/"Xshow/showfile.shw",p.mix);
    auto editor=importShw(dir/"Xshow/showfile.shw");
    check(showIndex(editor)==showIndex(p.rack.scenes()) && editor.snippets.at(0).file &&
          *editor.snippets.at(0).file==*p.rack.scenes().snippets.at(0).file,"Xshow file format with snippets");
    ShowStore store(dir/"Current");
    store.open();store.save(p.rack.scenes());
    auto reopened=ShowStore(dir/"Current").open();
    check(reopened.currentCue==0 && reopened.channels[0]==2 && reopened.cue(499)->number==50000 &&
          reopened.cue(1)->midi.number==127 && reopened.slots[0].notes=="A","reopen working show");
    p.rack.restoreShow(reopened,true);
    p.rack.copyScene(0,99);
    check(p.rack.scenes().cue(1)->scene==0 && p.rack.scenes().cue(499)->scene==1,"copy leaves references stable");
    p.rack.deleteScene(0);p.cue(1);
    check(p.rack.scenes().current==-1 && p.rack.scenes().cue(1)->scene==0 && p.rack.scenes().slots[99].mix,
          "delete does not renumber cues or recall a different scene");
    p.rack.restoreShow(reopened,true);
    auto bad=dir/"Broken.shw";
    writeSceneFile(bad,"#4.0#\ninvalid\n");
    try { p.rack.sceneFile(Rack::SceneFile::loadShow,bad,p.mix); }
    catch (const std::exception&) {
        check(p.rack.scenes().currentCue==0 && p.rack.scenes().cue(1)->snippet==0,"failed import is atomic");
        return;
    }
    throw std::runtime_error("invalid import accepted");
}
}
int main(int argc,char** argv) try {
#ifdef _WIN32
    if (argc==3 && std::string(argv[1])=="--frames") { frames(argv[2]);return 0; }
#endif
    if (argc==3 && std::string(argv[1])=="--reopen") {
        auto host=std::make_unique<Panel>();
        host->rack.restoreShow(ShowStore(fs::path(argv[2])/"Current").open(),true);
        replay(*host);return 0;
    }
    auto path=argc==2 ? fs::path(argv[1]) : fs::temp_directory_path()/("x32-scenes413-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(path)) throw std::runtime_error("Use a new fixture directory");
    acceptance(path);
    if (argc==1) fs::remove_all(path);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
