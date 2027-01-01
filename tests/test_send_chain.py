"""A pattern's second send effect follows its machine to this build's number (ProjectCompanion.cpp)."""
import subprocess
import tempfile
import unittest
from pathlib import Path

import test_sample_services as services
from test_projects import PROJECT, companion, host_writer

MARK, OFF, PARALLEL = 0x46580000, 0x100, 0x200
# The fixture's firmware numbers pingpong 40 and ringmod 36 (tests/fixtures/project_load.cpp).
SAVED = {'pingpong': {'effect': 36, 'page': 21}, 'ringmod': {'effect': 40, 'page': 21},
         'gone': {'effect': 41, 'page': 21}, 'karplus': {'engine': 36, 'page': 84}}


@unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
class SendChain(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory(prefix='send-chain-')
        cls.addClassCleanup(folder.cleanup)
        cls.folder = Path(folder.name)
        cls.reader = host_writer(cls.folder, 'project_load.cpp')

    def load(self, spec, raw):
        song = self.folder / 'song.xy'
        song.write_bytes(PROJECT)
        song.with_suffix('.oxy').unlink(missing_ok=True)
        if raw is not None:
            song.with_suffix('.oxy').write_bytes(raw)
        track, words = spec
        run = subprocess.run([str(self.reader), str(song), '1', f"c{track}:{','.join(map(str, words))}"],
                             capture_output=True, text=True, timeout=30)
        self.assertEqual(run.returncode, 0, run.stderr)
        return [int(word) for word in run.stdout.split(':')[1].split(',')]

    def test_each_pattern_follows_its_machine(self):
        words = [MARK | 36, MARK | 40, MARK | OFF | 36, MARK | 41, MARK | PARALLEL | 36, MARK | 5, 0]
        moved = [MARK | 40, MARK | 36, MARK | OFF | 40, 0, MARK | PARALLEL | 40, MARK | 5, 0]
        for track in (14, 15):
            self.assertEqual(self.load((track, words), companion(PROJECT, SAVED)), moved)

    def test_other_words_and_tracks_stay(self):
        words = [36, 0x46590000 | 36, 0x7fffffff, MARK | 63, MARK | PARALLEL | 33]
        self.assertEqual(self.load((14, words), companion(PROJECT, SAVED)), words)
        for track in (0, 11, 13):
            self.assertEqual(self.load((track, [MARK | 36]), companion(PROJECT, SAVED)), [MARK | 36])

    def test_without_a_matching_companion_it_is_read_as_saved(self):
        for raw in (None, companion(PROJECT + b'!', SAVED)):
            self.assertEqual(self.load((14, [MARK | 36, MARK | 41]), raw), [MARK | 36, MARK | 41])


if __name__ == '__main__':
    unittest.main()
