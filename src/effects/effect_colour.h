#pragma once
#include "math_constants.h"
#include "effect_signal.h"
#include "signal/signal_path.h"

namespace x32::fxdsp {
inline PeakingFilter peakFilter(float hz,float q,float db,unsigned rate) {
    if (std::abs(db)<.0001f) return {};
    double angle=math::tau<float> * hz / rate, a=std::pow(10.,db/40.);
    double alpha=std::sin(angle)/(2*q), norm=1/(1+alpha/a);
    PeakingFilter f;
    f.b0=(1+alpha*a)*norm;
    f.b1=f.a1=-2*std::cos(angle)*norm;
    f.b2=(1-alpha*a)*norm; f.a2=(1-alpha/a)*norm;
    return f;
}
inline float tracking(float ms,unsigned rate) { return -std::expm1(-1000.f/(ms*rate)); }
inline float compress(float level,float threshold,float ratio) {
    return level>threshold ? std::pow(threshold/level,1.f-1.f/ratio) : 1.f;
}
// Linkwitz-Riley crossover. Apply an all-pass filter to the sum of earlier bands
// to match the phase of the next crossover.
struct BandCrossover {
    std::array<PeakingFilter,4> low{},high{};
    std::array<PeakingFilter,2> phase{};
    int stages=1;
    void configure(float hz,unsigned rate,bool steep) {
        stages=steep ? 4 : 1;
        double k=std::tan(math::pi<float> * hz / rate);
        for (int j=0;j<stages;++j) {
            double q=steep ? (j%2 ? 1.306562965 : .541196100) : .5;
            double norm=1/(1+k/q+k*k);
            auto& lp=low[j];
            lp.b0=lp.b2=k*k*norm; lp.b1=2*lp.b0;
            lp.a1=2*(k*k-1)*norm; lp.a2=(1-k/q+k*k)*norm;
            auto& hp=high[j]; hp=lp; hp.b0=hp.b2=norm; hp.b1=-2*norm;
            if (steep && j<2) {
                auto& ap=phase[j]; ap=lp; ap.b0=lp.a2; ap.b1=lp.a1; ap.b2=1;
            }
        }
        if (!steep) {
            auto& ap=phase[0]; ap.a1=ap.b0=(k-1)/(k+1); ap.b1=1;
        }
    }
    float split(float& upper,FilterState* memory) const {
        float lower=upper;
        for (int j=0;j<stages;++j) {
            lower=low[j].sample(lower,memory[j]);
            upper=high[j].sample(upper,memory[4+j]);
        }
        if (stages==1) upper=-upper;
        return lower;
    }
    float align(float x,FilterState* memory) const {
        x=phase[0].sample(x,memory[0]);
        return stages==1 ? x : phase[1].sample(x,memory[1]);
    }
};
struct Colour {
    const float* p;
    int type,side,latency=0;
    float input=1,output=1,attack=.1f,release=.01f,threshold=.2f,ratio=4,lo=0,hi=0,mid=0;
    float bass=1,treble=1,drive=1,mix=1,dcBlock=0;
    std::array<float,5> thresholds{}, makeup{}, crossover{};
    std::array<PeakingFilter,4> bands{};
    std::array<BandCrossover,4> splitters{};
    float sbcSpeed=0;
    bool enabled=true;
    Colour(const Mixer::Effect& fx,int lr,unsigned rate) : p(fx.values.data()), type(fx.type),side(lr) {
        int stride=0;
        switch (type) {
        case DualXtec1: stride=11; break;
        case DualXtec5: case DualAmp: stride=9; break;
        case WaveDesigner: stride=3; break;
        case DualCombinator: stride=29; break;
        case DualFair: case FairMS: case DualExciter: stride=7; break;
        case DualLeisure: case Suboctaver: stride=5; break;
        case DualUltimo: stride=6; break;
        case DualEnhancer: stride=8; break;
        case DualTube: stride=10; break;
        case Maxer: stride=4; break;
        }
        p+=lr*stride;
        switch (type) {
        case Xtec1: case DualXtec1: {
            constexpr float lows[]={20,30,60,100}, highs[]={3000,4000,5000,8000,10000,12000,16000};
            constexpr float cut[]={5000,10000,20000};
            float freq=lows[int(p[3])];
            bands[0]=peakFilter(freq,.55f,p[2]*1.6f,rate);
            bands[1]=peakFilter(freq*1.65f,.7f,-p[4]*1.4f,rate);
            bands[2]=peakFilter(highs[int(p[7])],2.2f/(1+.35f*p[5]),1.6f*p[6],rate);
            bands[3]=peakFilter(cut[int(p[9])],.5f,-p[8]*1.6f,rate);
            enabled=p[0]!=0; output=gain(p[1]); break;
        }
        case Xtec5: case DualXtec5: {
            constexpr float low[]={200,300,500,700,1000}, high[]={1500,2000,3000,4000,5000};
            constexpr float mids[]={200,300,500,700,1000,1500,2000,3000,4000,5000,7000};
            bands[0]=peakFilter(low[int(p[2])],.8f,1.5f*p[3],rate);
            bands[1]=peakFilter(mids[int(p[4])],1,-1.5f*p[5],rate);
            bands[2]=peakFilter(high[int(p[6])],1,1.5f*p[7],rate);
            enabled=p[0]!=0; output=gain(p[1]); break;
        }
        case Limiter:
            input=gain(p[0]); output=gain(p[1]); threshold=gain(-p[3]*.5f);
            latency=std::max(1,int(rate*.001f));
            attack=tracking(p[4],rate); release=tracking(p[5],rate); break;
        case Fair: case FairMS: case DualFair:
            enabled=p[0]!=0; input=gain(p[1]); output=gain(p[5]);
            threshold=gain(-6-2.8f*p[2]); ratio=2+.09f*p[4];
            attack=tracking(.4f+.6f*p[3],rate); release=tracking(110+120*p[3],rate); break;
        case Leisure: case DualLeisure:
            enabled=p[0]!=0; threshold=gain(-.42f*p[2]); input=gain((p[1]-45)*.34f); output=gain(p[4]);
            ratio=p[3] ? 18 : 3.5f; attack=tracking(10,rate); release=tracking(220,rate); break;
        case Ultimo: case DualUltimo: {
            constexpr float ratios[]={4,8,12,20,30};
            enabled=p[0]!=0; ratio=ratios[int(p[5])];
            input=gain(p[1]+24); output=gain(p[2]+24); threshold=.125f;
            attack=tracking(.85f*std::pow(.54f,p[3]-1),rate);
            release=tracking(1100*std::pow(.60f,p[4]-1),rate); break;
        }
        case DualDeEsser: case DeEsser:
            lo=pole(p[type==DualDeEsser ? 4+lr : 4] ? 3200.f : 4500.f,rate);
            hi=pole(p[type==DualDeEsser ? 4+lr : 4] ? 6500.f : 8200.f,rate);
            threshold=gain(-.8f*p[2*lr]); treble=gain(-.8f*p[2*lr+1]);
            attack=tracking(.8f,rate); release=tracking(70,rate); break;
        case WaveDesigner:
            attack=tracking(1,rate); release=tracking(55,rate); output=gain(p[2]); break;
        case Combinator: case DualCombinator: {
            constexpr float ratios[]={1.1f,1.2f,1.3f,1.5f,1.7f,2,2.5f,3,3.5f,4,5,7,10,100};
            constexpr float splits[]={110,420,1600,6100};
            for (int k=0;k<4;++k) splitters[k].configure(splits[k]*std::exp2(p[8]/60),rate,p[9]!=0);
            for (int k=0;k<5;++k) {
                thresholds[k]=gain(p[11]+p[13+3*k]); makeup[k]=gain(p[14+3*k]);
            }
            ratio=ratios[int(p[10])]; output=gain(p[12]);
            enabled=p[0]!=0; mix=.01f*p[2]; attack=tracking(1.5f-.065f*p[3],rate); release=tracking(p[4],rate);
            sbcSpeed=tracking(3000.f*std::pow(1.f/6,p[6]*.1f),rate); break;
        }
        case Tube: case DualTube:
            dcBlock=pole(8,rate);
            lo=pole(p[4],rate); hi=pole(p[5],rate); crossover[0]=pole(p[7],rate); crossover[1]=pole(p[9],rate);
            bass=gain(p[6]); treble=gain(p[8]); drive=1+.09f*p[0]; output=gain(p[3]); break;
        case Amp: case DualAmp:
            dcBlock=pole(8,rate);
            drive=1+p[0]*.5f+p[4]*1.4f; lo=pole(65+p[2]*12,rate);
            hi=pole(p[8] ? 3300+130*p[6] : 18000,rate);
            bass=gain((p[5]-5)*2); treble=gain((p[6]-5)*2); output=p[7]*.13f;
            crossover[0]=pole(160,rate); crossover[1]=pole(2500,rate); break;
        case Enhancer: case DualEnhancer: {
            int offset=type==Enhancer;
            output=gain(p[0]); bass=p[1+offset]*.012f; lo=pole(45+4*p[2+offset],rate);
            mid=pole(800+40*p[4+offset],rate); treble=p[5+offset]*.015f; hi=pole(2000+150*p[6+offset],rate);
            break;
        }
        case Exciter: case DualExciter:
            hi=pole(p[0],rate); drive=1+.06f*p[1]; mix=p[5]*.01f; break;
        case Maxer:
            enabled=p[0]!=0; bass=p[1]*.135f; treble=p[2]*.135f; output=gain(p[3]);
            lo=pole(145,rate); hi=pole(4300,rate); break;
        case Imager: lo=pole(p[4],rate); output=gain(p[6]); break;
        case Edison: enabled=p[0]!=0; lo=pole(300,rate); output=gain(p[7]); break;
        case Suboctaver:
            enabled=p[0]!=0; lo=pole(100*std::exp2(p[1]),rate);
            hi=pole(160*std::exp2(p[1]),rate); release=tracking(40,rate); break;
        }
    }
    template<class State> float sample(State& s,float x,float other) const {
        if (!enabled) return x;
        auto& f=s.filter;
        switch(type) {
        case Xtec1: case DualXtec1: case Xtec5: case DualXtec5:
            for (int k=0;k<4;++k) x=bands[k].sample(x,s.tone[k]);
            if (p[type<=DualXtec1 ? 10 : 8]) x=std::tanh(x*.65f)/.65f;
            return output*x;
        case WaveDesigner: {
            float fast=envelope(x,s.fast,attack,release), slow=follow(fast,s.slow,release*.35f);
            float transient=(fast-slow)/(fast+slow+1e-5f);
            return x*output*gain(.15f*(p[0]*std::max(0.f,transient)+p[1]*std::max(0.f,-transient)));
        }
        case Limiter: {
            float hot=x*input;
            float peak=std::abs(hot);
            if (p[6]) peak=std::max(peak,std::abs(other*input));
            int cursor=int(s.cursor%blockSize);
            float delayed=s.lookahead[(cursor+blockSize-latency)%blockSize];
            s.lookahead[cursor]=hot;
            if (peak>=s.fast) { s.fast=peak; s.hold=latency; }
            else if (s.hold>0) --s.hold;
            else follow(peak,s.fast,release);
            float det=envelope(s.fast,s.envelope,attack,release);
            float ratio=1.f;
            if (det>threshold) {
                float db=20.f*std::log10(det),knee=p[3];
                float gr=knee>0 && db<knee*.5f ? (db+knee*.5f)*(db+knee*.5f)/(2*knee) : db;
                ratio=gain(-std::max(0.f,gr));
            }
            float limited=std::clamp(delayed*ratio,-1.f,1.f);
            float squeezed=blend(limited,std::tanh(2*limited),p[2]*.01f);
            float makeup=1;
            if (p[7]) makeup+=follow(.5f*(1-compress(det,threshold,100)),s.slow,release*.02f);
            return std::clamp(squeezed*makeup,-1.f,1.f)*output;
        }
        case Fair: case FairMS: case DualFair: case Leisure: case DualLeisure: case Ultimo: case DualUltimo: {
            bool stereo=type==Fair || type==Leisure || type==Ultimo;
            float detector=stereo ? std::max(std::abs(x),std::abs(other)) : std::abs(x);
            if (type>=Fair && type<=DualFair) {
                auto rectify=[&](float v){return std::abs(v)*(1+(v<0 ? -.005f : .005f)*p[6]);};
                detector=stereo ? std::max(rectify(x),rectify(other)) : rectify(x);
            }
            float env=envelope(detector*input,s.envelope,attack,release);
            float y=output*input*x*compress(env,threshold,ratio);
            
            return y;
        }
        case Combinator: case DualCombinator: {
            float high=x,keyHigh=other,y=0;
            for (int k=0;k<5;++k) {
                float band=k==4 ? high : splitters[k].split(high,s.split[k].data());
                if (k>0 && k<4) y=splitters[k].align(y,s.alignment[k].data());
                float key=std::abs(band);
                if (type==Combinator) {
                    float partner=k==4 ? keyHigh : splitters[k].split(keyHigh,s.keySplit[k].data());
                    key=std::max(key,std::abs(partner));
                }
                float env=envelope(key,f[5+k],attack,release*(p[5] ? 1/(1+f[5+k]) : 1));
                float reduction=compress(env,thresholds[k],ratio);
                float balance=p[7] ? 1+follow(std::min(3.16228f,1/std::max(.0001f,reduction))-1,f[10+k],sbcSpeed) : 1;
                if (p[15+3*k]) reduction=balance=1;
                float processed=band*reduction*makeup[k]*balance;
                float meter=p[28]==0 ? 1-reduction : p[28]==1 ? balance-1 : std::abs(processed);
                s.bandMeter[k]=std::max(s.bandMeter[k],meter);
                if (!p[1] || int(p[1])==k+1) y+=processed;
            }
            return blend(x,y*output,mix);
        }
        case DeEsser: case DualDeEsser: {
            float low=follow(x,f[0],lo), mid=follow(x-low,f[1],hi), high=x-low-mid;
            return low+mid*compress(envelope(mid,s.fast,attack,release),threshold,6)+
                high*compress(envelope(high,s.slow,attack,release),treble,8);
        }
        case DualAmp: case Amp: case DualTube: case Tube: {
            bool amp=type==Amp || type==DualAmp;
            float band=x-follow(x,f[0],lo);
            float bias=amp ? .02f*p[1] : .007f*p[1];
            float odd=amp ? .1f*p[3] : p[2]*.02f;
            // Two phases precede filtering and conversion back to the project sample rate.
            float half=std::tanh(.5f*drive*(s.previous+band)+bias);
            float full=std::tanh(drive*band+bias);
            float shaped=.25f*(s.fast+2*half+full)-std::tanh(bias);
            s.previous=band; s.fast=full;
            shaped=blend(band,shaped, .4f+.6f*odd);
            shaped=follow(shaped,f[1],hi);
            float low=follow(shaped,f[2],crossover[0]), high=shaped-follow(shaped,f[3],crossover[1]);
            float colored=shaped+(bass-1)*low+(treble-1)*high;
            return output*(colored-follow(colored,f[4],dcBlock));
        }
        case DualEnhancer: case Enhancer: case Maxer: {
            float low=follow(x,f[0],lo), high=x-follow(x,f[1],hi);
            float enhanced=low*bass+high*treble;
            if (type!=Maxer) {
                int offset=type==Enhancer;
                enhanced+=(follow(x,f[2],mid)-low)*.01f*p[3+offset];
                if (offset) enhanced+=.005f*p[1]*(x-other);
                if (p[7+offset]) return enhanced*output;
            }
            return (x+enhanced)*output;
        }
        case DualExciter: case Exciter: {
            float h=x-follow(x,f[0],hi);
            float bias=p[3]*.008f;
            float nonlinear=std::tanh(h*drive+bias)-std::tanh(bias)-h;
            nonlinear+=.01f*p[2]*(std::abs(h)-follow(std::abs(h),f[1],hi));
            float wet=nonlinear*p[4]*.02f;
            return p[6] ? wet : x+mix*wet;
        }
        case Imager: case Edison: {
            float l=side ? other : x, r=side ? x : other;
            float m=.5f*(l+r),d=.5f*(l-r);
            if (type==Edison && p[1]) { m=l; d=r; }
            float low=follow(d,f[0],lo);
            if (type==Edison) {
                d=(d*(1+p[3]*.02f)+p[4]*.02f*low)*(1+.02f*p[5]);
                m*=1-.02f*p[5];
                d+=m*.02f*p[6];
                if (p[2]) return output*(side ? d : m);
                return output*(m+(side ? -d : d));
            }
            d=(d+(gain(p[3])-1)*(d-low)/(1+.1f*(p[5]-1)))*(1+p[0]*.01f);
            return output*(m*(1-.01f*std::max(0.f,side ? -p[1] : p[1]))+
                (side ? -d : d)*(1-.01f*std::max(0.f,side ? -p[2] : p[2])));
        }
        case Suboctaver: {
            float fundamental=follow(x,f[0],lo);
            float amp=envelope(fundamental,s.envelope,.1f,release);
            if (fundamental<-.03f*amp) s.previous=-1;
            if (s.previous<0 && fundamental>.03f*amp) { s.octave=(s.octave+1)&3; s.previous=1; }
            float sub=amp*((s.octave&1 ? 1 : -1)*p[3]+(s.octave&2 ? 1 : -1)*p[4]);
            return .01f*(p[2]*x+follow(sub,f[1],hi));
        }
        default: return x;
        }
    }
};
}
