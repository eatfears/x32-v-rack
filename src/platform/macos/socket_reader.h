#pragma once
#include "platform/sockets.h"
#include <CoreFoundation/CoreFoundation.h>
#include <functional>
#include <stdexcept>
#include <utility>

// Deliver socket readiness on the owning run loop, alongside other model edits.
class SocketReader {
public:
    SocketReader() = default;
    SocketReader(const SocketReader&) = delete;
    SocketReader& operator=(const SocketReader&) = delete;
    ~SocketReader() { reset(); }

    void reset() {
        if (source) {
            CFRunLoopRemoveSource(loop, source, kCFRunLoopCommonModes);
            CFRelease(source);
            source = nullptr;
        }
        if (descriptor) {
            CFFileDescriptorInvalidate(descriptor);
            CFRelease(descriptor);
            descriptor = nullptr;
        }
        socket = INVALID_SOCKET;
        ready = {};
    }

    void watch(SOCKET next, std::function<void()> callback) {
        if (next == socket) return;
        reset();
        if (next == INVALID_SOCKET) return;
        CFFileDescriptorContext context{0, this, nullptr, nullptr, nullptr};
        descriptor = CFFileDescriptorCreate(kCFAllocatorDefault, next, false, readable, &context);
        if (descriptor) source = CFFileDescriptorCreateRunLoopSource(kCFAllocatorDefault, descriptor, 0);
        if (!source) {
            reset();
            throw std::runtime_error("Cannot monitor OSC socket readiness");
        }
        socket = next;
        ready = std::move(callback);
        loop = CFRunLoopGetCurrent();
        CFRunLoopAddSource(loop, source, kCFRunLoopCommonModes);
        CFFileDescriptorEnableCallBacks(descriptor, kCFFileDescriptorReadCallBack);
    }

private:
    SOCKET socket = INVALID_SOCKET;
    CFFileDescriptorRef descriptor = nullptr;
    CFRunLoopSourceRef source = nullptr;
    CFRunLoopRef loop = nullptr;
    std::function<void()> ready;

    static void readable(CFFileDescriptorRef fd, CFOptionFlags, void* context) {
        auto& self = *static_cast<SocketReader*>(context);
        // The callback may replace or remove its own watcher.
        auto callback = self.ready;
        callback();
        if (self.descriptor == fd)
            CFFileDescriptorEnableCallBacks(fd, kCFFileDescriptorReadCallBack);
    }
};
