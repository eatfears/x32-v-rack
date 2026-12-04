#include "connections_dialog.h"
#include "audio/physical_audio.h"
#include "resources/panel.h"
#include "tooltips.h"
#include "file_dialog.h"
#include "media/wav.h"
#include <map>

namespace {
constexpr int usbPair = x32::socketCount, lastPort = usbPair + 5;
struct PortGroup { int first; const wchar_t* name; };
constexpr PortGroup groups[] = {
    {x32::xlrIn, L"Local inputs"}, {x32::xlrOut, L"Local outputs"},
    {x32::aesInA, L"AES50 A inputs"}, {x32::aesInB, L"AES50 B inputs"},
    {x32::cardIn, L"Card inputs (debug)"}, {x32::aesOutA, L"AES50 A outputs"},
    {x32::aesOutB, L"AES50 B outputs"}, {x32::cardOut, L"Card outputs (debug)"},
    {x32::p16Out, L"Ultranet"}, {usbPair, L"USB and FX returns"}
};

using ClipPair = std::array<x32::Clip, 2>;
ClipPair readInput(int slot, const std::filesystem::path& path) {
    ClipPair clips;
    if (!path.empty()) {
        clips[0] = x32::readWav(path);
        if (slot >= Settings::usbFile) clips[1] = x32::readWav(path, 1);
    }
    return clips;
}

// The audio stream has already stopped when settings are applied.
void assignInput(x32::Inputs& inputs, int slot, ClipPair clips) {
    if (slot < x32::localCount) inputs.local[slot] = std::move(clips[0]);
    else if (slot < Settings::usbFile) inputs.card[slot - x32::localCount] = std::move(clips[0]);
    else if (slot == Settings::usbFile) inputs.usb = std::move(clips);
    else inputs.fxReturns[slot - Settings::firstFxFile] = std::move(clips);
}

struct Editor {
    PhysicalAudio& audio;
    PortSetup staged;
    int port;
    decltype(Settings::files) files;
    const x32::Inputs& inputs;
    std::map<int, ClipPair> pending;
    std::vector<AudioDevice>* devices{};
};

void add(HWND w, int id, const std::wstring& name, int value, bool selected) {
    auto index = SendDlgItemMessageW(w, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    SendDlgItemMessageW(w, id, CB_SETITEMDATA, index, value);
    if (selected) SendDlgItemMessageW(w, id, CB_SETCURSEL, index, 0);
}
int value(HWND w, int id) {
    auto i = SendDlgItemMessageW(w, id, CB_GETCURSEL, 0, 0);
    return int(SendDlgItemMessageW(w, id, CB_GETITEMDATA, i, 0));
}
std::wstring deviceName(const std::string& str) {
    UINT page = CP_UTF8;
    int count = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, str.data(), int(str.size()), nullptr, 0);
    if (!count) {
        page = CP_ACP;
        count = MultiByteToWideChar(page, 0, str.data(), int(str.size()), nullptr, 0);
    }
    std::wstring result(count, L' ');
    MultiByteToWideChar(page, 0, str.data(), int(str.size()), result.data(), count);
    return result;
}
void showDevices(HWND w, Editor& e) {
    auto& cfg = e.staged;
    e.devices = &e.audio.devices(cfg.asio);
    e.audio.resolveDevices(cfg, *e.devices);
    for (int id : {ID_RECORD_DEVICE, ID_RENDER_DEVICE}) {
        bool input = id == ID_RECORD_DEVICE;
        unsigned selected = input ? cfg.inputDevice : cfg.outputDevice;
        SendDlgItemMessageW(w, id, CB_RESETCONTENT, 0, 0);
        add(w, id, L"None", 0, true);
        for (const auto& dev : *e.devices) {
            if (!cfg.asio && !(input ? dev.inputChannels : dev.outputChannels)) continue;
            add(w, id, deviceName(dev.name), dev.ID, dev.ID == selected);
        }
        const auto& saved = input ? cfg.inputName : cfg.outputName;
        if (!saved.empty() && value(w, id) == 0)
            add(w, id, L"Unavailable: " + deviceName(saved), selected, true);
    }
    SetDlgItemTextW(w, ID_RECORD_LABEL, cfg.asio ? L"ASIO driver" : L"Recording device");
    EnableWindow(GetDlgItem(w, ID_RENDER_DEVICE), !cfg.asio);
}
int groupFor(int port) {
    int index = 0;
    while (index + 1 < int(std::size(groups)) && groups[index + 1].first <= port) ++index;
    return index;
}
void showSockets(HWND w, const Editor& e) {
    int group = groupFor(e.port);
    int end = group + 1 < int(std::size(groups)) ? groups[group + 1].first : lastPort;
    SendDlgItemMessageW(w, ID_PORT_GROUP, CB_SETCURSEL, group, 0);
    SendDlgItemMessageW(w, ID_SOCKET, LB_RESETCONTENT, 0, 0);
    for (int p = groups[group].first; p < end; ++p) {
        auto label = p < usbPair ? x32::socketName(p) : p == usbPair ? L"USB L/R" :
            L"FX " + std::to_wstring(p - usbPair) + L" L/R";
        int slot = fileSlotForPort(p);
        if (p < usbPair && e.staged.cables.channel[p] >= 0)
            label += L"   →   " + std::to_wstring(e.staged.cables.channel[p] + 1);
        else if (slot >= 0 && !e.files[slot].empty()) label += L"   ·   WAV";
        SendDlgItemMessageW(w, ID_SOCKET, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    SendDlgItemMessageW(w, ID_SOCKET, LB_SETCURSEL, e.port - groups[group].first, 0);
}
AudioDevice* selectedDevice(const Editor& e) {
    bool input = x32::captureSocket(e.port);
    auto id = input ? e.staged.inputDevice : e.staged.outputDevice;
    for (auto& dev : *e.devices)
        if (dev.ID == id) return &dev;
    return nullptr;
}

int deviceChannels(const Editor& e) {
    const auto* dev = selectedDevice(e);
    return dev ? int(x32::captureSocket(e.port) ? dev->inputChannels : dev->outputChannels) : 0;
}

void showChannels(HWND w, Editor& e) {
    SendDlgItemMessageW(w, ID_DEVICE_CHANNEL, CB_RESETCONTENT, 0, 0);
    SendDlgItemMessageW(w, ID_CHANNEL_PAIR, CB_RESETCONTENT, 0, 0);
    const int first = x32::jackPairFirst(e.port);
    const bool input = x32::captureSocket(e.port);
    SetDlgItemTextW(w, ID_CHANNEL_LABEL, input || e.port >= usbPair ? L"Input channel" : L"Output channel");
    const int slot = fileSlotForPort(e.port);
    for (int id : {ID_WAV_LABEL, ID_INPUT_LABEL, ID_INPUT_FILE, ID_CLEAR_FILE})
        ShowWindow(GetDlgItem(w, id), slot >= 0 ? SW_SHOW : SW_HIDE);
    for (int id : {ID_PAIR_LABEL, ID_CHANNEL_PAIR})
        ShowWindow(GetDlgItem(w, id), first >= 0 ? SW_SHOW : SW_HIDE);
    if (first >= 0) {
        auto label = L"Assign " + x32::socketName(first) + L" / " + x32::socketName(first + 1) + L" together";
        SetDlgItemTextW(w, ID_PAIR_LABEL, label.c_str());
        add(w, ID_CHANNEL_PAIR, input ? L"Select input pair" : L"Select output pair", -1, true);
    }
    bool hasFile = slot >= 0 && !e.files[slot].empty();
    bool enabled = e.port < usbPair;
    EnableWindow(GetDlgItem(w, ID_DEVICE_CHANNEL), enabled);
    EnableWindow(GetDlgItem(w, ID_INPUT_FILE), slot >= 0);
    EnableWindow(GetDlgItem(w, ID_CLEAR_FILE), hasFile);
    SetDlgItemTextW(w, ID_INPUT_LABEL, hasFile ? e.files[slot].c_str() : slot >= 0 ? L"No file selected" : L"—");
    const wchar_t* status = L"";
    if (slot >= 0 && enabled && e.staged.cables.channel[e.port] >= 0) status = L"Device input active";
    else if (hasFile) {
        int source = slot < x32::localCount ? slot : slot < Settings::usbFile ? x32::cardSource + slot - x32::localCount :
                     slot == Settings::usbFile ? x32::usbSource : x32::fxSource + (slot - Settings::firstFxFile) * 2;
        status = e.pending.count(slot) || !e.inputs.sourceClip(source).empty() ? L"WAV input active" : L"Could not read WAV file";
    } else if (slot < 0) status = L"Device channel available";
    if (e.audio.card.active() && ((e.port >= x32::cardIn && e.port < x32::aesOutA) ||
                                  (e.port >= x32::cardOut && e.port < x32::p16Out)))
        status = L"X-USB connected. Unplug to use debug assignments.";
    SetDlgItemTextW(w, ID_INPUT_STATUS, status);
    add(w, ID_DEVICE_CHANNEL, enabled ? L"Unassigned" : L"—", -1, true);
    if (!enabled) return;
    const int count = deviceChannels(e);
    int selected = e.staged.cables.channel[e.port];
    const auto& cables = e.staged.cables;
    auto* dev = selectedDevice(e);
    const auto* names = dev ? &dev->channelNames(w, e.staged.asio) : nullptr;
    auto channelLabel = [&](int ch) {
        auto label = std::to_wstring(ch + 1);
        const auto& channels = input ? names->inputs : names->outputs;
        if (size_t(ch) < channels.size() && !channels[ch].empty()) label += L". " + deviceName(channels[ch]);
        return label;
    };
    for (int ch = 0; ch + x32::socketWidth(e.port) <= count; ++ch) {
        if (input && !cables.available(e.port, ch, count)) continue;
        auto label = channelLabel(ch);
        if (e.port == x32::phones) label += L" / " + channelLabel(ch + 1);
        if (!input && cables.outputInUse(ch, x32::socketWidth(e.port))) label += L" (in use)";
        add(w, ID_DEVICE_CHANNEL, label, ch, selected == ch);
    }
    if (first >= 0) {
        for (int ch = 0; ch + 1 < count; ++ch) {
            if (!cables.canAssignPair(e.port, ch, count)) continue;
            auto label = channelLabel(ch) + L" / " + channelLabel(ch + 1);
            bool current = cables.channel[first] == ch && cables.channel[first + 1] == ch + 1;
            if (!input && !current && cables.outputInUse(ch, 2)) label += L" (in use)";
            add(w, ID_CHANNEL_PAIR, label, ch, current);
        }
        EnableWindow(GetDlgItem(w, ID_CHANNEL_PAIR), SendDlgItemMessageW(w, ID_CHANNEL_PAIR, CB_GETCOUNT, 0, 0) > 1);
    }
    if (selected >= 0 && value(w, ID_DEVICE_CHANNEL) < 0)
        add(w, ID_DEVICE_CHANNEL, L"Channel unavailable", selected, true);
}
INT_PTR CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto* e = reinterpret_cast<Editor*>(GetWindowLongPtrW(w, DWLP_USER));
    try {
        if (msg == WM_INITDIALOG) {
            e = reinterpret_cast<Editor*>(lp);
            SetWindowLongPtrW(w, DWLP_USER, lp);
            RECT dropWidth{0, 0, 340, 0};
            MapDialogRect(w, &dropWidth);
            for (int id : {ID_DEVICE_CHANNEL, ID_CHANNEL_PAIR})
                SendDlgItemMessageW(w, id, CB_SETDROPPEDWIDTH, dropWidth.right, 0);
            addDialogTips(w, {
                {ID_API, L"Switch audio API and reset assignments"},
                {ID_RECORD_DEVICE, L"Select input device or ASIO driver"},
                {ID_RENDER_DEVICE, L"Select output device"},
                {ID_INPUT_FILE, L"Replace device input with WAV"},
                {ID_CLEAR_FILE, L"Remove WAV assignment"},
                {ID_PORT_GROUP, L"Select port group"},
                {ID_SOCKET, L"Select jack or digital channel"},
                {ID_DEVICE_CHANNEL, L"Select channel or Unassigned"},
                {ID_CHANNEL_PAIR, L"Connect both jacks to consecutive device channels. Outputs marked in use replace existing connections."},
                {IDOK, L"Save connections"},
                {IDCANCEL, L"Discard changes"}
            });
            add(w, ID_API, L"Windows (WASAPI)", 0, !e->staged.asio);
            add(w, ID_API, L"ASIO", 1, e->staged.asio);
            showDevices(w, *e);
            for (int i = 0; i < int(std::size(groups)); ++i)
                add(w, ID_PORT_GROUP, groups[i].name, i, false);
            showSockets(w, *e);
            showChannels(w, *e);
            return TRUE;
        }
        if (msg != WM_COMMAND || !e) return FALSE;
        int id = LOWORD(wp);
        if (id == IDOK || id == IDCANCEL) {
            EndDialog(w, id);
            return TRUE;
        }
        if (id == ID_INPUT_FILE || id == ID_CLEAR_FILE) {
            int slot = fileSlotForPort(e->port);
            if (slot < 0) return TRUE;
            std::filesystem::path path;
            if (id == ID_INPUT_FILE) {
                try {
                    path = chooseFile(w, false);
                    if (path.empty()) return TRUE;
                    e->pending[slot] = readInput(slot, path);
                } catch (const std::exception& ex) {
                    MessageBoxW(w, deviceName(ex.what()).c_str(), L"Input WAV", MB_ICONERROR);
                    return TRUE;
                }
                if (e->port < usbPair) e->staged.cables.channel[e->port] = -1;
            } else e->pending[slot] = {};
            e->files[slot] = std::move(path);
            showSockets(w, *e);
            showChannels(w, *e);
            return TRUE;
        }
        if (id == ID_SOCKET && HIWORD(wp) == LBN_SELCHANGE) {
            auto row = SendDlgItemMessageW(w, ID_SOCKET, LB_GETCURSEL, 0, 0);
            if (row != LB_ERR) e->port = groups[groupFor(e->port)].first + int(row);
            showChannels(w, *e);
            return TRUE;
        }
        if (HIWORD(wp) != CBN_SELCHANGE) return FALSE;
        auto& cfg = e->staged;
        if (id == ID_API) {
            if (cfg.asio == (value(w, id) != 0)) return TRUE;
            cfg = {};
            cfg.asio = value(w, id) != 0;
            showDevices(w, *e);
        } else if (id == ID_RECORD_DEVICE || id == ID_RENDER_DEVICE) {
            unsigned device = value(w, id);
            bool input = id == ID_RECORD_DEVICE;
            if (device && device == (input ? cfg.inputDevice : cfg.outputDevice)) return TRUE;
            std::string name;
            for (const auto& d : *e->devices)
                if (d.ID == device) name = d.name;
            if (cfg.asio || input) cfg.inputName = name;
            if (cfg.asio || !input) cfg.outputName = name;
            if (cfg.asio || input) cfg.inputDevice = device;
            if (cfg.asio || !input) cfg.outputDevice = device;
            for (int p = 0; p < x32::socketCount; ++p)
                if (cfg.asio || x32::captureSocket(p) == input) cfg.cables.channel[p] = -1;
            if (cfg.asio)
                SendDlgItemMessageW(w, ID_RENDER_DEVICE, CB_SETCURSEL,
                                    SendDlgItemMessageW(w, ID_RECORD_DEVICE, CB_GETCURSEL, 0, 0), 0);
        } else if (id == ID_PORT_GROUP)
            e->port = groups[value(w, id)].first;
        else if (id == ID_CHANNEL_PAIR)
            cfg.cables.assignPair(e->port, value(w, id), deviceChannels(*e));
        else if (id == ID_DEVICE_CHANNEL && e->port < usbPair)
            cfg.cables.assign(e->port, value(w, id));
        else return FALSE;
        showSockets(w, *e);
        showChannels(w, *e);
        return TRUE;
    } catch (const std::exception& ex) {
        MessageBoxW(w, deviceName(ex.what()).c_str(), L"Audio Devices", MB_ICONERROR);
        EndDialog(w, IDCANCEL);
        return TRUE;
    }
}
} // namespace
int inputPortForSource(int source) {
    if (source < x32::localCount) return x32::xlrIn + source;
    if (source >= x32::aesA && source < x32::cardSource) return x32::aesInA + source - x32::aesA;
    if (source >= x32::cardSource && source < x32::auxSource) return x32::cardIn + source - x32::cardSource;
    if (source >= x32::auxSource && source < x32::usbSource) return x32::auxIn + source - x32::auxSource;
    if (source >= x32::usbSource && source < x32::fxSource) return usbPair;
    if (source >= x32::fxSource && source < x32::talkSource) return usbPair + 1 + (source - x32::fxSource) / 2;
    return source == x32::talkSource ? x32::talkback : -1;
}

int fileSlotForPort(int port) {
    if (port < 0) return -1;
    if (port < x32::auxIn) return port;
    if (port >= x32::cardIn && port < x32::aesOutA) return x32::localCount + port - x32::cardIn;
    return port >= usbPair && port < lastPort ? Settings::usbFile + port - usbPair : -1;
}

void restoreInputFiles(const decltype(Settings::files)& files, x32::Inputs& inputs) {
    for (int slot = 0; slot < int(files.size()); ++slot) {
        if (files[slot].empty()) continue;
        try { assignInput(inputs, slot, readInput(slot, files[slot])); }
        catch (const std::exception&) { /* Keep the unavailable path visible in F4. */ }
    }
}

bool editConnections(HWND parent, PhysicalAudio& audio, int port, decltype(Settings::files)& files, x32::Inputs& inputs) {
    Editor editor{audio, audio.setup, std::clamp(port, 0, lastPort - 1), files, inputs};
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_PATCH), parent, proc,
                        reinterpret_cast<LPARAM>(&editor)) != IDOK)
        return false;
    for (auto& [slot, clips] : editor.pending) assignInput(inputs, slot, std::move(clips));
    files = std::move(editor.files);
    audio.setup = std::move(editor.staged);
    return true;
}
