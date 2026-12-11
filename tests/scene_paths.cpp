#include "remote/osc.h"
#include "ui/rack.h"
#include "ui/rack_layout.h"
#include "app/show_store.h"
#include <cstring>
#include <set>
#include <sstream>
#include <stdexcept>

namespace {
using namespace x32;
namespace fs = std::filesystem;

void check(bool ok,const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}
std::string field(std::string value) {
    value.resize((value.size()+4)&~size_t(3),'\0');
    return value;
}
std::string word(int value) {
    auto net=htonl(value);
    return std::string(reinterpret_cast<const char*>(&net),4);
}

struct Console {
    Rack rack;
    Mixer mix;
    void press(int key) {
        const auto& knob=rackart::controls[key];
        rack.press(knob.x,knob.y,mix);
        rack.release(knob.x,knob.y,mix);
    }
    void turn(int key,int steps) {
        const auto& knob=rackart::controls[key];
        rack.turn(knob.x,knob.y,steps,mix);
    }
    void file(Rack::SceneFile action,const fs::path& path) {
        check(rack.takeSceneFile()==action,"LCD file action");
        rack.sceneFile(action,path,mix);
    }
};

struct Peer {
    Console& console;
    HWND window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    Osc server;
    SOCKET client=INVALID_SOCKET;
    explicit Peer(Console& c):console(c) {
        check(window && server.open(window,WM_APP+12,&c.rack,0),"open OSC server");
        client=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        sockaddr_in to{};
        to.sin_family=AF_INET;
        to.sin_port=htons(server.port());
        to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        check(client!=INVALID_SOCKET && connect(client,reinterpret_cast<sockaddr*>(&to),sizeof(to))==0,"connect UDP client");
    }
    ~Peer() {
        closesocket(client);
        server.close();
        DestroyWindow(window);
    }
    std::string exchange(const std::string& packet) {
        check(send(client,packet.data(),int(packet.size()),0)==int(packet.size()),"send OSC");
        return receive();
    }
    std::string receive() {
        auto until=GetTickCount64()+1000;
        do {
            server.poll(console.mix,console.rack.consoleSetup());
            fd_set ready;
            FD_ZERO(&ready); FD_SET(client,&ready);
            timeval interval{0,1000};
            if (select(0,&ready,nullptr,nullptr,&interval)==1) {
                char reply[8192];
                int n=recv(client,reply,sizeof(reply),0);
                check(n>0,"receive OSC");
                return std::string(reply,n);
            }
        } while (GetTickCount64()<until);
        throw std::runtime_error("OSC reply timeout");
    }
    void scene(const char* verb,const char* tags,int slot,const std::string& args={}) {
        auto packet=field(verb)+field(tags)+field("scene")+word(slot)+args;
        check(exchange(packet)==field(verb)+field(",si")+field("scene")+word(1),verb);
    }
};
struct Folder {
    fs::path path=fs::temp_directory_path()/("x32-scene-paths-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    Folder() { check(fs::create_directory(path),"create temporary show folder"); }
    ~Folder() { std::error_code ec; fs::remove_all(path,ec); }
};
}

void scenePaths() {
    using namespace rackart;
    using File=Rack::SceneFile;
    Folder temp;
    auto local=std::make_unique<Console>(), remote=std::make_unique<Console>();
    Peer udp(*remote);
    Show original;
    auto& old=original.slots[0];
    old.mix=std::make_shared<SceneMix>();
    old.midi={SceneMidi::controller,3,18,91};
    old.skip=1;
    old.name="Opening";
    old.notes="old notes";
    for (auto c:{local.get(),remote.get()}) {
        c->rack.setLcdProfile(lcd::Profile::classic, c->mix);
        c->rack.restoreShow(original,false);
    }

    Scene source;
    source.name="Opening";
    source.notes="Sound check";
    source.safes=1<<talkSafe;
    auto mix=std::make_shared<SceneMix>();
    mix->strips[31].name="Guest";
    mix->mixer.headAmp[15]=455;
    mix->mixer.level(31).fader.setStep(411);
    mix->mixer.channels[31].processing.eq=true;
    mix->mixer.fxFeed[0]=6;
    mix->mixer.setLinked(0,true);
    mix->mixer.level(0).fader.setStep(618);
    mix->mixer.channel(0).processing.eq=true;
    mix->mixer.setLinked(busStrip,true);
    mix->mixer.send(0,0).level.fader.setStep(501);
    mix->mixer.setSidePan(fxStrip,-21);
    mix->mixer.setSidePan(fxStrip+1,36);
    source.mix=mix;
    const auto input=temp.path/"input.scn";
    const auto bytes=exportScn(source);
    writeSceneFile(input,bytes);
    local->press(scenesKey); local->press(utilityKey);
    local->press(enc4); local->press(pageRight);
    local->file(File::loadScene,input);
    check(local->rack.scenes().slots[0].skip && local->rack.scenes().slots[0].midi.messages()==old.midi.messages(),
          "LCD .scn import discarded the cue's Skip or MIDI");
    check(local->mix.level(31).fader.step()!=411,"LCD import recalled the slot without Go");

    // Редактор передаёт тело файла по узлам, затем сохраняет текущий микс в слот.
    std::istringstream lines(bytes);
    std::string line;
    std::getline(lines,line);
    while (std::getline(lines,line)) {
        if (line.empty()) continue;
        auto packet=field("/")+field(",s")+field(line.substr(1)+"\n");
        check(udp.exchange(packet)==packet,"upload "+line);
    }
    udp.scene("/save",",siss",0,field(source.name)+field(source.notes));
    auto safe=field("/-show/showfile/scene/000/safes")+field(",i")+word(2);
    check(udp.exchange(safe)==safe,"OSC scene safe mask");
    const auto exported=temp.path/"lcd.scn";
    local->press(enc5); local->file(File::saveScene,exported);
    check(readSceneFile(exported)==bytes && exportScn(remote->rack.scenes().slots[0])==bytes,
          "LCD file and OSC node upload produced different .scn files");
    // Собираем тело экспорта только из ответов сервера на /node.
    lines.clear(); lines.seekg(0);
    std::getline(lines,line);
    while (std::getline(lines,line)) {
        if (line.empty()) continue;
        auto path=line.substr(1,line.find(' ')-1);
        check(udp.exchange(field("/node")+field(",s")+field(path))==field("node")+field(",s")+field(line+"\n"),
              "UDP node readback differs from LCD .scn: "+path);
    }

    local->press(utilityKey);
    for (auto c:{local.get(),remote.get()}) c->mix.level(31).fader.setStep(71);
    local->press(enc1); local->press(pageRight);
    udp.scene("/load",",siii",0,word(0)+word(0));
    check(local->mix.level(31).fader.step()==411, "LCD Go recalls CH32");
    check(remote->mix.level(31).fader.step()==411, "OSC /load recalls CH32");
    check(mixNodeLines(local->mix,local->rack.consoleSetup())==mixNodeLines(remote->mix,remote->rack.consoleSetup()),
          "LCD Go and OSC /load recall different mix nodes");
    check(local->rack.takeSceneMidi()==old.midi.messages(), "LCD Go sends scene MIDI");
    check(remote->rack.takeSceneMidi()==old.midi.messages(), "OSC /load sends scene MIDI");
    local->rack.select(31,local->mix);
    local->turn(channelLevel,3);
    auto& fader=local->mix.level(31).fader;
    check(fader.step()==426,"panel fader movement");
    auto value=fader.normalized();
    uint32_t bits;
    std::memcpy(&bits,&value,sizeof(bits));
    auto knob=field("/ch/32/mix/fader")+field(",f")+word(bits);
    check(udp.exchange(knob)==knob && remote->mix.level(31).fader.step()==426,"UDP fader movement");
    local->press(enc5);
    const auto live=temp.path/"live.scn";
    local->file(File::saveLive,live);
    local->press(enc4); local->press(enc6);
    udp.scene("/save",",sis",0,field(source.name));
    check(remote->rack.scenes().slots[0].notes==source.notes,"OSC /save omitted notes");
    check(readSceneFile(live)==exportScn(remote->rack.scenes().slots[0]),"LCD live export and OSC /save differ");

    local->press(utilityKey);
    local->press(enc2); local->turn(enc1,99); local->press(enc3);
    udp.scene("/copy",",sii",0,word(99));
    local->press(enc1); local->press(enc4); local->press(enc6); // удалить последнюю букву имени
    udp.scene("/rename",",sis",99,field("Openin"));
    check(local->rack.scenes().slots[99].name=="Openin" && local->rack.scenes().slots[99].notes==source.notes,
          "LCD rename or clipboard");
    check(showIndex(local->rack.scenes())==showIndex(remote->rack.scenes()),"LCD and OSC show indexes differ");
    const auto& lcdMix=*local->rack.scenes().slots[0].mix;
    const auto& udpMix=*remote->rack.scenes().slots[0].mix;
    check(mixRemainder(lcdMix,udpMix).empty(),"LCD and UDP saved different channel settings, including linked sides");

    const auto portable=temp.path/"Export.shw";
    local->turn(enc6,1); local->press(enc6); local->file(File::saveShow,portable);
    const auto manifest=readSceneFile(portable);
    std::istringstream index(manifest);
    std::getline(index,line);
    std::set<std::string> dump;
    while (std::getline(index,line)) {
        dump.insert(field("node")+field(",s")+field("/-show/showfile/"+line+"\n"));
    }
    auto packet=udp.exchange(field("/showdump"));
    while (true) {
        check(dump.erase(packet)==1,"UDP show dump differs from LCD .shw");
        if (dump.empty()) break;
        packet=udp.receive();
    }
    for (auto c:{local.get(),remote.get()}) {
        auto folder=temp.path/(c==local.get() ? "lcd" : "udp");
        const auto native=folder/"Show.shw";
        ShowStore store(folder);
        store.open();
        store.save(c->rack.scenes());
        check(readSceneFile(native)==manifest,"working and exported show indexes differ");
        auto reopened=ShowStore(folder).open();
        check(reopened.current==0 && showIndex(reopened)==showIndex(c->rack.scenes()),"working show after restart");
        for (int i:{0,99}) {
            auto scn=readSceneFile(showScenePath(portable,i));
            check(readSceneFile(showScenePath(native,i))==scn && exportScn(reopened.slots[i])==scn &&
                  mixRemainder(*c->rack.scenes().slots[i].mix,*reopened.slots[i].mix).empty(),
                  "working scene differs after restart");
        }
        c->rack.restoreShow(std::move(reopened),true);
    }
    local->turn(enc6,-1); local->press(enc6); local->press(pageRight); local->file(File::loadShow,portable);
    check(local->rack.scenes().current==-1 && showIndex(local->rack.scenes())==showIndex(remote->rack.scenes()) &&
          exportScn(local->rack.scenes().slots[99])==exportScn(remote->rack.scenes().slots[99]),
          "portable show import and working folder restore differ");
    for (auto c:{local.get(),remote.get()}) {
        c->rack.goScene(99,c->mix);
        c->mix.setLinked(0,false);
        c->mix.setLinked(busStrip,false);
        check(c->mix.level(1).fader.step()==618 && c->mix.channel(1).processing.eq &&
              c->mix.send(1,1).level.fader.step()==501,"right channel and send after Unlink");
    }
    udp.scene("/save",",siss",99,field("Openin")+field(""));
    check(remote->rack.scenes().slots[99].notes.empty(),"explicit empty OSC notes must clear the field");
    // Independent client edits the last cue and saves a scoped CH1 mute snippet.
    auto parameter=[&](std::string path,int value) {
        auto packet=field(path)+field(",i")+word(value);
        check(udp.exchange(packet)==packet && udp.exchange(field(path))==packet,path);
    };
    parameter("/-show/showfile/cue/499/numb",Cue::maxNumber);
    parameter("/-show/showfile/cue/499/scene",0);
    parameter("/-show/showfile/cue/499/bit",99);
    parameter("/-show/showfile/snippet/099/eventtyp",1<<scopeMute);
    parameter("/-show/showfile/snippet/099/channels",1);
    remote->mix.level(0).on=false;
    check(udp.exchange(field("/save")+field(",sis")+field("snippet")+word(99)+field("Mute one"))==
          field("/save")+field(",si")+field("snippet")+word(1),"OSC save snippet");
    remote->mix.level(0).on=true;
    remote->mix.level(0).fader.setStep(100);
    check(udp.exchange(field("/load")+field(",si")+field("snippet")+word(99))==
          field("/load")+field(",si")+field("snippet")+word(1) && !remote->mix.level(0).on &&
          remote->mix.level(0).fader.step()==100,"OSC partial snippet recall");
}
