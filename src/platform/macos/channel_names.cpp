#include "audio/channel_names.h"
#include <CoreAudio/CoreAudio.h>

namespace {
std::string objectText(AudioObjectID id, AudioObjectPropertySelector selector) {
    CFStringRef label{};
    UInt32 size = sizeof(label);
    AudioObjectPropertyAddress address{selector, kAudioObjectPropertyScopeGlobal,
                                       kAudioObjectPropertyElementMain};
    if (AudioObjectGetPropertyData(id, &address, 0, nullptr, &size, &label) != noErr || !label)
        return {};
    auto capacity = CFStringGetMaximumSizeForEncoding(CFStringGetLength(label), kCFStringEncodingUTF8) + 1;
    std::string text(size_t(capacity), 0);
    bool converted = CFStringGetCString(label, text.data(), capacity, kCFStringEncodingUTF8);
    CFRelease(label);
    if (!converted)
        return {};
    text.resize(std::strlen(text.c_str()));
    return text;
}
unsigned channelCount(AudioDeviceID id, bool input) {
    AudioObjectPropertyAddress address{kAudioDevicePropertyStreamConfiguration,
                                       input ? kAudioObjectPropertyScopeInput
                                             : kAudioObjectPropertyScopeOutput,
                                       kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(id, &address, 0, nullptr, &size) != noErr)
        return 0;
    std::vector<char> storage(size);
    auto list = reinterpret_cast<AudioBufferList *>(storage.data());
    if (AudioObjectGetPropertyData(id, &address, 0, nullptr, &size, list) != noErr)
        return 0;
    unsigned count = 0;
    for (UInt32 i = 0; i < list->mNumberBuffers; ++i)
        count += list->mBuffers[i].mNumberChannels;
    return count;
}
AudioDeviceID nativeDevice(const AudioDevice &device) {
    // RtAudio 6 IDs are private counters, not AudioObjectIDs. Match an unambiguous endpoint.
    AudioObjectPropertyAddress address{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                       kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &size) != noErr)
        return 0;
    std::vector<AudioDeviceID> ids(size / sizeof(AudioDeviceID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, ids.data()) !=
        noErr)
        return 0;
    AudioDeviceID match = 0;
    for (auto id : ids) {
        // RtAudio prefixes the CoreAudio device name with its manufacturer.
        auto text = objectText(id, kAudioObjectPropertyManufacturer) + ": " +
                    objectText(id, kAudioObjectPropertyName);
        bool equal = device.name == text;
        if (!equal || channelCount(id, true) != device.inputChannels ||
            channelCount(id, false) != device.outputChannels)
            continue;
        if (match)
            return 0;
        match = id;
    }
    return match;
}
} // namespace
const AudioChannelNames &AudioDevice::channelNames(HWND, bool) {
    if (names)
        return *names;
    names.emplace();
    auto id = nativeDevice(*this);
    for (bool input : {true, false}) {
        auto &result = input ? names->inputs : names->outputs;
        for (unsigned i = 0; i < (input ? inputChannels : outputChannels); ++i) {
            AudioObjectPropertyAddress address{
                kAudioObjectPropertyElementName,
                input ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput, i + 1};
            CFStringRef label{};
            UInt32 size = sizeof(label);
            std::string name = std::to_string(i + 1);
            if (id && AudioObjectGetPropertyData(id, &address, 0, nullptr, &size, &label) == noErr && label) {
                char text[1024]{};
                if (CFStringGetCString(label, text, sizeof(text), kCFStringEncodingUTF8) && *text)
                    name += ". " + std::string(text);
                CFRelease(label);
            }
            result.push_back(std::move(name));
        }
    }
    return *names;
}
