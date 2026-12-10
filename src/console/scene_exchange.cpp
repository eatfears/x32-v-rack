#include "scenes.h"
#include "platform/native.h"
#include "strip_icons.h"
#include "effects/effects.h"
#include "library.h"
#include <algorithm>
#include <bitset>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace x32 {
namespace {
using std::string;
string padded(int n,int width) {
    auto digits = std::to_string(n);
    return string(width-digits.size(),'0')+digits;
}
using Nodes = std::map<string,string>;
// Addresses and argument order follow X32node lines in .scn files.
class NodesIO {
public:
    explicit NodesIO(std::ostream& out, std::string_view filter = {},bool live = false)
        : liveValues(live), output(&out), selected(filter) {}
    bool liveValues = false;
    bool snippet = false;
    std::set<string> visited;
    explicit NodesIO(const Nodes& in, std::string_view filter = {}, bool live = false)
        : liveValues(live), selected(filter), input(&in) {}
    bool node(const string& path) {
        if (!selected.empty() && path != selected) return false;
        address = path.front()=='/' ? path.substr(1) : path;
        if (output) { *output << "\n/" << address; return true; }
        auto it = input->find(address);
        if (it==input->end()) return false;
        line.clear();
        line.str(it->second);
        if (snippet) visited.insert(address);
        ++matched;
        return true;
    }
    bool reading() const { return input != nullptr; }
    bool includesStrip(const string& prefix) const {
        return selected.empty() || (selected.substr(0,prefix.size()) == prefix &&
               (selected.size() == prefix.size() || selected[prefix.size()] == '/'));
    }
    bool more() { return !reading() || (line >> std::ws && line.peek()!=EOF); }
    void invalid() const { throw std::runtime_error("Invalid parameter /"+address+" in scene file."); }
    void word(string& s) {
        if (output) *output << ' ' << s;
        else if (!(line >> s)) invalid();
    }
    void name(string& s) {
        if (output) *output << ' ' << std::quoted(s);
        else if (!(line >> std::quoted(s)) || s.size()>32) invalid();
    }
    void arguments(string& args) {
        if (output) *output << ' ' << args;
        else {
            std::getline(line >> std::ws,args);
            if (!args.empty() && args.back()=='\r') args.pop_back();
        }
    }
    void flag(bool& b,const char* no="OFF",const char* yes="ON") {
        string token = b ? yes : no;
        word(token);
        if (token!=yes && token!=no) invalid();
        b = token==yes;
    }
    double number(double v) {
        if (output) { *output << ' ' << std::setprecision(7) << v; return v; }
        string token;
        word(token);
        auto k = token.find('k');
        if (k!=string::npos) token[k]='.';
        std::size_t end;
        double result = std::stod(token,&end) * (k==string::npos ? 1 : 1000);
        if (!std::isfinite(result) || end!=token.size()) invalid();
        return result;
    }
    void scaled(int& value,int lo,int hi,double unit=1) {
        double step = number(value*unit)/unit;
        if (step < lo-0.51 || step > hi+0.51) invalid();
        value = std::clamp(int(std::lround(step)),lo,hi);
    }
    void logValue(int& position,int steps,double low,double high) {
        double ratio = high/low;
        double v = number(low*std::pow(ratio,double(position)/steps));
        if (v<=0) invalid();
        position = std::clamp(int(std::lround(steps*std::log(v/low)/std::log(ratio))),0,steps);
    }
    template<class Item> void choices(int& value,int count,Item name) {
        string token = name(value);
        word(token);
        if (!input) return;
        for (int i=0;i<count;++i) if (token==name(i)) { value=i; return; }
        invalid();
    }
    void fader(Fader& f) {
        if (output) {
            if (f.step()) number(f.db());
            else *output << " -oo";
        } else {
            line >> std::ws;
            auto pos = line.tellg();
            string token;
            word(token);
            if (token=="-oo") { f.setStep(0); return; }
            line.clear();
            line.seekg(pos);
            double db = number(0);
            if (db < -90.01 || db > 10.01) invalid();
            double normal = db >= -10 ? (db+30)/40 : db >= -30 ? (db+50)/80 :
                            db >= -60 ? (db+70)/160 : (db+90)/480;
            f.setStep(std::clamp(int(std::lround(normal*Fader::maxStep)),1,Fader::maxStep));
        }
    }
    unsigned mask(unsigned v,int width) {
        string token = "%"+std::bitset<32>(v).to_string().substr(32-width);
        word(token);
        if (int(token.size())!=width+1 || token[0]!='%' || token.find_first_not_of("01",1)!=string::npos) invalid();
        return std::stoul(token.substr(1),nullptr,2);
    }
    int matched = 0;
private:
    std::ostream* output = nullptr;
    std::string_view selected;
    const Nodes* input = nullptr;
    std::istringstream line;
    string address;
};

string bankToken(Bank bank,int offset,int width) {
    if (bank==Bank::auxMonitor) return "AUX/CR";
    if (bank==Bank::auxTalk) return "AUX/TB";
    constexpr int starts[] = {0,4,10,16,20,22,26,32};
    constexpr const char* prefixes[] = {"AN","A","B","CARD","OUT","P16","UOUT","UIN"};
    int group = int(std::upper_bound(std::begin(starts),std::end(starts),int(bank))-starts)-1;
    int n = (int(bank)-starts[group])*8+offset+1;
    return prefixes[group]+std::to_string(n)+"-"+std::to_string(n+width-1);
}
void routing(NodesIO& io,Mixer& m) {
    if (io.node("config/routing")) io.flag(m.playback,"REC","PLAY");
    for (auto* patch : {&m.record,&m.play}) {
        if (!io.node(patch==&m.record ? "config/routing/IN" : "config/routing/PLAY")) continue;
        for (auto& bank : patch->banks) {
            int n=inputBankCode(bank);
            io.choices(n,inputBankCount,[](int i){ return bankToken(inputBank(i),0,8); });
            bank=inputBank(n);
        }
        io.choices(patch->auxRemap,16,[](int i)->string {
            constexpr const char* prefixes[]={"AN","A","B","CARD","UIN"};
            return i ? string(prefixes[(i-1)/3])+"1-"+std::to_string(2+2*((i-1)%3)) : "AUX1-4";
        });
    }
    for (int i=0;i<16;++i) {
        if (i==0 || i==4 || i==10) {
            if (!io.node(i==0 ? "config/routing/CARD" : i==4 ? "config/routing/AES50A" : "config/routing/AES50B")) {
                i += i==0 ? 3 : 5;
                continue;
            }
        }
        int n=int(m.digital[i]);
        io.choices(n,outputBankCount,[](int j){ return bankToken(Bank(j),0,8); });
        m.digital[i]=Bank(n);
    }
    if (io.node("config/routing/OUT")) for (int i=0;i<4;++i) {
        int n=int(m.xlrBanks[i]);
        io.choices(n,outputBankCount,[i](int j){ return bankToken(Bank(j),4*(i%2),4); });
        m.xlrBanks[i]=Bank(n);
    }
    if (io.node("config/userrout/in")) for (int& v:m.userIn) io.scaled(v,0,168);
    if (io.node("config/userrout/out")) for (int& v:m.userOut) io.scaled(v,0,208);
    for (int i=0;i<patchCount;++i) {
        int base = i<auxPatch ? outPatch : i<p16Patch ? auxPatch : i<aesPatch ? p16Patch : aesPatch;
        string path = string("outputs/")+(base==outPatch ? "main/" : base==auxPatch ? "aux/" : base==p16Patch ? "p16/" : "aes/")+padded(i-base+1,2);
        if (io.node(path)) {
            auto& out=m.outputs[i];
            io.scaled(out.signal,0,signalCount-1);
            int position=out.position();
            constexpr const char* taps[]={"IN/LC","IN/LC+M","<-EQ","<-EQ+M","EQ->","EQ->+M","PRE","PRE+M","POST"};
            io.choices(position,9,[&](int j){return taps[j];});
            out.setPosition(position);
            io.flag(out.invert);
        }
        if (base==p16Patch && io.node(path+"/iQ")) {
            auto& iq=m.iq[i-base];
            constexpr const char* groups[]={"OFF","A","B"};
            constexpr const char* speakers[]={"none","iQ8","iQ10","iQ12","iQ15","iQ15B","iQ18B"};
            constexpr const char* eq[]={"Linear","Live","Speech","Playback","User"};
            io.choices(iq.group,3,[&](int j){return groups[j];});
            io.choices(iq.speaker,7,[&](int j){return speakers[j];});
            io.choices(iq.eq,5,[&](int j){return eq[j];});
            io.scaled(iq.model,0,iq.modelCount[iq.speaker]-1);
        }
        if (i<auxPatch && io.node(path+"/delay")) {
            io.flag(m.outputDelays[i].on);
            io.scaled(m.outputDelays[i].tenths,3,5000,0.1);
        }
    }
}
void detector(NodesIO& io,Detector& d) {
    io.scaled(d.attack,0,120);
    io.logValue(d.hold,100,0.02,2000);
    io.logValue(d.release,100,5,4000);
}
void filter(NodesIO& io,Detector& d) {
    constexpr const char* types[]={"LC6","LC12","HC6","HC12","1.0","2.0","3.0","5.0","10.0"};
    io.flag(d.filter);
    io.choices(d.filterType,9,[&](int n){return types[n];});
    io.logValue(d.frequency,200,20,20000);
}
void processing(NodesIO& io,int id,const string& prefix,Mixer& m,bool individual) {
    auto& p=(individual ? m.channels[id] : m.channel(id)).processing;
    if (id<channelCount && io.node(prefix+"/gate")) {
        constexpr const char* modes[]={"EXP2","EXP3","EXP4","GATE","DUCK"};
        io.flag(p.gate);
        io.choices(p.gateMode,5,[&](int n){return modes[n];});
        io.scaled(p.gateThreshold,-800,0,0.1);
        io.scaled(p.range,3,60);
        detector(io,p.gateKey);
        io.scaled(p.gateKey.source,0,matrixStrip);
    }
    if (id<channelCount && io.node(prefix+"/gate/filter")) filter(io,p.gateKey);
    if ((id<channelCount || id>=busStrip) && io.node(prefix+"/dyn")) {
        io.flag(p.compressor);
        io.flag(p.expand,"COMP","EXP");
        io.flag(p.rms,"PEAK","RMS");
        io.flag(p.logarithmic,"LIN","LOG");
        io.scaled(p.compThreshold,-600,0,0.1);
        if (io.reading()) {
            double ratio=io.number(ratios[p.ratio]);
            p.ratio=int(std::min_element(std::begin(ratios),std::end(ratios),[ratio](float a,float b) {
                return std::abs(a-ratio)<std::abs(b-ratio);
            })-ratios);
        } else {
            // X32-Edit treats Ratio as an enum and expects "2.0" for 2:1.
            constexpr const char* labels[]={"1.1","1.3","1.5","2.0","2.5","3.0","4.0","5.0","7.0","10","20","100"};
            io.choices(p.ratio,int(std::size(labels)),[&](int i){return labels[i];});
        }
        io.scaled(p.knee,0,5);
        io.scaled(p.makeup,0,48,0.5);
        detector(io,p.dynKey);
        io.flag(p.dynamicsPost,"PRE","POST");
        if (id<matrixStrip) io.scaled(p.dynKey.source,0,matrixStrip);
        if (io.more()) io.scaled(p.wetSteps,0,20,5);
        if (io.more()) io.flag(p.autoTime);
    }
    if ((id<channelCount || id>=busStrip) && io.node(prefix+"/dyn/filter")) filter(io,p.dynKey);
    if ((id<channelCount || id>=busStrip) && io.node(prefix+"/insert")) {
        io.flag(p.insertOn);
        io.flag(p.insertPost,"PRE","POST");
        io.choices(p.insert,maxInsertSlot + 1,[](int i)->string {
            if (!i) return "OFF";
            if (i>=firstAuxInsertSlot) return "AUX"+std::to_string(i-firstAuxInsertSlot+1);
            return "FX"+std::to_string((i+1)/2)+(i%2 ? "L" : "R");
        });
        if (io.liveValues && io.reading() && !individual) m.assignInsert(id,p.insert);
    }
    if (io.node(prefix+"/eq")) io.flag(p.eq);
    for (int i=0;i<(id<busStrip ? 4 : 6);++i) if (io.node(prefix+"/eq/"+std::to_string(i+1))) {
        auto& b=p.bands[i];
        constexpr const char* modes[]={"LCut","LShv","PEQ","VEQ","HShv","HCut","BU6","BU12","BS12","LR12","BU18","BU24","BS24","LR24"};
        io.choices(b.type,id>=matrixStrip && (i==0 || i==5) ? 14 : 6,[&](int n){return modes[n];});
        io.logValue(b.frequency,200,20,20000);
        io.scaled(b.gain,-60,60,0.25);
        io.logValue(b.width,71,10,0.3);
    }
}
void stripMixNodes(NodesIO& io,int id,SceneMix& mix,const string& prefix,bool preset,bool individual) {
    auto& m=mix.mixer;
    auto& ch=individual ? m.channels[id] : m.channel(id);
    auto panField = [&](int& stored, int send = -1) {
        int value = preset ? stored : m.sidePan(id,send);
        io.scaled(value,-50,50,2);
        if (!io.reading()) return;
        stored = value;
        if (!preset) {
            m.setSidePan(id,value,send);
            // A damaged .scn may restore its Link flag only on recall.
            if (!io.liveValues && id < stereoStrip && mix.missingLinks[id/2] && !m.linked(id))
                m.pairPans[id/2].at(send).setSide(id,value);
        }
    };
    auto& level=id==stereoStrip ? m.master : ch.level;
    const string levelPath=id<dcaStrip ? prefix+"/mix" : prefix;
    if (io.snippet) {
        if (io.node(levelPath+"/on")) io.flag(level.on);
        if (io.node(levelPath+"/fader")) io.fader(level.fader);
        if (id<matrixStrip) {
            if (io.node(levelPath+"/pan")) panField(m.channels[id].pan);
            if (io.node(levelPath+"/st")) io.flag(ch.mainLR);
            if (io.node(levelPath+"/mono")) io.flag(ch.mono);
            if (io.node(levelPath+"/mlevel")) io.fader(ch.monoLevel);
        } else if (id==stereoStrip && io.node(levelPath+"/pan")) io.scaled(ch.pan,-50,50,2);
    }
    if ((!io.snippet || io.reading()) && io.node(levelPath)) {
        io.flag(level.on);
        io.fader(level.fader);
        if (id<matrixStrip) {
            io.flag(ch.mainLR);
            panField(m.channels[id].pan);
            io.flag(ch.mono);
            io.fader(ch.monoLevel);
        } else if (id==stereoStrip) io.scaled(ch.pan,-50,50,2);
    }
    if (id>=dcaStrip) return;
    if (!preset && io.node(prefix+"/grp")) {
        ch.dcaMask=io.mask(ch.dcaMask,8);
        ch.processing.muteMask=io.mask(ch.processing.muteMask,6);
    }
    auto& p=ch.processing;
    if ((id<fxStrip || (id>=matrixStrip && id<stereoStrip)) && io.node(prefix+"/preamp")) {
        if (id<fxStrip) io.scaled(p.trimStep,-72,72,0.25);
        io.flag(p.reverse);
        if (id<channelCount) {
            io.flag(p.lowCut);
            io.number(24);
            io.logValue(p.lowCutStep,100,20,400);
        }
    }
    if (id<channelCount && io.node(prefix+"/delay")) {
        io.flag(p.delay);
        io.scaled(p.delayTenths,3,5000,0.1);
    }
    processing(io,id,prefix,m,individual);
    for (int j=0;j<sendCount(id);++j) if (io.node(prefix+"/mix/"+padded(j+1,2))) {
        auto& send=individual ? ch.sends[j] : m.send(id,j);
        io.flag(send.level.on);
        io.fader(send.level.fader);
        if (j%2==0) {
            panField(m.channels[id].sends[j].pan,j);
            constexpr const char* taps[]={"IN/LC","<-EQ","EQ->","PRE","POST","GRP"};
            int tap=int(ch.taps[j/2]);
            io.choices(tap,id<busStrip ? 6 : 5,[&](int i){return taps[i];});
            ch.taps[j/2]=Tap(tap);
            if (io.more()) io.flag(send.panFollow,"0","1");
        }
    }
}
string stripPrefix(int id) {
    if (id<auxStrip) return "ch/"+padded(id+1,2);
    else if (id<fxStrip) return "auxin/"+padded(id-auxStrip+1,2);
    else if (id<busStrip) return "fxrtn/"+padded(id-fxStrip+1,2);
    else if (id<matrixStrip) return "bus/"+padded(id-busStrip+1,2);
    else if (id<stereoStrip) return "mtx/"+padded(id-matrixStrip+1,2);
    else if (id<dcaStrip) return id==stereoStrip ? "main/st" : "main/m";
    else return "dca/"+std::to_string(id-dcaStrip+1);
}
void stripNodes(NodesIO& io,int id,SceneMix& mix,bool preset=false) {
    auto& m=mix.mixer;
    string prefix=stripPrefix(id);
    if (preset) prefix.clear();
    if (!io.includesStrip(prefix)) return;
    if (!preset && id<Automix::inputs && io.node(prefix+"/automix")) {
        io.choices(m.automix.group[id],3,[](int i){return Automix::names[i];});
        io.scaled(m.automix.weight[id],-Automix::maxWeight,Automix::maxWeight,0.5);
    }
    if (io.node(prefix+"/config")) {
        auto& strip=mix.strips[id];
        io.name(strip.name);
        if (strip.name.size()>12) strip.name.resize(12);
        int icon=stripIconNumber(strip.icon);
        io.scaled(icon,0,127);
        strip.icon=stripIconIndex(icon);
        constexpr const char* colors[]={"OFF","RD","GN","YE","BL","MG","CY","WH"};
        io.choices(strip.color,16,[&](int n){return string(colors[n%8])+(n>=8 ? "i" : "");});
        if (id<fxStrip && !preset) io.scaled(m.sourceSlot[id],0,matrixStrip);
        if (preset && strip.name.size()>12) io.invalid();
    }
    // For linked pairs, OSC updates the audible channel. Keep the addressed side's value
    // as well so unlinking matches the imported .scn.
    if (io.reading()) stripMixNodes(io,id,mix,prefix,preset,true);
    if (!io.reading() || io.liveValues) stripMixNodes(io,id,mix,prefix,preset,preset);
}
void mixNodes(NodesIO& io,SceneMix& mix) {
    auto& m=mix.mixer;
    constexpr int ends[]={auxStrip,fxStrip,busStrip,matrixStrip,stereoStrip};
    constexpr const char* links[]={"chlink","auxlink","fxlink","buslink","mtxlink"};
    auto linkField = [&](int pair) {
        bool enabled = m.links[pair];
        io.flag(enabled);
        if (!io.reading()) return;
        if (io.liveValues) m.setLinked(2*pair,enabled);
        else m.links[pair] = enabled;
    };
    for (int k=0;k<5;++k) {
        string path=string("config/")+links[k];
        int first=k ? ends[k-1]/2 : 0;
        bool group=io.node(path);
        for (int i=first;i<ends[k]/2;++i) {
            if (group) linkField(i);
            if (!io.reading()) continue;
            // Read the whole group first, then apply individual node overrides below.
            mix.missingLinks.set(i,!group);
        }
        if (io.reading()) for (int i=first;i<ends[k]/2;++i) {
            int left=2*(i-first)+1;
            if (io.node(path+"/"+std::to_string(left)+"-"+std::to_string(left+1))) {
                linkField(i);
                mix.missingLinks.reset(i);
            }
        }
    }
    if (io.node("config/mute")) for (int i=0;i<6;++i) {
        bool on=m.mutedGroups & (1<<i);
        io.flag(on);
        if (on) m.mutedGroups |= 1<<i;
        else m.mutedGroups &= ~(1<<i);
    }
    if (io.node("config/amixenable")) for (auto& on : m.automix.enabled) io.flag(on);
    if (io.node("config/mono")) {
        io.flag(m.lcr,"LR+M","LCR");
        bool dependent=(mix.linkPreferences & 16)!=0;
        io.flag(dependent);
        mix.linkPreferences=(mix.linkPreferences & 15) | (dependent ? 16 : 0);
    }
    if (io.node("config/linkcfg")) for (int i=0;i<4;++i) {
        bool on=(mix.linkPreferences & (1<<i))!=0;
        io.flag(on);
        if (on) mix.linkPreferences |= 1<<i;
        else mix.linkPreferences &= ~(1<<i);
    }
    if (io.node("config/solo")) {
        io.fader(m.monitorGain);
        constexpr const char* sources[]={"OFF","LR","LR+C","LRPFL","LRAFL","AUX56","AUX78"};
        io.choices(m.monitorSource,7,[&](int i){return sources[i];});
        io.scaled(m.sourceTrimHalfDb,-40,40,0.5);
        for (int i : {channelAfl,busAfl,dcaAfl}) io.flag(m.soloOptions[i],"PFL","AFL");
        for (int i : {exclusive,soloFollowsSelect,selectFollowsSolo}) io.flag(m.soloOptions[i]);
        io.scaled(m.dimDb,-40,0);
        io.flag(m.monitorDim);
        io.flag(m.monitorMono);
        io.flag(m.monitorDelay.on);
        io.scaled(m.monitorDelay.tenths,3,5000,0.1);
        io.flag(m.soloOptions[masterControl]);
        io.flag(m.monitorMute);
        if (io.more()) io.flag(m.dimPfl);
    }
    for (int i=0;i<2;++i) if (io.node(i ? "config/talk/B" : "config/talk/A")) {
        io.fader(m.talkTrim[i]);
        io.flag(m.talkDim[i]);
        io.flag(m.talkLatch[i]);
        auto& dest=i ? m.talkDestB : m.talkDest;
        unsigned mask=0;
        for (int k=0;k<18;++k) if (dest[k]) mask |= 1<<k;
        mask=io.mask(mask,18);
        for (int k=0;k<18;++k) dest[k]=(mask & (1<<k))!=0;
    }
    if (io.node("config/osc")) {
        auto& osc=m.oscillator;
        io.fader(osc.level);
        for (auto& f:osc.frequency) io.logValue(f,120,20,20000);
        io.flag(osc.alternate,"F1","F2");
        constexpr const char* types[]={"SINE","PINK","WHITE"};
        io.choices(osc.type,3,[&](int n){return types[n];});
        io.scaled(osc.destination,0,25);
    }
    routing(io,m);
    for (int i=0;i<stripCount;++i) stripNodes(io,i,mix);
    for (int i=0;i<8;++i) {
        auto prefix="fx/"+std::to_string(i+1);
        auto& fx=m.effects[i];
        if (io.node(prefix)) {
            int previous=fx.type;
            io.choices(fx.type,int(std::size(effectTypes)),[](int n){ return effectTypes[n].code; });
            if (i>=4 && !effectTypes[fx.type].insertSlot) io.invalid();
            if (previous!=fx.type) selectEffect(fx,fx.type);
        }
        if ((io.reading() || fx.parameters[0]) && io.node(prefix+"/par")) {
            string values=fx.parameters.data();
            io.arguments(values);
            if (io.reading()) setEffectParameters(fx,values);
        }
    }
    for (int i=0;i<4;++i) if (io.node("fx/"+std::to_string(i+1)+"/source"))
        for (int side=0;side<2;++side) io.choices(m.fxFeed[2*i+side],18,effectSourceCode);
    for (int i=0;i<localCount;++i) if (io.node("headamp/"+padded(i,3))) {
        io.scaled(m.headAmp[i],-120,600,0.1);
        io.flag(m.phantom[i]);
    }
}
string safeFlags(int safes) {
    string bits="%000000000";
    for (int i=0;i<8;++i) if (safes & (1<<i)) bits[i+1]='1';
    return bits;
}
int parseSafes(const string& bits) {
    if (bits.size()!=10 || bits.front()!='%' || bits.find_first_not_of("01",1)!=string::npos)
        throw std::runtime_error("Invalid Scene Safes mask.");
    int safes=0;
    for (int i=0;i<8;++i) if (bits[i+1]=='1') safes |= 1<<i;
    return safes;
}
bool versionTag(const string& tag) {
    return tag.size()>=5 && tag.front()=='#' && tag.back()=='#' && tag.find('.')!=string::npos &&
           tag.substr(1,tag.size()-2).find_first_not_of("0123456789.")==string::npos;
}
}

