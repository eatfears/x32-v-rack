#pragma once
#include "signal/ports.h"
#include "wav.h"
#include "platform/native.h"
#include <atomic>
#include <filesystem>

// The UI thread handles disk I/O. The audio callback reads buffered PCM frames.
class UsbPlayer final : public x32::UsbPlaybackFeed {
public:
    UsbPlayer(const std::filesystem::path&, unsigned rate);
    void refill();
    void seek(unsigned frame); // Only when the audio callback is detached.
    void read(x32::Plane&, x32::Plane&, unsigned frames) noexcept override;
    unsigned position() const { return consumed.load(); }
    const x32::PcmInfo info;
private:
    UsbPlayer(std::ifstream, unsigned rate);
    std::ifstream file;
    static constexpr unsigned capacity = 1u << 17;
    std::vector<std::int16_t> pcm;
    std::atomic<unsigned> loaded{0}, consumed{0};
};

class UsbRecorder final : public x32::UsbRecordFeed {
public:
    UsbRecorder(const std::filesystem::path& folder, unsigned rate);
    ~UsbRecorder();
    void append(const float* left, const float* right, unsigned frames) noexcept override;
    void drain();
    void finish();
    std::filesystem::path path;
    unsigned seconds() const { return bytesWritten / (4 * rate); }
private:
    static constexpr unsigned capacity = 1u << 17;
    const unsigned rate;
    HANDLE file = INVALID_HANDLE_VALUE;
    unsigned bytesWritten = 0;
    std::vector<std::uint32_t> samples;
    std::atomic<unsigned> head{0}, tail{0};
    std::atomic<bool> overrun{false};
    void header();
};
