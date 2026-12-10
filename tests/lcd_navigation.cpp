#include "ui/rack.h"
#include "lcd/effect_layout.h"
#include <algorithm>
#include "app/settings.h"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void classicNavigation() {
    using namespace rackart;
    Rack rack;
    x32::Mixer mixer;
    rack.setLcdProfile(lcd::Profile::classic, mixer);
    const auto press = [&](ControlId key) {
        const auto& c = controls[key];
        rack.press(c.x, c.y, mixer);
        rack.release(c.x, c.y, mixer);
    };
    struct Section { ControlId key; int last; };
    for (auto section : {Section{homeKey, 6}, {metersKey, 4}, {routingKey, 8}, {libraryKey, 2},
                         {effectsKey, 8}, {setupKey, 6}, {monitorKey, 3}, {scenesKey, 3}, {usbKey, 1}}) {
        press(section.key);
        for (int i = 0; i <= section.last; ++i) {
            require(rack.view().page == section.key && rack.view().tab == i && rack.view().layer == 0,
                    "Classic forward tab order");
            press(pageRight);
        }
        for (int i = section.last; i >= 0; --i) {
            require(rack.view().tab == i, "Classic reverse tab order and right boundary");
            press(pageLeft);
        }
        require(rack.view().tab == 0, "Classic left boundary");
    }
    press(homeKey);
    rack.select(x32::busStrip, mixer);
    press(pageRight);
    press(pageRight);
    require(rack.view().tab == 3, "Bus skips Gate");
    press(layerDown);
    require(rack.view().layer == 1, "Bus dynamics second layer");
    press(pageRight);
    require(rack.view().tab == 4 && rack.view().layer == 0, "PAGE resets layer");
    press(routingKey);
    press(pageRight);
    press(utilityKey);
    require(rack.view().page == libraryKey && rack.view().tab == 2, "Routing library shortcut");
    press(utilityKey);
    require(rack.view().page == routingKey && rack.view().tab == 1, "Restore utility origin");
}

