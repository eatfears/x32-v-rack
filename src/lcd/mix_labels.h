#pragma once
#include "profile.h"
#include "signal/mixer.h"
#include <cwchar>
#include <string>

namespace x32 {
inline std::wstring channelNumber(int index) {
    return (index < 9 ? L"0" : L"") + std::to_wstring(index + 1);
}
inline std::wstring patchSourceName(int code) {
    if (!code) return L"Off";
    if (code == 167 || code == 168) return code == 167 ? L"TB Int [N/A]" : L"TB Ext";
    if (code >= 207) return code == 207 ? L"Monitor L" : L"Monitor R";
    constexpr int first[] = {1,33,81,129,161,169,185,201};
    constexpr const wchar_t* names[] = {L"Local",L"AES50-A",L"AES50-B",L"Card",L"Aux In",L"Out",L"P16",L"Aux Out"};
    int group = 7;
    while (code < first[group]) --group;
    auto text = std::wstring(names[group]) + L" " + std::to_wstring(code - first[group] + 1);
    return code >= 17 && code <= 32 ? L"[" + text + L"]" : text;
}
inline std::wstring bankName(Bank bank, int offset = 0, int width = bankSize,
                             lcd::Profile profile = lcd::Profile::classic,const wchar_t* rackOutputLabel=L"Output ") {
    const bool rack413 = profile == lcd::Profile::v4_13;
    const wchar_t* dash = rack413 ? L"-" : L"–";
    if (bank == Bank::auxMonitor || bank == Bank::auxTalk) {
        if (width == 4 && !offset)
            return std::wstring(bank == Bank::auxTalk ? L"Aux In 1" : L"Aux Out 1") + dash + L"4";
        const auto prefix = rack413 && bank == Bank::auxTalk ? L"AuxIn " : L"Aux ";
        return std::wstring(prefix) + (offset ? L"5" : L"1") + dash + L"6/" + (bank == Bank::auxTalk ? L"TB" : L"Mon");
    }
    constexpr Bank starts[] = {Bank::local1,Bank::aesA1,Bank::aesB1,Bank::card1,Bank::out1,Bank::p16_1,Bank::userOut1,Bank::userIn1};
    const wchar_t* names[] = {L"Local ",rack413 ? L"AES50 A" : L"AES50-A ",rack413 ? L"AES50 B" : L"AES50-B ",
                              L"Card ",rack413 ? rackOutputLabel : L"Out ",L"P16 ",L"User Out ",L"User In "};
    int group = int(std::size(starts)) - 1;
    while (bank < starts[group]) --group;
    int first = 1 + (int(bank) - int(starts[group])) * bankSize + offset;
    auto text = names[group] + std::to_wstring(first) + dash + std::to_wstring(first + width - 1);
    return bank == Bank::local17 || bank == Bank::local25 ? L"[" + text + L"]" : text;
}
inline std::wstring stripName(int i) {
    if (i < auxStrip) return L"Ch " + channelNumber(i);
    if (i < fxStrip) return i >= 38 ? (i == 38 ? L"USB L" : L"USB R") : L"Aux " + channelNumber(i - auxStrip);
    if (i < busStrip) return L"FX " + std::to_wstring(1 + (i - fxStrip) / 2) + (i % 2 ? L"R" : L"L");
    if (i < matrixStrip) return L"Bus " + channelNumber(i - busStrip);
    if (i < stereoStrip) return L"Mtx " + channelNumber(i - matrixStrip);
    if (i < dcaStrip) return i == stereoStrip ? L"Main LR" : L"Main M/C";
    return L"DCA " + channelNumber(i - dcaStrip);
}
inline std::wstring linkedPairName(int id) {
    if (id==auxStrip+6 || id==auxStrip+7 || (id>=fxStrip && id<busStrip)) return L"L/R";
    int start=id<auxStrip ? 0 : id<fxStrip ? auxStrip : id<matrixStrip ? busStrip : matrixStrip;
    int left=((id-start)&~1)+1;
    return std::to_wstring(left)+L"–"+std::to_wstring(left+1);
}
inline std::wstring signalName(int i) {
    if (i >= directOut && i < listenL) return stripName(i - directOut);
    if (i >= busOut && i < directOut) return stripName(busStrip + i - busOut);
    if (i >= listenL) return i == listenL ? L"Monitor L" : i == listenR ? L"Monitor R" : L"Talkback";
    constexpr const wchar_t* labels[] = {L"Off", L"Main L", L"Main R", L"Main C/M"};
    return labels[i];
}
inline int outputSignalStrip(int signal) {
    if (signal >= directOut && signal < listenL) return signal - directOut;
    if (signal >= busOut && signal < directOut) return busStrip + signal - busOut;
    if (signal == mainMono) return monoStrip;
    if (signal == mainL || signal == mainR) return stereoStrip;
    return -1;
}
inline std::wstring outputSignalName413(int signal) {
    if (signal == off) return L"OFF";
    if (signal == mainMono) return L"Main M/C";
    if (signal >= busOut && signal < matrixOut) return L"MixBus " + std::to_wstring(signal - busOut + 1);
    return signalName(signal);
}
inline std::wstring slotName(int slot) {
    return slot == 0 ? L"Off" : slot <= channelCount ? L"In " + channelNumber(slot - 1) : stripName(slot - 1);
}
inline const wchar_t* tapName(Tap tap) {
    constexpr const wchar_t* labels[] = {L"Input",     L"Pre EQ",     L"Post EQ",
                                         L"Pre Fader", L"Post Fader", L"Sub Group"};
    return labels[int(tap)];
}
inline std::wstring panText(int pan) {
    if (!pan) return L"0";
    return (pan < 0 ? L"L " : L"R ") + std::to_wstring(2 * (pan < 0 ? -pan : pan));
}
inline std::wstring faderText(const Fader& fader) {
    if (!fader.step()) return L"−∞ dB";
    wchar_t text[24];
    std::swprintf(text, 24, L"%.1f dB", fader.db() > -0.05f && fader.db() < 0.05f ? 0.0 : fader.db());
    return text;
}
}
