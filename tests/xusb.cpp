#include "audio/xusb_card.h"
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
constexpr int frames = 256;
std::vector<ASIOBufferInfo> buffers;
std::atomic<bool> matched{}, reset{};
int inputs, outputs;
float marker(int channel) { return (channel + 1) / 64.f; }
void switchBuffer(long half, ASIOBool) {
    bool ok = true;
    for (auto& b : buffers) {
        float* p = static_cast<float*>(b.buffers[half]);
        if (b.isInput) {
            long source = b.channelNum ^ 1;
            float expected = source < outputs ? marker(source) : 0.f;
            ok &= std::all_of(p, p + frames, [=](float v){return v == expected;});
        } else std::fill_n(p, frames, marker(b.channelNum));
    }
    if (ok) matched = true;
}
long message(long selector, long, void*, double*) {
    if (selector == kAsioResetRequest) reset = true;
    return 0;
}
void checkHost(const std::filesystem::path& exe, int mode) {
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
        require(driver->init(nullptr), "init");
        long nIn{}, nOut{};
        driver->getChannels(&nIn,&nOut);
        inputs = x32::Mixer::usbChannels[mode][0];
        outputs = x32::Mixer::usbChannels[mode][1];
        require(inputs == nIn && outputs == nOut, "channel counts");
        ASIOSampleRate rate{};
        driver->getSampleRate(&rate);
        require(rate == (mode % 2 ? 44100 : 48000), "console clock");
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
        require(driver->start() == ASE_OK, "ASIO start");
        auto until = GetTickCount64() + 5000;
        while (!matched && GetTickCount64() < until) Sleep(2);
        require(matched, "32-channel round trip");
        HANDLE done = OpenEventW(EVENT_MODIFY_STATE,FALSE,L"Local\\X32Rack.XUSB.TestRoundtrip");
        require(done && SetEvent(done), "notify console");
        CloseHandle(done);
        while (!reset && GetTickCount64() < until) Sleep(2);
        require(reset, "host reset on reconfiguration or disconnect");
        driver->stop();
        driver->disposeBuffers();
    }
    driver->Release();
    FreeLibrary(dll);
}

void exercise(const std::filesystem::path& exe) {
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
    x32::Mixer mix;
    x32::Inputs sources;
    x32::Connections physical;
    x32::ProcessingHistory history;
    for (int i = 0; i < 32; ++i) mix.userOut[i] = 129 + (i ^ 1);
    for (int i = 0; i < 4; ++i) mix.digital[i] = x32::Bank(int(x32::Bank::userOut1)+i);
    HANDLE roundtrip = CreateEventW(nullptr,TRUE,FALSE,L"Local\\X32Rack.XUSB.TestRoundtrip");
    require(roundtrip != nullptr, "test event");
    for (int mode = -1; mode < 6; ++mode) {
        ResetEvent(roundtrip);
        if (mode >= 0) {
            mix.cardMode = mode;
            mix.rateIndex = mode % 2;
            mix.playback = mode % 2;
            card.configure(true,mix);
        }
        auto command = L"\"" + exe.wstring() + L"\" --host " + std::to_wstring(mode);
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION proc{};
        require(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&proc), "launch host");
        CloseHandle(proc.hThread);
        size_t position = 0;
        auto until = GetTickCount64() + 8000;
        while (WaitForSingleObject(proc.hProcess,1) == WAIT_TIMEOUT && GetTickCount64() < until) {
            const auto stream = card.stream();
            if (const unsigned waiting = stream.playback) {
                require(stream.rate == mix.rate() && stream.hostFrames == frames, "USB buffer diagnostics");
                auto level = x32::renderPorts(physical,mix,sources,0,position,nullptr,nullptr,0,waiting,nullptr,
                    &history,nullptr,nullptr,{},nullptr,{},nullptr,nullptr,&card);
                require(level.meters.inputs[0] == (mix.playback ? marker(0) : 0.f), "Record / Play input patch");
                position += waiting;
            }
            if (WaitForSingleObject(roundtrip,0) == WAIT_OBJECT_0) {
                if (mode % 2) card.disconnect();
                else { mix.cardMode = 5; card.configure(true,mix); }
                ResetEvent(roundtrip);
            }
        }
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
        if (argc == 3) checkHost(exe,_wtoi(argv[2]));
        else exercise(exe);
    } catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    return 0;
}
