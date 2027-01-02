"""A chosen preset keeps the old sound until its machine is loaded (docs/loadable.md "Loading"), in stock's three preset jobs
(fixtures/loadable_preset.cpp)."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling.language import PORTABLE_STD
from tooling.loadable import xymod
import loadable_source
from test_sample_services import HOST_CXX


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class PresetHoldTests(unittest.TestCase):
    def test_a_preset_waits_for_its_machine_and_an_old_choice_for_nothing(self):
        root = xymod.ROOT
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'preset.inc').write_text(''.join(
                loadable_source.piece(name) for name in ('load wait', 'preset hold')),
                encoding='utf-8')
            program = Path(folder) / ('preset.exe' if os.name == 'nt' else 'preset')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wall', '-Werror', '-fno-strict-aliasing', '-I' + folder,
                            str(root / 'tests/fixtures/loadable_preset.cpp'), '-o', str(program)], check=True, timeout=120)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.stdout, 'ok\n')


if __name__ == '__main__':
    unittest.main()
