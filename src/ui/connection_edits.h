#pragma once
#include "audio/physical_audio.h"
#include "input_files.h"
#include "media/audio_file.h"
#include "rack.h"
#include <map>

inline bool disconnectSocket(Rack& rack, PhysicalAudio& audio, int port,
                             decltype(Settings::files)& files, x32::Inputs& inputs,
                             const std::function<void()>& stopAudio) {
    const bool ejected = ejectInputFiles(port, files, inputs, stopAudio);
    if (ejected && port == x32::cardIn)
        std::fill_n(rack.signal.begin() + port, x32::aesOutA - x32::cardIn, rackart::SocketSignal{});
    else if (ejected || port < x32::xlrOut)
        rack.signal[port] = {};
    if (!ejected) audio.unplug(port);
    return ejected;
}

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

    void clearCabledFiles() {
        for (int p = 0; p < x32::socketCount; ++p) {
            const int slot = fileSlotForPort(p);
            if (staged.cables.channel[p] < 0 || slot < 0 || files[slot].path.empty()) continue;
            files[slot] = {};
            pending[slot] = {};
        }
    }

    int filePairFirst() const {
        const int slot = fileSlotForPort(port);
        return slot >= 0 && slot < Settings::usbFile ? port - slot % 2 : -1;
    }

    std::wstring stereoButtonLabel() const {
        const int slot = fileSlotForPort(filePairFirst());
        const int left = slot < x32::localCount ? slot + 1 : slot - x32::localCount + 1;
        return L"Stereo file → " + std::to_wstring(left) + L"/" + std::to_wstring(left + 1) + L"…";
    }

    std::wstring sourceLabel(int p) const {
        const int slot = fileSlotForPort(p);
        if (slot >= 0 && !files[slot].path.empty())
            return files[slot].path.filename().wstring() +
                   (slot >= Settings::usbFile ? L" (L/R)" : files[slot].right ? L" (R)" : L" (L)");
        if (p < x32::socketCount && staged.cables.channel[p] >= 0)
            return L"Channel " + std::to_wstring(staged.cables.channel[p] + 1);
        return {};
    }

    void setFile(std::filesystem::path path, bool pair = false) {
        if (pair) {
            const int first = filePairFirst();
            if (first < 0 || path.empty()) return;
            const int left = fileSlotForPort(first);
            InputFile rightFile{path, true};
            auto clips = x32::readAudioClips(path,0,true,true);
            pending[left][0] = std::move(clips[0]);
            pending[left+1][0] = std::move(clips[1]);
            files[left] = {path};
            files[left + 1] = std::move(rightFile);
            staged.cables.assign(first, -1);
            staged.cables.assign(first + 1, -1);
            return;
        }
        const int slot = fileSlotForPort(port);
        if (slot < 0 || (path.empty() && files[slot].path.empty())) return;
        pending[slot] = readInput(slot, {path});
        if (!path.empty()) staged.cables.assign(port, -1);
        files[slot] = {std::move(path)};
    }

    void apply(decltype(files)& savedFiles, const std::function<void()>& stopAudio) {
        const bool live = pending.empty() && audio.canUpdateConnections(staged);
        if (!live) stopAudio();
        for (auto& [slot, clips] : pending) assignInput(inputs, slot, std::move(clips));
        savedFiles = std::move(files);
        audio.setup = std::move(staged);
        if (live) audio.updateConnections();
    }
    void assignChannel(int channel, int pairChannels = -1) {
        if (pairChannels >= 0) staged.cables.assignPair(port, channel, pairChannels);
        else staged.cables.assign(port, channel);
        clearCabledFiles();
    }

    template<class Add> void channelPairs(int count, Add add) const {
        const int first = x32::jackPairFirst(port);
        if (first < 0) return;
        const auto& cables = staged.cables;
        for (int ch = 0; ch + 1 < count; ++ch) {
            if (!cables.canAssignPair(port, ch, count)) continue;
            bool current = cables.channel[first] == ch && cables.channel[first + 1] == ch + 1;
            add(ch, current, !current && !x32::captureSocket(port) && cables.outputInUse(ch, 2));
        }
    }
};
