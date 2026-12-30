"""Full memory's cut for a loaded block keeps stock's allocator whole (SharedPool.cpp sdkPoolLoadedMalloc)."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling import platform_files
from tooling.language import PORTABLE_STD
from test_sample_services import HOST_CXX, ROOT


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class SharedPoolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        folder = Path(folder.name)
        platform = ROOT / 'sdk/platform/opxy-1.2.1'

        def host(name, *changes):
            text = (platform / platform_files.relative(name)).read_text(encoding='utf-8')
            for old, new in changes:
                assert old in text, old
                text = text.replace(old, new)
            (folder / name).write_text(text, encoding='utf-8')
        host('Stock.hpp', ('typedef __UINTPTR_TYPE__ Address;', 'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);'),
             ('reinterpret_cast<T*>(address)', 'reinterpret_cast<T*>(host_stock_address(address))'))
        host('SharedPool.hpp')
        # The heap's record and the pool's end are the fixture's.
        host('SharedPool.cpp', ('/// Memory meter record', 'Heap host_heap;\nunsigned char* host_pool_end;\n/// Memory meter record'),
             ('*reinterpret_cast<Heap*>(kMainHeap)', 'host_heap'), ('kPoolEnd.pointer()', 'host_pool_end'))
        cls.program = folder / ('pool.exe' if os.name == 'nt' else 'pool')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-unused-const-variable',
                        '-fno-strict-aliasing', '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                        str(ROOT / 'tests/fixtures/shared_pool.cpp'), '-o', str(cls.program)], check=True, timeout=120)

    def run_case(self, name):
        run = subprocess.run([str(self.program), name], capture_output=True, text=True, timeout=60)
        return run.returncode, run.stdout

    def test_stock_gets_an_aligned_block_where_a_loaded_one_was(self):
        self.assertEqual(self.run_case('reused'), (0, '0\n'))

    def test_every_piece_stays_stocks_in_any_order(self):
        self.assertEqual(self.run_case('any'), (0, 'ok\n'))


if __name__ == '__main__':
    unittest.main()
