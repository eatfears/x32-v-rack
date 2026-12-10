#include "audio_file.h"
#include <algorithm>
#include <stdexcept>
#define MINIMP3_FLOAT_OUTPUT
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_STDIO
#define MINIMP3_IMPLEMENTATION
#include "minimp3_ex.h"

namespace x32 {
struct AudioFile::Mp3 {
    mp3dec_ex_t decoder{};
    mp3dec_io_t io{};
    ~Mp3() { mp3dec_ex_close(&decoder); }
    static size_t read(void* output,size_t bytes,void* context) {
        auto& stream=*static_cast<std::ifstream*>(context);
        stream.read(static_cast<char*>(output),bytes);
        return static_cast<size_t>(stream.gcount());
    }
    static int seek(uint64_t offset,void* context) {
        auto& stream=*static_cast<std::ifstream*>(context);
        stream.clear();
        return stream.seekg(static_cast<std::streamoff>(offset)) ? 0 : -1;
    }
};

AudioFile::AudioFile(const std::filesystem::path& path) : file(path,std::ios::binary) {
    if (!file) throw std::runtime_error("Could not open the audio file.");
    switch (audioFileType(path)) {
    case AudioFileType::unsupported: // Existing F4 assignments may contain WAV data under another extension.
    case AudioFileType::wav:
        pcm=readPcmInfo(file);
        channels=pcm.channels;
        rate=pcm.rate;
        frames=pcm.frames;
        break;
    case AudioFileType::mp3: {
        mp3=std::make_unique<Mp3>();
        mp3->io={Mp3::read,&file,Mp3::seek,&file};
        auto& d=mp3->decoder;
        if (mp3dec_ex_open_cb(&d,&mp3->io,MP3D_SEEK_TO_SAMPLE) || !d.samples ||
            d.info.layer!=3 || d.info.hz<=0 || (d.info.channels!=1 && d.info.channels!=2))
            throw std::runtime_error("Could not read MPEG Layer III audio from the MP3 file.");
        channels=d.info.channels;
        rate=d.info.hz;
        frames=d.samples/channels;
        break;
    }
    }
}
AudioFile::~AudioFile() = default;

void AudioFile::readAt(std::uint64_t first,float* interleaved,unsigned count) {
    if (first>frames || count>frames-first) throw std::runtime_error("Audio read exceeds the file length.");
    if (!count) return;
    if (mp3) {
        auto& d=mp3->decoder;
        if (first!=position && mp3dec_ex_seek(&d,first*channels))
            throw std::runtime_error("Could not seek in the MP3 file.");
        const size_t samples=size_t(count)*channels;
        if (mp3dec_ex_read(&d,interleaved,samples)!=samples || d.last_error)
            throw std::runtime_error("Could not decode MP3 audio data.");
    } else {
        if (first!=position) {
            file.clear();
            file.seekg(pcm.dataPos+std::int64_t(first)*pcm.frameBytes());
        }
        readPcmFrames(file,pcm,interleaved,count);
    }
    position=first+count;
}

std::array<Clip,2> readAudioClips(const std::filesystem::path& path,unsigned side,bool both,bool requireStereo) {
    AudioFile file(path);
    if (requireStereo && file.channels!=2) throw std::runtime_error("Choose a stereo audio file for a channel pair.");
    if (file.frames>file.rate*600u) throw std::runtime_error("Maximum file length is 10 minutes.");
    std::array<Clip,2> clips;
    for (unsigned i=0;i<(both ? 2u : 1u);++i) {
        clips[i].resize(file.frames);
        clips[i].rate=file.rate;
    }
    if (file.channels==1) {
        file.readAt(0,clips[0].data(),unsigned(file.frames));
        if (both) clips[1]=clips[0];
    } else {
        std::array<float,2048> interleaved;
        for (unsigned i=0;i<file.frames;) {
            const unsigned n=std::min(unsigned(file.frames)-i,unsigned(interleaved.size()/2));
            file.readAt(i,interleaved.data(),n);
            for (unsigned j=0;j<n;++j) {
                clips[0][i+j]=interleaved[2*j+std::min(side,1u)];
                if (both) clips[1][i+j]=interleaved[2*j+1];
            }
            i+=n;
        }
    }
    return clips;
}
}
