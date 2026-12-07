#include "xusb_bus.h"
#include "sample_rate.h"
#include "audio/xusb_version.h"
#include "platform/audio_thread.h"
#include <objbase.h>
#include <iasiodrv.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <new>
#include <mutex>
#include <thread>
#include <vector>

namespace {
constexpr CLSID driverId{0xaeeaf803,0x6974,0x40b8,{0xab,0x49,0x36,0x95,0xcb,0x56,0xbf,0xe7}};
constexpr char driverName[] = "X-USB ASIO Driver (Virtual)";
std::atomic<long> objects{0};
using Clock = std::chrono::steady_clock;

class Driver final : public IASIO {
    std::atomic<ULONG> references{1};
    xusb::Mapping bus;
    HANDLE console{}, lease{}, versionMapping{};
    unsigned generation{}, rate{}, inputs{}, outputs{};
    long frames = 256;
    ASIOCallbacks host{};
    std::array<xusb::Planes,2> playback{}, record{};
    std::vector<float> memory;
    std::atomic<bool> running{false};
    std::thread worker;
    std::mutex timeLock;
    uint64_t position{}, timestamp{};
    bool timeInfo{};

    bool online() const {
        return console && WaitForSingleObject(console, 0) == WAIT_TIMEOUT &&
               bus.data->consolePid && bus.data->generation == generation;
    }
    void process() {
        AudioThreadClock clock;
        const auto epoch = Clock::now();
        std::uint64_t sample = 0;
        for (long half = 0; running; half ^= 1) {
            auto deadline = epoch + std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(double(sample) / rate));
            clock.waitUntil(deadline);
            if (!running) break;
            if (sample) {
                const auto elapsed = std::uint64_t(std::chrono::duration<double>(Clock::now() - epoch).count() * rate);
                // A short late wake can still deliver its timestamped output within
                // the bridge headroom. Bound catch-up after a genuine host stall.
                if (elapsed >= sample + frames + xusb::playbackBuffer) {
                    sample = (elapsed - xusb::playbackBuffer) / frames * frames;
                    deadline = epoch + std::chrono::duration_cast<Clock::duration>(
                        std::chrono::duration<double>(double(sample) / rate));
                }
            }
            for (auto plane : record[half]) if (plane) std::fill_n(plane, frames, 0.f);
            {
                xusb::Shared::Access access(*bus.data, true);
                if (access.held) {
                    if (!online()) break;
                    // ASIO input is the preceding block; output starts next block.
                    bus.data->readCapture(frames, std::int64_t(sample) - frames,
                        [&](unsigned ch, unsigned f, float value) {
                            if (record[half][ch]) record[half][ch][f] = value;
                        });
                }
            }
            ASIOTime timing{};
            {
                std::lock_guard<std::mutex> lock(timeLock);
                position = sample;
                timestamp = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline.time_since_epoch()).count();
                timing.timeInfo.systemTime = {ULONG(timestamp >> 32), ULONG(timestamp)};
                timing.timeInfo.samplePosition = {ULONG(position >> 32), ULONG(position)};
            }
            if (timeInfo) {
                timing.timeInfo.sampleRate = rate;
                timing.timeInfo.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid;
                host.bufferSwitchTimeInfo(&timing, half, ASIOTrue);
            } else host.bufferSwitch(half, ASIOTrue);
            {
                xusb::Shared::Access access(*bus.data, true);
                if (access.held) {
                    if (!online()) break;
                    bus.data->playback.pushAt(playback[half], frames, std::int64_t(sample) + frames);
                }
            }
            sample += frames;
        }
        if (running.exchange(false) && host.asioMessage)
            host.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
    }
