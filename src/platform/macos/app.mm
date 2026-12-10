#include "app/settings.h"
#include "app/show_store.h"
#include "audio/monitor.h"
#include "dialogs.h"
#include "encoder_scroll.h"
#include "socket_reader.h"
#include "media/usb_recorder.h"
#include "remote/osc.h"
#include "ui/connection_edits.h"
#include "ui/rack.h"
#import <AVFoundation/AVFoundation.h>
#import <Cocoa/Cocoa.h>
#import <CoreMIDI/CoreMIDI.h>
#import <QuartzCore/QuartzCore.h>
#include <cmath>
#include <utility>

namespace {
struct App {
    x32::Inputs inputs;
    x32::Mixer mixer;
    SettingsFile settings;
    x32::ShowStore show{settings.showFolder()};
    Rack rack;
    Osc osc;
    SocketReader oscReader;
    NativeSurface surface;
    decltype(Settings::files) files{};
    std::unique_ptr<UsbRecorder> recorder;
    std::unique_ptr<UsbPlayer> player;
    // Destroy the audio owner before the feeds and source clips it borrows.
    Monitor monitor;
    unsigned savedShow = 0, savedLibrary = 0;
    std::future<void> showWriter;
    bool saveSettings = true, saveShow = true, saveLibrary = true, editing = false, audioFailed = false;
    NSRect beforeZoom{}, afterZoom{};
    ULONGLONG nextSave = 0;
    MIDIClientRef midiClient{};
    MIDIPortRef midiInput{}, midiOutput{};
    MIDIEndpointRef midiSource{};
    std::array<Byte, 3> midiBytes{};
    int midiUsed = 0;
    Byte midiStatus = 0;
    x32::RtaView rtaView() const { return rack.rtaView(mixer, true); }
    void stopPlayback() {
        monitor.setPlayer(nullptr);
        player.reset();
        rack.usbPlaying = false;
    }
    void finishRecording() {
        if (!recorder)
            return;
        monitor.setRecorder(nullptr);
        auto old = std::move(recorder);
        rack.usbRecording = false;
        std::string error;
        try {
            old->finish();
        } catch (const std::exception &e) {
            error = e.what();
        }
        rack.recordSeconds = old->seconds();
        rack.loadedTrack = old->path.filename();
        rack.refreshTracks();
        if (!error.empty())
            throw std::runtime_error(error);
    }
    void stop() {
        stopPlayback();
        monitor.stop();
        finishRecording();
    }
    void start() {
        if (rack.ready() && !audioFailed && !monitor.active())
            monitor.start(mixer, inputs, rack.displayStrip, rtaView());
    }
    void unplugSocket(int port) {
        disconnectSocket(rack, monitor.physical, port, files, inputs, [&] { stop(); });
    }
    void sync() {
        syncEthernet();
        try {
            monitor.physical.card.configure(rack.usbCable && rack.ready(), mixer);
        } catch (...) {
            rack.usbCable = false;
            throw;
        }
        if (!rack.ready()) {
            stop();
        } else {
            if (monitor.active() && monitor.activeRate() != mixer.rate())
                stop();
            start();
            if (monitor.physical.active())
                monitor.physical.updateMix(mixer);
        }
    }
    void syncEthernet() {
        const auto now = GetTickCount64();
        osc.syncCable(&surface, 0, rack, now);
        oscReader.watch(rack.ready() ? osc.nativeSocket() : INVALID_SOCKET, [this] {
            try {
                pollRemote();
            } catch (const std::exception& e) {
                nativeError(e);
            }
        });
        rack.remoteConnected = osc.hasRemoteClient(now);
    }
    void pollRemote() {
        if (!rack.ready()) return;
        const auto previousRate = mixer.rateIndex;
        if (osc.poll(mixer, rack.consoleSetup())) {
            if (previousRate != mixer.rateIndex)
                rack.restartForRateChange(mixer);
            sync();
        }
    }
    void track(const std::filesystem::path &name) {
        auto next = std::make_unique<UsbPlayer>(rack.recordFolder() / name, mixer.rate());
        start();
        monitor.setPlayer(next.get());
        player = std::move(next);
        rack.usbPlaying = true;
        rack.loadedTrack = name;
        rack.recordName = name.wstring();
        rack.recordSeconds = 0;
    }
    void usb() {
        using A = Rack::UsbAction;
        auto action = std::exchange(rack.usbAction, A::none);
        if (action == A::stop) {
            stopPlayback();
            finishRecording();
        }
        if (action == A::mount && !recorder) {
            auto path = nativeChoose(false, nil, true);
            if (!path.empty()) {
                stopPlayback();
                rack.mountUsb(path);
            }
        }
        if ((action == A::playSelected || action == A::play) && !recorder && !rack.tracks.empty() &&
            (action == A::playSelected || !player))
            track(action == A::play && !rack.loadedTrack.empty() ? rack.loadedTrack
                                                                 : rack.tracks[rack.trackRow]);
        if (player && (action == A::rewind || action == A::forward)) {
            monitor.setPlayer(nullptr);
            auto next = int64_t(player->position()) + (action == A::rewind ? -5LL : 5LL) * mixer.rate();
            player->seek(unsigned(std::clamp<int64_t>(next, 0, player->info.frames)));
            monitor.setPlayer(player.get());
        }
        if (action == A::record && !recorder && !rack.presetUsb.empty()) {
            start();
            if (!monitor.active())
                return;
            auto next = std::make_unique<UsbRecorder>(rack.recordFolder(), mixer.rate());
            stopPlayback();
            rack.recordName = next->path.filename().wstring();
            rack.recordSeconds = 0;
            recorder = std::move(next);
            monitor.setRecorder(recorder.get());
            rack.usbRecording = true;
        }
    }
    void sceneFile() {
        using F = Rack::SceneFile;
        auto action = rack.takeSceneFile();
        if (action == F::none)
            return;
        bool showFile = action == F::loadShow || action == F::saveShow;
        auto path = nativeChoose(action != F::loadShow && action != F::loadScene, showFile ? @"shw" : @"scn",
                                 false, rack.sceneFileName(action),rack.presetUsb);
        rack.sceneFile(action, path, mixer);
    }
    void load() {
        try {
            if (std::filesystem::exists(settings.libraryPath()))
                rack.restoreLibrary(x32::decodeLibrary(x32::readSceneFile(settings.libraryPath())));
            savedLibrary = rack.libraryRevision();
        } catch (const std::exception &e) {
            saveLibrary = false;
            nativeError(e);
        }
        try {
            rack.restoreShow(show.open(), true);
            savedShow = rack.sceneRevision();
        } catch (const std::exception &e) {
            saveShow = false;
            nativeError(e);
        }
    }
    Settings loadSettings() {
        Settings state;
        try {
            if (settings.load(state)) {
                mixer = state.mixer;
                monitor.physical.setup = state.audio;
                monitor.physical.setup.asio = false;
                rack.select(state.selected, mixer, false);
                rack.previewStrip(state.panelStrip);
                rack.mode = state.mode;
                rack.restoreView(state.view, mixer);
                rack.usbCable = state.usbCable;
                rack.setEthernetCable(state.ethernetCable);
                rack.showAudioCables = state.showAudioCables;
                std::error_code ec;
                if (!state.usbRoot.empty() && std::filesystem::is_directory(state.usbRoot, ec))
                    rack.mountUsb(state.usbRoot);
                auto rectangle = [](const std::array<int, 4> &r) {
                    return NSMakeRect(r[0], r[1], r[2] - r[0], r[3] - r[1]);
                };
                beforeZoom = rectangle(state.beforeZoom);
                afterZoom = rectangle(state.afterZoom);
                files = state.files;
                restoreInputFiles(files, inputs, monitor.physical.setup.cables);
            }
        } catch (const std::exception &e) {
            saveSettings = false;
            nativeError(e);
        }
        return state;
    }
    void save(NSWindow *window, bool flush) {
        if (saveLibrary && savedLibrary != rack.libraryRevision())
            try {
                x32::writeSceneFile(settings.libraryPath(), x32::encodeLibrary(rack.library()));
                savedLibrary = rack.libraryRevision();
            } catch (const std::exception &e) {
                saveLibrary = false;
                nativeError(e);
            }
        if (saveShow)
            try {
                if (showWriter.valid() &&
                    (flush || showWriter.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
                    showWriter.get();
                if (!showWriter.valid() && savedShow != rack.sceneRevision()) {
                    showWriter = std::async(std::launch::async,
                                            [snapshot = rack.scenes(), this] { show.save(snapshot); });
                    savedShow = rack.sceneRevision();
                    if (flush)
                        showWriter.get();
                }
            } catch (const std::exception &e) {
                saveShow = false;
                nativeError(e);
            }
        if (saveSettings)
            try {
                Settings s{mixer, monitor.physical.setup, rack.displayStrip, rack.mode, files};
                s.panelStrip = rack.panelStrip;
                s.view = rack.view();
                s.usbRoot = rack.presetUsb;
                s.usbCable = rack.usbCable;
                s.ethernetCable = rack.ethernetPlugged();
                s.showAudioCables = rack.showAudioCables;
                s.fullscreen = (window.styleMask & NSWindowStyleMaskFullScreen) != 0;
                auto frame = window.frame;
                auto coordinates = [](NSRect r) {
                    return std::array<int, 4>{int(r.origin.x), int(r.origin.y), int(NSMaxX(r)),
                                              int(NSMaxY(r))};
                };
                s.beforeZoom = coordinates(beforeZoom);
                s.afterZoom = coordinates(afterZoom);
                s.windowRect = {int(frame.origin.x), int(frame.origin.y), int(NSMaxX(frame)),
                                int(NSMaxY(frame))};
                settings.update(s, flush);
            } catch (const std::exception &e) {
                saveSettings = false;
                nativeError(e);
            }
    }
    void tick() {
        if (rack.advancePower(GetTickCount64()))
            sync();
        syncEthernet();
        if (!rack.ready())
            return;
        monitor.fill(mixer, inputs, rack.displayStrip, rtaView(), osc.rtaTap(mixer, rack.displayStrip));
        if (recorder) {
            try {
                recorder->check();
                rack.recordSeconds = recorder->seconds();
            } catch (const std::exception& e) {
                std::string message = e.what();
                try { finishRecording(); }
                catch (const std::exception& finalError) { message = finalError.what(); }
                nativeError(std::runtime_error(message));
            }
        }
        if (player) {
            try {
                player->check();
                rack.recordSeconds = player->position() / mixer.rate();
                if (player->position() == player->info.frames) {
                    auto tracks = rack.tracks;
                    auto it = std::find(tracks.begin(), tracks.end(), rack.loadedTrack);
                    stopPlayback();
                    if (mixer.playbackFolder && it != tracks.end() && ++it != tracks.end())
                        track(*it);
                }
            } catch (const std::exception& e) {
                stopPlayback();
                nativeError(e);
            }
        }
        rack.meters = monitor.meters(rack.spectrum);
        auto level = monitor.peak();
        auto db = [](float v) { return int(std::floor(lcd::meterDb(v))); };
        rack.mainDb = {db(level.left), db(level.right)};
        rack.audioLoad = monitor.loadReading();
        rack.audioBuffers = monitor.bufferReadout();
        for (int p = 0; p < x32::socketCount; ++p)
            rack.signal[p].update(monitor.socketPeak(p));
        osc.sendMeters(rack.meters, level, mixer, rack.consoleSetup(), rack.displayStrip);
        osc.sendChanges(mixer, rack.consoleSetup());
    }
    ~App() {
        if (midiInput)
            MIDIPortDispose(midiInput);
        if (midiOutput)
            MIDIPortDispose(midiOutput);
        if (midiClient)
            MIDIClientDispose(midiClient);
    }
};
} // namespace
@class X32Controller;
@interface X32View : NSView {
    x32::EncoderScroll encoderScroll;
}
@property(weak) X32Controller *controller;
@end
@interface X32Controller : NSObject <NSApplicationDelegate, NSWindowDelegate> {
  @public
    std::unique_ptr<App> app;
}
@property NSWindow *window;
@property X32View *view;
@property NSTimer *timer;
@property CADisplayLink *displayLink API_AVAILABLE(macos(14.0));
@property BOOL framePending;
- (void)changed;
- (void)connections:(id)sender;
- (void)tick:(id)sender;
- (void)refreshFrame:(id)sender;
- (void)fitRackWindow;
- (void)cycle:(id)sender;
@end
@implementation X32View
- (BOOL)isFlipped {
    return YES;
}
- (BOOL)acceptsFirstResponder {
    return YES;
}
- (void)updateSurface {
    CGFloat scale = self.window.backingScaleFactor;
    self.controller->app->surface = {int(self.bounds.size.width * scale),
                                     int(self.bounds.size.height * scale), int(std::lround(96 * scale))};
}
- (void)viewDidChangeBackingProperties {
    [super viewDidChangeBackingProperties];
    self.needsDisplay = YES;
}
- (void)viewWillStartLiveResize {
    [super viewWillStartLiveResize];
    self.controller->app->rack.resizing = true;
}
- (void)viewDidEndLiveResize {
    [super viewDidEndLiveResize];
    self.controller->app->rack.resizing = false;
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    [self updateSurface];
    auto &a = *self.controller->app;
    auto context = NSGraphicsContext.currentContext.CGContext;
    CGContextSaveGState(context);
    auto scale = self.window.backingScaleFactor;
    CGContextScaleCTM(context, 1 / scale, 1 / scale);
    a.rack.paint(&a.surface, a.mixer, a.monitor.physical.setup.cables, context);
    CGContextRestoreGState(context);
}
- (BOOL)point:(NSEvent *)event x:(int &)x y:(int &)y {
    [self updateSurface];
    auto p = [self convertPoint:event.locationInWindow fromView:nil];
    auto scale = self.window.backingScaleFactor;
    auto &a = *self.controller->app;
    return a.rack.point(&a.surface, {int(p.x * scale), int(p.y * scale)}, x, y);
}
- (void)mouseDown:(NSEvent *)event {
    int x, y;
    [self.window makeFirstResponder:self];
    if ([self point:event x:x y:y]) {
        auto &a = *self.controller->app;
        a.rack.press(x, y, a.mixer);
        [self.controller changed];
    }
}
- (void)mouseDragged:(NSEvent *)event {
    int x, y;
    if ([self point:event x:x y:y]) {
        auto &a = *self.controller->app;
        a.rack.move(x, y, a.mixer);
        [self.controller changed];
    }
}
- (void)mouseUp:(NSEvent *)event {
    int x, y;
    auto &a = *self.controller->app;
    if ([self point:event x:x y:y]) {
        bool zoomed = a.rack.zoomedToBody();
        auto action = a.rack.release(x, y, a.mixer);
        if (zoomed != a.rack.zoomedToBody())
            [self.controller fitRackWindow];
        if (action.saveBeforeShutdown)
            a.save(self.window, true);
        if (action.unplugInput >= 0) {
            try {
                a.unplugSocket(action.unplugInput);
            } catch (const std::exception &e) {
                nativeError(e);
            }
        }
        if (action.openSocket == rackart::ethernetPort)
            a.rack.setEthernetCable(true);
        else if (action.openSocket == x32::cardIn)
            a.rack.usbCable = true;
        else if (action.openSocket >= 0)
            [self.controller connections:@(action.openSocket)];
    } else
        a.rack.cancel(a.mixer);
    [self.controller changed];
}
- (void)scrollWheel:(NSEvent *)event {
    int x, y;
    if ([self point:event x:x y:y]) {
        auto &a = *self.controller->app;
        int steps = encoderScroll.steps(a.rack.rotaryAt(x, y), event.scrollingDeltaY,
                                       event.hasPreciseScrollingDeltas, event.timestamp,
                                       (event.phase & NSEventPhaseBegan) != 0,
                                       event.momentumPhase != NSEventPhaseNone,
                                       event.isDirectionInvertedFromDevice);
        if (steps) {
            a.rack.turn(x, y, steps, a.mixer);
            [self.controller changed];
        }
        if (event.phase & (NSEventPhaseEnded | NSEventPhaseCancelled))
            encoderScroll.reset();
    } else
        encoderScroll.reset();
}
- (void)rightMouseDown:(NSEvent *)event {
    int x, y;
    if (![self point:event x:x y:y])
        return;
    auto &a = *self.controller->app;
    try {
        int port = a.rack.socketAt(x, y);
        if (a.rack.usbDriveAt(x, y)) {
            a.stopPlayback();
            a.finishRecording();
            a.rack.mountUsb({});
        } else if (port == rackart::ethernetPort)
            a.rack.setEthernetCable(false);
        else if (port == x32::cardIn && a.rack.usbCable)
            a.rack.usbCable = false;
        else if (port >= 0)
            a.unplugSocket(port);
        [self.controller changed];
    } catch (const std::exception &e) {
        nativeError(e);
    }
}
- (void)keyDown:(NSEvent *)event {
    if (event.isARepeat)
        return;
    auto &a = *self.controller->app;
    switch (event.keyCode) {
    case 99:
        [self.controller cycle:nil];
        break;
    case 118:
        [self.controller connections:nil];
        break;
    case 100:
        a.rack.talkShortcut(true, a.mixer);
        [self.controller changed];
        break;
    case 103:
        [self.window toggleFullScreen:nil];
        break;
    case 53:
        a.rack.cancel(a.mixer);
        if (a.rack.ready())
            a.rack.home();
        [self.controller changed];
        break;
    default:
        [super keyDown:event];
    }
}
- (void)keyUp:(NSEvent *)event {
    if (event.keyCode == 100) {
        auto &a = *self.controller->app;
        a.rack.talkShortcut(false, a.mixer);
        [self.controller changed];
    } else
        [super keyUp:event];
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *area in self.trackingAreas)
        [self removeTrackingArea:area];
    [self addTrackingArea:[[NSTrackingArea alloc]
                              initWithRect:self.bounds
                                   options:NSTrackingMouseMoved | NSTrackingActiveInKeyWindow |
                                           NSTrackingInVisibleRect
                                     owner:self
                                  userInfo:nil]];
}
- (void)mouseMoved:(NSEvent *)event {
    int x, y;
    if ([self point:event x:x y:y]) {
        auto &a = *self.controller->app;
        self.toolTip = nativeText(a.rack.tooltip(x, y, a.mixer));
    }
}
@end
@implementation X32Controller
- (void)changed {
    try {
        auto &a = *app;
        a.usb();
        a.sceneFile();
        a.sync();
        self.view.needsDisplay = YES;
    } catch (const std::exception &e) {
        [self failed:e];
    }
}
- (void)failed:(const std::exception &)error {
    app->audioFailed = true;
    try {
        app->stop();
    } catch (const std::exception &e) {
        nativeError(e);
    }
    nativeError(error);
}
- (void)connections:(id)sender {
    if (app->editing)
        return;
    try {
        app->editing = true;
        int port = [sender isKindOfClass:NSNumber.class]
                       ? [sender intValue]
                       : inputPortForSource(app->mixer.input(app->rack.displayStrip));
        auto edit = ^{
          try {
              editConnections(&self->app->surface, self->app->monitor.physical, port, self->app->files,
                              self->app->inputs, [&] { self->app->stop(); });
              self->app->editing = false;
              self->app->audioFailed = false;
              [self changed];
          } catch (const std::exception &e) {
              self->app->editing = false;
              [self failed:e];
          }
        };
        if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] ==
            AVAuthorizationStatusNotDetermined)
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                     completionHandler:^(BOOL granted) {
                                       (void)granted;
                                       dispatch_async(dispatch_get_main_queue(), edit);
                                     }];
        else
            edit();
    } catch (const std::exception &e) {
        app->editing = false;
        [self failed:e];
    }
}
- (void)fitRackWindow {
    auto &a = *app;
    NSRect frame = self.window.frame;
    if (!a.rack.zoomedToBody()) {
        if (!(self.window.styleMask & NSWindowStyleMaskFullScreen) && !self.window.zoomed &&
            NSEqualRects(frame, a.afterZoom) && !NSIsEmptyRect(a.beforeZoom))
            [self.window setFrame:a.beforeZoom display:YES];
        a.afterZoom = NSZeroRect;
        return;
    }
    if ((self.window.styleMask & NSWindowStyleMaskFullScreen) || self.window.zoomed)
        return;
    NSRect work = self.window.screen.visibleFrame;
    NSRect content = [self.window contentRectForFrameRect:frame];
    CGFloat borderW = frame.size.width - content.size.width,
            borderH = frame.size.height - content.size.height;
    CGFloat width = std::min(content.size.width, work.size.width - borderW),
            height = work.size.height - borderH;
    CGFloat scale = std::min(width / rackart::layoutWidth(a.rack.mode, true),
                             height / rackart::layoutHeight(a.rack.mode));
    CGFloat w = rackart::layoutWidth(a.rack.mode, true) * scale + borderW,
            h = rackart::layoutHeight(a.rack.mode) * scale + borderH;
    NSRect next = NSMakeRect(std::clamp(CGRectGetMidX(frame) - w / 2, work.origin.x, NSMaxX(work) - w),
                             std::clamp(NSMaxY(frame) - h, work.origin.y, NSMaxY(work) - h), w, h);
    if (!NSEqualRects(frame, a.afterZoom))
        a.beforeZoom = frame;
    [self.window setFrame:next display:YES];
    a.afterZoom = next;
}
- (void)cycle:(id)sender {
    (void)sender;
    app->rack.leaveCenter();
    app->rack.mode = rackart::nextPanelMode(app->rack.mode);
    if (app->rack.zoomedToBody())
        [self fitRackWindow];
    [self changed];
}
- (void)cables:(NSMenuItem *)sender {
    app->rack.showAudioCables = !app->rack.showAudioCables;
    sender.state = app->rack.showAudioCables ? NSControlStateValueOn : NSControlStateValueOff;
    [self changed];
}
- (void)fullscreen:(id)sender {
    [self.window toggleFullScreen:sender];
}
- (void)lcdFirmware:(NSMenuItem *)sender {
    app->rack.setLcdProfile(static_cast<lcd::Profile>(sender.tag), app->mixer);
    for (NSMenuItem *entry in sender.menu.itemArray)
        entry.state = entry == sender ? NSControlStateValueOn : NSControlStateValueOff;
    self.view.needsDisplay = YES;
}
- (void)driver:(id)sender {
    (void)sender;
    auto alert = [NSAlert new];
    alert.messageText = @"Virtual X-USB";
    alert.informativeText =
        @"Save your work and close your DAW and X32 Rack before installing the included package. "
        @"The installer restarts CoreAudio, briefly interrupting audio in all apps. "
        @"Reopen X32 Rack and your DAW, select X-USB (Virtual) and connect the rear USB cable on the console.\n\n"
        @"If an older driver is still loaded, close audio apps and run sudo killall -9 coreaudiod "
        @"in Terminal, then reopen the apps. Restarting macOS is a fallback.";
    [alert runModal];
}
- (void)tick:(id)sender {
    (void)sender;
    try {
        app->tick();
        [self midi];
        if (GetTickCount64() >= app->nextSave) {
            app->nextSave = GetTickCount64() + 1000;
            app->save(self.window, false);
        }
        self.framePending = YES;
        if (@available(macOS 14.0, *)) {
            if (self.displayLink) return;
        }
        [self refreshFrame:sender];
    } catch (const std::exception &e) {
        [self failed:e];
    }
}
- (void)refreshFrame:(id)sender {
    (void)sender;
    if (!app || !(self.window.occlusionState & NSWindowOcclusionStateVisible))
        return;
    const bool animated = app->rack.animateControls(GetTickCount64());
    if (animated || self.framePending) {
        self.framePending = NO;
        self.view.needsDisplay = YES;
    }
}
- (void)midi {
    auto &a = *app;
    bool enabled = a.rack.ready() && (a.rack.view().setup.midiOptions & 1);
    bool receive = enabled && (a.rack.view().setup.midiOptions & 16);
    auto source = receive && MIDIGetNumberOfSources() ? MIDIGetSource(0) : 0;
    if (source != a.midiSource) {
        if (a.midiSource)
            MIDIPortDisconnectSource(a.midiInput, a.midiSource);
        a.midiSource = source;
        a.midiStatus = 0;
        a.midiUsed = 0;
        if (source)
            MIDIPortConnectSource(a.midiInput, source, nullptr);
    }
    auto messages = a.rack.takeSceneMidi();
    if (!enabled || !MIDIGetNumberOfDestinations())
        return;
    for (auto m : messages)
        if (m) {
            Byte bytes[3] = {Byte(m), Byte(m >> 8), Byte(m >> 16)};
            Byte storage[128]{};
            auto list = reinterpret_cast<MIDIPacketList *>(storage);
            auto packet = MIDIPacketListInit(list);
            MIDIPacketListAdd(list, sizeof(storage), packet, 0, (bytes[0] & 0xf0) == 0xc0 ? 2 : 3, bytes);
            MIDISend(a.midiOutput, MIDIGetDestination(0), list);
        }
}
- (void)receiveMidi:(NSData *)data {
    if (!app)
        return;
    auto &a = *app;
    if (!a.rack.ready() || !(a.rack.view().setup.midiOptions & 1) || !(a.rack.view().setup.midiOptions & 16))
        return;
    auto bytes = static_cast<const Byte *>(data.bytes);
    for (NSUInteger i = 0; i < data.length; ++i) {
        Byte b = bytes[i];
        if (b >= 0xf8)
            continue;
        if (b & 0x80) {
            a.midiStatus = b < 0xf0 ? b : 0;
            a.midiUsed = 0;
            continue;
        }
        if (!a.midiStatus)
            continue;
        a.midiBytes[a.midiUsed++] = b;
        int needed = (a.midiStatus & 0xf0) == 0xc0 || (a.midiStatus & 0xf0) == 0xd0 ? 1 : 2;
        if (a.midiUsed == needed) {
            unsigned m = a.midiStatus | (unsigned(a.midiBytes[0]) << 8) |
                         (needed == 2 ? unsigned(a.midiBytes[1]) << 16 : 0);
            a.midiUsed = 0;
            a.rack.receiveSceneMidi(m, a.mixer);
        }
    }
    [self changed];
}
- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    try {
        app = std::make_unique<App>();
        app->load();
        auto saved = app->loadSettings();
        if (!app->rack.load())
            throw std::runtime_error("Could not load panel graphics.");
        auto screen = NSScreen.mainScreen.visibleFrame;
        CGFloat width = std::min<CGFloat>(1600, screen.size.width - 48);
        NSRect frame = NSMakeRect(0, 0, width, width * rackart::heightMm / rackart::widthMm);
        self.window =
            [[NSWindow alloc] initWithContentRect:frame
                                        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                  NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                          backing:NSBackingStoreBuffered
                                            defer:NO];
        self.window.title = @"X32 RACK";
        self.window.delegate = self;
        self.window.minSize = NSMakeSize(640, 220);
        [self.window center];
        if (saved.windowRect[2] > saved.windowRect[0] && saved.windowRect[3] > saved.windowRect[1]) {
            NSRect old = NSMakeRect(saved.windowRect[0], saved.windowRect[1],
                                    saved.windowRect[2] - saved.windowRect[0],
                                    saved.windowRect[3] - saved.windowRect[1]);
            for (NSScreen *display in NSScreen.screens)
                if (NSIntersectsRect(old, display.visibleFrame)) {
                    [self.window setFrame:old display:NO];
                    break;
                }
        }
        self.view = [[X32View alloc] initWithFrame:frame];
        self.view.controller = self;
        self.view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        self.window.contentView = self.view;
        [self.window makeFirstResponder:self.view];
        [self.window makeKeyAndOrderFront:nil];
        [self.view updateSurface];
        app->rack.prepareCenterPlate(&app->surface);
        [NSApp activateIgnoringOtherApps:YES];
        NSMenu *menu = [NSMenu new];
        auto application = [NSMenuItem new];
        [menu addItem:application];
        application.submenu = [NSMenu new];
        [application.submenu addItemWithTitle:@"Quit X32 Rack"
                                       action:@selector(terminate:)
                                keyEquivalent:@"q"];
        auto emulator = [NSMenuItem new];
        emulator.title = @"Emulator";
        emulator.submenu = [NSMenu new];
        [menu addItem:emulator];
        for (NSArray<NSString *> *item : @[
                 @[ @"Cycle Panel Views", NSStringFromSelector(@selector(cycle:)) ],
                 @[ @"Connections and Input WAVs…", NSStringFromSelector(@selector(connections:)) ],
                 @[ @"More cables", NSStringFromSelector(@selector(cables:)) ],
                 @[ @"X-USB Driver…", NSStringFromSelector(@selector(driver:)) ],
                 @[ @"Full Screen", NSStringFromSelector(@selector(fullscreen:)) ]
             ]) {
            auto entry = [emulator.submenu addItemWithTitle:item[0]
                                                     action:NSSelectorFromString(item[1])
                                              keyEquivalent:@""];
            entry.target = self;
            if ([item[0] isEqualToString:@"More cables"])
                entry.state = app->rack.showAudioCables ? NSControlStateValueOn : NSControlStateValueOff;
        }
        auto firmware = [emulator.submenu addItemWithTitle:@"LCD Firmware" action:nullptr keyEquivalent:@""];
        firmware.submenu = [NSMenu new];
        for (auto profile : {lcd::Profile::classic, lcd::Profile::v4_13}) {
            auto entry = [firmware.submenu addItemWithTitle:(profile == lcd::Profile::classic ? @"Classic" : @"4.13 (Preview)")
                                                    action:@selector(lcdFirmware:) keyEquivalent:@""];
            entry.target = self;
            entry.tag = static_cast<NSInteger>(profile);
            entry.state = app->rack.view().profile == profile ? NSControlStateValueOn : NSControlStateValueOff;
        }
        NSApp.mainMenu = menu;
        MIDIClientCreate(CFSTR("X32 Rack"), nullptr, nullptr, &app->midiClient);
        MIDIOutputPortCreate(app->midiClient, CFSTR("Scene Output"), &app->midiOutput);
        __weak X32Controller *weakSelf = self;
        MIDIInputPortCreateWithBlock(
            app->midiClient, CFSTR("Scene Input"), &app->midiInput, ^(const MIDIPacketList *list, void *) {
              auto packet = &list->packet[0];
              for (UInt32 i = 0; i < list->numPackets; ++i) {
                  NSData *bytes = [NSData dataWithBytes:packet->data length:packet->length];
                  dispatch_async(dispatch_get_main_queue(), ^{
                    [weakSelf receiveMidi:bytes];
                  });
                  packet = MIDIPacketNext(packet);
              }
            });
        app->rack.beginBoot();
        self.timer = [NSTimer timerWithTimeInterval:1. / 60
                                             target:self
                                           selector:@selector(tick:)
                                           userInfo:nil
                                            repeats:YES];
        [[NSRunLoop mainRunLoop] addTimer:self.timer forMode:NSRunLoopCommonModes];
        if (@available(macOS 14.0, *)) {
            self.displayLink = [self.view displayLinkWithTarget:self selector:@selector(refreshFrame:)];
            [self.displayLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        }
        if (saved.fullscreen)
            [self.window toggleFullScreen:nil];
    } catch (const std::exception &e) {
        nativeError(e);
        [NSApp terminate:nil];
    }
}
- (void)windowDidEnterFullScreen:(NSNotification *)notification {
    (void)notification;
    [self.view updateSurface];
    app->rack.prepareCenterPlate(&app->surface);
}
- (void)windowDidResignKey:(NSNotification *)notification {
    (void)notification;
    if (app) {
        app->rack.cancel(app->mixer);
        app->rack.talkShortcut(false, app->mixer);
        [self changed];
    }
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
    (void)sender;
    [self.timer invalidate];
    if (@available(macOS 14.0, *)) [self.displayLink invalidate];
    if (app) {
        try {
            app->stop();
            app->save(self.window, true);
        } catch (const std::exception &e) {
            nativeError(e);
        }
        app.reset();
    }
    return NSTerminateNow;
}
@end
int main(int argc, const char *argv[]) {
    @autoreleasepool {
        (void)argc;
        (void)argv;
        auto application = [NSApplication sharedApplication];
        [application setActivationPolicy:NSApplicationActivationPolicyRegular];
        X32Controller *__attribute__((objc_precise_lifetime)) controller = [X32Controller new];
        application.delegate = controller;
        [application run];
        return 0;
    }
}