namespace {
Nodes presetNodes(const string& body) {
    Nodes nodes;
    std::istringstream input(body);
    string line;
    while (std::getline(input,line)) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line.empty() || line[0]=='#') continue;
        size_t start=line[0]=='/' ? 1 : 0, sep=line.find_first_of(" \t",start);
        if (sep==string::npos || sep==start || line.size()>2048 ||
            line[start]<'A' || (line[start]>'Z' && line[start]<'a') || line[start]>'z')
            throw std::runtime_error("Invalid preset line.");
        if (!nodes.emplace(line.substr(start,sep-start),line.substr(sep+1)).second)
            throw std::runtime_error("Duplicate address in preset.");
    }
    return nodes;
}
bool starts(const string& path,const char* prefix) { return path.rfind(prefix,0)==0; }
int channelGroup(const string& path) {
    if (path=="headamp" || starts(path,"headamp/") || path=="preamp") return 0;
    if (path=="config" || path=="delay" || path=="insert") return 1;
    if (path=="gate" || path=="gate/filter") return 2;
    if (path=="dyn" || path=="dyn/filter") return 3;
    if (path=="eq" || (path.size()==4 && starts(path,"eq/") && path[3]>='1' && path[3]<='6')) return 4;
    if (path=="mix" || (path.size()==6 && starts(path,"mix/") &&
        path.substr(4)>="01" && path.substr(4)<="16" && path.find_first_not_of("0123456789",4)==string::npos)) return 5;
    return -1;
}
int routeGroup(const string& path) {
    if (path=="config/routing/IN" || path=="config/routing/PLAY" || path=="config/routing" ||
        path=="config/routing/routswitch" || path=="config/userrout/in") return 0;
    if (starts(path,"outputs/main/") || path=="config/routing/OUT") return 1;
    if (starts(path,"outputs/aux/")) return 2;
    if (starts(path,"outputs/p16/")) return 3;
    if (path=="config/routing/CARD") return 4;
    if (starts(path,"config/routing/AES50") || starts(path,"outputs/aes/")) return 5;
    return -1;
}
int argumentCount(const Nodes& nodes,const char* path) {
    auto it=nodes.find(path);
    if (it==nodes.end()) return 0;
    std::istringstream in(it->second);
    return int(std::distance(std::istream_iterator<string>(in),std::istream_iterator<string>()));
}
int channelKind(const Nodes& nodes) {
    int pre=argumentCount(nodes,"preamp"), mix=argumentCount(nodes,"mix");
    if (pre==1 || (!mix && argumentCount(nodes,"dyn")==14)) return matrixStrip;
    for (auto band : {"eq/1","eq/6"}) {
        auto it=nodes.find(band);
        if (it!=nodes.end() && (starts(it->second,"BU") || starts(it->second,"BS") || starts(it->second,"LR")))
            return matrixStrip;
    }
    if (mix==3) return stereoStrip;
    if (mix==2) return monoStrip;
    if (nodes.count("eq/5") || nodes.count("eq/6")) return busStrip;
    if (pre==2) return auxStrip;
    return 0;
}
void effectPreset(NodesIO& io,Mixer& m,int slot) {
    auto& fx=m.effects[slot];
    if (!io.node("type")) throw std::runtime_error("Missing FX type in preset.");
    io.choices(fx.type,int(std::size(effectTypes)),[](int i){return effectTypes[i].code;});
    if (slot>=4 && !effectTypes[fx.type].insertSlot)
        throw std::runtime_error("This processor is only available in FX slots 1-4.");
    if (slot<4 && io.node("source")) for (int i=0;i<2;++i) {
        auto& feed=m.fxFeed[2*slot+i];
        string token=effectSourceCode(feed);
        io.word(token);
        feed=effectSourceIndex(token);
        if (feed<0) io.invalid();
    }
    if (!io.reading() && !fx.parameters[0]) return;
    if (!io.node("par")) {
        selectEffect(fx,fx.type);
        return;
    }
    string values=fx.parameters.data();
    io.arguments(values);
    if (io.reading()) setEffectParameters(fx,values);
}
}

