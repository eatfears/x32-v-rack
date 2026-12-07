#include "wav.h"
#include "signal/ports.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace x32 {
namespace {
unsigned u16(const unsigned char* p) { return p[0] | (unsigned(p[1]) << 8); }
std::uint32_t u32(const unsigned char* p) { return u16(p) | (std::uint32_t(u16(p + 2)) << 16); }
void put(std::ostream& out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out.put(static_cast<char>((value >> (8 * i)) & 255));
}
}

PcmInfo readPcmInfo(std::ifstream& in) {
    in.seekg(0, std::ios::end);
    auto length = in.tellg();
    in.seekg(0);
    unsigned char header[16]{};
    auto read = [&](std::size_t n) {
        if (!in.read(reinterpret_cast<char*>(header), n))
            throw std::runtime_error("Could not read WAV file.");
    };
    read(12);
    if (std::memcmp(header, "RIFF", 4) || std::memcmp(header + 8, "WAVE", 4))
        throw std::runtime_error("A RIFF/WAVE file is required.");
    std::int64_t end = std::int64_t(u32(header + 4)) + 8;
    if (end > length) throw std::runtime_error("Truncated WAV file.");
    unsigned channels = 0, rate = 0;
    std::uint32_t dataSize = 0;
    std::int64_t dataPos = 0;
    for (std::int64_t pos = 12; pos + 8 <= end;) {
        in.seekg(pos);
        read(8);
        auto size = u32(header + 4);
        pos += 8;
        auto next = pos + size + (size & 1);
        if (next > end) throw std::runtime_error("Invalid WAV chunk.");
        if (!std::memcmp(header, "fmt ", 4)) {
            if (size < 16) throw std::runtime_error("Invalid WAV format.");
            read(16);
            channels = u16(header + 2);
            rate = u32(header + 4);
            if (u16(header) != 1 || (channels != 1 && channels != 2) ||
                (rate != sampleRate48k && rate != sampleRate44k1) || u16(header + 12) != 2 * channels || u16(header + 14) != 16)
                throw std::runtime_error("Use 16-bit PCM WAV, mono or stereo, at 44.1 or 48 kHz.");
        } else if (!std::memcmp(header, "data", 4)) {
            dataPos = pos;
            dataSize = size;
        }
        pos = next;
    }
    if (!channels || !dataSize || dataSize % (channels * 2))
        throw std::runtime_error("File contains no complete PCM frames.");
    auto frames = dataSize / (channels * 2);
    in.seekg(dataPos);
    return {channels, rate, frames, dataPos};
}

Clip readWav(const std::filesystem::path& path, unsigned side, bool requireStereo) {
    std::ifstream in(path, std::ios::binary);
    auto [channels, rate, frames, dataPos] = readPcmInfo(in);
    if (requireStereo && channels != 2) throw std::runtime_error("Choose a stereo WAV for a channel pair.");
    if (frames > rate * 600) throw std::runtime_error("Maximum file length is 10 minutes.");
    Clip result(frames);
    result.rate = rate;
    in.seekg(dataPos);
    std::array<unsigned char, 4096> bytes{};
    for (std::size_t i = 0; i < frames;) {
        auto n = std::min(frames - i, bytes.size() / (2 * channels));
        if (!in.read(reinterpret_cast<char*>(bytes.data()), n * 2 * channels))
            throw std::runtime_error("Could not read audio data.");
        for (std::size_t j = 0; j < n; ++j) {
            auto raw = int(u16(bytes.data() + (j * channels + std::min(side, channels - 1)) * 2));
            result[i++] = (raw >= 32768 ? raw - 65536 : raw) / 32768.0f;
        }
    }
    return result;
}

std::int16_t toPcm(float value) noexcept {
    return static_cast<std::int16_t>(std::lround(std::clamp(value * 32768.0f, -32768.0f, 32767.0f)));
}

