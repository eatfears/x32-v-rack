#pragma once
#include "math_constants.h"
#include "platform/native.h"
#include <cmath>
#include <memory>
#include <vector>

namespace Gdiplus {
using REAL = float;
constexpr int Ok = 0, UnitPixel = 0, PixelFormat32bppPARGB = 0, PixelFormat32bppARGB = 1,
              FontStyleRegular = 0, FontStyleBold = 1, FontStyleItalic = 2, StringAlignmentNear = 0,
              StringAlignmentCenter = 1, StringAlignmentFar = 2, StringFormatFlagsNoWrap = 1,
              CombineModeIntersect = 1, WrapModeTile = 0, InterpolationModeHighQualityBilinear = 0,
              InterpolationModeHighQualityBicubic = 1, InterpolationModeBilinear = 2,
              SmoothingModeAntiAlias = 0, SmoothingModeNone = 1, TextRenderingHintAntiAlias = 0,
              TextRenderingHintAntiAliasGridFit = 0, TextRenderingHintSingleBitPerPixelGridFit = 1;
using StringAlignment = int;
using TextRenderingHint = int;
using GraphicsState = size_t;
struct PointF {
    float X{}, Y{};
    PointF() = default;
    PointF(float x, float y) : X(x), Y(y) {}
};
struct Point {
    int X{}, Y{};
    Point() = default;
    Point(int x, int y) : X(x), Y(y) {}
};
struct RectF {
    float X{}, Y{}, Width{}, Height{};
    RectF() = default;
    RectF(float x, float y, float w, float h) : X(x), Y(y), Width(w), Height(h) {}
    float GetBottom() const { return Y + Height; }
    CGRect cg() const { return CGRectMake(X, Y, Width, Height); }
};
struct Rect {
    int X{}, Y{}, Width{}, Height{};
    Rect() = default;
    Rect(int x, int y, int w, int h) : X(x), Y(y), Width(w), Height(h) {}
    bool Contains(int x, int y) const { return x >= X && x < X + Width && y >= Y && y < Y + Height; }
    operator RectF() const { return RectF(X, Y, Width, Height); }
};
struct Color {
    DWORD value;
    explicit Color(DWORD n) : value(n) {}
    Color(int r, int g, int b) : value(0xff000000u | (r << 16) | (g << 8) | b) {}
    Color(int a, int r, int g, int b) : value((DWORD(a) << 24) | (r << 16) | (g << 8) | b) {}
    void fill(CGContextRef c) const {
        CGContextSetRGBFillColor(c, ((value >> 16) & 255) / 255., ((value >> 8) & 255) / 255.,
                                 (value & 255) / 255., (value >> 24) / 255.);
    }
    void stroke(CGContextRef c) const {
        CGContextSetRGBStrokeColor(c, ((value >> 16) & 255) / 255., ((value >> 8) & 255) / 255.,
                                   (value & 255) / 255., (value >> 24) / 255.);
    }
};
struct GraphicsPath {
    CGMutablePathRef path = CGPathCreateMutable();
    bool started = false;
    ~GraphicsPath() { CGPathRelease(path); }
    GraphicsPath() = default;
    GraphicsPath(const GraphicsPath &) = delete;
    void start(float x, float y) {
        if (!started) {
            CGPathMoveToPoint(path, nullptr, x, y);
            started = true;
        } else
            CGPathAddLineToPoint(path, nullptr, x, y);
    }
    void AddLine(float x, float y, float xx, float yy) {
        start(x, y);
        CGPathAddLineToPoint(path, nullptr, xx, yy);
    }
    void AddBezier(float x, float y, float a, float b, float c, float d, float xx, float yy) {
        start(x, y);
        CGPathAddCurveToPoint(path, nullptr, a, b, c, d, xx, yy);
    }
    void AddBezier(PointF a, PointF b, PointF c, PointF d) {
        AddBezier(a.X, a.Y, b.X, b.Y, c.X, c.Y, d.X, d.Y);
    }
    void AddArc(float x, float y, float w, float h, float angle, float sweep) {
        auto t = CGAffineTransformMake(w / 2, 0, 0, h / 2, x + w / 2, y + h / 2);
        if (!started) {
            auto pt =
                CGPointApplyAffineTransform(CGPointMake(cos(angle * x32::math::pi<double> / 180), sin(angle * x32::math::pi<double> / 180)), t);
            CGPathMoveToPoint(path, nullptr, pt.x, pt.y);
        }
        CGPathAddArc(path, &t, 0, 0, 1, angle * x32::math::pi<double> / 180, (angle + sweep) * x32::math::pi<double> / 180, sweep < 0);
        started = true;
    }
    void AddEllipse(float x, float y, float w, float h) {
        CGPathAddEllipseInRect(path, nullptr, CGRectMake(x, y, w, h));
        started = true;
    }
    void GetBounds(RectF *r) const {
        auto b = CGPathGetBoundingBox(path);
        *r = RectF(b.origin.x, b.origin.y, b.size.width, b.size.height);
    }
    bool IsVisible(float x, float y) const {
        return CGPathContainsPoint(path, nullptr, CGPointMake(x, y), false);
    }
    void CloseFigure() {
        CGPathCloseSubpath(path);
        started = false;
    }
    bool IsOutlineVisible(float x, float y, const class Pen *pen) const;
};
class Bitmap {
  public:
    CGContextRef context{};
    CGImageRef loaded{};
    unsigned w{}, h{};
    Bitmap(int width, int height, int) : w(width), h(height) {
        auto cs = CGColorSpaceCreateDeviceRGB();
        context = CGBitmapContextCreate(nullptr, w, h, 8, w * 4, cs,
                                        kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        CGColorSpaceRelease(cs);
        if (context) {
            CGContextTranslateCTM(context, 0, h);
            CGContextScaleCTM(context, 1, -1);
        }
    }
    Bitmap(int width, int height, int stride, int format, BYTE *pixels) : Bitmap(width, height, 0) {
        if (!context) return;
        auto dest = static_cast<BYTE *>(CGBitmapContextGetData(context));
        const auto destStride = CGBitmapContextGetBytesPerRow(context);
        for (int y = 0; y < height; ++y) {
            const auto source = pixels + std::ptrdiff_t(y) * stride;
            auto row = dest + size_t(y) * destStride;
            std::memcpy(row, source, size_t(width) * 4);
            if (format == PixelFormat32bppARGB) {
                // CoreGraphics stores premultiplied BGRA; GDI+ ARGB input has straight alpha.
                for (int x = 0; x < width; ++x)
                    for (int channel = 0; channel < 3; ++channel)
                        row[x * 4 + channel] = (unsigned(source[x * 4 + channel]) * source[x * 4 + 3] + 127) / 255;
            }
        }
    }
    explicit Bitmap(const std::filesystem::path &);
    ~Bitmap() {
        if (context)
            CGContextRelease(context);
        if (loaded)
            CGImageRelease(loaded);
    }
    Bitmap(const Bitmap &) = delete;
    UINT GetWidth() const { return w; }
    UINT GetHeight() const { return h; }
    int GetLastStatus() const { return context || loaded ? Ok : 1; }
    CGImageRef image() const { return loaded ? CGImageRetain(loaded) : CGBitmapContextCreateImage(context); }
    void cacheImage() {
        if (!loaded && context) loaded = CGBitmapContextCreateImage(context);
    }
};
class Brush {
  public:
    virtual ~Brush() = default;
    virtual void paint(CGContextRef, CGRect) = 0;
};
class SolidBrush : public Brush {
  public:
    Color color;
    explicit SolidBrush(Color c) : color(c) {}
    void paint(CGContextRef c, CGRect r) override {
        color.fill(c);
        CGContextFillRect(c, r);
    }
};
class LinearGradientBrush : public Brush {
  public:
    RectF rect;
    float angle;
    std::vector<Color> colors;
    std::vector<CGFloat> locations;
    LinearGradientBrush(RectF r, Color a, Color b, float t)
        : rect(r), angle(t), colors{a, b}, locations{0, 1} {}
    LinearGradientBrush(PointF a, PointF b, Color x, Color y)
        : LinearGradientBrush(RectF(a.X, a.Y, b.X - a.X, b.Y - a.Y), x, y,
                              atan2(b.Y - a.Y, b.X - a.X) * 180 / x32::math::pi<double>) {}
    void SetInterpolationColors(Color *c, REAL *p, int n) {
        colors.assign(c, c + n);
        locations.assign(p, p + n);
    }
    void paint(CGContextRef c, CGRect) override {
        std::vector<CGFloat> rgba;
        for (auto a : colors) {
            rgba.push_back(((a.value >> 16) & 255) / 255.);
            rgba.push_back(((a.value >> 8) & 255) / 255.);
            rgba.push_back((a.value & 255) / 255.);
            rgba.push_back((a.value >> 24) / 255.);
        }
        auto cs = CGColorSpaceCreateDeviceRGB();
        auto grad = CGGradientCreateWithColorComponents(cs, rgba.data(), locations.data(), colors.size());
        float dx = cos(angle * x32::math::pi<double> / 180), dy = sin(angle * x32::math::pi<double> / 180);
        float span = (std::abs(rect.Width * dx) + std::abs(rect.Height * dy)) / 2;
        CGPoint mid = CGPointMake(rect.X + rect.Width / 2, rect.Y + rect.Height / 2);
        CGContextDrawLinearGradient(c, grad, CGPointMake(mid.x - dx * span, mid.y - dy * span),
                                    CGPointMake(mid.x + dx * span, mid.y + dy * span),
                                    kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
        CGGradientRelease(grad);
        CGColorSpaceRelease(cs);
    }
};
class PathGradientBrush : public Brush {
  public:
    Color center{0xffffffff}, edge{0};
    PointF point;
    CGRect bounds;
    explicit PathGradientBrush(GraphicsPath *p) : bounds(CGPathGetBoundingBox(p->path)) {
        point = {float(CGRectGetMidX(bounds)), float(CGRectGetMidY(bounds))};
    }
    void SetSurroundColors(Color *c, INT *) { edge = *c; }
    void SetCenterColor(Color c) { center = c; }
    void SetCenterPoint(PointF p) { point = p; }
    void paint(CGContextRef c, CGRect) override {
        CGFloat vals[8];
        int i = 0;
        for (auto a : {center, edge}) {
            vals[i++] = ((a.value >> 16) & 255) / 255.;
            vals[i++] = ((a.value >> 8) & 255) / 255.;
            vals[i++] = (a.value & 255) / 255.;
            vals[i++] = (a.value >> 24) / 255.;
        }
        auto cs = CGColorSpaceCreateDeviceRGB();
        auto g = CGGradientCreateWithColorComponents(cs, vals, nullptr, 2);
        CGContextDrawRadialGradient(c, g, CGPointMake(point.X, point.Y), 0, CGPointMake(point.X, point.Y),
                                    std::max(bounds.size.width, bounds.size.height) / 2,
                                    kCGGradientDrawsAfterEndLocation);
        CGGradientRelease(g);
        CGColorSpaceRelease(cs);
    }
};
class TextureBrush : public Brush {
  public:
    Bitmap *bitmap;
    RectF source;
    float sx = 1, sy = 1;
    TextureBrush(Bitmap *b, int, float x, float y, float w, float h) : bitmap(b), source(x, y, w, h) {}
    void ScaleTransform(float x, float y) {
        sx *= x;
        sy *= y;
    }
    int GetLastStatus() const { return bitmap->GetLastStatus(); }
    void paint(CGContextRef c, CGRect r) override {
        auto all = bitmap->image();
        auto im = CGImageCreateWithImageInRect(all, source.cg());
        CGImageRelease(all);
        CGContextSaveGState(c);
        CGContextTranslateCTM(c, 0, source.Height * sy);
        CGContextScaleCTM(c, 1, -1);
        CGContextDrawTiledImage(c, CGRectMake(0, 0, source.Width * sx, source.Height * sy), im);
        CGContextRestoreGState(c);
        CGImageRelease(im);
        (void)r;
    }
};
class Pen {
  public:
    Color color{0xff000000};
    Brush *brush{};
    float width;
    explicit Pen(Color c, float w = 1) : color(c), width(w) {}
    Pen(Brush *b, float w = 1) : brush(b), width(w) {}
};
inline bool GraphicsPath::IsOutlineVisible(float x, float y, const Pen *pen) const {
    auto p = CGPathCreateCopyByStrokingPath(path, nullptr, pen->width, kCGLineCapButt, kCGLineJoinMiter, 10);
    bool yes = CGPathContainsPoint(p, nullptr, CGPointMake(x, y), false);
    CGPathRelease(p);
    return yes;
}
struct Font {
    std::wstring family;
    float size;
    int style;
    Font(const wchar_t *f, float s, int t, int) : family(f), size(s), style(t) {}
};
struct StringFormat {
    int alignment = 0, lineAlignment = 0;
    StringFormat() = default;
    explicit StringFormat(const StringFormat *) {}
    static const StringFormat *GenericTypographic() {
        static StringFormat f;
        return &f;
    }
    void SetAlignment(int a) { alignment = a; }
    void SetLineAlignment(int a) { lineAlignment = a; }
    void SetFormatFlags(int) {}
};
struct ColorMatrix {
    float m[5][5];
};
struct ImageAttributes {
    float opacity = 1;
    void SetColorMatrix(ColorMatrix *m) { opacity = m->m[3][3]; }
};
class Graphics {
    CGContextRef c;
    CGAffineTransform base;
    size_t depth = 0;
    int hint = 0;
    void fill(Brush *b, CGPathRef path) {
        CGContextSaveGState(c);
        CGContextAddPath(c, path);
        if (auto solid = dynamic_cast<SolidBrush *>(b)) {
            solid->color.fill(c);
            CGContextFillPath(c);
        } else {
            CGContextClip(c);
            b->paint(c, CGPathGetBoundingBox(path));
        }
        CGContextRestoreGState(c);
    }

