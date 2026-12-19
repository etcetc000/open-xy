"""Compare actual starter displays with checked-in, reviewed semantic frames."""
import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling import definitions, parameters
from tooling.custom_preview import scaffold
from tooling.language import PORTABLE_STD
from tooling.pipeline import NO_WINDOW, ROOT


def render(folder, controls, schema=1, *, first_label=None):
    source = folder / 'snapshot'
    with contextlib.redirect_stdout(io.StringIO()):
        scaffold(source, 'snapshot', 'Snapshot', controls=controls, schema=schema)
    if first_label is not None:
        path = source / 'definition.json'
        definition = json.loads(path.read_bytes())
        definition['parameters'][0]['label'] = first_label
        path.write_text(json.dumps(definition), encoding='utf-8')
        parameters.editor_copy(source, definitions.validate_definition(definition, 'synth'), 'synth')
    binary = folder / ('screen.exe' if os.name == 'nt' else 'screen')
    compiler = os.environ.get('OPXY_TEST_HOST_CXX') or os.environ.get('CXX') or 'c++'
    flags = ['-DOPXY_SDK_V2=1', '-I', str(source / '.opxy/generated')] if schema == 2 else []
    subprocess.run([compiler, PORTABLE_STD, *flags, '-Wall', '-Werror', '-I', str(ROOT / 'sdk/include'), '-I', str(source),
                    str(ROOT / 'tests/fixtures/screen_snapshot.cpp'), '-o', str(binary)],
                   check=True, timeout=180, creationflags=NO_WINDOW)
    result = subprocess.run([str(binary)], text=True, capture_output=True, timeout=20, check=True,
                            creationflags=NO_WINDOW)
    return [json.loads(line) for line in result.stdout.splitlines()]


class ScreenRecorder(unittest.TestCase):
    def test_one_definition_edit_renames_both_views_of_a_control(self):
        with tempfile.TemporaryDirectory() as folder:
            frames = render(Path(folder), 8, schema=2, first_label='Mix')
        self.assertEqual(len(frames), 2)
        for frame in frames:
            titles = [item[-1] for item in frame['texts']]
            self.assertEqual(titles.count('mix'), 1)
            self.assertNotIn('blend', titles)

    def test_starter_frames(self):
        for controls in (4, 8):
            with self.subTest(controls=controls), tempfile.TemporaryDirectory() as folder:
                frames = render(Path(folder), controls)
                expected = ROOT / f'tests/fixtures/frames/synth{controls}.json'
                self.assertEqual(len(frames), 2)
                self.assertEqual(len(frames[0]['nodes']), 2 if controls == 4 else 10)
                self.assertEqual(len(frames[0]['texts']), 0 if controls == 4 else 16)
                self.assertNotEqual(frames[0]['nodes'][0], frames[1]['nodes'][0])
                self.assertEqual(frames[1]['nodes'][0][0], 208 * 1024)
                self.assertEqual(frames, json.loads(expected.read_bytes()))
                with tempfile.TemporaryDirectory() as target:
                    upgraded = render(Path(target), controls, schema=2)
                for frame in frames:
                    # Schema 2 supplies two-digit amounts, including the stock header.
                    if controls == 4:
                        frame['header'] = ['00', '00', '00', '75']
                    else:
                        frame['header'] = [s.zfill(2) for s in frame['header']]
                        for text in frame['texts']:
                            if text[-1] == '0':
                                text[-1] = '00'
                self.assertEqual(upgraded, frames)
