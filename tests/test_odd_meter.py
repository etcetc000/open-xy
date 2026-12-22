"""Odd meter (OddMeter.hpp): played steps, effective length and scale, position jump and the
playback-only note copy, against the host build (tests/fixtures/odd_meter.cpp). Its place in a
build and the build capability are checked in test_pipeline.py."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from test_sample_services import HOST_CXX
from tooling import platform_files
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]


class OddMeter(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_odd_meter_rules(self):
        """The header rules against the host build (tests/fixtures/odd_meter.cpp)."""
        with tempfile.TemporaryDirectory(prefix='odd-meter-') as folder:
            folder = Path(folder)
            binary = folder / ('odd_meter.exe' if os.name == 'nt' else 'odd_meter')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                       *platform_files.FLAGS, '-I' + str(ROOT / 'sdk/include'),
                       str(ROOT / 'tests/fixtures/odd_meter.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), '')


if __name__ == '__main__':
    unittest.main()