public:
    Driver() { ++objects; }
    ~Driver() {
        disposeBuffers();
        if (console) CloseHandle(console);
        --objects;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != driverId && id != IID_IUnknown) return E_NOINTERFACE;
        *out = static_cast<IASIO*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto remaining = --references;
        if (!remaining) delete this;
        return remaining;
    }
    ASIOBool init(void*) override {
        if (!bus.open(false) || !memory.empty()) return ASIOFalse;
        xusb::Lock lock(bus.mutex);
        auto& state = *bus.data;
        if (!lock.held || !state.consolePid) return ASIOFalse;
        if (console) CloseHandle(console);
        console = OpenProcess(SYNCHRONIZE, FALSE, state.consolePid);
        generation = state.generation;
        inputs = state.inputs; outputs = state.outputs; rate = state.rate;
        return online() && inputs && outputs && inputs <= xusb::channels && outputs <= xusb::channels &&
               (rate == x32::sampleRate44k1 || rate == x32::sampleRate48k);
    }
    void getDriverName(char* name) override { strcpy_s(name, 32, driverName); }
    long getDriverVersion() override { return xusb::driverRevision; }
    void getErrorMessage(char* s) override { strcpy_s(s,124,"Connect the rear X-USB cable and power on X32 Rack."); }
    ASIOError getChannels(long* in, long* out) override {
        *in = inputs; *out = outputs;
        return console ? ASE_OK : ASE_NotPresent;
    }
    ASIOError getLatencies(long* in, long* out) override {
        *in = frames + xusb::bridgeLatency;
        *out = frames;
        return ASE_OK;
    }
    ASIOError getBufferSize(long* low, long* high, long* preferred, long* step) override {
        *low = 64; *high = 2048; *preferred = 256; *step = -1; return ASE_OK;
    }
    ASIOError canSampleRate(ASIOSampleRate value) override { return value == rate ? ASE_OK : ASE_NoClock; }
    ASIOError getSampleRate(ASIOSampleRate* value) override { *value = rate; return ASE_OK; }
    ASIOError setSampleRate(ASIOSampleRate value) override { return canSampleRate(value); }
    ASIOError getClockSources(ASIOClockSource* clocks, long* count) override {
        if (*count < 1) return ASE_InvalidParameter;
        clocks[0] = {0,-1,-1,ASIOTrue,"Internal"};
        *count = 1; return ASE_OK;
    }
    ASIOError setClockSource(long source) override { return source == 0 ? ASE_OK : ASE_InvalidParameter; }
    ASIOError getSamplePosition(ASIOSamples* pos, ASIOTimeStamp* stamp) override {
        std::lock_guard<std::mutex> lock(timeLock);
        *pos = {ULONG(position >> 32), ULONG(position)};
        *stamp = {ULONG(timestamp >> 32), ULONG(timestamp)};
        return ASE_OK;
    }
    ASIOError getChannelInfo(ASIOChannelInfo* info) override {
        if (info->channel < 0 || info->channel >= long(info->isInput ? inputs : outputs)) return ASE_InvalidParameter;
        info->isActive = (info->isInput ? record : playback)[0][info->channel] != nullptr;
        info->channelGroup = 0;
        info->type = ASIOSTFloat32LSB;
        sprintf_s(info->name, "%s %ld", info->isInput ? "IN" : "OUT", info->channel + 1);
        return ASE_OK;
    }
    ASIOError createBuffers(ASIOBufferInfo* infos, long count, long size, ASIOCallbacks* callbacks) override {
        if (!console || !memory.empty()) return ASE_InvalidMode;
        if (!callbacks || !callbacks->bufferSwitch || !infos || count < 1 || count > 64 ||
            size < 64 || size > 2048 || (size & (size - 1))) return ASE_InvalidParameter;
        std::array<std::array<bool,32>,2> used{};
        for (long i = 0; i < count; ++i) {
            auto ch = infos[i].channelNum;
            bool in = infos[i].isInput != 0;
            if (ch < 0 || ch >= long(in ? inputs : outputs) || used[in][ch]) return ASE_InvalidParameter;
            used[in][ch] = true;
        }
        xusb::Lock lock(bus.mutex);
        if (!lock.held || !online()) return ASE_NotPresent;
        lease = CreateEventW(nullptr, TRUE, FALSE, xusb::clientName);
        if (!lease) return ASE_HWMalfunction;
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(lease); lease = nullptr; return ASE_InvalidMode;
        }
        try { memory.resize(size_t(size) * count * 2); }
        catch (...) { CloseHandle(lease); lease = nullptr; return ASE_NoMemory; }
        versionMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                            sizeof(DWORD), xusb::revisionMapping);
        auto version = versionMapping ? static_cast<DWORD*>(MapViewOfFile(versionMapping,
            FILE_MAP_WRITE, 0, 0, sizeof(DWORD))) : nullptr;
        if (version) {
            *version = xusb::driverRevision;
            UnmapViewOfFile(version);
        } else if (versionMapping) {
            // Diagnostics must not prevent the audio stream from opening.
            CloseHandle(versionMapping);
            versionMapping = nullptr;
        }
        frames = size; host = *callbacks;
        for (long i = 0; i < count; ++i) for (int half = 0; half < 2; ++half) {
            float* plane = memory.data() + (2*i + half) * size;
            (infos[i].isInput ? record : playback)[half][infos[i].channelNum] = plane;
            infos[i].buffers[half] = plane;
        }
        timeInfo = host.bufferSwitchTimeInfo && host.asioMessage &&
                   host.asioMessage(kAsioSupportsTimeInfo, 0, nullptr, nullptr);
        return ASE_OK;
    }
    ASIOError start() override {
        if (memory.empty() || worker.joinable()) return ASE_InvalidMode;
        xusb::Lock lock(bus.mutex);
        if (!lock.held || !online()) return ASE_NotPresent;
        bus.startStream(true, unsigned(frames));
        generation = bus.data->generation;
        {
            std::lock_guard<std::mutex> timeGuard(timeLock);
            position = timestamp = 0;
        }
        running = true;
        try { worker = std::thread(&Driver::process, this); }
        catch (...) {
            running = false;
            bus.stopStream();
            generation = bus.data->generation;
            return ASE_NoMemory;
        }
        return ASE_OK;
    }
    ASIOError stop() override {
        running = false;
        if (worker.joinable()) worker.join();
        if (lease) {
            xusb::Lock lock(bus.mutex);
            if (lock.held && online()) {
                bus.stopStream();
                generation = bus.data->generation;
            }
        }
        return ASE_OK;
    }
    ASIOError disposeBuffers() override {
        stop();
        memory.clear(); record = {}; playback = {};
        if (versionMapping) { CloseHandle(versionMapping); versionMapping = nullptr; }
        if (lease) { CloseHandle(lease); lease = nullptr; }
        return ASE_OK;
    }
    ASIOError controlPanel() override {
        MessageBoxW(nullptr,L"Set the sample rate and channel count in SETUP on the console.",L"X-USB ASIO Driver (Virtual)",MB_OK);
        return ASE_OK;
    }
    ASIOError future(long, void*) override { return ASE_NotPresent; }
    ASIOError outputReady() override { return ASE_NotPresent; }
};

class Factory final : public IClassFactory {
    std::atomic<ULONG> references{1};
public:
    Factory() { ++objects; }
    ~Factory() { --objects; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != IID_IClassFactory && id != IID_IUnknown) return E_NOINTERFACE;
        *out = static_cast<IClassFactory*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto remaining = --references;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* driver = new(std::nothrow) Driver;
        if (!driver) return E_OUTOFMEMORY;
        auto result = driver->QueryInterface(id, out);
        driver->Release(); return result;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override { objects += lock ? 1 : -1; return S_OK; }
};
}

STDAPI DllGetClassObject(REFCLSID cls, REFIID id, void** out) {
    if (cls != driverId) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new(std::nothrow) Factory;
    if (!factory) return E_OUTOFMEMORY;
    auto result = factory->QueryInterface(id, out);
    factory->Release(); return result;
}
STDAPI DllCanUnloadNow() { return objects ? S_FALSE : S_OK; }
