#include "osc.h"
#ifdef _WIN32
#include <ws2tcpip.h>
#endif
#include "console/control.h"
#include <sstream>
#include <type_traits>
#include <tuple>
#include "signal/ports.h"
#include "console/strip_icons.h"
#include "effects/effects.h"
#include <array>
#include <charconv>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <iomanip>
#include <iterator>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

namespace {
bool takeString(std::string_view& packet, std::string_view& result) {
    auto end = packet.find('\0');
    if (end == packet.npos) return false;
    auto padded = (end + 4) & ~std::size_t(3);
    if (padded > packet.size()) return false;
    result = packet.substr(0, end);
    packet.remove_prefix(padded);
    return true;
}
void append(std::string& packet, std::string_view field) {
    packet.append(field);
    packet.resize((packet.size() + 4) & ~std::size_t(3), '\0');
}
struct Argument {
    std::string_view type;
    std::uint32_t bits;
};
bool flag(bool& value, Argument& arg, bool query) {
    if (!query) {
        if (arg.type != ",i" || arg.bits > 1) return false;
        value = arg.bits != 0;
    }
    arg = {",i", value};
    return true;
}
bool normalized(float& value, Argument& arg, bool query) {
    if (query) {
        arg.type = ",f";
        std::memcpy(&arg.bits, &value, 4);
    } else {
        if (arg.type != ",f") return false;
        std::memcpy(&value, &arg.bits, 4);
        if (!std::isfinite(value) || value < 0 || value > 1) return false;
    }
    return true;
}
bool whole(int& value, int maximum, Argument& arg, bool query) {
    if (!query) {
        if (arg.type != ",i" || arg.bits > unsigned(maximum)) return false;
        value = int(arg.bits);
    }
    arg = {",i", unsigned(value)};
    return true;
}
bool maskBit(int& mask,int index,Argument& arg,bool query) {
    bool on=(mask & (1<<index))!=0;
    if (!flag(on,arg,query)) return false;
    if (!query) mask=(mask & ~(1<<index)) | (int(on)<<index);
    return true;
}
constexpr std::string_view preferenceNames[]={"confirm_general","confirm_overwrite","confirm_sceneload","viewrtn",
    "selfollowsbank","autosel","scene_advance","safe_masterlevels"};
bool faderValue(x32::Fader& f, Argument& arg, bool query) {
    float value = f.normalized();
    if (!query) {
        if (!normalized(value, arg, false)) return false;
        f.setNormalized(value);
        value = f.normalized();
    }
    return normalized(value, arg, true);
}
bool stepped(int& value,int low,int high,Argument& arg,bool query) {
    float v=float(value-low)/(high-low);
    if (!query) {
        if (!normalized(v,arg,false)) return false;
        value=low+int(std::lround(v*(high-low)));
        v=float(value-low)/(high-low);
    }
    return normalized(v,arg,true);
}
bool halfDb(int& tenths,int low,int high,Argument& arg,bool query) {
    int step=tenths/5;
    if (!stepped(step,low/5,high/5,arg,query)) return false;
    if (!query) tenths=step*5;
    return true;
}
bool panValue(int& pan, Argument& arg, bool query) {
    float v = (pan + 50) / 100.f;
    if (!query) {
        if (!normalized(v, arg, false)) return false;
        pan = int(std::lround(100 * v)) - 50;
        v = (pan + 50) / 100.f;
    }
    return normalized(v, arg, true);
}
int threeDigitIndex(std::string_view digits) {
    if (digits.size()!=3 || digits.find_first_not_of("0123456789")!=digits.npos) return -1;
    return 100*(digits[0]-'0')+10*(digits[1]-'0')+(digits[2]-'0');
}
int indexedField(std::string_view path, std::string_view prefix, size_t width, std::string_view suffix) {
    if (path.size()!=prefix.size()+width+suffix.size() || path.substr(0,prefix.size())!=prefix ||
        path.substr(prefix.size()+width)!=suffix) return -1;
    auto digits=path.substr(prefix.size(),width);
    if (digits.find_first_not_of("0123456789")!=digits.npos) return -1;
    int index=0;
    std::from_chars(digits.data(),digits.data()+width,index);
    return index;
}
int numbered(std::string_view& path, std::string_view prefix, int limit) {
    auto offset = prefix.size();
    if (path.substr(0, offset) != prefix || path.size() < offset + 3 || path[offset + 2] != '/') return -1;
    auto first = path[offset], second = path[offset + 1];
    if (first < '0' || first > '9' || second < '0' || second > '9') return -1;
    int index = 10 * (first - '0') + second - '0' - 1;
    if (index < 0 || index >= limit) return -1;
    path.remove_prefix(offset + 3);
    return index;
}
struct Group {
    std::string_view prefix;
    int first,count;
};
int stripAddress(std::string_view& path) {
    using namespace x32;
    for (auto g : {Group{"/ch/",0,32},Group{"/auxin/",auxStrip,8},Group{"/fxrtn/",fxStrip,8},
                   Group{"/bus/",busStrip,16},Group{"/mtx/",matrixStrip,6}}) {
        int index=numbered(path,g.prefix,g.count);
        if (index>=0) return g.first+index;
    }
    if (path.substr(0,9)=="/main/st/") { path.remove_prefix(9); return stereoStrip; }
    if (path.substr(0,8)=="/main/m/") { path.remove_prefix(8); return monoStrip; }
    if (path.size()>7 && path.substr(0,5)=="/dca/" && path[5]>='1' && path[5]<='8' && path[6]=='/') {
        int id=dcaStrip+path[5]-'1';
        path.remove_prefix(7);
        return id;
    }
    return -1;
}
std::string effectNode(x32::Mixer& mixer,std::string_view command,bool write,bool& changed) {
    using namespace x32;
    if (!command.empty() && command.front()=='/') command.remove_prefix(1);
    auto end=command.find_first_of(" \t\r\n");
    auto path=command.substr(0,end);
    if (path.size()<4 || path.substr(0,3)!="fx/" || path[3]<'1' || path[3]>'8') return {};
    int slot=path[3]-'1';
    auto& fx=mixer.effects[slot];
    auto suffix=path.substr(4);
    std::string args;
    if (end!=command.npos) {
        auto first=command.find_first_not_of(" \t",end);
        auto last=command.find_last_not_of(" \t\r\n");
        if (first!=command.npos && first<=last) args=command.substr(first,last-first+1);
    }
    if (write==args.empty()) return {};
    if (suffix.empty()) {
        if (write) {
            auto it=std::find_if(std::begin(effectTypes),std::end(effectTypes),[&](const auto& t){return args==t.code;});
            if (it==std::end(effectTypes) || (slot>=4 && !it->insertSlot)) return {};
            int type=int(it-std::begin(effectTypes));
            if (fx.type!=type) selectEffect(fx,type);
        }
        args=effectTypes[fx.type].code;
    } else if (suffix=="/source" && slot<4) {
        if (write) {
            std::istringstream input(args);
            std::string l,r,extra;
            if (!(input>>l>>r) || input>>extra) return {};
            int left=effectSourceIndex(l),right=effectSourceIndex(r);
            if (left<0 || right<0) return {};
            mixer.fxFeed[2*slot]=left; mixer.fxFeed[2*slot+1]=right;
        }
        args=effectSourceCode(mixer.fxFeed[2*slot])+" "+effectSourceCode(mixer.fxFeed[2*slot+1]);
    } else if (suffix=="/par") {
        if (write) {
            try { setEffectParameters(fx,args); }
            catch (const std::exception&) { return {}; }
        }
        args=fx.parameters.data();
    } else return {};
    changed|=write;
    std::string reply;
    append(reply,"node"); append(reply,",s");
    append(reply,"/"+std::string(path)+" "+args+"\n");
    return reply;
}
// Non-scene settings and values for external devices absent from the model.
std::string extraNodeArgs(std::string_view path, const x32::Mixer& mixer,const x32::ConsoleSetup* setup) {
    const auto& r = mixer.rta;
    if (path.substr(0,11) == "-prefs/rta/") {
        auto key = path.substr(11);
        if (key == "visibility") return r.visibility ? std::to_string(r.opacity())+"%" : "OFF";
        if (key == "gain") return std::to_string(6*r.gain);
        if (key == "autogain") return r.autoGain ? "ON" : "OFF";
        if (key == "mode") return r.meterSpec ? "SPEC" : "BAR";
        if (key == "pos") return r.meterPre ? "PRE" : "POST";
        if (key == "source") return std::to_string(r.source);
        if (key == "options") return "%" + std::bitset<6>(r.options()).to_string();
        if (key == "det") return r.peakDetector ? "PEAK" : "RMS";
        if (key == "decay") { std::ostringstream s; s<<std::setprecision(3)<<r.decaySeconds(); return s.str(); }
        if (key == "peakhold") return r.peakHold ? std::to_string(r.peakHold) : "OFF";
    }
    if (path == "-prefs/clockrate") return mixer.rateIndex ? "44K1" : "48K";
    if (path == "-prefs/card") {
        constexpr const char* modes[] = {"32/32","16/16","32/8","8/32","8/8","2/2"};
        return std::string("USB 32/32 ") + modes[mixer.cardMode] + " IN WC 64 1-32 OFF 1-32 SD1 32Ch 1-32 REC";
    }
    if (path == "-urec") {
        // X-USB has no X-LIVE recorder, SD slots or recorded sessions.
        return std::string("0 0 0 0 0 NONE ") + (mixer.rateIndex ? "44k1" : "48k") +
               " 0 0 0 NONE NONE \"\" \"\" \"\" 0";
    }
    if (path == "config/talk") return "ON EXT";
    if (path == "config/tape") return "0 0 ON";
    if (path.substr(0,11)=="config/dp48") {
        static const x32::Dp48Config empty;
        const auto& d=setup ? setup->dp48 : empty;
        if (path=="config/dp48") return "%"+std::bitset<4>(d.scope).to_string()+(d.port ? " 0 B" : " 0 A");
        std::ostringstream args;
        if (path=="config/dp48/grpname") for (const auto& name:d.names) args<<' '<<std::quoted(name);
        else if (path=="config/dp48/assign") for (int group:d.assign) args<<' '<<group;
        else if (path=="config/dp48/link") for (int link:d.link) args<<' '<<link;
        else return {};
        return args.str().substr(1);
    }
    if (path.substr(0,16) == "config/userctrl/" && path.size() >= 17 &&
        path[16] >= 'A' && path[16] <= 'C') {
        auto suffix = path.substr(17);
        if (suffix.empty()) return "OFF";
        if (suffix == "/enc") return "- - - -";
        if (suffix == "/btn") return "- - - - - - - -";
    }
    if (path == "outputs/rec/01") return "1 POST";
    if (path == "outputs/rec/02") return "2 POST";
    if (path.size()==11 && path.substr(0,8)=="headamp/" &&
        path.substr(8).find_first_not_of("0123456789")==path.npos &&
        path.substr(8)>="016" && path.substr(8)<="127") return "+0.0 OFF";
    auto rest = path;
    if (numbered(rest,"ch/",32)>=x32::Automix::inputs && rest=="automix") return "OFF 0";
    return {};
}

bool writeExtraNode(std::string_view path,std::string_view value,x32::Mixer& m,bool& changed) {
    // Keep the existing read response for unmodeled hardware.
    auto boolean=[&](bool& target,std::string_view off,std::string_view on) {
        if (value!=off && value!=on) return false;
        target=value==on;
        return true;
    };
    auto number=[&](int& target,int low,int high,int step) {
        int n=0;
        auto end=value.data()+value.size();
        auto parsed=std::from_chars(value.data(),end,n);
        if (parsed.ec!=std::errc{} || parsed.ptr!=end || n<low || n>high || (n-low)%step) return false;
        target=(n-low)/step;
        return true;
    };
    auto& r=m.rta;
    bool ok=true;
    if (path=="-prefs/rta/visibility") {
        if (value=="OFF") r.visibility=0;
        else {
            if (value.empty() || value.back()!='%') return false;
            value.remove_suffix(1);
            int index=0;
            if (!number(index,25,80,5)) return false;
            r.visibility=index+1;
        }
    } else if (path=="-prefs/rta/gain") ok=number(r.gain,0,60,6);
    else if (path=="-prefs/rta/source") ok=number(r.source,0,x32::dcaStrip+1,1);
    else if (path=="-prefs/rta/autogain") ok=boolean(r.autoGain,"OFF","ON");
    else if (path=="-prefs/rta/mode") ok=boolean(r.meterSpec,"BAR","SPEC");
    else if (path=="-prefs/rta/pos") ok=boolean(r.meterPre,"POST","PRE");
    else if (path=="-prefs/rta/det") ok=boolean(r.peakDetector,"RMS","PEAK");
    else if (path=="-prefs/rta/peakhold") {
        if (value=="OFF") r.peakHold=0;
        else ok=number(r.peakHold,0,r.maxHold,1);
    } else if (path=="-prefs/rta/decay") {
        std::istringstream input{std::string(value)};
        float seconds;
        if (!(input>>seconds) || !input.eof() || !(seconds>=0.25f && seconds<=16.f)) return false;
        r.decay=int(std::lround(3.f*std::log2(seconds/0.25f)));
    } else if (path=="-prefs/rta/options") {
        if (value.size()!=7 || value.front()!='%' || value.find_first_not_of("01",1)!=value.npos) return false;
        r.setOptions(int(std::bitset<6>(std::string(value.substr(1))).to_ulong()));
    } else if (path=="-prefs/clockrate") {
        if (value!="48K" && value!="44K1") return false;
        m.rateIndex=value=="44K1";
    } else if (path=="-prefs/card") {
        std::istringstream input{std::string(value)};
        std::string type,unused,mode;
        if (!(input>>type>>unused>>mode) || type!="USB") return false;
        constexpr std::string_view modes[]={"32/32","16/16","32/8","8/32","8/8","2/2"};
        auto it=std::find(std::begin(modes),std::end(modes),mode);
        if (it==std::end(modes)) return false;
        m.cardMode=int(it-modes);
    } else return true;
    changed|=ok;
    return ok;
}

std::string effectBlock(std::string_view address,std::string_view tags,std::string_view packet,
                        x32::Mixer::Effect& fx,bool query,bool& changed) {
    const auto& params=x32::effectControls(fx.type);
    std::string types=",";
    for (const auto& p:params) types+=p.options.empty() ? 'f' : 'i';
    if (!query) {
        if (tags!=types || packet.size()!=4*params.size()) return {};
        std::string values;
        for (const auto& p:params) {
            std::uint32_t net;
            std::memcpy(&net,packet.data(),4);
            packet.remove_prefix(4);
            Argument arg{p.options.empty() ? ",f" : ",i",ntohl(net)};
            float value=0;
            if (p.options.empty()) {
                if (!normalized(value,arg,false)) return {};
                value=p.physical(value);
            } else {
                if (arg.bits>unsigned(p.high)) return {};
                value=float(arg.bits);
            }
            if (!values.empty()) values+=' ';
            values+=p.wireValue(value);
        }
        x32::setEffectParameters(fx,values);
        changed=true;
    }
    std::string reply;
    append(reply,address); append(reply,types);
    for (unsigned i=0;i<params.size();++i) {
        std::uint32_t bits;
        if (params[i].options.empty()) {
            float v=params[i].normalized(fx.values[i]);
            std::memcpy(&bits,&v,4);
        } else bits=unsigned(fx.values[i]);
        bits=htonl(bits);
        reply.append(reinterpret_cast<const char*>(&bits),4);
    }
    return reply;
}
bool mixParameter(x32::Mixer& m, std::string_view path, Argument& arg, bool query, x32::ConsoleSetup* setup,
                  bool includeUnusedFx=false) {
    using namespace x32;
    if (query && path.substr(0,5)=="/-ha/") {
        int strip=indexedField(path,"/-ha/",2,"/index");
        if (strip<0 || strip>=fxStrip) return false;
        int source=m.input(strip);
        bool hasPreamp=source<localCount || (source>=firstInput(Bank::aesA1) && source<cardSource);
        arg={",i",static_cast<uint32_t>(hasPreamp ? source : -1)};
        return true;
    }
    if (path.substr(0,8)=="/-prefs/") {
        auto key=path.substr(8);
        if (key=="card/USBmode") return whole(m.cardMode,5,arg,query);
        if (query && (key=="card/URECtracks" || key=="card/URECsdsel" ||
                      key=="card/URECplayb" || key=="card/URECrout")) {
            // Inactive X-LIVE configuration on an X-USB Rack: 32 tracks, SD1, SD, REC.
            arg={",i",0};
            return true;
        }
        if (key=="lampon") return flag(m.lampOn,arg,query);
        if (key=="lamp") return stepped(m.lampBrightness,0,100,arg,query);
        if (setup) {
            for (int i=0;i<int(std::size(preferenceNames));++i)
                if (key==preferenceNames[i]) return maskBit(setup->preferences,i,arg,query);
            constexpr std::string_view additional[]={"clockmode","hardmute","dcamute","invertmutes"};
            for (int i=0;i<int(std::size(additional));++i)
                if (key==additional[i]) return maskBit(setup->extraPreferences,i,arg,query);
            if (key=="haflags") {
                int flags=setup->haFlags();
                if (!whole(flags,15,arg,query)) return false;
                if (!query) setup->setHaFlags(flags);
                return true;
            }
            if (key=="show_control" || key=="rec_control") {
                bool recorder=key=="rec_control";
                int shift=recorder?6:4,mask=recorder?1:3;
                int value=(setup->extraPreferences>>shift)&mask;
                if (!whole(value,recorder?1:2,arg,query)) return false;
                if (!query) setup->extraPreferences=(setup->extraPreferences&~(mask<<shift))|(value<<shift);
                return true;
            }
            if (key=="clocksource") return whole(setup->clockSource,3,arg,query);
            if (key=="remote/enable") return whole(setup->remote,1,arg,query);
            if (key=="remote/protocol") return whole(setup->protocol,1,arg,query);
            if (key=="remote/port") return whole(setup->midiPort,1,arg,query);
            if (key=="remote/ioenable") {
                int io=setup->midiIoEnable();
                if (!whole(io,x32::ConsoleSetup::midiMask,arg,query)) return false;
                if (!query) setup->setMidiIoEnable(io);
                return true;
            }
            if (key=="ip/dhcp") {
                int enabled = setup->dhcp;
                if (!whole(enabled,1,arg,query)) return false;
                if (!query) setup->setDhcp(enabled != 0);
                return true;
            }
            constexpr std::string_view display[]={"ledbright","bright","lcdcont"};
            for (int i=0;i<3;++i) if (key==display[i]) {
                if (!stepped(setup->display[i],0,100,arg,query)) return false;
                setup->display[i]=std::max(1,setup->display[i]);
                return stepped(setup->display[i],0,100,arg,true);
            }
            constexpr std::string_view network[]={"ip/addr/","ip/mask/","ip/gateway/"};
            for (int i=0;i<3;++i) {
                auto prefix=network[i];
                if (key.size()==prefix.size()+1 && key.substr(0,prefix.size())==prefix &&
                    key.back()>='0' && key.back()<='3') {
                    auto address = setup->addresses[i];
                    bool ok=whole(address[key.back()-'0'],255,arg,query);
                    if (ok && !query) setup->assignAddress(i, address);
                    return ok;
                }
            }
        }
    }
    if (path.substr(0,13)=="/config/solo/") {
        auto key=path.substr(13);
        if (key=="level") return faderValue(m.monitorGain,arg,query);
        if (key=="source") return whole(m.monitorSource,6,arg,query);
        if (key=="sourcetrim") {
            int trim=std::clamp(m.sourceTrimHalfDb,-36,36);
            if (!stepped(trim,-36,36,arg,query)) return false;
            if (!query) m.sourceTrimHalfDb=trim;
            return true;
        }
        if (key=="dimpfl") return flag(m.dimPfl,arg,query);
        if (key=="dimatt") return stepped(m.dimDb,-40,0,arg,query);
        if (key=="delaytime") return stepped(m.monitorDelay.tenths,3,5000,arg,query);
        if (key=="delay") return flag(m.monitorDelay.on,arg,query);
        if (key=="mute") return flag(m.monitorMute,arg,query);
        if (key=="mono") return flag(m.monitorMono,arg,query);
        if (key=="dim") return flag(m.monitorDim,arg,query);
        constexpr std::string_view options[]={"exclusive","followsel","followsolo","chmode","busmode","dcamode","masterctrl"};
        for (int i=0;i<soloOptionCount;++i) if (key==options[i]) return flag(m.soloOptions[i],arg,query);
    }
    if (path=="/-stat/talk/A") return flag(m.talkActive,arg,query);
    if (path=="/-stat/talk/B") return flag(m.talkActiveB,arg,query);
    if (path=="/-stat/osc/on") return flag(m.oscillator.enabled,arg,query);
    if (path.substr(0,12)=="/config/osc/") {
        auto key=path.substr(12);
        if (key=="level") return faderValue(m.oscillator.level,arg,query);
        if (key=="f1" || key=="f2") return stepped(m.oscillator.frequency[key=="f2"],0,120,arg,query);
        if (key=="fsel") return flag(m.oscillator.alternate,arg,query);
        if (key=="type") return whole(m.oscillator.type,2,arg,query);
        if (key=="dest") return whole(m.oscillator.destination,25,arg,query);
    }
    if (path.substr(0,15)=="/config/talk/A/" || path.substr(0,15)=="/config/talk/B/") {
        int side=path[13]=='B';
        auto key=path.substr(15);
        if (key=="level") return faderValue(m.talkTrim[side],arg,query);
        if (key=="dim") return flag(m.talkDim[side],arg,query);
        if (key=="latch") return flag(m.talkLatch[side],arg,query);
        if (key=="destmap") {
            auto& dest=side ? m.talkDestB : m.talkDest;
            int mask=0;
            for (int i=0;i<18;++i) if (dest[i]) mask|=1<<i;
            if (!whole(mask,(1<<18)-1,arg,query)) return false;
            if (!query) for (int i=0;i<18;++i) dest[i]=(mask & (1<<i))!=0;
            return true;
        }
    }
    if (path.size()>6 && path.substr(0,4)=="/fx/" && path[4]>='1' && path[4]<='8' && path[5]=='/') {
        int slot=path[4]-'1';
        path.remove_prefix(6);
        auto& fx=m.effects[slot];
        if (path=="type") {
            int wire=effectWireType(slot,fx.type);
            if (!whole(wire,slot<4 ? 60 : 33,arg,query)) return false;
            if (!query && fx.type!=effectFromWire(slot,wire)) selectEffect(fx,effectFromWire(slot,wire));
            return true;
        }
        if (slot<4 && (path=="source/l" || path=="source/r"))
            return whole(m.fxFeed[slot*2+(path.back()=='r')],17,arg,query);
        if (path.size()!=6 || path.substr(0,4)!="par/" || path[4]<'0' || path[4]>'9' ||
            path[5]<'0' || path[5]>'9') return false;
        int index=10*(path[4]-'0')+path[5]-'0'-1;
        const auto& params=effectControls(fx.type);
        if (index<0 || index>=int(fx.values.size())) return false;
        if (index>=int(params.size())) {
            if (!query || !includeUnusedFx) return false;
            arg={",f",0};
            return true;
        }
        const auto& p=params[index];
        float v=fx.values[index];
        if (!p.options.empty()) {
            int choice=int(v);
            if (!whole(choice,int(p.high),arg,query)) return false;
            v=float(choice);
        } else {
            float position=p.normalized(v);
            if (!normalized(position,arg,query)) return false;
            v=p.physical(position);
        }
        if (!query) {
            changeEffectParameter(fx,index,v);
            if (p.options.empty()) {
                float position=p.normalized(fx.values[index]);
                normalized(position,arg,true);
            }
        }
        return true;
    }
    if (path.size()>13 && path.substr(0,9)=="/headamp/" && path[12]=='/') {
        int input=threeDigitIndex(path.substr(9,3));
        if (input<0 || input>=128) return false;
        path.remove_prefix(13);
        if (input>=localCount) {
            if (!query) return false;
            int gain=0;
            bool phantom=false;
            if (path=="gain") return halfDb(gain,-120,600,arg,true);
            return path=="phantom" && flag(phantom,arg,true);
        }
        if (path=="gain") return halfDb(m.headAmp[input],-120,600,arg,query);
        return path=="phantom" && flag(m.phantom[input],arg,query);
    }
    if (path == "/-prefs/rta/options") {
        int options=m.rta.options();
        if (!whole(options,63,arg,query)) return false;
        if (!query) {
            m.rta.setOptions(options);
        }
        return true;
    }
    // Edit 4.4 sends command 1 for 48 kHz and 2 for 44.1 kHz.
    // Settings and hidden/prefs subscriptions index those rates as 0 and 1.
    if (path == "/-action/setsrate") {
        if (query || arg.type!=",i" || arg.bits>2) return false;
        if (arg.bits) m.rateIndex=int(arg.bits)-1;
        return true;
    }
    if (path == "/-prefs/clockrate") return whole(m.rateIndex,1,arg,query);
    if (path == "/-stat/rtamodeeq") return flag(m.rta.eqSpec,arg,query);
    if (path == "/-stat/rtaeqpre") return flag(m.rta.eqPre,arg,query);
    if (path == "/-prefs/rta/visibility") return whole(m.rta.visibility,12,arg,query);
    if (path == "/-prefs/rta/gain") return stepped(m.rta.gain,0,10,arg,query);
    if (path == "/-prefs/rta/autogain") return flag(m.rta.autoGain,arg,query);
    if (path == "/-prefs/rta/mode") return flag(m.rta.meterSpec,arg,query);
    if (path == "/-prefs/rta/pos") {
        bool post = !m.rta.meterPre;
        if (!flag(post,arg,query)) return false;
        m.rta.meterPre = !post;
        return true;
    }
    if (path == "/-prefs/rta/det") return flag(m.rta.peakDetector,arg,query);
    if (path == "/-prefs/rta/decay") return stepped(m.rta.decay,0,m.rta.maxDecay,arg,query);
    if (path == "/-prefs/rta/peakhold") return whole(m.rta.peakHold,m.rta.maxHold,arg,query);
    if (path == "/-prefs/rta/source") return whole(m.rta.source,dcaStrip+1,arg,query);
    if (path == "/config/amixenable/X" || path == "/config/amixenable/Y")
        return flag(m.automix.enabled[path.back()=='Y'],arg,query);
    if (path == "/config/mono/mode") return flag(m.lcr, arg, query);
    constexpr std::string_view mutePrefix = "/config/mute/";
    if (path.size() == mutePrefix.size() + 1 && path.substr(0, mutePrefix.size()) == mutePrefix &&
        path.back() >= '1' && path.back() <= '6') {
        unsigned bit = 1u << (path.back() - '1');
        bool muted = (m.mutedGroups & bit) != 0;
        if (!flag(muted, arg, query)) return false;
        if (!query) m.mutedGroups = muted ? m.mutedGroups | bit : m.mutedGroups & ~bit;
        return true;
    }
    if (path == "/config/routing/routswitch") return flag(m.playback, arg, query);
    for (auto prefix : {std::string_view("/config/userrout/in/"), std::string_view("/config/userrout/out/")}) {
        if (path.substr(0, prefix.size()) != prefix) continue;
        auto number = path.substr(prefix.size());
        if (number.size() != 2 || number[0] < '0' || number[0] > '9' || number[1] < '0' || number[1] > '9')
            return false;
        int i = (number[0] - '0') * 10 + number[1] - '0' - 1;
        bool input = prefix == "/config/userrout/in/";
        if (i < 0 || i >= (input ? 32 : 48)) return false;
        return whole(input ? m.userIn[i] : m.userOut[i], input ? 168 : 208, arg, query);
    }
    constexpr std::string_view blocks[] = {"1-8", "9-16", "17-24", "25-32", "33-40", "41-48"};
    for (auto g : {Group{"/config/routing/IN/", 0, 4}, Group{"/config/routing/PLAY/", 0, 4},
                   Group{"/config/routing/CARD/", 0, 4}, Group{"/config/routing/OUT/", 0, 4},
                   Group{"/config/routing/AES50A/", 4, 6}, Group{"/config/routing/AES50B/", 10, 6}}) {
        if (path.substr(0, g.prefix.size()) != g.prefix) continue;
        bool input = g.prefix == "/config/routing/IN/" || g.prefix == "/config/routing/PLAY/";
        bool xlr = g.prefix == "/config/routing/OUT/";
        auto& patch = g.prefix == "/config/routing/PLAY/" ? m.play : m.record;
        auto suffix = path.substr(g.prefix.size());
        if (input && suffix == "AUX") return whole(patch.auxRemap, 15, arg, query);
        constexpr std::string_view quartets[] = {"1-4", "5-8", "9-12", "13-16"};
        auto start = xlr ? quartets : blocks;
        auto block = std::find(start, start + g.count, suffix);
        if (block == start + g.count) return false;
        int i = int(block - start);
        auto& bank = input ? patch.banks[i] : xlr ? m.xlrBanks[i] : m.digital[g.first + i];
        int value = input ? inputBankCode(bank) : int(bank);
        if (!whole(value, (input ? inputBankCount : outputBankCount) - 1, arg, query)) return false;
        bank = input ? inputBank(value) : Bank(value);
        return true;
    }
    for (auto g : {Group{"/outputs/main/", outPatch, 16}, Group{"/outputs/aux/", auxPatch, 6},
                   Group{"/outputs/p16/", p16Patch, 16}, Group{"/outputs/aes/", aesPatch, 2}}) {
        int i = numbered(path, g.prefix, g.count);
        if (i < 0) continue;
        auto& route = m.outputs[g.first + i];
        if (path == "src") return whole(route.signal, signalCount - 1, arg, query);
        if (path == "invert") return flag(route.invert, arg, query);
        if (path == "pos") {
            int pos = route.position();
            if (!whole(pos, 8, arg, query)) return false;
            route.setPosition(pos);
            return true;
        }
        if (g.first == p16Patch) {
            auto& iq = m.iq[i];
            if (path == "iQ/group") return whole(iq.group,2,arg,query);
            if (path == "iQ/eq") return whole(iq.eq,4,arg,query);
            if (path == "iQ/model") return whole(iq.model,iq.modelCount[iq.speaker]-1,arg,query);
            if (path == "iQ/speaker") {
                if (!whole(iq.speaker,6,arg,query)) return false;
                iq.model=std::min(iq.model,iq.modelCount[iq.speaker]-1);
                return true;
            }
        }
        if (g.first != outPatch) return false;
        auto& delay = m.outputDelays[i];
        if (path == "delay/on") return flag(delay.on, arg, query);
        return path == "delay/time" && stepped(delay.tenths, 3, 5000, arg, query);
    }
    for (auto g : {Group{"/config/chlink/", 0, 32}, Group{"/config/auxlink/", auxStrip, 8},
                   Group{"/config/fxlink/", fxStrip, 8}, Group{"/config/buslink/", busStrip, 16},
                   Group{"/config/mtxlink/", matrixStrip, 6}}) {
        if (path.substr(0, g.prefix.size()) != g.prefix) continue;
        for (int k = 0; k < g.count; k += 2)
            if (path.substr(g.prefix.size()) == std::to_string(k + 1) + "-" + std::to_string(k + 2)) {
                bool enabled = m.linked(g.first + k);
                if (!flag(enabled, arg, query)) return false;
                if (!query) m.setLinked(g.first + k, enabled);
                return true;
            }
        return false;
    }
    if (setup) {
        constexpr std::string_view links[]={"/config/linkcfg/hadly","/config/linkcfg/eq","/config/linkcfg/dyn",
                                            "/config/linkcfg/fdrmute","/config/mono/link"};
        for (int i=0;i<5;++i) if (path==links[i]) return maskBit(setup->linkPreferences,i,arg,query);
    }
    int id=stripAddress(path);
    if (id<0) return false;
    if (id<Automix::inputs && path=="automix/group") return whole(m.automix.group[id],Automix::groups,arg,query);
    if (id<Automix::inputs && path=="automix/weight")
        return stepped(m.automix.weight[id],-Automix::maxWeight,Automix::maxWeight,arg,query);
    if (path=="config/color" && setup) return whole(setup->strips[id].color,15,arg,query);
    if (path == "config/icon" && setup) {
        int& icon = setup->strips[id].icon;
        int number = stripIconNumber(icon);
        if ((!query && !arg.bits) || !whole(number,stripIconCount,arg,query)) return false;
        if (!query) icon = stripIconIndex(number);
        return true;
    }
    if (id >= dcaStrip) {
        auto& level = m.level(id);
        return path == "on" ? flag(level.on, arg, query)
                            : path == "fader" && faderValue(level.fader, arg, query);
    }
    auto& ch = m.channel(id);
    auto& p = ch.processing;
    if (id>=matrixStrip && id<stereoStrip && path=="preamp/invert") return flag(p.reverse,arg,query);
    if (id<fxStrip) {
        if (path=="preamp/trim") return stepped(p.trimStep,-72,72,arg,query);
        if (path=="preamp/invert") return flag(p.reverse,arg,query);
    }
    if (id<channelCount) {
        if (path=="preamp/hpon") return flag(p.lowCut,arg,query);
        if (path=="preamp/hpf") return stepped(p.lowCutStep,0,100,arg,query);
        if (path=="delay/on") return flag(p.delay,arg,query);
        if (path=="delay/time") return stepped(p.delayTenths,3,5000,arg,query);
        if (path=="gate/thr") return halfDb(p.gateThreshold,-800,0,arg,query);
        if (path=="gate/on") return flag(p.gate,arg,query);
    }
    bool gating = path.substr(0,5) == "gate/";
    bool dyn = path.substr(0,4) == "dyn/";
    if ((gating && id < channelCount) || (dyn && (id < channelCount || id >= busStrip))) {
        auto& key = gating ? p.gateKey : p.dynKey;
        auto name = path.substr(gating ? 5 : 4);
        if (name == "attack") return stepped(key.attack,0,120,arg,query);
        if (name == "hold") return stepped(key.hold,0,100,arg,query);
        if (name == "release") return stepped(key.release,0,100,arg,query);
        if (name == "keysrc" && id < matrixStrip) return whole(key.source,matrixStrip,arg,query);
        if (name == "filter/on") return flag(key.filter,arg,query);
        if (name == "filter/type") return whole(key.filterType,8,arg,query);
        if (name == "filter/f") return stepped(key.frequency,0,200,arg,query);
        if (gating) {
            if (name == "mode") return whole(p.gateMode,4,arg,query);
            if (name == "range") return stepped(p.range,3,60,arg,query);
        } else {
            if (name == "mix") return stepped(p.wetSteps,0,20,arg,query);
            if (name == "auto") return flag(p.autoTime,arg,query);
            if (name == "mode") return flag(p.expand,arg,query);
            if (name == "det") return flag(p.rms,arg,query);
            if (name == "env") return flag(p.logarithmic,arg,query);
            if (name == "ratio") return whole(p.ratio,11,arg,query);
            if (name == "knee") return stepped(p.knee,0,5,arg,query);
            if (name == "mgain") return stepped(p.makeup,0,48,arg,query);
            if (name == "on") return flag(p.compressor,arg,query);
            if (name == "pos") return flag(p.dynamicsPost,arg,query);
            if (name == "thr") return halfDb(p.compThreshold,-600,0,arg,query);
        }
    }
    if (id<channelCount || id>=busStrip) {
        if (path=="insert/sel") {
            int slot=p.insert;
            if (!whole(slot,maxInsertSlot,arg,query)) return false;
            if (!query) m.assignInsert(id,slot);
            return true;
        }
        if (path=="insert/on") return flag(p.insertOn,arg,query);
        if (path=="insert/pos") return flag(p.insertPost,arg,query);
    }
    if (path=="grp/mute" && id<dcaStrip) {
        int mask=int(p.muteMask);
        if (!whole(mask,63,arg,query)) return false;
        p.muteMask=unsigned(mask);
        return true;
    }
    if (id < dcaStrip) {
        if (path.size()==9 && path.substr(0,3)=="eq/" && path.substr(4)=="/type" &&
            path[3]>='1' && path[3]<=(id<busStrip ? '4' : '6')) {
            int k = path[3]-'1';
            return whole(p.bands[k].type,id >= matrixStrip && (k == 0 || k == 5) ? 13 : 5,arg,query);
        }
        if (path=="eq/on") return flag(p.eq,arg,query);
        if (path.size()==6 && path.substr(0,3)=="eq/" && path[4]=='/' &&
            path[3]>='1' && path[3]<=(id<busStrip ? '4' : '6')) {
            auto& band=p.bands[path[3]-'1'];
            if (path[5]=='g') return stepped(band.gain,-60,60,arg,query);
            if (path[5]=='f') return stepped(band.frequency,0,200,arg,query);
            if (path[5]=='q') return stepped(band.width,0,71,arg,query);
        }
    }
    if (path == "config/source" && id < fxStrip) return whole(m.sourceSlot[id], matrixStrip, arg, query);
    if (path == "grp/dca" && id < dcaStrip) {
        int mask = int(ch.dcaMask);
        if (!whole(mask, 255, arg, query)) return false;
        ch.dcaMask = unsigned(mask);
        return true;
    }
    if (path.substr(0, 4) != "mix/") return false;
    path.remove_prefix(4);
    if (path == "on") return flag(m.level(id).on, arg, query);
    if (path == "fader") return faderValue(m.level(id).fader, arg, query);
    if (id == stereoStrip && path == "pan") return panValue(ch.pan,arg,query);
    if (id < matrixStrip) {
        if (path == "st") return flag(ch.mainLR, arg, query);
        if (path == "mono") return flag(ch.mono, arg, query);
        if (path == "mlevel") return faderValue(ch.monoLevel, arg, query);
        if (path == "pan") {
            int position = m.sidePan(id);
            if (!panValue(position, arg, query)) return false;
            if (!query) m.setSidePan(id, position);
            return true;
        }
    }
    int send = numbered(path, "", sendCount(id));
    if (send < 0) return false;
    if (path == "panFollow" && !(send % 2))
        return flag(m.send(id,send).panFollow, arg, query);
    if (path == "type" && !(send % 2)) {
        int type = int(ch.taps[send / 2]);
        if (!whole(type, int(id < busStrip ? Tap::subgroup : Tap::postFader), arg, query)) return false;
        ch.taps[send / 2] = Tap(type);
        return true;
    }
    if (path == "pan" && !(send % 2)) {
        int position = m.sidePan(id,send);
        if (!panValue(position,arg,query)) return false;
        if (!query) m.setSidePan(id,position,send);
        return true;
    }
    auto& level = m.send(id, send).level;
    if (path == "on") return flag(level.on, arg, query);
    return path == "level" && faderValue(level.fader, arg, query);
}
}