Preset capturePreset(PresetBank bank,int target,const Mixer& m,const x32::ConsoleSetup& setup,int scope) {
    auto state=std::make_unique<SceneMix>();
    state->mixer=m;
    Preset preset;
    preset.type=int(bank);
    std::ostringstream stream;
    NodesIO io(stream);
    if (bank==PresetBank::channel) {
        if (target<0 || target>=dcaStrip) throw std::runtime_error("Select a strip with processing.");
        state->mixer.channels[target]=m.channel(target);
        state->mixer.channels[target].pan=m.sidePan(target);
        for (int k=0;k<sendCount(target);k+=2)
            state->mixer.channels[target].sends[k].pan=m.sidePan(target,k);
        state->strips[target]=setup.strips[target];
        stripNodes(io,target,*state,true);
        int src=m.input(target);
        const auto& p=m.channel(target).processing;
        if (target<fxStrip && src>=0 && src<localCount && io.node("headamp/"+padded(src,3))) {
            io.scaled(state->mixer.headAmp[src],-120,600,0.1);
            io.flag(state->mixer.phantom[src]);
        }
        bool active[]={src>=0 && src<localCount && m.phantom[src],p.delay,p.lowCut,p.gate,p.eq,p.compressor};
        bool present[]={target<fxStrip,true,target<channelCount,target<channelCount,true,
                        target<channelCount || target>=busStrip};
        for (int i=0;i<6;++i) if (present[i]) preset.flags|=(256+int(active[i]))<<i;
    } else if (bank==PresetBank::effects) {
        effectPreset(io,state->mixer,target);
        preset.effect=std::make_shared<Mixer::Effect>(m.effects[target]);
        preset.flags=effectTypes[m.effects[target].type].flags;
    } else routing(io,state->mixer);
    preset.nodes=stream.str().substr(1)+"\n";
    if (bank == PresetBank::channel && scope != 63) {
        auto nodes = presetNodes(preset.nodes);
        preset.nodes.clear();
        for (const auto& [path,args] : nodes) {
            int group = channelGroup(path);
            if (group >= 0 && (scope & (1 << group))) preset.nodes += path+" "+args+"\n";
        }
        constexpr int displayBits[]={1,6,8,32,16,0};
        int flags=0;
        for (int i=0;i<6;++i) if (scope&(1<<i)) flags|=displayBits[i];
        preset.flags &= flags | (flags << 8);
    }
    return preset;
}

