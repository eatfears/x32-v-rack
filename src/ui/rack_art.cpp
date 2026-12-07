#include "rack_art.h"
#include "math_constants.h"
#include <algorithm>
#include <cmath>

using namespace Gdiplus;
namespace rackart {
DWORD mixColor(DWORD from, DWORD to, float amount) {
    auto part = [&](int shift) {
        int a = (from >> shift) & 255, b = (to >> shift) & 255;
        return DWORD(std::lround(a + (b - a) * amount)) << shift;
    };
    return part(16) | part(8) | part(0);
}
namespace {
constexpr DWORD cream = 0xe7e6dc, silver = 0xb9c0bd, grey = 0x929996, dark = 0x101213;
constexpr float rad = x32::math::pi<float> / 180.f;
const RectF channelWindow(346, 43, 57, 33);
Color rgb(DWORD c, BYTE alpha = 255) { return Color(alpha, BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); }

void rounded(GraphicsPath &path, float x, float y, float w, float h, float r) {
    float d = std::min({2 * r, w, h});
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
}
void plate(Graphics &g, float x, float y, float w, float h, float r, DWORD top, DWORD bottom, DWORD edge,
           float angle = 90) {
    GraphicsPath path;
    rounded(path, x, y, w, h, r);
    LinearGradientBrush brush(RectF(x - 1, y - 1, w + 2, h + 2), rgb(top), rgb(bottom), angle);
    Pen outline(rgb(edge), 1.f);
    g.FillPath(&brush, &path);
    g.DrawPath(&outline, &path);
}
void disc(Graphics &g, float x, float y, float r, DWORD top, DWORD bottom) {
    LinearGradientBrush brush(RectF(x - r - 1, y - r - 1, 2 * r + 2, 2 * r + 2), rgb(top), rgb(bottom), 65.f);
    g.FillEllipse(&brush, x - r, y - r, 2 * r, 2 * r);
}
void line(Graphics &g, float x, float y, float xx, float yy, DWORD color, float size = 1) {
    Pen p(rgb(color), size);
    g.DrawLine(&p, x, y, xx, yy);
}
void radial(Graphics &g, int x, int y, float a, float from, float to, DWORD color, float w = 1) {
    float dx = std::cos(a * rad), dy = std::sin(a * rad);
    line(g, x + from * dx, y + from * dy, x + to * dx, y + to * dy, color, w);
}
void print(Graphics &g, const std::wstring &s, int x, int y, int size, DWORD color = cream) {
    Font font(L"Segoe UI", float(size), FontStyleBold, UnitPixel);
    SolidBrush b(rgb(color));
    StringFormat format(StringFormat::GenericTypographic());
    format.SetAlignment(StringAlignmentCenter);
    format.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(s.c_str(), -1, &font, PointF(float(x), float(y)), &format, &b);
}
float fastenerAngle(int x, int y) {
    // Panel coordinates give each fastener a repeatable orientation.
    unsigned hash = unsigned(x) * 73856093u ^ unsigned(y) * 19349663u;
    return float((hash ^ (hash >> 16)) % 360u);
}
void screw(Graphics &g, int x, int y, float r = 4) {
    disc(g, x, y, r + 1, 0x080909, 0x666a68);
    disc(g, x, y, r, 0x828580, 0x212324);
    const float slot = fastenerAngle(x, y);
    for (float angle : {slot, slot + 90.f}) {
        radial(g, x, y + 1, angle, -r * .63f, r * .63f, 0x676863, 1.8f);
        radial(g, x, y, angle, -r * .63f, r * .63f, 0x131516, 2.f);
    }
}
// One atlas frame spans 96 panel units.
constexpr int tileSize = 384;
void materialTile(Graphics &g, Bitmap &atlas, int tile, const Control &c, ImageAttributes *attributes = nullptr) {
    g.DrawImage(&atlas, Gdiplus::Rect(c.x - 48, c.y - 48, 96, 96), tile % 4 * tileSize, tile / 4 * tileSize, tileSize,
                tileSize, UnitPixel, attributes);
}
void chrome(Graphics &g, float x, float y, float w, float h, float r) {
    GraphicsPath path;
    rounded(path, x, y, w, h, r);
    LinearGradientBrush brush(RectF(x - .5f, y, w + 1, h), rgb(0x282929), rgb(0x3c3b39), 0.f);
    Color stops[] = {rgb(0x252728), rgb(0x686966), rgb(0xe4e2d5), rgb(0xfff9e9),
                     rgb(0x9e9e96), rgb(0x4c5051), rgb(0x939799), rgb(0x333536)};
    REAL at[] = {0, .09f, .23f, .31f, .43f, .68f, .89f, 1};
    brush.SetInterpolationColors(stops, at, 8);
    g.FillPath(&brush, &path);
}
void drawEars(Graphics &g, TextureBrush &texture) {
    plate(g, 0.6f, .6f, width - 1.2f, height - 1.2f, 5, 0xb6bab4, 0x696f6e, 0x525653, 103);
    GraphicsPath ears;
    rounded(ears, .6f, .6f, width - 1.2f, height - 1.2f, 5);
    g.FillPath(&texture, &ears);
    for (int x : {28, 1572})
        for (int y : {124, 311}) {
            plate(g, x - 17, y - 11, 34, 22, 11, 0x646865, 0xd1d2c8, 0x777b76);
            plate(g, x - 16, y - 10, 32, 20, 10, 0x151718, 0x1b1c1c, 0x454947);
        }
}
void bodyOutline(GraphicsPath &body, bool back) {
    if (back)
        rounded(body, 91, 1, 1418, height - 2, 3);
    else {
        body.AddLine(87.f, 1.f, 1513.f, 1.f);
        body.AddBezier(1513.f, 1.f, 1523.f, 150.f, 1523.f, 287.f, 1513.f, height - 1);
        body.AddLine(1513.f, height - 1, 87.f, height - 1);
        body.AddBezier(87.f, height - 1, 77.f, 287.f, 77.f, 150.f, 87.f, 1.f);
        body.CloseFigure();
    }
}
void chassis(Graphics &g, bool back, TextureBrush &texture) {
    GraphicsPath body;
    bodyOutline(body, back);
    LinearGradientBrush finish(RectF(0, 0, width, height), rgb(0x444344), rgb(0x282729), 78.f);
    g.FillPath(&finish, &body);
    g.FillPath(&texture, &body);
    line(g, 89, 4, 1511, 4, 0x646762);
    if (!back)
        for (int x : {104, 1492}) {
            plate(g, x - 11, 29, 23, 384, 11, 0x151617, 0x343434, 0x1e1e1f);
            chrome(g, x - 9, 29, 19, 380, 9);
            disc(g, x, 39, 7.8f, 0xe8e8dd, 0x90938e);
            line(g, x - 4, 45, x - 4, 391, 0xdedfd5, 1.3f);
        }
}

void quarterJack(Graphics &g, int x, int y, int r) {
    disc(g, x, y, r + 2, 0x101112, 0x777d76);
    PointF nut[6];
    const float rotation = fastenerAngle(x, y);
    for (int i = 0; i < 6; i++) {
        const float angle = (rotation + i * 60.f) * rad;
        nut[i] = {x + r * std::cos(angle), y + r * std::sin(angle)};
    }
    LinearGradientBrush metal(Gdiplus::Rect(x - r, y - r, 2 * r, 2 * r), rgb(0xefeee1), rgb(0x858780), 65.f);
    Color facets[] = {rgb(0x747573), rgb(0xf4f3e8), rgb(0xa6a7a4), rgb(0x595b5c), rgb(0xe0e0d5)};
    REAL at[] = {0, .25f, .42f, .66f, 1};
    metal.SetInterpolationColors(facets, at, 5);
    g.FillPolygon(&metal, nut, 6);
    disc(g, x, y, r * .78f, 0x757872, 0xd6d6c9);
    disc(g, x, y, r * .61f, 0x060707, 0x232627);
    disc(g, x + 0.5f, y + 1, r * .38f, 0x0c0d0e, 0x040505);
    Pen glint(rgb(0xf2f1e8), 1.2f);
    g.DrawArc(&glint, x - r * .74f, y - r * .74f, 1.48f * r, 1.48f * r, 191.f, 93.f);
}
GraphicsState depress(Graphics &g, const Control &c, float depth) {
    auto saved = g.Save();
    if (depth > 0) {
        g.TranslateTransform(float(c.x), c.y + 1.8f * depth);
        g.ScaleTransform(1 - .075f * depth, 1 - .095f * depth);
        g.TranslateTransform(float(-c.x), float(-c.y));
    }
    return saved;
}
} // namespace
void navigationKey(Graphics &g, int id, float depth) {
    const Gdiplus::Point directions[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    int i = id - pageLeft;
    const auto &c = controls[id];
    const auto &corners = navigation[i].corners;
    GraphicsPath face;
    for (int j = 0; j < 6; ++j) {
        const auto v = corners[j];
        auto towards = [&](Vertex other) {
            float dx = float(other.x - v.x), dy = float(other.y - v.y);
            float rounding = i < 2 && (v.x < 1015 || v.x > 1100) ? 11.f : 3.f;
            float t = std::min(.48f, rounding / std::hypot(dx, dy));
            return PointF(v.x + dx * t, v.y + dy * t);
        };
        PointF corner(float(v.x), float(v.y));
        face.AddBezier(towards(corners[(j + 5) % 6]), corner, corner, towards(corners[(j + 1) % 6]));
    }
    face.CloseFigure();
    RectF bounds;
    face.GetBounds(&bounds);
    LinearGradientBrush rubber(bounds, rgb(0x393a3b), rgb(0x2d2e2f), 90.f);
    LinearGradientBrush bevel(bounds, rgb(0x505152), rgb(0x1d1e1e), 90.f);
    Pen rim(&bevel, 1.f);
    auto saved = depress(g, c, depth);
    g.FillPath(&rubber, &face);
    if (id == layerUp || id == layerDown) {
        GraphicsState unclipped = g.Save();
        g.SetClip(&face, CombineModeIntersect);
        SolidBrush slope(id == layerUp ? rgb(0x262728) : rgb(0x434445));
        g.FillRectangle(&slope, bounds.X, id == layerUp ? bounds.GetBottom() - 9 : bounds.Y,
                        bounds.Width, 9.f);
        g.Restore(unclipped);
    }
    g.DrawPath(&rim, &face);

    const auto d = directions[i];
    Gdiplus::Point arrow[] = {{c.x + 5*d.X, c.y + 5*d.Y},
                     {c.x - 3*d.X - 4*d.Y, c.y - 3*d.Y + 4*d.X},
                     {c.x - 3*d.X + 4*d.Y, c.y - 3*d.Y - 4*d.X}};
    SolidBrush ink(rgb(cream));
    g.FillPolygon(&ink, arrow, 3);
    g.Restore(saved);
}
namespace {
void drawPocket(Graphics &g, GraphicsPath &pocket, float edgeWidth) {
    RectF bounds;
    pocket.GetBounds(&bounds);
    SolidBrush gap(rgb(0x0b0c0c));
    LinearGradientBrush lip(bounds, rgb(0x171819), rgb(0x424341), 90.f);
    Pen edge(&lip, edgeWidth);
    g.FillPath(&gap, &pocket);
    g.DrawPath(&edge, &pocket);
}
void keyPocket(Graphics &g, const Control &c, float w, float h, float radius) {
    constexpr float gap = 1.75f;
    constexpr float rim = gap + 1.4f;
    plate(g, c.x - w / 2 - rim, c.y - h / 2 - rim, w + 2 * rim, h + 2 * rim,
          radius + rim, 0x48494a, 0x28292a, 0x1b1c1d);
    GraphicsPath pocket;
    rounded(pocket, c.x - w / 2 - gap, c.y - h / 2 - gap, w + 2 * gap, h + 2 * gap, radius + gap);
    drawPocket(g, pocket, .8f);
}
void navigationPocket(Graphics &g) {
    GraphicsPath pocket;
    pocket.AddBezier(1020, 313, 1040, 309, 1075, 309, 1095, 313);
    pocket.AddBezier(1095, 313, 1103, 314, 1106, 318, 1107, 326);
    pocket.AddBezier(1107, 326, 1109, 338, 1109, 354, 1107, 366);
    pocket.AddBezier(1107, 366, 1106, 374, 1103, 378, 1095, 379);
    pocket.AddBezier(1095, 379, 1075, 383, 1040, 383, 1020, 379);
    pocket.AddBezier(1020, 379, 1012, 378, 1009, 374, 1008, 366);
    pocket.AddBezier(1008, 366, 1006, 354, 1006, 338, 1008, 326);
    pocket.AddBezier(1008, 326, 1009, 318, 1012, 314, 1020, 313);
    pocket.CloseFigure();
    drawPocket(g, pocket, 1.5f);
}
void front(Graphics &g, TextureBrush &texture) {
    chassis(g, false, texture);
    plate(g, 303, 25, 143, 388, 8, 0x353837, 0x292b2c, 0x3e4140);
    plate(g, 328, 34, 95, 162, 8, 0x181a1b, 0x1d1e20, 0x252728);
    plate(g, channelWindow.X, channelWindow.Y, channelWindow.Width, channelWindow.Height, 4,
          0x0e1011, 0x1d1b18, 0x45483f);
    // The upper rim corners are steeper than the lower ones on the cast bezel.
    GraphicsPath rim;
    rim.AddArc(463, 33, 33, 33, 180, 90);
    rim.AddArc(1100, 33, 33, 33, 270, 90);
    rim.AddArc(1049, 321, 84, 84, 0, 90);
    rim.AddArc(463, 321, 84, 84, 90, 90);
    rim.CloseFigure();
    LinearGradientBrush edge(Gdiplus::Rect(463, 33, 671, 373), rgb(0x696b69), rgb(0x121314), 85.f);
    Color bevel[] = {rgb(0x82837c), rgb(0x363739), rgb(0x1d1e20), rgb(0x252628), rgb(0x111214)};
    REAL positions[] = {0, .015f, .04f, .93f, 1};
    edge.SetInterpolationColors(bevel, positions, 5);
    g.FillPath(&edge, &rim);
    line(g,484,35,1110,35,0x777876,1.f);
    line(g,485,37,1109,37,0x454746,1.4f);
    GraphicsPath inset;
    inset.AddArc(472, 43, 27, 27, 180, 90);
    inset.AddArc(1096, 43, 27, 27, 270, 90);
    inset.AddArc(1055, 327, 68, 68, 0, 90);
    inset.AddArc(472, 327, 68, 68, 90, 90);
    inset.CloseFigure();
    LinearGradientBrush face(Gdiplus::Rect(472, 43, 651, 352), rgb(0x303332), rgb(0x252727), 85.f);
    g.FillPath(&face, &inset);
    g.FillPath(&texture, &inset);
    navigationPocket(g);
    plate(g, 562, 79, 472, 222, 6, 0x121414, 0x171919, 0x51534d);
    plate(g, 573, 82, 362, 216, 7, 0x0b0c0e, 0x303331, 0x101212);
    plate(g, 1149, 25, 142, 189, 8, 0x343736, 0x292c2b, 0x414340);
    plate(g, 1149, 224, 142, 189, 8, 0x343736, 0x292c2b, 0x414340);
    plate(g, 1341, 25, 126, 227, 8, 0x323535, 0x292c2b, 0x414340);
    plate(g, 128, 224, 126, 189, 8, 0x343736, 0x292b2b, 0x424440);
    print(g, L"USB", 191, 236, 11);
    print(g, L"DATA / AUDIO", 191, 332, 11);
    plate(g, 164, 342, 55, 30, 4, 0x161819, 0x373a38, 0x232524);
    plate(g, 170, 347, 43, 19, 2, 0xb3b6ad, 0x656963, 0x111212);
    plate(g, 174, 350, 35, 13, 1, 0x080a0b, 0x202221, 0x424542);
    line(g, 178, 353, 205, 353, 0x8c9088, 3);
    for (int pin = 0; pin < 4; pin++)
        line(g, 181 + pin * 7, 354, 181 + pin * 7, 356, 0xbbab7e, 1.6f);
    line(g, 184, 385, 200, 385, cream, 1.3f);
    line(g, 189, 385, 194, 381, cream);
    line(g, 189, 385, 194, 389, cream);
    disc(g, 182, 385, 2.4f, cream, cream);
    disc(g, 195, 381, 1.5f, cream, cream);
    const wchar_t *types[] = {L"IN", L"AUX/FX", L"BUS", L"DCA", L"MAIN", L"MATRIX"};
    const wchar_t *db[] = {L"CLIP", L"−3", L"−6", L"−9", L"−12", L"−18", L"−30", L"SIG"};
    for (int i = 0; i < 6; i++)
        print(g, types[i], 366, int(typeRow(i)), 8);
    for (int i = 0; i < 8; i++)
        print(g, db[i], 391, int(inputRow(i)), 8, silver);
    print(g, L"PUSH", 341, 176, 8);
    line(g, 376, 221, 376, 286, grey, 1.5f);
    for (auto id : {soloKey, muteKey, clearSoloKey}) {
        auto c = controls[id];
        print(g, c.name, c.x, 237, 11);
    }
    for (auto id : {channelLevel, mainLevel}) {
        auto c = controls[id];
        print(g, c.name, c.x, 297, 11);
        for (int i = 0; i < 13; ++i) {
            float a = (135 + i * 22.5f) * rad;
            auto mark = (ringDb[i] > 0 ? L"+" : L"") + std::to_wstring(ringDb[i]);
            print(g, mark, c.x + int(53 * std::cos(a)), c.y + int(50 * std::sin(a)), 8,
                  silver);
        }
    }
    print(g, L"M/C", 970, 280, 8);
    print(g, L"SOLO", 970, 288, 8);
    print(g, L"L", 1004, 280, 8);
    print(g, L"R", 1021, 280, 8);
    for (int i = 0; i < 18; i++)
        print(g, i == 0 ? L"CLIP" : std::to_wstring(mainThresholds[i]), 988, int(mainRow(i)), 7, silver);
    for (int i = 0; i < 5; ++i) {
        constexpr int endX[] = {589, 667, 754, 841, 919};
        constexpr int endY[] = {338, 349, 354, 349, 338};
        line(g, 622 + 66 * i, 309, endX[i], endY[i], 0x595c57, 2);
    }
    for (auto id : {talkLevel, monitorLevel}) {
        auto c = controls[id];
        print(g, c.name, c.x, 45, 11);
        for (int i = 0; i <= 10; i++) {
            float a = (150 + i * 24.f) * rad;
            disc(g, c.x + 32 * std::cos(a), c.y + 32 * std::sin(a), 1.9f, cream, silver);
        }
        print(g, L"MIN", c.x - 23, 130, 9);
        print(g, L"MAX", c.x + 22, 130, 9);
    }
    disc(g, 1217, 141, 4, cream, grey);
    line(g, 1218, 144, 1225, 156, cream, 3);
    Pen band(rgb(cream), 1.8f);
    g.DrawArc(&band, 1392, 138, 23, 24, 180, 180);
    line(g, 1394, 149, 1395, 157, cream, 3);
    line(g, 1413, 149, 1412, 157, cream, 3);
    quarterJack(g, controls[phonesSocket].x, controls[phonesSocket].y, 25);
    print(g, L"POWER", 1404, 306, 11);
    plate(g, 1372, 315, 64, 85, 6, 0x333534, 0x252727, 0x151718);
    GraphicsPath well;
    well.AddBezier(1377, 333, 1382, 330, 1387, 328, 1393, 326);
    well.AddLine(1393, 326, 1415, 326);
    well.AddBezier(1415, 326, 1421, 328, 1426, 330, 1431, 333);
    well.AddLine(1431, 333, 1431, 382);
    well.AddBezier(1431, 382, 1428, 389, 1380, 389, 1377, 382);
    well.CloseFigure();
    drawPocket(g, well, 1.f);
    print(g, L"ON  /  OFF", 1404, 411, 9);
}
void contactHole(Graphics &g, float x, float y, float radius) {
    disc(g, x, y, radius, 0x111213, 0x545451);
    disc(g, x, y - .35f, radius * .77f, 0x070809, 0x161617);
}
void midiSocket(Graphics &g, int x, int y) {
    disc(g, x, y + 1, 27, 0x101112, 0x1b1b1c);
    disc(g, x, y, 26, 0xcacbc6, 0x636463);
    disc(g, x, y, 23.6f, 0x434446, 0xb5b6b2);
    disc(g, x, y, 21.8f, 0x08090a, 0x171719);
    disc(g, x, y + 1, 18.5f, 0x303133, 0x454547);
    SolidBrush slot(rgb(0x0b0c0d));
    g.FillRectangle(&slot, x - 3.5f, y - 19.f, 7.f, 5.5f);
    for (int i = 0; i < 5; ++i) {
        float angle = 45.f * i * rad;
        contactHole(g, x + 12.6f * std::cos(angle), y + 12.6f * std::sin(angle), 2.45f);
    }
}
void xlr(Graphics &g, Jack j, bool female, bool latch = false) {
    int x = j.x, y = j.y;
    float r = float(j.radius);
    for (int sign : {-1, 1})
        screw(g, x + sign * 32, y + sign * 32, 5.8f);
    disc(g, x, y + 1, r + 1, 0x0b0c0d, 0x141516);
    disc(g, x, y, r, 0x464748, 0x222325);
    disc(g, x, y, r - 2, 0x323336, 0x28292b);
    const float openingRadius = r - (female ? 4.5f : 6.f);
    // In the rear panel photo the annular gap is about 8% of the input diameter.
    const float insertRadius = openingRadius - (female ? 0.16f * r : 7.f);
    disc(g, x, y, openingRadius, 0x08090a, 0x535456);
    disc(g, x, y, openingRadius - 1.5f, 0x08090a, 0x18191a);
    disc(g, x, y + (female ? 0.f : 2.5f), insertRadius,
         female ? 0x444447 : 0x141416, female ? 0x323234 : 0x252527);
    SolidBrush key(rgb(0x0e0e10));
    g.FillRectangle(&key, x - 4.f, y - r + 7, 8.f, 5.f);
    for (const Gdiplus::Point pin : {Gdiplus::Point(-13, 0), Gdiplus::Point(13, 0), Gdiplus::Point(0, 13)}) {
        float px = float(x + pin.X), py = float(y + pin.Y);
        if (female) {
            contactHole(g, px, py - 1, 4.4f);
        } else {
            disc(g, px + .9f, py + 1.6f, 4.2f, 0x08090a, 0x101012);
            disc(g, px, py + .6f, 3.7f, 0xcfac69, 0x6a4d29);
            disc(g, px - .4f, py - .9f, 3.15f, 0xffe6a3, 0xb78b4c);
        }
    }
    if (latch) {
        plate(g, x - 5, y - 43, 10, 17, 2, 0x626365, 0x90918f, 0x222325);
        drawInputLatch(g, j, false);
    }
}
void usbSocket(Graphics &g, Jack j) {
    plate(g, j.x - 20, j.y - 18, 40, 36, 1.8f, 0xd9d8d0, 0x92938f, dark);
    Gdiplus::Point opening[] = {{j.x - 15, j.y - 8}, {j.x - 9, j.y - 14}, {j.x + 9, j.y - 14},
                       {j.x + 15, j.y - 8}, {j.x + 15, j.y + 13}, {j.x - 15, j.y + 13}};
    SolidBrush hollow(rgb(0x101113));
    g.FillPolygon(&hollow, opening, 6);
    plate(g, j.x - 9, j.y - 3, 18, 7, 1, 0x48494a, 0x252629, 0x121314);
}
void network(Graphics &g, int x, int y, bool locking) {
    if (locking) {
        disc(g, x, y, 36, 0x929493, 0x47494a);
        disc(g, x, y, 33.5f, 0x101112, 0x191a1c);
        disc(g, x, y, 28, 0x3c3d3f, 0x292a2b);
    }
    if (!locking)
        plate(g, x - 27, y - 21, 54, 42, 2, 0xcacdc4, 0x777d74, dark);
    Gdiplus::Point opening[] = {{x - 20, y - 16}, {x + 20, y - 16}, {x + 20, y + 8}, {x + 12, y + 8},
                       {x + 12, y + 12}, {x + 7, y + 12}, {x + 7, y + 17}, {x - 7, y + 17},
                       {x - 7, y + 12}, {x - 12, y + 12}, {x - 12, y + 8}, {x - 20, y + 8}};
    SolidBrush hollow(rgb(0x0b0c0e));
    g.FillPolygon(&hollow, opening, 12);
    for (int n = 0; n < 8; ++n)
        line(g, x - 14 + n * 4, y - 14, x - 14 + n * 4, y - 9, 0x8e8165, 1.2f);
}
void rear(Graphics &g, TextureBrush &texture) {
    using namespace x32;
    chassis(g, true, texture);
    auto group = [&](int x, int y, int w, int h) { plate(g, x, y, w, h, 7, 0x282c2b, 0x1f2222, 0x90958d); };
    auto tag = [&](int cx, int y, int w, const std::wstring &text, bool light) {
        DWORD field = light ? 0xb5b9b1 : 0x272b29;
        plate(g, cx - w / 2, y - 8, w, 16, 4, field, field, 0xa2a79f);
        print(g, text, cx, y, 11, light ? dark : cream);
    };
    group(105, 19, 174, 138);
    group(286, 19, 509, 138);
    group(105, 164, 690, 121);
    group(802, 19, 692, 266);
    line(g, 288, 92, 793, 92, 0xb0b4ab);
    print(g, L"TALKBACK", 151, 28, 12);
    print(g, L"MONITOR", 235, 28, 12);
    print(g, L"L", 203, 61, 9);
    print(g, L"R", 203, 124, 9);
    print(g, L"BAL / UNBAL", 237, 92, 7, silver);
    print(g, L"MIC", 152, 149, 10);
    xlr(g, jack(talkback), true);
    for (int p : {monitorL, monitorR}) {
        auto j = jack(p);
        quarterJack(g, j.x, j.y, j.radius);
    }
    for (int row = 0; row < 2; row++) {
        for (int i = 0; i < 6; i++) {
            auto j = jack((row ? auxOut : auxIn) + i);
            quarterJack(g, j.x, j.y, j.radius);
            tag(j.x + 31, row ? 148 : 28, 16, std::to_wstring(i + 1), true);
        }
        for (int i = 0; i < 2; i++) {
            auto j = jack((row ? rcaOut : rcaIn) + i);
            disc(g, j.x, j.y, 16, 0xc8ccc2, 0x606660);
            disc(g, j.x, j.y, 12, i ? 0xc34839 : 0xf0eee0, i ? 0x79332c : 0xaeaea1);
            disc(g, j.x, j.y, 7, 0x121414, 0x333735);
            tag(j.x, row ? 148 : 28, 16, std::to_wstring(5 + i), true);
            print(g, i ? L"R" : L"L", j.x + (i ? -29 : 26), j.y, 9, silver);
        }
        auto save = g.Save();
        g.TranslateTransform(296.f, row ? 124.f : 61.f);
        g.RotateTransform(-90.f);
        print(g, row ? L"AUX OUT" : L"AUX IN", 0, 0, 10);
        g.Restore(save);
    }
    for (int i = 0; i < localCount; i++) {
        auto j = jack(i);
        xlr(g, j, true, true);
        tag(j.x, i < 8 ? 28 : 276, 72, L"IN " + std::to_wstring(i + 1), false);
    }
    for (int i = 0; i < 8; i++) {
        auto j = jack(xlrOut + i);
        xlr(g, j, false);
        tag(j.x, 276, 73, L"OUT " + std::to_wstring(i + 1), true);
        if (i >= 6)
            print(g, i == 6 ? L"(MAIN LEFT)" : L"(MAIN RIGHT)", j.x, 173, 8, silver);
    }
    print(g, L"AC INPUT", 162, 295, 12);
    print(g, L"100–240 V ~ 50/60 Hz", 162, 306, 7, silver);
    plate(g, 114, 311, 97, 109, 6, 0x414542, 0x262928, 0x101212);
    Gdiplus::Point cut[] = {{124, 336}, {137, 320}, {188, 320}, {201, 336}, {201, 370}, {124, 370}};
    SolidBrush hollow(rgb(0x0b0d0e));
    g.FillPolygon(&hollow, cut, 6);
    for (int n = 0; n < 3; n++)
        line(g, 140 + n * 22, n == 1 ? 333 : 345, 140 + n * 22, n == 1 ? 345 : 358, 0xc6c9be, 5);
    plate(g, 119, 380, 87, 34, 2, 0x2b2e2c, 0x1e201f, 0x323532);
    print(g, L"EXPANSION SLOT", 495, 300, 12);
    group(223, 310, 543, 98);
    plate(g, 258, 312, 473, 91, 5, 0x414542, 0x272b2a, 0xb1b5ab);
    for (int x : {238, 752})
        screw(g, x, 359, 7);
    for (int x : {295, 695})
        disc(g, x, 358, 9, 0x191b1a, 0x858980);
    for (int x : {279, 495, 710})
        screw(g, x, 378, 6);
    print(g, L"32-CHANNEL USB AUDIO INTERFACE", 494, 321, 12);
    print(g, L"USB 2.0", 580, 340, 9);
    usbSocket(g, jack(cardIn));
    group(778, 294, 65, 123);
    group(847, 294, 159, 123);
    group(1010, 294, 70, 123);
    group(1083, 294, 190, 123);
    print(g, L"ETHERNET", 810, 307, 10);
    auto ethernet = jack(ethernetPort);
    network(g, ethernet.x, ethernet.y, false);
    print(g, L"REMOTE", 810, 409, 11);
    for (int x : {881, 972}) {
        print(g, x == 881 ? L"IN" : L"OUT", x, 307, 10);
        midiSocket(g, x, 356);
    }
    print(g, L"MIDI", 927, 409, 11);
    auto p16 = jack(p16Out);
    network(g, p16.x, p16.y, false);
    print(g, L"PERSONAL", p16.x, 307, 9);
    print(g, L"MONITORING", p16.x, 318, 9);
    print(g, L"ULTRANET", p16.x, 409, 11);
    for (int p : {aesInA, aesInB}) {
        auto j = jack(p);
        network(g, j.x, j.y, true);
        plate(g, j.x - 16, j.y - 54, 32, 17, 7, 0xd3d5ca, 0x9ea398, 0x656963);
        for (int sign : {-1, 1})
            screw(g, j.x + 32 * sign, j.y + 32 * sign, 6);
    }
    print(g, L"B  —  AES50  —  A", 1178, 409, 12);
}
void glow(Graphics &g, float x, float y, float w, float h, float r, DWORD color, int spread, float light = 1.f) {
    for (int d = spread; d > 0; d -= 2) {
        GraphicsPath outline;
        rounded(outline, x - d, y - d, w + 2 * d, h + 2 * d, r + d);
        SolidBrush bloom(rgb(color, BYTE(light * (8 + 12 * (spread - d) / spread))));
        g.FillPath(&bloom, &outline);
    }
}
constexpr float acCordWidth = 25.f;

void hangingCord(GraphicsPath &path, float x, float y, float drift) {
    const float end = height + 16.f;
    const float drop = end - y;
    path.AddBezier(x, y, x, y + drop * .42f, x + drift, end - drop * .38f, x + drift, end);
}
void acCordPath(GraphicsPath &path) {
    hangingCord(path, 162.f, 379.f, -28.f);
}
void drawCord(Graphics &g, GraphicsPath &path, float diameter) {
    auto state = g.Save();
    g.SetClip(RectF(0, 0, width, height), CombineModeIntersect);
    Pen edge(rgb(0x101112), diameter), jacket(rgb(0x28292b), diameter * .88f);
    Pen sheen(rgb(0x393a3b), diameter * .27f);
    g.DrawPath(&edge, &path);
    g.DrawPath(&jacket, &path);
    g.TranslateTransform(-diameter * .19f, 0);
    g.DrawPath(&sheen, &path);
    g.Restore(state);
}
} // namespace

void drawUsbDrive(Graphics &g) {
    plate(g, driveX - 18, driveY - 5, 36, 12, 2, 0xbbbdbb, 0x616664, dark);
    const int left = driveX - driveWidth / 2;
    plate(g, left, driveY, driveWidth, driveHeight, 5, 0x50565a, 0x171b1e, dark);
    plate(g, left + 2, driveY + 13, driveWidth - 4, driveHeight - 15, 4,
          0x394147, 0x262d32, 0x171c1e);
    print(g, L"USB", driveX, driveY + 21, 9, 0xbfc6c9);
}

void analogCord(Graphics &g, int port, x32::PlugFinish finish) {
    using namespace x32;
    const auto j = jack(port);
    const bool xlr = port < auxIn || port == talkback || (port >= xlrOut && port < auxOut);
    const bool rca = (port >= rcaIn && port < talkback) || (port >= rcaOut && port < monitorL);
    const float mm = float(width) / widthMm;
    const float diameter = mm * (xlr ? 6.f : rca || port == phones ? 3.5f : 5.f);
    const float shell = mm * (xlr ? 18.f : rca ? 10.f : 12.f);
    const float radius = shell * .5f;
    const float length = radius * (finish == PlugFinish::ribbed ? 2.45f : finish == PlugFinish::smooth ? 2.22f : 2.07f);
    GraphicsPath path;
    hangingCord(path, float(j.x), j.y + length - 1.f, port == phones ? 60.f : j.y < 110 ? -32.f : 26.f);
    drawCord(g, path, diameter);

    const auto state = g.Save();
    g.TranslateTransform(float(j.x), float(j.y));
    const float shoulder = radius * .69f, neck = diameter * .5f, top = radius * .61f;
    GraphicsPath boot;
    boot.AddBezier(-shoulder, top, -shoulder, radius * 1.24f, -neck, length * .85f, -neck, length);
    boot.AddBezier(-neck, length, -neck * .5f, length + 1.f, neck * .5f, length + 1.f, neck, length);
    boot.AddBezier(neck, length, neck, length * .85f, shoulder, radius * 1.24f, shoulder, top);
    boot.CloseFigure();
    RectF bounds(-shoulder, top, 2.f * shoulder, length - top + 2.f);
    LinearGradientBrush rubber(bounds, rgb(0x202426), rgb(0x151819), 0.f);
    Color rubberTones[] = {rgb(0x202426), rgb(0x555b5c), rgb(0x373c3d), rgb(0x151819)};
    REAL rubberStops[] = {0, .32f, .67f, 1};
    rubber.SetInterpolationColors(rubberTones, rubberStops, 4);
    g.FillPath(&rubber, &boot);
    g.SetClip(&boot, CombineModeIntersect);
    if (finish == PlugFinish::ribbed) {
        Pen groove(rgb(0x171b1c), radius * .11f), lip(rgb(0x565c5c), 1.f);
        for (float offset : {1.38f, 1.79f, 2.17f}) {
            const float y = radius * offset;
            g.DrawBezier(&groove, -shoulder, y, -neck, y + 3.f, neck, y + 3.f, shoulder, y);
            g.DrawBezier(&lip, -shoulder, y - 2.f, -neck, y + 1.f, neck, y + 1.f, shoulder, y - 2.f);
        }
    } else if (finish == PlugFinish::metal) {
        LinearGradientBrush metal(bounds, rgb(0x52595d), rgb(0x62696c), 0.f);
        Color metalTones[] = {rgb(0x52595d), rgb(0xe5e6e1), rgb(0xa4aaad), rgb(0x42494d), rgb(0x949b9d)};
        REAL stops[] = {0, .26f, .42f, .85f, 1};
        metal.SetInterpolationColors(metalTones, stops, 5);
        const float rim = radius * 1.52f;
        GraphicsPath sleeve;
        sleeve.AddLine(-shoulder, top, -shoulder, rim);
        sleeve.AddBezier(-shoulder, rim, -neck, rim + 3.f, neck, rim + 3.f, shoulder, rim);
        sleeve.AddLine(shoulder, rim, shoulder, top);
        sleeve.CloseFigure();
        g.FillPath(&metal, &sleeve);
    }
    g.Restore(state);
    // The circular collar sits flush in the socket. The grip projects toward the cord.
    disc(g, j.x, j.y, radius, 0x45494b, dark);
    disc(g, j.x, j.y + 1, radius - 1.5f, 0xc3c7c8, 0x51575a);
    disc(g, j.x, j.y + radius * .32f, radius * .86f, 0x92999c, 0x353a3c);
    DWORD gripLight = 0x4c5052, gripShadow = 0x181a1b;
    DWORD tipLight = 0x434749, tipShadow = 0x202325;
    if (rca) {
        const bool right = port == rcaIn + 1 || port == rcaOut + 1;
        gripLight = right ? 0xdc534b : 0xf3f2eb;
        gripShadow = right ? 0x832820 : 0x9b9d98;
        tipLight = right ? 0xce483e : 0xe5e5df;
        tipShadow = right ? 0x902d27 : 0xa9aba6;
    }
    disc(g, j.x, j.y + radius * .54f, radius * .74f, gripLight, gripShadow);
    disc(g, j.x, j.y + radius * .82f, radius * .57f, tipLight, tipShadow);
}

void digitalConnection(Graphics &g, int port, bool connected, DWORD color, bool hasSignal) {
    const auto j = jack(port);
    if (!connected) {
        if (hasSignal)
            line(g, j.x - 8, j.y + j.radius - 1, j.x + 8, j.y + j.radius - 1, color, 2.f);
        return;
    }

    const bool usb = port == x32::cardIn;
    const bool locking = port == x32::aesInA || port == x32::aesInB;
    const float diameter = usb ? 12.f : locking ? 19.f : 16.f;
    GraphicsPath cord;
    hangingCord(cord, float(j.x), j.y + 19.f, port == x32::aesInA || usb ? 14.f : -14.f);
    drawCord(g, cord, diameter);
    if (locking) {
        disc(g, j.x, j.y, 29, 0x57595a, 0x18191a);
        disc(g, j.x, j.y, 26, 0x323436, 0x212224);
    }
    const int halfWidth = usb ? 15 : 18;
    plate(g, j.x - halfWidth, j.y - 13, 2 * halfWidth, 28, 3, 0x494b4c, 0x262729, dark);
    const float boot = diameter + 5.f;
    plate(g, j.x - boot / 2, j.y + 10, boot, 17, 3, 0x383a3b, 0x242527, dark);
    for (int dy : {14, 18})
        line(g, j.x - boot / 2 + 2, j.y + dy, j.x + boot / 2 - 2, j.y + dy, 0x191a1b, 1.5f);
    line(g, j.x - 8, j.y, j.x + 8, j.y, color, 3.f);
}

int earAt(bool rear, bool bodyZoom, int x, int y) {
    if (bodyZoom && x >= 0 && x < width && y >= 0 && y < height &&
        std::min(x, width - 1 - x) < bodyInset(rear) + 16)
        return x < width / 2 ? 0 : 1;
    if (x < 0 || x >= width || y < 0 || y >= height || (x >= 95 && x < width - 95)) return -1;
    GraphicsPath body;
    bodyOutline(body, rear);
    if (body.IsVisible(x, y)) return -1;
    return x < width / 2 ? 0 : 1;
}
std::unique_ptr<TextureBrush> surfaceGrain(Bitmap &atlas) {
    auto texture = std::make_unique<TextureBrush>(&atlas, WrapModeTile, 3 * tileSize, 3 * tileSize, tileSize, tileSize);
    texture->ScaleTransform(.4f, .4f);
    return texture;
}
void drawPlate(Graphics &g, bool isRear, TextureBrush &texture, Bitmap &brand, Bitmap &model) {
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    drawEars(g, texture);
    auto emblem = [&](Bitmap &image, float x, float y, float w) {
        g.DrawImage(&image, RectF(x, y, w, w * image.GetHeight() / image.GetWidth()));
    };
    if (isRear) {
        rear(g, texture);
        emblem(brand, 1334, 316, 100);
        emblem(brand, 307, 344, 56);
        emblem(model, 385, 348, 87);
    } else {
        front(g, texture);
        emblem(brand, 158, 50, 100);
        emblem(model, 124, 153, 169);
    }
}
void levelRing(Graphics &g, Bitmap &atlas, const Control &c, float db, float brightness) {
    int bright = int(std::upper_bound(std::begin(ringDb), std::end(ringDb), db) - std::begin(ringDb));
    if (!bright || brightness == 1.f) {
        materialTile(g, atlas, bright, c);
        return;
    }
    materialTile(g, atlas, 0, c);
    // Blend two frames inside the rim to avoid drawing the chassis shadow twice.
    auto saved = g.Save();
    GraphicsPath bezel;
    bezel.AddEllipse(c.x - 42, c.y - 42, 84, 84);
    g.SetClip(&bezel, CombineModeIntersect);
    ColorMatrix opacity = {{{1,0,0,0,0}, {0,1,0,0,0}, {0,0,1,0,0}, {0,0,0,brightness,0}, {0,0,0,0,1}}};
    ImageAttributes attributes;
    attributes.SetColorMatrix(&opacity);
    materialTile(g, atlas, bright, c, &attributes);
    g.Restore(saved);
}
DWORD lensShade(DWORD tint, float amount, int target) {
    auto part = [&](int shift) {
        int base = (tint >> shift) & 255;
        return DWORD(base + (target - base) * amount) << shift;
    };
    return part(16) | part(8) | part(0);
}
void lamp(Graphics &g, float x, float y, float w, float h, DWORD tint, float light) {
    if (light > 0)
        glow(g, x - w / 2, y - h / 2, w, h, h / 2, tint, 5, light);
    GraphicsPath path;
    rounded(path, x - w / 2, y - h / 2, w, h, h / 2);
    PathGradientBrush lens(&path);
    Color rim = rgb(mixColor(w == h ? 0x351b19 : 0x282b29, tint, light));
    INT count = 1;
    lens.SetSurroundColors(&rim, &count);
    lens.SetCenterColor(rgb(mixColor(w == h ? 0x72332b : 0x494b48, lensShade(tint, .52f, 255), light)));
    lens.SetCenterPoint(PointF(x - w * .08f, y - h * .13f));
    g.FillPath(&lens, &path);
    if (w == h) {
        SolidBrush spot(rgb(0xffebd8, BYTE(65 + 95 * light)));
        g.FillEllipse(&spot, x - w * .24f, y - h * .28f, w * .27f, h * .18f);
    }
}
bool overAcInput(int x, int y, bool connected) {
    if (x >= 122 && x <= 202 && y >= 318 && y <= 372) return true;
    if (!connected || x < 120 || x > 180 || y < 372 || y >= height) return false;
    if (x >= 145 && x <= 179 && y <= 391) return true;
    GraphicsPath path;
    acCordPath(path);
    Pen hitPen(rgb(dark), acCordWidth + 2.f);
    return path.IsOutlineVisible(x, y, &hitPen);
}
void drawAcCable(Graphics& g) {
    GraphicsPath path;
    acCordPath(path);
    drawCord(g, path, acCordWidth);
    plate(g, 145, 357, 34, 34, 7, 0x4a4d4c, 0x222424, dark, 20);
    for (int y = 371; y < 390; y += 5)
        line(g, 148, y, 176, y, 0x171919, 2);
    plate(g, 123, 319, 78, 52, 9, 0x484b4a, 0x171919, dark);
    plate(g, 130, 324, 64, 42, 8, 0x525655, 0x282a29, 0x202221);
}
void drawInputLatch(Graphics &g, Jack j, bool pressed) {
    auto c = inputLatch(j);
    int top = c.y - latchHeight / 2;
    if (pressed)
        plate(g, c.x - latchWidth / 2, top, latchWidth, latchHeight, 5, 0x252629, 0x3c3d3f, 0x232427);
    plate(g, c.x - latchWidth / 2, top + (pressed ? 3 : 0), latchWidth, latchHeight - (pressed ? 3 : 0),
          5, pressed ? 0xb0b1aa : 0xd1d2cb, 0x818380, 0x363739);
    print(g, L"PUSH", c.x, c.y + (pressed ? 2 : 0), 7, 0x535456);
}
void rearLed(Graphics &g, Vertex center, bool on) {
    float x = float(center.x), y = float(center.y);
    disc(g, x, y, 6.3f, 0x111113, 0x696768);
    disc(g, x, y, 5.3f, 0x09090a, 0x232123);
    if (on)
        glow(g, x - 4.7f, y - 4.7f, 9.4f, 9.4f, 4.7f, 0xff301e, 6);
    disc(g, x, y, 4.7f, on ? 0xff6742 : 0x974745, on ? 0xec2617 : 0x4c1c20);
    if (on)
        disc(g, x - .4f, y - .4f, 2.8f, 0xffefc6, 0xff9a64);
    SolidBrush glint(rgb(on ? 0xfffaeb : 0xd89590));
    g.FillEllipse(&glint, x - 2.7f, y - 3.2f, 2.7f, 1.4f);
}
void keyLight(Graphics &g, TextureBrush &grain, const Control &c, DWORD tint, float light, float depth) {
    int x = c.x, y = c.y;
    if (light > 0)
        glow(g, x - 20, y - 16, 40, 32, 3, tint, 8, light);
    keyPocket(g, c, 40, 32, 3);
    auto saved = depress(g, c, depth);
    plate(g, x - 20, y - 16, 40, 32, 3.8f, mixColor(0xa5a5a6, lensShade(tint, .22f, 255), light),
          mixColor(0x49494b, lensShade(tint, .55f, 0), light), 0x252526);
    GraphicsPath cap;
    rounded(cap, x - 18.6f, y - 15.f, 37.2f, 28.5f, 3.f);
    Color shades[] = {rgb(mixColor(0xaaaaab, lensShade(tint, .18f, 255), light)),
                      rgb(mixColor(0x98989a, lensShade(tint, .10f, 255), light)),
                      rgb(mixColor(0x858587, tint, light)),
                      rgb(mixColor(0x727274, lensShade(tint, .14f, 0), light))};
    REAL stops[] = {0, .13f, .84f, 1};
    LinearGradientBrush diffuser(PointF(float(x), y - 16.f), PointF(float(x), y + 15.f), shades[0], shades[3]);
    diffuser.SetInterpolationColors(shades, stops, 4);
    g.FillPath(&diffuser, &cap);
    g.FillPath(&grain, &cap);
    g.Restore(saved);
}
void menuKey(Graphics &g, TextureBrush &grain, const Control &c, bool on, float brightness, float depth) {
    float x = c.x - c.w * .5f, y = c.y - c.h * .5f;
    GraphicsPath pocket;
    rounded(pocket, x - 2, y - 2, c.w + 4, c.h + 4, menuKeyRadius + 2);
    drawPocket(g, pocket, .8f);
    auto saved = depress(g, c, depth);
    plate(g, x, y, float(c.w), float(c.h), menuKeyRadius, 0x434547, 0x111315, 0x151617);
    GraphicsPath face;
    rounded(face, x + 1, y + 1.5f, c.w - 2.f, c.h - 3.5f, menuKeyRadius - 1);
    LinearGradientBrush rubber(PointF(float(c.x), y), PointF(float(c.x), y + c.h),
                               rgb(0x252729), rgb(0x1e2022));
    g.FillPath(&rubber, &face);
    g.FillPath(&grain, &face);
    DWORD ink = 0x929ca6;
    if (on) {
        switch (&c - controls) {
        case homeKey:
        case utilityKey: ink = 0x72f680; break;
        case metersKey:
        case monitorKey: ink = 0xffc15a; break;
        case muteGroupKey: ink = 0xff655c; break;
        default: ink = 0xbce9ff; break;
        }
        GraphicsPath window;
        window.AddEllipse(x + 2, y + 2, c.w - 4.f, c.h - 4.f);
        PathGradientBrush light(&window);
        Color edge = rgb(ink, 0);
        INT count = 1;
        light.SetSurroundColors(&edge, &count);
        light.SetCenterColor(rgb(ink, BYTE(48 * brightness)));
        g.FillPath(&light, &window);
    }
    print(g, c.name, c.x, c.y, 9, mixColor(0x505456, ink, brightness));
    g.Restore(saved);
}
void powerKey(Graphics &g, TextureBrush &grain, float depth) {
    auto saved = depress(g, controls[powerSwitch], depth);
    plate(g, 1380, 333, 48, 50, 2, 0x515254, 0x181819, 0x101111);
    GraphicsPath face;
    rounded(face, 1381.f, 334.f, 46.f, 45.7f + depth * 1.8f, 1.4f);
    LinearGradientBrush rocker(PointF(1404.f, 334.f), PointF(1404.f, 381.f),
                               rgb(0x484849), rgb(0x303032));
    g.FillPath(&rocker, &face);
    g.FillPath(&grain, &face);
    g.Restore(saved);
}
void knob(Graphics &g, Bitmap &atlas, const Control &c, float angle, float depth, bool pointer) {
    auto saved = depress(g, c, depth);
    int frame = int(std::lround((angle + 360.f) * 16.f / 45.f)) % 16;
    materialTile(g, atlas, 16 + frame, c);
    if (pointer) {
        radial(g, c.x, c.y, angle, 7, 18, 0x383837, 3.2f);
        radial(g, c.x, c.y, angle, 7, 15, 0xe3e1d7, 2.2f);
        radial(g, c.x, c.y, angle, 15, 18, 0xb8b7ae, 2.2f);
    } else {
        // A shallow dimple shows the rotation of the endless encoder.
        float x = c.x + 10.f * std::cos(angle * rad), y = c.y + 10.f * std::sin(angle * rad);
        disc(g, x, y, 2.1f, 0x121415, 0x6a6b67);
    }
    g.Restore(saved);
}
void channelDisplay(Graphics &g, const std::wstring &code, float contrast) {
    // Seven-segment masks in a,b,c,d,e,f,g order.
    static constexpr unsigned digits[] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
    constexpr float pitch = 21.f;
    const size_t count = std::min<size_t>(code.size(), 2);
    const float centerX = channelWindow.X + channelWindow.Width / 2;
    const float y = channelWindow.Y + channelWindow.Height / 2;
    const PointF centers[] = {{0,-10}, {6.5f,-5}, {6.5f,5}, {0,10}, {-6.5f,5}, {-6.5f,-5}, {0,0}};
    constexpr DWORD darkSegment = 0x322921;
    const DWORD litSegment = mixColor(darkSegment, 0xffba65, contrast);
    SolidBrush active(rgb(litSegment)), inactive(rgb(darkSegment));
    for (size_t n = 0; n < count; n++) {
        wchar_t c = code[n];
        unsigned mask = c >= L'0' && c <= L'9' ? digits[c - L'0']
                        : c == L'A'            ? 119
                        : c == L'L'            ? 56
                        : c == L'r'            ? 80
                        : c == L'c'            ? 88
                        : c == L'd'            ? 94
                                               : 0;
        float x = centerX + (float(n) - .5f * (float(count) - 1)) * pitch;
        if (!mask) {
            print(g, std::wstring(1, c), int(std::lround(x)), int(std::lround(y)), 22, litSegment);
            continue;
        }
        for (int i = 0; i < 7; i++) {
            bool vertical = centers[i].X != 0;
            float half = vertical ? 4.5f : 6.f;
            PointF segment[] = {{-half, 0}, {1.3f-half, -1.3f}, {half-1.3f, -1.3f},
                                {half, 0}, {half-1.3f, 1.3f}, {1.3f-half, 1.3f}};
            for (auto &p : segment) {
                if (vertical)
                    std::swap(p.X, p.Y);
                p.X += x + centers[i].X;
                p.Y += y + centers[i].Y;
            }
            g.FillPolygon(mask & (1u << i) ? &active : &inactive, segment, 6);
        }
    }
}
} // namespace rackart
