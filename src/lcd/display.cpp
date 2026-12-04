#include "ui/rack.h"
#include "ui/drawing.h"
#include "mix_labels.h"
#include <algorithm>
#include <cmath>

using namespace Gdiplus;
using namespace rackart;
namespace {
constexpr DWORD ink = 0x172b42, blue = 0x465e96, yellow = 0xffcf45, white = 0xe6f4fb;
const wchar_t *homeTabs[] = {L"home", L"config", L"gate", L"dyn", L"eq", L"sends", L"main"};
const wchar_t *routeTabs[] = {L"home",     L"analog out", L"aux out", L"p16 out",
                              L"card out", L"aes50-a",    L"aes50-b", L"xlr out", L"user"};
const wchar_t* meterTabs[] = {L"channel", L"mix bus", L"aux/fx", L"in/out", L"rta"};
const wchar_t* rtaOptions[] = {L"Pre EQ", L"Spectrograph", L"Solo Priority"};
std::wstring rtaSourceName(int source) {
    return source == 0 ? L"Selected" : source == 1 ? L"Monitor" : x32::stripName(source-2);
}
int mixPeer(int strip, int row) {
    using namespace x32;
    if (strip < busStrip) return busStrip + row;
    if (strip >= matrixStrip && strip < stereoStrip)
        return row < 16 ? busStrip + row : stereoStrip + row - 16;
    return row;
}
struct HomeSend {
    int source, destination, index;
    HomeSend(int strip, int peer) {
        source = strip < x32::busStrip ? strip : peer;
        destination = strip < x32::busStrip ? peer : strip;
        index = destination - (source < x32::busStrip ? x32::busStrip : x32::matrixStrip);
    }
};
} // namespace

// HOME rows correspond to sends, summing inputs or DCA members.
int Rack::mixRows(int strip) {
    using namespace x32;
    if (strip < busStrip) return 16;
    if (strip < matrixStrip) return busStrip;
    if (strip < stereoStrip) return 18;
    return strip < dcaStrip ? matrixStrip : stereoStrip;
}

int Rack::lastTab(int page) {
    if (page == usbKey) return 1;
    if (page == effectsKey) return 8;
    if (page == libraryKey) return 2;
    if (page == metersKey) return int(std::size(meterTabs)) - 1;
    if (page == monitorKey || page == scenesKey) return 3;
    if (page == routingKey) return int(std::size(routeTabs)) - 1;
    return page == homeKey || page == setupKey ? 6 : 0;
}
bool Rack::homeTabAvailable(int strip, int tab) {
    using namespace x32;
    if (tab == 0 || tab == 6) return true;
    if (tab == 5) return sendCount(strip) != 0;
    return (tab == 1 && strip < matrixStrip) || HomePage::processingTab(strip,tab);
}

