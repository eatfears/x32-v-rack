#include "ui/rack.h"
#include "console/strip_icons.h"
#include "console/console_clock.h"
#include "mix_labels.h"
#include <algorithm>

namespace {
using std::wstring;
using namespace lcd;
constexpr const wchar_t* prefs[] = {L"General",L"Overwrite",L"Scene Load",L"Return to last",L"Select follows",L"Auto Select",L"Scene Go Next",L"Safe Main Levels",L"Lock Stagebox"};
constexpr const wchar_t* prefCodes[] = {L"Gen",L"Ovr",L"ScLd",L"Last",L"Bank",L"ASel",L"Next",L"Safe",L"Lock"};
constexpr const wchar_t* linkCodes[] = {L"HA",L"EQ",L"Dyn",L"Fdr",L"M/C"};
constexpr int prefY[] = {128,148,168,221,241,276,328,348,368};
constexpr int linkY[] = {128,148,168,188,208};
constexpr const wchar_t* modes[] = {L"32in / 32out",L"16in / 16out",L"32in / 8out",L"8in / 32out",L"8in / 8out",L"2in / 2out"};
constexpr const wchar_t* modeCodes[] = {L"32/32",L"16/16",L"32/8",L"8/32",L"8/8",L"2/2"};
constexpr const wchar_t* protocols[] = {L"Mackie Ctrl",L"HUI"};
constexpr const wchar_t* midiPorts[] = {L"MIDI I/O",L"Card MIDI"};
constexpr const wchar_t* midiOptions[] = {L"MIDI In/Out",L"Card MIDI",L"USB In/Out",L"RTP MIDI",L"MIDI Scene Recall"};
struct NetworkField { const wchar_t* label; const wchar_t* code; };
constexpr NetworkField netFields[] = {{L"IP Address",L"IP"},{L"Subnet Mask",L"Mask"},{L"Gateway",L"GW"}};
constexpr const wchar_t* clocks[] = {L"Local",L"AES50A",L"AES50B",L"X-USB"};
constexpr const wchar_t* initTargets[] = {L"Console",L"Show Data",L"Libraries"};
constexpr const wchar_t* rates[] = {L"48.0 kHz",L"44.1 kHz"};
constexpr const wchar_t* timeFields[] = {L"Hour",L"Minute",L"Day",L"Month",L"Year"};
static_assert(std::size(timeFields) == int(rackart::TimeField::count));
constexpr const char* snippets[] = {"","BD","KickDrum","BassDrum","Synth BD","SD","SnareDrum","FatSnare","Piccolo SD","Tom","HighTom"};
constexpr const char* alphabets[] = {"ABCDEFGHIJKLMNOPQRSTUVWXYZ ","abcdefghijklmnopqrstuvwxyz ","0123456789-_/+. "};

wstring wideText(const std::string& s) { return {s.begin(),s.end()}; }
wstring gainText(int tenths) {
    wchar_t buffer[16];
    swprintf_s(buffer,L"%+.1f",tenths/10.);
    return buffer;
}
void frame(lcd::Canvas& c,int x,int y,int w,int h,DWORD color,int width = 2) {
    c.box(x,y,w,width,color);
    c.box(x,y+h-width,w,width,color);
    c.box(x,y,width,h,color);
    c.box(x+w-width,y,width,h,color);
}
void field(lcd::Canvas& c,int x,int y,int w,const wstring& text,bool selected = false) {
    c.box(x,y,w,18,c.colors.border);
    c.box(x+1,y+1,w-2,16,selected ? c.colors.amber : c.colors.paper);
    c.text(text,x+1,y,w-2,18,15,c.colors.textInk);
}
wstring macText(const std::array<int,6>& mac) {
    wchar_t buffer[32];
    swprintf_s(buffer,L"%02X:%02X:%02X:%02X:%02X:%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    return buffer;
}

}

SYSTEMTIME Rack::consoleTime() const {
    SYSTEMTIME local{};
    GetLocalTime(&local);
    return rackart::shiftedTime(local, setup.clockOffsetMinutes, setup.clockSeconds);
}

void Rack::enterSetupTab() {
    bus413=0;
    setupMessage.clear();
    clockEditing = calendarEditing = false;
    setupChoices = {};
    confirmingInit = editingName = false;
    setup.addressDraft.reset();
    setupStrip = displayStrip;
}

void Rack::confirmInit(bool yes,x32::Mixer& m) {
    if (yes && initTarget==0) {
        x32::Mixer initial;
        initial.rateIndex=m.rateIndex;
        initial.cardMode=m.cardMode;
        m=std::move(initial);
        const x32::ConsoleSetup defaults;
        setup.linkPreferences=defaults.linkPreferences;
        setup.strips=defaults.strips;
        setup.busPreset=defaults.busPreset;
        syncSource(m);
    }
    if (yes && initTarget==1) restoreShow({},false);
    if (yes && initTarget==2) restoreLibrary(x32::factoryLibrary());
    enterSetupTab();
}

void Rack::editSetup(int enc,int steps,bool push,x32::Mixer& m) {
    if (profile==lcd::Profile::v4_13) editSetup413(enc,steps,push,m);
    else editSetupControl(tab,enc,steps,push,m);
}

void Rack::editSetupControl(int pageIndex,int enc,int steps,bool push,x32::Mixer& m) {
    auto adjust = [&](int& v,int high,int low = 0) { v = std::clamp(v+steps,low,high); };
    auto choose = [&](int& value,int high) {
        auto& pending = setupChoices[enc];
        if (push) {
            value = pending.value_or(value);
            pending.reset();
        } else pending = std::clamp(pending.value_or(value)+steps,0,high);
    };
    if (confirmingInit) {
        if (profile==lcd::Profile::v4_13 && push && (enc==0 || enc==5)) confirmInit(enc==5,m);
        return;
    }
    switch (pageIndex) {
    case 0:
        if (enc == 0) {
            if (push) setup.preferences ^= 1 << setupPreference;
            else adjust(setupPreference,8);
        } else if (enc == 1) {
            if (push) setup.linkPreferences ^= 1 << setupLink;
            else adjust(setupLink,4);
        } else if (enc == 2) {
            m.lcr = push ? !m.lcr : steps > 0;
        } else if (!push) adjust(setup.display[enc-3],100,1);
        else if (enc == 5) consoleLocked = true;
        else if (enc == 4) shutdownScreen = true;
        break;
    case 1:
        if (enc == 0) {
            if (push) confirmingInit = true;
            else if (!push) adjust(initTarget,2);
        } else if (enc == 1) {
            const int previous = m.rateIndex;
            choose(m.rateIndex,1);
            if (previous != m.rateIndex) restartForRateChange(m);
        } else if (enc == 2 && !push) adjust(setup.clockSource,3);
        else if (enc == 3) {
            if (push) timeField = (timeField + 1) % int(std::size(timeFields));
            else {
                SYSTEMTIME local{};
                GetLocalTime(&local);
                setup.clockOffsetMinutes = rackart::editedTimeOffset(local, setup.clockOffsetMinutes,
                                                                    rackart::TimeField(timeField), steps);
            }
        } else if (enc == 4) {
            choose(setup.busPreset,int(std::size(x32::busPresets))-1);
            if (push) {
                const auto taps = x32::busPresets[setup.busPreset].taps();
                for (int id=0; id<x32::busStrip; ++id) m.channels[id].taps = taps;
            }
        }
        break;
    case 2:
        if (enc == 0 && push) setup.remote ^= 1;
        if (enc == 1) choose(setup.protocol,1);
        if (enc == 4) choose(setup.midiPort,1);
        if (enc == 5) {
            if (push) setup.midiOptions ^= 1 << midiOption;
            else adjust(midiOption,4);
        }
        break;
    case 3:
        if (enc == 0) {
            if (push) {
                setup.setDhcp(!setup.dhcp);
            } else {
                const int before = networkField;
                adjust(networkField,int(std::size(netFields))-1);
                if (before != networkField) setup.addressDraft.reset();
            }
        } else if (!setup.dhcp) {
            if (enc >= 1 && enc <= 4 && !push) {
                if (!setup.addressDraft) setup.addressDraft = setup.addresses[networkField];
                adjust((*setup.addressDraft)[enc-1],255);
            } else if (enc == 5 && push && setup.addressDraft) {
                setup.assignAddress(networkField, *setup.addressDraft);
            }
        }
        break;
    case 4: {
        auto& strip = setup.strips[setupStrip];
        if (editingName) {
            if (enc == 3) {
                if (!push) adjust(nameCursor,int(nameDraft.size()));
                else if (nameCursor > 0) nameDraft.erase(--nameCursor,1);
            } else if (enc == 4) {
                if (!push) adjust(nameChar,int(std::char_traits<char>::length(alphabets[nameAlphabet]))-1);
                else if (nameDraft.size() < 12) nameDraft.insert(nameCursor++,1,alphabets[nameAlphabet][nameChar]);
            } else if (enc == 5) {
                if (push) { strip.name = nameDraft; editingName = false; }
                else { adjust(nameAlphabet,2); nameChar = 0; }
            }
        } else if (enc == 0 && !push) adjust(setupStrip,x32::stripCount-1);
        else if (enc == 1 && !push) {
            int hue = strip.color % 8;
            adjust(hue,7);
            strip.color = (strip.color & 8) + hue;
        }
        else if (enc == 2 && !push) adjust(strip.icon,x32::stripIconCount-1);
        else if (enc == 3) {
            if (push) strip.name = snippets[setupSnippet];
            else adjust(setupSnippet,int(std::size(snippets))-1);
        } else if (enc == 4 && push) {
            nameDraft = strip.name;
            nameCursor = int(nameDraft.size());
            nameAlphabet = nameChar = 0;
            editingName = true;
        }
        break;
    }
    case 5:
        if (enc == 0 && !push) adjust(preampBlock,15);
        else if (preampBlock < 2 && enc >= 1 && enc <= 4) {
            int input = 8*preampBlock + 4*layer + enc-1;
            if (push) m.phantom[input] = !m.phantom[input];
            else m.headAmp[input] = std::clamp(m.headAmp[input]+5*steps,-120,600);
        }
        break;
    case 6:
        if (enc == 1) choose(m.cardMode,5);
        break;
    }
}

namespace {
void drawGlobal(lcd::Canvas& c, const x32::ConsoleSetup& setup, bool lcr,
                int preference, int link, std::array<lcd::Encoder,6>& knobs) {
    constexpr const wchar_t* links[] = {L"Delay+HA Link",L"EQ Link",L"Dynamics Link",L"Mute/Fader Link",L"M/C depends"};
    c.panel(136,88,132,165);
    c.panel(268,88,131,165);
    c.panel(400,88,391,165);
    auto heading = [&](int x,int y,int width,const wchar_t* text) {
        c.text(text,x,y,width,22,14,c.colors.textInk,true,true);
    };
    heading(15,96,121,L"Confirm Pop-Ups");
    heading(15,189,121,L"View Preferences");
    heading(15,295,121,L"General Prefs");
    heading(144,96,122,L"Link Preferences");
    heading(282,96,113,L"Panning Mode");
    for (int i=0;i<int(std::size(prefs));++i)
        c.check(20,prefY[i]-8,prefs[i],setup.preferences & (1<<i),100);
    c.text(L"Bank",36,249,88,17,14,c.colors.textInk,false,true);
    frame(c,16,prefY[preference]-10,115,preference==4 ? 35 : 20,c.colors.amber);
    for (int i=0;i<int(std::size(links));++i)
        c.check(146,linkY[i]-8,links[i],setup.linkPreferences & (1<<i),107);
    c.text(L"on Main L/R",161,216,103,17,14,c.colors.textInk,false,true);
    frame(c,141,linkY[link]-10,123,link==4 ? 35 : 20,c.colors.amber);
    for (int i=0;i<2;++i) {
        int y = i ? 170 : 133;
        c.ellipse(286,y-5,10,10,lcr==bool(i) ? c.colors.amber : c.colors.face,c.colors.ink);
        c.text(i ? L"LCR enable" : L"LR + Mono",302,y-10,90,20,14,c.colors.textInk,false,true);
    }
    c.text(L"(default)",302,141,90,15,13,c.colors.textInk,false,true);
    frame(c,280,lcr ? 158 : 122,110,lcr ? 24 : 36,c.colors.amber);
    c.text(L"Display Adjustments",401,94,388,26,16,c.colors.textInk,true);
    c.line(401,122,789,122,c.colors.border);
    const wchar_t* displays[] = {L"LEDs",L"Main Display",L"Channel Display"};
    for (int i=0;i<3;++i) {
        int x = 401+130*i;
        if (i) c.line(x,122,x,252,c.colors.border);
        auto value = std::to_wstring(setup.display[i]);
        float pos = setup.display[i]/100.f;
        c.text(displays[i],x,128,130,21,15);
        c.readout(value,x+39,151,52);
        c.dial(x+65,195,20,pos);
        c.text(i==2 ? L"Contrast" : L"Brightness",x,215,130,26,15);
        const wchar_t* actions[] = {L"",L"Safe Shutdown",L"Lock Console"};
        knobs[3+i] = {i==2 ? L"Contrast" : L"Bright",value,actions[i],pos};
    }
    const wchar_t* group = preference<3 ? L"Confirmation Pop-Ups" : preference<6 ? L"View Preference" : L"General Preference";
    c.text(wstring(group)+L":  \""+prefs[preference]+L"\"",166,264,610,26,14,c.colors.textInk,false,true);
    if (preference==5) {
        c.text(L"[ON]  Moving a fader automatically selects the corresponding channel.",166,295,615,25,14,c.colors.textInk,false,true);
        c.text(L"[OFF] Use the SELECT buttons to select a channel.",166,326,615,25,14,c.colors.textInk,false,true);
    }
    knobs[0] = {L"Select",prefCodes[preference],L"Set",preference/8.f,bool(setup.preferences & (1<<preference))};
    knobs[1] = {L"Select",linkCodes[link],L"Set",link/4.f,bool(setup.linkPreferences & (1<<link))};
    knobs[2] = {L"Select",lcr ? L"LCR" : L"LR+M",L"Set",float(lcr),true};
}

void drawCard(lcd::Canvas& c, int mode, int cursor, std::array<lcd::Encoder,6>& knobs) {
    c.text(L"X-USB   32in/32out USB Card",95,102,211,20,13,c.colors.textInk,true);
    c.panel(97,123,208,42,c.colors.well,3);
    c.panel(110,127,182,34,c.colors.background,3);
    for (int x : {103,298}) c.ellipse(x-2,142,4,4,c.colors.paper,c.colors.border);
    c.text(L"X-USB",128,129,84,28,18,c.colors.paper,true,false,true);
    c.ellipse(214,149,4,4,c.colors.cardLed,c.colors.border);
    c.panel(229,135,18,19,c.colors.paper,3);
    c.box(232,139,12,10,c.colors.well);
    c.panel(133,211,136,149);
    c.text(L"Configuration",134,215,134,25,15,c.colors.textInk,true);
    for (int i=0;i<int(std::size(modes));++i)
        field(c,151,242+17*i,99,modes[i],i==cursor);
    knobs[1] = {L"Select",modeCodes[cursor],L"Set",cursor/5.f,cursor!=mode};
}

void drawPreamps(lcd::Canvas& c,const x32::Mixer& m,int block,int layer,std::array<lcd::Encoder,6>& knobs) {
    c.text(L"Preamp Blocks",12,91,126,21,15,c.colors.textInk,true);
    c.text(L"Preamp Controls",151,91,235,21,15,c.colors.textInk,true,true);
    c.text(L"Connected Devices",659,91,131,21,14,c.colors.textInk,true);
    for (int i=0;i<16;++i)
        field(c,16,113+17*i,120,x32::bankName(x32::Bank(i)),i==block);
    c.panel(143,118,513,265);
    for (int i=0;i<2;++i) {
        c.panel(663,118+136*i,121,128);
        c.text(i ? L"AES50 B" : L"AES50 A",670,121+136*i,108,22,15,c.colors.textInk,true,true);
    }
    bool local = block<2;
    if (!local) c.text(L"(no preamp available)",155,241,488,23,14);
    frame(c,151,124+140*layer,491,116,c.colors.amber);
    int first = (block<4 ? block : (block-4)%6)*8;
    for (int i=0;i<8;++i) {
        int x=161+130*(i%4), y=130+140*(i/4);
        int gain=local ? m.headAmp[8*block+i] : 0;
        bool phantom=local && m.phantom[8*block+i];
        float position=(gain+120)/720.f;
        c.panel(x,y,83,104);
        c.text(std::to_wstring(first+i+1),x,y+1,20,20,14);
        c.readout(gainText(gain),x+21,y+1,56);
        c.dial(x+48,y+45,17,position);
        c.text(L"A/D-Gain",x,y+62,83,20,14);
        c.badge(L"+48V",x+17,y+82,54,phantom);
        if (i/4==layer) knobs[1+i%4]={L"Gain",gainText(gain),L"+48V",position,phantom,{},{},L"dB"};
    }
    wstring prefix = block<4 ? L"L" : block<10 ? L"A" : L"B";
    knobs[0]={L"Select",prefix+std::to_wstring(first+1)+L"...",{},block/15.f};
}

} // namespace

void Rack::drawSetup(lcd::Canvas& c,const x32::Mixer& m,const SYSTEMTIME& now) const {
    drawTabs(c);
    c.pageBody();
    std::array<lcd::Encoder,6> knobs{};
    auto candidate = [&](int enc,int value) { return setupChoices[enc].value_or(value); };
    auto title = [&](int x,int w,const wchar_t* t) { c.text(t,x,94,w,26,16,c.colors.textInk,true); };
    if (tab == 0) drawGlobal(c,setup,m.lcr,setupPreference,setupLink,knobs);
    else if (tab == 6) drawCard(c,m.cardMode,candidate(1,m.cardMode),knobs);
    else if (tab == 5) drawPreamps(c,m,preampBlock,layer,knobs);
    else if (tab == 4) {
        c.text(L"Scribble Strip Setup",44,95,260,28,16,c.colors.textInk,true,true);
        c.panel(21,147,645,233);
        c.text(L"Channel",30,162,100,24,15,c.colors.textInk,true);
        c.text(L"Color",156,162,100,24,15,c.colors.textInk,true);
        c.text(L"Icon",281,162,92,24,15,c.colors.textInk,true);
        c.text(L"Snippets",406,162,120,24,15,c.colors.textInk,true);
        c.text(L"Name",544,162,110,24,15,c.colors.textInk,true);
        const auto& strip = setup.strips[setupStrip];
        int first = std::clamp(setupStrip-5,0,x32::stripCount-11);
        for (int row=0;row<11;++row) {
            int id = first+row;
            auto label = id < 32 ? L"Channel "+x32::channelNumber(id) : x32::stripName(id);
            field(c,30,187+17*row,100,label,id==setupStrip);
        }
        for (int i=0;i<8;++i) c.box(156,191+16*i,101,16,stripColors[i]);
        int hue = strip.color % 8;
        frame(c,155,190+16*hue,103,18,c.colors.ink);
        c.box(279,224,98,151,c.colors.face);
        constexpr int visibleIcons = 4;
        int firstIcon = std::clamp(strip.icon-1,0,x32::stripIconCount-visibleIcons);
        for (int row=0;row<visibleIcons;++row) {
            int i = firstIcon+row;
            int y = 227+row*37;
            c.box(282,y,91,36,c.colors.tab);
            c.stripIcon(i,309,y+3);
            if (i==strip.icon) frame(c,280,y-2,95,40,c.colors.amber);
        }
        for (int i=0;i<int(std::size(snippets));++i)
            field(c,406,187+17*i,120,wideText(snippets[i]),i==setupSnippet);
        field(c,544,187,110,wideText(strip.name));
        knobs[0]={L"Select",x32::stripName(setupStrip),{},setupStrip/float(x32::stripCount-1)};
        knobs[1]={L"Select",{},{},hue/7.f};
        knobs[2]={L"Select",std::to_wstring(x32::stripIconNumber(strip.icon)),{},strip.icon/float(x32::stripIconCount-1)};
        knobs[3]={L"Select",{},L"Select",setupSnippet/float(std::size(snippets)-1)};
        knobs[4]={{},{},L"Edit"};
        if (editingName) {
            c.panel(18,133,763,247,c.colors.face);
            c.box(20,135,759,25,c.colors.border);
            c.text(L"edit name",20,135,759,25,18,c.colors.textInk,true,false,true);
            c.text(L"Name",270,171,130,21,16,c.colors.textInk,true);
            field(c,236,198,200,wideText(nameDraft.substr(0,nameCursor))+L"|"+wideText(nameDraft.substr(nameCursor)));
            const std::string letters = alphabets[nameAlphabet];
            for (int i=0;i<int(letters.size());++i)
                field(c,450+i%5*25,179+i/5*25,25,wideText(letters.substr(i,1)),i==nameChar);
            c.text(L"Character Set",596,169,161,22,16,c.colors.textInk,true);
            const wchar_t* sets[] = {L"A-Z",L"a-z",L"0-9 / ( )"};
            for (int i=0;i<3;++i) field(c,610,196+17*i,132,sets[i],i==nameAlphabet);
            knobs[3]={L"Cursor",{},L"Backspace",nameCursor/12.f};
            knobs[4]={L"Character",{},L"Set",nameChar/float(letters.size()-1)};
            knobs[5]={L"Select",{},L"Exit",nameAlphabet/2.f};
        }
    } else if (tab == 1) {
        const int xs[] = {10,137,269,399,533};
        for (int i=1;i<5;++i) c.box(xs[i]-3,90,3,298,c.colors.border);
        c.text(L"Version "+wideText(X32_VERSION),12,94,117,26,16,c.colors.textInk,true);
        title(138,128,L"Sample Rate"); title(269,127,L"Synchronization");
        title(399,132,L"Time/Date"); title(533,251,L"Bus Pre-Configuration");
        const int pendingRate = candidate(1,m.rateIndex);
        for (int i=0;i<2;++i) field(c,151,123+17*i,100,rates[i],i==m.rateIndex);
        if (pendingRate!=m.rateIndex) frame(c,150,122+17*pendingRate,102,19,c.colors.amber);
        int clock = setup.clockSource, preset = candidate(4,setup.busPreset);
        for (int i=0;i<4;++i) field(c,283,123+17*i,100,clocks[i],i==clock);
        const int timeValues[] = {now.wHour,now.wMinute,now.wDay,now.wMonth,now.wYear};
        for (int i=0;i<2;++i) {
            wchar_t digits[4]; swprintf_s(digits,L"%02d",timeValues[i]);
            c.text(digits,416+i*52,121,52,48,32,c.colors.textInk);
        }
        c.text(L":",460,121,17,48,32,c.colors.textInk);
        for (int i=2;i<5;++i) {
            int y = 164+(i-2)*37;
            c.text(timeFields[i],410,y,53,40,15,c.colors.textInk);
            c.text(std::to_wstring(timeValues[i]),459,y,68,40,i==4 ? 25 : 31,c.colors.textInk);
        }
        if (timeField<2) frame(c,419+timeField*52,126,45,38,c.colors.amber);
        else frame(c,461,166+(timeField-2)*37,63,36,c.colors.amber);
        for (int i=0;i<3;++i) field(c,18,288+17*i,112,initTargets[i],i==initTarget);
        const auto& scheme = x32::busPresets[preset];
        const auto taps = scheme.taps();
        const bool applied = std::all_of(m.channels.begin(),m.channels.begin()+x32::busStrip,
                                        [&](const auto& ch){ return ch.taps==taps; });
        for (int i=0;i<int(std::size(x32::busPresets));++i)
            field(c,668,115+i*17,23,std::to_wstring(i+1),i==preset);
        if (!applied) c.text(L"Preview",696,115+17*preset,88,18,14,c.colors.textInk,false,true);
        const wchar_t* types[] = {L"pre (post EQ)",L"subgroup",L"post Fader"};
        const int counts[] = {scheme.pre,scheme.subgroups,scheme.post()};
        for (int i=0;i<3;++i) {
            const int x = 552+29*i;
            c.verticalText(types[i],x+6,200,85,18);
            c.text(std::to_wstring(counts[i]),x,201,29,25,17,c.colors.textInk,true);
        }
        for (int pair=0;pair<8;++pair) {
            int group = taps[pair]==x32::Tap::postEq ? 0 : taps[pair]==x32::Tap::subgroup ? 1 : 2;
            int y = 232+18*pair;
            c.box(553+29*group,y+2,26,13,c.colors.amber);
            c.text(L"Bus "+std::to_wstring(1+2*pair)+L"–"+std::to_wstring(2+2*pair),645,y,105,18,14,c.colors.textInk,false,true);
        }
        knobs[0]={L"Initialize",initTargets[initTarget],L"Initialize",initTarget/2.f};
        knobs[1]={L"Sample Rate",rates[pendingRate],L"Set",float(pendingRate),pendingRate!=m.rateIndex};
        knobs[2]={L"Sync",clocks[clock],{},clock/3.f};
        knobs[3]={timeFields[timeField],std::to_wstring(timeValues[timeField]),L"Select"};
        knobs[4]={L"Bus Config",std::to_wstring(preset+1),L"Set",preset/4.f,!applied};
        if (confirmingInit) {
            c.panel(162,186,476,97,c.colors.border);
            c.text(wstring(L"Initialize ") + initTargets[initTarget] + L"?",166,191,468,40,21,c.colors.paper,true);
            if (profile==lcd::Profile::v4_13) {
                knobs={};
                knobs[0].button=L"Cancel";
                knobs[5].button=L"Confirm";
            } else c.text(L"PAGE LEFT: No                 PAGE RIGHT: Yes",166,235,468,34,16,c.colors.paper);
        }
    } else if (tab == 2) {
        title(15,129,L"Remote Section"); title(150,145,L"Protocol");
        title(536,120,L"Interface"); title(663,124,L"MIDI In/Out");
        for (int x : {139,529,659}) c.box(x,90,3,298,c.colors.border);
        c.badge(L"Enable",26,313,100,setup.remote!=0);
        int proto = candidate(1,setup.protocol), port = candidate(4,setup.midiPort);
        for (int i=0;i<2;++i) {
            field(c,151,129+17*i,118,protocols[i],i==proto);
            field(c,536,129+17*i,116,midiPorts[i],i==port);
        }
        for (int i=0;i<5;++i) {
            c.check(668,127+23*i,midiOptions[i],setup.midiOptions & (1<<i),105);
        }
        frame(c,664,126+23*midiOption,121,22,c.colors.amber);
        knobs[0]={{},{},L"Enable",-1,setup.remote!=0};
        knobs[1]={L"Select",protocols[proto],L"Set",float(proto),proto!=setup.protocol};
        knobs[4]={L"Select",midiPorts[port],L"Set",float(port),port!=setup.midiPort};
        knobs[5]={L"Select",L"MIDI",L"Set",midiOption/4.f,bool(setup.midiOptions & (1<<midiOption))};
    } else {
        constexpr int tableX=134, tableY=94, tableWidth=532, rowHeight=80;
        constexpr int octetWidth=52, octetPitch=132;
        const auto& selected = setup.addressDraft ? *setup.addressDraft : setup.addresses[networkField];
        for (int i=0;i<int(std::size(netFields));++i) {
            const int y = tableY+i*rowHeight;
            frame(c,tableX,y,tableWidth,rowHeight+1,c.colors.border,1);
            c.text(netFields[i].label,tableX+14,y+3,tableWidth-28,24,15,c.colors.textInk,true,true);
            const auto& row = i==networkField ? selected : setup.addresses[i];
            for (int j=0;j<int(row.size());++j) {
                const int x = tableX+40+j*octetPitch;
                c.box(x,y+43,octetWidth,21,c.colors.border);
                c.box(x+1,y+44,octetWidth-2,19,setup.dhcp ? c.colors.face : c.colors.paper);
                c.text(std::to_wstring(row[j]),x,y+41,octetWidth,24,17,c.colors.textInk,true);
                if (j+1<int(row.size())) c.text(L".",x+octetWidth,y+41,octetPitch-octetWidth,24,18,c.colors.textInk,true);
            }
        }
        const int selectedY = tableY+networkField*rowHeight;
        if (setup.dhcp) frame(c,tableX,selectedY,tableWidth,rowHeight+1,c.colors.amber);
        else frame(c,tableX+18,selectedY+37,tableWidth-36,32,c.colors.amber);
        const auto mac = macText(setup.host.mac);
        wchar_t identifier[16];
        swprintf_s(identifier,L"X32-%02X-%02X-%02X",setup.host.mac[3],setup.host.mac[4],setup.host.mac[5]);
        const int footerY = tableY+int(std::size(netFields))*rowHeight+6;
        c.text(identifier,tableX,footerY,tableWidth/2,24,16,c.colors.textInk,false,true);
        c.textRight(L"MAC: "+mac,tableX+tableWidth/2,footerY,tableWidth/2,24,16);
        knobs[0]={L"Select",netFields[networkField].code,L"DHCP",networkField/float(std::size(netFields)-1),bool(setup.dhcp)};
        if (!setup.dhcp) {
            for (int j=0;j<int(selected.size());++j)
                knobs[j+1]={L"Edit",std::to_wstring(selected[j]),{},selected[j]/255.f};
            knobs[5]={{},{},L"Assign",-1,selected!=setup.addresses[networkField]};
        }
    }
    for (int i=0;i<int(knobs.size());++i) c.encoder(i,knobs[i]);
    if (tab==5) {
        for (int i=0;i<2;++i) {
            c.box(760+i*16,380,15,14,i==layer ? c.colors.paper : c.colors.well);
            c.text(std::to_wstring(i+1),760+i*16,379,15,16,13,i==layer ? c.colors.textInk : c.colors.paper,true);
        }
    }
}
