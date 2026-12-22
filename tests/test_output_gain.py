"""A machine's output gain (SDK 1.47, resources.outputGainDb): the level stock gives each voice after
its render, answered by the SDK's own method in place of stock's. The declaration's range and SDK,
the word the adapter returns, and an unchanged adapter for every machine that declares none."""
from tooling import platform_files
import copy
import json
import shutil
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path

from tooling import adapters
from tooling.definitions import (OUTPUT_GAIN_MOST, OUTPUT_GAIN_SDK, STOCK_VOICE_LEVEL, output_level,
                                 validate_definition)
from tooling.machines import SDK_VERSION, machine_at

from machine_fixtures import FOLDER, fixture

DEFAULT = 'reinterpret_cast<const void*>(opxy::platform::kVoiceDefaultMethod)'


class OutputGain(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def with_gain(self, m, gain):
        definition = copy.deepcopy(m.definition)
        definition['resources']['outputGainDb'] = gain
        return replace(m, definition=definition)

    def adapter(self, m, name):
        """The machine's generated voice adapter text."""
        folder = self.root / name
        folder.mkdir()
        if m.kind == 'sample':
            return adapters.generate_sample_voice(folder, m).read_text(encoding='utf-8')
        return adapters.generate_voice(folder, m).read_text(encoding='utf-8')

    def test_version_and_level(self):
        self.assertEqual(OUTPUT_GAIN_SDK, (1, 47))
        self.assertGreaterEqual(SDK_VERSION, OUTPUT_GAIN_SDK)
        self.assertEqual(STOCK_VOICE_LEVEL, 0x03ffffff)
        self.assertEqual(output_level(0), STOCK_VOICE_LEVEL)
        self.assertEqual(output_level(9.5), 0x0bf10821)
        self.assertEqual(output_level(12), 0x0fec9e0c)
        # The most stays within a Q31 word: at it the level is unity, within rounding.
        self.assertLessEqual(output_level(OUTPUT_GAIN_MOST), 0x7fffffff)
        self.assertGreater(output_level(OUTPUT_GAIN_MOST), 0x7f000000)

    def test_range(self):
        definition = fixture('probesynth').definition
        for gain in (0, 0.5, 9.5, 12, OUTPUT_GAIN_MOST):
            value = copy.deepcopy(definition)
            value['resources']['outputGainDb'] = gain
            validate_definition(value, 'synth')
        for gain in (-0.1, -6, 30.2, 31, float('nan'), float('inf'), True, '9.5', None):
            value = copy.deepcopy(definition)
            value['resources']['outputGainDb'] = gain
            with self.assertRaisesRegex(ValueError, 'outputGainDb', msg=repr(gain)):
                validate_definition(value, 'synth')
        # Effects and players have no voices to raise.
        for name, kind in (('probefx', 'effect'), ('probepads', 'player')):
            value = copy.deepcopy(fixture(name).definition)
            value['resources']['outputGainDb'] = 6
            with self.assertRaises(ValueError):
                validate_definition(value, kind)

    def test_sdk(self):
        source = FOLDER / 'probefloat'
        for sdk, accepted in (('1.46', False), ('1.47', True)):
            folder = self.root / ('gain' + sdk.replace('.', ''))
            shutil.copytree(source, folder)
            record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
            record['sdk'] = sdk
            (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
            definition = json.loads((folder / 'definition.json').read_text(encoding='utf-8'))
            definition['id'] = folder.name
            definition['resources']['outputGainDb'] = 0
            (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
            for path in folder.rglob('*'):
                if path.is_file() and path.suffix in ('.cpp', '.h', '.hpp', '.fragment', '.svg'):
                    path.write_text(path.read_text(encoding='utf-8').replace('probefloat', folder.name),
                                    encoding='utf-8')
            if accepted:
                machine_at(folder)
            else:
                with self.assertRaisesRegex(ValueError, 'outputGainDb'):
                    machine_at(folder)

    def test_templates_keep_the_old_text(self):
        # Substituting the no-gain values gives back each template's text from before the option.
        for template in ('voice.cpp.in', 'drum_voice.cpp.in', 'sample_voice.cpp.in'):
            text = (adapters.TEMPLATES / platform_files.relative(template)).read_text(encoding='utf-8')
            self.assertEqual(text.count('@LEVEL_METHOD@'), 1, template)
            self.assertEqual(text.count('@LEVEL_FUNCTION@'), 1, template)
            self.assertIn('    @LEVEL_METHOD@\n};', text, template)
            self.assertRegex(text, r'\n(@RELEASE_FUNCTION@@STEREO_FUNCTION@)?@LEVEL_FUNCTION@static int zero\(\) \{ return 0; \}\n',
                             template)

    def test_adapters(self):
        for name in ('probesynth', 'probekit23', 'probesample'):
            m = fixture(name)
            self.assertNotIn('outputGainDb', m.definition['resources'])
            plain = self.adapter(m, name + '-plain')
            zero = self.adapter(self.with_gain(m, 0), name + '-zero')
            raised = self.adapter(self.with_gain(m, 9.5), name + '-raised')
            # Without a gain, or at 0, stock's own method and the same text as before this option: the
            # templates' placeholders stand exactly where the old text was (checked below on the templates).
            self.assertEqual(plain, zero, name)
            self.assertEqual(plain.count(DEFAULT), 1, name)
            self.assertNotIn('_output_level', plain)
            # With one, the entry is the SDK's method returning the raised level; nothing else changes.
            method = m.prefix + '_output_level'
            self.assertNotIn(DEFAULT, raised)
            self.assertIn(f'static opxy::i32 {method}() {{ return 0x0bf10821; }}', raised)
            self.assertIn(f'reinterpret_cast<const void*>(&{method})', raised)
            removed = [line for line in plain.splitlines() if line not in raised.splitlines()]
            self.assertEqual([line.strip() for line in removed], [DEFAULT], name)


if __name__ == '__main__':
    unittest.main()
