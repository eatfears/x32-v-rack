#include "ui/rack.h"
#include "mix_labels.h"
#include <algorithm>
#include <type_traits>

namespace {
std::wstring auxRemapName(int code, lcd::Profile profile) {
    using x32::Bank;
    if (!code) return profile==lcd::Profile::v4_13 ? L"Aux 1-6" : L"Aux 1–6";
    constexpr Bank banks[]={Bank::local1,Bank::aesA1,Bank::aesB1,Bank::card1,Bank::userIn1};
    constexpr int widths[]={2,4,6};
    const int choices=int(std::size(widths));
    return bankName(banks[(code-1)/choices],0,widths[(code-1)%choices],profile);
}
constexpr int userGroups[] = {0, 1, 33, 81, 129, 161, 167, 169, 185, 201, 207};
constexpr const wchar_t* userGroupNames[] = {L"Off", L"Local", L"AES50-A", L"AES50-B", L"Card",
                                              L"Aux In", L"Talkback", L"Out", L"P16", L"Aux Out", L"Monitor"};
int userGroup(int code) {
    return int(std::upper_bound(std::begin(userGroups), std::end(userGroups), code) - userGroups) - 1;
}
constexpr const wchar_t* userCategories413[] = {L"OFF", L"Local In", L"AES-50 A In", L"AES-50 B In", L"Card In",
                                                 L"Aux In", L"Talkback", L"Output", L"P16 Out", L"Aux Out", L"Monitor"};
std::wstring userSource413(int code, bool compact = false) {
    const int group = userGroup(code);
    if (!code) return compact ? L"-" : L"OFF";
    if (code == 167 || code == 168 || code >= 207) return x32::patchSourceName(code);
    constexpr const wchar_t* shortNames[] = {L"", L"Local", L"A", L"B", L"Card", L"Aux", L"TB",
                                              L"Out", L"P16", L"AuxOut"};
    auto label = std::wstring(compact ? shortNames[group] : userCategories413[group]);
    if (!compact) label += L" ";
    label += std::to_wstring(code-userGroups[group]+1);
    return code > x32::localCount && code <= x32::channelCount ? L"[" + label + L"]" : label;
}
constexpr int categories[] = {x32::off,       x32::mainL,     x32::busOut,
                              x32::matrixOut, x32::directOut, x32::listenL};
constexpr const wchar_t* categoryNames[] = {L"OFF",    L"Main (LRC)", L"Mix Bus",
                                            L"Matrix", L"Direct Out", L"Monitor"};
int category(int signal) {
    return int(std::upper_bound(std::begin(categories), std::end(categories), signal) - categories) - 1;
}
} // namespace

int Rack::outputIndex() const {
    const auto routePage = lcd::routingPage(profile, tab);
    if (routePage == lcd::RoutingPage::aux && outputNumber >= 6) return x32::aesPatch + outputNumber - 6;
    return outputNumber + (routePage == lcd::RoutingPage::out ? x32::outPatch : routePage == lcd::RoutingPage::aux ? x32::auxPatch : x32::p16Patch);
}

