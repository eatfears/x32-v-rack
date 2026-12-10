#pragma once
#include "setup.h"
#include <memory>
#include <string>

namespace x32 {
enum class PresetBank { channel, effects, routing };
struct Preset {
    std::string name, nodes;
    int type = 0, flags = 0;
    std::shared_ptr<const Mixer::Effect> effect;
};
using PresetLibrary = std::array<std::array<std::shared_ptr<const Preset>,100>,3>;

Preset capturePreset(PresetBank, int target, const Mixer&, const x32::ConsoleSetup&, int scope = 63);
enum class PresetScopeLayout { classic, v413 };
void recallPreset(const Preset&, PresetBank, int target, int scope, Mixer&, x32::ConsoleSetup&,
                  PresetScopeLayout = PresetScopeLayout::classic);
std::string exportPreset(const Preset&,int row);
std::string presetSlotFields(const Preset*,int row);
Preset importPreset(const std::string&,PresetBank);
std::string encodeLibrary(const PresetLibrary&);
PresetLibrary decodeLibrary(const std::string&);
const PresetLibrary& factoryLibrary();
}
