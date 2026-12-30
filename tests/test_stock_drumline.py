"""drumsynth registration, extension isolation and native audio binding."""
import json
from pathlib import Path
import tempfile
import unittest

from machine_fixtures import fixture
from tooling import boundary, local_platform, native
from tooling.native.compile import MachineIncludes
from tooling.adapters.controls import generate_stock_controls
from tooling.adapters.synth import generate_voice
from tooling.definition_v2 import upgrade
from tooling.definitions import validate_definition
from tooling.extensions import extension_at
from tooling.firmware import active_services, hook_symbol, patch_active
from tooling.loadable.eligible import disqualified
from tooling.machines import machine_at
from tooling.machines.features import machine_features
from tooling.pipeline import ROOT, config


def definition():
    families = 'kick snare hihat shaker clap congas fm pitch tambourine resonator'.split()
    models = [f'{name} {n}' for name in families for n in range(1, 7)]
    controls = [dict(id='model', label='model', default=0, display='enum', mapping=dict(kind='enum', labels=models))]
    controls += [dict(id=name, label=name, default=0, display='percent', mapping=dict(kind='linear', minimum=0, maximum=1))
                 for name in ('random', 'param1', 'param2')]
    controls.append(dict(id='rndpitch', label='rnd ptch', default=0, display='enum',
                         mapping=dict(kind='enum', labels=['off', 'on']), control=1))
    display = dict(stateBytes=40, stateAlignment=4, paths=0, points=0, nodes=62, texts=1, palette=1)
    return upgrade(dict(schema=1, id='drumsynth', name='drumsynth', parameters=controls,
                        presets={'Kick': {p['id']: 0 for p in controls}},
                        resources=dict(voiceBytes=896, voiceAlignment=4, voiceCapacity=27, sharedBytes=0,
                                       outputPeakQ31=1073741824, releaseCallback=1, display=display)))


def extension(root):
    manifest = dict(id='drumsynth', name='drumsynth', description='Chromatic drums', sdk='^2.0',
                    claims=[], actions=[], drumsynth={})
    (root / 'extension.json').write_text(json.dumps(manifest))
    (root / 'definition.json').write_text(json.dumps(definition()))
    for name in ('extension.cpp', 'core.h', 'timing.h', 'repeat.h', 'release.h', 'delay.h',
                 'display.h', 'display.cpp', 'envelope.h', 'envelope.cpp', 'envelope.svg.fragment'):
        (root / name).touch()
    return manifest


