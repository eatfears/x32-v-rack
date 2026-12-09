#include "remote/osc.h"
#include "app/settings.h"
#include "audio/monitor.h"
#include "audio/xusb_registration.h"
#include "ui/connection_edits.h"
#include "resources/panel.h"
#include "ui/rack.h"
#include "ui/rack_layout.h"
#include "ui/tooltips.h"
#include <windowsx.h>
#include "ui/file_dialog.h"
#include "media/usb_recorder.h"
#include <shlobj.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include "app/show_store.h"
#include <dbt.h>

namespace {
constexpr UINT oscReadable = WM_APP + 1;
constexpr UINT panelRefresh = WM_APP + 2;
struct App {
    x32::Inputs inputs;
    x32::Mixer mixer;
    SettingsFile settings;
    x32::ShowStore showStore{settings.showFolder()};
    std::future<void> showWriter;
    unsigned savedShowRevision = 0;
    unsigned savedLibraryRevision = 0;
    bool saveLibraryEnabled = true;
    bool saveShowEnabled = true;
    HMIDIIN sceneMidiIn{};
    ULONGLONG midiRetryAt = 0;
    decltype(Settings::files) files{};
    ULONGLONG nextSave{};
    bool saveEnabled = true;
    Osc osc;
    bool oscPanelDirty = false;
    std::unique_ptr<UsbRecorder> recorder;
    std::unique_ptr<UsbPlayer> player;
    Monitor monitor;
    bool editingConnections = false;
    Rack rack;
    HWND front{};
    HMENU hiddenMenu{};
    HMENU lcdMenu{};
    HMENU openMenu{};
    PanelTooltip tooltip;
    WINDOWPLACEMENT windowed{sizeof(WINDOWPLACEMENT)};
    RECT beforeZoom{}, afterZoom{};
    ULONGLONG nextClockRefresh = 0;
    ULONGLONG nextLoadRefresh = 0;
    UINT panelTimer = 0;
    std::atomic<bool> refreshPending{false};
};

struct ConnectionEditorScope {
    App& app;
    explicit ConnectionEditorScope(App& owner) : app(owner) { app.editingConnections = true; }
    ~ConnectionEditorScope() {
        app.editingConnections = false;
    }
};

void CALLBACK requestPanelRefresh(UINT, UINT, DWORD_PTR context, DWORD_PTR, DWORD_PTR) {
    auto& app = *reinterpret_cast<App*>(context);
    if (!app.refreshPending.exchange(true) && !PostMessageW(app.front, panelRefresh, 0, 0))
        app.refreshPending = false;
}

void sceneFiles(HWND window, App& app) {
    using File = Rack::SceneFile;
    auto action = app.rack.takeSceneFile();
    if (action == File::none) return;
    try {
        bool show = action == File::loadShow || action == File::saveShow;
        auto path = chooseFile(window,action != File::loadShow && action != File::loadScene,
            show ? L"X32 Show (*.shw)\0*.shw\0\0" : L"X32 Scene (*.scn)\0*.scn\0\0",
            show ? L"shw" : L"scn",app.rack.sceneFileName(action));
        app.rack.sceneFile(action,path,app.mixer);
    } catch (const std::exception& e) {
        wchar_t message[512]{};
        MultiByteToWideChar(CP_UTF8,0,e.what(),-1,message,512);
        MessageBoxW(window,message,L"SCENES",MB_ICONERROR);
    }
}

void sceneMidi(App& app) {
    bool enabled = app.rack.ready() && (app.rack.view().setup.midiOptions & 1);
    bool receive = enabled && (app.rack.view().setup.midiOptions & 16);
    if (!receive && app.sceneMidiIn) {
        midiInStop(app.sceneMidiIn);
        midiInClose(app.sceneMidiIn);
        app.sceneMidiIn = nullptr;
    }
    if (receive && !app.sceneMidiIn && GetTickCount64() >= app.midiRetryAt) {
        app.midiRetryAt = GetTickCount64()+2000;
        HMIDIIN input{};
        if (midiInGetNumDevs() && midiInOpen(&input,0,reinterpret_cast<DWORD_PTR>(app.front),0,CALLBACK_WINDOW)==MMSYSERR_NOERROR) {
            if (midiInStart(input)==MMSYSERR_NOERROR) app.sceneMidiIn = input;
            else midiInClose(input);
        }
    }
    auto messages = app.rack.takeSceneMidi();
    if (!enabled || !messages[0]) return;
    HMIDIOUT output{};
    UINT device = MIDI_MAPPER;
    for (UINT i=0;i<midiOutGetNumDevs();++i) {
        MIDIOUTCAPSW caps{};
        if (midiOutGetDevCapsW(i,&caps,sizeof(caps))==MMSYSERR_NOERROR && caps.wTechnology==MOD_MIDIPORT) {
            device = i;
            break;
        }
    }
    if (midiOutOpen(&output,device,0,0,CALLBACK_NULL)==MMSYSERR_NOERROR) {
        for (auto msg : messages) if (msg) midiOutShortMsg(output,msg);
        midiOutClose(output);
    }
}

x32::RtaView rtaView(const App& app) {
    return app.rack.rtaView(app.mixer, IsWindowVisible(app.front) && !IsIconic(app.front));
}

void usbError(HWND owner, const std::exception& e) {
    wchar_t error[512]{};
    MultiByteToWideChar(CP_UTF8, 0, e.what(), -1, error, 512);
    MessageBoxW(owner, error, L"USB Recorder", MB_ICONERROR);
}

void finishRecording(App& app, bool reportError = true) {
    if (!app.recorder) return;
    app.monitor.setRecorder(nullptr);
    auto recorder = std::move(app.recorder);
    app.rack.usbRecording = false;
    std::string error;
    try { recorder->finish(); }
    catch (const std::exception& e) { error = e.what(); }
    app.rack.recordSeconds = recorder->seconds();
    app.rack.refreshTracks();
    app.rack.loadedTrack = recorder->path.filename();
    auto found = std::find(app.rack.tracks.begin(),app.rack.tracks.end(),app.rack.loadedTrack);
    if (found != app.rack.tracks.end()) app.rack.trackRow = int(found - app.rack.tracks.begin());
    InvalidateRect(app.front, nullptr, FALSE);
    if (reportError && !error.empty()) usbError(app.front, std::runtime_error(error));
}

void stopPlayback(App& app) {
    if (!app.player) return;
    app.monitor.setPlayer(nullptr);
    app.player.reset();
    app.rack.usbPlaying = false;
    app.rack.recordSeconds = 0;
}

void startAudio(App& app) {
    if (!app.rack.ready() || app.monitor.active()) return;
    const auto view = rtaView(app);
    app.monitor.start(app.mixer, app.inputs, app.rack.displayStrip, view);
    app.monitor.fill(app.mixer, app.inputs, app.rack.displayStrip, view);
}

void startTrack(App& app, const std::filesystem::path& name) {
    auto player = std::make_unique<UsbPlayer>(app.rack.recordFolder() / name, app.mixer.rate());
    startAudio(app);
    if (!app.monitor.active()) return;
    app.monitor.setPlayer(player.get());
    app.player = std::move(player);
    app.rack.usbPlaying = true;
    app.rack.loadedTrack = name;
    app.rack.recordName = name.wstring();
    app.rack.recordSeconds = 0;
}

void stopAudio(App& app) {
    stopPlayback(app);
    app.monitor.stop();
    finishRecording(app);
}

void usbControls(App& app) {
    auto action = std::exchange(app.rack.usbAction, Rack::UsbAction::none);
    using Action = Rack::UsbAction;
    if (action == Action::stop) {
        stopPlayback(app);
        finishRecording(app);
    }
    try {
        if ((action == Action::playSelected || action == Action::play) && !app.recorder && !app.rack.tracks.empty()) {
            if (action == Action::playSelected || !app.player) {
                auto name = action == Action::play && !app.rack.loadedTrack.empty() ?
                    app.rack.loadedTrack : app.rack.tracks[app.rack.trackRow];
                startTrack(app,name);
            }
        }
        if (app.player && (action == Action::rewind || action == Action::forward)) {
            auto& player = *app.player;
            auto next = std::int64_t(player.position()) + (action == Action::rewind ? -5LL : 5LL) * player.info.rate;
            app.monitor.setPlayer(nullptr);
            player.seek(unsigned(std::clamp<std::int64_t>(next,0,player.info.frames)));
            app.monitor.setPlayer(&player);
            app.rack.recordSeconds = player.position() / player.info.rate;
        }
    } catch (const std::exception& e) { stopPlayback(app); usbError(app.front,e); }
    if (action == Rack::UsbAction::mount && !app.recorder) {
        IFileOpenDialog* picker{};
        HRESULT result = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picker));
        if (SUCCEEDED(result)) {
            FILEOPENDIALOGOPTIONS options{};
            result = picker->GetOptions(&options);
            if (SUCCEEDED(result)) result = picker->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
            picker->SetTitle(L"Select a drive or folder for the front USB port");
            if (SUCCEEDED(result)) result = picker->Show(app.front);
            IShellItem* item{};
            if (SUCCEEDED(result)) result = picker->GetResult(&item);
            if (item) {
                PWSTR folder{};
                result = item->GetDisplayName(SIGDN_FILESYSPATH, &folder);
                if (SUCCEEDED(result)) {
                    stopPlayback(app);
                    std::filesystem::path selected(folder);
                    CoTaskMemFree(folder);
                    app.rack.mountUsb(selected);
                    app.rack.openUsbRecorder(app.mixer);
                }
                item->Release();
            }
            picker->Release();
        }
        if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
            MessageBoxW(app.front, L"Could not select the USB drive folder.", L"USB Recorder", MB_ICONERROR);
    }
    if (action != Rack::UsbAction::record || app.recorder || app.rack.presetUsb.empty()) return;
    try {
        startAudio(app);
        if (!app.monitor.active()) return;
        auto recorder = std::make_unique<UsbRecorder>(app.rack.recordFolder(), app.mixer.rate());
        stopPlayback(app);
        app.rack.recordName = recorder->path.filename().wstring();
        app.rack.recordSeconds = 0;
        app.recorder = std::move(recorder);
        app.monitor.setRecorder(app.recorder.get());
        app.rack.usbRecording = true;
    } catch (const std::exception& e) { usbError(app.front, e); }
}

