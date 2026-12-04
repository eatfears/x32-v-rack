#pragma once
#include "effect_signal.h"
#include <array>

namespace x32::fxdsp {
// Four cross-coupled delay lines. Set each line's decay
// from its length and the requested RT60.
struct Reverb {
    std::array<float,4> lengths{},decay{},bassDecay{};
    std::array<unsigned,2> allpass{};
    float pre,early,earlyGain,low,high,damping,crossover,level,diffusion,spin,depth,tail=1;
    float spread=1,shape=.5f,echo=0,echoGain=0,earlyDelay=0;
    std::array<float,32> reflectionTimes{},reflectionWeights{};
    int reflectionCount=0;
    bool freeze=false, vintage=false;
    int type;
    Reverb(int t,const float* p,int side,unsigned rate) : type(t) {
        bool combo=t>=DelayChamber,vr=t==VintageRoom,v=t==Vintage;
        bool finite=t==Gated || t==Reverse;
        float size=combo ? p[8] : (finite || v ? 50 : p[2]);
        float seconds=combo ? p[7] : p[1]*(finite ? .001f : 1.f);
        float damp=combo ? p[9] : vr || v || finite ? 6500.f : p[3];
        float bass=(t==Hall || t==Plate || (t>=RichPlate && t<=Chamber) || v) ? p[8] : vr ? p[6] : 1;
        float treble=v ? p[9] : vr ? p[7] : 1;
        if (t==ModDelay) { size=25+25*p[8]; seconds=p[9]; damp=p[10]; }
        pre=(t==ModDelay ? 0.f : combo ? p[6] : p[0])*rate*.001f;
        level=gain(combo ? 0 : p[5]);
        low=pole(combo ? (t==ModDelay ? p[3] : p[10]) : vr ? p[8] : p[6],rate);
        high=pole(combo ? 17000 : vr ? p[9] : p[7],rate);
        damping=pole(std::clamp(damp*treble,200.f,20000.f),rate);
        crossover=pole(t==Plate ? p[9] : 240.f,rate);
        diffusion=combo || v ? .8f : std::clamp((finite || vr ? p[3] : p[4])/
            (t==RichPlate || t==Room || t==Chamber ? 100.f : 30.f),0.f,1.f);
        float scale=(.45f+.009f*size)*(t==Ambience ? .55f : t==RichPlate || t==Plate ? .78f : 1);
        allpass={unsigned(rate*(.0037f+.00003f*size)+side*19),unsigned(rate*(.0063f+.000045f*size)+side*11)};
        constexpr float paths[]={.0297f,.0371f,.0411f,.0437f};
        for (int k=0;k<4;++k) {
            lengths[k]=rate*scale*(paths[k]+side*.00083f+k*(t%5)*.00031f);
            decay[k]=std::pow(.001f,lengths[k]/(rate*seconds));
            bassDecay[k]=std::pow(.001f,lengths[k]/(rate*seconds*std::max(.1f,bass)));
        }
        early=rate*(.003f+.00018f*size)*(side ? 1.17f : 1);
        earlyGain=vr ? .01f*p[4] : t==Ambience ? .55f : .27f;
        earlyDelay=vr ? p[10+side]*rate*.001f : early;
        if (t==RichPlate || t==Room || t==Chamber) {
            echo=p[12+side]*rate*.001f;
            echoGain=p[14+side]*.01f;
        }
        spin=(.15f+.012f*(combo || finite || vr || v ? 30.f : t==Ambience ? p[8] : p[11]))/rate;
        depth=rate*.00005f*(t==Plate ? p[10] : v ? p[2] : t==Ambience ? p[8] : 12);
        if (t==Ambience) tail=.01f*p[9];
        freeze=vr && p[12]!=0;
        vintage=v && p[3]!=0;
        if (v && p[4]) earlyGain*=.45f;
        if (t==Hall || t==Room || t==RichPlate || t==Chamber) {
            spread=.5f+p[9]*.02f;
            shape=std::min(1.f,p[10]/(t==RichPlate ? 100.f : 250.f));
        }
        if (finite) {
            early=seconds*rate;
            earlyGain=gain(p[8]);
            shape=p[2]/(t==Gated ? 30.f : 50.f);
            spread=p[4]*.01f;
            reflectionCount=12+int(diffusion*20);
            for (int i=0;i<reflectionCount;++i) {
                float jitter=type==Gated ? .01f*p[9] : diffusion;
                float pos=(i+.35f+.3f*jitter*sine(i*1.618+side*.37))/reflectionCount;
                float amp=type==Reverse ? pos*((1-shape)+shape*pos*pos) :
                    std::min(1.f,pos/(.02f+.4f*shape));
                reflectionWeights[i]=i&1 ? -amp : amp;
                reflectionTimes[i]=pre+early*blend(pos,pos*pos,spread*.6f);
            }
        }
    }
    template<class State> float sample(State& s,const Taps& delay,float x,int side) const {
        x-=follow(x,s.filter[0],low);
        if (type!=Gated && type!=Reverse) x=follow(x,s.filter[1],high);
        if (vintage) x=std::tanh(x*1.35f)/1.35f;
        float repeat=echo>0 ? delay.tap(0,echo) : 0;
        if (type==Room || type==RichPlate) x+=echoGain*repeat;
        delay.write(0,x);
        float input=pre>=1 ? delay.tap(0,pre) : x;
        if (type==Gated || type==Reverse) {
            float out=0;
            for (int i=0;i<reflectionCount;++i)
                out+=reflectionWeights[i]*delay.tap(0,reflectionTimes[i]);
            return level*blend(follow(out,s.filter[2],high),out,earlyGain)*.22f;
        }
        float scatter=.22f+.48f*diffusion;
        for (int k=0;k<2;++k) {
            float delayed=delay.read(7+k,allpass[k]);
            float y=delayed-scatter*input;
            delay.write(7+k,input+scatter*y);
            input=y;
        }
        s.spacePhase+=spin;
        if (s.spacePhase>=1) s.spacePhase-=1;
        float taps[4],sum=0;
        for (int k=0;k<4;++k) {
            float value=delay.tap(1+k,lengths[k]+depth*sine(s.spacePhase+.23*k));
            float lowBand=follow(value,s.filter[6+k],crossover);
            taps[k]=freeze ? value : bassDecay[k]*lowBand+decay[k]*
                follow(value-lowBand,s.filter[2+k],damping);
            sum+=taps[k];
        }
        float er=delay.tap(0,pre+earlyDelay*spread);
        float reflections=.65f*er-.35f*delay.tap(0,pre+earlyDelay*(1.45f+shape));
        float excite=freeze ? 0 : (input+.5f*diffusion*reflections);
        for (int k=0;k<4;++k)
            delay.write(1+k,excite*(k==side ? -.45f : .45f)+.5f*sum-taps[k]);
        float output=earlyGain*reflections+tail*.5f*(taps[0]-taps[1]+taps[2]+taps[3]);
        if (echo>0) output+=echoGain*repeat;
        return level*output;
    }
};
}