class StockDrumline(unittest.TestCase):
    def test_native_extension_selects_one_instrument_and_preserves_layout(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            output = root / 'generated'
            output.mkdir()
            root = root / 'drumsynth'
            root.mkdir()
            extension(root)
            entry = dict(extension=str(root))
            layout = dict(format='opxy-layout/1', profile='opxy-1.2.1', machines=dict(drumsynth=dict(engine=165, page=129)))
            _, collection, _ = native.configuration([entry], layout['machines'])
            slot, = collection
            owner, = collection.extensions
            self.assertEqual(slot.id, 'drumsynth')
            self.assertEqual(slot.name, 'drumsynth')
            self.assertEqual(slot.title, 'drumsynth')
            self.assertEqual(slot.identity, layout['machines']['drumsynth'])
            self.assertEqual(slot.preset_defaults['amp']['release'], 16384)
            self.assertFalse(native.linked_extensions(collection))
            self.assertIn('drumSynth', native.service_users(collection))
            self.assertIn('drumSynth', native.service_users([slot]))
            self.assertNotIn('drumSynth', native.service_users(native.subset(collection, [])))
            self.assertIn('stock_voices', native.selected_services(config(), collection))
            self.assertNotIn('stock_voices', native.selected_services(config(), [fixture('probesynth')]))
            self.assertIn('built-in', disqualified(owner))
            self.assertIn('built-in', disqualified(slot))
            self.assertIn('Drumsynth.hpp', generate_voice(output, slot).read_text())
            self.assertNotIn('Drumsynth.hpp', generate_voice(output, fixture('probesynth')).read_text())
            controls = generate_stock_controls(output, collection).read_text()
            self.assertIn('{16, {6, 0, 0, 0, 0}, {60, 0, 0, 0, 0}, true, drumsynth_env_screen_register', controls)
            self.assertIn('row.id == drumsynth_engine_id', controls)
            with self.assertRaisesRegex(ValueError, 'loadable'):
                native.configuration([entry], loadable=('drumsynth',))
            with self.assertRaisesRegex(ValueError, 'Duplicate extension'):
                native.configuration([entry, entry])
            with self.assertRaisesRegex(ValueError, 'Unknown or redirected machine'):
                machine_at(root)

    def test_playback_is_required_and_compiled_only_for_its_owner(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder).resolve()
            root = out / 'drumsynth'
            root.mkdir()
            extension(root)
            for name in ('timing.h', 'release.h', 'repeat.h', 'delay.h'):
                path = root / name
                path.unlink()
                with self.subTest(name=name), self.assertRaisesRegex(ValueError, 'Missing or redirected'):
                    extension_at(root)
                path.touch()

            slot = extension_at(root).instrument
            self.assertNotIn('stock_drumline', [step for _, _, step in native.plan([fixture('probesynth')])])
            self.assertEqual([step for _, _, step in native.plan([slot])].count('stock_drumline'), 1)
            source = native.sdk_unit_source([slot], (), (), {'stock_voices'}, 'test')
            unit = source(out, 'stock_drumline')
            adapter = Path(unit[1])
            text = adapter.read_text()
            self.assertEqual(text.splitlines(), [f'#include "{name}"' for name in
                             ('DrumlineVoice.hpp', 'release.h', 'repeat.h', 'delay.h', 'StockDrumline.cpp')])
            # A local platform overlay in a mixed build must not discard compiler tracing.
            stage = local_platform.Stage(out, [], [], None)
            stage.patched['example'] = 'test'
            for paths in (unit[2], stage.compile_input(unit)[2]):
                self.assertIsInstance(paths, MachineIncludes)
                self.assertEqual(paths.root, root)
                self.assertTrue(paths.strict)
                private = ROOT / 'sdk/platform/opxy-1.2.1/synth/StockVoice.hpp'
                trace = f'. {root / "repeat.h"}\n.. {private}'
                with self.assertRaisesRegex(ValueError, 'outside the public machine SDK'):
                    boundary.check_edges(trace, adapter, paths.root, strict=paths.strict)

    def test_machines_cannot_claim_the_extension(self):
        with self.assertRaises(ValueError):
            machine_features(dict(experimental=['stockVoice']), (2, 0), definition(), False)
        for target, field, value in (('resources', 'stockVoice', 'drumline'), ('resources', 'envelopeDisplay', {}),
                                     ('display', 'artwork', {'stock': 'dbox'}), (0, 'pressStep', 6), (4, 'toggle', True)):
            d = definition()
            row = d['parameters'][target] if isinstance(target, int) else (
                d['resources']['display'] if target == 'display' else d['resources'])
            row[field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                validate_definition(d, 'synth', sdk=(2, 0))
        self.assertFalse(boundary.public_header(ROOT / 'sdk/platform/opxy-1.2.1/synth/DrumlineVoice.hpp'))
        self.assertFalse((ROOT / 'sdk/include/opxy/synth/StockDrumline.hpp').exists())

    def test_extension_rejects_modified_layout_and_other_roles(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            manifest = extension(root)
            for fields in (dict(id='another'), dict(sdk='1.47'), dict(drumsynth={'artwork': 'other'}),
                           dict(sample_studio={}), dict(claims=['record_double_tap'])):
                (root / 'extension.json').write_text(json.dumps({**manifest, **fields}))
                with self.subTest(fields=fields), self.assertRaises(ValueError):
                    extension_at(root)
            extension(root)
            for field, value in (('voiceCapacity', 28), ('releaseCallback', 0), ('stereoOutput', 1)):
                d = definition()
                d['resources'][field] = value
                (root / 'definition.json').write_text(json.dumps(d))
                with self.subTest(field=field), self.assertRaises(ValueError):
                    extension_at(root)
            d = definition()
            d['parameters'][0]['mapping']['labels'].reverse()
            del d['savedOrder']
            (root / 'definition.json').write_text(json.dumps(d))
            with self.assertRaisesRegex(ValueError, 'model order'):
                extension_at(root)
            extension(root)
            (root / 'machine.json').write_text('{}')
            with self.assertRaisesRegex(ValueError, 'extension only'):
                extension_at(root)

    def test_only_fixed_device_artwork_is_bound(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            extension(root)
            resources = extension_at(root).instrument.definition['resources']
            art, env = resources['display']['artwork'], resources['envelopeDisplay']
            self.assertEqual(art['stock'], 'dbox')
            self.assertEqual(len(art['ids']), 64)
            self.assertEqual(len(set(art['ids'])), 64)
            for name in art['ids']:
                self.assertRegex(name, r'^[A-Za-z][A-Za-z0-9_]{0,62}(/[0-9]{1,3}){0,4}$')
            nodes = [entry['node'] for entry in env['borrow']]
            self.assertLessEqual(len(nodes), 32)
            self.assertEqual(len(nodes), len(set(nodes)))
            for entry in env['borrow']:
                self.assertIn(entry['node'], range(env['paths'], env['nodes']))
                self.assertIn(entry['from'], ('dbox', 'dbox_t2'))
                self.assertRegex(entry['id'], r'^[A-Za-z][A-Za-z0-9_]{0,62}(/[0-9]{1,3}){0,4}$')
                self.assertTrue(all(-480 <= value <= 480 for value in entry.get('origin', [0, 0])))

    def test_stock_and_kit_share_only_the_filter_hook(self):
        profile = config()
        page = next(p for p in profile['patches'] if p.get('service') == 'stock_voices')
        shared = next(p for p in profile['patches'] if 'stock_voices' in p.get('symbols', {}))
        for stock in (False, True):
            for kit in (False, True):
                uses = (['drumSynth'] if stock else []) + (['trackEnvelope'] if kit else [])
                active = set(active_services(profile, uses))
                self.assertEqual(patch_active(page, active), stock)
                self.assertEqual(patch_active(shared, active), stock or kit)
                if stock or kit:
                    self.assertEqual(hook_symbol(shared, active), 'extensions_drumline_envelope_classify'
                                     if stock else 'sdk_track_envelope_drum')