void Rack::editEncoder(int enc, int steps, bool push, x32::Mixer& m) {
    using namespace x32;
    auto change = [&](int value, int lo, int hi) { return std::clamp(value + steps, lo, hi); };
    auto adjust = [&](Fader& f) { f.setStep(f.step() + steps * 5); };
    auto& ch = m.channel(displayStrip);
    auto& level = m.level(displayStrip);
    if (page == metersKey) {
        if (!onRta()) return;
        auto& r = m.rta;
        switch (enc) {
        case 0:
            if (push) {
                bool* options[] = {&r.eqPre,&r.eqSpec,&r.soloPriority};
                *options[rtaOption] = !*options[rtaOption];
            } else rtaOption = change(rtaOption,0,2);
            break;
        case 1: if (push) r.meterSpec = !r.meterSpec; break;
        case 3:
            if (push) r.autoGain = !r.autoGain;
            else if (!r.autoGain) r.gain = change(r.gain,0,10);
            break;
        case 4:
            if (push) r.meterPre = !r.meterPre;
            else r.visibility = change(r.visibility,0,12);
            break;
        case 5:
            if (push) {
                if (rtaCandidate >= 0) r.source = rtaCandidate;
                rtaCandidate = -1;
            } else rtaCandidate = change(rtaCandidate < 0 ? r.source : rtaCandidate,0,dcaStrip+1);
            break;
        }
    }
    else if (page==usbKey) {
        editUsb(enc, steps, push, m);
    }
    else if (page == libraryKey || channelUtility) editLibrary(enc,steps,push,m);
    else if (page == scenesKey) editScenes(enc, steps, push, m);
    else if (page == routingKey) editRouting(enc, steps, push, m);
    else if (page == homeKey && x32::HomePage::supports(displayStrip,tab)) {
        int selected = homePage.edit(displayStrip,*this,enc,steps,push,m);
        if (selected != displayStrip) select(selected,m);
    } else if (page == homeKey && tab == 0 && !layer && displayStrip >= matrixStrip) {
        int peer = mixPeer(displayStrip, mixRow);
        if (enc == 0) {
            if (!push) mixRow = change(mixRow, 0, mixRows(displayStrip) - 1);
        } else if (enc == 3 && displayStrip < stereoStrip && push) {
            m.setLinked(displayStrip, !m.linked(displayStrip));
        } else if (enc == 4 && push) m.setSolo(displayStrip, !ch.solo);
        else if (enc == 5) {
            if (push) level.on = !level.on;
            else adjust(level.fader);
        } else if (displayStrip < stereoStrip) {
            auto [src, dst, k] = HomeSend(displayStrip, peer);
            auto& send = m.send(src, k);
            auto& tap = m.channel(src).taps[k / 2];
            if (enc == 1) {
                if (push) send.level.on = !send.level.on;
                else if (tap != Tap::subgroup) adjust(send.level.fader);
            } else if (enc == 2 && !push) {
                if (m.linked(dst)) m.setPan(src, change(m.pan(src,k), -50, 50), k);
                else tap = Tap(change(int(tap), 0, int(src < busStrip ? Tap::subgroup : Tap::postFader)));
            }
        } else if (enc == 1) {
            auto& member = m.channel(peer);
            if (displayStrip >= dcaStrip) {
                if (push) member.dcaMask ^= 1u << (displayStrip - dcaStrip);
            } else if (displayStrip == stereoStrip) {
                if (push) member.mainLR = !member.mainLR;
                else m.setPan(peer, change(m.pan(peer), -50, 50));
            } else {
                if (push) member.mono = !member.mono;
                else adjust(member.monoLevel);
            }
        }
    } else if (page == homeKey && tab == 0 && layer && enc == 2 && displayStrip < stereoStrip) {
        if (push)
            ch.dcaMask ^= 1u << dca;
        else
            dca = change(dca, 0, 7);
    } else if (page == setupKey) {
        editSetup(enc,steps,push,m);
    } else if (page == monitorKey) {
        editMonitor(enc, steps, push, m);
    } else if (page == effectsKey) editEffects(enc,steps,push,m);
    else
        notice = L"Encoder " + std::to_wstring(enc + 1);
}

x32::RtaView Rack::rtaView(const x32::Mixer& mixer, bool windowVisible) const {
    if (!windowVisible || !ready() || mode == PanelMode::rear) return x32::RtaView::hidden;
    if (onRta()) return x32::RtaView::meters;
    if (notice.empty() && page == homeKey && tab == 4 && x32::HomePage::supports(displayStrip,tab) &&
        mixer.rta.opacity()) return x32::RtaView::eq;
    return x32::RtaView::hidden;
}

