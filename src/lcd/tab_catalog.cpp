#include "navigation.h"
#include "ui/panel_view.h"

namespace lcd {
namespace {
constexpr Tab home[] = {{0,L"home"}, {1,L"config"}, {2,L"gate"}, {3,L"dyn"}, {4,L"eq"}, {5,L"sends"}, {6,L"main"}};
constexpr Tab home413[] = {{0,L"HOME",101}, {1,L"CONFIG",100}, {2,L"GATE",100}, {3,L"DYN",100},
                           {4,L"EQ",100}, {5,L"SENDS",100}, {6,L"MAIN",100}};
constexpr Tab meters[] = {{0,L"channel"}, {1,L"mix bus"}, {2,L"aux/fx"}, {3,L"in/out"}, {4,L"rta"}};
constexpr Tab meters413[] = {{0,L"CHANNEL",115}, {1,L"MIX BUS",105}, {2,L"AUX/FX",95},
                             {3,L"IN/OUT",89}, {4,L"RTA",65}, {5,L"AUTOMIX",110}};
constexpr Tab routing[] = {{0,L"home",68}, {5,L"analog out",117}, {6,L"aux out",89}, {7,L"p16 out",89},
                           {3,L"card out",95}, {1,L"aes50-a",89}, {2,L"aes50-b",89}, {4,L"xlr out",86}, {8,L"user",68}};
constexpr Tab routing413[] = {{0,L"INPUT",68},{1,L"AES A",67},{2,L"AES B",67},{3,L"CARD",67},{4,L"XLR",67},
                              {5,L"OUT",68},{6,L"AUX",67},{7,L"P16",67},{8,L"USER",67}};
constexpr Tab library[] = {{0,L"channel"}, {1,L"effects"}, {2,L"routing"}};
constexpr Tab library413[] = {{0,L"CHANNEL"}, {1,L"EFFECTS"}, {2,L"ROUTING"}, {3,L"AES50"}};
constexpr Tab effects[] = {{0,L"home"}, {1,L"fx1",60}, {2,L"fx2",60}, {3,L"fx3",60}, {4,L"fx4",60},
                           {5,L"fx5",60}, {6,L"fx6",60}, {7,L"fx7",60}, {8,L"fx8",60}};
constexpr Tab effects413[] = {{0,L"HOME",95},{1,L"FX1",60},{2,L"FX2",60},{3,L"FX3",60},{4,L"FX4",60},
                              {5,L"FX5",60},{6,L"FX6",60},{7,L"FX7",60},{8,L"FX8",60}};
constexpr Tab setup[] = {{0,L"global",79}, {1,L"config",75}, {2,L"remote",87}, {3,L"network",97},
                         {4,L"scribble strip",142}, {5,L"preamps",99}, {6,L"card",62}};
constexpr Tab setup413[] = {{0,L"GLOBAL",96},{1,L"CONFIG",84},{2,L"REMOTE",96},{3,L"NETWORK",114},
                            {4,L"NAME/ICON",125},{5,L"PREAMPS",111},{6,L"CARD",76}};
constexpr Tab monitor[] = {{0,L"monitor"}, {1,L"talkback A",111}, {2,L"talkback B",111}, {3,L"oscillator"}};
constexpr Tab monitor413[] = {{0,L"MONITOR",105}, {1,L"TALKBACK A",135}, {2,L"TALKBACK B",135}, {3,L"OSCILLATOR",136}};
constexpr Tab scenes[] = {{0,L"home",101}, {5,L"MIDI"}, {3,L"param safe",116}, {4,L"chan safe",121}};
constexpr Tab scenes413[] = {{0,L"CUES",85}, {1,L"SCENES",95}, {2,L"SNIPPETS",110},
                             {3,L"PARAM SAFE",135}, {4,L"CHAN SAFE",130}, {5,L"MIDI",65}};
constexpr Tab usb[] = {{0,L"home"}, {1,L"config"}};

constexpr Tab usb413[] = {{0,L"HOME"}, {1,L"CONFIG"}};

template<std::size_t N>
constexpr Section listed(const Tab (&tabs)[N], int visible = int(N)) {
    return {tabs, int(N), visible};
}

Section classicSection(int page) {
    using namespace rackart;
    switch (page) {
    case homeKey: return listed(home);
    case metersKey: return listed(meters);
    case routingKey: return listed(routing, 7);
    case libraryKey: return listed(library);
    case effectsKey: return listed(effects);
    case setupKey: return listed(setup);
    case monitorKey: return listed(monitor);
    case scenesKey: return listed(scenes);
    case usbKey: return listed(usb);
    default: return {};
    }
}
}

Section section(Profile profile, int page) {
    switch (profile) {
    case Profile::v4_13:
        if (page == rackart::usbKey) return listed(usb413);
        if (page == rackart::effectsKey) return listed(effects413);
        if (page == rackart::libraryKey) return listed(library413);
        if (page == rackart::setupKey) return listed(setup413);
        if (page == rackart::homeKey) return listed(home413);
        if (page == rackart::scenesKey) return listed(scenes413);
        if (page == rackart::routingKey) return listed(routing413);
        if (page == rackart::metersKey) return listed(meters413);
        if (page == rackart::monitorKey) return listed(monitor413);
        return classicSection(page);
    case Profile::classic: return classicSection(page);
    }
    return {};
}

RoutingPage routingPage(Profile profile, int index) {
    return RoutingPage(section(profile, rackart::routingKey).tabs[index].id);
}

int Section::indexOf(int id) const {
    for (int i = 0; i < count; ++i)
        if (tabs[i].id == id) return i;
    return -1;
}

bool tabAvailable(int page, int strip, int id) {
    using namespace x32;
    if (page != rackart::homeKey) return true;
    switch (id) {
    case 0: case 6: return true;
    case 1: return strip < matrixStrip;
    case 2: return strip < channelCount;
    case 3: return strip < channelCount || (strip >= busStrip && strip < dcaStrip);
    case 4: return strip < dcaStrip;
    case 5: return sendCount(strip) != 0;
    default: return false;
    }
}

int nextTab(Profile profile, int page, int strip, int index, int direction) {
    const auto list = section(profile, page);
    for (int i = index + direction; i >= 0 && i < list.count; i += direction)
        if (tabAvailable(page, strip, list.tabs[i].id)) return i;
    return index;
}
}
