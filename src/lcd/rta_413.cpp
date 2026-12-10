#include "rta_413.h"
#include <algorithm>

namespace lcd {
void drawRta413(Canvas& c, const Gdiplus::Rect& plot, const x32::Spectrum& data, x32::RtaTap tap,
                const x32::Mixer::RtaSettings& settings, bool spectrogram, int opacity) {
    if (!opacity || tap.strip<0 || !(data.tap==tap) || !data.rowsWritten) return;
    const int gainDb=settings.gain*6;
    if (spectrogram) {
        c.spectrum(plot.X,plot.Y,plot.Width,plot.Height,data,true,gainDb,settings.autoGain,opacity,rtaRange413);
        return;
    }

    const auto& latest=data.latest();
    const int gain=settings.autoGain ? std::clamp(122-int(*std::max_element(latest.begin(),latest.end())),0,24) : gainDb;
    const auto height=[&](float value) {
        return int(plot.Height*std::clamp((value-128+gain+rtaRange413)/rtaRange413,0.f,1.f));
    };
    const int rows=int(std::min<std::uint64_t>(data.rowsWritten,x32::Spectrum::rows));
    const float fallPerRow=6.f/settings.decaySeconds();
    const int bottom=plot.Y+plot.Height;
    for (int band=0;band<x32::Spectrum::bands;++band) {
        float bar=latest[band], held=bar;
        for (int age=1;age<rows;++age) {
            const auto& row=data.history[(data.next()+x32::Spectrum::rows-1-age)%x32::Spectrum::rows];
            bar=std::max(bar,float(row[band])-age*fallPerRow);
            if (age<=settings.peakHold*10) held=std::max(held,float(row[band]));
        }
        const int x=plot.X+band*plot.Width/x32::Spectrum::bands;
        const int w=plot.X+(band+1)*plot.Width/x32::Spectrum::bands-x-1;
        const int h=height(bar);
        if (settings.colouredBars) {
            const int zones=int(std::size(c.colors.spectrum))-1;
            for (int z=0;z<zones;++z) {
                const int base=z*plot.Height/zones;
                if (h<=base) break;
                const int end=std::min(h,(z+1)*plot.Height/zones);
                c.box(x,bottom-end,w,end-base,c.colors.spectrum[z+1],opacity);
            }
        } else if (h) c.box(x,bottom-h,w,h,c.colors.amber,opacity);
        if (settings.peakHold && height(held)>h) c.box(x,bottom-height(held),w,2,c.colors.paper,opacity);
    }
}
}
