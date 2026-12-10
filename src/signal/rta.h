#pragma once
#include "mixer.h"
#include <cstddef>
#include <cstdint>

namespace x32 {
struct AudioBlock;
struct RtaTap {
    static constexpr int firstEffectSide=dcaStrip+1;
    int strip = -1; // Physical strip, stereo monitor (dcaStrip), or an FX side.
    int effectSide() const { return strip>=firstEffectSide ? strip-firstEffectSide : -1; }
    bool pre = false;
    bool peak = true;
    bool operator==(const RtaTap& other) const { return strip == other.strip && pre == other.pre && peak == other.peak; }
};
struct RtaView {
    enum Page { hidden, eq, meters, graphicEq };
    constexpr RtaView(Page page=hidden,int side=-1) : page(page),side(side) {}
    bool operator==(Page other) const { return page==other; }
    Page page;
    int side;
};
RtaTap analysisTap(const Mixer&, int selected, RtaView);

struct Spectrum {
    static constexpr int bands = 100, rows = 100;
    using Row = std::array<std::uint8_t,bands>; // dB relative to full scale plus 128.
    RtaTap tap;
    std::array<Row,rows> history{};
    std::uint64_t generation = 0, rowsWritten = 0;
    int next() const { return int(rowsWritten % rows); }
    const Row& latest() const { return history[(next() + rows - 1) % rows]; }
    void updateFrom(const Spectrum& source);
};
class Analyzer {
public:
    void configure(unsigned rate);
    void stop();
    void feed(RtaTap, const AudioBlock&, unsigned frames, std::size_t position, unsigned rate = sampleRate48k);
    const Spectrum& spectrum() const { return display; }
private:
    struct Band {
        double b0{}, a1{}, a2{};
        std::array<FilterState,2> state{};
        double peak{}, energy{};
    };
    std::array<Band,Spectrum::bands> filters;
    Spectrum display;
    unsigned currentRate = 0;
    unsigned accumulated = 0;
    std::size_t nextSample = 0;
};
}
