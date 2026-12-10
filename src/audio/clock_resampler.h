#pragma once
#include "audio/sinc_kernel.h"

namespace xusb {
// Near-unity clock conversion for the X-USB transport.
class ClockResampler {
public:
    static constexpr int radius = x32::SincKernelTable::radius, taps = x32::SincKernelTable::taps;
    using Kernel = x32::SincKernelTable::Kernel;
    ClockResampler() { (void)x32::SincKernelTable::fullBandwidth(); }
    static Kernel kernel(double fraction) {
        return x32::SincKernelTable::fullBandwidth().kernel(fraction);
    }
};
}
