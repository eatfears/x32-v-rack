#include "ui/rack.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using namespace x32;
namespace fs=std::filesystem;
void check(bool value,const char* why) {
    if (!value) throw std::runtime_error(why);
}
struct Folder {
    fs::path path=fs::temp_directory_path()/("x32-scene-names-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    Folder() { fs::create_directory(path); }
    ~Folder() { std::error_code ec; fs::remove_all(path,ec); }
};
void names() {
    Folder folder;
    auto rack=std::make_unique<Rack>();
    auto mixer=std::make_unique<Mixer>();
    rack->setLcdProfile(lcd::Profile::classic,*mixer);
    const auto input=folder.path/"dark_illusion.scn";
    const std::string unnamed="#4.0# \"\" \"Keep notes\" %000000010 1\n/ch/01/mix ON -10 ON 0 OFF -oo\n/custom/node 42\n";
    writeSceneFile(input,unnamed);
    rack->sceneFile(Rack::SceneFile::loadScene,input,*mixer);
    const auto imported=rack->scenes().slots[0];
    check(imported.name=="dark_illusion" && imported.notes=="Keep notes" && imported.safes==(1<<talkSafe),
          "file name fallback preserves metadata");
    check(*imported.mix->originalScn==unnamed,"fallback preserves original nodes");
    const auto output=folder.path/"different.scn";
    rack->sceneFile(Rack::SceneFile::saveScene,output,*mixer);
    check(readScn(output).name=="dark_illusion","export preserves an existing scene name");

    Show show;
    show.slots[0]=imported;
    show.slots[0].name="Active";
    show.slots[2]=imported;
    show.slots[2].name="Selected";
    show.current=0;
    rack->restoreShow(show,true);
    rack->selectScene(2);
    check(rack->sceneFileName(Rack::SceneFile::saveScene)==L"Selected.scn","export suggests selected scene name");
    check(rack->sceneFileName(Rack::SceneFile::saveLive)==L"Active.scn","live export suggests active scene name");
    rack->renameScene(2,"Bad/name:* .","");
    check(rack->sceneFileName(Rack::SceneFile::saveScene)==L"Bad_name__.scn","export sanitizes file name");
    rack->renameScene(2,"CON","");
    check(rack->sceneFileName(Rack::SceneFile::saveScene)==L"_CON.scn","export escapes reserved file names");
    mixer->level(0).fader.setStep(411);
    rack->sceneFile(Rack::SceneFile::saveLive,output,*mixer);
    const auto live=readScn(output);
    check(live.name=="Active" && live.notes=="Keep notes" && live.mix->mixer.level(0).fader.step()==411,
          "live export uses active metadata and the current mixer");

    rack->restoreShow(Show{},false);
    rack->sceneFile(Rack::SceneFile::saveLive,output,*mixer);
    check(importScn(readSceneFile(output)).name=="different","live export without an active scene uses file name");
    check(rack->scenes().slots[0].name.empty(),"export does not rename show slots");

    auto unicode=folder.path/fs::u8path(std::string(31,'a')+u8"Я.scn");
    writeSceneFile(unicode,unnamed);
    check(readScn(unicode).name==std::string(31,'a'),"fallback truncation preserves UTF-8 boundaries");
    unicode=folder.path/fs::u8path(u8"Концерт.scn");
    writeSceneFile(unicode,unnamed);
    auto scene=readScn(unicode);
    check(scene.name==u8"Концерт","UTF-8 file name fallback");
    rack->storeScene(0,scene.name,scene.notes,*mixer);
    check(rack->sceneFileName(Rack::SceneFile::saveScene)==L"Концерт.scn","export preserves Unicode file names");
    auto press=[&](int key) {
        const auto& c=rackart::controls[key];
        rack->press(c.x,c.y,*mixer);
        rack->release(c.x,c.y,*mixer);
    };
    press(rackart::scenesKey);
    press(rackart::utilityKey);
    press(rackart::enc1);
    press(rackart::enc4);
    press(rackart::enc6);
    check(rack->scenes().slots[0].name==u8"Концер","scene editor deletes a complete UTF-8 character");

    auto turn=[&](int key,int steps) {
        const auto& c=rackart::controls[key];
        rack->turn(c.x,c.y,steps,*mixer);
    };
    turn(rackart::enc4,2);
    check(rack->sceneSelection()==2,"Import encoder selects its destination slot");
    press(rackart::enc4);
    check(rack->takeSceneFile()==Rack::SceneFile::loadScene,"Import press requests the selected empty slot");
    rack->sceneFile(Rack::SceneFile::loadScene,input,*mixer);
    check(rack->scenes().slots[2].name=="dark_illusion","Import writes the slot selected by its encoder");
    turn(rackart::enc5,-2);
    check(rack->sceneSelection()==0,"Export encoder selects its source slot");
    press(rackart::enc5);
    check(rack->takeSceneFile()==Rack::SceneFile::saveScene,"Export press requests the selected scene");
    rack->sceneFile(Rack::SceneFile::saveScene,output,*mixer);
    check(readScn(output).name==u8"Концер","Export reads the slot selected by its encoder");
    turn(rackart::enc4,200);
    check(rack->sceneSelection()==99,"Import selection stops at the last slot");
    turn(rackart::enc5,-200);
    check(rack->sceneSelection()==0,"Export selection stops at the first slot");

    show.slots[0]=importScn(unnamed);
    const auto manifest=folder.path/"Tour.shw";
    exportShw(manifest,show);
    check(importShw(manifest).slots[0].name.empty(),"show index names remain authoritative");
}
}
int main(int argc,char** argv) {
    try {
        names();
        for (int i=1;i<argc;++i) {
            auto scene=x32::readScn(std::filesystem::u8path(argv[i]));
            check(!scene.name.empty(),"external scene has a name after file import");
            check(x32::importScn(x32::exportScn(scene)).name==scene.name,"external scene name round trip");
        }
    }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
