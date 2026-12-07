#include "signal/signal_path.h"
#include "math_constants.h"
#include "effects/effect_signal.h"
#include <algorithm>
#include <cmath>

namespace x32 {
namespace {
int samples(const Mixer::Effect::Delay& delay,int side,unsigned rate) {
    return std::max(int(blockSize),int(std::lround(delay.timeMs[side]*rate/1000.f)));
}
struct BandLimit {
    float low,high;
    BandLimit(float lo,float hi,unsigned rate) {
        low=lo<=10 ? 0.f : 1-std::exp(-math::tau<float> * lo/rate);
        high=hi>=20000 ? 1.f : 1-std::exp(-math::tau<float> * hi/rate);
    }
    float filter(float sample,float& lowState,float& highState) const {
        lowState+=low*(sample-lowState);
        highState+=high*(sample-lowState-highState);
        return highState;
    }
};
}
void ProcessingHistory::readEffects(const Mixer& m,std::array<Plane,16>& wet,std::array<Plane,8>& dry,unsigned n) {
    for (int i=0;i<16;++i) {
        const auto& fx=m.effects[i/2];
        auto& state=rackState[i];
        if (state.type!=fx.type) {
            auto cursor=state.cursor;
            state={}; state.type=fx.type; state.cursor=cursor;
            graphic[i].type=-1;
            if (i<8) effectLines[i]={};
        }
        if (i>=8 || fx.type!=fxdsp::StereoDelay) {
            for (unsigned j=0;j<n;++j) wet[i][j]=state.output[(state.cursor+j)%blockSize];
            continue;
        }
        const auto& line=effectLines[i];
        int distance=samples(fx.delay,i%2,rate);
        for (unsigned j=0;j<n;++j) {
            wet[i][j]=line.valid+int(j)>=distance ?
                effectMemory[i*effectDelaySize+(line.cursor+effectDelaySize-distance+j)%effectDelaySize] : 0.f;
            dry[i][j]=line.dry[(line.cursor+j)%blockSize];
        }
    }
}
void ProcessingHistory::feedEffects(const Mixer& m,const std::array<Plane,16>& inputs,
                                    const std::array<Plane,16>& wet,unsigned n) {
    for (int slot=0;slot<8;++slot)
        if (m.effects[slot].type!=fxdsp::StereoDelay) runSlot(m,slot,inputs,n);
    for (int i=0;i<8;++i) {
        const auto& fx=m.effects[i/2];
        if (fx.type!=fxdsp::StereoDelay) continue;
        auto& line=effectLines[i];
        const auto& d=fx.delay;
        if (!line.valid && std::all_of(inputs[i].begin(),inputs[i].begin()+n,[](float x){return x==0;}) &&
            std::all_of(wet[i^1].begin(),wet[i^1].begin()+n,[](float x){return x==0;})) continue;
        BandLimit inputFilter(d.lowCut,d.highCut,rate),feedbackFilter(d.feedbackLow,d.feedbackHigh,rate);
        // Offline rendering can start without a prior reset().
        if (effectMemory.empty()) effectMemory.resize(8*effectDelaySize);
        for (unsigned j=0;j<n;++j) {
            float feedback=wet[i][j];
            if (d.mode==1) feedback=wet[i^1][j];
            if (d.mode==2) feedback=.5f*(feedback+wet[i^1][j]);
            feedback=feedbackFilter.filter(feedback,line.feedbackLow,line.feedbackHigh);
            float input=inputFilter.filter(inputs[i][j],line.low,line.high);
            effectMemory[i*effectDelaySize+line.cursor]=input+feedback*d.feedback[i%2];
            line.dry[line.cursor%blockSize]=inputs[i][j];
            line.cursor=(line.cursor+1)%effectDelaySize;
        }
        line.valid=std::min(effectDelaySize,line.valid+int(n));
    }
}
void ProcessingHistory::copyEffectHistory(const Mixer& previous,const Mixer& next,ProcessingHistory& tail,unsigned n) {
    tail.rackState=rackState;
    tail.graphic=graphic;
    // Both branches advance from the same position during a crossfade.
    // The old branch reads the original tail and writes only new samples
    // to its own buffer. The ring has more headroom than the transition length.
    tail.priorEffectMemory=rackMemory.data();
    for (int i=0;i<16;++i) tail.forkPosition[i]=rackState[i].cursor;
    tail.effectLines=effectLines;
    for (int i=0;i<8;++i) {
        auto& line=effectLines[i];
        const auto& fx=previous.effects[i/2];
        if (fx.type==fxdsp::StereoDelay && line.valid) {
            if (tail.effectMemory.empty()) tail.effectMemory.resize(8*effectDelaySize);
            int distance=samples(fx.delay,i%2,rate);
            int cursor=(line.cursor+effectDelaySize-distance)%effectDelaySize;
            auto base=i*effectDelaySize;
            for (unsigned j=0;j<std::min(n,unsigned(distance));++j) {
                tail.effectMemory[base+cursor]=effectMemory[base+cursor];
                cursor=(cursor+1)%effectDelaySize;
            }
        }
        if (fx.type!=next.effects[i/2].type) line={};
    }
}
}
