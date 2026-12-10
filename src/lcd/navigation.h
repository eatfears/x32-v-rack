#pragma once
#include "profile.h"
#include <cstddef>

namespace x32 { struct Mixer; }
namespace rackart { struct PanelView; }

namespace lcd {
enum class RoutingPage { input, aesA, aesB, card, xlr, out, aux, p16, user };
RoutingPage routingPage(Profile profile, int index);

struct Tab {
    // Stable within a section, also used by OSC and settings since version 29.
    int id;
    const wchar_t* title;
    int width = 100;
};

struct Section {
    const Tab* tabs;
    int count;
    int visible;
    int indexOf(int id) const;
};

Section section(Profile profile, int page);
bool tabAvailable(int page, int strip, int id);
int nextTab(Profile profile, int page, int strip, int index, int direction);
void normalizeRoute(rackart::PanelView&, int strip, const x32::Mixer&);
int nextLayer(const rackart::PanelView&, int strip, const x32::Mixer&, int direction);
}
