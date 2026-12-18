"""Check C++ projections against independent Python integer and physical references."""
import math
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling import parameter_math as pm
from tooling.language import PORTABLE_STD
from tooling.pipeline import NO_WINDOW, ROOT

CASES = [
    (dict(kind='linear', minimum=-1e9, maximum=1e9), 1),
    (dict(kind='anchors', values=[0, 3.5, 11, 30, 70]), 100),
    (dict(kind='power', maximum=100, exponent=2.5), 1000),
    (dict(kind='exponential', minimum=20, maximum=20000), 100),
]


class ParameterMath(unittest.TestCase):
    def test_integer_tables(self):
        self.assertEqual(pm.integer_table(CASES[1][0], 100), (0, 350, 1100, 3000, 7000))
        self.assertEqual(pm.integer_table(dict(kind='linear', minimum=-0.5, maximum=0.5)), (-1, 1))
        self.assertEqual(pm.integer_table(dict(kind='power', maximum=0, exponent=2)), (0, 0))
        self.assertEqual(pm.integer_table(dict(kind='exponential', minimum=1, maximum=1)), (1, 1))
        for mapping, scale in [(CASES[0][0], 3), (CASES[1][0], 0),
                               (dict(kind='power', maximum=1, exponent=0.01), 1),
                               (dict(kind='anchors', values=[1, 3, 2]), 1)]:
            with self.subTest(mapping=mapping), self.assertRaises(ValueError):
                pm.integer_table(mapping, scale)

    def test_projection_and_curve_error(self):
        for mapping, scale in CASES:
            table = pm.integer_table(mapping, scale)
            self.assertLessEqual(len(table) * 4, 1024)
            self.assertEqual(pm.interpolate(-1, table), table[0])
            self.assertEqual(pm.interpolate(pm.MAX_WORD, table), table[-1])
            last = table[0]
            for i in range(4097):
                word = i * pm.MAX_WORD // 4096
                x = word / pm.MAX_WORD
                y = pm.interpolate(word, table)
                self.assertGreaterEqual(y, last)
                last = y
                if mapping['kind'] == 'power':
                    exact = 100 * x ** 2.5
                elif mapping['kind'] == 'exponential':
                    exact = 20 * math.pow(1000, x)
                elif mapping['kind'] == 'linear':
                    exact = 2e9 * x - 1e9
                else:
                    j = min(3, int(x * 4))
                    a, b = mapping['values'][j:j + 2]
                    exact = a + (b - a) * (x * 4 - j)
                tolerance = (table[-1] - table[0]) / 256 if len(table) == 256 else 0
                self.assertLessEqual(abs(y - exact * scale), 1 + tolerance)

    def test_cpp_matches_python(self):
        tables = [pm.integer_table(*case) for case in CASES]
        words = [-1, 0, 1, pm.MAX_WORD - 1, pm.MAX_WORD]
        for n in (3, 8, 255, 256):
            for i in range(1, n):
                threshold = ((32768 * i + n - 1) // n) << 16
                words.extend([threshold - 1, threshold])
        words.extend(i * pm.MAX_WORD // 1024 for i in range(1025))
        source = ['#include <opxy/parameters/NormalizedValue.hpp>', '#include <stdio.h>',
                  'using opxy::parameters::NormalizedValue;',
                  'static_assert(NormalizedValue{0x7fffffff}.toUnit<float>() == 1.0f);',
                  'static_assert(NormalizedValue{-1}.toUnit<double>() == 0.0);',
                  'int main() {']
        for i, table in enumerate(tables):
            source.append('const opxy::i32 t%d[] = {%s};' % (i, ','.join(map(str, table))))
        source.extend(['for (int word; scanf("%d", &word) == 1;) {',
                       'const NormalizedValue v{word};',
                       'printf("%u %u %u %u %d %d %d %d\\n", v.toChoice(3), v.toChoice(8), '
                       'v.toChoice(255), v.toChoice(256), v.fromTable(t0), v.fromTable(t1), '
                       'v.fromTable(t2), v.fromTable(t3));', '}}'])
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / ('map.exe' if os.name == 'nt' else 'map')
            cxx = os.environ.get('OPXY_TEST_HOST_CXX') or os.environ.get('CXX') or 'c++'
            subprocess.run([cxx, PORTABLE_STD, '-I', str(ROOT / 'sdk/include'), '-x', 'c++', '-', '-o', str(binary)],
                           input='\n'.join(source), text=True, check=True, timeout=120, creationflags=NO_WINDOW)
            output = subprocess.run([str(binary)], input='\n'.join(map(str, words)), capture_output=True, text=True,
                                    timeout=30, check=True, creationflags=NO_WINDOW)
        lines = output.stdout.splitlines()
        self.assertEqual(len(lines), len(words))
        for word, line in zip(words, lines):
            expected = [pm.choice(word, n) for n in (3, 8, 255, 256)] + [pm.interpolate(word, t) for t in tables]
            self.assertEqual(list(map(int, line.split())), expected, word)
