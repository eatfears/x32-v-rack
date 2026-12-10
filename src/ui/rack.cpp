#include "rack.h"
#include "effects/effects.h"
#include "rack_art.h"
#include "resources/panel.h"
#ifdef _WIN32
#include <shlwapi.h>
#endif
#include "drawing.h"
#include "lcd/mix_labels.h"

#include <algorithm>
#include <cmath>

using namespace Gdiplus;
using namespace rackart;

Rack::Rack() {
    refreshNetworkLink();
}

void Rack::setEthernetCable(bool plugged) {
    if (ethernetCable == plugged) return;
    ethernetCable = plugged;
    refreshNetworkLink();
}

void Rack::refreshNetworkLink() {
    setup.networkLink = ethernetCable && poweredOn() && ready();
    setup.refreshNetwork();
}

namespace {

const Control *hit(int x, int y) {
    for (const auto &c : controls)
        if (contains(c,x,y))
            return &c;
    return nullptr;
}
bool pushEncoder(int id) {
    return id == channelSelect || (id >= enc1 && id <= enc6);
}
bool rotary(int id) {
    return pushEncoder(id) || id == channelLevel || id == mainLevel || id == monitorLevel || id == talkLevel;
}
struct ChannelType {
    int firstStrip;
    int lampRow;
};
constexpr ChannelType channelTypes[] = {
    {0, 0}, {x32::auxStrip, 1}, {x32::busStrip, 2},
    {x32::matrixStrip, 5}, {x32::stereoStrip, 4}, {x32::dcaStrip, 3}
};
int channelTypeIndex(int strip) {
    for (int i = int(std::size(channelTypes)) - 1; i > 0; --i)
        if (strip >= channelTypes[i].firstStrip) return i;
    return 0;
}
const Gdiplus::Rect displayArea(575, 84, 358, 212);
const Gdiplus::Rect centerBlock(463, 33, 671, 373);

// The manual specifies a 1-100 scale. Keep a faint glow at the lower limit.
float displayIntensity(int setting) {
    return .1f + .9f * (setting - 1) / 99.f;
}

RectF bounds(HWND window, bool bodyZoom, PanelMode mode, float focus) {
    RECT rc{};
    GetClientRect(window, &rc);
    float scale = std::min(rc.right / float(layoutWidth(mode, bodyZoom)), rc.bottom / layoutHeight(mode));
    float s = std::min(float(rc.right) / centerBlock.Width, float(rc.bottom) / centerBlock.Height);
    auto blend = [focus](float a, float b) { return a + (b - a) * focus; };
    return {blend((rc.right - width * scale) / 2, (rc.right - centerBlock.Width * s) / 2 - centerBlock.X * s),
            blend((rc.bottom - layoutHeight(mode) * scale) / 2, (rc.bottom - centerBlock.Height * s) / 2 - centerBlock.Y * s),
            width * blend(scale, s), height * blend(scale, s)};
}
RectF focusClip(HWND window, const RectF& b, float focus) {
    RECT rc{};
    GetClientRect(window, &rc);
    const float s = b.Width / width;
    return {(b.X + centerBlock.X * s) * focus, (b.Y + centerBlock.Y * s) * focus,
            rc.right + (centerBlock.Width * s - rc.right) * focus,
            rc.bottom + (centerBlock.Height * s - rc.bottom) * focus};
}
constexpr DWORD yellow = 0xffcf45;
void led(Graphics &g, float x, float y, float w, float h, DWORD color) {
    SolidBrush b(Color(0xff000000 | color));
    g.FillEllipse(&b, x - w / 2, y - h / 2, w, h);
}

std::unique_ptr<Bitmap> loadImage(int id) {
    std::unique_ptr<Bitmap> result;
#ifdef __APPLE__
    result = std::make_unique<Bitmap>(nativeResource(id));
    return result->GetLastStatus() == Ok ? std::move(result) : nullptr;
#else
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!res) return {};
    auto bytes = static_cast<const BYTE*>(LockResource(LoadResource(module, res)));
    IStream* stream = SHCreateMemStream(bytes, SizeofResource(module, res));
    if (!stream) return {};
    {
        Bitmap source(stream);
        if (source.GetLastStatus() == Ok)
            result.reset(source.Clone(0, 0, int(source.GetWidth()), int(source.GetHeight()), PixelFormat32bppPARGB));
    }
    stream->Release();
    if (result && result->GetLastStatus() != Ok) result.reset();
    return result;
#endif
}
} // namespace

bool Rack::load() {
    lcdFrame = std::make_unique<PanelBitmap>(800, 480);
    fxThumbnails = loadImage(ID_FX_THUMBNAILS);
    rackFrontThumbnail = loadImage(ID_RACK_FRONT_THUMBNAIL);
    stripIcons = loadImage(ID_STRIP_ICONS);
    materials = loadImage(ID_RACK_MATERIALS);
    behringerLogo = loadImage(ID_BEHRINGER_LOGO);
    x32RackLogo = loadImage(ID_X32_RACK_LOGO);
    xUsbLogo = loadImage(ID_X_USB_LOGO);
    if (lcdFrame->get()->GetLastStatus() != Ok || !fxThumbnails || !stripIcons || !materials || !behringerLogo || !x32RackLogo || !xUsbLogo) return false;
    grain = surfaceGrain(*materials);
    return grain->GetLastStatus() == Ok;
}

