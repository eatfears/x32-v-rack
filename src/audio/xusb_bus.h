#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>

namespace xusb {
// Both processes run in the same interactive Windows session.
inline constexpr wchar_t mappingName[] = L"Local\\X32Rack.XUSB.Audio.v1";
inline constexpr wchar_t guardName[] = L"Local\\X32Rack.XUSB.Lock.v1";
inline constexpr wchar_t clientName[] = L"Local\\X32Rack.XUSB.Client.v1";
inline constexpr wchar_t ownerName[] = L"Local\\X32Rack.XUSB.Console.v1";
constexpr unsigned channels = 32, capacity = 8192;
using Planes = std::array<float*, channels>;

struct Ring {
    unsigned first, count;
    float data[channels][capacity];

    void clear() { first = count = 0; }
    template<class Pointers> void push(const Pointers& src, unsigned frames) {
        unsigned discard = count + frames > capacity ? count + frames - capacity : 0;
        first = (first + discard) % capacity;
        count -= discard;
        unsigned end = (first + count) % capacity;
        unsigned n = std::min(frames, capacity - end);
        for (unsigned ch = 0; ch < channels; ++ch) {
            if (src[ch]) {
                std::copy_n(src[ch], n, data[ch] + end);
                std::copy_n(src[ch] + n, frames - n, data[ch]);
            } else {
                std::fill_n(data[ch] + end, n, 0.f);
                std::fill_n(data[ch], frames - n, 0.f);
            }
        }
        count += frames;
    }
    void pop(const Planes& dst, unsigned frames) {
        unsigned available = std::min(frames, count);
        unsigned n = std::min(available, capacity - first);
        for (unsigned ch = 0; ch < channels; ++ch) if (dst[ch]) {
            std::copy_n(data[ch] + first, n, dst[ch]);
            std::copy_n(data[ch], available - n, dst[ch] + n);
            std::fill_n(dst[ch] + available, frames - available, 0.f);
        }
        first = (first + available) % capacity;
        count -= available;
    }
};

struct Shared {
    DWORD consolePid;
    unsigned generation, inputs, outputs, rate;
    bool streaming;
    Ring playback, record;
};

struct Lock {
    HANDLE mutex;
    bool held;
    explicit Lock(HANDLE handle, DWORD timeout = INFINITE) : mutex(handle), held(false) {
        DWORD status = WaitForSingleObject(handle, timeout);
        held = status == WAIT_OBJECT_0 || status == WAIT_ABANDONED;
    }
    ~Lock() { if (held) ReleaseMutex(mutex); }
    Lock(const Lock&) = delete;
};

struct Mapping {
    HANDLE mutex{}, file{};
    Shared* data{};
    bool open(bool server) {
        if (data) return true;
        mutex = CreateMutexW(nullptr, FALSE, guardName);
        file = server ? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), mappingName)
                      : OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, mappingName);
        if (mutex && file) data = static_cast<Shared*>(MapViewOfFile(file, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
        if (!data) close();
        return data != nullptr;
    }
    void close() {
        if (data) UnmapViewOfFile(data);
        if (file) CloseHandle(file);
        if (mutex) CloseHandle(mutex);
        data = nullptr; file = mutex = nullptr;
    }
    Mapping() = default;
    Mapping(const Mapping&) = delete;
    ~Mapping() { close(); }
};
}
