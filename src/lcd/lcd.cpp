#include "lcd.h"
#include "console/strip_icons.h"
#include "signal/rta.h"
#include "sample_rate.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace lcd {
using namespace Gdiplus;
namespace {
Color rgb(DWORD c) {
    return Color(0xff000000 | c);
}
constexpr int levelDb[] = {0, -1, -2, -4, -6, -8, -10, -12, -14, -16, -18,
                           -21, -24, -30, -33, -36, -42, -48, -54, -60};
constexpr int levelRows = int(std::size(levelDb));
// HOME continues two six-decibel steps below the last printed tick (-60).
constexpr int homeLevelRows=levelRows+2;
constexpr int homeThreshold(int i) {
    return i<levelRows ? levelDb[i] : levelDb[levelRows-1]-(i-levelRows+1)*6;
}
int rowHeight(int row, int height, int count) {
    int pitch = (row + 1) * height / count - row * height / count;
    return std::max(1, pitch - std::max(1, pitch / 3));
}
void drawText(Gdiplus::Graphics& g, const std::wstring& s, int x, int y, int w, int h, int size,
              DWORD color, bool bold, StringAlignment alignment, bool italic, const wchar_t* family) {
    if (s.empty())
        return;
    Font font(family, float(size), (bold ? FontStyleBold : 0) | (italic ? FontStyleItalic : 0), UnitPixel);
    SolidBrush brush(rgb(color));
    StringFormat format(StringFormat::GenericTypographic());
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    format.SetAlignment(alignment);
    format.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(s.c_str(), -1, &font, RectF(float(x), float(y), float(w), float(h)), &format, &brush);
}
} // namespace
float meterDb(float peak) {
    return 20.f * std::log10(std::max(peak, 0.00001f));
}
void Canvas::box(int x, int y, int w, int h, DWORD color, int opacity) {
    SolidBrush brush(Color((DWORD(255*opacity/100)<<24) | color));
    g.FillRectangle(&brush, x, y, w, h);
}
void Canvas::pixelBox(int x,int y,int w,int h,DWORD color) {
    const auto state=g.Save();
    g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
    box(x,y,w,h,color);
    g.Restore(state);
}
void Canvas::ellipse(int x, int y, int w, int h, DWORD fill, DWORD outline) {
    SolidBrush brush(rgb(fill));
    Pen pen(rgb(outline), 1.5f);
    g.FillEllipse(&brush, x, y, w, h);
    g.DrawEllipse(&pen, x, y, w, h);
}
void Canvas::stripIcon(int icon, int x, int y) {
    stripIcon(icon, Gdiplus::Rect(x+4,y,31,31), false);
}
void Canvas::stripIcon(int icon, Gdiplus::Rect bounds, bool light) {
    if (!stripIcons || icon <= 0 || icon >= x32::stripIconCount) return;
    constexpr int tile = 52, columns = 11;
    constexpr int rows = (x32::stripIconCount + columns - 1) / columns;
    g.DrawImage(stripIcons, bounds, icon%columns*tile, (icon/columns + (light ? rows : 0))*tile, tile,tile,UnitPixel);
}
void Canvas::check(int x, int y, const wchar_t* name, bool enabled, int width) {
    box(x, y+3, 11, 11, colors.border);
    box(x+2, y+5, 7, 7, enabled ? colors.amber : colors.face);
    text(name, x+15, y, width, 18, 14, colors.textInk, false, true);
}
void Canvas::spectrum(int x, int y, int w, int h, const x32::Spectrum& data, bool history,
                      int gainDb, bool autoGain, int opacity, int rangeDb) {
    if (!opacity || data.tap.strip < 0) return;
    constexpr int bands = x32::Spectrum::bands, rows = x32::Spectrum::rows;
    std::array<DWORD,bands*rows> pixels;
    DWORD alpha = (DWORD(255*opacity/100) << 24);
    const auto& palette = colors.spectrum;
    constexpr int maxAutoGainDb = 24;
    const int colorStepDb = rangeDb / (int(std::size(palette)) - 1);
    for (int j = 0; j < rows; ++j) {
        const auto& row = history ? data.history[(data.next() + rows - 1 - j) % rows] : data.latest();
        int gain = autoGain ? std::clamp(122 - int(*std::max_element(row.begin(),row.end())),0,maxAutoGainDb) : gainDb;
        for (int i = 0; i < bands; ++i) {
            int level = std::clamp(int(row[i]) - 128 + gain + rangeDb,0,rangeDb);
            int colorLevel = history ? level : rangeDb*(rows-j)/rows;
            int k = std::min(colorLevel/colorStepDb,int(std::size(palette))-2), t = colorLevel-colorStepDb*k;
            DWORD color = 0;
            for (int shift : {0,8,16}) {
                int a = (palette[k] >> shift) & 255, b = (palette[k+1] >> shift) & 255;
                color |= DWORD(a+(b-a)*t/colorStepDb) << shift;
            }
            pixels[j*bands+i] = level && (history || level*rows >= rangeDb*(rows-j)) ? alpha | color : 0;
        }
    }
    Bitmap bitmap(bands,rows,bands*4,PixelFormat32bppARGB,reinterpret_cast<BYTE*>(pixels.data()));
    g.DrawImage(&bitmap, Gdiplus::Rect(x,y,w,h), 0,0,bands,rows,UnitPixel);
}
void Canvas::panel(int x, int y, int w, int h, DWORD color, int radius) {
    GraphicsPath path;
    int d = std::min({2 * radius, w, h});
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
    SolidBrush brush(rgb(color));
    Pen pen(rgb(colors.border), 1.5f);
    g.FillPath(&brush, &path);
    g.DrawPath(&pen, &path);
}
void Canvas::line(float x, float y, float xx, float yy, DWORD color, float width) {
    Pen pen(rgb(color), width);
    g.DrawLine(&pen, x, y, xx, yy);
}
void Canvas::text(const std::wstring &s, int x, int y, int w, int h, int size, DWORD color, bool bold,
                  bool left, bool italic, const wchar_t* family) {
    drawText(g, s, x, y, w, h, size, color, bold, left ? StringAlignmentNear : StringAlignmentCenter, italic, family);
}
void Canvas::textRight(const std::wstring &s, int x, int y, int w, int h, int size, DWORD color, bool bold,
                       bool italic, const wchar_t* family) {
    drawText(g, s, x, y, w, h, size, color, bold, StringAlignmentFar, italic, family);
}
void Canvas::text(const std::wstring& s, int x, int y, int w, int h, const TextStyle& style, DWORD color, bool left) {
    if (s.empty()) return;
    auto state = g.Save();
    g.TranslateTransform(float(x), float(y));
    g.ScaleTransform(style.widthScale, 1.f);
    text(s, 0, 0, int(std::lround(w/style.widthScale)), h, style.size, color, style.bold, left, false, style.family);
    g.Restore(state);
}
void Canvas::badge(const std::wstring &s, int x, int y, int w, bool on) {
    panel(x, y, w, 20, on ? colors.amber : colors.well, 3);
    text(s, x, y, w, 20, 15, on ? colors.textInk : colors.paper, true);
}
void Canvas::readout(const std::wstring &s, int x, int y, int w, const std::wstring &unit) {
    if (!unit.empty()) {
        w -= 20;
        text(unit, x + w, y, 20, 22, 13);
    }
    box(x, y, w, 22, colors.border);
    box(x + 1, y + 1, w - 2, 20, colors.paper);
    text(s, x, y, w, 22, 16, colors.textInk, false, false, false, L"Segoe UI Semibold");
}
void Canvas::dial(int x, int y, int r, float position, float origin, float trackWidth, std::optional<DWORD> face,
                  bool positionMarker) {
    float sweep = 280 * std::clamp(position, 0.f, 1.f);
    Pen ring(rgb(colors.border), trackWidth), indicator(rgb(colors.ink), 3.f), active(rgb(colors.amber), trackWidth+1.f);
    g.DrawArc(&ring, x - r, y - r, 2 * r, 2 * r, 130, 280);
    float from = 280 * origin;
    if (positionMarker) {
        constexpr float markerDegrees = 11.f;
        g.DrawArc(&active, RectF(float(x-r),float(y-r),2.f*r,2.f*r),
                  130.f + std::clamp(sweep-markerDegrees/2,0.f,280.f-markerDegrees),markerDegrees);
    } else if (sweep != from)
        g.DrawArc(&active, RectF(float(x - r), float(y - r), 2.f * r, 2.f * r), 130.f + std::min(from,sweep), std::abs(sweep-from));
    const int innerRadius = r - 4;
    if (face)
        ellipse(x-innerRadius, y-innerRadius, 2*innerRadius, 2*innerRadius, *face, colors.border);
    else
        g.DrawEllipse(&ring, x-innerRadius, y-innerRadius, 2*innerRadius, 2*innerRadius);
    float a = (130 + sweep) * 0.017453293f;
    g.DrawLine(&indicator, float(x), float(y), x + innerRadius * std::cos(a), y + innerRadius * std::sin(a));
}
void Canvas::selectorRing(int x, int y, int radius) {
    const RectF bounds(float(x-radius), float(y-radius), 2.f*radius, 2.f*radius);
    constexpr float strokeWidth = 3.15f;
    Pen stroke(rgb(colors.paper), strokeWidth);
    SolidBrush fill(rgb(colors.paper));
    for (int side : {1, -1}) {
        const float tipAngle = side == 1 ? 0.f : 180.f;
        g.DrawArc(&stroke, bounds, tipAngle-90.f, 85.f);
        const float tipX = float(x + side*radius);
        const PointF head[] = {{tipX-strokeWidth, float(y-2*side)}, {tipX+strokeWidth, float(y-2*side)},
                               {tipX, float(y+4*side)}};
        g.FillPolygon(&fill, head, 3);
        constexpr int dotsPerQuarter = 8;
        constexpr float pitch = 90.f/dotsPerQuarter;
        for (int dot=1; dot<=dotsPerQuarter; ++dot)
            g.DrawArc(&stroke, bounds, tipAngle+dot*pitch-pitch/2, pitch/2);
    }
}
void Canvas::selectArrows413(int x, int y) {
    actionIcon413(x,y,ActionIcon::select);
}
void Canvas::panIndicator413(int x, int y, int w, int h, int pan) {
    constexpr int markerWidth = 3;
    box(x, y, w, h, colors.face);
    const float left = float(x + 1), right = float(x + w - 1);
    const float top = float(y + 2), bottom = float(y + h - 2);
    const PointF center{(left + right) / 2, (top + bottom) / 2};
    const PointF leftWing[] = {{left, top}, center, {left, bottom}};
    const PointF rightWing[] = {{right, top}, {right, bottom}, center};
    SolidBrush fill(rgb(colors.meterSlot));
    g.FillPolygon(&fill, leftWing, 3);
    g.FillPolygon(&fill, rightWing, 3);
    const int travel = w - 2 - markerWidth;
    box(x + 1 + (pan + 50) * travel / 100, y + 1, markerWidth, h - 2, colors.amber);
}
void Canvas::actionIcon413(int x,int y,ActionIcon icon) {
    constexpr int halfHeight = 14, headWidth = 7, shaftWidth = 3, shoulder = 6;
    if (icon==ActionIcon::none) return;
    if (icon==ActionIcon::clock) {
        Pen rim(rgb(colors.paper),3);
        g.DrawEllipse(&rim,x-18,y-18,36,36);
        line(x,y-14,x,y,colors.paper,3);
        line(x,y,x-9,y+10,colors.paper,3);
        return;
    }
    SolidBrush fill(rgb(colors.paper));
    if (icon==ActionIcon::skip || icon==ActionIcon::undo) {
        constexpr int radius=11;
        const int direction=icon==ActionIcon::skip ? 1 : -1;
        Pen stroke(rgb(colors.paper),2*shaftWidth);
        g.DrawArc(&stroke,x-radius,y-4,2*radius,2*radius,180,180);
        const int tip=x+direction*radius;
        const Gdiplus::Point head[]={{tip-headWidth,y+1},{tip+headWidth,y+1},{tip,y+9}};
        g.FillPolygon(&fill,head,3);
        return;
    }
    if (icon==ActionIcon::cancel) {
        line(x-8,y-8,x+8,y+8,colors.paper,2*shaftWidth);
        line(x+8,y-8,x-8,y+8,colors.paper,2*shaftWidth);
        return;
    }
    auto state=g.Save();
    g.TranslateTransform(float(x),float(y));
    if (icon==ActionIcon::importFile || icon==ActionIcon::exportFile) {
        const Gdiplus::Point rim[]={{-10,-9},{-4,-15},{10,-15},{10,14},{-10,14},{-10,-9}};
        for (size_t i=1;i<std::size(rim);++i)
            line(float(rim[i-1].X),float(rim[i-1].Y),float(rim[i].X),float(rim[i].Y),colors.paper,3);
        g.ScaleTransform(.57f,.57f);
    }
    if (icon==ActionIcon::right) g.RotateTransform(90);
    if (icon==ActionIcon::left) g.RotateTransform(-90);
    if (icon==ActionIcon::down || icon==ActionIcon::importFile) g.RotateTransform(180);
    if (icon==ActionIcon::horizontal) g.RotateTransform(90);
    if (icon==ActionIcon::select || icon==ActionIcon::horizontal) {
        const Gdiplus::Point points[]={{0,-halfHeight},{headWidth,-shoulder},{shaftWidth,-shoulder},
                              {shaftWidth,shoulder},{headWidth,shoulder},{0,halfHeight},
                              {-headWidth,shoulder},{-shaftWidth,shoulder},{-shaftWidth,-shoulder},{-headWidth,-shoulder}};
        g.FillPolygon(&fill,points,int(std::size(points)));
    } else {
        const Gdiplus::Point points[]={{0,-halfHeight},{headWidth,-shoulder},{shaftWidth,-shoulder},
                              {shaftWidth,halfHeight},{-shaftWidth,halfHeight},{-shaftWidth,-shoulder},{-headWidth,-shoulder}};
        g.FillPolygon(&fill,points,int(std::size(points)));
    }
    g.Restore(state);
}
void Canvas::outline(int x,int y,int w,int h,DWORD color,int width) {
    box(x,y,w,width,color);
    box(x,y+h-width,w,width,color);
    box(x,y,width,h,color);
    box(x+w-width,y,width,h,color);
}