namespace {
using Packets = std::map<std::string,std::string,std::less<>>;

std::string nodePacket(const std::string& line) {
    std::string out;
    append(out,"node"); append(out,",s"); append(out,line+"\n");
    return out;
}

void indexLines(Packets& packets, const std::string& lines, const std::string& prefix) {
    std::istringstream input(lines);
    std::string line;
    while (std::getline(input,line)) {
        if (line.empty()) continue;
        auto full = prefix + line;
        packets.emplace(full.substr(0,full.find(' ')),nodePacket(full));
    }
}

bool sameSetup(const x32::ConsoleSetup& a,const x32::ConsoleSetup& b) {
    auto fields=[](const auto& s) {
        return std::tie(s.preferences,s.linkPreferences,s.display,s.protocol,s.midiPort,s.midiOptions,
                        s.remote,s.clockSource,s.busPreset,s.clockOffsetMinutes,s.dhcp,s.addresses,
                        s.extraPreferences,s.midiControls,s.preampOptions,s.clockSeconds,
                        s.dp48.scope,s.dp48.port,s.dp48.names,s.dp48.assign,s.dp48.link);
    };
    return fields(a)==fields(b) && std::equal(a.strips.begin(),a.strips.end(),b.strips.begin(),
        [](const auto& l,const auto& r){ return l.icon==r.icon && l.color==r.color && l.name==r.name; });
}

bool samePeer(const sockaddr_in& a,const sockaddr_in& b) {
    return a.sin_addr.s_addr==b.sin_addr.s_addr && a.sin_port==b.sin_port;
}

std::string scalar(std::string_view path,std::string_view type,uint32_t value) {
    std::string packet;
    append(packet,path); append(packet,type);
    auto net=htonl(value);
    packet.append(reinterpret_cast<const char*>(&net),4);
    return packet;
}

bool takeInt(std::string_view& body,int& n) {
    if (body.size()<4) return false;
    uint32_t bits;
    std::memcpy(&bits,body.data(),4);
    n=static_cast<int32_t>(ntohl(bits));
    body.remove_prefix(4);
    return true;
}
std::string stringValue(std::string_view path,std::string_view value) {
    std::string reply;
    append(reply,path); append(reply,",s"); append(reply,value);
    return reply;
}
bool validLabel(std::string_view s,size_t limit) {
    return s.size()<=limit && s.find_first_of("\r\n")==s.npos;
}
std::string sceneCommand(x32::ConsoleControl& control,x32::Mixer& mix,std::string_view path,
                         std::string_view tags,std::string_view body,bool& changed) {
    std::string_view kind,name,note;
    int row;
    if (!takeString(body,kind) || (kind!="scene" && kind!="snippet") || !takeInt(body,row)) return {};
    // Some Edit 4.4 commands append an integer after the scene arguments.
    auto validEnd=[&](bool padded) {
        int extra=0;
        return (!padded || (takeInt(body,extra) && extra==0)) && body.empty();
    };
    bool ok=false;
    if (kind=="snippet" && row>=0 && row<100) {
        if (path=="/load" && tags==",si" && body.empty()) ok=control.loadSnippet(row,mix);
        if (path=="/save" && tags==",sis" && takeString(body,name) && body.empty() && validLabel(name,32)) {
            const auto& snippets=control.scenes().snippets;
            auto saved=snippets.find(row);
            auto item=saved==snippets.end() ? x32::Snippet{} : saved->second;
            item.name=std::string(name);
            x32::captureSnippet(item,mix,control.consoleSetup());
            control.setSnippet(row,std::move(item));
            ok=true;
        }
    } else if (kind=="scene" && row>=0 && row<100) {
        if (path=="/load" && (tags==",si" || tags==",siii")) {
            // Edit 4.4 appends two zero fields to the scene load command.
            int a=0,b=0;
            if (tags==",siii" && (!takeInt(body,a) || !takeInt(body,b) || a || b)) return {};
            if (body.empty()) ok=control.goScene(row,mix);
        } else if ((path=="/save" || path=="/rename") && (tags==",sis" || tags==",siss" || tags==",sissi")) {
            if (!takeString(body,name) || (tags!=",sis" && !takeString(body,note)) ||
                !validEnd(tags==",sissi") || !validLabel(name,32) || !validLabel(note,64)) return {};
            auto notes=tags==",sis" ? control.scenes().slots[row].notes : std::string(note);
            if (path=="/save") {
                control.storeScene(row,std::string(name),std::move(notes),mix);
                ok=true;
            } else ok=control.renameScene(row,std::string(name),std::move(notes));
        } else if (path=="/delete" && (tags==",si" || tags==",sii") && validEnd(tags==",sii")) ok=control.deleteScene(row);
        else if (path=="/copy" && (tags==",sii" || tags==",siii")) {
            int dest;
            if (takeInt(body,dest) && validEnd(tags==",siii") && dest>=0 && dest<100) ok=control.copyScene(row,dest);
        }
    }
    changed|=ok;
    std::string reply;
    append(reply,path); append(reply,",si"); append(reply,kind);
    uint32_t status=htonl(ok);
    reply.append(reinterpret_cast<const char*>(&status),4);
    return reply;
}
std::string showParameter(x32::ConsoleControl& control,x32::Mixer& mix,std::string_view path,
                          std::string_view tags,std::string_view body,bool query,bool& changed) {
    int value=0;
    std::string_view label;
    if (!query) {
        if (tags==",i") { if (!takeInt(body,value)) return {}; }
        else if (tags==",s") { if (!takeString(body,label)) return {}; }
        else return {};
        if (!body.empty()) return {};
    }
    if (path=="/-action/goscene" || path=="/-show/prepos/current") {
        if (!query) {
            if (tags!=",i" || value<0 || value>=100) return {};
            if (path=="/-action/goscene") {
                if (!control.goScene(value,mix)) return {};
            } else control.selectScene(value);
            changed=true;
        } else if (path=="/-action/goscene") return {};
        return scalar(path,",i",path=="/-action/goscene" ? value : control.sceneSelection());
    }
    constexpr std::string_view prefix="/-show/showfile/";
    if (path.substr(0,prefix.size())!=prefix) return {};
    auto key=path.substr(prefix.size());
    const auto& show=control.scenes();
    if (key=="show/name") {
        if (!query) {
            if (tags!=",s" || !validLabel(label,64)) return {};
            control.setShowName(std::string(label));
        }
        changed|=!query;
        return stringValue(path,show.name);
    }
    constexpr std::string_view fields[]={"show/inputs","show/mxsends","show/mxbuses","show/console",
        "show/chan16","show/chan32","show/return","show/buses","show/lrmtxdca","show/effects"};
    for (int i=0;i<int(std::size(fields));++i) if (key==fields[i]) {
        if (!query && (tags!=",i" || !control.setShowMask(i,value))) return {};
        changed|=!query;
        return scalar(path,",i",i<4 ? show.parameters[i] : show.channels[i-4]);
    }
    auto slotField=[&](std::string_view prefix,int limit) {
        const auto n=prefix.size();
        if (key.substr(0,n)!=prefix || key.size()<=n+4 || key[n+3]!='/' ||
            key.substr(n,3).find_first_not_of("0123456789")!=key.npos) return -1;
        int index=(key[n]-'0')*100+(key[n+1]-'0')*10+key[n+2]-'0';
        return index<limit ? index : -1;
    };
    if (auto row=slotField("cue/",x32::Show::cueCount); row>=0) {
        auto item=show.cue(row).value_or(x32::Cue{});
        auto field=key.substr(8);
        if (field=="name") {
            if (!query) {
                if (tags!=",s" || !validLabel(label,32)) return {};
                item.name=std::string(label);
            }
        } else {
            int* target=nullptr;
            int lo=0,hi=127,offset=0;
            if (field=="numb") { target=&item.number; hi=x32::Cue::maxNumber; }
            else if (field=="scene" || field=="bit") { target=field=="scene" ? &item.scene : &item.snippet; lo=-1; hi=99; }
            else if (field=="skip") { target=&item.skip; hi=1; }
            else if (field=="miditype") { target=&item.midi.type; hi=3; }
            else if (field=="midichan") { target=&item.midi.channel; lo=1; hi=16; offset=1; }
            else if (field=="midipara1") target=&item.midi.number;
            else if (field=="midipara2") target=&item.midi.value;
            else return {};
            if (query) return scalar(path,",i",*target+offset);
            if (tags!=",i" || value<lo || value>hi) return {};
            *target=value-offset;
        }
        if (!query) { control.setCue(row,item); changed=true; }
        return field=="name" ? stringValue(path,item.name) : scalar(path,",i",value);
    }
    if (auto row=slotField("snippet/",100); row>=0) {
        auto it=show.snippets.find(row);
        auto item=it==show.snippets.end() ? x32::Snippet{} : it->second;
        auto field=key.substr(12);
        if (field=="hasdata" && query) return scalar(path,",i",bool(item.file));
        if (field=="name") {
            if (!query) {
                if (tags!=",s" || !validLabel(label,32)) return {};
                item.name=std::string(label);
            }
        } else {
            constexpr std::string_view filters[]={"eventtyp","channels","auxbuses","maingrps"};
            auto filter=std::find(std::begin(filters),std::end(filters),field);
            if (filter==std::end(filters)) return {};
            auto& mask=item.scope[filter-std::begin(filters)];
            if (query) return scalar(path,",i",int32_t(mask));
            if (tags!=",i") return {};
            mask=uint32_t(value);
        }
        if (!query) { control.setSnippet(row,item); changed=true; }
        return field=="name" ? stringValue(path,item.name) : scalar(path,",i",value);
    }
    if (key.size()<11 || key.substr(0,7)!="scene/0" || key[9]!='/' ||
        key.substr(7,2).find_first_not_of("0123456789")!=key.npos) return {};
    int row=(key[7]-'0')*10+(key[8]-'0');
    auto suffix=key.substr(10);
    const auto& slot=show.slots[row];
    if (suffix=="safes") {
        if (!query && (tags!=",i" || value<0 || value>511)) return {};
        int wire=0,mask=0;
        for (int i=0;i<8;++i) {
            if (value & (256>>i)) mask|=1<<i;
            if (slot.safes & (1<<i)) wire|=256>>i;
        }
        if (!query) { control.setSceneSafes(row,mask); changed=true; wire=value & 510; }
        return scalar(path,",i",wire);
    }
    if (suffix=="hasdata" && query) return scalar(path,",i",bool(slot.mix));
    if (suffix!="name" && suffix!="notes") return {};
    if (!query) {
        if (tags!=",s" || !validLabel(label,suffix=="name" ? 32 : 64) ||
            !control.renameScene(row,suffix=="name" ? std::string(label) : slot.name,
                              suffix=="notes" ? std::string(label) : slot.notes)) return {};
        changed=true;
    }
    return stringValue(path,suffix=="name" ? slot.name : slot.notes);
}
}

