#include "ui/connections_dialog.h"
#include "audio/physical_audio.h"
#include "resources/panel.h"
#include "remote/osc.h"
#include <commctrl.h>
#include <cstdio>

namespace {
bool inspected, expandDevices;
constexpr UINT socketReady = WM_APP + 1;
struct RemoteSession : x32::UsbRecordFeed {
    Osc osc;
    x32::Mixer mixer;
    x32::ConsoleSetup setup;
    SOCKET client = INVALID_SOCKET;
    bool replied = false;
    std::atomic<unsigned> frames{0};
    unsigned framesAtOpen = 0;
    void append(const float*, const float*, unsigned count) noexcept override { frames += count; }
    ~RemoteSession() { if (client != INVALID_SOCKET) closesocket(client); }
};
LRESULT CALLBACK ownerProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(
            reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    if (msg == socketReady) {
        auto* session = reinterpret_cast<RemoteSession*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        session->osc.poll(session->mixer, session->setup);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
void CALLBACK inspectDialog(HWND, UINT, UINT_PTR timer, DWORD) {
    HWND dialog = GetActiveWindow();
    if (!dialog) return;
    auto* session = reinterpret_cast<RemoteSession*>(GetWindowLongPtrW(GetWindow(dialog, GW_OWNER), GWLP_USERDATA));
    if (!session) return;
    if (!session->replied) {
        char reply[512];
        const auto size = recv(session->client, reply, sizeof(reply), 0);
        if (size <= 0) {
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(session->osc.port());
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            constexpr char query[] = "/xinfo\0";
            sendto(session->client, query, sizeof(query), 0, reinterpret_cast<sockaddr*>(&address), sizeof(address));
            return;
        }
        session->replied = std::string_view(reply, size).find("X32RACK") != std::string_view::npos;
    }
    if (session->frames.load() == session->framesAtOpen) return;
    KillTimer(nullptr, timer);
    wchar_t device[64]{}, channel[64]{};
    GetDlgItemTextW(dialog, ID_RECORD_DEVICE, device, 64);
    GetDlgItemTextW(dialog, ID_DEVICE_CHANNEL, channel, 64);
    inspected = std::wstring(device) == L"Saved interface" && std::wstring(channel) == L"3" &&
                IsWindowEnabled(GetDlgItem(dialog, ID_CHANNEL_PAIR));
    if (inspected && expandDevices) {
        SendDlgItemMessageW(dialog, ID_RECORD_DEVICE, CB_SHOWDROPDOWN, TRUE, 0);
        SendDlgItemMessageW(dialog, ID_RECORD_DEVICE, CB_SHOWDROPDOWN, FALSE, 0);
        GetDlgItemTextW(dialog, ID_RECORD_DEVICE, device, 64);
        inspected = std::wstring(device) == L"Unavailable: Saved interface";
    }
    SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}
}

int testWindowsConnections() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES};
    InitCommonControlsEx(&controls);
    auto session = std::make_unique<RemoteSession>();
    auto inputs = std::make_unique<x32::Inputs>();
    auto audio = std::make_unique<PhysicalAudio>();
    WNDCLASSW cls{};
    cls.lpfnWndProc = ownerProc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"X32PortEditorTest";
    if (!RegisterClassW(&cls)) return 1;
    HWND owner = CreateWindowW(cls.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100,
                               nullptr, nullptr, cls.hInstance, session.get());
    if (!owner || !session->osc.open(owner, socketReady, nullptr, 0)) return 1;
    session->client = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nonblocking = 1;
    if (ioctlsocket(session->client, FIONBIO, &nonblocking)) return 1;
    decltype(Settings::files) files;
    audio->setup.inputName = "Saved interface";
    audio->setup.inputDevice = 10;
    audio->setup.cables.channel[x32::xlrIn] = 2;
    audio->setRecorder(session.get());
    audio->startInternal(session->mixer, *inputs, 0, x32::RtaView::eq);
    for (int pass = 0; pass < 3; ++pass) {
        const bool asio = pass == 1;
        expandDevices = pass == 2;
        audio->setup.asio = asio;
        bool stopped = false;
        inspected = false;
        const auto timer = SetTimer(nullptr, 0, 10, inspectDialog);
        if (!timer) return 1;
        const auto before = GetTickCount64();
        session->replied = false;
        session->framesAtOpen = session->frames.load();
        const auto applied = editConnections(owner, *audio, x32::xlrIn, files, *inputs, [&] { stopped = true; });
        KillTimer(nullptr, timer);
        if (applied || stopped || !inspected || !session->replied ||
            (audio->cachedDevices(asio) != nullptr) != expandDevices) return 1;
        std::printf("Cold %s port editor opened and cancelled in %llu ms with OSC and audio running (%s)\n",
                    asio ? "ASIO" : "WASAPI", GetTickCount64() - before,
                    expandDevices ? "device list expanded" : "no device probe");
    }
    DestroyWindow(owner);
    return 0;
}
