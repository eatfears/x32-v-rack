#include "usb_recorder.h"
#include "wav.h"
#include <cstring>
#include <stdexcept>

UsbPlayer::UsbPlayer(const std::filesystem::path& path, unsigned consoleRate)
    : source(path), rate(consoleRate),
      frames((std::uint64_t(source.frames)*rate + source.rate-1)/source.rate),
      pcm(capacity*source.channels) {
    if (!rate) throw std::invalid_argument("Invalid USB playback rate.");
    if (rate < source.rate)
        lowPass = std::make_unique<x32::SincKernelTable>(double(rate)/source.rate);
    startBuffering();
}

void UsbPlayer::startBuffering() {
    worker.start([this] { refill(); });
    waitBuffered(x32::blockSize);
}

UsbPlayer::~UsbPlayer() { worker.stop(); }

void UsbPlayer::waitBuffered(unsigned count) {
    if (count > capacity) throw std::invalid_argument("Requested playback exceeds the PCM buffer.");
    worker.waitFor([&] {
        return loaded.load() - consumed.load() >= count || loaded.load() == frames;
    });
}

void UsbPlayer::seek(std::uint64_t frame) {
    worker.stop();
    frame = std::min(frame, frames);
    sourceWindow.clear();
    windowEnd=0;
    consumed.store(frame);
    loaded.store(frame);
    startBuffering();
}

void UsbPlayer::convert(std::uint64_t first,unsigned count,float* output) {
    using Filter = x32::SincKernelTable;
    const auto& filter = lowPass ? *lowPass : Filter::fullBandwidth();
    const auto firstCenter = std::int64_t(first*source.rate/rate);
    const auto lastCenter = std::int64_t((first+count-1)*source.rate/rate);
    const auto begin = std::max<std::int64_t>(0,firstCenter-Filter::radius+1);
    const auto end = std::min<std::int64_t>(source.frames,lastCenter+Filter::radius+1);
    // Retain the filter overlap so sequential MP3 playback only decodes forward.
    const auto windowBegin=windowEnd-std::int64_t(sourceWindow.size()/source.channels);
    const auto overlap=begin>=windowBegin ? std::clamp<std::int64_t>(windowEnd-begin,0,end-begin) : 0;
    if (overlap) std::memmove(sourceWindow.data(),sourceWindow.data()+(begin-windowBegin)*source.channels,
                              overlap*source.channels*sizeof(float));
    sourceWindow.resize((end-begin)*source.channels);
    source.readAt(begin+overlap,sourceWindow.data()+overlap*source.channels,unsigned(end-begin-overlap));
    windowEnd=end;

    // Absolute phase keeps seeks and block boundaries sample-identical.
    for (unsigned i=0;i<count;++i) {
        const auto phase = (first+i)*source.rate;
        const auto left = std::int64_t(phase/rate)-Filter::radius+1;
        const auto weights = filter.kernel(double(phase%rate)/rate);
        std::array<float,2> sum{};
        for (int tap=0;tap<Filter::taps;++tap) {
            const auto idx=(std::clamp(left+tap,begin,end-1)-begin)*source.channels;
            for (unsigned side=0;side<source.channels;++side)
                sum[side] += weights[tap]*sourceWindow[idx+side];
        }
        for (unsigned side=0;side<source.channels;++side) *output++=sum[side];
    }
}

void UsbPlayer::refill() {
    auto pos = loaded.load();
    const auto end = std::min(frames, consumed.load() + capacity);
    while (pos < end) {
        const unsigned slot = unsigned(pos % capacity);
        // Bound each conversion window even for high-rate source material.
        constexpr unsigned chunk = 2048;
        const unsigned count = unsigned(std::min<std::uint64_t>(end-pos,std::min(chunk,capacity-slot)));
        auto* output=pcm.data()+slot*source.channels;
        if (rate==source.rate) source.readAt(pos,output,count);
        else convert(pos,count,output);
        pos += count;
        loaded.store(pos, std::memory_order_release);
    }
}

