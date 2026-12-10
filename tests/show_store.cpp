#include "app/show_store.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace x32;
namespace {
void check(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}
struct Fixture {
    fs::path root=fs::temp_directory_path()/("x32-show-store-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    Fixture() { if (!fs::create_directory(root)) throw std::runtime_error("temp directory"); }
    ~Fixture() { std::error_code ec; fs::remove_all(root,ec); }
};

void exchangeShow() {
    Fixture fixture;
    const auto index=fixture.root/"Tour.shw";
    Show source;
    source.name="Tour";
    source.slots[99]=importScn("#4.0# \"Encore\" \"second set\" %000000010 1\n/ch/32/eq ON\n/custom/node 42\n");
    source.slots[99].midi={SceneMidi::program,15,127,0};
    source.slots[99].skip=1;
    source.channels[5]=128;
    source.parameters[1]=65535;
    exportShw(index,source);
    auto imported=importShw(index);
    check(showIndex(imported)==showIndex(source) && exportScn(imported.slots[99])==exportScn(source.slots[99]) &&
          fs::exists(fixture.root/"Tour.099.scn") && !fs::exists(fixture.root/"Tour.000.scn"),"sparse portable Show");
    const auto editor=fixture.root/"Xshow"/"showfile.shw";
    fs::create_directory(editor.parent_path());
    exportShw(editor,source);
    const auto editorIndex=readSceneFile(editor);
    check(editorIndex.rfind("showfile/show ",0)==0 &&
          editorIndex.find("showfile/cue/499 0 \"\" 0 -1 -1 0 1 0 0\n")!=editorIndex.npos &&
          editorIndex.find("showfile/snippet/099 \"\" 0 0 0 0 0\n")!=editorIndex.npos &&
          fs::exists(editor.parent_path()/"scene.099") && showIndex(importShw(editor))==showIndex(source),"X32-Edit Xshow layout");
    auto header=readSceneFile(index);
    writeSceneFile(index,header+"cue/499 105 \"Repeat\" 0 99 -1 0 1 0 0\n");
    auto repeated=importShw(index);
    check(repeated.cue(499)->scene==99 && repeated.cue(499)->number==105 &&
          repeated.cue(99)->scene==99,"independent cue at last position");
    for (const char* record : {"cue/500 100 \"Outside\" 0 99 -1 0 1 0 0",
                               "cue/099 100 \"Duplicate\" 0 99 -1 0 1 0 0",
                               "snippet/000 \"Missing payload\" 1 1 0 0 1"}) {
        writeSceneFile(index,header+record+"\n");
        bool rejected=false;
        try { importShw(index); } catch (const std::runtime_error&) { rejected=true; }
        check(rejected,"bad index or missing snippet must reject the import");
    }
}

void compare(const Show& expected,const Show& actual) {
    check(actual.name==expected.name && actual.current==expected.current && actual.midiSafe==expected.midiSafe &&
          actual.channels==expected.channels && actual.parameters==expected.parameters,"show settings");
    for (size_t i=0;i<actual.slots.size();++i) {
        const auto& got=actual.slots[i];
        const auto& want=expected.slots[i];
        check(got.name==want.name && got.notes==want.notes && got.skip==want.skip && got.safes==want.safes &&
              got.midi.type==want.midi.type && got.midi.channel==want.midi.channel &&
              got.midi.number==want.midi.number && got.midi.value==want.midi.value,"slot settings");
        check(bool(got.mix)==bool(want.mix),"slot occupancy");
        if (!got.mix) continue;
        check(got.mix->missingLinks==want.mix->missingLinks &&
              mixRemainder(*want.mix,*got.mix).empty(),"scene mix and partial links");
        if (want.mix->originalScn) check(exportScn(got)==exportScn(want),"imported scene nodes");
    }
}

void workingShow() {
    Fixture f;
    auto folder=f.root/"Current", index=folder/"Show.shw";
    ShowStore first(folder);
    auto original=first.open();
    compare(Show{},original);
    check(fs::exists(index) && fs::exists(folder/"Rack.state"),"new working folder");
    original.name="Концерт";
    original.current=42;
    original.midiSafe=1;
    original.parameters[0]=77;
    original.channels[3]=0x1234;
    auto mix=std::make_shared<SceneMix>();
    mix->busPreset=3;
    mix->mixer.monitorLevel.setStep(327);
    mix->mixer.channels[3].solo=true;
    auto& s=original.slots[42];
    s.mix=mix;
    s.name="Песня";
    s.notes=std::string(64,'"');
    s.midi={1,4,91,67};
    s.skip=1;
    s.safes=211;
    original.slots[99].midi={2,12,99,1};
    original.slots[99].safes=31;
    original.slots[0]=importScn("#4.0# \"Foreign\" \"\" %000000000 1\n/ch/01/eq ON\n/unmodeled/param 19\n");
    first.save(original);
    ShowStore second(folder);
    auto loaded=second.open();
    compare(original,loaded);
    auto live = std::make_unique<Mixer>();
    ConsoleSetup setup;
    for (int safes : {0, (1 << configSafe) | (1 << talkSafe)}) {
        loaded.slots[42].safes = safes;
        live->monitorLevel.setStep(192);
        live->talkLevel.setStep(613);
        live->monitorGain.setStep(294);
        live->talkTrim[0].setStep(529);
        loaded.recall(42, *live, setup);
        check(live->monitorLevel.step() == 192 && live->talkLevel.step() == 613,
              "scene recall preserves physical knobs regardless of safes");
        check(live->monitorGain.step() == (safes ? 294 : mix->mixer.monitorGain.step()) &&
              live->talkTrim[0].step() == (safes ? 529 : mix->mixer.talkTrim[0].step()),
              "scene safes govern digital monitor gain and talk trim");
    }
    loaded.slots[42].safes = s.safes;
    check(importShw(index).slots[42].notes==original.slots[42].notes &&
          readSceneFile(index)=="#4.0#\n"+showIndex(original),"portable native files");
    auto exported=f.root/"Tour.shw";
    exportShw(exported,loaded);
    check(readSceneFile(showScenePath(exported,42))==readSceneFile(showScenePath(index,42)) &&
          importShw(exported).slots[42].notes==original.slots[42].notes,"long escaped notes survive portable show export");
    auto file=showScenePath(index,42);
    auto stamp=fs::last_write_time(file);
    loaded.current=0;
    second.save(loaded);
    check(fs::last_write_time(file)==stamp,"cue change does not rewrite scene");
    bool conflict=false;
    try { first.save(original); } catch (const std::exception&) { conflict=true; }
    check(conflict,"stale writer cannot overwrite a newer show");
    loaded.slots[42]={};
    second.save(loaded);
    check(!fs::exists(file),"deleted slot removes its file");
    // Имитируем завершение процесса перед установкой индекса и служебного состояния.
    auto journal=folder/".commit";
    fs::create_directory(journal);
    fs::rename(index,journal/index.filename());
    fs::rename(folder/"Rack.state",journal/"Rack.state");
    ShowStore recovered(folder);
    auto after=recovered.open();
    check(after.current==0 && !after.slots[42].mix && !fs::exists(journal),"resume committed save before loading");
    fs::remove(showScenePath(index,0));
    bool rejected=false;
    try { ShowStore broken(folder); broken.open(); } catch (const std::exception&) { rejected=true; }
    check(rejected && !fs::exists(showScenePath(index,0)),
          "damaged working folder must be rejected");
}
void exchangeExisting(const fs::path& original) {
    Fixture fixture;
    auto input=fixture.root/"input";
    fs::create_directory(input);
    fs::copy_file(original,input/original.filename());
    for (const auto& entry:fs::directory_iterator(original.parent_path())) {
        const auto& file=entry.path();
        auto ext=file.extension().string();
        bool editorSlot=file.stem()=="scene" && ext.size()==4 && ext.find_first_not_of("0123456789",1)==ext.npos;
        if (entry.is_regular_file() && (editorSlot || ext==".scn")) fs::copy_file(file,input/file.filename());
    }
    auto source=importShw(input/original.filename());
    auto editor=fixture.root/"Xshow"/"showfile.shw";
    fs::create_directory(editor.parent_path());
    for (const auto& dest:{fixture.root/"Export.shw",editor}) {
        exportShw(dest,source);
        compare(source,importShw(dest));
    }
}
}
int main(int argc,char** argv) {
    try {
        exchangeShow();
        workingShow();
        if (argc==2) exchangeExisting(fs::absolute(argv[1]));
    }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