void Canvas::heading413(int x,int y,int w,const std::wstring& s,bool light) {
    box(x,y,w,25,light ? colors.choiceField : colors.tab);
    text(s,x,y,w,25,type413::compactHeading,light ? colors.ink : colors.paper);
}
void Canvas::radio413(int x,int y,bool on) {
    ellipse(x,y,14,14,on ? colors.amber : colors.tab,colors.border);
    if (on) {
        line(x+3,y+7,x+6,y+10,colors.ink,1.5f);
        line(x+6,y+10,x+11,y+4,colors.ink,1.5f);
    }
}
void Canvas::choice413(int x,int y,int w,const std::wstring& s,bool on,bool focus,bool radio) {
    if (focus) outline(x,y,w,22,colors.amber);
    if (radio) radio413(x+5,y+4,on);
    else {
        outline(x+5,y+5,13,13,colors.tab,1);
        if (on) box(x+7,y+7,9,9,colors.amber);
    }
    text(s,x+22,y,w-22,22,type413::label,colors.paper,true);
}

void Table413::row(int i,std::initializer_list<int> edges,const std::vector<std::wstring>& values,bool left,std::optional<DWORD> textColor) const {
    int top=y+i*height/rows;
    int pitch=y+(i+1)*height/rows-top;
    int col=0,previous=x;
    for (int end:edges) {
        c.box(previous,top,end-previous,pitch,c.colors.border);
        c.box(previous+1,top+1,end-previous-2,pitch-2,
              first+i==current ? c.colors.selectedTap : field.value_or(c.colors.well));
        c.text(values[col],previous+2,top,end-previous-4,pitch,type413::label,textColor.value_or(c.colors.paper),left && col>0);
        previous=end;
        ++col;
    }
    if (first+i==selected) c.outline(x,top,previous-x,pitch+1,c.colors.amber);
}