void UsbPlayer::read(x32::Plane& left, x32::Plane& right, unsigned requested) noexcept {
    const auto pos = consumed.load(std::memory_order_relaxed);
    const unsigned count = unsigned(std::min<std::uint64_t>(requested, loaded.load(std::memory_order_acquire)-pos));
    for (unsigned i=0;i<count;++i) {
        const auto idx=(pos+i)%capacity*source.channels;
        left[i]=pcm[idx];
        right[i]=pcm[idx+source.channels-1];
    }
    std::fill(left.begin()+count,left.begin()+requested,0.f);
    std::fill(right.begin()+count,right.begin()+requested,0.f);
    consumed.store(pos+count,std::memory_order_release);
}

UsbRecorder::UsbRecorder(const std::filesystem::path& folder, unsigned sampleRate)
    : rate(sampleRate), samples(capacity) {
    for (unsigned i = 1; i <= 99999; ++i) {
        wchar_t name[32];
        swprintf_s(name, L"REC-%05u.wav", i);
        path = folder / name;
        file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_FILE_EXISTS) throw std::runtime_error("Could not create a WAV file on the USB drive.");
    }
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("No free recording names on the USB drive.");
    try {
        header();
        worker.start([this] { drain(); });
    }
    catch (...) {
        CloseHandle(file);
        DeleteFileW(path.c_str());
        throw;
    }
}

void UsbRecorder::header() {
    unsigned char data[44]{};
    std::memcpy(data, "RIFF", 4);
    std::memcpy(data + 8, "WAVEfmt ", 8);
    std::memcpy(data + 36, "data", 4);
    auto put = [&](int pos, unsigned value) { std::memcpy(data + pos, &value, 4); };
    put(4, bytesWritten + 36);
    put(16, 16);
    data[20] = 1;
    data[22] = 2;
    put(24, rate);
    put(28, rate * 4);
    data[32] = 4;
    data[34] = 16;
    put(40, bytesWritten);
    DWORD written{};
    if (!SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) ||
        !WriteFile(file, data, sizeof(data), &written, nullptr) || written != sizeof(data))
        throw std::runtime_error("Could not write the WAV header to the USB drive.");
}

void UsbRecorder::append(const float* left, const float* right, unsigned frames) noexcept {
    auto pos = head.load(std::memory_order_relaxed);
    if (overrun.load(std::memory_order_relaxed)) return;
    if (frames > capacity - (pos - tail.load(std::memory_order_acquire))) {
        overrun.store(true);
        return;
    }
    for (unsigned i = 0; i < frames; ++i) {
        auto l = std::uint16_t(x32::toPcm(left ? left[i] : 0));
        auto r = std::uint16_t(x32::toPcm(right ? right[i] : 0));
        samples[(pos + i) % capacity] = l | (std::uint32_t(r) << 16);
    }
    head.store(pos + frames, std::memory_order_release);
}

void UsbRecorder::drain() {
    auto pos = tail.load(std::memory_order_relaxed);
    auto end = head.load(std::memory_order_acquire);
    while (pos != end) {
        unsigned count = std::min(end - pos, capacity - pos % capacity);
        if (bytesWritten + 4 * count > 0x7fffffffu - 44)
            throw std::runtime_error("Recording reached the 2 GB limit.");
        DWORD written{};
        bool ok = WriteFile(file, &samples[pos % capacity], count * 4, &written, nullptr);
        bytesWritten += written & ~3u;
        pos += written / 4;
        tail.store(pos, std::memory_order_release);
        if (!ok || written != count * 4) throw std::runtime_error("Could not write audio to the USB drive.");
    }
    if (overrun.load()) throw std::runtime_error("Recording stopped. USB recorder buffer overflow.");
}

void UsbRecorder::flush() {
    const auto submitted = head.load(std::memory_order_acquire);
    worker.waitFor([&] { return std::int32_t(tail.load(std::memory_order_acquire) - submitted) >= 0; });
}

void UsbRecorder::finish() {
    if (file == INVALID_HANDLE_VALUE) return;
    worker.stop();
    LARGE_INTEGER end{};
    end.QuadPart = 44ull + bytesWritten.load();
    if (!SetFilePointerEx(file, end, nullptr, FILE_BEGIN) || !SetEndOfFile(file))
        throw std::runtime_error("Could not finalize the file on the USB drive.");
    header();
    if (!FlushFileBuffers(file)) throw std::runtime_error("Could not save the WAV file to the USB drive.");
    CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
    worker.check();
}

UsbRecorder::~UsbRecorder() {
    try { finish(); } catch (...) {}
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
}
