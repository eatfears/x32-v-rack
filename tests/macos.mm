#include "audio/xusb_card.h"
#include "media/usb_recorder.h"
#include "remote/osc.h"
#include "ui/input_files.h"
#include "ui/rack.h"
#import <Cocoa/Cocoa.h>
#include <CoreAudio/AudioServerPlugIn.h>
#import <ImageIO/ImageIO.h>
#include <dlfcn.h>
#include <fstream>
#include <iostream>
#include <thread>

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
    for (int page = 0; page <= rackart::usbKey; ++page) {
        click(*rack, page, *mixer);
        rack->paint(&surface, *mixer, connections, bitmap.context);
    }
    click(*rack, rackart::muteKey, *mixer);
    check(!mixer->level(0).on, "mute button");
    click(*rack, rackart::muteKey, *mixer);
    check(mixer->level(0).on, "unmute button");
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
void recorder() {
    Fixture fixture;
    float l[] = {0, .25f, -.5f, 1.f}, r[] = {-.25f, .5f, -1.f, 0};
    std::filesystem::path first;
    {
        UsbRecorder recorder(fixture.folder, 48000);
        first = recorder.path;
        recorder.append(l, r, 4);
        recorder.drain();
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
    rack->ethernetCable = true;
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
    check(info.find("127.0.0.1") != std::string::npos, "OSC reports routed local address");
    auto subscribe = oscString("/xremote");
    check(sendto(client, subscribe.data(), subscribe.size(), 0, reinterpret_cast<sockaddr *>(&address),
                 sizeof(address)) == ssize_t(subscribe.size()), "OSC subscribe");
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    osc.poll(*mixer, rack->consoleSetup());
    check(osc.hasRemoteClient(GetTickCount64()) && !osc.hasRemoteClient(GetTickCount64() + 10000),
          "Ethernet activity follows subscription lifetime");
    auto port = osc.port();
    rack->ethernetCable = false;
    syncCable(port);
    check(!osc.port() && !osc.hasRemoteClient(GetTickCount64()), "unplug releases port and subscriptions");
    Osc other;
    check(other.open(nullptr, 0, nullptr, port), "unplugged UDP port is reusable");
    rack->ethernetCable = true;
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
OSStatus properties(AudioServerPlugInHostRef, AudioObjectID, UInt32, const AudioObjectPropertyAddress *) {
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
void testXusb(const std::filesystem::path &driverPath) {
    Fixture fixture;
    auto path = (fixture.folder / "audio.bus").string();
    setenv("X32_XUSB_BUS_PATH", path.c_str(), 1);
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
    check((*testDriver)->StartIO(testDriver, 2, 1) == noErr, "HAL start IO");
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
    check(card->receive(*planes, frames), "console receives card");
    check((*planes)[3][0] == .25f && (*planes)[8][0] == 0, "HAL interleaved DAW to console planes");
    (*planes)[31][7] = -.5f;
    card->send(*planes, frames);
    std::vector<float> capture(frames * 32);
    check((*testDriver)
                  ->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput, frames, &cycle,
                                  capture.data(), nullptr) == noErr,
          "HAL capture");
    check(capture[7 * 32 + 31] == -.5f, "console planes to interleaved DAW");
    double sample;
    UInt64 time, seed;
    check((*testDriver)->GetZeroTimeStamp(testDriver, 2, 1, &sample, &time, &seed) == noErr && time > 0 &&
              seed > 0,
          "HAL clock");
    check(card->stream().hostFrames == frames, "HAL buffer diagnostics");
    check((*testDriver)->StopIO(testDriver, 2, 1) == noErr, "HAL stop");
    check(!card->stream().rate, "HAL stop clears streaming");
    card->disconnect();
    std::fill(capture.begin(), capture.end(), 1);
    (*testDriver)
        ->DoIOOperation(testDriver, 2, 3, 1, kAudioServerPlugInIOOperationReadInput, frames, &cycle,
                        capture.data(), nullptr);
    check(std::all_of(capture.begin(), capture.end(), [](float v) { return v == 0; }),
          "disconnected device is silent");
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
}
} // namespace
int main(int argc, char **argv) {
    @autoreleasepool {
        try {
            std::string mode = argc > 1 ? argv[1] : "panel";
            if (mode == "panel")
                panel();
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