bool Rack::point(HWND window, POINT pixel, int &x, int &y) const {
    auto b = bounds(window, bodyZoom, mode, centerAmount);
    if (b.Width <= 0)
        return false;
    if (centerAmount > 0.f) {
        const auto clip = focusClip(window, b, centerAmount);
        if (pixel.x < clip.X || pixel.x >= clip.X + clip.Width ||
            pixel.y < clip.Y || pixel.y >= clip.Y + clip.Height) return false;
    }
    x = int(std::floor((pixel.x - b.X) * width / b.Width));
    y = int(std::floor((pixel.y - b.Y) * height / b.Height));
    if (centerAmount == 1.f) return centerBlock.Contains(x, y);
    return x >= 0 && x < width && y >= 0 &&
           (y < height || (mode == PanelMode::both && y >= rearPanelY && y < layoutHeight(mode)));
}
namespace {
DWORD socketColor(SocketSignal signal) {
    if (signal.clipped) return 0xff5940;
    constexpr DWORD silent = 0x78838a, quiet = 0x48ce65, yellow = 0xffdf24, amber = 0xffc460;
    if (signal.brightness == 0) return silent;
    constexpr int midpoint = 128;
    if (signal.brightness <= midpoint)
        return mixColor(quiet, yellow, (signal.brightness - 1.f) / (midpoint - 1));
    return mixColor(yellow, amber, float(signal.brightness - midpoint) / (255 - midpoint));
}
void socketMarker(Graphics& g, Jack j, bool connected, SocketSignal signal) {
    DWORD color = socketColor(signal);
    if (connected) {
        led(g, j.x, j.y, j.radius + 3, j.radius + 3, 0x111515);
        led(g, j.x, j.y, j.radius, j.radius, color);
        led(g, j.x, j.y, j.radius - 4, j.radius - 4, 0x323535);
        led(g, j.x, j.y, j.radius*.34f, j.radius*.34f, color);
    } else {
        Pen outline(Color(0xff000000 | color), 2.f);
        float size = float(j.radius);
        g.DrawEllipse(&outline, j.x - size / 2, j.y - size / 2, size, size);
    }
}
} // namespace
bool Rack::rearAt(int y) const {
    return mode == PanelMode::rear || (mode == PanelMode::both && y >= rearPanelY);
}
bool Rack::acAt(int x, int y) const {
    return rearAt(y) && overAcInput(x, mode == PanelMode::both ? y - rearPanelY : y, acConnected);
}
int Rack::earTarget(int x, int y) const {
    bool rear = rearAt(y);
    if (rear && mode == PanelMode::both) y -= rearPanelY;
    int ear = earAt(rear, bodyZoom, x, y);
    return rear && ear >= 0 ? 2 + ear : ear;
}
int Rack::socketAt(int x, int y) const {
    bool rear = rearAt(y);
    if (rear && mode == PanelMode::both) y -= rearPanelY;
    for (int p = rear ? 0 : x32::phones; p < (rear ? x32::phones : x32::phones + 1); ++p) {
        auto j = jack(p);
        int dx = x - j.x, dy = y - j.y, radius = j.radius;
        if (dx * dx + dy * dy <= radius * radius) return p;
    }
    if (rear)
        for (int p : std::array<int, 5>{x32::aesInA, x32::aesInB, x32::cardIn, x32::p16Out, ethernetPort}) {
            auto [cx, cy, r] = jack(p);
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) return p;
        }
    return -1;
}
int Rack::latchAt(int x, int y) const {
    if (!rearAt(y)) return -1;
    if (mode == PanelMode::both) y -= rearPanelY;
    for (int i = 0; i < x32::localCount; ++i) {
        auto c = inputLatch(jack(i));
        if (std::abs(x - c.x) <= latchWidth / 2 && std::abs(y - c.y) <= latchHeight / 2) return i;
    }
    return -1;
}
bool Rack::usbDriveAt(int x, int y) const {
    return !rearAt(y) && !presetUsb.empty() &&
           (contains(controls[usbSocket], x, y) ||
            (std::abs(x-driveX) <= driveWidth/2 && y >= driveY && y < driveY+driveHeight));
}
const Control* Rack::controlAt(int x, int y) const {
    if (rearAt(y)) return nullptr;
    const auto* c = usbDriveAt(x, y) ? &controls[usbSocket] : hit(x, y);
    return ready() || c == &controls[powerSwitch] ? c : nullptr;
}
bool Rack::displayAt(int x, int y) const {
    return !rearAt(y) && displayArea.Contains(x, y);
}
bool Rack::interactive(int x, int y) const {
    return displayAt(x, y) || acAt(x, y) || earTarget(x, y) >= 0 || latchAt(x, y) >= 0 || socketAt(x,y) >= 0 || controlAt(x,y);
}
std::wstring Rack::tooltip(int x, int y, const x32::Mixer& m) const {
    if (displayAt(x, y))
        return centerZoom ? L"Restore previous view" : L"Zoom in on center panel";
    if (usbDriveAt(x, y)) return L"USB drive: right-click to eject";
    if (acAt(x, y)) return acConnected ? L"Unplug power cable" : L"Connect power cable";
    if (earTarget(x, y) >= 0)
        return bodyZoom ? L"Show rack ears" : L"Zoom in on rack";
    int latch = latchAt(x, y);
    if (latch >= 0) return L"PUSH · IN " + std::to_wstring(latch + 1) + L": disconnect cable or eject file";
    int port = socketAt(x, y);
    if (port == ethernetPort)
        return ethernetCable ? L"Ethernet: right-click to unplug" : L"Ethernet: click to connect";
    if (port == x32::cardIn)
        return L"X-USB: click to connect, right-click to unplug";
    if (port >= 0)
        return x32::socketName(port) + L": click to assign, right-click to unplug";
    auto c = controlAt(x, y);
    if (!c) return {};
    int id = int(c - controls);
    if (id >= enc1 && id <= enc6) {
        int index = id - enc1;
        std::wstring name = L"Encoder " + std::to_wstring(index + 1);
        if (muteGroupsOpen)
            return name + L": press to " + ((m.mutedGroups & (1u << index)) ?
                L"unmute group " : L"mute group ") + std::to_wstring(index + 1) + L".";
        if (channelUtility || usbFoldersOpen) return name + L": see display above";
        if (page == metersKey && tab < 4) return name + L": meters are read-only";
        if (page == homeKey && x32::HomePage::supports(displayStrip,tab)) {
            auto legend = homePage.legend(displayStrip, *this, index, m);
            if (!legend.name.empty() || !legend.button.empty()) {
                if (!legend.name.empty()) name += L". Turn: " + legend.name;
                if (!legend.button.empty()) name += L". Press: " + legend.button;
                return name;
            }
        }
        return name + L": see display above";
    }
    const wchar_t* help = nullptr;
    switch (id) {
    case homeKey: help = L"Selected strip settings"; break;
    case metersKey: help = L"Signal levels"; break;
    case routingKey: help = L"Input and output routing"; break;
    case libraryKey: help = L"Preset library"; break;
    case effectsKey: help = L"FX slots and inputs"; break;
    case setupKey: help = L"Console settings"; break;
    case monitorKey: help = L"Monitor, talkback and oscillator"; break;
    case scenesKey: help = L"Scenes"; break;
    case muteGroupKey: help = muteGroupsOpen ? L"Restore page controls" :
                                               L"Control mute groups"; break;
    case utilityKey: help = page == scenesKey ? L"Scene and show options" :
                                               page == homeKey ? L"Strip presets and copy" :
                           page == routingKey || page == effectsKey ? L"Tab options" :
                           page == usbKey ? L"Select recording folder" : L"Screen options"; break;
    case usbKey: help = L"USB recorder"; break;
    case usbSocket: help = L"Select USB drive or folder"; break;
    case channelSelect: help = L"Turn to select. Press to confirm or cycle strip types."; break;
    case soloKey: help = L"Toggle strip solo"; break;
    case muteKey: help = L"Toggle strip mute"; break;
    case channelLevel: help = L"Strip level"; break;
    case talkLevel: help = L"Talkback mic level"; break;
    case talkKey: help = m.talkLatch[0] ? L"Toggle Talkback A (F8)" :
                                          L"Hold to talk (F8)"; break;
    case clearSoloKey: help = L"Clear all solos"; break;
    case mainLevel: help = L"Main L/R level"; break;
    case monitorLevel: help = L"Monitor and headphone level"; break;
    case phonesSocket: help = L"Headphone output"; break;
    case powerSwitch: help = !acConnected ? L"Power cable disconnected"
                             : powerSwitchOn ? L"Switch power off"
                                     : L"Switch power on"; break;
    case pageLeft: help = L"Previous tab"; break;
    case pageRight: help = L"Next tab"; break;
    case layerUp: help = L"Previous parameter layer"; break;
    case layerDown: help = L"Next parameter layer"; break;
    }
    if (!help) return {};
    return help;
}
void Rack::talkShortcut(bool down, x32::Mixer& m) {
    if (!ready() || ((consoleLocked || shutdownScreen) && down)) return;
    if (down) {
        if (m.talkLatch[0]) m.talkActive = !m.talkActive;
        else keyHoldingTalk = m.talkActive = true;
    } else if (keyHoldingTalk) {
        keyHoldingTalk = false;
        m.talkActive = holdingTalk;
    }
}
void Rack::home() {
    channelUtility = usbFoldersOpen = false;
    libraryOrigin.reset();
    libraryDialog = LibraryDialog::none;
    pendingImport.reset();
    sceneUtility = false;
    scenePrompt = ScenePrompt::none;
    shutdownScreen = false;
    routingUtility = false;
    muteGroupsOpen = false;
    page = homeKey;
    tab = layer = 0;
    notice.clear();
}
void Rack::openUsbRecorder(x32::Mixer& m) {
    click(usbKey, m);
}
void Rack::restoreView(const PanelView& saved, const x32::Mixer& m) {
    soloOption = x32::exclusive;
    routingUtility = false;
    channelUtility = usbFoldersOpen = sceneUtility = false;
    libraryOrigin.reset();
    libraryDialog = LibraryDialog::none;
    static_cast<PanelView&>(*this) = saved;
    setup.addressDraft.reset();
    refreshNetworkLink();
    if (page == usbKey) refreshTracks();
    lcd::normalizeRoute(*this, displayStrip, m);
    if (page == setupKey) enterSetupTab();
    mixRow = std::min(mixRow, mixRows(displayStrip) - 1);
    if (x32::sendCount(displayStrip) != 16) sendStart = 0;
    if (page == routingKey && lcd::routingPage(profile, tab) == lcd::RoutingPage::aux) outputNumber = std::min(outputNumber, 7);
    syncSource(m);
}
void Rack::setLcdProfile(lcd::Profile requested, const x32::Mixer& m) {
    if (profile == requested) return;
    if (soloOption == x32::soloOptionCount) soloOption = x32::exclusive;
    if (libraryOrigin) {
        page = libraryOrigin->page;
        tab = libraryOrigin->tab;
        layer = libraryOrigin->layer;
        fxSlot = libraryOrigin->fxSlot;
    }
    const auto oldSection = lcd::section(profile, page);
    const int id = oldSection.tabs[tab].id;
    bus413=0;
    setupMessage.clear();
    initTarget = 0;
    profile = requested;
    if (page == usbKey) refreshTracks();
    if (lastLibraryTab>=lcd::section(profile,libraryKey).count) lastLibraryTab=0;
    tab = lcd::section(profile, page).indexOf(id);
    if (tab < 0) {
        if (page!=libraryKey) page = homeKey;
        tab = layer = 0;
    }

    channelUtility = usbFoldersOpen = sceneUtility = routingUtility = muteGroupsOpen = false;
    libraryOrigin.reset();
    libraryDialog = LibraryDialog::none;
    pendingImport.reset();
    scenePrompt = ScenePrompt::none;
    setupChoices = {};
    setup.addressDraft.reset();
    confirmingInit = editingName = false;
    notice.clear();
    lcd::normalizeRoute(*this, displayStrip, m);
    syncSource(m);
}

