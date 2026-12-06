#include "xusb_driver_status.h"
#include <vector>
#include <cwchar>
#ifdef _WIN32
#include "xusb_registration.h"
#include <winver.h>
#else
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace xusb {
DriverStatus driverFileStatus(const std::filesystem::path& path) {
    DriverStatus status;
    std::error_code error;
    status.installed = std::filesystem::exists(path, error);
    if (error) { status.unavailable = true; return status; }
    if (!status.installed) return status;
#ifdef _WIN32
    DWORD ignored{};
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size) {
        const auto code = GetLastError();
        status.unavailable = code != ERROR_RESOURCE_DATA_NOT_FOUND && code != ERROR_RESOURCE_TYPE_NOT_FOUND &&
                             code != ERROR_RESOURCE_NAME_NOT_FOUND && code != ERROR_RESOURCE_LANG_NOT_FOUND;
        return status;
    }
    std::vector<BYTE> data(size);
    VS_FIXEDFILEINFO* info{};
    UINT bytes{};
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()) ||
        !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &bytes) ||
        bytes < sizeof(*info) || info->dwSignature != 0xfeef04bd) status.unavailable = true;
    else status.installedRevision = HIWORD(info->dwFileVersionMS);
#else
    const auto file = path / "Contents/Info.plist";
    auto url = CFURLCreateFromFileSystemRepresentation(nullptr,
        reinterpret_cast<const UInt8*>(file.c_str()), file.native().size(), false);
    auto stream = url ? CFReadStreamCreateWithFile(nullptr, url) : nullptr;
    CFPropertyListRef plist = nullptr;
    if (stream && CFReadStreamOpen(stream))
        plist = CFPropertyListCreateWithStream(nullptr, stream, 0, kCFPropertyListImmutable, nullptr, nullptr);
    if (plist && CFGetTypeID(plist) == CFDictionaryGetTypeID()) {
        auto value = CFDictionaryGetValue(static_cast<CFDictionaryRef>(plist), CFSTR("X32UsbDriverRevision"));
        if (value) {
            int revision = 0;
            if (CFGetTypeID(value) != CFNumberGetTypeID() ||
                !CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberIntType, &revision) || revision < 0)
                status.unavailable = true;
            else status.installedRevision = unsigned(revision);
        }
        // Missing revision identifies drivers built before version diagnostics.
    } else status.unavailable = true;
    if (plist) CFRelease(plist);
    if (stream) { CFReadStreamClose(stream); CFRelease(stream); }
    if (url) CFRelease(url);
#endif
    return status;
}

DriverStatus probeDriverStatus() {
#ifdef _WIN32
    DriverStatus status;
    wchar_t path[32768]{};
    DWORD size = sizeof(path);
    const auto key = std::wstring(classKey) + L"\\InprocServer32";
    const auto result = RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), nullptr, RRF_RT_REG_SZ,
                                     nullptr, path, &size);
    if (result == ERROR_SUCCESS) status = driverFileStatus(path);
    else if (result != ERROR_FILE_NOT_FOUND && result != ERROR_PATH_NOT_FOUND) status.unavailable = true;
    for (auto name : {L"Local\\X32Rack.XUSB.Client.v1", L"Local\\X32Rack.XUSB.Client.v2", L"Local\\X32Rack.XUSB.Client.v3", L"Local\\X32Rack.XUSB.Client.v4"}) {
        HANDLE client = OpenEventW(SYNCHRONIZE, FALSE, name);
        if (!client) continue;
        status.loaded = true;
        CloseHandle(client);
        if (name[std::wcslen(name) - 1] != L'4') break;
        HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, revisionMapping);
        if (mapping) {
            auto revision = static_cast<const DWORD*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(DWORD)));
            if (revision) { status.loadedRevision = *revision; UnmapViewOfFile(revision); }
            CloseHandle(mapping);
        }
    }
#else
    auto status = driverFileStatus("/Library/Audio/Plug-Ins/HAL/X32Usb.driver");
    CFStringRef uid = CFSTR("org.x32rack.xusb.device");
    AudioDeviceID device = kAudioObjectUnknown;
    AudioObjectPropertyAddress address{kAudioHardwarePropertyTranslateUIDToDevice,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 size = sizeof(device);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, sizeof(uid), &uid, &size, &device) != noErr) {
        // An offline audio service cannot invalidate an already known obsolete installation.
        if (!status.installed || status.installedRevision >= driverRevision) status.unavailable = true;
        return status;
    }
    if (device != kAudioObjectUnknown) {
        status.loaded = true;
        address.mSelector = revisionProperty;
        if (AudioObjectHasProperty(device, &address)) {
            CFPropertyListRef value = nullptr;
            size = sizeof(value);
            const auto result = AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &value);
            int revision = 0;
            if (result != noErr || size != sizeof(value) || !value ||
                CFGetTypeID(value) != CFNumberGetTypeID() ||
                !CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberIntType, &revision) || revision < 0)
                status.unavailable = true;
            else status.loadedRevision = unsigned(revision);
            if (value) CFRelease(value);
        }
    }
#endif
    return status;
}
}
