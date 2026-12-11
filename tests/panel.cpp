#include "remote/osc.h"
#include "ui/rack.h"
#include "app/usb_transport.h"
#include "console/console_clock.h"
#include "effects/effects.h"
#include "ui/rack_layout.h"
#include "app/settings.h"
#include "app/show_store.h"
#include "signal/meter_ballistics.h"
#include "lcd/rta_413.h"
#include "math_constants.h"
#include "sample_rate.h"
#include <iostream>
#include <fstream>
#include <set>
#include <sstream>
#include <cmath>
#include <stdexcept>

void libraryControls(const char* external);
void scenePaths();
void metersPanel(const char* output);
void routingPanel(const char* output);
namespace {
void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void click(Rack& rack, int x, int y, x32::Mixer& mixer) {
    rack.press(x, y, mixer);
    rack.release(x, y, mixer);
}
void setupControls() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer mix;
    rack.setLcdProfile(lcd::Profile::classic, mix);
    auto press = [&](ControlId k) { click(rack, controls[k].x, controls[k].y, mix); };
    auto turn = [&](ControlId k,int step) { rack.turn(controls[k].x, controls[k].y, step, mix); };
    auto shutdown = [&] {
        const auto& knob = controls[enc5];
        rack.press(knob.x, knob.y, mix);
        return rack.release(knob.x, knob.y, mix).saveBeforeShutdown;
    };
    press(setupKey);
    auto brightness = rack.view().setup.display[1];
    require(shutdown() && rack.ready(), "safe shutdown requests a save with the power still on");
    turn(enc5, -1); press(pageRight); press(muteGroupKey);
    require(!shutdown() && rack.view().tab == 0 && !rack.view().muteGroupsOpen &&
            rack.view().setup.display[1] == brightness, "shutdown screen captures panel controls");
    press(homeKey);
    require(rack.view().page == homeKey, "HOME resumes operation after safe shutdown");
    press(setupKey);
    require(shutdown(), "safe shutdown can be requested again");
    press(powerSwitch); press(powerSwitch);
    rack.advancePower(GetTickCount64() + 2000);
    press(pageRight);
    require(rack.ready() && rack.view().tab == 1, "power cycling clears the shutdown screen");
    press(setupKey); press(enc3);
    require(mix.lcr,"setup global controls panning");
    press(pageRight); press(enc1); press(pageLeft);
    require(mix.lcr && rack.view().tab==1,"cancel initialization without changing the mix");
    turn(enc2,1);
    require(mix.rate()==x32::sampleRate48k,"sample rate staged");
    press(enc2);
    require(mix.rate()==x32::sampleRate44k1 && decodeSettings(encodeSettings(Settings{mix})).mixer.rate()==x32::sampleRate44k1,
            "sample rate applies and survives restart");
    require(!rack.ready() && rack.advancePower(GetTickCount64()+2000) && rack.ready(),
            "changing the sample rate reboots the console");
    press(pageLeft); press(pageRight); press(enc2);
    require(mix.rate()==x32::sampleRate44k1 && rack.ready(),"confirming the current rate does not reboot");
    turn(enc2,-1); press(enc2);
    require(mix.rate()==x32::sampleRate48k,"return to 48 kHz");
    rack.advancePower(GetTickCount64()+2000);
    press(pageRight); press(enc1); turn(enc2,1); press(enc2);
    require(rack.view().setup.remote && rack.view().setup.protocol==1,"remote confirmation");
    require(rack.view().setup.dhcp==1,"DHCP is on by default");
    rack.consoleSetup().dhcp = 0;
    rack.consoleSetup().addresses[0] = {192,168,0,64};
    press(pageRight); turn(enc5,5);
    require(rack.view().setup.addresses[0][3]==64,"network address staged");
    press(enc6);
    require(rack.view().setup.addresses[0][3]==69 && rack.view().setup.dhcp==0,"network assign switches to static");
    press(pageRight); turn(enc4,2); press(enc4); press(enc5); turn(enc5,1); press(enc5); press(enc6);
    require(rack.view().setup.strips[0].name=="KickDrumB","strip snippet and character editor");
    rack.consoleSetup().strips[0].color=14;
    turn(enc2,1);
    require(rack.view().setup.strips[0].color==15,"changing the strip hue keeps the inverted variant");
    turn(enc3,100);
    require(rack.view().setup.strips[0].icon==73,"encoder reaches the smiley at the end of the icon list");
    press(pageRight); turn(enc1,1); press(layerDown); turn(enc3,3); press(enc3);
    require(mix.headAmp[13]==15 && mix.phantom[13] && mix.headAmp[9]==0,"lower row of local preamps");
    turn(enc1,3); turn(enc3,12); press(enc3);
    require(mix.headAmp[13]==15 && mix.phantom[13],"missing AES50 preamp cannot alter local input");
    press(pageRight); turn(enc2,2);
    require(mix.cardMode==0 && mix.lcr,"card choice staged");
    press(enc2);
    mix.record.banks[1]=Bank::card9;
    require(mix.cardMode==2 && mix.input(8)==silentSource,"32 in / 8 out limits returns from DAW");
    turn(enc2,1); press(enc2);
    require(mix.input(8)==cardSource+8,"8 in / 32 out restores returns without repatching");
    Inputs sources; sources.local[8]={0.5f};
    Connections cables;
    cables.channel[cardOut+8]=0;
    float out=1.f;
    renderPorts(cables,mix,sources,0,0,nullptr,&out,1,1);
    require(out==0,"8 in / 32 out limits sends to DAW");
    turn(enc2,-1); press(enc2);
    renderPorts(cables,mix,sources,0,0,nullptr,&out,1,1);
    require(out>0.49f,"card output returns after mode change");
    Settings saved;
    saved.view=rack.view();
    saved.mixer=mix;
    auto restored=decodeSettings(encodeSettings(saved));
    require(restored.mixer.cardMode==2 && restored.view.setup.strips[0].name=="KickDrumB" &&
            restored.view.setup.strips[0].icon==73 && restored.view.setup.strips[0].color==15 &&
            restored.view.setup.addresses[0][3]==69 && restored.view.setup.dhcp==0,
            "committed setup state survives restart");
    auto legacy = encodeSettings(saved);
    legacy.resize(legacy.rfind('\n')); // v34 library settings.
    legacy.resize(legacy.rfind('\n')); // v33 SETUP settings.
    legacy.resize(legacy.rfind('\n')); // v32 iQ settings.
    legacy.resize(legacy.rfind('\n')); // v31 meter settings.
    legacy.resize(legacy.rfind(' ', legacy.find_last_not_of(' ')) + 1); // PFL dim (v30).
    legacy.resize(legacy.rfind(' ', legacy.find_last_not_of(' ')) + 1); // LCD profile (v29).
    legacy.resize(legacy.rfind(' ', legacy.find_last_not_of(' ')) + 1);
    legacy.replace(0, legacy.find('\n'), "X32Rack 27");
    restored = decodeSettings(legacy);
    rack.restoreView(restored.view, restored.mixer);
    require(!rack.view().setup.dhcp && rack.view().setup.addresses == saved.view.setup.addresses,
            "restoring v27 keeps the static network configuration");
}
void shutdownPanel(lcd::Profile profile) {
    using namespace rackart;
    Rack rack;
    x32::Mixer mix;
    rack.setLcdProfile(profile, mix);
    auto press = [&](ControlId id) {
        const auto& c = controls[id];
        require(rack.press(c.x,c.y,mix), "panel control accepts a physical press");
        return rack.release(c.x,c.y,mix).saveBeforeShutdown;
    };
    press(setupKey);
    if (profile == lcd::Profile::v4_13) {
        require(!press(enc1), "selecting Shutdown opens confirmation");
        press(pageLeft);
        press(pageRight);
        require(!press(enc1), "encoder one cancels Shutdown");
        require(!press(enc1) && press(enc6), "encoder six confirms and requests a single save");
    } else {
        require(press(enc5), "Classic Safe Shutdown requests a save");
    }

    const auto brightness = rack.consoleSetup().display;
    const auto master = mix.master.fader.step();
    for (int id = enc1; id <= enc6; ++id) {
        const auto& c = controls[id];
        require(rack.interactive(c.x,c.y) && rack.rotaryAt(c.x,c.y) == id, "shutdown keeps encoder hit targets");
        rack.turn(c.x,c.y,-1,mix);
        require(!press(ControlId(id)), "pressing an encoder in Shutdown does not request another save");
        require(rack.press(c.x,c.y,mix) && rack.move(c.x,c.y-8,mix) && rack.draggingKnob(),
                "shutdown keeps the physical rotation gesture");
        rack.release(c.x,c.y-8,mix);
    }
    press(pageRight);
    press(layerDown);
    press(muteGroupKey);
    rack.turn(controls[mainLevel].x,controls[mainLevel].y,4,mix);
    const auto& talk = controls[talkKey];
    require(rack.press(talk.x,talk.y,mix) && !mix.talkActive, "talkback stays silent on mouse down");
    rack.release(talk.x,talk.y,mix);
    require(rack.view().tab == 0 && rack.view().layer == 0 && !rack.view().muteGroupsOpen &&
            rack.consoleSetup().display == brightness && mix.master.fader.step() == master,
            "panel gestures leave the shutdown state and mixer intact");

    Gdiplus::Bitmap frame(800,480);
    {
        Gdiplus::Graphics graphics(&frame);
        rack.screen(graphics,mix,x32::Connections{},{});
    }
    auto pixel = [&](int x, int y) {
        Gdiplus::Color color;
        require(frame.GetPixel(x,y,&color) == Gdiplus::Ok, "read shutdown LCD");
        return color.GetValue() & 0xffffffu;
    };
    const auto& colors = profile == lcd::Profile::v4_13 ? lcd::palette413 : lcd::classicPalette;
    require(pixel(400,300) == colors.shutdownFill && pixel(400,184) == colors.paper &&
            pixel(150,240) == colors.shutdownSymbol, "LCD shows the safe power-off message after confirmation");
    press(homeKey);
    press(pageRight);
    require(rack.view().page == homeKey && rack.view().tab == 1, "HOME resumes normal panel navigation");
}
void networkDhcp() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer mix;
    rack.setLcdProfile(lcd::Profile::classic, mix);
    auto press = [&](ControlId k) { click(rack, controls[k].x, controls[k].y, mix); };
    auto turn = [&](ControlId k, int step) { rack.turn(controls[k].x, controls[k].y, step, mix); };
    require(rack.view().setup.dhcp == 1, "DHCP is on by default");
    press(setupKey);
    press(pageRight); press(pageRight); press(pageRight);
    require(rack.view().tab == 3, "network tab");
    const decltype(rack.consoleSetup().addresses) unassigned{};
    require(rack.consoleSetup().addresses == unassigned, "no DHCP address at startup with the jack empty");
    rack.setEthernetCable(true);
    const auto automatic = rack.view().setup.addresses;
    require(automatic[0] == rack.consoleSetup().host.ip, "plugging the cable applies the host IPv4 configuration");
    rack.setEthernetCable(false);
    require(rack.consoleSetup().addresses == unassigned, "unplugging releases the automatic configuration");
    rack.setEthernetCable(true);
    turn(enc1, 3); turn(enc5, -12); press(enc6);
    require(rack.view().setup.dhcp == 1 && rack.view().setup.addresses == automatic,
            "DHCP locks octet editing and Assign");
    press(enc1);
    require(rack.view().setup.dhcp == 0, "pushing Select disables DHCP");
    turn(enc5, -255); turn(enc5, 42);
    require(rack.view().setup.addresses == automatic, "manual gateway edits wait for Assign");
    press(enc6);
    auto manual = automatic;
    manual[2][3] = 42;
    require(rack.view().setup.addresses == manual, "Assign changes the selected gateway octet");
    turn(enc5, 1); press(enc1);
    require(rack.view().setup.dhcp == 1 && rack.view().setup.addresses == automatic,
            "pushing Select restores automatic addresses");
    press(enc1); press(enc6);
    require(rack.view().setup.addresses == automatic, "mode change discards pending manual edits");
    press(enc1);
    Settings saved;
    saved.view = rack.view();
    saved.mixer = mix;
    require(decodeSettings(encodeSettings(saved)).view.setup.dhcp == 1, "DHCP choice survives restart");
}
void configInitialization() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer mix;
    rack.setLcdProfile(lcd::Profile::classic, mix);
    auto press = [&](ControlId k) { click(rack, controls[k].x, controls[k].y, mix); };
    auto turn = [&](ControlId k,int step) { rack.turn(controls[k].x, controls[k].y, step, mix); };
    Show show;
    show.name="Live";
    rack.restoreShow(show,false);
    auto bank=factoryLibrary();
    bank[0][99]=std::make_shared<Preset>(Preset{"Live channel"});
    rack.restoreLibrary(bank);
    mix.rateIndex=1;
    mix.cardMode=2;
    mix.headAmp[3]=75;
    press(setupKey); press(pageRight);
    turn(enc3,2);
    require(rack.view().setup.clockSource==2,"clock source takes effect on rotation");
    // У года достаточно хода в обе стороны для проверки с любым временем суток.
    for (int i=0;i<4;++i) press(enc4);
    SYSTEMTIME local{};
    GetLocalTime(&local);
    turn(enc4,local.wYear==2099 ? -1 : 1);
    int offset=rack.view().setup.clockOffsetMinutes;
    require(offset!=0,"encoder four edits the selected date field");
    Settings saved;
    saved.view=rack.view();
    auto bytes=encodeSettings(saved);
    require(decodeSettings(bytes).view.setup.clockOffsetMinutes==offset,"clock offset survives restart");
    saved.usbCable = true;
    saved.ethernetCable = true;
    saved.showAudioCables = false;
    auto detached = decodeSettings(encodeSettings(saved));
    require(detached.ethernetCable, "restore rear Ethernet cable");
    auto legacy = bytes;
    legacy.resize(legacy.rfind('\n')); // v34 library settings.
    legacy.resize(legacy.rfind('\n')); // v33 SETUP settings.
    legacy.resize(legacy.rfind('\n')); // v32 iQ settings.
    legacy.resize(legacy.rfind('\n')); // v31 meter settings.
    for (int i = 0; i <= Settings::usbFile + 3; ++i)
        legacy.resize(legacy.rfind(' ', legacy.find_last_not_of(' ')) + 1);
    legacy.replace(0, legacy.find('\n'), "X32Rack 25");
    require(decodeSettings(legacy).audio.frames == 128, "older settings use the default physical buffer size");
    legacy.resize(legacy.find_last_not_of(' '));
    legacy.replace(0, legacy.find('\n'), "X32Rack 24");
    require(!decodeSettings(legacy).ethernetCable, "older settings start with Ethernet unplugged");
    require(!detached.showAudioCables && detached.usbRoot.empty(), "restore hidden cords and empty USB port");
    saved.usbRoot = std::filesystem::u8path(u8"C:/Тест USB");
    require(decodeSettings(encodeSettings(saved)).usbCable, "restore rear USB cable");
    require(decodeSettings(encodeSettings(saved)).usbRoot == saved.usbRoot, "restore USB recording medium");
    bytes.resize(bytes.rfind('\n')); // Drop library fields before locating the USB path.
    bytes.resize(bytes.rfind('"', bytes.rfind('"')-1)); // Удалить поле носителя версии 18.
    bytes.resize(bytes.rfind(' ',bytes.size()-2)+1);
    bytes.replace(0,bytes.find('\n'),"X32Rack 16");
    require(decodeSettings(bytes).view.setup.clockOffsetMinutes==0,"v16 inherits host time");

    constexpr int pre[]={8,8,6,4,10}, sub[]={0,4,6,8,0};
    for (int preset=0;preset<5;++preset) {
        auto before=mix.channels[0].taps;
        if (preset) turn(enc5,1);
        require(mix.channels[0].taps==before,"preview keeps live bus taps");
        press(enc5);
        for (int id=0;id<busStrip;++id) for (int i=0;i<8;++i) {
            Tap expected=i*2<pre[preset] ? Tap::postEq : i*2<pre[preset]+sub[preset] ? Tap::subgroup : Tap::postFader;
            require(mix.channels[id].taps[i]==expected,"bus preset applies to all input strips");
        }
    }
    press(enc1); press(pageLeft);
    require(mix.headAmp[3]==75,"cancel keeps current mix");
    press(enc1); press(pageRight);
    require(mix.headAmp[3]==0 && mix.rate()==x32::sampleRate44k1 && mix.cardMode==2 && rack.view().setup.clockSource==2 &&
            rack.view().setup.clockOffsetMinutes==offset,"initialize mix preserves system configuration");
    require(rack.scenes().name=="Live" && rack.library()==bank,"console reset preserves show and libraries");
    auto initial=mix.channels[0].taps;
    press(enc5);
    require(rack.view().setup.busPreset==0 && mix.channels[0].taps==initial && initial==busPresets[0].taps(),
            "first bus preset matches the initialized mix");
    mix.headAmp[3]=45;
    turn(enc1,1); press(enc1); press(pageRight);
    require(rack.scenes().name==Show{}.name && rack.library()==bank && mix.headAmp[3]==45,"show-only reset");
    rack.restoreShow(show,false);
    turn(enc1,1); press(enc1); press(pageRight);
    require(rack.scenes().name=="Live" && rack.library()==factoryLibrary() && mix.headAmp[3]==45,"library-only reset");

    SYSTEMTIME jan31{2024,1,0,31,23,59,12,0};
    int febOffset=editedTimeOffset(jan31,0,TimeField::month,1);
    auto leap=shiftedTime(jan31,febOffset);
    require(leap.wMonth==2 && leap.wDay==29 && leap.wSecond==12,"month edit clamps to leap day");
    auto nextYear=shiftedTime(jan31,editedTimeOffset(jan31,febOffset,TimeField::year,1));
    require(nextYear.wYear==2025 && nextYear.wDay==28,"year edit clamps leap day");
    auto march=shiftedTime(jan31,febOffset+1);
    require(march.wMonth==3 && march.wDay==1 && march.wHour==0 && march.wMinute==0,"clock ticks across midnight");
}
x32::Show reopenShow(const x32::Show& show) {
    namespace fs = std::filesystem;
    auto folder=fs::temp_directory_path()/("x32-panel-show-"+std::to_string(GetCurrentProcessId()));
    require(fs::create_directory(folder),"create temporary working show");
    struct Cleanup {
        fs::path folder;
        ~Cleanup() { std::error_code ec; fs::remove_all(folder,ec); }
    } cleanup{folder};
    x32::ShowStore store(folder);
    store.open();
    store.save(show);
    return x32::ShowStore(folder).open();
}
void sceneControls() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer mix;
    rack.setLcdProfile(lcd::Profile::classic, mix);
    auto press = [&](int id) { click(rack,controls[id].x,controls[id].y,mix); };
    auto turn = [&](int id,int n) { rack.turn(controls[id].x,controls[id].y,n,mix); };
    press(scenesKey);
    rack.consoleSetup().strips[0].icon=73;
    mix.headAmp[0] = 100;
    mix.setSidePan(fxStrip,-19);
    mix.setSidePan(fxStrip+1,28);
    mix.setSidePan(fxStrip+1,-7,0);
    mix.channels[1].processing.bands[0].gain = 8;
    mix.level(1).fader.setStep(0);
    press(enc4); press(enc6);
    mix.headAmp[0] = 250;
    mix.level(0).on = false;
    mix.level(1).fader.setStep(767);
    mix.channels[1].processing.bands[0].gain = 40;
    mix.outputs[0].signal = mainR;
    turn(enc4,1);
    press(enc4); press(enc6);
    require(rack.scenes().slots[0].mix && rack.scenes().slots[1].mix,"save independent scene slots");
    turn(enc4,-2); press(enc4); press(pageLeft);
    require(rack.scenes().slots[0].mix->mixer.headAmp[0]==100,"cancel scene overwrite");
    press(pageRight); press(pageRight);
    turn(enc1,2); press(enc1);
    turn(enc4,3); press(enc4);
    press(pageRight); press(enc1); // CH01 целиком.
    press(pageLeft); press(pageLeft); press(pageLeft);
    turn(enc1,-1); press(enc1); press(pageLeft);
    require(mix.level(1).fader.step()==767,"cancel scene load");
    press(enc1); press(pageRight);
    require(rack.scenes().current==0 && !mix.level(0).on && mix.headAmp[0]==250 &&
            mix.channels[1].processing.bands[0].gain==40 && mix.outputs[0].signal==mainR &&
            mix.level(1).fader.step()==0,"recall applies channel and parameter safes");
    Inputs inputs;
    inputs.local[0].clear(); inputs.local[1]={0.5f};
    Stereo output{};
    inputs.render(mix,0,&output,1);
    require(output.left==0 && output.right==0,"scene recall changes rendered audio");
    press(enc3);
    inputs.render(mix,0,&output,1);
    require(mix.level(1).fader.step()==767 && output.right>0.3f && rack.scenes().current==-1,
            "undo restores sound and scene identity");
    turn(enc2,1); press(enc2);
    require(rack.scenes().next(0)==-1 && rack.scenes().slots[1].skip,"skip sequential recall");
    turn(enc1,-1); turn(enc6,2); press(enc6);
    press(pageRight); turn(enc3,3); turn(enc4,2); turn(enc5,64); turn(enc6,90);
    press(pageLeft); press(enc1); press(pageRight);
    auto msg = rack.takeSceneMidi();
    require(msg[0]==0x5a4092 && msg[1]==0x4082 && !rack.takeSceneMidi()[0],"MIDI Note once, with note-off");
    press(pageRight); turn(enc3,-3); press(pageLeft); press(enc1); press(pageRight);
    require(!rack.takeSceneMidi()[0],"MIDI Off is silent");
    const auto saved = rack.scenes();
    auto restored = reopenShow(saved);
    auto exportedScene=exportScn(restored.slots[0]);
    require(exportedScene.find("\n/config/chlink ")==127,"reserve X32 header before first scene node");
    auto scn = importScn(exportedScene);
    require(scn.mix && scn.mix->mixer.sidePan(fxStrip)==-19 && scn.mix->mixer.sidePan(fxStrip+1)==28 &&
            scn.mix->mixer.sidePan(fxStrip+1,0)==-7 && scn.safes==4 && scn.mix->mixer.headAmp[0]==100 &&
            scn.mix->strips[0].icon==73 &&
            scn.mix->mixer.channels[1].processing.bands[0].gain==8 &&
            scn.mix->mixer.level(1).fader.step()==0, "native scene nodes round trip");
    const std::string sceneHeader="#4.0# \"Links\" \"\" %000000000 1\n";
    auto paddedHeader=sceneHeader.substr(0,sceneHeader.size()-1);
    paddedHeader.resize(127,' ');
    paddedHeader+='\n';
    const std::string body="fig/fxlink OFF ON OFF ON\r\n/config/tape 0.0 0.0 ON\r\n";
    auto recovered=importScn(sceneHeader+body);
    require(!recovered.mix->mixer.links[fxStrip/2] && recovered.mix->mixer.links[fxStrip/2+1] &&
            exportScn(recovered)==paddedHeader+"/con"+body,"recover first FX link address and preserve scene body");
    const std::string fxBody="/config/fxlink ON ON OFF OFF\r\n/config/tape 0.0 0.0 ON\r\n";
    auto aux=importScn(paddedHeader+" ON OFF\r\n"+fxBody);
    const auto& links=aux.mix->mixer.links;
    require(!links[auxStrip/2] && !links[auxStrip/2+1] && links[auxStrip/2+2] && !links[auxStrip/2+3] &&
            exportScn(aux)==paddedHeader+"/config/auxlink/5-6 ON\n/config/auxlink/7-8 OFF\n"+fxBody,"recover trailing Aux flags");
    {
        Show partial;
        partial.slots[0]=importScn(exportScn(aux));
        auto archived=reopenShow(partial);
        auto live=std::make_unique<Mixer>();
        x32::ConsoleSetup setup;
        live->links[auxStrip/2]=live->links[auxStrip/2+1]=live->links[0]=true;
        archived.recall(0,*live,setup);
        require(live->linked(0) && live->linked(auxStrip) && live->linked(auxStrip+2) &&
                live->linked(auxStrip+4) && !live->linked(auxStrip+6),"partial recall changes only known links");
        live->level(auxStrip).on=false;
        live->level(auxStrip).fader.setStep(411);
        live->sourceSlot[auxStrip+1]=7;
        Scene captured;
        captured.mix=std::make_shared<SceneMix>(SceneMix{*live,setup.strips});
        auto again=importScn(exportScn(captured));
        const auto& right=again.mix->mixer.channels[auxStrip+1];
        require(!right.level.on && right.level.fader.step()==411 && again.mix->mixer.sourceSlot[auxStrip+1]==7 &&
                again.mix->mixer.links==live->links && again.mix->missingLinks.none(),"export linked controls and independent input patch");
    }
    bool invalidTail=false;
    try { importScn(paddedHeader+" OFF BROKEN\n"+fxBody); } catch (const std::runtime_error&) { invalidTail=true; }
    require(invalidTail,"reject malformed flags in damaged scene prefix");
    require(showIndex(restored)==showIndex(saved) && restored.current==saved.current && restored.midiSafe==saved.midiSafe && restored.slots[0].safes==4 && restored.parameters[0]==4 &&
            restored.channels[0]==1 && restored.slots[1].skip,"Show round trip");
    auto file = std::filesystem::temp_directory_path()/("x32-scene-test-"+std::to_string(GetCurrentProcessId())+".shw");
    rack.sceneFile(Rack::SceneFile::saveShow,file,mix);
    auto exported=importShw(file);
    require(exported.slots[0].safes==4 && exported.slots[0].mix->mixer.headAmp[0]==100 &&
            exported.slots[1].skip && exported.parameters==restored.parameters &&
            exported.channels==restored.channels,"native show and scene sidecars round trip");
    auto second=file;
    second.replace_extension(".001.scn");
    writeSceneFile(second,"#4.0# \"Broken\" \"\" %000000000 1\n/ch/01/mix ON");
    bool failed = false;
    try { rack.sceneFile(Rack::SceneFile::loadShow,file,mix); } catch (const std::exception&) { failed=true; }
    std::filesystem::remove(file);
    std::filesystem::remove(second);
    auto first=file;
    first.replace_extension(".000.scn");
    std::filesystem::remove(first);
    const auto& after=rack.scenes();
    require(failed && showIndex(after)==showIndex(saved) && after.current==saved.current &&
            after.midiSafe==saved.midiSafe,"failed import preserves show settings");
    for (size_t i=0;i<saved.slots.size();++i)
        require(after.slots[i].mix==saved.slots[i].mix,"failed import preserves scene snapshots");
    auto view=rack.view();
    view.setup.midiOptions=17;
    view.setup.preferences &= ~4;
    rack.restoreView(view,mix);
    rack.receiveSceneMidi(0x01c1,mix);
    require(rack.scenes().current==0,"scene recall accepts MIDI channel one only");
    rack.receiveSceneMidi(0x01c0,mix);
    require(rack.scenes().current==1,"incoming program recalls the addressed scene including a skipped one");
    press(scenesKey); press(pageRight); press(enc2);
    rack.receiveSceneMidi(0xc0,mix);
    require(rack.scenes().current==1,"MIDI Safe blocks incoming recall");
    press(enc2);
    view=rack.view(); view.setup.preferences |= 4;
    rack.restoreView(view,mix);
    rack.receiveSceneMidi(0xc0,mix);
    require(rack.view().tab==0 && rack.scenes().current==1,"MIDI recall waits for Scene Load confirmation");
    press(pageRight);
    require(rack.scenes().current==0,"confirmed MIDI recall");
}
void muteGroups() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer mix;
    rack.setLcdProfile(lcd::Profile::classic, mix);
    auto press = [&](int id) { click(rack, controls[id].x, controls[id].y, mix); };
    auto turn = [&](int id, int steps) { rack.turn(controls[id].x, controls[id].y, steps, mix); };
    rack.select(2, mix);
    press(layerDown);
    press(enc4);
    turn(enc4, 5);
    press(enc4);
    require(mix.channel(2).processing.muteMask == 33, "HOME assigns both mute groups");

    for (int i = 0; i < 4; ++i) press(pageRight);
    press(layerDown);
    int band = rack.view().layer;
    auto& frequency = mix.channel(2).processing.bands[band].frequency;
    int before = frequency;
    press(muteGroupKey);
    for (int id = enc1; id <= enc6; ++id) {
        turn(id, 3);
        press(id);
        require(mix.mutedGroups == (1u << (id - enc1 + 1)) - 1, "each encoder mutes its own group");
    }
    for (int id = enc2; id <= enc5; ++id) press(id);
    require(mix.mutedGroups == 33 && rack.view().muteGroupsOpen && rack.view().page == homeKey &&
            rack.view().tab == 4 && rack.view().layer == band && rack.displayStrip == 2 &&
            mix.level(2).on && frequency == before, "group controls preserve the selected EQ band and local mute");
    press(muteGroupKey);
    turn(enc2, 1);
    require(frequency == before + 1 && mix.mutedGroups == 33, "closing MUTE GRP restores the EQ encoder");

    press(routingKey); press(pageRight);
    turn(enc1, 4); turn(enc4, 1);
    int signal = mix.outputs[4].signal;
    press(muteGroupKey); press(enc4); press(muteGroupKey); press(enc4);
    require(rack.view().outputNumber == 4 && mix.outputs[4].signal == signal + 1,
            "group overlay preserves the routing row and pending assignment");
    press(setupKey); press(pageRight); press(enc1);
    press(muteGroupKey); press(enc1);
    require(!rack.view().muteGroupsOpen && mix.mutedGroups == 41, "setup dialog keeps its controls");
    press(pageLeft);
}
void monitorControls() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer m;
    rack.setLcdProfile(lcd::Profile::classic, m);
    auto press = [&](ControlId k) { click(rack, controls[k].x, controls[k].y, m); };
    auto turn = [&](ControlId k, int n) { rack.turn(controls[k].x, controls[k].y, n, m); };
    press(monitorKey);
    press(enc1); press(enc2); press(enc3); press(enc4); press(enc5);
    turn(enc3, 10); turn(enc4, -5); turn(enc5, 6); turn(enc6, 4);
    require(m.monitorMute && m.soloOptions[exclusive] && m.monitorDelay.on && m.monitorDelay.tenths == 13 &&
            m.monitorDim && m.dimDb == -25 && m.monitorMono && m.sourceTrimHalfDb == 6 &&
            m.monitorSource == 1, "monitor controls and pending source");
    press(enc6);
    require(m.monitorSource == 5, "monitor source committed");
    press(soloKey); turn(channelSelect, 1); press(soloKey);
    require(!m.channel(0).solo && m.channel(1).solo, "exclusive solo follows last press");
    turn(enc2, 1); press(enc2);
    press(clearSoloKey); press(channelSelect);
    require(!m.channel(1).solo, "solo follows select requires an active solo");
    press(soloKey); turn(channelSelect, 1); press(channelSelect);
    require(m.channel(2).solo && !m.channel(1).solo, "active solo follows selection");
    turn(enc2, 1); press(enc2); turn(channelSelect, 1); press(soloKey);
    require(rack.displayStrip == 3 && m.channel(3).solo, "selection follows panel solo");
    turn(enc2, 4); press(enc2);
    auto mainStep = m.master.fader.step();
    turn(mainLevel, -3);
    require(m.monitorGain.step() == mainStep-15 && m.master.fader.step() == mainStep, "monitor master fader");
    press(pageRight); press(enc1); press(enc3); press(enc4); press(enc5); turn(enc6, 10); press(enc6);
    press(pageRight); turn(enc4, 17); press(enc4);
    require(m.talkActive && !m.talkActiveB && m.talkDim[0] && !m.talkDim[1] && m.talkLatch[0] &&
            m.talkDest[0] && !m.talkDest[17] && !m.talkDestB[0] && m.talkDestB[17] && m.lampOn,
            "independent talk paths and shared lamp");
    press(pageRight); turn(enc4, 2); turn(enc6, 25);
    require(!m.oscillator.type && !m.oscillator.destination, "preview oscillator type and destination");
    press(enc4); press(enc6); press(enc3); press(enc1);
    require(m.oscillator.type == 2 && m.oscillator.destination == 25 && m.oscillator.enabled &&
            m.oscillator.alternate, "oscillator settings committed");
    press(pageRight);
    require(rack.view().tab == 3, "last monitor page");
}
void selectorAndEncoders() {
    using namespace x32;
    Mixer m;
    Rack r;
    r.setLcdProfile(lcd::Profile::classic, m);
    using namespace rackart;
    auto turn = [&](ControlId id, int steps) { r.turn(controls[id].x, controls[id].y, steps, m); };
    auto press = [&](ControlId id) { click(r, controls[id].x, controls[id].y, m); };
    m.level(1).fader.setStep(400);
    auto firstGain = m.level(0).fader.step();
    turn(channelSelect, 1);
    press(muteKey);
    press(soloKey);
    turn(channelLevel, 2);
    require(r.panelStrip == 1 && r.displayStrip == 0 && !m.level(1).on && m.channel(1).solo &&
            m.level(1).fader.step() == 410, "physical controls immediately target CH02");
    r.press(controls[channelLevel].x, controls[channelLevel].y, m);
    r.move(controls[channelLevel].x, controls[channelLevel].y - 2, m);
    r.release(controls[channelLevel].x, controls[channelLevel].y - 2, m);
    require(m.level(1).fader.step() == 420 && m.level(0).fader.step() == firstGain &&
            m.level(0).on && !m.channel(0).solo, "channel level drag only affects the panel strip");
    turn(enc6, 1);
    require(m.pan(0) == 1 && m.pan(1) == 0, "LCD encoder still edits CH01");
    press(channelSelect);
    turn(enc6, 1);
    require(r.panelStrip == 1 && r.displayStrip == 1 && m.pan(1) == 1,
            "selector press confirms CH02 on the LCD");
    for (int first : {auxStrip, busStrip, matrixStrip, stereoStrip, dcaStrip, 0}) {
        press(channelSelect);
        require(r.panelStrip == first && r.displayStrip == (first == dcaStrip ? stereoStrip : first),
                "selector press jumps to the next channel type and wraps after DCA");
    }
    turn(channelSelect, dcaStrip);
    press(muteKey);
    press(channelSelect);
    require(!m.level(dcaStrip).on && r.displayStrip == 0 && r.panelStrip == dcaStrip,
            "DCA controls remain independent of LCD selection");
    press(channelSelect);
    require(r.panelStrip == 0 && r.displayStrip == 0, "second press after dialing a DCA wraps to CH01");
    for (int i = 0; i < 5; ++i)
        click(r, 1094, 354, m);
    r.turn(545, 365, 100, m);
    require(m.channels[0].sends[0].level.fader.step() == 500, "home sends level");
    click(r, 545, 365, m);
    require(!m.channels[0].sends[0].level.on, "home sends mute");
    m.channels[0].taps[0]=Tap::preFader;
    click(r, 1062, 371, m);
    r.turn(545, 365, 1, m);
    require(m.channels[0].taps[0] == Tap::postFader, "layer two send pair tap");
    r.select(busStrip,m);
    r.turn(967,365,7,m);
    click(r, 967,365,m);
    require(m.channels[busStrip].sends[5].level.fader.step()==35 && !m.channels[busStrip].sends[5].level.on,
            "sixth encoder controls the sixth matrix send");
    click(r, 518, 194, m);
    click(r, 1094, 354, m);
    r.turn(798, 365, 1, m);
    require(m.outputs[0].signal == busOut, "output candidate");
    click(r, 798, 365, m);
    require(m.outputs[0].signal == busOut + 1, "output confirmation");
    click(r, 518, 152, m);
    for (int i = 0; i < 4; ++i) {
        auto snapshot = encodeSettings(Settings{m});
        r.turn(545, 365, 80, m);
        click(r, 545, 365, m);
        require(encodeSettings(Settings{m}) == snapshot, "meters read only");
        click(r, 1094, 354, m);
    }
}
void routingControls() {
    using namespace x32;
    using namespace rackart;
    Mixer mix;
    Rack panel;
    panel.setLcdProfile(lcd::Profile::classic, mix);
    auto turn = [&](int id, int steps) { panel.turn(controls[id].x, controls[id].y, steps, mix); };
    auto press = [&](int id) { click(panel, controls[id].x, controls[id].y, mix); };
    press(routingKey);
    for (int i = 0; i < 4; ++i) {
        turn(enc1 + i, 19 - int(mix.record.banks[i]));
        require(mix.record.banks[i] != Bank::card25, "input bank remains pending");
        press(enc1 + i);
        require(mix.record.banks[i] == Bank::card25, "connect input bank");
    }
    turn(enc5, 11);
    press(enc5);
    require(mix.input(auxStrip + 3) == cardSource + 3 && mix.input(auxStrip + 4) == auxSource + 4,
            "Aux remap affects exactly four slots");
    turn(enc1, -3);
    press(enc6); press(enc1);
    require(mix.playback && mix.input(0) == cardSource && mix.input(auxStrip) == auxSource,
            "Play selects an independent patch and discards the Record cursor");
    turn(enc1, 4); press(enc1);
    turn(enc5, 15); press(enc5);
    require(mix.play.banks[0] == Bank::userIn1 && mix.play.auxRemap == 15, "Play includes user blocks and Aux 1-6");
    press(enc6);
    require(mix.input(0) == cardSource + 24 && mix.record.auxRemap == 11, "Record recalls both input patches");
    for (int tab = 1; tab <= 3; ++tab) {
        press(pageRight);
        turn(enc1, 50);
        int index = tab == 1 ? 15 : tab == 2 ? aesPatch + 1 : p16Patch + 15;
        auto& route = mix.outputs[index];
        turn(enc3, 5);
        turn(enc4, 2);
        require(route.signal != talkOut, "coarse and fine selectors preview only");
        press(enc4);
        require(route.signal == talkOut, "assign last signal to last output on page");
        auto savedTap = route.tap;
        turn(enc5, -12);
        require(route.tap == savedTap, "tap needs confirmation");
        press(enc5);
        require(route.tap == Tap::input, "set input tap");
        turn(enc5, 3); press(enc5);
        press(enc2);
        require(route.tap == Tap::preEq && route.followMute && route.invert, "LCD sets +M and polarity");
        if (tab == 3) {
            press(enc1);
            require(panel.view().outputNumber == 0 && mix.outputs[p16Patch].signal == directOut &&
                    mix.outputs[p16Patch].tap == Tap::preEq, "P16 Next wraps to the factory CH01 pre-EQ patch");
        }
        if (tab == 1) {
            turn(enc6, 6000);
            press(enc6);
            require(mix.outputDelays[15].on && mix.outputDelays[15].tenths == 5000 &&
                    !mix.outputDelays[0].on, "output delay is independent");
            turn(enc6, -6000);
            require(mix.outputDelays[15].tenths == 3, "minimum output delay");
        }
    }
    for (int tab = 4; tab < 7; ++tab) {
        press(pageRight);
        for (int i = 0; i < (tab == 4 ? 4 : 6); ++i) {
            int index = i + (tab == 4 ? 0 : tab == 5 ? 4 : 10);
            turn(enc1 + i, int(Bank::auxMonitor) - int(mix.digital[index]));
            require(mix.digital[index] != Bank::auxMonitor, "digital bank remains pending");
            press(enc1 + i);
            require(mix.digital[index] == Bank::auxMonitor, "connect digital output block");
            mix.digital[index] = Bank::card1;
            press(enc1 + i);
            require(mix.digital[index] == Bank::card1, "idle LCD follows remotely changed route");
        }
    }
    press(pageRight);
    turn(enc2, 6); press(enc2);
    require(mix.xlrBanks[1] == Bank::userOut1, "XLR 5-8 follows second half of a user bank");
    press(pageRight);
    turn(enc1, 31); turn(enc2, 4); turn(enc3, 5);
    require(mix.userIn[31] == 0, "user input remains pending");
    press(enc3);
    turn(enc4, 47); turn(enc5, 10); turn(enc6, 1); press(enc6);
    require(mix.userIn[31] == 134 && mix.userOut[47] == 208, "last user slots accept per-channel sources");
    mix.record.banks = {Bank::userIn25, Bank::card9, Bank::local1, Bank::aesB41};
    press(utilityKey); press(enc6);
    require(mix.record.banks[0] == Bank::userIn1 && mix.userIn[7] == 134 && mix.input(7) == cardSource + 5 &&
            mix.input(31) == aesB + 47 && mix.userOut[47] == 208, "convert input patch from snapshot without changing channel sources");
}
void homeControls() {
    using namespace x32;
    using namespace rackart;
    Mixer m;
    Rack r;
    r.setLcdProfile(lcd::Profile::classic, m);
    auto press = [&](ControlId id) { click(r, controls[id].x, controls[id].y, m); };
    auto turn = [&](ControlId id,int steps) { r.turn(controls[id].x, controls[id].y, steps, m); };
    for (int id=0;id<matrixStrip;++id) {
        r.home();
        r.select(id,m);
        auto& p=m.channel(id).processing;
        if (id<auxStrip) {
            turn(enc2,2);
            press(enc2);
            require(p.gate && p.gateThreshold==-790,"input gate on overview");
            turn(enc5,-3);
            press(enc5);
            require(p.compressor && p.compThreshold==-15,"input compressor on overview");
        }
        int before=m.pan(id);
        turn(enc6,4);
        require(m.pan(id)==std::min(before+4,50),"pan follows selected strip");
        press(layerDown);
        press(enc2);
        require(p.reverse || id>=fxStrip || m.linked(id),"polarity on second layer");
        press(enc3);
        press(enc4);
        press(enc5);
        require(m.channel(id).solo || m.linked(id),"overview solo");
        press(pageRight);
        require(r.view().tab==1 && !r.view().layer,"config available after changing strip");
        if (id<fxStrip) {
            auto slot=m.sourceSlot[id];
            turn(enc3,-100);
            require(m.sourceSlot[id]==slot,"source candidate does not change routing");
            press(enc3);
            require(m.sourceSlot[id]==0,"source committed");
        }
        if (id>=busStrip) {
            turn(enc3,-10);
            press(enc3);
            require(m.channel(0).taps[(id-busStrip)/2]==Tap::input &&
                    m.channel(busStrip-1).taps[(id-busStrip)/2]==Tap::input,"bus config applies to all feeds");
        }
    }
    r.home();
    r.select(0,m);
    m.sourceSlot[0]=m.sourceSlot[1]=1;
    turn(enc1,3);
    require(m.gainDb(1)==1.5f && m.level(0).fader.db()==0,"gain follows shared HA without moving channel fader");
    press(enc1);
    require(m.linked(1),"link from overview");
    press(pageRight);
    press(enc1);
    require(!m.linked(0),"same link on config");
    press(enc2); turn(enc2,5);
    press(enc4); turn(enc4,3);
    turn(enc5,1); press(enc5);
    turn(enc6,17);
    require(m.channel(0).processing.insert==0,"insert pending");
    press(enc6);
    auto& p=m.channel(0).processing;
    m.record.banks[0]=Bank::card1;
    turn(enc1,1);
    require(m.gainDb(0)==0.25f && m.headAmp[0]==15,"quarter dB trim and half dB HA are independent");
    require(p.delayTenths==6,"delay advances in tenths of a millisecond");
    require(p.lowCut && p.lowCutHz()>20 && p.delay && p.delayTenths>3 &&
            p.insert==17 && p.insertOn && p.insertPost,"config processing controls");
    r.home(); press(layerDown);
    turn(enc1,1);
    require(r.displayStrip==1 && r.panelStrip==1 && r.view().layer==1,"encoder channel selection on layer two");
}
void spectrumPixels() {
    x32::Spectrum spectrum;
    spectrum.tap = {0,false};
    spectrum.history[0][70] = 128;
    spectrum.history[1][20] = 122;
    spectrum.rowsWritten = 2;
    Gdiplus::Bitmap target(400,200,PixelFormat32bppARGB);
    auto draw = [&](bool spec,int opacity,bool autoGain = false) {
        Gdiplus::Graphics g(&target);
        g.Clear(Gdiplus::Color::Black);
        lcd::Canvas canvas(g);
        canvas.spectrum(0,0,400,200,spectrum,spec,0,autoGain,opacity);
    };
    auto pixel = [&](int x,int y) {
        Gdiplus::Color c;
        target.GetPixel(x,y,&c);
        return c.GetValue() & 0xffffff;
    };
    draw(false,100);
    require(pixel(82,185) && !pixel(282,185),"bars track the newest spectrum");
    draw(true,100);
    require(pixel(82,1) && pixel(282,3) && !pixel(82,185),"spectrogram retains earlier frequency at its time");
    draw(true,0);
    require(!pixel(82,1) && !pixel(282,3),"zero overlay hides spectrum");
    x32::Mixer::RtaSettings settings;
    settings.autoGain=false;
    settings.gain=0;
    settings.peakHold=1;
    auto preview=[&](int opacity,x32::RtaTap source) {
        Gdiplus::Graphics g(&target);
        g.Clear(Gdiplus::Color::Black);
        lcd::Canvas canvas(g,nullptr,lcd::palette413);
        lcd::drawRta413(canvas,{0,0,400,200},spectrum,source,settings,false,opacity);
    };
    preview(100,spectrum.tap);
    require(pixel(82,190)==lcd::palette413.spectrum[1] && !pixel(83,190),"4.13 RTA bar colour and gap");
    require(pixel(282,0)==lcd::palette413.paper && pixel(282,190)!=0,"4.13 RTA held peak and decaying bar");
    settings.colouredBars=false;
    preview(100,spectrum.tap);
    require(pixel(82,190)==lcd::palette413.amber,"4.13 RTA monochrome setting");
    preview(50,spectrum.tap);
    require(pixel(82,190)!=0 && pixel(82,190)!=lcd::palette413.amber,"EQ overlay opacity blends bars");
    preview(0,spectrum.tap);
    require(!pixel(82,190),"zero visibility hides EQ RTA");
    preview(100,{0,true});
    require(!pixel(82,190),"PRE EQ rejects stale POST EQ spectrum");
    for (bool autoGain : {false,true}) {
        int floorDb = autoGain ? -72 : -48;
        spectrum.history[1][20] = 128 + floorDb;
        spectrum.history[1][40] = 128 + floorDb + 12;
        draw(false,100,autoGain);
        require(!pixel(82,197) && pixel(162,185) && !pixel(162,135),"RTA floor and bar height");
        draw(true,100,autoGain);
        require(!pixel(82,1) && pixel(162,1),"spectrogram uses the same RTA floor");
    }
}
void meterPixels() {
    for (int height : {78, 82, 200, 331}) {
        Gdiplus::Bitmap target(24, height, PixelFormat32bppARGB);
        auto bands = [&](float peak, const lcd::Palette& palette = lcd::classicPalette) {
            {
                Gdiplus::Graphics g(&target);
                lcd::Canvas(g, nullptr, palette).meter(0, 0, 24, height, lcd::meterDb(peak));
            }
            std::vector<DWORD> colors;
            DWORD previous = palette.well;
            for (int y = 0; y < height; ++y) {
                Gdiplus::Color pixel;
                target.GetPixel(12, y, &pixel);
                DWORD color = pixel.GetValue() & 0xffffff;
                if (color != previous && color != palette.well) colors.push_back(color);
                previous = color;
            }
            return colors;
        };
        auto full = bands(1.f), idle = bands(0.f);
        require(full.size() == 20 && idle.size() == 20, "twenty separate LCD meter segments");
        require(full[0] == 0xef7051 && std::count(full.begin(), full.end(), lcd::classicPalette.amber) == 10 &&
                std::count(full.begin(), full.end(), 0x85c45f) == 9, "one clip, ten yellow, nine green");
        auto nearClip = bands(.999f);
        full[0] = idle[0];
        require(nearClip == full, "clip stays dim below full scale");
        auto alternate = lcd::classicPalette;
        std::swap(alternate.clipLit, alternate.meterGreenLit);
        auto alternateBands = bands(1.f, alternate);
        require(alternateBands.size() == full.size() && alternateBands.front() == alternate.clipLit &&
                alternateBands.back() == alternate.meterGreenLit, "LCD meter uses its canvas palette");
    }
}
void processingPages() {
    meterPixels();
    spectrumPixels();
    using namespace x32;
    using namespace rackart;
    Rack r;
    Mixer m;
    auto press = [&](ControlId id) { click(r,controls[id].x,controls[id].y,m); };
    auto turn = [&](ControlId id,int n) { r.turn(controls[id].x,controls[id].y,n,m); };
    r.select(0,m);
    auto& p=m.channel(0).processing;
    press(pageRight); press(pageRight);
    require(r.view().tab == 2, "gate navigation");
    require(r.rtaView(m,true)==RtaView::hidden,"gate page does not request RTA");
    press(enc1);
    turn(enc2,-10);
    for (int mode=0;mode<=4;++mode) {
        require(p.gateMode==mode,"five gate modes from LCD");
        if (mode<4) turn(enc2,1);
    }
    turn(enc6,-11); turn(enc3,29); turn(enc4,100); turn(enc5,-100);
    require(p.gate && p.gateMode==4 && p.range==49 && p.gateKey.attack==29 &&
            p.gateKey.hold==100 && p.gateKey.release==0,"gate first layer");
    press(layerDown); turn(enc4,200); press(enc4); turn(enc5,100); press(enc5); turn(enc6,80);
    require(p.gateKey.source==0 && p.gateKey.filter && p.gateKey.frequency==200 &&
            p.gateKey.filterType==8 && m.keySoloStrip==0 && m.keySoloGate,"gate key preview");
    press(enc6); press(clearSoloKey);
    require(p.gateKey.source==64 && m.keySoloStrip==-1,"gate key commit and clear solo");
    press(pageRight);
    require(r.view().tab==3 && r.view().layer==0,"dyn navigation resets layer");
    press(enc1); press(enc2); press(enc3); press(enc4); turn(enc2,100); turn(enc6,19);
    require(p.compressor && p.expand && p.rms && !p.logarithmic && p.ratio==11 && p.makeup==19,"dyn first layer");
    press(enc5); press(layerDown); turn(enc2,-8); turn(enc3,4); press(enc3); turn(enc6,2); press(enc6); press(enc5);
    require(p.autoTime && p.wetSteps==12,"automatic timing and parallel mix");
    require(p.knee==4 && !p.dynamicsPost && p.dynKey.source==2 && !m.keySoloGate &&
            p.gateKey.source==64,"dyn independent key and pre EQ");
    press(pageRight);
    turn(enc3,14); press(enc1); press(enc6); turn(enc2,10); turn(enc4,4); turn(enc5,2);
    turn(enc4,-10); press(enc2); press(enc3);
    require(p.eq && p.lowCut && p.bands[0].frequency==51 && m.rta.eqPre && m.rta.eqSpec &&
            p.bands[0].gain==14 && p.bands[0].width==50 && p.bands[0].type==4,"EQ band and RTA controls");
    require(r.rtaView(m,true)==RtaView::eq && r.rtaView(m,false)==RtaView::hidden,"EQ requests visible overlay only");
    auto visibility = m.rta.visibility;
    m.rta.visibility = 0;
    require(r.rtaView(m,true)==RtaView::hidden,"disabled EQ overlay stops RTA");
    m.rta.visibility = visibility;
    press(layerDown); turn(enc3,12); press(enc4);
    require(p.bands[1].gain==0 && p.bands[0].gain==14,"reset selected band only");
    press(enc5);
    require(p.bands[0].frequency==41 && p.bands[0].gain==0 && p.lowCut && p.eq,"EQ reset");
    r.select(matrixStrip,m); turn(enc6,-10); turn(enc5,50); turn(enc6,10); turn(enc5,50);
    auto& out=m.channel(matrixStrip).processing;
    require(out.bands[0].type==13 && out.bands[1].type==2 && out.bands[5].type==13,"matrix crossover locks neighbors");
    press(layerUp);
    require(r.view().layer==3,"band selection skips crossover neighbor");
    r.select(auxStrip,m); press(pageLeft);
    require(r.view().tab==1,"Aux skips dynamics and gate");
    press(metersKey);
    for (int i=0;i<4;++i) press(pageRight);
    press(enc2); turn(enc5,-20); turn(enc6,3); press(enc6);
    require(r.onRta() && m.rta.meterSpec && m.rta.opacity()==0 && m.rta.source==3,"RTA page controls");
    require(r.rtaView(m,true)==RtaView::meters,"RTA meter page ignores EQ opacity");
    r.mode = PanelMode::rear;
    require(r.rtaView(m,true)==RtaView::hidden,"rear panel stops RTA");
    r.mode = PanelMode::both;
    require(r.rtaView(m,true)==RtaView::meters,"both panels show RTA");
}
void mouseGestures() {
    using namespace rackart;
    x32::Mixer m;
    Rack r;
    r.select(x32::busStrip, m);
    for (int i=0;i<4;++i)
        click(r, controls[pageRight].x, controls[pageRight].y, m);
    require(r.view().tab==5, "bus sends after config, dynamics and EQ");
    for (int i = 0; i < 6; ++i) {
        const auto& c = controls[enc1 + i];
        auto& send = m.send(x32::busStrip, i).level;
        auto start = send.fader.step();
        bool on = send.on;
        r.press(c.x, c.y, m);
        require(!r.draggingKnob(), "holding still keeps the click cursor");
        r.move(c.x, c.y - 1, m);
        require(!r.draggingKnob(), "click jitter keeps the click cursor");
        r.move(c.x, c.y - 6, m);
        require(r.draggingKnob(), "vertical rotation activates the drag cursor");
        require(send.fader.step() == start + 30 && send.on == on, "encoder drag changes level while held");
        r.move(c.x, c.y - 3, m);
        r.release(c.x, c.y, m);
        require(!r.draggingKnob(), "release ends vertical adjustment");
        require(send.fader.step() == start && send.on == on, "return drag to origin without click");
        r.press(c.x, c.y, m);
        require(send.on == on, "push waits for release");
        r.release(c.x, c.y - 1, m);
        require(send.on != on && send.fader.step() == start, "small movement still clicks");
    }
    const auto& mute = controls[muteKey];
    bool on = m.level(r.panelStrip).on;
    r.press(mute.x, mute.y, m);
    require(!r.draggingKnob(), "push button has no vertical adjustment");
    r.release(controls[soloKey].x, controls[soloKey].y, m);
    require(m.level(r.panelStrip).on == on && !m.channel(r.panelStrip).solo, "release on another button cancels click");
    const auto& talk = controls[talkKey];
    m.talkLatch[0] = false;
    r.press(talk.x, talk.y, m);
    require(m.talkActive, "momentary talk starts on hold");
    r.cancel(m);
    require(!m.talkActive, "capture loss ends momentary talk");
    r.talkShortcut(true, m);
    require(m.talkActive && !m.talkActiveB, "shortcut opens Talkback A only");
    r.press(talk.x, talk.y, m);
    r.release(talk.x, talk.y, m);
    require(m.talkActive, "mouse release preserves keyboard hold");
    r.press(talk.x, talk.y, m);
    r.talkShortcut(false, m);
    require(m.talkActive, "keyboard release preserves mouse hold");
    r.cancel(m);
    require(!m.talkActive, "last hold closes talkback");
    m.talkLatch[0] = true;
    r.talkShortcut(true, m);
    r.talkShortcut(false, m);
    require(m.talkActive, "latched shortcut stays on after release");
    r.talkShortcut(true, m);
    require(!m.talkActive, "second shortcut unlatches talkback");
    for (auto id : {channelSelect, channelLevel, mainLevel, talkLevel, monitorLevel}) {
        const auto& c = controls[id];
        r.press(c.x, c.y, m);
        r.move(c.x + c.w, c.y, m);
        require(!r.draggingKnob(), "horizontal motion alone keeps the click cursor");
        r.move(c.x + c.w, c.y + 4, m);
        require(r.draggingKnob(), "knob remains adjustable outside its face");
        r.cancel(m);
        require(!r.draggingKnob(), "capture loss ends vertical adjustment");
    }
    const auto& selector = controls[channelSelect];
    int startStrip = r.panelStrip;
    r.press(selector.x, selector.y, m);
    for (int dy = 1; dy <= 11; ++dy)
        r.move(selector.x, selector.y - dy, m);
    require(r.panelStrip == startStrip, "short selector drag stays on the channel");
    r.move(selector.x, selector.y - 12, m);
    require(r.panelStrip == startStrip + 1, "small selector movements accumulate to one channel");
    r.move(selector.x, selector.y - 38, m);
    require(r.panelStrip == startStrip + 3, "long selector drag crosses multiple channels");
    r.release(selector.x, selector.y, m);
    require(r.panelStrip == startStrip, "reversing the selector drag returns without clicking");
    const auto phones = jack(x32::phones);
    r.press(phones.x, phones.y, m);
    require(r.release(0, 0, m).openSocket < 0, "release away from socket cancels");
    r.press(phones.x, phones.y, m);
    require(r.release(phones.x, phones.y, m).openSocket == x32::phones, "release confirms socket");
    r.animateControls(GetTickCount64() + 1000);
    for (auto mode : {PanelMode::rear, PanelMode::both}) {
        r.mode = mode;
        int offset = mode == PanelMode::both ? rearPanelY : 0;
        for (int i = 0; i < x32::localCount; ++i) {
            auto latch = inputLatch(jack(i));
            int y = latch.y + offset;
            require(r.press(latch.x, y, m), "PUSH captures pointer");
            require(r.release(latch.x, y + 20, m).unplugInput < 0, "release off latch cancels eject");
            r.press(latch.x, y, m);
            auto action = r.release(latch.x, y, m);
            require(action.unplugInput == i && action.openSocket < 0, "PUSH ejects only its input");
        }
        require(!r.animateControls(GetTickCount64() + 1000), "PUSH disconnects without starting an animation");
    }
}
void tooltipTargets() {
    using namespace rackart;
    Rack r;
    x32::Mixer m;
    for (const auto& c : controls)
        require(!r.tooltip(c.x, c.y, m).empty(), "every front control has a hint");
    require(r.tooltip(controls[talkKey].x, controls[talkKey].y, m).find(L"F8") != std::wstring::npos,
            "TALK hint identifies the shortcut");
    require(!r.tooltip(750, 150, m).empty(), "LCD has a zoom hint");
    for (auto mode : {PanelMode::rear, PanelMode::both}) {
        r.mode = mode;
        int offset = mode == PanelMode::both ? rearPanelY : 0;
        for (int port = 0; port < x32::socketCount; ++port) {
            if (port == x32::phones) continue;
            auto j = jack(port);
            int hit = r.socketAt(j.x, j.y + offset);
            auto label = hit == x32::cardIn ? L"X-USB" : x32::socketName(hit);
            require(hit >= 0 && r.tooltip(j.x, j.y + offset, m).find(label) == 0,
                    "rear socket hint matches the connection opened by clicking");
        }
        require(!r.tooltip(28, 180 + offset, m).empty(), "rack ear has a zoom hint");
        auto lan = jack(ethernetPort);
        require(r.interactive(lan.x, lan.y + offset) && r.press(lan.x, lan.y + offset, m) &&
                r.release(lan.x, lan.y + offset, m).openSocket == ethernetPort,
                "Ethernet jack accepts a cable on both rear views");
    }
}
void destinationMixing() {
    using namespace x32;
    using namespace rackart;
    Mixer m;
    Rack r;
    auto turn = [&](ControlId id, int steps) { r.turn(controls[id].x, controls[id].y, steps, m); };
    auto press = [&](ControlId id) { click(r, controls[id].x, controls[id].y, m); };
    auto openLastSends = [&](int source) {
        r.home();
        r.select(source,m);
        while (r.view().tab < 5) press(pageRight);
        turn(enc6,6);
    };
    openLastSends(busStrip-1);
    turn(enc4,20);
    require(m.send(busStrip-1,15).level.fader.step()==100,"FX4R sends to Bus16");
    r.home();
    r.select(stereoStrip - 1, m);
    turn(enc1, 16);
    turn(enc2, 60);
    require(m.send(stereoStrip, 5).level.fader.step() == 300, "Matrix6 Home mixes LR");
    r.select(stereoStrip, m);
    press(pageRight);
    require(r.view().tab == 3, "Main LR dynamics");
    press(pageRight);
    require(r.view().tab == 4, "Main LR equalizer");
    press(pageRight);
    turn(enc6, 2);
    require(m.send(stereoStrip, 5).level.fader.step() == 310, "LR Sends edits same matrix mix");
    r.home();
    r.select(stripCount - 1, m);
    turn(enc1, 100);
    press(enc2);
    press(enc6);
    require(m.channel(stereoStrip - 1).dcaMask == 128 && !m.level(stripCount - 1).on,
            "DCA8 Home assigns Matrix6 and controls group mute");
    openLastSends(auxStrip);
    turn(enc4,1);
    require(m.send(auxStrip, 15).level.fader.step() == 5, "Aux Home edits Bus16 send");
}
void captureUsbFrame(Rack& rack,const x32::Mixer& mix,const std::filesystem::path& file,WORD second=0,WORD minute=48) {
    Gdiplus::Bitmap image(800,480);
    {
        Gdiplus::Graphics graphics(&image);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        SYSTEMTIME clock{2026,12,4,10,9,28,second,0};
        if (rack.view().profile==lcd::Profile::v4_13) { clock.wHour=12; clock.wMinute=minute; }
        rack.screen(graphics,mix,{},clock);
    }
    UINT count=0,size=0;
    Gdiplus::GetImageEncodersSize(&count,&size);
    std::vector<BYTE> storage(size);
    auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(storage.data());
    require(Gdiplus::GetImageEncoders(count,size,codecs)==Gdiplus::Ok,"read PNG codecs");
    auto png=std::find_if(codecs,codecs+count,[](const auto& c){return !wcscmp(c.MimeType,L"image/png");});
    require(png!=codecs+count && image.Save(file.c_str(),&png->Clsid)==Gdiplus::Ok,"save USB LCD");
}
void usbReferenceFrames(const std::filesystem::path& directory,const std::filesystem::path& root,
                        const std::filesystem::path& stereo) {
    namespace fs=std::filesystem;
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer mix;
    require(rack.load(),"load photographed USB fixture");
    rack.setLcdProfile(lcd::Profile::v4_13,mix);
    rack.select(matrixStrip,mix);
    auto& label=rack.consoleSetup().strips[matrixStrip];
    label.name="Hi Left"; label.color=5;
    const auto drive=root/"Gallery";
    const auto session=drive/"ADMAYA";
    fs::create_directories(session);
    for (auto name : {"At The Park Audio","Cloud Nine Eve NYE","Its BREAKING 130 BPM PLAYBACK",
                      "New Sounds of Worship","PERMISSION 120 BPM PLAYBACK","SAVE SESSION",
                      "VR-TOWN HALL","WING SESSION","X32_2024-08-28_12h45"})
        fs::create_directory(session/name);
    const fs::path current="Manyara Dress Rehearsal.wav";
    for (auto name:{current,fs::path("R_20241021-200644.wav"),fs::path("R_20241021-200659.wav"),
                    fs::path("R_20251019-131901.wav")})
        fs::copy_file(stereo,session/name);
    rack.mountUsb(drive);
    auto press=[&](ControlId id){click(rack,controls[id].x,controls[id].y,mix);};
    auto turn=[&](ControlId id,int n){rack.turn(controls[id].x,controls[id].y,n,mix);};
    auto frame=[&](const char* name,WORD minute,WORD second){
        captureUsbFrame(rack,mix,directory/"frames"/(std::string(name)+".png"),second,minute);
    };
    press(usbKey); press(utilityKey); press(enc1); press(enc2);
    press(enc6); turn(enc6,100);
    require(rack.selectedPlaybackTrack().filename()=="R_20251019-131901.wav","scroll reaches final WAV");
    turn(enc6,-4);
    rack.loadedTrack=fs::path("ADMAYA")/current;
    rack.recordName=current.filename().wstring(); rack.recordSeconds=4;
    rack.trackDuration=6; // Duration of the stereo acceptance fixture.
    mix.usbRecordRoutes={{{mainL,Tap::input},{mainR,Tap::input}}};
    rack.consoleSetup().strips[stereoStrip].color=7;
    frame("home-00m28s",46,16);
    press(enc6); require(rack.tracks.size()==1,"photographed empty folder");
    frame("home-00m42s",47,51); frame("home-00m48s",48,4);
    press(pageRight); turn(enc4,1); frame("config-00m50s",48,15);
    turn(enc3,1); turn(enc4,2); frame("config-00m58s",48,27);
    turn(enc4,4); frame("config-00m59s",48,28);
    require(mix.usbRecordRoutes[0].signal==mainL && mix.usbRecordRoutes[0].tap==Tap::input,
            "photographed source candidates leave Main L assigned");

    // The card follows the assigned strip, including its custom scribble-strip data.
    rack.consoleSetup().strips[busStrip+6]={"Drums",4,10};
    press(enc4); frame("config-assigned",48,29);
    press(enc2); turn(enc2,-4); press(enc6); frame("config-right",48,30);
    require(mix.usbRecordRoutes[0].signal==busOut+6 && mix.usbRecordRoutes[1].signal==mainR &&
            mix.usbTrimHalfDb[0]==0 && mix.usbTrimHalfDb[1]==-4 && mix.playbackFolder,
            "CONFIG shows independent right trim and assigned right source");
    turn(enc4,-mainR); press(enc4); frame("config-off",48,31);
    require(mix.usbRecordRoutes[1].signal==off,"OFF clears the assigned source");

    const auto release=directory/"Release";
    const auto media=release/"USB";
    fs::create_directories(media);
    auto wave=fs::absolute(media/"Stereo 400 and 600 Hz.wav");
    fs::copy_file(stereo,wave,fs::copy_options::overwrite_existing);
    Settings demo;
    demo.view.profile=lcd::Profile::v4_13;
    demo.view.page=usbKey;
    demo.usbRoot=fs::absolute(media);
    demo.files[0]={wave,false}; demo.files[1]={wave,true};
    demo.mixer.usbRecordRoutes={{{directOut,Tap::input},{directOut+1,Tap::input}}};
    std::ofstream settings(release/"X32Rack.settings",std::ios::binary);
    settings<<encodeSettings(demo);
    require(bool(settings),"save isolated Release settings");
    Settings configDemo;
    configDemo.view.profile=lcd::Profile::v4_13;
    configDemo.view.page=usbKey;
    configDemo.view.tab=1;
    configDemo.usbRoot=fs::absolute(media);
    configDemo.mixer.usbRecordRoutes={{{mainL,Tap::input},{mainR,Tap::input}}};
    configDemo.view.setup.strips[stereoStrip].color=7;
    std::ofstream configSettings(directory/"config-demo.settings",std::ios::binary);
    configSettings<<encodeSettings(configDemo);
    require(bool(configSettings),"save isolated CONFIG settings");
}

