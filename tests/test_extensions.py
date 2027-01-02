"""Extension folders, the claim and action registry, event sites, the extension catalog
and build provenance. Extensions live in their own repositories; the SDK's probe
extension (tests/fixtures/extension_probe) stands in for one here."""
import copy
from dataclasses import replace
import json
from pathlib import Path
import re
import shutil
import tempfile
import unittest
from unittest import mock
from tooling import catalog, extensions, native, records
from tooling.machines import read_collection
from tooling.pipeline import ROOT, config, document

PROBE = ROOT / 'tests/fixtures/extension_probe'


class Folder:
    """A copy of the probe extension to change."""

    def __enter__(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='extension-')
        self.root = Path(self.temporary.name) / 'probe'
        shutil.copytree(PROBE, self.root)
        return self

    def __exit__(self, *_):
        self.temporary.cleanup()

    def declare(self, **changes):
        path = self.root / 'extension.json'
        data = json.loads(path.read_text(encoding='utf-8'))
        data.update(changes)
        path.write_text(json.dumps({k: v for k, v in data.items() if v is not None}), encoding='utf-8')
        if data.get('master_filter'):
            from tooling.pipeline import save_json
            definition=dict(schema=1,id=data['id'],name='Probe',parameters=[dict(id='sweep',label='filter',default=.5,
                mapping=dict(kind='linear',minimum=0,maximum=1),display='percent')],presets={},
                resources=dict(display=dict(stateBytes=4,stateAlignment=4,paths=0,points=0,nodes=1,texts=0,palette=1)))
            save_json(self.root/'definition.json',definition)
            (self.root/'display.h').write_text('// shared display declaration\n')
            (self.root/'display.cpp').write_text('// shared display implementation\n')
        return self.root


