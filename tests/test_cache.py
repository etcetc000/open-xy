"""cache.hpp: prefetch changes no value, is allowed in machine source, and is one PREFETCH on the device."""
import os
import re
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling.contributors import validate_source_boundary
from tooling.native import CXX_FLAGS
from tooling.pipeline import TOOLCHAIN_HOME
from test_sample_services import HOST_CXX

ROOT = Path(__file__).resolve().parents[1]
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}

# A machine-style loop that asks for the next line of a buffer while summing the current one.
SOURCE = '''#include "opxy/cache.hpp"
opxy::i32 sum(const opxy::i32* words, opxy::u32 count) {
    opxy::i32 total = 0;
    for (opxy::u32 n = 0; n < count; ++n) {
        if (n % 8 == 0) opxy::cache::prefetch(words + n + 8);
        total += words[n];
    }
    return total;
}
'''


def blackfin_compiler():
    """The pinned Blackfin g++ (OPXY_TEST_BFIN_CXX, or the fetched toolchain), or None."""
    path = os.environ.get('OPXY_TEST_BFIN_CXX') or str(ROOT / TOOLCHAIN_HOME / 'bin' /
                                                       ('bfin-elf-g++' + ('.exe' if os.name == 'nt' else '')))
    return path if Path(path).is_file() else None


class Prefetch(unittest.TestCase):
    def test_machine_source_may_call_it(self):
        validate_source_boundary(SOURCE)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_host_result_is_unchanged(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'test.cpp').write_text(SOURCE + '''
int main() {
    opxy::i32 words[72];
    opxy::i32 expected = 0;
    for (int n = 0; n < 64; ++n) { words[n] = n * 7 - 100; expected += words[n]; }
    return sum(words, 64) == expected && opxy::cache::line_bytes == 8 * sizeof(opxy::i32) ? 0 : 1;
}
''')
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            built = subprocess.run([HOST_CXX, '-std=c++11', '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                                    str(folder / 'test.cpp'), '-o', str(binary)],
                                   capture_output=True, text=True, timeout=120, **HIDDEN)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            self.assertEqual(subprocess.run([str(binary)], timeout=30, **HIDDEN).returncode, 0)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler (sdk.py toolchain fetch, or set OPXY_TEST_BFIN_CXX)')
    def test_device_build_emits_one_prefetch(self):
        with tempfile.TemporaryDirectory() as directory:
            source, assembly = Path(directory) / 'sum.cpp', Path(directory) / 'sum.s'
            source.write_text(SOURCE)
            built = subprocess.run([blackfin_compiler(), *CXX_FLAGS, '-I' + str(ROOT / 'sdk/include'), '-S',
                                    str(source), '-o', str(assembly)], capture_output=True, text=True, timeout=120, **HIDDEN)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            self.assertEqual(len(re.findall(r'PREFETCH\[P\d\]', assembly.read_text())), 1)


if __name__ == '__main__':
    unittest.main()