void Rack::screen(Graphics &g, const x32::Mixer &mixer, const x32::Connections& connections) {
    auto save = g.Save();
    lcd::Canvas canvas(g,stripIcons.get());
    g.SetClip(Gdiplus::Rect(0, 0, 800, 480));
    if (consoleLocked) {
        canvas.box(0,0,800,480,lcd::background);
        canvas.text(L"X",0,0,800,480,220,lcd::paper,true);
    } else {
        drawPage(g, canvas, mixer, connections);
        if (channelUtility) drawLibrary(g,canvas,mixer);
        if (usbFoldersOpen) drawUsbFolders(canvas);
        if (muteGroupsOpen) {
            canvas.box(0, 393, 800, 87, lcd::background);
            for (int i = 0; i < 6; ++i) {
                int x = i * 800 / 6 + 6;
                canvas.encoder(i, {{}, {}, L"Mute", -1, bool(mixer.mutedGroups & (1u << i))});
                canvas.badge(std::to_wstring(i + 1), x, 401, 21, false);
                canvas.text(L"Mute Grp", x + 23, 399, 96, 24, 16);
            }
        }
    }
    g.Restore(save);
}

void Rack::drawPage(Graphics &g, lcd::Canvas &canvas, const x32::Mixer &mixer, const x32::Connections& connections) {
    const auto& channel=mixer.channel(displayStrip);
    const auto now = consoleTime();
    int headerStrip = page == setupKey && tab == 4 ? setupStrip : displayStrip;
    const auto& tag = setup.strips[headerStrip];
    wchar_t elapsed[32];
    swprintf_s(elapsed,L"%02u:%02u:%02u",recordSeconds/3600,recordSeconds/60%60,recordSeconds%60);
    canvas.status(x32::stripName(headerStrip), !tag.name.empty() ? std::wstring(tag.name.begin(),tag.name.end()) :
                  headerStrip<x32::fxStrip ? x32::slotName(mixer.sourceSlot[headerStrip]) : L"",now,
                  tag.icon,tag.color,setup.clockSource,mixer.rate(),show.current,
                  show.current < 0 ? L"" : std::wstring(show.slots[show.current].name.begin(),show.slots[show.current].name.end()),
                  sceneLabel(sceneRow), recordName, elapsed, usbRecording, usbPlaying);
    if (page == usbKey) {
        drawUsb(canvas, mixer, elapsed);
        return;
    }
    if (page == effectsKey) { drawEffects(g,canvas,mixer); return; }
    if (page == libraryKey) {
        drawLibrary(g,canvas,mixer);
        return;
    }
    if (page == scenesKey && notice.empty()) {
        drawScenes(canvas);
        return;
    }
    if (shutdownScreen) {
        constexpr DWORD blue = 0x4168aa, light = 0xc0dfef;
        canvas.box(100, 176, 600, 204, blue);
        canvas.box(108, 182, 584, 191, lcd::paper);
        canvas.box(114, 188, 572, 179, blue);
        auto clip = g.Save();
        g.SetClip(Gdiplus::Rect(100, 176, 600, 204), CombineModeIntersect);
        canvas.ellipse(92, 164, 176, 180, light, light);
        canvas.box(168, 209, 24, 67, blue);
        canvas.box(168, 286, 24, 18, blue);
        g.Restore(clip);
        canvas.text(L"You can safely switch off the console now", 267, 221, 384, 23, 16, lcd::paper, true);
        canvas.text(L"(or press HOME to continue)", 267, 242, 384, 23, 16, lcd::paper, true);
        return;
    }
    if (page == setupKey && notice.empty()) {
        drawSetup(canvas,mixer,now);
        return;
    }
    bool isHome = page == homeKey, routePage = page == routingKey;
    bool meterPage = page == metersKey;
    const wchar_t* monitorTabs[] = {L"monitor", L"talkback A", L"talkback B", L"oscillator"};
    int tabs = routePage ? int(std::size(routeTabs)) : isHome ? 7 : meterPage ? int(std::size(meterTabs)) : page == monitorKey ? 4 : 0;
    const int firstTab = routePage ? std::max(0,tab-6) : 0;
    int routeX = 97;
    for (int i = firstTab; i < (routePage ? firstTab+7 : tabs); ++i) {
        bool available = !isHome || homeTabAvailable(displayStrip, i);
        const wchar_t* title = isHome    ? homeTabs[i]
                               : routePage ? routeTabs[i]
                               : meterPage ? meterTabs[i]
                                           : monitorTabs[i];
        constexpr int monitorEdges[] = {97, 197, 308, 419, 519};
        constexpr int routeWidths[] = {68,117,89,89,95,89,89,86,68};
        int x = page == monitorKey ? monitorEdges[i] : routePage ? routeX : 97 + i * 100;
        int w = page == monitorKey ? monitorEdges[i+1] - x - 2 : routePage ? routeWidths[i] - 2 : 98;
        if (routePage) routeX += routeWidths[i];
        canvas.tabTitle(x, w, title, i == tab, available);
    }
    if (notice.empty() && routePage) {
        drawRouting(g, canvas, mixer, connections);
        return;
    }
    if (notice.empty() && page == monitorKey) {
        drawMonitor(canvas, mixer);
        return;
    }
    if (notice.empty() && isHome && x32::HomePage::supports(displayStrip,tab)) {
        homePage.draw(canvas,displayStrip,*this,mixer,meters,mainDb,spectrum);
        return;
    }
    if (!meterPage || onRta()) canvas.pageBody();
    std::array<std::wstring, 6> knobs{}, buttons{};
    const bool ready = notice.empty() && tab == 0;
    if (notice.empty() && isHome && tab == 0 && layer && displayStrip < x32::stereoStrip) {
        knobs[2] = L"DCA " + std::to_wstring(dca + 1);
        buttons[2] = channel.dcaMask & (1u << dca) ? L"● Assign" : L"Assign";
        label(g, L"DCA Groups", 10, 95, 780, 50, 24, ink);
        for (int i = 0; i < 8; ++i) {
            fill(g, 20 + i * 95, 155, 83, 60, channel.dcaMask & (1u << i) ? yellow : blue);
            label(g, std::to_wstring(i + 1), 20 + i * 95, 155, 83, 60, 28, white, true);
        }
    } else if (ready && isHome && displayStrip >= x32::matrixStrip) {
        using namespace x32;
        int peer = mixPeer(displayStrip, mixRow);
        int count = mixRows(displayStrip);
        bool outgoing = displayStrip < busStrip;
        label(g, outgoing ? L"Sends" : displayStrip >= dcaStrip ? L"DCA Members" : L"Sources",
              8, 90, 233, 29, 21, ink, true, true);
        int start = std::clamp(mixRow - 4, 0, count - 8);
        for (int i = start; i < start + 8; ++i) {
            int id = mixPeer(displayStrip, i);
            int y = 122 + (i - start) * 32;
            fill(g, 8, y, 233, 30, i == mixRow ? yellow : 0xa2c5dc);
            label(g, stripName(id), 13, y, 123, 30, 20, ink);
            std::wstring value;
            if (displayStrip < stereoStrip) {
                auto [src, dst, k] = HomeSend(displayStrip, id);
                const auto& send = mixer.send(src, k);
                value = !send.level.on ? L"Off" : mixer.channel(src).taps[k/2] == Tap::subgroup ?
                    L"Group" : faderText(send.level.fader);
            } else {
                const auto& member = mixer.channel(id);
                bool assigned = displayStrip == stereoStrip ? member.mainLR :
                    displayStrip == monoStrip ? member.mono : (member.dcaMask & (1u << (displayStrip - dcaStrip))) != 0;
                value = assigned ? L"●" : L"—";
            }
            label(g, value, 135, y, 99, 30, 18, ink, true);
        }
        const auto& level = mixer.level(displayStrip);
        knobs[0] = stripName(peer);
        std::wstring detail;
        if (displayStrip < stereoStrip) {
            auto [src, dst, k] = HomeSend(displayStrip, peer);
            const auto& send = mixer.send(src, k);
            auto tap = mixer.channel(src).taps[k / 2];
            detail = stripName(src) + L" → " + stripName(dst);
            knobs[1] = tap == Tap::subgroup ? L"Sub Group" : faderText(send.level.fader);
            buttons[1] = send.level.on ? L"● Send" : L"Send";
            knobs[2] = mixer.linked(dst) ? panText(mixer.pan(src,k)) : tapName(tap);
            buttons[3] = mixer.linked(displayStrip) ? L"● Link "+linkedPairName(displayStrip) : L"Link";
        } else if (displayStrip < dcaStrip) {
            const auto& src = mixer.channel(peer);
            detail = stripName(peer) + L" → " + stripName(displayStrip);
            knobs[1] = displayStrip == stereoStrip ? panText(mixer.pan(peer)) : faderText(src.monoLevel);
            bool assigned = displayStrip == stereoStrip ? src.mainLR : src.mono;
            buttons[1] = assigned ? L"● Assign" : L"Assign";
        } else {
            auto mask = 1u << (displayStrip - dcaStrip);
            int members = 0;
            for (int i = 0; i < count; ++i)
                if (mixer.channel(i).dcaMask & mask) ++members;
            detail = L"Assigned channels: " + std::to_wstring(members);
            buttons[1] = mixer.channel(peer).dcaMask & mask ? L"● Assign" : L"Assign";
        }
        label(g, stripName(displayStrip), 235, 103, 540, 65, 40, ink, true, true);
        label(g, detail, 222, 181, 566, 53, 28, ink, true);
        knobs[5] = faderText(level.fader);
        label(g, level.on ? knobs[5] : L"MUTE", 225, 246, 560, 60, 34, ink, true);
        if (displayStrip < dcaStrip) {
            float peak = meters.strips[displayStrip];
            float db = 20 * std::log10(std::max(peak, 0.001f));
            fill(g, 266, 328, 474, 14, blue);
            fill(g, 266, 328, int(474 * std::clamp(1 + db / 60, 0.f, 1.f)), 14, 0x54ba79);
        }
        buttons[4] = channel.solo ? L"● Solo" : L"Solo";
        buttons[5] = level.on ? L"Mute" : L"● Mute";
    } else if (meterPage) {
        if (onRta()) {
            const auto& r = mixer.rta;
            canvas.panel(8,94,784,210,lcd::well);
            if (spectrum.tap == x32::analysisTap(mixer,displayStrip,x32::RtaView::meters))
                canvas.spectrum(33,103,737,171,spectrum,r.meterSpec,r.gain*6,r.autoGain,100);
            const wchar_t* ticks[] = {L"20",L"40",L"80",L"160",L"320",L"640",L"1.25k",L"2.5k",L"5k",L"10k"};
            for (int i=0;i<10;++i) canvas.text(ticks[i],14+i*74,278,45,19,13,lcd::paper);
            bool enabled[] = {r.eqPre,r.eqSpec,r.soloPriority};
            for (int i=0;i<3;++i) {
                int x = 14+i*164;
                canvas.badge(rtaOptions[i],x,335,150,enabled[i]);
                if (i==rtaOption) canvas.line(x,360,x+150,360,lcd::amber,2);
            }
            canvas.encoder(0,{L"Select",rtaOptions[rtaOption],L"Set",-1,enabled[rtaOption]});
            canvas.encoder(1,{L"RTA",{},r.meterSpec ? L"Spec" : L"Bar",-1,false,L"Bar",L"Spec"});
            canvas.encoder(2,{});
            canvas.encoder(3,{L"RTA Gain", r.autoGain ? L"Auto" : std::to_wstring(r.gain*6), L"Auto Gain",
                              -1, r.autoGain, {}, {}, r.autoGain ? L"" : L"dB"});
            canvas.encoder(4,{L"EQ Overlay",std::to_wstring(r.opacity())+L" %",r.meterPre ? L"Pre" : L"Post",-1,false,L"Pre",L"Post"});
            int source = rtaCandidate < 0 ? r.source : rtaCandidate;
            canvas.encoder(5,{L"Source",rtaSourceName(source),L"Set",-1,source!=r.source});
        } else drawMeters(canvas, mixer);
        return;
    } else {
        label(g, notice.empty() ? controls[page].name : notice, 0, 146, 800, 72, 48, ink, true, true);
    }
    for (int i = 0; i < 6; ++i)
        canvas.encoder(i, {{}, knobs[i], buttons[i]});
}
