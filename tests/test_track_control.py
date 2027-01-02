"""Track control: the definition resource, the generated table and the reviewed GUI-tick hook."""
from tooling import platform_files
import copy
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from platform_fixture import copy_unit

from tooling import native, records
from tooling.adapters import control_callbacks, generate_control, generate_screen_order, generate_track_controls
from tooling.definitions import hidden_pages, validate_definition
from tooling.formats import ldr, mapped_offset, sha
from tooling.pipeline import ROOT, config
from test_sample_services import HOST_CXX
from machine_fixtures import fixture
from tooling.language import PORTABLE_STD


def with_control(definition, control):
    value = copy.deepcopy(definition)
    value['resources']['trackControl'] = control
    return value


class TrackControl(unittest.TestCase):
    def test_definition_declares_aligned_state(self):
        synth = fixture('probesynth').definition
        # Track control runs on an aux track, so every such machine lists one and is unique.
        aux = {'unique': True, 'aux': [12]}
        validate_definition(with_control(synth, {'stateBytes': 8, 'stateAlignment': 4, **aux}), 'synth')
        for shared in (True, False):
            validate_definition(with_control(synth, {'stateBytes': 8, 'stateAlignment': 4, **aux,
                                                     'sharedLfo': shared}), 'synth')
            validate_definition(with_control(synth, {'stateBytes': 8, 'stateAlignment': 4, **aux,
                                                     'inputNotes': shared}), 'synth')
        for shared in (1, 'true', None, []):
            with self.subTest(shared=shared), self.assertRaises(ValueError):
                validate_definition(with_control(synth, {'stateBytes': 8, 'stateAlignment': 4, **aux,
                                                         'sharedLfo': shared}), 'synth')
            with self.subTest(inputNotes=shared), self.assertRaises(ValueError):
                validate_definition(with_control(synth, {'stateBytes': 8, 'stateAlignment': 4, **aux,
                                                         'inputNotes': shared}), 'synth')
        validate_definition(with_control(synth, {'stateBytes': 8, 'stateAlignment': 4, **aux,
                                                 'savedBytes': 8192}), 'synth')
        for control in ({'stateBytes': 6, 'stateAlignment': 4, **aux}, {'stateBytes': 0, 'stateAlignment': 4, **aux},
                        {'stateBytes': 8, **aux}, {'stateBytes': 8, 'stateAlignment': 4, 'tracks': 1, **aux}, 1,
                        {'stateBytes': 8, 'stateAlignment': 4, **aux, 'savedBytes': 0},
                        {'stateBytes': 8, 'stateAlignment': 4, **aux, 'savedBytes': 8193},
                        # An instrument track never hosts one: no aux track, no track control.
                        {'stateBytes': 8, 'stateAlignment': 4},
                        {'stateBytes': 8, 'stateAlignment': 4, 'unique': True},
                        # Data kept with projects, and aux tracks, are a unique machine's.
                        {'stateBytes': 8, 'stateAlignment': 4, 'savedBytes': 8, 'aux': [12]},
                        {'stateBytes': 8, 'stateAlignment': 4, 'unique': False, 'aux': [12]},
                        {'stateBytes': 8, 'stateAlignment': 4, 'unique': 1, 'aux': [12]},
                        # Machines paint nothing over other pages: no marks.
                        {'stateBytes': 8, 'stateAlignment': 4, **aux, 'marks': {'capture': 1, 'line': 0}}):
            with self.subTest(control=control), self.assertRaises(ValueError):
                validate_definition(with_control(synth, control), 'synth')
        effect = fixture('probefx').definition
        with self.assertRaises(ValueError):
            validate_definition(with_control(effect, {'stateBytes': 8, 'stateAlignment': 4}), 'effect')

    def test_page_keys_are_declared(self):
        """A machine that names the page keys declares pageKeys, and its file then asks for a base that has them; any
        other compiles without them, against the layout the first bases have."""
        from tooling.native import units
        header = (ROOT / 'sdk/include/opxy/track_control/TrackControl.hpp').read_text(encoding='utf-8')
        shown = re.sub(r'#ifndef OPXY_NO_PAGE_KEYS.*?#endif', '', header, flags=re.DOTALL)
        for name in ('own_keys', 'own_track_keys', 'own_page_keys', 'step_lights', 'page_shown', 'keys[key_capacity]'):
            self.assertRegex(header, rf'\b{re.escape(name)}')
            self.assertNotRegex(re.sub(r'//.*', '', shown), rf'\b{re.escape(name)}')
        for declared in (False, True):
            m = SimpleNamespace(kind='synth', definition={'resources': {'trackControl': {'pageKeys': declared}}})
            self.assertEqual(units.page_keys(m), declared)
        minors = json.loads((ROOT / 'sdk/abi/minors.json').read_text(encoding='utf-8'))
        self.assertEqual(minors[3]['shown']['track_control/TrackControl.hpp Overlay, longer'], ['sdk_control_page_keys'])

    def test_collection_without_track_control_links_none_of_it(self):
        machines = [fixture(name) for name in ('probesynth', 'probefx')]
        self.assertEqual([control_callbacks(m) for m in machines], [[], []])
        self.assertNotIn('probesynth/control.o', native.object_owners(machines))
        self.assertNotIn('sdk/track_control.o', native.object_owners(machines))
        with tempfile.TemporaryDirectory(prefix='track-control-') as folder:
            table = generate_track_controls(folder, machines).read_text(encoding='utf-8')
        self.assertIn('opxy::u32 sdk_control_machine_count = 0;', table)
        self.assertNotIn('probesynth', table)
        self.assertFalse(any('control_row' in records.render(m) for m in machines))

    def test_live_input_is_opt_in_and_links_the_existing_extension_hooks(self):
        synth = copy.deepcopy(fixture('probesynth'))
        synth.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4,
                                                         'unique': True, 'aux': [12]}
        self.assertNotIn('extensions', native.active_services(config(), native.service_users([synth])))
        synth.definition['resources']['trackControl']['inputNotes'] = True
        self.assertIn('extensions', native.active_services(config(), native.service_users([synth])))
        self.assertIn('extension_stock', {step for _name, _m, step in native.plan([synth])})
        with tempfile.TemporaryDirectory(prefix='track-control-') as folder:
            self.assertIn(', false, true}', generate_track_controls(folder, [synth]).read_text(encoding='utf-8'))
        self.assertIn(', false, true}', records.render(synth))

    def test_instrument_screen_is_opt_in_for_each_controller(self):
        from tooling.loadable import eligible
        from tooling.machines import machine_at
        from tooling.machines.features import machine_features
        from v2_fixtures import port
        manifest = {'kind': 'controller', 'experimental': ['instrumentScreen']}
        machine = fixture('probesynth')
        with self.assertRaisesRegex(ValueError, 'instrumentScreen'):
            machine_features(manifest, (2, 0), machine.definition, False)
        with self.assertRaisesRegex(ValueError, 'SDK 2'):
            machine_features(manifest, (1, 46), machine.definition, False)
        flag = '-DOPXY_INSTRUMENT_SCREEN=1'
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            neighbor = port(root, 'probeaux')
            self.assertNotIn(flag, native.sdk_unit_defines(config(), [neighbor]))
            path = neighbor.root / 'machine.json'
            record = json.loads(path.read_bytes())
            record['experimental'].append('instrumentScreen')
            path.write_text(json.dumps(record), encoding='utf-8')
            machine = machine_at(neighbor.root)
            self.assertIn(flag, native.sdk_unit_defines(config(), [neighbor, machine]))
            eligible.check_machine(neighbor)
            with self.assertRaisesRegex(ValueError, 'instrumentScreen needs a built-in controller'):
                eligible.check_machine(machine)
            self.assertIn('sdk_control_offer_screen', generate_control(root, machine).read_text())
            self.assertNotIn('sdk_control_offer_screen', generate_control(root, neighbor).read_text())
            for kind in ('synth', 'player'):
                with self.assertRaisesRegex(ValueError, 'instrumentScreen'):
                    machine_features(dict(record, kind=kind), machine.sdk, machine.definition, False)

    def test_controller_service_permissions_and_names(self):
        from dataclasses import replace
        from tooling.adapters.controls import check_track_controls
        from tooling.loadable import eligible
        from tooling.machines.features import RESIDENT_SERVICES, machine_features, preset_namespace
        from v2_fixtures import port

        self.assertEqual(preset_namespace('morphcapture'), 'morph')
        self.assertEqual(preset_namespace('morphcapture2'), 'morphcapture2')
        for invalid in ('morph', 'UPPER', '', 'a/b', 'a.1', 'a' * 16):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                preset_namespace(invalid)
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            other = port(root, 'probeaux')
            definition = copy.deepcopy(other.definition)
            control = definition['resources']['trackControl']

            def opted(*features, kind='controller', version=other.sdk):
                record = dict(kind=kind, experimental=[*other.experimental, *features])
                names = machine_features(record, version, definition, False)
                return replace(other, experimental=names, definition=definition)

            for name, needs in [('instrumentInput', 'instrumentScreen'),
                                ('instrumentMapping', 'instrumentInput'), ('guardedEdits', 'store')]:
                with self.assertRaisesRegex(ValueError, needs):
                    opted(name)
            control.update(writes=['store'], aux=[11])
            with self.assertRaisesRegex(ValueError, 'AUX 4'):
                opted('performanceSources')
            control.update(aux=[12], unique=False)
            with self.assertRaisesRegex(ValueError, 'unique'):
                opted('presetStorage')
            control.update(unique=True)
            for name in RESIDENT_SERVICES:
                with self.subTest(service=name):
                    with self.assertRaisesRegex(ValueError, 'SDK 2'):
                        opted(name, version=(1, 46))
                    with self.assertRaisesRegex(ValueError, 'built-in controller'):
                        eligible.check_machine(replace(other, experimental=(name,)))
            with self.assertRaisesRegex(ValueError, 'unused'):
                opted(*RESIDENT_SERVICES, kind='synth')
            machine = opted(*RESIDENT_SERVICES)
            with self.assertRaisesRegex(ValueError, 'unique namespaces'):
                check_track_controls([machine, machine])
            with self.assertRaisesRegex(ValueError, 'built-in'):
                native.sdk_unit_defines(config(), [replace(machine, loadable=1)])
            only = opted('presetStorage')
            line = 'nullptr, false, false, nullptr, nullptr, sdk_control_presets'
            self.assertIn(line, generate_control(root, only).read_text())
            self.assertNotIn('sdk_control_presets', generate_control(root, other).read_text())
            legacy = replace(only, id='morphcapture')
            self.assertIn('-DOPXY_RESIDENT_PRESETS(X)=X(morphcapture,5)', native.sdk_unit_defines(config(), [legacy]))
            users = native.service_users([opted('instrumentScreen', 'instrumentInput')])
            self.assertNotIn('controlNotes', users)
            enabled = set(native.active_services(config(), users))
            self.assertTrue({'extensions', 'control_keys'} <= enabled)
            self.assertNotIn('aux_performance', enabled)
            self.assertIn('aux_performance', native.active_services(config(), native.service_users([machine])))
            partial = copy.deepcopy(config())
            partial['patches'] = [p for p in partial['patches'] if p.get('symbol') != 'sdk_aux_pitch_contact']
            with self.assertRaisesRegex(ValueError, 'dispatch pair'):
                native.sdk_unit_defines(partial, [machine])

    def test_performance_dispatch_in_both_memory_layouts(self):
        from tooling import full_memory
        from tooling.firmware import decode_branch
        for profile in (config(), full_memory.full_profile(config())):
            place = full_memory.place_for(profile)
            calls = [p for p in profile['patches'] if p.get('service') == 'aux_performance']
            self.assertEqual(len(calls), 2)
            for p in calls:
                address = int(p['address'], 16)
                original = {'sdk_aux_midi_control': 0x8d58e5ce, 'sdk_aux_pitch_contact': 0x8d5974e0}[p['symbol']]
                self.assertEqual(decode_branch(address, bytes.fromhex(p['before'])), (place(original), True))

    def test_only_the_machines_record_names_its_track_control_callbacks(self):
        synth = copy.deepcopy(fixture('probesynth'))
        synth.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4, 'unique': True,
                                                         'aux': [12], 'savedBytes': 16}
        record = records.render(synth)
        for symbol in control_callbacks(synth):
            self.assertIn(symbol, record)
        self.assertIn(synth.prefix + '_control_load', control_callbacks(synth))
        self.assertIn('&control_row', record)

    def test_a_machine_that_keeps_data_exports_save_and_load(self):
        synth = copy.deepcopy(fixture('probesynth'))
        synth.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4, 'unique': True,
                                                         'savedBytes': 100}
        self.assertEqual(control_callbacks(synth)[2:], [synth.prefix + '_control_save', synth.prefix + '_control_load'])
        with tempfile.TemporaryDirectory(prefix='track-control-') as folder:
            table = generate_track_controls(folder, [synth]).read_text(encoding='utf-8')
            binding = generate_control(folder, synth).read_text(encoding='utf-8')
        p = synth.prefix
        self.assertIn(f'"{synth.id}", 100, {p}_control_save, {p}_control_load, true, 0x0u, {p}_page_id, ', table)
        self.assertIn('ControlState states[1];', binding)
        self.assertIn('control_save(states[0], data, 100)', binding)
        self.assertIn('return bytes <= 100 ? bytes : 0;', binding)

    def test_many_machines_may_take_over_an_aux_track_up_to_the_list(self):
        from tooling.adapters import AUX_CHOICES
        def aux_machine(n):
            import dataclasses
            m = fixture('probesynth')
            definition = copy.deepcopy(m.definition)
            definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4, 'unique': True,
                                                       'aux': [12]}
            return dataclasses.replace(m, id=f'aux{n}', definition=definition)
        with tempfile.TemporaryDirectory(prefix='track-control-') as folder:
            table = generate_track_controls(folder, [aux_machine(n) for n in range(AUX_CHOICES - 1)])
            self.assertEqual(table.read_text(encoding='utf-8').count('_engine_id, '), AUX_CHOICES - 1)
            with self.assertRaisesRegex(ValueError, 'At most 31 machines may take over aux track 12'):
                generate_track_controls(folder, [aux_machine(n) for n in range(AUX_CHOICES)])

    def test_a_machine_on_aux_tracks_installs_its_presets_as_files(self):
        import json
        from tooling.adapters import aux_preset_files
        synth = copy.deepcopy(fixture('probesynth'))
        self.assertEqual(aux_preset_files(synth), {})
        synth.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4, 'unique': True,
                                                         'aux': [12]}
        names = [p['id'] for p in synth.definition['parameters']]
        synth.definition['presets'] = {'Soft': {names[0]: 0.5}, 'Full': {n: 1 for n in names}}
        files = aux_preset_files(synth)
        self.assertEqual(sorted(files), ['content/aux_presets/cv/init.json',
                                         f'content/aux_presets/{synth.id}/full.json',
                                         f'content/aux_presets/{synth.id}/soft.json'])
        # CV is listed for those who only choose presets: its init gives the track back, controls as they were.
        self.assertEqual(json.loads(files['content/aux_presets/cv/init.json']),
                         {'platform': 'OP-XY', 'type': 'cv', 'version': 1})
        soft = json.loads(files[f'content/aux_presets/{synth.id}/soft.json'])
        self.assertEqual((soft['type'], soft['params'][0], len(soft['params'])), (synth.id, 16384, 8))
        self.assertEqual(json.loads(files[f'content/aux_presets/{synth.id}/full.json'])['params'][:len(names)],
                         [32767] * len(names))
        # Names one file each, and as many as the device lists with the role's init.
        synth.definition['presets'] = {'Soft': {}, 'soft': {}}
        with self.assertRaisesRegex(ValueError, 'apart'):
            aux_preset_files(synth)
        synth.definition['presets'] = {f'p{i}': {} for i in range(63)}
        self.assertEqual(len(aux_preset_files(synth)), 64)
        synth.definition['presets']['p63'] = {}
        with self.assertRaisesRegex(ValueError, 'at most 63 presets'):
            aux_preset_files(synth)
        synth.definition['presets'] = {'Soft': {names[0]: 0.5}, 'Full': {n: 1 for n in names}}
        from dataclasses import replace
        with tempfile.TemporaryDirectory(prefix='track-control-') as folder:
            table = generate_track_controls(folder, [synth]).read_text(encoding='utf-8')
            self.assertIn(f'true, 0x800u, {synth.prefix}_page_id, ', table)
            # Two aux machines share the device's list of 64, the role's init once.
            other = copy.deepcopy(synth)
            other.definition['id'] = other.id + 'b'
            synth.definition['presets'] = {f'p{i}': {} for i in range(31)}
            other.definition['presets'] = {f'q{i}': {} for i in range(32)}
            self.assertEqual(len({p for m in (synth, other) for p in aux_preset_files(m)}), 64)
            from tooling.adapters import check_aux_presets
            check_aux_presets([synth, other])
            other.definition['presets']['q32'] = {}
            with self.assertRaisesRegex(ValueError, 'at most 64 presets together'):
                check_aux_presets([synth, other])
            # A collection may hold more than one build lists; the table does not refuse it.
            generate_track_controls(folder, [synth, other])
            # And at most 16 folders: the role's and one per machine with presets.
            def with_preset(m, n):
                m = copy.deepcopy(m)
                m.definition['presets'] = {'one': {}}
                return replace(m, id=f'm{n}')
            check_aux_presets([with_preset(other, n) for n in range(15)])
            with self.assertRaisesRegex(ValueError, 'at most 16 preset folders'):
                check_aux_presets([with_preset(other, n) for n in range(16)])
            # Nor may one be named as the role it replaces.
            other.definition['presets'] = {}
            with self.assertRaisesRegex(ValueError, 'not named as a stock role'):
                generate_track_controls(folder, [replace(other, id='cv')])
            synth.definition['presets'] = {'Soft': {names[0]: 0.5}, 'Full': {n: 1 for n in names}}
            # A name the list cannot show is refused.
            synth.definition['presets'] = {'A name too long to show': {}}
            with self.assertRaises(ValueError):
                generate_track_controls(folder, [synth])
        with self.assertRaises(ValueError):
            validate_definition(with_control(fixture('probesynth').definition,
                                             {'stateBytes': 8, 'stateAlignment': 4, 'aux': [12]}), 'synth')
        with self.assertRaises(ValueError):
            validate_definition(with_control(fixture('probesynth').definition,
                                             {'stateBytes': 8, 'stateAlignment': 4, 'unique': True, 'aux': [11]}),
                                'synth')

    def test_mtp_shows_the_users_aux_presets(self):
        import re
        from tooling.firmware import active_services, patch_active
        edits = {p['address']: p for p in config()['patches'] if p['kind'] == 'text' and p.get('service') == 'aux'}
        # Stock's MTP table lists folder patterns first (840ae308 and 840ae32c among them),
        # then file patterns (840aedfc, 840aee6c).
        self.assertEqual(sorted(edits), ['0x840ae308', '0x840ae32c', '0x840aedfc', '0x840aee6c'])
        text = lambda p, side: bytes.fromhex(p[side]).rstrip(b'\0').decode()
        matches = lambda side, keys, path: any(re.fullmatch(text(edits[k], side), path) for k in keys)
        folders, files = ('0x840ae308', '0x840ae32c'), ('0x840aedfc', '0x840aee6c')
        # Sample folders, one or two deep, and .aiff/.aifc in a preset folder match as before.
        for path in ('/samples/a b', '/samples/a/b c'):
            self.assertTrue(matches('before', folders, path) and matches('after', folders, path), path)
        for path in ('/presets/a/b.preset/x.aiff', '/presets/a/b.preset/x.AIFC'):
            self.assertTrue(matches('before', files, path) and matches('after', files, path), path)
        for path in ('/samples/a/b/c', '/presets/a/b.preset/x.aif', '/presets/a/b.preset/x.aifx'):
            self.assertFalse(matches('after', folders + files, path), path)
        # The user's aux presets: the folder and its folders, and .json files in those.
        for path in ('/aux_presets', '/aux_presets/my kit'):
            self.assertTrue(matches('after', folders, path) and not matches('before', folders, path), path)
        self.assertTrue(matches('after', files, '/aux_presets/my kit/morph half.json'))
        for path in ('/aux_presets/a/b', '/aux_presets/a/b/c.json', '/aux_presets/a/b.txt', '/aux_presetsx/a/b.json'):
            self.assertFalse(matches('after', folders + files, path), path)
        # Only builds with a machine on aux tracks change stock's allowlist.
        steering = copy.deepcopy(fixture('probesynth'))
        steering.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4}
        plain = active_services(config(), native.service_users([fixture('probesynth'), steering]))
        self.assertFalse(any(patch_active(p, plain) for p in edits.values()))

    def test_a_machine_on_aux_tracks_is_not_in_the_instrument_list(self):
        from tooling.adapters import catalog_entry
        synth = copy.deepcopy(fixture('probesynth'))
        self.assertTrue(catalog_entry(synth))
        synth.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4, 'unique': True,
                                                         'aux': [12]}
        self.assertEqual(catalog_entry(synth), '')
        catalog = (ROOT / 'profiles/opxy-1.2.1/content/op1_factory.json').read_bytes()
        plain = fixture('probesynth')
        with_aux = native.extend_catalog(catalog, config(), [plain, synth])
        self.assertEqual(with_aux, native.extend_catalog(catalog, config(), [plain]))

    def test_each_copy_of_a_machine_that_is_not_unique_has_its_own_state(self):
        synth = copy.deepcopy(fixture('probesynth'))
        synth.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4}
        with tempfile.TemporaryDirectory(prefix='track-control-') as folder:
            table = generate_track_controls(folder, [synth]).read_text(encoding='utf-8')
            binding = generate_control(folder, synth).read_text(encoding='utf-8')
        self.assertIn('nullptr, nullptr, false, 0x0u, ', table)
        self.assertIn('ControlState states[16];', binding)
        self.assertIn('control_reset(states[copy])', binding)
        self.assertIn('control(states[copy], *input, *overlay)', binding)

    def test_builds_without_track_control_or_hidden_pages_stay_as_before(self):
        from tooling.firmware import active_services, patch_active
        plain = [fixture(name) for name in ('probesynth', 'probefx')]
        hiding = copy.deepcopy(fixture('probesynth'))
        hiding.definition['hidePages'] = ['envelope']
        steering = copy.deepcopy(fixture('probesynth'))
        steering.definition['resources']['trackControl'] = {'stateBytes': 8, 'stateAlignment': 4}
        aux = copy.deepcopy(steering)
        aux.definition['resources']['trackControl'].update(unique=True, aux=[12])
        hooks = [p for p in config()['patches'] if p.get('service') in ('control', 'control_or_lfo') and p['kind'] == 'hook']
        self.assertEqual(sorted(p['symbol'] for p in hooks),
                         ['sdk_gui_tick', 'sdk_param_edit_set', 'sdk_param_shown_hook'] + ['sdk_param_step_set'] * 3 +
                         ['sdk_project_clear',
                          'sdk_project_clear_random', 'sdk_step_lights'])
        # Aux tracks are a service of their own: its hooks and MTP allowlist edits.
        aux_edits = [p for p in config()['patches'] if p.get('service') in ('aux', 'aux_menu', 'aux_lfo_report')]
        self.assertEqual(sorted(p.get('symbol', p['address']) for p in aux_edits),
                         ['0x840ae308', '0x840ae32c', '0x840aedfc', '0x840aee6c', 'sdk_aux_key_hook',
                          'sdk_aux_lfo_label_hook', 'sdk_aux_page_hook', 'sdk_aux_shift_m1_hook', 'sdk_aux_shift_track_hook', 'sdk_aux_turn_hook', 'sdk_cv_gate_on',
                          'sdk_cv_output', 'sdk_lfo_aux_publish'])
        for machines, used, aux_used in ((plain, False, False), ([hiding], True, False), ([steering], True, False),
                                         ([aux], True, True)):
            services = active_services(config(), native.service_users(machines))
            self.assertEqual(('control' in services, 'aux' in services), (used, aux_used))
            self.assertEqual(all(patch_active(p, services) for p in hooks), used)
            self.assertEqual(all(patch_active(p, services) for p in aux_edits), aux_used)
            units = {step for _name, _m, step in native.plan(machines)}
            for unit in ('track_control', 'track_control_hooks', 'track_control_project', 'synth_pages'):
                self.assertEqual(unit in units, used)
            for unit in ('aux_tracks', 'aux_hooks'):
                self.assertEqual(unit in units, aux_used)
        # Startup reaches the saved data's writer only with the service.
        from tooling.startup import render
        plain_startup, control_startup = render(), render(control=True)
        self.assertNotIn('sdk_overlay_startup', plain_startup + control_startup)
        self.assertIn('u32 sdk_project_kept(void*) { return 0; }', plain_startup)
        self.assertNotIn('sdk_control_kept_write', plain_startup)
        self.assertIn('{ return sdk_control_kept_write(file); }', control_startup)
        # The aux service starts with control only.
        aux_startup = render(control=True, aux=True)
        self.assertNotIn('sdk_aux_startup', control_startup)
        self.assertIn('    sdk_aux_startup();', aux_startup)
        with self.assertRaisesRegex(ValueError, 'needs the control service'):
            render(aux=True)

    def test_gui_tick_is_a_reviewed_call_in_a_shared_unit(self):
        hooks = [p for p in config()['patches']
                 if p.get('symbol') in ('sdk_gui_tick', 'sdk_param_edit_set', 'sdk_param_shown_hook')]
        self.assertEqual([(int(p['address'], 16), p['length'], p['call']) for p in hooks],
                         [(0x8c0baade, 8, True), (0x8d5ad5ae, 4, True), (0x8d5aca48, 4, False)])
        self.assertEqual([p['service'] for p in hooks], ['control', 'control', 'control_or_lfo'])
        # CC = R0 == 0; IF CC JUMP 8d5aca80: the getter's choice of live or base value.
        self.assertEqual(hooks[2]['before'], '000c1b18')
        for unit in ('track_control', 'track_control_hooks'):
            self.assertIn(unit, native.SDK_UNITS)
            self.assertEqual(native.UNIT_SERVICES[unit], 'control')

    def test_nothing_waits_for_a_tick_by_number(self):
        # Most of stock's ticks run no pass, so a tick picked by its number may never be one that does.
        source = (ROOT / 'sdk/platform/opxy-1.2.1/track/TrackControl.cpp').read_text(encoding='utf-8')
        self.assertNotRegex(source, r'gui_ticks\s*[&%]|\^\s*gui_ticks')

    def test_loaded_and_built_in_pages_pass_over_hidden_shapes_alike(self):
        built_in = (ROOT / 'sdk/include/opxy/detail/ui/Validate.hpp').read_text(encoding='utf-8')
        loaded = (ROOT / 'sdk/platform/opxy-1.2.1/loadable/LoadPages.hpp').read_text(encoding='utf-8')
        for text, start in ((built_in, 'bool extended_valid('), (loaded, 'bool frameValid(')):
            body = text[text.index(start):]
            self.assertLess(re.search(r'node\.paint == (?:Paint::|draw::)hidden', body).start(), body.index('node_valid(node)'))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_real_platform_adapter_overlays_and_restores(self):
        self.run_control_fixture(())

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_resident_controller_services(self):
        for services in (('INSTRUMENT_INPUT',), ('INSTRUMENT_INPUT', 'INSTRUMENT_MAPPING'),
                         ('GUARDED_EDITS',), ('PERFORMANCE_SOURCES', 'PERFORMANCE_MIDI', 'PERFORMANCE_PAD'),
                         ('PRESET_STORAGE',), ('PRESET_STORAGE', 'TEST_PRESET_RECALL')):
            with self.subTest(services=services):
                self.run_control_fixture(services)

    def run_control_fixture(self, services):
        definitions = ['-DOPXY_' + name + '=1' for name in services]
        if 'PRESET_STORAGE' in services:
            definitions.append('-DOPXY_RESIDENT_PRESETS(X)=X(probesynth,5)X(probeother,5)')
        platform = ROOT / 'sdk/platform/opxy-1.2.1'
        with tempfile.TemporaryDirectory(prefix='track-control-') as directory:
            folder = Path(directory)
            # Substitute only the stock-address boundary, as other SDK fixtures do.
            stock = (platform / platform_files.relative('Stock.hpp')).read_text(encoding='utf-8')
            stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                  'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                      'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
            (folder / 'TrackControl.cpp').write_bytes((platform / platform_files.relative('TrackControl.cpp')).read_bytes())
            copy_unit(folder, 'InstrumentPanel.hpp')
            support = []
            if 'TEST_PRESET_RECALL' in services:
                for name in ('TrackControlProject.cpp', 'ProjectFiles.hpp', 'ProjectCompanion.hpp'):
                    copy_unit(folder, name)
                support.append(str(folder / 'TrackControlProject.cpp'))
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                '-DOPXY_INSTRUMENT_SCREEN=1', *definitions,
                str(ROOT / 'tests/fixtures/track_control.cpp'), *support,
                str(generate_screen_order(folder, input_overlay=True)), '-o', str(binary)],
                capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_real_aux_and_instrument_page_dispatch(self):
        platform = ROOT / 'sdk/platform/opxy-1.2.1'
        for unit, flags in [('synth_pages', []), ('aux_tracks', []), ('instrument_mapping', []),
                            ('aux_tracks', ['-DOPXY_PERFORMANCE_SOURCES=1'])]:
            with self.subTest(unit=unit, flags=flags), tempfile.TemporaryDirectory(prefix='page-dispatch-') as directory:
                folder = Path(directory)
                stock = (platform / platform_files.relative('Stock.hpp')).read_text(encoding='utf-8')
                stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                      'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
                for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                    stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                          'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
                (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
                if unit == 'instrument_mapping':
                    copy_unit(folder, 'SynthControls.cpp')
                    copy_unit(folder, 'DrumLockStore.hpp')
                    copy_unit(folder, 'InstrumentPanel.hpp')
                else:
                    copy_unit(folder, platform_files.cpp_stem(unit) + '.cpp')
                copy_unit(folder, 'StockBrowser.hpp')
                binary = folder / ('test.exe' if os.name == 'nt' else 'test')
                hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
                result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                    '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                    *flags, str(ROOT / 'tests/fixtures' / (unit + '.cpp')), '-o', str(binary)],
                    capture_output=True, text=True, timeout=120, **hidden)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30, **hidden)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_a_synth_can_hide_the_envelope_and_filter_pages(self):
        synth = copy.deepcopy(fixture('probesynth').definition)
        for pages in (['envelope'], ['filter', 'envelope']):
            validate_definition(dict(synth, hidePages=pages), 'synth')
        # The LFO page always stays.
        for pages in ([], ['engine'], ['filter', 'filter'], 'filter', ['lfo'], ['lfo', 'envelope', 'filter']):
            with self.subTest(pages=pages), self.assertRaises(ValueError):
                validate_definition(dict(synth, hidePages=pages), 'synth')
        self.assertEqual(hidden_pages(dict(synth, hidePages=['envelope', 'filter'])), 6)

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Private stock input not supplied')
    def test_hooked_calls_reach_the_original_functions(self):
        from tooling.firmware import absolute_target, decode_branch
        stock = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        profile = config()
        self.assertEqual(sha(stock), profile['stock_sha256'])
        for hook in (p for p in profile['patches'] if p.get('service') == 'aux_performance'):
            offset = mapped_offset(ldr(stock), int(hook['address'], 16), hook['length'])
            self.assertEqual(offset, int(hook['file_offset'], 16))
            self.assertEqual(stock[offset:offset + 4].hex(), hook['before'])
        patch = next(p for p in profile['patches'] if p.get('symbol') == 'sdk_gui_tick')
        offset = mapped_offset(ldr(stock), int(patch['address'], 16), patch['length'])
        self.assertEqual(offset, int(patch['file_offset'], 16))
        self.assertEqual(absolute_target(stock[offset:offset + 8]), 0x8d580074)
        patch = next(p for p in profile['patches'] if p.get('symbol') == 'sdk_step_lights')
        self.assertEqual((patch['address'], patch['length'], patch['call']), ('0x8c0bab32', 8, True))
        offset = mapped_offset(ldr(stock), int(patch['address'], 16), patch['length'])
        self.assertEqual(offset, int(patch['file_offset'], 16))
        self.assertEqual(absolute_target(stock[offset:offset + 8]), 0x8d58b0e4)
        # The second argument must still be the composed 72-key frame.
        self.assertEqual(stock[offset - 16:offset - 8].hex(), '01da03087c4d0000')
        patch = next(p for p in profile['patches'] if p.get('symbol') == 'sdk_param_edit_set')
        address = int(patch['address'], 16)
        offset = mapped_offset(ldr(stock), address, patch['length'])
        self.assertEqual(offset, int(patch['file_offset'], 16))
        self.assertEqual(decode_branch(address, stock[offset:offset + 4]), (0x8d5acf28, True))
        patch = next(p for p in profile['patches'] if p.get('symbol') == 'sdk_param_shown_hook')
        offset = mapped_offset(ldr(stock), int(patch['address'], 16), patch['length'])
        self.assertEqual(offset, int(patch['file_offset'], 16))
        self.assertEqual(stock[offset:offset + 4].hex(), patch['before'])


if __name__ == '__main__':
    unittest.main()
