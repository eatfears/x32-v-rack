#include "ui/rack.h"
#include "ui/drawing.h"
#include "mix_labels.h"
#include "scene_labels.h"
#include "effects/effect_signal.h"
#include "effects/effects.h"
#include <algorithm>
#include <cmath>

using namespace Gdiplus;
using namespace rackart;
namespace {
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

void Rack::drawTabs(lcd::Canvas& canvas) const {
    const auto list = lcd::section(page == monitorKey ? lcd::Profile::classic : profile, page);
    const int first = std::max(0, tab + 1 - list.visible);
    int x = 97;
    for (int i = first; i < first + list.visible; ++i) {
        const auto& item = list.tabs[i];
        canvas.tabTitle(x, item.width - 2, item.title, i == tab, lcd::tabAvailable(page, displayStrip, item.id));
        x += item.width;
    }
}
void Rack::editEncoder(int enc, int steps, bool push, x32::Mixer& m) {
    using namespace x32;
    auto change = [&](int value, int lo, int hi) { return std::clamp(value + steps, lo, hi); };
    auto adjust = [&](Fader& f) { f.setStep(f.step() + steps * 5); };
    auto& ch = m.channel(displayStrip);
    auto& level = m.level(displayStrip);
    if (page == metersKey) {
        if (profile == lcd::Profile::v4_13) {
            editMeters413(enc,steps,push,m);
            return;
        }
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
    if (profile==lcd::Profile::v4_13 && page==effectsKey && tab>0 && mixer.rta.opacity()) {
        const auto& fx=mixer.effects[tab-1];
        if (fx.type>=x32::fxdsp::DualGEQ && fx.type<=x32::fxdsp::TrueEQ) {
            const bool right=x32::effectControls(fx.type).size()==64 && layer>0;
            return {x32::RtaView::graphicEq,2*(tab-1)+int(right)};
        }
    }
    if (notice.empty() && page == homeKey && tab == 4 && x32::HomePage::supports(displayStrip,tab) &&
        mixer.rta.opacity()) return x32::RtaView::eq;
    return x32::RtaView::hidden;
}

void Rack::screen(Graphics &g, const x32::Mixer &mixer, const x32::Connections& connections, const SYSTEMTIME& now) {
    auto save = g.Save();
    const bool preview = profile == lcd::Profile::v4_13;
    lcd::Canvas canvas(g,stripIcons.get(),preview ? lcd::palette413 : lcd::classicPalette);
    g.SetClip(Gdiplus::Rect(0, 0, 800, 480));
    if (consoleLocked) {
        canvas.box(0,0,800,480,canvas.colors.background);
        canvas.text(L"X",0,0,800,480,220,canvas.colors.paper,true);
    } else {
        drawPage(g, canvas, mixer, connections, now);
    }
    if (!consoleLocked && !shutdownScreen) {
        if (channelUtility && !preview) drawLibrary(g,canvas,mixer);
        if (usbFoldersOpen) drawUsbFolders(canvas);
        if (muteGroupsOpen && preview) {
            drawMuteGroups413(canvas,mixer);
        } else if (muteGroupsOpen) {
            canvas.box(0, 393, 800, 87, canvas.colors.background);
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

void Rack::drawHeader413(lcd::Canvas& c, const x32::Mixer& mixer, const SYSTEMTIME& now, const wchar_t* elapsed) const {
    namespace type = lcd::type413;
    const int strip = page==setupKey && tab==4 ? setupStrip : displayStrip;
    const auto& tag = setup.strips[strip];
    const auto& p = c.colors;
    namespace frame = lcd::frame413;
    c.pixelBox(0,0,frame::width,frame::height,p.background);
    c.box(0,0,92,77,p.tab);
    c.stripIcon(tag.icon,Gdiplus::Rect(5,1,31,31),true);
    c.box(63,5,16,18,p.border);
    c.box(65,7,12,14,p.tab);
    c.text(L"C",65,6,12,16,type::detail,p.paper);
    c.box(83,0,8,77,lcd::stripColors[tag.color % 8]);
    auto name = strip < x32::channelCount ? L"CH" + std::to_wstring(strip+1) : x32::stripName(strip);
    c.text(name,4,29,77,24,type::heading,p.paper,true);
    c.line(4,54,79,54,p.border);
    c.text(std::wstring(tag.name.begin(),tag.name.end()),4,54,77,22,type::label,p.paper,true);
    // Adjacent cells share the border at their common edge.
    constexpr int rowDivider = 22, bottom = 43;
    constexpr int cueLeft = 95, titleLeft = 163, sceneRight = 302;
    constexpr int usbLeft = 305, timeEnd = 385, transportEnd = 411, usbRight = 492;
    auto cell = [&](int left, int top, int right, int base, DWORD fill) {
        c.box(left,top,right-left+1,base-top+1,p.well);
        c.box(left+1,top+1,right-left-1,base-top-1,fill);
    };
    cell(cueLeft,0,titleLeft,bottom,p.tab);
    constexpr int cueInset = 4;
    c.box(cueLeft+cueInset,rowDivider,titleLeft-cueLeft-2*cueInset,1,p.border);
    cell(titleLeft,0,sceneRight,rowDivider,p.background);
    cell(titleLeft,rowDivider,sceneRight,bottom,p.background);
    if (auto cue=show.cue(show.currentCue)) {
        c.text(lcd::cueIndexLabel(cue->number),cueLeft+1,1,titleLeft-cueLeft-1,rowDivider-1,type::value,p.paper);
        c.text(lcd::sceneText(cue->name),titleLeft+1,1,sceneRight-titleLeft-1,rowDivider-1,type::label,p.paper);
    } else if (show.current >= 0 && !show.independentCues) {
        c.text(std::to_wstring(show.current+1),cueLeft+1,1,titleLeft-cueLeft-1,rowDivider-1,type::value,p.paper);
        c.text(sceneTitle(show.current),titleLeft+1,1,sceneRight-titleLeft-1,rowDivider-1,type::label,p.paper);
    }
    c.text(L"CUE",cueLeft+1,rowDivider+1,titleLeft-cueLeft-1,bottom-rowDivider-1,type::detail,p.paper);
    cell(usbLeft,0,usbRight,rowDivider,p.background);
    cell(usbLeft,rowDivider,timeEnd,bottom,p.background);
    cell(timeEnd,rowDivider,transportEnd,bottom,p.background);
    cell(transportEnd,rowDivider,usbRight,bottom,p.background);
    c.text(presetUsb.empty() ? L"No USB drive" : recordName,usbLeft+1,1,usbRight-usbLeft-1,rowDivider-1,type::label,p.paper);
    if (!presetUsb.empty())
        c.text(elapsed,usbLeft+1,rowDivider+1,timeEnd-usbLeft-1,bottom-rowDivider-1,type::value,p.paper);
    if (!presetUsb.empty())
        c.text(usbRecording ? L"●" : usbPaused ? L"Ⅱ" : usbPlaying ? L"▶" : L"■",timeEnd+1,rowDivider+1,transportEnd-timeEnd-1,bottom-rowDivider-1,type::value,usbRecording ? p.recordButton : p.paper);
    if (!presetUsb.empty() && !usbRecording && !loadedTrack.empty()) {
        const auto remaining=trackDuration-std::min(trackDuration,recordSeconds);
        wchar_t timeLeft[24];
        swprintf_s(timeLeft,L"-%u:%02u:%02u",remaining/3600,remaining/60%60,remaining%60);
        c.text(timeLeft,transportEnd+1,rowDivider+1,usbRight-transportEnd-1,bottom-rowDivider-1,type::value,p.paper);
    }
    constexpr const wchar_t* clocks[] = {L"L",L"A",L"B",L"C"};
    for (int i=0;i<4;++i) {
        int x=495+(i/2)*85, y=(i%2)*22;
        c.box(x,y,84,21,p.well);
        c.box(x+1,y+1,82,19,p.background);
        c.box(x+5,y+7,7,7,i<2 ? p.well : i==2 && setup.clockSource ? p.statusUnlocked : p.statusReady);
        std::wstring field = i==0 ? L"A:    -" : i==1 ? L"B:    -" : i==3 ? L"C: USB" :
            std::wstring(clocks[setup.clockSource]) + (mixer.rate()==x32::sampleRate44k1 ? L": 44.1K" : L": 48K");
        c.text(field,x+15,y,67,21,type::detail,p.paper,true);
    }
    wchar_t time[8], seconds[4];
    const int hour=(setup.extraPreferences&1) ? (now.wHour+11)%12+1 : now.wHour;
    swprintf_s(time,L"%02d:%02d",hour,now.wMinute);
    swprintf_s(seconds,L":%02d",now.wSecond);
    c.box(667,0,133,44,p.tab);
    c.textRight(time,667,0,91,44,28,p.amber,true);
    c.text(seconds,758,12,42,30,17,p.amber,true,true);
    if (shutdownScreen) return;
    const auto list = lcd::section(profile,page);
    const auto tabText = [&](bool active) { return active ? p.paper : p.border; };
    if (page == routingKey) {
        const bool block = lcd::routingPage(profile,tab) <= lcd::RoutingPage::xlr;
        const int groupX = block ? 97 : 263, start = block ? 0 : 5, end = block ? 5 : list.count;
        int x = block ? 170 : 346;
        c.pixelBox(groupX,46,x-groupX,frame::bodyTop-46,p.face);
        c.text(block ? L"BLOCK" : L"PATCH",groupX,46,x-groupX,33,type::heading,p.paper);
        for (int i=start; i<end; ++i) {
            const int w=list.tabs[i].width;
            c.pixelBox(x,46,w,frame::tabBottom(i==tab)-46,i==tab ? p.amber : p.face);
            if (i==tab) c.pixelBox(x+3,49,w-6,27,p.well);
            c.text(list.tabs[i].title,x,46,w,33,type::heading,tabText(i==tab));
            x+=w;
        }
        const int other=block ? x+8 : 98;
        c.pixelBox(other,50,154,frame::tabBottom(false)-50,p.tab);
        c.text(block ? L"PATCH POINTS" : L"BLOCK ROUTING",other,50,154,27,type::compactHeading,tabText(false));
        return;
    }
    int x = 97;
    for (int i=0;i<list.count;++i) {
        const auto& item=list.tabs[i];
        const int top=i==tab ? 47 : 51;
        c.pixelBox(x,top,item.width-1,frame::tabBottom(i==tab)-top,i==tab ? p.face : p.tab);
        const auto color = lcd::tabAvailable(page,displayStrip,item.id) ? tabText(i==tab) : p.face;
        c.text(item.title,x,top,item.width-1,78-top,i==tab ? type::activeTab : type::heading,color);
        x+=item.width;
    }
}

void Rack::drawPage(Graphics &g, lcd::Canvas &canvas, const x32::Mixer &mixer, const x32::Connections& connections, const SYSTEMTIME& now) {
    const auto& channel=mixer.channel(displayStrip);
    int headerStrip = page == setupKey && tab == 4 ? setupStrip : displayStrip;
    const auto& tag = setup.strips[headerStrip];
    wchar_t elapsed[32];
    swprintf_s(elapsed,L"%02u:%02u:%02u",recordSeconds/3600,recordSeconds/60%60,recordSeconds%60);
    const bool preview = profile == lcd::Profile::v4_13;
    if (preview)
        drawHeader413(canvas,mixer,now,elapsed);
    else canvas.status(x32::stripName(headerStrip), !tag.name.empty() ? std::wstring(tag.name.begin(),tag.name.end()) :
                  headerStrip<x32::fxStrip ? x32::slotName(mixer.sourceSlot[headerStrip]) : L"",now,
                  tag.icon,tag.color,setup.clockSource,mixer.rate(),show.current,
                  show.current < 0 ? L"" : sceneTitle(show.current),
                  sceneLabel(sceneRow), recordName, elapsed, usbRecording, usbPlaying);
    if (shutdownScreen) {
        canvas.box(100, 176, 600, 204, canvas.colors.shutdownFill);
        canvas.box(108, 182, 584, 191, canvas.colors.paper);
        canvas.box(114, 188, 572, 179, canvas.colors.shutdownFill);
        auto clip = g.Save();
        g.SetClip(Gdiplus::Rect(100, 176, 600, 204), CombineModeIntersect);
        canvas.ellipse(92, 164, 176, 180, canvas.colors.shutdownSymbol, canvas.colors.shutdownSymbol);
        canvas.box(168, 209, 24, 67, canvas.colors.shutdownFill);
        canvas.box(168, 286, 24, 18, canvas.colors.shutdownFill);
        g.Restore(clip);
        canvas.text(L"You can safely switch off the console now", 267, 221, 384, 23, 16, canvas.colors.paper, true);
        canvas.text(L"(or press HOME to continue)", 267, 242, 384, 23, 16, canvas.colors.paper, true);
        return;
    }
    if (preview) {
        namespace frame = lcd::frame413;
        const bool fullHeight = page == metersKey && tab < 4;
        const int bottom = fullHeight ? frame::height : frame::bodyBottom;
        canvas.pixelBox(0,frame::bodyTop,frame::width,bottom-frame::bodyTop,
                        channelUtility ? canvas.colors.choiceField : canvas.colors.face);
        if (page == metersKey) { drawMeters413(canvas,mixer); return; }
    }
    if (page == usbKey) {
        if (preview) drawUsb413(canvas,mixer,elapsed);
        else drawUsb(canvas,mixer,elapsed);
        return;
    }
    if (page == effectsKey) {
        if (preview) drawEffects413(g,canvas,mixer);
        else drawEffects(g,canvas,mixer);
        return;
    }
    if (page == libraryKey || (preview && channelUtility)) {
        drawLibrary(g,canvas,mixer);
        return;
    }
    if (page == scenesKey && notice.empty()) {
        if (preview) drawScenes413(canvas);
        else drawScenes(canvas);
        return;
    }
    if (page == setupKey && notice.empty()) {
        if (preview) drawSetup413(g,canvas,mixer,now);
        else drawSetup(canvas,mixer,now);
        return;
    }
    bool isHome = page == homeKey, routePage = page == routingKey;
    bool meterPage = page == metersKey;
    if (!preview && (isHome || routePage || meterPage || page == monitorKey)) drawTabs(canvas);
    if (notice.empty() && routePage) {
        if (preview) drawRouting413(g,canvas,mixer,connections);
        else drawRouting(g,canvas,mixer,connections);
        return;
    }
    if (notice.empty() && page == monitorKey) {
        drawMonitor(canvas, mixer);
        return;
    }
    if (notice.empty() && isHome && x32::HomePage::supports(displayStrip,tab)) {
        const bool safe=show.channels[displayStrip/16]&(1u<<(displayStrip%16));
        homePage.draw(canvas,displayStrip,*this,mixer,meters,mainDb,spectrum,safe);
        return;
    }
    if (!preview && (!meterPage || onRta())) canvas.pageBody();
    std::array<std::wstring, 6> knobs{}, buttons{};
    const bool ready = notice.empty() && tab == 0;
    if (notice.empty() && isHome && tab == 0 && layer && displayStrip < x32::stereoStrip) {
        knobs[2] = L"DCA " + std::to_wstring(dca + 1);
        buttons[2] = channel.dcaMask & (1u << dca) ? L"● Assign" : L"Assign";
        label(g, L"DCA Groups", 10, 95, 780, 50, 24, canvas.colors.mixInk);
        for (int i = 0; i < 8; ++i) {
            fill(g, 20 + i * 95, 155, 83, 60, channel.dcaMask & (1u << i) ? canvas.colors.mixSelection : canvas.colors.mixFill);
            label(g, std::to_wstring(i + 1), 20 + i * 95, 155, 83, 60, 28, canvas.colors.mixLabel, true);
        }
    } else if (ready && isHome && displayStrip >= x32::matrixStrip) {
        using namespace x32;
        int peer = mixPeer(displayStrip, mixRow);
        int count = mixRows(displayStrip);
        bool outgoing = displayStrip < busStrip;
        label(g, outgoing ? L"Sends" : displayStrip >= dcaStrip ? L"DCA Members" : L"Sources",
              8, 90, 233, 29, 21, canvas.colors.mixInk, true, true);
        int start = std::clamp(mixRow - 4, 0, count - 8);
        for (int i = start; i < start + 8; ++i) {
            int id = mixPeer(displayStrip, i);
            int y = 122 + (i - start) * 32;
            fill(g, 8, y, 233, 30, i == mixRow ? canvas.colors.mixSelection : canvas.colors.mixRow);
            label(g, stripName(id), 13, y, 123, 30, 20, canvas.colors.mixInk);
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
            label(g, value, 135, y, 99, 30, 18, canvas.colors.mixInk, true);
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
        label(g, stripName(displayStrip), 235, 103, 540, 65, 40, canvas.colors.mixInk, true, true);
        label(g, detail, 222, 181, 566, 53, 28, canvas.colors.mixInk, true);
        knobs[5] = faderText(level.fader);
        label(g, level.on ? knobs[5] : L"MUTE", 225, 246, 560, 60, 34, canvas.colors.mixInk, true);
        if (displayStrip < dcaStrip) {
            float peak = meters.strips[displayStrip];
            float db = 20 * std::log10(std::max(peak, 0.001f));
            fill(g, 266, 328, 474, 14, canvas.colors.mixFill);
            fill(g, 266, 328, int(474 * std::clamp(1 + db / 60, 0.f, 1.f)), 14, canvas.colors.mixMeter);
        }
        buttons[4] = channel.solo ? L"● Solo" : L"Solo";
        buttons[5] = level.on ? L"Mute" : L"● Mute";
    } else if (meterPage) {
        if (onRta()) {
            const auto& r = mixer.rta;
            canvas.panel(8,94,784,210,canvas.colors.well);
            if (spectrum.tap == x32::analysisTap(mixer,displayStrip,x32::RtaView::meters))
                canvas.spectrum(33,103,737,171,spectrum,r.meterSpec,r.gain*6,r.autoGain,100);
            const wchar_t* ticks[] = {L"20",L"40",L"80",L"160",L"320",L"640",L"1.25k",L"2.5k",L"5k",L"10k"};
            for (int i=0;i<10;++i) canvas.text(ticks[i],14+i*74,278,45,19,13,canvas.colors.paper);
            bool enabled[] = {r.eqPre,r.eqSpec,r.soloPriority};
            for (int i=0;i<3;++i) {
                int x = 14+i*164;
                canvas.badge(rtaOptions[i],x,335,150,enabled[i]);
                if (i==rtaOption) canvas.line(x,360,x+150,360,canvas.colors.amber,2);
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
        label(g, notice.empty() ? controls[page].name : notice, 0, 146, 800, 72, 48, canvas.colors.mixInk, true, true);
    }
    lcd::Encoders row{};
    for (int i = 0; i < 6; ++i) {
        row[i] = {{}, knobs[i], buttons[i]};
        if (!preview) canvas.encoder(i,row[i]);
        else if (!knobs[i].empty()) row[i].name = i == 0 ? L"Source" : i == 5 ? L"Fader" : L"Send";
    }
    if (preview) lcd::footer413(canvas,row);
}
