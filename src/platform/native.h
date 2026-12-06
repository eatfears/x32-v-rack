#pragma once
#ifdef _WIN32
#include <windows.h>
#else
#include <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <fcntl.h>
#include <filesystem>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

using BYTE = unsigned char;
using WORD = uint16_t;
using DWORD = uint32_t;
using UINT = unsigned;
using INT = int;
using LONG = int;
using LONGLONG = int64_t;
using ULONGLONG = uint64_t;
using HANDLE = FILE *;
using HDC = CGContextRef;
struct NativeSurface {
    int width = 0, height = 0;
    int dpi = 96;
};
using HWND = NativeSurface *;
struct POINT {
    LONG x, y;
};
struct RECT {
    LONG left, top, right, bottom;
};
struct PAINTSTRUCT {};
struct SYSTEMTIME {
    WORD wYear{}, wMonth{}, wDayOfWeek{}, wDay{}, wHour{}, wMinute{}, wSecond{}, wMilliseconds{};
};
struct FILETIME {
    DWORD dwLowDateTime, dwHighDateTime;
};
struct LARGE_INTEGER {
    LONGLONG QuadPart{};
};
struct OVERLAPPED {};
constexpr HANDLE INVALID_HANDLE_VALUE = nullptr;
constexpr DWORD GENERIC_READ = 1, GENERIC_WRITE = 2, FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2,
                CREATE_NEW = 1, OPEN_ALWAYS = 2, FILE_ATTRIBUTE_NORMAL = 0, FILE_ATTRIBUTE_HIDDEN = 2,
                FILE_ATTRIBUTE_REPARSE_POINT = 4, FILE_BEGIN = 0, ERROR_FILE_EXISTS = EEXIST,
                LOCKFILE_EXCLUSIVE_LOCK = 1, MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_WRITE_THROUGH = 2,
                INVALID_FILE_ATTRIBUTES = ~0u;
