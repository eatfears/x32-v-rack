#include "effects/effects.h"
#include "effects/effect_signal.h"
#include "signal/signal_path.h"
#include "math_constants.h"
#include "sample_rate.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <iostream>
#include <memory>

#include <cstdlib>
#include <new>
#include <stdexcept>

namespace {
thread_local bool trackAllocations=false;
thread_local unsigned allocationCount=0;
}
void* operator new(std::size_t n) {
    if (trackAllocations) ++allocationCount;
    if (void* p=std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p,std::size_t) noexcept { std::free(p); }

namespace {
using namespace x32;
void check(bool ok,const std::string& reason) { if (!ok) throw std::runtime_error(reason); }

void dualPitchPresets() {
    EffectSettings fx;
    selectEffect(fx,fxdsp::DualPitch);
    // BBM H949 Vox, with representative factory padding.
    setEffectParameters(fx,"0 -12 3.1 100 -100 100 0 12 5.0 100 100 9k1 0 0");
    check(fx.values[11]==100 && fx.values[12]==9100,"legacy PIT2 Mix B and Hi Cut");
    setEffectParameters(fx,"0 -12 3.1 100 -100 100 0 12 5.0 100 100 35 9K1");
    check(fx.values[11]==35 && fx.values[12]==9100,"modern PIT2 Mix B and Hi Cut");
    setEffectParameters(fx,"0 -12 3.1 100 -100 100 0 12 5.0 100 100 35");
    check(fx.values[11]==35 && fx.values[12]==14000,"PIT2 omitted Hi Cut");
}

void catalogSignal(unsigned rate) {
    Mixer mixer;
    ProcessingHistory history;
    history.setRate(rate);
    history.reset();
    std::array<Plane,16> in{},wet{};
    std::array<Plane,8> dry{};
    for (int type=0;type<int(std::size(effectTypes));++type) {
        auto& fx=mixer.effects[0];
        selectEffect(fx,type);
        const auto controls=effectControls(type);
        std::string name=effectTypes[type].code;
        auto initial=fx.values;
        setEffectParameters(fx,fx.parameters.data());
        check(initial==fx.values,name+" parameter round trip");
        for (int profile=0;profile<3;++profile) {
            if (profile) {
                std::string line;
                for (const auto& p:controls) {
                    if (!line.empty()) line+=' ';
                    line+=p.display(profile==1 ? p.low : p.high);
                }
                setEffectParameters(fx,line);
            }
            float peak=0;
            unsigned frames=profile ? rate/12 : rate;
            for (unsigned pos=0;pos<frames;) {
                unsigned n=std::min(pos%2 ? 64u : 37u,frames-pos);
                for (unsigned j=0;j<n;++j) {
                    in[0][j]=.3f*std::sin((pos+j)*.073f);
                    in[1][j]=.21f*std::sin((pos+j)*.131f);
                }
                history.readEffects(mixer,wet,dry,n);
                history.feedEffects(mixer,in,wet,n);
                for (int lr=0;lr<2;++lr) for (unsigned j=0;j<n;++j) {
                    check(std::isfinite(wet[lr][j]),name+" non-finite output");
                    peak=std::max(peak,std::abs(wet[lr][j]));
                }
                pos+=n;
            }
            if (!profile) check(peak>.00001f,name+" silent");
        }
    }
}
void compressorFaceMeter(unsigned rate) {
    Mixer mixer;
    selectEffect(mixer.effects[0],fxdsp::DualFair);
    ProcessingHistory history;
    history.setRate(rate);
    history.reset();
    std::array<Plane,16> in{},wet{};
    std::array<Plane,8> dry{};
    auto block=std::make_unique<AudioBlock>();
    auto read=[&] {
        history.readEffects(mixer,wet,dry,blockSize);
        history.feedEffects(mixer,in,wet,blockSize);
        history.collectEffectMeters(*block);
        return block->fxGainReduction;
    };
    check(read()[0]==0,"GR needle rests at zero in silence");
    in[0].fill(1);
    auto driven=read();
    check(driven[0]>0 && driven[1]==0,"Dual Fair meters follow independent detectors");
    changeEffectParameter(mixer.effects[0],0,0);
    check(read()[0]==0,"Bypass releases the GR meter");
}
void edisonFaceMeter() {
    Mixer mixer;
    selectEffect(mixer.effects[0],fxdsp::Edison);
    changeEffectParameter(mixer.effects[0],0,0); // Measure a known stereo pair through bypass.
    ProcessingHistory history;
    history.reset();
    Inputs ports;
    auto block=std::make_unique<AudioBlock>();
    std::array<Plane,16> in{},wet{};
    ports.process(mixer,0,*block,blockSize,{},&history);
    check(block->fxPhase[0].leftEnergy==0,"Phase meter dark in silence");
    in[0].fill(.25f);
    for (float polarity : {-1.f,1.f}) {
        in[1].fill(polarity*.5f);
        history.feedEffects(mixer,in,wet,blockSize);
        ports.process(mixer,0,*block,blockSize,{},&history);
        const auto& phase=block->fxPhase[0];
        check(phase.leftEnergy>0 && phase.rightEnergy>0 &&
              std::abs(phase.cross/std::sqrt(phase.leftEnergy*phase.rightEnergy)-polarity)<.00001f,
              "Phase meter follows FX output polarity");
    }
}
void routing() {
    Inputs in;
    in.local[0]={.25f}; in.local[1]={-.5f};
    Mixer mixer;
    mixer.links[0]=true;
    mixer.assignInsert(0,15);
    mixer.channel(0).processing.insertOn=true;
    auto& fx=mixer.effects[7];
    selectEffect(fx,27);
    changeEffectParameter(fx,31,-6);
    changeEffectParameter(fx,63,6);
    auto block=std::make_unique<AudioBlock>();
    ProcessingHistory history;
    in.process(mixer,0,*block,blockSize,{},&history);
    check(std::abs(block->post[0][0]-.25f*std::pow(10.f,-.3f))<.00001f,"dual GEQ left");
    check(std::abs(block->post[1][0]+.5f*std::pow(10.f,.3f))<.00001f,"dual GEQ right");
    mixer.assignInsert(stereoStrip,15);
    check(!mixer.channel(0).processing.insert,"paired ownership");
    mixer.channel(stereoStrip).processing.insertOn=true;
    in.process(mixer,0,*block,blockSize,{},&history);
    check(block->fxInputs[14][0]!=0 && block->fxInputs[15][0]!=0,"Main LR insert input");
    check(std::abs(block->right[0]-block->fxInputs[15][0]*std::pow(10.f,.3f))<.00001f,"Main R through FX8R");
}
void transition() {
    Mixer mixer;
    selectEffect(mixer.effects[0],0);
    mixer.effects[0].values[0]=0;
    Mixer next=mixer;
    selectEffect(next.effects[0],14);
    ProcessingHistory main, reference,tail;
    main.reset(); reference.reset(); tail.reset();
    std::array<Plane,16> in{},wet{},old{};
    std::array<Plane,8> dry{};
    in[0].fill(.2f); in[1].fill(-.1f);
    for (int i=0;i<200;++i) {
        main.readEffects(mixer,wet,dry,64); main.feedEffects(mixer,in,wet,64);
        reference.readEffects(mixer,old,dry,64); reference.feedEffects(mixer,in,old,64);
    }
    main.startTransition(mixer,next,tail,240);
    for (unsigned pos=0;pos<240;) {
        unsigned n=std::min(37u,240-pos);
        main.readEffects(next,wet,dry,n); main.feedEffects(next,in,wet,n);
        tail.readEffects(mixer,wet,dry,n); tail.feedEffects(mixer,in,wet,n);
        reference.readEffects(mixer,old,dry,n); reference.feedEffects(mixer,in,old,n);
        for (int lr=0;lr<2;++lr) for (unsigned j=0;j<n;++j)
            check(wet[lr][j]==old[lr][j],"old reverb path during switch");
        pos+=n;
    }
}
void fullRack(bool printTiming) {
    Mixer mixer;
    Inputs in;
    ProcessingHistory history;
    history.reset();
    auto block=std::make_unique<AudioBlock>();
    const int types[]={9,26,40,59,30,17,15,58};
    for (int slot=0;slot<8;++slot) {
        selectEffect(mixer.effects[slot],types[slot]);
        if (slot<4) mixer.channel(0).sends[12+slot].level.fader=Fader{};
        else {
            int strip=2*(slot-4);
            mixer.sourceSlot[strip]=mixer.sourceSlot[strip+1]=1;
            mixer.links[strip/2]=true;
            mixer.assignInsert(strip,1+2*slot);
            mixer.channel(strip).processing.insertOn=true;
        }
    }
    for (int k=0;k<31;++k) changeEffectParameter(mixer.effects[4],k,4.f*(k%3-1));
    std::array<double,1500> times{};
    double sum=0;
    allocationCount=0;
    trackAllocations=true;
    for (int i=0;i<int(times.size());++i) {
        auto start=std::chrono::steady_clock::now();
        in.process(mixer,i*blockSize,*block,blockSize,{},&history);
        times[i]=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
        sum+=times[i];
    }
    trackAllocations=false;
    check(allocationCount==0,"allocation in prepared audio path");
    if (!printTiming) return;
    std::sort(times.begin(),times.end());
    std::cout<<"48000 Hz, 64 samples, 8 FX: mean "<<sum/times.size()<<" us, p99 "<<times[1485]
        <<" us, max "<<times.back()<<" us; block budget "<<1e6*blockSize/48000<<" us\n";
}
void signalProperties() {
    Mixer mixer;
    ProcessingHistory history;
    history.reset();
    std::array<Plane,16> in{},wet{};
    std::array<Plane,8> dry{};
    auto& fx=mixer.effects[0];
    selectEffect(fx,11);
    setEffectParameters(fx,"20 100 100 0 10 20000 1 0 0 1 0 0 OFF OFF OFF");
    unsigned first=99999;
    for (unsigned pos=0;pos<1400;pos+=37) {
        in[0].fill(0);
        if (!pos) in[0][0]=1;
        history.readEffects(mixer,wet,dry,37);
        history.feedEffects(mixer,in,wet,37);
        for (unsigned j=0;j<37;++j) {
            check(wet[0][j]==0,"hard right delay tap isolated from left");
            if (std::abs(wet[1][j])>.1f) first=std::min(first,pos+j);
        }
    }
    check(first==960+blockSize,"3-tap pan routes left input to right at requested time");

    selectEffect(fx,60);
    setEffectParameters(fx,"12 0 1 100 0 100");
    float last=0;
    int rising=0;
    for (unsigned pos=0;pos<x32::sampleRate48k;pos+=blockSize) {
        for (unsigned j=0;j<blockSize;++j) in[0][j]=.2f*std::sin((pos+j)*440*x32::math::tau<float>/x32::sampleRate48k);
        history.readEffects(mixer,wet,dry,blockSize);
        history.feedEffects(mixer,in,wet,blockSize);
        for (unsigned j=0;j<blockSize;++j) {
            if (pos+j>=24000 && wet[0][j]>0 && last<=0) ++rising;
            last=wet[0][j];
        }
    }
    check(std::abs(2*rising-880)<28,"pitch shifter raises A4 by an octave");

    selectEffect(fx,38);
    setEffectParameters(fx,"12 -6 0 3 0.1 120 ON OFF");
    in[0].fill(.9f); in[1].fill(.09f);
    for (int i=0;i<100;++i) {
        history.readEffects(mixer,wet,dry,blockSize);
        history.feedEffects(mixer,in,wet,blockSize);
        for (float sample:wet[0]) check(std::abs(sample)<=.5012f,"limiter output ceiling");
    }
    check(std::abs(wet[1].back()/wet[0].back()-.1f)<.001f,"linked limiter preserves stereo balance");
}

void response() {
    ProcessingHistory history;
    Mixer mixer;
    auto& fx=mixer.effects[0];
    selectEffect(fx,30);
    changeEffectParameter(fx,16,6);
    changeEffectParameter(fx,17,6);
    changeEffectParameter(fx,18,6);
    double sumIn=0,sumOut=0;
    for (unsigned pos=0;pos<x32::sampleRate48k;pos+=blockSize) {
        Plane samples{};
        for (unsigned j=0;j<blockSize;++j) samples[j]=.1f*std::sin((pos+j)*.130899694f);
        auto output=samples;
        history.processGraphic(fx,0,output,blockSize);
        if (pos<24000) continue;
        for (unsigned j=0;j<blockSize;++j) { sumIn+=samples[j]*samples[j]; sumOut+=output[j]*output[j]; }
    }
    check(std::abs(10*std::log10(sumOut/sumIn)-6)<.3,"TruEQ adjacent boosts at 1 kHz");
}

}
int main(int argc,char** argv) {
    try { if (argc==2 && std::string(argv[1])=="--timing") { fullRack(true); return 0; }
        edisonFaceMeter(); compressorFaceMeter(x32::sampleRate44k1); compressorFaceMeter(x32::sampleRate48k);
        dualPitchPresets(); fullRack(false); signalProperties(); response(); catalogSignal(x32::sampleRate48k); catalogSignal(x32::sampleRate44k1); routing(); transition(); }
    catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