void Rack::editRouting(int enc, int steps, bool push, x32::Mixer& m) {
    using namespace x32;
    const auto routePage = lcd::routingPage(profile, tab);
    const bool preview = profile == lcd::Profile::v4_13;
    auto change = [&](int value, int lo, int hi) { return std::clamp(value + steps, lo, hi); };
    if (routingUtility) {
        if (push && enc == 5) {
            auto& patch = m.inputPatch();
            if (m.playback==conversion.playback && patch.banks==conversion.patch.banks && m.userIn==conversion.previous) {
                m.userIn=conversion.converted;
                for (int i=0;i<int(patch.banks.size());++i) patch.banks[i]=inputBank(bankCount+i);
            }
            routingUtility = false;
            routingChoices = {};
        }
        return;
    }
    if (preview && routePage == lcd::RoutingPage::user) {
        const int slots = layer ? int(m.userOut.size()) : int(m.userIn.size());
        int& slot = layer ? userOutputSlot : userInputSlot;
        if (enc == 0 && push) { layer = 1-layer; routingChoices = {}; return; }
        if (enc == 0) { slot = 8 * change(slot / 8, 0, slots / 8 - 1); routingChoices = {}; return; }
        if (enc == 1) { slot = push ? (slot + 1) % slots : change(slot,0,slots-1); routingChoices = {}; return; }
        if (enc > 3) return;
        enc = (layer ? 4 : 1) + enc - 2;
    }
    if (preview && routePage == lcd::RoutingPage::p16 && enc == 5 && push) {
        layer = 1-layer;
        routingChoices = {};
        return;
    }
    if (preview && (routePage == lcd::RoutingPage::xlr || routePage == lcd::RoutingPage::card) && enc == 5) {
        const int count = routePage == lcd::RoutingPage::xlr ? 8 : 32;
        overviewSlot=std::min(overviewSlot,count-1);
        if (!push) overviewSlot = change(overviewSlot,0,count-1);
        else {
            const Bank bank=routePage==lcd::RoutingPage::xlr ? m.xlrBanks[overviewSlot/4] : m.digital[overviewSlot/8];
            const int index=outputPatchIndex(m.bankSource(bank,overviewSlot%8));
            if (index>=0) {
                const auto target=index<p16Patch ? (index<auxPatch ? lcd::RoutingPage::out : lcd::RoutingPage::aux) : lcd::RoutingPage::p16;
                tab=lcd::section(profile,page).indexOf(int(target));
                outputNumber=index-(index<auxPatch ? outPatch : index<p16Patch ? auxPatch : p16Patch);
                layer=0;
                routingChoices={};
            }
        }
        return;
    }
    auto& pending = routingChoices[enc];
    auto select = [&](auto& value, int max, bool fromOff = false, int context = 0) {
        if (pending && (routingOriginal[enc] != int(value) || routingContext[enc] != context || *pending > max)) {
            pending.reset();
            if (push) return;
        }
        if (push) {
            if (pending) {
                value = static_cast<std::decay_t<decltype(value)>>(*pending);
                routingOriginal[enc] = int(value);
            }
            if (!fromOff) pending.reset();
        } else {
            routingOriginal[enc] = int(value);
            routingContext[enc] = context;
            pending = change(pending.value_or(fromOff ? 0 : int(value)), 0, max);
        }
    };
    if (preview && layer && routePage == lcd::RoutingPage::p16 && enc != 0) {
        auto& iq=m.iq[outputNumber];
        if (enc == 1) select(iq.group,2);
        if (enc == 2) {
            int old=iq.speaker;
            select(iq.speaker,6);
            if (old!=iq.speaker) {
                iq.model=std::min(iq.model,iq.modelCount[iq.speaker]-1);
                routingChoices[4].reset();
            }
        }
        if (enc == 3) select(iq.eq,4);
        if (enc == 4) select(iq.model,iq.modelCount[iq.speaker]-1,false,iq.speaker);
        return;
    }
    if (routePage == lcd::RoutingPage::input) {
        if (routingPlayback != m.playback) routingChoices = {};
        routingPlayback = m.playback;
        auto& patch = m.inputPatch();
        if (enc < 4) {
            int code = inputBankCode(patch.banks[enc]);
            select(code, inputBankCount - 1);
            patch.banks[enc] = inputBank(code);
        } else if (enc == 4) select(patch.auxRemap, 15);
        else {
            m.playback = push ? !m.playback : steps > 0;
            routingPlayback = m.playback;
            routingChoices = {};
        }
    } else if (routePage >= lcd::RoutingPage::out && routePage <= lcd::RoutingPage::p16) {
        auto& route = m.outputs[outputIndex()];
        if (enc == 0 && (!push || preview || routePage == lcd::RoutingPage::p16)) {
            outputNumber = push ? (outputNumber + 1) % (routePage == lcd::RoutingPage::aux ? 8 : 16) : change(outputNumber, 0, routePage == lcd::RoutingPage::aux ? 7 : 15);
            routingChoices = {};
        } else if (enc == 1 && push) route.invert = !route.invert;
        else if (enc == 2 && !push) {
            if (routingOriginal[3] != int(route.signal)) routingChoices[3].reset();
            routingOriginal[3] = int(route.signal);
            routingChoices[3] = categories[change(category(routingChoices[3].value_or(preview ? 0 : route.signal)), 0, 5)];
        } else if (enc == 3) select(route.signal, signalCount - 1, preview);
        else if (enc == 4) {
            if (preview && (!routingChoices[3] || routingOriginal[3]!=route.signal || !*routingChoices[3])) return;
            int pos = route.position();
            select(pos, 8, false, route.signal);
            route.setPosition(pos);
        } else if (enc == 5 && routePage == lcd::RoutingPage::out) {
            auto& delay = m.outputDelays[outputNumber];
            if (push) delay.on = !delay.on;
            else delay.tenths = change(delay.tenths, 3, 5000);
        }
    } else if (routePage == lcd::RoutingPage::user) {
        bool output = enc >= 3;
        int& slot = output ? userOutputSlot : userInputSlot;
        auto& candidate = routingChoices[output ? 5 : 2];
        int& source = output ? m.userOut[slot] : m.userIn[slot];
        switch (enc % 3) {
        case 0:
            if (!push) slot = change(slot, 0, output ? 47 : 31);
            else slot = (slot + 1) % (output ? 48 : 32);
            candidate.reset();
            break;
        case 1:
            if (!push) {
                int index = output ? 5 : 2;
                if (routingOriginal[index] != source) candidate.reset();
                routingOriginal[index] = source;
                candidate = userGroups[change(userGroup(candidate.value_or(preview ? 0 : source)), 0, output ? 10 : 6)];
            }
            break;
        case 2: select(source, output ? 208 : 168, preview); break;
        }
    } else if (routePage == lcd::RoutingPage::xlr) {
        if (enc < (preview ? 2 : 4)) select(m.xlrBanks[enc], outputBankCount - 1);
    } else if (routePage >= lcd::RoutingPage::aesA && routePage <= lcd::RoutingPage::card && enc < (routePage == lcd::RoutingPage::card ? 4 : 6)) {
        int k = enc + (routePage == lcd::RoutingPage::card ? 0 : routePage == lcd::RoutingPage::aesA ? 4 : 10);
        select(m.digital[k], outputBankCount - 1);
    }
}

