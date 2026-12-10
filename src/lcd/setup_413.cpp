#include "ui/rack.h"
#include "mix_labels.h"
#include "app/settings.h"
#include "app/show_store.h"
#include "console/console_clock.h"
#include "console/strip_icons.h"
#include <algorithm>
#include <cmath>

namespace {
using namespace lcd;
using std::wstring;
using std::to_wstring;
constexpr const wchar_t* systemActions[]={L"SHUTDOWN",L"REBOOT",L"UPDATE FW"};
constexpr const wchar_t* resetActions[]={L"CONSOLE",L"SHOW DATA",L"LIBRARIES",L"FACTORY RST",L"EXPORT",L"RESTORE",L"CREATE"};
constexpr const wchar_t* sources[]={L"Internal",L"AES50 A",L"AES50 B",L"Exp. Card"};
constexpr const wchar_t* rateLabels[]={L"48.0",L"44.1"};
constexpr const wchar_t* cardModes[]={L"32/32",L"16/16",L"32/8",L"8/32",L"8/8",L"2/2"};
constexpr const char* names[]={"","Kick","BD","BassDrum","SubKick","Synth BD","TriggerKick","Snare","SD","Piccolo SD"};
constexpr const wchar_t* prefs[]={L"General",L"Overwrite",L"Scene Load",L"Return to Last",L"Follow Bank",L"Fader Select",L"Scene Go Next",L"Safe Main lvls",L"12h Clock Mode",L"Hard Mutes",L"DCA Groups",L"Invert LEDs",L"Cues",L"Scenes",L"Snippets",L"USB 2-Track",L"LIVE 32-Track"};
constexpr const wchar_t* prefCodes[]={L"Gen",L"Ovr",L"ScLd",L"Last",L"Bank",L"Fdr",L"Next",L"Safe",L"12h",L"Hard",L"DCA",L"LED",L"Cues",L"Scen",L"Snip",L"USB",L"Live"};
constexpr const wchar_t* links[]={L"Delay+HA Link",L"EQ Link",L"Dynamics Link",L"Fdr+Mute Link",L"M/C master lvl",L"LR + Sub",L"LCR"};
constexpr const wchar_t* midi[]={L"MIDI In/Out",L"Card MIDI",L"Prog. Change",L"Fader pos CC",L"Ch. Mute CC",L"Ch. Pan CC",L"OSC over MIDI Sysex",L"Prog. Change",L"Fader pos CC",L"Ch. Mute CC",L"Ch. Pan CC",L"X-TOUCH over MIDI",L"X-TOUCH over Ethernet"};
constexpr const wchar_t* options[]={L"Lock Stagebox",L"HA Gain Split",L"AES50 Port A",L"AES50 Port B"};
constexpr x32::BusPreset presets413[]={{16,0},{0,0},{8,0},{10,0},{8,4},{6,6},{4,8}};
constexpr const wchar_t* networkLabels[]={L"IP ADDRESS",L"SUBNET MASK",L"GATEWAY"};
bool preference(const x32::ConsoleSetup& s,int i) {
    if (i<8) return s.preferences & (1<<i);
    if (i<12) return s.extraPreferences & (1<<(i-8));
    if (i<15) return ((s.extraPreferences>>4)&3)==i-12;
    return ((s.extraPreferences>>6)&1)==i-15;
}
// The LCD groups receive and transmit separately. ioenable interleaves them.
constexpr int midiBits[]={0,1,3,5,7,9,11,4,6,8,10,12,13};
static_assert(std::size(midiBits)==std::size(midi));
bool midiEnabled(const x32::ConsoleSetup& s,int i) {
    return s.midiIoEnable() & (1<<midiBits[i]);
}
wstring gain(int value) {
    wchar_t text[20]; swprintf_s(text,L"%+.1f",value/10.); return text;
}
wstring digits(int value) {
    wchar_t text[12]; swprintf_s(text,L"%02d",value); return text;
}
}