void usbPreviewControls(const std::filesystem::path& root,const char* output) {
    using namespace x32;
    using namespace rackart;
    namespace fs=std::filesystem;
    struct Feeds final : UsbFeedTarget {
        UsbPlaybackFeed* player=nullptr;
        UsbRecordFeed* recorder=nullptr;
        void setPlayer(UsbPlaybackFeed* p) override { player=p; }
        void setRecorder(UsbRecordFeed* p) override { recorder=p; }
    } feeds;
    Rack rack;
    Mixer mix;
    Inputs inputs;
    UsbTransport transport(rack,feeds);
    rack.setLcdProfile(lcd::Profile::v4_13,mix);
    auto press=[&](ControlId id) {
        click(rack,controls[id].x,controls[id].y,mix);
        transport.apply(std::exchange(rack.usbAction,Rack::UsbAction::none),mix);
    };
    auto turn=[&](ControlId id,int n){rack.turn(controls[id].x,controls[id].y,n,mix);};
    auto frame=[&](const char* name,WORD second=0){
        if (output) captureUsbFrame(rack,mix,fs::path(output)/"frames"/(std::string(name)+".png"),second);
    };
    if (output) require(rack.load(),"load USB Preview assets");
    auto process=[&](unsigned pos,unsigned n) {
        rack.meters=renderPorts({},mix,inputs,0,pos,nullptr,nullptr,0,n,nullptr,nullptr,
                                nullptr,nullptr,{},nullptr,{},feeds.recorder,feeds.player).meters;
    };
    press(usbKey);
    press(enc5); require(!feeds.recorder,"record without drive is idle");
    frame("no-drive");
    rack.mountUsb(root);
    require(rack.tracks.empty(),"empty mounted drive");
    fs::create_directories(root/"Takes"/"Empty");
    press(usbKey); press(enc6); turn(enc6,1); press(enc6);
    require(rack.tracks.size()==1 && rack.tracks.front()=="..","nested empty directory has only parent");
    press(enc6); press(enc6);
    require(rack.tracks.size()==1 && rack.tracks.front()!="..","parent stops at drive root");
    press(pageRight); press(enc1); press(enc1); press(enc6);
    require(fs::equivalent(rack.recordFolder(),root) && !rack.utilityOpen(),"cancel recording folder");
    press(utilityKey); press(enc1); frame("select-folder"); press(enc2);
    require(fs::equivalent(rack.recordFolder(),root/"Takes") && !rack.utilityOpen(),"confirm recording folder via utility");

    // Distinct periodic sources make a restart or swapped channel detectable in the PCM.
    constexpr int periodLeft=120, periodRight=80;
    for (auto [side,period,amplitude] : {std::tuple{0,periodLeft,.25},std::tuple{1,periodRight,.5}}) {
        auto& clip=inputs.local[side];
        for (int i=0;i<period;++i) clip.push_back(float(amplitude*std::sin(math::tau<double>*i/period)));
    }
    mix.usbRecordRoutes={{{directOut,Tap::input},{directOut+1,Tap::input}}};
    mix.level(1).fader.setStep(0);
    turn(enc4,1); turn(enc5,8);
    require(mix.usbRecordRoutes[0].signal==directOut && mix.usbRecordRoutes[0].tap==Tap::input,
            "source and tap candidates do not reach the mixer");
    auto record=[&](unsigned frames,bool takeFrame=false) {
        press(pageLeft); press(enc5);
        require(rack.usbRecording && feeds.recorder,"physical RECORD attaches recorder");
        unsigned pos=0;
        while (pos<frames) {
            unsigned n=std::min<unsigned>(4096,frames-pos);
            process(pos,n);
            static_cast<UsbRecorder*>(feeds.recorder)->flush();
            pos+=n;
        }
        transport.tick(mix);
        if (takeFrame) frame("record");
        press(pageRight); press(enc1); press(utilityKey);
        require(!rack.utilityOpen(),"folder selection locked during recording");
        press(pageLeft); press(enc1);
        require(!feeds.recorder && !rack.usbRecording,"physical STOP finishes the file");
        press(pageRight);
        return root/rack.loadedTrack;
    };
    const unsigned length=6*mix.rate()+blockSize;
    const auto stereo=record(length,true);
    auto checkFile=[&](const fs::path& path,unsigned count,int leftSource) {
        auto left=readWav(path,0,true), right=readWav(path,1,true);
        require(left.rate==mix.rate() && left.size()==count && right.size()==count,"recorded stereo WAV rate and duration");
        auto sample=[&](int side,unsigned i) {
            const auto& clip=inputs.local[side];
            return toPcm(clip[i%clip.size()])/32768.f;
        };
        for (unsigned i=0;i<count;++i)
            require(left[i]==(leftSource<0 ? 0.f : sample(leftSource,i)) && right[i]==sample(1,i),
                    "recorded PCM follows committed source and tap independently");
    };
    checkFile(stereo,length,0);
    turn(enc4,1); press(enc4); turn(enc5,8);
    const auto assigned=record(blockSize);
    checkFile(assigned,blockSize,1);
    turn(enc5,8); press(enc5);
    const auto tapped=record(blockSize);
    checkFile(tapped,blockSize,-1);
    require(stereo!=assigned && assigned!=tapped,"new take gets a fresh name");
    checkFile(stereo,length,0);
    press(enc2); turn(enc2,-4); turn(enc5,1); press(enc5);
    require(mix.usbRecordRoutes[1].followMute && mix.usbRecordRoutes[0].tap==Tap::postFader &&
            mix.usbTrimHalfDb[0]==0 && mix.usbTrimHalfDb[1]==-4,"right trim and mute-follow tap are independent");
    Settings settings;
    settings.mixer=mix;
    auto restored=decodeSettings(encodeSettings(settings)).mixer;
    require(restored.usbRecordRoutes[1].position()==1 && restored.usbTrimHalfDb[1]==-4,"input +M persists");
    turn(enc4,listenL-directOut-1); press(enc4); turn(enc5,4); press(enc5);
    require(mix.usbRecordRoutes[1].signal==listenL && mix.usbRecordRoutes[1].position()==1,"monitor has no adjustable tap");

    press(pageLeft); press(enc6); // Open Takes in the playback browser.
    turn(enc6,2); press(enc6);
    require(rack.usbPlaying && root/rack.loadedTrack==stereo,"PLAY TRACK starts the chosen file");
    process(0,blockSize);
    require(rack.meters.usbPlay[0]==.25f && rack.meters.usbPlay[1]==.5f,"stereo playback meters");
    turn(enc6,1);
    require(root/rack.loadedTrack==stereo && feeds.player,"scroll leaves playing file attached");
    auto pos=static_cast<UsbPlayer*>(feeds.player)->position();
    press(enc2);
    require(rack.usbPaused && !feeds.player,"pause detaches the audio callback");
    process(pos,blockSize);
    require(rack.meters.usbPlay==std::array<float,2>{},"silence while paused");
    frame("pause");
    press(enc2);
    require(static_cast<UsbPlayer*>(feeds.player)->position()==pos,"resume at exact sample");
    press(enc4);
    require(static_cast<UsbPlayer*>(feeds.player)->position()==pos+5*mix.rate(),"fast forward five seconds");
    press(enc3);
    require(static_cast<UsbPlayer*>(feeds.player)->position()==pos,"rewind five seconds");
    press(utilityKey); require(!rack.utilityOpen(),"folder picker locked during playback");
    press(enc4); press(enc4); transport.tick(mix);
    require(!feeds.player && !rack.usbPlaying,"single mode stops at EOF");
    press(pageRight); press(enc6); press(pageLeft); press(enc2);
    turn(enc6,-100); press(enc6); // Browse the root while a file in Takes is playing.
    press(enc4); press(enc4); transport.tick(mix);
    require(root/rack.loadedTrack==assigned && rack.usbPlaying,"folder mode advances in the playing file's directory");
    process(0,blockSize); transport.tick(mix);
    process(0,blockSize); transport.tick(mix);
    require(!feeds.player,"folder playback stops after last WAV");
    std::ofstream(root/"broken.wav")<<"broken";
    press(usbKey); turn(enc6,1);
    bool rejected=false;
    try { press(enc6); } catch (const std::runtime_error&) { rejected=true; }
    require(rejected && !feeds.player,"unreadable track is not attached");
    rack.mountUsb({}); rack.mountUsb(root);
    require(rack.loadedTrack.empty() && rack.tracks.size()==2,"remount clears the previous session");
    const auto mp3=root/"01 Music.MP3";
    fs::copy_file(fs::path(__FILE__).parent_path()/"fixtures"/"stereo-vbr.mp3",mp3);
    fs::copy_file(stereo,root/"02 Music.wav");
    rack.mountUsb(root);
    turn(enc6,1); press(enc6);
    require(rack.loadedTrack==mp3.filename() && rack.usbPlaying,"USB browses and plays uppercase MP3");
    process(0,blockSize);
    require(rack.meters.usbPlay[0]>.1f && rack.meters.usbPlay[1]>.2f,"MP3 reaches USB L/R");
    press(enc4); transport.tick(mix);
    require(rack.loadedTrack=="02 Music.wav" && rack.usbPlaying,"folder mode advances from MP3 to WAV");
    press(enc1);
    if (output) {
        usbReferenceFrames(output,root,stereo);
    }
}
void usbRecorderControls(const char* output) {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer mix;
    rack.setLcdProfile(lcd::Profile::classic, mix);
    auto press=[&](ControlId id){click(rack,controls[id].x,controls[id].y,mix);};
    auto turn=[&](ControlId id,int n){rack.turn(controls[id].x,controls[id].y,n,mix);};
    auto folder=std::filesystem::temp_directory_path()/("x32-usb-"+std::to_string(GetCurrentProcessId()));
    require(std::filesystem::create_directory(folder),"create private USB test directory");
    std::filesystem::path file;
    {
        UsbRecorder rec(folder,x32::sampleRate48k);
        Plane left{}, right{};
        left.fill(.25f); right.fill(-.5f);
        for (int i=0; i<2200; ++i) {
            rec.append(left.data(),right.data(),blockSize);
            rec.flush();
        }
        rec.finish();
        file=rec.path;
        UsbPlayer player(file,x32::sampleRate48k);
        require(player.frames==2200*blockSize, "USB recording retains all frames");
        for (int i=0; i<2150; ++i) {
            player.waitBuffered(blockSize);
            player.read(left,right,blockSize);
            require(left.back()==.25f && right.back()==-.5f, "stream stereo through ring wrap");
        }
        player.seek(0);
        mix.usbRecordRoutes = {{{directOut+38,Tap::preEq},{directOut+39,Tap::preEq}}};
        auto levels=renderPorts({},mix,{},0,0,nullptr,nullptr,0,blockSize,nullptr,nullptr,nullptr,
                                nullptr,{},nullptr,{},nullptr,&player);
        require(levels.meters.usbRecord[0]==.25f && levels.meters.usbRecord[1]==.5f &&
                levels.meters.usbPlay==levels.meters.usbRecord, "WAV feeds USB L/R strips and recorder meters");
        mix.usbRecordRoutes = {{{mainL},{mainR}}};
        player.seek(player.frames-1);
        player.read(left,right,blockSize);
        require(left[0]==.25f && right[0]==-.5f && left[1]==0 && right[1]==0 &&
                player.position()==player.frames,"seek, zero pad and stop at end");
    }
    rack.mountUsb(folder);
    press(usbKey);
    if (output) {
        std::filesystem::create_directories(std::filesystem::path(output)/"frames");
        require(rack.load(),"load rack assets for capture");
        captureUsbFrame(rack,mix,std::filesystem::path(output)/"frames"/"classic-home.png");
        press(pageRight);
        captureUsbFrame(rack,mix,std::filesystem::path(output)/"frames"/"classic-config.png");
        press(pageLeft);
    }
    require(!rack.tracks.empty(),"list recorded WAV");
    press(enc6); require(rack.usbAction==Rack::UsbAction::playSelected,"play highlighted track");
    press(pageRight); press(enc2); turn(enc2,-6); turn(enc3,1); turn(enc4,3); turn(enc5,-2); press(enc6);
    require(mix.usbRecordRoutes[0].signal==mainL && mix.usbRecordRoutes[1].signal==busOut+3 &&
            mix.usbRecordRoutes[1].tap==Tap::postEq && mix.usbTrimHalfDb[1]==-6 && mix.playbackFolder,
            "LCD sets right recording route, trim, tap and folder playback");
    Settings settings{};
    settings.mixer=mix;
    auto restored=decodeSettings(encodeSettings(settings)).mixer;
    require(restored.usbTrimHalfDb==mix.usbTrimHalfDb && restored.usbRecordRoutes[1].signal==busOut+3 &&
            restored.usbRecordRoutes[1].tap==Tap::postEq && restored.playbackFolder, "USB setup round trip");
    require(rack.usbDriveAt(driveX, driveY+driveHeight-2), "USB drive extends below the port");
    rack.mountUsb({});
    require(!rack.usbDriveAt(driveX, driveY) && rack.tracks.empty() && rack.loadedTrack.empty(),
            "eject clears the drive and recorder track list");
    std::filesystem::remove(file);
    usbPreviewControls(folder,output);
    std::filesystem::remove_all(folder);
}