class Extensions(unittest.TestCase):
    def test_extension_only_link_has_an_empty_machine_record_table(self):
        _, machines, _ = native.configuration(read_collection(None, (), [PROBE]))
        selected = native.subset(machines, [])
        assembly = records.assembly(selected)
        # A build's own object, with its assembler left out.
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(native, 'execute', side_effect=InterruptedError), \
                self.assertRaises(InterruptedError):
            try:
                native.records_object(folder, {'as': 'as'}, selected)
            finally:
                self.assertEqual((Path(folder) / records.OBJECT).with_suffix('.s').read_text(encoding='utf-8'), assembly)
        self.assertIn('sdk_machine_record_count:\n    .long 0\n', assembly)
        self.assertIn('sdk_machine_records:\n.section .bss', assembly)
        self.assertIn(f'sdk_machine_record_space_bytes:\n    .long {records.RECORD_TABLE_BYTES}\n', assembly)
        self.assertIn(f'sdk_machine_record_space:\n    .space {records.RECORD_TABLE_BYTES}\n', assembly)

    def test_an_extension_cannot_read_the_device_identity(self):
        with Folder() as folder:
            source = folder.root / 'extension.cpp'
            original = source.read_text(encoding='utf-8')
            for line in ('#include <opxy/device_identity.hpp>\n',
                         'extern "C" bool opxy_device_identity(unsigned char*, unsigned);\n'):
                source.write_text(line + original, encoding='utf-8')
                with self.subTest(line=line), self.assertRaisesRegex(ValueError, 'device identity'):
                    extensions.extension_at(folder.root)

    def test_a_folder_declares_itself_against_the_registry(self):
        probe = extensions.extension_at(PROBE)
        self.assertEqual((probe.id, probe.claims, probe.actions), ('probe', ('record_double_tap',), ('edit_notes', 'notify')))
        for changes in (
            dict(id='../probe'), dict(id='runtime'), dict(id='delete'),  # paths, SDK objects, C++ keywords
            dict(claims=[]),  # edit_notes needs its claim
            dict(claims=['shift_hold']),  # not in the registry
            dict(actions=['edit_notes', 'edit_notes']),
            dict(extra=True), dict(origin='official'),  # origin comes from the catalog, not the folder
            dict(description='x' * 141), dict(note=''), dict(name=None),
        ):
            with self.subTest(**{k: str(v) for k, v in changes.items()}), Folder() as folder, self.assertRaises(ValueError):
                extensions.extension_at(folder.declare(**changes))
        with Folder() as folder, self.assertRaisesRegex(ValueError, 'conditional compilation'):
            (folder.root / 'extension.cpp').write_text('#ifdef X\n#endif\n', encoding='utf-8')
            extensions.extension_at(folder.root)

    settings_page = {'title': 'probe', 'rows': [{'label': 'mode', 'values': ['off', '1', '2'], 'default': '2'}, {'label': 'echo', 'values': ['off', 'on'], 'default': 'off'}]}

    def test_a_settings_page_is_a_short_title_and_rows_of_values(self):
        with Folder() as folder:
            probe = extensions.extension_at(folder.declare(settings_page=self.settings_page))
        self.assertEqual(probe.settings_page['title'], 'probe')
        self.assertEqual([r['label'] for r in probe.settings_page['rows']], ['mode', 'echo'])
        row = lambda **changes: dict(dict(label='mode', values=['off', 'on'], default='on'), **changes)
        for page in (
            [], dict(title='probe'), dict(rows=[row()]), dict(title='probe', rows=[row()], extra=1),
            dict(title='', rows=[row()]), dict(title='x' * 13, rows=[row()]), dict(title='Probe', rows=[row()]),
            dict(title='pro"be', rows=[row()]), dict(title='probe', rows=[]), dict(title='probe', rows=[row()] * 13),
            dict(title='probe', rows=[row(label='')]), dict(title='probe', rows=[row(label='x' * 17)]),
            dict(title='probe', rows=[row(label='a\\b')]), dict(title='probe', rows=[row(values=['on'], default='on')]),
            dict(title='probe', rows=[dict(label=' mode', text='on')]), dict(title='probe', rows=[dict(label='mode', text='x' * 17)]),
            dict(title='probe', rows=[dict(label='mode', text='on', values=['on'])]),
            dict(title='probe', rows=[row(values=['on', 'on'])]), dict(title='probe', rows=[row(values=[str(i) for i in range(9)], default='0')]),
            dict(title='probe', rows=[row(values=['off', 'x' * 9])]), dict(title='probe', rows=[row(default='2')]),
            dict(title='probe', rows=[row(default=1)]), dict(title='probe', rows=[dict(label='mode', values=['off', 'on'])]),
        ):
            with self.subTest(page=str(page)), Folder() as folder, self.assertRaises(ValueError):
                extensions.extension_at(folder.declare(settings_page=page))
        with Folder() as folder:
            plain = extensions.extension_at(folder.declare(settings_page=None))
            self.assertIsNone(plain.settings_page)
        with Folder() as folder:
            info = extensions.extension_at(folder.declare(settings_page=dict(title='probe', rows=[
                row(), dict(label='bar+shift+play', text='play+loop bar')])))
            self.assertEqual(info.settings_page['rows'][1], {'label': 'bar+shift+play', 'values': ['play+loop bar'],
                                                        'default': 'play+loop bar'})
            separator = extensions.extension_at(folder.declare(settings_page=dict(title='probe', rows=[
                row(), dict(label='--', text='')])))
            self.assertEqual(separator.settings_page['rows'][1]['values'], [''])
            # Rows are saved by label: two edited rows can't share a key; info rows aren't saved.
            for labels in (('mode', 'mode'), ('a b', 'a+b')):
                with self.subTest(labels=labels), self.assertRaisesRegex(ValueError, 'save under'):
                    extensions.extension_at(folder.declare(settings_page=dict(title='probe', rows=[
                        row(label=labels[0]), row(label=labels[1])])))
            extensions.extension_at(folder.declare(settings_page=dict(title='probe', rows=[
                row(), dict(label='--', text=''), dict(label='--', text=''), dict(label='mode', text='x')])))
        others = [extensions.Extension('e%d' % i, PROBE, (), (), {}, settings_page=probe.settings_page) for i in range(5)]
        extensions.check_collection(others[:4])
        with self.assertRaisesRegex(ValueError, 'At most 4 extensions with a settings_page'):
            extensions.check_collection(others)

    def test_a_settings_page_generates_its_rows_and_keys(self):
        with Folder() as folder:
            probe = extensions.extension_at(folder.declare(settings_page=self.settings_page))
        with tempfile.TemporaryDirectory() as folder:
            text = extensions.generate_collection(Path(folder), [probe]).read_text(encoding='utf-8')
        self.assertIn('const char* const probe_values_0[] = {"off", "1", "2"};', text)
        self.assertIn('{"mode", probe_values_0, 3, 2, "ext5_probe_mode"},', text)
        self.assertIn('{"echo", probe_values_1, 2, 0, "ext5_probe_echo"},', text)
        self.assertIn('const ExtensionSettings probe_settings = {"probe", probe_rows, 2};', text)
        self.assertIn('collection_pages[count] = &probe_settings;', text)


    def test_a_settings_page_is_its_own_field_beside_capability_settings(self):
        with Folder() as folder:
            both = extensions.extension_at(folder.declare(settings_page=self.settings_page, capabilities=['release_floor'], settings={'release_floor': -40}))
            self.assertEqual(both.settings, {'release_floor': -40})
            self.assertEqual(both.settings_page['title'], 'probe')
        with Folder() as folder, self.assertRaises(ValueError):
            # The old place of the page is the capability map's: a page there is refused.
            extensions.extension_at(folder.declare(settings_page=None, settings=self.settings_page))
        with Folder() as folder:
            # A page's values reach extension.cpp: an extension without code can't declare one.
            (folder.root / 'extension.cpp').unlink()
            with self.assertRaisesRegex(ValueError, 'capabilities only'):
                extensions.extension_at(folder.declare(settings_page=self.settings_page, claims=[], actions=[], capabilities=['release_floor']))
            self.assertFalse(extensions.extension_at(folder.declare(settings_page=None)).linked)

    def test_settings_keys_distinguish_overlapping_names_and_survive_reordering(self):
        def page(label):
            return dict(title='test', rows=[dict(label=label, values=['off', 'on'], default='on')])
        first = extensions.Extension('bar', PROBE, (), (), {}, settings_page=page('loop mode'))
        other = extensions.Extension('bar_loop', PROBE, (), (), {}, settings_page=page('mode'))
        with tempfile.TemporaryDirectory() as folder:
            for items in ([first, other], [other, first]):
                extensions.check_collection(items)
                text = extensions.generate_collection(Path(folder), items).read_text(encoding='utf-8')
                self.assertEqual(text.count('"ext3_bar_loop_mode"'), 1)
                self.assertEqual(text.count('"ext8_bar_loop_mode"'), 1)

    def test_a_collection_holds_each_extension_and_claim_once(self):
        probe = extensions.extension_at(PROBE)
        with self.assertRaisesRegex(ValueError, 'Duplicate'):
            extensions.check_collection([probe, probe])
        other = extensions.Extension('other', PROBE, ('record_double_tap',), (), {})
        with self.assertRaisesRegex(ValueError, 'multiple owners'):
            extensions.check_collection([probe, other])

    def test_the_registry_is_claims_and_actions_only(self):
        for mutate in (lambda d: d['claims'].update(bad={'label': ''}),
                       lambda d: d['actions'].update(other={'requires': 'missing'}),
                       lambda d: d.update(extensions=[]), lambda d: d.update(schema=2),
                       lambda d: d['actions'].update(bad={'event': 'missing'}),
                       lambda d: d['actions'].update(bad={'event': 'motion', 'requires': 'record_double_tap'}),
                       lambda d: d['actions'].update(bad={'exclusive': 1})):
            data = document(ROOT / extensions.PROFILE)
            mutate(data)
            with mock.patch.object(extensions, 'document', return_value=data), self.assertRaises(ValueError):
                extensions.registry()

    def test_motion_actions_need_their_callback_and_have_one_owner(self):
        with Folder() as folder:
            root = folder.declare(claims=[], actions=['monitor_input'], motion=True)
            self.assertEqual(extensions.extension_at(root).claims, ())
            root = folder.declare(claims=[], actions=['monitor_input'], motion=False)
            with self.assertRaisesRegex(ValueError, 'motion must be true'):
                extensions.extension_at(root)
        first = extensions.Extension('one', PROBE, (), ('monitor_input',), {})
        second = extensions.Extension('two', PROBE, (), ('monitor_input',), {})
        with self.assertRaisesRegex(ValueError, 'multiple owners'):
            extensions.check_collection([first, second])

    def test_a_claim_may_name_its_pages_shift_and_record(self):
        claims, _ = extensions.registry()
        self.assertEqual(extensions.claim_condition(claims['record_double_tap']),
                         '{{0}, 0u, ClaimHold::any, ClaimHold::any, false, ClaimHold::any}')
        self.assertEqual(extensions.claim_condition(dict(key=7, pages=[48, 12], shift='released')),
                         '{{48u, 12u}, 2u, ClaimHold::released, ClaimHold::any, false, ClaimHold::any}')
        self.assertEqual(extensions.claim_condition(dict(key=7, record='released')),
                         '{{0}, 0u, ClaimHold::any, ClaimHold::released, false, ClaimHold::any}')
        for good in (dict(pages=[0, 255]), dict(shift='held'), dict(shift='released'), dict(pages=[1, 2, 3, 4]),
                     dict(key=52, record='held'), dict(key=52, record='released')):
            data = document(ROOT / extensions.PROFILE)
            data['claims']['record_double_tap'].update(good)
            with self.subTest(**{k: str(v) for k, v in good.items()}), \
                    mock.patch.object(extensions, 'document', return_value=data):
                extensions.registry()
        for bad in (dict(pages=[]), dict(pages=[1, 2, 3, 4, 5]), dict(pages=[48, 48]), dict(pages=[256]),
                    dict(pages=48), dict(pages=[True]), dict(shift='any'), dict(shift=True), dict(opens='page'),
                    dict(key=52, record='any'), dict(key=52, record=True),
                    dict(record='held')):  # Record's own claim cannot ask whether Record is held
            data = document(ROOT / extensions.PROFILE)
            data['claims']['record_double_tap'].update(bad)
            with self.subTest(**{k: str(v) for k, v in bad.items()}), \
                    mock.patch.object(extensions, 'document', return_value=data), self.assertRaises(ValueError):
                extensions.registry()

    def test_a_withholding_claim_keeps_a_press_and_its_release_from_stock(self):
        claims, _ = extensions.registry()
        for name, key in (('song_page_shift_m1', 6), ('song_page_shift_m4', 9)):
            self.assertEqual((claims[name]['key'], claims[name]['pages'], claims[name]['shift'], claims[name]['withholds']),
                             (key, [48], 'held', True))
            self.assertEqual(extensions.claim_condition(claims[name]),
                             '{{48u}, 1u, ClaimHold::held, ClaimHold::any, true, ClaimHold::any}')
        # Rec + Stop, on every page: Stop with Record held and Shift released.
        stop = claims['record_stop']
        self.assertEqual((stop['key'], stop['record'], stop['shift'], stop['withholds'], 'pages' in stop),
                         (52, 'held', 'released', True, False))
        self.assertEqual(extensions.claim_condition(stop), '{{0}, 0u, ClaimHold::released, ClaimHold::held, true, ClaimHold::any}')
        self.assertFalse(claims['record_double_tap'].get('withholds'))
        # Bar tools: Play with BAR held (the bar menu open), withheld; Shift +
        # Play without it.
        self.assertEqual(extensions.claim_condition(claims['bar_menu']),
                         '{{0}, 0u, ClaimHold::any, ClaimHold::any, true, ClaimHold::held}')
        self.assertEqual(extensions.claim_condition(claims['shift_play']),
                         '{{0}, 0u, ClaimHold::held, ClaimHold::any, false, ClaimHold::released}')

        # A chord claim belongs to the router: no conditions and no withholding.
        chord = claims['metronome_checkpoint']
        for extra in (dict(withholds=True), dict(pages=[48]), dict(shift='held'), dict(record='released')):
            data = document(ROOT / extensions.PROFILE)
            data['claims']['metronome_checkpoint'] = dict(chord, **extra)
            with self.subTest(chord=str(extra)), mock.patch.object(extensions, 'document', return_value=data), \
                    self.assertRaisesRegex(ValueError, 'chord claim takes no'):
                extensions.registry()
        for mutate in (lambda c: c.update(withholds=False),                  # only true declares it
                       lambda c: c.update(withholds=1),
                       lambda c: c.update(key=10),                           # an encoder
                       lambda c: c.update(key=55)):                          # Shift
            data = document(ROOT / extensions.PROFILE)
            mutate(data['claims']['song_page_shift_m1'])
            with mock.patch.object(extensions, 'document', return_value=data), self.assertRaises(ValueError):
                extensions.registry()

    def test_a_claim_may_ask_whether_bar_is_held(self):
        for good in (dict(bar='held'), dict(bar='released')):
            data = document(ROOT / extensions.PROFILE)
            data['claims']['record_double_tap'].update(good)
            with self.subTest(**good), mock.patch.object(extensions, 'document', return_value=data):
                extensions.registry()
        for bad in (dict(bar='any'), dict(bar=True), dict(key=25, bar='held'),
                    dict(chords=[51], bar='held')):
            data = document(ROOT / extensions.PROFILE)
            data['claims']['record_double_tap'].update(bad)
            with self.subTest(**{k: str(v) for k, v in bad.items()}), \
                    mock.patch.object(extensions, 'document', return_value=data), self.assertRaises(ValueError):
                extensions.registry()

    def test_actions_match_the_runtime_bits_and_claims_are_data(self):
        # An action is SDK code: one registry entry and one runtime constant, in
        # registry order. A claim is data: a registry entry naming its key.
        header = (ROOT / extensions.RUNTIME).read_text(encoding='utf-8')
        claims, actions = extensions.registry()
        declared = re.findall(r'const u32 action_(\w+) = 1u << (\d+);', header)
        self.assertEqual(declared, [(name, str(i)) for i, name in enumerate(actions)])
        self.assertNotRegex(header, r'const u32 claim_')
        self.assertTrue(all(type(c['key']) is int for c in claims.values()))

    def test_checkpoint_permission_keeps_its_bit_without_motion(self):
        with Folder() as folder, tempfile.TemporaryDirectory() as output:
            configured = extensions.extension_at(folder.declare(
                claims=['metronome_checkpoint'], actions=['checkpoint']))
            for input_features in (False, True):
                source = extensions.generate_collection(Path(output), [configured],
                                                        input_features=input_features).read_text()
                self.assertIn('claim_keys, 7, action_claims, 6, claim_chords, claim_conditions', source)
            source = extensions.generate_extension(Path(output), configured).read_text()
            self.assertIn('sdk_extension_probe_record = {opxy::platform::extension_kind, "probe", 0x2u, 0x8u, 0x0u, ', source)

    def test_every_extension_hook_names_its_events_and_every_event_has_a_site(self):
        profile = config()
        extensions.check_profile(profile)
        self.assertEqual(extensions.events(), ['context', 'recordable_note_on', 'selected_note_off',
                                               'recording_tick', 'input_activity', 'queued_control', 'usb_host_ready', 'setting', 'sequencer_change', 'motion'])
        hook = lambda p: next(x for x in p['patches'] if x.get('events'))
        # The loop hooks are linked only with the bar_loop service (an
        # extension declaring loop_bars or play_from).
        self.assertEqual({x['address'] for x in profile['patches'] if x.get('service') == 'bar_loop'},
                         {'0x8d5ab84c', '0x8d5ab7d0', '0x8d5ac000', '0x8d5ac76e', '0x8d598038',
                          '0x8d5474ee', '0x8d546fca', '0x8d597ffc', '0x11a0aa80'})
        for mutate in (
            lambda p: hook(p).pop('events'),
            lambda p: hook(p).update(events=['note_on']),
            lambda p: hook(p).update(events=[]),
            lambda p: next(x for x in p['patches'] if not x.get('service')).update(events=['context']),
            lambda p: [x.update(events=['context']) for x in p['patches'] if x.get('events')],
        ):
            changed = copy.deepcopy(profile)
            mutate(changed)
            with self.assertRaises(ValueError):
                extensions.check_profile(changed)

    def test_the_kit_carries_text_claims_labels_and_origin(self):
        probe = extensions.extension_at(PROBE)
        [entry] = extensions.metadata([probe], {'probe': 'personal'})
        self.assertEqual(entry['origin'], 'personal')
        self.assertEqual(entry['claim_labels'], {'record_double_tap': 'Record double-tap'})
        self.assertLessEqual(len(entry['description']), extensions.TEXT_LIMITS['description'])

    def test_live_input_is_an_exclusive_optional_service(self):
        with Folder() as folder:
            with self.assertRaisesRegex(ValueError, 'live_input must be true'):
                extensions.extension_at(folder.declare(live_input=1))
            probe = extensions.extension_at(folder.declare(live_input=True))
            self.assertTrue(extensions.metadata([probe], {'probe': 'personal'})[0]['live_input'])
            collection = native.Collection([], [probe])
            self.assertEqual(set(native.object_services(collection).values()), {'extensions', 'live_input', 'input_audio', 'input_overlay', 'motion_runtime'})
            output = folder.root.parent / 'generated'
            output.mkdir()
            adapter = extensions.generate_extension(output, probe).read_text()
            self.assertIn('opxy::extensions::probe::reset_input()', adapter)
            self.assertIn('opxy::extensions::probe::process_input(stereo)', adapter)
            self.assertIn('live_input_processor = {nullptr, ', adapter)
            self.assertIn(', &live_input_processor, nullptr, nullptr, nullptr, nullptr, nullptr};', adapter)
            configured = extensions.extension_at(folder.declare(live_input={'controls': True}))
            adapter = extensions.generate_extension(output, configured).read_text()
            self.assertIn('live_input_processor = {&opxy::extensions::probe::input_controls, ', adapter)
            self.assertIn('opxy::extensions::probe::prepare_input(parameters)', adapter)
            self.assertIn('static_assert(opxy::live_input::valid_controls', adapter)
            with self.assertRaisesRegex(ValueError, 'Only one live input processor'):
                extensions.check_collection([probe, replace(probe, id='other', claims=(), actions=())])
        ordinary = native.Collection([], [extensions.extension_at(PROBE)])
        self.assertNotIn('live_input', native.object_services(ordinary).values())

    def test_fit_link_uses_input_objects_for_the_selected_extensions(self):
        plain = extensions.extension_at(PROBE)
        monitor = replace(plain, id='monitor', claims=(), actions=('monitor_input',), motion=True)
        observer = replace(plain, id='observer', claims=(), actions=(), motion=True)
        collection = native.Collection([], [plain, monitor, observer])
        runtime = 'sdk/extension_runtime.o'
        plain_runtime = 'sdk/plain/extension_runtime.o'
        stock_monitor = 'sdk/input_monitor_stock.o'
        absent_monitor = 'sdk/input_monitor_absent.o'
        for selected, expected in (
            (plain, {plain_runtime}),
            (observer, {runtime, absent_monitor}),
            (monitor, {runtime, stock_monitor}),
        ):
            with self.subTest(extension=selected.id), tempfile.TemporaryDirectory() as directory:
                with mock.patch.object(native, 'records_object'), mock.patch.object(native.subprocess, 'check_output') as link:
                    native.link(directory, {'ld': 'ld'}, config(), {}, collection, [], chosen_extensions=(selected,))
                command = link.call_args.args[0]
                self.assertEqual(set(command) & {runtime, plain_runtime, stock_monitor, absent_monitor}, expected)

    def test_extensions_reach_a_build_through_its_collection(self):
        with tempfile.TemporaryDirectory() as folder:
            listing = Path(folder) / 'collection.json'
            listing.write_text(json.dumps({'schema': 1, 'machines': [], 'extensions': [{'path': str(PROBE)}]}))
            self.assertEqual(read_collection(listing), [{'extension': str(PROBE.resolve())}])
            self.assertEqual(read_collection(None, (), [PROBE]), [{'extension': str(PROBE.resolve())}])
            profile, machines, _ = native.configuration(read_collection(listing))
        probe = extensions.extension_at(PROBE)
        self.assertEqual(list(machines), [])
        self.assertEqual(machines.extensions, (probe,))
        self.assertIn('extensions', native.selected_services(profile, machines))
        sources = native.provenance(machines)
        self.assertIn('profiles/extensions.json', sources)
        self.assertIn('extension:probe/extension.cpp', sources)
        self.assertIn(('sdk/extension_probe.o', None, 'extension:probe'), native.plan(machines))
        self.assertIn('extensions', native.active_services(config(), native.service_users(machines)))
        # A subset of the machines keeps the collection's extensions.
        self.assertEqual(native.subset(machines, []).extensions, (probe,))

    def test_motion_observer_needs_no_input_or_monitor_service(self):
        with Folder() as folder:
            observer = extensions.extension_at(folder.declare(claims=[], actions=[], motion=True))
            build = native.Collection([], [observer])
            self.assertEqual(set(native.object_services(build).values()), {'extensions', 'motion_runtime'})
            self.assertNotIn('input_monitor_stock', {step for _, _, step in native.plan(build)})
            self.assertTrue(extensions.metadata([observer], {observer.id: 'personal'})[0]['motion'])

    def test_monitor_owner_selects_audio_and_shared_menu_without_aux_takeover(self):
        from tooling.extensions import Extension
        from machine_fixtures import fixture
        from tooling.pipeline import config
        monitor = Extension('monitor', PROBE, (), ('monitor_input',), {})
        machines = native.Collection([fixture('probesynth')], [monitor])
        services = native.active_services(config(), native.service_users(machines))
        # control_keys: the queued key site the extensions share with players' Shift buttons (SDK 1.39).
        self.assertEqual(services, {'extensions', 'control_keys', 'input_monitor', 'input_audio', 'input_overlay', 'aux_menu',
                                    'motion_runtime'})
        steps = {step for _, _, step in native.plan(machines)}
        self.assertIn('input_monitor_audio', steps)
        self.assertIn('input_monitor_ui', steps)
        self.assertIn('aux_menu_hooks', steps)
        self.assertNotIn('aux_tracks', steps)
        self.assertNotIn('aux_hooks', steps)

    def test_no_extensions_means_no_extension_objects_or_service(self):
        self.assertFalse(any(step.startswith('extension:') for _, _, step in native.plan([])))
        self.assertFalse(any(name.startswith('extension:') for name in native.provenance([])))
        self.assertNotIn('extensions', native.active_services(config(), native.service_users([])))

    def test_checkpoint_permission_is_exclusive_and_not_tied_to_metronome(self):
        with Folder() as folder:
            alternate = extensions.extension_at(folder.declare(claims=['record_double_tap'], actions=['checkpoint']))
            self.assertEqual(alternate.claims, ('record_double_tap',))
            self.assertEqual(alternate.actions, ('checkpoint',))
            standard = extensions.Extension('checkpoint', PROBE, ('metronome_checkpoint',), ('checkpoint',), {})
            with self.assertRaisesRegex(ValueError, 'Checkpoint has multiple owners'):
                extensions.check_collection([alternate, standard])

    def test_checkpoint_storage_is_a_selected_capability(self):
        from dataclasses import replace
        from machine_fixtures import fixture
        extension = extensions.Extension('checkpoint', PROBE, ('metronome_checkpoint',), ('checkpoint',), {})
        synth = fixture('probesynth')
        selected = native.Collection([synth], [extension])
        self.assertIn('checkpoint', native.active_services(config(), native.service_users(selected)))
        self.assertIn(('sdk/checkpoint.o', None, 'checkpoint'), native.plan(selected))
        self.assertNotIn(('sdk/checkpoint_control.o', None, 'checkpoint_control'), native.plan(selected))
        definition = copy.deepcopy(synth.definition)
        definition['resources']['trackControl'] = dict(stateBytes=4, stateAlignment=4)
        selected = native.Collection([replace(synth, definition=definition)], [extension])
        self.assertIn(('sdk/checkpoint_control.o', None, 'checkpoint_control'), native.plan(selected))