void monitorPreview() {
    using namespace rackart;
    Rack rack;
    x32::Mixer mixer;
    const auto press = [&](ControlId id) {
        const auto& c = controls[id];
        rack.press(c.x,c.y,mixer);
        rack.release(c.x,c.y,mixer);
    };
    const auto turn = [&](ControlId id, int steps) {
        rack.turn(controls[id].x,controls[id].y,steps,mixer);
    };
    rack.setLcdProfile(lcd::Profile::v4_13,mixer);
    press(monitorKey);
    const int level = mixer.monitorGain.step();
    turn(enc1,-1); press(enc1);
    turn(enc2,6); press(enc2);
    turn(enc3,5); press(enc3);
    turn(enc4,3); press(enc4);
    turn(enc5,-2); press(enc5);
    require(mixer.monitorGain.step()<level && mixer.monitorMute && mixer.dimPfl &&
            !mixer.soloOptions[x32::masterControl] && mixer.monitorDelay.on && mixer.monitorDelay.tenths==8 &&
            mixer.monitorDim && mixer.dimDb==-17 && mixer.monitorMono && mixer.sourceTrimHalfDb==-2,
            "Preview encoder assignments");
    turn(enc2,1); press(enc2);
    require(mixer.soloOptions[x32::masterControl], "Use Master Fader follows Use DIM for PFL");
    turn(enc6,3);
    require(mixer.monitorSource==1, "Source rotation only moves focus");
    mixer.monitorSource=2;
    press(enc6);
    require(mixer.monitorSource==4, "Confirm pending source after external change");
    mixer.monitorSource=5;
    press(enc6);
    require(mixer.monitorSource==5, "Idle source selector tracks external changes");
    turn(enc6,-1); press(pageRight);
    require(rack.view().tab==1, "Talkback A page");
    press(enc1);
    require(mixer.talkActive, "Talkback A controls in Preview");
    const int lamp = mixer.lampBrightness;
    const bool lampOn = mixer.lampOn;
    for (auto blank : {enc2,enc5}) { turn(blank,2); press(blank); }
    require(mixer.lampBrightness==lamp && mixer.lampOn==lampOn &&
            !mixer.talkLatch[0] && rack.view().talkTarget==0, "Blank Talkback controls are inert");
    press(enc6); turn(enc6,1); press(enc6);
    require(mixer.talkDest[0] && mixer.talkDest[1], "Assign two buses to A");
    press(enc6);
    require(mixer.talkDest[0] && !mixer.talkDest[1], "Remove only the focused assignment");
    turn(enc6,17); press(enc6); press(enc4);
    require(mixer.talkDest.back() && mixer.talkLatch[0], "Talkback A mono destination and latch");
    press(pageRight);
    turn(enc6,-16); press(enc6);
    const auto trim = mixer.talkTrim[1].step();
    const bool dim = mixer.talkDim[1];
    turn(enc3,-1); press(enc3);
    require(mixer.talkDestB[1] && !mixer.talkDestB.front() && !mixer.talkDest[1] &&
            !mixer.talkDestB.back() && mixer.talkTrim[1].step()<trim &&
            mixer.talkDim[1]!=dim && !mixer.talkLatch[1], "Talkback B independent controls");
    press(pageRight);
    const auto initial = mixer.oscillator;
    turn(enc5,5); press(enc5); press(enc2);
    require(mixer.oscillator.frequency==initial.frequency && !mixer.oscillator.alternate &&
            !mixer.oscillator.enabled, "Unused generator controls are inert");
    turn(enc1,-1); turn(enc2,2); turn(enc3,-3);
    require(mixer.oscillator.level.step()<initial.level.step() &&
            mixer.oscillator.frequency[0]==initial.frequency[0]+2 &&
            mixer.oscillator.frequency[1]==initial.frequency[1]-3, "Level and both frequencies");
    turn(enc4,2); turn(enc6,25);
    require(mixer.oscillator.type==0 && mixer.oscillator.destination==0, "Oscillator pending choices");
    press(enc4); press(enc6); press(enc1); press(enc3);
    require(mixer.oscillator.type==2 && mixer.oscillator.destination==25 && mixer.oscillator.enabled &&
            mixer.oscillator.alternate, "Oscillator type, destination, enable and alternate frequency");
    mixer.oscillator.destination=x32::oscMainLR;
    press(enc6);
    require(mixer.oscillator.destination==x32::oscMainLR, "Idle oscillator selector follows external assignment");
    press(pageLeft); press(pageLeft); press(pageLeft);
    press(enc6);
    require(rack.view().tab==0 && mixer.monitorSource==5, "PAGE discards pending source");
    rack.setLcdProfile(lcd::Profile::classic,mixer);
    require(rack.view().tab==0 && rack.view().page==monitorKey, "Return to Classic monitor");
    Settings settings;
    settings.mixer.dimPfl=true;
    require(decodeSettings(encodeSettings(settings)).mixer.dimPfl, "Persist Use DIM for PFL");
}

