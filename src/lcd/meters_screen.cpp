#include "ui/rack.h"
#include <algorithm>
#include <cmath>

namespace {
using lcd::Canvas;
constexpr int scaleWidth = 19;

struct BankArea {
    int x, width, count;
    int edge(int i) const { return x + i * (width - scaleWidth) / count; }
};

void heading(Canvas& c, int x, int w, int y, const std::wstring& title) {
    const int gap = std::min(w, 10 + int(title.size()) * 8);
    c.line(x, y + 10, x + w, y + 10, c.colors.border);
    c.box(x + (w - gap) / 2, y, gap, 19, c.colors.meterField);
    c.text(title, x, y, w, 19, 14, c.colors.textInk, true);
}

template<typename Read>
void reductionBank(Canvas& c, BankArea area, int y, int h, int rows, int dbPerRow,
                   std::initializer_list<int> tickRows, Read value) {
    for (int j : tickRows) {
        int mid = y + 3 + (2 * j + 1) * (h - 6) / (2 * rows);
        c.text(j ? std::to_wstring(j * dbPerRow) : L"thr", area.edge(area.count) - 1,
               mid - 6, scaleWidth + 1, 12, 9);
    }
    for (int i = 0; i < area.count; ++i) {
        int x = area.edge(i), w = area.edge(i + 1) - x - 2;
        c.box(x, y, w, h, c.colors.meterRim);
        c.box(x + 1, y + 1, w - 2, h - 2, c.colors.meterSlot);
        c.gainReduction(x + 3, y + 3, w - 6, h - 6, value(i), rows, dbPerRow);
    }
}

struct Reading {
    std::wstring label;
    float peak;
    float fader = 0;
};

template<typename Read>
void signalBank(Canvas& c, BankArea area, int top, int labelsY, int faderHeight, Read read) {
    const int railTop = labelsY - faderHeight;
    const int meterHeight = railTop - top - 2;
    c.meterLabels(area.edge(area.count) - 1, top + 3, scaleWidth + 1, meterHeight - 6, 9, c.colors.textInk, true);
    for (int i = 0; i < area.count; ++i) {
        int x = area.edge(i), w = area.edge(i + 1) - x - 2;
        auto item = read(i);
        c.box(x, top, w, meterHeight, c.colors.meterRim);
        c.box(x + 1, top + 1, w - 2, meterHeight - 2, c.colors.well);
        c.meter(x + 1, top + 3, w - 2, meterHeight - 6, lcd::meterDb(item.peak));
        if (faderHeight) {
            c.box(x, railTop, w, faderHeight, c.colors.meterRim);
            c.box(x + 1, railTop + 1, w - 2, faderHeight - 2, c.colors.faderBed);
            int mid = x + w / 2;
            c.box(mid - 1, railTop + 5, 2, faderHeight - 10, c.colors.background);
            int cap = railTop + 4 + int((1.f - item.fader) * (faderHeight - 23));
            c.box(mid - 6, cap, 12, 15, c.colors.meterRim);
            c.box(mid - 5, cap + 1, 10, 13, c.colors.paper);
            c.box(mid - 5, cap + 7, 10, 1, c.colors.faderStripe);
        }
        c.text(item.label, x - 1, labelsY, w + 2, 18, item.label.size() > 3 ? 10 : 12, c.colors.textInk, true);
    }
}
} // namespace

