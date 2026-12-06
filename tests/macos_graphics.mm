#include "lcd/lcd.h"
#include "signal/rta.h"
#include <iostream>
#include <stdexcept>

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void spectrumBlend() {
    constexpr int width = x32::Spectrum::bands, height = x32::Spectrum::rows;
    x32::Spectrum spectrum;
    spectrum.tap = {0, false};
    spectrum.rowsWritten = 1;
    spectrum.history[0].fill(128);
    for (bool history : {false, true}) {
        for (int opacity : {25, 50, 80, 100}) {
            Gdiplus::Bitmap target(width, height, Gdiplus::PixelFormat32bppPARGB);
            Gdiplus::Graphics graphics(&target);
            graphics.Clear(Gdiplus::Color(0xff38434c));
            lcd::Canvas canvas(graphics);
            // A flat EQ response area beneath the RTA overlay.
            canvas.box(0, 0, width / 2, height, 0x7ea8d4);
            canvas.spectrum(0, 0, width, height, spectrum, history, 0, false, opacity);
            auto pixels = static_cast<const uint32_t*>(CGBitmapContextGetData(target.context));
            auto stride = CGBitmapContextGetBytesPerRow(target.context) / 4;
            for (int x : {width / 4, 3 * width / 4}) {
                auto actual = pixels[x];
                uint32_t background = x < width / 2 ? 0x7ea8d4 : 0x38434c;
                constexpr uint32_t foreground = 0xff3929;
                int alpha = 255 * opacity / 100;
                for (int shift : {0, 8, 16}) {
                    int source = (foreground >> shift) & 255;
                    int dest = (background >> shift) & 255;
                    int expected = (source * alpha + dest * (255 - alpha) + 127) / 255;
                    check(std::abs(int((actual >> shift) & 255) - expected) <= 2,
                          "RTA must use source-over alpha on both EQ fill and graph background");
                }
                check((actual >> 24) == 255, "RTA keeps opaque graph alpha");
                if (history)
                    check(pixels[(height - 1) * stride + x] == (0xff000000 | background),
                          "empty RTA history leaves the graph unchanged");
            }
        }
    }
}
} // namespace

int main() {
    try {
        spectrumBlend();
        std::cout << "macOS graphics passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
