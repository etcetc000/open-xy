"""A loaded machine's own page is the first one the user sees (docs/loadable.md "Wanted set"; fixtures/loadable_placed.cpp)."""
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


class PlacedTests(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_a_placed_machine_shows_its_page_at_once_and_a_short_wait_shows_nothing(self):
        with tempfile.TemporaryDirectory() as folder:
            pieces = ''.join(map(loadable_source.piece, ('page wait', 'start placed')))
            (Path(folder) / 'placed.inc').write_text(pieces, encoding='utf-8')
            program = Path(folder) / ('placed_test.exe' if os.name == 'nt' else 'placed_test')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wall', '-Werror', '-I' + folder, '-I' + str(xymod.ROOT / 'sdk/include'),
                            *platform_files.FLAGS, str(xymod.ROOT / 'tests/fixtures/loadable_placed.cpp'), '-o', str(program)],
                           check=True, timeout=120)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
            self.assertEqual(run.stdout, 'ok\n')

    def test_it_starts_before_the_answer_is_read_and_before_a_page_draws(self):
        text = loadable_source.unit()
        body = lambda head: text[text.index(head):].split('\n}\n')[0]
        frame = body('void sdkLoaderFrame() {')
        self.assertLess(frame.index('followUse();'), frame.index('startPlaced();'))
        self.assertLess(frame.index('startPlaced();'), frame.index('followAudio();'))
        # Only a machine that is on its way waits quietly: one that can't run says why at once.
        self.assertIn('!slots[k].active && !why(slots[k]) && page_wait.quiet(k, sdk_voice_ticks())', text)
        # A project or preset still waits for the audio role.
        self.assertIn('return (!slots[k].active || slots[k].away) && !why(slots[k]);', text)


if __name__ == '__main__':
    unittest.main()
