#pragma once
#include "platform/native.h"
#ifndef _WIN32
#include <sys/mman.h>
#include <mutex>
#endif
#include <algorithm>
#include <array>
#include <cstddef>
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
    // Uses previously unused padding in the v1 mapping.
    std::uint16_t hostFrames;
    Ring playback, record;
};
static_assert(offsetof(Shared, playback) == 24);

#ifdef _WIN32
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
#else
// A system-wide virtual device is shared by the console and coreaudiod.
inline constexpr char sharedName[] = "/private/tmp/X32Rack.XUSB.Audio.v1";
struct Guard { int fd=-1; std::mutex local; };
struct Lock {
    Guard& guard;
    std::unique_lock<std::mutex> local;
    bool held=false;
    explicit Lock(Guard& g, bool tryOnly=false):guard(g),local(g.local,std::defer_lock) {
        if(tryOnly) { if(!local.try_lock())return; }
        else local.lock();
        if(g.fd>=0)held=flock(g.fd,LOCK_EX|(tryOnly?LOCK_NB:0))==0;
    }
    ~Lock(){if(held)flock(guard.fd,LOCK_UN);}
    Lock(const Lock&)=delete;
};
struct Mapping {
    Guard mutex;
    Shared* data=nullptr;
    bool open(bool server) {
        if(data)return true;
        auto path=std::getenv("X32_XUSB_BUS_PATH");
        mutex.fd=::open(path?path:sharedName,O_RDWR|O_NOFOLLOW|(server?O_CREAT:0),0666);
        if(mutex.fd<0)return false;
        bool ok=false;
        {
            Lock guard(mutex);
            struct stat st{};
            if(guard.held && !fstat(mutex.fd,&st) && S_ISREG(st.st_mode) && st.st_nlink==1 &&
               (st.st_size==sizeof(Shared) || (server && st.st_size==0 && !ftruncate(mutex.fd,sizeof(Shared))))) {
                if(server)fchmod(mutex.fd,0666);
                auto p=mmap(nullptr,sizeof(Shared),PROT_READ|PROT_WRITE,MAP_SHARED,mutex.fd,0);
                if(p!=MAP_FAILED){data=static_cast<Shared*>(p);ok=true;}
            }
        }
        if(!ok){::close(mutex.fd);mutex.fd=-1;}
        return ok;
    }
    void close(){if(data)munmap(data,sizeof(Shared));if(mutex.fd>=0)::close(mutex.fd);data=nullptr;mutex.fd=-1;}
    Mapping()=default;Mapping(const Mapping&)=delete;~Mapping(){close();}
};
#endif
}