void stageSymbol(Canvas& c, Stage stage, int x, int y, int w, int h, DWORD ink) {
    const auto line=[&](int a,int b,int d,int e) {
        c.line(x+a*w/16.f,y+b*h/16.f,x+d*w/16.f,y+e*h/16.f,ink,1.7f);
    };
    switch (stage) {
    case Stage::input:  line(2,2,14,8); line(14,8,2,14); line(2,14,2,2); break;
    case Stage::invert:
        c.text(L"Ø",x,y-1,w,h+2,std::min(w,h),ink,false,false,false,L"Arial");
        break;
    case Stage::delay: line(1,13,5,3); line(5,3,9,13); line(9,13,1,13);
        line(12,5,12,12); line(10,7,15,7); line(12,12,15,12); break;
    case Stage::lowCut: line(1,13,4,13); line(4,13,8,4); line(8,4,15,4); break;
    case Stage::gate: line(2,14,6,14); line(6,14,8,7); line(8,7,14,2); break;
    case Stage::eq: line(1,10,4,9); line(4,9,6,5); line(6,5,8,4);
        line(8,4,11,8); line(11,8,15,8); break;
    case Stage::dynamics: line(2,14,8,7); line(8,7,14,4); break;
    case Stage::insert:
        line(0,8,5,8); line(11,8,16,8);
        c.ellipse(x+4*w/16,y+5*h/16,w/5,h/3,c.colors.face,ink);
        c.ellipse(x+9*w/16,y+5*h/16,w/5,h/3,c.colors.face,ink); break;
    case Stage::fader: line(1,8,15,8); line(6,3,10,3); line(10,3,10,13);
        line(10,13,6,13); line(6,13,6,3); break;
    }
}

