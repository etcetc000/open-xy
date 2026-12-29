"""The aux preset browser lists every folder that packages have (fixtures/loadable_folders.cpp)."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling import platform_files
from tooling.language import PORTABLE_STD
from tooling.loadable import xymod
import loadable_source
from test_sample_services import HOST_CXX


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class PackagedFolderTests(unittest.TestCase):
    def test_every_packages_aux_presets_are_listed_once(self):
        root = xymod.ROOT
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'folders.inc').write_text(''.join(
                loadable_source.piece(name) for name in ('packaged folders', 'folder calls')),
                encoding='utf-8')
            program = Path(folder) / ('folders.exe' if os.name == 'nt' else 'folders')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wall', '-Werror', '-fno-strict-aliasing', '-I' + folder,
                            '-I' + str(root / 'sdk/include'), *platform_files.FLAGS,
                            str(root / 'tests/fixtures/loadable_folders.cpp'), '-o', str(program)], check=True, timeout=120)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.stdout, 'ok\n')


if __name__ == '__main__':
    unittest.main()
