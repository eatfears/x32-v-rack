#include "rta.h"
#include "math_constants.h"
#include "signal_path.h"
#include <algorithm>
#include <atomic>
#include <cmath>

namespace x32 {
RtaTap analysisTap(const Mixer& mix, int selected, RtaView view) {
    if (view == RtaView::hidden) return {};
    if (view == RtaView::eq) return {selected < dcaStrip ? selected : -1, mix.rta.eqPre,mix.rta.peakDetector};
    if (mix.rta.soloPriority && (mix.keySoloStrip >= 0 ||
        std::any_of(mix.channels.begin(),mix.channels.end(),[](const Channel& c){ return c.solo; })))
        return {dcaStrip,false,mix.rta.peakDetector};
    if (view==RtaView::graphicEq && !mix.rta.geqSource)
        return view.side>=0 && view.side<2*effectRackSlots ?
            RtaTap{RtaTap::firstEffectSide+view.side,!mix.rta.geqPost,mix.rta.peakDetector} : RtaTap{};
    if (mix.rta.source == 1) return {dcaStrip,false,mix.rta.peakDetector};
    int id = mix.rta.source ? mix.rta.source - 2 : selected;
    return {id < dcaStrip ? id : -1,mix.rta.meterPre,mix.rta.peakDetector};
}
void Spectrum::updateFrom(const Spectrum& source) {
    if (generation != source.generation || source.rowsWritten - rowsWritten >= rows) {
        *this = source;
        return;
    }
    while (rowsWritten < source.rowsWritten) {
        const auto i = next();
        history[i] = source.history[i];
        ++rowsWritten;
    }
}
void Analyzer::configure(unsigned rate) {
    currentRate = rate;
    stop();
    // Bands are 1/10 octave wide, with 1.25 kHz at position 60.
    for (int i = 0; i < Spectrum::bands; ++i) {
        double hz = 1250 * std::exp2((i - 60) / 10.);
        double w = math::tau<double> * hz / rate;
        double alpha = std::sin(w) * std::sinh(std::log(2.) * 0.05 * w / std::sin(w));
        filters[i].b0 = alpha / (1 + alpha);
        filters[i].a1 = -2 * std::cos(w) / (1 + alpha);
        filters[i].a2 = (1 - alpha) / (1 + alpha);
    }
}
void Analyzer::stop() {
    if (display.tap.strip >= 0) display = {};
}
void Analyzer::feed(RtaTap tap, const AudioBlock& block, unsigned frames, std::size_t position, unsigned rate) {
    if (rate != currentRate) configure(rate);
    if (tap.strip < 0) { stop(); return; }
    if (!(tap == display.tap) || position != nextSample || position == 0) {
        // Live and offline sources publish to the same display.
        static std::atomic<std::uint64_t> nextGeneration{1};
        display = {};
        display.generation = nextGeneration.fetch_add(1, std::memory_order_relaxed);
        display.tap = tap;
        accumulated = 0;
        for (auto& f : filters) { f.state = {}; f.peak = f.energy = 0; }
    }
    nextSample = position + frames;
    bool monitor = tap.strip == dcaStrip;
    const int fx=tap.effectSide();
    const Plane& left = fx>=0 ? (tap.pre ? block.fxInputs[fx] : block.geqOutput) : monitor ? block.monitorLeft : (tap.pre ? block.preEq : block.postEq)[tap.strip];
    const Plane* right = monitor ? &block.monitorRight : tap.strip == stereoStrip ?
                         (tap.pre ? &block.mainPreEqRight : &block.mainPostEqRight) : nullptr;
    const unsigned interval = rate / 10;
    for (unsigned offset = 0; offset < frames;) {
        unsigned count = std::min(frames-offset, interval-accumulated);
        for (auto& f : filters) {
            auto process = [&](const Plane& plane, FilterState& s) {
                for (unsigned j = offset; j < offset + count; ++j) {
                    double in = f.b0 * plane[j];
                    double out = in + s.z1;
                    s.z1 = s.z2 - f.a1*out;
                    s.z2 = -in - f.a2*out;
                    if (tap.peak) f.peak = std::max(f.peak,std::abs(out));
                    else f.energy += out*out;
                }
                if (std::abs(s.z1) + std::abs(s.z2) < 1e-20) s = {};
            };
            process(left,f.state[0]);
            if (right) process(*right,f.state[1]);
        }
        offset += count;
        accumulated += count;
        if (accumulated == interval) {
            auto& row = display.history[display.next()];
            for (int i = 0; i < Spectrum::bands; ++i) {
                double amplitude=tap.peak ? filters[i].peak : std::sqrt(filters[i].energy/(interval*(right ? 2 : 1)));
                double db = 20 * std::log10(std::max(amplitude,1e-8));
                row[i] = std::uint8_t(std::clamp(std::lround(128+db),0L,128L));
                filters[i].peak = filters[i].energy = 0;
            }
            ++display.rowsWritten;
            accumulated = 0;
        }
    }
}
}