struct Osc::State {
    Packets nodes, extra, show, library;
    Packets previousExtra, previousShow, previousLibrary;
    unsigned sentShowRevision=0, sentLibraryRevision=0;
    struct Dump {sockaddr_in peer; std::vector<std::string> packets; size_t sent=0;};
    std::vector<Dump> dumps;
    unsigned showRevision=0, libraryRevision=0;
    bool showReady=false, extraDirty=true, remoteDirty=true, observed=false;
    int selected=-1, source=-1, scene=-1, screen=-1, tab=-1;
    bool muteGroups=false, utility=false, geqOnFaders=false;
    // Mixer contains only values. Padding differences can only invalidate the cache.
    static_assert(std::is_trivially_copyable_v<x32::Mixer>);
    std::array<unsigned char,sizeof(x32::Mixer)> lastMix;
    x32::ConsoleSetup lastSetup;

    bool observe(const x32::Mixer& mix,const x32::ConsoleSetup& setup) {
        if (observed && !std::memcmp(lastMix.data(),&mix,sizeof(mix)) && sameSetup(lastSetup,setup)) return false;
        std::memcpy(lastMix.data(),&mix,sizeof(mix));
        lastSetup=setup;
        observed=true;
        nodes.clear();
        extraDirty=remoteDirty=true;
        return true;
    }
    void updateExtra(const x32::Mixer&,const x32::ConsoleSetup&,const x32::ConsoleControl*,int);
};

