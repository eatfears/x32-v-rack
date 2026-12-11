#include "ui/rack.h"
#include "app/settings.h"
#include "effects/effects.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
void check(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
}
namespace {
void libraryPreview() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer m;
    auto press=[&](ControlId id) {
        const auto& c=controls[id];
        rack.press(c.x,c.y,m); rack.release(c.x,c.y,m);
    };
    auto turn=[&](ControlId id,int n) {rack.turn(controls[id].x,controls[id].y,n,m);};
    rack.setLcdProfile(lcd::Profile::v4_13,m);
    press(libraryKey);
    auto& setup=rack.consoleSetup();
    auto& tag=setup.strips[0];
    auto& eq=m.channel(0).processing;
    tag.name="Vocal";tag.color=5;tag.icon=7;eq.bands[1].gain=34;
    turn(enc3,99);press(enc3);press(enc5);press(enc6);
    check(rack.library()[0][99]->name=="VocalA","name editor and empty slot");
    tag.name="Kick";tag.color=1;tag.icon=2;eq.bands[1].gain=-22;
    press(enc3);press(enc6);press(pageLeft);press(pageRight);press(enc1);
    check(rack.library()[0][99]->name=="VocalA","overwrite cancellation");
    for (int i=0;i<6;++i) {
        if (i!=1) press(enc1);
        if (i!=5) turn(enc1,1);
    }
    press(enc2);press(pageLeft);press(pageRight);press(enc6);
    press(homeKey);
    check(tag.name=="Vocal" && tag.color==5 && tag.icon==7 && eq.bands[1].gain==-22,
          "identity only on HOME CH1");
    press(libraryKey);turn(enc1,-4);press(enc1);turn(enc1,3);press(enc1);
    tag.name="Keep";tag.icon=3;tag.color=2;
    press(enc2);press(enc6);press(homeKey);
    check(eq.bands[1].gain==34 && tag.name=="Keep" && tag.icon==3 && tag.color==2,
          "EQ only on HOME CH1");
    press(libraryKey);
    const auto usb=std::filesystem::temp_directory_path()/("x32-preview-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(usb);
    press(enc5);press(pageRight);press(enc1);
    check(rack.view().tab==0,"missing media error holds PAGE");
    rack.presetUsb=usb;
    press(enc6);press(enc6);
    auto file=usb/"VocalA.chn";
    auto original=readSceneFile(file);
    writeSceneFile(file,"sentinel");
    press(enc6);press(enc6);press(pageRight);press(enc1);
    check(readSceneFile(file)=="sentinel","cancel file replacement");
    press(enc6);press(enc6);press(enc6);
    check(readSceneFile(file)==original,"replace file");
    press(enc5);press(enc1);press(pageLeft);press(enc1);
    check(rack.library()[0][99]->name=="VocalA","cancel import replacement");
    setup.preferences&=~2;
    press(enc4);check(!rack.library()[0][99],"delete without overwrite confirmation");
    press(enc5);press(enc1);press(enc2);
    auto reopened=decodeLibrary(encodeLibrary(rack.library()));
    rack.restoreLibrary(std::move(reopened));
    eq.bands[1].gain=0;
    press(enc2);press(enc6);
    check(eq.bands[1].gain==34 && tag.name=="Keep","reopened imported preset partial recall");
    press(enc3);press(enc6);
    check(rack.library()[0][99]->nodes.find("Keep")!=std::string::npos,"overwrite without confirmation");
    rack.presetUsb.clear();
    std::filesystem::remove(file);std::filesystem::remove(usb);
    press(pageRight);
    turn(enc1,1);turn(enc2,1);
    auto fx=m.effects[1],other=m.effects[0];
    auto expected=rack.library()[1][1]->effect;
    press(enc2);press(enc1);
    check(m.effects[1].parameters==fx.parameters && m.effects[1].type==fx.type,"FX cancel");
    press(enc2);press(enc6);
    check(m.effects[1].type==expected->type && m.effects[1].parameters==expected->parameters &&
          m.effects[0].parameters==other.parameters && m.effects[0].type==other.type,"FX targeted load");
    press(pageRight);
    m.userIn[2]=16;m.userOut[3]=169;m.digital[0]=Bank::aesA1;
    turn(enc3,99);press(enc3);press(enc6);
    for (int i=0;i<7;++i) {press(enc1);turn(enc1,1);}
    m.userIn[2]=0;m.userOut[3]=0;m.digital[0]=Bank::card1;
    setup.preferences&=~1;
    press(enc2);
    check(m.userIn[2]==16 && m.userOut[3]==169 && m.digital[0]==Bank::card1,"only User Slots load");
    // Eight independently recallable groups. Set one observable value per group.
    Mixer source=m;
    source.record.banks[0]=Bank::card9;source.digital[4]=Bank::local9;
    source.digital[0]=Bank::local17;source.xlrBanks[0]=Bank::aesB1;
    source.outputs[outPatch].signal=mainMono;source.outputs[auxPatch].signal=mainMono;
    source.outputs[p16Patch].signal=mainMono;source.userIn[0]=12;source.userOut[0]=24;
    auto routing=capturePreset(PresetBank::routing,0,source,setup);
    for (int bit=0;bit<8;++bit) {
        Mixer dest;
        recallPreset(routing,PresetBank::routing,0,1<<bit,dest,setup,PresetScopeLayout::v413);
        const bool restored[]={dest.record.banks[0]==Bank::card9,dest.digital[4]==Bank::local9,
            dest.digital[0]==Bank::local17,dest.xlrBanks[0]==Bank::aesB1,
            dest.outputs[outPatch].signal==mainMono,dest.outputs[auxPatch].signal==mainMono,
            dest.outputs[p16Patch].signal==mainMono,dest.userIn[0]==12 && dest.userOut[0]==24};
        for (int j=0;j<8;++j) check(restored[j]==(j==bit),"isolated routing recall area");
    }
    press(routingKey);
    for (int i=0;i<8;++i) press(pageRight);
    check(rack.view().tab==8,"routing user page");
    turn(enc2,2);press(enc4);
    check(m.userIn[2]==16,"ROUTING User In selected slot retains recalled source");
    press(enc1);turn(enc2,3);press(enc4);
    check(m.userOut[3]==169,"ROUTING User Out selected slot retains recalled source");
    press(utilityKey);press(utilityKey);
    press(pageLeft);press(layerDown);press(utilityKey);
    check(rack.view().page==libraryKey && rack.view().tab==2,"routing context");
    press(pageRight);press(layerDown);
    check(rack.view().tab==3 && rack.view().layer==0,"AES50 has one layer");
    auto& d=setup.dp48;
    turn(enc1,2);press(enc1);press(enc5);press(enc6);
    turn(enc3,2);turn(enc4,1);press(enc3);press(enc2);
    check(d.names[2]=="A" && d.link[5] && d.assign[10]==3 && d.assign[11]==3,"DP48 group and linked assignment");
    turn(enc2,-1);press(enc4);
    check(d.assign[10]==3 && d.assign[11]==3,"DP48 group turn and vertical assign");
    turn(enc5,2);press(enc5);turn(enc6,1);press(enc6);press(pageLeft);
    check(d.scope==6 && d.port==1 && rack.view().tab==3,"offline broadcast feedback");
    press(enc1);press(utilityKey);
    check(rack.view().page==routingKey && rack.view().tab==7 && rack.view().layer==1,"routing origin across library tabs");
    press(effectsKey);press(pageRight);press(layerDown);
    int layer=rack.view().layer;
    press(utilityKey);turn(enc1,4);press(utilityKey);
    check(rack.view().page==effectsKey && rack.view().tab==1 && rack.view().fxSlot==0 && rack.view().layer==layer,"FX origin");
    press(libraryKey);
    for (int i=0;i<3;++i) press(pageRight);
    auto state=std::make_unique<Settings>();state->view=rack.view();
    auto restored=decodeSettings(encodeSettings(*state)).view;
    check(restored.tab==3 && restored.setup.dp48.assign==d.assign && restored.setup.dp48.names==d.names &&
          restored.setup.dp48.link==d.link && restored.setup.dp48.scope==6 && restored.setup.dp48.port==1,"DP48 settings round trip");
    rack.setLcdProfile(lcd::Profile::classic,m);press(libraryKey);
    check(rack.view().page==libraryKey && rack.view().tab==0,"AES50 fallback to Classic channel");
}
}
void libraryControls(const char* external) {
    libraryPreview();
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
    rack.setLcdProfile(lcd::Profile::classic, mix);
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
