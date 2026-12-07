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
    void show(POINT cursor);
    void makeFont();
    void paint(HWND window);
    static LRESULT CALLBACK tipProc(HWND window, UINT msg, WPARAM wp, LPARAM lp);
    static bool classRegistered;
    HWND window{};
    HWND owner{};
    HFONT font{};
    int dpi = 96;
    std::wstring text;
    ULONGLONG since{};
    bool visible = false;
};
