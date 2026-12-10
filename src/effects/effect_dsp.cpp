#include "effect_time.h"
#include "sample_rate.h"

namespace x32 {
using namespace fxdsp;
struct ProcessingHistory::SlotCache {
    unsigned rate=0;
    Mixer::Effect settings;
    std::array<std::optional<Temporal>,2> temporal;
    std::array<std::optional<Colour>,2> colour;
};
ProcessingHistory::ProcessingHistory() : rackCache(std::make_unique<SlotCache[]>(8)) {}
ProcessingHistory::~ProcessingHistory() = default;

constexpr float centers[]={20,25,31.5f,40,50,63,80,100,125,160,200,250,315,400,500,630,
            800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000};
void prepareTrueEq(EffectSettings& fx) {
    if (fx.type!=TrueEQ && fx.type!=DualTrueEQ) return;
    for (unsigned rate:{sampleRate44k1,sampleRate48k}) {
        for (int lr=0;lr<(fx.type==DualTrueEQ ? 2 : 1);++lr) {
            const float* p=fx.values.data()+32*lr;
            auto& drives=fx.trueEq[rate==sampleRate44k1][lr];
            std::copy_n(p,31,drives.begin());
            // Compensate for overlap between adjacent third-octave filters.
            for (int pass=0;pass<6;++pass) {
                for (int k=0;k<31;++k) {
                    float response=0;
                    for (int j=std::max(0,k-4);j<std::min(31,k+5);++j) {
                        if (j==k || !drives[j]) continue;
                        response+=float(peakFilter(centers[j],4.32f,drives[j],rate).responseDb(centers[k],rate));
                    }
                    drives[k]=std::clamp(p[k]-response,-27.f,27.f);
                }
            }
        }
    }
}
void ProcessingHistory::processGraphic(const Mixer::Effect& fx,int side,Plane& audio,unsigned n) {
    auto& eq=graphic[side];
    const float* p=fx.values.data()+((fx.type==DualGEQ || fx.type==DualTrueEQ) ? 32*(side&1) : 0);
    if (eq.type!=fx.type || !std::equal(eq.settings.begin(),eq.settings.end(),p)) {
        std::array<float,31> drives;
        if (fx.type==TrueEQ || fx.type==DualTrueEQ) {
            const auto& prepared=fx.trueEq[rate==sampleRate44k1][fx.type==DualTrueEQ ? side&1 : 0];
            drives=prepared;
        } else std::copy_n(p,31,drives.begin());
        eq.count=0;
        for (int k=0;k<31;++k) {
            eq.bands[k]=peakFilter(centers[k],4.32f,drives[k],rate);
            if (!eq.bands[k].identity()) eq.active[eq.count++]=k;
        }
        eq.gain=gain(p[31]); eq.state={}; eq.type=fx.type;
        std::copy_n(p,32,eq.settings.begin());
    }
    for (int i=0;i<eq.count;++i) {
        int band=eq.active[i];
        for (unsigned j=0;j<n;++j) audio[j]=eq.bands[band].sample(audio[j],eq.state[band]);
    }
    if (eq.gain!=1) for (unsigned j=0;j<n;++j) audio[j]*=eq.gain;
}

void ProcessingHistory::collectEffectMeters(AudioBlock& b) const {
    b.fxGainReduction.fill(0);
    for (int i=0;i<16;++i) {
        const auto& state=rackState[i];
        if (state.type==Combinator || state.type==DualCombinator) b.fxBands[i]=state.bandMeter;
        if (state.type<Fair || state.type>DualUltimo) continue;
        const auto& unit=rackCache[i/2].colour[i%2];
        if (unit && unit->enabled && unit->type==state.type)
            b.fxGainReduction[i]=1.f-compress(state.envelope,unit->threshold,unit->ratio);
    }
}
void ProcessingHistory::runSlot(const Mixer& m,int slot,const std::array<Plane,16>& inputs,unsigned n) {
    int left=slot*2;
    const auto& fx=m.effects[slot];
    auto* states=rackState.data()+left;
    if (fx.type>=DualGEQ && fx.type<=TrueEQ) {
        for (int lr=0;lr<2;++lr) {
            if (slot>=4 || !m.fxFeed[left+lr]) continue;
            auto signal=inputs[left+lr];
            processGraphic(fx,left+lr,signal,n);
            auto& s=states[lr];
            for (unsigned j=0;j<n;++j) s.output[s.cursor++%blockSize]=signal[j];
        }
        return;
    }
    unsigned first=0;
    if (!states[0].running) {
        while (first<n && !inputs[left][first] && !inputs[left+1][first]) ++first;
        for (int lr=0;lr<2;++lr) states[lr].cursor+=first;
        if (first==n) return;
        states[0].running=true;
    }
    bool timed=(fx.type<=ModDelay && fx.type!=Suboctaver) || fx.type>=DualPitch;
    bool useRing=timed && fx.type!=MoodFilter && fx.type!=Phaser && fx.type!=Panner;
    // reset() prepares the workspace before the audio device starts.
    if (useRing && slot>=4) return;
    if (useRing && rackMemory.empty()) rackMemory.resize(8*laneSize);
    auto& cache=rackCache[slot];
    auto& temporal=cache.temporal;
    auto& colour=cache.colour;
    if (cache.rate!=rate || cache.settings.type!=fx.type || cache.settings.values!=fx.values) {
        cache.settings=fx;
        cache.rate=rate;
        for (int lr=0;lr<2;++lr) {
            if (timed) temporal[lr].emplace(cache.settings,lr,rate);
            else colour[lr].emplace(cache.settings,lr,rate);
        }
    }
    if (fx.type==Combinator || fx.type==DualCombinator)
        for (int lr=0;lr<2;++lr) states[lr].bandMeter.fill(0);
    bool midSide=fx.type==FairMS || (fx.type==DeEsser && fx.values[5]);
    for (unsigned j=first;j<n;++j) {
        float x[]={inputs[left][j],inputs[left+1][j]};
        float loop[]={states[0].feedback,states[1].feedback},y[2];
        if (midSide) {
            float mid=(x[0]+x[1])*.5f;
            x[1]=(x[0]-x[1])*.5f; x[0]=mid;
        }
        for (int lr=0;lr<2;++lr) {
            auto& s=states[lr];
            if (timed) {
                unsigned base=(left+lr)*laneSize;
                Taps taps{useRing ? rackMemory.data()+base : nullptr,
                    priorEffectMemory && useRing ? priorEffectMemory+base : nullptr,
                    forkPosition[left+lr],s.cursor,s.valid};
                Taps partner=taps;
                if (fx.type==ThreeTap || fx.type==FourTap) {
                    int other=left+1-lr;
                    partner={rackMemory.data()+other*laneSize,
                        priorEffectMemory ? priorEffectMemory+other*laneSize : nullptr,
                        forkPosition[other],states[1-lr].cursor,states[1-lr].valid};
                }
                if (fx.type==MoodFilter && fx.values[13])
                    y[lr]=lr ? y[0] : temporal[0]->sample(s,taps,x[0],x[1],0,partner);
                else y[lr]=temporal[lr]->sample(s,taps,x[lr],x[1-lr],loop[1-lr],partner);
            } else y[lr]=colour[lr]->sample(s,x[lr],x[1-lr]);
        }
        if (midSide) { float mid=y[0]; y[0]=mid+y[1]; y[1]=mid-y[1]; }
        if (fx.type==Chorus) {
            float dry=1-temporal[0]->mix;
            float l=y[0]-dry*x[0],r=y[1]-dry*x[1];
            float mid=.5f*(l+r),diff=.005f*fx.values[10]*(l-r);
            y[0]=dry*x[0]+mid+diff; y[1]=dry*x[1]+mid-diff;
        }
        if (fx.type==Pitch || fx.type==DualPitch) {
            float a=.01f*fx.values[4],b=.01f*fx.values[fx.type==Pitch ? 4 : 10];
            float l=y[0],r=y[1];
            float ml=temporal[0]->mix,mr=temporal[1]->mix;
            y[0]=x[0]*(1-ml)+ml*l*(1-std::max(0.f,a))+mr*r*std::max(0.f,-b);
            y[1]=x[1]*(1-mr)+mr*r*(1+std::min(0.f,b))+ml*l*std::max(0.f,a);
        }
        for (int lr=0;lr<2;++lr) {
            auto& s=states[lr];
            s.output[s.cursor++%blockSize]=y[lr];
            s.valid=std::min(s.valid+1,longRing);
        }
    }
}
}
