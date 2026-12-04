#include "tooltips.h"
#include <cstdlib>
#include <utility>

namespace {
constexpr int delayMs = 650;
HWND createTooltip(HWND owner) {
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                  WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0,
                                  owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(window, TTM_SETMAXTIPWIDTH, 0, MulDiv(240, GetDpiForWindow(owner), 96));
    return window;
}
}

void addDialogTips(HWND dialog, std::initializer_list<DialogTip> tips) {
    HWND window = createTooltip(dialog);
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

void PanelTooltip::create(HWND owner) {
    window = createTooltip(owner);
    tool.hwnd = owner;
    tool.uFlags = TTF_TRACK | TTF_TRANSPARENT;
    tool.uId = 1;
    tool.lpszText = const_cast<wchar_t*>(L"");
    SendMessageW(window, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
}

void PanelTooltip::hide() {
    if (visible) SendMessageW(window, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&tool));
    visible = false;
    current.clear();
}

void PanelTooltip::hover(std::wstring text, POINT cursor) {
    auto now = GetTickCount64();
    if (text != current) {
        hide();
        current = std::move(text);
        since = now;
        anchor = cursor;
    }
    if (current.empty() || visible) return;
    if (std::abs(cursor.x - anchor.x) > 3 || std::abs(cursor.y - anchor.y) > 3) {
        since = now;
        anchor = cursor;
    }
    if (now - since < delayMs) return;
    tool.lpszText = current.data();
    SendMessageW(window, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
    SendMessageW(window, TTM_TRACKPOSITION, 0, MAKELPARAM(cursor.x, cursor.y + GetSystemMetrics(SM_CYCURSOR) / 2));
    SendMessageW(window, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&tool));
    visible = true;
}
