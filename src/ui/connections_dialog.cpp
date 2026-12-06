#include "connections_dialog.h"
#include "audio/physical_audio.h"
#include "resources/panel.h"
#include "tooltips.h"
#include "file_dialog.h"
#include "media/wav.h"
#include "connection_edits.h"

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

struct Editor : ConnectionEdits {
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
void showDevices(HWND w, Editor& e, bool discover = false) {
    auto& cfg = e.staged;
    e.devices = discover ? &e.audio.devices(cfg.asio) : e.audio.cachedDevices(cfg.asio);
    if (e.devices) e.audio.resolveDevices(cfg, *e.devices);
    for (int id : {ID_RECORD_DEVICE, ID_RENDER_DEVICE}) {
        bool input = id == ID_RECORD_DEVICE;
        unsigned selected = input ? cfg.inputDevice : cfg.outputDevice;
        SendDlgItemMessageW(w, id, CB_RESETCONTENT, 0, 0);
        add(w, id, L"None", 0, true);
        if (e.devices) {
            for (const auto& dev : *e.devices) {
                if (!cfg.asio && !(input ? dev.inputChannels : dev.outputChannels)) continue;
                add(w, id, deviceName(dev.name), dev.ID, dev.ID == selected);
            }
        }
        const auto& saved = input ? cfg.inputName : cfg.outputName;
        if (!saved.empty() && value(w, id) == 0)
            add(w, id, (e.devices ? L"Unavailable: " : L"") + deviceName(saved), selected, true);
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
    if (!e.devices) return nullptr;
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
    const auto* names = dev && dev->names ? &*dev->names : nullptr;
    auto channelLabel = [&](int ch) {
        auto label = std::to_wstring(ch + 1);
        if (names) {
            const auto& channels = input ? names->inputs : names->outputs;
            if (size_t(ch) < channels.size() && !channels[ch].empty()) label += L". " + deviceName(channels[ch]);
        }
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
        const bool savedDevice = !(input ? e.staged.inputName : e.staged.outputName).empty();
        EnableWindow(GetDlgItem(w, ID_CHANNEL_PAIR), (!e.devices && savedDevice) ||
                     SendDlgItemMessageW(w, ID_CHANNEL_PAIR, CB_GETCOUNT, 0, 0) > 1);
    }
    if (selected >= 0 && value(w, ID_DEVICE_CHANNEL) < 0)
        add(w, ID_DEVICE_CHANNEL, e.devices ? L"Channel unavailable" : std::to_wstring(selected + 1), selected, true);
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
                {ID_BUFFER_FRAMES, L"Requested frames per audio buffer. The device may use a different size."},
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
            for (auto frames : PortSetup::frameOptions)
                add(w, ID_BUFFER_FRAMES, std::to_wstring(frames), frames, frames == e->staged.frames);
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
            if (id == IDOK) e->staged.frames = value(w, ID_BUFFER_FRAMES);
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
                    e->setFile(std::move(path));
                } catch (const std::exception& ex) {
                    MessageBoxW(w, deviceName(ex.what()).c_str(), L"Input WAV", MB_ICONERROR);
                    return TRUE;
                }
            } else e->setFile({});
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
        const bool deviceList = id == ID_RECORD_DEVICE || id == ID_RENDER_DEVICE;
        const bool channelList = id == ID_DEVICE_CHANNEL || id == ID_CHANNEL_PAIR;
        if (HIWORD(wp) == CBN_DROPDOWN && (deviceList || channelList)) {
            const auto& saved = x32::captureSocket(e->port) ? e->staged.inputName : e->staged.outputName;
            bool refreshChannels = (deviceList || !saved.empty()) &&
                                   (!e->devices || !e->audio.cachedDevices(e->staged.asio));
            if (refreshChannels) showDevices(w, *e, true);
            if (channelList) {
                auto* dev = selectedDevice(*e);
                const bool asioRunning = e->staged.asio && e->audio.setup.asio && e->audio.hardwareActive();
                if (dev && !dev->names && !asioRunning) {
                    dev->channelNames(w, e->staged.asio);
                    refreshChannels = true;
                }
            }
            if (refreshChannels) showChannels(w, *e);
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
            if (e->devices) {
                for (const auto& d : *e->devices)
                    if (d.ID == device) name = d.name;
            }
            e->selectDevice(input, device, name);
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
bool editConnections(HWND parent, PhysicalAudio& audio, int port, decltype(Settings::files)& files,
                     x32::Inputs& inputs, const std::function<void()>& stopAudio) {
    Editor editor{audio, audio.setup, std::clamp(port, 0, lastPort - 1), files, inputs};
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ID_PATCH), parent, proc,
                        reinterpret_cast<LPARAM>(&editor)) != IDOK)
        return false;
    editor.apply(files, stopAudio);
    return true;
}
