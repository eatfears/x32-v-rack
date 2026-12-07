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
    check(player.position() > (1u << 17) && player.position() < player.info.frames,
          "playback crosses the ring wrap while UI is idle");
    check(left.size() == player.position() && right.size() == left.size(),
          "finish joins the disk worker and retains the final submitted block");
    check(std::all_of(left.begin(), left.end(), [](float v) { return v == .25f; }) && left == right,
          "background disk I/O preserves every stereo PCM frame without gaps");
    player.seek(player.info.frames - 1);
    x32::Plane l, r;
    player.read(l, r, x32::blockSize);
    check(l[0] == .25f && l[1] == 0.f && player.position() == player.info.frames,
          "seek synchronizes the disk worker and pads the track end");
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
        backgroundFiles();
        diskFailure();
        std::cout << "Background playback, recording, finalization and disk failure passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
