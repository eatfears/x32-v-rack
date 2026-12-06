#pragma once
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>

// Disk polling and control-side barriers never run on the audio thread.
class DiskWorker {
public:
    ~DiskWorker() { stop(); }
    void start(std::function<void()> pump) {
        std::lock_guard<std::mutex> guard(mutex);
        stopping = requested = false;
        error = nullptr;
        running = true;
        try {
            thread = std::thread([this, pump = std::move(pump)] {
                try {
                    for (;;) {
                        pump();
                        std::unique_lock<std::mutex> guard(mutex);
                        progress.notify_all();
                        if (wake.wait_for(guard, std::chrono::milliseconds(5), [this] { return stopping || requested; })) {
                            requested = false;
                            if (stopping) {
                                guard.unlock();
                                pump(); // Drain the final producer snapshot before joining.
                                break;
                            }
                        }
                    }
                } catch (...) {
                    std::lock_guard<std::mutex> guard(mutex);
                    error = std::current_exception();
                }
                std::lock_guard<std::mutex> guard(mutex);
                running = false;
                progress.notify_all();
            });
        } catch (...) {
            running = false;
            throw;
        }
    }
    void stop() {
        {
            std::lock_guard<std::mutex> guard(mutex);
            stopping = true;
        }
        wake.notify_one();
        if (thread.joinable()) thread.join();
    }
    void check() const {
        std::lock_guard<std::mutex> guard(mutex);
        if (error) std::rethrow_exception(error);
    }
    template<class Predicate> void waitFor(Predicate ready) {
        std::unique_lock<std::mutex> guard(mutex);
        requested = true;
        wake.notify_one();
        progress.wait(guard, [&] { return ready() || error || !running; });
        if (error) std::rethrow_exception(error);
    }
private:
    mutable std::mutex mutex;
    std::condition_variable wake, progress;
    std::thread thread;
    bool stopping = false, requested = false, running = false;
    std::exception_ptr error;
};
