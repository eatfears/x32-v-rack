#pragma once
#include <RtAudio.h>

namespace rtaudio_backend {

inline RtAudio::Api deviceApi(bool asio) {
#ifdef __APPLE__
    return RtAudio::MACOSX_CORE;
#else
    return asio ? RtAudio::WINDOWS_ASIO : RtAudio::WINDOWS_WASAPI;
#endif
}

inline double latencyMs(RtAudio& stream, unsigned sampleRate) {
    const long latency = stream.getStreamLatency();
    // The pinned RtAudio WASAPI backend forwards IAudioClient's 100 ns units.
    if (stream.getCurrentApi() == RtAudio::WINDOWS_WASAPI) return latency / 10000.;
    return 1000. * latency / sampleRate;
}

} // namespace rtaudio_backend