static int applyPresetNodes(const Preset& preset,PresetBank bank,int target,int scope,Mixer& m,x32::ConsoleSetup& setup,
                            PresetScopeLayout layout=PresetScopeLayout::classic) {
    const bool identity=bank==PresetBank::channel && layout==PresetScopeLayout::v413;
    Nodes all=presetNodes(preset.nodes), nodes;
    auto state=std::make_unique<SceneMix>();
    auto& next=state->mixer;
    next=m;
    if (bank==PresetBank::effects) {
        NodesIO io(all);
        effectPreset(io,next,target);
        m.effects[target]=next.effects[target];
        m.fxFeed=next.fxFeed;
        return io.matched;
    }
    for (const auto& entry:all) {
        const auto& path=entry.first;
        int group=bank==PresetBank::channel ? channelGroup(path) : routeGroup(path);
        if (bank==PresetBank::routing && layout==PresetScopeLayout::v413) {
            // Channel In, AES50, Card, XLR, Out, Aux, P16, User.
            constexpr int classicToPreview[]={0,4,5,6,2,1};
            if (path=="config/userrout/in" || path=="config/userrout/out") group=7;
            else if (path=="config/routing/OUT") group=3;
            else if (starts(path,"outputs/aes/")) group=5; // AES/EBU is on the Aux Patch page.
            else if (group>=0) group=classicToPreview[group];
        }
        if (identity && (path=="delay" || path=="insert")) group=0;
        if ((group>=0 && (scope & (1<<group))) ||
            (!identity && bank==PresetBank::channel && path=="preamp" && (scope&2)) ||
            (bank==PresetBank::routing && path=="config/userrout/out" && layout==PresetScopeLayout::classic && scope==63))
            nodes.emplace(path=="config/routing/routswitch" ? "config/routing" : path,entry.second);
    }
    if (bank==PresetBank::routing) {
        NodesIO io(nodes);
        routing(io,next);
        m=next;
        return io.matched;
    }
    if (target<0 || target>=dcaStrip) throw std::runtime_error("Select a strip with processing.");
    int kind=channelKind(all);
    auto& ch=next.channels[kind];
    ch=m.channel(target);
    ch.pan=m.sidePan(target);
    for (int k=0;k<sendCount(target);k+=2) ch.sends[k].pan=m.sidePan(target,k);
    ch.level=m.level(target);
    next.master=ch.level;
    state->strips[kind]=setup.strips[target];
    NodesIO io(nodes);
    stripNodes(io,kind,*state,true);
    auto& p=ch.processing;
    const auto& old=m.channel(target).processing;
    if (!(scope&1)) p.trimStep=old.trimStep;
    if (!(scope&(identity ? 1 : 2))) { p.reverse=old.reverse; p.lowCut=old.lowCut; p.lowCutStep=old.lowCutStep; }
    if (target>=matrixStrip) p.dynKey.source=0;
    if (target>=busStrip) for (auto& tap:ch.taps) if (tap==Tap::subgroup) tap=Tap::postFader;
    for (int i=0;i<6;++i)
        if (p.bands[i].type>5 && (target<matrixStrip || (i!=0 && i!=5))) p.bands[i]=old.bands[i];
    int src=m.input(target);
    int gain=0;
    bool phantom=false,hasGain=false;
    for (const auto& entry:nodes) if (entry.first=="headamp" || starts(entry.first,"headamp/")) {
        io.node(entry.first);
        io.scaled(gain,-120,600,0.1);
        io.flag(phantom);
        hasGain=true;
    }
    if (hasGain && target<fxStrip && src>=0 && src<localCount) { m.headAmp[src]=gain; m.phantom[src]=phantom; }
    if (nodes.count("insert") && p.insert!=old.insert) m.assignInsert(target,p.insert);
    auto level=kind==stereoStrip ? next.master : ch.level;
    int pan=ch.pan;
    if (m.linked(target)) {
        ch.pan=m.channel(target).pan;
        for (int k=0;k<sendCount(target);k+=2) {
            m.setSidePan(target,ch.sends[k].pan,k);
            ch.sends[k].pan=m.channel(target).sends[k].pan;
        }
    }
    if (target==stereoStrip) ch.level=m.channel(target).level;
    m.channel(target)=ch;
    m.level(target)=level;
    m.setSidePan(target,pan);
    setup.strips[target]=std::move(state->strips[kind]);
    return io.matched;
}

