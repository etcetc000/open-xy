"""Compare SDK fixed-point results to double-precision references on the host."""
from pathlib import Path
import tempfile
import unittest

from test_cpp_modules import HOST, run

REFERENCE = r'''
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <opxy/math/Oscillator.hpp>
#include <opxy/math/Exp.hpp>

int main() {
    using namespace opxy;
    double worst[5] = {};
    const auto update = [&](int slot, double value) {
        if (value > worst[slot]) worst[slot] = value;
    };
    for (u32 i = 0; i < 1048576; ++i) {
        // Cover every table interval, including the last input before each boundary.
        for (u32 phase : {i << 12, (i << 12) + 4095u}) {
            const double reference = std::sin(phase * (std::acos(-1.0) / 2147483648.0));
            update(0, std::abs(math::sinQ31(phase) / 2147483648.0 - reference));
            update(1, std::abs(math::sinQ15(phase) - reference * 32768));
            update(2, std::abs(math::sinParabolicQ31(phase) / 2147483648.0 - reference));
            update(3, std::abs(math::sinParabolicQ15(phase) / 32768.0 - reference));
        }
    }
    u32 previous = 0;
    for (i32 exponent = -1048576; exponent < 1048576; ++exponent) {
        const double reference = std::exp2(exponent / 65536.0) * 65536;
        const u32 estimate = math::exp2Q16(exponent);
        if (estimate < previous) return 2;
        previous = estimate;
        update(4, (std::abs(estimate - reference) - 1.0) / reference);
    }
    for (double x : worst) std::printf("%.12g\n", x);
}
'''


class Accuracy(unittest.TestCase):
    def test_fixed_point(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / 'numeric.exe'
            build = run(*HOST, '-O2', '-x', 'c++', '-', '-o', binary, source=REFERENCE)
            self.assertEqual(build.returncode, 0, build.stderr)
            result = run(binary)
            self.assertEqual(result.returncode, 0, result.stderr)
            errors = list(map(float, result.stdout.split()))
            bounds = [4.71e-6, 1.16, 0.057, 0.057, 0.93e-6]
            self.assertEqual(len(errors), len(bounds))
            for error, limit in zip(errors, bounds):
                self.assertLess(error, limit)
