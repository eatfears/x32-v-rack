#include "audio/physical_audio.h"
#include "dialogs.h"
#include "ui/input_files.h"
#import <Cocoa/Cocoa.h>
#include <map>
namespace {
constexpr int usbPair = x32::socketCount, lastPort = usbPair + 5;
struct Group {
    int first;
    const char *name;
};
constexpr Group groups[] = {{x32::xlrIn, "Local inputs"},
                            {x32::xlrOut, "Local outputs"},
                            {x32::aesInA, "AES50 A inputs"},
                            {x32::aesInB, "AES50 B inputs"},
                            {x32::cardIn, "Card inputs (debug)"},
                            {x32::aesOutA, "AES50 A outputs"},
                            {x32::aesOutB, "AES50 B outputs"},
                            {x32::cardOut, "Card outputs (debug)"},
                            {x32::p16Out, "Ultranet"},
                            {usbPair, "USB and FX returns"}};
struct Editor {
    PhysicalAudio &audio;
    PortSetup staged;
    decltype(Settings::files) files;
    std::map<int, ClipPair> clips;
    int port;
};
NSTextField *label(NSView *parent, NSString *text, NSRect frame) {
    auto field = [NSTextField labelWithString:text];
    field.frame = frame;
    [parent addSubview:field];
    return field;
}
NSPopUpButton *popup(NSView *parent, NSRect frame, id target, SEL action) {
    auto p = [[NSPopUpButton alloc] initWithFrame:frame pullsDown:NO];
    p.target = target;
    p.action = action;
    [parent addSubview:p];
    return p;
}
void add(NSPopUpButton *p, NSString *name, NSInteger tag) { nativePopupItem(p, name, tag); }
} // namespace
@interface X32Connections : NSObject {
  @public
    std::unique_ptr<Editor> editor;
}
@property NSPopUpButton *inputDevice;
@property NSPopUpButton *outputDevice;
@property NSPopUpButton *group;
@property NSPopUpButton *port;
@property NSPopUpButton *channel;
@property NSPopUpButton *pair;
@property NSTextField *file;
@property NSTextField *pairLabel;
@property NSButton *choose;
@property NSButton *clear;
- (void)refresh;
@end
@implementation X32Connections
- (void)device:(id)sender {
    auto &e = *editor;
    bool input = sender == self.inputDevice;
    auto id = unsigned([(NSPopUpButton *)sender selectedItem].tag);
    auto &current = input ? e.staged.inputDevice : e.staged.outputDevice;
    if (current == id)
        return;
    current = id;
    auto &name = input ? e.staged.inputName : e.staged.outputName;
    name.clear();
    for (const auto &d : e.audio.devices(false))
        if (d.ID == id)
            name = d.name;
    for (int p = 0; p < x32::socketCount; ++p)
        if (x32::captureSocket(p) == input)
            e.staged.cables.unplug(p);
    [self refresh];
}
- (void)groupChanged:(id)sender {
    (void)sender;
    editor->port = groups[self.group.indexOfSelectedItem].first;
    [self refresh];
}
- (void)portChanged:(id)sender {
    (void)sender;
    editor->port = int(self.port.selectedItem.tag);
    [self refresh];
}
- (void)channelChanged:(id)sender {
    (void)sender;
    editor->staged.cables.assign(editor->port, int(self.channel.selectedItem.tag));
    [self refresh];
}
- (void)pairChanged:(id)sender {
    (void)sender;
    int value = int(self.pair.selectedItem.tag);
    if (value < 0)
        return;
    auto &e = *editor;
    bool input = x32::captureSocket(e.port);
    unsigned id = input ? e.staged.inputDevice : e.staged.outputDevice;
    for (const auto &d : e.audio.devices(false))
        if (d.ID == id)
            e.staged.cables.assignPair(e.port, value, input ? d.inputChannels : d.outputChannels);
    [self refresh];
}
- (void)chooseFile:(id)sender {
    (void)sender;
    try {
        auto path = nativeChoose(false, @"wav");
        if (path.empty())
            return;
        int slot = fileSlotForPort(editor->port);
        auto clips = readInput(slot, path);
        editor->files[slot] = path;
        editor->clips[slot] = std::move(clips);
        [self refresh];
    } catch (const std::exception &e) {
        nativeError(e);
    }
}
- (void)clearFile:(id)sender {
    (void)sender;
    int slot = fileSlotForPort(editor->port);
    editor->files[slot].clear();
    editor->clips[slot] = {};
    [self refresh];
}
- (void)refresh {
    auto &e = *editor;
    int group = 0;
    while (group + 1 < int(std::size(groups)) && groups[group + 1].first <= e.port)
        ++group;
    [self.group selectItemAtIndex:group];
    [self.port removeAllItems];
    int end = group + 1 < int(std::size(groups)) ? groups[group + 1].first : lastPort;
    for (int p = groups[group].first; p < end; ++p) {
        auto text = p < usbPair    ? x32::socketName(p)
                    : p == usbPair ? L"USB L/R"
                                   : L"FX " + std::to_wstring(p - usbPair) + L" L/R";
        if (p < usbPair && e.staged.cables.channel[p] >= 0)
            text += L" → " + std::to_wstring(e.staged.cables.channel[p] + 1);
        add(self.port, nativeText(text), p);
    }
    [self.port selectItemWithTag:e.port];
    [self.channel removeAllItems];
    add(self.channel, @"Unassigned", -1);
    [self.pair removeAllItems];
    add(self.pair, @"Select channel pair", -1);
    bool input = x32::captureSocket(e.port);
    unsigned id = input ? e.staged.inputDevice : e.staged.outputDevice;
    int channels = 0;
    AudioDevice *device = nullptr;
    for (auto &d : e.audio.devices(false))
        if (d.ID == id) {
            device = &d;
            channels = int(input ? d.inputChannels : d.outputChannels);
        }
    if (e.port < usbPair) {
        for (int c = 0; c < channels; ++c) {
            if (c + x32::socketWidth(e.port) > channels)
                break;
            if (input && !e.staged.cables.available(e.port, c, channels))
                continue;
            const auto &names = device->channelNames(nullptr, false);
            const auto &labels = input ? names.inputs : names.outputs;
            NSString *name = c < int(labels.size()) ? nativeDeviceText(labels[c])
                                                    : [NSString stringWithFormat:@"%d", c + 1];
            if (e.port == x32::phones)
                name = [name stringByAppendingFormat:@" / %d", c + 2];
            if (!input && e.staged.cables.outputInUse(c, x32::socketWidth(e.port), e.port))
                name = [name stringByAppendingString:@" (in use)"];
            add(self.channel, name, c);
        }
        [self.channel selectItemWithTag:e.staged.cables.channel[e.port]];
        for (int c = 0; c + 1 < channels; ++c)
            if (e.staged.cables.canAssignPair(e.port, c, channels)) {
                NSString *name = [NSString
                    stringWithFormat:@"%d / %d%@", c + 1, c + 2,
                                     (!input && e.staged.cables.outputInUse(c, 2)) ? @" (in use)" : @""];
                add(self.pair, name, c);
            }
    }
    self.channel.enabled = e.port < usbPair;
    int first = x32::jackPairFirst(e.port);
    self.pair.enabled = first >= 0;
    self.pairLabel.stringValue = first >= 0 ? nativeText(L"Assign " + x32::socketName(first) + L" / " +
                                                         x32::socketName(first + 1) + L" together")
                                            : @"";
    int slot = fileSlotForPort(e.port);
    self.choose.enabled = slot >= 0;
    self.clear.enabled = slot >= 0 && !e.files[slot].empty();
    self.file.stringValue = slot >= 0 && !e.files[slot].empty()
                                ? [NSString stringWithUTF8String:e.files[slot].c_str()]
                                : @"No input WAV selected";
}
@end
bool editConnections(HWND, PhysicalAudio &audio, int port, decltype(Settings::files) &files,
                     x32::Inputs &inputs, const std::function<void()>& stopAudio) {
    X32Connections *__attribute__((objc_precise_lifetime)) controller = [X32Connections new];
    controller->editor =
        std::make_unique<Editor>(Editor{audio, audio.setup, files, {}, std::clamp(port, 0, lastPort - 1)});
    auto &e = *controller->editor;
    e.staged.asio = false;
    audio.invalidateDevices();
    auto &devices = audio.devices(false);
    audio.resolveDevices(e.staged, devices);
    auto view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 600, 330)];
    label(view, @"CoreAudio input", NSMakeRect(0, 305, 290, 20));
    label(view, @"CoreAudio output", NSMakeRect(310, 305, 290, 20));
    controller.inputDevice = popup(view, NSMakeRect(0, 273, 290, 28), controller, @selector(device:));
    controller.outputDevice = popup(view, NSMakeRect(310, 273, 290, 28), controller, @selector(device:));
    for (bool input : {true, false}) {
        auto popup = input ? controller.inputDevice : controller.outputDevice;
        add(popup, @"None", 0);
        for (const auto &d : devices)
            if (input ? d.inputChannels : d.outputChannels)
                add(popup, nativeDeviceText(d.name), d.ID);
        [popup selectItemWithTag:input ? e.staged.inputDevice : e.staged.outputDevice];
    }
    label(view, @"Changing a device clears its channel assignments.", NSMakeRect(0, 248, 400, 20));
    label(view, @"Frames", NSMakeRect(447, 248, 60, 20));
    auto frames = popup(view, NSMakeRect(510, 244, 90, 28), nil, nullptr);
    frames.toolTip = @"Requested frames per audio buffer. The device may use a different size.";
    for (auto count : PortSetup::frameOptions)
        add(frames, [NSString stringWithFormat:@"%u", count], count);
    [frames selectItemWithTag:e.staged.frames];
    controller.group = popup(view, NSMakeRect(0, 208, 210, 28), controller, @selector(groupChanged:));
    for (auto g : groups)
        [controller.group addItemWithTitle:[NSString stringWithUTF8String:g.name]];
    controller.port = popup(view, NSMakeRect(230, 208, 370, 28), controller, @selector(portChanged:));
    label(view, @"Device channel", NSMakeRect(0, 174, 200, 20));
    controller.channel = popup(view, NSMakeRect(230, 170, 370, 28), controller, @selector(channelChanged:));
    controller.pairLabel = label(view, @"", NSMakeRect(0, 137, 600, 20));
    controller.pair = popup(view, NSMakeRect(230, 103, 370, 28), controller, @selector(pairChanged:));
    controller.file = label(view, @"", NSMakeRect(0, 65, 600, 24));
    controller.file.lineBreakMode = NSLineBreakByTruncatingMiddle;
    controller.choose = [NSButton buttonWithTitle:@"Choose WAV…"
                                           target:controller
                                           action:@selector(chooseFile:)];
    controller.choose.frame = NSMakeRect(0, 22, 150, 30);
    [view addSubview:controller.choose];
    controller.clear = [NSButton buttonWithTitle:@"Clear File"
                                          target:controller
                                          action:@selector(clearFile:)];
    controller.clear.frame = NSMakeRect(160, 22, 130, 30);
    [view addSubview:controller.clear];
    [controller refresh];
    auto alert = [NSAlert new];
    alert.messageText = @"Connections and Input WAVs";
    alert.accessoryView = view;
    [alert addButtonWithTitle:@"Apply"];
    [alert addButtonWithTitle:@"Cancel"];
    if ([alert runModal] != NSAlertFirstButtonReturn)
        return false;
    e.staged.frames = unsigned(frames.selectedItem.tag);
    const bool live = e.clips.empty() && audio.canUpdateConnections(e.staged);
    if (!live) stopAudio();
    for (auto &[slot, clips] : e.clips)
        assignInput(inputs, slot, std::move(clips));
    files = std::move(e.files);
    audio.setup = std::move(e.staged);
    if (live) audio.updateConnections();
    return true;
}
