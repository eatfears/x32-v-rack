#include "audio/xusb_driver_status.h"
#include <fstream>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
}
int main(int argc, char** argv) {
    try {
        using namespace xusb;
        check(driverWarning({}).empty(), "no obsolete driver when none is installed");
        for (auto old : {0u, driverRevision - 1})
            check(driverWarning({true, old}).find(L"UPDATE USB DRIVER") != std::wstring::npos,
                  "legacy and older installed drivers need an update even without a DAW");
        check(driverWarning({true, driverRevision}).empty(), "current idle driver needs no warning");
        check(driverWarning({true, driverRevision + 1, true, driverRevision + 1}).empty(), "newer driver is not outdated");
        check(driverWarning({true, driverRevision, true, driverRevision - 1}) ==
#ifdef _WIN32
              L"X-USB: driver updated - restart DAW",
#else
              L"X-USB: driver updated - restart CoreAudio",
#endif
              "old loaded driver needs restart after installation is updated");
        check(driverWarning({true, driverRevision, true, driverRevision}).empty(), "restart clears warning");
        check(driverWarning({true, 0, false, 0, true}).find(L"cannot check") != std::wstring::npos,
              "probe error is not an outdated version");
        check(argc >= 2, "built driver path");
        const auto built = driverFileStatus(argv[1]);
        check(built.installed && !built.unavailable && built.installedRevision == driverRevision,
              "built driver metadata matches app requirement");
#ifndef _WIN32
        const auto fixture = std::filesystem::temp_directory_path() /
            ("x32-driver-metadata-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".driver");
        std::filesystem::create_directories(fixture / "Contents");
        auto write = [&](const char* value) {
            std::ofstream file(fixture / "Contents/Info.plist");
            file << "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>" << value << "</dict></plist>";
        };
        write("<key>CFBundleVersion</key><string>0.1.0</string>");
        check(driverWarning(driverFileStatus(fixture)).find(L"UPDATE USB DRIVER") != std::wstring::npos,
              "old package version without driver revision is detected");
        write("<key>X32UsbDriverRevision</key><integer>999</integer>");
        check(driverWarning(driverFileStatus(fixture)).empty(), "updated plist is read without a stale bundle cache");
        std::filesystem::remove_all(fixture);
#endif
        const auto live = probeDriverStatus();
        std::wcout << L"Installed revision: " << live.installedRevision << L", loaded revision: "
                   << live.loadedRevision << L"; " << driverWarning(live) << L'\n';
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
