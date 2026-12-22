"""The profile is the source for the public tables and every generated consumer."""
import json
import subprocess
import unittest
from pathlib import Path
from unittest.mock import patch

from tooling import hardware, knowledge
from tooling.pipeline import NO_WINDOW, ROOT


class Knowledge(unittest.TestCase):
    def test_native_check_needs_no_docs(self):
        read = Path.read_text

        def check(path, *args, **kwargs):
            self.assertNotIn(ROOT / 'docs', path.parents)
            return read(path, *args, **kwargs)

        with patch.object(Path, 'read_text', check):
            knowledge.check_profile(include_docs=False)
            with patch.object(knowledge, 'cpp', return_value='stale'):
                with self.assertRaisesRegex(ValueError, r'Facts\.hpp'):
                    knowledge.check_profile(include_docs=False)

    def test_generated_files_are_current(self):
        knowledge.check_profile()
        with patch.object(knowledge, 'outputs', return_value={'tooling/hardware.py': 'out of date'}):
            with self.assertRaisesRegex(ValueError, 'hardware.py'):
                knowledge.check_profile()

    def test_profiles_reject_invalid_evidence_and_layout(self):
        cases = [
            ('tracks', 0, 'provenance', 'docs/abi-1.2.1.md#missing-heading'),
            ('audio_format', 0, 'provenance', 'docs/api.md#L9999999'),
            ('audio_format', 0, 'since', '1.2.0'),
            ('keys', 0, 'confidence', 'maybe'),
            ('track_parameters', 22, 'value', 23),
            ('track_parameters', 37, 'reserved', False),
            ('track_parameters', 38, 'drum', 'Mix'),
            ('track_parameters', 13, 'name', 'Unknown'),
            ('tracks', 0, 'takeover', True),
            ('divisions', 3, 'units', 7),
            ('stock_engines', 0, 'page', -1),
        ]
        for group, index, field, change in cases:
            with self.subTest(group=group, index=index, field=field):
                data = knowledge.load()
                data[group][index][field] = change
                with self.assertRaises(ValueError):
                    knowledge.validate(data)

    def test_track_words_and_evidence(self):
        words = knowledge.load()['track_parameters']
        self.assertEqual(len(words), 58)
        self.assertEqual([r['value'] for r in words if r['reserved']], [36, 37, 38, 57])
        self.assertEqual([r['value'] for r in words if r['confidence'] == 'unknown'],
                         [13, 14, 20, 21, *range(24, 32), *range(39, 58)])
        self.assertEqual(words[16]['name'], 'FilterCutoff')
        self.assertEqual(words[22]['name'], 'FxISend')
        self.assertEqual(words[23]['name'], 'FxIISend')
        self.assertTrue(all(not r['name'] for r in words if r['reserved']))

    def test_browser_and_python(self):
        url = (ROOT / 'sdk/browser/controls.mjs').as_uri()
        script = f'import {{HARDWARE}} from {json.dumps(url)}; console.log(JSON.stringify(HARDWARE));'
        browser = json.loads(subprocess.check_output(['node', '--input-type=module', '-e', script],
                                                     timeout=30, creationflags=NO_WINDOW))
        self.assertEqual(browser['tracks']['ExternalCv'] + 1, hardware.AUX_TRACKS[0])
        self.assertEqual(browser['encoders']['White'], 3)
        self.assertEqual(browser['constants']['BlockFrames'], hardware.BLOCK_FRAMES)
        self.assertEqual(browser['constants']['SampleRate'], 44100)
        self.assertEqual(browser['divisionUnits'], [length for _, length in hardware.DIVISIONS])
        self.assertEqual(hardware.SAMPLE_BASES, dict(sampler=2, drumSampler=7))
        self.assertEqual(hardware.PLAYER_STEPS_PER_QUARTER * 8, hardware.STOCK_TICKS_PER_QUARTER)

    def test_glossary_and_reference(self):
        glossary = (ROOT / 'docs/glossary.md').read_text(encoding='utf-8').lower()
        for term in ('instrument track', 'auxiliary track', 'punch-in fx', 'encoder', 'module', 'engine',
                     'player', 'step component', 'parameter lock', 'track control', 'track stage', 'alternate control',
                     'shift row', 'retained frame', 'extension', 'capability', 'service', 'normalized value', 'q31'):
            self.assertIn(term, glossary)
        index = (ROOT / 'docs/hardware/README.md').read_text(encoding='utf-8')
        for name in knowledge.DOMAINS:
            self.assertIn(f']({name}.md)', index)
        for path in ('docs/porting.md', 'AGENTS.md'):
            self.assertIn('hardware/README.md', (ROOT / path).read_text(encoding='utf-8'))