void Rack::drawRouting(Gdiplus::Graphics& g, lcd::Canvas& canvas, const x32::Mixer& mixer,
                       const x32::Connections& connections) const {
    using namespace x32;
    // One column and one soft key for each of the six encoders.
    canvas.pageBody();
    std::array<lcd::Encoder, 6> legends{};
    auto column = [&](int col, const std::wstring& title, int count, int cursor, int active, auto name) {
        int x = col * 800 / 6 + 8, w = 117;
        canvas.text(title, x - 6, 113, w + 12, 25, 15, canvas.colors.textInk, true);
        int rows = tab == 0 ? 14 : std::min(count, 14);
        int start = std::clamp(cursor - 6, 0, std::max(0, count - rows));
        canvas.box(x, 140, w, rows * 17 + 1, canvas.colors.border);
        for (int j = start; j < start + rows; ++j) {
            int y = 141 + (j - start) * 17;
            canvas.box(x + 1, y, w - 2, 16, j == cursor ? canvas.colors.amber : j == active ? canvas.colors.tab : canvas.colors.paper);
            if (j < count) canvas.text(name(j), x + 3, y, w - 5, 16, 14, canvas.colors.textInk, false, true);
        }
        legends[col] = {L"Select", {}, {}, count > 1 ? float(cursor) / (count - 1) : 0.f};
    };
    if (tab == 8) {
        for (int side = 0; side < 2; ++side) {
            int col = side * 3, slot = side ? userOutputSlot : userInputSlot;
            int active = side ? mixer.userOut[slot] : mixer.userIn[slot];
            int selected = routingChoices[col + 2].value_or(active);
            canvas.text(side ? L"User Output Patch" : L"User Input Patch", side * 400 + 4, 88, 392, 24, 16, canvas.colors.textInk, true);
            column(col, L"Destination", side ? 48 : 32, slot, slot, [&](int i) {
                return std::wstring(side ? L"User Out " : L"User In ") + channelNumber(i);
            });
            column(col + 1, L"Category", side ? 11 : 7, userGroup(selected), userGroup(active),
                   [](int i) { return userGroupNames[i]; });
            column(col + 2, L"Source", side ? 209 : 169, selected, active, patchSourceName);
            legends[col].button = L"Next";
            legends[col + 2].button = L"Assign";
        }
    } else if (tab == 7) {
        canvas.text(L"XLR Output Block Patch", 4, 88, 528, 24, 16, canvas.colors.textInk, true);
        for (int i = 0; i < 4; ++i) {
            int active = int(mixer.xlrBanks[i]);
            auto title = std::wstring(i >= 2 ? L"*XLR " : L"XLR ") + std::to_wstring(4 * i + 1) + L"–" + std::to_wstring(4 * i + 4);
            column(i, title, outputBankCount, routingChoices[i].value_or(active), active,
                   [&](int j) { return bankName(Bank(j), (i % 2) * 4, 4); });
            legends[i].button = L"Connect";
        }
        canvas.text(L"X32 RACK", 547, 134, 232, 24, 16, canvas.colors.textInk, true);
        canvas.text(L"8 local XLR outputs", 541, 161, 244, 22, 15);
    } else if (tab == 0 || tab >= 4) {
        int count = tab == 0 ? 5 : tab == 4 ? 4 : 6;
        if (tab == 0) canvas.text(L"Channel Processing Block Patch", 4, 90, 655, 24, 16, canvas.colors.textInk, true);
        for (int i = 0; i < count; ++i) {
            if (tab >= 4) canvas.text(tab == 4 ? L"Expansion Card" : tab == 5 ? L"AES50 A" : L"AES50 B",
                                      i * 800 / 6, 90, 132, 24, 15, canvas.colors.textInk, true);
            if (tab == 0 && i == 4) {
                int active = mixer.inputPatch().auxRemap;
                column(i, L"Aux In Remap", 16, routingPlayback == mixer.playback ? routingChoices[i].value_or(active) : active,
                       active, [&](int j){return auxRemapName(j,profile);});
            } else {
                int base = tab == 6 ? 10 : tab == 5 ? 4 : 0;
                int active = tab == 0 ? inputBankCode(mixer.inputPatch().banks[i]) : int(mixer.digital[base + i]);
                auto title = std::wstring(tab == 0 ? L"Inputs " : L"Output ") +
                    std::to_wstring(i * 8 + 1) + L"-" + std::to_wstring(i * 8 + 8);
                column(i, title, tab == 0 ? inputBankCount : outputBankCount,
                       tab == 0 && routingPlayback != mixer.playback ? active : routingChoices[i].value_or(active),
                       active, [&](int j) { return bankName(tab == 0 ? inputBank(j) : Bank(j)); });
            }
            legends[i].button = L"Connect";
        }
        if (tab == 0) {
            legends[5] = {L"Inputs", mixer.playback ? L"Play" : L"Rec", mixer.playback ? L"Play" : L"Record",
                          mixer.playback ? 1.f : 0.f, false, L"Record", L"Play"};
            canvas.text(L"Connected Devices", 661, 87, 136, 24, 14, canvas.colors.textInk, true);
            for (int j = 0; j < 2; ++j) {
                int y = 111 + j * 135;
                canvas.panel(669, y, 122, 128);
                canvas.text(j ? L"AES50 B" : L"AES50 A", 675, y, 105, 23, 14, canvas.colors.textInk, true, true);
                auto assigned = [&](int start) {
                    auto first = connections.channel.begin() + start;
                    return std::count_if(first, first + 48, [](int ch) { return ch >= 0; });
                };
                auto in = assigned(j ? aesInB : aesInA), out = assigned(j ? aesOutB : aesOutA);
                if (in || out) {
                    canvas.readout(std::to_wstring(in), 679, y + 34, 100, L"In");
                    canvas.readout(std::to_wstring(out), 679, y + 61, 100, L"Out");
                }
            }
        } else if (tab == 4) {
            canvas.text(L"External Connection Status", 534, 90, 260, 24, 16, canvas.colors.textInk, true);
            canvas.panel(539, 116, 248, 261);
            const auto& mode = Mixer::usbChannels[mixer.cardMode];
            canvas.text(L"X-USB  " + std::to_wstring(mode[0]) + L"in/" + std::to_wstring(mode[1]) + L"out", 541, 132, 244, 22, 14);
            canvas.panel(551, 157, 224, 45, canvas.colors.well, 3);
            if (xUsbLogo) g.DrawImage(xUsbLogo.get(), Gdiplus::Rect(598, 166, 127, 26));
        }
    } else {
        const auto& current = mixer.outputs[outputIndex()];
        int signal = routingChoices[3].value_or(current.signal);
        int tap = routingChoices[4].value_or(current.position());
        bool aux = tab == 2 && outputNumber < 6;
        auto signalLabel = [&](int j) {
            if (j >= directOut && j < listenL) return L"DirOut " + stripName(j - directOut);
            if (j >= busOut && j < matrixOut) return L"MixBus " + channelNumber(j - busOut);
            return aux && j == off ? std::wstring(L"Insert Gdiplus::Point") : signalName(j);
        };
        canvas.panel(134, 101, 655, 280);
        canvas.text(L"Edit Output Assignment", 142, 84, 310, 24, 16, canvas.colors.textInk, true, true);
        column(0, tab == 1 ? L"Analog Output" : tab == 2 ? L"Aux Output" : L"Digital Output",
               tab == 2 ? 8 : 16, outputNumber, outputNumber, [&](int i) -> std::wstring {
                   if (tab == 2 && i >= 6) return i == 6 ? L"AES/EBU L" : L"AES/EBU R";
                   return std::wstring(tab == 2 ? L"Aux Out " : tab == 3 ? L"P16 Out " :
                                       i >= 8 ? L"*Output " : L"Output ") + channelNumber(i);
               });
        canvas.text(L"Current Setting", 137, 113, 130, 25, 15, canvas.colors.textInk, true);
        canvas.readout(signalLabel(current.signal), 144, 140, 115);
        canvas.readout(std::wstring(tapName(current.tap)) + (current.followMute ? L" +M" : L""), 144, 162, 115);
        column(2, L"Category", 6, category(signal), category(current.signal), [&](int j) {
            return aux && !j ? L"Insert" : categoryNames[j];
        });
        column(3, tab == 1 ? L"Processed Output" : L"Output Signal", signalCount, signal, current.signal, signalLabel);
        legends[1] = {L"Polarity", {}, L"Invert", -1, current.invert};
        column(4, tab == 1 ? L"Signal Tap" : L"Tap", 9, tap, current.position(), [&](int j) {
            auto name = std::wstring(tapName(Tap(j / 2)));
            if (j % 2) name += L" +M";
            return name;
        });
        legends[3].button = L"Assign";
        legends[4].button = L"Set";
        if (tab == 3) legends[0].button = L"Next";
        if (tab == 1) {
            const auto& delay = mixer.outputDelays[outputNumber];
            float ms = delay.tenths / 10.f;
            auto time = decimal(ms);
            canvas.readout(decimal(ms * 1.125f), 677, 132, 102, L"ft");
            canvas.readout(decimal(ms * 0.343f, 2), 677, 157, 102, L"m");
            canvas.readout(time, 677, 182, 102, L"ms");
            canvas.dial(728, 231, 22, ms / 500.f);
            canvas.text(L"Delay", 680, 255, 96, 20, 15);
            canvas.badge(L"Delay", 693, 348, 70, delay.on);
            legends[5] = {L"Delay", time, L"Delay", ms / 500.f, delay.on, {}, {}, L"ms"};
        }
    }
    if (routingUtility) {
        canvas.panel(117, 184, 566, 104);
        canvas.text(L"Convert Input Banks to User In", 125, 193, 550, 28, 19, canvas.colors.textInk, true);
        canvas.text(L"Replace User In 1–32 with the current input patch?", 125, 232, 550, 26, 17);
        legends = {};
        legends[5] = {L"User In", {}, L"Convert"};
    }
    for (int i = 0; i < 6; ++i) canvas.encoder(i, legends[i]);
}
void Rack::drawXUsbCard413(Gdiplus::Graphics& g,lcd::Canvas& c,int x,int y) const {
    const auto& p=c.colors;
    c.panel(x,y,210,39,p.tab,4);
    c.panel(x+12,y+2,186,35,p.background,3);
    for (int offset:{5,203}) c.ellipse(x+offset,y+17,4,4,p.paper,p.border);
    if (xUsbLogo) g.DrawImage(xUsbLogo.get(),Gdiplus::Rect(x+40,y+10,64,19));
    c.ellipse(x+118,y+23,5,5,p.cardLed,p.border);
    c.panel(x+137,y+13,18,18,p.paper,2);
    c.box(x+141,y+17,10,9,p.well);
}

