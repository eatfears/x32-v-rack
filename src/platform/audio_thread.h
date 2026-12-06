#pragma once
#ifdef __APPLE__
#include <pthread.h>
#elif defined(_WIN32)
#include "native.h"
#include <mmsystem.h>
#endif

class AudioThreadPriority {
public:
    AudioThreadPriority() {
#ifdef __APPLE__
        pthread_setname_np("X32 Audio");
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#elif defined(_WIN32)
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        timeBeginPeriod(1);
#endif
    }
    ~AudioThreadPriority() {
#ifdef _WIN32
        timeEndPeriod(1);
#endif
    }
};
