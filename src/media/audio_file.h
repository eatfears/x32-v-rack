#pragma once
#include "wav.h"
#include <memory>

namespace x32 {
enum class AudioFileType { unsupported, wav, mp3 };
inline AudioFileType audioFileType(const std::filesystem::path& path) {
    auto ext=path.extension().u8string();
    for (auto& ch : ext) if (ch>='A' && ch<='Z') ch=char(ch-'A'+'a');
    if (ext==".wav") return AudioFileType::wav;
    if (ext==".mp3") return AudioFileType::mp3;
    return AudioFileType::unsupported;
}

// Source positions and lengths are frames at the file's native rate.
class AudioFile {
public:
    explicit AudioFile(const std::filesystem::path&);
    ~AudioFile();
    void readAt(std::uint64_t first,float* interleaved,unsigned count);
    unsigned channels{}, rate{};
    std::uint64_t frames{};
private:
    struct Mp3;
    std::ifstream file;
    PcmInfo pcm{};
    std::unique_ptr<Mp3> mp3;
    std::uint64_t position{};
};
std::array<Clip,2> readAudioClips(const std::filesystem::path&,unsigned side,bool both,bool requireStereo);
}