void Rack::drawRouting413(Gdiplus::Graphics& g, lcd::Canvas& c, const x32::Mixer& m,
                          const x32::Connections& connections) const {
    using namespace x32;
    using Page = lcd::RoutingPage;
    namespace type = lcd::type413;
    const auto pageId=lcd::routingPage(profile,tab);
    const auto& p=c.colors;
    lcd::Encoders keys{};
    std::array<bool,6> arrows{};
    c.box(0,79,800,318,p.face);
    auto heading=[&](int x,int w,const wchar_t* name,int y=84) {
        c.box(x,y,w,25,p.well);
        c.text(name,x,y,w,25,type::compactHeading,p.paper);
    };
    auto caption=[&](int x,int w,const std::wstring& name,const wchar_t* upper=nullptr,int bottom=132) {
        if (upper) c.text(upper,x,bottom-34,w,15,type::caption,p.paper);
        c.text(name,x,bottom-(upper ? 21 : 22),w,upper ? 16 : 25,type::caption,p.paper);
        const int left=x+10,right=x+w-10;
        for (int side : {left,right}) {
            c.line(side,bottom-2,side,bottom-13,p.well);
            c.line(side,bottom-13,side+(side==left ? 7 : -7),bottom-13,p.well);
        }
    };
    auto cursor=[&](int enc,int active,int idle,int context=0) {
        return routingChoices[enc] && routingOriginal[enc]==active && routingContext[enc]==context ? *routingChoices[enc] : idle;
    };
    constexpr int rowHeight=21;
    auto cell=[&](int x,int y,int w,const std::wstring& label,bool focus,bool applied,bool left=true) {
        lcd::listRowFrame413(c,x,y,w,rowHeight,focus,applied);
        c.text(label,x+3,y,w-6,rowHeight,type::label,p.paper,left);
    };
    auto setting=[&](int x,int y,int w,const std::wstring& label) {
        c.box(x,y,w,rowHeight+1,p.well);
        c.box(x+1,y+1,w-2,rowHeight-1,p.face);
        c.text(label,x,y,w,rowHeight,type::label,p.paper);
    };
    auto invert=[&](int x,int y,bool on) {
        const auto fill=on ? p.amber : p.choiceField;
        c.box(x,y,20,20,fill);
        c.ellipse(x+4,y+4,12,12,fill,p.well);
        c.line(x+4,y+16,x+16,y+4,p.well,1.5f);
        c.text(L"INVERT",x+24,y,64,20,type::caption,p.paper,true);
    };
    constexpr int visible=12;
    auto list=[&](int x,int w,int count,int selected,int active,auto label,int top=136,int minRows=0) {
        const int first=std::max(0,selected-visible+1);
        for (int j=first;j<std::min(std::max(count,minRows),first+visible);++j)
            cell(x,top+(j-first)*20+(j-first)/3,w,j<count ? std::wstring(label(j)) : L"",j==selected,j==active);
    };
    auto selectKey=[&](int i,const wchar_t* action) {arrows[i]=true;keys[i].button=action;};
    auto range=[](int start,int size) {return std::to_wstring(start+1)+L"-"+std::to_wstring(start+size);};
    auto signal=[&](int code) {
        if (code==off) return std::wstring(L"OFF");
        if (code==mainMono) return std::wstring(L"Main M/C");
        if (code>=busOut && code<matrixOut) return L"MixBus "+std::to_wstring(code-busOut+1);
        return signalName(code);
    };
    if (pageId<=Page::xlr) {
        const bool input=pageId==Page::input, xlr=pageId==Page::xlr, card=pageId==Page::card;
        const int columns=input ? 5 : card ? 4 : xlr ? 2 : 6;
        constexpr const wchar_t* titles[]={L"CHANNEL PROCESSING BLOCK PATCH",L"AES50 A OUTPUTS",
            L"AES50 B OUTPUTS",L"EXPANSION CARD OUTPUTS",L"XLR OUTPUTS"};
        heading(7,input ? 638 : xlr || card ? 519 : 786,titles[int(pageId)]);
        const int base=pageId==Page::aesA ? 4 : pageId==Page::aesB ? 10 : 0;
        for (int i=0;i<columns;++i) {
            const bool aux=input && i==4;
            const int w=input ? 124 : 128,x=5+i*(input ? 129 : 132);
            caption(x,w,aux ? L"AUX IN" : range(i*(xlr ? 4 : 8),xlr ? 4 : 8));
            const int active=aux ? m.inputPatch().auxRemap : input ? inputBankCode(m.inputPatch().banks[i]) :
                             int(xlr ? m.xlrBanks[i] : m.digital[base+i]);
            const int selected=input && routingPlayback!=m.playback ? active : cursor(i,active,active);
            list(x,w,aux ? 16 : input ? inputBankCount : outputBankCount,selected,active,[&](int j) {
                if (aux) return auxRemapName(j,profile);
                return bankName(input ? inputBank(j) : Bank(j),xlr ? 4*(i%2) : 0,xlr ? 4 : bankSize,profile);
            },138);
            selectKey(i,L"CONNECT");
        }
        if (input) {
            heading(651,142,L"CONNECTED DEVICES");
            for (int i=0;i<2;++i) {
                int y=116+i*136;
                c.box(651,y,141,130,p.border);
                c.box(653,y+2,137,126,p.face);
                c.text(i ? L"B" : L"A",655,y,24,24,type::heading,p.well,true);
                auto connected=[&](int port) {
                    auto first=connections.channel.begin()+port;
                    return std::any_of(first,first+48,[](int ch){return ch>=0;});
                };
                c.text(connected(i ? aesInB : aesInA) || connected(i ? aesOutB : aesOutA) ? L"CONNECTED" : L"NO DEVICE",
                       651,y+50,141,28,type::caption,p.paper);
            }
            keys[5]={L"Inputs",m.playback ? L"Play" : L"Record",m.playback ? L"PLAY" : L"RECORD",-1,false,L"RECORD",L"PLAY"};
        } else if (card || xlr) {
            if (card) {
                heading(539,253,L"CONNECTED DEVICE:");
                auto& mode=Mixer::usbChannels[m.cardMode];
                c.text(L"X-USB   "+std::to_wstring(mode[0])+L"in/"+std::to_wstring(mode[1])+L"out USB Card",
                       539,114,253,26,type::label,p.paper);
                drawXUsbCard413(g,c,560,142);
            }
            heading(539,253,L"OUTPUT PATCH OVERVIEW",192);
            int focus=std::min(overviewSlot,card ? 31 : 7);
            int first=std::max(0,focus-7);
            for (int j=first;j<first+8;++j) {
                int code=m.bankSource(card ? m.digital[j/8] : m.xlrBanks[j/4],j%8);
                int index=outputPatchIndex(code),y=218+(j-first)*20;
                cell(539,y,36,std::to_wstring(j+1),j==focus,false,false);
                cell(575,y,116,index<0 ? userSource413(code) : m.outputs[index].signal ? signal(m.outputs[index].signal) : L"",j==focus,false);
                cell(691,y,101,index<0 || !m.outputs[index].signal ? L"" : tapName(m.outputs[index].tap),j==focus,false);
            }
            keys[5]={L"Scroll",{},L"ASSIGN"};
        }
    } else {
        const bool user=pageId==Page::user, aux=pageId==Page::aux, p16=pageId==Page::p16;
        const bool iq=p16 && layer;
        const int frame=user ? 268 : 137;
        c.box(frame,84,792-frame,306,p.well);
        c.box(frame+2,86,788-frame,302,p.face);
        heading(user ? 269 : 138,user ? 522 : 653,user ? L"EDIT USER ROUTING SLOTS" :
                iq ? L"Turbosound iQ Series SPEAKER CONTROL" : L"EDIT OUTPUT ASSIGNMENT");
        if (user) {
            const bool output=layer!=0;
            const int slot=output ? userOutputSlot : userInputSlot,slots=output ? int(m.userOut.size()) : int(m.userIn.size());
            auto source=[&](int i){return output ? m.userOut[i] : m.userIn[i];};
            int active=source(slot),focus=cursor(output ? 5 : 2,active,0);
            caption(7,122,L"SLOT",L"USER");caption(138,121,output ? L"OUTPUT" : L"INPUT",L"USER");
            auto slotSelector=[&](int top,int rows,int selected,auto label) {
                constexpr int x=8,width=121,height=26;
                c.box(x,top,width,rows*height,p.tab);
                c.box(x+1,top+1,width-2,rows*height-2,p.well);
                for (int i=0;i<rows;++i) {
                    const int y=top+i*height;
                    if (i==selected) {
                        c.box(x,y,width,height,p.choiceField);
                        c.box(x+1,y+1,width-2,height-2,p.amber);
                    }
                    c.text(label(i),x,y,width,height,type::value,i==selected ? p.ink : p.paper);
                }
            };
            slotSelector(136,2,layer,[](int i){return i ? L"OUTPUT" : L"INPUT";});
            slotSelector(200,slots/bankSize,slot/bankSize,[&](int i){return range(i*bankSize,bankSize);});
            list(138,121,slots,slot,slot,[&](int i){return std::wstring(output ? L"Out " : L"In ")+
                std::to_wstring(i+1)+L" : "+userSource413(source(i),true);});
            caption(279,121,L"CATEGORY");caption(408,121,output ? L"OUT SIGNAL" : L"IN SIGNAL");caption(537,121,L"SETTING");
            list(279,121,output ? 11 : 7,userGroup(focus),userGroup(active),[](int i){return userCategories413[i];},136,11);
            list(408,121,output ? 209 : 169,focus,active,[](int i){return userSource413(i);});
            setting(537,136,121,userSource413(active));
            selectKey(0,output ? L"OUTPUT" : L"INPUT");keys[0].leftChoice=L"INPUT";keys[0].rightChoice=L"OUTPUT";
            selectKey(1,L"NEXT");selectKey(2,L"");selectKey(3,L"ASSIGN");
        } else {
            const auto& route=m.outputs[outputIndex()];
            int focus=cursor(3,route.signal,0);
            caption(8,121,p16 ? L"P16 OUTPUT" : L"OUTPUT",aux ? L"AUX" : p16 ? L"ULTRANET" : L"ANALOG");
            caption(151,119,L"SETTING");
            list(8,121,aux ? 8 : 16,outputNumber,outputNumber,[&](int i)->std::wstring {
                if (aux && i>=6) return i==6 ? L"* AES/EBU L" : L"* AES/EBU R";
                if (p16) return channelNumber(i)+L"   "+(m.outputs[p16Patch+i].signal ? signal(m.outputs[p16Patch+i].signal) : L"-");
                return std::wstring(aux ? L"AUX Out " : i>=8 ? L"* Output " : L"Output ")+std::to_wstring(i+1);
            });
            setting(151,136,119,signal(route.signal));
            selectKey(0,L"NEXT");
            if (p16) keys[5].button=L"EDIT iQ SETUP";
            if (iq) {
                const auto& speaker=m.iq[outputNumber];
                constexpr const wchar_t* groups[]={L"OFF",L"A",L"B"};
                constexpr const wchar_t* types[]={L"-",L"iQ8",L"iQ10",L"iQ12",L"iQ15",L"iQ15B",L"iQ18B"};
                constexpr const wchar_t* curves[]={L"None",L"Live",L"Speech",L"Playback",L"User"};
                constexpr const wchar_t* models[][8]={{L"-"},{L"iQ8",L"E8",L"F8+",L"UPJunior",L"PS8",L"NuQ8-DP"},
                    {L"iQ10",L"F10+",L"UPJ-1P",L"PS10-R2",L"NuQ10-DP"},
                    {L"iQ12",L"E12",L"JF29NT",L"ELX112P",L"PRX612M",L"F12+",L"UPA-1P",L"NuQ12-DP"},
                    {L"iQ15",L"JF59NT",L"ELX115P",L"PRX615M",L"F15+",L"UPQ-1P",L"PS15-R2",L"NuQ15-DP"},
                    {L"iQ15B",L"E15X",L"S15+",L"B-15DP"},{L"iQ18B",L"ELX18P",L"PRX6118S",L"S18+",L"B-18DP"}};
                caption(279,121,L"iQ SPEAKER");caption(408,121,L"EQ");caption(537,121,L"MODEL");
                list(279,121,7,cursor(2,speaker.speaker,speaker.speaker),speaker.speaker,[&](int i){return types[i];});
                list(408,121,5,cursor(3,speaker.eq,speaker.eq),speaker.eq,[&](int i){return curves[i];});
                list(537,121,speaker.modelCount[speaker.speaker],cursor(4,speaker.model,speaker.model,speaker.speaker),speaker.model,
                     [&](int i){return models[speaker.speaker][i];},136,int(std::size(models[0])));
                invert(435,249,route.invert);
                c.text(L"Names and icons of products are solely",286,282,260,19,type::detail,p.paper);
                c.text(L"for giving an idea about the sound profile.",282,301,270,19,type::detail,p.paper);
                c.text(L"Designs and trademarks are property of",283,330,268,18,type::detail,p.paper);
                c.text(L"their respective owners, who are",283,347,268,18,type::detail,p.paper);
                c.text(L"in no way affiliated with Music Group.",283,364,268,18,type::detail,p.paper);
                int group=cursor(1,speaker.group,speaker.group);
                caption(151,119,L"GROUP",L"SPEAKER",315);
                for (int i=0;i<int(std::size(groups));++i) {
                    const int y=316+i*rowHeight;
                    if (i==group) {
                        c.box(151,y,119,rowHeight,p.amber);
                        c.box(153,y+2,115,rowHeight-4,p.face);
                    }
                    const auto fill=i==speaker.group ? p.amber : p.well;
                    c.ellipse(174,y+4,12,12,fill,fill);
                    if (i==speaker.group) {
                        c.line(177,y+10,180,y+13,p.well);
                        c.line(180,y+13,184,y+7,p.well);
                    }
                    c.text(groups[i],190,y,46,rowHeight,type::label,p.paper);
                }
                keys[1]={L"Select",group ? groups[group] : L"Off",L"SET"};
                selectKey(2,L"ASSIGN");selectKey(3,L"SET");selectKey(4,L"SET");keys[5].lit=true;
            } else {
                if (route.signal) {
                    setting(151,157,119,std::wstring(tapName(route.tap))+(route.followMute ? L" +M" : L""));
                    const int strip = route.signal>=directOut && route.signal<listenL ? route.signal-directOut :
                                      route.signal>=busOut && route.signal<directOut ? busStrip+route.signal-busOut :
                                      route.signal==mainMono ? monoStrip : route.signal<=mainR ? stereoStrip : -1;
                    if (strip>=0) {
                        const auto& tag=setup.strips[strip];
                        c.box(151,178,119,70,p.well);
                        c.box(153,180,114,66,p.background);
                        c.stripIcon(tag.icon,Gdiplus::Rect(180,187,52,52),true);
                        c.box(258,180,9,66,lcd::stripColors[tag.color%8]);
                        setting(151,247,119,std::wstring(tag.name.begin(),tag.name.end()));
                    }
                }
                invert(156,279,route.invert);
                caption(279,121,L"CATEGORY");caption(408,121,L"OUT SIGNAL");
                list(279,121,6,category(focus),category(route.signal),[&](int i){
                    if (categories[i]==listenL) return L"Monitor/TB";
                    return aux && outputNumber<6 && !i ? L"Insert" : categoryNames[i];
                });
                list(408,121,signalCount,focus,route.signal,[&](int i){return aux && outputNumber<6 && !i ? std::wstring(L"Insert") : signal(i);});
                keys[1].button=L"INVERT";selectKey(2,L"");selectKey(3,L"ASSIGN");
                if (focus) {
                    caption(537,121,L"TAP");
                    list(537,121,9,cursor(4,route.position(),route.position(),route.signal),route.position(),[](int i){
                        return std::wstring(tapName(Tap(i/2)))+(i%2 ? L" +M" : L"");});
                    selectKey(4,L"SET");
                }
                if (pageId==Page::out) {
                    const auto& delay=m.outputDelays[outputNumber];float ms=delay.tenths/10.f;
                    lcd::button413(c,708,138,49,L"DELAY",delay.on);
                    lcd::value413(c,708,166,45,decimal(ms*1.125f),L"ft");
                    lcd::value413(c,708,188,45,decimal(ms*0.343f,2),L"m");
                    lcd::value413(c,708,210,45,decimal(ms),L"ms");
                    keys[5]={L"Delay",decimal(ms),L"DELAY",ms/500.f,delay.on,{},{},L"ms"};
                    lcd::knob413(c,732,264,keys[5]);c.text(L"DELAY",693,285,78,22,type::caption,p.paper);
                }
            }
        }
        
    }
    if (routingUtility) {
        heading(117,566,L"Convert Input Banks to User In",150);
        c.box(117,175,566,151,p.face);
        for (int i=0;i<int(conversion.patch.banks.size());++i) {
            const int y=186+i*27;
            c.text(L"User In "+range(i*8,8),135,y,208,26,type::label,p.paper);
            c.text(bankName(conversion.patch.banks[i],0,bankSize,profile),372,y,285,26,type::label,p.paper);
        }
        c.text(L"UTILITY: Cancel",125,296,550,24,type::caption,p.paper);
        arrows={};keys={};keys[5].button=L"CONVERT";
    }
    lcd::footer413(c,keys);
    if (!routingUtility && (pageId==Page::user || pageId==Page::p16)) {
        for (int i=0;i<2;++i) {
            c.box(764+13*i,392,13,17,i==layer ? p.amber : p.choiceField);
            c.text(std::to_wstring(i+1),764+13*i,391,13,19,type::detail,p.ink);
        }
    }
    if (pageId==Page::input) {
        c.box(672,405,54,49,p.well);
        c.text(L"▶",677,410,40,44,28,p.amber);
    }
    for (int i=0;i<6;++i) if (arrows[i]) {
        int x=i*800/6;
        c.selectArrows413(x+29,433);
        c.text(L"Select",x+49,403,73,27,type::label,p.paper);
    }
}