void listRowFrame413(Canvas& c,int x,int y,int width,int height,bool focused,bool applied) {
    const auto& p=c.colors;
    const int inset=focused ? 2 : 1;
    c.box(x,y,width,height,focused ? p.amber : p.border);
    c.box(x+inset,y+inset,width-2*inset,height-2*inset,applied ? p.selectedTap : p.tab);
}

// Coordinates describe the plotting surface. Both bands of the rim sit outside it.
void plotFrame413(Canvas& c,int x,int y,int w,int h,int rim,DWORD field) {
    c.box(x-2*rim,y-2*rim,w+4*rim,h+4*rim,c.colors.well);
    c.box(x-rim,y-rim,w+2*rim,h+2*rim,c.colors.border);
    c.box(x,y,w,h,field);
}
void bracketHeading413(Canvas& c,int x,int y,int w,const wchar_t* name,int labelWidth,const TextStyle& style) {
    const int center=x+w/2;
    for (int side:{-1,1}) {
        const int edge=center+side*(w/2-4);
        c.line(edge,y+9,center+side*(labelWidth/2+2),y+9,c.colors.border,2);
        c.line(edge,y+9,edge,y+17,c.colors.border,2);
    }
    c.text(name,x,y,w,21,style,c.colors.paper);
}
void value413(Canvas& c, int x, int y, int w, const std::wstring& label, const std::wstring& unit) {
    c.box(x,y,w,18,c.colors.paper);
    c.text(label,x,y,w,18,type413::value,c.colors.ink);
    c.text(unit,x+w+1,y,22,18,type413::detail,c.colors.paper,true);
}

