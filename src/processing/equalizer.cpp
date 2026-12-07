#include "equalizer.h"
#include "math_constants.h"
#include <cmath>
#include <complex>

namespace x32 {
float EqBand::hz() const {
    return 20.f * std::pow(1000.f, frequency / 200.f);
}
float EqBand::q() const {
    return 10.f * std::pow(0.03f, width / 71.f);
}
namespace {
constexpr double butterworthQ = math::sqrt2<double> / 2;
PeakingFilter normalized(double b0, double b1, double b2, double a0, double a1, double a2) {
    PeakingFilter f;
    f.b0 = b0/a0; f.b1 = b1/a0; f.b2 = b2/a0;
    f.a1 = a1/a0; f.a2 = a2/a0;
    return f;
}
PeakingFilter cut(double hz, unsigned rate, bool highPass, double q, bool firstOrder = false, double scale = 1) {
    double k = std::tan(math::pi<double> * hz / rate) * (highPass ? 1/scale : scale);
    if (firstOrder) {
        double b = highPass ? 1 : k;
        return normalized(b, highPass ? -b : b, 0, 1+k, k-1, 0);
    }
    double b = highPass ? 1 : k*k;
    return normalized(b, highPass ? -2*b : 2*b, b, 1+k/q+k*k, 2*(k*k-1), 1-k/q+k*k);
}
}
int filterStages(int type) { return type >= 10 ? 2 : 1; }
bool bandAvailable(const std::array<EqBand,6>& bands, int index) {
    return !(index == 1 && bands[0].type >= 6) && !(index == 4 && bands[5].type >= 6);
}
PeakingFilter::PeakingFilter(const EqBand &band, bool highBand, int stage, unsigned rate) {
    double hz = band.hz(), q = band.q();
    if (band.type >= 6) {
        // Crossover sections. The outer bands provide high-pass and low-pass filters.
        double scale = 1;
        switch (band.type) {
        case 6: *this = cut(hz, rate, !highBand, 1, true); return;
        case 7: q = butterworthQ; break;
        case 8: q = 0.57735027; scale = 1.27201965; break;
        case 9: q = 0.5; break;
        case 10: *this = cut(hz, rate, !highBand, 1, stage == 0); return;
        case 11: q = stage ? 1.30656296 : 0.54119610; break;
        case 12:
            scale = stage ? 1.6033575 : 1.4301716;
            q = stage ? 0.805538 : 0.521935; break;
        case 13: q = butterworthQ; break;
        }
        *this = cut(hz, rate, !highBand, q, false, scale);
        return;
    }
    if (band.type == 0 || band.type == 5) {
        *this = cut(hz, rate, band.type == 0, butterworthQ);
        return;
    }
    if (!band.gain) return;
    double angle = math::tau<double> * hz / rate, a = std::pow(10., band.gain / 160.);
    double c = std::cos(angle), sn = std::sin(angle);
    if (band.type == 1 || band.type == 4) {
        double sign = band.type == 4 ? 1 : -1;
        double beta = std::sqrt(2*a)*sn, sum = a+1, diff = a-1;
        *this = normalized(a*(sum+sign*diff*c+beta), -2*a*(sign*diff+sum*c),
                           a*(sum+sign*diff*c-beta), sum-sign*diff*c+beta,
                           2*(sign*diff-sum*c), sum-sign*diff*c-beta);
        return;
    }
    // VEQ models the proportional Q of a vintage EQ.
    if (band.type == 3) q *= std::pow(2., std::abs(band.gain)/60.);
    double alpha = sn/(2*q);
    *this = normalized(1+alpha*a, -2*c, 1-alpha*a, 1+alpha/a, -2*c, 1-alpha/a);
}
PeakingFilter PeakingFilter::lowCut(double hz, unsigned rate) { return cut(hz, rate,true,butterworthQ); }
PeakingFilter PeakingFilter::key(int type, int frequency, unsigned rate) {
    double hz = EqBand{frequency}.hz();
    if (type < 4) return cut(hz, rate, type < 2, butterworthQ, type % 2 == 0);
    constexpr double q[] = {1, 2, 3, 5, 10};
    double angle = math::tau<double>*hz/rate, alpha = std::sin(angle)/(2*q[type-4]);
    return normalized(alpha, 0, -alpha, 1+alpha, -2*std::cos(angle), 1-alpha);
}
float PeakingFilter::sample(float in, FilterState& s) const {
    double out = b0*in + s.z1;
    s.z1 = b1*in - a1*out + s.z2;
    s.z2 = b2*in - a2*out;
    return float(out);
}
double PeakingFilter::responseDb(double hz, unsigned rate) const {
    auto z = std::polar(1., -math::tau<double> * hz / rate);
    return 20 * std::log10(std::abs((b0 + b1 * z + b2 * z * z) / (1. + a1 * z + a2 * z * z)));
}
} // namespace x32
