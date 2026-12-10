#include "graphics.h"
#include "resources/panel.h"
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#import <ImageIO/ImageIO.h>
#include <fstream>
#include <map>
#include <tuple>

namespace {
NSString *string(const wchar_t *text, size_t count) {
    return [[NSString alloc] initWithBytes:text
                                    length:count * sizeof(wchar_t)
                                  encoding:NSUTF32LittleEndianStringEncoding];
}
} // namespace
std::filesystem::path nativeResource(int id) {
    const char *file = nullptr;
    switch (id) {
    case ID_RACK_MATERIALS:
        file = "rack/rack-materials.png";
        break;
    case ID_BEHRINGER_LOGO:
        file = "rack/behringer.png";
        break;
    case ID_X32_RACK_LOGO:
        file = "rack/x32-rack.png";
        break;
    case ID_X_USB_LOGO:
        file = "rack/x-usb.png";
        break;
    case ID_FX_PANELS:
        file = "lcd/fx-panels.jpg";
        break;
    case ID_FX_CONTROL_FACES:
        file = "lcd/fx-control-faces.jpg";
        break;
    case ID_RACK_FRONT_THUMBNAIL:
        file = "lcd/rack-front-thumbnail.png";
        break;
    case ID_STRIP_ICONS:
        file = "lcd/strip-icons.png";
        break;
    case ID_FACTORY_PRESETS:
        file = "factory_presets.txt";
        break;
    default:
        throw std::runtime_error("Unknown bundled resource.");
    }
    auto root = [NSBundle mainBundle].resourcePath;
    if (root && std::filesystem::exists(std::filesystem::path(root.fileSystemRepresentation) / file))
        return std::filesystem::path(root.fileSystemRepresentation) / file;
    return id == ID_FACTORY_PRESETS
               ? std::filesystem::path(X32_RESOURCE_DIR) / "../console/factory_presets.txt"
               : std::filesystem::path(X32_RESOURCE_DIR) / file;
}
std::filesystem::path nativeSettingsPath() {
    auto root =
        NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
    auto dir = std::filesystem::path(root.fileSystemRepresentation) / "X32Rack";
    std::filesystem::create_directories(dir);
    return dir / "X32Rack.settings";
}
namespace {
const std::string &resourceBytes(int id) {
    static std::map<int, std::string> cache;
    auto found = cache.find(id);
    if (found == cache.end()) {
        std::ifstream in(nativeResource(id), std::ios::binary);
        if (!in)
            throw std::runtime_error("Bundled resource unavailable.");
        found = cache.emplace(id, std::string(std::istreambuf_iterator<char>(in), {})).first;
    }
    return found->second;
}
} // namespace
void *LockResource(HRSRC id) { return const_cast<char *>(resourceBytes(id).data()); }
DWORD SizeofResource(HMODULE, HRSRC id) { return DWORD(resourceBytes(id).size()); }
int MultiByteToWideChar(unsigned, DWORD, const char *text, int size, wchar_t *out, int capacity) {
    @autoreleasepool {
        if (size < 0)
            size = int(strlen(text)) + 1;
        NSString *s = [[NSString alloc] initWithBytes:text length:size encoding:NSUTF8StringEncoding];
        NSData *d = [s dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
        int n = int(d.length / 4);
        if (out && capacity >= n)
            memcpy(out, d.bytes, d.length);
        return !out || capacity >= n ? n : 0;
    }
}
DWORD GetEnvironmentVariableW(const wchar_t *key, wchar_t *out, DWORD size) {
    @autoreleasepool {
        auto value = getenv([string(key, wcslen(key)) UTF8String]);
        if (!value)
            return 0;
        auto n = MultiByteToWideChar(CP_UTF8, 0, value, -1, out, int(size));
        return n ? DWORD(n - 1) : 0;
    }
}
namespace Gdiplus {
Bitmap::Bitmap(const std::filesystem::path &path) {
    @autoreleasepool {
        auto url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        auto source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
        if (source) {
            NSDictionary *options = @{(id)kCGImageSourceShouldCacheImmediately : @YES};
            loaded = CGImageSourceCreateImageAtIndex(source, 0, (__bridge CFDictionaryRef)options);
            CFRelease(source);
        }
        if (loaded) {
            w = unsigned(CGImageGetWidth(loaded));
            h = unsigned(CGImageGetHeight(loaded));
        }
    }
}
void Graphics::DrawString(const wchar_t *text, int count, Font *font, RectF rect, StringFormat *format,
                          SolidBrush *brush) {
    @autoreleasepool {
        if (count < 0)
            count = int(wcslen(text));
        if (!count)
            return;
        struct TextLine {
            CTLineRef line = nullptr;
            CGFloat ascent = 0, descent = 0;
            double width = 0;
            uint64_t used = 0;
            ~TextLine() { if (line) CFRelease(line); }
        };
        using Key = std::tuple<std::wstring, std::wstring, float, int>;
        static thread_local std::map<Key, std::unique_ptr<TextLine>> lines;
        static thread_local uint64_t sequence = 0;
        const Key key{std::wstring(text, count), font->family, font->size, font->style};
        auto found = lines.find(key);
        if (found == lines.end()) {
            if (lines.size() >= 512) {
                auto oldest = std::min_element(lines.begin(), lines.end(), [](const auto& a, const auto& b) {
                    return a.second->used < b.second->used;
                });
                lines.erase(oldest);
            }
            NSString *family = string(font->family.c_str(), font->family.size());
            NSFont *nsfont = [NSFont fontWithName:family size:font->size] ?: [NSFont systemFontOfSize:font->size];
            NSFontTraitMask traits = 0;
            if (font->style & FontStyleBold) traits |= NSBoldFontMask;
            if (font->style & FontStyleItalic) traits |= NSItalicFontMask;
            nsfont = [[NSFontManager sharedFontManager] convertFont:nsfont toHaveTrait:traits];
            auto attr = [[NSAttributedString alloc] initWithString:string(text, count)
                attributes:@{NSFontAttributeName : nsfont, (id)kCTForegroundColorFromContextAttributeName : @YES}];
            auto entry = std::make_unique<TextLine>();
            entry->line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)attr);
            entry->width = CTLineGetTypographicBounds(entry->line, &entry->ascent, &entry->descent, nullptr);
            found = lines.emplace(key, std::move(entry)).first;
        }
        auto& entry = *found->second;
        entry.used = ++sequence;
        const auto ascent = entry.ascent, descent = entry.descent;
        const auto width = entry.width;
        float x = rect.X;
        if (format->alignment == StringAlignmentCenter)
            x += (rect.Width - width) / 2;
        else if (format->alignment == StringAlignmentFar)
            x += rect.Width - width;
        float y = rect.Y + ascent;
        if (format->lineAlignment == StringAlignmentCenter)
            y = rect.Y + (rect.Height + ascent - descent) / 2;
        else if (format->lineAlignment == StringAlignmentFar)
            y = rect.Y + rect.Height - descent;
        CGContextSaveGState(c);
        CGContextClipToRect(c, rect.cg());
        CGContextTranslateCTM(c, x, y);
        CGContextScaleCTM(c, 1, -1);
        CGContextSetTextMatrix(c, CGAffineTransformIdentity);
        CGContextSetTextPosition(c, 0, 0);
        brush->color.fill(c);
        CTLineDraw(entry.line, c);
        CGContextRestoreGState(c);
    }
}
} // namespace Gdiplus