void button413(Canvas& c, int x, int y, int w, const std::wstring& label, bool on) {
    c.pixelBox(x,y,w,20,on ? c.colors.amber : c.colors.border);
    c.text(label,x,y,w,20,type413::value,c.colors.ink);
}

std::wstring uppercase(std::wstring text) {
    std::transform(text.begin(),text.end(),text.begin(),[](wchar_t ch){return wchar_t(std::towupper(ch));});
    return text;
}
void Encoder::capitalizeLabels() {
    name=uppercase(name);
    button=uppercase(button);
    leftChoice=uppercase(leftChoice);
    rightChoice=uppercase(rightChoice);
}
void Encoder::separateUnit() {
    if (!unit.empty()) return;
    const auto space=value.rfind(L' ');
    if (space==std::wstring::npos) return;
    const auto suffix=value.substr(space+1);
    if (suffix==L"dB" || suffix==L"ms" || suffix==L"%" || suffix==L"Hz") {
        unit=suffix;
        value.resize(space);
    }
}
void knob413(Canvas& c, int x, int y, const Encoder& e, float origin) {
    const bool marker=e.positionMarker || (e.arcOrigin ? e.position==*e.arcOrigin : e.unit==L"Hz");
    c.dial(x,y,18,e.position,e.arcOrigin.value_or(origin),4.f,c.colors.paper,marker);
}

void footer413(Canvas& c, const Encoders& encoders, const std::array<float,6>& origins,const TextStyle& names) {
    for (int i=0; i<int(encoders.size()); ++i) {
        const auto& e = encoders[i];
        const int x=frame413::columnLeft(i), w=frame413::columnWidth(i);
        c.pixelBox(x,frame413::footerTop,w,56,c.colors.well);
        if (!e.name.empty()) {
            if (e.position < 0) {
                if (e.turnIcon == ActionIcon::none) c.selectorRing(x+30,432,19);
                else c.actionIcon413(x+30,432,e.turnIcon);
                c.text(e.name,x+49,403,w-49,23,names,c.colors.paper);
                if (!e.value.empty()) {
                    c.box(x+57,431,52,18,c.colors.choiceField);
                    c.text(e.value,x+57,431,52,18,type413::value,c.colors.ink);
                }
            } else {
                knob413(c,x+27,432,e,origins[i]);
                c.text(e.name,x+49,403,w-49,23,names,c.colors.paper);
                value413(c,x+54,431,51,e.value,e.unit);
            }
        }
        if (!e.leftChoice.empty()) {
            const int half=w/2;
            button413(c,x,460,half,e.leftChoice,e.button==e.leftChoice);
            button413(c,x+half,460,w-half,e.rightChoice,e.button==e.rightChoice);
        } else if (e.button.empty()) c.pixelBox(x,460,w,20,c.colors.well);
        else button413(c,x,460,w,e.button,e.lit);
    }
}

