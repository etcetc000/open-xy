"""Bend mode (bend_latch.cpp): the Shift double tap, the take of -/+ while the latch is
set, and what the bend tells stock, against stock doubles on the host. Its place in a
build, its two router calls and the build capability are checked in test_extensions.py."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from test_sample_services import HOST_CXX

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'


class BendLatch(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_latch_the_take_and_the_bend(self):
        """The unit against stock doubles (tests/fixtures/bend_latch_service.cpp)."""
        with tempfile.TemporaryDirectory(prefix='bend-latch-') as folder:
            folder = Path(folder)
            # Stock's addresses reach the fixture's host doubles, as test_idle_cut maps them.
            stock = (PLATFORM / 'stock.hpp').read_text(encoding='utf-8')
            stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                  'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            stock = stock.replace('reinterpret_cast<T*>(address)',
                                  'reinterpret_cast<T*>(host_stock_address(address))')
            # word() reads the screen by plain address, so it maps through the same hook.
            stock = stock.replace('reinterpret_cast<const volatile u32*>(address)',
                                  'reinterpret_cast<const volatile u32*>(host_stock_address(address))')
            (folder / 'stock.hpp').write_text(stock)
            # The unit is built from this folder, so it takes the mapped stock.hpp beside it.
            (folder / 'bend_latch.cpp').write_text((PLATFORM / 'bend_latch.cpp').read_text(encoding='utf-8'))
            binary = folder / ('bend_latch.exe' if os.name == 'nt' else 'bend_latch')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, '-std=c++11', '-Wall', '-Werror', '-I' + str(folder),
                       '-I' + str(PLATFORM), '-I' + str(ROOT / 'sdk/include'),
                       str(ROOT / 'tests/fixtures/bend_latch_service.cpp'), str(folder / 'bend_latch.cpp'),
                       '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')


if __name__ == '__main__':
    unittest.main()
