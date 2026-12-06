#pragma once
#include "audio/physical_audio.h"
#include "input_files.h"
#include <map>

// Both native editors stage changes on the UI thread while the console runs.
struct ConnectionEdits {
    PhysicalAudio& audio;
    PortSetup staged;
    int port;
    decltype(Settings::files) files;
    x32::Inputs& inputs;
    std::map<int, ClipPair> pending;

    void selectDevice(bool input, unsigned id, const std::string& name) {
        const auto& currentName = input ? staged.inputName : staged.outputName;
        if (id == (input ? staged.inputDevice : staged.outputDevice) && name == currentName) return;
        if (input || staged.asio) {
            staged.inputDevice = id;
            staged.inputName = name;
        }
        if (!input || staged.asio) {
            staged.outputDevice = id;
            staged.outputName = name;
        }
        for (int p = 0; p < x32::socketCount; ++p)
            if (staged.asio || x32::captureSocket(p) == input) staged.cables.assign(p, -1);
    }

    void setFile(std::filesystem::path path) {
        const int slot = fileSlotForPort(port);
        if (slot < 0) return;
        pending[slot] = readInput(slot, path);
        if (!path.empty()) staged.cables.assign(port, -1);
        files[slot] = std::move(path);
    }

    void apply(decltype(files)& savedFiles, const std::function<void()>& stopAudio) {
        const bool live = pending.empty() && audio.canUpdateConnections(staged);
        if (!live) stopAudio();
        for (auto& [slot, clips] : pending) assignInput(inputs, slot, std::move(clips));
        savedFiles = std::move(files);
        audio.setup = std::move(staged);
        if (live) audio.updateConnections();
    }
};
