#pragma once

namespace lcd {
struct TextStyle {
    const wchar_t* family;
    int size;
    bool bold;
    float widthScale = 1.f;
};

namespace type413 {
inline constexpr wchar_t displayFamily[] = L"Impact";
inline constexpr wchar_t bodyFamily[] = L"Arial";
inline constexpr TextStyle activeTab{displayFamily, 21, false};
inline constexpr TextStyle heading{displayFamily, 18, false};
inline constexpr TextStyle compactHeading{displayFamily, 16, false};
inline constexpr TextStyle caption{displayFamily, 15, false};
inline constexpr TextStyle label{bodyFamily, 16, true, 0.84f};
inline constexpr TextStyle encoderCaps{bodyFamily, 15, true, 0.78f};
inline constexpr TextStyle value{bodyFamily, 16, false, 0.90f};
inline constexpr TextStyle detail{bodyFamily, 15, true, 0.88f};
inline constexpr TextStyle scale{bodyFamily, 12, true, 0.82f};
}
}
