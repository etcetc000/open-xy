"""Sample Studio's card delete (sdk/platform/opxy-1.2.1/project/FileDelete.hpp): remove_file deletes through stock's
unlink and reports whether it did; no SDK code calls the existence check beside it as a delete. The delete is built
for the host against a double of stock's unlink."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from platform_fixture import copy_unit
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
HOST = PLATFORM / 'extension/SampleStudioHost.cpp'


class CardDelete(unittest.TestCase):

    def test_remove_file_uses_the_delete(self):
        self.assertIn('bool remove_file(const char* path) { return opxy::platform::delete_file(path); }',
                      HOST.read_text(encoding='utf-8'))
        self.assertIn('bool remove_file(const char* path);', (ROOT / 'sdk/include/opxy/extension/SampleStudio.hpp').read_text())

    def test_no_sdk_code_calls_the_existence_check_as_a_delete(self):
        for path in (ROOT / 'sdk').rglob('*'):
            if path.suffix in ('.cpp', '.hpp', '.s', '.in', '.inc') and path.name != 'FileDelete.hpp':
                with self.subTest(path=path.name):
                    text = path.read_text(encoding='utf-8', errors='replace')
                    # Asked whether a preset folder has its patch.json, whether a project is there, and named where
                    # a new project's name is chosen.
                    use = {'Presets.cpp': 'const bool found = stock<u32(const char*)>(OPXY_STOCK(8c040c24))(text) != 0;',
                           'ProjectPaths.hpp': 'return stock<u32(const char*)>(OPXY_STOCK(8c040c24))(path) != 0;',
                           'ProjectNames.cpp': "/// Stock asks whether a new project's path is free (8c040c24)."}.get(path.name)
                    if use:
                        self.assertEqual(text.count(use), 1)
                        text = text.replace(use, '')
                    self.assertNotIn('8c040c24', text)

    def test_the_delete_calls_unlink_and_reports_a_failure(self):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        with tempfile.TemporaryDirectory(prefix='file-delete-') as folder:
            folder = Path(folder)
            stock = (PLATFORM / 'runtime/Stock.hpp').read_text(encoding='utf-8')
            stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                  'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            stock = stock.replace('reinterpret_cast<T*>(address)', 'reinterpret_cast<T*>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
            for name in ('FileDelete.hpp', 'StockSymbol.hpp'):
                copy_unit(folder, name)
            binary = folder / ('delete.exe' if os.name == 'nt' else 'delete')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(folder),
                                     '-I' + str(ROOT / 'sdk/include'), str(ROOT / 'tests/fixtures/file_delete.cpp'),
                                     '-o', str(binary)], capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')


if __name__ == '__main__':
    unittest.main()