void Rack::syncSource(const x32::Mixer& m) {
    usbSourceChoice.reset();
    usbTapChoice.reset();
    cueTargets = {};
    routingChoices = {};
    routingPlayback = m.playback;
    fxCandidates = {};
    fxTypeChoice.reset();
    monitorCandidate.reset();
    oscillatorTypeChoice.reset();
    oscillatorDestinationChoice.reset();
    rtaCandidate = -1;
    homePage.resetChoices();
}
void Rack::previewStrip(int strip) {
    if (strip != panelStrip) {
        panelStrip = strip;
        selectorPending = true;
    }
}
void Rack::select(int strip, x32::Mixer& m, bool followSolo) {
    if (followSolo && strip != displayStrip && m.soloOptions[x32::soloFollowsSelect] &&
        std::any_of(m.channels.begin(), m.channels.end(), [](const auto& ch) { return ch.solo; })) {
        m.setSolo(displayStrip, false);
        m.setSolo(strip, true);
    }
    selectorPending = false;
    panelStrip = displayStrip = strip;
    mixRow = 0;
    if (strip >= x32::stereoStrip && tab == 0) layer = 0;
    if (page == homeKey) lcd::normalizeRoute(*this, displayStrip, m);
    sendStart = 0;
    if (page == homeKey && tab == 5 && displayStrip >= x32::busStrip) layer = 0;
    syncSource(m);
}
int Rack::stripDb(int strip) const {
    float peak = strip < x32::dcaStrip ? meters.strips[strip] : 0.f;
    return int(std::lround(20.f * std::log10(std::max(peak, 0.00001f))));
}
bool Rack::press(int x, int y, x32::Mixer& m) {
    cancel(m);
    pressedDisplay = displayAt(x, y);
    if (pressedDisplay) return true;
    pressedAc = acAt(x, y);
    if (pressedAc) return true;
    pressedEar = earTarget(x, y);
    if (pressedEar >= 0) return true;
    pressedLatch = latchAt(x, y);
    if (pressedLatch >= 0) return true;
    pressedSocket = socketAt(x, y);
    if (pressedSocket >= 0) return true;
    const auto* c = controlAt(x, y);
    if (!c) return false;
    pressedControl = int(c - controls);
    if (consoleLocked && pressedControl == homeKey) homePressedAt = GetTickCount64();
    auto& cap = motion[pressedControl];
    cap.releaseAt = 0;
    cap.depth = rotary(pressedControl) || pressedControl == usbSocket ? 0.f : 1.f;
    pressX = x;
    pressY = lastY = y;
    holdingTalk = pressedControl == talkKey && !consoleLocked && !shutdownScreen && !m.talkLatch[0];
    if (holdingTalk) m.talkActive = true;
    return true;
}
void Rack::beginBoot() {
    consoleLocked = false;
    shutdownScreen = false;
    powerChangedAt = GetTickCount64();
    powerPhase = PowerPhase::booting;
    refreshNetworkLink();
    lcdBrightness = 1.f;
}

