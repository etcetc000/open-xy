"""A machine nothing uses leaves memory (docs/loadable.md "Leaving"): every condition on both processors
(fixtures/loadable_leaving.cpp)."""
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
class LeavingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        root = xymod.ROOT
        for name, parts in (('slots', ('slot lookup', 'live slots')), ('leaving', ('leaving', 'work slots')), ('unused', ('unused',)),
                            ('named', ('named slots',)), ('follow_use', ('follow use',))):
            (Path(folder.name) / f'{name}.inc').write_text(''.join(map(loadable_source.piece, parts)) + ('}\n' if name == 'unused' else ''),
                                                           encoding='utf-8')
        cls.program = Path(folder.name) / ('leaving.exe' if os.name == 'nt' else 'leaving')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wall', '-Werror', '-fno-strict-aliasing', '-I' + folder.name,
                        '-I' + str(root / 'sdk/include'), *platform_files.FLAGS,
                        str(root / 'tests/fixtures/loadable_leaving.cpp'), '-o', str(cls.program)], check=True, timeout=120)

    def run_case(self, name):
        run = subprocess.run([str(self.program), name], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.stdout, 'ok\n')

    def test_the_audio_processor_frees_it_when_nothing_can_reach_it(self):
        self.run_case('audio')

    def test_the_gui_processor_wants_what_any_pattern_or_choice_needs(self):
        self.run_case('gui')


if __name__ == '__main__':
    unittest.main()
