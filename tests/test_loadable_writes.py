"""When the loader writes its log and status files (docs/loadable.md "Logs"), on the host (fixtures/loadable_writes.cpp)."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling.language import PORTABLE_STD
from tooling.loadable import xymod
import loadable_source
from test_sample_services import HOST_CXX

ROOT = xymod.ROOT
TEXT = loadable_source.unit()


class WritesTests(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_after_a_quiet_moment_and_never_later_than_the_limit(self):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'writes.inc').write_text(
                loadable_source.piece('writes'), encoding='utf-8')
            program = Path(folder) / ('writes.exe' if os.name == 'nt' else 'writes')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + folder, '-I' + str(ROOT / 'sdk/include'),
                            str(ROOT / 'tests/fixtures/loadable_writes.cpp'), '-o', str(program)], check=True, timeout=120)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.stdout, 'ok\n')

    def test_a_write_gives_way_to_a_load_and_is_not_lost(self):
        def body(head):
            return TEXT.split(head + '\n', 1)[1].split('\n}\n', 1)[0]
        whole = body('bool writeWhole(const char* path, const void* data, u32 bytes, bool (*stop)() = nullptr) {')
        self.assertLess(whole.index('fileUnlink(part);'), whole.index('fileRename(part, path)'))  # the old copy stays
        self.assertIn('else if (!gave_way) log_off = true;', body('void save(bool (*stop)() = nullptr) {'))
        self.assertIn('if (w.ok && gave_way) {\n        status_due = true;', body('void writeStatus(bool (*stop)()) {'))
        self.assertIn('late ? nullptr : loadWaits', body('void writeJob(void*) {'))
        # A frame draws: it writes nothing itself.
        for head in ('void sdkLoaderFrame() {', 'void followAudio() {', 'void postGui() {'):
            for word in ('save(', 'writeStatus('):
                self.assertNotIn(word, body(head))


if __name__ == '__main__':
    unittest.main()
