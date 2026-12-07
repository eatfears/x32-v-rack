#include "audio/xusb_card.h"
#include "audio/monitor.h"
#include "media/usb_recorder.h"
#include "remote/osc.h"
#include "ui/input_files.h"
#include "ui/rack.h"
#import <Cocoa/Cocoa.h>
#include <CoreAudio/AudioServerPlugIn.h>
#import <ImageIO/ImageIO.h>
#include <dlfcn.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <thread>
#include <sys/wait.h>

namespace {
void check(bool value, const char *why) {
    if (!value)
        throw std::runtime_error(why);
}
struct Fixture {
    std::filesystem::path folder =
        std::filesystem::temp_directory_path() / ("x32-macos-" + std::to_string(getpid()));
    Fixture() { std::filesystem::create_directories(folder); }
    ~Fixture() {
        std::error_code ec;
        std::filesystem::remove_all(folder, ec);
    }
};
void click(Rack &rack, int id, x32::Mixer &mixer) {
    const auto &c = rackart::controls[id];
    rack.press(c.x, c.y, mixer);
    rack.release(c.x, c.y, mixer);
}
void image(Gdiplus::Bitmap &bitmap, const std::filesystem::path &path) {
    auto url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
    auto dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
    check(dest, "PNG writer");
    auto im = bitmap.image();
    CGImageDestinationAddImage(dest, im, nullptr);
    check(CGImageDestinationFinalize(dest), "PNG saved");
    CGImageRelease(im);
    CFRelease(dest);
}
void panel() {
    auto rack = std::make_unique<Rack>();
    auto mixer = std::make_unique<x32::Mixer>();
    x32::Connections connections;
    check(rack->load(), "bundled panel resources");
    rack->audioBuffers = {L"Main: internal audio thread", L"X-USB: idle", L"X-USB: RESYNC 3",
                          L"X-USB: UPDATE USB DRIVER"};
    NativeSurface surface{1600, 440};
    Gdiplus::Bitmap bitmap(surface.width, surface.height, Gdiplus::PixelFormat32bppPARGB);
    for (auto mode : {rackart::PanelMode::front, rackart::PanelMode::rear, rackart::PanelMode::both}) {
        rack->mode = mode;
        surface.height = mode == rackart::PanelMode::both ? 900 : 440;
        Gdiplus::Bitmap target(surface.width, surface.height, 0);
        rack->paint(&surface, *mixer, connections, target.context);
        auto data = static_cast<uint32_t *>(CGBitmapContextGetData(target.context));
        unsigned colored = 0;
        for (int y = 0; y < surface.height; ++y)
            for (int x = 0; x < surface.width; ++x)
                if ((data[y * surface.width + x] & 0xffffff) != 0x19191a)
                    ++colored;
        check(colored > unsigned(surface.width * surface.height / 3), "panel must render visible hardware");
        image(target, std::filesystem::temp_directory_path() /
                          ("x32-macos-panel-" + std::to_string(int(mode)) + ".png"));
    }
    rack->mode = rackart::PanelMode::front;
    surface.height = 440;
    for (int scale : {1, 2}) for (auto mode : {rackart::PanelMode::front, rackart::PanelMode::both}) {
        rack->mode = mode;
        surface = {1600 * scale, (mode == rackart::PanelMode::both ? 900 : 440) * scale, 96 * scale};
        auto displayPoint = [&] {
            int x = 0, y = 0;
            check(rack->point(&surface, {750 * scale, 180 * scale}, x, y), "animated panel hit test");
            return std::pair<int, int>{x, y};
        };
        auto toggle = [&] {
            check(rack->press(750, 180, *mixer), "LCD zoom press");
            rack->release(750, 180, *mixer);
        };
        const auto initial = displayPoint();
        toggle();
        check(rack->zoomedToCenter() && displayPoint() == initial, "zoom starts without a jump");
        const auto start = GetTickCount64();
        check(rack->animateControls(start + 150), "zoom advances");
        const auto middle = displayPoint();
        check(middle != initial, "zoom updates hit coordinates during transition");
        Gdiplus::Bitmap target(surface.width, surface.height, 0);
        rack->paint(&surface, *mixer, connections, target.context);
        rack->animateControls(start + 1000);
        const auto focused = displayPoint();
        check(focused != middle, "zoom reaches focused geometry");
        rack->paint(&surface, *mixer, connections, target.context);
        toggle();
        check(!rack->zoomedToCenter() && displayPoint() == focused, "restore starts without a jump");
        rack->animateControls(GetTickCount64() + 150);
        check(displayPoint() != focused && displayPoint() != initial, "restore has intermediate geometry");
        rack->paint(&surface, *mixer, connections, target.context);
        rack->animateControls(GetTickCount64() + 1000);
        check(displayPoint() == initial, "restore returns original geometry");
    }
    rack->mode = rackart::PanelMode::front;
    surface = {1600, 440, 96};
    for (int page = 0; page <= rackart::usbKey; ++page) {
        click(*rack, page, *mixer);
        rack->paint(&surface, *mixer, connections, bitmap.context);
    }
    auto muteImage = [&] {
        rack->animateControls(GetTickCount64() + 1000);
        rack->paint(&surface, *mixer, connections, bitmap.context);
        const auto data = static_cast<const uint32_t *>(CGBitmapContextGetData(bitmap.context));
        const auto& c = rackart::controls[rackart::muteKey];
        uint64_t hash = 14695981039346656037ull;
        for (int y = c.y - 30; y < c.y + 30; ++y)
            for (int x = c.x - 35; x < c.x + 35; ++x)
                hash = (hash ^ data[y * surface.width + x]) * 1099511628211ull;
        return hash;
    };
    const auto unmutedImage = muteImage();
    click(*rack, rackart::muteKey, *mixer);
    check(!mixer->level(0).on, "mute button");
    const auto mutedImage = muteImage();
    check(mutedImage != unmutedImage, "cached mute key updates its illumination");
    const auto brightness = rack->consoleSetup().display[0];
    rack->consoleSetup().display[0] = 20;
    check(muteImage() != mutedImage, "cached key updates its brightness");
    rack->consoleSetup().display[0] = brightness;
    click(*rack, rackart::muteKey, *mixer);
    check(mixer->level(0).on, "unmute button");
    check(muteImage() == unmutedImage, "cached key returns to its original image");
    auto select = rackart::controls[rackart::channelSelect];
    rack->turn(select.x, select.y, 1, *mixer);
    click(*rack, rackart::channelSelect, *mixer);
    check(rack->displayStrip == 1, "channel selector turn and confirm");
    click(*rack, rackart::powerSwitch, *mixer);
    check(!rack->ready() && !rack->poweredOn(), "power off");
    click(*rack, rackart::powerSwitch, *mixer);
    check(!rack->ready() && rack->poweredOn(), "boot on");
    rack->advancePower(GetTickCount64() + 2000);
    check(rack->ready(), "boot completes");
    Settings state;
    state.mixer = *mixer;
    state.usbRoot = "/tmp/USB";
    state.ethernetCable = true;
    state.view = rack->view();
    check(decodeSettings(encodeSettings(state)).usbRoot == state.usbRoot, "settings round trip");
    check(decodeSettings(encodeSettings(state)).ethernetCable, "Ethernet cable settings round trip");
    for (auto mode : {rackart::PanelMode::rear, rackart::PanelMode::both}) {
        rack->mode = mode;
        auto jack = rackart::jack(rackart::ethernetPort);
        int y = jack.y + (mode == rackart::PanelMode::both ? rackart::rearPanelY : 0);
        check(rack->socketAt(jack.x, y) == rackart::ethernetPort, "Ethernet right-click target");
        rack->press(jack.x, y, *mixer);
        check(rack->release(jack.x, y, *mixer).openSocket == rackart::ethernetPort,
              "Ethernet left-click target");
    }
}
void renderBenchmark() {
    using Clock = std::chrono::steady_clock;
    for (int scale : {1, 2}) {
        for (auto mode : {rackart::PanelMode::front, rackart::PanelMode::both}) {
            auto rack = std::make_unique<Rack>();
            auto mixer = std::make_unique<x32::Mixer>();
            x32::Connections connections;
            check(rack->load(), "benchmark resources");
            rack->mode = mode;
            NativeSurface surface{1600 * scale, (mode == rackart::PanelMode::both ? 900 : 440) * scale,
                                  96 * scale};
            Gdiplus::Bitmap target(surface.width, surface.height, 0);
            rack->paint(&surface, *mixer, connections, target.context);
            for (bool zoom : {false, true}) {
                if (zoom) {
                    rack->press(750, 180, *mixer);
                    rack->release(750, 180, *mixer);
                }
                const auto animationStart = GetTickCount64();
                std::vector<double> times;
                for (int frame = 0; frame < 60; ++frame) {
                    if (zoom) rack->animateControls(animationStart + frame * 5);
                    const auto start = Clock::now();
                    rack->paint(&surface, *mixer, connections, target.context);
                    CGContextFlush(target.context);
                    times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
                }
                double total = 0;
                for (double t : times) total += t;
                std::sort(times.begin(), times.end());
                std::cout << surface.width << 'x' << surface.height << (zoom ? " zoom" : " idle")
                          << ": mean=" << total / times.size() << " ms, p95=" << times[56]
                          << " ms, max=" << times.back() << " ms\n";
            }
        }
    }
}
void recorder() {
    Fixture fixture;
    float l[] = {0, .25f, -.5f, 1.f}, r[] = {-.25f, .5f, -1.f, 0};
    std::filesystem::path first;
    {
        UsbRecorder recorder(fixture.folder, 48000);
        first = recorder.path;
        recorder.append(l, r, 4);
        recorder.flush();
        recorder.finish();
    }
    auto clip = x32::readWav(first);
    check(clip.size() == 4, "recorded frame count");
    check(std::abs(clip[1] - .25f) < .0001f, "recorded PCM value");
    auto right = x32::readWav(first, 1);
    check(std::abs(right[2] + 1.f) < .0001f, "recorded stereo right");
    {
        UsbRecorder next(fixture.folder, 48000);
        check(next.path != first, "exclusive recording filenames");
        next.finish();
    }
    UsbPlayer player(first, 48000);
    x32::Plane left{}, rightPlane{};
    player.read(left, rightPlane, 4);
    check(std::abs(left[2] + .5f) < .0001f && std::abs(rightPlane[1] - .5f) < .0001f, "USB playback PCM");
}
std::string oscString(std::string text) {
    text.push_back(0);
    while (text.size() % 4)
        text.push_back(0);
    return text;
}
void osc() {
    auto rack = std::make_unique<Rack>();
    auto mixer = std::make_unique<x32::Mixer>();
    Osc osc;
    auto syncCable = [&](unsigned short port) {
        osc.syncCable(nullptr, 0, *rack, GetTickCount64(), port);
    };
    syncCable(0);
    check(!osc.port(), "empty Ethernet jack has no listener");
    rack->consoleSetup().setDhcp(false);
    rack->consoleSetup().addresses[0] = {127,0,0,1};
    rack->consoleSetup().addresses[1] = {255,0,0,0};
    rack->setEthernetCable(true);
    syncCable(0);
    check(osc.port() && !osc.hasRemoteClient(GetTickCount64()), "Ethernet opens an idle listener");
    int client = socket(AF_INET, SOCK_DGRAM, 0);
    check(client >= 0, "UDP client");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(osc.port());
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    timeval timeout{1, 0};
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    auto exchange = [&](const std::string &packet) {
        check(sendto(client, packet.data(), packet.size(), 0, reinterpret_cast<sockaddr *>(&address),
                     sizeof(address)) == ssize_t(packet.size()),
              "OSC send");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        osc.poll(*mixer, rack->consoleSetup());
        char reply[4096]{};
        auto n = recv(client, reply, sizeof(reply), 0);
        check(n > 0, "OSC reply");
        return std::string(reply, n);
    };
    auto packet = oscString("/ch/01/mix/on") + oscString(",i") + std::string("\0\0\0\0", 4);
    exchange(packet);
    check(!mixer->level(0).on, "OSC changes mixer");
    auto info = exchange(oscString("/xinfo"));
    check(info.find("127.0.0.1") != std::string::npos, "OSC reports configured address");
    auto word=[](int value) {
        auto net=htonl(value);
        return std::string(reinterpret_cast<const char*>(&net),4);
    };
    exchange(oscString("/save")+oscString(",sissi")+oscString("scene")+word(0)+
             oscString("Dark Illusion")+oscString("Sound check")+word(0));
    check(rack->scenes().slots[0].name=="Dark Illusion" &&
          rack->scenes().slots[0].notes=="Sound check", "Edit scene save retains name and notes");
    exchange(oscString("/load")+oscString(",siii")+oscString("scene")+word(0)+word(0)+word(0));
    check(rack->scenes().current==0 && rack->scenes().slots[0].name=="Dark Illusion",
          "Edit scene recall retains name");
    const std::string namePath="/-show/showfile/scene/000/name";
    check(exchange(oscString(namePath))==oscString(namePath)+oscString(",s")+oscString("Dark Illusion"),
          "Edit reads saved scene name");
    exchange(oscString(namePath)+oscString(",s")+oscString("Renamed"));
    check(rack->scenes().slots[0].name=="Renamed" && rack->scenes().slots[0].notes=="Sound check",
          "Edit scene rename retains notes");
    auto subscribe = oscString("/xremote");
    check(sendto(client, subscribe.data(), subscribe.size(), 0, reinterpret_cast<sockaddr *>(&address),
                 sizeof(address)) == ssize_t(subscribe.size()), "OSC subscribe");
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    osc.poll(*mixer, rack->consoleSetup());
    check(osc.hasRemoteClient(GetTickCount64()) && !osc.hasRemoteClient(GetTickCount64() + 10000),
          "Ethernet activity follows subscription lifetime");
    auto port = osc.port();
    rack->setEthernetCable(false);
    syncCable(port);
    check(!osc.port() && !osc.hasRemoteClient(GetTickCount64()), "unplug releases port and subscriptions");
    Osc other;
    check(other.open(nullptr, 0, nullptr, port), "unplugged UDP port is reusable");
    rack->setEthernetCable(true);
    syncCable(port);
    check(!osc.port(), "occupied port stays unavailable");
    other.close();
    osc.syncCable(nullptr, 0, *rack, GetTickCount64() + 1000, port);
    check(osc.port() == port && !osc.hasRemoteClient(GetTickCount64()), "Ethernet retries occupied port");
    click(*rack, rackart::powerSwitch, *mixer);
    syncCable(port);
    check(!osc.port(), "power off closes Ethernet listener");
    click(*rack, rackart::powerSwitch, *mixer);
    syncCable(port);
    check(!osc.port(), "Ethernet waits for boot");
    rack->advancePower(GetTickCount64() + 2000);
    syncCable(port);
    check(osc.port() == port, "Ethernet listener resumes after boot");
    close(client);
}
AudioServerPlugInDriverRef testDriver{};
std::atomic<unsigned> deviceListChanges{}, aliveChanges{};
OSStatus properties(AudioServerPlugInHostRef, AudioObjectID object, UInt32 count,
                    const AudioObjectPropertyAddress *addresses) {
    for (UInt32 i = 0; i < count; ++i) {
        if (object == kAudioObjectPlugInObject && addresses[i].mSelector == kAudioPlugInPropertyDeviceList)
            ++deviceListChanges;
        if (object == 2 && addresses[i].mSelector == kAudioDevicePropertyDeviceIsAlive)
            ++aliveChanges;
    }
    return noErr;
}
OSStatus configuration(AudioServerPlugInHostRef, AudioObjectID device, UInt64 action, void *context) {
    return (*testDriver)->PerformDeviceConfigurationChange(testDriver, device, action, context);
}
template <class T>
T property(AudioObjectID object, AudioObjectPropertySelector selector,
           AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    T result{};
    UInt32 written = 0;
    AudioObjectPropertyAddress address{selector, scope, 0};
    check((*testDriver)
                      ->GetPropertyData(testDriver, object, 0, &address, 0, nullptr, sizeof(result), &written,
                                        &result) == noErr &&
              written == sizeof(result),
          "HAL property");
    return result;
}
void checkDeviceList() {
    for (AudioObjectPropertySelector selector :
         std::initializer_list<AudioObjectPropertySelector>{kAudioPlugInPropertyDeviceList,
                                                            kAudioObjectPropertyOwnedObjects}) {
        AudioObjectPropertyAddress address{selector, kAudioObjectPropertyScopeGlobal, 0};
        UInt32 size = 0;
        check((*testDriver)->GetPropertyDataSize(testDriver, kAudioObjectPlugInObject, 0, &address,
                                                0, nullptr, &size) == noErr &&
              size == sizeof(AudioObjectID), "HAL keeps the virtual device published");
        check(property<AudioObjectID>(kAudioObjectPlugInObject, selector) == 2, "stable HAL device ID");
    }
    AudioObjectPropertyAddress address{kAudioPlugInPropertyTranslateUIDToDevice,
                                      kAudioObjectPropertyScopeGlobal, 0};
    CFStringRef uid = CFSTR("org.x32rack.xusb.device");
    AudioObjectID result = 0;
    UInt32 written = 0;
    check((*testDriver)->GetPropertyData(testDriver, kAudioObjectPlugInObject, 0, &address,
                                        sizeof(uid), &uid, sizeof(result), &written, &result) == noErr &&
          result == 2, "HAL resolves the persistent device UID");
}
void testXusb(const std::filesystem::path &driverPath) {
    Fixture fixture;
    auto path = (fixture.folder / "audio.bus").string();
    setenv("X32_XUSB_BUS_PATH", path.c_str(), 1);
    {
        // Reproduce a file left by an incompatible intermediate build. Refuse
        // it without truncation; an old driver could still have it mapped.
        std::ofstream stale(path, std::ios::binary);
        stale.write("stale", 5);
        stale.seekp(sizeof(xusb::Shared) - 9);
        stale.put('!');
        stale.close();
        xusb::Mapping incompatible;
        check(!incompatible.open(true) && incompatible.lastError.find("Incompatible X-USB") != std::string::npos,
              "incompatible shared memory reports its ABI mismatch");
        check(std::filesystem::file_size(path) == sizeof(xusb::Shared) - 8,
              "opening an incompatible mapping never resizes it");
        std::filesystem::remove(path);
        xusb::Mapping server, client;
        check(server.open(true) && client.open(false), "a fresh wire mapping opens in both endpoints");
        server.data->rate = 48000;
        check(client.data->rate == 48000 && std::filesystem::file_size(path) == sizeof(xusb::Shared),
              "reopened mapping preserves the agreed wire layout");
        client.close();
        server.close();
        std::filesystem::remove(path);
    }
    auto handle = dlopen((driverPath / "Contents/MacOS/X32Usb").c_str(), RTLD_NOW | RTLD_LOCAL);
    check(handle, "load HAL plugin");
    auto factory = reinterpret_cast<void *(*)(CFAllocatorRef, CFUUIDRef)>(dlsym(handle, "X32UsbFactory"));
    check(factory, "HAL factory export");
    testDriver = static_cast<AudioServerPlugInDriverRef>(factory(nullptr, kAudioServerPlugInTypeUUID));
    check(testDriver, "HAL factory type");
    static AudioServerPlugInHostInterface host{};
    host.PropertiesChanged = properties;
    host.RequestDeviceConfigurationChange = configuration;
    check((*testDriver)->Initialize(testDriver, &host) == noErr, "HAL initialize");
    checkDeviceList();
    check(property<UInt32>(2, kAudioDevicePropertyDeviceIsAlive), "virtual device is alive without a console");
    check((*testDriver)->StartIO(testDriver, 2, 1) == noErr, "HAL can open before console power on");
    auto card = std::make_unique<UsbCard>();
    auto mixer = std::make_unique<x32::Mixer>();
    mixer->cardMode = 2;
    card->configure(true, *mixer);
    bool collision = false;
    try {
        UsbCard second;
        second.configure(true, *mixer);
    } catch (const std::exception &) {
        collision = true;
    }
    check(collision, "only one console owns virtual X-USB");
    bool configured = false;
    for (int i = 0; i < 30; ++i) {
        auto in = property<AudioStreamBasicDescription>(3, kAudioStreamPropertyVirtualFormat);
        auto out = property<AudioStreamBasicDescription>(4, kAudioStreamPropertyVirtualFormat);
        if (in.mChannelsPerFrame == 32 && out.mChannelsPerFrame == 8) {
            configured = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    check(configured, "HAL asymmetric 32-in / 8-out card mode");
    checkDeviceList();
    auto revisionValue = property<CFNumberRef>(2, xusb::revisionProperty);
    int revision = 0;
    check(revisionValue && CFGetTypeID(revisionValue) == CFNumberGetTypeID() &&
              CFNumberGetValue(revisionValue, kCFNumberIntType, &revision) && unsigned(revision) == xusb::driverRevision,
          "HAL exposes the loaded driver revision as a property list");
    CFRelease(revisionValue);
    check(property<AudioServerPlugInCustomPropertyInfo>(2, kAudioObjectPropertyCustomPropertyInfoList).mPropertyDataType ==
              kAudioServerPlugInCustomPropertyDataTypeCFPropertyList,
          "HAL revision type supports CoreAudio server-to-client marshalling");
    check(property<AudioServerPlugInCustomPropertyInfo>(2, kAudioObjectPropertyCustomPropertyInfoList,
              kAudioObjectPropertyScopeGlobal).mSelector == xusb::revisionProperty,
          "HAL advertises its revision property to CoreAudio clients");
    check(property<UInt32>(2, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeInput) == xusb::bridgeLatency &&
          property<UInt32>(2, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput) == 0 &&
          property<UInt32>(3, kAudioStreamPropertyLatency) == 0 &&
          property<UInt32>(4, kAudioStreamPropertyLatency) == 0,
          "HAL reports the exact timeline shift without double counting stream latency");
    check(property<UInt32>(2, kAudioDevicePropertyDeviceIsRunning), "offline HAL session survives power on");
    AudioServerPlugInIOCycleInfo cycle{};
    constexpr unsigned frames = 64;
    std::vector<float> playback(frames * 8);
    for (unsigned f = 0; f < frames; ++f)
        playback[f * 8 + 3] = .25f;
    check((*testDriver)
                  ->DoIOOperation(testDriver, 2, 4, 1, kAudioServerPlugInIOOperationWriteMix, frames, &cycle,
                                  playback.data(), nullptr) == noErr,
          "HAL playback");
    auto planes = std::make_unique<x32::CardPlanes>();
    for (unsigned preroll = 0; preroll < xusb::playbackBuffer; preroll += frames)
        check(card->receive(*planes, frames), "console primes its DAW playback buffer");
    check(card->receive(*planes, frames), "console receives card");
    check((*planes)[3][0] == .25f && (*planes)[8][0] == 0, "HAL interleaved DAW to console planes");
    (*planes)[31][7] = -.5f;
    card->send(*planes, frames);
    std::vector<float> capture(frames * 32);
    (*testDriver)->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput,
                                 frames, &cycle, capture.data(), nullptr);
    check(std::all_of(capture.begin(), capture.end(), [](float v) { return v == 0.f; }),
          "audio does not appear before its reported device latency");
    cycle.mInputTime.mSampleTime = xusb::bridgeLatency;
    check((*testDriver)
                  ->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput, frames, &cycle,
                                  capture.data(), nullptr) == noErr,
          "HAL capture");
    check(capture[7 * 32 + 31] == -.5f, "console planes to interleaved DAW");
    std::fill(capture.begin(), capture.end(), 0.f);
    (*testDriver)->DoIOOperation(testDriver, 2, 3, 2, kAudioServerPlugInIOOperationReadInput,
                                 frames, &cycle, capture.data(), nullptr);
    check(capture[7 * 32 + 31] == -.5f, "another HAL client can read the same timestamp without consuming its audio");
    // Keep producing/consuming at equal rates, with a temporary console stall.
    // Every delivered marker must retain the declared latency after recovery.
    for (unsigned i = 0; i < 96; ++i) {
        const auto sample = 10000 + i * frames;
        std::fill(playback.begin(), playback.end(), float(i + 1));
        cycle.mOutputTime.mSampleTime = sample;
        (*testDriver)->DoIOOperation(testDriver, 2, 4, 1, kAudioServerPlugInIOOperationWriteMix,
                                     frames, &cycle, playback.data(), nullptr);
        if (i < 20 || i >= 45) {
            while (card->stream().playback) {
                check(card->receive(*planes, frames), "console catches up after stall");
                card->send(*planes, frames);
            }
        }
        cycle.mInputTime.mSampleTime = sample + xusb::bridgeLatency;
        (*testDriver)->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput,
                                     frames, &cycle, capture.data(), nullptr);
        if (capture[0] != ((i < 20 || i >= 45) ? float(i + 1) : 0.f))
            std::fprintf(stderr, "HAL recovery block=%u value=%g expected=%g\n", i, capture[0],
                         (i < 20 || i >= 45) ? float(i + 1) : 0.f);
        check(capture[0] == ((i < 20 || i >= 45) ? float(i + 1) : 0.f),
              "underflow is silence; recovered audio keeps its timestamp, not FIFO backlog");
    }
    check(card->stream().playback == 0 && card->stream().record == 0,
          "equal-rate queues are empty after a stall without restarting the device");
    double sample;
    UInt64 time, seed;
    check((*testDriver)->GetZeroTimeStamp(testDriver, 2, 1, &sample, &time, &seed) == noErr && time > 0 &&
              seed > 0,
          "HAL clock");
    check(card->stream().hostFrames == frames, "HAL buffer diagnostics");
    check((*testDriver)->StopIO(testDriver, 2, 1) == noErr, "HAL stop");
    check(!card->stream().rate, "HAL stop clears streaming");
    check((*testDriver)->StartIO(testDriver, 2, 1) == noErr, "HAL reopens with a fresh timeline");
    card->send(*planes, frames);
    check(card->stream().record == 0, "an in-flight block from the previous stream cannot enter the new timeline");
    check((*testDriver)->GetZeroTimeStamp(testDriver, 2, 1, &sample, &time, &seed) == noErr,
          "HAL clock before console power cycle");
    const auto previousSeed = seed;
    const auto previousTime = time;
    // Unplug while the DAW is running, then deliver a late callback.
    card->disconnect();
    checkDeviceList();
    check(property<UInt32>(2, kAudioDevicePropertyDeviceIsAlive) &&
          property<UInt32>(2, kAudioDevicePropertyDeviceIsRunning), "console power off preserves the HAL session");
    std::fill(capture.begin(), capture.end(), 1);
    (*testDriver)
        ->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput, frames, &cycle,
                        capture.data(), nullptr);
    check(std::all_of(capture.begin(), capture.end(), [](float v) { return v == 0; }),
          "disconnected device is silent");
    card->configure(true, *mixer);
    checkDeviceList();
    (*testDriver)->DoIOOperation(testDriver, 2, 4, 1, kAudioServerPlugInIOOperationWriteMix,
                                 frames, &cycle, playback.data(), nullptr);
    check(card->stream().rate, "reconnected console resumes without another StartIO");
    check((*testDriver)->GetZeroTimeStamp(testDriver, 2, 1, &sample, &time, &seed) == noErr &&
          seed == previousSeed && time >= previousTime, "console power cycle preserves the HAL clock");
    for (unsigned preroll = 0; preroll < xusb::playbackBuffer; preroll += frames)
        check(card->receive(*planes, frames), "reconnected console primes playback");
    check(card->receive(*planes, frames) && (*planes)[0][0] == playback[0],
          "existing HAL session delivers playback after power cycle");
    card->send(*planes, frames);
    cycle.mInputTime.mSampleTime = cycle.mOutputTime.mSampleTime + xusb::bridgeLatency;
    (*testDriver)->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput,
                                 frames, &cycle, capture.data(), nullptr);
    check(capture[0] == playback[0], "existing HAL session captures after power cycle");
    check((*testDriver)->StopIO(testDriver, 2, 1) == noErr, "HAL stops reconnected session");
    (*testDriver)->DoIOOperation(testDriver, 2, 4, 1, kAudioServerPlugInIOOperationWriteMix,
                                 frames, &cycle, playback.data(), nullptr);
    check(!card->stream().rate, "callbacks after StopIO cannot restart the console stream");
    for (int mode = 0; mode < int(std::size(x32::Mixer::usbChannels)); ++mode) {
        mixer->cardMode = mode;
        mixer->rateIndex = mode % 2;
        card->configure(true, *mixer);
        bool correct = false;
        for (int i = 0; i < 30; ++i) {
            auto in = property<AudioStreamBasicDescription>(3, kAudioStreamPropertyVirtualFormat);
            auto out = property<AudioStreamBasicDescription>(4, kAudioStreamPropertyVirtualFormat);
            const auto &count = x32::Mixer::usbChannels[mode];
            if (in.mChannelsPerFrame == count[0] && out.mChannelsPerFrame == count[1] &&
                in.mSampleRate == mixer->rate() && out.mSampleRate == mixer->rate()) {
                correct = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        check(correct, "HAL follows every card mode and both sample rates");
    }
    card->disconnect();
    // Once started, USB processing must continue without any UI fill/tick calls.
    mixer->cardMode = 0;
    mixer->rateIndex = 0;
    for (int i = 0; i < 4; ++i) mixer->digital[i] = x32::Bank(int(x32::Bank::card1) + i);
    auto monitor = std::make_unique<Monitor>();
    auto inputs = std::make_unique<x32::Inputs>();
    inputs->local[8].assign(64, .375f);
    mixer->digital[1] = x32::Bank::local9;
    monitor->physical.card.configure(true, *mixer);
    for (int i = 0; i < 30 && property<AudioStreamBasicDescription>(4, kAudioStreamPropertyVirtualFormat).mChannelsPerFrame != 32; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    check((*testDriver)->StartIO(testDriver, 2, 1) == noErr, "HAL restart for USB worker");
    monitor->start(*mixer, *inputs, 0, x32::RtaView{});
    monitor->fill(*mixer, *inputs, 0, x32::RtaView{});
    check(monitor->physical.active() && !monitor->physical.hardwareActive(), "USB worker owns audio processing");
    playback.assign(frames * 32, .125f);
    cycle.mOutputTime.mSampleTime = 50000;
    (*testDriver)->DoIOOperation(testDriver, 2, 4, 1, kAudioServerPlugInIOOperationWriteMix,
                                 frames, &cycle, playback.data(), nullptr);
    xusb::Mapping observed;
    check(observed.open(false), "observe worker capture timeline");
    auto captureReady = [&](std::int64_t end) {
        xusb::Lock lock(observed.mutex);
        return observed.data->record.end >= end;
    };
    for (int i = 0; i < 100 && !captureReady(50000 + xusb::bridgeLatency + frames); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    cycle.mInputTime.mSampleTime = 50000 + xusb::bridgeLatency;
    (*testDriver)->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput,
                                 frames, &cycle, capture.data(), nullptr);
    check(capture[0] == .125f && capture[8] == .375f && capture.back() == .125f,
          "USB worker renders card and local sources while UI is idle");
    cycle.mInputTime.mSampleTime = 60000;
    (*testDriver)->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput,
                                 frames, &cycle, capture.data(), nullptr);
    // A real clock discontinuity rebuilds bounded headroom before capture
    // resumes; wait beyond that recovery window, not merely for a future end.
    const auto recoveredCapture = 60000 + frames + xusb::recoveryHeadroom;
    for (int i = 0; i < 100 && !captureReady(recoveredCapture + frames); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    cycle.mInputTime.mSampleTime = recoveredCapture;
    (*testDriver)->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput,
                                 frames, &cycle, capture.data(), nullptr);
    check(capture[8] == .375f, "capture-only client keeps receiving local audio without DAW output callbacks");
    (*testDriver)->StopIO(testDriver, 2, 1);
    monitor->stop();
    monitor->physical.card.disconnect();
    checkDeviceList();
    // A crashed console leaves its PID and mapping behind instead of disconnecting.
    card->configure(true, *mixer);
    check((*testDriver)->StartIO(testDriver, 2, 3) == noErr, "HAL starts before console process loss");
    const auto child = fork();
    check(child >= 0, "create process for stale PID test");
    if (!child) _exit(0);
    int status = 0;
    check(waitpid(child, &status, 0) == child, "reap terminated process");
    xusb::Mapping stale;
    check(stale.open(false), "inspect abandoned mapping");
    {
        xusb::Lock lock(stale.mutex);
        check(lock.held, "lock abandoned mapping");
        stale.data->consolePid = child;
    }
    checkDeviceList();
    for (int i = 0; i < 80 && card->stream().rate; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    check(!card->stream().rate, "console process loss stops shared streaming");
    check(property<UInt32>(2, kAudioDevicePropertyDeviceIsAlive), "process loss preserves the virtual device");
    (*testDriver)->StopIO(testDriver, 2, 3);
    card->disconnect();
    check(deviceListChanges == 0 && aliveChanges == 0, "console cycles never remove or kill the HAL device");
}
} // namespace
int main(int argc, char **argv) {
    @autoreleasepool {
        try {
            std::string mode = argc > 1 ? argv[1] : "panel";
            if (mode == "panel")
                panel();
            else if (mode == "render-benchmark")
                renderBenchmark();
            else if (mode == "recorder")
                recorder();
            else if (mode == "osc")
                osc();
            else if (mode == "xusb" && argc > 2)
                testXusb(argv[2]);
            else
                throw std::runtime_error("Unknown test mode");
            std::cout << mode << " passed\n";
            return 0;
        } catch (const std::exception &e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
}