constexpr int MAX_PATH = 4096, CP_UTF8 = 65001;
inline ULONGLONG GetTickCount64() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
inline DWORD GetCurrentProcessId() { return getpid(); }
inline int GetDpiForWindow(HWND window) { return window->dpi; }
inline int MulDiv(int a, int b, int c) { return a * b / c; }
inline void GetClientRect(HWND w, RECT *r) { *r = {0, 0, w->width, w->height}; }
inline HDC BeginPaint(HWND, PAINTSTRUCT *) { return nullptr; }
inline void EndPaint(HWND, PAINTSTRUCT *) {}
inline bool PtInRect(const RECT *r, POINT p) {
    return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom;
}
inline DWORD GetLastError() { return errno; }
inline HANDLE CreateFileW(const char *path, DWORD access, DWORD, void *, DWORD mode, DWORD, void *) {
    int flags = (access & GENERIC_READ) ? O_RDWR : O_WRONLY;
    flags |= O_CREAT | (mode == CREATE_NEW ? O_EXCL : 0);
    int fd = open(path, flags, 0600);
    if (fd < 0)
        return nullptr;
    auto file = fdopen(fd, (access & GENERIC_READ) ? "r+b" : "wb");
    if (!file)
        close(fd);
    return file;
}
inline bool CloseHandle(HANDLE f) { return fclose(f) == 0; }
inline bool DeleteFileW(const char *p) { return unlink(p) == 0; }
inline bool WriteFile(HANDLE f, const void *p, DWORD n, DWORD *written, void *) {
    *written = DWORD(fwrite(p, 1, n, f));
    return *written == n;
}
inline bool SetFilePointerEx(HANDLE f, LARGE_INTEGER n, void *, int) {
    return fseeko(f, n.QuadPart, SEEK_SET) == 0;
}
inline bool SetEndOfFile(HANDLE f) { return fflush(f) == 0 && ftruncate(fileno(f), ftello(f)) == 0; }
inline bool FlushFileBuffers(HANDLE f) { return fflush(f) == 0 && fsync(fileno(f)) == 0; }
inline bool LockFileEx(HANDLE f, DWORD, DWORD, DWORD, DWORD, OVERLAPPED *) {
    return flock(fileno(f), LOCK_EX) == 0;
}
inline bool MoveFileExW(const char *from, const char *to, DWORD) {
    int fd = open(from, O_RDONLY);
    if (fd < 0)
        return false;
    bool ok = fsync(fd) == 0;
    close(fd);
    if (!ok || rename(from, to) != 0)
        return false;
    auto parent = std::filesystem::path(to).parent_path();
    fd = open(parent.empty() ? "." : parent.c_str(), O_RDONLY);
    if (fd < 0)
        return false;
    ok = fsync(fd) == 0;
    close(fd);
    return ok;
}
inline DWORD GetFileAttributesW(const char *p) {
    struct stat s{};
    if (lstat(p, &s))
        return INVALID_FILE_ATTRIBUTES;
    auto n = std::filesystem::path(p).filename().string();
    return (n[0] == '.' ? FILE_ATTRIBUTE_HIDDEN : 0) |
           (S_ISLNK(s.st_mode) ? FILE_ATTRIBUTE_REPARSE_POINT : 0);
}
inline void GetLocalTime(SYSTEMTIME *s) {
    auto now = time(nullptr);
    tm t{};
    localtime_r(&now, &t);
    *s = {WORD(t.tm_year + 1900), WORD(t.tm_mon + 1), WORD(t.tm_wday), WORD(t.tm_mday),
          WORD(t.tm_hour),        WORD(t.tm_min),     WORD(t.tm_sec),  0};
}
inline bool SystemTimeToFileTime(const SYSTEMTIME *s, FILETIME *f) {
    tm t{};
    t.tm_year = s->wYear - 1900;
    t.tm_mon = s->wMonth - 1;
    t.tm_mday = s->wDay;
    t.tm_hour = s->wHour;
    t.tm_min = s->wMinute;
    t.tm_sec = s->wSecond;
    auto n = (uint64_t(timegm(&t)) + 11644473600ull) * 10000000ull;
    *f = {DWORD(n), DWORD(n >> 32)};
    return true;
}
inline bool FileTimeToSystemTime(const FILETIME *f, SYSTEMTIME *s) {
    time_t n = ((uint64_t(f->dwHighDateTime) << 32) | f->dwLowDateTime) / 10000000ull - 11644473600ull;
    tm t{};
    gmtime_r(&n, &t);
    *s = {WORD(t.tm_year + 1900), WORD(t.tm_mon + 1), WORD(t.tm_wday), WORD(t.tm_mday),
          WORD(t.tm_hour),        WORD(t.tm_min),     WORD(t.tm_sec),  0};
    return true;
}
template <size_t N, class... Args> int swprintf_s(wchar_t (&b)[N], const wchar_t *f, Args... a) {
    return swprintf(b, N, f, a...);
}
inline int _wcsicmp(const wchar_t *a, const wchar_t *b) { return wcscasecmp(a, b); }
inline int _wcsicmp(const char *a, const wchar_t *b) {
    std::wstring w;
    while (*a)
        w += wchar_t(*a++);
    return wcscasecmp(w.c_str(), b);
}
int MultiByteToWideChar(unsigned, DWORD, const char *, int, wchar_t *, int);
DWORD GetEnvironmentVariableW(const wchar_t *, wchar_t *, DWORD);
std::filesystem::path nativeResource(int id);
std::filesystem::path nativeSettingsPath();
using HMODULE = void *;
using HRSRC = int;
inline HMODULE GetModuleHandleW(void *) { return nullptr; }
inline int MAKEINTRESOURCEW(int id) { return id; }
constexpr int RT_RCDATA = 10;
inline HRSRC FindResourceW(HMODULE, int id, int) { return id; }
inline HRSRC LoadResource(HMODULE, HRSRC id) { return id; }
void *LockResource(HRSRC);
DWORD SizeofResource(HMODULE, HRSRC);
#endif
