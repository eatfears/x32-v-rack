#include "audio/xusb_card.h"
#include "audio/audio_engine.h"
#include "audio/xusb_registration.h"
#include "audio/xusb_install_files.h"
#include <objbase.h>
#include <iasiodrv.h>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
int frames = 256;
std::vector<ASIOBufferInfo> buffers;
std::atomic<bool> matched{}, reset{}, latencyMatched{}, latencyWrong{};
std::atomic<unsigned long long> incorrectBlocks{}, skippedFrames{};
std::int64_t nextHostSample{};
constexpr unsigned timingSeconds = 60;
IASIO* activeDriver{};
long reportedLatency{};
int inputs, outputs;
float marker(int channel) { return (channel + 1) / 64.f; }
void switchBuffer(long half, ASIOBool) {
    ASIOSamples pos{};
    ASIOTimeStamp stamp{};
    activeDriver->getSamplePosition(&pos, &stamp);
    const auto sample = std::int64_t((std::uint64_t(pos.hi) << 32) | pos.lo);
    if (sample > nextHostSample) skippedFrames += sample - nextHostSample;
    nextHostSample = sample + frames;
    bool ok = true;
    for (auto& b : buffers) {
        float* p = static_cast<float*>(b.buffers[half]);
        if (b.isInput) {
            long source = b.channelNum ^ 1;
            float expected = source < outputs ? marker(source) : 0.f;
            for (int f = 0; f < frames; ++f) {
                const bool impulse = sample + f >= reportedLatency &&
                    (sample + f - reportedLatency) % 4096 == 13;
                ok &= p[f] == (impulse ? -expected : expected);
                if (p[f] < 0.f) {
                    if (impulse && p[f] == -expected) latencyMatched = true;
                    else latencyWrong = true;
                }
            }
        } else for (int f = 0; f < frames; ++f)
            p[f] = marker(b.channelNum) * ((sample + f) % 4096 == 13 ? -1.f : 1.f);
    }
    if (ok) matched = true;
    else ++incorrectBlocks;
}
long message(long selector, long, void*, double*) {
    if (selector == kAsioResetRequest) reset = true;
    return 0;
}
void checkHost(const std::filesystem::path& exe, int mode, int timingFrames) {
    HMODULE dll = LoadLibraryW((exe.parent_path() / L"X32UsbAsio.dll").c_str());
    require(dll != nullptr, "LoadLibrary");
    auto factoryFn = reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(dll,"DllGetClassObject"));
    CLSID cls{};
    require(factoryFn && SUCCEEDED(CLSIDFromString(xusb::classId,&cls)), "ASIO class");
    IClassFactory* factory{};
    require(SUCCEEDED(factoryFn(cls,IID_IClassFactory,reinterpret_cast<void**>(&factory))), "class factory");
    IASIO* driver{};
    require(SUCCEEDED(factory->CreateInstance(nullptr,cls,reinterpret_cast<void**>(&driver))), "create driver");
    factory->Release();
    if (mode < 0) require(!driver->init(nullptr), "disconnected card opened");
    else {
        frames = timingFrames ? timingFrames : 64 << mode;
        require(driver->init(nullptr), "init");
        long nIn{}, nOut{};
        driver->getChannels(&nIn,&nOut);
        inputs = x32::Mixer::usbChannels[mode][0];
        outputs = x32::Mixer::usbChannels[mode][1];
        require(inputs == nIn && outputs == nOut, "channel counts");
        ASIOSampleRate rate{};
        driver->getSampleRate(&rate);
        require(rate == (mode % 2 ? x32::sampleRate44k1 : x32::sampleRate48k), "console clock");
        // Порядок дескрипторов DAW произвольный, номера каналов остаются абсолютными.
        for (int in = 0; in < 2; ++in) for (int ch = (in ? inputs : outputs)-1; ch >= 0; --ch) {
            ASIOChannelInfo info{};
            info.isInput = in; info.channel = ch;
            std::string name = std::string(in ? "IN " : "OUT ") + std::to_string(ch+1);
            require(driver->getChannelInfo(&info) == ASE_OK && name == info.name && !info.isActive, "channel info");
            buffers.push_back({in,ch,{}});
        }
        ASIOCallbacks cb{switchBuffer,nullptr,message,nullptr};
        require(driver->createBuffers(buffers.data(),long(buffers.size()),frames,&cb) == ASE_OK, "buffers");
        long inputLatency{}, outputLatency{};
        require(driver->getLatencies(&inputLatency, &outputLatency) == ASE_OK &&
                inputLatency == frames + xusb::bridgeLatency && outputLatency == frames,
                "ASIO includes bridge and adapter buffering in reported latency");
        reportedLatency = inputLatency + outputLatency;
        activeDriver = driver;
        require(driver->start() == ASE_OK, "ASIO start");
        if (timingFrames) {
            xusb::Mapping bus;
            require(bus.open(false), "open timing counters");
            Sleep(500);
            const auto out = bus.data->playback.missing.load(), in = bus.data->record.missing.load();
            const auto before = bus.data->playback.end.load();
            const auto bad = incorrectBlocks.load(), skipped = skippedFrames.load();
            unsigned maxOut = 0, maxIn = 0;
            const auto end = GetTickCount64() + timingSeconds * 1000;
            while (GetTickCount64() < end) {
                maxOut = std::max(maxOut, bus.data->playback.available());
                maxIn = std::max(maxIn, bus.data->record.available());
                Sleep(10);
            }
            require(bus.data->playback.end.load() - before > std::int64_t((timingSeconds - 1) * rate) &&
                    bus.data->record.end.load() > before, "both endpoints advance during timing measurement");
            std::printf("%d frames, %.0f Hz, %u seconds: LOST out/in %llu/%llu smp, peak queues out/in %u/%u smp, "
                        "ASIO skipped %llu smp, incorrect loopback blocks %llu\n", frames, rate, timingSeconds,
                        static_cast<unsigned long long>(bus.data->playback.missing.load() - out),
                        static_cast<unsigned long long>(bus.data->record.missing.load() - in), maxOut, maxIn,
                        skippedFrames.load() - skipped, incorrectBlocks.load() - bad);
        }
        if (!timingFrames) {
            const auto until = GetTickCount64() + 5000;
            while ((!matched || !latencyMatched) && GetTickCount64() < until) Sleep(2);
            if (!matched || !latencyMatched || latencyWrong)
                std::fprintf(stderr, "%d frames: matching block=%d, matching impulse=%d, misplaced impulse=%d\n",
                             frames, int(matched.load()), int(latencyMatched.load()), int(latencyWrong.load()));
            require(matched && latencyMatched && !latencyWrong, "32-channel round trip with exact reported latency");
        }
        HANDLE done = OpenEventW(EVENT_MODIFY_STATE,FALSE,L"Local\\X32Rack.XUSB.TestRoundtrip");
        require(done && SetEvent(done), "notify console");
        CloseHandle(done);
        const auto until = GetTickCount64() + 5000;
        while (!reset && GetTickCount64() < until) Sleep(2);
        require(reset, "host reset on reconfiguration or disconnect");
        driver->stop();
        driver->disposeBuffers();
    }
    driver->Release();
    FreeLibrary(dll);
}

