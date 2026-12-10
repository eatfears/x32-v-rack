#pragma once
#include "platform/native.h"
#include <algorithm>

namespace rackart {
enum class TimeField { hour, minute, day, month, year, count };

// Treat local calendar time as FILETIME without applying the time zone twice.
inline LONGLONG calendarTicks(const SYSTEMTIME& time) {
    FILETIME file{};
    SystemTimeToFileTime(&time, &file);
    return (LONGLONG(file.dwHighDateTime) << 32) | file.dwLowDateTime;
}
inline constexpr LONGLONG ticksPerMinute = 600000000;
inline SYSTEMTIME shiftedTime(const SYSTEMTIME& local, int minutes, int seconds = 0) {
    const auto ticks = calendarTicks(local) + minutes * ticksPerMinute + seconds * (ticksPerMinute / 60);
    FILETIME file{DWORD(ticks), DWORD(ULONGLONG(ticks) >> 32)};
    SYSTEMTIME result{};
    return FileTimeToSystemTime(&file, &result) ? result : local;
}
inline int editedTimeOffset(const SYSTEMTIME& local, int offset, TimeField field, int steps) {
    auto time = shiftedTime(local, offset);
    auto change = [&](WORD& value, int low, int high) {
        value = WORD(std::clamp<LONGLONG>(LONGLONG(value) + steps, low, high));
    };
    if (field == TimeField::hour) change(time.wHour, 0, 23);
    if (field == TimeField::minute) change(time.wMinute, 0, 59);
    if (field == TimeField::month) change(time.wMonth, 1, 12);
    if (field == TimeField::year) change(time.wYear, 2000, 2099);
    constexpr int monthDays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    bool leap = time.wYear % 4 == 0 && (time.wYear % 100 != 0 || time.wYear % 400 == 0);
    int lastDay = monthDays[time.wMonth-1] + (time.wMonth == 2 && leap);
    if (field == TimeField::day) change(time.wDay, 1, lastDay);
    else time.wDay = WORD(std::min<int>(time.wDay, lastDay));
    return int((calendarTicks(time) - calendarTicks(local)) / ticksPerMinute);
}
}
