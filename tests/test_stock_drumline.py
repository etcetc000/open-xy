"""Experimental built-in stock voices and the host-testable timing code."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from machine_fixtures import FOLDER, fixture
from tooling.adapters.controls import generate_stock_controls
from tooling.definition_v2 import upgrade
from tooling.definitions import validate_definition
from tooling.firmware import active_services, hook_symbol, patch_active
from tooling.loadable.eligible import disqualified
from tooling.machines.features import machine_features
from tooling.pipeline import ROOT, NO_WINDOW, config


def synth():
    value = json.loads((FOLDER / 'probesynth/definition.json').read_text(encoding='utf-8'))
    value['resources'].update(stockVoice='drumline', releaseCallback=1, voiceBytes=896)
    value['parameters'][0].update(display='enum', mapping=dict(kind='enum', labels=['a', 'b', 'c', 'd']),
                                  pressStep=2, default=0)
    value['parameters'].append(dict(id='include', label='pitch', default=0, display='enum',
                                     mapping=dict(kind='enum', labels=['off', 'on']), control=1, toggle=True))
    for preset in value['presets'].values():
        preset['include'] = 0
    return value


def validate(value):
    return validate_definition(upgrade(value), 'synth', sdk=(2, 0))


class StockDrumline(unittest.TestCase):
    def test_explicit_opt_in_and_native_only(self):
        definition = validate(synth())
        with self.assertRaisesRegex(ValueError, 'experimental'):
            machine_features({}, (2, 0), definition, False)
        record = dict(experimental=['stockVoice'])
        self.assertEqual(machine_features(record, (2, 0), definition, False), ('stockVoice',))
        m = fixture('probesynth')
        m.definition.update(definition)
        self.assertIn('built-in', disqualified(m))
        with tempfile.TemporaryDirectory() as folder:
            text = generate_stock_controls(folder, [m]).read_text(encoding='utf-8')
            self.assertIn('{16, {2, 0, 0, 0, 0}, {4, 0, 0, 0, 0}, true, nullptr, nullptr}', text)
            self.assertIn('row.id == ' + m.prefix + '_engine_id', text)

    def test_control_and_voice_constraints(self):
        for field, value in (('stockVoice', 'other'), ('releaseCallback', 0), ('stereoOutput', 1),
                             ('outputGainDb', 3)):
            case = synth()
            case['resources'][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                validate(case)
        for step in (0, True, 4, 2.5):
            case = synth()
            case['parameters'][0]['pressStep'] = step
            with self.subTest(step=step), self.assertRaises(ValueError):
                validate(case)
        case = synth()
        case['parameters'][-1]['control'] = 0
        with self.assertRaisesRegex(ValueError, 'no alternate'):
            validate(case)
        case = synth()
        case['parameters'].insert(4, dict(case['parameters'][1], id='other', control=1))
        for preset in case['presets'].values():
            preset['other'] = 0
        with self.assertRaisesRegex(ValueError, 'one per position'):
            validate(case)

    def test_artwork_paths_and_borrow_slots_are_bounded(self):
        case = synth()
        display = case['resources']['display']
        display.update(paths=0, points=0, palette=1, artwork=dict(stock='dbox', ids=['root/0', 'root/1', 'colour']))
        envelope = {k: v for k, v in display.items() if k != 'artwork'}
        case['resources']['envelopeDisplay'] = envelope
        borrow = dict(node=1, id='dot', origin=[2, 3], **{'from': 'dbox_t2'})
        envelope['borrow'] = [borrow]
        validate(case)
        for bad in ('../root', 'root/1000', 'root/1/2/3/4/5', 'root/1', 'a' * 64):
            display['artwork']['ids'][0] = bad
            with self.subTest(path=bad), self.assertRaises(ValueError):
                validate(case)
        display['artwork']['ids'][0] = 'root/0'
        for invalid in ([borrow, borrow], [dict(borrow, node=2)], [dict(borrow, origin=[0, 481])], [None]):
            envelope['borrow'] = invalid
            with self.subTest(borrow=invalid), self.assertRaises(ValueError):
                validate(case)

    def test_stock_and_kit_share_only_the_filter_hook(self):
        profile = config()
        page = next(p for p in profile['patches'] if p.get('service') == 'stock_voices')
        shared = next(p for p in profile['patches'] if 'stock_voices' in p.get('symbols', {}))
        for stock in (False, True):
            for kit in (False, True):
                uses = (['stockVoice'] if stock else []) + (['trackEnvelope'] if kit else [])
                active = set(active_services(profile, uses))
                self.assertEqual(patch_active(page, active), stock)
                self.assertEqual(patch_active(shared, active), stock or kit)
                if stock or kit:
                    self.assertEqual(hook_symbol(shared, active), 'extensions_drumline_envelope_classify'
                                     if stock else 'sdk_track_envelope_drum')

    def test_timing_and_release(self):
        with tempfile.TemporaryDirectory() as folder:
            exe = Path(folder) / 'timing.exe'
            subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-I', str(ROOT / 'sdk/include'),
                            '-I', str(ROOT / 'sdk/platform/opxy-1.2.1/synth'),
                            str(ROOT / 'tests/fixtures/stock_drumline.cpp'), '-o', str(exe)],
                           creationflags=NO_WINDOW, check=True, timeout=90)
            subprocess.run([str(exe)], creationflags=NO_WINDOW, check=True, timeout=30)
