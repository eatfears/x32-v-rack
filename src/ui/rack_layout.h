#pragma once
#include "panel_view.h"
#include "signal/ports.h"
#include <cmath>

namespace rackart {
// The layout grid uses the full panel width including rack ears.
inline constexpr int widthMm = 483, heightMm = 132, width = 1600;
inline constexpr float height = float(width) * heightMm / widthMm;
// Chassis bounds in full panel coordinates, including the curved front edge.
inline constexpr int bodyInset(bool rear) { return rear ? 91 : 79; }
struct SocketSignal {
    int brightness = 0;
    bool clipped = false;

    // Map a smoothed peak (linear, full scale = 1.0) to the socket LED. The
    // level envelope itself lives in the audio engine (signal/meter_ballistics.h);
    // this only applies the perceptual LED transfer.
    bool update(float level) {
        const bool clip = level >= 1.f;
        const float envelope = std::sqrt(std::min(level, 1.f));
        int next = int(std::lround(255.f * envelope));
        if (level > 0.f) next = std::max(1, next);
        const bool changed = next != brightness || clip != clipped;
        brightness = next;
        clipped = clip;
        return changed;
    }
};
inline constexpr PanelMode nextPanelMode(PanelMode mode) {
    return mode == PanelMode::front ? PanelMode::rear :
           mode == PanelMode::rear ? PanelMode::both : PanelMode::front;
}
inline constexpr int rearPanelY = int(height) + 8;
inline constexpr float layoutHeight(PanelMode mode) {
    return height + (mode == PanelMode::both ? rearPanelY : 0);
}
inline constexpr int layoutWidth(PanelMode mode, bool bodyZoom) {
    return width - (bodyZoom ? 2 * bodyInset(mode == PanelMode::rear) : 0);
}
inline constexpr int mainColumns[] = {970, 1004, 1021};
inline constexpr int mainThresholds[] = {0,   -2,  -4,  -6,  -8,  -10, -12, -15, -18,
                                         -21, -24, -27, -30, -33, -36, -39, -42, -45};
inline constexpr float mainRow(int i) { return 93.5f + 10.36f * i; }
inline constexpr float typeRow(int i) { return 90.5f + 14.5f * i; }
inline constexpr float inputRow(int i) { return 90.5f + 10.36f * i; }
inline constexpr int ringDb[] = {-50, -40, -30, -24, -18, -12, -9, -6, -3, 0, 3, 6, 10};
struct Control {
    const wchar_t *name;
    int x, y, w, h;
};
// The visible key in refs/i (5).webp measures about 37 x 15 pixels.
inline constexpr int menuKeyWidth = 54, menuKeyHeight = 22, menuKeyRadius = 4;
inline constexpr Control controls[] = {{L"HOME", 517, 108, menuKeyWidth, menuKeyHeight},
                                       {L"METERS", 517, 149, menuKeyWidth, menuKeyHeight},
                                       {L"ROUTING", 517, 190, menuKeyWidth, menuKeyHeight},
                                       {L"LIBRARY", 517, 232, menuKeyWidth, menuKeyHeight},
                                       {L"EFFECTS", 517, 273, menuKeyWidth, menuKeyHeight},
                                       {L"SETUP", 1078, 108, menuKeyWidth, menuKeyHeight},
                                       {L"MONITOR", 1078, 149, menuKeyWidth, menuKeyHeight},
                                       {L"SCENES", 1078, 190, menuKeyWidth, menuKeyHeight},
                                       {L"MUTE GRP", 1078, 232, menuKeyWidth, menuKeyHeight},
                                       {L"UTILITY", 1078, 273, menuKeyWidth, menuKeyHeight},
                                       {L"USB", 191, 266, 47, 38},
                                       {L"DATA / AUDIO", 191, 357, 55, 30},
                                       {L"CHANNEL SELECT", 376, 196, 48, 48},
                                       {L"SOLO", 334, 266, 47, 38},
                                       {L"MUTE", 418, 266, 46, 38},
                                       {L"CHANNEL LEVEL", 376, 357, 85, 85},
                                       {L"TALK LEVEL", 1220, 92, 47, 47},
                                       {L"TALK", 1220, 182, 46, 37},
                                       {L"CLEAR SOLO", 1220, 266, 46, 38},
                                       {L"MAIN LR LEVEL", 1220, 358, 85, 85},
                                       {L"MONITOR LEVEL", 1406, 92, 47, 47},
                                       {L"PHONES", 1404, 219, 53, 53},
                                       {L"POWER", 1404, 357, 65, 86},
                                       {L"1", 544, 357, 48, 48},
                                       {L"2", 628, 357, 48, 48},
                                       {L"3", 712, 357, 48, 48},
                                       {L"4", 796, 357, 48, 48},
                                       {L"5", 880, 357, 48, 48},
                                       {L"6", 964, 357, 48, 48},
                                       {L"PAGE LEFT", 1026, 346, 32, 58},
                                       {L"PAGE RIGHT", 1089, 346, 32, 58},
                                       {L"LAYER UP", 1057, 329, 49, 31},
                                       {L"LAYER DOWN", 1057, 362, 49, 31}};
inline constexpr int driveX = controls[usbSocket].x, driveY = controls[usbSocket].y;
inline constexpr int driveWidth = 54, driveHeight = 32;
struct Vertex {
    int x, y;
};
struct NavKey {
    Vertex corners[6];
};
inline constexpr NavKey navigation[] = {
    {{{1013, 320}, {1031, 317}, {1041, 346}, {1031, 375}, {1013, 372}, {1010, 346}}},
    {{{1102, 320}, {1105, 346}, {1102, 372}, {1084, 375}, {1074, 346}, {1084, 317}}},
    {{{1033, 316}, {1057, 314}, {1082, 316}, {1073, 345}, {1057, 345}, {1042, 345}}},
    {{{1042, 348}, {1057, 348}, {1073, 348}, {1082, 376}, {1057, 378}, {1033, 376}}}};
inline bool contains(const Control &c, int x, int y) {
    auto id = &c - controls;
    if (id >= pageLeft) {
        const auto &corners = navigation[id - pageLeft].corners;
        for (int i = 0; i < 6; ++i) {
            auto a = corners[i], b = corners[(i + 1) % 6];
            if ((b.x - a.x) * (y - a.y) < (b.y - a.y) * (x - a.x))
                return false;
        }
        return true;
    }
    int dx = 2 * (x - c.x), dy = 2 * (y - c.y);
    if (id <= utilityKey) {
        int d = 2 * menuKeyRadius;
        int cornerX = std::max(0, std::abs(dx) - (c.w - d));
        int cornerY = std::max(0, std::abs(dy) - (c.h - d));
        return cornerX * cornerX + cornerY * cornerY <= d * d;
    }
    if (c.w == c.h)
        return dx * dx + dy * dy <= c.w * c.w;
    return std::abs(dx) <= c.w && std::abs(dy) <= c.h;
}
struct Jack {
    int x, y, radius;
};
// Panel-only socket, outside the audio routing table.
inline constexpr int ethernetPort = x32::socketCount;
inline Jack jack(int port) {
    using namespace x32;
    if (port == ethernetPort) return {810, 367, 24};
    if (port >= aesInA) {
        if (port >= p16Out)
            return {1045, 367, 24};
        if ((port >= cardIn && port < aesOutA) || port >= cardOut)
            return {580, 372, 20};
        bool a = port < aesInB || (port >= aesOutA && port < aesOutB);
        return {a ? 1221 : 1135, 350, 36};
    }
    if (port == phones)
        return {controls[phonesSocket].x, controls[phonesSocket].y, 26};
    if (port < auxIn) {
        constexpr int x[] = {1449, 1364, 1278, 1193, 1107, 1022, 936, 851};
        return {x[port % 8], port < 8 ? 92 : 221, 36};
    }
    if (port == talkback)
        return {153, 93, 38};
    if (port == monitorL || port == monitorR)
        return {236, port == monitorL ? 61 : 124, 22};
    if (port >= xlrOut && port < auxOut) {
        constexpr int x[] = {750, 664, 578, 493, 407, 321, 236, 150};
        return {x[port - xlrOut], 220, 36};
    }

    bool input = captureSocket(port);
    bool rca = input ? port >= rcaIn : port >= rcaOut;
    if (rca) {
        int i = port - (input ? rcaIn : rcaOut);
        return {440 - i * 46, input ? 69 : 116, 16};
    }
    constexpr int auxX[] = {750, 687, 625, 562, 499, 332};
    return {auxX[port - (input ? auxIn : auxOut)], input ? 61 : 124, 22};
}
inline Vertex phantomLed(int channel) {
    auto j = jack(channel);
    return {j.x - j.radius, j.y + 35};
}
inline Vertex inputLatch(Jack j) { return {j.x, j.y - 45}; }
inline constexpr int latchWidth = 30, latchHeight = 15;
inline Vertex usbLed() {
    auto j = jack(x32::cardIn);
    return {j.x - j.radius - 8, j.y};
}
} // namespace rackart
