#include "ui/rack.h"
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
    require(rack.view().tab==1, "Talkback A fallback");
    press(enc1);
    require(mixer.talkActive, "Talkback A controls in Preview");
    press(pageRight); press(pageRight);
    require(rack.view().tab==3, "Oscillator fallback");
    press(pageLeft); press(pageLeft); press(pageLeft);
    press(enc6);
    require(rack.view().tab==0 && mixer.monitorSource==5, "PAGE discards pending source");
    rack.setLcdProfile(lcd::Profile::classic,mixer);
    require(rack.view().tab==0 && rack.view().page==monitorKey, "Return to Classic monitor");
    Settings settings;
    settings.mixer.dimPfl=true;
    require(decodeSettings(encodeSettings(settings)).mixer.dimPfl, "Persist Use DIM for PFL");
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
    require(rack.view().profile == lcd::Profile::classic, "Default LCD profile");
    rack.select(x32::busStrip, mixer);
    press(routingKey);
    press(pageRight);
    require(rack.remoteStatus().tab == 5, "Analog Out wire ID");
    press(utilityKey);
    rack.usbPlaying = true;
    rack.setLcdProfile(lcd::Profile::v4_13, mixer);
    require(!rack.utilityOpen() && rack.view().page == routingKey && rack.view().tab == 1 &&
            rack.view().profile == lcd::Profile::v4_13 && rack.displayStrip == x32::busStrip && rack.usbPlaying,
            "Switch cancels utility and preserves the route, strip and transport");

    auto settings = std::make_unique<Settings>();
    settings->view = rack.view();
    auto bytes = encodeSettings(*settings);
    auto restored = decodeSettings(bytes).view;
    Rack reopened;
    reopened.restoreView(restored, mixer);
    require(reopened.view().profile == lcd::Profile::v4_13 && reopened.view().tab == 1 &&
            reopened.remoteStatus().tab == 5, "Restore profile and stable tab ID");
    reopened.setLcdProfile(lcd::Profile::classic, mixer);
    require(reopened.view().page == routingKey && reopened.view().tab == 1, "Return to Classic");

    // In v28 the same saved number (5) was the index of AES50-A.
    bytes.resize(bytes.rfind(' ', bytes.find_last_not_of(' ')) + 1); // PFL dim (v30).
    bytes.resize(bytes.rfind(' ', bytes.find_last_not_of(' ')) + 1);
    bytes.replace(0, bytes.find('\n'), "X32Rack 28");
    reopened.restoreView(decodeSettings(bytes).view, mixer);
    require(reopened.view().profile == lcd::Profile::classic && reopened.view().tab == 5 &&
            reopened.remoteStatus().tab == 1, "Restore legacy positional route");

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
        monitorPreview();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
