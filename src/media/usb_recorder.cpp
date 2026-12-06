#include "usb_recorder.h"
#include "wav.h"
#include <cstring>
#include <stdexcept>

UsbPlayer::UsbPlayer(const std::filesystem::path& path, unsigned rate)
    : UsbPlayer(std::ifstream(path, std::ios::binary), rate) {}

UsbPlayer::UsbPlayer(std::ifstream stream, unsigned rate)
    : info(x32::readPcmInfo(stream)), file(std::move(stream)), pcm(capacity * info.channels) {
    if (info.rate != rate)
        throw std::runtime_error("WAV sample rate must match the console.");
    refill();
    worker.start([this] { refill(); });
}

UsbPlayer::~UsbPlayer() { worker.stop(); }

void UsbPlayer::waitBuffered(unsigned frames) {
    if (frames > capacity) throw std::invalid_argument("Requested playback exceeds the PCM buffer.");
    worker.waitFor([&] {
        return loaded.load() - consumed.load() >= frames || loaded.load() == info.frames;
    });
}

void UsbPlayer::seek(unsigned frame) {
    worker.stop();
    frame = std::min(frame, info.frames);
    file.clear();
    file.seekg(info.dataPos + std::int64_t(frame) * info.channels * 2);
    consumed.store(frame);
    loaded.store(frame);
    refill();
    worker.start([this] { refill(); });
}

void UsbPlayer::refill() {
    unsigned pos = loaded.load();
    const unsigned end = std::min(info.frames, consumed.load() + capacity);
    while (pos < end) {
        const unsigned slot = pos % capacity;
        const unsigned count = std::min(end - pos, capacity - slot);
        if (!file.read(reinterpret_cast<char*>(&pcm[slot * info.channels]), count * info.channels * 2))
            throw std::runtime_error("Could not read the USB track.");
        pos += count;
        loaded.store(pos, std::memory_order_release);
    }
}

void UsbPlayer::read(x32::Plane& left, x32::Plane& right, unsigned frames) noexcept {
    unsigned pos = consumed.load(std::memory_order_relaxed);
    unsigned count = std::min(frames, loaded.load(std::memory_order_acquire) - pos);
    for (unsigned i = 0; i < count; ++i) {
        const auto idx = (pos + i) % capacity * info.channels;
        left[i] = pcm[idx] / 32768.f;
        right[i] = pcm[idx + info.channels - 1] / 32768.f;
    }
    std::fill(left.begin() + count, left.begin() + frames, 0.f);
    std::fill(right.begin() + count, right.begin() + frames, 0.f);
    consumed.store(pos + count, std::memory_order_release);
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
