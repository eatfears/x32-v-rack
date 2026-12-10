#pragma once
#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <filesystem>
#include <string>
inline NSString *nativeDeviceText(const std::string &value) {
    NSString *text = [[NSString alloc] initWithBytes:value.data()
                                              length:value.size()
                                            encoding:NSUTF8StringEncoding];
    if (!text)
        text = [[NSString alloc] initWithBytes:value.data()
                                        length:value.size()
                                      encoding:NSISOLatin1StringEncoding];
    return text.length ? text : @"Unnamed audio device";
}
inline void nativePopupItem(NSPopUpButton *popup, NSString *title, NSInteger tag) {
    // Explicit items preserve separate device IDs even when names are identical.
    auto item = [[NSMenuItem alloc] initWithTitle:title ?: @"Unnamed item" action:nil keyEquivalent:@""];
    item.tag = tag;
    [popup.menu addItem:item];
}
inline NSString *nativeText(const std::wstring &value) {
    return [[NSString alloc] initWithBytes:value.data()
                                    length:value.size() * sizeof(wchar_t)
                                  encoding:NSUTF32LittleEndianStringEncoding];
}
inline void nativeError(const std::exception &e) {
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"X32 Rack";
    alert.informativeText = [NSString stringWithUTF8String:e.what()] ?: @"Unknown error";
    alert.alertStyle = NSAlertStyleWarning;
    [alert runModal];
}
inline std::filesystem::path nativeChoose(bool save, NSArray<NSString *> *extensions, bool folder = false,
                                          const std::wstring& suggestedName = {},
                                          const std::filesystem::path& directory = {}) {
    NSSavePanel *panel = save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
    if (!directory.empty())
        panel.directoryURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:directory.c_str()] isDirectory:YES];
    if (save && !suggestedName.empty()) panel.nameFieldStringValue = nativeText(suggestedName);
    if (!save) {
        NSOpenPanel *open = (NSOpenPanel *)panel;
        open.canChooseFiles = !folder;
        open.canChooseDirectories = folder;
        open.allowsMultipleSelection = NO;
    }
    if (extensions.count && !folder) {
        NSMutableArray<UTType *> *types = [NSMutableArray array];
        for (NSString *ext in extensions) {
            auto type = [UTType typeWithFilenameExtension:ext conformingToType:UTTypeData];
            if (type) [types addObject:type];
        }
        panel.allowedContentTypes = types;
        panel.allowsOtherFileTypes = NO;
    }
    return [panel runModal] == NSModalResponseOK ? std::filesystem::path(panel.URL.fileSystemRepresentation)
                                                 : std::filesystem::path{};
}
