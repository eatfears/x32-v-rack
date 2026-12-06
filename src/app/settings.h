#pragma once
#include "audio/port_setup.h"
#include "ui/panel_view.h"
#include <filesystem>
#include <future>
#include <string>

struct InputFile {
    std::filesystem::path path;
    bool right = false;
    bool operator==(const InputFile& other) const { return path == other.path && right == other.right; }
};

struct Settings {
    x32::Mixer mixer;
    PortSetup audio;
    int selected{};
    rackart::PanelMode mode = rackart::PanelMode::front;
    static constexpr int usbFile = x32::localCount + x32::channelCount, firstFxFile = usbFile + 1;
    std::array<InputFile, firstFxFile + 4> files{};
    std::array<int, 4> windowRect{};
    bool maximized = false;
    int panelStrip{};
    rackart::PanelView view;
    bool fullscreen = false, audioVisible = false;
    std::array<int, 4> beforeZoom{}, afterZoom{}, audioRect{};
    std::filesystem::path usbRoot;
    bool usbCable = false, showAudioCables = true;
    bool ethernetCable = false;
};
// Save parameters only. Audio buffers and device IDs belong to the current session.
std::string encodeSettings(const Settings&);
Settings decodeSettings(const std::string&);
class SettingsFile {
  public:
    SettingsFile();
    explicit SettingsFile(std::filesystem::path destination) : path(std::move(destination)) {}
    bool load(Settings&);
    std::filesystem::path showFolder() const { return path.parent_path() / L"X32Rack.Shows" / L"Current"; }
    std::filesystem::path libraryPath() const { return path.parent_path() / L"X32Rack.x32lib"; }
    void update(const Settings&, bool flush);

  private:
    std::filesystem::path path;
    std::string saved, pending;
    std::future<void> writer;
};