void Osc::State::updateExtra(const x32::Mixer& m,const x32::ConsoleSetup& setup,const x32::ConsoleControl* control,int requestedSource) {
    using namespace x32;
    const auto status = control ? control->remoteStatus() : ConsoleStatus{};
    const int strip=status.selected;
    const int row=control ? control->sceneSelection() : 0;
    const int page=status.locked ? -1 : status.page;
    const int pageTab=status.tab;
    const bool groups=status.muteGroups;
    const bool utils=status.utility;
    int wireSource=requestedSource<0 ? strip : requestedSource;
    if (requestedSource<0 && !m.rta.eqPre) wireSource+=98;
    bool newShow=!showReady || (control && showRevision!=control->sceneRevision());
    bool newLibrary=control && (library.empty() || libraryRevision!=control->libraryRevision());
    if (!extraDirty && !newShow && !newLibrary && source==wireSource && selected==strip &&
        scene==row && screen==page && tab==pageTab && muteGroups==groups && utility==utils && geqOnFaders==status.geqOnFaders) return;
    source=wireSource; selected=strip; scene=row; screen=page; tab=pageTab; muteGroups=groups; utility=utils; geqOnFaders=status.geqOnFaders;
    extraDirty=false;
    remoteDirty=true;
    extra.clear();
    auto integer=[&](const std::string& path,int value){ extra.emplace(path,scalar(path,",i",value)); };
    auto real=[&](const std::string& path,float value){
        uint32_t bits;
        std::memcpy(&bits,&value,4);
        extra.emplace(path,scalar(path,",f",bits));
    };
    auto stringPacket=[](const std::string& path,const std::string& value) {
        std::string packet;
        append(packet,path); append(packet,",s"); append(packet,value);
        return packet;
    };
    auto number=[](int value,int digits) {
        auto n=std::to_string(value);
        return std::string(digits-n.size(),'0')+n;
    };
    if (newShow) {
        static const Show emptyShow;
        show.clear();
        indexLines(show,showIndex(control ? control->scenes() : emptyShow),"/-show/showfile/");
        showRevision=control ? control->sceneRevision() : 0;
        showReady=true;
    }
    const auto& d=setup.dp48;
    integer("/config/dp48/scope",d.scope);
    integer("/config/dp48/aesAB",d.port);
    for (int i=0;i<d.groups;++i) {
        auto path="/config/dp48/grpname/"+number(i+1,2);
        extra.emplace(path,stringPacket(path,d.names[i]));
    }
    for (int i=0;i<d.lanes;++i) integer("/config/dp48/assign/"+number(i+1,2),d.assign[i]);
    for (int i=0;i<d.lanes/2;++i) integer("/config/dp48/link/"+number(i+1,2),d.link[i]);
    if (newLibrary) {
        library.clear();
        constexpr const char* bankNames[]={"ch","fx","r"};
        for (int bank=0;bank<3;++bank) for (int i=0;i<100;++i) {
            const auto& preset=control->library()[bank][i];
            auto base=std::string("/-libs/")+bankNames[bank]+"/"+number(i+1,3);
            library[base+"/pos"]=scalar(base+"/pos",",i",i+1);
            library[base+"/name"]=stringPacket(base+"/name",preset ? preset->name : "");
            for (auto item : {std::pair<const char*,int>{"hasdata",bool(preset)},
                       {"type",preset ? preset->type : 0},{"flags",preset ? preset->flags : 0}}) {
                auto path=base+"/"+item.first;
                library[path]=scalar(path,",i",item.second);
            }
        }
        libraryRevision=control->libraryRevision();
    }
    bool anySolo=false;
    for (int id=0;id<stripCount;++id) {
        std::string base;
        if (id<auxStrip) base="/ch/"+number(id+1,2);
        else if (id<fxStrip) base="/auxin/"+number(id-auxStrip+1,2);
        else if (id<busStrip) base="/fxrtn/"+number(id-fxStrip+1,2);
        else if (id<matrixStrip) base="/bus/"+number(id-busStrip+1,2);
        else if (id<stereoStrip) base="/mtx/"+number(id-matrixStrip+1,2);
        else if (id<dcaStrip) base=id==stereoStrip ? "/main/st" : "/main/m";
        else base="/dca/"+std::to_string(id-dcaStrip+1);
        auto name=base+"/config/name";
        extra[name]=stringPacket(name,setup.strips[id].name);
        integer(base+"/config/color",setup.strips[id].color);
        integer("/-stat/solosw/"+number(id+1,2),m.channel(id).solo);
        anySolo|=m.channel(id).solo;
    }
    integer("/-stat/solo",anySolo || m.keySoloStrip>=0);
    integer("/-stat/keysolo",m.keySoloStrip>=0);
    integer("/-stat/selidx",selected);
    integer("/-stat/rtasource",source);
    integer("/-stat/xcardtype",2);
    integer("/-prefs/card/USBmode",m.cardMode);
    integer("/-prefs/clocksource",setup.clockSource);
    integer("/-prefs/rta/options",m.rta.options());
    // Edit subscriptions include fields for external devices absent from the Rack.
    for (auto path : {"/-stat/urec/state","/-stat/urec/rtime","/-stat/urec/etime","/-stat/tape/state",
                      "/-stat/tape/etime","/-stat/tape/rtime","/-stat/usbmounted","/-usb/dir/dirpos",
                      "/-usb/dir/maxpos","/-prefs/hardmute","/-prefs/dcamute",
                      "/-prefs/invertmutes","/-prefs/clockmode"}) integer(path,0);
    for (auto path : {"/-stat/aes50/A","/-stat/aes50/B","/-usb/title","/-usb/path"}) extra[path]=stringPacket(path,"");
    integer("/-stat/xcardsync",1);
    // Both AES50 ports lack Audio and Aux (bits 0-3). Bit 4 indicates clock lock.
    constexpr int aes50Disconnected = 0x0f;
    constexpr int clockLocked = 1 << 4;
    integer("/-stat/aes50/state", aes50Disconnected | (setup.clockSource == 0 ? clockLocked : 0));
    integer("/-prefs/show_control",1);
    integer("/-prefs/rta/det",m.rta.peakDetector);
    real("/-prefs/rta/decay",float(m.rta.decay)/m.rta.maxDecay);
    integer("/-prefs/rta/peakhold",m.rta.peakHold);
    integer("/-show/prepos/current",row);
    integer("/-stat/talk/A",m.talkActive);
    integer("/-stat/talk/B",m.talkActiveB);
    integer("/-stat/osc/on",m.oscillator.enabled);
    for (int i=0;i<2;++i) {
        std::string base=i ? "/config/talk/B/" : "/config/talk/A/";
        real(base+"level",m.talkTrim[i].normalized());
        integer(base+"dim",m.talkDim[i]);
        integer(base+"latch",m.talkLatch[i]);
        const auto& dest=i ? m.talkDestB : m.talkDest;
        int mask=0;
        for (size_t j=0;j<dest.size();++j) if (dest[j]) mask|=1<<j;
        integer(base+"destmap",mask);
    }
    real("/config/solo/level",m.monitorGain.normalized());
    real("/config/solo/sourcetrim",std::clamp((m.sourceTrimHalfDb+36)/72.f,0.f,1.f));
    real("/config/solo/dimatt",(m.dimDb+40)/40.f);
    real("/config/solo/delaytime",(m.monitorDelay.tenths-3)/4997.f);
    integer("/config/solo/source",m.monitorSource);
    integer("/config/solo/dimpfl",m.dimPfl);
    integer("/config/solo/dim",m.monitorDim);
    integer("/config/solo/mono",m.monitorMono);
    integer("/config/solo/mute",m.monitorMute);
    integer("/config/solo/delay",m.monitorDelay.on);
    constexpr const char* solo[]={"exclusive","followsel","followsolo","chmode","busmode","dcamode","masterctrl"};
    for (int i=0;i<soloOptionCount;++i) integer(std::string("/config/solo/")+solo[i],m.soloOptions[i]);
    real("/config/osc/level",m.oscillator.level.normalized());
    real("/config/osc/f1",m.oscillator.frequency[0]/120.f);
    real("/config/osc/f2",m.oscillator.frequency[1]/120.f);
    integer("/config/osc/fsel",m.oscillator.alternate);
    integer("/config/osc/type",m.oscillator.type);
    integer("/config/osc/dest",m.oscillator.destination);
    constexpr const char* links[]={"/config/linkcfg/hadly","/config/linkcfg/eq","/config/linkcfg/dyn",
                                   "/config/linkcfg/fdrmute","/config/mono/link"};
    for (int i=0;i<5;++i) integer(links[i],(setup.linkPreferences>>i)&1);
    for (int i=0;i<int(std::size(preferenceNames));++i)
        integer("/-prefs/"+std::string(preferenceNames[i]),(setup.preferences>>i)&1);
    integer("/-prefs/lampon",m.lampOn);
    real("/-prefs/lamp",m.lampBrightness/100.f);
    real("/-prefs/ledbright",setup.display[0]/100.f);
    real("/-prefs/bright",setup.display[1]/100.f);
    real("/-prefs/lcdcont",setup.display[2]/100.f);
    integer("/-prefs/remote/enable",setup.remote);
    integer("/-prefs/remote/protocol",setup.protocol);
    integer("/-prefs/remote/port",setup.midiPort);
    integer("/-prefs/remote/ioenable",setup.midiIoEnable());
    integer("/-prefs/haflags",setup.haFlags());
    integer("/-prefs/show_control",(setup.extraPreferences>>4)&3);
    integer("/-prefs/rec_control",(setup.extraPreferences>>6)&1);
    constexpr const char* additional[]={"clockmode","hardmute","dcamute","invertmutes"};
    for (int i=0;i<int(std::size(additional));++i)
        integer("/-prefs/"+std::string(additional[i]),(setup.extraPreferences>>i)&1);
    integer("/-prefs/ip/dhcp",setup.dhcp);
    constexpr const char* network[]={"addr","mask","gateway"};
    for (int i=0;i<3;++i) for (int k=0;k<4;++k)
        integer(std::string("/-prefs/ip/")+network[i]+"/"+std::to_string(k),setup.addresses[i][k]);
    constexpr int screens[]={0,1,2,4,5,3,6,8,0,0,7};
    const int active=page<0 ? 10 : screens[page];
    integer("/-stat/lock",active==10);
    integer("/-stat/screen/screen",active);
    integer("/-stat/screen/mutegrp",groups);
    integer("/-stat/screen/utils",utils);
    integer("/-stat/geqonfdr",geqOnFaders);
    constexpr const char* pages[]={"CHAN","METER","ROUTE","SETUP","LIB","FX","MON","USB","SCENE"};
    if (active<9) integer(std::string("/-stat/screen/")+pages[active]+"/page",pageTab);
}

