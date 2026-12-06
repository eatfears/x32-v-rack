#pragma once
#include "platform/native.h"
#include "xusb_transport.h"
#include <new>
#include <string>
#include <system_error>
#ifndef _WIN32
#include <sys/mman.h>
#include <signal.h>
#include <mutex>
#endif

namespace xusb {
static_assert(wireVersion == 4, "Update all shared object names when changing the X-USB wire version.");
inline bool processAlive(std::uint32_t pid) {
    if (!pid) return false;
#ifdef _WIN32
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process) return GetLastError() == ERROR_ACCESS_DENIED;
    const bool alive = WaitForSingleObject(process, 0) != WAIT_OBJECT_0;
    CloseHandle(process);
    return alive;
#else
    return kill(pid, 0) == 0 || errno == EPERM;
#endif
}
// Both processes run in the same interactive Windows session.
inline constexpr wchar_t mappingName[] = L"Local\\X32Rack.XUSB.Audio.v4";
inline constexpr wchar_t guardName[] = L"Local\\X32Rack.XUSB.Lock.v4";
inline constexpr wchar_t clientName[] = L"Local\\X32Rack.XUSB.Client.v4";
inline constexpr wchar_t ownerName[] = L"Local\\X32Rack.XUSB.Console.v4";
#ifdef _WIN32
struct Lock {
    HANDLE mutex;
    bool held;
    explicit Lock(HANDLE handle, bool tryOnly = false) : mutex(handle), held(false) {
        DWORD status = WaitForSingleObject(handle, tryOnly ? 0 : INFINITE);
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
        if (!mutex) return false;
        {
            Lock guard(mutex);
            if (guard.held) {
                file = server ? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), mappingName)
                              : OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, mappingName);
                const bool fresh = server && file && GetLastError() != ERROR_ALREADY_EXISTS;
                if (file) data = static_cast<Shared*>(MapViewOfFile(file, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
                if (data && fresh) new (data) Shared{};
            }
        }
        if (!data) close();
        return data != nullptr;
    }
    void close() {
        if (data) UnmapViewOfFile(data);
        if (file) CloseHandle(file);
        if (mutex) CloseHandle(mutex);
        data = nullptr; file = mutex = nullptr;
    }
    void startStream(bool online, unsigned frames = 0) {
        data->recoverUsers(processAlive);
        if (online) data->hostPid = GetCurrentProcessId();
        data->startStream(online, frames, processAlive, GetCurrentProcessId());
    }
    void stopStream() { data->stopStream(processAlive, GetCurrentProcessId()); }
    Mapping() = default;
    Mapping(const Mapping&) = delete;
    ~Mapping() { close(); }
};
#else
// A system-wide virtual device is shared by the console and coreaudiod.
inline constexpr char sharedName[] = "/private/tmp/X32Rack.XUSB.Audio.v4";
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
    std::string lastError;
    bool open(bool server) {
        if (data) return true;
        lastError.clear();
        auto overridePath = std::getenv("X32_XUSB_BUS_PATH");
        const char* path = overridePath ? overridePath : sharedName;
        auto fail = [&](const char* operation) {
            lastError = std::string(operation) + " " + path + ": " +
                std::error_code(errno, std::generic_category()).message();
        };
        mutex.fd = ::open(path, O_RDWR | O_NOFOLLOW | (server ? O_CREAT : 0), 0666);
        if (mutex.fd < 0) { fail("Could not open"); return false; }
        {
            Lock guard(mutex);
            struct stat info{};
            if (!guard.held) fail("Could not lock");
            else if (fstat(mutex.fd, &info)) fail("Could not inspect");
            else if (!S_ISREG(info.st_mode) || info.st_nlink != 1)
                lastError = "X-USB shared memory must be a regular file with one link.";
            else if (info.st_size != sizeof(Shared) && !(server && info.st_size == 0))
                lastError = "Incompatible X-USB shared memory: found " + std::to_string(info.st_size) +
                    " bytes, expected " + std::to_string(sizeof(Shared)) +
                    ". Update both the application and USB driver, then restart CoreAudio.";
            else if (info.st_size == 0 && ftruncate(mutex.fd, sizeof(Shared))) fail("Could not size");
            else {
                if (server) fchmod(mutex.fd, 0666);
                auto memory = mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, mutex.fd, 0);
                if (memory == MAP_FAILED) fail("Could not map");
                else {
                    data = static_cast<Shared*>(memory);
                    if (info.st_size == 0) new (data) Shared{};
                }
            }
        }
        if (!data) { ::close(mutex.fd); mutex.fd = -1; }
        return data != nullptr;
    }
    void close(){if(data)munmap(data,sizeof(Shared));if(mutex.fd>=0)::close(mutex.fd);data=nullptr;mutex.fd=-1;}
    void startStream(bool online, unsigned frames = 0) {
        data->recoverUsers(processAlive);
        if (online) data->hostPid = getpid();
        data->startStream(online, frames, processAlive, getpid());
    }
    void stopStream() { data->stopStream(processAlive, getpid()); }
    Mapping()=default;Mapping(const Mapping&)=delete;~Mapping(){close();}
};
#endif
}
