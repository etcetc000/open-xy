"""The declared role determines machine permissions before shared adapters run."""
from copy import deepcopy
from dataclasses import replace
from itertools import product
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

from test_catalog import PUBLISHED
from test_cpp_modules import HOST, run
from test_cpu_measurement import measurement
from test_extensions import Folder
from test_service_links import TOOLS, run as run_sdk
from tooling import adapters, catalog, definitions, extensions, migrate, native, projects
from tooling.machines import assign_numbers, machine_at
from v2_fixtures import FOLDER, PORTS, port


def update(path, **changes):
    path.write_text(json.dumps(dict(json.loads(path.read_bytes()), **changes)), encoding='utf-8')


class Roles(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()

    def test_only_controllers_request_track_control(self):
        for name in PORTS:
            with self.subTest(name=name):
                m = port(self.root, name)
                definition = json.loads((m.root / 'definition.json').read_bytes())
                definitions.validate_definition(definition, m.manifest_kind, sdk=m.sdk)
                if m.manifest_kind == 'controller':
                    del definition['resources']['trackControl']
                else:
                    definition['resources']['trackControl'] = dict(stateBytes=4, stateAlignment=4,
                                                                    aux=['externalCv'], unique=True)
                update(m.root / 'definition.json', **definition)
                with self.assertRaisesRegex(ValueError, 'trackControl'):
                    definitions.validate_definition(definition, m.manifest_kind, sdk=m.sdk)
                with self.assertRaisesRegex(ValueError, 'trackControl'):
                    machine_at(m.root)
                with self.assertRaisesRegex(ValueError, 'trackControl'):
                    migrate.migrate(m.root, True)

    def test_role_is_independent_of_schema(self):
        value = json.loads((FOLDER / 'probefloat/definition.json').read_bytes())
        control = value['resources']['trackControl'] = dict(stateBytes=4, stateAlignment=4, unique=True, aux=[12])
        definitions.validate_legacy(value, 'synth', sdk=(1, 47))
        definitions.validate_legacy(value, 'controller', sdk=(2, 0))
        with self.assertRaisesRegex(ValueError, 'SDK 2'):
            definitions.validate_legacy(value, 'controller', sdk=(1, 47))
        with self.assertRaisesRegex(ValueError, 'trackControl'):
            definitions.validate_legacy(value, 'synth', sdk=(2, 0))
        for writes in ('store', ['store', 'store'], ['record'], [1], [[]]):
            control['writes'] = writes
            with self.subTest(writes=writes), self.assertRaisesRegex(ValueError, 'writes'):
                definitions.validate_legacy(value, 'controller', sdk=(2, 0))
        control['writes'] = ['play']
        with self.assertRaisesRegex(ValueError, 'writes'):
            definitions.validate_legacy(value, 'synth', sdk=(1, 47))

    def test_controller_cannot_inherit_instrument_services(self):
        m = port(self.root, 'probeaux')
        path = m.root / 'definition.json'
        original = json.loads(path.read_bytes())
        for resource in ('stereoOutput', 'releaseCallback', 'outputGainDb', 'trackStage'):
            update(path, resources={**original['resources'], resource: 1})
            with self.subTest(resource=resource), self.assertRaisesRegex(ValueError, resource):
                machine_at(m.root)
        display = dict(original['resources']['display'], audioTransport=1, audioWords=1, audioMode=1)
        update(path, resources=dict(original['resources'], display=display))
        with self.assertRaisesRegex(ValueError, 'audio'):
            machine_at(m.root)
        update(path, resources=original['resources'], hidePages=['filter'])
        with self.assertRaisesRegex(ValueError, 'instrument pages'):
            machine_at(m.root)

    def test_aux_presets_do_not_need_writes_or_create_instrument_files(self):
        machine = port(self.root, 'probeaux')
        path = machine.root / 'definition.json'
        value = json.loads(path.read_bytes())
        del value['resources']['trackControl']['writes']
        value['presets'] = {'Soft': {p['id']: 0.5 for p in value['parameters']}}
        update(path, **value)
        controller = machine_at(machine.root)
        self.assertEqual(adapters.catalog_entry(controller), '')
        self.assertEqual(adapters.preset_files(controller), {})
        files = adapters.aux_preset_files(controller)
        self.assertEqual(set(files), {'content/aux_presets/cv/init.json', 'content/aux_presets/probeaux/soft.json'})
        preset = json.loads(files['content/aux_presets/probeaux/soft.json'])
        self.assertEqual(preset['params'][0], 16384)
        self.assertEqual(preset['type'], controller.id)
        self.assertEqual(adapters.aux_preset_files(port(self.root, 'probeplayer')), {})
        with self.assertRaisesRegex(ValueError, 'Aux assignment'):
            adapters.preset_files(replace(controller, manifest_kind='synth'))

    def test_controller_host_filters_each_queue(self):
        m = port(self.root, 'probeaux')
        grants = m.definition['resources']['trackControl']
        for modulate, play, store in product((False, True), repeat=3):
            enabled = dict(modulate=modulate, play=play, store=store)
            grants['writes'] = [key for key in enabled if enabled[key]]
            with self.subTest(grants=grants['writes']):
                source = adapters.generate_control(self.root, m).read_text()
                for key, granted in enabled.items():
                    self.assertEqual(f'permissions.{key} = true;' in source, granted)
                for field, granted in [('count', modulate), ('note_count', play),
                                       ('input_route', play), ('stored_count', store)]:
                    self.assertEqual(f'overlay->{field} = 0;' in source, not granted)
        with self.assertRaisesRegex(ValueError, 'trackControl'):
            adapters.generate_control(self.root, replace(m, manifest_kind='synth'))
        self.assertNotIn('overlay->', adapters.generate_control(self.root, replace(m, sdk=(1, 47))).read_text())

    def test_player_state_and_pattern_editing_are_independent(self):
        m = port(self.root, 'probeplayer')
        path = m.root / 'definition.json'
        resources = dict(m.definition['resources'], lifecycle=1, projectState=1)
        update(path, resources=resources)
        self.assertIn('projectState', native.service_users([machine_at(m.root)]))
        for name in ('edit_notes', 'trackStage', 'padMix', 'sampleAnalysis'):
            update(path, resources=dict(resources, **{name: 1}))
            with self.subTest(name=name), self.assertRaises(ValueError):
                machine_at(m.root)
        update(path, resources=resources)
        update(m.root / 'machine.json', actions=['edit_notes'])
        with self.assertRaisesRegex(ValueError, 'machine.json'):
            machine_at(m.root)

    def test_no_ineffective_v2_defaults_or_experimental_flags(self):
        for name in ('probeaux', 'probefxpage', 'probeplayer'):
            m = port(self.root, name)
            update(m.root / 'machine.json', presetDefaults={'volume': 8192})
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, 'presetDefaults'):
                machine_at(m.root)
        m = port(self.root, 'probefloat')
        update(m.root / 'machine.json', experimental=['romFloat', 'globalState', 'step'])
        with self.assertRaisesRegex(ValueError, 'unused experimental'):
            machine_at(m.root)
        with self.assertRaisesRegex(ValueError, 'unused experimental'):
            migrate.migrate(m.root, True)

    def test_catalog_checks_both_pins_and_keeps_saved_layout(self):
        m = port(self.root, 'probeaux')
        before = replace(deepcopy(m), manifest_kind='synth', sdk=(1, 47))
        del before.definition['resources']['trackControl']['writes']
        old = dict(PUBLISHED, id=m.id, cpu=measurement())
        new = dict(old, kind='controller', commit='1' * 40, cpu=measurement(commit='1' * 40))
        with patch.object(catalog, 'fetch', side_effect=[before, m]) as fetched:
            catalog.changes([old], [new], cache=self.root)
            self.assertEqual([call.args for call in fetched.call_args_list], [(old, self.root), (new, self.root)])
        self.assertEqual(adapters.aux_preset_files(before), adapters.aux_preset_files(m))
        for case in ('ordinary', 'aux', 'savedBytes', 'slot', 'mapping', 'identity', 'v2'):
            source = deepcopy(before)
            control = source.definition['resources']['trackControl']
            if case == 'ordinary':
                del source.definition['resources']['trackControl']
            elif case == 'aux':
                control['aux'] = [11]
            elif case == 'savedBytes':
                control['savedBytes'] = 4
            elif case == 'identity':
                source = replace(source, identity={'engine': 39, 'page': 84})
            elif case == 'slot':
                source.definition['parameters'].reverse()
            elif case == 'mapping':
                source.definition['parameters'][0]['mapping']['maximum'] = 2
            else:
                source = replace(source, sdk=(2, 0))
            with self.subTest(case=case), patch.object(catalog, 'fetch', side_effect=[source, m]), \
                    self.assertRaisesRegex(ValueError, 'keeps its kind'):
                catalog.changes([old], [new], allow_carried_cpu=True)

    def test_aux_companion_in_both_directions(self):
        controller = port(self.root, 'probeaux')
        controller.definition['resources']['trackControl']['savedBytes'] = 4
        legacy = replace(deepcopy(controller), manifest_kind='synth', sdk=(1, 47))
        del legacy.definition['resources']['trackControl']['writes']
        project = b'song'
        state = {controller.id: b'data'}
        aux = {11: {0: list(range(8))}}
        for source, target in [(legacy, controller), (controller, legacy)]:
            _, saved = assign_numbers([source])
            _, current = assign_numbers([target], saved)
            raw = projects.companion(project, saved, kept=state, aux=aux)
            document = projects.parse(raw)
            self.assertEqual(projects.saved_numbers(document, project), current)
            self.assertEqual(projects.kept_data(document, project), state)
            self.assertEqual(projects.aux_kept(document, project), aux)
            self.assertEqual(projects.companion(project, current, document), raw)

    def glyph_machine(self, name):
        from test_glyph_atlas import write_fixture
        atlas = self.root / ('glyph-' + name)
        reference = write_fixture(atlas)
        m = port(self.root, name)
        display = reference.definition['resources']['display']
        update(m.root / 'definition.json', resources=dict(m.definition['resources'], display=display))
        for file in ('display.cpp', 'display.h', 'panel.svg.fragment'):
            text = (atlas / file).read_text().replace('probesynth', name)
            if m.kind == 'player':
                args = 'const State&,const opxy::player::Controls&,const opxy::PlayerScreenInput&'
            else:
                args = 'const opxy::KitScreenInput&'
            (m.root / file).write_text(text.replace('const opxy::draw::Input&', args))
        return machine_at(m.root)

    def test_glyphs_do_not_grant_audio(self):
        for name in ('probeplayer', 'probekit25'):
            m = self.glyph_machine(name)
            native.validate_panel(m)
            self.assertNotIn('audioTransport', native.service_users([m]))
            output = self.root / (name + '-output')
            output.mkdir()
            if m.kind == 'player':
                source = adapters.generate_player_object(output, m)
            else:
                adapters.generate_display(output, machine=m)
                source = adapters.generate_screen(output, m)
            self.assertIn(f'"{name}_glyph_1_1"', source.read_text())
            display = dict(m.definition['resources']['display'], audioWords=1, audioMode=0, audioTransport=1)
            update(m.root / 'definition.json', resources=dict(m.definition['resources'], display=display))
            with self.assertRaisesRegex(ValueError, 'synth and effect'):
                definitions.validate_display(display, m.manifest_kind)
            with self.assertRaisesRegex(ValueError, 'synth and effect'):
                machine_at(m.root)

    def test_note_editing_needs_an_owned_claim(self):
        with Folder() as folder:
            choice = dict(noteEditClaim='metronome_checkpoint', claims=['metronome_checkpoint'])
            with self.assertRaisesRegex(ValueError, 'noteEditClaim'):
                extensions.extension_at(folder.declare(**choice))
            other = extensions.extension_at(folder.declare(sdk='^2.0'))
            with self.assertRaisesRegex(ValueError, 'noteEditClaim'):
                extensions.extension_at(folder.declare(claims=['record_double_tap']))
            with self.assertRaisesRegex(ValueError, 'noteEditClaim'):
                extensions.extension_at(folder.declare(actions=['notify'], **choice))
            with self.assertRaisesRegex(ValueError, 'multiple owners'):
                extensions.check_collection([other, replace(other, id='another')])
            for features in (False, True):
                table = extensions.generate_collection(self.root, [other], input_features=features).read_text()
                self.assertIn('action_claims[] = {0x2u,', table)
                capture = replace(other, id='capture', claims=('record_double_tap',), note_edit_claim=None)
                extensions.check_collection([capture, other])
                table = extensions.generate_collection(self.root, [capture, other], input_features=features).read_text()
                self.assertIn('action_claims[] = {0x3u,', table)

    @unittest.skipUnless(shutil.which(HOST[0]), 'Host compiler required')
    def test_kit_offset_is_per_machine(self):
        kit = port(self.root, 'probekit25')
        source = self.root / 'pitch.cpp'
        source.write_text('#include <opxy/drum/Drum.hpp>\nint pitch() { return opxy::tone_offset(1); }\n')
        with_pitch = deepcopy(kit)
        with_pitch.definition['resources']['tonePitch'] = 1
        for machine, allowed in [(kit, False), (with_pitch, True), (port(self.root, 'probeplayer'), False)]:
            result = run(*HOST, *native.own_unit_defines(machine), '-fsyntax-only', source)
            self.assertEqual(result.returncode == 0, allowed, result.stderr)
            if not allowed:
                self.assertIn('tone_offset', result.stderr)

    @unittest.skipUnless(TOOLS.is_dir(), 'Blackfin compiler required')
    def test_player_cannot_supply_an_undeclared_kit_dependency(self):
        kit = port(self.root, 'probekit25')
        engine = kit.root / 'engine.cpp'
        engine.write_text('#include <opxy/drum/Drum.hpp>\n' + engine.read_text().replace(
            'voice.phase += pitch[i];', 'voice.phase += pitch[i] + opxy::tone_offset(1);'))
        for enabled in (False, True):
            if enabled:
                update(kit.root / 'definition.json', resources=dict(kit.definition['resources'], tonePitch=1))
            for mixed in (False, True):
                with self.subTest(enabled=enabled, mixed=mixed):
                    out = self.root / f'module-{enabled}-{mixed}'
                    extra = ['--machine', FOLDER / 'probetones'] if mixed else []
                    result = run_sdk([sys.executable, 'sdk.py', 'compile', '--toolchain', TOOLS,
                                      '--compiler', TOOLS.parent, '--machine', kit.root, *extra, '--out', out])
                    self.assertEqual(result.returncode == 0, enabled, result.stderr[-2000:])
                    if not enabled:
                        self.assertIn('resources.tonePitch', result.stdout + result.stderr)

    @unittest.skipUnless(shutil.which(HOST[0]), 'Host compiler required')
    def test_host_probes_can_use_a_declared_device_seed(self):
        from tooling import cpu, machine_test
        for name, probe in [('probekit25', machine_test.drum_storage), ('probefloat', cpu.block_cost)]:
            with self.subTest(machine=name):
                m = port(self.root, name)
                update(m.root / 'definition.json', resources=dict(m.definition['resources'], deviceSeed=1))
                path = m.root / 'engine.cpp'
                engine = path.read_text().replace('voice.phase = 0;', 'voice.phase = 0; opxy::deviceSeed(voice.phase);', 1)
                self.assertIn('opxy::deviceSeed', engine)
                path.write_text('#include <opxy/system/DeviceSeed.hpp>\n' + engine)
                self.assertGreater(probe(machine_at(m.root), HOST[0], self.root), 0)

    @unittest.skipUnless(shutil.which(HOST[0]), 'Host compiler required')
    def test_seed_is_stable_and_does_not_grant_identity(self):
        m = port(self.root, 'probefloat')
        engine = m.root / 'engine.cpp'
        engine.write_text('#include <opxy/system/DeviceSeed.hpp>\n' + engine.read_text())
        with self.assertRaisesRegex(ValueError, 'deviceSeed'):
            machine_at(m.root)
        update(m.root / 'definition.json', resources=dict(m.definition['resources'], deviceSeed=1))
        seed = machine_at(m.root)
        self.assertIn('deviceIdentity', native.service_users([seed]))
        engine.write_text('#include <opxy/system/DeviceIdentity.hpp>\n' + engine.read_text())
        with self.assertRaisesRegex(ValueError, 'deviceIdentity'):
            machine_at(m.root)
        src, binary = self.root / 'seed.cpp', self.root / 'seed.exe'
        src.write_text('#include <opxy/system/DeviceSeed.hpp>\n#include <opxy/testing/DeviceIdentity.hpp>\n'
                       'int main(){opxy::u32 seed = 0;'
                       'if (!opxy::deviceSeed(seed) || seed != 916718858u) return 1;'
                       'if (!opxy::testing::setDeviceIdentity(nullptr)) return 2;'
                       'return opxy::deviceSeed(seed) || seed != 916718858u;}\n')
        result = run(*HOST, *native.own_unit_defines(seed), src, '-o', binary)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(run(binary).returncode, 0)
        src.write_text('#include <opxy/system/DeviceSeed.hpp>\nint main(){opxy::u8 x;return opxy::device_identity(&x,1);}')
        result = run(*HOST, *native.own_unit_defines(seed), '-fsyntax-only', src)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('device_identity', result.stderr)
