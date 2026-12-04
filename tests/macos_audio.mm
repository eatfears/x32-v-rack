#include "audio/physical_audio.h"
#include "platform/macos/dialogs.h"
#import <Cocoa/Cocoa.h>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
void check(bool value, const char *why) {
    if (!value)
        throw std::runtime_error(why);
}
} // namespace
int main() {
    @autoreleasepool {
        try {
            auto audio = std::make_unique<PhysicalAudio>();
            auto &devices = audio->devices(false);
            for (auto &device : devices) {
                check([NSString stringWithUTF8String:device.name.c_str()] != nil,
                      "RtAudio returned an audio device name that is not UTF-8.");
            }
            [NSApplication sharedApplication];
            auto popup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 300, 28) pullsDown:NO];
            nativePopupItem(popup, nativeDeviceText("USB interface"), 10);
            nativePopupItem(popup, nativeDeviceText("USB interface"), 20);
            check(popup.numberOfItems == 2, "Devices with identical names must remain separate menu items.");
            check([popup selectItemWithTag:20] && popup.selectedItem.tag == 20,
                  "Device IDs survive selection.");
            std::string invalid(1, char(0x80));
            check([NSString stringWithUTF8String:invalid.c_str()] == nil,
                  "Invalid UTF-8 regression fixture.");
            nativePopupItem(popup, nativeDeviceText(invalid), 30);
            nativePopupItem(popup, nil, 40);
            check(popup.lastItem.title.length > 0, "A malformed device name never creates a nil menu title.");
            for (auto &device : devices) {
                check(device.name != "X32 Rack Emulator: X-USB (Virtual)",
                      "The virtual card is excluded from physical devices.");
                nativePopupItem(popup, nativeDeviceText(device.name), device.ID);
                const auto &names = device.channelNames(nullptr, false);
                check(names.inputs.size() == device.inputChannels &&
                          names.outputs.size() == device.outputChannels,
                      "Channel name counts match the device.");
            }
            std::cout << devices.size() << " audio devices and popup selection passed\n";
            return 0;
        } catch (const std::exception &e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
}