void metersPreview() {
    using namespace rackart;
    Rack rack;
    x32::Mixer m;
    const auto press=[&](ControlId key) {
        const auto& c=controls[key];
        rack.press(c.x,c.y,m); rack.release(c.x,c.y,m);
    };
    const auto turn=[&](ControlId key,int steps) {rack.turn(controls[key].x,controls[key].y,steps,m);};
    rack.setLcdProfile(lcd::Profile::v4_13,m);
    press(metersKey); press(pageLeft);
    auto saved=std::make_unique<Settings>();
    saved->mixer=m;
    const auto before=encodeSettings(*saved);
    for (int i=0;i<4;++i) {
        require(rack.view().tab==i,"Preview meter bank order");
        for (auto id:{enc1,enc2,enc3,enc4,enc5,enc6}) {turn(id,3); press(id);}
        press(layerDown); press(layerUp);
        saved->mixer=m;
        require(rack.view().layer==0 && encodeSettings(*saved)==before,"All six unassigned encoders are inert");
        press(pageRight);
    }
    turn(enc1,3); press(enc1);
    turn(enc2,2); press(enc2); turn(enc3,3); press(enc3);
    press(enc4); turn(enc4,2); turn(enc5,-2); press(enc5); turn(enc6,1); press(enc6);
    require(m.rta.geqPost && m.rta.peakHold==2 && m.rta.meterSpec && m.rta.decay==9 &&
            !m.rta.peakDetector && !m.rta.autoGain && m.rta.gain==7 && m.rta.visibility==4 &&
            m.rta.meterPre && m.rta.source==1 && !m.rta.colouredBars,"RTA turn and push bindings");
    press(pageRight); press(pageRight); press(layerDown);
    require(rack.view().tab==5 && rack.view().layer==0,"Automix right boundary");
    press(enc1); press(enc2); press(enc3); turn(enc3,-2); turn(enc1,1);
    press(enc6); press(enc6); turn(enc6,9);
    require(m.automix.enabled[0] && m.automix.enabled[1] && m.automix.group[0]==1 &&
            m.automix.group[7]==2 && m.automix.weight[0]==-2 && m.automix.weight[7]==9,"Both Automix banks");
    saved->view=rack.view(); saved->mixer=m;
    auto restored=std::make_unique<Settings>(decodeSettings(encodeSettings(*saved)));
    require(restored->view.tab==5 && restored->mixer.automix.weight==m.automix.weight &&
            restored->mixer.automix.group==m.automix.group && restored->mixer.automix.enabled==m.automix.enabled &&
            restored->mixer.rta.options()==m.rta.options() && restored->mixer.rta.decay==9 &&
            !restored->mixer.rta.peakDetector,"Persist Automix, RTA and stable page ID");
    for (int i=4;i>=0;--i) {press(pageLeft);require(rack.view().tab==i,"Reverse Preview page order");}
    press(homeKey); press(metersKey);
    require(rack.view().tab==0 && rack.onMeters(),"Reopen METERS");
    rack.setLcdProfile(lcd::Profile::classic,m);
    require(rack.onMeters() && rack.view().tab==0,"Return to Classic meters");
}

void setupPreview() {
    using namespace rackart;
    Rack rack;
    x32::Mixer mixer;
    rack.setLcdProfile(lcd::Profile::v4_13,mixer);
    auto press=[&](ControlId id) {
        const auto& c=controls[id];
        rack.press(c.x,c.y,mixer);
        rack.release(c.x,c.y,mixer);
    };
    auto turn=[&](ControlId id,int steps) {
        const auto& c=controls[id];
        rack.turn(c.x,c.y,steps,mixer);
    };
    press(setupKey);
    for (int i=0;i<2;++i) press(pageRight);
    turn(enc5,5);press(enc5);
    require(rack.consoleSetup().midiIoEnable()&(1<<9),"Remote receive pan uses the OSC Rx bit");
    press(pageRight);
    press(enc1);
    rack.consoleSetup().assignAddress(0,{192,168,0,66});
    turn(enc5,1);
    press(pageRight);press(pageLeft);
    require(!rack.consoleSetup().addressDraft && rack.consoleSetup().addresses[0][3]==66,"Discard IP draft");
    turn(enc5,1);press(enc6);
    require(rack.consoleSetup().addresses[0][3]==67,"Assign static IP");
    press(pageRight);
    turn(enc2,4);press(enc2);
    turn(enc3,2);press(enc3);
    turn(enc5,2);press(enc5);
    press(enc6);turn(enc5,1);press(enc5);press(enc6);
    press(homeKey);
    auto saved=std::make_unique<Settings>();
    saved->view=rack.view();
    auto restored=decodeSettings(encodeSettings(*saved));
    Rack restarted;
    restarted.restoreView(restored.view,mixer);
    const auto& tag=restarted.consoleSetup().strips[restarted.displayStrip];
    require(restarted.view().page==homeKey && tag.name=="BDB" && tag.icon==2 && tag.color==12,
            "HOME restores the strip configured with the SETUP encoders");
    press(setupKey);
    for (int i=0;i<5;++i) press(pageRight);
    turn(enc1,1);press(layerDown);turn(enc5,1);press(enc5);
    require(mixer.headAmp[15]==5 && mixer.phantom[15] && !mixer.channels[15].processing.trimStep,
            "Second local bank and second layer address HA16");
    turn(enc1,1);turn(enc5,1);press(enc5);
    require(mixer.headAmp[15]==5 && mixer.phantom[15],"Unavailable bank leaves local HA untouched");
    press(pageRight);
    turn(enc2,2);
    require(mixer.cardMode==0,"Card mode staged");
    press(enc2);saved->mixer=mixer;
    require(decodeSettings(encodeSettings(*saved)).mixer.cardMode==2,"X-USB mode persisted");
    rack.setLcdProfile(lcd::Profile::classic,mixer);
    require(rack.view().tab==6 && rack.view().page==setupKey,"Return to Classic Card");
}



