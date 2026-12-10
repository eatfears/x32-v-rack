#pragma once
#include <cstdint>

namespace lcd {
struct Palette {
    std::uint32_t background = 0x18202a;
    std::uint32_t face = 0xb6cfe2;
    std::uint32_t tab = 0x7793b1;
    std::uint32_t border = 0x51677e;
    std::uint32_t ink = 0x253442;
    std::uint32_t textInk = 0x18232c;
    std::uint32_t well = 0x38434c;
    std::uint32_t paper = 0xe9eff0;
    std::uint32_t choiceField = 0xbfcedd;
    std::uint32_t amber = 0xffc64b;

    std::uint32_t meterField = 0xcbdbe8;
    std::uint32_t meterRim = 0x879aaf;
    std::uint32_t meterSlot = 0x414655;
    std::uint32_t faderBed = 0x4c5362;
    std::uint32_t faderStripe = 0xafc3d5;
    std::uint32_t clipLit = 0xef7051;
    std::uint32_t clipUnlit = 0x624b4c;
    std::uint32_t meterAmberUnlit = 0x656044;
    std::uint32_t meterGreenLit = 0x85c45f;
    std::uint32_t meterGreenUnlit = 0x455b43;

    std::uint32_t overviewGrid = 0x4d565d;
    std::uint32_t inactiveCurve = 0x9caab5;
    std::uint32_t selectedTap = 0xb47c22;
    std::uint32_t eqFill = 0x7ea8d4;
    std::uint32_t eqFillBypassed = 0x8192a3;
    std::uint32_t eqGrid = 0x62707e;
    std::uint32_t eqCurve = 0xafcdec;
    std::uint32_t eqCurveBypassed = 0x98aabc;
    std::uint32_t dynamicsGrid = 0x66707c;

    std::uint32_t statusInactive = 0x92a6b8;
    std::uint32_t statusReady = 0x78cd60;
    std::uint32_t statusUnlocked = 0xe94e3d;
    std::uint32_t recordLed = 0xd84035;
    std::uint32_t recordTime = 0xff756a;
    std::uint32_t recordButton = 0xb63d34;
    std::uint32_t cardLed = 0xba5550;

    std::uint32_t mixInk = 0x172b42;
    std::uint32_t mixFill = 0x465e96;
    std::uint32_t mixSelection = 0xffcf45;
    std::uint32_t mixLabel = 0xe6f4fb;
    std::uint32_t mixRow = 0xa2c5dc;
    std::uint32_t mixMeter = 0x54ba79;
    std::uint32_t shutdownFill = 0x4168aa;
    std::uint32_t shutdownSymbol = 0xc0dfef;
    std::uint32_t monitorOutline = 0x8596ad;
    std::uint32_t helpText = 0x586884;
    std::uint32_t sceneFocus = 0xf0ac54;
    std::uint32_t sceneCursor = 0xe69238;

    std::uint32_t effectMeterLit = 0x70b46b;
    std::uint32_t effectMeterUnlit = 0x344c47;
    std::uint32_t controlTrack = 0x101419;
    std::uint32_t effectKnob = 0x35383a;
    std::uint32_t effectFace = 0xd7c9ae;
    std::uint32_t effectHeader = 0x211c1a;
    std::uint32_t effectTitle = 0xffdb9c;
    std::uint32_t effectFooter = 0x263039;
    std::uint32_t libraryFrame = 0x0b1016;
    std::uint32_t libraryInterior = 0x080c10;

    std::uint32_t spectrum[7] = {0x112649, 0x184bb4, 0x159dde, 0x38c879, 0xf2da46, 0xff842a, 0xff3929};
    std::uint32_t eqBands[6] = {0x49cbd0, 0xf3cb43, 0xcf74c8, 0xe29d4d, 0x68bf75, 0x889bdd};
};

inline constexpr Palette classicPalette{};
namespace color413 {
inline constexpr std::uint32_t routeActive = 0x83cee8;
inline constexpr std::uint32_t noisePink = 0xea8bdc;
}
inline constexpr Palette monitor413Palette = [] {
    Palette p;
    p.background = 0x11151c;
    p.face = 0x647590;
    p.tab = 0x344051;
    p.well = 0x424e60;
    p.border = 0xa2b4c7;
    p.amber = 0xffc336;
    p.paper = 0xf1f3f5;
    p.clipUnlit = 0x8a302f;
    p.meterAmberUnlit = 0x938836;
    p.meterGreenUnlit = 0x357942;
    return p;
}();
// The full-height meter pages use lighter wells than the status header.
inline constexpr Palette meters413Palette = [] {
    auto p=monitor413Palette;
    p.face=0x8c9fc1;
    p.tab=0x5c7098;
    p.well=0x435779;
    p.clipUnlit=0x99325e;
    p.meterAmberUnlit=0xb3b963;
    p.meterGreenUnlit=0x46a55b;
    p.meterGreenLit=0x8ce878;
    return p;
}();
} // namespace lcd
