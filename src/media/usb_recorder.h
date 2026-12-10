#pragma once
#include "signal/ports.h"
#include "audio_file.h"
#include "audio/sinc_kernel.h"
#include <memory>
#include "disk_worker.h"
#include "platform/native.h"
#include <atomic>
#include <filesystem>

class UsbFeedTarget {
public:
    virtual void setPlayer(x32::UsbPlaybackFeed*) = 0;
    virtual void setRecorder(x32::UsbRecordFeed*) = 0;
protected:
    ~UsbFeedTarget() = default;
};

// Dedicated disk workers exchange bounded SPSC PCM buffers with the audio owner.
class UsbPlayer final : public x32::UsbPlaybackFeed {
    x32::AudioFile source;
public:
    UsbPlayer(const std::filesystem::path&, unsigned rate);
    ~UsbPlayer();
    void check() const { worker.check(); }
    void waitBuffered(unsigned frames); // Control-side barrier for offline consumers.
    void seek(std::uint64_t frame); // Only when the audio callback is detached.
    void read(x32::Plane&, x32::Plane&, unsigned frames) noexcept override;
    // Position, length and seeks use the console sample clock.
    std::uint64_t position() const { return consumed.load(); }
    const unsigned rate;
    const std::uint64_t frames;
private:
    static constexpr unsigned capacity = 1u << 17;
    std::vector<float> pcm, sourceWindow;
    std::int64_t windowEnd=0;
    std::unique_ptr<x32::SincKernelTable> lowPass;
    std::atomic<std::uint64_t> loaded{0}, consumed{0};
    void convert(std::uint64_t first, unsigned count, float* output);
    DiskWorker worker;
    void startBuffering();
    void refill();
};

class UsbRecorder final : public x32::UsbRecordFeed {
public:
    UsbRecorder(const std::filesystem::path& folder, unsigned rate);
    ~UsbRecorder();
    void append(const float* left, const float* right, unsigned frames) noexcept override;
    void check() const { worker.check(); }
    void flush(); // Wait for submitted PCM; never call from the audio thread.
    void finish();
    std::filesystem::path path;
    unsigned seconds() const { return bytesWritten.load() / (4 * rate); }
private:
    static constexpr unsigned capacity = 1u << 17;
    const unsigned rate;
    HANDLE file = INVALID_HANDLE_VALUE;
    std::atomic<unsigned> bytesWritten{0};
    std::vector<std::uint32_t> samples;
    std::atomic<unsigned> head{0}, tail{0};
    std::atomic<bool> overrun{false};
    DiskWorker worker;
    void drain();
    void header();
};