void recallPreset(const Preset& preset,PresetBank bank,int target,int scope,Mixer& m,x32::ConsoleSetup& setup,
                  PresetScopeLayout layout) {
    applyPresetNodes(preset,bank,target,scope,m,setup,layout);
}

std::string presetSlotFields(const Preset* slot,int row) {
    std::ostringstream out;
    if (!slot) return std::to_string(row+1)+" \"\" 0 %0000000000000000 0";
    const auto& preset=*slot;
    out<<row+1<<' '<<std::quoted(preset.name)<<' '<<preset.type<<' ';
    if (preset.type==1) out<<preset.flags;
    else out<<'%'<<std::bitset<16>(preset.flags);
    out<<" 1";
    return out.str();
}
std::string exportPreset(const Preset& preset,int row) {
    return "#4.0# "+presetSlotFields(&preset,row)+"\n"+preset.nodes;
}
Preset importPreset(const std::string& data,PresetBank bank) {
    if (data.size()>32768 || data.find('\0')!=string::npos) throw std::runtime_error("Invalid preset size.");
    Preset preset;
    auto end=data.find('\n');
    std::istringstream header(data.substr(0,end));
    string version,flags;
    int position,valid;
    if (!(header>>version>>position>>std::quoted(preset.name)>>preset.type>>flags>>valid) ||
        !versionTag(version) || end==string::npos || preset.name.size()>32 || valid!=1 ||
        position<0 || position>100 || preset.type<0 || preset.type>2 ||
        std::any_of(preset.name.begin(),preset.name.end(),[](unsigned char ch){return ch<32;}))
        throw std::runtime_error("Invalid preset header.");
    if (flags.size()==17 && flags[0]=='%' && flags.find_first_not_of("01",1)==string::npos)
        preset.flags=int(std::bitset<16>(flags.substr(1)).to_ulong());
    else if (bank==PresetBank::effects && flags.size()<=3 && flags.find_first_not_of("0123456789")==string::npos)
        preset.flags=std::stoi(flags);
    else throw std::runtime_error("Invalid preset flags.");
    preset.nodes=data.substr(end+1);
    auto last=preset.nodes.find_last_not_of("\r\n \t");
    if (last==string::npos) throw std::runtime_error("Empty preset.");
    preset.nodes.resize(last+1);
    preset.nodes+='\n';
    auto nodes=presetNodes(preset.nodes);
    preset.type=int(bank);
    auto m=std::make_unique<Mixer>();
    x32::ConsoleSetup setup;
    if (!applyPresetNodes(preset,bank,bank==PresetBank::channel ? channelKind(nodes) : 0,63,*m,setup))
        throw std::runtime_error("Wrong preset type or empty preset.");
    if (bank==PresetBank::effects) preset.effect=std::make_shared<Mixer::Effect>(m->effects[0]);
    return preset;
}