namespace {
DWORD segmentColor(const Palette& colors,int i,bool yellow,bool lit) {
    if (i==0) return lit ? colors.clipLit : colors.clipUnlit;
    if (yellow) return lit ? colors.amber : colors.meterAmberUnlit;
    return lit ? colors.meterGreenLit : colors.meterGreenUnlit;
}
}
void Canvas::horizontalMeter(int x,int y,int w,int h,float db,bool scale) {
    for (int i=0;i<homeLevelRows;++i) {
        const int left=x+(homeLevelRows-i-1)*w/homeLevelRows;
        const int width=x+(homeLevelRows-i)*w/homeLevelRows-left;
        const int threshold=homeThreshold(i);
        box(left,y,width-std::max(1,width/4),h,segmentColor(colors,i,i<homeLevelRows/2,db>=threshold));
        if (scale && (i==0 || threshold==-2 || threshold==-6 || threshold==-12 || threshold==-18 || threshold==-42))
            text(i ? std::to_wstring(threshold) : L"Clip",left+width/2-13,y+h,26,15,type413::scale,colors.paper);
    }
}
MeterGrid413::MeterGrid413(int top,int height,int count) : rows(count) {
    const int nearest=std::max(1,(height+rows/2)/rows);
    pitch=std::max(1,(height+std::max(1,nearest/3))/rows);
    cell=std::max(1,pitch-std::max(1,pitch/3));
    first=top+(height-span()+1)/2;
}

void levelMeter413(Canvas& c, int x, int top, int labelsX, float peak) {
    const auto& p=c.colors;
    const float db=meterDb(peak);
    for (int i=0; i<int(std::size(meterThresholds413)); ++i) {
        const int threshold=meterThresholds413[i], y=top+meterPitch413*i;
        const bool lit=db>=threshold;
        const auto color=i==0 ? (lit?p.clipLit:p.clipUnlit) : i<8 ? (lit?p.amber:p.meterAmberUnlit)
                                                                  : (lit?p.meterGreenLit:p.meterGreenUnlit);
        c.meterCell413(x,y,31,meterPitch413,color);
        if (labelsX>=0 && (i==0 || i==2 || i==4 || i==7 || i==10 || i==13))
            c.text(i ? std::to_wstring(threshold) : L"Clip",labelsX,y-4,32,17,type413::scale,p.paper);
    }
}

void Canvas::meterCell413(int x,int y,int w,int pitch,DWORD color) {
    box(x,y,w,std::max(1,pitch-std::max(1,pitch/3)),color);
}