void effectsPreview() {
    using namespace rackart;
    using namespace x32;
    using lcd::EffectLayout413;
    for (int type=0;type<int(std::size(effectTypes));++type) {
        const EffectLayout413 layout{type};
        const auto count=effectControls(type).size();
        std::vector<bool> reached(count);
        for (int layer=0;layer<layout.layers();++layer)
            for (int scroll=0;scroll<=(layout.graphic()?layout.bands-layout.window:0);++scroll)
                for (int enc=0;enc<layout.encoders;++enc) {
                    const int index=layout.parameter(layer,scroll,enc);
                    require(index>=-1 && index<int(count),"FX layout parameter bounds");
                    if (index>=0) reached[index]=true;
                }
        if (type==fxdsp::VintageRoom) reached.back()=true; // Freeze is reached through push.
        require(std::find(reached.begin(),reached.end(),false)==reached.end(),"FX layout covers catalog");
    }
    Rack rack; Mixer m;
    auto press=[&](ControlId id){rack.press(controls[id].x,controls[id].y,m);rack.release(controls[id].x,controls[id].y,m);};
    auto turn=[&](ControlId id,int n){rack.turn(controls[id].x,controls[id].y,n,m);};
    rack.setLcdProfile(lcd::Profile::v4_13,m);
    press(effectsKey);press(enc6);
    auto& fx=m.effects[0];
    selectEffect(fx,fxdsp::VintageRoom);press(enc2);
    require(fx.values[12]==1 && fx.values[1]==1.94f,"Vintage Room freeze and decay are independent");
    selectEffect(fx,fxdsp::StereoDelay);press(layerDown);turn(enc6,-1);
    require(fx.values[11]<20000 && rack.view().tab==1,"Delay second layer sixth parameter");
    press(enc6);turn(enc6,7);press(enc6);
    auto& eq=m.effects[7];
    selectEffect(eq,fxdsp::DualGEQ);press(enc1);
    require(rack.remoteStatus().geqOnFaders,"GEQ on faders status");
    turn(enc1,99); turn(enc5,5);turn(enc6,3);
    require(eq.values[30]>0 && eq.values[31]>0,"GEQ scroll reaches last band and master");
    press(enc4);press(layerDown);turn(enc2,-4);
    require(eq.values[59]<0 && eq.values[62]==eq.values[30] && eq.values[63]==eq.values[31],"GEQ B uses distinct parameters");
    press(enc2);press(enc3);press(enc5);
    require(m.rta.geqPost && m.rta.geqSpec && eq.values[59]==0 && eq.values[30]>0,"GEQ side reset and RTA controls");
    rack.consoleSetup().preferences|=1;
    auto lib=rack.library();
    selectEffect(m.effects[0],fxdsp::GEQ);
    lib[1][0]=std::make_shared<Preset>(capturePreset(PresetBank::effects,0,m,rack.consoleSetup()));
    rack.restoreLibrary(std::move(lib));
    press(utilityKey);press(enc2);press(enc1);press(utilityKey);
    require(eq.type==fxdsp::DualGEQ && rack.view().tab==8 && rack.view().layer==1,"Cancel FX preset and restore side B");
    press(utilityKey);press(enc2);press(enc6);press(utilityKey);
    require(eq.type==fxdsp::GEQ && rack.view().tab==8 && rack.view().fxSlot==7 && rack.view().layer==0,"Recall shorter FX and normalize origin");
    press(enc6);
    require(rack.view().tab==0 && rack.view().fxSlot==7,"FX HOME from sixth encoder");
}


