#pragma once
#include "audio/xusb_version.h"
#include <filesystem>
#include <string>

namespace xusb {
struct DriverStatus {
    bool installed = false;
    unsigned installedRevision = 0;
    bool loaded = false;
    unsigned loadedRevision = 0;
    bool unavailable = false;
};
// Metadata only: never load or initialize the installed driver to inspect it.
DriverStatus driverFileStatus(const std::filesystem::path& path);
DriverStatus probeDriverStatus();
inline std::wstring driverWarning(const DriverStatus& status) {
    if (status.unavailable) return L"X-USB: cannot check USB driver version";
    if ((status.installed && status.installedRevision < driverRevision) ||
        (!status.installed && status.loaded && status.loadedRevision < driverRevision))
        return L"X-USB: UPDATE USB DRIVER";
    if (status.loaded && status.loadedRevision < driverRevision) {
#ifdef _WIN32
        return L"X-USB: driver updated - restart DAW";
#else
        return L"X-USB: driver updated - restart CoreAudio";
#endif
    }
    return {};
}
}