void Rack::confirmSetup413(x32::Mixer& m) {
    confirmingInit=false;
    if (initTarget<3) {confirmInit(true,m);return;}
    if (initTarget==3) {
        const auto host=setup.host;
        const bool link=setup.networkLink;
        setup={};setup.host=host;setup.networkLink=link;setup.refreshNetwork();
        m={};restoreShow({},false);restoreLibrary(x32::factoryLibrary());restartForRateChange(m);
    } else if (initTarget==7) shutdownScreen=true;
    else if (initTarget==8) restartForRateChange(m);
    else if (initTarget==4 || initTarget==5) {
        if (presetUsb.empty()) {setupMessage=L"No USB drive";return;}
        const auto folder=presetUsb/L"X32Rack Backup";
        try {
            if (initTarget==4) {
                const auto stage=presetUsb/L"X32Rack Backup.partial";
                if (std::filesystem::exists(folder) || !std::filesystem::create_directory(stage)) {
                    setupMessage=L"Backup folder already exists";return;
                }
                try {
                    Settings snapshot;snapshot.view.setup=setup;snapshot.mixer=m;
                    x32::writeSceneFile(stage/"console.settings",encodeSettings(snapshot));
                    std::filesystem::create_directory(stage/"Show");
                    x32::ShowStore(stage/"Show").save(show);
                    x32::writeSceneFile(stage/"library.x32lib",x32::encodeLibrary(presets));
                    std::filesystem::rename(stage,folder);
                } catch (...) {std::filesystem::remove_all(stage);throw;}
                setupMessage=L"Backup complete";
            } else {
                auto snapshot=decodeSettings(x32::readSceneFile(folder/"console.settings"));
                auto bank=x32::decodeLibrary(x32::readSceneFile(folder/"library.x32lib"));
                auto restored=x32::ShowStore(folder/"Show").openExisting();
                const bool changedRate=m.rateIndex!=snapshot.mixer.rateIndex;
                snapshot.view.setup.networkLink=setup.networkLink;
                setup=std::move(snapshot.view.setup);setup.refreshNetwork();m=std::move(snapshot.mixer);
                restoreShow(std::move(restored),true);restoreLibrary(std::move(bank));syncSource(m);
                if (changedRate) restartForRateChange(m);
                setupMessage=L"Backup restored";
            }
        } catch (const std::exception&) {setupMessage=L"Backup file error";}
    }
}

void Rack::editSetup413(int enc,int steps,bool push,x32::Mixer& m) {
    auto move=[&](int& value,int last){value=std::clamp(value+steps,0,last);};
    if (!setupMessage.empty()) {if (push && enc==5) setupMessage.clear();return;}
    if (confirmingInit) {
        if (push && enc==0) confirmingInit=false;
        if (push && enc==5) confirmSetup413(m);
        return;
    }
    if (tab==0) {
        if (enc==0 || enc==2) {
            int& action=enc==0 ? systemAction : resetAction;
            if (!push) move(action,enc==0 ? 2 : 6);
            else if ((enc==0 && action==2) || (enc==2 && action==6)) setupMessage=L"Unavailable in emulator";
            else {initTarget=enc==0 ? 7+action : action;confirmingInit=true;}
        } else if (enc==1) {
            if (!push) move(audioField,5);
            else if (audioField<2) {
                setupChoices[1]=audioField;
                editSetupControl(1,1,0,true,m);
            } else setup.clockSource=audioField-2;
        } else if (enc==5) {
            if (push) brightnessField^=1;
            else editSetupControl(0,brightnessField ? 3 : 4,steps,false,m);
        } else {
            const bool date=enc==4;
            int& field=date ? calendarField : clockField;
            bool& edit=date ? calendarEditing : clockEditing;
            if (push) edit=!edit;
            else if (!edit) move(field,2);
            else {
                SYSTEMTIME local{};GetLocalTime(&local);
                local=rackart::shiftedTime(local,0,setup.clockSeconds);
                if (!date && field==2) {
                    const int offset=setup.clockSeconds+std::clamp(int(local.wSecond)+steps,0,59)-local.wSecond;
                    setup.clockOffsetMinutes+=offset/60;
                    setup.clockSeconds=offset%60;
                }
                else setup.clockOffsetMinutes=rackart::editedTimeOffset(local,setup.clockOffsetMinutes,
                    rackart::TimeField(field+(date ? 2 : 0)),steps);
            }
        }
    } else if (tab==1) {
        if (enc==1) {
            int& i=preference413;
            if (!push) move(i,int(std::size(prefs))-1);
            else if (i<8) setup.preferences^=1<<i;
            else if (i<12) setup.extraPreferences^=1<<(i-8);
            else if (i<15) setup.extraPreferences=(setup.extraPreferences&~48)|((i-12)<<4);
            else setup.extraPreferences=(setup.extraPreferences&~64)|((i-15)<<6);
        } else if (enc==3) {
            if (!push) move(link413,6);
            else if (link413<5) setup.linkPreferences^=1<<link413;
            else m.lcr=link413==6;
        } else if (enc==4) {
            if (!push) move(bus413,int(std::size(presets413)));
            else if (bus413) {
                const auto taps=presets413[bus413-1].taps();
                for (int id=0;id<x32::busStrip;++id) m.channels[id].taps=taps;
                for (int i=0;i<int(std::size(x32::busPresets));++i)
                    if (x32::busPresets[i].taps()==taps) setup.busPreset=i;
                bus413=0;
            }
        }
    } else if (tab==2 && enc==4) {
        if (!push) move(midi413,int(std::size(midi))-1);
        else setup.setMidiIoEnable(setup.midiIoEnable()^(1<<midiBits[midi413]));
    } else if (tab==4 && !editingName) {
        auto& strip=setup.strips[setupStrip];
        if (enc==0 || (enc==1 && !push)) editSetupControl(tab,enc,steps,push,m);
        else if (enc==1) strip.color^=8;
        else if (enc==2 || enc==3) {
            auto& pending=setupChoices[2];
            if (push) {strip.icon=pending.value_or(strip.icon);pending.reset();}
            else pending=std::clamp(pending.value_or(strip.icon)+steps*(enc==2 ? 1 : 3),0,x32::stripIconCount-1);
        } else if (enc==4) {
            if (push) strip.name=names[namePreset];
            else move(namePreset,int(std::size(names))-1);
        } else if (push) editSetupControl(tab,4,0,true,m);
        if (enc==0) setupChoices[2].reset();
    } else if (tab==5 && enc==0 && push) layer^=1;
    else if (tab==5 && enc==5) {
        if (!push) move(preampOption,3);
        else if (!preampOption) setup.preferences^=1<<8;
        else setup.preampOptions^=1<<(preampOption-1);
    } else if (tab>=3) editSetupControl(tab,enc,steps,push,m);
}


