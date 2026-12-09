#include "ui/rack.h"
#include "mix_labels.h"
#include <algorithm>
#include <type_traits>

namespace {
std::wstring auxRemapName(int code) {
    if (!code) return L"Aux 1–6";
    constexpr const wchar_t* names[] = {L"Local", L"AES50-A", L"AES50-B", L"Card", L"User In"};
    return std::wstring(names[(code - 1) / 3]) + L" 1–" + std::to_wstring(2 + 2 * ((code - 1) % 3));
}
constexpr int userGroups[] = {0, 1, 33, 81, 129, 161, 167, 169, 185, 201, 207};
constexpr const wchar_t* userGroupNames[] = {L"Off", L"Local", L"AES50-A", L"AES50-B", L"Card",
                                              L"Aux In", L"Talkback", L"Out", L"P16", L"Aux Out", L"Monitor"};
int userGroup(int code) {
    return int(std::upper_bound(std::begin(userGroups), std::end(userGroups), code) - userGroups) - 1;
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
    if (tab == 2 && outputNumber >= 6) return x32::aesPatch + outputNumber - 6;
    return outputNumber + (tab == 1 ? x32::outPatch : tab == 2 ? x32::auxPatch : x32::p16Patch);
}

void Rack::editRouting(int enc, int steps, bool push, x32::Mixer& m) {
    using namespace x32;
    auto change = [&](int value, int lo, int hi) { return std::clamp(value + steps, lo, hi); };
    if (routingUtility) {
        if (push && enc == 5) {
            auto& patch = m.inputPatch();
            // Read all sources before replacing the table when swapping User In banks.
            auto converted = m.userIn;
            for (int i = 0; i < channelCount; ++i)
                converted[i] = m.bankSource(patch.banks[i / 8], i % 8);
            m.userIn = converted;
            for (int i = 0; i < 4; ++i) patch.banks[i] = inputBank(bankCount + i);
            routingUtility = false;
            routingChoices = {};
        }
        return;
    }
    auto& pending = routingChoices[enc];
    auto select = [&](auto& value, int max) {
        if (push) {
            if (pending) value = static_cast<std::decay_t<decltype(value)>>(*pending);
            pending.reset();
        } else pending = change(pending.value_or(int(value)), 0, max);
    };
    if (tab == 0) {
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
    } else if (tab >= 1 && tab <= 3) {
        auto& route = m.outputs[outputIndex()];
        if (enc == 0 && (!push || tab == 3)) {
            outputNumber = push ? (outputNumber + 1) % 16 : change(outputNumber, 0, tab == 2 ? 7 : 15);
            routingChoices = {};
        } else if (enc == 1 && push) route.invert = !route.invert;
        else if (enc == 2 && !push)
            routingChoices[3] = categories[change(category(routingChoices[3].value_or(route.signal)), 0, 5)];
        else if (enc == 3) select(route.signal, signalCount - 1);
        else if (enc == 4) {
            int pos = route.position();
            select(pos, 8);
            route.setPosition(pos);
        } else if (enc == 5 && tab == 1) {
            auto& delay = m.outputDelays[outputNumber];
            if (push) delay.on = !delay.on;
            else delay.tenths = change(delay.tenths, 3, 5000);
        }
    } else if (tab == 8) {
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
            if (!push) candidate = userGroups[change(userGroup(candidate.value_or(source)), 0, output ? 10 : 6)];
            break;
        case 2: select(source, output ? 208 : 168); break;
        }
    } else if (tab == 7) {
        if (enc < 4) select(m.xlrBanks[enc], outputBankCount - 1);
    } else if (tab >= 4 && enc < (tab == 4 ? 4 : 6)) {
        int k = enc + (tab == 4 ? 0 : tab == 5 ? 4 : 10);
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
                column(i, L"Aux In Remap", 16, routingPlayback == mixer.playback ? routingChoices[i].value_or(active) : active, active, auxRemapName);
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