void profileSwitch() {
    using namespace rackart;
    Rack rack;
    x32::Mixer mixer;
    const auto press = [&](ControlId key) {
        const auto& c = controls[key];
        rack.press(c.x, c.y, mixer);
        rack.release(c.x, c.y, mixer);
    };
    require(rack.view().profile == lcd::Profile::v4_13, "Default LCD profile");
    rack.setLcdProfile(lcd::Profile::classic, mixer);
    rack.select(x32::busStrip, mixer);
    press(routingKey);
    press(pageRight);
    require(rack.remoteStatus().tab == 5, "Analog Out wire ID");
    press(utilityKey);
    rack.usbPlaying = true;
    rack.setLcdProfile(lcd::Profile::v4_13, mixer);
    require(!rack.utilityOpen() && rack.view().page == routingKey && rack.view().tab == 5 &&
            rack.view().profile == lcd::Profile::v4_13 && rack.displayStrip == x32::busStrip && rack.usbPlaying,
            "Switch cancels utility and preserves the route, strip and transport");

    auto settings = std::make_unique<Settings>();
    settings->view = rack.view();
    auto bytes = encodeSettings(*settings);
    auto restored = decodeSettings(bytes).view;
    Rack reopened;
    reopened.restoreView(restored, mixer);
    require(reopened.view().profile == lcd::Profile::v4_13 && reopened.view().tab == 5 &&
            reopened.remoteStatus().tab == 5, "Restore profile and stable tab ID");
    reopened.setLcdProfile(lcd::Profile::classic, mixer);
    require(reopened.view().page == routingKey && reopened.view().tab == 1, "Return to Classic");
    settings->view = reopened.view();
    require(decodeSettings(encodeSettings(*settings)).view.profile == lcd::Profile::classic,
            "Preserve explicitly saved Classic profile");

    // In v28 the same saved number (5) was the index of AES50-A.
    bytes.resize(bytes.rfind('\n')); // v34 library settings.
    bytes.resize(bytes.rfind('\n')); // v33 SETUP settings.
    bytes.resize(bytes.rfind('\n')); // v32 iQ settings.
    bytes.resize(bytes.rfind('\n')); // v31 meter settings.
    bytes.resize(bytes.rfind(' ', bytes.find_last_not_of(' ')) + 1); // PFL dim (v30).
    bytes.resize(bytes.rfind(' ', bytes.find_last_not_of(' ')) + 1);
    bytes.replace(0, bytes.find('\n'), "X32Rack 28");
    reopened.restoreView(decodeSettings(bytes).view, mixer);
    require(reopened.view().profile == lcd::Profile::v4_13 &&
            reopened.remoteStatus().tab == 1, "Migrate legacy positional route to default profile");

    press(routingKey);
    const auto bank = mixer.inputPatch().banks[0];
    rack.turn(controls[enc1].x, controls[enc1].y, 1, mixer);
    rack.setLcdProfile(lcd::Profile::classic, mixer);
    press(enc1);
    require(mixer.inputPatch().banks[0] == bank, "Switch discards unconfirmed input patch");
    press(homeKey);
    press(layerDown);
    rack.setLcdProfile(lcd::Profile::v4_13, mixer);
    require(rack.view().page == homeKey && rack.view().tab == 0 && rack.view().layer == 1,
            "Switch retains a valid layer");
}
}

int main() {
    try {
        classicNavigation();
        profileSwitch();
        effectsPreview();
        monitorPreview();
        metersPreview();
        setupPreview();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
