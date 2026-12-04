#include "audio/xusb_bus.h"
#include <CoreAudio/AudioHardware.h>
#include <CoreAudio/AudioServerPlugIn.h>
#include <CoreFoundation/CFPlugInCOM.h>
#include <atomic>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <mutex>
#include <signal.h>
#include <vector>

namespace {
constexpr AudioObjectID plugin = kAudioObjectPlugInObject, device = 2, inputStream = 3, outputStream = 4;
constexpr UInt32 period = 512;
AudioServerPlugInHostRef host{};
xusb::Mapping bus;
std::atomic<UInt32> references{1}, clients{0}, rate{48000}, inputChannels{32}, outputChannels{32};
std::atomic<UInt64> epoch{0}, seed{1};
std::atomic<bool> pending{false}, inputActive{true}, outputActive{true};
dispatch_source_t timer{};
std::mutex configuration;
AudioServerPlugInDriverInterface interface{};
AudioServerPlugInDriverInterface *interfacePointer = &interface;
AudioServerPlugInDriverRef driver = &interfacePointer;

bool valid(AudioObjectID id) {
    return id == plugin || id == device || id == inputStream || id == outputStream;
}
unsigned channels(AudioObjectID id) {
    return id == inputStream ? inputChannels.load() : outputChannels.load();
}
bool consoleOnline() {
    return bus.data && bus.data->consolePid && (kill(bus.data->consolePid, 0) == 0 || errno == EPERM);
}
AudioStreamBasicDescription format(unsigned n, unsigned hz) {
    AudioStreamBasicDescription f{};
    f.mSampleRate = hz;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    f.mBytesPerPacket = f.mBytesPerFrame = n * sizeof(float);
    f.mFramesPerPacket = 1;
    f.mChannelsPerFrame = n;
    f.mBitsPerChannel = 32;
    return f;
}
UInt64 action(unsigned hz, unsigned in, unsigned out) {
    return UInt64(hz) | (UInt64(in) << 32) | (UInt64(out) << 40);
}
void request(unsigned hz, unsigned in, unsigned out) {
    if (!host || pending.exchange(true))
        return;
    auto a = action(hz, in, out);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
      if (host->RequestDeviceConfigurationChange(host, device, a, nullptr) != noErr)
          pending = false;
    });
}
void changed(AudioObjectID object, std::initializer_list<AudioObjectPropertySelector> selectors) {
    for (auto selector : selectors) {
        AudioObjectPropertyAddress address{selector, kAudioObjectPropertyScopeGlobal,
                                           kAudioObjectPropertyElementMain};
        host->PropertiesChanged(host, object, 1, &address);
    }
}
void monitor(void *) {
    if (!bus.data && !bus.open(true))
        return;
    unsigned hz = rate, in = inputChannels, out = outputChannels;
    {
        xusb::Lock lock(bus.mutex, true);
        if (!lock.held || !consoleOnline())
            return;
        auto &state = *bus.data;
        if ((state.rate != 44100 && state.rate != 48000) || state.inputs < 1 || state.inputs > 32 ||
            state.outputs < 1 || state.outputs > 32)
            return;
        hz = state.rate;
        in = state.inputs;
        out = state.outputs;
    }
    if (hz != rate || in != inputChannels || out != outputChannels)
        request(hz, in, out);
}
template <class T> std::vector<BYTE> bytes(const T &value) {
    const auto *p = reinterpret_cast<const BYTE *>(&value);
    return {p, p + sizeof(value)};
}
std::vector<BYTE> ids(std::initializer_list<AudioObjectID> values) {
    const auto *p = reinterpret_cast<const BYTE *>(values.begin());
    return {p, p + values.size() * sizeof(AudioObjectID)};
}
std::vector<BYTE> property(AudioObjectID id, const AudioObjectPropertyAddress &address, UInt32 qualifierSize,
                           const void *qualifier, bool retain, bool &found) {
    found = true;
    auto selector = address.mSelector;
    bool isInput = address.mScope == kAudioObjectPropertyScopeInput;
    auto text = [&](CFStringRef s) {
        if (retain)
            CFRetain(s);
        return bytes(s);
    };
    switch (selector) {
    case kAudioObjectPropertyBaseClass:
        return bytes(AudioClassID(kAudioObjectClassID));
    case kAudioObjectPropertyClass:
        return bytes(AudioClassID(id == plugin   ? kAudioPlugInClassID
                                  : id == device ? kAudioDeviceClassID
                                                 : kAudioStreamClassID));
    case kAudioObjectPropertyOwner:
        return bytes(AudioObjectID(id == plugin ? kAudioObjectUnknown : id == device ? plugin : device));
    case kAudioObjectPropertyName:
        return text(id == plugin        ? CFSTR("X32 Rack")
                    : id == device      ? CFSTR("X-USB (Virtual)")
                    : id == inputStream ? CFSTR("X-USB Console to DAW")
                                        : CFSTR("X-USB DAW to Console"));
    case kAudioObjectPropertyManufacturer:
        return text(CFSTR("X32 Rack Emulator"));
    case kAudioObjectPropertyOwnedObjects:
        if (id == plugin)
            return ids({device});
        if (id == device)
            return ids({inputStream, outputStream});
        return {};
    case kAudioObjectPropertyElementName:
        if (id == device && address.mElement > 0 &&
            address.mElement <= (isInput ? inputChannels : outputChannels)) {
            if (!retain)
                return bytes(CFStringRef(nullptr));
            auto s = CFStringCreateWithFormat(nullptr, nullptr, CFSTR("X-USB %02u"), address.mElement);
            return bytes(s);
        }
        break;
    }
    if (id == plugin)
        switch (selector) {
        case kAudioPlugInPropertyBundleID:
            return text(CFSTR("org.x32rack.xusb"));
        case kAudioPlugInPropertyDeviceList:
            return ids({device});
        case kAudioPlugInPropertyBoxList:
            return {};
        case kAudioPlugInPropertyResourceBundle:
            return text(CFSTR(""));
        case kAudioPlugInPropertyTranslateUIDToDevice: {
            AudioObjectID result = kAudioObjectUnknown;
            if (qualifierSize == sizeof(CFStringRef) && qualifier) {
                auto uid = *static_cast<const CFStringRef *>(qualifier);
                if (uid && CFEqual(uid, CFSTR("org.x32rack.xusb.device")))
                    result = device;
            }
            return bytes(result);
        }
        }
    if (id == device)
        switch (selector) {
        case kAudioDevicePropertyDeviceUID:
            return text(CFSTR("org.x32rack.xusb.device"));
        case kAudioDevicePropertyModelUID:
            return text(CFSTR("org.x32rack.xusb.model"));
        case kAudioDevicePropertyTransportType:
            return bytes(UInt32(kAudioDeviceTransportTypeVirtual));
        case kAudioDevicePropertyRelatedDevices:
            return ids({device});
        case kAudioDevicePropertyClockDomain:
            return bytes(UInt32(0));
        case kAudioDevicePropertyDeviceIsAlive:
            return bytes(UInt32(1));
        case kAudioDevicePropertyDeviceIsRunning:
            return bytes(UInt32(clients.load() > 0));
        case kAudioDevicePropertyDeviceCanBeDefaultDevice:
        case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice:
        case kAudioDevicePropertyIsHidden:
            return bytes(UInt32(0));
        case kAudioDevicePropertyLatency:
            return bytes(UInt32(2048));
        case kAudioDevicePropertySafetyOffset:
            return bytes(UInt32(0));
        case kAudioDevicePropertyStreams:
            if (address.mScope == kAudioObjectPropertyScopeGlobal)
                return ids({inputStream, outputStream});
            return ids({isInput ? inputStream : outputStream});
        case kAudioObjectPropertyControlList:
            return {};
        case kAudioDevicePropertyNominalSampleRate:
            return bytes(Float64(rate.load()));
        case kAudioDevicePropertyAvailableNominalSampleRates: {
            AudioValueRange values[] = {{44100, 44100}, {48000, 48000}};
            return bytes(values);
        }
        case kAudioDevicePropertyZeroTimeStampPeriod:
            return bytes(period);
        case kAudioDevicePropertyPreferredChannelsForStereo: {
            UInt32 pair[] = {1, 2};
            return bytes(pair);
        }
        case kAudioDevicePropertyPreferredChannelLayout: {
            AudioChannelLayout layout{};
            layout.mChannelLayoutTag = kAudioChannelLayoutTag_DiscreteInOrder |
                                       (isInput ? inputChannels.load() : outputChannels.load());
            return bytes(layout);
        }
        }
    if (id == inputStream || id == outputStream)
        switch (selector) {
        case kAudioStreamPropertyIsActive:
            return bytes(UInt32((id == inputStream ? inputActive : outputActive).load()));
        case kAudioStreamPropertyDirection:
            return bytes(UInt32(id == inputStream));
        case kAudioStreamPropertyTerminalType:
            return bytes(UInt32(id == inputStream ? kAudioStreamTerminalTypeMicrophone
                                                  : kAudioStreamTerminalTypeSpeaker));
        case kAudioStreamPropertyStartingChannel:
            return bytes(UInt32(1));
        case kAudioStreamPropertyLatency:
            return bytes(UInt32(0));
        case kAudioStreamPropertyVirtualFormat:
        case kAudioStreamPropertyPhysicalFormat:
            return bytes(format(channels(id), rate));
        case kAudioStreamPropertyAvailableVirtualFormats:
        case kAudioStreamPropertyAvailablePhysicalFormats: {
            AudioStreamRangedDescription values[] = {{format(channels(id), 44100), {44100, 44100}},
                                                     {format(channels(id), 48000), {48000, 48000}}};
            return bytes(values);
        }
        }
    found = false;
    return {};
}
OSStatus start(AudioServerPlugInDriverRef, AudioObjectID id, UInt32) {
    if (id != device)
        return kAudioHardwareBadObjectError;
    if (clients.fetch_add(1) == 0) {
        epoch = mach_absolute_time();
        ++seed;
        if (bus.data) {
            xusb::Lock lock(bus.mutex);
            if (lock.held) {
                bus.data->playback.clear();
                bus.data->record.clear();
                bus.data->hostFrames = 0;
                bus.data->streaming = consoleOnline();
            }
        }
    }
    return noErr;
}
OSStatus stop(AudioServerPlugInDriverRef, AudioObjectID id, UInt32) {
    if (id != device)
        return kAudioHardwareBadObjectError;
    auto n = clients.load();
    while (n && !clients.compare_exchange_weak(n, n - 1)) {
    }
    if (n == 1 && bus.data) {
        xusb::Lock lock(bus.mutex);
        if (lock.held)
            bus.data->streaming = false;
    }
    return noErr;
}
OSStatus io(AudioServerPlugInDriverRef, AudioObjectID id, AudioObjectID stream, UInt32, UInt32 operation,
            UInt32 frames, const AudioServerPlugInIOCycleInfo *, void *main, void *) {
    if (id != device || (stream != inputStream && stream != outputStream))
        return kAudioHardwareBadObjectError;
    if (!main || frames > xusb::capacity)
        return kAudioHardwareIllegalOperationError;
    auto data = static_cast<float *>(main);
    unsigned n = channels(stream);
    bool read = operation == kAudioServerPlugInIOOperationReadInput;
    if (read)
        std::fill_n(data, size_t(n) * frames, 0.f);
    if (!read && operation != kAudioServerPlugInIOOperationWriteMix)
        return noErr;
    if ((read && !inputActive) || (!read && !outputActive))
        return noErr;
    if (!bus.data)
        return noErr;
    xusb::Lock lock(bus.mutex, true);
    if (!lock.held)
        return noErr;
    auto &state = *bus.data;
    if (!consoleOnline() || state.rate != rate || state.inputs != inputChannels ||
        state.outputs != outputChannels) {
        state.streaming = false;
        return noErr;
    }
    // The console can reconnect while a DAW keeps this device open.
    state.streaming = clients.load() > 0;
    if (!state.streaming)
        return noErr;
    // Copy interleaved HAL buffers directly into the planar shared rings.
    state.hostFrames = static_cast<std::uint16_t>(frames);
    auto &ring = read ? state.record : state.playback;
    if (ring.first >= xusb::capacity || ring.count > xusb::capacity) {
        ring.clear();
        return noErr;
    }
    if (read) {
        unsigned available = std::min(frames, ring.count);
        for (unsigned f = 0; f < available; ++f)
            for (unsigned c = 0; c < n; ++c)
                data[f * n + c] = ring.data[c][(ring.first + f) % xusb::capacity];
        ring.first = (ring.first + available) % xusb::capacity;
        ring.count -= available;
    } else {
        unsigned discard = ring.count + frames > xusb::capacity ? ring.count + frames - xusb::capacity : 0;
        ring.first = (ring.first + discard) % xusb::capacity;
        ring.count -= discard;
        unsigned end = (ring.first + ring.count) % xusb::capacity;
        for (unsigned f = 0; f < frames; ++f)
            for (unsigned c = 0; c < xusb::channels; ++c)
                ring.data[c][(end + f) % xusb::capacity] = c < n ? data[f * n + c] : 0.f;
        ring.count += frames;
    }
    return noErr;
}
struct InterfaceSetup {
    InterfaceSetup() {
        interface.QueryInterface = [](void *, REFIID uuid, LPVOID *out) -> HRESULT {
            if (!out)
                return E_POINTER;
            *out = nullptr;
            auto id = CFUUIDCreateFromUUIDBytes(nullptr, uuid);
            bool yes = CFEqual(id, IUnknownUUID) || CFEqual(id, kAudioServerPlugInDriverInterfaceUUID);
            CFRelease(id);
            if (!yes)
                return E_NOINTERFACE;
            ++references;
            *out = driver;
            return S_OK;
        };
        interface.AddRef = [](void *) -> ULONG { return ++references; };
        interface.Release = [](void *) -> ULONG {
            auto n = references.load();
            while (n && !references.compare_exchange_weak(n, n - 1)) {
            }
            return n ? n - 1 : 0;
        };
        interface.Initialize = [](AudioServerPlugInDriverRef, AudioServerPlugInHostRef h) -> OSStatus {
            host = h;
            bus.open(true);
            epoch = mach_absolute_time();
            timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                                           dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0));
            dispatch_source_set_event_handler_f(timer, monitor);
            dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, 0), NSEC_PER_SEC / 4,
                                      NSEC_PER_MSEC * 20);
            dispatch_resume(timer);
            return noErr;
        };
        interface.CreateDevice = [](AudioServerPlugInDriverRef, CFDictionaryRef,
                                    const AudioServerPlugInClientInfo *, AudioObjectID *) -> OSStatus {
            return kAudioHardwareUnsupportedOperationError;
        };
        interface.DestroyDevice = [](AudioServerPlugInDriverRef, AudioObjectID) -> OSStatus {
            return kAudioHardwareUnsupportedOperationError;
        };
        interface.AddDeviceClient = [](AudioServerPlugInDriverRef, AudioObjectID id,
                                       const AudioServerPlugInClientInfo *) -> OSStatus {
            return id == device ? noErr : kAudioHardwareBadObjectError;
        };
        interface.RemoveDeviceClient = interface.AddDeviceClient;
        interface.PerformDeviceConfigurationChange = [](AudioServerPlugInDriverRef, AudioObjectID id,
                                                        UInt64 a, void *) -> OSStatus {
            if (id != device)
                return kAudioHardwareBadObjectError;
            unsigned hz = unsigned(a & 0xffffffff), in = unsigned((a >> 32) & 255),
                     out = unsigned((a >> 40) & 255);
            if ((hz != 44100 && hz != 48000) || in < 1 || in > 32 || out < 1 || out > 32) {
                pending = false;
                return kAudioHardwareIllegalOperationError;
            }
            {
                std::lock_guard<std::mutex> lock(configuration);
                rate = hz;
                inputChannels = in;
                outputChannels = out;
                epoch = mach_absolute_time();
                ++seed;
            }
            pending = false;
            changed(device, {kAudioDevicePropertyNominalSampleRate, kAudioDevicePropertyStreams});
            for (auto stream : {inputStream, outputStream})
                changed(stream, {kAudioStreamPropertyVirtualFormat, kAudioStreamPropertyPhysicalFormat,
                                 kAudioStreamPropertyAvailableVirtualFormats,
                                 kAudioStreamPropertyAvailablePhysicalFormats});
            return noErr;
        };
        interface.AbortDeviceConfigurationChange = [](AudioServerPlugInDriverRef, AudioObjectID, UInt64,
                                                      void *) -> OSStatus {
            pending = false;
            return noErr;
        };
        interface.HasProperty = [](AudioServerPlugInDriverRef, AudioObjectID id, pid_t,
                                   const AudioObjectPropertyAddress *a) -> Boolean {
            if (!valid(id) || !a)
                return false;
            bool found;
            property(id, *a, 0, nullptr, false, found);
            return found;
        };
        interface.IsPropertySettable = [](AudioServerPlugInDriverRef, AudioObjectID id, pid_t,
                                          const AudioObjectPropertyAddress *a, Boolean *out) -> OSStatus {
            if (!out || !a)
                return kAudioHardwareIllegalOperationError;
            bool found;
            property(id, *a, 0, nullptr, false, found);
            if (!valid(id) || !found)
                return kAudioHardwareUnknownPropertyError;
            *out = (id == device && a->mSelector == kAudioDevicePropertyNominalSampleRate) ||
                   ((id == inputStream || id == outputStream) &&
                    (a->mSelector == kAudioStreamPropertyVirtualFormat ||
                     a->mSelector == kAudioStreamPropertyPhysicalFormat ||
                     a->mSelector == kAudioStreamPropertyIsActive));
            return noErr;
        };
        interface.GetPropertyDataSize = [](AudioServerPlugInDriverRef, AudioObjectID id, pid_t,
                                           const AudioObjectPropertyAddress *a, UInt32 qsize, const void *q,
                                           UInt32 *out) -> OSStatus {
            if (!valid(id))
                return kAudioHardwareBadObjectError;
            if (!a || !out)
                return kAudioHardwareIllegalOperationError;
            bool found;
            auto data = property(id, *a, qsize, q, false, found);
            if (!found)
                return kAudioHardwareUnknownPropertyError;
            *out = UInt32(data.size());
            return noErr;
        };
        interface.GetPropertyData = [](AudioServerPlugInDriverRef, AudioObjectID id, pid_t,
                                       const AudioObjectPropertyAddress *a, UInt32 qsize, const void *q,
                                       UInt32 size, UInt32 *written, void *out) -> OSStatus {
            if (!valid(id))
                return kAudioHardwareBadObjectError;
            if (!a || !written)
                return kAudioHardwareIllegalOperationError;
            bool found;
            auto expected = property(id, *a, qsize, q, false, found);
            if (!found)
                return kAudioHardwareUnknownPropertyError;
            if (size < expected.size())
                return kAudioHardwareBadPropertySizeError;
            if (!out && !expected.empty())
                return kAudioHardwareIllegalOperationError;
            auto data = property(id, *a, qsize, q, true, found);
            if (!data.empty())
                std::memcpy(out, data.data(), data.size());
            *written = UInt32(data.size());
            return noErr;
        };
        interface.SetPropertyData = [](AudioServerPlugInDriverRef ref, AudioObjectID id, pid_t pid,
                                       const AudioObjectPropertyAddress *a, UInt32, const void *, UInt32 size,
                                       const void *data) -> OSStatus {
            Boolean settable = false;
            auto error = interface.IsPropertySettable(ref, id, pid, a, &settable);
            if (error)
                return error;
            if (!settable || !data)
                return kAudioHardwareIllegalOperationError;
            if (a->mSelector == kAudioStreamPropertyIsActive) {
                if (size != sizeof(UInt32))
                    return kAudioHardwareBadPropertySizeError;
                (id == inputStream ? inputActive : outputActive) = *static_cast<const UInt32 *>(data) != 0;
                return noErr;
            }
            Float64 hz;
            if (id == device) {
                if (size != sizeof(hz))
                    return kAudioHardwareBadPropertySizeError;
                hz = *static_cast<const Float64 *>(data);
            } else {
                if (size != sizeof(AudioStreamBasicDescription))
                    return kAudioHardwareBadPropertySizeError;
                const auto &f = *static_cast<const AudioStreamBasicDescription *>(data);
                auto expected = format(channels(id), unsigned(f.mSampleRate));
                if (f.mFormatID != expected.mFormatID || f.mFormatFlags != expected.mFormatFlags ||
                    f.mChannelsPerFrame != expected.mChannelsPerFrame || f.mBitsPerChannel != 32 ||
                    f.mBytesPerFrame != expected.mBytesPerFrame ||
                    f.mBytesPerPacket != expected.mBytesPerPacket || f.mFramesPerPacket != 1)
                    return kAudioDeviceUnsupportedFormatError;
                hz = f.mSampleRate;
            }
            if (hz != 44100 && hz != 48000)
                return kAudioHardwareIllegalOperationError;
            if (bus.data) {
                xusb::Lock lock(bus.mutex);
                if (consoleOnline() && hz != bus.data->rate)
                    return kAudioHardwareIllegalOperationError;
            }
            if (hz != rate)
                request(unsigned(hz), inputChannels, outputChannels);
            return noErr;
        };
        interface.StartIO = start;
        interface.StopIO = stop;
        interface.GetZeroTimeStamp = [](AudioServerPlugInDriverRef, AudioObjectID id, UInt32, Float64 *sample,
                                        UInt64 *hostTime, UInt64 *outSeed) -> OSStatus {
            if (id != device)
                return kAudioHardwareBadObjectError;
            if (!sample || !hostTime || !outSeed)
                return kAudioHardwareIllegalOperationError;
            mach_timebase_info_data_t info{};
            mach_timebase_info(&info);
            double ticksPerFrame = 1e9 * info.denom / info.numer / rate.load();
            auto start = epoch.load();
            auto now = mach_absolute_time();
            UInt64 periods = UInt64((now - start) / (period * ticksPerFrame));
            *sample = Float64(periods * period);
            *hostTime = start + UInt64(periods * period * ticksPerFrame);
            *outSeed = seed;
            return noErr;
        };
        interface.WillDoIOOperation = [](AudioServerPlugInDriverRef, AudioObjectID id, UInt32, UInt32 op,
                                         Boolean *will, Boolean *inPlace) -> OSStatus {
            if (id != device)
                return kAudioHardwareBadObjectError;
            if (will)
                *will = op == kAudioServerPlugInIOOperationReadInput ||
                        op == kAudioServerPlugInIOOperationWriteMix;
            if (inPlace)
                *inPlace = true;
            return noErr;
        };
        interface.BeginIOOperation = [](AudioServerPlugInDriverRef, AudioObjectID id, UInt32, UInt32, UInt32,
                                        const AudioServerPlugInIOCycleInfo *) -> OSStatus {
            return id == device ? noErr : kAudioHardwareBadObjectError;
        };
        interface.EndIOOperation = interface.BeginIOOperation;
        interface.DoIOOperation = io;
    }
} setup;
} // namespace
extern "C" __attribute__((visibility("default"))) void *X32UsbFactory(CFAllocatorRef, CFUUIDRef type) {
    if (!type || !CFEqual(type, kAudioServerPlugInTypeUUID))
        return nullptr;
    ++references;
    return driver;
}