bool Rack::advancePower(ULONGLONG now) {
    const auto elapsed = now - powerChangedAt;
    if (powerPhase == PowerPhase::booting && elapsed >= 1800) {
        powerPhase = PowerPhase::running;
        refreshNetworkLink();
        return true;
    }
    if (powerPhase == PowerPhase::fading) {
        lcdBrightness = 1.f - std::min(1.f, float(elapsed) / 550.f);
        if (lcdBrightness == 0.f) powerPhase = PowerPhase::off;
        return true;
    }
    return false;
}

void Rack::restartForRateChange(x32::Mixer& m) {
    onPowerLost(m);
    beginBoot();
}

void Rack::onPowerLost(x32::Mixer& m) {
    fadingBootScreen = powerPhase == PowerPhase::booting;
    powerPhase = PowerPhase::fading;
    refreshNetworkLink();
    powerChangedAt = GetTickCount64();
    m.oscillator.enabled = false;
    keyHoldingTalk = m.talkActive = m.talkActiveB = false;
    meters = {};
    mainDb = {-100, -100};
    signal.fill({});
    usbAccessUntil = 0;
}
void Rack::click(int id, x32::Mixer& m) {
    if (shutdownScreen && id != powerSwitch) {
        if (id == homeKey) home();
        return;
    }
    if (consoleLocked && id != powerSwitch) {
        if (id == homeKey && GetTickCount64() - homePressedAt >= 5000) consoleLocked = false;
        return;
    }
    if (id == usbSocket) {
        if (!usbRecording) usbAction = UsbAction::mount;
        notice.clear();
        return;
    }
    if (page==libraryKey || channelUtility) {
        if (libraryDialog!=LibraryDialog::none) {
            if (id==pageLeft || id==pageRight) {
                if (profile==lcd::Profile::classic) confirmLibrary(id==pageRight,m);
                return;
            }
            if (id==muteGroupKey || id==channelSelect || id==utilityKey) return;
            if (id<=usbKey) { libraryDialog=LibraryDialog::none; pendingImport.reset(); }
        }
    }
    if (page == scenesKey && scenePrompt != ScenePrompt::none) {
        if (id == pageLeft || id == pageRight) {
            if (profile==lcd::Profile::classic) confirmScene(id==pageRight,m);
            return;
        }
        if (id == muteGroupKey || id == utilityKey) return;
    }
    if (id == muteGroupKey) {
        if (!setupDialogOpen()) {
            channelUtility = usbFoldersOpen = sceneUtility = routingUtility = false;
            muteGroupsOpen = !muteGroupsOpen;
        }
        return;
    }
    if (muteGroupsOpen && id >= enc1 && id <= enc6) {
        m.mutedGroups ^= 1u << (id - enc1);
        return;
    }
    notice.clear();
    if (id == utilityKey) {
        if (libraryOrigin) {
            page = libraryOrigin->page;
            tab = libraryOrigin->tab;
            layer = libraryOrigin->layer;
            fxSlot = libraryOrigin->fxSlot;
            libraryOrigin.reset();
            lcd::normalizeRoute(*this,displayStrip,m);
            syncSource(m);
        } else if (page == homeKey && displayStrip < x32::dcaStrip) {
            channelUtility = !channelUtility;
        } else if (page == scenesKey) {
            sceneUtility = !sceneUtility;
        } else if (page == routingKey && lcd::routingPage(profile, tab) == lcd::RoutingPage::user) {
            routingUtility = !routingUtility;
            if (routingUtility) {
                conversion={m.inputPatch(),m.userIn,m.userIn,m.playback};
                for (int i=0;i<x32::channelCount;++i)
                    conversion.converted[i]=m.bankSource(conversion.patch.banks[i/8],i%8);
            }
            routingChoices = {};
        } else if (page == routingKey || page == effectsKey) {
            libraryOrigin = LibraryOrigin{page,tab,layer,fxSlot};
            tab = lastLibraryTab = page == effectsKey ? 1 : 2;
            page = libraryKey;
            layer = 0;
        } else if (page == usbKey) {
            if (usbRecording || usbPlaying || usbPaused) return;
            if (usbFoldersOpen) usbFoldersOpen = false;
            else openUsbFolders();
        } else return;
        muteGroupsOpen = false;
        return;
    }
    if (id <= usbKey || id == pageLeft || id == pageRight) {
        scenePrompt = ScenePrompt::none;
        sceneUtility = routingUtility = channelUtility = usbFoldersOpen = false;
        if (id<=usbKey || profile==lcd::Profile::classic) libraryOrigin.reset();
    }
    if (channelUtility && (id == layerUp || id == layerDown)) return;
    if (id == powerSwitch) {
        powerSwitchOn = !powerSwitchOn;
    } else if (id <= usbKey) {
        muteGroupsOpen = false;
        if (page == setupKey && id != setupKey) enterSetupTab();
        page = id;
        if (page == usbKey) refreshTracks();
        tab = layer = outputNumber = sendStart = 0;
        if (page==scenesKey && profile==lcd::Profile::v4_13) tab=std::min(2,(setup.extraPreferences>>4)&3);
        if (page==libraryKey && (setup.preferences&8)) tab=lastLibraryTab<lcd::section(profile,page).count ? lastLibraryTab : 0;
        if (page == setupKey) enterSetupTab();
        syncSource(m);
    } else if (id == channelSelect) {
        if (!selectorPending) {
            auto next = (channelTypeIndex(panelStrip) + 1) % std::size(channelTypes);
            panelStrip = channelTypes[next].firstStrip;
        }
        selectorPending = false;
        if (panelStrip < x32::dcaStrip && panelStrip != displayStrip) select(panelStrip, m);
    } else if (id == muteKey) {
        if (panelStrip == x32::stereoStrip && m.soloOptions[x32::masterControl]) m.monitorMute = !m.monitorMute;
        else m.level(panelStrip).on = !m.level(panelStrip).on;
    } else if (id == pageLeft || id == pageRight) {
        if (page == setupKey && (confirmingInit || !setupMessage.empty())) {
            if (profile==lcd::Profile::classic) confirmInit(id==pageRight,m);
            return;
        }
        tab = lcd::nextTab(profile, page, displayStrip, tab, id == pageRight ? 1 : -1);
        layer = outputNumber = 0;
        if (page == effectsKey && tab) fxSlot = tab-1;
        if (page==libraryKey) lastLibraryTab=tab;
        if (page == setupKey) enterSetupTab();
        syncSource(m);
    } else if (id == layerUp || id == layerDown) {
        const int next = lcd::nextLayer(*this, displayStrip, m, id == layerDown ? 1 : -1);
        if (page == routingKey && next != layer) routingChoices = {};
        layer = next;
    } else {
        control(id, 0, true, m);
    }
}
int Rack::rotaryAt(int x, int y) const {
    auto c = controlAt(x, y);
    if (!c) return -1;
    int id = int(c - controls);
    return rotary(id) ? id : -1;
}
void Rack::turn(int x, int y, int steps, x32::Mixer& m) {
    int id = rotaryAt(x, y);
    if (id < 0 || !steps) return;
    if (pushEncoder(pressedControl) && knobGesture == KnobGesture::pending)
        knobGesture = KnobGesture::clickCancelled;
    rotate(id, steps, m);
}
void Rack::rotate(int id, int steps, x32::Mixer& m) {
    auto& cap = motion[id];
    cap.angle = std::fmod(cap.angle + (steps % 30) * 12.f + 360.f, 360.f);
    cap.depth = 0;
    cap.releaseAt = 0;
    if (shutdownScreen || consoleLocked) return;
    if (muteGroupsOpen && id >= enc1 && id <= enc6) return;
    notice.clear();
    control(id, steps, false, m);
}
void Rack::control(int id, int steps, bool push, x32::Mixer& m) {
    using namespace x32;
    auto change = [&](int value, int lo, int hi) { return std::clamp(value + steps, lo, hi); };
    auto adjust = [&](Fader& f) { f.setStep(f.step() + steps * 5); };
    if (id == channelSelect) {
        previewStrip(change(panelStrip, 0, stripCount - 1));
    } else if (id == channelLevel)
        adjust(panelStrip == stereoStrip && m.soloOptions[masterControl] ? m.monitorGain : m.level(panelStrip).fader);
    else if (id == mainLevel)
        adjust(m.soloOptions[masterControl] ? m.monitorGain : m.master.fader);
    else if (id == monitorLevel)
        adjust(m.monitorLevel);
    else if (id == talkLevel)
        adjust(m.talkLevel);
    else if (id == soloKey && push) {
        m.setSolo(panelStrip, !m.channel(panelStrip).solo);
        if (m.channel(panelStrip).solo && m.soloOptions[selectFollowsSolo] && panelStrip < dcaStrip)
            select(panelStrip, m, false);
    }
    else if (id == clearSoloKey && push) {
        m.keySoloStrip = -1;
        for (auto& c : m.channels)
            c.solo = false;
    } else if (id == talkKey && push)
        m.talkActive = m.talkLatch[0] ? !m.talkActive : true;
    else if (id < enc1 || id > enc6)
        notice = controls[id].name;
    else
        editEncoder(id - enc1, steps, push, m);
}
bool Rack::move(int x, int y, x32::Mixer &mixer) {
    if (!rotary(pressedControl)) return false;
    // Allow slight movement when clicking a push encoder.
    if (knobGesture == KnobGesture::pending) {
        if (pushEncoder(pressedControl) && std::abs(y - pressY) < 3 && std::abs(x - pressX) < 3) return false;
        knobGesture = KnobGesture::clickCancelled;
    }
    int distance = lastY - y;
    if (!distance) return false;
    bool startedTurning = knobGesture != KnobGesture::turning;
    knobGesture = KnobGesture::turning;
    const int unitsPerStep = pressedControl == channelSelect ? 12 : 1;
    int steps = distance / unitsPerStep;
    if (!steps) return startedTurning;
    lastY -= steps * unitsPerStep;
    rotate(pressedControl, steps, mixer);
    return true;
}
Rack::ReleaseAction Rack::release(int x, int y, x32::Mixer& m) {
    move(x, y, m);
    if (pressedDisplay && displayAt(x, y)) {
        const auto now = GetTickCount64();
        animateControls(now);
        centerFrom = centerAmount;
        centerChangedAt = now;
        centerZoom = !centerZoom;
    }
    if (pressedEar >= 0 && earTarget(x, y) == pressedEar)
        bodyZoom = !bodyZoom;
    ReleaseAction action;
    const bool hadPower = poweredOn();
    if (pressedAc && acAt(x, y)) acConnected = !acConnected;
    if (pressedLatch >= 0 && latchAt(x, y) == pressedLatch)
        action.unplugInput = pressedLatch;
    if (pressedSocket >= 0 && socketAt(x, y) == pressedSocket) action.openSocket = pressedSocket;
    int released = pressedControl;
    bool confirmed = released >= 0 && knobGesture == KnobGesture::pending && controlAt(x, y) == &controls[released];
    bool wasShutdown = shutdownScreen;
    if (confirmed && !holdingTalk) click(released, m);
    action.saveBeforeShutdown = !wasShutdown && shutdownScreen;
    if (hadPower && !poweredOn()) onPowerLost(m);
    if (!hadPower && poweredOn()) beginBoot();
    cancel(m);
    if (confirmed && released != usbSocket && (!rotary(released) || pushEncoder(released))) {
        motion[released].depth = 1;
        motion[released].releaseAt = GetTickCount64() + 32;
    }
    return action;
}
void Rack::cancel(x32::Mixer& m) {
    pressedDisplay = false;
    pressedAc = false;
    if (pressedControl >= 0) motion[pressedControl].depth = 0;
    if (holdingTalk) m.talkActive = keyHoldingTalk;
    holdingTalk = false;
    knobGesture = KnobGesture::pending;
    pressedLatch = pressedEar = pressedSocket = pressedControl = -1;
}
namespace {
void renderPlate(PanelBitmap& bitmap, const Gdiplus::Rect& region, bool rear, TextureBrush& texture,
                 Bitmap& brand, Bitmap& model) {
    Graphics art(bitmap.get());
    art.Clear(Color(25, 25, 26));
    art.ScaleTransform(float(bitmap.width()) / region.Width, float(bitmap.height()) / region.Height);
    art.TranslateTransform(float(-region.X), float(-region.Y));
    art.SetSmoothingMode(SmoothingModeAntiAlias);
    art.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    drawPlate(art, rear, texture, brand, model);
    cacheRasterImage(*bitmap.get());
}
}

