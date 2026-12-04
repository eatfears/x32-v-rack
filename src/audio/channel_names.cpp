#include "channel_names.h"
#include <audioclient.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <include/iasiodrv.h>
#include <include/asiolist.h>
#include <algorithm>

namespace {
AudioChannelNames asioNames(HWND owner, const RtAudio::DeviceInfo& device) {
    AsioDriverList drivers;
    for (int i = 0; i < drivers.asioGetNumDev(); ++i) {
        char name[32]{}; // RtAudio uses the SDK's 32-byte display names.
        if (drivers.asioGetDriverName(i, name, sizeof(name)) || device.name != name) continue;
        void* instance{};
        if (drivers.asioOpenDriver(i, &instance)) return {};
        auto* driver = static_cast<IASIO*>(instance); // Released by AsioDriverList.
        if (!driver->init(owner)) return {};
        AudioChannelNames result;
        for (bool input : {true, false}) {
            auto& names = input ? result.inputs : result.outputs;
            names.resize(input ? device.inputChannels : device.outputChannels);
            for (size_t ch = 0; ch < names.size(); ++ch) {
                ASIOChannelInfo info{};
                info.isInput = input;
                info.channel = static_cast<long>(ch);
                if (driver->getChannelInfo(&info) == ASE_OK)
                    names[ch].assign(info.name, std::find(std::begin(info.name), std::end(info.name), '\0'));
            }
        }
        return result;
    }
    return {};
}

using Microsoft::WRL::ComPtr;

std::vector<std::string> speakerNames(IMMDevice* endpoint, unsigned channels) {
    ComPtr<IAudioClient> client;
    if (FAILED(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(client.GetAddressOf())))) return {};
    WAVEFORMATEX* format{};
    if (FAILED(client->GetMixFormat(&format))) return {};
    DWORD mask{};
    if (format->nChannels == channels && format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        format->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
        mask = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(format)->dwChannelMask;
    CoTaskMemFree(format);
    // WAVEFORMATEXTENSIBLE orders channels by ascending set bit.
    static constexpr const char* speakers[] = {
        "Front Left", "Front Right", "Front Center", "LFE", "Back Left", "Back Right",
        "Front Left of Center", "Front Right of Center", "Back Center", "Side Left",
        "Side Right", "Top Center", "Top Front Left", "Top Front Center", "Top Front Right",
        "Top Back Left", "Top Back Center", "Top Back Right"
    };
    std::vector<std::string> names;
    for (unsigned bit = 0; mask; ++bit, mask >>= 1)
        if (mask & 1) names.emplace_back(bit < std::size(speakers) ? speakers[bit] : "");
    if (names.size() != channels) names.clear();
    return names;
}

AudioChannelNames wasapiNames(const RtAudio::DeviceInfo& device) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(enumerator.GetAddressOf())))) return {};
    const bool input = device.inputChannels != 0;
    ComPtr<IMMDeviceCollection> devices;
    if (FAILED(enumerator->EnumAudioEndpoints(input ? eCapture : eRender, DEVICE_STATE_ACTIVE,
                                              devices.GetAddressOf()))) return {};
    UINT count{};
    if (FAILED(devices->GetCount(&count))) return {};
    std::wstring name(device.name.size() + 1, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, device.name.c_str(), -1,
                             name.data(), static_cast<int>(name.size()))) return {};
    ComPtr<IMMDevice> match;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> endpoint;
        ComPtr<IPropertyStore> properties;
        if (FAILED(devices->Item(i, endpoint.GetAddressOf())) ||
            FAILED(endpoint->OpenPropertyStore(STGM_READ, properties.GetAddressOf()))) continue;
        PROPVARIANT value{};
        bool matches = SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) &&
                       value.vt == VT_LPWSTR && value.pwszVal && wcscmp(name.c_str(), value.pwszVal) == 0;
        PropVariantClear(&value);
        if (!matches) continue;
        if (match) return {}; // RtAudio does not expose a WASAPI endpoint ID to disambiguate.
        match = std::move(endpoint);
    }
    AudioChannelNames result;
    if (match)
        (input ? result.inputs : result.outputs) =
            speakerNames(match.Get(), input ? device.inputChannels : device.outputChannels);
    return result;
}
}

const AudioChannelNames& AudioDevice::channelNames(HWND owner, bool asio) {
    if (!names) names = asio ? asioNames(owner, *this) : wasapiNames(*this);
    return *names;
}