void Canvas::levelCells413(int x,int y,int w,int h,float db,LevelScale413 scale) {
    // The Mix Bus bank has four LED intervals between consecutive printed ticks.
    constexpr int bankThresholds[]={0,-1,-2,-4,-6,-9,-12,-15,-18,-21,-24,-30,-36,-42,-48,-54,-60,-66};
    const bool bank=scale==LevelScale413::meterBank;
    const bool compact=scale==LevelScale413::effects;
    const int rows=bank ? int(std::size(bankThresholds)) : compact ? homeLevelRows/2 : homeLevelRows;
    if (scale==LevelScale413::home) {
        meterStack413(x,w,MeterGrid413(y,h,rows),[&](int i) {
            return segmentColor(colors,i,i<rows/2,db>=homeThreshold(i));
        });
        return;
    }
    for (int i=0;i<rows;++i) {
        const int threshold=bank ? bankThresholds[i] : homeThreshold(compact ? 2*i : i);
        const int top=i*h/rows, pitch=(i+1)*h/rows-top;
        const auto color=segmentColor(colors,i,i<rows/2,db>=threshold);
        meterCell413(x,y+top,w,pitch,color);
    }
}
void Canvas::meter(int x, int y, int w, int h, float db) {
    box(x, y, w, h, colors.well);
    if (&colors==&palette413) {
        levelCells413(x+2,y,w-4,h,db,LevelScale413::home);
        return;
    }
    for (int i = 0; i < levelRows; ++i) {
        box(x + 2, y + i * h / levelRows, w - 4, rowHeight(i, h, levelRows),
            segmentColor(colors,i,i<=levelRows/2,db>=levelDb[i]));
    }
}
void Canvas::meterLabels(int x, int y, int w, int h, int fontSize, DWORD color, bool compact) {
    const MeterGrid413 grid(y,h,homeLevelRows);
    for (int i = 0; i < levelRows; ++i) {
        int db = levelDb[i];
        if (db != 0 && db != -6 && db != -12 && db != -18 && db != -60 &&
            !(compact ? db == -36 : db == -2 || db == -30 || db == -42)) continue;
        const int mid=&colors==&palette413 ? grid.y(i)+grid.cell/2 :
            y+i*h/levelRows+rowHeight(i,h,levelRows)/2;
        text(i ? std::to_wstring(db) : L"Clip", x, mid - fontSize, w, 2 * fontSize, fontSize, color);
    }
}
void Canvas::gainReduction(int x, int y, int w, int h, float db, int rows, int dbPerRow) {
    for (int i = 0; i < rows; ++i)
        box(x, y + i * h / rows, w, rowHeight(i, h, rows),
            db > 0 && db >= i * dbPerRow ? colors.clipLit : colors.clipUnlit);
}
void Canvas::processingReduction413(int x,int y,int w,int h,float db,bool gate,bool detailed) {
    // Row positions of the printed dB ticks on Rack 4.13 (photos 214454 and 214456).
    struct Tick { int row, db; };
    constexpr Tick gateTicks[]={{0,0},{2,6},{7,18},{12,30},{19,48}};
    constexpr Tick dynTicks[]={{0,0},{1,3},{3,6},{8,12},{14,18}};
    constexpr int fullRows=24, overviewRows=22;
    const auto& ticks=gate ? gateTicks : dynTicks;
    const int rows=detailed ? fullRows : overviewRows;
    const MeterGrid413 grid(y,h,rows);
    int tick=1;
    meterStack413(x,w,grid,[&](int i) {
        const float row=i*float(fullRows-1)/(rows-1);
        while (tick+1<int(std::size(ticks)) && row>ticks[tick].row) ++tick;
        const auto a=ticks[tick-1], b=ticks[tick];
        const float threshold=a.db+(row-a.row)*(b.db-a.db)/(b.row-a.row);
        return db>0 && db>=threshold ? colors.clipLit : colors.clipUnlit;
    });
    if (detailed) for (const auto& mark : ticks) {
        if (mark.db) text(L"−"+std::to_wstring(mark.db),x+w,grid.y(mark.row)+grid.cell/2-8,
                          30,16,type413::scale,colors.paper);
    }
}