Osc::Osc() : state(std::make_unique<State>()) {}

void Osc::syncCable(HWND receiver, UINT message, x32::ConsoleControl& console, ULONGLONG now, unsigned short port) {
    const auto status = console.remoteStatus();
    if (!status.ethernetConnected || !status.powered || !status.ready) {
        if (socketHandle != INVALID_SOCKET) close();
        retryAt = nextNetworkCheck = 0;
        return;
    }
    auto& setup = console.consoleSetup();
    constexpr ULONGLONG interfaceCheckMs = 5000;
    if (now >= nextNetworkCheck) {
        setup.refreshNetwork();
        nextNetworkCheck = now + interfaceCheckMs;
    }
    updateRoute(setup.networkRoute());
    if (!route->ip) {
        if (socketHandle != INVALID_SOCKET) close();
    } else if (socketHandle == INVALID_SOCKET && now >= retryAt) {
        retryAt = open(receiver, message, &console, port) ? 0 : now + 1000;
    }
}

bool Osc::open(HWND receiver, UINT message, x32::ConsoleControl* console, unsigned short port) {
    control=console;
    if (socketHandle != INVALID_SOCKET) return true;
    wchar_t tracePath[MAX_PATH]{};
    auto length = GetEnvironmentVariableW(L"X32_OSC_TRACE", tracePath, MAX_PATH);
    if (length && length < MAX_PATH && !trace.is_open())
        trace.open(std::filesystem::path(tracePath), std::ios::app);
    WSADATA data{};
    initialized = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    if (!initialized) return false;
    socketHandle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socketHandle == INVALID_SOCKET) {
        close();
        return false;
    }
    int bufferSize=256*1024;
    setsockopt(socketHandle,SOL_SOCKET,SO_RCVBUF,reinterpret_cast<const char*>(&bufferSize),sizeof(bufferSize));
#ifdef _WIN32
    // Reserve the port across wildcard and interface-specific listeners.
    const BOOL exclusive = TRUE;
    if (setsockopt(socketHandle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0) {
        close();
        return false;
    }
#endif
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    local.sin_addr.s_addr = htonl(route ? INADDR_ANY : INADDR_LOOPBACK);
    if ((!route || packetInfo.enablePacketInfo(socketHandle)) &&
        bind(socketHandle, reinterpret_cast<sockaddr*>(&local), sizeof(local)) == 0 &&
        WSAAsyncSelect(socketHandle, receiver, message, FD_READ) == 0) return true;
    close();
    return false;
}

bool Osc::hasRemoteClient(ULONGLONG now) const {
    const auto active = [now](const auto& client) { return client.expires > now; };
    return std::any_of(remotes.begin(), remotes.end(), active) ||
           std::any_of(subscriptions.begin(), subscriptions.end(), active);
}

unsigned short Osc::port() const {
    sockaddr_in local{};
    SocketLength size=sizeof(local);
    return getsockname(socketHandle,reinterpret_cast<sockaddr*>(&local),&size)==0 ? ntohs(local.sin_port) : 0;
}

void Osc::updateRoute(const x32::NetworkRoute& next) {
    if (route && *route != next) {
        resetClients();
        retryAt = 0;
    }
    route = next;
}

void Osc::resetClients() {
    *state=State{};
    rtaSource=-1;
    subscriptions.clear();
    remotes.clear();
    remoteValues.clear();
    nextChanges = 0;
}

void Osc::close() {
    resetClients();
    route.reset();
    if (socketHandle != INVALID_SOCKET) closesocket(socketHandle);
    socketHandle = INVALID_SOCKET;
    if (initialized) WSACleanup();
    initialized = false;
}

Osc::~Osc() {
    close();
}

