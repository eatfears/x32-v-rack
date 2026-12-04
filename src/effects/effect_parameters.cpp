#include "effects.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <locale>

namespace x32 {
void prepareTrueEq(EffectSettings&);
namespace {
using Parameters = std::vector<EffectParameter>;
Parameters dual(const Parameters& single) {
    auto params=single;
    for (auto& p:params) p.name+=" A";
    for (auto p:single) { p.name+=" B"; params.push_back(std::move(p)); }
    return params;
}
#include "effect_catalog.inc"
constexpr int insertTypes[]={27,28,29,30,31,32,33,34,35,36,37,38,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,15,17,19,20};

float parseValue(const EffectParameter& p,std::string token,bool strict=false) {
    if (!p.options.empty()) {
        if (p.options=="2POL 4POL" && (token=="OFF" || token=="ON")) return token=="ON";
        if (p.options=="ST M/S" && token=="MS") return 1;
        std::istringstream names(p.options);
        std::string name;
        for (int i=0;names>>name;++i) if (name==token) return float(i);
        // Legacy library files store switches as 0/1.
        if (p.high==1 && (token=="0" || token=="1")) return float(token[0]-'0');
        throw std::runtime_error("Unknown FX mode: "+token);
    }
    auto k=token.find_first_of("Kk");
    if (k!=token.npos) token[k]='.';
    std::size_t end;
    float result=std::stof(token,&end)*(k==token.npos ? 1.f : 1000.f);
    if (!std::isfinite(result) || end!=token.size()) throw std::runtime_error("Invalid FX value.");
    if (strict && p.name=="Time" && result>=0 && result<1) result=1; // Legacy Stereo Delay files.
    if (strict && (result<p.low || result>p.high)) throw std::runtime_error("FX value out of range.");
    return std::clamp(result,p.low,p.high);
}
void serialize(EffectSettings& fx) {
    const auto& params=effectControls(fx.type);
    std::string line;
    for (unsigned i=0;i<params.size();++i) {
        if (i) line+=' ';
        line+=params[i].wireValue(fx.values[i]);
    }
    if (line.size()>=fx.parameters.size()) throw std::runtime_error("FX parameter line is too long.");
    fx.parameters.fill(0);
    std::copy(line.begin(),line.end(),fx.parameters.begin());
}
void updateDelay(EffectSettings& fx) {
    if (fx.type!=10) return;
    constexpr float factors[]={.25f,.375f,.5f,2.f/3,1,4.f/3,1.5f,2,3};
    auto& d=fx.delay;
    const auto& p=fx.values;
    d.mix=p[0]*.01f;
    d.mode=int(p[2]);
    for (int i=0;i<2;++i) {
        d.timeMs[i]=p[1]*factors[int(p[3+i])]+std::max(0.f,i ? p[5] : -p[5]);
        d.feedback[i]=p[9+i]*.01f;
    }
    d.lowCut=p[6]; d.highCut=p[7]; d.feedbackLow=p[8]; d.feedbackHigh=p[11];
}
}
std::string effectSourceCode(int source) {
    return source==17 ? "M/C" : source ? "MIX"+std::to_string(source) : "INS";
}
int effectSourceIndex(std::string_view code) {
    for (int i=0;i<18;++i) if (code==effectSourceCode(i)) return i;
    return -1;
}
int effectWireType(int slot,int type) {
    if (slot<4) return type;
    auto it=std::find(std::begin(insertTypes),std::end(insertTypes),type);
    return it==std::end(insertTypes) ? -1 : int(it-insertTypes);
}
int effectFromWire(int slot,int index) {
    if (index<0 || index>=(slot<4 ? int(catalog.size()) : int(std::size(insertTypes)))) return -1;
    return slot<4 ? index : insertTypes[index];
}
const std::vector<EffectParameter>& effectControls(int type) { return catalog.at(type); }
float EffectParameter::normalized(float value) const {
    return logarithmic ? std::log(value/low)/std::log(high/low) : (value-low)/(high-low);
}
float EffectParameter::physical(float n) const {
    n=std::clamp(n,0.f,1.f);
    float v=logarithmic ? low*std::pow(high/low,n) : low+(high-low)*n;
    return options.empty() && !integral ? std::clamp(v,low,high) : std::round(v);
}
std::string EffectParameter::display(float value) const {
    if (!options.empty()) {
        std::istringstream names(options);
        std::string token;
        for (int i=0;i<=int(value);++i) names>>token;
        return token;
    }
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s<<std::setprecision(6)<<value;
    return s.str();
}
std::string EffectParameter::wireValue(float value) const {
    if (!options.empty()) return display(value);
    char text[32];
    auto encoded=std::to_chars(text,text+sizeof(text),value,std::chars_format::general);
    return std::string(text,encoded.ptr);
}
void selectEffect(EffectSettings& fx,int type) {
    fx={}; fx.type=type;
    const auto& params=effectControls(type);
    for (unsigned i=0;i<params.size();++i) fx.values[i]=params[i].initial;
    serialize(fx);
    updateDelay(fx);
    prepareTrueEq(fx);
}
void changeEffectParameter(EffectSettings& fx,int index,float value) {
    const auto& p=effectControls(fx.type).at(index);
    if (!std::isfinite(value)) throw std::runtime_error("Invalid FX value.");
    fx.values[index]=std::clamp(p.options.empty() && !p.integral ? value : std::round(value),p.low,p.high);
    serialize(fx);
    updateDelay(fx);
    prepareTrueEq(fx);
}
void setEffectParameters(EffectSettings& fx,const std::string& value) {
    if (value.empty() || value.size()>=fx.parameters.size() || value.find_first_of("\r\n\0",0,3)!=value.npos)
        throw std::runtime_error("Invalid FX parameters.");
    const auto& params=effectControls(fx.type);
    std::array<float,64> values{};
    std::istringstream input(value);
    std::string token;
    for (unsigned i=0;i<params.size();++i) {
        values[i]=params[i].initial;
        if (!(input>>token)) {
            if (fx.type==10) throw std::runtime_error("Incomplete Stereo Delay parameters.");
            continue;
        }
        // Early PIT2 presets store the shared Hi Cut in the last field of section two.
        if (fx.type==59 && i==11 && token.find_first_of("Kk")!=token.npos) {
            values[12]=parseValue(params[12],token);
            break;
        }
        values[i]=parseValue(params[i],token,fx.type==10);
    }
    fx.values=values;
    fx.parameters.fill(0);
    std::copy(value.begin(),value.end(),fx.parameters.begin());
    updateDelay(fx);
    prepareTrueEq(fx);
}
}
