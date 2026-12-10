#pragma once
#include "effects/effect_signal.h"
#include <vector>

namespace lcd {
// Coordinates are in the local 456 by 128 face. Each control identifies the
// parameter within its channel; paired processors reuse the same drawing.
struct FaceKnob413 { int parameter, x, y, radius; };
struct FaceLamp413 { int parameter, x, y; };
struct FaceLayout413 {
    std::vector<FaceKnob413> knobs;
    std::vector<FaceLamp413> lamps;
};

inline const FaceLayout413& faceLayout413(int type) {
    using namespace x32::fxdsp;
    switch (type) {
    case Limiter: {
        static const FaceLayout413 layout={{}, {{6,79,63},{7,79,100}}};
        return layout;
    }
    case StereoDelay: {
        static const FaceLayout413 layout={{{0,80,46,9},{1,124,46,9},{3,287,46,9},{4,343,46,9},{5,401,46,9},
          {6,80,89,9},{7,124,89,9},{8,275,89,9},{9,320,89,9},{10,366,89,9},{11,411,89,9}}};
        return layout;
    }
    case ThreeTap: {
        static const FaceLayout413 layout={{{0,113,41,12},{1,90,88,11},{2,136,88,11},{3,205,41,12},{4,181,88,11},{5,228,88,11},
          {6,297,41,12},{7,273,88,11},{8,319,88,11},{9,388,41,12},{10,364,88,11},{11,411,88,11}},
          {{12,150,35},{13,150,47},{14,38,90}}};
        return layout;
    }
    case Reverse: {
        static const FaceLayout413 layout={{{5,65,35,12},{0,111,92,11},{1,155,92,11},{2,199,92,11},{3,244,92,11},{4,288,92,11},
          {6,332,92,11},{7,377,92,11},{8,421,92,11}}};
        return layout;
    }
    case Gated: {
        static const FaceLayout413 layout={{{5,65,35,12},{0,111,92,11},{1,155,92,11},{2,199,92,11},{3,244,92,11},{4,288,92,11},
          {6,332,92,11},{7,377,92,11},{8,421,92,11}}};
        return layout;
    }
    case Plate: {
        static const FaceLayout413 layout={{{5,42,34,11},{0,42,94,11},{1,80,94,11},{2,117,94,11},{3,154,94,11},{4,191,94,11},
          {6,228,94,11},{7,265,94,11},{8,302,94,11},{9,339,94,11},{10,376,94,11},{11,413,94,11}}};
        return layout;
    }
    case DualTube:
    case Tube: {
        static const FaceLayout413 layout={{{0,92,39,11},{1,137,39,11},{2,182,39,11},{3,228,39,11},{4,318,39,11},{5,363,39,11},
          {6,228,95,11},{7,273,95,11},{8,318,95,11},{9,363,95,11}}};
        return layout;
    }
    case Imager: {
        static const FaceLayout413 layout={{{6,70,72,16},{0,122,72,16},{1,175,72,16},{2,228,72,16},{3,281,72,16},{4,334,72,16},{5,387,72,16}}};
        return layout;
    }
    case Rotary: {
        static const FaceLayout413 layout={{{0,112,62,14},{1,159,62,14},{2,205,62,14},{3,252,62,14},{4,298,62,14},{5,345,62,14}},
          {{6,136,107},{7,183,107}}};
        return layout;
    }
    case Chorus: {
        static const FaceLayout413 layout={{{0,112,38,10},{1,158,38,10},{2,204,38,10},{3,250,38,10},{4,296,38,10},{5,342,38,10},
          {6,112,94,10},{7,158,94,10},{8,204,94,10},{9,250,94,10},{10,296,94,10}}};
        return layout;
    }
    case Flanger: {
        static const FaceLayout413 layout={{{0,112,38,10},{1,158,38,10},{2,204,38,10},{3,250,38,10},{4,296,38,10},{5,342,38,10},
          {6,112,94,10},{7,158,94,10},{8,204,94,10},{9,250,94,10},{10,296,94,10},{11,342,94,10}}};
        return layout;
    }
    case Phaser: {
        static const FaceLayout413 layout={{{0,112,38,10},{1,158,38,10},{2,204,38,10},{3,250,38,10},{4,296,38,10},{5,342,38,10},
          {6,112,94,10},{7,158,94,10},{8,204,94,10},{9,250,94,10},{10,296,94,10},{11,342,94,10}}};
        return layout;
    }
    case Panner: {
        static const FaceLayout413 layout={{{0,112,38,10},{1,158,38,10},{2,204,38,10},{3,250,38,10},{4,112,91,10},{5,158,91,10},
          {6,204,91,10},{7,250,91,10},{8,296,91,10}}};
        return layout;
    }
    case Pitch: {
        static const FaceLayout413 layout={{{5,42,34,11},{0,81,94,10},{1,117,94,10},{2,154,94,10},{3,191,94,10},{4,228,94,10}}};
        return layout;
    }
    case DualAmp:
    case Amp: {
        static const FaceLayout413 layout={{{0,67,71,13},{1,104,71,13},{2,141,71,13},{3,178,71,13},{4,215,71,13},{7,251,71,13},
          {5,288,71,13},{6,324,71,13}},{{8,360,61}}};
        return layout;
    }
    case WaveDesigner: {
        static const FaceLayout413 layout={{{0,96,59,12},{1,144,59,12},{2,192,59,12},{3,293,59,12},{4,342,59,12},{5,389,59,12}}};
        return layout;
    }
    case Exciter: {
        static const FaceLayout413 layout={{{0,122,64,15},{1,175,64,15},{2,228,64,15},{3,281,64,15},{4,334,64,15},{5,386,64,15}},{{6,69,65}}};
        return layout;
    }
    case Enhancer: {
        static const FaceLayout413 layout={{{0,102,64,13},{1,144,64,13},{2,184,64,13},{3,226,64,13},{4,267,64,13},{5,309,64,13},
          {6,350,64,13},{7,390,64,13}},{{8,66,64}}};
        return layout;
    }
    case MoodFilter: {
        static const FaceLayout413 layout={{{0,47,38,12},{1,107,38,12},{2,168,38,12},{3,228,38,12},{4,288,38,12},{5,348,38,12},
          {6,47,88,12},{7,107,88,12},{8,168,88,12},{9,228,88,12},{10,288,88,12},{11,348,88,12}},
          {{12,401,71},{13,401,105}}};
        return layout;
    }
    case ChorusChamber:
    case FlangerChamber:
    case DelayChamber: {
        static const FaceLayout413 layout={{{5,43,34,11},{10,246,34,11},{11,282,34,11},{0,42,93,11},{1,84,93,11},{2,125,93,11},{3,166,93,11},
          {4,207,93,11},{6,290,93,11},{7,331,93,11},{8,372,93,11},{9,414,93,11}}};
        return layout;
    }
    case DelayFlanger:
    case DelayChorus: {
        static const FaceLayout413 layout={{{0,37,88,12},{1,72,88,12},{2,106,88,12},{3,141,88,12},{4,176,88,12},{5,211,88,12},
          {6,245,88,12},{7,280,88,12},{8,315,88,12},{9,350,88,12},{10,384,88,12},{11,419,88,12}}};
        return layout;
    }
    case FourTap: {
        static const FaceLayout413 layout={{{0,105,40,12},{1,105,89,12},{2,165,40,12},{3,165,89,12},{4,224,89,12},{5,224,40,12},
          {6,286,40,12},{7,286,89,12},{8,347,40,12},{9,347,89,12},{10,407,40,12},{11,407,89,12}},
          {{12,34,50},{13,34,61},{14,34,77}}};
        return layout;
    }
    case Dimension: {
        static const FaceLayout413 layout={{},{{0,394,56},{1,65,43},{2,65,90},{3,124,38},{4,144,38},{5,163,38},{6,182,38}}};
        return layout;
    }
    case Suboctaver: {
        static const FaceLayout413 layout={{{2,165,38,11},{3,249,38,11},{4,291,38,11},{7,165,90,11},{8,249,90,11},{9,291,90,11}},{{0,106,38},{5,106,90}}};
        return layout;
    }
    case ModDelay: {
        static const FaceLayout413 layout={{{0,45,95,14},{2,90,95,14},{3,135,95,14},{4,180,95,14},{5,249,95,14},{6,294,95,14},
          {9,363,95,14},{10,408,95,14},{11,68,35,14},{12,386,35,14}}};
        return layout;
    }
    case Edison: {
        static const FaceLayout413 layout={{{3,123,71,14},{4,175,71,14},{5,228,71,14},{6,280,71,14},{7,333,71,14}},{{0,69,31},{1,69,79},{2,385,79}}};
        return layout;
    }
    case Maxer: {
        static const FaceLayout413 layout={{{1,98,64,12},{2,148,64,12},{3,197,64,12},{5,275,64,12},{6,325,64,12},{7,374,64,12}},{{0,64,52},{4,241,52}}};
        return layout;
    }
    case DualPitch: {
        static const FaceLayout413 layout={{{0,109,29,14},{1,169,29,14},{2,229,29,14},{3,289,29,14},{4,349,29,14},
          {6,109,88,14},{7,169,88,14},{8,229,88,14},{9,289,88,14},{10,349,88,14},{12,48,64,12}}};
        return layout;
    }
    case DualEnhancer: {
        static const FaceLayout413 layout={{{0,102,64,13},{1,184,64,13},{2,226,64,13},{3,267,64,13},{4,309,64,13},{5,350,64,13},{6,390,64,13}},{{7,65,56}}};
        return layout;
    }
    case DualExciter: {
        static const FaceLayout413 layout={{{0,121,63,14},{1,175,63,14},{2,228,63,14},{3,281,63,14},{4,333,63,14},{5,386,63,14}},{{6,66,79}}};
        return layout;
    }
    case DualFair:
    case FairMS:
    case Fair: {
        static const FaceLayout413 layout={{{1,212,59,25},{2,292,59,25},{3,356,43,12},{4,252,95,7},{5,407,48,13},{6,330,95,7}},{{0,45,33}}};
        return layout;
    }
    case DualUltimo:
    case Ultimo: {
        static const FaceLayout413 layout={{{1,80,62,24},{2,177,62,24},{3,258,37,8},{4,258,96,8},{5,309,62,8}},{{0,431,75}}};
        return layout;
    }
    case DualDeEsser: {
        static const FaceLayout413 layout={{{0,76,67,13},{1,171,67,13},{2,282,67,13},{3,376,67,13}},{{4,125,94},{5,330,94}}};
        return layout;
    }
    case DualLeisure:
    case Leisure: {
        static const FaceLayout413 layout={{{1,128,80,16},{2,328,80,16},{4,371,39,12}},{{0,65,79},{3,392,90}}};
        return layout;
    }
    case DualXtec1:
    case Xtec1: {
        static const FaceLayout413 layout={{{1,65,31,11},{2,123,31,11},{3,152,91,9},{4,183,31,11},{5,227,91,11},{6,270,31,11},{7,300,91,9},{8,328,31,11},{9,397,31,9}},{{0,106,92},{10,402,101}}};
        return layout;
    }
    case DualXtec5:
    case Xtec5: {
        static const FaceLayout413 layout={{{1,66,31,11},{2,159,31,10},{3,159,92,11},{4,228,31,10},{5,228,92,11},{6,299,31,10},{7,299,92,11}},{{0,106,92},{8,402,101}}};
        return layout;
    }
    case DualCombinator:
    case Combinator: {
        static const FaceLayout413 layout={{{2,59,28,8},{3,101,28,8},{4,143,28,8},{6,185,28,8},{8,228,28,8},{10,270,28,8},{11,59,85,8},{12,101,85,8}},{{0,163,91},{5,163,82},{7,163,101},{9,152,81}}};
        return layout;
    }
    case DeEsser: {
        static const FaceLayout413 layout={{{0,76,64,16},{1,171,64,16},{2,282,64,16},{3,376,64,16}},{{4,123,87},{5,227,87}}};
        return layout;
    }
    default: {
        static const FaceLayout413 empty;
        return empty;
    }
    }
}
}