std::string oscReply(std::string_view packet, x32::Mixer& mixer, bool& changed, x32::ConsoleSetup* setup,
                     const char* networkAddress) {
    auto original=packet;
    std::string_view address, tags;
    if (!takeString(packet, address)) return {};
    if (!packet.empty() && !takeString(packet, tags)) return {};
    if ((address=="/node" || address=="/") && tags==",s") {
        std::string_view command;
        if (!takeString(packet,command) || !packet.empty()) return {};
        if (!command.empty() && command.front()=='/') command.remove_prefix(1);
        if (address=="/") {
            auto last=command.find_last_not_of(" \t\r\n");
            command=command.substr(0,last+1);
            auto space=command.find_first_of(" \t");
            auto start=command.find_first_not_of(" \t",space);
            if (start==command.npos || command.find_first_of("\r\n")!=command.npos) return {};
            auto path=command.substr(0,space), args=command.substr(start);
            if (path.substr(0,3)=="fx/") {
                if (effectNode(mixer,command,true,changed).empty()) return {};
            } else if (!extraNodeArgs(path,mixer,setup).empty()) {
                if (path.substr(0,11)=="config/dp48") {
                    if (!setup) return {};
                    auto next=setup->dp48;
                    std::istringstream input{std::string(args)};
                    if (path=="config/dp48/grpname") {
                        for (auto& name:next.names)
                            if (!(input>>std::quoted(name)) || !validLabel(name,next.nameLength)) return {};
                    } else if (path=="config/dp48/assign") {
                        for (int& v:next.assign) if (!(input>>v) || v<0 || v>next.groups) return {};
                    } else if (path=="config/dp48/link") {
                        for (int& v:next.link) if (!(input>>v) || v<0 || v>1) return {};
                    } else {
                        std::string mask,port;
                        int broadcast;
                        if (!(input>>mask>>broadcast>>port) || mask.size()!=5 || mask[0]!='%' ||
                            mask.find_first_not_of("01",1)!=mask.npos || (port!="A" && port!="B" && port!="AESA" && port!="AESB") ||
                            broadcast<0 || broadcast>1) return {};
                        next.setScope(int(std::bitset<4>(mask.substr(1)).to_ulong()));
                        next.port=port=="B" || port=="AESB";
                    }
                    if (!(input>>std::ws).eof()) return {};
                    setup->dp48=std::move(next);
                    changed=true;
                } else if (!writeExtraNode(path,args,mixer,changed)) return {};
            } else {
                if (!setup || !x32::writeMixNode(std::string(path),std::string(args),mixer,*setup)) return {};
                changed=true;
            }
            return std::string(original);
        }
        if (command.substr(0,3)=="fx/") return effectNode(mixer,command,false,changed);
        if (command.empty() || command.size()>96 || command.find_first_of(" \t\r\n")!=command.npos) return {};
        auto args = extraNodeArgs(command,mixer,setup);
        static const x32::ConsoleSetup defaults;
        auto line = args.empty() ? x32::readMixNode(std::string(command),mixer,
                        setup ? *setup : defaults) : "/"+std::string(command)+" "+args+"\n";
        if (line.empty()) return {};
        std::string reply;
        append(reply,"node");
        append(reply,",s");
        append(reply,line);
        return reply;
    }
    bool query = (tags.empty() || tags == ",") && packet.empty();
    if (query && address.substr(0,4)=="/ch/") {
        auto key=address;
        if (numbered(key,"/ch/",32)>=x32::Automix::inputs) {
            if (key=="automix/group") return scalar(address,",i",0);
            if (key=="automix/weight") return scalar(address,",f",0x3f000000); // 0 dB.
        }
    }
    if (address.substr(0,13)=="/config/dp48/") {
        if (!setup && !query) return {};
        x32::Dp48Config empty;
        auto& d=setup ? setup->dp48 : empty;
        auto key=address.substr(13);
        int group=indexedField(key,"grpname/",2,"");
        if (group>=1 && group<=d.groups) {
            auto& name=d.names[group-1];
            if (!query) {
                std::string_view value;
                if (tags!=",s" || !takeString(packet,value) || !packet.empty() || !validLabel(value,d.nameLength)) return {};
                name=value;
                changed=true;
            }
            return stringValue(address,name);
        }
        int lane=indexedField(key,"assign/",2,""), pair=indexedField(key,"link/",2,"");
        int broadcast=0, maximum=1;
        int* field=nullptr;
        if (key=="scope") {field=&d.scope;maximum=15;}
        else if (key=="broadcast") field=&broadcast;
        else if (key=="aesAB") field=&d.port;
        else if (lane>=1 && lane<=d.lanes) {field=&d.assign[lane-1];maximum=d.groups;}
        else if (pair>=1 && pair<=d.lanes/2) field=&d.link[pair-1];
        if (!field) return {};
        if (!query) {
            int value;
            if (tags!=",i" || !takeInt(packet,value) || !packet.empty() || value<0 || value>maximum) return {};
            if (field==&d.scope) d.setScope(value);
            else if (field!=&broadcast) *field=value;
            changed|=field!=&broadcast;
        }
        return scalar(address,",i",*field);
    }
    constexpr std::string_view userControl="/config/userctrl/";
    if (query && address.substr(0,userControl.size())==userControl && address.size()>userControl.size()) {
        char bank=address[userControl.size()];
        auto key=address.substr(userControl.size()+1);
        if (bank>='A' && bank<='C') {
            if (key=="/color") return scalar(address,",i",0);
            for (auto assignment:{"/enc/1","/enc/2","/enc/3","/enc/4","/btn/5","/btn/6",
                                  "/btn/7","/btn/8","/btn/9","/btn/10","/btn/11","/btn/12"})
                if (key==assignment) return stringValue(address,"-");
        }
    }
    if (query && address.substr(0,7)=="/-urec/") {
        // The modeled X-USB card has no X-LIVE recorder, sessions or markers.
        auto entry=address.substr(7);
        int marker=indexedField(entry,"marker/",3,"/time");
        if (marker>=1 && marker<=100) return scalar(address,",i",0);
        int session=indexedField(entry,"session/",3,"/name");
        if (session>=1 && session<=100) return stringValue(address,"");
        for (auto key:{"markermax","markerpos","sessionmax","sessionpos","sessionlen","sessionoffs",
                       "sessionspan","tracks","batterystate","sd1state","sd2state","errorcode","srate"})
            if (entry==key) return scalar(address,",i",0);
        if (entry=="sd1info" || entry=="sd2info" || entry=="errormessage") return stringValue(address,"");
    }
    constexpr std::string_view usbDir="/-usb/dir/";
    if (query && address.substr(0,usbDir.size())==usbDir) {
        auto entry=address.substr(usbDir.size());
        if (entry.size()==8 && threeDigitIndex(entry.substr(0,3))>0 &&
            (entry.substr(3)=="/name" || entry.substr(3)=="/type"))
            return stringValue(address,"");
    }
    if (setup && (query || tags==",s") && address.size()>12 && address.substr(address.size()-12)=="/config/name") {
        auto suffix=address;
        int id=stripAddress(suffix);
        if (id<0 || suffix!="config/name") return {};
        auto& name=setup->strips[id].name;
        if (!query) {
            std::string_view value;
            if (!takeString(packet,value) || !packet.empty() || !validLabel(value,12)) return {};
            name=value;
            changed=true;
        }
        return stringValue(address,name);
    }
    if (address.size()==9 && address.substr(0,4)=="/fx/" && address[4]>='1' &&
        address[4]<='8' && address.substr(5)=="/par")
        return effectBlock(address,tags,packet,mixer.effects[address[4]-'1'],query,changed);
    std::string reply;
    append(reply, address);
    // Report the console protocol version separately from the application version.
    constexpr const char* firmware = "4.06";
    constexpr const char* networkName = "X32 V-Rack";
    if (address=="/-prefs/name" && query) return stringValue(address,networkName);
    if (address == "/xinfo" && query) {
        for (auto field : {",ssss", networkAddress, networkName, "X32RACK", firmware})
            append(reply, field);
    } else if (address == "/info" && query) {
        for (auto field : {",ssss", "V2.05", "osc-server", "X32RACK", firmware})
            append(reply, field);
    } else if (address == "/status" && query) {
        for (auto field : {",sss", "active", networkAddress, networkName})
            append(reply, field);
    } else {
        Argument arg{tags, 0};
        if (!query) {
            if (packet.size() != 4) return {};
            std::memcpy(&arg.bits, packet.data(), 4);
            arg.bits = ntohl(arg.bits);
        }
        if (!mixParameter(mixer, address, arg, query, setup, true)) return {};
        changed |= !query;
        append(reply, arg.type);
        auto net = htonl(arg.bits);
        reply.append(reinterpret_cast<const char*>(&net), 4);
    }
    return reply;
}

std::string Osc::request(std::string_view packet,x32::Mixer& mixer,x32::ConsoleSetup& setup,
                         const sockaddr_in& peer,bool& changed) {
    auto body=packet;
    std::string_view address,tags;
    if (!takeString(body,address) || (!body.empty() && !takeString(body,tags))) return {};
    bool query=(tags.empty() || tags==",") && body.empty();
    if (query && (address=="/xinfo" || address=="/status")) {
        in_addr local{};
        local.s_addr = htonl(route ? route->ip : INADDR_LOOPBACK);
        char ip[INET_ADDRSTRLEN]{};
        if (!inet_ntop(AF_INET, &local, ip, sizeof(ip))) return {};
        return oscReply(packet, mixer, changed, &setup, ip);
    }
    if (control && address=="/-stat/selidx" && !query) {
        int id;
        if (tags!=",i" || !takeInt(body,id) || !body.empty() || id<0 || id>=x32::stripCount) return {};
        control->select(id,mixer);
        changed=true;
        return scalar(address,",i",id);
    }
    constexpr std::string_view solos="/-stat/solosw/";
    if (!query && address.size()==solos.size()+2 && address.substr(0,solos.size())==solos) {
        auto digits=address.substr(solos.size());
        int id=0,on;
        auto parsed=std::from_chars(digits.data(),digits.data()+2,id);
        if (parsed.ec!=std::errc{} || parsed.ptr!=digits.data()+2 || id<1 || id>x32::stripCount ||
            tags!=",i" || !takeInt(body,on) || !body.empty() || (on!=0 && on!=1)) return {};
        mixer.setSolo(id-1,on!=0);
        if (control && on && mixer.soloOptions[x32::selectFollowsSolo]) control->select(id-1,mixer,false);
        changed=true;
        return scalar(address,",i",on);
    }
    if (control && (address=="/-action/undopt" || address=="/-action/doundo")) {
        int value;
        if (tags!=",i" || !takeInt(body,value) || !body.empty() || value!=1) return {};
        if (address=="/-action/undopt") control->rememberSceneMix(control->sceneSelection(),mixer);
        else if (!control->undoScene(0,mixer)) return {};
        changed=true;
        return scalar(address,",i",value);
    }
    if (control && (address=="/load" || address=="/save" || address=="/copy" ||
                 address=="/rename" || address=="/delete"))
        return sceneCommand(*control,mixer,address,tags,body,changed);
    if (control && (address.substr(0,7)=="/-show/" || address=="/-action/goscene"))
        return showParameter(*control,mixer,address,tags,body,query,changed);
    if (address=="/-action/setrtasrc" && tags==",i" && body.size()==4) {
        uint32_t bits;
        std::memcpy(&bits,body.data(),4);
        int src=static_cast<int>(ntohl(bits));
        if ((src>=0 && src<=x32::dcaStrip) || (src>=98 && src<=98+x32::dcaStrip)) {
            rtaSource=src;
            return scalar(address,",i",src);
        }
        return {};
    }
    if ((address=="/node" && tags==",s") || (address=="/showdump" && query)) {
        state->observe(mixer,setup);
        if (address=="/showdump") {
            state->updateExtra(mixer,setup,control,rtaSource);
            auto it=std::find_if(state->dumps.begin(),state->dumps.end(),[&](const auto& d){return samePeer(d.peer,peer);});
            if (it==state->dumps.end()) {
                if (state->dumps.size()>=128) return {};
                state->dumps.push_back({peer});
                it=std::prev(state->dumps.end());
            }
            it->packets.clear(); it->sent=0;
            const auto header=state->show.find("/-show/showfile/show");
            it->packets.push_back(header->second);
            for (const auto& entry:state->show) if (entry.first!=header->first) it->packets.push_back(entry.second);
            flushUpdates();
            return {};
        }
        std::string_view command;
        if (!takeString(body,command) || !body.empty()) return {};
        if (!command.empty() && command.front()=='/') command.remove_prefix(1);
        if (command.empty() || command.size()>96 || command.find_first_of(" \t\r\n")!=command.npos) return {};
        std::string path="/"+std::string(command);
        if (control && command.substr(0,6)=="-libs/") {
            constexpr std::string_view banks[]={"-libs/ch/","-libs/fx/","-libs/r/"};
            for (int bank=0;bank<3;++bank) {
                int slot=indexedField(command,banks[bank],3,"");
                if (slot>=1 && slot<=100)
                    return nodePacket(path+" "+x32::presetSlotFields(control->library()[bank][slot-1].get(),slot-1));
            }
        }
        if (command.substr(0,6)=="-show/") {
            state->updateExtra(mixer,setup,control,rtaSource);
            auto it=state->show.find(path);
            if (it!=state->show.end()) return it->second;
            // Direct reads include empty slots; /showdump only transmits occupied ones.
            static const auto emptySlots=[] {
                Packets slots;
                indexLines(slots,x32::showIndex(x32::Show{},true),"/-show/");
                return slots;
            }();
            auto empty=emptySlots.find(path);
            return empty==emptySlots.end() ? std::string{} : empty->second;
        }
        auto args=extraNodeArgs(command,mixer,&setup);
        if (!args.empty()) return nodePacket(path+" "+args);
        if (command.substr(0,3)=="fx/") return effectNode(mixer,command,false,changed);
        if (state->nodes.empty()) indexLines(state->nodes,x32::mixNodeLines(mixer,setup),"");
        auto it=state->nodes.find(path);
        return it==state->nodes.end() ? std::string{} : it->second;
    }
    bool writing=!query && (tags==",i" || tags==",f" || tags==",s" || address.substr(0,4)=="/fx/");
    if (writing) state->observe(mixer,setup);
    bool wrote=false;
    auto reply=oscReply(packet,mixer,wrote,&setup);
    if (wrote) changed|=state->observe(mixer,setup);
    if (!query || !reply.empty() || address=="/xremote") return reply;
    state->observe(mixer,setup);
    state->updateExtra(mixer,setup,control,rtaSource);
    for (auto list:{&state->extra,&state->library}) {
        auto it=list->find(address);
        if (it!=list->end()) return it->second;
    }
    return {};
}

