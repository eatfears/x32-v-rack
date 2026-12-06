#pragma once
#include <chrono>
#include <thread>
#ifdef __APPLE__
#include <pthread.h>
#elif defined(_WIN32)
#include "native.h"
#include <avrt.h>
#include <mmsystem.h>
#endif

class AudioThreadClock {
public:
    AudioThreadClock() {
#ifdef __APPLE__
        pthread_setname_np("X32 Audio");
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#elif defined(_WIN32)
        DWORD taskIndex = 0;
        task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        if (!task) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_MODIFY_STATE | SYNCHRONIZE);
        timeBeginPeriod(1);
#endif
    }
    AudioThreadClock(const AudioThreadClock&) = delete;
    ~AudioThreadClock() {
#ifdef _WIN32
        timeEndPeriod(1);
        if (timer) CloseHandle(timer);
        if (task) AvRevertMmThreadCharacteristics(task);
#endif
    }
    void waitUntil(std::chrono::steady_clock::time_point deadline) {
#ifdef _WIN32
        using Tick = std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>;
        const auto ticks = std::chrono::ceil<Tick>(deadline - std::chrono::steady_clock::now()).count();
        if (ticks <= 0) return;
        LARGE_INTEGER due{};
        due.QuadPart = -ticks;
        if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) &&
            WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0) return;
#endif
        std::this_thread::sleep_until(deadline);
    }
private:
#ifdef _WIN32
    HANDLE task{}, timer{};
#endif
};