void utilityAndEffects() {
    using namespace x32;
    using namespace rackart;
    Rack rack;
    Mixer m;
    auto press=[&](ControlId id){click(rack,controls[id].x,controls[id].y,m);};
    auto turn=[&](ControlId id,int n){rack.turn(controls[id].x,controls[id].y,n,m);};
    press(effectsKey);
    int assigned=m.effects[0].type;
    turn(enc5,-50);
    require(m.effects[0].type==assigned,"FX type is pending");
    press(enc5);
    require(m.effects[0].type==0,"assign Hall to first FX slot");
    m.fxFeed[0]=4;
    turn(enc1,3);
    require(m.fxFeed[0]==4,"FX source is pending");
    press(enc1);
    require(m.fxFeed[0]==7 && m.fxFeed[1]!=7,"assign left source independently");
    press(enc3);
    require(!m.level(fxStrip).on,"FX return mute reaches mixer");
    turn(enc6,7);
    m.assignInsert(0,15);
    press(enc3);
    require(m.channel(0).processing.insertOn,"FX insert follows channel configuration");
    turn(enc5,-99); press(enc5);
    require(effectTypes[m.effects[7].type].insertSlot,"FX8 accepts insert types only");
    press(enc6);
    require(rack.view().tab==8,"enter FX8 from overview");
    auto oldParameter=m.effects[7].values[6];
    press(layerDown);
    turn(enc1,3);
    require(m.effects[7].values[6]!=oldParameter,"FX encoder edits second layer");
    press(layerUp);
    press(utilityKey);
    require(rack.view().page==libraryKey && rack.view().tab==1 && rack.view().fxSlot==7,"FX8 library shortcut");
    press(utilityKey);
    require(rack.view().page==effectsKey && rack.view().tab==8,"return to FX8");
    press(pageLeft); press(enc6);
    require(rack.view().tab==0 && rack.view().fxSlot==6,"editor returns to its highlighted slot");
    press(routingKey); press(utilityKey);
    require(rack.view().page==libraryKey && rack.view().tab==2,"routing home opens routing presets");
    press(utilityKey);
    require(rack.view().page==routingKey && rack.view().tab==0,"routing context restored");
    press(homeKey);
    for (int i=0;i<4;++i) press(pageRight);
    press(layerDown);
    m.channel(0).processing.bands[1].gain=31;
    m.headAmp[1]=65;
    m.channel(1).sends[0].level.fader.setStep(431);
    press(utilityKey); press(enc5);
    m.channel(0).processing.bands[1].gain=2;
    turn(channelSelect,1); press(channelSelect);
    press(enc6);
    turn(enc3,99); press(enc3); press(enc6);
    auto eqPreset=rack.library()[0][99];
    require(eqPreset && eqPreset->nodes.find("eq/2 ")!=std::string::npos &&
            eqPreset->nodes.find("mix")==std::string::npos && eqPreset->nodes.find("headamp")==std::string::npos,
            "Utility EQ preset contains only equalizer nodes");
    press(utilityKey);
    require(m.channel(1).processing.bands[1].gain==31 && m.headAmp[1]==65 &&
            m.channel(1).sends[0].level.fader.step()==431,"Utility copies an EQ snapshot only");
    require(rack.view().page==homeKey && rack.view().tab==4 && rack.view().layer==1,"Utility preserves EQ layer");
    for (auto page : {metersKey,setupKey,monitorKey,libraryKey}) {
        press(page); press(pageRight);
        int tab=rack.view().tab;
        press(utilityKey);
        require(rack.view().page==page && rack.view().tab==tab,"unassigned Utility preserves tab");
    }
    Settings state;
    state.view.page=effectsKey; state.view.tab=8; state.view.fxSlot=7;
    state.mixer=m;
    auto restored=decodeSettings(encodeSettings(state));
    rack.restoreView(restored.view,restored.mixer);
    require(rack.view().tab==8 && rack.view().fxSlot==7 &&
            restored.mixer.effects[7].type==m.effects[7].type,"restore FX8 and assigned type");
}
void oscRemoteUpdates() {
    x32::Mixer mixer;
    mixer.level(0).on = true;
    HWND window = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "OSC test window");
    auto rack=std::make_unique<Rack>();
    auto& setup=rack->consoleSetup();
    Osc osc;
    auto syncCable = [&](unsigned short port) { osc.syncCable(window, WM_APP + 12, *rack, GetTickCount64(), port); };
    syncCable(0);
    require(!osc.port(), "empty Ethernet jack has no listener");
    setup.setDhcp(false);
    setup.addresses[0] = {127,0,0,1};
    setup.addresses[1] = {255,0,0,0};
    rack->setEthernetCable(true);
    syncCable(0);
    require(osc.port() && !osc.hasRemoteClient(GetTickCount64()), "Ethernet cable opens an idle listener");
    SOCKET first = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKET second = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    require(first != INVALID_SOCKET && second != INVALID_SOCKET, "create remote clients");
    sockaddr_in server{};
    server.sin_family = AF_INET; server.sin_port = htons(osc.port()); server.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    auto field = [](std::string value) { value.resize((value.size()+4)&~size_t(3), '\0'); return value; };
    auto send = [&](SOCKET client, const std::string& value) {
        require(sendto(client, value.data(), int(value.size()), 0, reinterpret_cast<sockaddr*>(&server), sizeof(server)) == int(value.size()), "send OSC request");
        Sleep(5); osc.poll(mixer, setup);
    };
    auto receive = [&](SOCKET client, int timeout) {
        fd_set readable; FD_ZERO(&readable); FD_SET(client, &readable);
        timeval wait{timeout/1000, (timeout%1000)*1000};
        if (select(0, &readable, nullptr, nullptr, &wait) != 1) return std::string{};
        char bytes[4096]; int n = recv(client, bytes, sizeof(bytes), 0);
        return n > 0 ? std::string(bytes, n) : std::string{};
    };
    server.sin_addr.s_addr = htonl(INADDR_LOOPBACK + 1);
    send(first, field("/xinfo"));
    require(receive(first, 75).empty(), "discovery ignores other local destinations");
    server.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    send(first, field("/xinfo"));
    require(receive(first, 500).find(field("127.0.0.1")) != std::string::npos && !osc.hasRemoteClient(GetTickCount64()),
            "discovery advertises the configured endpoint and leaves the link indicator idle");
    auto word=[](int value) {
        uint32_t net=htonl(value);
        return std::string(reinterpret_cast<const char*>(&net),4);
    };
    auto digits=[](int value,size_t width) {
        auto text=std::to_string(value);
        return std::string(width-text.size(),'0')+text;
    };
    std::vector<std::pair<std::string,std::string>> sync;
    for (auto path:{"/config/amixenable/X","/config/amixenable/Y","/ch/08/automix/group",
                    "/config/dp48/link/24","/config/dp48/assign/48","/outputs/p16/16/iQ/model"})
        sync.emplace_back(path,field(",i")+word(0));
    sync.emplace_back("/ch/01/automix/weight",field(",f")+word(0x3f000000));
    sync.emplace_back("/-prefs/name",field(",s")+field("X32 V-Rack"));
    for (int i=14;i<=64;++i)
        sync.emplace_back("/fx/3/par/"+digits(i,2),field(",f")+word(0));
    for (auto strip:{"/mtx/01","/mtx/06","/main/st","/main/m"})
        for (auto group:{"/grp/mute","/grp/dca"})
            sync.emplace_back(std::string(strip)+group,field(",i")+word(0));
    sync.emplace_back("/-prefs/rta/decay",field(",f")+word(0x3eaaaaab));
    sync.emplace_back("/-prefs/rta/peakhold",field(",i")+word(0));
    for (char bank='A';bank<='C';++bank) for (int i=1;i<=12;++i)
        sync.emplace_back(std::string("/config/userctrl/")+bank+(i<=4 ? "/enc/" : "/btn/")+std::to_string(i),
                          field(",s")+field("-"));
    for (auto key:{"URECtracks","URECsdsel","URECplayb","URECrout"})
        sync.emplace_back(std::string("/-prefs/card/")+key,field(",i")+word(0));
    for (int i=0;i<40;++i) {
        int index=i<16 ? i : (i<32 ? 32+i-16 : -1);
        sync.emplace_back("/-ha/"+digits(i,2)+"/index",field(",i")+word(index));
    }
    for (int i=0;i<128;++i) {
        auto path="/headamp/"+digits(i,3);
        // 0 dB in the -12..+60 dB range, as an OSC float.
        sync.emplace_back(path+"/gain",field(",f")+word(0x3e2aaaab));
        sync.emplace_back(path+"/phantom",field(",i")+word(0));
    }
    for (int i=1;i<=100;++i) {
        sync.emplace_back("/-urec/marker/"+digits(i,3)+"/time",field(",i")+word(0));
        sync.emplace_back("/-urec/session/"+digits(i,3)+"/name",field(",s")+field(""));
    }
    for (int i=1;i<=999;++i) {
        auto path="/-usb/dir/"+digits(i,3);
        for (auto key:{"/name","/type"}) sync.emplace_back(path+key,field(",s")+field(""));
    }
    for (size_t start=0;start<sync.size();start+=24) {
        auto end=std::min(start+24,sync.size());
        for (size_t i=start;i<end;++i) {
            auto packet=field(sync[i].first);
            require(sendto(first,packet.data(),int(packet.size()),0,reinterpret_cast<sockaddr*>(&server),
                           sizeof(server))==int(packet.size()),"send mobile synchronization query");
        }
        Sleep(5);
        osc.poll(mixer,setup);
        for (size_t i=start;i<end;++i)
            require(receive(first,500)==field(sync[i].first)+sync[i].second,"typed mobile synchronization reply");
    }
    mixer.playback=true;
    send(first,field("/-ha/21/index"));
    require(receive(first,500)==field("/-ha/21/index")+field(",i")+word(-1),"card source has no preamp");
    mixer.playback=false;
    send(first,field("/node")+field(",s")+field("-libs/ch/100"));
    require(receive(first,500)==field("node")+field(",s")+
            field("/-libs/ch/100 100 \"\" 0 %0000000000000000 0\n"),"read empty library slot over UDP");
    send(first,field("/node")+field(",s")+field("-show/showfile/cue/499"));
    require(receive(first,500)==field("node")+field(",s")+
            field("/-show/showfile/cue/499 0 \"\" 0 -1 -1 0 1 0 0\n"),"read last empty cue over UDP");
    send(first, field("/xremote"));
    require(osc.hasRemoteClient(GetTickCount64()) && !osc.hasRemoteClient(GetTickCount64() + 10000),
            "link indicator follows the remote subscription lifetime");
    send(second, field("/xremote") + field(","));
    osc.sendChanges(mixer, setup);
    require(receive(first, 20).empty(), "subscription does not send an unsolicited snapshot");
    mixer.level(0).on = false;
    Sleep(55); osc.sendChanges(mixer, setup);
    auto expected = field("/ch/01/mix/on") + field(",i") + std::string(4, '\0');
    require(receive(first, 500) == expected && receive(second, 500) == expected, "panel mute reaches both remote clients");
    Sleep(55); osc.sendChanges(mixer, setup);
    require(receive(first, 20).empty(), "unchanged mute is not retransmitted");
    mixer.level(0).on = true;
    Sleep(55); osc.sendChanges(mixer, setup);
    expected.back() = 1;
    require(receive(first, 500) == expected && receive(second, 500) == expected, "unmute reaches both remote clients");
    auto integer=[&](const std::string& path,int value){return field(path)+field(",i")+word(value);};
    auto sub=[&](const std::string& alias,const std::string& path,int first,int last){
        return field("/formatsubscribe")+field(",ssiii")+field(alias)+field(path)+word(first)+word(last)+word(1);
    };
    auto node=[&](const std::string& path){return field("/node")+field(",s")+field(path);};
    auto line=[&](const std::string& text){return field("node")+field(",s")+field(text+"\n");};
    SOCKET reader=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    send(reader,node("ch/01/config"));
    auto original=receive(reader,500);
    setup.strips[0].name="Vocal";
    setup.strips[0].color=4;
    mixer.setSolo(1,true);
    mixer.monitorMute=true;
    mixer.oscillator.enabled=true;
    mixer.talkActiveB=true;
    mixer.sourceTrimHalfDb=18;
    rack->displayStrip=2;
    Sleep(55); osc.sendChanges(mixer,setup);
    auto drain=[&](SOCKET client){
        std::set<std::string> packets;
        for (auto v=receive(client,50);!v.empty();v=receive(client,10)) packets.insert(v);
        return packets;
    };
    auto firstChanges=drain(first);
    require(firstChanges==drain(second) &&
            firstChanges.count(field("/ch/01/config/name")+field(",s")+field("Vocal")) &&
            firstChanges.count(integer("/ch/01/config/color",4)) && firstChanges.count(integer("/-stat/solosw/02",1)) &&
            firstChanges.count(integer("/-stat/solo",1)) && firstChanges.count(integer("/-stat/selidx",2)) &&
            firstChanges.count(integer("/config/solo/mute",1)) && firstChanges.count(integer("/-stat/osc/on",1)) &&
            firstChanges.count(integer("/-stat/talk/B",1)), "Edit receives console and strip state on both clients");
    send(reader,node("ch/01/config"));
    auto current=receive(reader,500);
    require(!original.empty() && original!=current && current.find("Vocal")!=current.npos,"node cache follows panel edits");

    send(reader,sub("hidden/prefs","/-prefs/clockrate",0,0));
    for (int rate:{0,1,0}) {
        if (rate==1) {
            send(reader,integer("/-action/setsrate",2));
            require(receive(reader,500)==integer("/-action/setsrate",2),"Edit selects 44.1 kHz");
        } else mixer.rateIndex=0;
        Sleep(55); osc.sendChanges(mixer,setup);
        osc.sendMeters({}, {}, mixer,setup,0);
        std::string payload(8,'\0'); payload[0]=8; payload[4]=char(rate);
        require(receive(reader,500)==field("hidden/prefs")+field(",b")+word(8)+payload,
                "hidden/prefs carries the live sample rate in little endian");
        send(reader,field("/-prefs/clockrate"));
        require(receive(reader,500)==integer("/-prefs/clockrate",rate) && mixer.rate()==(rate ? x32::sampleRate44k1 : x32::sampleRate48k),
                "Edit query agrees with the audio rate");
    }
    send(reader,integer("/-prefs/clockrate",1)); receive(reader,500);
    send(reader,integer("/-action/setsrate",1));
    require(receive(reader,500)==integer("/-action/setsrate",1) && mixer.rate()==x32::sampleRate48k,"Edit selects 48 kHz");
    send(reader,integer("/-prefs/clockrate",2));
    require(receive(reader,20).empty() && mixer.rate()==x32::sampleRate48k,"invalid rate preserves current mode");
    send(reader,field("/unsubscribe")+field(",s")+field("hidden/prefs"));
    const std::string clockState="/-stat/aes50/state";
    send(reader,sub("hidden/states",clockState,0,0));
    for (int source:{0,1,2,3,0}) {
        auto selectClock=integer("/-prefs/clocksource",source);
        send(reader,selectClock);
        require(receive(reader,500)==selectClock,"Edit selects clock source");
        int flags=source==0 ? 0x1f : 0x0f;
        send(reader,field(clockState));
        require(receive(reader,500)==integer(clockState,flags),"both AES50 ports are disconnected; only Local locks");
        Sleep(55);
        osc.sendMeters({}, {}, mixer,setup,0);
        std::string payload(8,'\0'); payload[0]=8; payload[4]=char(flags);
        require(receive(reader,500)==field("hidden/states")+field(",b")+word(8)+payload,
                "Edit receives both disconnected ports and the current clock lock");
    }
    send(reader,field("/unsubscribe")+field(",s")+field("hidden/states"));
    send(reader,sub("hidden/solo","/-stat/solosw/**",1,2));
    osc.sendMeters({}, {}, mixer,setup,0);
    std::string solos(12,'\0'); solos[0]=12; solos[8]=1;
    require(receive(reader,500)==field("hidden/solo")+field(",b")+word(12)+solos,"indexed solo format subscription");
    send(reader,field("/unsubscribe")+field(",s")+field("hidden/solo"));

    send(reader,field("/showdump")+field(","));
    require(receive(reader,500).find("/-show/showfile/show ")!=std::string::npos && receive(reader,20).empty(),
            "empty show has exactly one header");
    x32::Show show;
    show.name="Live";
    show.current=99;
    auto& slot=show.slots[99]; slot.name="Encore"; slot.mix=std::make_shared<x32::SceneMix>();
    slot.safes=1; slot.skip=1; slot.midi={1,2,12,0};
    rack->restoreShow(show,true);
    send(reader,field("/formatsubscribe")+field(",ssssiii")+field("hidden/states")+field("/-usb/path")+
                field("/ch/01/config/name")+field("/-show/prepos/current")+word(0)+word(0)+word(1));
    osc.sendMeters({}, {}, mixer,setup,0);
    std::string mixed(72,'\0');
    mixed[0]=72;
    mixed.replace(36,5,"Vocal");
    mixed[68]=99;
    require(receive(reader,500)==field("hidden/states")+field(",b")+word(72)+mixed,
            "empty and nonempty subscription strings occupy 32 bytes before selected scene");
    send(reader,field("/unsubscribe")+field(",s")+field("hidden/states"));
    send(reader,field("/showdump"));
    require(receive(reader,500)==line("/-show/showfile/show \"Live\" 0 0 0 0 0 0 0 0 0 0 \"X32-Edit 4.00\"") &&
            receive(reader,500)==line("/-show/showfile/cue/099 10000 \"Encore\" 1 99 -1 1 3 12 0") &&
            receive(reader,500)==line("/-show/showfile/scene/099 \"Encore\" \"\" %100000000 1"),
            "showdump carries sparse scene and cue metadata");
    Sleep(55); osc.sendChanges(mixer,setup);
    require(drain(first).count(line("/-show/showfile/scene/099 \"Encore\" \"\" %100000000 1")),
            "saved scene appears in connected Edit");
    show.slots[99].name="Finale";
    rack->restoreShow(show,true);
    Sleep(55); osc.sendChanges(mixer,setup);
    auto renamed=drain(first);
    require(renamed.count(line("/-show/showfile/scene/099 \"Finale\" \"\" %100000000 1")) &&
            renamed.count(line("/-show/showfile/cue/099 10000 \"Finale\" 1 99 -1 1 3 12 0")),
            "renamed scene and cue reach connected Edit");
    rack->restoreShow({},true);
    Sleep(55); osc.sendChanges(mixer,setup);
    require(drain(first).count(line("/-show/showfile/scene/099 \"\" \"\" %000000000 0")),
            "deleted scene clears its slot on connected Edit");

    send(reader,integer("/-action/setrtasrc",99)); receive(reader,500);
    send(reader,field("/batchsubscribe")+field(",ssiii")+field("meters/15")+field("/meters/15")+word(1)+word(1)+word(1));
    auto tap=osc.rtaTap(mixer,0);
    require(tap==x32::RtaTap{1,false},"Edit selects post-EQ of its channel");
    x32::MeterLevels meters;
    meters.rtaTap=tap; meters.rta[35]=122;
    osc.sendMeters(meters,{},mixer,setup,0);
    auto spectrum=receive(reader,500);
    std::string blob=field("meters/15")+field(",b")+word(204);
    blob.append(1,char(50)); blob.append(3,'\0');
    for (int i=0;i<100;++i) {blob.push_back(0);blob.push_back(i==35 ? char(250) : char(128));}
    require(spectrum==blob,"100 signed little-endian bands in a 50-word RTA blob");
    send(reader,integer("/-action/setrtasrc",0)); receive(reader,500);
    require(osc.rtaTap(mixer,1)==x32::RtaTap{0,true},"explicit pre-EQ source");
    send(reader,field("/unsubscribe")+field(",s")+field("meters/15"));
    require(osc.rtaTap(mixer,0).strip<0,"unsubscribing stops remote DSP");
    send(reader,field("/batchsubscribe")+field(",ssiii")+field("meters/16")+field("/meters/16")+word(1)+word(1)+word(1));
    meters.automixReduction[7]=20.f*std::log10(2.f);
    osc.sendMeters(meters,{},mixer,setup,0);
    auto gains=receive(reader,500);
    require(gains.size()==field("meters/16").size()+field(",b").size()+8+192 &&
            gains.substr(gains.size()-16)==std::string(15,'\0')+char(0xff),
            "Automix channel 8 half-gain encoded as signed little-endian Q8 log2");
    send(reader,field("/unsubscribe")+field(",s")+field("meters/16"));
    // Массовое изменение, как при recall: отслеживаем каждый адрес на обеих подписках.
    drain(first); drain(second);
    for (auto& linked:mixer.links) linked=false;
    std::set<std::string> expectedStrips;
    for (int id=0;id<x32::stripCount;++id) {
        const auto n=[](int v){return (v<10 ? "0" : "")+std::to_string(v);};
        std::string base;
        if (id<x32::auxStrip) base="/ch/"+n(id+1);
        else if (id<x32::fxStrip) base="/auxin/"+n(id-x32::auxStrip+1);
        else if (id<x32::busStrip) base="/fxrtn/"+n(id-x32::fxStrip+1);
        else if (id<x32::matrixStrip) base="/bus/"+n(id-x32::busStrip+1);
        else if (id<x32::stereoStrip) base="/mtx/"+n(id-x32::matrixStrip+1);
        else if (id<x32::dcaStrip) base=id==x32::stereoStrip ? "/main/st" : "/main/m";
        else base="/dca/"+std::to_string(id-x32::dcaStrip+1);
        auto& tag=setup.strips[id];
        tag.name="bulk"+std::to_string(id);
        expectedStrips.insert(field(base+"/config/name")+field(",s")+field(tag.name));
        mixer.level(id).fader.setStep(id+100);
        auto path=base+(id<x32::dcaStrip ? "/mix/fader" : "/fader");
        bool changed=false;
        expectedStrips.insert(oscReply(field(path),mixer,changed,&setup));
    }
    std::set<std::string> batches[2];
    Sleep(55);
    for (int pass=0;pass<20;++pass) {
        osc.sendChanges(mixer,setup);
        auto a=drain(first),b=drain(second);
        batches[0].insert(a.begin(),a.end()); batches[1].insert(b.begin(),b.end());
        if (a.empty() && b.empty()) break;
    }
    for (auto& batch:batches) require(std::includes(batch.begin(),batch.end(),expectedStrips.begin(),expectedStrips.end()),
        "all 80 strip names and faders reach each client across multiple send batches");
    auto exchange=[&](const std::string& packet) {
        send(reader,packet);
        return receive(reader,100);
    };
    auto upload=[&](std::string value) {
        auto packet=field("/")+field(",s")+field(value+"\n");
        require(exchange(packet)==packet,"Edit advances after the exact write echo");
    };
    upload("ch/01/config \"Keys L\" 1 CYi 2");
    upload("ch/01/mix OFF -20 ON +0 OFF -oo");
    upload("config/routing/IN CARD1-8 AN9-16 AN17-24 AN25-32 AUX1-4");
    upload("-prefs/rta/visibility 70%");
    upload("config/fxlink ON ON ON ON");
    upload("fxrtn/01/mix ON 0 ON -100 OFF -oo");
    upload("fxrtn/02/mix ON 0 ON +100 OFF -oo");
    require(mixer.pan(x32::fxStrip)==0,"upload of a hard-panned stereo pair keeps both sides audible");
    auto label=field("/dca/8/config/name")+field(",s")+field("Voices");
    require(exchange(label)==label && exchange(field("/dca/8/config/name"))==label,"live Edit strip label");
    auto card=integer("/-prefs/card/USBmode",3);
    auto pref=integer("/-prefs/safe_masterlevels",0);
    require(exchange(card)==card && mixer.cardMode==3 && exchange(pref)==pref && !(setup.preferences & 128),
            "card and scene preferences are writable");
    require(exchange(node("ch/01/config"))==line("/ch/01/config \"Keys L\" 1 CYi 2") &&
            exchange(field("/ch/01/mix/on"))==integer("/ch/01/mix/on",0) &&
            mixer.record.banks[0]==x32::inputBank(16) && mixer.rta.visibility==10,
            "uploaded settings are read back from the live mix");
    for (int color=15;color>=0;--color) {
        auto packet=integer("/ch/01/config/color",color);
        require(exchange(packet)==packet && exchange(field("/ch/01/config/color"))==packet,
                "all strip colors survive OSC write echo and query");
    }
    auto savedLevel=mixer.level(0).fader.step();
    require(exchange(field("/")+field(",s")+field("ch/01/mix ON -10 INVALID")).empty() &&
            mixer.level(0).fader.step()==savedLevel && !mixer.level(0).on,
            "a rejected partial write preserves all fields");
    auto data=[&](std::string verb,std::string types,int row,std::string tail={},int status=1) {
        auto packet=field(verb)+field(types)+field("scene")+word(row)+tail;
        require(exchange(packet)==field(verb)+field(",si")+field("scene")+word(status),"scene command status");
    };
    data("/save",",siss",0,field("Opening")+field("sound check"));
    data("/save",",sissi",0,field("Opening")+field("sound check")+word(0));
    data("/copy",",siii",0,word(99)+word(0));
    data("/rename",",siss",99,field("Encore")+field("last song"));
    require(exchange(field("/-show/showfile/scene/099/notes"))==
            field("/-show/showfile/scene/099/notes")+field(",s")+field("last song"),"scene notes read back");
    upload("ch/01/mix ON 0 ON +0 OFF -oo");
    require(exchange(integer("/-show/prepos/current",99))==integer("/-show/prepos/current",99) &&
            rack->sceneSelection()==99 && rack->scenes().current==-1 && mixer.level(0).on,
            "highlighting a slot preserves the live mix");
    data("/load",",siii",99,word(0)+word(0));
    require(rack->scenes().current==99 && !mixer.level(0).on && mixer.level(0).fader.step()==savedLevel,
            "Edit 4.4 loads the slot on the panel and in the audio model");
    require(exchange(integer("/-action/doundo",1))==integer("/-action/doundo",1) && mixer.level(0).on &&
            rack->scenes().current==-1,"remote undo restores the mix and previous scene");
    auto protect=integer("/-show/showfile/show/chan16",1);
    require(exchange(protect)==protect,"Edit sets channel safes");
    auto safe=integer("/-show/showfile/scene/099/safes",256);
    require(exchange(safe)==safe && rack->scenes().slots[99].safes==1,"scene safe bits use wire order");
    data("/load",",si",99);
    require(mixer.level(0).on && rack->scenes().current==99,"recall respects protected channel");
    auto persisted=reopenShow(rack->scenes());
    require(persisted.slots[0].notes=="sound check" && persisted.slots[99].notes=="last song" &&
            persisted.current==99 && persisted.channels[0]==1,"OSC scenes and protection persist");
    data("/delete",",si",99);
    data("/load",",si",99,{},0);
    data("/copy",",sii",0,word(100),0);
    require(rack->scenes().current==-1 && rack->scenes().slots[0].mix && !rack->scenes().slots[99].mix &&
            exchange(integer("/-show/prepos/current",100)).empty(),"invalid and empty slots preserve the show");
    closesocket(reader);
    closesocket(first); closesocket(second);
    auto port = osc.port();
    setup.assignAddress(0, {192,0,2,99});
    syncCable(port);
    require(!osc.port() && !osc.hasRemoteClient(GetTickCount64()), "unassigned static IP closes OSC and drops clients");
    setup.assignAddress(0, {127,0,0,1});
    syncCable(port);
    require(osc.port() == port, "correcting the IP restores OSC with the cable still inserted");
    rack->setEthernetCable(false);
    syncCable(port);
    require(!osc.port() && !osc.hasRemoteClient(GetTickCount64()), "unplugging releases the port and clears clients");
    Osc other;
    require(other.open(window, WM_APP + 13, nullptr, port), "another listener can claim the unplugged port");
    rack->setEthernetCable(true);
    syncCable(port);
    require(!osc.port(), "occupied port stays unavailable");
    other.close();
    osc.syncCable(window, WM_APP + 12, *rack, GetTickCount64() + 1000, port);
    require(osc.port() == port && !osc.hasRemoteClient(GetTickCount64()), "replugging reopens the same port idle");
    osc.close(); DestroyWindow(window);
}
void oscMixes() {
    using namespace x32;
    Mixer m;
    x32::ConsoleSetup setup;
    auto field = [](std::string text) {
        text.resize((text.size() + 4) & ~size_t(3), char(0));
        return text;
    };
    {
        // Полная передача и повтор после прерывания используют тот же обработчик, что и UDP.
        auto source=std::make_unique<Mixer>();
        x32::ConsoleSetup original;
        original.strips[0].name="Sync test";
        source->channels[0].processing.eq=true;
        source->headAmp[2]=135;
        source->level(17).fader.setStep(421);
        source->setPan(fxStrip,-14);
        auto lines=mixNodeLines(*source,original);
        std::istringstream input(lines);
        int count=0;
        for (std::string line;std::getline(input,line);) {
            if (line.empty()) continue;
            auto packet=field("/")+field(",s")+field(line.substr(1)+"\n");
            bool wrote=false;
            require(oscReply(packet,m,wrote,&setup)==packet && wrote,"every modeled node accepts an Edit upload");
            if (++count==30) { input.clear(); input.seekg(0); }
        }
        require(count>1000 && mixNodeLines(m,setup)==lines,"full upload reads back identically after restart");
    }
    bool identityChanged = false;
    for (auto tags : {std::string{}, field(",")}) {
        auto identity = field("X32RACK") + field("4.06");
        require(oscReply(field("/xinfo") + tags, m, identityChanged) ==
                field("/xinfo") + field(",ssss") + field("127.0.0.1") + field("X32 V-Rack") + identity,
                "OSC discovery identity");
        require(oscReply(field("/info") + tags, m, identityChanged) ==
                field("/info") + field(",ssss") + field("V2.05") + field("osc-server") + identity,
                "OSC server identity");
        require(oscReply(field("/status") + tags, m, identityChanged) ==
                field("/status") + field(",sss") + field("active") + field("127.0.0.1") + field("X32 V-Rack"),
                "OSC connection status identifies the console selected during discovery");
    }
    require(!identityChanged, "OSC connection queries preserve the mix");
    auto node = [&](const std::string& path) {
        return oscReply(field("/node")+field(",s")+field(path),m,identityChanged,&setup);
    };
    auto nodeLine = [&](const std::string& line) { return field("node")+field(",s")+field(line+"\n"); };
    m.rta.visibility=3;
    require(node("-prefs/rta/visibility")==nodeLine("/-prefs/rta/visibility 35%"),"editor RTA sync");
    m.headAmp[2]=65;
    require(node("headamp/002")==nodeLine("/headamp/002 6.5 OFF"),"sync live preamp");
    require(node("headamp/127")==nodeLine("/headamp/127 +0.0 OFF"),"sync last remote preamp");
    require(node("headamp/128").empty() && !identityChanged,"node read bounds and side effects");
    auto write = [&](const char* path, const char* type, unsigned bits) {
        bool changed = false;
        auto net = htonl(bits);
        auto packet = field(path) + field(type);
        packet.append(reinterpret_cast<const char*>(&net), 4);
        auto reply = oscReply(packet, m, changed, &setup);
        require(changed && !reply.empty(), "OSC write accepted");
        changed = false;
        require(oscReply(field(path), m, changed, &setup) == reply && !changed, "OSC read back");
    };
    write("/config/solo/dimpfl",",i",1);
    require(m.dimPfl, "Remote PFL dim shares the LCD parameter");
    {
        Rack monitor;
        monitor.setLcdProfile(lcd::Profile::v4_13,m);
        const auto press = [&](rackart::ControlId id) {
            const auto& c=rackart::controls[id];
            click(monitor,c.x,c.y,m);
        };
        press(rackart::monitorKey);
        write("/config/solo/source",",i",4);
        press(rackart::enc6);
        require(m.monitorSource==4, "Idle source selection follows OSC");
        const auto& knob=rackart::controls[rackart::enc6];
        monitor.turn(knob.x,knob.y,-2,m);
        write("/config/solo/source",",i",6);
        press(rackart::enc6);
        require(m.monitorSource==2, "OSC source changes preserve an explicit pending selection");
        for (int i=0;i<3;++i) press(rackart::pageRight);
        const auto& typeKnob=rackart::controls[rackart::enc4];
        monitor.turn(typeKnob.x,typeKnob.y,1,m);
        monitor.turn(knob.x,knob.y,3,m);
        write("/config/osc/type",",i",2);
        write("/config/osc/dest",",i",x32::oscMainLR);
        press(rackart::enc4); press(rackart::enc6);
        require(m.oscillator.type==1 && m.oscillator.destination==3, "SET and ASSIGN retain explicit candidates across OSC");
        monitor.turn(typeKnob.x,typeKnob.y,-1,m);
        monitor.turn(knob.x,knob.y,-1,m);
        press(rackart::pageLeft); press(rackart::pageRight);
        write("/config/osc/type",",i",2);
        write("/config/osc/dest",",i",x32::oscMainR);
        press(rackart::enc4); press(rackart::enc6);
        require(m.oscillator.type==2 && m.oscillator.destination==x32::oscMainR, "PAGE discards candidates and idle selectors follow OSC");
    }
    {
        constexpr int fx3 = fxStrip + 4;
        const char* left = "/fxrtn/05/mix/pan";
        const char* right = "/fxrtn/06/mix/pan";
        auto echoSide = [&](const char* path) {
            bool changed = false;
            auto packet = oscReply(field(path),m,changed,&setup);
            require(!packet.empty() && !changed,"reading a stereo side preserves the balance");
            require(oscReply(packet,m,changed,&setup)==packet,"repeated stereo side is stable");
        };
        for (int balance : {-50,-14,0,17,50}) {
            m.setPan(fx3,balance);
            for (const char* path : {right,left,left,right}) {
                echoSide(path);
                require(m.pan(fx3)==balance,"partial and repeated sync preserves FX3 balance");
            }
        }
        m.setPan(fx3,0);
        write(left,",f",0);             // FX3L на левом краю.
        write(right,",f",0x3f800000);   // FX3R на правом краю.
        require(m.pan(fx3)==0,"factory stereo positions keep FX3 centred");
        write(right,",f",0x3f000000);   // Правая сторона в центре.
        require(m.pan(fx3)==-25,"editing the right side changes stereo balance");
        require(writeMixNode("fxrtn/05/mix","ON 0.0 ON -100 OFF -oo",m,setup) &&
                m.pan(fx3)==-25,"repeating a single mix node after a scalar edit preserves balance");
        write(right,",f",0x3f800000);
        require(m.pan(fx3)==0,"returning the right side to its edge centres the pair");
    }
    {
        write("/config/chlink/1-2",",i",1);
        write("/ch/01/mix/pan",",f",0x3e800000); // L50
        write("/ch/02/mix/pan",",f",0x3f400000); // R50
        require(m.sidePan(0)==-25 && m.sidePan(1)==25 && m.pan(0)==0,
                "Edit can narrow a linked pair from either side");
        require(writeMixNode("ch/02/mix","ON 0 ON +48 OFF -oo",m,setup) &&
                m.sidePan(0)==-25 && m.sidePan(1)==24, "mix node retains the exact other side");
        m.setPan(0,50);
        m.setPan(1,0);
        require(m.sidePan(1)-m.sidePan(0)==49,"common pan preserves an odd number of width steps");
        write("/ch/01/mix/pan",",f",0x3e800000);
        write("/ch/02/mix/pan",",f",0x3f000000);
        require(m.sidePan(0)==-25 && m.sidePan(1)==0, "scalar after node preserves the left side");
        write("/config/buslink/1-2",",i",1);
        write("/ch/02/mix/01/pan",",f",0x3e800000);
        write("/ch/01/mix/01/pan",",f",0x3f400000);
        require(m.sidePan(0,0)==25 && m.sidePan(1,0)==-25 && m.sidePan(0)==-25 && m.sidePan(1)==0,
                "stereo bus send has independent, reversible side positions");
        write("/ch/01/mix/01/panFollow",",i",1);
        require(m.effectiveSendPan(0,0)==-25 && m.effectiveSendPan(1,1)==0 && !m.send(0,2).panFollow,
                "OSC LR PAN follows both input sides for the selected send pair");
        require(decodeSettings(encodeSettings(Settings{m})).mixer.send(0,0).panFollow,
                "restore send LR PAN after restart");
        require(writeMixNode("ch/01/mix/01","ON 0 +50 PRE 0",m,setup) &&
                m.effectiveSendPan(0,0)==25 && m.effectiveSendPan(1,1)==-25,
                "send node switches back to the stored manual pans");
        require(writeMixNode("ch/02/mix","OFF -10 ON +24 OFF -oo",m,setup) &&
                !m.level(0).on && m.sidePan(0)==-25 && m.sidePan(1)==12,
                "right mix node applies shared mute and independent pan");
        require(writeMixNode("config/chlink/1-2","ON",m,setup) && m.sidePan(1)==12,
                "repeated link during sync preserves custom panning");
        write("/config/buslink/1-2",",i",0);
        write("/config/chlink/1-2",",i",0);
        require(m.pan(0)==-25 && m.pan(1)==12 && m.pan(0,0)==25 && m.pan(1,0)==-25,
                "unlink keeps edited main and send positions");
        write("/config/chlink/1-2",",i",1);
        require(m.sidePan(0)==-50 && m.sidePan(1)==50,"new link starts at stereo edges");
        require(writeMixNode("config/chlink/1-2","OFF",m,setup) && m.pan(0)==0 && m.pan(1)==0,
                "unlink centres an unedited hard-panned pair");
        write("/ch/01/mix/on",",i",1);
    }
    for (int number=1;number<=74;++number) {
        write("/ch/01/config/icon",",i",number);
        require(setup.strips[0].icon==number-1,"OSC icon number maps to panel index");
    }
    write("/dca/8/config/icon",",i",2);
    require(setup.strips[stripCount-1].icon==1,"DCA receives its own icon");
    bool fxChanged=false;
    require(!oscReply(field("/")+field(",s")+field("fx/1/source MIX2 M/C"),m,fxChanged).empty() && fxChanged,
            "write FX source node");
    fxChanged=false;
    require(oscReply(field("/node")+field(",s")+field("fx/1/source"),m,fxChanged)==
            field("node")+field(",s")+field("/fx/1/source MIX2 M/C\n") && !fxChanged,"read FX source node");
    auto fxBlock=oscReply(field("/fx/1/par"),m,fxChanged);
    require(!fxBlock.empty() && oscReply(fxBlock,m,fxChanged)==fxBlock && fxChanged,"whole FX parameter block");
    write("/fx/8/type",",i",30);
    require(m.effects[7].type==15,"FX5-8 use their own wire type order");
    write("/fx/1/type",",i",10);
    write("/fx/1/source/l",",i",17);
    write("/fx/1/par/03",",i",2);
    write("/fx/1/par/02",",f",0x3f000000);
    require(m.fxFeed[0]==17 && m.effects[0].delay.mode==2,"FX source and DSP parameters follow OSC");
    write("/config/userrout/in/32", ",i", 168);
    write("/config/userrout/out/48", ",i", 208);
    write("/config/routing/PLAY/25-32", ",i", 23);
    write("/config/routing/PLAY/AUX", ",i", 15);
    write("/config/routing/OUT/5-8", ",i", 31);
    write("/config/routing/routswitch", ",i", 1);
    require(m.input(31) == talkSource && m.xlrBanks[1] == Bank::userOut41 &&
            m.userOut.back() == 208, "OSC routes the external talk mic through Play");
    write("/config/routing/routswitch", ",i", 0);
    write("/config/routing/IN/AUX", ",i", 8);
    write("/config/routing/CARD/25-32", ",i", 24);
    write("/config/routing/AES50A/41-48", ",i", 21);
    write("/config/routing/AES50B/1-8", ",i", 22);
    write("/outputs/aux/06/src", ",i", directOut + 31);
    write("/outputs/main/16/pos", ",i", 5);
    write("/outputs/main/16/delay/on", ",i", 1);
    write("/outputs/main/16/delay/time", ",f", 0x3f800000);
    write("/outputs/aes/02/invert", ",i", 1);
    write("/outputs/p16/16/src", ",i", talkOut);
    require(m.record.auxRemap == 8 && m.digital[3] == Bank::auxMonitor && m.digital[9] == Bank::out9 &&
            m.digital[10] == Bank::p16_1 && m.outputs[auxPatch + 5].signal == directOut + 31 &&
            m.outputs[15].followMute && m.outputs[15].tap == Tap::postEq && m.outputDelays[15].on &&
            m.outputDelays[15].tenths == 5000 && m.outputs[aesPatch+1].invert &&
            m.outputs[p16Patch+15].signal == talkOut, "OSC edits the physical routing model");
    write("/config/mtxlink/5-6", ",i", 1);
    write("/main/st/mix/06/level", ",f", 0x3f800000);
    write("/main/st/mix/05/pan", ",f", 0);
    write("/main/st/mix/05/type", ",i", unsigned(Tap::preFader));
    write("/config/mono/mode", ",i", 1);
    write("/headamp/015/gain", ",f", 0x3f800000);
    write("/ch/01/gate/thr", ",f", 0x3f000000);
    write("/bus/16/insert/sel", ",i", 19);
    require(m.headAmp[15]==600 && m.channel(0).processing.gateThreshold==-400 &&
            m.channel(matrixStrip-1).processing.insert==19,"OSC and LCD share processing controls");
    write("/ch/01/eq/2/g", ",f", 0x3f800000);
    require(m.channel(0).processing.bands[1].gain == 60, "OSC EQ gain reaches HOME curve");
    write("/ch/01/gate/filter/type", ",i", 8);
    write("/ch/01/gate/keysrc", ",i", 64);
    write("/bus/16/dyn/ratio", ",i", 11);
    write("/bus/16/dyn/mix", ",f", 0x3f000000);
    write("/bus/16/dyn/auto", ",i", 1);
    require(m.channel(matrixStrip-1).processing.wetSteps==10 && m.channel(matrixStrip-1).processing.autoTime,"OSC parallel mix and auto");
    write("/mtx/01/eq/6/type", ",i", 13);
    write("/main/st/dyn/mgain", ",f", 0x3f800000);
    require(m.channel(0).processing.gateKey.source==64 && m.channel(0).processing.gateKey.filterType==8 &&
            m.channel(matrixStrip-1).processing.ratio==11 && m.channel(matrixStrip).processing.bands[5].type==13 &&
            m.channel(stereoStrip).processing.makeup==48,"OSC dynamics and crossover round trip");
    write("/fxrtn/08/grp/dca", ",i", 128);
    write("/ch/01/grp/mute", ",i", 33);
    write("/config/mute/1", ",i", 1);
    write("/config/mute/6", ",i", 1);
    write("/config/mute/1", ",i", 0);
    require(m.mutedGroups == 32 && m.channel(0).processing.muteMask == 33 && m.level(0).on,
            "OSC group switches preserve other groups, membership and local mute");
    write("/dca/8/on", ",i", 0);
    require(m.lcr && m.linked(matrixStrip + 5) && m.send(stereoStrip, 4).level.fader.step() == Fader::maxStep &&
            m.send(stereoStrip, 5).pan == -50 && m.channel(stereoStrip).taps[2] == Tap::preFader &&
            m.channel(busStrip - 1).dcaMask == 128 && !m.level(stripCount - 1).on, "OSC updates mixer");
    bool changed = false;
    require(oscReply(field("/main/st/mix/07/level"), m, changed).empty(), "reject matrix send seven");
}
void settings() {
    using namespace x32;
    Settings state;
    state.selected = matrixStrip + 5;
    state.panelStrip = dcaStrip + 1;
    state.mode = rackart::PanelMode::rear;
    state.audio.asio = true;
    state.audio.frames = 512;
    state.audio.inputName = "ASIO Test";
    state.audio.outputName = state.audio.inputName;
    state.files[0] = {std::filesystem::u8path(u8"Папка с пробелами/Трек.wav"), true};
    state.audio.cables.channel[cardIn + 31] = 6;
    state.audio.cables.channel[phones] = 14;
    for (int port : {xlrIn, rcaIn, auxOut}) {
        state.audio.cables.assign(port, 0);
        auto finish = state.audio.cables.rearFinish[port];
        state.audio.cables.assign(port, 1);
        require(state.audio.cables.rearFinish[port] == finish, "channel reassignment keeps the plug finish");
    }
    state.mixer.channels[busStrip + 1].sends[5].level.fader.setStep(682);
    state.mixer.outputs[p16Patch + 2] = {matrixOut + 3, Tap::preEq};
    state.mixer.digital[15] = Bank::p16_9;
    state.mixer.phantom[13] = true;
    state.mixer.links[x32::busStrip / 2] = true;
    state.mixer.setPan(x32::busStrip,15);
    state.mixer.send(x32::stereoStrip, 4).pan = -9;
    state.mixer.lcr = true;
    state.files.back().path = L"fx4.wav";
    Rack panel;
    click(panel, 28, 180, state.mixer);
    auto key = [&](rackart::ControlId id) {
        const auto& c = rackart::controls[id];
        click(panel, c.x, c.y, state.mixer);
    };
    key(rackart::metersKey);
    key(rackart::pageRight);
    key(rackart::muteGroupKey);
    key(rackart::enc6);
    state.view = panel.view();
    state.windowRect = {30, 40, 1200, 500};
    state.beforeZoom = {30, 40, 1200, 455};
    state.afterZoom = state.windowRect;
    state.audioRect = {50, 60, 700, 500};
    state.fullscreen = state.audioVisible = state.maximized = true;
    state.mixer.headAmp[0]=35;
    auto& p=state.mixer.channels[18].processing;
    p.reverse=p.delay=p.insertPost=p.insertOn=true;
    p.insert=19;
    p.muteMask=37;
    p.gateKey.source=62;
    p.wetSteps=7;
    p.autoTime=true;
    state.mixer.rta.eqSpec=true;
    p.dynKey.filter=true;
    state.mixer.channel(matrixStrip).processing.bands[0].type=13;
    state.mixer.channel(stereoStrip).processing.expand=true;
    auto eqView=state;
    eqView.view.page=rackart::homeKey;
    eqView.view.tab=4;
    eqView.view.layer=3;
    require(decodeSettings(encodeSettings(eqView)).view.layer==3,"restore fourth EQ layer");
    state.mixer.outputDelays[8] = {true, 341};
    state.mixer.outputs[aesPatch + 1] = {listenR, Tap::preEq, true, true};
    state.mixer.dimDb = -31;
    state.mixer.oscillator.destination = 21;
    state.mixer.oscillator.frequency[1] = 114;
    state.mixer.oscillator.enabled = true;
    state.mixer.monitorMono = state.mixer.talkDim[1] = true;
    state.mixer.playback = true;
    state.mixer.play.banks[3] = Bank::userIn25;
    state.mixer.play.auxRemap = 13;
    state.mixer.userIn[31] = 128;
    state.mixer.userOut[47] = 191;
    state.mixer.xlrBanks[1] = Bank::userOut41;
    state.mixer.record.auxRemap = 4;
    auto bytes = encodeSettings(state);
    auto restoredPatch = decodeSettings(bytes).mixer;
    require(restoredPatch.playback && restoredPatch.input(31) == aesB + 47 &&
            restoredPatch.play.auxRemap == 13 && restoredPatch.xlrBanks[1] == Bank::userOut41 &&
            restoredPatch.userOut[47] == 191, "restore both routing banks, user sources and XLR");
    auto asV12 = [](std::string bytes) {
        bytes.resize(bytes.rfind('\n')); // v34 library settings.
        bytes.resize(bytes.rfind('\n')); // v33 SETUP settings.
        bytes.resize(bytes.rfind('\n')); // v32 iQ settings.
        bytes.resize(bytes.rfind('\n')); // v31 meter settings.
        bytes.resize(bytes.rfind('\n')); // Поля маршрутизации версии 14.
        bytes.resize(bytes.rfind('\n'));
        bytes.replace(0, bytes.find('\n'), "X32Rack 12");
        return bytes;
    };
    auto v13 = bytes.substr(0, bytes.rfind('\n')); // Drop library fields.
    v13.resize(v13.rfind('\n')); // Drop SETUP fields.
    v13.resize(v13.rfind('\n')); // Drop iQ fields.
    v13.resize(v13.rfind('\n',v13.rfind('\n')-1));
    v13.replace(0, v13.find('\n'), "X32Rack 13");
    auto migratedRouting = decodeSettings(v13).mixer;
    require(migratedRouting.record.auxRemap == 11 && !migratedRouting.playback,
            "legacy Card Aux 1-4 migrates to the matching Record patch");
    auto v12 = asV12(bytes);
    require(!decodeSettings(v12).view.muteGroupsOpen, "v12 normal pages start without the overlay");
    auto legacyGroup = state;
    legacyGroup.view.page = rackart::muteGroupKey;
    auto migratedGroup = decodeSettings(asV12(encodeSettings(legacyGroup)));
    require(migratedGroup.view.page == rackart::homeKey && migratedGroup.view.muteGroupsOpen &&
            migratedGroup.view.tab == 0 && migratedGroup.view.layer == 0 && migratedGroup.mixer.mutedGroups == 32,
            "legacy MUTE GRP opens over HOME and preserves active groups");
    auto v11 = v12.substr(0, v12.rfind('\n'));
    v11.replace(0, v11.find('\n'), "X32Rack 11");
    require(decodeSettings(v11).mixer.cardMode == 0, "v11 setup defaults");
    auto v10 = v11.substr(0, v11.rfind('\n'));
    v10.replace(0, v10.find('\n'), "X32Rack 10");
    require(decodeSettings(v10).mixer.dimDb == -20, "v10 monitor defaults");
    auto v9 = v10.substr(0, v10.rfind('\n'));
    v9.replace(0, v9.find('\n'), "X32Rack 9");
    auto oldRouting = decodeSettings(v9).mixer;
    require(!oldRouting.outputDelays[8].on && oldRouting.outputs[p16Patch+2].signal == matrixOut+3,
            "v9 output routing is preserved with delay bypassed");
    auto v8 = v9.substr(0,v9.rfind('\n'));
    v8.replace(0,9,"X32Rack 8");
    require(decodeSettings(v8).mixer.channels[18].processing.wetSteps==20,"v8 retains full wet mix");
    auto v7 = v8.substr(0,v8.rfind('\n'));
    v7.replace(0,9,"X32Rack 7");
    require(decodeSettings(v7).mixer.channels[18].processing.insert == 19, "migrate v7 processing");
    auto v6 = v7.substr(0,v7.rfind('\n'));
    v6.replace(0,9,"X32Rack 6");
    require(decodeSettings(v6).mixer.headAmp[0] == 0, "legacy settings retain unity gain");
    auto v5 = v6;
    v5.replace(0, 9, "X32Rack 5");
    require(decodeSettings(v5).mode == rackart::PanelMode::rear, "restore legacy rear view");
    auto v4 = v5.substr(0, v5.rfind('\n'));
    v4.replace(0, 9, "X32Rack 4");
    auto previous = decodeSettings(v4);
    require(!previous.view.bodyZoom && !previous.fullscreen && previous.panelStrip == state.panelStrip &&
            previous.windowRect == state.windowRect, "migrate v4 window and strip settings");
    auto v3 = v4.substr(0, v4.rfind('\n'));
    v3.replace(0, 9, "X32Rack 3");
    require(decodeSettings(v3).mixer.lcr, "read v3 stereo settings");
    require(decodeSettings(v3).panelStrip == state.selected, "restore single selector from v3");
    auto legacy = v3.substr(0, v3.rfind('\n') + 1);
    legacy.replace(0, 9, "X32Rack 1");
    auto old = decodeSettings(legacy);
    require(!old.mixer.phantom[13] && old.selected == state.selected, "legacy settings");
    auto v2 = legacy;
    v2.replace(0, 9, "X32Rack 2");
    for (auto v : state.mixer.phantom) v2 += v ? "1 " : "0 ";
    auto migrated = decodeSettings(v2);
    require(migrated.mixer.phantom[13] && !migrated.mixer.linked(x32::fxStrip), "preserve v2 mono strips");
    auto restored = decodeSettings(bytes);
    require(restored.audio.frames == 512, "restore physical buffer size");
    require(restored.mixer.dimDb == -31 && restored.mixer.oscillator.destination == 21 &&
            restored.mixer.oscillator.frequency[1] == 114 && !restored.mixer.oscillator.enabled &&
            restored.mixer.talkDim[1] && restored.mixer.monitorMono, "monitor settings recalled with generator stopped");
    require(restored.mixer.channels[18].processing.gateKey.source==62 &&
            restored.mixer.channels[18].processing.dynKey.filter &&
            restored.mixer.channel(matrixStrip).processing.bands[0].type==13 &&
            restored.mixer.channel(stereoStrip).processing.expand,"v8 detector and EQ settings");
    require(restored.mixer.headAmp[0]==35 && restored.mixer.channels[18].processing.insert==19 &&
            restored.mixer.channels[18].processing.muteMask==37,"home processing round trip");
    require(restored.audio.cables.rearFinish == state.audio.cables.rearFinish, "restore rear plug finishes");
    require(restored.audio.cables.channel == state.audio.cables.channel && restored.files == state.files &&
                restored.selected == state.selected && restored.panelStrip == state.panelStrip &&
                restored.mixer.channels[busStrip + 1].sends[5].level.fader.step() == 682 &&
                restored.mixer.outputs[p16Patch + 2].signal == matrixOut + 3 &&
                encodeSettings(restored) == bytes,
            "complete settings round trip");
    state.mode = rackart::PanelMode::both;
    require(decodeSettings(encodeSettings(state)).mode == state.mode, "restore both panels");
    auto path = std::filesystem::temp_directory_path() /
                (L"X32Rack-test-" + std::to_wstring(GetCurrentProcessId()) + L".settings");
    SettingsFile disk(path);
    disk.update(state, false);
    state.mixer.level(0).fader.setStep(633);
    state.mixer.monitorLevel.setStep(321);
    state.mixer.talkLevel.setStep(654);
    disk.update(state, true);
    SettingsFile reopened(path);
    Settings fromDisk;
    require(reopened.load(fromDisk) && encodeSettings(fromDisk) == encodeSettings(state),
            "atomic save and reopen");
    require(fromDisk.mixer.monitorLevel.step() == 321 && fromDisk.mixer.talkLevel.step() == 654,
            "restore physical knob positions after restart");
    Rack restarted;
    restarted.restoreView(fromDisk.view, fromDisk.mixer);
    require(restarted.zoomedToBody() && restarted.onMeters() && restarted.view().tab == 1 &&
            restarted.view().muteGroupsOpen && fromDisk.mixer.mutedGroups == 32 &&
            fromDisk.fullscreen && fromDisk.audioVisible && fromDisk.maximized &&
            fromDisk.beforeZoom == state.beforeZoom && fromDisk.afterZoom == state.afterZoom &&
            fromDisk.audioRect == state.audioRect, "restore panel, zoom geometry and window modes");
    click(restarted, rackart::bodyInset(false) + 5, 180, fromDisk.mixer);
    require(!restarted.zoomedToBody(), "reopened panel returns to full rack");
    std::filesystem::remove(path);
    for (const auto& corrupt :
         {bytes.substr(0, bytes.size() / 2), std::string("X32Rack 2"), bytes + " extra"}) {
        bool rejected = false;
        try {
            decodeSettings(corrupt);
        } catch (const std::exception&) {
            rejected = true;
        }
        require(rejected, "reject damaged settings");
    }
}
void testPanelModes(Rack& rack, HWND window, HDC dc, DWORD* pixels, int width, int height) {
    x32::Mixer mixer;
    rack.setLcdProfile(lcd::Profile::classic, mixer);
    x32::Connections connections;
    mixer.phantom[15] = true;
    rack.mode = rackart::nextPanelMode(rack.mode);
    require(rack.mode == rackart::PanelMode::rear, "front cycles to rear");
    rack.press(162, 345, mixer);
    rack.release(400, 400, mixer);
    require(rack.poweredOn(), "releasing away from the AC plug keeps it connected");
    click(rack, 162, 345, mixer);
    require(!rack.poweredOn(), "unplugging AC cuts power");
    rack.mode = rackart::nextPanelMode(rack.mode);
    require(rack.mode == rackart::PanelMode::both, "rear cycles to both panels");
    const auto& power = rackart::controls[rackart::powerSwitch];
    click(rack, power.x, power.y, mixer);
    require(!rack.poweredOn(), "power switch needs an AC cable");
    click(rack, 162, rackart::rearPanelY + 345, mixer);
    require(!rack.poweredOn(), "reconnecting AC leaves power off");
    click(rack, power.x, power.y, mixer);
    require(rack.poweredOn(), "switch works again after reconnecting AC");
    rack.advancePower(GetTickCount64() + 2000);
    const double bothHeight = rackart::layoutHeight(rack.mode);
    const double fit = std::min(width / double(rackart::width), height / bothHeight);
    auto stackedPixel = [&](int x, int y) {
        return POINT{LONG(std::ceil(width / 2. + (x - rackart::width / 2.) * fit)),
                     LONG(std::ceil(height / 2. + (y - bothHeight / 2.) * fit))};
    };
    auto stackedSocket = [&](int port, int rowY) {
        auto jack = rackart::jack(port);
        auto p = stackedPixel(jack.x, rowY + jack.y);
        int x, y;
        require(rack.point(window, p, x, y) && rack.press(x, y, mixer) &&
                rack.release(x, y, mixer).openSocket == port, "stacked socket selects its port");
    };
    stackedSocket(x32::phones, 0);
    stackedSocket(0, rackart::rearPanelY);
    rack.press(750, 180, mixer);
    rack.release(517, 108, mixer);
    require(!rack.zoomedToCenter(), "release outside LCD cancels zoom");
    click(rack, 750, 180, mixer);
    require(rack.zoomedToCenter(), "LCD opens center block from stacked panels");
    rack.animateControls(GetTickCount64() + 150);
    auto movingLcd = [&] {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        unsigned hash = 2166136261u;
        int samples = 0;
        for (int y = 0; y < height; y += 9) {
            for (int x = 0; x < width; x += 9) {
                int px, py;
                if (rack.point(window, {x, y}, px, py) && px >= 580 && px < 925 && py >= 130 && py < 280) {
                    hash = (hash ^ pixels[y * width + x]) * 16777619u;
                    ++samples;
                }
            }
        }
        require(samples > 100 && (pixels[0] & 0xffffff) == 0x19191a, "moving LCD and clipped surround");
        return hash;
    };
    auto homePixels = movingLcd();
    const auto& setupKey = rackart::controls[rackart::setupKey];
    click(rack, setupKey.x, setupKey.y, mixer);
    require(movingLcd() != homePixels, "moving LCD shows live page changes at its hit-test position");
    rack.home();
    rack.animateControls(GetTickCount64() + 300);
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    int cx, cy;
    require(!rack.point(window, {0, 0}, cx, cy) && (pixels[0] & 0xffffff) == 0x19191a,
            "area outside focused block is blank and inactive");
    const double centerScale = std::min(width / 671., height / 373.);
    auto focusedPoint = [&](rackart::ControlId id) {
        const auto& c = rackart::controls[id];
        POINT p{LONG(std::round(width / 2. + (c.x - 798.5) * centerScale)),
                LONG(std::round(height / 2. + (c.y - 219.5) * centerScale))};
        require(rack.point(window, p, cx, cy) && rack.interactive(cx, cy), "focused control target");
    };
    focusedPoint(rackart::setupKey);
    click(rack, cx, cy, mixer);
    require(rack.view().page == rackart::setupKey, "focused SETUP opens page");
    focusedPoint(rackart::enc3);
    rack.turn(cx, cy, 1, mixer);
    require(mixer.lcr, "focused encoder turns");
    focusedPoint(rackart::homeKey);
    click(rack, cx, cy, mixer);
    require(rack.view().page == rackart::homeKey, "focused HOME opens page");
    click(rack, 750, 180, mixer);
    require(!rack.zoomedToCenter(), "second LCD click restores stacked panels");
    rack.animateControls(GetTickCount64() + 300);
    stackedSocket(0, rackart::rearPanelY);
    auto indicators = [&] {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        auto mute = stackedPixel(rackart::controls[rackart::muteKey].x, rackart::controls[rackart::muteKey].y);
        auto led = rackart::phantomLed(15);
        auto phantom = stackedPixel(led.x, rackart::rearPanelY + led.y);
        return std::array<DWORD, 2>{pixels[mute.y * width + mute.x], pixels[phantom.y * width + phantom.x]};
    };
    auto before = indicators();
    {
        using namespace std::chrono;
        x32::AudioLoadMeter load;
        auto start = x32::AudioLoadMeter::Clock::time_point{};
        load.record(480, start, start + milliseconds(12));
        load.record(960, start + milliseconds(20), start + milliseconds(25));
        rack.audioLoad = load.read();
        require(rack.audioLoad.current == 25 && rack.audioLoad.peak == 100, "actual block budget and held overload");
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        auto bar = Rack::audioLoadBounds(window);
        auto pixel = [&](int x) { return pixels[(bar.top + 1) * width + x] & 0xffffff; };
        require(pixel(bar.left + 1) == 0x78b997 && pixel((bar.left + bar.right) / 2) == 0x394342 &&
                pixel(bar.right - 1) == 0xee6556, "load bar and separate overload mark");
        load.record(480, start + seconds(2), start + seconds(2) + milliseconds(5));
        require(load.read().peak == 50, "peak expires after one second");
        load.reset();
        rack.audioLoad = load.read();
        require(!rack.audioLoad.current && !rack.audioLoad.peak, "stop clears load and peak");
    }
    const auto& mute = rackart::controls[rackart::muteKey];
    int x, y;
    require(rack.point(window, stackedPixel(mute.x, mute.y), x, y), "stacked front control");
    click(rack, x, y, mixer);
    mixer.phantom[15] = false;
    auto after = indicators();
    require(after[0] != before[0] && after[1] != before[1], "both panels show live indicators");
    rack.mode = rackart::nextPanelMode(rack.mode);
    require(rack.mode == rackart::PanelMode::front && rackart::nextPanelMode(rack.mode) == rackart::PanelMode::rear,
            "both cycles back to front, then rear");
}

