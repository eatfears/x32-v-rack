#include "input_files.h"
#include "media/wav.h"

namespace {
constexpr int usbPair = x32::socketCount, lastPort = usbPair + 5;
}
ClipPair readInput(int slot, const std::filesystem::path &path) {
    ClipPair clips;
    if (!path.empty()) {
        clips[0] = x32::readWav(path);
        if (slot >= Settings::usbFile)
            clips[1] = x32::readWav(path, 1);
    }
    return clips;
}

// The audio stream has already stopped when settings are applied.
void assignInput(x32::Inputs &inputs, int slot, ClipPair clips) {
    if (slot < x32::localCount)
        inputs.local[slot] = std::move(clips[0]);
    else if (slot < Settings::usbFile)
        inputs.card[slot - x32::localCount] = std::move(clips[0]);
    else if (slot == Settings::usbFile)
        inputs.usb = std::move(clips);
    else
        inputs.fxReturns[slot - Settings::firstFxFile] = std::move(clips);
}

int inputPortForSource(int source) {
    if (source < x32::localCount)
        return x32::xlrIn + source;
    if (source >= x32::aesA && source < x32::cardSource)
        return x32::aesInA + source - x32::aesA;
    if (source >= x32::cardSource && source < x32::auxSource)
        return x32::cardIn + source - x32::cardSource;
    if (source >= x32::auxSource && source < x32::usbSource)
        return x32::auxIn + source - x32::auxSource;
    if (source >= x32::usbSource && source < x32::fxSource)
        return usbPair;
    if (source >= x32::fxSource && source < x32::talkSource)
        return usbPair + 1 + (source - x32::fxSource) / 2;
    return source == x32::talkSource ? x32::talkback : -1;
}

int fileSlotForPort(int port) {
    if (port < 0)
        return -1;
    if (port < x32::auxIn)
        return port;
    if (port >= x32::cardIn && port < x32::aesOutA)
        return x32::localCount + port - x32::cardIn;
    return port >= usbPair && port < lastPort ? Settings::usbFile + port - usbPair : -1;
}

void restoreInputFiles(const decltype(Settings::files) &files, x32::Inputs &inputs) {
    for (int slot = 0; slot < int(files.size()); ++slot) {
        if (files[slot].empty())
            continue;
        try {
            assignInput(inputs, slot, readInput(slot, files[slot]));
        } catch (const std::exception &) { /* Keep the unavailable path visible in F4. */
        }
    }
}
