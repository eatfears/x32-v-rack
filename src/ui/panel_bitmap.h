#pragma once
#include "platform/graphics.h"
#include <cmath>
#include <memory>

namespace rackart {
// A software drawing surface. On Windows its pixels are also directly accessible to GDI.
class PanelBitmap {
public:
    PanelBitmap(int width, int height) {
        using namespace Gdiplus;
#ifdef _WIN32
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        dc = CreateCompatibleDC(nullptr);
        void* pixels = nullptr;
        if (dc) dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (dib) previous = SelectObject(dc, dib);
        if (native()) {
            SetStretchBltMode(dc, COLORONCOLOR);
            image = std::make_unique<Gdiplus::Bitmap>(width, height, width * 4, PixelFormat32bppPARGB,
                                                       static_cast<BYTE*>(pixels));
            if (image->GetLastStatus() == Gdiplus::Ok) return;
            SelectObject(dc, previous);
            previous = nullptr;
        }
#endif
        image = std::make_unique<Gdiplus::Bitmap>(width, height, PixelFormat32bppPARGB);
    }
    PanelBitmap(const PanelBitmap&) = delete;
    PanelBitmap& operator=(const PanelBitmap&) = delete;
    ~PanelBitmap() {
#ifdef _WIN32
        image.reset();
        if (native()) SelectObject(dc, previous);
        if (dib) DeleteObject(dib);
        if (dc) DeleteDC(dc);
#endif
    }
    Gdiplus::Bitmap* get() const { return image.get(); }
    UINT width() const { return image->GetWidth(); }
    UINT height() const { return image->GetHeight(); }

    enum class Transfer { opaque, alpha, filtered };
    void draw(Gdiplus::Graphics& g, const PanelBitmap& layer, Gdiplus::RectF area, Transfer transfer) {
#ifdef _WIN32
        if (transfer != Transfer::filtered && native() && layer.native()) {
            Gdiplus::PointF corners[] = {{area.X, area.Y}, {area.X + area.Width, area.Y + area.Height}};
            g.TransformPoints(Gdiplus::CoordinateSpaceDevice, Gdiplus::CoordinateSpaceWorld, corners, 2);
            const int x = int(std::lround(corners[0].X)), y = int(std::lround(corners[0].Y));
            const int w = int(std::lround(corners[1].X)) - x, h = int(std::lround(corners[1].Y)) - y;
            g.Flush(Gdiplus::FlushIntentionSync);
            BOOL copied = transfer == Transfer::alpha
                ? GdiAlphaBlend(dc, x, y, w, h, layer.dc, 0, 0, layer.width(), layer.height(),
                                {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA})
                : StretchBlt(dc, x, y, w, h, layer.dc, 0, 0, layer.width(), layer.height(), SRCCOPY);
            GdiFlush();
            if (copied) return;
        }
#endif
        g.DrawImage(layer.get(), area, 0, 0, layer.width(), layer.height(), Gdiplus::UnitPixel);
    }

    void setClip(const Gdiplus::RectF& clip) {
#ifdef _WIN32
        if (native())
            IntersectClipRect(dc, int(std::lround(clip.X)), int(std::lround(clip.Y)),
                              int(std::lround(clip.X + clip.Width)), int(std::lround(clip.Y + clip.Height)));
#endif
    }
    void clearClip() {
#ifdef _WIN32
        if (native()) SelectClipRgn(dc, nullptr);
#endif
    }
    void present(Gdiplus::Graphics& g, HDC target, int w, int h, bool moving) {
#ifdef _WIN32
        if (native()) {
            g.Flush(Gdiplus::FlushIntentionSync);
            BOOL copied;
            if (width() == UINT(w) && height() == UINT(h))
                copied = BitBlt(target, 0, 0, w, h, dc, 0, 0, SRCCOPY);
            else {
                int previousMode = SetStretchBltMode(target, COLORONCOLOR);
                copied = StretchBlt(target, 0, 0, w, h, dc, 0, 0, width(), height(), SRCCOPY);
                SetStretchBltMode(target, previousMode);
            }
            GdiFlush();
            if (copied) return;
        }
#endif
        Gdiplus::Graphics output(target);
        if (moving) output.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        output.DrawImage(get(), 0, 0, w, h);
    }
private:
    std::unique_ptr<Gdiplus::Bitmap> image;
#ifdef _WIN32
    bool native() const { return previous && previous != HGDI_ERROR; }
    HDC dc{};
    HBITMAP dib{};
    HGDIOBJ previous{};
#endif
};
}