bool Osc::UpdateOrder::operator()(const std::string& a,const std::string& b) const {
    // Apply link configuration and FX type before dependent controls.
    auto priority=[](std::string_view path) {
        return path=="/-show/showfile/show" || path.substr(0,8)=="/config/" ||
               (path.size()==10 && path.substr(0,4)=="/fx/" && path.substr(5)=="/type");
    };
    bool first=priority(a),second=priority(b);
    return first!=second ? first : a<b;
}

int Osc::sendPacket(const sockaddr_in& peer, std::string_view packet) const {
    if (route) {
        in_addr source{};
        source.s_addr = htonl(route->ip);
        return packetInfo.send(socketHandle, packet.data(), int(packet.size()), peer, source);
    }
    return sendto(socketHandle, packet.data(), int(packet.size()), 0, reinterpret_cast<const sockaddr*>(&peer), sizeof(peer));
}

void Osc::flushUpdates() {
    auto send=[&](const sockaddr_in& peer,const std::string& packet){
        return sendPacket(peer, packet) == int(packet.size());
    };
    for (auto& dump:state->dumps) {
        size_t end=std::min(dump.sent+16,dump.packets.size());
        while (dump.sent<end && send(dump.peer,dump.packets[dump.sent])) ++dump.sent;
    }
    state->dumps.erase(std::remove_if(state->dumps.begin(),state->dumps.end(),
        [](const auto& d){return d.sent==d.packets.size();}),state->dumps.end());
    for (auto& client:remotes) {
        for (int i=0;i<32 && !client.pending.empty();++i) {
            auto it=client.pending.begin();
            if (!send(client.peer,it->second)) break;
            client.pending.erase(it);
        }
    }
}

x32::RtaTap Osc::rtaTap(const x32::Mixer& m,int selected) const {
    auto now=GetTickCount64();
    if (std::none_of(subscriptions.begin(),subscriptions.end(),[&](const auto& s){return s.bank==15 && now<s.expires;})) return {};
    if (rtaSource<0) return {std::clamp(selected,0,x32::dcaStrip),m.rta.eqPre,m.rta.peakDetector};
    return rtaSource>=98 ? x32::RtaTap{rtaSource-98,false,m.rta.peakDetector} : x32::RtaTap{rtaSource,true,m.rta.peakDetector};
}

bool Osc::poll(x32::Mixer& mixer, x32::ConsoleSetup& setup) {
    if (socketHandle == INVALID_SOCKET) return false;
    bool changed = false;
    for (int i = 0; i < 32; ++i) {
        std::array<char, 4096> bytes;
        sockaddr_in peer{};
        SocketLength size = sizeof(peer);
        in_addr destination{};
        unsigned interfaceIndex = 0;
        int n = route ? packetInfo.receive(socketHandle, bytes.data(), int(bytes.size()), peer, destination, interfaceIndex)
                      : recvfrom(socketHandle, bytes.data(), int(bytes.size()), 0, reinterpret_cast<sockaddr*>(&peer), &size);
        if (n == SOCKET_ERROR) break;
        if (route) {
            updateRoute(setup.networkRoute());
            if (!n || !route->accepts(ntohl(peer.sin_addr.s_addr), ntohl(destination.s_addr), interfaceIndex)) continue;
        }
        std::string_view packet(bytes.data(), n);
        auto reply = request(packet, mixer, setup, peer, changed);
        if (reply.empty()) {
            meterRequest(packet, peer);
            remoteRequest(packet, peer, mixer, setup);
        }
        int sent = reply.empty() ? 0 : sendPacket(peer, reply);
        if (trace.is_open() && tracedPackets < 20000) {
            std::string_view address, tags, node;
            takeString(packet, address);
            takeString(packet, tags);
            if (tags.substr(0,2)==",s") takeString(packet, node);
            trace << GetTickCount64() << " port=" << ntohs(peer.sin_port) << " rx=" << n
                  << ' ' << address << ' ' << tags << ' ' << node;
            if (address=="/batchsubscribe" && tags==",ssiii") {
                std::string_view source;
                if (takeString(packet,source) && packet.size()==12) {
                    trace << ' ' << source;
                    for (int k=0;k<3;++k) {
                        uint32_t bits;
                        std::memcpy(&bits,packet.data()+4*k,4);
                        trace << ' ' << static_cast<int32_t>(ntohl(bits));
                    }
                }
            }
            trace << " tx=" << sent << '\n';
            ++tracedPackets;
        }
    }
    if (trace.is_open()) trace.flush();
    return changed;
}


namespace {
// Supported scalar OSC addresses. mixParameter filters out parameters
// that are unavailable for the strip type or current effect.
std::vector<std::string> remotePaths() {
    std::vector<std::string> paths;
    auto number = [](int n) { return (n < 10 ? "0" : "") + std::to_string(n); };
    auto addStrip = [&](const std::string& base) {
        constexpr const char* suffixes[] = {
            "config/icon", "config/source", "preamp/trim", "preamp/invert", "preamp/hpon", "preamp/hpf",
            "delay/on", "delay/time", "insert/sel", "insert/on", "insert/pos",
            "grp/mute", "grp/dca", "eq/on", "mix/on", "mix/fader", "mix/st", "mix/mono", "mix/mlevel", "mix/pan"
        };
        for (auto s : suffixes) paths.push_back(base + s);
        constexpr const char* key[] = {"attack", "hold", "release", "keysrc", "filter/on", "filter/type", "filter/f",
                                      "mode", "range", "mix", "auto", "det", "env", "ratio", "knee", "mgain", "on", "pos", "thr"};
        for (auto prefix : {"gate/", "dyn/"}) for (auto s : key) paths.push_back(base + prefix + s);
        for (int i=1;i<=6;++i) for (auto s : {"type", "g", "f", "q"})
            paths.push_back(base + "eq/" + std::to_string(i) + "/" + s);
        for (int i=1;i<=16;++i) for (auto s : {"on", "level", "pan", "type", "panFollow"})
            paths.push_back(base + "mix/" + number(i) + "/" + s);
    };
    for (auto group : {std::pair<const char*,int>{"ch",32}, {"auxin",8}, {"fxrtn",8}, {"bus",16}, {"mtx",6}})
        for (int i=1;i<=group.second;++i) addStrip("/" + std::string(group.first) + "/" + number(i) + "/");
    for (int i=1;i<=x32::Automix::inputs;++i) for (auto key : {"group","weight"})
        paths.push_back("/ch/"+number(i)+"/automix/"+key);
    addStrip("/main/st/"); addStrip("/main/m/");
    for (int i=0;i<x32::fxStrip;++i) paths.push_back("/-ha/"+number(i)+"/index");
    for (int i=1;i<=8;++i) for (auto s : {"on", "fader", "config/icon"})
        paths.push_back("/dca/" + std::to_string(i) + "/" + s);
    for (int i=0;i<16;++i) for (auto s : {"gain", "phantom"})
        paths.push_back("/headamp/0" + number(i) + "/" + s);
    for (int i=1;i<=8;++i) {
        auto base = "/fx/" + std::to_string(i) + "/";
        for (auto s : {"type", "source/l", "source/r"}) paths.push_back(base + s);
        for (int k=1;k<=64;++k) paths.push_back(base + "par/" + number(k));
    }
    for (int i=1;i<=6;++i) paths.push_back("/config/mute/" + std::to_string(i));
    for (auto s : {"/-stat/rtamodeeq", "/-stat/rtaeqpre", "/-prefs/rta/visibility", "/-prefs/rta/gain",
                   "/-prefs/rta/autogain", "/-prefs/rta/mode", "/-prefs/rta/pos", "/-prefs/rta/source",
                   "/config/amixenable/X","/config/amixenable/Y","/-prefs/rta/det","/-prefs/rta/decay","/-prefs/rta/peakhold",
                   "/-prefs/rta/options","/config/mono/mode", "/config/routing/routswitch", "/-prefs/clockrate"}) paths.emplace_back(s);
    for (auto g : {std::pair<const char*,int>{"/config/userrout/in/",32}, {"/config/userrout/out/",48}})
        for (int i=1;i<=g.second;++i) paths.push_back(std::string(g.first)+number(i));
    for (auto g : {std::pair<const char*,int>{"/outputs/main/",16}, {"/outputs/aux/",6},
                   {"/outputs/p16/",16}, {"/outputs/aes/",2}})
        for (int i=1;i<=g.second;++i) for (auto s : {"src", "invert", "pos", "delay/on", "delay/time"})
            paths.push_back(std::string(g.first)+number(i)+"/"+s);
    for (auto g : {std::pair<const char*,int>{"/config/chlink/",32}, {"/config/auxlink/",8},
                   {"/config/fxlink/",8}, {"/config/buslink/",16}, {"/config/mtxlink/",6}})
        for (int i=1;i<=g.second;i+=2) paths.push_back(std::string(g.first)+std::to_string(i)+"-"+std::to_string(i+1));
    for (int i=1;i<=16;++i)
        for (auto key:{"group","speaker","eq","model"})
            paths.push_back("/outputs/p16/"+number(i)+"/iQ/"+key);
    for (auto g : {std::pair<const char*,int>{"/config/routing/IN/",4}, {"/config/routing/PLAY/",4},
                   {"/config/routing/CARD/",4}, {"/config/routing/AES50A/",6}, {"/config/routing/AES50B/",6}}) {
        for (int i=0;i<g.second;++i) paths.push_back(std::string(g.first)+std::to_string(1+8*i)+"-"+std::to_string(8+8*i));
        if (std::string_view(g.first)=="/config/routing/IN/" || std::string_view(g.first)=="/config/routing/PLAY/")
            paths.push_back(std::string(g.first)+"AUX");
    }
    for (int i=0;i<4;++i) paths.push_back("/config/routing/OUT/"+std::to_string(1+4*i)+"-"+std::to_string(4+4*i));
    return paths;
}
std::string remoteValue(const std::string& path, x32::Mixer& mixer, x32::ConsoleSetup& setup) {
    Argument arg{};
    if (!mixParameter(mixer, path, arg, true, &setup)) return {};
    std::string result;
    append(result, path); append(result, arg.type);
    auto bits = htonl(arg.bits);
    result.append(reinterpret_cast<const char*>(&bits), sizeof(bits));
    return result;
}
}

void Osc::remoteRequest(std::string_view packet, const sockaddr_in& peer, x32::Mixer& mixer, x32::ConsoleSetup& setup) {
    std::string_view address, tags;
    if (!takeString(packet, address) || address != "/xremote") return;
    if (!packet.empty() && (!takeString(packet, tags) || tags != "," || !packet.empty())) return;
    const auto now = GetTickCount64();
    remotes.erase(std::remove_if(remotes.begin(), remotes.end(), [&](const auto& c) { return now >= c.expires; }), remotes.end());
    if (remotes.empty()) {
        state->observe(mixer,setup);
        state->updateExtra(mixer,setup,control,rtaSource);
        state->previousExtra=state->extra;
        state->previousShow=state->show;
        state->previousLibrary=state->library;
        state->sentShowRevision=state->showRevision;
        state->sentLibraryRevision=state->libraryRevision;
        remoteValues.clear();
        for (auto& path : remotePaths()) {
            auto value=remoteValue(path,mixer,setup);
            // An FX address can become available after an effect type change.
            if (!value.empty() || (path.compare(0,4,"/fx/")==0 && path.compare(5,5,"/par/")==0))
                remoteValues.emplace_back(std::move(path),std::move(value));
        }
        state->remoteDirty=false;
        nextChanges = now;
    }
    auto it = std::find_if(remotes.begin(), remotes.end(), [&](const auto& c) {
        return c.peer.sin_addr.s_addr == peer.sin_addr.s_addr && c.peer.sin_port == peer.sin_port;
    });
    if (it != remotes.end()) it->expires = now + 10000;
    else if (remotes.size() < 128) remotes.push_back({peer, now + 10000});
}