void Rack::prepareCenterPlate(HWND window) {
#ifdef _WIN32
    if (pendingCenterPlate.valid()) return;
#endif
    const auto b = bounds(window, bodyZoom, mode, 1.f);
    if (b.Width <= 0.f || b.Height <= 0.f) return;
    const int w = std::max(1, int(std::lround(centerBlock.Width * (b.Width / width))));
    const int h = std::max(1, int(std::lround(centerBlock.Height * (b.Height / height))));
    if (centerPlate && centerPlate->width() == UINT(w) && centerPlate->height() == UINT(h)) return;
#ifdef _WIN32
    // Each thread owns its GDI+ resources. Create the DIB's memory DC on the UI thread.
    auto texture = surfaceGrain(*materials);
    auto copy = [](Bitmap& source) {
        return std::unique_ptr<Bitmap>(source.Clone(0, 0, int(source.GetWidth()), int(source.GetHeight()),
                                                     PixelFormat32bppPARGB));
    };
    auto brand = copy(*behringerLogo);
    auto model = copy(*x32RackLogo);
    if (texture->GetLastStatus() != Ok || !brand || !model) return;
    auto plate = std::make_unique<PanelBitmap>(w, h);
    try {
        pendingCenterPlate = std::async(std::launch::async,
            [plate = std::move(plate), texture = std::move(texture), brand = std::move(brand),
             model = std::move(model)]() mutable {
                renderPlate(*plate, centerBlock, false, *texture, *brand, *model);
                return std::move(plate);
            });
    } catch (const std::system_error&) {
        // The normal paint path can build the plate synchronously.
    }
#else
    centerPlate = std::make_unique<PanelBitmap>(w, h);
    renderPlate(*centerPlate, centerBlock, false, *grain, *behringerLogo, *x32RackLogo);
#endif
}

