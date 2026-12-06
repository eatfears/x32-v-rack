#include "audio/monitor.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class Predicate> void waitFor(Predicate predicate, const char* message) {
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (!predicate() && Clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(predicate(), message);
}
struct Feed final : x32::UsbPlaybackFeed, x32::UsbRecordFeed {
    const std::thread::id ui = std::this_thread::get_id();
    std::atomic<unsigned> reads{0}, writes{0}, samples{0};
    std::atomic<bool> onUi{false}, overlapping{false};
    std::atomic_flag entered = ATOMIC_FLAG_INIT;
    void enter() noexcept {
        if (std::this_thread::get_id() == ui) onUi = true;
        if (entered.test_and_set()) overlapping = true;
    }
    void read(x32::Plane& left, x32::Plane& right, unsigned frames) noexcept override {
        enter();
        std::fill_n(left.data(), frames, .25f);
        std::fill_n(right.data(), frames, -.25f);
        ++reads;
        samples += frames;
        entered.clear();
    }
    void append(const float*, const float*, unsigned) noexcept override {
        enter();
        ++writes;
        entered.clear();
    }
};
void liveOutputPatch() {
    auto mixer = std::make_unique<x32::Mixer>();
    auto inputs = std::make_unique<x32::Inputs>();
    constexpr unsigned frames = 128;
    inputs->local[0].assign(frames * 4, .25f);
    x32::Connections cables;
    cables.channel[x32::xlrOut + 6] = 0;
    auto engine = std::make_unique<AudioEngine>();
    engine->prepare(*mixer, *inputs, cables, 2, 0, x32::RtaView::eq, nullptr);
    std::array<float, frames * 2> output{};
    engine->process(output.data(), nullptr, frames);
    const float expected = output[frames - 1];
    check(expected > .1f && output.back() == 0.f, "initial output patch receives PCM");
    cables.channel[x32::xlrOut + 6] = 1;
    engine->updateConnections(cables);
    engine->process(output.data(), nullptr, frames);
    for (unsigned i = 0; i < frames; ++i)
        check(output[i] == 0.f && std::abs(output[frames + i] - expected) < .00001f,
              "live patch moves PCM on the next block without a silent block");
    cables.unplug(x32::xlrOut + 6);
    engine->updateConnections(cables);
    engine->process(output.data(), nullptr, frames);
    check(std::all_of(output.begin(), output.end(), [](float v) { return v == 0.f; }),
          "live disconnect clears every device output");
    check(!engine->failed(), "live patch leaves the renderer healthy");
}
void exercise() {
#ifdef __APPLE__
    struct BusFixture {
        std::string path = (std::filesystem::temp_directory_path() /
            ("x32-thread-test-" + std::to_string(getpid()) + ".bus")).string();
        BusFixture() { setenv("X32_XUSB_BUS_PATH", path.c_str(), 1); }
        ~BusFixture() {
            unsetenv("X32_XUSB_BUS_PATH");
            std::error_code error;
            std::filesystem::remove(path, error);
            std::filesystem::remove(path + ".console", error);
        }
    } fixture;
#endif
    auto mixer = std::make_unique<x32::Mixer>();
    auto inputs = std::make_unique<x32::Inputs>();
    Feed feed;
    auto monitor = std::make_unique<Monitor>();
    monitor->setPlayer(&feed);
    monitor->setRecorder(&feed);
    monitor->start(*mixer, *inputs, 0, x32::RtaView::eq);
    check(monitor->active() && !monitor->physical.hardwareActive(), "internal worker starts without hardware or DAW");
    // No UI fill/tick: both USB playback and recording must progress on their own.
    waitFor([&] { return feed.reads > 10 && feed.writes > 10; }, "audio progresses while UI is idle");
    bool rejected = false;
    try { monitor->start(*mixer, *inputs, 0, x32::RtaView::eq); }
    catch (const std::logic_error&) { rejected = true; }
    check(rejected, "a second renderer cannot start while the first is running");
    x32::Spectrum spectrum;
    for (unsigned i = 0; i < 80; ++i) {
        monitor->physical.card.configure(i % 3 != 0, *mixer);
        mixer->channels[0].pan = int(i % 101) - 50;
        monitor->fill(*mixer, *inputs, 0, x32::RtaView::eq);
        monitor->meters(spectrum);
        monitor->peak();
        monitor->socketPeak(x32::xlrIn);
        monitor->loadReading();
        monitor->bufferReadout();
        monitor->physical.unplug(x32::xlrIn);
        // Detach is a lifetime barrier: a feed can be destroyed immediately.
        monitor->setPlayer(nullptr);
        monitor->setRecorder(nullptr);
        const auto reads = feed.reads.load(), writes = feed.writes.load();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check(feed.reads == reads && feed.writes == writes, "detached feeds receive no callbacks");
        monitor->setPlayer(&feed);
        monitor->setRecorder(&feed);
    }
    // A DAW may retain its stream while its callbacks stop. The console clock
    // must keep every other source, effect and recorder moving in real time.
    monitor->physical.card.configure(true, *mixer);
    xusb::Mapping daw;
    check(daw.open(false), "open idle DAW mapping");
#ifdef _WIN32
    // Keep the mock host's lease for the same lifetime as its DAW mapping.
    struct HostLease {
        HANDLE marker = CreateEventW(nullptr, TRUE, FALSE, xusb::clientName);
        ~HostLease() { if (marker) CloseHandle(marker); }
    } lease;
    check(lease.marker != nullptr, "create mock ASIO host lease");
#endif
    {
        xusb::Lock lock(daw.mutex);
        daw.data->startStream(true, 64);
    }
    const auto idleBefore = feed.samples.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    const auto idleFrames = feed.samples.load() - idleBefore;
    check(idleFrames > mixer->rate() / 12 && idleFrames < mixer->rate() / 5,
          "idle DAW cannot stop or accelerate the console clock");
    // The control mutex cannot pause either audio endpoint.
    {
        xusb::Lock lock(daw.mutex);
        const auto before = feed.samples.load();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        check(feed.samples.load() > before + 512, "console renders while the DAW holds its transport lock");
    }
    {
        xusb::Lock lock(daw.mutex);
        daw.data->stopStream();
    }
    monitor->stop();
    const auto stopped = feed.reads.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    check(feed.reads == stopped && !monitor->active(), "stop joins the renderer before returning");
    {
        // Drive a real card/monitor snapshot deterministically with DSP stopped.
        auto diagnosticsPlanes = std::make_unique<x32::CardPlanes>();
        {
            xusb::Lock lock(daw.mutex);
            daw.data->startStream(true, 64);
            daw.data->readCapture(64, -64, [](unsigned, unsigned, float) {});
        }
        monitor->physical.card.receive(*diagnosticsPlanes, 64);
        check(monitor->bufferReadout()[2].empty(), "normal USB synchronization does not show a warning");
        {
            xusb::Lock lock(daw.mutex);
            daw.data->readCapture(64, 10000, [](unsigned, unsigned, float) {});
        }
        monitor->physical.card.receive(*diagnosticsPlanes, 64);
        check(monitor->bufferReadout()[2].find(L"X-USB: RESYNC 1") == 0, "forced resync reaches the diagnostic warning");
        {
            xusb::Lock lock(daw.mutex);
            daw.data->startStream(true, 64);
        }
        check(monitor->bufferReadout()[2].empty(), "a new DAW session clears the warning before its first render");
    }
    monitor->physical.card.configure(true, *mixer);
    xusb::Mapping contender;
    check(contender.open(false), "open USB lock from another mapping");
    {
        xusb::Lock lock(daw.mutex);
        daw.data->startStream(true, 64);
        daw.data->playback.writeAt(64, 0, [](unsigned, unsigned) { return .25f; });
    }
    std::atomic<bool> locked{false}, release{false}, expired{false};
    std::thread holder([&] {
        xusb::Lock lock(contender.mutex);
        locked = true;
        const auto limit = Clock::now() + std::chrono::seconds(2);
        while (!release && Clock::now() < limit)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        expired = !release;
    });
    while (!locked) std::this_thread::yield();
    auto planes = std::make_unique<x32::CardPlanes>();
    for (auto& plane : *planes) plane.fill(1.f);
    const auto busy = monitor->physical.card.stream(true).busy;
    bool connected = true;
    for (unsigned f = 0; f <= xusb::playbackBuffer; f += x32::blockSize)
        connected &= monitor->physical.card.receive(*planes, x32::blockSize);
    monitor->physical.card.send(*planes, x32::blockSize);
    release = true;
    holder.join();
    check(!expired && busy && connected && (*planes)[0][0] == .25f,
          "USB audio remains intact while another thread holds the control mutex");
    monitor->physical.card.disconnect();
    for (int i = 0; i < 4; ++i) {
        mixer->rateIndex = i % 2;
        // The input storage is replaced only while the renderer is stopped.
        inputs->local[0].assign(100 + i, .125f);
        const auto before = feed.reads.load();
        monitor->start(*mixer, *inputs, 0, x32::RtaView::eq);
        waitFor([&] { return feed.reads > before + 2; }, "renderer restarts at either sample rate");
        monitor->stop();
    }
    monitor->start(*mixer, *inputs, 0, x32::RtaView::eq);
    monitor.reset();
    const auto destroyed = feed.reads.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    check(feed.reads == destroyed, "destructor joins the renderer");
    check(!feed.onUi && !feed.overlapping, "all DSP uses one non-UI owner without overlapping callbacks");
}
}
#ifdef _WIN32
int testWindowsConnections();
#endif
int main(int argc, char** argv) {
    try {
#ifdef _WIN32
        if (argc == 2 && std::string(argv[1]) == "--connections") return testWindowsConnections();
#endif
        liveOutputPatch();
        exercise();
        std::cout << "Audio ownership, feed lifetime, concurrent controls and restart passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
