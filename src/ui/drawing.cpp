#include "drawing.h"

namespace rackart {
using namespace Gdiplus;
void fill(Graphics &g, int x, int y, int w, int h, DWORD rgb) {
    SolidBrush brush(Color(0xff000000 | rgb));
    g.FillRectangle(&brush, x, y, w, h);
}
void label(Graphics &g, const std::wstring &s, int x, int y, int w, int h, int size, DWORD rgb,
           bool centered, bool bold) {
    Font font(L"Segoe UI", float(size), bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    SolidBrush brush(Color(0xff000000 | rgb));
    StringFormat format;
    format.SetAlignment(centered ? StringAlignmentCenter : StringAlignmentNear);
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    g.DrawString(s.c_str(), -1, &font, RectF(float(x), float(y), float(w), float(h)), &format, &brush);
}
} // namespace rackart