bool Rack::animateControls(ULONGLONG now) {
    bool changed = false;
#ifdef _WIN32
    if (pendingCenterPlate.valid() && pendingCenterPlate.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        centerPlate = pendingCenterPlate.get();
        changed = centerZoom;
    }
#endif
    const float target = centerZoom ? 1.f : 0.f;
    if (centerAmount != target && now >= centerChangedAt) {
        const float t = std::min(1.f, float(now - centerChangedAt) / 300.f);
        const float eased = t * t * (3.f - 2.f * t);
        centerAmount = t == 1.f ? target : centerFrom + (target - centerFrom) * eased;
        changed = true;
    }
    for (auto& cap : motion) {
        if (!cap.releaseAt || now < cap.releaseAt) continue;
        float remaining = std::max(0.f, 1.f - float(now - cap.releaseAt) / 110.f);
        cap.depth = remaining * remaining;
        if (!remaining) cap.releaseAt = 0;
        changed = true;
    }
    return changed;
}

RECT Rack::audioLoadBounds(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    const int dpi = GetDpiForWindow(window);
    const int inset = MulDiv(5, dpi, 96);
    const LONG right = client.right - inset, bottom = client.bottom - inset;
    return {right - MulDiv(64, dpi, 96), bottom - MulDiv(6, dpi, 96), right, bottom};
}

void Rack::paint(HWND window, const x32::Mixer& mixer, const x32::Connections& connections,
                 HDC target) {
    PAINTSTRUCT ps{};
    HDC dc = target ? target : BeginPaint(window, &ps);
    RECT client{};
    GetClientRect(window, &client);
    if (client.right > 0 && client.bottom > 0) {
        // Bound software rasterization during motion; settled frames retain native resolution.
        const bool moving = centerAmount != (centerZoom ? 1.f : 0.f);
#ifdef _WIN32
        if (centerZoom && !resizing && (moving || plates[0])) prepareCenterPlate(window);
#endif
        const float rasterScale = moving ? std::min(1.f, 1600.f / client.right) : 1.f;
        const int frameWidth = std::max(1, int(std::lround(client.right * rasterScale)));
        const int frameHeight = std::max(1, int(std::lround(client.bottom * rasterScale)));
        if (!frameBuffer || frameBuffer->width() != UINT(frameWidth) ||
            frameBuffer->height() != UINT(frameHeight))
            frameBuffer = std::make_unique<PanelBitmap>(frameWidth, frameHeight);
        Graphics g(frameBuffer->get());
        g.Clear(Color(25, 25, 26));
        auto b = bounds(window, bodyZoom, mode, centerAmount);
        const auto panelState = g.Save();
        auto visible = centerAmount > 0.f ? focusClip(window, b, centerAmount)
                                         : RectF(0, 0, float(client.right), float(client.bottom));
        b = {b.X * rasterScale, b.Y * rasterScale, b.Width * rasterScale, b.Height * rasterScale};
        visible = {visible.X * rasterScale, visible.Y * rasterScale,
                   visible.Width * rasterScale, visible.Height * rasterScale};
        if (centerAmount > 0.f) {
            g.SetClip(visible);
            frameBuffer->setClip(visible);
        }
        if (mode != PanelMode::rear) paintPanel(g, b, false, mixer, connections);
        if (centerAmount < 1.f && mode != PanelMode::front) {
            if (mode == PanelMode::both) b.Y += rearPanelY * (b.Height / height);
            if (b.X < visible.X + visible.Width && b.X + b.Width > visible.X &&
                b.Y < visible.Y + visible.Height && b.Y + b.Height > visible.Y)
                paintPanel(g, b, true, mixer, connections);
        }
        frameBuffer->clearClip();
        g.Restore(panelState);
        g.ScaleTransform(rasterScale, rasterScale);
        if (ready()) {
            const auto bar = audioLoadBounds(window);
            const int w = bar.right - bar.left, h = bar.bottom - bar.top;
            const int dpi = GetDpiForWindow(window);
            const int line = MulDiv(14, dpi, 96), font = MulDiv(10, dpi, 96);
            const int padding = MulDiv(2, dpi, 96);
            std::size_t chars = 0;
            int rows = 0;
            for (const auto& text : audioBuffers) {
                chars = std::max(chars, text.size());
                if (!text.empty()) ++rows;
            }
            const int width = std::min<int>(bar.right, MulDiv(8 + 5 * int(chars), dpi, 96));
            const int x = bar.right - width, y = bar.top - rows * line - padding;
            fill(g, x, y, width, rows * line, 0x19191a);
            int row = 0;
            for (std::size_t i = 0; i < audioBuffers.size(); ++i) {
                if (audioBuffers[i].empty()) continue;
                label(g, audioBuffers[i], x + padding, y + row++ * line, width - padding, line, font,
                      i >= 2 ? 0xf1ba58 : 0xc3cecb);
            }
            auto color = [](int percent) -> DWORD {
                if (percent >= 100) return 0xee6556;
                return percent >= 80 ? 0xf1ba58 : 0x78b997;
            };
            fill(g, bar.left - 1, bar.top - 1, w + 2, h + 2, 0x101414);
            fill(g, bar.left, bar.top, w, h, 0x394342);
            fill(g, bar.left, bar.top, w * audioLoad.current / 100, h, color(audioLoad.current));
            if (audioLoad.peak) {
                int mark = std::clamp(w * audioLoad.peak / 100 - 1, 0, w - 2);
                fill(g, bar.left + mark, bar.top, 2, h,
                     audioLoad.peak >= 80 ? color(audioLoad.peak) : 0xc3dfce);
            }
        }
        frameBuffer->present(g, dc, client.right, client.bottom, moving);
    }
    if (!target) EndPaint(window, &ps);
}