class ExtensionCatalog(unittest.TestCase):
    def entry(self, **changes):
        entry = dict(id='capture', kind='extension', maintainer='etcetc000', status='published',
                     repository='https://github.com/etcetc000/open-xy-core-machines', tag='v1.6.0',
                     commit='a' * 40, path='extensions/capture')
        entry.update(changes)
        return {k: v for k, v in entry.items() if v is not None}

    def test_entries_have_the_machine_catalog_format(self):
        self.assertEqual(catalog.validate({'schema': 1, 'extensions': [self.entry()]}, 'extensions')[0]['id'], 'capture')
        for bad in (dict(kind='synth'), dict(id='runtime'), dict(cpu={}), dict(commit=None), dict(path='../x')):
            with self.subTest(**{k: str(v) for k, v in bad.items()}), self.assertRaises(ValueError):
                catalog.validate({'schema': 1, 'extensions': [self.entry(**bad)]}, 'extensions')
        with self.assertRaises(ValueError):  # extensions belong in their own catalog
            catalog.validate({'schema': 1, 'machines': [self.entry()]})

    def test_updates_keep_entries_and_need_no_cpu(self):
        before = [self.entry()]
        catalog.changes(before, [self.entry(commit='b' * 40, tag='v1.7.0')])
        with self.assertRaises(ValueError):
            catalog.changes(before, [])
        with self.assertRaises(ValueError):
            catalog.changes(before, [self.entry(repository='https://github.com/someone/else')])

    def test_official_extensions_are_listed_by_id(self):
        self.assertTrue(catalog.official(self.entry()))
        self.assertFalse(catalog.official(self.entry(id='echo')))
        self.assertEqual([e['id'] for e in catalog.load_extensions() if catalog.official(e)], ['capture', 'long_samples', 'aux_brain', 'multi_lfo'])
