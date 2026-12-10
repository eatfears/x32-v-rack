#pragma once
#include "effects/effects.h"
#include "effects/effect_signal.h"
#include <algorithm>

namespace lcd {
struct EffectLayout413 {
    int type;
    static constexpr int encoders=6, bands=31, window=4, sideSize=bands+1;
    bool graphic() const { return type>=x32::fxdsp::DualGEQ && type<=x32::fxdsp::TrueEQ; }
    int layers() const {
        const int count=int(x32::effectControls(type).size());
        if (graphic()) return count/sideSize;
        if (type==x32::fxdsp::VintageRoom) return 2; // Freeze is the Decay push action.
        return (count+encoders-1)/encoders;
    }
    int parameter(int layer,int scroll,int encoder) const {
        layer=std::clamp(layer,0,layers()-1);
        if (graphic()) {
            if (!encoder) return -1;
            return sideSize*layer+(encoder==encoders-1 ? bands : scroll+encoder-1);
        }
        if (type==x32::fxdsp::Vintage) {
            // Rack manual, chapter 4: four faders expose a different scale on each layer.
            constexpr int parameters[][encoders]={{1,8,9,2,3,4},{0,6,7,5,-1,-1}};
            return parameters[layer][encoder];
        }
        const int index=encoders*layer+encoder;
        return index<int(x32::effectControls(type).size()) ? index : -1;
    }
};
}

