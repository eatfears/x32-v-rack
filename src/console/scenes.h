#pragma once
#include "setup.h"
#include <bitset>
#include <filesystem>
#include <memory>

namespace x32 {
struct SceneMix {
    Mixer mixer;
    decltype(x32::ConsoleSetup::strips) strips;
    int busPreset = 0, linkPreferences = 15;
    // Retain nodes for unmodeled devices in imported snapshots.
    std::shared_ptr<const std::string> originalScn;
    std::bitset<stereoStrip/2> missingLinks;
};

struct SceneMidi {
    enum Type { off, program, controller, note };
    int type = off, channel = 0, number = 0, value = 0;
    std::array<unsigned, 2> messages() const;
};
enum SceneSafe { routingSafe, patchSafe, preampSafe, configSafe, processingSafe, busesSafe, effectsSafe, talkSafe };
// Bit positions in the param-safe columns (Show::parameters). Input strips read
// parameters[0], buses read parameters[2]. Column 0 is Head Amp for channels and
// Mix Sends for buses.
enum RecallScope {
    scopeHeadAmpOrSends = 0,
    scopeConfiguration = 1,
    scopeEqualizer = 2,
    scopeDynamics = 3, // channels: Gate/Compressor; buses: Compressor
    scopeInsert = 4,
    scopeGroups = 5,
    scopeFader = 6,
    scopeMute = 7,
};
// Console-level safe bits stored in parameters[3].
enum ConsoleSafe {
    consoleConfiguration = 0,
    consoleSolo = 1,
    consoleRouting = 2,
    consolePatch = 3,
    consoleUserIn = 4,
    consoleUserOut = 5,
};
struct Scene {
    std::string name;
    std::shared_ptr<const SceneMix> mix;
    SceneMidi midi;
    int skip = 0, safes = 0;
    std::string notes;
};
struct Show {
    std::string name = "MyShow";
    std::array<Scene, 100> slots;
    // Masks match the columns on the param safe and chan safe tabs.
    std::array<int, 4> parameters{};
    std::array<int, 6> channels{};
    static constexpr int parameterLimits[]={255,65535,255,127};
    int current = -1, midiSafe = 0;
    int next(int from) const;
    void recall(int slot, Mixer&, x32::ConsoleSetup&) const;
};

std::string showIndex(const Show&,bool editor=false);
std::string mixNodeLines(const Mixer&, const x32::ConsoleSetup&);
std::string exportScn(const Scene&);
std::string storedScn(const Scene&);
std::filesystem::path showScenePath(const std::filesystem::path& manifest,int index);
std::string readMixNode(const std::string& path, const Mixer&, const x32::ConsoleSetup&);
bool writeMixNode(const std::string& path, const std::string& arguments, Mixer&, x32::ConsoleSetup&);
Scene importScn(const std::string&);
Scene readScn(const std::filesystem::path&);
void writeScn(const std::filesystem::path&, const Scene&);
void exportShw(const std::filesystem::path&, const Show&);
Show importShw(const std::filesystem::path&,bool useIndexNotes=false);
void writeSceneFile(const std::filesystem::path&, const std::string&);
std::string readSceneFile(const std::filesystem::path&);
}
