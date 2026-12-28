"""Opt-in synth clock across the native and browser adapters."""
from dataclasses import replace
import tempfile
import unittest

from machine_fixtures import fixture
from tooling import adapters, definitions


class SynthTransport(unittest.TestCase):
    def test_clock_is_optional(self):
        base = fixture('probesynth')
        with tempfile.TemporaryDirectory() as folder:
            for flag in (None, 0, 1):
                resources = dict(base.definition['resources'])
                if flag is not None:
                    resources['transport'] = flag
                definition = dict(base.definition, resources=resources)
                machine = replace(base, definition=definition)
                native = adapters.generate_voice(folder, machine).read_text()
                loaded = replace(machine, loadable=1)
                whole = adapters.generate_voice(folder, loaded).read_text()
                part = adapters.generate_loaded_voice(folder, loaded).read_text()
                for source in (whole, part):
                    self.assertEqual(source.count('opxy::platform::audio_transport()'), int(bool(flag)))
                    self.assertNotIn('synth_clock', source)
                self.assertEqual('increments, opxy::platform::audio_transport()' in part, bool(flag))
                self.assertEqual('increments, time' in whole, bool(flag))
                browser = adapters.generate_voice_preview(folder, definition).read_text()
                self.assertEqual('increments, time' in native, bool(flag))
                self.assertEqual('clock.read() : opxy::platform::audio_transport()' in native, bool(flag))
                self.assertEqual(f'clock.engine == {machine.prefix}_engine_id || clock.voice == &sdk_pool.handles[owner - 1]' in native,
                                 bool(flag))
                self.assertEqual('pitch, opxy::Transport{1200u' in browser, bool(flag))
                self.assertEqual('void opxy_audio_frame(' in browser, bool(flag))

    def test_invalid_clock(self):
        base = fixture('probesynth').definition
        for value in (-1, 2, True, 1.0, '1'):
            with self.subTest(value=value), self.assertRaises(ValueError):
                definitions.validate_definition(dict(base, resources=dict(base['resources'], transport=value)), 'synth')