void exercise(const std::filesystem::path& exe, int timingFrames) {
    namespace fs = std::filesystem;
    const auto source = exe.parent_path() / xusb::driverFile;
    const auto folder = fs::temp_directory_path() / (L"X32-driver-update-" + std::to_wstring(GetCurrentProcessId())
                                                    + L"-" + std::to_wstring(GetTickCount64()));
    require(fs::create_directory(folder), "isolated installation");
    const auto original = xusb::stageDriver(source, folder, {});
    auto loaded = LoadLibraryW(original.c_str());
    require(loaded != nullptr, "host loads original driver");
    const auto updated = xusb::stageDriver(source, folder, original);
    require(updated != original && xusb::installedDriverFile(updated, folder), "new registration path");
    require(!xusb::installedDriverFile(source, folder), "reject foreign registration");
    xusb::removeOldDrivers(folder, updated, false);
    require(fs::exists(original) && fs::exists(updated), "update while old image is loaded");
    auto newHost = LoadLibraryW(updated.c_str());
    require(newHost && newHost != loaded, "new host can load updated image");
    FreeLibrary(loaded);
    xusb::removeOldDrivers(folder, updated, true);
    require(!fs::exists(original), "retired driver cleanup");
    FreeLibrary(newHost);
    fs::remove(updated);
    fs::remove(folder);

    UsbCard card;
    card.setClockSource(xusb::ConsoleTimeline::ClockSource::system);
    x32::Mixer mix;
    x32::Inputs sources;
    x32::Connections physical;
    AudioEngine engine;
    for (int i = 0; i < 32; ++i) mix.userOut[i] = 129 + (i ^ 1);
    for (int i = 0; i < 4; ++i) mix.digital[i] = x32::Bank(int(x32::Bank::userOut1)+i);
    HANDLE roundtrip = CreateEventW(nullptr,TRUE,FALSE,L"Local\\X32Rack.XUSB.TestRoundtrip");
    require(roundtrip != nullptr, "test event");
    for (int mode = timingFrames ? 0 : -1; mode < (timingFrames ? 1 : 6); ++mode) {
        ResetEvent(roundtrip);
        if (mode >= 0) {
            frames = timingFrames ? timingFrames : 64 << mode;
            mix.cardMode = mode;
            mix.rateIndex = mode % 2;
            mix.playback = mode % 2;
            card.configure(true,mix);
            engine.prepare(mix, sources, physical, 0, 0, x32::RtaView::hidden, &card);
            engine.startInternal();
        }
        auto command = L"\"" + exe.wstring() + L"\" --host " + std::to_wstring(mode) + L" " + std::to_wstring(timingFrames);
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION proc{};
        require(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&proc), "launch host");
        CloseHandle(proc.hThread);
        auto until = GetTickCount64() + (timingFrames ? (timingSeconds + 10) * 1000 : 8000);
        while (WaitForSingleObject(proc.hProcess,1) == WAIT_TIMEOUT && GetTickCount64() < until) {
            const auto stream = card.stream();
            if (stream.rate) require(stream.rate == mix.rate() && stream.hostFrames == frames, "USB buffer diagnostics");
            require(!engine.failed(), "real audio engine remains active during ASIO roundtrip");
            if (WaitForSingleObject(roundtrip,0) == WAIT_OBJECT_0) {
                if (mode % 2) card.disconnect();
                else { mix.cardMode = 5; card.configure(true,mix); }
                ResetEvent(roundtrip);
            }
        }
        engine.stop();
        DWORD status{};
        GetExitCodeProcess(proc.hProcess,&status);
        CloseHandle(proc.hProcess);
        require(status == 0, "DAW host process failed");
    }
    CloseHandle(roundtrip);
}
}

int wmain(int argc, wchar_t** argv) {
    try {
        auto exe = std::filesystem::absolute(argv[0]);
        if (argc == 4 && std::wstring(argv[1]) == L"--host") checkHost(exe, _wtoi(argv[2]), _wtoi(argv[3]));
        else exercise(exe, argc == 3 && std::wstring(argv[1]) == L"--timing" ? _wtoi(argv[2]) : 0);
    } catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    return 0;
}