void syncUsbCard(App& app) {
    try { app.monitor.physical.card.configure(app.rack.usbCable && app.rack.ready(), app.mixer); }
    catch (...) { app.rack.usbCable = false; throw; }
}

void unplugSocket(App& app, int port) {
    if (disconnectSocket(app.rack, app.monitor.physical, port, app.files, app.inputs, [&] { stopAudio(app); }))
        startAudio(app);
}

void syncPanel(App& app) {
    syncUsbCard(app);
    if (app.monitor.active() && app.monitor.activeRate() != app.mixer.rate()) {
        stopAudio(app);
        startAudio(app);
    }
    if (app.monitor.physical.active())
        app.monitor.physical.updateMix(app.mixer);
    InvalidateRect(app.front, nullptr, FALSE);
}

void releaseTalkShortcut(App& app) {
    bool active = app.mixer.talkActive;
    app.rack.talkShortcut(false, app.mixer);
    if (active != app.mixer.talkActive) syncPanel(app);
}

void updateTooltip(App& app) {
    HWND window = app.front;
    POINT pt{};
    // Menus and the tip are separate windows of this process.
    HWND foreground = GetForegroundWindow();
    bool ours = foreground == window;
    if (!ours && foreground) {
        DWORD pid = 0;
        GetWindowThreadProcessId(foreground, &pid);
        ours = pid == GetCurrentProcessId();
    }
    if (!ours || !GetCursorPos(&pt) ||
        (GetKeyState(VK_LBUTTON) & 0x8000) || (GetKeyState(VK_RBUTTON) & 0x8000)) {
        app.tooltip.hide();
        return;
    }
    if (app.openMenu) {
        int pos = MenuItemFromPoint(window, app.openMenu, pt);
        const wchar_t* text = L"";
        if (pos >= 0) {
            switch (GetMenuItemID(app.openMenu, pos)) {
            case ID_CYCLE_PANELS: text = L"Cycle panel views (F3)"; break;
            case ID_CABLES: text = L"Assign cables and WAV files (F4)"; break;
            case ID_SHOW_AUDIO_CABLES: text = L"Show or hide analog cables on both panels"; break;
            case ID_LCD_CLASSIC: text = L"Use the Classic LCD profile"; break;
            case ID_LCD_413: text = L"Select firmware 4.13 preview (currently uses Classic screens)"; break;
            case ID_FULLSCREEN: text = L"Toggle full screen (F11)"; break;
            }
        }
        app.tooltip.hover(text, pt);
        return;
    }
    std::wstring text;
    if (!GetCapture() && WindowFromPoint(pt) == window) {
        POINT client = pt;
        ScreenToClient(window, &client);
        int x, y;
        if (GetMenu(window) && MenuItemFromPoint(window, GetMenu(window), pt) >= 0)
            text = L"Emulator menu";
        else if (const auto bar = Rack::audioLoadBounds(window);
                 app.rack.ready() && PtInRect(&bar, client))
            text = app.monitor.physical.active()
                ? L"Audio block load (%). Peak held for 1 s."
                : L"Offline mixer load (% of block time). Peak held for 1 s.";
        else if (app.rack.point(window, client, x, y))
            text = app.rack.tooltip(x, y, app.mixer);
    }
    app.tooltip.hover(std::move(text), pt);
}

