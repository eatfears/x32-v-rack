#pragma once
#include "math_constants.h"
#include <algorithm>
#include <cmath>

namespace x32::fxdsp {
enum Type { Hall, Ambience, RichPlate, Room, Chamber, Plate, Vintage, VintageRoom, Gated, Reverse,
    StereoDelay, ThreeTap, FourTap, Chorus, Flanger, Phaser, Dimension, MoodFilter, Rotary, Panner,
    Suboctaver, DelayChamber, ChorusChamber, FlangerChamber, DelayChorus, DelayFlanger, ModDelay,
    DualGEQ, GEQ, DualTrueEQ, TrueEQ, DualDeEsser, DeEsser, Xtec1, DualXtec1, Xtec5, DualXtec5,
    WaveDesigner, Limiter, Combinator, DualCombinator, Fair, FairMS, DualFair, Leisure, DualLeisure,
    Ultimo, DualUltimo, DualEnhancer, Enhancer, DualExciter, Exciter, Imager, Edison, Maxer,
    DualAmp, Amp, DualTube, Tube, DualPitch, Pitch };
inline float gain(float db) { return std::exp2(db*.1660964f); }
inline float pole(float hz,unsigned rate) { return -std::expm1(-math::tau<float> * hz / rate); }
inline float follow(float x,float& state,float coeff) {
    state+=coeff*(x-state);
    if (std::abs(state)<1e-25f) state=0;
    return state;
}
inline float blend(float a,float b,float mix) { return a+(b-a)*mix; }
inline float triangle(double phase) { return float(1-4*std::abs(phase-std::floor(phase)-.5)); }
inline float sine(double phase) {
    float x=triangle(phase);
    return x*(1.5707288f+x*x*(-.6459637f+x*x*.075235f));
}
inline float envelope(float x,float& state,float attack,float release) {
    return follow(std::abs(x),state,std::abs(x)>state ? attack : release);
}
constexpr unsigned longRing=1u<<19, shortRing=1u<<13, laneSize=longRing+7*shortRing+4096;
struct Taps {
    float* memory;
    const float* prior;
    unsigned fork, cursor, valid;
    int primary=0;
    static unsigned capacity(int lane) {
        if (lane>=7) return 2048;
        if (lane==6) return 2*shortRing;
        return lane ? shortRing : longRing;
    }
    static unsigned base(int lane) {
        if (lane>=7) return longRing+7*shortRing+(lane-7)*2048;
        return lane ? longRing+(lane-1)*shortRing : 0;
    }
    float read(int lane,unsigned delay) const {
        if (delay>valid) return 0;
        lane=lane ? lane : primary;
        auto src=prior && delay>cursor-fork ? prior : memory;
        return src[base(lane)+((cursor-delay)&(capacity(lane)-1))];
    }
    float tap(int lane,float distance) const {
        float maxDelay=float(capacity(lane ? lane : primary)-512);
        distance=std::clamp(distance,1.f,maxDelay);
        unsigned whole=unsigned(distance);
        return blend(read(lane,whole),read(lane,whole+1),distance-whole);
    }
    void write(int lane,float sample) const {
        lane=lane ? lane : primary;
        memory[base(lane)+(cursor&(capacity(lane)-1))]=sample;
    }
};
}