namespace {
// The X32 header occupies the first 128 bytes, including the newline.
constexpr size_t scnHeaderWidth=127;

void recoverScenePrefix(string& source) {
    auto newline=source.find('\n');
    if (newline==string::npos) return;
    auto start=newline+1;
    if (source.compare(start,10,"fig/fxlink")==0 && source.find_first_of(" \t",start)==start+10) {
        source.insert(start,"/con");
        return;
    }
    // Overwriting a short header can leave only the tail of /config/auxlink.
    // Recover it from complete flags before the next /config/fxlink node.
    if ((newline!=scnHeaderWidth && !(newline==scnHeaderWidth+1 && source[newline-1]=='\r')) ||
        start>=source.size() || (source[start]!=' ' && source[start]!='\t')) return;
    auto end=source.find('\n',start);
    if (end==string::npos || source.compare(end+1,14,"/config/fxlink")!=0 ||
        source.find_first_of(" \t",end+1)!=end+15) return;
    std::istringstream flags(source.substr(start,end-start));
    std::array<string,4> tail;
    string flag;
    int count=0;
    while (flags>>flag) {
        if ((flag!="ON" && flag!="OFF") || count==4) return;
        tail[count++]=flag;
    }
    if (!count) return;
    string recovered;
    for (int i=0;i<count;++i) {
        int left=2*(4-count+i)+1;
        recovered+="/config/auxlink/"+std::to_string(left)+"-"+std::to_string(left+1)+" "+tail[i]+"\n";
    }
    source.replace(start,end+1-start,recovered);
}
}

std::string mixNodeLines(const Mixer& mixer, const x32::ConsoleSetup& setup) {
    SceneMix snapshot{mixer,setup.strips,setup.busPreset,setup.linkPreferences};
    std::ostringstream stream;
    NodesIO io(stream,{},true);
    mixNodes(io,snapshot);
    return stream.str();
}

namespace {
int snippetEvent(const string& path,int strip) {
    if (path=="mix/on" || path=="on") return scopeMute;
    if (path=="mix/fader" || path=="mix/pan" || path=="fader") return scopeFader;
    if (path=="mix/st" || path=="mix/mono" || path=="mix/mlevel") return 11;
    if (starts(path,"mix/")) {
        int bus=std::stoi(path.substr(4));
        return strip>=busStrip ? 12 : bus<=8 ? 8 : bus<=12 ? 9 : 10;
    }
    if (path=="preamp" || path=="delay") return scopeHeadAmpOrSends;
    if (path=="config") return scopeConfiguration;
    if (starts(path,"eq")) return scopeEqualizer;
    if (starts(path,"dyn") || starts(path,"gate")) return scopeDynamics;
    if (path=="insert") return scopeInsert;
    if (path=="grp") return scopeGroups;
    return -1;
}
}
void captureSnippet(Snippet& sn,const Mixer& mixer,const ConsoleSetup& setup) {
    SceneMix mix{mixer,setup.strips,setup.busPreset,setup.linkPreferences};
    std::ostringstream result;
    result<<"#4.0# "<<std::quoted(sn.name);
    for (auto mask:sn.scope) result<<' '<<int32_t(mask);
    result<<" 1\n";
    auto selected=[&](int bit){return bit>=0 && (sn.scope[0] & (1u<<bit));};
    auto append=[&](const string& path,const string& args,int bit){
        if (selected(bit)) result<<'/'<<path<<' '<<args<<'\n';
    };
    std::set<int> amps;
    for (int id=0;id<stripCount;++id) {
        if (!(sn.scope[1+id/32] & (1u<<(id%32)))) continue;
        auto prefix=stripPrefix(id);
        std::ostringstream part;
        NodesIO io(part);
        io.snippet=true;
        stripNodes(io,id,mix);
        for (auto& [path,args]:presetNodes(part.str()))
            append(path,args,snippetEvent(path.substr(prefix.size()+1),id));
        if (id<channelCount && mixer.input(id)>=0 && mixer.input(id)<localCount) amps.insert(mixer.input(id));
    }
    for (const auto& [path,args]:presetNodes(mixNodeLines(mixer,setup))) {
        if (starts(path,"fx/")) append(path,args,13+std::stoi(path.substr(3))-1);
        else if (path=="config/solo") append(path,args,21);
        else if (starts(path,"config/talk")) append(path,args,22);
        else if (starts(path,"config/routing")) append(path,args,23);
        else if (starts(path,"outputs/")) append(path,args,24);
        else if (path=="config/userrout/in") append(path,args,25);
        else if (path=="config/userrout/out") append(path,args,26);
        else if (starts(path,"headamp/") && amps.count(std::stoi(path.substr(8)))) append(path,args,0);
    }
    sn.file=std::make_shared<const string>(result.str());
}

bool recallSnippet(const Snippet& sn,Mixer& mixer,ConsoleSetup& setup) {
    if (!sn.file) return false;
    SceneMix mix{mixer,setup.strips,setup.busPreset,setup.linkPreferences};
    try {
        auto nodes=presetNodes(*sn.file);
        NodesIO io(nodes,{},true);
        io.snippet=true;
        mixNodes(io,mix);
        if (io.visited.size()!=nodes.size()) return false;
    } catch (const std::runtime_error&) { return false; }
    mixer=std::move(mix.mixer);
    setup.strips=std::move(mix.strips);
    setup.linkPreferences=mix.linkPreferences;
    return true;
}

std::string readMixNode(const std::string& path, const Mixer& mixer, const x32::ConsoleSetup& setup) {
    if (path.empty()) return {};
    SceneMix snapshot{mixer,setup.strips,setup.busPreset,setup.linkPreferences};
    std::ostringstream stream;
    NodesIO io(stream,path,true);
    mixNodes(io,snapshot);
    auto line = stream.str();
    if (!line.empty()) line = line.substr(1) + "\n";
    return line;
}

