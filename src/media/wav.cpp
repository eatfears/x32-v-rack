#include "wav.h"
#include "audio_file.h"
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
    const auto length = in.tellg();
    in.seekg(0);
    unsigned char header[40]{};
    auto read = [&](std::size_t n) {
        if (!in.read(reinterpret_cast<char*>(header), n))
            throw std::runtime_error("Could not read WAV file.");
    };
    read(12);
    if (std::memcmp(header, "RIFF", 4) || std::memcmp(header + 8, "WAVE", 4))
        throw std::runtime_error("A RIFF/WAVE file is required.");
    const auto end = std::int64_t(u32(header + 4)) + 8;
    if (end > length) throw std::runtime_error("Truncated WAV file.");
    PcmInfo info{};
    unsigned dataSize = 0;
    for (std::int64_t pos = 12; pos + 8 <= end;) {
        in.seekg(pos);
        read(8);
        const auto size = u32(header + 4);
        pos += 8;
        if (pos + size > end) throw std::runtime_error("Invalid WAV chunk.");
        if (!std::memcmp(header, "fmt ", 4)) {
            if (size < 16) throw std::runtime_error("Invalid WAV format.");
            read(std::min<std::size_t>(size,sizeof(header)));
            constexpr unsigned pcm = 1, ieeeFloat = 3, extensible = 0xfffe;
            unsigned format = u16(header);
            const unsigned bits = u16(header + 14);
            info.validBits = bits;
            if (format == extensible) {
                // KSDATAFORMAT_SUBTYPE_PCM and IEEE_FLOAT share the last 12 GUID bytes.
                constexpr unsigned char waveGuidTail[] = {0,0,16,0,128,0,0,170,0,56,155,113};
                if (size < 40 || u16(header+16) < 22 || u16(header+16) > size-18 ||
                    std::memcmp(header+28,waveGuidTail,sizeof(waveGuidTail)))
                    throw std::runtime_error("Invalid or unsupported extensible WAV format.");
                format = u32(header+24);
                info.validBits = u16(header+18);
                if (!info.validBits) info.validBits = bits;
            }
            info.channels = u16(header+2);
            info.rate = u32(header+4);
            info.bytesPerSample = bits/8;
            info.floatingPoint = format == ieeeFloat;
            if (info.channels != 1 && info.channels != 2)
                throw std::runtime_error("Choose a mono or stereo WAV file.");
            constexpr unsigned minAudioRate = 8000, maxAudioRate = 384000;
            if (info.rate < minAudioRate || info.rate > maxAudioRate)
                throw std::runtime_error("WAV sample rate must be between 8 and 384 kHz.");
            const bool integer = format == pcm && (bits==8 || bits==16 || bits==24 || bits==32);
            const bool floating = info.floatingPoint && (bits==32 || bits==64) && info.validBits==bits;
            if (!integer && !floating)
                throw std::runtime_error("Choose an uncompressed PCM or IEEE float WAV file.");
            if (info.validBits > bits || u16(header+12) != info.frameBytes())
                throw std::runtime_error("Invalid WAV sample alignment.");
        } else if (!std::memcmp(header, "data", 4)) {
            info.dataPos = pos;
            dataSize = size;
        }
        pos += size + std::int64_t(size & 1);
    }
    if (!info.channels || !dataSize || dataSize % info.frameBytes())
        throw std::runtime_error("File contains no complete PCM frames.");
    info.frames = dataSize / info.frameBytes();
    in.seekg(info.dataPos);
    return info;
}

void readPcmFrames(std::istream& in, const PcmInfo& info, float* output, unsigned frames) {
    std::array<unsigned char,8192> bytes;
    const unsigned width = info.bytesPerSample;
    while (frames) {
        const unsigned count = std::min(frames,unsigned(bytes.size())/info.frameBytes());
        if (!in.read(reinterpret_cast<char*>(bytes.data()),count*info.frameBytes()))
            throw std::runtime_error("Could not read WAV audio data.");
        for (unsigned i=0;i<count*info.channels;++i) {
            const auto* sample = bytes.data()+i*width;
            if (info.floatingPoint) {
                float value;
                if (width==sizeof(float)) std::memcpy(&value,sample,sizeof(value));
                else {
                    double wide;
                    std::memcpy(&wide,sample,sizeof(wide));
                    value = static_cast<float>(wide);
                }
                *output++ = std::isfinite(value) ? value : 0.f;
            } else {
                // Extensible PCM stores valid bits left aligned in the container.
                std::uint32_t raw = sample[0];
                for (unsigned j=1;j<width;++j) raw |= std::uint32_t(sample[j]) << (8*j);
                raw >>= width*8-info.validBits;
                const auto midpoint = std::uint32_t{1} << (info.validBits-1);
                const auto biased = width==1 ? raw : raw ^ midpoint;
                *output++ = float(std::int64_t(biased)-midpoint)/float(midpoint);
            }
        }
        frames -= count;
    }
}

Clip readWav(const std::filesystem::path& path, unsigned side, bool requireStereo) {
    return std::move(readAudioClips(path,side,false,requireStereo)[0]);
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
