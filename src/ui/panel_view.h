#pragma once
#include "console/setup.h"
#include "lcd/profile.h"

namespace rackart {
enum class PanelMode { front, rear, both };
enum ControlId {
    // Section keys through usbKey are also persisted in panel settings.
    homeKey,
    metersKey,
    routingKey,
    libraryKey,
    effectsKey,
    setupKey,
    monitorKey,
    scenesKey,
    muteGroupKey,
    utilityKey,
    usbKey,
    usbSocket,
    channelSelect,
    soloKey,
    muteKey,
    channelLevel,
    talkLevel,
    talkKey,
    clearSoloKey,
    mainLevel,
    monitorLevel,
    phonesSocket,
    powerSwitch,
    enc1,
    enc2,
    enc3,
    enc4,
    enc5,
    enc6,
    pageLeft,
    pageRight,
    layerUp,
    layerDown
};

struct PanelView {
    lcd::Profile profile = lcd::Profile::classic;
    struct LibraryTab { int load=0,store=0,focus=0,scope=63,scopeRow=0; };
    std::array<LibraryTab,3> libraryTabs{};
    int lastLibraryTab=0;
    int routingRecall413=255, routingScopeRow413=0;
    x32::ConsoleSetup setup;
    bool bodyZoom = false;
    bool muteGroupsOpen = false;
    int page = homeKey, tab = 0, layer = 0;
    int muteGroup = 0;
    int mixRow = 0, sendStart = 0, dca = 0, outputNumber = 0, talkTarget = 0, fxSlot = 0;
};
} // namespace rackart