void Canvas::automixReduction413(int x, int y, int w, int h, float db) {
    constexpr int rows = 12, dbPerRow = 2;
    meterStack413(x,w,MeterGrid413(y,h,rows),[&](int i) {
        return db>i*dbPerRow ? color413::routeActive : colors.spectrum[2];
    });
}
void Canvas::fader(int x, int y, int w, int h, float position, float db) {
    panel(x, y, w, h, colors.well, 3);
    int rail = x + w / 3;
    box(rail - 1, y + 5, 3, h - 10, colors.background);
    int at = y + 3 + int((1 - std::clamp(position, 0.f, 1.f)) * (h - 17));
    box(rail - 5, at, 11, 11, colors.paper);
    box(rail - 5, at + 5, 11, 2, colors.tab);
    meter(x + w / 2, y + 3, w / 2 - 2, h - 6, db);
}
void Canvas::status(const std::wstring &strip, const std::wstring &source, const SYSTEMTIME &now,
                    int icon, int color, int clockSource, unsigned rate, int currentScene,
                    const std::wstring& sceneName, const std::wstring& nextScene,
                    const std::wstring& usbName, const wchar_t* elapsed, bool recording, bool playing) {
    activeTabWidth=0;
    box(0, 0, 800, 480, colors.background);
    panel(2, 2, 91, 78);
    text(strip, 6, 4, 83, 24, 17, colors.textInk, true, true);
    text(source, 6, 53, 82, 22, 16, colors.textInk, false, true);
    stripIcon(icon, 26, 26);
    if (color % 8) box(88, 6, 4, 69, stripColors[color % 8]);
    panel(97, 2, 64, 43, colors.tab);
    wchar_t number[8] = L"--";
    if (currentScene >= 0) swprintf_s(number,L"%02d",currentScene+1);
    text(number, 97, 2, 64, 43, 33, colors.amber);
    panel(162, 2, 153, 43);
    auto state = g.Save();
    g.SetClip(Gdiplus::Rect(162, 2, 154, 21), CombineModeIntersect);
    panel(162, 2, 153, 43, colors.tab);
    g.Restore(state);
    line(163, 23, 314, 23, colors.border);
    text(sceneName,168,2,144,20,16,colors.amber,true,true);
    text(nextScene, 168, 23, 144, 20, 16, colors.textInk, false, true);
    panel(316, 2, 180, 43);
    line(317, 23, 495, 23, colors.border);
    line(391, 24, 391, 43, colors.border);
    line(418, 24, 418, 43, colors.border);
    text(usbName, 320, 3, 172, 20, 15, colors.textInk, false, true);
    text(elapsed, 317, 24, 74, 20, 15);
    if (recording) ellipse(400, 28, 12, 12, colors.recordLed, colors.ink);
    else if (playing) text(L"▶",391,24,26,20,14,colors.textInk,true);
    else box(400, 29, 10, 10, colors.ink);
    text(recording ? L"REC" : playing ? L"PLAY" : L"STOP", 419, 24, 76, 20, 15);
    panel(498, 2, 166, 43);
    line(581, 3, 581, 44, colors.border);
    line(499, 23, 663, 23, colors.border);
    const auto statusField = [&](int x, int y, DWORD light, const wchar_t* label, const wchar_t* value) {
        box(x + 5, y + 7, 7, 7, light);
        text(label, x + 17, y, 18, 20, 15, colors.textInk, false, true);
        text(value, x + 37, y, 45, 20, 15, colors.textInk, false, true);
    };
    constexpr const wchar_t* clockLabels[] = {L"L", L"A", L"B", L"C"};
    statusField(498, 2, colors.statusInactive, L"A:", L"–");
    statusField(498, 23, colors.statusInactive, L"B:", L"–");
    statusField(581, 2, clockSource == 0 ? colors.statusReady : colors.statusUnlocked, clockLabels[clockSource], rate == x32::sampleRate44k1 ? L"44.1K" : L"48K");
    statusField(581, 23, colors.statusReady, L"C:", L"X-USB");
    wchar_t time[12];
    swprintf_s(time, L"%02d:%02d", now.wHour, now.wMinute);
    panel(666, 2, 131, 43, colors.tab);
    textRight(time, 667, 2, 99, 43, 29, colors.amber);
    swprintf_s(time, L":%02d", now.wSecond);
    text(time, 764, 18, 31, 24, 17, colors.amber);
}
void Canvas::pageBody(bool fullHeight) {
    panel(2, 83, 795, fullHeight ? 394 : 308, colors.face, 6);
    if (activeTabWidth) box(activeTabX+1,80,activeTabWidth-2,6,colors.face);
}
void Canvas::tabTitle(int x, int w, const wchar_t *name, bool selected, bool available) {
    if (selected) { activeTabX=x; activeTabWidth=w; }
    int top = selected ? 48 : 54;
    panel(x, top, w, 87 - top, selected ? colors.face : colors.tab, 7);
    const auto hint = g.GetTextRenderingHint();
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    text(name, x, top, w, 82 - top, 17, available ? colors.textInk : colors.border, true, false, true);
    g.SetTextRenderingHint(hint);
}
void Canvas::verticalText(const std::wstring& label,int x,int bottom,int width,int height) {
    auto state = g.Save();
    g.TranslateTransform(float(x),float(bottom));
    g.RotateTransform(-90);
    text(label,0,0,width,height,13,colors.textInk,false,true);
    g.Restore(state);
}
void Canvas::verticalText(const std::wstring& label,int x,int bottom,int width,int height,const TextStyle& style,DWORD color) {
    auto state=g.Save();
    g.TranslateTransform(float(x),float(bottom));
    g.RotateTransform(-90);
    text(label,0,0,width,height,style,color,true);
    g.Restore(state);
}
void Canvas::encoder(int i, const Encoder &e) {
    int x = i * 800 / 6 + 2, w = (i + 1) * 800 / 6 - x - 3;
    panel(x, 396, w, 80, colors.face, 6);
    if (e.position >= 0)
        dial(x + 22, 425, 18, e.position);
    int left = e.position >= 0 ? 42 : 3;
    text(e.name, x + left, 398, w - left - 3, 23, 16);
    if (!e.value.empty())
        readout(e.value, x + left + 1, 423, w - left - 6, e.unit);
    if (!e.leftChoice.empty()) {
        int half = (w-9)/2;
        badge(e.leftChoice,x+4,451,half,e.button==e.leftChoice);
        badge(e.rightChoice,x+5+half,451,w-9-half,e.button==e.rightChoice);
    } else if (!e.button.empty())
        badge(e.button, x + 4, 451, w - 8, e.lit);
}
} // namespace lcd
