#include "tooltips.h"
#include <algorithm>
#include <utility>

namespace {
constexpr int delayMs = 650;  // hover delay before the tip appears
constexpr int maxWidth = 240; // logical (96 DPI) pixels
constexpr int padX = 6;       // logical padding inside the bubble
constexpr int padY = 4;
constexpr int border = 1; // bubble border width

int scale(int logical, int dpi) { return MulDiv(logical, dpi, 96); }

// Standard dialog tooltips: one TOOLTIPS_CLASS window that subclasses the controls.
HWND createDialogTip(HWND owner) {
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                  WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0,
                                  owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(window, TTM_SETMAXTIPWIDTH, 0, scale(maxWidth, GetDpiForWindow(owner)));
    return window;
}

// Panel tooltip: a plain popup window that PanelTooltip paints itself, so its
// show/hide state is fully deterministic instead of the tooltip control's own.
const wchar_t* kTipClass = L"X32RackPanelTooltip";
}

bool PanelTooltip::classRegistered = false;

void addDialogTips(HWND dialog, std::initializer_list<DialogTip> tips) {
    HWND window = createDialogTip(dialog);
    SendMessageW(window, TTM_SETDELAYTIME, TTDT_INITIAL, delayMs);
    SendMessageW(window, TTM_SETDELAYTIME, TTDT_RESHOW, delayMs);
    for (auto tip : tips) {
        TOOLINFOW tool{TTTOOLINFOW_V2_SIZE};
        tool.hwnd = dialog;
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(dialog, tip.id));
        tool.lpszText = const_cast<wchar_t*>(tip.text);
        SendMessageW(window, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
}

LRESULT CALLBACK PanelTooltip::tipProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        if (auto* tip = reinterpret_cast<PanelTooltip*>(GetWindowLongPtrW(window, GWLP_USERDATA)))
            tip->paint(window);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1; // fully painted in WM_PAINT, avoids flicker
    return DefWindowProcW(window, msg, wp, lp);
}

void PanelTooltip::create(HWND owner) {
    this->owner = owner;
    if (!classRegistered) {
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = kTipClass;
        cls.lpfnWndProc = tipProc;
        RegisterClassExW(&cls);
        classRegistered = true;
    }
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                             kTipClass, L"", WS_POPUP, 0, 0, 0, 0,
                             owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    makeFont();
}

void PanelTooltip::makeFont() {
    dpi = GetDpiForWindow(owner);
    if (font) DeleteObject(font);
    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    metrics.lfStatusFont.lfHeight = scale(metrics.lfStatusFont.lfHeight, dpi);
    font = CreateFontIndirectW(&metrics.lfStatusFont);
}

void PanelTooltip::hide() {
    if (visible) ShowWindow(window, SW_HIDE);
    visible = false;
    text.clear();
}

void PanelTooltip::hover(std::wstring tip, POINT cursor) {
    if (tip.empty()) {
        hide();
        return;
    }
    ULONGLONG now = GetTickCount64();
    if (tip != text) {
        hide();
        text = std::move(tip);
        since = now;
        return;
    }
    if (visible || now - since < delayMs) return;
    show(cursor);
    visible = true;
}

void PanelTooltip::show(POINT cursor) {
    if (dpi != GetDpiForWindow(owner)) makeFont();
    RECT area{0, 0, scale(maxWidth, dpi), 0};
    HDC dc = GetDC(window);
    HFONT previous = static_cast<HFONT>(SelectObject(dc, font));
    DrawTextW(dc, text.c_str(), -1, &area, DT_NOPREFIX | DT_WORDBREAK | DT_CALCRECT);
    SelectObject(dc, previous);
    ReleaseDC(window, dc);
    int width = area.right - area.left + 2 * scale(padX + border, dpi);
    int height = area.bottom - area.top + 2 * scale(padY + border, dpi);
    POINT pos{cursor.x + scale(padX, dpi), cursor.y + GetSystemMetrics(SM_CYCURSOR) / 2};
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromPoint(pos, MONITOR_DEFAULTTONEAREST), &monitor)) {
        pos.x = std::clamp(pos.x, monitor.rcWork.left, monitor.rcWork.right - width);
        pos.y = std::clamp(pos.y, monitor.rcWork.top, monitor.rcWork.bottom - height);
    }
    SetWindowPos(window, nullptr, pos.x, pos.y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void PanelTooltip::paint(HWND window) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(window, &ps);
    RECT rc;
    GetClientRect(window, &rc);
    HBRUSH background = CreateSolidBrush(GetSysColor(COLOR_INFOBK));
    FillRect(dc, &rc, background);
    DeleteObject(background);
    FrameRect(dc, &rc, GetSysColorBrush(COLOR_WINDOWFRAME));
    RECT content{rc.left + scale(padX + border, dpi), rc.top + scale(padY + border, dpi),
                 rc.right - scale(padX + border, dpi), rc.bottom - scale(padY + border, dpi)};
    HFONT previous = static_cast<HFONT>(SelectObject(dc, font));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_INFOTEXT));
    DrawTextW(dc, text.c_str(), -1, &content, DT_NOPREFIX | DT_WORDBREAK);
    SelectObject(dc, previous);
    EndPaint(window, &ps);
}
