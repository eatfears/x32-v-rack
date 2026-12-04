#pragma once
#include "platform/native.h"
#include <commctrl.h>
#include <initializer_list>
#include <string>

struct DialogTip {
    int id;
    const wchar_t* text;
};
void addDialogTips(HWND dialog, std::initializer_list<DialogTip> tips);

class PanelTooltip {
public:
    void create(HWND owner);
    void hover(std::wstring text, POINT cursor);
    void hide();
private:
    HWND window{};
    TOOLINFOW tool{TTTOOLINFOW_V2_SIZE};
    std::wstring current;
    POINT anchor{};
    ULONGLONG since{};
    bool visible = false;
};
