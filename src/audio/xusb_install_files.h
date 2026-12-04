#pragma once
#include <filesystem>
#include <string>

namespace xusb {
inline constexpr wchar_t driverFile[] = L"X32UsbAsio.dll";

inline bool installedDriverFile(const std::filesystem::path& path, const std::filesystem::path& folder) {
    if (_wcsicmp(path.parent_path().c_str(), folder.c_str())) return false;
    auto name = path.filename().wstring();
    if (!_wcsicmp(name.c_str(), driverFile)) return true;
    constexpr wchar_t prefix[] = L"X32UsbAsio-";
    constexpr size_t length = sizeof(prefix) / sizeof(wchar_t) - 1;
    return name.size() > length + 4 && !_wcsnicmp(name.c_str(), prefix, length) &&
           name.find_first_not_of(L"0123456789", length) == name.size() - 4 &&
           !_wcsicmp(name.c_str() + name.size() - 4, L".dll");
}

// Keep the registered image intact until the complete replacement is ready.
inline std::filesystem::path stageDriver(const std::filesystem::path& source,
                                         const std::filesystem::path& folder,
                                         const std::filesystem::path& registered) {
    std::filesystem::create_directories(folder);
    for (unsigned slot = 0; ; ++slot) {
        auto path = folder / (slot ? L"X32UsbAsio-" + std::to_wstring(slot) + L".dll" : driverFile);
        if (_wcsicmp(path.c_str(), registered.c_str()) &&
            std::filesystem::copy_file(source, path, std::filesystem::copy_options::skip_existing))
            return path;
    }
}

inline void removeOldDrivers(const std::filesystem::path& folder, const std::filesystem::path& keep,
                             bool uninstall) {
    if (!std::filesystem::exists(folder)) return;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        const auto& path = entry.path();
        if (!installedDriverFile(path, folder) || !_wcsicmp(path.c_str(), keep.c_str()) ||
            !entry.is_regular_file()) continue;
        std::error_code error;
        std::filesystem::remove(path, error);
        // A running host may keep an older image mapped until its next restart.
        if (uninstall && error) throw std::filesystem::filesystem_error("Remove driver", path, error);
    }
}
}