std::array<int, 4> coordinates(RECT r) { return {r.left, r.top, r.right, r.bottom}; }
RECT rectangle(const std::array<int, 4>& r) { return {r[0], r[1], r[2], r[3]}; }
bool restorePlacement(HWND window, RECT r) {
    if (IsRectEmpty(&r) || !MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) return false;
    WINDOWPLACEMENT wp{sizeof(wp)};
    if (!GetWindowPlacement(window, &wp)) return false;
    wp.rcNormalPosition = r;
    wp.showCmd = SW_HIDE;
    return SetWindowPlacement(window, &wp) != FALSE;
}
void save(App& app, bool flush) {
    if (app.saveLibraryEnabled && app.savedLibraryRevision!=app.rack.libraryRevision()) try {
        x32::writeSceneFile(app.settings.libraryPath(),x32::encodeLibrary(app.rack.library()));
        app.savedLibraryRevision=app.rack.libraryRevision();
    } catch (const std::exception&) {
        app.saveLibraryEnabled=false;
        MessageBoxW(app.front,L"Could not save X32Rack.x32lib.",L"LIBRARY",MB_ICONERROR);
    }
    if (app.saveShowEnabled) try {
        if (app.showWriter.valid() && (flush || app.showWriter.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
            app.showWriter.get();
        if (!app.showWriter.valid() && app.savedShowRevision != app.rack.sceneRevision()) {
            app.showWriter = std::async(std::launch::async,[show=app.rack.scenes(),&store=app.showStore] {
                store.save(show);
            });
            app.savedShowRevision = app.rack.sceneRevision();
            if (flush) app.showWriter.get();
        }
    } catch (const std::exception&) {
        app.saveShowEnabled = false;
        MessageBoxW(app.front,L"Could not save the show to X32Rack.Shows\\Current.",L"SCENES",MB_ICONERROR);
    }
    if (!app.saveEnabled) return;
    try {
        Settings state{app.mixer, app.monitor.physical.setup, app.rack.displayStrip, app.rack.mode, app.files};
        state.usbRoot = app.rack.presetUsb;
        state.usbCable = app.rack.usbCable;
        state.ethernetCable = app.rack.ethernetPlugged();
        state.showAudioCables = app.rack.showAudioCables;
        state.panelStrip = app.rack.panelStrip;
        state.view = app.rack.view();
        state.fullscreen = app.hiddenMenu != nullptr;
        state.beforeZoom = coordinates(app.beforeZoom);
        state.afterZoom = coordinates(app.afterZoom);
        WINDOWPLACEMENT wp{sizeof(wp)};
        if (app.hiddenMenu) wp = app.windowed;
        if (app.hiddenMenu || GetWindowPlacement(app.front, &wp)) {
            auto r = wp.rcNormalPosition;
            state.windowRect = coordinates(r);
            state.maximized = wp.showCmd == SW_SHOWMAXIMIZED || (wp.flags & WPF_RESTORETOMAXIMIZED) != 0;
        }
        app.settings.update(state, flush);
    } catch (const std::exception&) {
        app.saveEnabled = false;
        MessageBoxW(app.front,
                    L"Could not save X32Rack.settings beside the application. Check write permissions.",
                    L"X32 RACK Settings", MB_ICONWARNING);
    }
}
void refreshAudioLoad(App& app) {
    app.rack.audioLoad = app.monitor.loadReading();
    app.rack.audioBuffers = app.monitor.bufferReadout();
    InvalidateRect(app.front, nullptr, FALSE);
}

bool syncEthernet(App& app, ULONGLONG now) {
    app.osc.syncCable(app.front, oscReadable, app.rack, now);
    const bool connected = app.osc.hasRemoteClient(now);
    return std::exchange(app.rack.remoteConnected, connected) != connected;
}

void applyPower(App& app) {
    syncEthernet(app, GetTickCount64());
    syncUsbCard(app);
    if (app.rack.ready()) {
        startAudio(app);
    } else {
        stopAudio(app);
    }
    refreshAudioLoad(app);
}

void tick(App& app) {
    if (GetTickCount64() >= app.nextSave) {
        sceneMidi(app);
        app.nextSave = GetTickCount64() + 1000;
        save(app, false);
    }
    const auto now = GetTickCount64();
    bool powerChanged = app.rack.advancePower(now);
    if (powerChanged && app.rack.ready()) applyPower(app);
    bool linkChanged = syncEthernet(app, now);
    if (!app.rack.ready()) {
        if (app.rack.animateControls(now) || powerChanged || linkChanged) InvalidateRect(app.front, nullptr, FALSE);
        return;
    }
    bool changed = std::exchange(app.oscPanelDirty, false);
    if (changed) {
        syncPanel(app);
    }
    changed |= linkChanged;
    if (app.rack.usbAccessUntil && GetTickCount64() >= app.rack.usbAccessUntil) {
        app.rack.usbAccessUntil = 0;
        changed = true;
    }
    app.monitor.fill(app.mixer, app.inputs, app.rack.displayStrip, rtaView(app),
        app.osc.rtaTap(app.mixer, app.rack.displayStrip));
    if (app.player) {
        try {
            app.player->check();
            auto pos = app.player->position();
            unsigned seconds = pos / app.player->info.rate;
            changed |= seconds != app.rack.recordSeconds;
            app.rack.recordSeconds = seconds;
            if (pos == app.player->info.frames) {
                auto& tracks = app.rack.tracks;
                auto current = std::find(tracks.begin(),tracks.end(),app.rack.loadedTrack);
                stopPlayback(app);
                if (app.mixer.playbackFolder && current != tracks.end() && ++current != tracks.end()) {
                    app.rack.trackRow = int(current-tracks.begin());
                    startTrack(app,*current);
                }
                changed = true;
            }
        } catch (const std::exception& e) {
            stopPlayback(app);
            changed = true;
            usbError(app.front,e);
        }
    }
    if (app.recorder) {
        try {
            app.recorder->check();
            unsigned seconds = app.recorder->seconds();
            changed |= seconds != app.rack.recordSeconds;
            app.rack.recordSeconds = seconds;
        } catch (const std::exception& e) {
            finishRecording(app, false);
            usbError(app.front, e);
        }
    }
    if (now >= app.nextLoadRefresh) {
        auto buffers = app.monitor.bufferReadout();
        changed |= buffers != app.rack.audioBuffers;
        app.rack.audioBuffers = std::move(buffers);
        auto load = app.monitor.loadReading();
        changed |= load.current != app.rack.audioLoad.current || load.peak != app.rack.audioLoad.peak;
        app.rack.audioLoad = load;
        app.nextLoadRefresh = now + 100;
    }
    for (int p = 0; p < x32::socketCount; ++p)
        changed |= app.rack.signal[p].update(app.monitor.socketPeak(p));
    auto meters = app.monitor.meters(app.rack.spectrum);
    changed |= (app.rack.view().page == rackart::monitorKey &&
                (meters.oscillator != app.rack.meters.oscillator ||
                 meters.talkLevel != app.rack.meters.talkLevel ||
                 meters.talkReduction != app.rack.meters.talkReduction)) ||
               meters.mono != app.rack.meters.mono ||
               meters.monitor.left != app.rack.meters.monitor.left ||
               meters.monitor.right != app.rack.meters.monitor.right;
    int previousPanelDb = app.rack.stripDb(app.rack.panelStrip);
    int previousDisplayDb = app.rack.stripDb(app.rack.displayStrip);
    app.rack.meters = meters;
    changed |= previousPanelDb != app.rack.stripDb(app.rack.panelStrip) ||
               previousDisplayDb != app.rack.stripDb(app.rack.displayStrip);
    if ((app.rack.onMeters() || app.rack.view().page == rackart::usbKey || app.rack.view().page == rackart::effectsKey || app.rack.view().page == rackart::homeKey) && app.monitor.metering()) changed = true;
    changed |= app.rack.animateControls(GetTickCount64());
    auto level = app.monitor.peak();
    app.osc.sendMeters(meters, level, app.mixer, app.rack.consoleSetup(), app.rack.displayStrip);
    app.osc.sendChanges(app.mixer, app.rack.consoleSetup());
    auto db = [](float peak) { return int(std::floor(lcd::meterDb(peak))); };
    std::array<int, 2> main{db(level.left), db(level.right)};
    if (changed || main != app.rack.mainDb ||
        GetTickCount64() >= app.nextClockRefresh) {
        app.rack.mainDb = main;
        app.nextClockRefresh = GetTickCount64() + 1000;
        InvalidateRect(app.front, nullptr, FALSE);
    }
}


void fitRackWindow(App& app) {
    HWND window = app.front;
    RECT frame{};
    GetWindowRect(window, &frame);
    if (!app.rack.zoomedToBody()) {
        if (!app.hiddenMenu && !IsZoomed(window) && EqualRect(&frame, &app.afterZoom) &&
            !IsRectEmpty(&app.beforeZoom) && MonitorFromRect(&app.beforeZoom, MONITOR_DEFAULTTONULL))
            SetWindowPos(window, nullptr, app.beforeZoom.left, app.beforeZoom.top,
                         app.beforeZoom.right - app.beforeZoom.left, app.beforeZoom.bottom - app.beforeZoom.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        app.afterZoom = {};
        return;
    }
    if (app.hiddenMenu || IsZoomed(window)) return;
    RECT client{};
    GetClientRect(window, &client);
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info)) return;
    const RECT& work = info.rcWork;
    LONG borderW = frame.right - frame.left - client.right;
    LONG borderH = frame.bottom - frame.top - client.bottom;
    LONG availableW = std::min(client.right, work.right - work.left - borderW);
    LONG availableH = work.bottom - work.top - borderH;
    if (availableW <= 0 || availableH <= 0) return;
    int bodyWidth = rackart::layoutWidth(app.rack.mode, true);
    float height = rackart::layoutHeight(app.rack.mode);
    double scale = std::min(double(availableW) / bodyWidth, double(availableH) / height);
    LONG w = std::lround(bodyWidth * scale) + borderW;
    LONG h = std::lround(height * scale) + borderH;
    LONG left = std::clamp(frame.left + (frame.right - frame.left - w) / 2, work.left, work.right - w);
    LONG top = std::clamp(frame.top, work.top, work.bottom - h);
    if (!EqualRect(&frame, &app.afterZoom)) app.beforeZoom = frame;
    if (SetWindowPos(window, nullptr, left, top, w, h,
                     SWP_NOZORDER | SWP_NOACTIVATE))
        GetWindowRect(window, &app.afterZoom);
}

LRESULT handleFrontMessage(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!app) return DefWindowProcW(window, msg, w, l);
    int x = 0, y = 0;
    POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (msg) {
    case WM_CREATE:
        app->front = window;
        app->tooltip.create(window);
        app->rack.syncSource(app->mixer);
        syncPanel(*app);
        app->rack.beginBoot();
        applyPower(*app);
        app->panelTimer = timeSetEvent(12, 1, requestPanelRefresh, reinterpret_cast<DWORD_PTR>(app),
                                       TIME_PERIODIC | TIME_KILL_SYNCHRONOUS);
        if (!app->panelTimer) SetTimer(window, 2, 12, nullptr);
        return 0;
    case panelRefresh:
        tick(*app);
        app->refreshPending = false;
        // WM_TIMER is starved by these posted 12 ms refreshes; poll the tip here.
        updateTooltip(*app);
        return 0;
    case WM_TIMER:
        if (w == 2) {
            tick(*app);
            updateTooltip(*app);
        }
        return 0;
    case WM_DEVICECHANGE:
        if (w == DBT_DEVNODES_CHANGED || w == DBT_DEVICEARRIVAL || w == DBT_DEVICEREMOVECOMPLETE)
            app->monitor.physical.invalidateDevices();
        return TRUE;
    case oscReadable:
        if (app->rack.poweredOn() && WSAGETSELECTEVENT(l) == FD_READ && !WSAGETSELECTERROR(l)) {
            int previousRate=app->mixer.rateIndex;
            app->oscPanelDirty |= app->osc.poll(app->mixer,app->rack.consoleSetup());
            if (previousRate!=app->mixer.rateIndex) {
                app->rack.restartForRateChange(app->mixer);
                applyPower(*app);
            }
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) {
            releaseTalkShortcut(*app);
            app->tooltip.hide();
        }
        break;
    case WM_ACTIVATEAPP:
        if (!w) {
            releaseTalkShortcut(*app);
            app->tooltip.hide();
        }
        break;
    case WM_ENTERMENULOOP:
        releaseTalkShortcut(*app);
        app->tooltip.hide();
        break;
    case WM_INITMENUPOPUP:
        if (!HIWORD(l)) {
            app->openMenu = reinterpret_cast<HMENU>(w);
            if (GetMenuState(app->openMenu,ID_REMOVE_ASIO,MF_BYCOMMAND) != UINT(-1)) {
                bool installed = xusb::installed();
                EnableMenuItem(app->openMenu,ID_REMOVE_ASIO,MF_BYCOMMAND | (installed ? MF_ENABLED : MF_GRAYED));
                ModifyMenuW(app->openMenu,ID_INSTALL_ASIO,MF_BYCOMMAND | MF_STRING,ID_INSTALL_ASIO,
                            installed ? L"Update…" : L"Install…");
            }
        }
        break;
    case WM_UNINITMENUPOPUP:
    case WM_EXITMENULOOP:
        app->openMenu = nullptr;
        app->tooltip.hide();
        break;
    case WM_DPICHANGED: {
        const RECT& r = *reinterpret_cast<const RECT*>(l);
        SetWindowPos(window, nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        app->rack.resizing = true;
        break;
    case WM_EXITSIZEMOVE:
        app->rack.resizing = false;
        InvalidateRect(window, nullptr, FALSE);
        break;
    case WM_PRINTCLIENT:
        app->rack.paint(window, app->mixer, app->monitor.physical.setup.cables,
                        reinterpret_cast<HDC>(w));
        return 0;
    case WM_PAINT:
        app->rack.paint(window, app->mixer, app->monitor.physical.setup.cables);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        if (GetCapture() == window && app->rack.draggingKnob()) {
            SetCursor(LoadCursorW(nullptr, IDC_SIZENS));
            return TRUE;
        }
        if (LOWORD(l) == HTCLIENT) {
            GetCursorPos(&pt);
            ScreenToClient(window, &pt);
            if (app->rack.point(window, pt, x, y) && app->rack.interactive(x, y)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    case WM_LBUTTONDOWN:
        app->tooltip.hide();
        if (app->rack.point(window, pt, x, y) && app->rack.press(x, y, app->mixer)) {
            SetCapture(window);
            syncPanel(*app);
        }
        return 0;
    case MM_MIM_DATA:
        if (reinterpret_cast<HMIDIIN>(w) == app->sceneMidiIn) {
            app->rack.receiveSceneMidi(unsigned(l),app->mixer);
            sceneMidi(*app);
            syncPanel(*app);
        }
        return 0;
    case WM_MOUSEWHEEL:
        app->tooltip.hide();
        ScreenToClient(window, &pt);
        if (app->rack.point(window, pt, x, y)) {
            app->rack.turn(x, y, GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA, app->mixer);
            syncPanel(*app);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (GetCapture() == window) {
            app->rack.point(window, pt, x, y);
            bool wasDragging = app->rack.draggingKnob();
            if (app->rack.move(x, y, app->mixer)) {
                if (!wasDragging)
                    SendMessageW(window, WM_SETCURSOR, reinterpret_cast<WPARAM>(window), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
                syncPanel(*app);
            }
        }
        return 0;
    case WM_RBUTTONUP:
        if (!GetCapture() && app->rack.point(window, pt, x, y)) {
            if (app->rack.usbDriveAt(x, y)) {
                stopPlayback(*app);
                finishRecording(*app);
                app->rack.mountUsb({});
                app->tooltip.hide();
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            int port = app->rack.socketAt(x, y);
            if (port >= 0) {
                if (port == rackart::ethernetPort) {
                    app->rack.setEthernetCable(false);
                    syncEthernet(*app, GetTickCount64());
                } else if (port == x32::cardIn && app->rack.usbCable) {
                    app->rack.usbCable = false;
                    syncUsbCard(*app);
                } else unplugSocket(*app, port);
                InvalidateRect(window, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window) {
            app->rack.point(window, pt, x, y);
            bool wasZoomed = app->rack.zoomedToBody();
            bool wasPowered = app->rack.poweredOn();
            bool wasReady = app->rack.ready();
            auto action = app->rack.release(x, y, app->mixer);
            ReleaseCapture();
            usbControls(*app);
            sceneFiles(window,*app);
            sceneMidi(*app);
            if (action.saveBeforeShutdown) {
                save(*app, true);
                if (!app->saveEnabled) app->rack.home();
            }
            if (wasPowered != app->rack.poweredOn() || wasReady != app->rack.ready()) applyPower(*app);
            if (action.unplugInput >= 0) unplugSocket(*app, action.unplugInput);
            if (wasZoomed != app->rack.zoomedToBody()) fitRackWindow(*app);
            syncPanel(*app);
            if (action.openSocket == rackart::ethernetPort) {
                app->rack.setEthernetCable(true);
                syncEthernet(*app, GetTickCount64());
            } else if (action.openSocket == x32::cardIn) {
                app->rack.usbCable = true;
                syncUsbCard(*app);
                if (!xusb::installed())
                    MessageBoxW(window,L"Cable connected. To use X-USB in REAPER, select Emulator > X-USB Driver > Install.",
                                xusb::name,MB_ICONINFORMATION);
            } else if (action.openSocket >= 0) SendMessageW(window, WM_COMMAND, ID_CABLES, action.openSocket + 1);
        }
        return 0;
    case WM_CAPTURECHANGED: {
        bool wasTalking = app->mixer.talkActive;
        app->rack.cancel(app->mixer);
        if (!l && GetCursorPos(&pt)) {
            if (WindowFromPoint(pt) == window) {
                auto hit = SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y));
                SendMessageW(window, WM_SETCURSOR, reinterpret_cast<WPARAM>(window), MAKELPARAM(hit, WM_MOUSEMOVE));
            } else if (GetCursor() == LoadCursorW(nullptr, IDC_SIZENS)) {
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            }
        }
        if (wasTalking != app->mixer.talkActive) syncPanel(*app);
        else InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) {
            if (GetCapture() == window) ReleaseCapture();
            if (app->rack.ready()) app->rack.home();
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_COMMAND:
        app->tooltip.hide();
        if (LOWORD(w) == ID_INSTALL_ASIO || LOWORD(w) == ID_REMOVE_ASIO) {
            wchar_t module[32768];
            GetModuleFileNameW(nullptr,module,32768);
            auto setup = std::filesystem::path(module).parent_path() / L"X32UsbSetup.exe";
            SHELLEXECUTEINFOW launch{sizeof(launch)};
            launch.hwnd = window;
            launch.lpVerb = L"runas";
            launch.lpFile = setup.c_str();
            launch.lpParameters = LOWORD(w) == ID_INSTALL_ASIO ? L"/install" : L"/uninstall";
            launch.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&launch) && GetLastError() != ERROR_CANCELLED)
                throw std::runtime_error("Could not start X32UsbSetup.exe.");
            return 0;
        }
        if (LOWORD(w) == ID_FULLSCREEN) {
            if (app->hiddenMenu) {
                SetWindowLongPtrW(window, GWL_STYLE, GetWindowLongPtrW(window, GWL_STYLE) | WS_OVERLAPPEDWINDOW);
                SetMenu(window, app->hiddenMenu);
                app->hiddenMenu = nullptr;
                SetWindowPlacement(window, &app->windowed);
                SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE);
            } else {
                MONITORINFO info{sizeof(info)};
                if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info) ||
                    !GetWindowPlacement(window, &app->windowed)) return 0;
                app->hiddenMenu = GetMenu(window);
                SetMenu(window, nullptr);
                SetWindowLongPtrW(window, GWL_STYLE, GetWindowLongPtrW(window, GWL_STYLE) & ~WS_OVERLAPPEDWINDOW);
                auto r = info.rcMonitor;
                SetWindowPos(window, HWND_TOP, r.left, r.top, r.right-r.left, r.bottom-r.top, SWP_FRAMECHANGED);
            }
        } else if (LOWORD(w) == ID_LCD_CLASSIC || LOWORD(w) == ID_LCD_413) {
            app->rack.setLcdProfile(LOWORD(w) == ID_LCD_413 ? lcd::Profile::v4_13 : lcd::Profile::classic, app->mixer);
            CheckMenuRadioItem(app->lcdMenu, ID_LCD_CLASSIC, ID_LCD_413, LOWORD(w), MF_BYCOMMAND);
            InvalidateRect(window, nullptr, FALSE);
        } else if (LOWORD(w) == ID_SHOW_AUDIO_CABLES) {
            app->rack.showAudioCables = !app->rack.showAudioCables;
            HMENU menu = app->hiddenMenu ? app->hiddenMenu : GetMenu(window);
            CheckMenuItem(GetSubMenu(menu, 0), ID_SHOW_AUDIO_CABLES,
                          MF_BYCOMMAND | (app->rack.showAudioCables ? MF_CHECKED : MF_UNCHECKED));
            InvalidateRect(window, nullptr, FALSE);
        } else if (LOWORD(w) == ID_CABLES) {
            if (app->editingConnections) return 0;
            int port = l ? int(l) - 1 : inputPortForSource(app->mixer.input(app->rack.displayStrip));
            const auto previous = app->monitor.physical.setup.cables;
            ConnectionEditorScope editing(*app);
            if (editConnections(window, app->monitor.physical, port, app->files, app->inputs, [&] { stopAudio(*app); })) {
                for (int p = x32::xlrIn; p < x32::xlrOut; ++p)
                    if (previous.channel[p] != app->monitor.physical.setup.cables.channel[p])
                        app->rack.signal[p] = {};
            }
            syncPanel(*app);
            startAudio(*app);
        } else if (LOWORD(w) == ID_CYCLE_PANELS) {
            if (GetCapture() == window) ReleaseCapture();
            app->rack.leaveCenter();
            app->rack.mode = rackart::nextPanelMode(app->rack.mode);
            if (app->rack.zoomedToBody()) fitRackWindow(*app);
            InvalidateRect(window,nullptr,FALSE);
        }
        return 0;
    case WM_CLOSE:
        save(*app, true);
        DestroyWindow(window);
        return 0;
    case WM_ENDSESSION:
        if (w) {
            stopAudio(*app);
            save(*app, true);
        }
        return 0;
    case WM_DESTROY:
        if (app->panelTimer) timeKillEvent(app->panelTimer);
        if (app->sceneMidiIn) {
            midiInStop(app->sceneMidiIn);
            midiInClose(app->sceneMidiIn);
            app->sceneMidiIn = nullptr;
        }
        if (app->hiddenMenu) DestroyMenu(app->hiddenMenu);
        stopAudio(*app);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}

LRESULT CALLBACK frontProc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    try {
        return handleFrontMessage(window, msg, w, l);
    } catch (const std::exception& e) {
        auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (app) {
            stopPlayback(*app);
            if (app->recorder) finishRecording(*app);
            refreshAudioLoad(*app);
        }
        wchar_t message[512]{};
        MultiByteToWideChar(CP_UTF8, 0, e.what(), -1, message, 512);
        MessageBoxW(window, message, L"X32 Rack", MB_OK | MB_ICONERROR);
        if (app && msg == panelRefresh) app->refreshPending = false;
        return msg == WM_CREATE ? -1 : 0;
    }
}

int run(HINSTANCE instance, int show) {
    App app;
    auto libraryPath=app.settings.libraryPath();
    try {
        if (std::filesystem::exists(libraryPath)) {
            app.rack.restoreLibrary(x32::decodeLibrary(x32::readSceneFile(libraryPath)));
            app.savedLibraryRevision=app.rack.libraryRevision();
        }
    } catch (const std::exception&) {
        app.saveLibraryEnabled=false;
        MessageBoxW(nullptr,L"Could not read X32Rack.x32lib. Factory library loaded. The original file was preserved.",
                    L"LIBRARY",MB_ICONWARNING);
    }
    try {
        app.rack.restoreShow(app.showStore.open(),true);
        app.savedShowRevision = app.rack.sceneRevision();
    } catch (const std::exception&) {
        app.saveShowEnabled = false;
        MessageBoxW(nullptr,L"Could not open X32Rack.Shows\\Current. Scene autosave is disabled.",L"SCENES",MB_ICONWARNING);
    }
    Settings state;
    try {
        if (app.settings.load(state)) {
            app.mixer = state.mixer;
            app.monitor.physical.setup = state.audio;
            app.rack.select(state.selected, app.mixer, false);
            app.rack.previewStrip(state.panelStrip);
            app.rack.mode = state.mode;
            app.rack.restoreView(state.view, app.mixer);
            app.beforeZoom = rectangle(state.beforeZoom);
            app.afterZoom = rectangle(state.afterZoom);
            app.rack.usbCable = state.usbCable;
            app.rack.setEthernetCable(state.ethernetCable);
            app.rack.showAudioCables = state.showAudioCables;
            std::error_code usbErrorCode;
            if (!state.usbRoot.empty() && std::filesystem::is_directory(state.usbRoot, usbErrorCode))
                app.rack.mountUsb(state.usbRoot);
            app.files = state.files;
            restoreInputFiles(app.files, app.inputs, app.monitor.physical.setup.cables);
        }
    } catch (const std::exception&) {
        app.saveEnabled = false;
        MessageBoxW(nullptr,
                    L"Could not read X32Rack.settings. The original file was preserved. Autosave is disabled "
                    L"until restart.",
                    L"X32 RACK Settings", MB_ICONWARNING);
    }
    if (!app.rack.load()) {
        MessageBoxW(nullptr, L"Could not load X32 RACK panel graphics.", L"X32 RACK", MB_ICONERROR);
        return 1;
    }
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.hInstance = instance;
    cls.lpszClassName = L"X32RackFront";
    cls.lpfnWndProc = frontProc;
    cls.style = CS_HREDRAW | CS_VREDRAW;
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(ID_APP_ICON));
    cls.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(ID_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&cls)) return 1;
    HMENU menu = CreateMenu(), options = CreatePopupMenu();
    AppendMenuW(options, MF_STRING, ID_CYCLE_PANELS, L"Cycle Panel Views\tF3");
    AppendMenuW(options, MF_STRING, ID_CABLES, L"Connections and Input WAVs…\tF4");
    AppendMenuW(options, MF_STRING | (app.rack.showAudioCables ? MF_CHECKED : MF_UNCHECKED),
                ID_SHOW_AUDIO_CABLES, L"More cables");
    app.lcdMenu = CreatePopupMenu();
    AppendMenuW(app.lcdMenu, MF_STRING, ID_LCD_CLASSIC, L"Classic");
    AppendMenuW(app.lcdMenu, MF_STRING, ID_LCD_413, L"4.13 (Preview)");
    CheckMenuRadioItem(app.lcdMenu, ID_LCD_CLASSIC, ID_LCD_413,
                       app.rack.view().profile == lcd::Profile::classic ? ID_LCD_CLASSIC : ID_LCD_413, MF_BYCOMMAND);
    AppendMenuW(options, MF_POPUP, reinterpret_cast<UINT_PTR>(app.lcdMenu), L"LCD Firmware");
    HMENU asioMenu = CreatePopupMenu();
    AppendMenuW(asioMenu,MF_STRING,ID_INSTALL_ASIO,L"Install…");
    AppendMenuW(asioMenu,MF_STRING,ID_REMOVE_ASIO,L"Uninstall…");
    AppendMenuW(options,MF_POPUP,reinterpret_cast<UINT_PTR>(asioMenu),L"X-USB Driver");
    AppendMenuW(options, MF_STRING, ID_FULLSCREEN, L"Full Screen\tF11");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(options), L"Emulator");
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int width = std::min(1600L, work.right - work.left - 48);
    RECT frame{0, 0, width, MulDiv(width, rackart::heightMm, rackart::widthMm)};
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, TRUE);
    HWND window = CreateWindowW(cls.lpszClassName, L"X32 RACK", WS_OVERLAPPEDWINDOW,
        work.left + (work.right-work.left-frame.right+frame.left)/2,
        work.top + (work.bottom-work.top-frame.bottom+frame.top)/2,
        frame.right-frame.left, frame.bottom-frame.top, nullptr, menu, instance, &app);
    if (!window) return 1;
    if (restorePlacement(window, rectangle(state.windowRect)) && state.maximized && show != SW_HIDE)
        show = SW_SHOWMAXIMIZED;
    ShowWindow(window, show);
    if (state.fullscreen && show != SW_HIDE) SendMessageW(window, WM_COMMAND, ID_FULLSCREEN, 0);
    app.rack.prepareCenterPlate(window);
    ACCEL keys[] = {{FVIRTKEY, VK_F3, ID_CYCLE_PANELS}, {FVIRTKEY, VK_F4, ID_CABLES}, {FVIRTKEY, VK_F11, ID_FULLSCREEN}};
    auto accel = CreateAcceleratorTableW(keys, int(std::size(keys)));
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.wParam == VK_F8 && (msg.message == WM_KEYDOWN || msg.message == WM_KEYUP) &&
            msg.hwnd == window) {
            if (msg.message == WM_KEYUP) releaseTalkShortcut(app);
            else if (!(msg.lParam & (1L << 30)) && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_SHIFT) >= 0) {
                app.rack.talkShortcut(true, app.mixer);
                syncPanel(app);
            }
            continue;
        }
        if (TranslateAcceleratorW(window, accel, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyAcceleratorTable(accel);
    return int(msg.wParam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES | ICC_PROGRESS_CLASS};
    if (!InitCommonControlsEx(&controls)) return 1;
    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput startup;
    if (Gdiplus::GdiplusStartup(&token, &startup, nullptr) != Gdiplus::Ok) return 1;
    auto com = OleInitialize(nullptr);
    int result = run(instance, show);
    if (SUCCEEDED(com)) OleUninitialize();
    Gdiplus::GdiplusShutdown(token);
    return result;
}
