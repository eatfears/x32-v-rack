#include "audio/audio_engine.h"
#include "media/usb_recorder.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
struct Fixture {
    std::filesystem::path folder = std::filesystem::temp_directory_path() /
        ("x32-media-threads-" + std::to_string(GetCurrentProcessId()));
    Fixture() { std::filesystem::create_directories(folder); }
    ~Fixture() {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }
};
void backgroundFiles() {
    Fixture fixture;
    auto source = fixture.folder / "input.wav";
    x32::writeWav(source, std::vector<float>(x32::sampleRate48k * 4, .25f));
    auto mix = std::make_unique<x32::Mixer>();
    auto inputs = std::make_unique<x32::Inputs>();
    mix->usbRecordRoutes = {{{x32::directOut + 38}, {x32::directOut + 39}}};
    UsbPlayer player(source, mix->rate());
    UsbRecorder recorder(fixture.folder, mix->rate());
    auto engine = std::make_unique<AudioEngine>();
    engine->prepare(*mix, *inputs, {}, 0, 0, x32::RtaView::hidden, nullptr);
    engine->setPlayer(&player);
    engine->setRecorder(&recorder);
    engine->startInternal();
    // Longer than either PCM buffer: there are no UI refill/drain/status calls.
    std::this_thread::sleep_for(std::chrono::milliseconds(3200));
    engine->stop();
    engine->setPlayer(nullptr);
    engine->setRecorder(nullptr);
    check(!engine->failed(), "audio stays active without UI servicing");
    player.check();
    recorder.finish();
    auto left = x32::readWav(recorder.path);
    auto right = x32::readWav(recorder.path, 1);
    check(player.position() > (1u << 17) && player.position() < player.frames,
          "playback crosses the ring wrap while UI is idle");
    check(left.size() == player.position() && right.size() == left.size(),
          "finish joins the disk worker and retains the final submitted block");
    check(std::all_of(left.begin(), left.end(), [](float v) { return v == .25f; }) && left == right,
          "background disk I/O preserves every stereo PCM frame without gaps");
    player.seek(player.frames - 1);
    x32::Plane l, r;
    player.read(l, r, x32::blockSize);
    check(l[0] == .25f && l[1] == 0.f && player.position() == player.frames,
          "seek synchronizes the disk worker and pads the track end");
}
// Cover packed mono PCM and a stereo extensible WAV with left-aligned valid bits.
void highResolutionPlayback(bool extensible) {
    Fixture fixture;
    const auto path = fixture.folder / "stereo.wav";
    constexpr unsigned sourceRate=x32::sampleRate44k1;
    const unsigned frameBytes=extensible ? 8 : 3;
    constexpr unsigned count=sourceRate;
    constexpr int amplitude=(1 << 22) + 1;
    auto sample=[=](unsigned i) {
        return int(std::lround(amplitude*std::sin(x32::math::tau<double>*440*i/sourceRate)));
    };
    {
        std::ofstream out(path,std::ios::binary);
        auto put=[&](std::uint32_t value,unsigned bytes){
            for (unsigned i=0;i<bytes;++i) out.put(char(value>>(8*i)));
        };
        out.write("RIFF",4); put(4+(extensible ? 48 : 24)+12+8+count*frameBytes,4); out.write("WAVEfmt ",8);
        put(extensible ? 40 : 16,4); put(extensible ? 0xfffe : 1,2); put(extensible ? 2 : 1,2);
        put(sourceRate,4); put(sourceRate*frameBytes,4); put(frameBytes,2); put(extensible ? 32 : 24,2);
        if (extensible) {
            put(22,2); put(24,2); put(3,4);
            put(1,4); put(0,2); put(16,2); put(0xaa000080,4); put(0x719b3800,4);
        }
        out.write("JUNK",4); put(3,4); out.write("abc",4); // Odd chunk and its padding.
        out.write("data",4); put(count*frameBytes,4);
        for (unsigned i=0;i<count;++i) {
            if (extensible) {
                put(std::uint32_t(sample(i))<<8,4);
                put(std::uint32_t(-amplitude)<<8,4);
            } else put(std::uint32_t(sample(i)),3);
        }
        check(bool(out),"write extensible test WAV");
    }
    const auto right=x32::readWav(path,1,extensible);
    const float expectedRight=-std::ldexp(float(amplitude),-23);
    check(right.size()==count && right.front()==(extensible ? expectedRight : 0.f),"F4 preserves valid PCM bits");
    for (unsigned rate : {sourceRate,x32::sampleRate48k}) {
        UsbPlayer player(path,rate);
        check(player.frames==rate,"one second on the console sample clock");
        x32::Plane left{},rightChannel{};
        const unsigned start=rate/4+1;
        player.seek(start);
        player.read(left,rightChannel,x32::blockSize);
        for (unsigned i=0;i<x32::blockSize;++i) {
            const float expected=rate==sourceRate ? std::ldexp(float(sample(start+i)),-23) :
                float(std::sin(x32::math::tau<double>*440*(start+i)/rate)*(-expectedRight));
            const float tolerance=rate==sourceRate ? 0.f : 0.00002f;
            check(std::abs(left[i]-expected)<=tolerance && std::abs(rightChannel[i]-(extensible ? expectedRight : expected))<=tolerance,
                  "24-bit stereo survives seek and rate conversion");
        }
        player.seek(player.frames-1);
        player.read(left,rightChannel,x32::blockSize);
        check(player.position()==player.frames && left[1]==0 && rightChannel[1]==0,"converted EOF padding");
    }
}
void mp3Playback() {
    // One second of VBR MP3 with a Xing/LAME gapless header; L=440 Hz, R=660 Hz.
    const auto path=std::filesystem::path(__FILE__).parent_path()/"fixtures"/"stereo-vbr.mp3";
    const auto clips=x32::readAudioClips(path,0,true,true);
    const unsigned native=x32::sampleRate44k1;
    check(clips[0].rate==native && clips[1].size()==native && clips[0].size()==native,
          "MP3 clip honors gapless length and native rate");
    for (unsigned rate : {native,x32::sampleRate48k}) {
        UsbPlayer player(path,rate);
        check(player.frames==rate,"MP3 transport length on the console clock");
        x32::Plane left{},right{};
        for (auto start : {rate/2,rate/4}) {
            player.seek(start);
            player.read(left,right,x32::blockSize);
            for (unsigned i=0;i<x32::blockSize;++i) {
                const double angle=x32::math::tau<double>*(start+i)/rate;
                check(std::abs(left[i]-.25*std::sin(440*angle))<.025 &&
                      std::abs(right[i]-.5*std::sin(660*angle))<.025,"MP3 seek and stereo ordering");
                if (rate==native)
                    check(std::abs(left[i]-clips[0][start+i])<.0001f &&
                          std::abs(right[i]-clips[1][start+i])<.0001f,"USB and input MP3 agree");
            }
        }
        player.seek(player.frames-1);
        player.read(left,right,x32::blockSize);
        check(player.position()==player.frames && left[1]==0 && right[1]==0,"MP3 EOF pads silence");
    }
}
void diskFailure() {
    DiskWorker worker;
    worker.start([] { throw std::runtime_error("injected disk failure"); });
    bool caught = false;
    try { worker.waitFor([] { return false; }); }
    catch (const std::runtime_error&) { caught = true; }
    worker.stop();
    check(caught, "disk worker failures reach the control thread without escaping the worker");
}
}
int main() {
    try {
        highResolutionPlayback(false);
        highResolutionPlayback(true);
        mp3Playback();
        backgroundFiles();
        diskFailure();
        std::cout << "Background playback, recording, finalization and disk failure passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
