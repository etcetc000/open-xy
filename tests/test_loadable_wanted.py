"""What runs: the GUI processor's wanted set and the audio processor's answers (docs/loadable.md "Wanted set"), both
sides on the host with messages lost, repeated, reordered and late (fixtures/loadable_wanted.cpp)."""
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
class WantedSetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        root = xymod.ROOT
        (Path(folder.name) / 'work_slots.inc').write_text(
            loadable_source.piece('work slots'), encoding='utf-8')
        cls.program = Path(folder.name) / ('wanted.exe' if os.name == 'nt' else 'wanted')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + folder.name, '-I' + str(root / 'sdk/include'),
                        *platform_files.FLAGS, str(root / 'tests/fixtures/loadable_wanted.cpp'), '-o', str(cls.program)],
                       check=True, timeout=120)

    def run_case(self, name):
        run = subprocess.run([str(self.program), name], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.stdout, 'ok\n')

    def test_each_way_a_message_or_a_set_goes_wrong(self):
        self.run_case('cases')

    def test_a_message_of_many_parts_is_taken_whole_or_not_at_all(self):
        self.run_case('parts')

    def test_any_mix_of_them_ends_with_the_newest_set(self):
        self.run_case('many')

    def test_a_slot_starts_and_rests_many_times(self):
        self.run_case('slots')


if __name__ == '__main__':
    unittest.main()