void Rack::drawSetup413(Gdiplus::Graphics& g,Canvas& c,const x32::Mixer& m,const SYSTEMTIME& now) const {
    namespace type=lcd::type413;
    const auto& p=c.colors;
    c.box(0,79,800,318,p.face);
    Encoders keys{};
    auto label=[&](int x,int y,int w,int h,const wstring& s,bool left=false) {
        c.text(s,x,y,w,h,type::label,p.paper,left);
    };
    auto title=[&](int x,int y,int w,const wchar_t* s,bool light=false) {
        c.box(x,y,w,25,light?p.choiceField:p.tab);
        c.text(s,x,y,w,25,type::compactHeading,light?p.ink:p.paper);
    };
    auto row=[&](int x,int y,int w,int h,const wstring& s,bool focus,bool applied) {
        listRowFrame413(c,x,y,w,h,focus,applied);label(x,y,w,h,s);
    };
    auto outline=[&](int x,int y,int w,int h,DWORD color,int stroke=2) {
        c.box(x,y,w,stroke,color);c.box(x,y+h-stroke,w,stroke,color);
        c.box(x,y,stroke,h,color);c.box(x+w-stroke,y,stroke,h,color);
    };
    auto radioMark=[&](int x,int y,bool on) {
        c.ellipse(x,y,14,14,on?p.amber:p.tab,p.border);
        if (on) {
            c.line(x+3,y+7,x+6,y+10,p.ink,1.5f);
            c.line(x+6,y+10,x+11,y+4,p.ink,1.5f);
        }
    };
    auto check=[&](int x,int y,int w,const wchar_t* s,bool on,bool focus,bool radio=false) {
        if (focus) outline(x,y,w,22,p.amber);
        if (radio) radioMark(x+5,y+4,on);
        else {
            outline(x+5,y+5,13,13,p.tab,1);
            if (on) c.box(x+7,y+7,9,9,p.amber);
        }
        label(x+22,y,w-22,22,s,true);
    };
    if (tab==0) {
        title(7,84,122,L"FIRMWARE");c.box(7,113,122,155,p.tab);
        c.text(L"VERSION",22,118,60,21,type::caption,p.paper);
        c.text(L"4.13",82,118,29,21,type::caption,p.amber);
        constexpr const wchar_t* revisions[]={L"8ch in C1",L"8ch out A1",L"rack A0.10",L"x-usb A3"};
        for (int i=0;i<int(std::size(revisions));++i)
            c.text(revisions[i],8,135+14*i,120,16,type::detail,p.border);
        c.text(L"Emulator " X32_VERSION,8,243,120,22,type::detail,p.paper);
        title(7,277,122,L"SYS CONTROL");title(140,84,122,L"AUDIO SETTINGS");
        title(140,114,122,L"SAMPLE RATE",true);title(140,250,122,L"CLOCK SOURCE",true);
        auto actionRow=[&](int x,int y,int w,const wchar_t* text,bool selected) {
            c.box(x,y,w,26,selected?p.amber:p.well);
            c.text(text,x,y,w,26,type::label,selected?p.ink:p.paper);
        };
        for (int i=0;i<3;++i) actionRow(7,306+i*26,122,systemActions[i],i==systemAction);
        for (int i=0;i<6;++i) {
            int y=i<2 ? 145+24*i : 282+(i-2)*24;
            label(145,y,92,24,i<2 ? wstring(rateLabels[i])+L" kHz" : sources[i-2],true);
            bool on=i<2 ? m.rateIndex==i : setup.clockSource==i-2;
            radioMark(239,y+5,on);
            if (i==audioField) outline(140,y,122,25,p.amber);
        }
        title(273,84,121,L"RESET");title(273,231,121,L"BACKUP");title(273,327,121,L"CUSTOM BOOT");
        for (int i=0;i<7;++i) actionRow(273,i<4 ? 113+26*i : i<6 ? 261+26*(i-4) : 357,
            121,resetActions[i],i==resetAction);
        title(402,84,262,L"TIME | DATE");
        const int values[]={now.wHour,now.wMinute,now.wSecond,now.wDay,now.wMonth,now.wYear};
        const wchar_t* fields[]={L"HOUR",L"MIN",L"SEC",L"DAY",L"MONTH",L"YEAR"};
        for (int side=0;side<2;++side) {
            int x=408+129*side;
            int cx=x+53;
            if (side) {
                outline(cx-11,120,23,19,p.paper);
                c.box(cx-11,125,23,2,p.paper);
                for (int j:{-6,5}) c.box(cx+j,116,3,7,p.paper);
            } else {
                c.ellipse(cx-10,117,21,21,p.face,p.paper);
                c.line(cx,120,cx,128,p.paper,2);c.line(cx,128,cx+6,125,p.paper,2);
            }
            for (int j=0;j<3;++j) {
                int i=side*3+j,y=152+39*j;
                bool selected=j==(side ? calendarField : clockField);
                bool editing=selected && (side ? calendarEditing : clockEditing);
                DWORD ink=editing?p.ink:p.paper;
                DWORD fill=editing ? p.choiceField : selected ? p.face : p.well;
                c.box(x,y,121,40,fill);
                outline(x,y,121,40,p.border);
                c.text(fields[i],x+6,y,58,39,type::label,ink,true);
                c.textRight(digits(values[i]),x+46,y,70,39,24,ink,true);
            }
            label(x,276,120,25,(side?calendarEditing:clockEditing)?L"PUSH TO EXIT":L"PUSH TO EDIT");
        }
        for (int i=0;i<2;++i) {
            int y=88+i*101;
            if (brightnessField==i) outline(671,y,119,97,p.amber,3);
            c.dial(730,y+31,20,setup.display[1-i]/100.f,0,4,p.paper);
            label(672,y+55,116,46,i?L"LED\nBRIGHTNESS":L"MAIN LCD\nBRIGHTNESS");
        }
        keys[0]={L"Select",{},L"GO"};keys[0].turnIcon=ActionIcon::select;
        keys[1]={L"Select",audioField<2?rateLabels[audioField]:sources[audioField-2],L"SET",-1,
            audioField<2 ? m.rateIndex==audioField : setup.clockSource==audioField-2};
        keys[2]={L"Select",{},L"SELECT"};keys[2].turnIcon=ActionIcon::select;
        keys[3]={L"Edit",{},L"SELECT"};keys[3].turnIcon=ActionIcon::clock;keys[4]=keys[3];
        int bright=setup.display[1-brightnessField];keys[5]={L"Bright",to_wstring(bright),L"SELECT",bright/100.f};
    } else if (tab==1) {
        const wchar_t* headings[]={L"POP-UP PREFS",L"SELECT PREFS",L"GENERAL PREFS",L"MUTE SYSTEM",L"SHOW VIEW",L"RECORDER VIEW"};
        for (int group=0;group<6;++group) {
            int x=7+134*(group/2),y=84+111*(group%2);title(x,y,122,headings[group]);
            for (int j=0;j<3 && group*3+j<int(std::size(prefs));++j) {
                int i=group*3+j;check(x,y+30+20*j,122,prefs[i],preference(setup,i),i==preference413,i>=12);
            }
        }
        if (!preference413) label(8,304,386,69,L"ⓘ  Enable confirmation pop-ups when:\n      - linking channels\n      - loading or importing presets, scenes, etc.",true);
        title(408,84,137,L"LINK PREFS");title(408,242,137,L"PANNING MODE");
        for (int i=0;i<7;++i) check(408,i<5?115+20*i:270+21*(i-5),137,links[i],
            i<5 ? bool(setup.linkPreferences&(1<<i)) : m.lcr==(i==6),link413==i,i>=5);
        label(423,217,120,19,L"follows L/R lvl");
        for (int x:{401,551}) c.box(x,83,2,308,p.tab);
        title(558,84,234,L"BUS CONFIGURATION");
        const auto taps=bus413?presets413[bus413-1].taps():m.channels[displayStrip<x32::busStrip?displayStrip:0].taps;
        constexpr const wchar_t* groups[]={L"PRE",L"GRP",L"POST"};
        for (int i=0;i<3;++i) c.verticalText(groups[i],574+i*25,152,42,18,type::caption,p.paper);
        for (int i=0;i<=int(std::size(presets413));++i) {
            wstring text=L"Current";
            if (i) {auto b=presets413[i-1];text=to_wstring(b.pre)+L" + "+to_wstring(b.subgroups)+L" + "+to_wstring(b.post());}
            row(558,154+20*i,104,21,text,i==bus413,i==0);
        }
        label(557,321,106,68,L"Configuration\ncan be changed\nper Channel/Bus\non SENDS screen");
        const wchar_t* tapNames[]={L"INPUT",L"PRE EQ",L"POST EQ",L"PRE FADER",L"POST FADER",L"SUBGROUP"};
        for (int i=0;i<16;++i) {
            int y=114+17*i;
            outline(674,y,22,15,p.paper,1);
            label(674,y,22,15,to_wstring(i+1));
            const auto tap=taps[i/2];
            bool post=tap==x32::Tap::postFader;
            if (post) c.box(700,y,89,15,p.paper);
            else outline(700,y,89,15,p.paper,1);
            c.text(tapNames[int(tap)],700,y,89,15,type::detail,post?p.ink:p.paper);
        }
        keys[1]={L"Select",prefCodes[preference413],L"SET",-1,preference(setup,preference413)};
        const wchar_t* codes[]={L"HA",L"EQ",L"Dyn",L"Fdr",L"M/C",L"LR",L"LCR"};
        keys[3]={L"Select",codes[link413],L"SET",-1,link413<5?bool(setup.linkPreferences&(1<<link413)):m.lcr==(link413==6)};
        keys[4]={L"Select",{},L"SET",-1,bus413!=0};
    } else if (tab==2) {
        title(535,84,249,L"MIDI CONTROL INTERFACE");
        title(535,178,121,L"MIDI RECEIVE",true);title(672,178,121,L"MIDI TRANSMIT",true);
        title(535,312,249,L"X-TOUCH REMOTE CONTROL");
        for (int i=0;i<int(std::size(midi));++i) {
            bool tx=i>=7 && i<11;
            int y=i<2?112+i*21:i>=11?341+(i-11)*21:207+(i-(tx?7:2))*20;
            check(tx?674:535,y,i==6||i>=11?250:120,midi[i],midiEnabled(setup,i),i==midi413);
        }
        keys[4]={L"Select",midi413==0?L"MIDI":midi[midi413],L"SET",-1,midiEnabled(setup,midi413)};
    } else if (tab==3) {
        for (int i=0;i<3;++i) {
            int y=99+i*81;outline(135,y,528,83,p.border);
            label(144,y+2,130,25,networkLabels[i],true);
            const auto& addr=i==networkField && setup.addressDraft?*setup.addressDraft:setup.addresses[i];
            for (int j=0;j<4;++j) {
                int x=174+131*j;c.box(x,y+33,60,33,p.choiceField);
                c.text(to_wstring(addr[j]),x,y+33,60,33,23,p.ink);
                if (j<3) label(x+63,y+38,60,33,L"▪");
                if (!setup.dhcp && i==networkField) keys[j+1]={L"Edit",to_wstring(addr[j]),{}};
            }
        }
        outline(133,98+networkField*81,532,86,p.amber,4);
        const auto& mac=setup.host.mac;wchar_t id[32],address[40];
        swprintf_s(id,L"X32RACK-%02X-%02X-%02X",mac[3],mac[4],mac[5]);
        swprintf_s(address,L"MAC: %02X:%02X:%02X:%02X:%02X:%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
        label(133,354,230,33,id,true);label(475,354,205,33,address);
        const wchar_t* codes[]={L"IP",L"Mask",L"GW"};
        keys[0]={L"Select",codes[networkField],L"DHCP",-1,bool(setup.dhcp)};
        if (!setup.dhcp) keys[5].button=L"ASSIGN";
    } else if (tab==4) {
        const auto& strip=setup.strips[setupStrip];
        title(9,86,782,L"SETUP NAME AND ICON");
        const int xs[]={6,141,277,538,672},widths[]={121,119,243,120,118};
        const wchar_t* heads[]={L"CHANNEL",L"COLOR",L"ICON",L"NAME",L"EDIT"};
        for (int i=0;i<5;++i) bracketHeading413(c,xs[i],126,widths[i],heads[i],65);
        int start=std::clamp(setupStrip-4,0,x32::stripCount-10);
        for (int i=0;i<10;++i) {
            int id=start+i;row(6,154+i*22,121,23,id<32?L"Channel "+to_wstring(id+1):x32::stripName(id),id==setupStrip,id==setupStrip);
        }
        c.box(141,155,119,224,p.tab);
        for (int i=0;i<8;++i) {
            c.box(149,164+26*i,103,21,stripColors[i]);
            if (i==strip.color%8) outline(143,159+26*i,115,31,p.amber,3);
        }
        const int icon=setupChoices[2].value_or(strip.icon);
        const int top=std::clamp(icon/3-1,0,(x32::stripIconCount-1)/3-2)*3;
        c.box(277,156,217,220,p.tab);
        for (int i=0;i<9 && top+i<x32::stripIconCount;++i) {
            int x=284+(i%3)*69,y=163+(i/3)*69;c.box(x,y,66,66,p.background);
            c.stripIcon(top+i,Gdiplus::Rect(x+5,y+5,56,56),true);
            if (top+i==icon) outline(x-3,y-3,72,72,p.amber,3);
        }
        c.box(497,156,22,220,p.tab);c.box(498,157+int(197.f*icon/(x32::stripIconCount-1)),20,22,p.amber);
        for (int i=0;i<int(std::size(names));++i) {
            std::string name=names[i];row(538,154+22*i,121,23,wstring(name.begin(),name.end()),i==namePreset,i==namePreset);
        }
        c.box(672,154,119,30,p.background);label(672,154,119,30,wstring(strip.name.begin(),strip.name.end()));
        keys[0]={L"Select",x32::stripName(setupStrip),{}};keys[1]={L"Select",{},L"INVERT",-1,strip.color>=8};
        keys[2]={L"Select",{},L"SELECT"};keys[2].turnIcon=ActionIcon::horizontal;
        keys[3]=keys[2];keys[3].turnIcon=ActionIcon::select;keys[4]={L"Select",{},L"SELECT"};keys[5].button=L"EDIT";
        if (editingName) {
            c.box(152,143,496,175,p.tab);title(152,143,496,L"EDIT NAME");
            auto draft=wstring(nameDraft.begin(),nameDraft.end());draft.insert(nameCursor,L"|");label(165,180,470,40,draft);
            const char* sets[]={"ABCDEFGHIJKLMNOPQRSTUVWXYZ ","abcdefghijklmnopqrstuvwxyz ","0123456789-_/+. "};
            label(165,232,470,34,wstring(1,sets[nameAlphabet][nameChar]));
            keys={};keys[3]={L"Cursor",to_wstring(nameCursor),L"BACKSPACE"};
            keys[4]={L"Character",wstring(1,sets[nameAlphabet][nameChar]),L"SET"};keys[5]={L"Select",{},L"EXIT"};
        }
    } else if (tab==5) {
        title(136,84,510,L"HEAD AMP/PREAMP CONTROLS");title(653,84,141,L"SELECTED DEVICE");
        title(653,220,141,L"GLOBAL OPTIONS");title(653,303,141,L"HA REMOTE");
        label(6,96,124,44,L"PREAMP\nBLOCKS");
        int start=std::clamp(preampBlock-5,0,4);
        for (int j=0;j<12;++j) {
            int i=start+j;
            auto bank=x32::bankName(x32::Bank(i),0,x32::bankSize,profile);
            row(5,142+j*20,125,21,bank,i==preampBlock,i==preampBlock);
        }
        outline(653,113,141,105,p.border);
        if (preampBlock<2 && rackFrontThumbnail)
            g.DrawImage(rackFrontThumbnail.get(),Gdiplus::Rect(666,150,115,32));
        for (int i=0;i<4;++i) check(655,i<2?249+i*21:335+(i-2)*21,135,options[i],
            i?bool(setup.preampOptions&(1<<(i-1))):bool(setup.preferences&256),i==preampOption);
        int first=(preampBlock<4?preampBlock:(preampBlock-4)%6)*8;
        keys[0]={L"Select",(preampBlock<4?L"L":preampBlock<10?L"A":L"B")+to_wstring(first+1)+L"-"+to_wstring(first+8),layer?L"5-8":L"1-4",-1,false,L"1-4",L"5-8"};
        for (int j=0;j<8;++j) {
            int x=138+j%4*127,y=115+j/4*151;outline(x,y,124,122,p.border);
            label(x+2,y,20,20,to_wstring(first+j+1));if (preampBlock>=2) continue;
            const int input=first+j,total=m.headAmp[input];
            constexpr int analogMin=-20,analogMax=455,analogStep=25;
            const int analog=analogMin+(std::clamp(total,analogMin,analogMax)-analogMin)/analogStep*analogStep;
            button413(c,x+37,y+8,49,L"+48V",m.phantom[input]);value413(c,x+37,y+34,49,gain(analog),{});
            // Both pointers use the Gain+Trim scale; the A/D value moves in analog steps.
            auto position=[](int tenths) { return (tenths+120)/720.f; };
            c.dial(x+62,y+76,18,position(analog),position(0),4,p.paper,true);
            label(x,y+98,124,24,L"A/D Gain");
            if (j/4==layer) {
                auto& key=keys[1+j%4];
                key={L"Gain+Trim",gain(total),L"+48V",position(total),m.phantom[input],{},{},L"dB"};
                key.positionMarker=true;
            }
        }
        outline(135,112+151*layer,511,128,p.amber,3);
        label(138,240,507,25,preampBlock<2?L"Analog preamp Gain (2.5dB steps, -2dB ... +45.5dB)":L"No preamp available");
        const wchar_t* codes[]={L"Lock",L"Split",L"A",L"B"};keys[5]={L"Select",codes[preampOption],L"SELECT"};
    } else {
        label(33,94,211,27,L"X-USB    32in/32out USB Card");
        drawXUsbCard413(g,c,34,122);
        title(140,216,120,L"CONFIGURATION");
        int cursor=setupChoices[1].value_or(m.cardMode);
        for (int i=0;i<6;++i) {
            wstring text=cardModes[i];text.replace(text.find(L'/'),1,L"in / ");text+=L"out";
            row(140,244+i*22,120,23,text,i==cursor,i==m.cardMode);
        }
        keys[1]={L"Select",cardModes[cursor],L"SET"};
    }
    if (confirmingInit || !setupMessage.empty()) {
        c.box(155,164,490,128,p.tab);outline(155,164,490,128,p.border);
        wstring message=setupMessage;
        if (confirmingInit) message=wstring(initTarget>=7?systemActions[initTarget-7]:resetActions[initTarget])+L"?";
        label(161,187,478,61,message);keys={};
        if (confirmingInit) keys[0].button=L"CANCEL";
        keys[5].button=confirmingInit?L"CONFIRM":L"OK";
    }
    footer413(c,keys);
    if (tab==5) for (int i=0;i<2;++i) button413(c,764+13*i,390,13,to_wstring(i+1),layer==i);
}
