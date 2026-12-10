#pragma once
#include "effect_settings.h"
#include <string>
#include <string_view>
#include <vector>

namespace x32 {
struct EffectType { const char* code; const wchar_t* name; int flags; bool insertSlot; const wchar_t* libraryCaption=nullptr; };
inline constexpr EffectType effectTypes[] = {
    {"HALL",L"Hall Reverb",0,false,L"Reverb"},{"AMBI",L"Ambience",5,false},{"RPLT",L"Rich Plate Reverb",3,false},
    {"ROOM",L"Room Reverb",2,false},{"CHAM",L"Chamber Reverb",1,false},{"PLAT",L"Plate Reverb",4,false},
    {"VREV",L"Vintage Reverb",9,false},{"VRM",L"Vintage Room",8,false,L"Vintage Reverb"},{"GATE",L"Gated Reverb",6,false},
    {"RVRS",L"Reverse Reverb",7,false},{"DLY",L"Stereo Delay",20,false},{"3TAP",L"3-Tap Delay",21,false},
    {"4TAP",L"Rhythm Delay",22,false},{"CRS",L"Stereo Chorus",10,false},{"FLNG",L"Stereo Flanger",11,false},
    {"PHAS",L"Stereo Phaser",27,true},{"DIMC",L"Dimension-C",58,false},{"FILT",L"Mood Filter",41,true},
    {"ROTA",L"Rotary Speaker",28,false},{"PAN",L"Tremolo / Panner",40,true},{"SUB",L"Suboctaver",57,true},
    {"D/RV",L"Delay + Chamber",16,false},{"CR/R",L"Chorus + Chamber",14,false},{"FL/R",L"Flanger + Chamber",15,false},
    {"D/CR",L"Delay + Chorus",17,false},{"D/FL",L"Delay + Flanger",18,false},{"MODD",L"Modulation Delay",19,false},
    {"GEQ2",L"Dual Graphic EQ",24,true},{"GEQ",L"Stereo Graphic EQ",23,true},{"TEQ2",L"Dual TruEQ",26,true},
    {"TEQ",L"Stereo TruEQ",25,true},{"DES2",L"Dual De-Esser",43,true},{"DES",L"Stereo De-Esser",42,true},
    {"P1A",L"Stereo Xtec EQ1",44,true},{"P1A2",L"Dual Xtec EQ1",45,true},{"PQ5",L"Stereo Xtec EQ5",46,true},
    {"PQ5S",L"Dual Xtec EQ5",47,true},{"WAVD",L"Wave Designer",29,true},{"LIM",L"Precision Limiter",30,true},
    {"CMB",L"Combinator",59,false},{"CMB2",L"Dual Combinator",60,false},{"FAC",L"Fair Comp",48,true},
    {"FAC1M",L"M/S Fair Comp",49,true},{"FAC2",L"Dual Fair Comp",50,true},{"LEC",L"Leisure Comp",51,true},
    {"LEC2",L"Dual Leisure Comp",52,true},{"ULC",L"Ultimo Comp",53,true},{"ULC2",L"Dual Ultimo Comp",54,true},
    {"ENH2",L"Dual Enhancer",32,true},{"ENH",L"Stereo Enhancer",31,true},{"EXC2",L"Dual Exciter",34,true},
    {"EXC",L"Stereo Exciter",33,true},{"IMG",L"Stereo Imager",39,true},{"EDI",L"Edison EX1",56,true},
    {"SON",L"Sound Maxer",55,true},{"AMP2",L"Dual Guitar Amp",36,true},{"AMP",L"Stereo Guitar Amp",35,true},
    {"DRV2",L"Dual Tube Stage",38,true},{"DRV",L"Stereo Tube Stage",37,true},
    {"PIT2",L"Dual Pitch Shifter",13,false},{"PIT",L"Stereo Pitch",12,false}
};
struct EffectParameter {
    std::string name;
    float low,high,initial;
    bool logarithmic;
    std::string options{};
    bool integral=false;
    float normalized(float value) const;
    float physical(float normalized) const;
    std::string display(float value) const;
    std::string wireValue(float value) const;
};
const std::vector<EffectParameter>& effectControls(int type);
void setEffectParameters(EffectSettings&,const std::string&);
void selectEffect(EffectSettings&,int type);
void changeEffectParameter(EffectSettings&,int index,float value);
std::string effectSourceCode(int source);
int effectSourceIndex(std::string_view code);
int effectWireType(int slot,int type);
int effectFromWire(int slot,int index);
}
