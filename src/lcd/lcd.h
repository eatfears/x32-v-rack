#pragma once
#include "platform/graphics.h"
#include <string>

namespace x32 { struct Spectrum; }
namespace lcd {
constexpr DWORD background = 0x18202a, face = 0xb6cfe2, tab = 0x7793b1, border = 0x51677e, ink = 0x253442,
                well = 0x38434c, paper = 0xe9eff0, amber = 0xffc64b;
struct Encoder {
    std::wstring name, value, button;
    float position = -1;
    bool lit = false;
    std::wstring leftChoice, rightChoice, unit;
};
constexpr DWORD stripColors[] = {0,0xff0000,0x00ff00,0xffff00,0x0000ff,0xff00ff,0x00ffff,0xffffff};
float meterDb(float peak);

// LCD pixel coordinates (800 x 480), independent of panel scale.
class Canvas {
public:
    explicit Canvas(Gdiplus::Graphics &target, Gdiplus::Bitmap* icons = nullptr) : g(target), stripIcons(icons) {}
    void box(int x, int y, int w, int h, DWORD color);
    void ellipse(int x, int y, int w, int h, DWORD fill, DWORD outline);
    void stripIcon(int icon, int x, int y);
    void check(int x, int y, const wchar_t* name, bool enabled, int width = 86);
    void spectrum(int x, int y, int w, int h, const x32::Spectrum&, bool history, int gainDb, bool autoGain, int opacity);
    void panel(int x, int y, int w, int h, DWORD color = face, int radius = 5);
    void line(float x, float y, float xx, float yy, DWORD color, float width = 1);
    void text(const std::wstring &, int x, int y, int w, int h, int size = 17, DWORD color = ink,
              bool bold = false, bool left = false, bool italic = false, const wchar_t* family = L"Tahoma");
    void textRight(const std::wstring &, int x, int y, int w, int h, int size = 17, DWORD color = ink,
                   bool bold = false, bool italic = false, const wchar_t* family = L"Tahoma");
    void badge(const std::wstring &, int x, int y, int w, bool on);
    void readout(const std::wstring &, int x, int y, int w, const std::wstring &unit = L"");
    void dial(int x, int y, int radius, float position);
    void meter(int x, int y, int w, int h, float db);
    void meterLabels(int x, int y, int w, int h, int fontSize, DWORD color, bool compact);
    void gainReduction(int x, int y, int w, int h, float db, int rows, int dbPerRow);
    void fader(int x, int y, int w, int h, float position, float db);
    void status(const std::wstring &strip, const std::wstring &source, const SYSTEMTIME &,
                int icon, int color, int clockSource, unsigned rate, int currentScene,
                const std::wstring& sceneName, const std::wstring& nextScene,
                const std::wstring& usbName, const wchar_t* elapsed, bool recording, bool playing = false);
    void pageBody(bool fullHeight = false);
    void tabTitle(int x, int w, const wchar_t *name, bool selected, bool available);
    void encoder(int index, const Encoder &);
    void verticalText(const std::wstring&,int x,int bottom,int width,int height);

private:
    int activeTabX=0, activeTabWidth=0;
    Gdiplus::Graphics &g;
    Gdiplus::Bitmap* stripIcons;
};
} // namespace lcd
