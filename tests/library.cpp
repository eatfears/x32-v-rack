#include "ui/rack.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
void check(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
}
void libraryControls(const char* external) {
    using namespace x32;
    using namespace rackart;
    namespace fs=std::filesystem;
    if (external) {
        auto p=importPreset(readSceneFile(external),PresetBank::channel);
        auto again=importPreset(exportPreset(p,0),PresetBank::channel);
        check(p.name==again.name && p.flags==again.flags && p.nodes==again.nodes,"external channel preset round trip");
    }
    Rack rack;
    Mixer mix;
    {
        ConsoleSetup setup;
        setup.strips[0].icon=73;
        auto preset=capturePreset(PresetBank::channel,0,mix,setup,63);
        check(preset.nodes.find("/config \"\" 74 OFF")!=std::string::npos,"native .chn smiley number");
        recallPreset(importPreset(exportPreset(preset,0),PresetBank::channel),PresetBank::channel,1,63,mix,setup);
        check(setup.strips[1].icon==73,"channel preset recalls the selected icon");
    }
    auto press=[&](int id) {
        const auto& c=controls[id];
        rack.press(c.x,c.y,mix);
        rack.release(c.x,c.y,mix);
    };
    auto turn=[&](int id,int n) {rack.turn(controls[id].x,controls[id].y,n,mix);};
    for (int i=0;i<3;++i) {
        const auto& bank=rack.library()[i];
        int occupied=int(std::count_if(bank.begin(),bank.end(),[](auto& p){return bool(p);}));
        check(occupied==(i==0 ? 76 : i==1 ? 54 : 4),"factory library");
        for (auto& p:bank) if (p) {
            auto imported=importPreset(exportPreset(*p,99),PresetBank(i));
            check(imported.name==p->name && imported.flags==p->flags,"factory preset export/import");
            if (i==1) {
                ConsoleSetup setup;
                recallPreset(imported,PresetBank::effects,0,63,mix,setup);
            }
        }
    }
    press(libraryKey);
    press(utilityKey);
    check(rack.view().page==libraryKey && rack.view().tab==0,"library utility keeps page");
    turn(enc3,99);
    mix.headAmp[0]=255;
    mix.phantom[0]=true;
    mix.channel(0).processing.eq=true;
    mix.channel(0).processing.bands[2].gain=23;
    press(enc3); press(pageLeft);
    check(!rack.library()[0][99],"cancel new slot");
    press(enc3); press(enc6);
    check(rack.library()[0][99]->name=="Preset 100","save last slot");
    rack.select(1,mix);
    mix.sourceSlot[1]=7;
    mix.headAmp[6]=35;
    mix.channel(1).processing.gateThreshold=-580;
    for (int bit=0;bit<6;++bit) {
        if (bit!=4) press(enc1);
        if (bit!=5) turn(enc1,1);
    }
    press(enc2); press(pageLeft);
    check(!mix.channel(1).processing.eq,"cancel load");
    press(enc2); press(pageRight);
    check(mix.channel(1).processing.eq && mix.channel(1).processing.bands[2].gain==23 &&
          mix.headAmp[6]==35 && mix.channel(1).processing.gateThreshold==-580,"EQ-only recall on CH02");
    turn(enc1,-5); press(enc1); press(enc2); press(pageRight);
    check(mix.headAmp[6]==255 && mix.phantom[6] && mix.headAmp[1]==0 && mix.sourceSlot[1]==7,
          "head amp follows destination input");
    press(enc4); press(pageLeft);
    check(bool(rack.library()[0][99]),"cancel delete");
    press(pageRight); // FX
    turn(enc1,2); turn(enc3,99); press(enc3); press(enc6);
    auto source=mix.effects[2];
    turn(enc1,-2); press(enc2); press(pageRight);
    check(mix.effects[0].parameters==source.parameters && mix.effects[0].type==source.type &&
          mix.fxFeed[0]==mix.fxFeed[4],"delay settings and feeds follow preset");
    turn(enc1,7); press(enc2); press(pageRight); press(enc6);
    check(mix.effects[7].type!=source.type,"reject incompatible insert slot");
    press(pageRight);
    mix.digital[0]=Bank::card17;
    turn(enc3,99); press(enc3); press(enc6);
    for (int bit=0;bit<6;++bit) {
        if (bit!=4) press(enc1);
        if (bit!=5) turn(enc1,1);
    }
    mix.digital[0]=Bank::local1;
    mix.outputs[0].signal=mainMono;
    mix.digital[4]=Bank::card25;
    press(enc2); press(pageRight);
    check(mix.digital[0]==Bank::card17 && mix.outputs[0].signal==mainMono && mix.digital[4]==Bank::card25,
          "Card Out only");
    rack.presetUsb=fs::temp_directory_path()/("x32-library-"+std::to_string(GetCurrentProcessId()));
    fs::create_directories(rack.presetUsb/"folder");
    press(enc6); press(enc3); press(enc6);
    auto path=rack.presetUsb/"folder"/"Preset 100.rou";
    check(fs::exists(path),"export to USB subfolder");
    press(enc4); press(pageRight);
    check(!rack.library()[2][99],"delete");
    press(enc5); press(enc1); turn(enc1,1); press(enc1); press(enc2);
    check(bool(rack.library()[2][99]),"import to empty slot");
    auto before=rack.library()[2][99];
    writeSceneFile(path,"broken");
    press(enc5); press(enc1); turn(enc1,1); press(enc1); press(enc6);
    check(rack.library()[2][99]==before,"bad USB data preserves bank");
    fs::remove(path); fs::remove(rack.presetUsb/"folder"); fs::remove(rack.presetUsb);
    auto saved=encodeLibrary(rack.library());
    check(encodeLibrary(decodeLibrary(saved))==saved,"stable library persistence");

    auto dly=importPreset("#2.0# 1 \"Test\" 1 20 1\ntype DLY\nsource MIX1 MIX2\npar 100 10 ST 1 2 0 10 20k 10 50 50 20k\n",
                          PresetBank::effects);
    Mixer dsp;
    ConsoleSetup setup;
    recallPreset(dly,PresetBank::effects,0,63,dsp,setup);
    Inputs in;
    in.local[0].clear(); in.card[0].clear();
    in.local[0].resize(2048);
    in.local[0][0]=1;
    dsp.channel(0).mainLR=false;
    dsp.channel(0).sends[0].level.fader=Fader{};
    dsp.channel(0).sends[1].level.fader=Fader{};
    std::vector<Stereo> out(1500);
    in.render(dsp,0,out.data(),out.size());
    check(out[479].left==0 && std::abs(out[480].left-1)<.001f && out[480].right==0 &&
          std::abs(out[960].left-.5f)<.001f && std::abs(out[960].right-1)<.001f,"Stereo Delay impulse and repeats");
}