  public:
    explicit Graphics(Bitmap *b) : Graphics(b->context) {}
    explicit Graphics(CGContextRef context) : c(context), base(CGContextGetCTM(c)) { CGContextSaveGState(c); }
    ~Graphics() {
        while (depth) {
            CGContextRestoreGState(c);
            --depth;
        }
        CGContextRestoreGState(c);
    }
    GraphicsState Save() {
        CGContextSaveGState(c);
        return ++depth;
    }
    void Restore(GraphicsState n) {
        while (depth >= n && depth) {
            CGContextRestoreGState(c);
            --depth;
        }
    }
    void TranslateTransform(float x, float y) { CGContextTranslateCTM(c, x, y); }
    void ScaleTransform(float x, float y) { CGContextScaleCTM(c, x, y); }
    void RotateTransform(float a) { CGContextRotateCTM(c, a * x32::math::pi<double> / 180); }
    void ResetTransform() {
        CGContextConcatCTM(c, CGAffineTransformInvert(CGContextGetCTM(c)));
        CGContextConcatCTM(c, base);
    }
    void SetInterpolationMode(int mode) {
        CGContextSetInterpolationQuality(c, mode == InterpolationModeBilinear ? kCGInterpolationLow
                                                                           : kCGInterpolationHigh);
    }
    void SetSmoothingMode(int mode) { CGContextSetShouldAntialias(c, mode != SmoothingModeNone); }
    void SetTextRenderingHint(int n) { hint = n; }
    int GetTextRenderingHint() const { return hint; }
    void Clear(Color col) {
        CGContextSaveGState(c);
        CGContextSetBlendMode(c, kCGBlendModeCopy);
        col.fill(c);
        CGContextFillRect(c, CGContextGetClipBoundingBox(c));
        CGContextRestoreGState(c);
    }
    void SetClip(RectF r, int = 0) { CGContextClipToRect(c, r.cg()); }
    void SetClip(GraphicsPath *p, int = 0) {
        CGContextAddPath(c, p->path);
        CGContextClip(c);
    }
    void FillPath(Brush *b, GraphicsPath *p) { fill(b, p->path); }
    void DrawPath(Pen *p, GraphicsPath *path) {
        CGContextSaveGState(c);
        CGContextAddPath(c, path->path);
        CGContextSetLineWidth(c, p->width);
        if (p->brush) {
            CGContextReplacePathWithStrokedPath(c);
            CGContextClip(c);
            p->brush->paint(c, CGContextGetClipBoundingBox(c));
        } else {
            p->color.stroke(c);
            CGContextStrokePath(c);
        }
        CGContextRestoreGState(c);
    }
    void FillRectangle(Brush *b, RectF r) { FillRectangle(b, r.X, r.Y, r.Width, r.Height); }
    void FillRectangle(Brush *b, float x, float y, float w, float h) {
        GraphicsPath p;
        p.AddLine(x, y, x + w, y);
        p.AddLine(x + w, y, x + w, y + h);
        p.AddLine(x + w, y + h, x, y + h);
        p.CloseFigure();
        FillPath(b, &p);
    }
    void FillEllipse(Brush *b, float x, float y, float w, float h) {
        GraphicsPath p;
        p.AddEllipse(x, y, w, h);
        FillPath(b, &p);
    }
    void DrawEllipse(Pen *b, float x, float y, float w, float h) {
        GraphicsPath p;
        p.AddEllipse(x, y, w, h);
        DrawPath(b, &p);
    }
    void DrawArc(Pen *b, RectF r, float a, float s) { DrawArc(b, r.X, r.Y, r.Width, r.Height, a, s); }
    void DrawLine(Pen *b, float x, float y, float xx, float yy) {
        GraphicsPath p;
        p.AddLine(x, y, xx, yy);
        DrawPath(b, &p);
    }
    void DrawArc(Pen *b, float x, float y, float w, float h, float a, float s) {
        GraphicsPath p;
        p.AddArc(x, y, w, h, a, s);
        DrawPath(b, &p);
    }
    void DrawBezier(Pen *b, float x, float y, float a, float d, float e, float f, float xx, float yy) {
        GraphicsPath p;
        p.AddBezier(x, y, a, d, e, f, xx, yy);
        DrawPath(b, &p);
    }
    template <class P> void FillPolygon(Brush *b, const P *points, int n) {
        if (n < 1)
            return;
        GraphicsPath p;
        for (int i = 1; i < n; ++i)
            p.AddLine(points[i - 1].X, points[i - 1].Y, points[i].X, points[i].Y);
        p.CloseFigure();
        FillPath(b, &p);
    }
    void DrawImage(Bitmap *b, RectF dest, float x, float y, float w, float h, int = 0,
                   ImageAttributes *a = nullptr) {
        auto all = b->image();
        if (!all)
            return;
        auto image = x == 0 && y == 0 && w == b->w && h == b->h
                         ? CGImageRetain(all)
                         : CGImageCreateWithImageInRect(all, CGRectMake(x, y, w, h));
        CGImageRelease(all);
        if (!image)
            return;
        CGContextSaveGState(c);
        CGContextSetAlpha(c, a ? a->opacity : 1);
        CGContextTranslateCTM(c, dest.X, dest.Y + dest.Height);
        CGContextScaleCTM(c, 1, -1);
        CGContextDrawImage(c, CGRectMake(0, 0, dest.Width, dest.Height), image);
        CGContextRestoreGState(c);
        CGImageRelease(image);
    }
    void DrawImage(Bitmap *b, RectF r) { DrawImage(b, r, 0, 0, b->w, b->h); }
    void DrawImage(Bitmap *b, float x, float y, float w, float h) { DrawImage(b, RectF(x, y, w, h)); }
    void DrawString(const wchar_t *, int, Font *, RectF, StringFormat *, SolidBrush *);
    void DrawString(const wchar_t *s, int n, Font *f, PointF p, StringFormat *fmt, SolidBrush *b) {
        DrawString(s, n, f, RectF(p.X - 2000, p.Y - f->size, 4000, f->size * 2), fmt, b);
    }
};
} // namespace Gdiplus
