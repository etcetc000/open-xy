"""The stereo recorder's native control, storage and display adapter with a simulated board."""
from pathlib import Path
import tempfile
import unittest

from test_extension_runtime import build_and_run, PLATFORM


class Recorder(unittest.TestCase):
    def test_round_trip(self):
        with tempfile.TemporaryDirectory() as folder:
            build_and_run(self, Path(__file__).with_suffix('.cpp'), folder, [PLATFORM / 'loadable'])
