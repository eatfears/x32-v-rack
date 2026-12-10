#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include "signal/signal_path.h"

namespace x32 {
void writeCardWav(const std::filesystem::path&, const Mixer&, const Inputs&);
void writeMainWav(const std::filesystem::path& path, const Mixer& mixer, const Inputs& inputs);
struct PcmInfo {
    unsigned channels, rate, frames;
    std::int64_t dataPos;
    unsigned bytesPerSample, validBits;
    bool floatingPoint;
    unsigned frameBytes() const { return channels * bytesPerSample; }
};
PcmInfo readPcmInfo(std::ifstream& stream);
void readPcmFrames(std::istream&, const PcmInfo&, float* interleaved, unsigned frames);
Clip readWav(const std::filesystem::path& path, unsigned side = 0, bool requireStereo = false);
void writeWav(const std::filesystem::path& path, const std::vector<float>& mono);
std::int16_t toPcm(float value) noexcept;
}