void Rack::drawMeters(lcd::Canvas& c, const x32::Mixer& mixer) const {
    using namespace x32;
    c.pageBody(true);
    c.box(7, 89, 785, 382, c.colors.meterField);
    auto numbered = [](int i) { return std::to_wstring(i + 1); };
    auto auxName = [&](int i) -> std::wstring {
        return i < 6 ? numbered(i) : (i == 6 ? L"USB L" : L"USB R");
    };
    auto strip = [&](int id, std::wstring label) {
        return Reading{label, meters.strips[id], mixer.level(id).fader.normalized()};
    };
    constexpr BankArea left{11, 389, 16}, right{401, 389, 16};
    if (tab == 0) {
        heading(c, 11, 776, 89, L"Input Channels");
        heading(c, 11, 776, 302, L"Gain Reduction Gate");
        heading(c, 11, 776, 357, L"Gain Reduction Dyn");
        for (int bank = 0; bank < 2; ++bank) {
            auto area = bank ? right : left;
            int first = bank * 16;
            signalBank(c, area, 109, 283, 86, [&](int i) { return strip(first + i, numbered(first + i)); });
            reductionBank(c, area, 322, 34, 7, 6, {0, 2, 5}, [&](int i) { return meters.reduction[first + i].gate; });
            reductionBank(c, area, 377, 92, 20, 1, {0, 2, 6, 10, 14, 18}, [&](int i) { return meters.reduction[first + i].compressor; });
        }
    } else if (tab == 1) {
        auto group = [&](BankArea area, const wchar_t* title, int base) {
            bool main = base == stereoStrip;
            auto id = [&](int i) { return main ? (i == 2 ? monoStrip : stereoStrip) : base + i; };
            heading(c, area.x, area.width - 3, 89, title);
            signalBank(c, area, 109, 320, 88, [&](int i) {
                auto item = strip(id(i), main ? (i == 0 ? L"L" : i == 1 ? L"R" : L"M/C") : numbered(i));
                if (main) item.peak = i == 2 ? meters.mono : std::pow(10.f, mainDb[i] / 20.f);
                return item;
            });
            reductionBank(c, area, 363, 106, 20, 1, {0, 2, 6, 10, 14, 18}, [&](int i) { return meters.reduction[id(i)].compressor; });
        };
        group({11, 475, 16}, L"Mix Buses", busStrip);
        group({486, 193, 6}, L"Matrix", matrixStrip);
        group({679, 111, 3}, L"Main", stereoStrip);
        heading(c, 11, 776, 342, L"Gain Reduction Dyn");
    } else if (tab == 2) {
        constexpr BankArea sends{11, 220, 6}, aux{231, 280, 8}, fx{511, 279, 8};
        heading(c, sends.x, sends.width - 3, 89, L"Aux Sends");
        heading(c, aux.x, aux.width - 3, 89, L"Aux Returns");
        heading(c, fx.x, fx.width - 3, 89, L"FX Returns");
        signalBank(c, sends, 110, 449, 0, [&](int i) { return Reading{numbered(i), meters.outputs[auxPatch + i]}; });
        signalBank(c, aux, 110, 449, 144, [&](int i) { return strip(auxStrip + i, auxName(i)); });
        signalBank(c, fx, 110, 449, 144, [&](int i) {
            return strip(fxStrip + i, numbered(i / 2) + (i % 2 ? L"R" : L"L"));
        });
    } else {
        auto group = [&](BankArea area, int y, const wchar_t* title, auto read) {
            heading(c, area.x, area.width - 3, y, title);
            signalBank(c, area, y + 20, y + 106, 0, read);
        };
        heading(c, 11, 776, 89, L"Inputs");
        for (int bank = 0; bank < 2; ++bank)
            signalBank(c, bank ? right : left, 109, 195, 0, [&](int i) {
                int id = 16 * bank + i;
                return Reading{numbered(id), meters.inputs[id]};
            });
        group({11, 275, 8}, 216, L"Aux Inputs", [&](int i) { return Reading{auxName(i), meters.inputs[auxStrip + i]}; });
        group({286, 225, 6}, 216, L"Aux Outputs", [&](int i) { return Reading{numbered(i), meters.outputs[auxPatch + i]}; });
        group({511, 140, 2}, 216, L"AES/EBU", [&](int i) { return Reading{i ? L"R" : L"L", meters.outputs[aesPatch + i]}; });
        group({651, 139, 2}, 216, L"Monitor", [&](int i) { return Reading{i ? L"R" : L"L", i ? meters.monitor.right : meters.monitor.left}; });
        group(left, 345, L"Analog Outputs", [&](int i) { return Reading{numbered(i), meters.outputs[outPatch + i]}; });
        group(right, 345, L"P16 Ultranet", [&](int i) { return Reading{numbered(i), meters.outputs[p16Patch + i]}; });
    }
}
