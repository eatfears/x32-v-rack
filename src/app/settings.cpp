#include "settings.h"
#include "lcd/navigation.h"
#include "console/strip_icons.h"
#include "console/scenes.h"
#include "effects/effects.h"
#include "platform/native.h"
#include <fstream>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <variant>
#include "show_store.h"

namespace {
struct Writer {
    std::ostringstream stream;
    void integer(int value, int, int) { stream << value << ' '; }
    void string(std::string value) { stream << std::quoted(value) << ' '; }
    void line() { stream << '\n'; }
};
struct Reader {
    std::istringstream stream;
    void integer(int& value, int low, int high) {
        if (!(stream >> value) || value < low || value > high)
            throw std::runtime_error("Invalid settings parameter.");
    }
    void string(std::string& value) {
        if (!(stream >> std::quoted(value))) throw std::runtime_error("Invalid settings string.");
    }
    void line() {}
};
template <class Archive> void fields(Archive& io, Settings& state, int version, bool includeHost = true) {
    using namespace x32;
    auto value = [&](auto& item, int lo, int hi) {
        int n = int(item);
        io.integer(n, lo, hi);
        item = static_cast<std::decay_t<decltype(item)>>(n);
    };
    auto fader = [&](Fader& f) {
        int n = f.step();
        io.integer(n, 0, Fader::maxStep);
        f.setStep(n);
    };
    auto level = [&](Level& l) {
        value(l.on, 0, 1);
        fader(l.fader);
    };
    auto& m = state.mixer;
    if (includeHost) {
        value(state.selected, 0, stripCount - 1);
        value(state.mode, 0, int(version >= 6 ? rackart::PanelMode::both : rackart::PanelMode::rear));
        for (auto& coordinate : state.windowRect)
            value(coordinate, -1000000, 1000000);
        value(state.maximized, 0, 1);
        value(state.audio.asio, 0, 1);
        io.string(state.audio.inputName);
        io.string(state.audio.outputName);
        io.line();
        for (auto& ch : state.audio.cables.channel)
            value(ch, -1, 65534);
        io.line();
        for (int i = 0; i < Settings::firstFxFile; ++i) {
            auto& f = state.files[i].path;
            auto name = f.u8string();
            io.string(name);
            f = std::filesystem::u8path(name);
        }
        io.line();
    }
    for (auto& b : m.record.banks) {
        int code = inputBankCode(b);
        value(code, 0, version >= 14 ? inputBankCount - 1 : bankCount - 1);
        b = inputBank(code);
    }
    for (auto& b : m.digital)
        value(b, 0, version >= 14 ? outputBankCount - 1 : int(Bank::auxMonitor));
    for (auto& s : m.sourceSlot)
        value(s, 0, matrixStrip);
    value(m.record.auxRemap, 0, version >= 14 ? 15 : 4);
    if (version < 14 && m.record.auxRemap) m.record.auxRemap = 3 * m.record.auxRemap - 1;
    io.line();
    for (int i = 0; i < aesPatch; ++i) {
        auto& r = m.outputs[i];
        value(r.signal, 0, signalCount - 1);
        value(r.tap, 0, int(Tap::postFader));
    }
    io.line();
    for (auto& b : m.fxFeed)
        value(b, 0, 17);
    for (auto& d : m.talkDest)
        value(d, 0, 1);
    for (auto& d : m.talkDestB)
        value(d, 0, 1);
    for (auto& f : m.talkTrim)
        fader(f);
    for (auto& l : m.talkLatch)
        value(l, 0, 1);
    fader(m.talkLevel);
    fader(m.monitorLevel);
    fader(m.monitorGain);
    value(m.monitorSource, 0, 6);
    io.line();
    for (int i = 0; i < stripCount; ++i) {
        auto& ch = m.channels[i];
        level(i == stereoStrip ? m.master : ch.level);
        value(ch.pan, -50, 50);
        value(ch.mainLR, 0, 1);
        value(ch.mono, 0, 1);
        value(ch.solo, 0, 1);
        fader(ch.monoLevel);
        value(ch.dcaMask, 0, 255);
        for (int j = 0; j < sendCount(i); ++j)
            level(ch.sends[j].level);
        for (int j = 0; j < sendCount(i) / 2; ++j)
            value(ch.taps[j], int(Tap::input), int(i < busStrip ? Tap::subgroup : Tap::postFader));
        io.line();
    }
}
template <class Archive> void stereoFields(Archive& io, Settings& state, bool includeHost = true) {
    auto& m = state.mixer;
    if (includeHost) for (int i = Settings::firstFxFile; i < int(state.files.size()); ++i) {
        auto path = state.files[i].path.u8string();
        io.string(path);
        state.files[i].path = std::filesystem::u8path(path);
    }
    int lcr = m.lcr;
    io.integer(lcr, 0, 1);
    m.lcr = lcr != 0;
    for (auto& link : m.links) {
        int value = link;
        io.integer(value, 0, 1);
        link = value != 0;
    }
    for (auto& pair : m.pairPans) {
        int balance=pair.main.center/2;
        io.integer(balance,-50,50);
        if constexpr (std::is_same_v<Archive,Reader>) pair.main.center=2*balance;
    }
    for (int id = 0; id < x32::dcaStrip; ++id)
        for (int k = 0; k < x32::sendCount(id); k += 2)
            io.integer(m.channels[id].sends[k].pan, -50, 50);
    if constexpr (std::is_same_v<Archive,Reader>)
        for (int id=0;id<x32::stereoStrip;id+=2)
            for (int k=0;k<x32::sendCount(id);k+=2)
                m.pairPans[id/2].at(k).center=2*m.channels[id].sends[k].pan;
}
template <class Archive> void pairPanFields(Archive& io, x32::Mixer& m) {
    auto stereoPan = [&](x32::StereoPan& pan) {
        io.integer(pan.center,-100,100);
        io.integer(pan.width,-100,100);
    };
    for (int id=0;id<x32::stereoStrip;id+=2) {
        auto& pans=m.pairPans[id/2];
        stereoPan(pans.main);
        for (int k=0;k<x32::sendCount(id);k+=2) stereoPan(pans.at(k));
    }
}
template <class Archive> void viewFields(Archive& io, Settings& state, int version) {
    auto flag = [&](bool& field) {
        int value = field;
        io.integer(value, 0, 1);
        field = value != 0;
    };
    auto& view = state.view;
    flag(view.bodyZoom);
    flag(state.fullscreen);
    flag(state.audioVisible);
    for (auto rect : {&state.beforeZoom, &state.afterZoom, &state.audioRect})
        for (auto& coordinate : *rect) io.integer(coordinate, -1000000, 1000000);
    io.integer(view.page, rackart::homeKey, rackart::usbKey);
    if (version >= 29) {
        io.integer(view.tab, 0, INT_MAX);
        io.integer(view.layer, 0, INT_MAX);
    } else {
        io.integer(view.tab, 0, view.page == rackart::routingKey || view.page == rackart::effectsKey ? 8 : 6);
        io.integer(view.layer, 0, view.page==rackart::effectsKey ? 10 : view.page == rackart::homeKey && view.tab == 4 ? 5 : 1);
    }
    io.integer(view.mixRow, 0, x32::stereoStrip - 1);
    io.integer(view.sendStart, 0, 12);
    io.integer(view.dca, 0, 7);
    io.integer(view.outputNumber, 0, 15);
    io.integer(view.talkTarget, 0, 17);
    io.integer(view.fxSlot, 0, 7);
}
template <class Archive> void processingFields(Archive &io, x32::Mixer &m, bool extended = false) {
    auto field = [&](auto &item, int lo, int hi) {
        int n = int(item);
        io.integer(n, lo, hi);
        item = static_cast<std::decay_t<decltype(item)>>(n);
    };
    if (!extended) {
        for (int &gain : m.headAmp) io.integer(gain, -120, 600);
        field(m.mutedGroups, 0, 63);
    }
    for (int id = extended ? x32::matrixStrip : 0; id < (extended ? x32::dcaStrip : x32::matrixStrip); ++id) {
        auto &p = m.channels[id].processing;
        io.integer(p.trimStep, -72, 72);
        io.integer(p.gateThreshold, -800, 0);
        io.integer(p.compThreshold, -600, 0);
        io.integer(p.lowCutStep, 0, 100);
        io.integer(p.delayTenths, 3, 5000);
        io.integer(p.insert, 0, x32::maxInsertSlot);
        field(p.reverse, 0, 1);
        field(p.lowCut, 0, 1);
        field(p.delay, 0, 1);
        field(p.gate, 0, 1);
        field(p.compressor, 0, 1);
        field(p.eq, 0, 1);
        field(p.insertOn, 0, 1);
        field(p.insertPost, 0, 1);
        field(p.dynamicsPost, 0, 1);
        field(p.muteMask, 0, 63);
        for (auto &band : p.bands) {
            io.integer(band.frequency, 0, 200);
            io.integer(band.gain, -60, 60);
            io.integer(band.width,0,71);
        }
    }
    if (!extended) return;
    for (int id = 0; id < x32::dcaStrip; ++id) {
        auto& p = m.channels[id].processing;
        for (auto* key : {&p.gateKey, &p.dynKey}) {
            field(key->attack,0,120);
            field(key->hold,0,100);
            field(key->release,0,100);
            field(key->source,0,id < x32::matrixStrip ? x32::matrixStrip : 0);
            field(key->filterType,0,8);
            field(key->frequency,0,200);
            field(key->filter,0,1);
        }
        field(p.gateMode,0,4);
        field(p.range,3,60);
        field(p.ratio,0,11);
        field(p.knee,0,5);
        field(p.makeup,0,48);
        field(p.expand,0,1);
        field(p.rms,0,1);
        field(p.logarithmic,0,1);
        for (int k=0;k<6;++k)
            field(p.bands[k].type,0,id >= x32::matrixStrip && (k == 0 || k == 5) ? 13 : 5);
    }

}
template <class Archive> void analyzerAndDynamicsFields(Archive& io, x32::Mixer& mixer) {
    auto flag = [&](bool& b) { int n = b; io.integer(n,0,1); b = n != 0; };
    auto& r = mixer.rta;
    for (bool* b : {&r.eqPre,&r.eqSpec,&r.meterPre,&r.meterSpec,&r.autoGain,&r.soloPriority}) flag(*b);
    io.integer(r.gain,0,10);
    io.integer(r.visibility,0,12);
    io.integer(r.source,0,x32::dcaStrip+1);
    for (auto& ch : mixer.channels) {
        flag(ch.processing.autoTime);
        io.integer(ch.processing.wetSteps,0,20);
    }
}
template <class Archive> void routingFields(Archive& io, x32::Mixer& m) {
    auto flag = [&](bool& b) { int n = b; io.integer(n, 0, 1); b = n != 0; };
    for (int i = x32::aesPatch; i < x32::patchCount; ++i) {
        auto& route = m.outputs[i];
        io.integer(route.signal, 0, x32::signalCount - 1);
        int tap = int(route.tap);
        io.integer(tap, 0, int(x32::Tap::postFader));
        route.tap = x32::Tap(tap);
    }
    for (auto& route : m.outputs) {
        flag(route.followMute);
        flag(route.invert);
    }
    for (auto& delay : m.outputDelays) {
        flag(delay.on);
        io.integer(delay.tenths, 3, 5000);
    }
}
template <class Archive> void monitorFields(Archive& io, x32::Mixer& m) {
    auto flag = [&](bool& b) { int n = b; io.integer(n, 0, 1); b = n != 0; };
    for (auto& option : m.soloOptions) flag(option);
    for (auto& dim : m.talkDim) flag(dim);
    flag(m.monitorMute);
    flag(m.monitorMono);
    flag(m.monitorDim);
    flag(m.monitorDelay.on);
    io.integer(m.monitorDelay.tenths, 3, 5000);
    io.integer(m.dimDb, -40, 0);
    io.integer(m.sourceTrimHalfDb, -40, 40);
    flag(m.lampOn);
    io.integer(m.lampBrightness, 0, 100);
    auto& osc = m.oscillator;
    int level = osc.level.step();
    io.integer(level, 0, x32::Fader::maxStep);
    osc.level.setStep(level);
    for (auto& frequency : osc.frequency) io.integer(frequency, 0, 120);
    flag(osc.alternate);
    io.integer(osc.type, 0, 2);
    io.integer(osc.destination, 0, 25);
}
template <class Archive> void stripFields(Archive& io, decltype(x32::ConsoleSetup::strips)& strips) {
    for (auto& strip : strips) {
        io.string(strip.name);
        if (strip.name.size() > 12) throw std::runtime_error("Strip name is too long.");
        io.integer(strip.color,0,15);
        io.integer(strip.icon,0,x32::stripIconCount-1);
    }
}
template <class Archive> void setupFields(Archive& io, Settings& state) {
    auto& setup = state.view.setup;
    io.integer(setup.preferences,0,511);
    io.integer(setup.linkPreferences,0,31);
    for (int& v : setup.display) io.integer(v,1,100);
    io.integer(state.mixer.cardMode,0,5);
    io.integer(setup.remote,0,1);
    io.integer(setup.protocol,0,1);
    io.integer(setup.midiPort,0,1);
    io.integer(setup.midiOptions,0,31);
    io.integer(setup.clockSource,0,3);
    io.integer(setup.busPreset,0,4);
    for (auto& row : setup.addresses)
        for (int& octet : row) io.integer(octet,0,255);
    stripFields(io,setup.strips);
}
template <class Archive> void patchFields(Archive& io, x32::Mixer& m) {
    int playback = m.playback;
    io.integer(playback, 0, 1);
    m.playback = playback != 0;
    for (auto& b : m.play.banks) {
        int code = x32::inputBankCode(b);
        io.integer(code, 0, x32::inputBankCount - 1);
        b = x32::inputBank(code);
    }
    io.integer(m.play.auxRemap, 0, 15);
    for (auto& code : m.userIn) io.integer(code, 0, 168);
    for (auto& code : m.userOut) io.integer(code, 0, 208);
    for (auto& b : m.xlrBanks) {
        int code = int(b);
        io.integer(code, 0, x32::outputBankCount - 1);
        b = x32::Bank(code);
    }
}
template<class Io> void usbRecorderFields(Io& io, x32::Mixer& mix, int version) {
    int folder = mix.playbackFolder;
    io.integer(folder, 0, 1);
    mix.playbackFolder = folder != 0;
    for (int side = 0; side < 2; ++side) {
        auto& route = mix.usbRecordRoutes[side];
        io.integer(route.signal, version >= 35 ? x32::off : x32::mainL, x32::usbCardOut1);
        // Codes 1..4 retain their pre-v35 meaning. Muted taps follow the five base taps.
        constexpr int baseTaps = int(x32::Tap::postFader) + 1;
        int tap = int(route.tap) + (route.followMute ? baseTaps : 0);
        io.integer(tap, version >= 35 ? 0 : int(x32::Tap::preEq),
                   version >= 35 ? baseTaps + int(x32::Tap::preFader) : int(x32::Tap::postFader));
        route.tap = x32::Tap(tap % baseTaps);
        route.followMute = tap >= baseTaps;
        io.integer(mix.usbTrimHalfDb[side], -12, 48);
    }
}
template<class Archive> void panFollowFields(Archive& io, x32::Mixer& mixer) {
    for (int id = 0; id < x32::dcaStrip; ++id) {
        for (int k = 0; k < x32::sendCount(id); k += 2) {
            auto& send = mixer.channels[id].sends[k];
            int enabled = send.panFollow;
            io.integer(enabled, 0, 1);
            send.panFollow = enabled != 0;
        }
    }
}
constexpr int settingsVersion = 35;
template<class Archive> void library413Fields(Archive& io,rackart::PanelView& view) {
    auto& d=view.setup.dp48;
    for (auto& name:d.names) {
        io.string(name);
        if (name.size()>d.nameLength) throw std::runtime_error("Invalid DP48 group name.");
    }
    for (auto& group:d.assign) io.integer(group,0,d.groups);
    for (auto& link:d.link) io.integer(link,0,1);
    io.integer(d.scope,0,15);
    d.setScope(d.scope);
    io.integer(d.port,0,1);
    io.integer(view.routingRecall413,0,255);
    io.integer(view.routingScopeRow413,0,7);
}
template<class Archive> void setup413Fields(Archive& io,x32::ConsoleSetup& setup) {
    io.integer(setup.extraPreferences,0,255);
    io.integer(setup.midiControls,0,x32::ConsoleSetup::midiMask);
    io.integer(setup.preampOptions,0,7);
    io.integer(setup.clockSeconds,-59,59);
}
template<class Archive> void iqFields(Archive& io,x32::Mixer& m) {
    for (auto& iq:m.iq) {
        io.integer(iq.group,0,2);
        io.integer(iq.speaker,0,6);
        io.integer(iq.eq,0,4);
        io.integer(iq.model,0,iq.modelCount[iq.speaker]-1);
    }
}
template<class Archive> void meterFields(Archive& io,x32::Mixer& m) {
    auto flag=[&](bool& value) {
        int n=value;
        io.integer(n,0,1);
        value=n!=0;
    };
    for (auto& enabled:m.automix.enabled) flag(enabled);
    for (auto& group:m.automix.group) io.integer(group,0,x32::Automix::groups);
    for (auto& weight:m.automix.weight) io.integer(weight,-x32::Automix::maxWeight,x32::Automix::maxWeight);
    auto& r=m.rta;
    io.integer(r.peakHold,0,r.maxHold);
    io.integer(r.decay,0,r.maxDecay);
    flag(r.peakDetector); flag(r.colouredBars); flag(r.geqSource); flag(r.geqPost); flag(r.geqSpec);
}
template<class Archive> void effectFields(Archive& io,x32::Mixer& mixer) {
    for (auto& fx:mixer.effects) {
        io.integer(fx.type,0,int(std::size(x32::effectTypes))-1);
        std::string values=fx.parameters.data();
        io.string(values);
        if constexpr (std::is_same_v<Archive,Reader>) {
            if (values.empty()) x32::selectEffect(fx,fx.type);
            else x32::setEffectParameters(fx,values);
        }
    }
}
template<class Archive> void libraryViewFields(Archive& io,rackart::PanelView& view) {
    io.integer(view.lastLibraryTab,0,3);
    for (auto& t:view.libraryTabs) {
        io.integer(t.load,0,99);
        io.integer(t.store,0,99);
        io.integer(t.focus,0,2);
        io.integer(t.scope,0,63);
        io.integer(t.scopeRow,0,5);
    }
}

template<class Archive> void mixFields(Archive& io, Settings& state) {
    fields(io, state, 15, false);
    for (auto& enabled : state.mixer.phantom) {
        int n = enabled;
        io.integer(n, 0, 1);
        enabled = n != 0;
    }
    stereoFields(io,state,false);
    processingFields(io,state.mixer);
    processingFields(io,state.mixer,true);
    analyzerAndDynamicsFields(io,state.mixer);
    routingFields(io,state.mixer);
    monitorFields(io,state.mixer);
    patchFields(io,state.mixer);
    stripFields(io,state.view.setup.strips);
    effectFields(io,state.mixer);
    io.integer(state.view.setup.busPreset,0,4);
    io.integer(state.view.setup.linkPreferences,0,31);
    pairPanFields(io,state.mixer);
    panFollowFields(io,state.mixer);
    int dimPfl = state.mixer.dimPfl;
    io.integer(dimPfl,0,1);
    state.mixer.dimPfl = dimPfl != 0;
    meterFields(io,state.mixer);
    iqFields(io,state.mixer);
    io.line();
}
void copyMix(Settings& state,const x32::SceneMix& mix) {
    state.mixer = mix.mixer;
    state.view.setup.strips = mix.strips;
    state.view.setup.busPreset = mix.busPreset;
    state.view.setup.linkPreferences = mix.linkPreferences;
}
void checkEnd(Reader& reader) {
    reader.stream >> std::ws;
    if (!reader.stream.eof()) throw std::runtime_error("Unexpected data in scene file.");
}
// Rack.state stores field indices, so traversal order must stay stable.
struct MixValues {
    std::vector<std::variant<int,std::string>> values;
    void integer(int n,int,int) { values.emplace_back(n); }
    void string(const std::string& s) { values.emplace_back(s); }
    void line() {}
    explicit MixValues(const x32::SceneMix& mix) {
        Settings state;
        copyMix(state,mix);
        mixFields(*this,state);
    }
};
} // namespace
namespace x32 {
std::string mixRemainder(const SceneMix& saved,const SceneMix& native) {
    MixValues target(saved), base(native);
    std::ostringstream out;
    for (size_t i=0;i<target.values.size();++i) {
        const auto& value=target.values[i];
        if (value==base.values.at(i)) continue;
        out<<i<<' ';
        if (auto n=std::get_if<int>(&value)) out<<*n;
        else out<<std::quoted(std::get<std::string>(value));
        out<<' ';
    }
    return out.str();
}
void restoreMixRemainder(Scene& scene,const std::string& data) {
    if (data.empty()) return;
    MixValues base(*scene.mix);
    std::istringstream in(data);
    size_t index, next=0;
    while (in>>std::ws && !in.eof()) {
        if (!(in>>index) || index<next || index>=base.values.size())
            throw std::runtime_error("Invalid extended scene parameters.");
        auto& value=base.values[index];
        if (auto n=std::get_if<int>(&value)) in>>*n;
        else in>>std::quoted(std::get<std::string>(value));
        if (!in) throw std::runtime_error("Invalid scene parameter value.");
        next=index+1;
    }
    Writer w;
    for (const auto& value:base.values) {
        if (auto n=std::get_if<int>(&value)) w.integer(*n,0,0);
        else w.string(std::get<std::string>(value));
    }
    Reader r{std::istringstream(w.stream.str())};
    Settings state;
    mixFields(r,state);
    checkEnd(r);
    scene.mix=std::make_shared<SceneMix>(SceneMix{std::move(state.mixer),std::move(state.view.setup.strips),
        state.view.setup.busPreset,state.view.setup.linkPreferences,scene.mix->originalScn,scene.mix->missingLinks});
}
std::string readSceneFile(const std::filesystem::path& path) {
    auto limit = path.filename()==L"Rack.state" ? 128u*1024*1024 :
                 path.extension()==L".x32lib" ? 12u*1024*1024 : 1024u*1024;
    if (std::filesystem::file_size(path) > limit)
        throw std::runtime_error("Scene file is too large.");
    std::ifstream in(path,std::ios::binary);
    if (!in) throw std::runtime_error("Could not open scene file.");
    return {std::istreambuf_iterator<char>(in), {}};
}
void writeSceneFile(const std::filesystem::path& path,const std::string& data) {
    auto tmp = path;
    tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream out(tmp,std::ios::binary | std::ios::trunc);
    out.write(data.data(),data.size());
    out.close();
    if (!out || !MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        throw std::runtime_error("Could not write scene file.");
    }
}
}
std::string encodeSettings(const Settings& state) {
    Writer writer;
    writer.stream << "X32Rack " << settingsVersion << '\n';
    auto copy = state;
    fields(writer, copy, settingsVersion);
    for (bool enabled : state.mixer.phantom) writer.integer(enabled, 0, 1);
    stereoFields(writer, copy);
    writer.line();
    writer.integer(state.panelStrip, 0, x32::stripCount - 1);
    writer.line();
    const auto section = lcd::section(copy.view.profile, copy.view.page);
    if (copy.view.tab >= 0 && copy.view.tab < section.count)
        copy.view.tab = section.tabs[copy.view.tab].id;
    viewFields(writer, copy, settingsVersion);
    writer.line();
    processingFields(writer,copy.mixer);
    writer.integer(copy.view.muteGroup,0,5);
    writer.line();
    processingFields(writer,copy.mixer,true);
    writer.line();
    analyzerAndDynamicsFields(writer,copy.mixer);
    writer.line();
    routingFields(writer, copy.mixer);
    writer.line();
    monitorFields(writer, copy.mixer);
    writer.line();
    setupFields(writer,copy);
    writer.line();
    writer.integer(copy.view.muteGroupsOpen, 0, 1);
    writer.line();
    patchFields(writer, copy.mixer);
    writer.integer(copy.mixer.rateIndex, 0, 1);
    effectFields(writer,copy.mixer);
    libraryViewFields(writer,copy.view);
    writer.integer(copy.view.setup.clockOffsetMinutes, INT_MIN, INT_MAX);
    writer.string(state.usbRoot.u8string());
    usbRecorderFields(writer, copy.mixer, settingsVersion);
    pairPanFields(writer,copy.mixer);
    writer.integer(state.usbCable,0,1);
    writer.integer(!state.usbRoot.empty(),0,1);
    writer.integer(state.showAudioCables,0,1);
    for (int p = 0; p < x32::phones; ++p)
        if (state.audio.cables.channel[p] >= 0)
            writer.integer(int(state.audio.cables.rearFinish[p]), 0, int(x32::PlugFinish::metal));
    panFollowFields(writer,copy.mixer);
    writer.integer(state.ethernetCable,0,1);
    writer.integer(state.audio.frames, PortSetup::frameOptions.front(), PortSetup::frameOptions.back());
    for (int i = 0; i < Settings::usbFile; ++i) writer.integer(state.files[i].right, 0, 1);
    writer.integer(state.view.setup.dhcp, 0, 1);
    writer.integer(int(state.view.profile), int(lcd::Profile::classic), int(lcd::Profile::v4_13));
    writer.integer(state.mixer.dimPfl, 0, 1);
    writer.line();
    meterFields(writer,copy.mixer);
    writer.line();
    iqFields(writer,copy.mixer);
    writer.line();
    setup413Fields(writer,copy.view.setup);
    writer.line();
    library413Fields(writer,copy.view);
    return writer.stream.str();
}
Settings decodeSettings(const std::string& bytes) {
    Reader reader{std::istringstream(bytes)};
    std::string header;
    std::getline(reader.stream, header);
    int version = 1;
    while (version <= settingsVersion && header != "X32Rack " + std::to_string(version)) ++version;
    if (version > settingsVersion)
        throw std::runtime_error("Unknown settings format.");
    Settings state;
    fields(reader, state, version);
    if (version >= 2) {
        for (auto& enabled : state.mixer.phantom) {
            int value;
            reader.integer(value, 0, 1);
            enabled = value != 0;
        }
    }
    if (version >= 3) stereoFields(reader, state);
    else state.mixer.links.fill(false);
    state.panelStrip = state.selected;
    if (version >= 4) reader.integer(state.panelStrip, 0, x32::stripCount - 1);
    if (version >= 5) viewFields(reader, state, version);
    if (version >= 7) {
        processingFields(reader,state.mixer);
        reader.integer(state.view.muteGroup,0,5);
    }
    if (version >= 8) processingFields(reader,state.mixer,true);
    if (version >= 9) analyzerAndDynamicsFields(reader,state.mixer);
    if (version >= 10) routingFields(reader, state.mixer);
    if (version >= 11) monitorFields(reader, state.mixer);
    if (version >= 12) {
        setupFields(reader,state);
        state.view.setup.dhcp = 0; // Older files stored only static addresses.
    }
    if (version >= 13) {
        int open;
        reader.integer(open, 0, 1);
        state.view.muteGroupsOpen = open != 0;
    }
    if (version >= 14) patchFields(reader, state.mixer);
    if (version >= 15) reader.integer(state.mixer.rateIndex, 0, 1);
    if (version >= 16) {
        effectFields(reader,state.mixer);
        libraryViewFields(reader,state.view);
    }
    if (version >= 17) reader.integer(state.view.setup.clockOffsetMinutes, INT_MIN, INT_MAX);
    if (version >= 18) {
        std::string root;
        reader.string(root);
        state.usbRoot = std::filesystem::u8path(root);
    }
    if (version >= 19) usbRecorderFields(reader, state.mixer, version);
    if (version >= 20) pairPanFields(reader,state.mixer);
    if (version >= 21) {
        int cable{};
        reader.integer(cable,0,1);
        state.usbCable = cable != 0;
    }
    if (version >= 22) {
        int mounted, visible;
        reader.integer(mounted,0,1);
        reader.integer(visible,0,1);
        if (!mounted) state.usbRoot.clear();
        state.showAudioCables = visible != 0;
    }
    for (int p = 0; p < x32::phones; ++p) {
        using namespace x32;
        if (state.audio.cables.channel[p] < 0) continue;
        if (version >= 23) {
            int finish;
            reader.integer(finish, 0, int(PlugFinish::metal));
            state.audio.cables.rearFinish[p] = PlugFinish(finish);
        } else {
            const bool xlr = p < auxIn || p == talkback || (p >= xlrOut && p < auxOut);
            const bool rca = (p >= rcaIn && p < talkback) || (p >= rcaOut && p < monitorL);
            state.audio.cables.rearFinish[p] = xlr ? PlugFinish::ribbed : rca ? PlugFinish::smooth : PlugFinish::metal;
        }
    }
    if (version >= 24) panFollowFields(reader,state.mixer);
    if (version >= 25) {
        int cable;
        reader.integer(cable,0,1);
        state.ethernetCable = cable != 0;
    }
    if (version >= 26) {
        int frames;
        const auto& options = PortSetup::frameOptions;
        reader.integer(frames, options.front(), options.back());
        if (std::find(options.begin(), options.end(), frames) == options.end())
            throw std::runtime_error("Invalid audio buffer size.");
        state.audio.frames = frames;
    }
    if (version >= 27) {
        for (int i = 0; i < Settings::usbFile; ++i) {
            int side;
            reader.integer(side, 0, 1);
            state.files[i].right = side != 0;
        }
    }
    if (version >= 28) reader.integer(state.view.setup.dhcp, 0, 1);
    if (version < 29) {
        // Legacy settings store a Classic tab index rather than a stable tab ID.
        const auto legacy = lcd::section(lcd::Profile::classic, state.view.page);
        state.view.tab = state.view.tab < legacy.count ? legacy.tabs[state.view.tab].id : 0;
    }
    if (version >= 29) {
        int profile;
        reader.integer(profile, int(lcd::Profile::classic), int(lcd::Profile::v4_13));
        state.view.profile = lcd::Profile(profile);
    }
    if (state.view.page == rackart::muteGroupKey) {
        state.view.page = rackart::homeKey;
        state.view.tab = state.view.layer = 0;
        state.view.muteGroupsOpen = true;
    } else {
        state.view.tab = lcd::section(state.view.profile, state.view.page).indexOf(state.view.tab);
        if (state.view.tab < 0) {
            state.view.page = rackart::homeKey;
            state.view.tab = state.view.layer = 0;
        }
    }
    if (version >= 30) {
        int enabled;
        reader.integer(enabled, 0, 1);
        state.mixer.dimPfl = enabled != 0;
    }
    if (version >= 31) meterFields(reader,state.mixer);
    if (version >= 32) iqFields(reader,state.mixer);
    if (version>=33) setup413Fields(reader,state.view.setup);
    if (version>=34) library413Fields(reader,state.view);
    reader.stream >> std::ws;
    if (!reader.stream.eof()) throw std::runtime_error("Unexpected trailing data in settings version "+std::to_string(version)+".");
    auto& cables = state.audio.cables;
    for (int p = 0; p < x32::socketCount; ++p)
        if (cables.channel[p] >= 0 && !cables.available(p, cables.channel[p], 65536))
            throw std::runtime_error("Conflicting connections in settings file.");
    return state;
}
SettingsFile::SettingsFile() {
#ifdef __APPLE__
    path = nativeSettingsPath();
#else
    std::wstring name(32768, 0);
    auto n = GetModuleFileNameW(nullptr, name.data(), DWORD(name.size()));
    if (!n || n >= name.size()) throw std::runtime_error("Application path unavailable.");
    name.resize(n);
    path = std::filesystem::path(name).parent_path() / L"X32Rack.settings";
#endif
}
bool SettingsFile::load(Settings& state) {
    if (!std::filesystem::exists(path)) return false;
    if (std::filesystem::file_size(path) > 1024 * 1024)
        throw std::runtime_error("Settings file is too large.");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Could not open settings.");
    std::string bytes{std::istreambuf_iterator<char>(in), {}};
    state = decodeSettings(bytes);
    saved = std::move(bytes);
    return true;
}
void SettingsFile::update(const Settings& state, bool flush) {
    if (writer.valid()) {
        if (!flush && writer.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        writer.get();
        saved = std::move(pending);
    }
    auto bytes = encodeSettings(state);
    if (bytes == saved) return;
    pending = bytes;
    writer = std::async(std::launch::async, [destination = path, content = std::move(bytes)] {
        auto tmp = destination;
        tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(content.data(), content.size());
        out.close();
        if (!out || !MoveFileExW(tmp.c_str(), destination.c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(tmp.c_str());
            throw std::runtime_error("Could not write X32Rack.settings beside the application.");
        }
    });
    if (flush) {
        writer.get();
        saved = std::move(pending);
    }
}
