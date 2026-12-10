#pragma once
#include <initializer_list>
#include <vector>
#include "palette.h"
#include "typography.h"
#include "platform/graphics.h"
#include <array>
#include <optional>
#include <string>

namespace x32 { struct Spectrum; }
namespace lcd {
// Native LCD coordinates. Right and bottom edges are exclusive.
namespace frame413 {
constexpr int width = 800, height = 480;
constexpr int bodyTop = 79, footerTop = 401;
constexpr int bodyBottom = footerTop - 4;
constexpr int tabBottom(bool active) { return active ? bodyTop : bodyTop - 2; }

constexpr int columns = 6, columnGap = 2;
constexpr int columnLeft(int i) { return i * (width + columnGap) / columns; }
constexpr int columnWidth(int i) { return columnLeft(i + 1) - columnLeft(i) - columnGap; }
}
// All rows occupy whole LCD pixels. Spare pixels belong to the outer margins.
struct MeterGrid413 {
    MeterGrid413(int top,int height,int rows);
    int span() const { return (rows-1)*pitch+cell; }
    int y(int row) const { return first+row*pitch; }
    int rows,pitch,cell,first;
};
enum class LevelScale413 { home, effects, meterBank };
enum class ActionIcon { none, select, up, down, left, right, skip, undo, importFile, exportFile, cancel, horizontal, clock };
struct Encoder {
    std::wstring name, value, button;
    float position = -1;
    bool lit = false;
    std::wstring leftChoice, rightChoice, unit;
    ActionIcon turnIcon = ActionIcon::none;
    std::optional<float> arcOrigin;
    bool positionMarker = false;
    void capitalizeLabels();
    void separateUnit();
};
constexpr DWORD stripColors[] = {0,0xff0000,0x00ff00,0xffff00,0x0000ff,0xff00ff,0x00ffff,0xffffff};
float meterDb(float peak);
std::wstring uppercase(std::wstring text);

// LCD pixel coordinates (800 x 480), independent of panel scale.
class Canvas {
public:
    explicit Canvas(Gdiplus::Graphics &target, Gdiplus::Bitmap* icons = nullptr, const Palette& palette = classicPalette)
        : colors(palette), g(target), stripIcons(icons) {}
    const Palette& colors;
    void box(int x, int y, int w, int h, DWORD color, int opacity=100);
    void pixelBox(int x,int y,int w,int h,DWORD color);
    void ellipse(int x, int y, int w, int h, DWORD fill, DWORD outline);
    void stripIcon(int icon, int x, int y);
    void stripIcon(int icon, Gdiplus::Rect bounds, bool light);
    void check(int x, int y, const wchar_t* name, bool enabled, int width = 86);
    void spectrum(int x, int y, int w, int h, const x32::Spectrum&, bool history, int gainDb, bool autoGain, int opacity, int rangeDb=48);
    void panel(int x, int y, int w, int h, DWORD color, int radius = 5);
    void panel(int x, int y, int w, int h) { panel(x, y, w, h, colors.face); }
    void outline(int x,int y,int w,int h,DWORD color,int stroke=2);
    void radio413(int x,int y,bool on);
    void choice413(int x,int y,int w,const std::wstring&,bool on,bool focus,bool radio=false);
    void heading413(int x,int y,int w,const std::wstring&,bool light=false);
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
    void panIndicator413(int x, int y, int w, int h, int pan);
    void actionIcon413(int x,int y,ActionIcon);
    template<class RowColor>
    void meterStack413(int x,int w,const MeterGrid413& grid,RowColor color) {
        const auto state=g.Save();
        g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
        for (int i=0;i<grid.rows;++i)
            box(x,grid.y(i),w,grid.cell,color(i));
        g.Restore(state);
    }
    void meterCell413(int x,int y,int w,int pitch,DWORD color);
    void processingReduction413(int x,int y,int w,int h,float db,bool gate,bool detailed);
    void levelCells413(int x,int y,int w,int h,float db,LevelScale413 scale);
    void meter(int x, int y, int w, int h, float db);
    void horizontalMeter(int x,int y,int w,int h,float db,bool scale);
    void meterLabels(int x, int y, int w, int h, int fontSize, DWORD color, bool compact);
    void gainReduction(int x, int y, int w, int h, float db, int rows, int dbPerRow);
    void automixReduction413(int x, int y, int w, int h, float db);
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
enum class Stage { input, invert, delay, lowCut, gate, eq, dynamics, insert, fader };
void stageSymbol(Canvas&,Stage,int x,int y,int w,int h,DWORD ink);
struct Table413 {
    Canvas& c;
    int x,y,height,rows,first,selected,current;
    std::optional<DWORD> field{};
    void row(int i,std::initializer_list<int> edges,const std::vector<std::wstring>& values,
             bool left=false,std::optional<DWORD> textColor={}) const;
};
using Encoders = std::array<Encoder,frame413::columns>;
template<class Label>
void slotSelector413(Canvas& c,int x,int top,int width,int rows,int selected,Label label) {
    constexpr int height=26;
    const auto& p=c.colors;
    c.box(x,top,width,rows*height,p.tab);
    c.box(x+1,top+1,width-2,rows*height-2,p.well);
    for (int i=0;i<rows;++i) {
        const int y=top+i*height;
        if (i==selected) {
            c.box(x,y,width,height,p.choiceField);
            c.box(x+1,y+1,width-2,height-2,p.amber);
        }
        c.text(label(i),x,y,width,height,type413::value,i==selected ? p.ink : p.paper);
    }
}
constexpr int meterThresholds413[] = {0,-1,-2,-4,-6,-9,-12,-18,-24,-30,-42,-48,-54,-60,-66,-72};
constexpr int meterPitch413 = 11;
void levelMeter413(Canvas&,int x,int top,int labelsX,float peak);
void listRowFrame413(Canvas&,int x,int y,int width,int height,bool focused,bool applied);
void plotFrame413(Canvas&,int x,int y,int width,int height,int rim,DWORD field=palette413.background);
void bracketHeading413(Canvas&,int x,int y,int width,const wchar_t* name,int labelWidth,const TextStyle& style=type413::caption);
void value413(Canvas&,int x,int y,int width,const std::wstring&,const std::wstring& unit);
void button413(Canvas&,int x,int y,int width,const std::wstring&,bool on);
void knob413(Canvas&,int x,int y,const Encoder&,float origin=0.f);
void footer413(Canvas&,const Encoders&,const std::array<float,6>& origins={},const TextStyle& names=type413::label);
} // namespace lcd
