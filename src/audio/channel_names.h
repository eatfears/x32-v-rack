#pragma once
#include <RtAudio.h>
#include "platform/native.h"
#include <optional>

struct AudioChannelNames {
    std::vector<std::string> inputs, outputs;
};

struct AudioDevice : RtAudio::DeviceInfo {
    std::optional<AudioChannelNames> names;
    const AudioChannelNames& channelNames(HWND owner, bool asio);
};