void testSinglePanels(Rack& rack, HWND window, HDC dc, DWORD* pixels, const BITMAPINFOHEADER& header,
                      const std::filesystem::path& preview, int width, int height) {
    double scale = std::min(width / 1600., height / double(rackart::height));
    double left = (width - 1600 * scale) / 2, top = (height-rackart::height*scale)/2;
    auto pixelOffset = [=](int x, int y) {
        return int(std::lround(top+y*scale))*width + int(std::lround(left+x*scale));
    };
    auto mapped = [&](int cx, int cy) {
        POINT p{LONG(std::ceil(left+cx*scale)), LONG(std::ceil(top+cy*scale))};
        int x,y;
        require(rack.point(window,p,x,y), "visible control maps onto panel");
        require(std::abs(x-cx)<=1 && std::abs(y-cy)<=1, "aspect-preserving hit transform");
        return POINT{x,y};
    };
    for (const auto& c : rackart::controls) {
        auto p = mapped(c.x,c.y);
        require(rack.interactive(p.x,p.y), "front control center");
    }
    require(!rack.interactive(522,335), "outside round encoder");
    require(!rack.interactive(1057,347), "seam between layer keys");
    rack.mode = rackart::PanelMode::rear;
    auto checkSocket = [&](int port) {
        auto j=rackart::jack(port);
        auto p=mapped(j.x,j.y);
        require(rack.socketAt(p.x,p.y)==port, "rear socket selects its own port");
    };
    for(int port=0;port<x32::phones;port++) checkSocket(port);
    for(int port : {x32::aesInA,x32::aesInB,x32::cardIn,x32::p16Out}) checkSocket(port);
    x32::Mixer mixer;
    rack.setLcdProfile(lcd::Profile::classic, mixer);
    x32::Connections connections;
    auto ethernetPixel = [&] {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        auto jack = rackart::jack(rackart::ethernetPort);
        return pixels[pixelOffset(jack.x, jack.y)] & 0xffffff;
    };
    auto emptyJack = ethernetPixel();
    rack.setEthernetCable(true);
    auto idleJack = ethernetPixel();
    rack.remoteConnected = true;
    auto activeJack = ethernetPixel();
    require(emptyJack != idleJack && activeJack != idleJack &&
            ((activeJack >> 8) & 255) > ((activeJack >> 16) & 255) + 60,
            "Ethernet plug is visible when idle and turns green for a remote client");
    rack.remoteConnected = false;
    rack.setEthernetCable(false);
    rack.mode = rackart::PanelMode::front;
    auto capPixels = [&](const rackart::Control& c) {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        unsigned hash = 2166136261u;
        for (int y = c.y - c.h / 2; y <= c.y + c.h / 2; ++y)
            for (int x = c.x - c.w / 2; x <= c.x + c.w / 2; ++x)
                hash = (hash ^ pixels[pixelOffset(x, y)]) * 16777619u;
        return hash;
    };
    {
        using namespace rackart;
        click(rack, controls[setupKey].x, controls[setupKey].y, mixer);
        auto turn = [&](int id, int steps) { rack.turn(controls[id].x, controls[id].y, steps, mixer); };
        auto sample = [&] {
            rack.paint(window, mixer, connections, dc);
            GdiFlush();
            auto green = [&](int x, int y) { return int((pixels[pixelOffset(x, y)] >> 8) & 255); };
            int lcd = 0, digit = 0;
            for (int y = 93; y <= 110; ++y)
                for (int x = 595; x <= 710; ++x) lcd += green(x, y);
            for (int y = 46; y <= 73; ++y)
                for (int x = 351; x <= 398; ++x) digit = std::max(digit, green(x, y));
            return std::array<int, 3>{green(343, 90), lcd, digit};
        };
        const auto initial = sample();
        turn(enc4, -99);
        const auto dimLeds = sample();
        require(dimLeds[0] < initial[0] && dimLeds[1] == initial[1] && dimLeds[2] == initial[2],
                "LED brightness affects the panel independently of both displays");
        turn(enc5, 20);
        const auto fullLcd = sample();
        require(fullLcd[1] > dimLeds[1] && fullLcd[0] == dimLeds[0] && fullLcd[2] == dimLeds[2],
                "main display gets brighter between 80 and 100");
        turn(enc6, -99);
        const auto lowContrast = sample();
        turn(enc6, 99);
        const auto highContrast = sample();
        require(lowContrast[2] < initial[2] && initial[2] < highContrast[2] &&
                lowContrast[0] == fullLcd[0] && highContrast[0] == fullLcd[0] &&
                lowContrast[1] == fullLcd[1] && highContrast[1] == fullLcd[1],
                "channel contrast changes only the digit across its range");
        turn(enc4, 99);
        turn(enc5, -20);
        turn(enc6, -50);
        rack.home();
    }
    const auto& encoder = rackart::controls[rackart::enc6];
    auto rest = capPixels(encoder);
    rack.turn(encoder.x, encoder.y, 3, mixer);
    auto turned = capPixels(encoder);
    require(turned != rest, "wheel visibly turns the encoder cap");
    rack.turn(encoder.x, encoder.y, -3, mixer);
    rack.press(encoder.x, encoder.y, mixer);
    require(capPixels(encoder) == rest, "grabbing encoder leaves it raised");
    rack.move(encoder.x, encoder.y - 3, mixer);
    require(capPixels(encoder) == turned, "drag and wheel have identical cap position and depth");
    rack.release(encoder.x, encoder.y - 3, mixer);
    require(capPixels(encoder) == turned, "ending a drag does not depress the cap");
    bool assigned = mixer.channel(0).mainLR;
    rack.press(encoder.x, encoder.y, mixer);
    rack.turn(encoder.x, encoder.y, -3, mixer);
    require(!rack.draggingKnob(), "wheel rotation keeps the click cursor");
    rack.release(encoder.x, encoder.y, mixer);
    require(capPixels(encoder) == rest && mixer.channel(0).mainLR == assigned, "wheel while held suppresses push");
    click(rack, encoder.x, encoder.y, mixer);
    require(capPixels(encoder) != rest && mixer.channel(0).mainLR != assigned, "confirmed push depresses encoder");
    rack.animateControls(GetTickCount64() + 1000);
    require(capPixels(encoder) == rest, "cap returns to its exact resting pose");
    mixer.channel(0).mainLR = assigned;
    for (auto id : {rackart::homeKey, rackart::muteKey, rackart::layerDown, rackart::powerSwitch}) {
        const auto& key = rackart::controls[id];
        auto raised = capPixels(key);
        rack.press(key.x, key.y, mixer);
        require(capPixels(key) != raised, "button face moves while held");
        rack.cancel(mixer);
        require(capPixels(key) == raised, "capture loss releases the button face");
    }
    const auto& power = rackart::controls[rackart::powerSwitch];
    auto onFace = capPixels(power);
    rack.mode = rackart::PanelMode::rear;
    click(rack, 162, 345, mixer);
    rack.mode = rackart::PanelMode::front;
    require(!rack.poweredOn() && capPixels(power) == onFace, "unplugging AC preserves the switch position");
    rack.mode = rackart::PanelMode::rear;
    click(rack, 162, 345, mixer);
    rack.mode = rackart::PanelMode::front;
    require(rack.poweredOn(), "reconnecting AC powers the rack with the switch still on");
    rack.press(power.x, power.y, mixer);
    rack.release(0, 0, mixer);
    require(rack.poweredOn(), "releasing outside the power switch cancels");
    mixer.talkActive = true;
    click(rack, power.x, power.y, mixer);
    rack.animateControls(GetTickCount64() + 1000);
    auto shutdownAt = GetTickCount64();
    rack.advancePower(shutdownAt + 250);
    capPixels(power);
    require((pixels[pixelOffset(700, 180)] & 0xffffff) != 0x101212, "LCD stays visible while fading");
    rack.advancePower(shutdownAt + 600);
    require(!rack.poweredOn() && capPixels(power) != onFace, "power switch rests in its raised position when off");
    require((pixels[pixelOffset(700, 180)] & 0xffffff) == 0x101212, "LCD goes dark when powered off");
    auto mute = rackart::controls[rackart::muteKey];
    require(!rack.press(mute.x, mute.y, mixer), "mute is inactive without power");
    rack.talkShortcut(true, mixer);
    require(!mixer.talkActive, "power off silences talkback and blocks its shortcut");
    click(rack, power.x, power.y, mixer);
    rack.animateControls(GetTickCount64() + 1000);
    require(rack.poweredOn() && capPixels(power) == onFace, "second click restores the on position");
    auto bootAt = GetTickCount64();
    rack.advancePower(bootAt + 1000);
    require(!rack.ready() && !rack.press(mute.x, mute.y, mixer), "controls wait for the boot screen");
    rack.advancePower(bootAt + 2000);
    require(rack.ready(), "boot completes");
    rack.meters.strips[0] = 0.5f;
    auto earPixels = [&] {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        return std::array<DWORD, 2>{pixels[pixelOffset(28, 180)], pixels[pixelOffset(1572, 180)]};
    };
    const auto visible = earPixels();
    rack.press(28, 180, mixer);
    rack.release(1572, 180, mixer);
    require(earPixels() == visible, "release on the opposite ear cancels");
    rack.press(28, 180, mixer);
    require(earPixels() == visible, "ears stay visible until release");
    rack.release(28, 180, mixer);
    auto compactPoint = [&](int cx, int cy) {
        int inset = rack.mode == rackart::PanelMode::rear ? 91 : 79;
        double zoom = std::min(width / double(1600 - 2 * inset), height / double(rackart::height));
        POINT pixel{LONG(std::ceil(width / 2. + (cx - 800) * zoom)),
                    LONG(std::ceil(height / 2. + (cy - rackart::height / 2.) * zoom))};
        int x, y;
        require(rack.point(window, pixel, x, y) && std::abs(x - cx) <= 1 && std::abs(y - cy) <= 1,
                "body fitted to client with matching mouse coordinates");
        return POINT{x, y};
    };
    auto checkBodyEdges = [&] {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        int inset = rack.mode == rackart::PanelMode::rear ? 91 : 79;
        double zoom = std::min(width / double(1600 - 2 * inset), height / double(rackart::height));
        int edge = int(std::ceil(width / 2. - (800 - inset - 5) * zoom));
        for (int px : {edge, width - 1 - edge})
            require((pixels[(height / 2) * width + px] & 0xffffff) != 0x19191a, "body reaches fitted edges");
    };
    checkBodyEdges();
    if (scale == height / double(rackart::height)) {
        require(earPixels() == visible, "height-limited zoom preserves visible ear artwork");
        auto p = mapped(28, 180);
        require(rack.interactive(p.x, p.y), "visible ear remains clickable in body zoom");
    }
    for (const auto& c : rackart::controls) compactPoint(c.x, c.y);
    rack.mode = rackart::PanelMode::rear;
    checkBodyEdges();
    for (int port = 0; port < x32::phones; ++port) {
        auto j = rackart::jack(port);
        auto p = compactPoint(j.x, j.y);
        require(rack.socketAt(p.x, p.y) == port, "socket target in enlarged rear view");
    }
    auto edge = compactPoint(1504, 180);
    click(rack, edge.x, edge.y, mixer);
    require(earPixels() == visible, "click on rear edge restores ears");
    rack.mode = rackart::PanelMode::front;
    require(earPixels() == visible, "front plate refreshed after rear click");
    rack.meters.strips[x32::busStrip] = 0.25f;
    auto writePreview = [&](const std::string& name) {
        if (!preview.empty()) {
            BITMAPFILEHEADER file{};
            file.bfType = 0x4d42;
            file.bfOffBits = sizeof(file) + sizeof(header);
            file.bfSize = file.bfOffBits + width * height * 4;
            std::ofstream out(preview / name, std::ios::binary);
            out.write(reinterpret_cast<const char*>(&file), sizeof(file));
            out.write(reinterpret_cast<const char*>(&header), sizeof(header));
            out.write(reinterpret_cast<const char*>(pixels), width * height * 4);
            require(bool(out), "write screen preview");
        }
    };
    if (!preview.empty()) {
        Rack reference;
        x32::Mixer mix;
        require(reference.load(),"load preview assets");
        auto view=reference.view();
        view.setup.strips[0].name="BD";
        view.setup.strips[0].color=4;
        view.setup.strips[0].icon=1;
        auto& bus = view.setup.strips[x32::busStrip];
        bus.name = "MON1 L";
        bus.icon = 52; // Ear icon on the photographed bus.
        bus.color = 3;
        reference.restoreView(view,mix);
        reference.setLcdProfile(lcd::Profile::v4_13,mix);
        const auto& key=rackart::controls[rackart::monitorKey];
        click(reference,key.x,key.y,mix);
        mix.soloOptions.fill(false);
        mix.monitorSource=4;
        UINT count=0, size=0;
        Gdiplus::GetImageEncodersSize(&count,&size);
        std::vector<BYTE> storage(size);
        auto codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(storage.data());
        require(Gdiplus::GetImageEncoders(count,size,codecs)==Gdiplus::Ok,"find PNG encoder");
        auto png=std::find_if(codecs,codecs+count,[](const auto& codec) {
            return std::wcscmp(codec.MimeType,L"image/png")==0;
        });
        require(png != codecs + count, "PNG codec available");
        const auto capture = [&](const char* name, WORD second) {
            Gdiplus::Bitmap frame(800,480);
            {
                Gdiplus::Graphics graphics(&frame);
                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                const SYSTEMTIME photographed{2026,12,3,9,21,48,second,0};
                reference.screen(graphics,mix,connections,photographed);
            }
            require(frame.Save((preview/name).c_str(),&png->Clsid)==Gdiplus::Ok, "write native Preview LCD frame");
        };
        capture("monitor-413.png", 1);
        const auto& next = rackart::controls[rackart::pageRight];
        mix.talkActive = mix.talkActiveB = true;
        mix.talkLatch = {false, true};
        mix.talkDim = {false, false};
        for (auto& trim : mix.talkTrim) trim.setNormalized(0.475f); // -12 dB
        click(reference,next.x,next.y,mix);
        capture("talkback-a-413.png", 4);
        click(reference,next.x,next.y,mix);
        capture("talkback-b-413.png", 5);
        mix.oscillator.type = 1;
        mix.oscillator.destination = x32::oscMainLR;
        mix.oscillator.frequency = {28,68};
        mix.oscillator.level.setNormalized(0.3625f); // -21 dB
        click(reference,next.x,next.y,mix);
        capture("oscillator-413.png", 7);
    }
    rack.home();
    for (int id : {x32::auxStrip, x32::fxStrip, x32::busStrip, x32::matrixStrip,
                   x32::stereoStrip, x32::monoStrip, x32::dcaStrip}) {
        rack.select(id, mixer);
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        writePreview("home-" + std::to_string(id) + ".bmp");
    }
    if (!preview.empty()) {
        auto previewMix = mixer;
        auto press = [&](rackart::ControlId id) {
            const auto& key = rackart::controls[id];
            click(rack, key.x, key.y, previewMix);
        };
        rack.select(0,previewMix);
        click(rack,700,190,previewMix);
        press(rackart::routingKey);
        rack.paint(window,previewMix,connections,dc);
        GdiFlush();
        writePreview("routing-home-detail.bmp");
        press(rackart::effectsKey);
        for (int i=0;i<9;++i) {
            rack.paint(window,previewMix,connections,dc);
            GdiFlush();
            writePreview("effects-"+std::to_string(i)+".bmp");
            press(rackart::pageRight);
        }
        press(rackart::effectsKey);
        for (auto code : {"RPLT","P1A2","FAC1M","CMB2"}) {
            const auto type=std::find_if(std::begin(x32::effectTypes),std::end(x32::effectTypes),
                [&](const auto& model){ return std::string_view(model.code)==code; });
            x32::selectEffect(previewMix.effects[0],int(type-std::begin(x32::effectTypes)));
            press(rackart::pageRight);
            rack.paint(window,previewMix,connections,dc);
            GdiFlush();
            writePreview(std::string("fx-face-")+code+".bmp");
            press(rackart::pageLeft);
        }
        press(rackart::homeKey); press(rackart::utilityKey);
        rack.paint(window,previewMix,connections,dc);
        GdiFlush();
        writePreview("utility-channel.bmp");
        press(rackart::libraryKey);
        for (int i=0;i<3;++i) {
            rack.paint(window,previewMix,connections,dc);
            GdiFlush();
            writePreview("library-"+std::to_string(rack.view().tab)+".bmp");
            press(rackart::pageRight);
        }
        press(rackart::usbKey);
        for (int tab=0;tab<2;++tab) {
            rack.paint(window,previewMix,connections,dc);
            GdiFlush();
            writePreview(tab ? "usb-config.bmp" : "usb-home.bmp");
            if (!tab) press(rackart::pageRight);
        }
        press(rackart::utilityKey);
        rack.paint(window,previewMix,connections,dc);
        GdiFlush();
        writePreview("usb-folders.bmp");
        click(rack,700,190,previewMix);
        press(rackart::scenesKey);
        for (int i=0;i<4;++i) {
            rack.paint(window,previewMix,connections,dc);
            GdiFlush();
            writePreview("scenes-"+std::to_string(i)+".bmp");
            press(rackart::pageRight);
        }
        press(rackart::setupKey);
        press(rackart::enc5);
        rack.paint(window, previewMix, connections, dc);
        GdiFlush();
        writePreview("safe-shutdown.bmp");
        press(rackart::homeKey);
        press(rackart::setupKey);
        for (int tab=0;tab<7;++tab) {
            rack.paint(window,previewMix,connections,dc);
            GdiFlush();
            writePreview("setup-"+std::to_string(tab)+".bmp");
            if (tab == 3) {
                press(rackart::enc1);
                rack.paint(window,previewMix,connections,dc);
                GdiFlush();
                writePreview("setup-network-static.bmp");
                press(rackart::enc1);
            }
            press(rackart::pageRight);
        }
        auto& p = previewMix.channel(0).processing;
        p.eq = p.gate = p.compressor = true;
        p.gateThreshold = -275;
        p.gateKey.attack = 1;
        p.gateKey.hold = 88;
        p.gateKey.release = 79;
        p.compThreshold = -240;
        p.ratio = 6;
        p.bands[0] = {117, 60, 55, 3};
        p.bands[1] = {144,-51, 35, 2};
        p.bands[2] = {155, 24, 28, 2};
        p.bands[3] = {60, -60, 12, 2};
        for (int id : {0, x32::auxStrip, x32::fxStrip, x32::matrixStrip-1}) {
            rack.home();
            rack.select(id,previewMix);
            for (int n=0;n<7;++n) {
                int tab=rack.view().tab;
                for (int layer=0;layer<(x32::HomePage::processingTab(id,tab) ? x32::HomePage::layers(id,tab) : 1);++layer) {
                    if (layer) click(rack,rackart::controls[rackart::layerDown].x,rackart::controls[rackart::layerDown].y,previewMix);
                    rack.paint(window,previewMix,connections,dc);
                    GdiFlush();
                    writePreview("lcd-"+std::to_string(id)+"-"+std::to_string(tab)+(layer ? "-"+std::to_string(layer) : "")+".bmp");
                }
                if(tab==6) break;
                click(rack,rackart::controls[rackart::pageRight].x,rackart::controls[rackart::pageRight].y,previewMix);
            }
        }
    }
    rack.select(0, mixer);
    for (int selected = rackart::homeKey; selected <= rackart::usbKey; ++selected) {
        const auto& key = rackart::controls[selected];
        click(rack, key.x, key.y, mixer);
        rack.animateControls(GetTickCount64() + 1000);
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        for (int i = rackart::homeKey; i <= rackart::utilityKey; ++i) {
            const auto& c = rackart::controls[i];
            bool lit = i == selected || ((selected == rackart::muteGroupKey || selected == rackart::utilityKey) &&
                                         i == rackart::scenesKey);
            int brightest = 0;
            bool colored = false;
            for (int y = c.y - 6; y <= c.y + 6; ++y) {
                for (int x = c.x - 23; x <= c.x + 23; ++x) {
                    DWORD p = pixels[pixelOffset(x, y)];
                    int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
                    if (!lit)
                        require(r <= g && g <= b && b - r <= 30, "cool white idle menu backlight");
                    int peak = std::max({r, g, b});
                    colored |= peak - std::min({r, g, b}) > 35;
                    brightest = std::max(brightest, peak);
                }
            }
            require(brightest > 90 && (brightest > 180) == lit, "active page and overlay keys are bright");
            require(colored == lit, "active page and overlay legends emit colored light");
        }
    }
    click(rack, rackart::controls[rackart::monitorKey].x, rackart::controls[rackart::monitorKey].y, mixer);
    click(rack, 700, 190, mixer);
    rack.animateControls(GetTickCount64() + 300);
    for (int tab = 0; tab < 4; ++tab) {
        require(rack.view().tab == tab, "four monitor pages");
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        writePreview("monitor-" + std::to_string(tab) + ".bmp");
        click(rack, 1094, 354, mixer);
    }
    click(rack, 700, 190, mixer);
    rack.animateControls(GetTickCount64() + 300);
    click(rack, rackart::controls[rackart::routingKey].x, rackart::controls[rackart::routingKey].y, mixer);
    for (int tab = 0; tab < 9; ++tab) {
        require(rack.view().tab == tab, "nine routing pages");
        rack.paint(window,mixer,connections,dc);
        GdiFlush();
        writePreview("routing-" + std::to_string(tab) + ".bmp");
        if (!tab) {
            auto recordPixels = [&](int x) {
                unsigned hash = 0;
                for (int y = 282; y < 292; ++y)
                    for (int dx = 0; dx < 15; ++dx)
                        hash = hash * 31 + pixels[pixelOffset(x + dx, y)];
                return hash;
            };
            auto before = recordPixels(883);
            const auto& mode = rackart::controls[rackart::enc6];
            click(rack, mode.x, mode.y, mixer);
            rack.paint(window, mixer, connections, dc);
            GdiFlush();
            require(mixer.playback && recordPixels(883) != before, "Record/Play changes the sixth LCD soft key");
            writePreview("routing-play.bmp");
            click(rack, mode.x, mode.y, mixer);
        }
        click(rack,1094,354,mixer);
    }
    click(rack, 518, 152, mixer);
    std::set<unsigned> hashes;
    auto lcdHash = [&](int top, int bottom) {
        unsigned hash = 2166136261u;
        for (int y = top; y < bottom; ++y)
            for (int x = 580; x < 930; ++x)
                hash = (hash ^ pixels[pixelOffset(x, y)]) * 16777619u;
        return hash;
    };
    for (int page = 0; page < 5; ++page) {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        hashes.insert(lcdHash(130, 290));
        writePreview("meters-" + std::to_string(page) + ".bmp");
        if (page == 0) {
            unsigned body = lcdHash(130, 250), bottom = lcdHash(264, 290);
            auto press = [&](int id) { const auto& c = rackart::controls[id]; click(rack, c.x, c.y, mixer); };
            auto paint = [&] { rack.paint(window, mixer, connections, dc); GdiFlush(); };
            press(rackart::muteGroupKey);
            paint();
            unsigned groups = lcdHash(264, 290);
            require(rack.onMeters() && lcdHash(130, 250) == body && groups != bottom,
                    "MUTE GRP replaces only the meter footer");
            auto previous = rack.meters.strips[0];
            rack.meters.strips[0] = previous > 0.1f ? 0.f : 0.9f;
            press(rackart::enc6);
            paint();
            require(lcdHash(130, 250) != body && lcdHash(264, 290) != groups,
                    "meters stay live and the selected group lights up");
            writePreview("mute-groups-meters.bmp");
            rack.meters.strips[0] = previous;
            press(rackart::enc6);
            press(rackart::muteGroupKey);
            paint();
            require(lcdHash(130, 250) == body && lcdHash(264, 290) == bottom,
                    "closing MUTE GRP restores the full meter bank");
        }
        click(rack, 1094, 354, mixer);
    }
    auto ringLights=[&](rackart::ControlId id) {
        std::array<bool,13> lit{};
        auto c=rackart::controls[id];
        for(int i=0;i<13;++i) {
            double a=(135+i*22.5)*x32::math::pi<double>/180;
            DWORD p=pixels[pixelOffset(c.x+int(std::lround(35.5*std::cos(a))),
                                       c.y+int(std::lround(35.5*std::sin(a))))];
            lit[i] = int((p >> 16) & 255) > int(p & 255) + 60;
        }
        return lit;
    };
    auto channelSetting=mixer.level(0).fader;
    mixer.level(0).fader.setStep(0);
    rack.paint(window,mixer,connections,dc);
    GdiFlush();
    auto low=ringLights(rackart::channelLevel);
    require(std::none_of(low.begin(), low.end(), [](bool on) { return on; }), "dark ring at minimum");
    auto mainRing=ringLights(rackart::mainLevel);
    for (size_t i = 0; i < mainRing.size(); ++i)
        require(mainRing[i] == (rackart::ringDb[i] <= mixer.master.fader.db()), "main level segments");
    auto panelLights = [&] {
        return std::array<DWORD, 3>{
            pixels[pixelOffset(rackart::controls[rackart::muteKey].x, rackart::controls[rackart::muteKey].y)],
            pixels[pixelOffset(rackart::controls[rackart::soloKey].x, rackart::controls[rackart::soloKey].y)],
            pixels[pixelOffset(407, int(rackart::inputRow(7)))]};
    };
    auto firstLights = panelLights();
    mixer.level(1).fader.setStep(x32::Fader::maxStep);
    mixer.level(1).on = false;
    mixer.channel(1).solo = true;
    const auto& selector = rackart::controls[rackart::channelSelect];
    rack.turn(selector.x, selector.y, 1, mixer);
    rack.paint(window,mixer,connections,dc);
    GdiFlush();
    auto high=ringLights(rackart::channelLevel);
    require(std::all_of(high.begin(), high.end(), [](bool on) { return on; }), "full ring at maximum");
    require(ringLights(rackart::mainLevel)==mainRing,"independent main ring");
    auto secondLights = panelLights();
    for (size_t i = 0; i < firstLights.size(); ++i)
        require(firstLights[i] != secondLights[i], "mute, solo and meter LEDs follow selector rotation");
    rack.turn(selector.x, selector.y, -1, mixer);
    mixer.channel(1).solo = false;
    mixer.level(0).fader=channelSetting;
    auto phonesPixels = [&] {
        rack.paint(window, mixer, connections, dc);
        GdiFlush();
        return std::array<DWORD, 2>{pixels[pixelOffset(1404, 219)], pixels[pixelOffset(1417, 219)]};
    };
    auto litSocket = [](float peak) {
        rackart::SocketSignal signal{};
        signal.update(peak);
        return signal;
    };
    require(x32::meterEnvelope(1.f, 1.f, 20.f) == 1.f, "meter envelope attacks instantly to the peak");
    const float fell = x32::meterEnvelope(1.f, 0.f, 20.f);
    require(fell > .36f && fell < .38f, "meter envelope falls by 1/e over one time constant");
    rackart::SocketSignal envelope{};
    envelope.update(1.f);
    require(envelope.brightness == 255 && envelope.clipped, "signal marker reaches a transient peak on the first frame");
    envelope.update(0.f);
    require(envelope.brightness == 0 && !envelope.clipped, "signal marker falls to silence");
    envelope.update(.25f);
    require(envelope.brightness == 128 && !envelope.update(.25f),
            "a steady tone holds a steady intermediate brightness");
    auto quiet = phonesPixels();
    connections.channel[x32::phones] = 0;
    require((phonesPixels()[0] & 0xffffff) == 0x78838a, "silent jack retains its gray marker");
    rack.signal[x32::phones] = litSocket(0.0000001f);
    require((phonesPixels()[0] & 0xffffff) == 0x48ce65, "very quiet jack signal is green");
    rack.signal[x32::phones] = litSocket(0.25f);
    require((phonesPixels()[0] & 0xffffff) == 0xffdf24, "mid-level jack signal is saturated yellow");
    connections.channel[x32::phones] = -1;
    rack.signal[x32::phones] = litSocket(0.999f);
    auto active = phonesPixels();
    require(quiet[0] == active[0] && quiet[1] != active[1], "unplugged phones change only the outline");
    connections.channel[x32::phones] = 0;
    require((phonesPixels()[0] & 0xffffff) == 0xffc460, "plugged phones show signal below full scale");
    rack.signal[x32::phones] = litSocket(1.f);
    require((phonesPixels()[0] & 0xffffff) == 0xff5940, "plugged phones turn red at full scale");
    auto headphoneCord = pixels[pixelOffset(1464, 429)];
    rack.showAudioCables = false;
    require((phonesPixels()[0] & 0xffffff) == 0xff5940 && pixels[pixelOffset(1464, 429)] != headphoneCord,
            "hiding the headphone cable preserves the clip indicator");
    rack.showAudioCables = true;
    connections.channel[x32::phones] = -1;
    auto clipped = phonesPixels();
    require(clipped[0] == quiet[0] && clipped[1] != active[1], "unplugged phones show clip on the outline");
    rack.signal[x32::phones] = litSocket(0.f);
    require(phonesPixels() == quiet, "phones marker recovers after clipping");
    connections.channel[x32::phones] = 0;
    rack.signal[x32::phones] = litSocket(0.5f);
    rack.home();
    click(rack, rackart::controls[rackart::layerDown].x, rackart::controls[rackart::layerDown].y, mixer);
    mixer.sourceSlot[0] = 16;
    click(rack, 545, 365, mixer);
    require(mixer.phantom[15] && !mixer.phantom[0], "48 V follows local preamp patch");
    click(rack, 419, 271, mixer);
    click(rack, 335, 271, mixer);
    rack.mainDb = {-2, -15};
    rack.meters.strips[0] = 0.708f;
    rack.home();
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    auto driveFace = pixelOffset(rackart::driveX, rackart::driveY + 25);
    auto emptyPort = pixels[driveFace];
    rack.mountUsb(std::filesystem::current_path());
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    require(pixels[driveFace] != emptyPort, "mounted USB stick appears below the front port");
    writePreview("rack-front.bmp");
    rack.mountUsb({});
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    require(pixels[driveFace] == emptyPort, "eject restores the empty front port");
    rack.mode = rackart::PanelMode::rear;
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    auto phantom = rackart::phantomLed(15);
    auto usb = rackart::usbLed();
    auto phantomPixel = pixelOffset(phantom.x, phantom.y);
    auto usbPixel = pixelOffset(usb.x, usb.y);
    auto lit = pixels[phantomPixel];
    auto usbOff = pixels[usbPixel];
    // Sample the hanging cables near the bottom edge, away from their plugs.
    const int cordPixels[] = {pixelOffset(1417, 429), pixelOffset(592, 429), pixelOffset(1233, 429),
                              pixelOffset(1123, 429), pixelOffset(1033, 429)};
    DWORD unplugged[5];
    for (int i = 0; i < 5; ++i) unplugged[i] = pixels[cordPixels[i]];
    mixer.phantom[15] = false;
    connections.channel[x32::cardOut + 31] = 1;
    for (int port : {x32::xlrIn, x32::aesInA, x32::aesOutB, x32::p16Out})
        connections.channel[port] = 0;
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    require(lit != pixels[phantomPixel], "rear phantom lamp");
    require(usbOff != pixels[usbPixel], "X-USB lamp follows highest output");
    for (int i = 0; i < 5; ++i)
        require(pixels[cordPixels[i]] != unplugged[i], "connected rear cable reaches the lower edge");
    const auto lowerInput = rackart::jack(x32::xlrIn + 8);
    const int overlap = pixelOffset(lowerInput.x, lowerInput.y);
    const DWORD upperCord = pixels[overlap];
    rack.showAudioCables = false;
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    require(pixels[cordPixels[0]] == unplugged[0] && pixels[cordPixels[1]] != unplugged[1],
            "rear cable visibility affects analog cables independently of X-USB");
    require(pixels[overlap] != upperCord, "upper XLR cable crosses the lower input");
    rack.showAudioCables = true;
    mixer.phantom[15] = true;
    constexpr int otherCords[] = {x32::auxIn, x32::auxOut, x32::rcaIn, x32::rcaOut, x32::rcaOut + 1, x32::xlrIn + 8};
    for (int port : otherCords)
        connections.channel[port] = 0;
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    require(pixels[overlap] == upperCord, "upper XLR cable stays in front of the lower plug and marker");
    writePreview("rack-rear.bmp");
    rack.signal[x32::cardIn] = litSocket(0.5f);
    rack.signal[x32::cardOut + 31] = litSocket(1.2f);
    constexpr int clearOutput = x32::xlrOut + 1;
    rack.signal[clearOutput] = litSocket(1.f);
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    auto cardJack = rackart::jack(x32::cardIn);
    require((pixels[pixelOffset(cardJack.x, cardJack.y)] & 0xffffff) == 0xff5940,
            "clip on the last card output takes priority over an active input");
    auto outJack = rackart::jack(clearOutput);
    auto arcPixel = pixelOffset(outJack.x, outJack.y + outJack.radius - 3);
    auto redArc = pixels[arcPixel];
    rack.signal[clearOutput] = litSocket(0.001f);
    rack.paint(window, mixer, connections, dc);
    GdiFlush();
    require(redArc != pixels[arcPixel], "unplugged XLR output arc recovers from clipping");
    require(hashes.size() == 5, "five distinct meter screens");
}
void benchmarkLcdZoom(Rack& rack, HWND window, HDC dc) {
    x32::Mixer mixer;
    x32::Connections connections;
    RECT client{};
    GetClientRect(window, &client);
    for (auto mode : {rackart::PanelMode::front, rackart::PanelMode::both}) {
        rack.mode = mode;
        rack.paint(window, mixer, connections, dc);
        for (bool opening : {true, false}) {
            rack.press(750, 180, mixer);
            rack.release(750, 180, mixer);
            require(rack.zoomedToCenter() == opening, "LCD transition direction");
            auto start = GetTickCount64();
            std::vector<double> times;
            for (int step = 1; step <= 60; ++step) {
                rack.animateControls(start + step * 5);
                auto before = std::chrono::steady_clock::now();
                rack.paint(window, mixer, connections, dc);
                GdiFlush();
                times.push_back(std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - before).count());
            }
            auto settled = times.back();
            times.pop_back();
            std::sort(times.begin(), times.end());
            std::cout << client.right << 'x' << client.bottom << ' '
                      << (mode == rackart::PanelMode::both ? "both" : "front")
                      << (opening ? " open" : " close") << " median=" << times[29]
                      << " ms p95=" << times[56] << " ms settled=" << settled << " ms\n";
        }
    }
}

