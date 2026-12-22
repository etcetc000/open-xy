// The maths functions of opxy/rom_float.hpp (sdk/include) for the browser
// preview of a machine declaring "romFloat": 1 (SDK 1.34, docs/api.md#rom-float). On the device
// the chip's boot ROM computes them, and host builds use the host's own; results can differ
// between the three (docs/api.md#rom-float). Here each is computed in double precision and
// rounded once: sqrtf is exact (correctly rounded, without the compiler's builtin), sinf, logf
// and log10f within one unit in the last place. No library is linked: wasm has the float and
// double operations themselves.
#include <stdint.h>

namespace {

uint32_t bits(float x) { uint32_t u; __builtin_memcpy(&u, &x, 4); return u; }
float from_bits(uint32_t u) { float x; __builtin_memcpy(&x, &u, 4); return x; }
uint64_t bits(double x) { uint64_t u; __builtin_memcpy(&u, &x, 8); return u; }
double from_bits(uint64_t u) { double x; __builtin_memcpy(&x, &u, 8); return x; }

const float quiet_nan = __builtin_nanf("");
const double ln2 = 0.69314718055994530942, ln10 = 2.30258509299404568402;

// ln(x) for a finite x > 0, as a double accurate to a few units in its last place.
double log_positive(double x) {
    uint64_t u = bits(x);
    int exponent = int(u >> 52) - 1023;
    double m = from_bits(uint64_t((u & 0x000fffffffffffffull) | 0x3ff0000000000000ull));  // [1, 2)
    if (m > 1.4142135623730951) {
        m *= 0.5;
        ++exponent;
    }
    const double s = (m - 1.0) / (m + 1.0), s2 = s * s;  // |s| < 0.172
    // ln(m) = 2 atanh(s) = 2 (s + s^3/3 + s^5/5 + ...); s^23 is below 2^-58 of the sum.
    double series = 1.0 / 21.0;
    for (int k = 19; k >= 1; k -= 2)
        series = 1.0 / k + s2 * series;
    return exponent * ln2 + 2.0 * s * series;
}

// sin and cos of |r| <= pi/4 by their Taylor series, to below 2^-60.
double sin_small(double r) {
    const double r2 = r * r;
    double p = 1.0 / 355687428096000.0;  // 1/17!
    const double inverse[] = {-1.0 / 1307674368000.0, 1.0 / 6227020800.0, -1.0 / 39916800.0,
                              1.0 / 362880.0, -1.0 / 5040.0, 1.0 / 120.0, -1.0 / 6.0};
    for (double c : inverse)
        p = c + r2 * p;
    return r + r * r2 * p;
}

double cos_small(double r) {
    const double r2 = r * r;
    double p = 1.0 / 20922789888000.0;  // 1/16!
    const double inverse[] = {-1.0 / 87178291200.0, 1.0 / 479001600.0, -1.0 / 3628800.0,
                              1.0 / 40320.0, -1.0 / 720.0, 1.0 / 24.0, -0.5};
    for (double c : inverse)
        p = c + r2 * p;
    return 1.0 + r2 * p;
}

// The bits of 2/pi after the binary point, most significant first.
const uint32_t two_over_pi[] = {0xa2f9836e, 0x4e441529, 0xfc2757d1, 0xf534ddc0,
                                0xdb629599, 0x3c439041, 0xfe5163ab, 0xdebbc561};

// |x| = q pi/2 + r with |r| <= pi/4 (about), for a finite x; returns r and sets the quadrant q.
double reduce(float x, unsigned& quadrant) {
    const double a = x < 0 ? -double(x) : double(x);
    if (a < 33554432.0) {  // 2^25: Cody and Waite, pi/2 in three parts whose products are exact
        const double n = double(int64_t(a * 0.63661977236758134308 + 0.5));
        quadrant = unsigned(int64_t(n)) & 3;
        return ((a - n * 1.570796325802803) - n * 9.920935739593517e-10) - n * 5.721188726109832e-18;
    }
    // Payne and Hanek: |x| = M 2^k with a 24-bit M and k >= 2. Only the bits of 2/pi from
    // bit k-1 on matter modulo 4; M times the next 96 of them, scaled by 2^-94, is x 2/pi mod 4.
    const uint32_t u = bits(x);
    const uint32_t mantissa = (u & 0x007fffffu) | 0x00800000u;
    const int k = int((u >> 23) & 255) - 150, offset = k - 2;  // bit k-1 is bit offset of the table
    const int word = offset / 32, shift = offset % 32;
    uint32_t w[3];
    for (int i = 0; i < 3; ++i)
        w[i] = shift ? (two_over_pi[word + i] << shift) | (two_over_pi[word + i + 1] >> (32 - shift))
                     : two_over_pi[word + i];
    const uint64_t p2 = uint64_t(mantissa) * w[2], p1 = uint64_t(mantissa) * w[1], p0 = uint64_t(mantissa) * w[0];
    const uint32_t l0 = uint32_t(p2);
    uint64_t t = (p2 >> 32) + (p1 & 0xffffffffu);
    const uint32_t l1 = uint32_t(t);
    t = (t >> 32) + (p1 >> 32) + (p0 & 0xffffffffu);
    const uint32_t l2 = uint32_t(t);
    quadrant = l2 >> 30;
    // The fraction: bits 93..46 and 45..0 of the product.
    int64_t high = (int64_t(l2 & 0x3fffffffu) << 18) | (l1 >> 14);
    const uint64_t low = (uint64_t(l1 & 0x3fffu) << 32) | l0;
    if (high >= (int64_t(1) << 47)) {  // fraction >= 1/2: the next quadrant, less a negative part
        high -= int64_t(1) << 48;
        ++quadrant;
    }
    const double fraction = double(high) * 3.552713678800501e-15 + double(low) * 5.048709793414476e-29;  // 2^-48, 2^-94
    quadrant &= 3;
    return fraction * 1.57079632679489661923;
}

}  // namespace

