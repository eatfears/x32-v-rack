#include "navigation.h"
#include "effect_layout.h"
#include "home.h"
#include "effects/effects.h"
#include <algorithm>

namespace lcd {
namespace {
int lastLayer(const rackart::PanelView& view, int strip, const x32::Mixer& mixer) {
    using namespace rackart;
    if (view.page == routingKey && view.profile == Profile::v4_13) {
        const auto page = routingPage(view.profile, view.tab);
        return page == RoutingPage::p16 || page == RoutingPage::user;
    }
    if (view.page == effectsKey && view.tab > 0) {
        const auto& fx = mixer.effects[view.tab - 1];
        if (view.profile==Profile::v4_13) return EffectLayout413{fx.type}.layers()-1;
        constexpr int encoders = enc6 - enc1 + 1;
        return (int(x32::effectControls(fx.type).size()) - 1) / encoders;
    }
    if (view.page == homeKey) return x32::HomePage::layers(strip, view.tab) - 1;
    return view.page == setupKey && view.tab == 5 ? 1 : 0;
}
}

void normalizeRoute(rackart::PanelView& view, int strip, const x32::Mixer& mixer) {
    const auto list = section(view.profile, view.page);
    if (!list.count) {
        view.page = rackart::homeKey;
        view.tab = view.layer = 0;
        return;
    }
    view.tab = std::clamp(view.tab, 0, list.count - 1);
    if (!tabAvailable(view.page, strip, list.tabs[view.tab].id)) view.tab = view.layer = 0;
    view.layer = std::clamp(view.layer, 0, lastLayer(view, strip, mixer));
    if (view.page == rackart::effectsKey && view.tab) view.fxSlot = view.tab - 1;
}

int nextLayer(const rackart::PanelView& view, int strip, const x32::Mixer& mixer, int direction) {
    if (view.page == rackart::homeKey && view.tab == 4)
        return x32::HomePage::moveBand(strip, mixer.channel(strip).processing, view.layer, direction);
    return std::clamp(view.layer + direction, 0, lastLayer(view, strip, mixer));
}
}