bool writeMixNode(const std::string& path,const std::string& arguments,Mixer& mixer,x32::ConsoleSetup& setup) {
    // A packet may contain multiple values. Apply them together after parsing.
    SceneMix next{mixer,setup.strips,setup.busPreset,setup.linkPreferences};
    Nodes input{{path,arguments}};
    NodesIO io(input,path,true);
    try {
        mixNodes(io,next);
        if (!io.matched || io.more()) return false;
    } catch (const std::exception&) {
        return false;
    }
    mixer=next.mixer;
    setup.strips=std::move(next.strips);
    setup.linkPreferences=next.linkPreferences;
    return true;
}

static std::string renderScn(const Scene& scene,bool forStorage) {
    if (!scene.mix) throw std::runtime_error("Empty scene.");
    string version="#4.0#";
    string body;
    if (scene.mix->originalScn) {
        const auto& original=*scene.mix->originalScn;
        auto newline=original.find('\n');
        std::istringstream input(original.substr(0,newline));
        input>>version;
        body=original.substr(newline);
    } else {
        std::ostringstream stream;
        NodesIO io(stream);
        auto mix=*scene.mix;
        mixNodes(io,mix);
        body=stream.str()+"\n";
    }
    std::ostringstream stream;
    stream<<version<<' '<<std::quoted(scene.name)<<' '<<std::quoted(scene.notes)<<' '<<safeFlags(scene.safes)<<" 1";
    auto header=stream.str();
    // For a scene in a show, the index already contains the full note.
    if (forStorage && header.size()>scnHeaderWidth) {
        std::ostringstream shortHeader;
        shortHeader<<version<<' '<<std::quoted(scene.name)<<" \"\" "<<safeFlags(scene.safes)<<" 1";
        header=shortHeader.str();
    }
    if (header.size()>scnHeaderWidth)
        throw std::runtime_error("Scene name and notes exceed the X32 header size.");
    if (header.size()<scnHeaderWidth) header.resize(scnHeaderWidth,' ');
    if (forStorage && header.size()+body.size()>1024*1024 && scene.mix->originalScn)
        return *scene.mix->originalScn;
    return header+body;
}
std::string exportScn(const Scene& scene) { return renderScn(scene,false); }
std::string storedScn(const Scene& scene) { return renderScn(scene,true); }
Scene importScn(const std::string& data) {
    if (data.size()>1024*1024) throw std::runtime_error(".scn file is too large.");
    auto source=std::make_shared<string>(data);
    recoverScenePrefix(*source);
    std::istringstream input(*source);
    string line, version, note, safes;
    std::getline(input,line);
    std::istringstream header(line);
    Scene scene;
    int present;
    if (!(header>>version>>std::quoted(scene.name)>>std::quoted(note)>>safes>>present) ||
        !versionTag(version) || present!=1 || scene.name.size()>32)
        throw std::runtime_error("Invalid .scn header.");
    scene.notes=note;
    scene.safes=parseSafes(safes);
    Nodes nodes;
    while (std::getline(input,line)) {
        if (line.empty() || line[0]=='#' || line=="\r") continue;
        auto sep=line.find_first_of(" \t");
        if (line[0]!='/' || sep==string::npos || sep<2) throw std::runtime_error("Invalid .scn line.");
        nodes[line.substr(1,sep-1)]=line.substr(sep+1);
    }
    auto mix=std::make_shared<SceneMix>();
    NodesIO io(nodes);
    mixNodes(io,*mix);
    if (!io.matched) throw std::runtime_error("No mixer parameters in .scn file.");
    mix->originalScn=std::move(source);
    scene.mix=std::move(mix);
    return scene;
}

namespace {
std::string sceneFileName(const std::filesystem::path& path) {
    auto name=path.stem().u8string();
    for (auto& ch:name) if (ch=='\r' || ch=='\n') ch=' ';
    // Scene names are limited to 32 bytes; retain complete UTF-8 characters.
    if (name.size()>32) {
        size_t end=32;
        while (end && (static_cast<unsigned char>(name[end])&0xc0)==0x80) --end;
        name.resize(end);
    }
    return name;
}
}
Scene readScn(const std::filesystem::path& path) {
    auto scene=importScn(readSceneFile(path));
    if (scene.name.empty()) scene.name=sceneFileName(path);
    return scene;
}
void writeScn(const std::filesystem::path& path,const Scene& scene) {
    auto named=scene;
    if (named.name.empty()) named.name=sceneFileName(path);
    writeSceneFile(path,exportScn(named));
}

std::filesystem::path showScenePath(const std::filesystem::path& manifest,int index) {
    auto file=manifest;
    file.replace_extension("."+padded(index,3)+".scn");
    return file;
}
std::filesystem::path showSnippetPath(const std::filesystem::path& manifest,int index) {
    auto file=manifest;
    file.replace_extension("."+padded(index,3)+".snp");
    return file;
}
namespace {
bool editorShowHeader(const string& firstLine) { return firstLine.rfind("showfile/show ",0)==0; }
std::filesystem::path exchangeScenePath(const std::filesystem::path& manifest,int i,bool editor) {
    return editor ? manifest.parent_path()/("scene."+padded(i,3)) : showScenePath(manifest,i);
}
void badShow() { throw std::runtime_error("Invalid .shw entry."); }
int readInt(std::istream& line,int lo,int hi) {
    int n;
    if (!(line>>n) || n<lo || n>hi) badShow();
    return n;
}
}
Show importShw(const std::filesystem::path& path,bool useIndexNotes) {
    std::istringstream input(readSceneFile(path));
    string raw;
    std::getline(input,raw);
    if (!raw.empty() && raw.back()=='\r') raw.pop_back();
    const bool editor=editorShowHeader(raw);
    if (editor) input.seekg(0);
    else if (!versionTag(raw)) badShow();
    Show show;
    bool header=false;
    std::bitset<Show::cueCount> seenCues;
    std::bitset<100> seenScenes,seenSnippets;
    while (std::getline(input,raw)) {
        std::istringstream line(raw);
        string key;
        if (!(line>>key) || key.front()=='#') continue;
        if (editor) {
            if (key.rfind("showfile/",0)!=0) badShow();
            key.erase(0,9);
        }
        if (key=="show") {
            if (header || !(line>>std::quoted(show.name)) || show.name.size()>64) badShow();
            for (int i=0;i<4;++i) show.parameters[i]=readInt(line,0,Show::parameterLimits[i]);
            for (int i=0;i<6;++i) show.channels[i]=readInt(line,0,i==5 ? 255 : 65535);
            header=true;
            continue;
        }
        auto slash=key.find('/');
        if (slash==string::npos) badShow();
        auto number=key.substr(slash+1);
        if (number.size()!=3 || number.find_first_not_of("0123456789")!=string::npos) badShow();
        int i=std::stoi(number);
        auto type=key.substr(0,slash);
        if (type=="scene") {
            string name,notes,flags;
            if (i>=100 || !(line>>std::quoted(name)>>std::quoted(notes)>>flags) || name.size()>32) badShow();
            if (seenScenes.test(i)) badShow();
            seenScenes.set(i);
            int safes=parseSafes(flags);
            if (!readInt(line,0,1)) continue;
            auto& slot=show.slots[i];
            if (slot.mix) badShow();
            auto imported=importScn(readSceneFile(exchangeScenePath(path,i,editor)));
            slot.notes=notes.empty() && !useIndexNotes ? std::move(imported.notes) : std::move(notes);
            slot.mix=std::move(imported.mix);
            slot.name=name;
            slot.safes=safes;
        } else if (type=="cue") {
            string name;
            // Older emulator builds wrote main indices through 999. Preserve imported labels.
            int cueNumber=readInt(line,0,99999);
            if (!(line>>std::quoted(name))) badShow();
            int skip=readInt(line,0,1), slot=readInt(line,-1,99);
            int snippet=readInt(line,-1,99);
            SceneMidi midi;
            midi.type=readInt(line,0,3);
            midi.channel=readInt(line,1,16)-1;
            midi.number=readInt(line,0,127);
            midi.value=readInt(line,0,127);
            if (i>=Show::cueCount || seenCues.test(i) || name.size()>32) badShow();
            seenCues.set(i);
            if (cueNumber || !name.empty() || slot>=0 || snippet>=0 || skip || midi.type)
                show.cues.emplace(i,Cue{cueNumber,slot,snippet,skip,std::move(name),midi});
        } else if (type=="snippet") {
            if (i>=100 || seenSnippets.test(i)) badShow();
            seenSnippets.set(i);
            Snippet item;
            if (!(line>>std::quoted(item.name)) || item.name.size()>32) badShow();
            for (auto& mask:item.scope) {
                long long value;
                if (!(line>>value) || value<INT32_MIN || value>UINT32_MAX) badShow();
                mask=uint32_t(value);
            }
            if (readInt(line,0,1)) {
                auto source=editor ? path.parent_path()/("snippet."+padded(i,3)) : showSnippetPath(path,i);
                auto file=readSceneFile(source);
                std::istringstream meta(file.substr(0,file.find('\n')));
                string version,name;
                if (!(meta>>version>>std::quoted(name)) || !versionTag(version)) badShow();
                auto probe=std::make_unique<SceneMix>();
                item.file=std::make_shared<const string>(std::move(file));
                ConsoleSetup setup;
                if (!recallSnippet(item,probe->mixer,setup)) badShow();
            }
            if (item.file || !item.name.empty() || item.scope!=Snippet{}.scope)
                show.snippets.emplace(i,std::move(item));
        } else badShow();
    }
    if (!header) badShow();
    // Recover the Classic one-to-one representation only when every occupied slot matches.
    for (int i=0;i<Show::cueCount;++i) {
        auto it=show.cues.find(i);
        bool hasScene=i<int(show.slots.size()) && show.slots[i].mix;
        if (it==show.cues.end()) { if (hasScene) show.independentCues=true; continue; }
        const auto& cue=it->second;
        if (!hasScene || cue.scene!=i || cue.snippet!=-1 || cue.number!=(i+1)*Cue::mainIndex ||
            cue.name!=show.slots[i].name) show.independentCues=true;
    }
    if (!show.independentCues) {
        for (const auto& [i,cue]:show.cues) {
            show.slots[i].skip=cue.skip;
            show.slots[i].midi=cue.midi;
        }
        show.cues.clear();
    }
    return show;
}

