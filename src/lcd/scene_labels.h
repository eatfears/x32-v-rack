#pragma once
#include "platform/native.h"
#include "console/scenes.h"
#include <string>

namespace lcd {
inline std::wstring sceneText(const std::string& value) {
    if (value.empty()) return {};
    int count=MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),nullptr,0);
    std::wstring result(count,0);
    MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),result.data(),count);
    return result;
}
inline std::wstring cueIndexLabel(int number) {
    using x32::Cue;
    auto label=std::to_wstring(number/Cue::mainIndex);
    if (number%Cue::mainIndex) label+=L"."+std::to_wstring(number%Cue::mainIndex/Cue::subIndex);
    if (number%Cue::subIndex) label+=L"."+std::to_wstring(number%Cue::subIndex);
    return label;
}
}
