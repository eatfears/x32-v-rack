#pragma once
#include "palette.h"
#include "typography.h"
#include "platform/graphics.h"
#include <array>
#include <optional>
#include <string>

namespace x32 { struct Spectrum; }
namespace lcd {
struct Encoder {
    std::wstring name, value, button;
    float position = -1;
    bool lit = false;
    std::wstring leftChoice, rightChoice, unit;
};
enum class ActionIcon { none, select, up, down, left, right, skip, undo, importFile, exportFile, cancel };
constexpr DWORD stripColors[] = {0,0xff0000,0x00ff00,0xffff00,0x0000ff,0xff00ff,0x00ffff,0xffffff};
float meterDb(float peak);

// LCD pixel coordinates (800 x 480), independent of panel scale.
class Canvas {
public:
    explicit Canvas(Gdiplus::Graphics &target, Gdiplus::Bitmap* icons = nullptr, const Palette& palette = classicPalette)
        : colors(palette), g(target), stripIcons(icons) {}
    const Palette& colors;
    void box(int x, int y, int w, int h, DWORD color);
    void ellipse(int x, int y, int w, int h, DWORD fill, DWORD outline);
    void stripIcon(int icon, int x, int y);
    void stripIcon(int icon, Gdiplus::Rect bounds, bool light);
    void check(int x, int y, const wchar_t* name, bool enabled, int width = 86);
    void spectrum(int x, int y, int w, int h, const x32::Spectrum&, bool history, int gainDb, bool autoGain, int opacity, int rangeDb=48);
    void panel(int x, int y, int w, int h, DWORD color, int radius = 5);
    void panel(int x, int y, int w, int h) { panel(x, y, w, h, colors.face); }
    void line(float x, float y, float xx, float yy, DWORD color, float width = 1);
    void text(const std::wstring& s, int x, int y, int w, int h, int size = 17) {
        text(s, x, y, w, h, size, colors.textInk);
    }
    void text(const std::wstring &, int x, int y, int w, int h, int size, DWORD color,
              bool bold = false, bool left = false, bool italic = false, const wchar_t* family = L"Tahoma");
    void text(const std::wstring&, int x, int y, int w, int h, const TextStyle&, DWORD color, bool left = false);
    void textRight(const std::wstring& s, int x, int y, int w, int h, int size = 17) {
        textRight(s, x, y, w, h, size, colors.textInk);
    }
    void textRight(const std::wstring &, int x, int y, int w, int h, int size, DWORD color,
                   bool bold = false, bool italic = false, const wchar_t* family = L"Tahoma");
    void badge(const std::wstring &, int x, int y, int w, bool on);
    void readout(const std::wstring &, int x, int y, int w, const std::wstring &unit = L"");
    void dial(int x, int y, int radius, float position, float origin = 0.f, float trackWidth = 3.f,
              std::optional<DWORD> face = std::nullopt, bool positionMarker = false);
    void selectorRing(int x, int y, int radius);
    void selectArrows413(int x, int y);
    void actionIcon413(int x,int y,ActionIcon);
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
    void verticalText(const std::wstring&,int x,int bottom,int width,int height,const TextStyle&,DWORD color);

private:
    int activeTabX=0, activeTabWidth=0;
    Gdiplus::Graphics &g;
    Gdiplus::Bitmap* stripIcons;
};
using Encoders = std::array<Encoder,6>;
void listRowFrame413(Canvas&,int x,int y,int width,int height,bool focused,bool applied);
void value413(Canvas&,int x,int y,int width,const std::wstring&,const std::wstring& unit);
void button413(Canvas&,int x,int y,int width,const std::wstring&,bool on);
void knob413(Canvas&,int x,int y,const Encoder&,float origin=0.f);
void footer413(Canvas&,const Encoders&,const std::array<float,6>& origins={});
} // namespace lcd