extern "C" {

// Exact: an integer square root of the significand, its remainder kept as a sticky bit, rounded
// once by the conversion to float. Written without __builtin_sqrtf, which a compiler that
// treats maths functions as setting errno would turn back into a call of this function.
float sqrtf(float x) {
    const uint32_t u = bits(x);
    if ((u & 0x7fffffffu) == 0 || u == 0x7f800000u || (u & 0x7fffffffu) > 0x7f800000u)
        return x;  // +-0, +infinity, NaN
    if (u & 0x80000000u)
        return quiet_nan;
    // x = m 2^e with m in [2^23, 2^25) and e even (a subnormal's m normalised first).
    int e = int(u >> 23) - 150;
    uint64_t m = (u & 0x007fffffu) | (u >> 23 ? 0x00800000u : 0u);
    if (!(u >> 23))
        for (e = -149; m < 0x00800000u; --e) m <<= 1;
    if (e & 1) {
        m <<= 1;
        --e;
    }
    m <<= 38;  // in [2^61, 2^63): the root has 31 or 32 bits, 7 or more beyond a float's 24
    e -= 38;
    uint64_t root = 0, rest = m;
    for (uint64_t bit = uint64_t(1) << 62; bit; bit >>= 2) {
        if (rest >= root + bit) {
            rest -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }
    // sqrt(x) = (root + f) 2^(e / 2), 0 <= f < 1 nonzero exactly when rest is; root has at most
    // 32 bits, so (2 root + sticky) is exact in a double, and one conversion rounds it.
    const double t = double((root << 1) | (rest != 0));
    const double scale = from_bits(uint64_t(1023 + e / 2 - 1) << 52);
    return float(t * scale);
}

float sinf(float x) {
    const uint32_t u = bits(x);
    if ((u & 0x7f800000u) == 0x7f800000u)
        return quiet_nan;  // sin of infinity or NaN
    if ((u & 0x7fffffffu) < 0x39800000u)
        return x;  // |x| < 2^-12: sin x rounds to x
    unsigned quadrant = 0;
    const double r = reduce(x, quadrant);
    const double s = quadrant & 1 ? cos_small(r) : sin_small(r);
    const double value = quadrant & 2 ? -s : s;
    return float(x < 0 ? -value : value);
}

float logf(float x) {
    const uint32_t u = bits(x);
    if ((u & 0x7fffffffu) > 0x7f800000u || (u & 0x80000000u && u != 0x80000000u))
        return quiet_nan;
    if ((u & 0x7fffffffu) == 0)
        return from_bits(uint32_t(0xff800000u));
    if (u == 0x7f800000u)
        return x;
    return float(log_positive(x));
}

float log10f(float x) {
    const uint32_t u = bits(x);
    if ((u & 0x7fffffffu) > 0x7f800000u || (u & 0x80000000u && u != 0x80000000u))
        return quiet_nan;
    if ((u & 0x7fffffffu) == 0)
        return from_bits(uint32_t(0xff800000u));
    if (u == 0x7f800000u)
        return x;
    return float(log_positive(x) / ln10);
}

}