void Rack::paintPanel(Graphics& g, RectF b, bool rear, const x32::Mixer& mixer,
                     const x32::Connections& connections) {
    const bool fading = powerPhase == PowerPhase::fading;
    const bool powered = ready() || (fading && !fadingBootScreen && lcdBrightness > 0.6f);
    const bool scaling = resizing || centerAmount != (centerZoom ? 1.f : 0.f);
    const auto saved = g.Save();
    g.TranslateTransform(b.X, b.Y);
    g.ScaleTransform(b.Width / width, b.Height / height);
    g.SetInterpolationMode(scaling ? InterpolationModeBilinear : InterpolationModeHighQualityBilinear);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    // Cache engravings and hardware at the current window's physical pixel size.
    const bool focused = centerAmount == 1.f;
    bool useCenterPlate = focused;
    bool scalePlate = scaling;
#ifdef _WIN32
    // Present the endpoint on time even when its native-resolution artwork is still rendering.
    if (focused && pendingCenterPlate.valid()) {
        scalePlate = true;
        if (!centerPlate && plates[0]) useCenterPlate = false;
    }
#endif
    const Gdiplus::Rect region = useCenterPlate ? centerBlock : Gdiplus::Rect(0, 0, width, height);
    const float sx = b.Width / width, sy = b.Height / height;
    const int pw = std::max(1, int(std::round(region.Width * sx)));
    const int ph = std::max(1, int(std::round(region.Height * sy)));
    auto& plate = useCenterPlate ? centerPlate : plates[rear];
    if (!plate || (!scalePlate && (plate->width() != UINT(pw) || plate->height() != UINT(ph)))) {
        plate = std::make_unique<PanelBitmap>(pw, ph);
        renderPlate(*plate, region, rear, *grain, *behringerLogo, rear ? *xUsbLogo : *x32RackLogo);
    }
    auto transform = g.Save();
    g.ResetTransform();
    if (scaling) g.SetInterpolationMode(InterpolationModeBilinear);
    frameBuffer->draw(g, *plate, RectF(std::round(b.X + region.X * sx), std::round(b.Y + region.Y * sy),
                                       float(pw), float(ph)), PanelBitmap::Transfer::opaque);
    g.Restore(transform);
    if (rear) {
        if (pressedLatch >= 0) drawInputLatch(g, jack(pressedLatch), true);
        SocketSignal network{};
        network.brightness = remoteConnected ? 1 : 0;
        digitalConnection(g, ethernetPort, ethernetCable, socketColor(network), remoteConnected);
        for (int i = 0; i < x32::localCount; ++i)
            rearLed(g, phantomLed(i), powered && mixer.phantom[i]);
        for (int port : {x32::cardIn, x32::p16Out, x32::aesInA, x32::aesInB}) {
            int count = port == x32::cardIn ? 32 : port == x32::p16Out ? 16 : 48;
            int output = port == x32::p16Out ? port : port + x32::aesOutA - x32::aesInA;
            bool connected = port == x32::cardIn && usbCable;
            SocketSignal level{};
            for (int i = 0; i < count; ++i) {
                connected |= connections.channel[port + i] >= 0 || connections.channel[output + i] >= 0;
                for (int channel : {port + i, output + i}) {
                    level.brightness = std::max(level.brightness, signal[channel].brightness);
                    level.clipped |= signal[channel].clipped;
                }
            }
            digitalConnection(g, port, connected, socketColor(level), level.brightness || level.clipped);
            if (port == x32::cardIn) rearLed(g, usbLed(), powered && connected);
        }
        if (acConnected) drawAcCable(g);
        static const auto order = [] {
            std::array<int, x32::phones> ports{};
            for (int i = 0; i < x32::phones; ++i) ports[i] = i;
            std::stable_sort(ports.begin(), ports.end(), [](int a, int b) {
                return jack(a).y > jack(b).y;
            });
            return ports;
        }();
        for (int p : order) {
            bool connected = connections.channel[p] >= 0;
            if (!connected && x32::captureSocket(p) && !signal[p].brightness && !signal[p].clipped)
                continue;
            auto j = jack(p);
            if (connected && showAudioCables) analogCord(g, p, connections.rearFinish[p]);
            if (!connected && p >= x32::xlrOut && p < x32::auxOut) {
                int r = j.radius - 3;
                Pen indicator(Color(0xff000000 | socketColor(signal[p])), 2.f);
                g.DrawArc(&indicator, j.x - r, j.y - r, 2 * r, 2 * r, 65, 50);
            } else {
                socketMarker(g, j, connected, signal[p]);
            }
        }
    }
    if (!rear) {
        auto cachedControl = [&](int id, std::array<float, 4> state, auto draw) {
            const auto& c = controls[id];
            const float logicalWidth = rotary(id) ? 112.f : c.w + 20.f;
            const float logicalHeight = rotary(id) ? 112.f : c.h + 20.f;
            const RectF area(c.x - logicalWidth / 2, c.y - logicalHeight / 2,
                             logicalWidth, logicalHeight);
            if (focused && (area.X >= centerBlock.X + centerBlock.Width || area.X + area.Width <= centerBlock.X ||
                            area.Y >= centerBlock.Y + centerBlock.Height || area.Y + area.Height <= centerBlock.Y)) return;
            auto& cache = (focused ? centerControlImages : controlImages)[id];
            const int w = std::max(1, int(std::ceil(area.Width * sx)));
            const int h = std::max(1, int(std::ceil(area.Height * sy)));
            if (!cache.bitmap || cache.state != state ||
                (!scaling && (cache.bitmap->width() != UINT(w) || cache.bitmap->height() != UINT(h)))) {
                cache.bitmap = std::make_unique<PanelBitmap>(w, h);
                cache.state = state;
                Graphics art(cache.bitmap->get());
                art.Clear(Color(0));
                art.ScaleTransform(w / area.Width, h / area.Height);
                art.TranslateTransform(-area.X, -area.Y);
                art.SetSmoothingMode(SmoothingModeAntiAlias);
                art.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                draw(art);
                cacheRasterImage(*cache.bitmap->get());
            }
            frameBuffer->draw(g, *cache.bitmap, area, PanelBitmap::Transfer::alpha);
        };
        if (powerPhase != PowerPhase::off) {
            Graphics display(lcdFrame->get());
            display.SetSmoothingMode(SmoothingModeAntiAlias);
            display.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            if (powerPhase == PowerPhase::booting || (fading && fadingBootScreen)) {
                display.Clear(Color(0, 0, 0));
                // X32 logo from the panel illustration in the Behringer manual.
                display.DrawImage(x32RackLogo.get(), Gdiplus::Rect(200, 169, 200, 142), 0, 0, 296, 209, UnitPixel);
                display.DrawImage(x32RackLogo.get(), Gdiplus::Rect(425, 201, 174, 49), 333, 46, 258, 73, UnitPixel);
            } else {
                screen(display, mixer, connections, consoleTime());
            }
        }
        if (powerPhase != PowerPhase::off) {
            // The LCD contains single-pixel gaps. Filter during resize and zoom as well.
            const auto lcdState=g.Save();
            g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
            frameBuffer->draw(g, *lcdFrame, RectF(float(displayArea.X), float(displayArea.Y),
                                                  float(displayArea.Width), float(displayArea.Height)),
                              PanelBitmap::Transfer::filtered);
            g.Restore(lcdState);
            const float backlight = displayIntensity(setup.display[1]);
            if (fading || backlight < 1.f) {
                SolidBrush dim(Color(BYTE(std::lround(255 * (1.f - lcdBrightness * backlight))), 16, 18, 18));
                g.FillRectangle(&dim, displayArea);
            }
        } else fill(g, displayArea.X, displayArea.Y, displayArea.Width, displayArea.Height, 0x101212);
        std::wstring code = x32::stripName(panelStrip);
        if (panelStrip < x32::auxStrip)
            code = x32::channelNumber(panelStrip);
        else if (panelStrip < x32::fxStrip)
            code = L"A" + std::to_wstring(panelStrip - 31);
        else if (panelStrip < x32::busStrip)
            code = std::to_wstring(1 + (panelStrip - 40) / 2) + (panelStrip % 2 ? L"r" : L"L");
        else if (panelStrip < x32::matrixStrip)
            code = x32::channelNumber(panelStrip - x32::busStrip);
        else if (panelStrip < x32::stereoStrip)
            code = L"M" + std::to_wstring(panelStrip - 63);
        else if (panelStrip < x32::dcaStrip)
            code = panelStrip == x32::stereoStrip ? L"Lr" : L"Mc";
        else
            code = L"d" + std::to_wstring(panelStrip - 71);
        int type = channelTypes[channelTypeIndex(panelStrip)].lampRow;
        const float ledBrightness = powered ? displayIntensity(setup.display[0]) : 0.f;
        for (int i = 0; i < 6; ++i) {
            lamp(g, 343.5f, typeRow(i), 10, 4, 0x55ef91, i == type ? ledBrightness : 0.f);
        }
        if (powered) channelDisplay(g, code, displayIntensity(setup.display[2]));
        bool solo = mixer.keySoloStrip >= 0;
        for (int i = 0; i < x32::stripCount; ++i) solo |= mixer.channel(i).solo;
        float soloMono = solo ? std::max(meters.monitor.left, meters.monitor.right) : meters.mono;
        for (int i = 0; i < 18; ++i) {
            for (int x : mainColumns) {
                bool on = x == mainColumns[0] ? soloMono >= std::pow(10.f, mainThresholds[i] / 20.f)
                                   : mainDb[x == mainColumns[1] ? 0 : 1] >= mainThresholds[i];
                lamp(g, float(x), mainRow(i), 10, 3.6f,
                     i < 2 ? 0xff5940 : i < 9 ? 0xffba39 : 0x46ed82, on ? ledBrightness : 0.f);
            }
        }
        int inputDb = stripDb(panelStrip);
        constexpr int inputs[] = {0, -3, -6, -9, -12, -18, -30, -60};
        for (int i = 0; i < 8; ++i)
            lamp(g, 406.5f, inputRow(i), 10, 4, i == 0 ? 0xff5538 : i < 3 ? yellow : 0x45ef85,
                 inputDb >= inputs[i] ? ledBrightness : 0.f);
        auto light = [&](int id, DWORD tint, bool on) {
            const float light = on ? ledBrightness : 0.f;
            cachedControl(id, {float(tint), light, motion[id].depth, 0.f}, [&](Graphics& art) {
                keyLight(art, *grain, controls[id], tint, light, motion[id].depth);
            });
        };
        light(talkKey, 0xffab48, mixer.talkActive || mixer.talkActiveB);
        light(soloKey, 0xffad43, mixer.channel(panelStrip).solo);
        light(clearSoloKey, 0xff9358, solo);
        bool monitorMaster = mixer.soloOptions[x32::masterControl];
        light(muteKey, 0xff594a, monitorMaster && panelStrip == x32::stereoStrip ? mixer.monitorMute : !mixer.level(panelStrip).on);
        bool access = usbRecording || GetTickCount64() < usbAccessUntil;
        light(usbKey, access ? 0xff5642 : 0x50e887, access || usbPlaying || page == usbKey);
        for (auto id : {talkLevel, monitorLevel}) {
            const float angle = 150 + 240 * (id == talkLevel ? mixer.talkLevel : mixer.monitorLevel).normalized();
            cachedControl(id, {angle, 0.f, 0.f, 0.f}, [&](Graphics& art) {
                knob(art, *materials, controls[id], angle, 0, true);
            });
        }
        for (auto id : {channelLevel, mainLevel}) {
            bool master = id == mainLevel || panelStrip == x32::stereoStrip;
            float db = master && monitorMaster ? mixer.monitorGain.db() : (master ? mixer.master : mixer.level(panelStrip)).fader.db();
            cachedControl(id, {powered ? db : -100.f, ledBrightness, motion[id].angle, motion[id].depth}, [&](Graphics& art) {
                levelRing(art, *materials, controls[id], powered ? db : -100.f, ledBrightness);
                knob(art, *materials, controls[id], motion[id].angle, motion[id].depth, false);
            });
        }
        for (auto id : {channelSelect, enc1, enc2, enc3, enc4, enc5, enc6}) {
            cachedControl(id, {motion[id].angle, motion[id].depth, 0.f, 0.f}, [&](Graphics& art) {
                knob(art, *materials, controls[id], motion[id].angle, motion[id].depth, false);
            });
        }
        for (int i = 0; i < 10; ++i) {
            const bool on = powered && (page == i || (i == utilityKey && utilityOpen()) || (i == muteGroupKey && muteGroupsOpen));
            cachedControl(i, {float(on), ledBrightness, motion[i].depth, 0.f}, [&](Graphics& art) {
                menuKey(art, *grain, controls[i], on, ledBrightness, motion[i].depth);
            });
        }
        for (int i = pageLeft; i <= layerDown; ++i) {
            cachedControl(i, {motion[i].depth, 0.f, 0.f, 0.f}, [&](Graphics& art) {
                navigationKey(art, i, motion[i].depth);
            });
        }
        const float restingDepth = powerSwitchOn ? 0.75f : 0.f;
        const float powerDepth = restingDepth + (1.f - restingDepth) * motion[powerSwitch].depth;
        cachedControl(powerSwitch, {powerDepth, 0.f, 0.f, 0.f}, [&](Graphics& art) {
            powerKey(art, *grain, powerDepth);
        });
        if (!presetUsb.empty()) drawUsbDrive(g);
        const bool headphones = connections.channel[x32::phones] >= 0;
        if (headphones && showAudioCables) analogCord(g, x32::phones, x32::PlugFinish::metal);
        socketMarker(g, jack(x32::phones), headphones, signal[x32::phones]);

    }
    g.Restore(saved);
}