void renderScreens(const std::filesystem::path& preview, int width, int height, bool modesOnly,
                   bool benchmark = false) {
    HWND window = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, width, height, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "create offscreen panel");
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = width;
    header.biHeight = -height;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    DWORD* pixels = nullptr;
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
    require(bitmap && pixels, "offscreen pixels");
    auto previous = SelectObject(dc, bitmap);
    Rack rack;
    require(rack.load(), "LCD resource");
    if (benchmark) benchmarkLcdZoom(rack, window, dc);
    else if (modesOnly) testPanelModes(rack, window, dc, pixels, width, height);
    else testSinglePanels(rack, window, dc, pixels, header, preview, width, height);
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    DestroyWindow(window);

}
} // namespace
int main(int argc, char** argv) {
    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput startup;
    if (Gdiplus::GdiplusStartup(&token, &startup, nullptr) != Gdiplus::Ok) return 1;
    try {
        if ((argc==2 || argc==3) && std::string(argv[1])=="--routing") {
            routingPanel(argc==3 ? argv[2] : nullptr);
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if ((argc==2 || argc==3) && std::string(argv[1])=="--meters") {
            metersPanel(argc==3 ? argv[2] : nullptr);
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--render-benchmark") {
            renderScreens({}, 1920, 1080, false, true);
            renderScreens({}, 3840, 2160, false, true);
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if (argc==3 && std::string(argv[1])=="--scene-file") {
            auto imported=x32::importScn(x32::readSceneFile(argv[2]));
            auto again=x32::importScn(x32::exportScn(imported));
            require(again.name==imported.name && again.mix->mixer.headAmp==imported.mix->mixer.headAmp,"scene file exchange");
            std::cout << imported.name << '\n';
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if ((argc==2 || argc==3) && std::string(argv[1])=="--usb-recorder") {
            usbRecorderControls(argc==3 ? argv[2] : nullptr);
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if (argc > 1 && (std::string(argv[1]) == "--osc-sync" || std::string(argv[1]) == "--scene-paths")) {
            if (std::string(argv[1]) == "--scene-paths") scenePaths();
            else oscRemoteUpdates();
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if (argc > 1 && std::string(argv[1]) == "--processing") {
            processingPages(); oscMixes(); settings();
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if ((argc==2 || argc==3) && std::string(argv[1])=="--library") {
            libraryControls(argc==3 ? argv[2] : nullptr);
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        if (argc>=2 && std::string(argv[1])=="--utility-effects") {
            utilityAndEffects();
            if (argc==3) renderScreens(argv[2],1920,1080,false);
            Gdiplus::GdiplusShutdown(token);
            return 0;
        }
        bool modesOnly = argc > 1 && std::string(argv[1]) == "--panel-modes";
        if (!modesOnly) {
            selectorAndEncoders();
            routingControls();
            muteGroups();
            sceneControls();
            monitorControls();
            setupControls();
            shutdownPanel(lcd::Profile::classic);
            shutdownPanel(lcd::Profile::v4_13);
            networkDhcp();
            configInitialization();
            homeControls();
            processingPages();
        mouseGestures();
            tooltipTargets();
            destinationMixing();
            oscMixes();
        }
        settings();
        renderScreens(argc > 1 && !modesOnly ? argv[1] : "", 1920, 1080, modesOnly);
        renderScreens({}, 1280, 720, modesOnly);
        renderScreens({}, 2560, 600, modesOnly);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    Gdiplus::GdiplusShutdown(token);
}