void Osc::sendChanges(x32::Mixer& mixer, x32::ConsoleSetup& setup) {
    const auto now = GetTickCount64();
    remotes.erase(std::remove_if(remotes.begin(), remotes.end(), [&](const auto& c) { return now >= c.expires; }), remotes.end());
    if (socketHandle == INVALID_SOCKET) return;
    if (remotes.empty() || now < nextChanges) { flushUpdates(); return; }
    nextChanges = now + 50;
    state->observe(mixer,setup);
    state->updateExtra(mixer,setup,control,rtaSource);
    if (!state->remoteDirty) { flushUpdates(); return; }
    state->remoteDirty=false;
    auto queue=[&](const std::string& key,const std::string& packet) {
        for (auto& client:remotes) client.pending[key]=packet;
    };
    auto publish=[&](const Packets& values,Packets& previous) {
        for (const auto& [key,packet]:values) {
            auto old=previous.find(key);
            if (old==previous.end() || old->second!=packet) queue(key,packet);
        }
        previous=values;
    };
    publish(state->extra,state->previousExtra);
    if (state->sentShowRevision!=state->showRevision) {
        for (const auto& [key,value]:state->previousShow) {
            if (state->show.count(key)) continue;
            if (key.find("/-show/showfile/scene/")==0) queue(key,nodePacket(key+" \"\" \"\" %000000000 0"));
            if (key.find("/-show/showfile/cue/")==0) queue(key,nodePacket(key+" -1 \"\" 0 -1 -1 0 1 0 0"));
        }
        publish(state->show,state->previousShow);
        state->sentShowRevision=state->showRevision;
    }
    if (state->sentLibraryRevision!=state->libraryRevision) {
        publish(state->library,state->previousLibrary);
        state->sentLibraryRevision=state->libraryRevision;
    }
    std::array<bool,8> changedType{};
    for (auto& entry : remoteValues) {
        auto value = remoteValue(entry.first, mixer, setup);
        std::string_view path=entry.first;
        bool fx=path.substr(0,4)=="/fx/";
        bool refresh=fx && path.substr(5,5)=="/par/" && changedType[path[4]-'1'];
        if (!refresh && value==entry.second) continue;
        if (fx && path.substr(5)=="/type") changedType[path[4]-'1']=true;
        entry.second=value;
        if (value.empty()) {
            for (auto& client:remotes) client.pending.erase(entry.first);
            continue;
        }
        queue(entry.first,value);
    }
    flushUpdates();
}

namespace {
int meterBank(std::string_view path) {
    if (!path.empty() && path.front()=='/') path.remove_prefix(1);
    if (path.substr(0,7)!="meters/") return -1;
    path.remove_prefix(7);
    if (path.size()==1 && path[0]>='0' && path[0]<='9') return path[0]-'0';
    if (path=="11") return 11;
    if (path=="13") return 13;
    if (path=="15") return 15;
    if (path=="16") return 16;
    return -1;
}

bool readInt(std::string_view& packet, int& value) {
    if (packet.size()<4) return false;
    uint32_t bits;
    std::memcpy(&bits,packet.data(),4);
    value=static_cast<int32_t>(ntohl(bits));
    packet.remove_prefix(4);
    return true;
}

float reductionGain(float db) {
    return db>0 ? std::pow(10.f,-db/20.f) : 1.f;
}

// OSC blob array lengths and samples use Windows byte order (little-endian).
std::string meterFrame(std::string_view alias, int bank, int first, int second,
                       const x32::MeterLevels& m, x32::Stereo main, const x32::Mixer& mixer, int selected) {
    using namespace x32;
    std::string values;
    auto add = [&](float value) { values.append(reinterpret_cast<const char*>(&value),sizeof(value)); };
    auto range = [&](const auto& source,int start,int count) {
        for (int i=0;i<count;++i) add(source[start+i]);
    };
    auto masters = [&] { add(main.left); add(main.right); add(m.mono); };
    switch (bank) {
    case 0:
        range(m.strips,0,stereoStrip); break;
    case 1:
        range(m.strips,0,channelCount);
        for (int i=0;i<channelCount;++i) add(reductionGain(m.reduction[i].gate));
        for (int i=0;i<channelCount;++i) add(reductionGain(m.reduction[i].compressor));
        break;
    case 2:
        range(m.strips,busStrip,stereoStrip-busStrip);
        masters();
        for (int i=busStrip;i<dcaStrip;++i) add(reductionGain(m.reduction[i].compressor));
        break;
    case 3:
        range(m.outputs,auxPatch,6); range(m.strips,auxStrip,16); break;
    case 4:
        range(m.inputs,0,fxStrip); range(m.outputs,outPatch,16); range(m.outputs,p16Patch,16);
        range(m.outputs,auxPatch,6); range(m.outputs,aesPatch,2);
        add(m.monitor.left); add(m.monitor.right); break;
    case 5:
        range(m.strips,first*16,16);
        if (second==0) {
            std::array<float,8> groups{};
            for (int i=0;i<stereoStrip;++i)
                for (int k=0;k<8;++k)
                    if (mixer.channels[i].dcaMask & (1u<<k)) groups[k]=std::max(groups[k],m.post[i]);
            range(groups,0,8);
        } else if (second==3) {
            range(m.strips,matrixStrip,6); add(0); add(0);
        } else range(m.strips,busStrip+(second-1)*8,8);
        masters(); break;
    case 6:
        add(m.strips[first]); add(reductionGain(m.reduction[first].gate));
        add(reductionGain(m.reduction[first].compressor)); add(m.post[first]); break;
    case 7:
    case 8: {
        int count=bank==7 ? 16 : 6;
        bool available=selected>=0 && selected<dcaStrip && sendCount(selected)==count;
        for (int i=0;i<count;++i) add(available ? m.sends[selected][i] : 0.f);
        break;
    }
    case 9:
        for (int i=0;i<16;i+=2) { range(m.fxInputs,i,2); range(m.fxOutputs,i,2); }
        break;
    case 11:
        add(m.monitor.left); add(m.monitor.right); add(m.talkLevel);
        add(reductionGain(m.talkReduction)); add(m.oscillator); break;
    case 13:
        range(m.strips,0,busStrip); break;
    case 15:
        for (auto band : m.rta) {
            int16_t db=static_cast<int16_t>((int(band)-128)*256);
            values.append(reinterpret_cast<const char*>(&db),sizeof(db));
        }
        break;
    case 16: {
        auto gain = [&](float db) {
            auto value = static_cast<int16_t>(std::lround(32767.f*reductionGain(db)));
            values.append(reinterpret_cast<const char*>(&value),sizeof(value));
        };
        for (int i=0;i<channelCount;++i) gain(m.reduction[i].gate);
        for (int i=0;i<channelCount;++i) gain(m.reduction[i].compressor);
        for (int i=busStrip;i<dcaStrip;++i) gain(m.reduction[i].compressor);
        for (float db : m.automixReduction) {
            // The final eight words use log2(linear gain) in Q8.
            const auto code=static_cast<int16_t>(std::lround(-db*256/(20*std::log10(2.))));
            values.append(reinterpret_cast<const char*>(&code),sizeof(code));
        }
        break;
    }
    default: return {};
    }
    std::string reply;
    append(reply,alias);
    append(reply,",b");
    uint32_t bytes=htonl(static_cast<uint32_t>(4+values.size()));
    uint32_t count=static_cast<uint32_t>(values.size()/4);
    reply.append(reinterpret_cast<const char*>(&bytes),4);
    reply.append(reinterpret_cast<const char*>(&count),4);
    return reply+values;
}
}

void Osc::meterRequest(std::string_view packet,const sockaddr_in& peer) {
    std::string_view command,tags,alias,path;
    if (!takeString(packet,command) || (!packet.empty() && !takeString(packet,tags))) return;
    auto now=GetTickCount64();
    auto samePeer=[&](const MeterSubscription& s) {
        return s.peer.sin_addr.s_addr==peer.sin_addr.s_addr && s.peer.sin_port==peer.sin_port;
    };
    if (command=="/renew" || command=="/unsubscribe") {
        if (tags==",s") {
            if (!takeString(packet,alias) || alias.empty()) return;
        } else if (!tags.empty() && tags!=",") return;
        if (!packet.empty()) return;
        for (auto& s:subscriptions) if (samePeer(s) && (alias.empty() || alias==s.alias) && now<s.expires)
            s.expires=command=="/renew" ? now+10000 : now;
        return;
    }
    int first=0,second=0,factor=1;
    std::vector<std::string> fields;
    if (command=="/formatsubscribe" && tags.size()>=6 && tags.substr(tags.size()-3)=="iii") {
        auto strings=tags.substr(1,tags.size()-4);
        if (tags.front()!=',' || strings.size()>32 || strings.find_first_not_of('s')!=strings.npos ||
            !takeString(packet,alias)) return;
        std::vector<std::string_view> patterns;
        for (size_t i=1;i<strings.size();++i) {
            std::string_view pattern;
            if (!takeString(packet,pattern) || pattern.empty() || pattern.front()!='/' || pattern.size()>96) return;
            patterns.push_back(pattern);
        }
        if (!readInt(packet,first) || !readInt(packet,second) || !readInt(packet,factor)) return;
        for (auto pattern:patterns) {
            auto start=pattern.find('*');
            if (start==pattern.npos) { fields.emplace_back(pattern); continue; }
            auto end=pattern.find_first_not_of('*',start);
            if (end==pattern.npos) end=pattern.size();
            if (first<0 || second<first || second>999 || end-start>3 ||
                fields.size()+second-first+1>256 || pattern.find('*',end)!=pattern.npos) return;
            for (int i=first;i<=second;++i) {
                auto number=std::to_string(i);
                if (number.size()>end-start) return;
                fields.push_back(std::string(pattern.substr(0,start))+std::string(end-start-number.size(),'0')+
                                 number+std::string(pattern.substr(end)));
            }
        }
    } else if (command=="/batchsubscribe" && tags==",ssiii") {
        if (!takeString(packet,alias) || !takeString(packet,path) || !readInt(packet,first) ||
            !readInt(packet,second) || !readInt(packet,factor)) return;
    } else if (command=="/meters" && tags.substr(0,2)==",s") {
        if (!takeString(packet,path)) return;
        alias=path;
        auto params=tags.substr(2);
        int bank=meterBank(path);
        int needed=bank==5 ? 2 : bank==6 ? 1 : 0;
        if (params.size()<static_cast<size_t>(needed) || params.size()>3 || params.find_first_not_of('i')!=params.npos) return;
        int args[3]{};
        for (size_t i=0;i<params.size();++i) if (!readInt(packet,args[i])) return;
        first=args[0]; second=args[1];
        if (params.size()>static_cast<size_t>(needed)) factor=args[params.size()-1];
    } else return;
    int bank=fields.empty() ? meterBank(path) : -2;
    if (!packet.empty() || alias.empty() || alias.size()>96 || bank==-1 ||
        (bank==5 && (first<0 || first>3 || second<0 || second>3)) ||
        (bank==6 && (first<0 || first>=x32::dcaStrip))) return;
    int interval=50*(factor>=1 && factor<=99 ? factor : 1);
    MeterSubscription request{peer,std::string(alias),bank,first,second,interval,now,now+10000,std::move(fields)};
    auto found=std::find_if(subscriptions.begin(),subscriptions.end(),[&](const auto& s){return samePeer(s) && s.alias==alias;});
    if (found!=subscriptions.end()) *found=std::move(request);
    else if (subscriptions.size()<128) subscriptions.push_back(std::move(request));
}

void Osc::sendMeters(const x32::MeterLevels& levels,x32::Stereo main,x32::Mixer& mixer,
                     x32::ConsoleSetup& setup,int selected) {
    auto now=GetTickCount64();
    subscriptions.erase(std::remove_if(subscriptions.begin(),subscriptions.end(),
        [&](const auto& s){return now>=s.expires;}),subscriptions.end());
    for (auto& s:subscriptions) {
        if (now<s.next) continue;
        std::string frame;
        if (s.bank==-2) {
            state->observe(mixer,setup);
            state->updateExtra(mixer,setup,control,rtaSource);
            std::string values;
            for (const auto& field:s.fields) {
                std::string_view packet;
                auto it=state->extra.find(field);
                std::string fromMix;
                if (it!=state->extra.end()) packet=it->second;
                else {
                    fromMix=remoteValue(field,mixer,setup);
                    if (fromMix.empty()) { values.clear(); break; }
                    packet=fromMix;
                }
                std::string_view address,tags;
                takeString(packet,address); takeString(packet,tags);
                if (tags==",s") {
                    // Each string field in a /formatsubscribe blob occupies exactly 32 bytes.
                    std::string_view value;
                    if (!takeString(packet,value)) { values.clear(); break; }
                    auto start=values.size();
                    values.append(value.substr(0,32));
                    values.resize(start+32,'\0');
                } else {
                    uint32_t bits=0;
                    if (packet.size()==4) {
                        std::memcpy(&bits,packet.data(),4);
                        bits=ntohl(bits);
                    }
                    values.append(reinterpret_cast<const char*>(&bits),4);
                }
            }
            if (values.empty()) { s.next=now+s.intervalMs; continue; }
            append(frame,s.alias); append(frame,",b");
            uint32_t length=static_cast<uint32_t>(4+values.size()), net=htonl(length);
            frame.append(reinterpret_cast<const char*>(&net),4);
            frame.append(reinterpret_cast<const char*>(&length),4);
            frame+=values;
        } else if (s.bank==15 && !(levels.rtaTap==rtaTap(mixer,selected))) {
            static const x32::MeterLevels silence;
            frame=meterFrame(s.alias,s.bank,s.first,s.second,silence,main,mixer,selected);
        } else frame=meterFrame(s.alias,s.bank,s.first,s.second,levels,main,mixer,selected);
        sendPacket(s.peer, std::string_view(frame.data(), frame.size()));
        s.next=now+s.intervalMs;
    }
}
