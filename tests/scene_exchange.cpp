#include "console/scenes.h"
#include "effects/effects.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace x32;
namespace fs=std::filesystem;
void check(bool condition,const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void nativeValues() {
    // Внешнее представление задаём отдельно от кодера. Симметричная ошибка
    // чтения и записи иначе прошла бы даже побайтовое сравнение двух сцен.
    const std::string body=
        "/config/amixenable OFF ON\n"
        "/ch/08/automix Y -4.5\n"
        "/config/talk/A -12.0 ON OFF %000000000000000001\n"
        "/config/talk/B -6.0 OFF ON %100000000000000000\n"
        "/config/routing/OUT AN17-20 A37-40 UOUT41-44 UIN29-32\n"
        "/outputs/main/16 3 <-EQ+M ON\n"
        "/config/chlink OFF OFF OFF OFF OFF OFF OFF OFF OFF OFF OFF OFF OFF OFF OFF OFF\n"
        "/ch/32/config \"Vocal R\" 74 CYi 48\n"
        "/ch/32/mix OFF -10 ON -100 OFF -oo\n"
        "/ch/32/mix/15 ON 10 +100 GRP 1\n"
        "/ch/32/grp %10000001 %000010\n"
        "/ch/32/dyn ON COMP RMS LOG -24.0 2.5 1 5.00 9 0.02 5 POST 3 65 ON\n"
        "/ch/32/eq/4 HShv 20k00 -15.00 0.3\n"
        "/headamp/015 +45.5 ON\n";
    auto imported=importScn("#4.0# \"Vocal\" \"Encore\" %000000010 1\n"+body);
    auto verify=[](const Scene& scene) {
        const auto& m=scene.mix->mixer;
        const auto& ch=m.channels[31];
        check(!m.automix.enabled[0] && m.automix.enabled[1] && m.automix.group[7]==2 &&
              m.automix.weight[7]==-9,"Automix scene nodes preserve physical channels and half-dB weights");
        check(m.talkDim[0] && !m.talkLatch[0] && !m.talkDim[1] && m.talkLatch[1],"Talkback DIM/LATCH wire order");
        check(m.talkDest[0] && m.talkDestB[17],"Talkback destination bits");
        check(m.xlrBanks==std::array<Bank,4>{Bank::local17,Bank::aesA33,Bank::userOut41,Bank::userIn25},"XLR banks");
        check(m.outputs[15].signal==3 && m.outputs[15].position()==3 && m.outputs[15].invert,"output source/tap/polarity");
        check(scene.name=="Vocal" && scene.notes=="Encore" && scene.safes==(1<<talkSafe),"scene header and safes");
        check(scene.mix->strips[31].name=="Vocal R" && scene.mix->strips[31].icon==73 && m.sourceSlot[31]==48,"channel config");
        check(scene.mix->strips[31].color==14,"inverted cyan strip color");
        check(!ch.level.on && ch.pan==-50 && ch.monoLevel.step()==0 && ch.sends[14].pan==50 && ch.sends[14].panFollow &&
              ch.sends[14].level.fader.step()==Fader::maxStep && ch.taps[7]==Tap::subgroup,"mix, send 15 and pan");
        check(ch.dcaMask==129 && ch.processing.muteMask==2,"DCA and mute groups");
        const auto& p=ch.processing;
        check(p.compressor && p.rms && p.compThreshold==-240 && p.ratio==4 && p.makeup==10 &&
              p.dynKey.source==3 && p.wetSteps==13 && p.autoTime,"dynamics parameters");
        check(p.bands[3].type==4 && p.bands[3].frequency==200 && p.bands[3].gain==-60 && p.bands[3].width==71,"EQ units");
        check(m.headAmp[15]==455 && m.phantom[15],"physical preamp");
    };
    verify(imported);
    auto mix=std::make_shared<SceneMix>(*imported.mix);
    mix->originalScn.reset();
    imported.mix=mix;
    auto generated=exportScn(imported);
    check(generated.find(" ON OFF %000000000000000001\n")!=generated.npos,"independent Talkback export");
    verify(importScn(generated));
    mix->mixer.channels[31].processing.ratio=3;
    check(exportScn(imported).find(" RMS LOG -24 2.0 1 ")!=std::string::npos,"X32-Edit Ratio enum spelling");
}

void insertOwnership() {
    Mixer live;
    ConsoleSetup setup;
    Show show;
    auto scene=std::make_shared<SceneMix>();
    show.slots[0].mix=scene;
    live.assignInsert(stereoStrip,15);
    scene->mixer.assignInsert(0,16);
    scene->mixer.assignInsert(2,17);
    show.channels[stereoStrip/16]=1<<(stereoStrip%16);
    show.recall(0,live,setup);
    check(live.insertSide(stereoStrip,true)==16 && !live.insertSide(0) && live.insertSide(2)==17,
          "safe Main LR owns both FX8 sides without reserving AUX1");

    live.assignInsert(3,22);
    check(writeMixNode("ch/05/insert","ON PRE AUX6",live,setup) &&
          live.insertSide(4)==22 && !live.insertSide(3),"live insert node transfers AUX6 ownership");
    check(!writeMixNode("ch/05/insert","ON PRE AUX7",live,setup) && live.insertSide(4)==22,
          "invalid AUX selection preserves the assignment");
    live.assignInsert(4,23);
    live.assignInsert(4,-1);
    check(live.insertSide(4)==22,"out-of-range slot preserves the assignment");

    live.assignInsert(0,15);
    live.assignInsert(1,17);
    live.assignInsert(3,16);
    live.setLinked(0,true);
    check(live.insertSide(1)==16 && !live.insertSide(3),"link reserves the second FX side");
    live.assignInsert(4,17);
    live.setLinked(0,false);
    check(!live.insertSide(1) && live.insertSide(4)==17,"unlink preserves the active AUX owner");
}

void recallLinkedInsert() {
    Mixer live;
    ConsoleSetup setup;
    Show show;
    auto scene=std::make_shared<SceneMix>();
    show.slots[0].mix=scene;
    show.channels[5]=1<<(effectRackSlots-1); // FX8 Safe
    const int fx8R=firstAuxInsertSlot-1, fx8L=fx8R-1;
    scene->mixer.setLinked(0,true);
    scene->mixer.setLinked(4,true);
    live.assignInsert(0,fx8L);
    live.assignInsert(2,fx8R);
    show.recall(0,live,setup);
    check(!live.linked(0) && live.insertSide(0)==fx8L && !live.insertSide(1) &&
          live.insertSide(2)==fx8R && live.linked(4),"recall preserves both safe FX8 owners");

    live.assignInsert(2,0);
    show.recall(0,live,setup);
    check(live.linked(0) && live.insertSide(0)==fx8L && live.insertSide(1)==fx8R,
          "recall links the pair when the other FX8 side is free");

    live.setLinked(0,false);
    live.assignInsert(0,0);
    live.assignInsert(1,fx8R);
    show.recall(0,live,setup);
    check(!live.linked(0) && live.insertSide(1)==fx8R,"recall keeps the right channel's safe insert");
}

void fadersAndEffects() {
    auto mix=std::make_shared<SceneMix>();
    Scene captured;
    captured.mix=mix;
    mix->mixer.links.fill(false);
    for (int page=0;page<=Fader::maxStep/(32*16);++page) {
        for (int ch=0;ch<32;++ch) for (int send=0;send<16;++send)
            mix->mixer.channels[ch].sends[send].level.fader.setStep(page*512+ch*16+send);
        auto round=importScn(exportScn(captured));
        for (int ch=0;ch<32;++ch) for (int send=0;send<16;++send)
            check(round.mix->mixer.channels[ch].sends[send].level.fader.step()==
                  mix->mixer.channels[ch].sends[send].level.fader.step(),"fader dB/step conversion");
    }
    for (int type=0;type<int(std::size(effectTypes));++type) {
        int slot=effectTypes[type].insertSlot ? 7 : 0;
        auto& fx=mix->mixer.effects[slot];
        selectEffect(fx,type);
        const auto& controls=effectControls(type);
        for (size_t i=0;i<controls.size();++i)
            changeEffectParameter(fx,int(i),controls[i].physical(float(1+(i+type)%7)/8));
        auto round=importScn(exportScn(captured));
        const auto& got=round.mix->mixer.effects[slot];
        check(got.type==type && got.values==fx.values && got.parameters==fx.parameters,
              std::string("FX scene parameters: ")+effectTypes[type].code);
    }
}
std::string captureAgain(Scene scene) {
    auto mix=std::make_shared<SceneMix>(*scene.mix);
    mix->originalScn.reset();
    scene.mix=mix;
    return exportScn(scene);
}
void checkExternalScene(const Scene& scene) {
    auto exported=exportScn(scene);
    const auto& original=*scene.mix->originalScn;
    check(exported.substr(exported.find('\n'))==original.substr(original.find('\n')),
          "external scene body, including unmodeled nodes");
    auto fresh=captureAgain(scene);
    auto again=captureAgain(importScn(fresh));
    if (fresh!=again) {
        auto diff=std::mismatch(fresh.begin(),fresh.end(),again.begin(),again.end());
        auto line=fresh.rfind('\n',diff.first-fresh.begin())+1;
        throw std::runtime_error(scene.name+" lost a parameter after capture: "+fresh.substr(line,fresh.find('\n',line)-line));
    }
}
}

int main(int argc,char** argv) {
    try {
        nativeValues();
        insertOwnership();
        recallLinkedInsert();
        fadersAndEffects();
        for (int i=1;i<argc;++i) {
            fs::path file=argv[i];
            if (file.extension()==".shw") {
                auto show=importShw(file);
                for (const auto& scene:show.slots) if (scene.mix) checkExternalScene(scene);
            } else checkExternalScene(importScn(readSceneFile(file)));
        }
    }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
