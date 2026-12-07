#pragma once
#include "math_constants.h"
#include "effect_colour.h"
#include "effect_space.h"
#include <optional>

namespace x32::fxdsp {
struct Temporal {
    int type,side;
    unsigned rate;
    const float* p;
    std::optional<Reverb> space;
    float speed=0,phase=0,depth=0,width=0,wave=0,mix=1,feedback=0;
    float low=0,high=1,fbLow=0,fbHigh=1,attack=.1f,release=.01f;
    float time=0,second=0,cross=0,balance=.5f, pitchRatio=1,level=1;
    int count=0;
    std::array<float,4> lengths{},gains{},crossGains{};
    Temporal(const Mixer::Effect& fx,int lr,unsigned hz) : type(fx.type),side(lr),rate(hz),p(fx.values.data()) {
        float ms=rate*.001f;
        constexpr float factors[]={.25f,.375f,.5f,2.f/3,1,4.f/3,1.5f,2,3};
        if (type<=Reverse || (type>=DelayChamber && type<=FlangerChamber) || type==ModDelay)
            space.emplace(type,p,side,rate);
        switch (type) {
        case ThreeTap: case FourTap: {
            bool four=type==FourTap;
            count=four ? 4 : 3;
            lengths[0]=p[0]*ms; gains[0]=p[1]*.01f;
            float spread=four ? p[5]/6 : .01f*p[2];
            auto pan=[&](int tap,float position) {
                float offset=side ? position : -position;
                crossGains[tap]=gains[tap]*std::max(0.f,offset);
                gains[tap]*=1+std::min(0.f,offset);
            };
            pan(0,spread);
            for (int k=1;k<count;++k) {
                int at=6+(k-1)*(four ? 2 : 3);
                lengths[k]=p[0]*ms*factors[int(p[at])]; gains[k]=p[at+1]*.01f;
                pan(k,four ? (k-2)*spread : .01f*p[at+2]);
            }
            feedback=p[four ? 2 : 3]*.01f;
            low=pole(p[four ? 3 : 4],rate); high=pole(p[four ? 4 : 5],rate);
            break;
        }
        case Chorus: case Flanger:
            speed=p[0]; depth=p[1+lr]*.009f; width=p[3+lr]*ms;
            phase=lr*p[8]/360; mix=p[5]*.01f; low=pole(p[6],rate); high=pole(p[7],rate);
            if (type==Flanger) {
                fbLow=pole(p[9],rate); fbHigh=pole(p[10],rate); feedback=p[11]*.01f;
            } else wave=p[9]*.01f;
            break;
        case Dimension:
            speed=.24f+.15f*p[4]+.3f*p[5]+.37f*p[6]; width=ms*(8+3*p[3]+5*p[6]);
            depth=.14f+.10f*p[4]+.12f*p[5]; phase=lr*.5f; mix=p[2] ? .5f : 1;
            break;
        case Phaser: case MoodFilter: case Panner:
            speed=p[0]; phase=lr*p[type==Panner ? 1 : 7]/360;
            attack=tracking(p[type==Panner ? 6 : 9],rate);
            release=tracking(p[type==Panner ? 8 : type==Phaser ? 11 : 10],rate);
            mix=type==Panner ? 1 : .01f*p[5]; break;
        case Rotary:
            speed=p[6] ? 0 : p[7] ? p[1] : p[0]; phase=lr*.5f;
            attack=tracking(2000-19*p[2],rate); mix=p[5]*.01f;
            low=pole(800,rate); width=(.3f+.018f*p[3])*ms; break;
        case DelayChamber: case DelayChorus: case DelayFlanger: case ChorusChamber: case FlangerChamber: {
            bool echo=type!=ChorusChamber && type!=FlangerChamber;
            if (echo) {
                constexpr float fractions[]={.25f,1.f/3,.375f,.5f,2.f/3,.75f,1};
                int pattern=int(p[1]); time=p[0]*ms*(lr ? fractions[pattern%7] : 1);
                fbHigh=pole(p[2],rate); feedback=.01f*p[3]; cross=.01f*p[4];
            }
            int base=echo ? 6 : 0;
            if (type!=DelayChamber) {
                speed=p[base]; depth=.009f*p[base+1]; width=ms*p[base+2]; phase=lr*p[base+3]/360;
                if (type==ChorusChamber || type==DelayChorus) wave=p[base+4]*.01f;
                else second=p[base+4]*.01f;
            }
            balance=.5f+.005f*p[5]; mix=.01f*p[11]; break;
        }
        case ModDelay: {
            constexpr float factor[]={1,.5f,2.f/3,1.5f};
            time=p[0]*ms*(lr ? factor[int(p[1])] : 1); feedback=.01f*p[2];
            low=pole(p[3],rate); high=pole(p[4],rate); depth=ms*.04f*p[5]; speed=p[6]; phase=.25f*lr;
            balance=.5f+.005f*p[11]; mix=.01f*p[12]; break;
        }
        case Pitch: case DualPitch:
            if (type==DualPitch) p+=6*lr;
            time=p[2]*ms; pitchRatio=std::exp2((p[0]+p[1]*.01f)/12.f);
            width=.047f*rate; level=p[3]*.01f;
            mix=.01f*p[5]; high=pole(type==DualPitch ? fx.values[12] : 19000.f,rate);
            break;
        }
    }
    template<class State> float sample(State& s,Taps delay,float x,float other,float oppositeFeedback,const Taps& partner) const {
        if (type<=Reverse) return space->sample(s,delay,.8f*x+.2f*other,side);
        if (type==ThreeTap || type==FourTap) {
            float input=p[13] ? .5f*(x+other) : x;
            float loop=p[12] ? oppositeFeedback : s.feedback;
            input+=feedback*loop;
            delay.write(0,follow(input-follow(input,s.filter[0],low),s.filter[1],high));
            float y=0;
            for (int k=0;k<count;++k) y+=gains[k]*delay.tap(0,lengths[k])+crossGains[k]*partner.tap(0,lengths[k]);
            s.feedback=delay.tap(0,lengths[0]);
            return y+(p[14] ? x : 0);
        }
        if (type==Pitch || type==DualPitch) {
            delay.write(0,x);
            float wet=0;
            if (std::abs(pitchRatio-1)<1e-6f) wet=delay.tap(0,time);
            else {
                double offset=s.phase+.5; offset-=std::floor(offset);
                float weight=.5f+.5f*sine(s.phase-.0);
                wet=blend(delay.tap(0,time+width*float(offset)),delay.tap(0,time+width*float(s.phase)),weight);
                s.phase+=(1-pitchRatio)/width; s.phase-=std::floor(s.phase);
            }
            return follow(wet,s.filter[0],high)*level;
        }

        float hz=speed;
        if (type==Rotary) hz=follow(speed,s.speed,attack);
        if (type==Phaser || type==MoodFilter || type==Panner) {
            float envInput=type==MoodFilter && p[13] ? other : x;
            if (std::abs(envInput)>=s.envelope) {
                follow(std::abs(envInput),s.envelope,attack);
                s.hold=type==MoodFilter ? 0 : int(rate*.001f*p[type==Panner ? 7 : 10]);
            } else if (s.hold) --s.hold;
            else follow(std::abs(envInput),s.envelope,release);
            if (type==Panner) hz*=1+.04f*p[4]*std::min(1.f,s.envelope);
        }
        s.phase+=hz/rate; s.phase-=std::floor(s.phase);
        double ph=s.phase+phase;
        float osc=blend(sine(ph),triangle(ph),wave);
        if (type==Panner || type==Phaser) {
            float shape=p[type==Panner ? 2 : 6]*.02f;
            osc=blend(osc,shape<0 ? triangle(ph) : (osc>=0 ? 1.f : -1.f),std::abs(shape));
        }
        if (type==Panner) {
            float amount=std::min(1.f,.01f*(p[3]+p[5]*s.envelope));
            return x*(1-.5f*amount*(1-osc));
        }
        if (type==Phaser) {
            float hzBase=80+22*p[3];
            float cutoff=std::clamp(hzBase*std::exp2(osc*p[1]*.032f+s.envelope*p[8]*.025f),30.f,16000.f);
            float angle = math::pi<float> * cutoff / rate;
            float a = (1 - angle) / (1 + angle);
            float y=x+s.feedback*.01f*p[2];
            for (int k=0;k<int(p[4]);++k) {
                float out=s.filter[k]-a*y;
                s.filter[k]=y+a*out; y=out;
            }
            s.feedback=y;
            return blend(x,y,mix);
        }
        if (type==MoodFilter) {
            float phase01=float(ph-std::floor(ph));
            switch(int(p[6])) {
            case 0: osc=triangle(ph); break;
            case 2: osc=2*phase01-1; break;
            case 3: osc=1-2*phase01; break;
            case 4: osc=2*phase01*phase01-1; break;
            case 5: osc=osc>=0 ? 1.f : -1.f; break;
            case 6:
                if (phase01<s.previous) {
                    s.random=1664525u*s.random+1013904223u;
                    s.speed=2.f*(s.random>>8)/16777216.f-1.f;
                }
                s.previous=phase01; osc=s.speed; break;
            }
            float hzBase=p[3]*std::exp2(.035f*p[1]*osc+.035f*p[8]*s.envelope);
            float g=std::tan(math::pi<float> * std::clamp(hzBase,20.f,rate*.44f)/rate);
            float damping=2-.019f*p[2];
            float y=p[11] ? std::tanh(x*(1+.04f*p[11])) : x;
            for (int k=0;k<(p[12] ? 4 : 2);k+=2) {
                float bp=(s.filter[k]+g*(y-s.filter[k+1]))/(1+g*(g+damping));
                float lp=s.filter[k+1]+g*bp; s.filter[k]=2*bp-s.filter[k]; s.filter[k+1]=2*lp-s.filter[k+1];
                float hp=y-damping*bp-lp;
                y=p[4]==0 ? lp : p[4]==1 ? hp : p[4]==2 ? bp : lp+hp;
            }
            return blend(x,y,mix);
        }
        if (type==Rotary) {
            float bass=follow(x,s.filter[0],low), horn=x-bass;
            delay.write(0,horn);
            float y=bass*(1+.002f*p[4])*(.85f+.15f*sine(ph*.73))+
                delay.tap(0,width*(1.1f+.9f*osc))*(1-.005f*p[4])*(.75f+.25f*osc);
            return blend(x,y,mix);
        }
        if (type==Chorus || type==Flanger || type==Dimension) {
            if (type==Dimension && !p[0]) return x;
            float input=type==Dimension && !p[1] ? .5f*(x+other) : x;
            float loop=follow(s.feedback-follow(s.feedback,s.filter[2],fbLow),s.filter[3],fbHigh);
            delay.write(0,input+feedback*loop);
            float wet=delay.tap(0,width*(1+depth*osc));
            s.feedback=wet;
            wet=follow(wet-follow(wet,s.filter[0],low),s.filter[1],high);
            return blend(x,wet,mix);
        }
        float echo=x,mod=x;
        if (time) {
            echo=delay.tap(0,time+(type==ModDelay ? depth*osc : 0));
            bool crossLoop=type!=ModDelay && int(p[1])>=7;
            float loop=crossLoop ? oppositeFeedback : echo;
            delay.write(0,x+feedback*follow(loop,s.filter[14],fbHigh));
            s.feedback=echo;
            if (type==ModDelay) echo=follow(echo-follow(echo,s.filter[15],low),s.filter[16],high);
        }
        if (width) {
            float src=time ? x+cross*echo : x;
            mod=delay.tap(5,width*(1+depth*osc));
            delay.write(5,src+second*mod);
        }
        float a=time ? echo : mod, b=mod;
        if (space) {
            delay.primary=6;
            float send=type==ModDelay ? (p[7] ? echo : x) : (x+cross*a);
            b=space->sample(s,delay,send,side);
        }
        return blend(x,blend(a,b,balance),mix);
    }
};
}