namespace {
std::ofstream wavOutput(const std::filesystem::path& path, std::size_t frames, unsigned channels, unsigned rate) {
    if (!frames) throw std::runtime_error("Export requires at least one connected audio source.");
    std::ofstream out(path, std::ios::binary);
    auto bytes = static_cast<std::uint32_t>(2 * channels * frames);
    out.write("RIFF", 4); put(out, 36 + bytes, 4); out.write("WAVEfmt ", 8);
    put(out, 16, 4); put(out, 1, 2); put(out, channels, 2); put(out, rate, 4);
    put(out, rate * channels * 2, 4); put(out, channels * 2, 2); put(out, 16, 2);
    out.write("data", 4); put(out, bytes, 4);
    return out;
}
void finish(std::ofstream& out) {
    out.close();
    if (!out) throw std::runtime_error("Could not save WAV file.");
}
}

void writeWav(const std::filesystem::path& path, const std::vector<float>& mono) {
    auto out = wavOutput(path, mono.size(), 1, sampleRate48k);
    for (float sample : mono) put(out, static_cast<std::uint16_t>(toPcm(sample)), 2);
    finish(out);
}
void writeCardWav(const std::filesystem::path& path, const Mixer& mixer, const Inputs& inputs) {
    int code = mixer.bankSource(mixer.digital[0], 0);
    if (code <= 168) {
        int id = mixer.availableSource(Mixer::rawSource(code));
        const auto& clip = inputs.sourceClip(id);
        float gain = id < localCount ? std::pow(10.f, mixer.headAmp[id] / 200.f) : 1.f;
        const auto frames = clip.framesAt(mixer.rate());
        auto out = wavOutput(path, frames, 1, mixer.rate());
        Plane block;
        for (std::size_t pos = 0; pos < frames; pos += block.size()) {
            unsigned count = unsigned(std::min(block.size(), frames - pos));
            clip.readLoop(pos, mixer.rate(), block.data(), count);
            for (unsigned i = 0; i < count; ++i)
                put(out, static_cast<std::uint16_t>(toPcm(block[i] * gain)), 2);
        }
        finish(out);
        return;
    }
    int output = outputPatchIndex(code);
    int signal = output >= 0 ? mixer.outputs[output].signal : code == 207 ? listenL : listenR;
    std::size_t frames = inputs.outputLength(mixer, signal);
    if (output >= auxPatch && output < p16Patch && signal == off) {
        for (int id = 0; id < dcaStrip; ++id) {
            const auto& p = mixer.channel(id).processing;
            if (!p.insertOn || p.insert != firstAuxInsertSlot + (output - auxPatch)) continue;
            int sendSource;
            if (id < busStrip) sendSource = directOut + id;
            else if (id < stereoStrip) sendSource = busOut + (id - busStrip);
            else sendSource = id == stereoStrip ? mainL : mainMono;
            frames = std::max(frames, inputs.outputLength(mixer, sendSource));
        }
    }
    if (frames && output >= 0 && output < auxPatch) frames += mixer.outputDelays[output].samples(mixer.rate());
    auto out = wavOutput(path, frames, 1, mixer.rate());
    Connections patch;
    patch.channel[cardOut] = 0;
    ProcessingHistory history;
    std::array<float, 1024> block;
    for (std::size_t pos = 0; pos < frames; pos += block.size()) {
        auto n = unsigned(std::min(block.size(), frames - pos));
        renderPorts(patch, mixer, inputs, 0, pos, nullptr, block.data(), 1, n, nullptr, &history);
        for (unsigned i = 0; i < n; ++i)
            put(out, static_cast<std::uint16_t>(toPcm(block[i])), 2);
    }
    finish(out);
}
void writeMainWav(const std::filesystem::path& path, const Mixer& mixer, const Inputs& inputs) {
    auto frames = inputs.mixLength(mixer);
    auto out = wavOutput(path, frames, 2, mixer.rate());
    ProcessingHistory history;
    std::array<Stereo, 1024> block;
    for (std::size_t pos = 0; pos < frames; pos += block.size()) {
        auto count = std::min(frames - pos, block.size());
        inputs.render(mixer, pos, block.data(), count, &history);
        for (std::size_t i = 0; i < count; ++i) {
            put(out, static_cast<std::uint16_t>(toPcm(block[i].left)), 2);
            put(out, static_cast<std::uint16_t>(toPcm(block[i].right)), 2);
        }
    }
    finish(out);
}
}