std::string showIndex(const Show& show,bool editor) {
    std::ostringstream index;
    const char* prefix=editor ? "showfile/" : "";
    index<<prefix<<"show "<<std::quoted(show.name);
    for (int mask:show.parameters) index<<' '<<mask;
    for (int mask:show.channels) index<<' '<<mask;
    index<<" \"X32-Edit 4.00\"\n";
    auto sceneRow=[&](int i) {
        const auto& s=show.slots[i];
        index<<prefix<<"scene/"<<padded(i,3)<<' '<<std::quoted(s.name)<<' '<<std::quoted(s.notes)<<' '<<safeFlags(s.safes)<<" 1\n";
    };
    for (int i=0;i<Show::cueCount;++i) {
        if (auto cue=show.cue(i)) {
            const auto& midi=cue->midi;
            index<<prefix<<"cue/"<<padded(i,3)<<' '<<cue->number<<' '<<std::quoted(cue->name)<<' '<<cue->skip
                 <<' '<<cue->scene<<' '<<cue->snippet<<' '<<midi.type<<' '<<midi.channel+1<<' '<<midi.number<<' '<<midi.value<<"\n";
        } else if (editor) index<<prefix<<"cue/"<<padded(i,3)<<" 0 \"\" 0 -1 -1 0 1 0 0\n";
    }
    for (int i=0;i<int(show.slots.size());++i) {
        if (show.slots[i].mix) sceneRow(i);
        else if (editor) index<<prefix<<"scene/"<<padded(i,3)<<" \"\" \"\" %000000000 0\n";
    }
    for (int i=0;i<int(show.slots.size());++i) {
        auto it=show.snippets.find(i);
        if (it!=show.snippets.end()) {
            const auto& sn=it->second;
            index<<prefix<<"snippet/"<<padded(i,3)<<' '<<std::quoted(sn.name);
            for (auto mask:sn.scope) index<<' '<<int32_t(mask);
            index<<' '<<int(bool(sn.file))<<"\n";
        } else if (editor) index<<prefix<<"snippet/"<<padded(i,3)<<" \"\" 0 0 0 0 0\n";
    }
    return index.str();
}

void exportShw(const std::filesystem::path& manifest,const Show& show) {
    namespace fs=std::filesystem;
    struct File { fs::path name; bool backedUp=false, installed=false; };
    std::vector<File> files;
    bool editor=_wcsicmp(manifest.filename().c_str(),L"showfile.shw")==0 &&
                _wcsicmp(manifest.parent_path().filename().c_str(),L"Xshow")==0;
    if (fs::exists(manifest)) editor=editorShowHeader(readSceneFile(manifest));
    auto stage=manifest;
    stage+=L"."+std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count())+L".tmp";
    if (!fs::create_directory(stage)) throw std::runtime_error("Could not prepare to save the show.");
    try {
        for (int i=0;i<100;++i) {
            const auto& s=show.slots[i];
            if (!s.mix) continue;
            auto path=exchangeScenePath(manifest,i,editor);
            if (!fs::exists(manifest) && fs::exists(path))
                throw std::runtime_error("A scene file with this name already exists. Choose another show name.");
            files.push_back({path});
            writeSceneFile(stage/files.back().name.filename(),storedScn(s));
        }
        for (const auto& [i,sn]:show.snippets) {
            if (!sn.file) continue;
            auto path=editor ? manifest.parent_path()/("snippet."+padded(i,3)) : showSnippetPath(manifest,i);
            if (!fs::exists(manifest) && fs::exists(path))
                throw std::runtime_error("A snippet with this name already exists.");
            files.push_back({path});
            writeSceneFile(stage/path.filename(),*sn.file);
        }
        files.push_back({manifest});
        writeSceneFile(stage/manifest.filename(),(editor ? "" : "#4.0#\n")+showIndex(show,editor));
        for (auto& f:files) {
            auto staged=stage/f.name.filename();
            if (fs::exists(f.name)) {
                if (!fs::is_regular_file(f.name)) throw std::runtime_error("A directory already exists at the show file path.");
                fs::rename(f.name,staged.wstring()+L".bak");
                f.backedUp=true;
            }
            fs::rename(staged,f.name);
            f.installed=true;
        }
    } catch (...) {
        for (auto it=files.rbegin();it!=files.rend();++it) {
            if (it->installed) fs::remove(it->name);
            if (it->backedUp) fs::rename((stage/it->name.filename()).wstring()+L".bak",it->name);
        }
        fs::remove_all(stage);
        throw;
    }
    fs::remove_all(stage);
}
}
