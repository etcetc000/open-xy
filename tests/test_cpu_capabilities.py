"""Build capabilities (docs/cpu-capabilities.md): the registry, coverage, and that each CPU
capability is exactly its own edits and units, with every site stock while it is off."""
import contextlib
import copy
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import tempfile
import unittest
from tooling import platform_files
from unittest import mock

from tooling import extensions, native, settings as image_settings
from tooling.extensions import extension_at
from tooling.firmware import active_services, decode_branch, patch_active
from tooling.formats import header
from tooling.pipeline import ROOT, check_patch_boundaries, config, document
import off_path_code

REGISTRY = document(ROOT / 'profiles/extensions.json')['capabilities']


# Each CPU capability's edits (address -> kind) and the SDK units it links.
CPU = {
    'idle': ({'0x8d5116a0': 'hook', '0x8d511908': 'hook', '0x8d51c7a6': 'hook'},
             ('send_fx', 'idle_cut')),
    'block_trims': ({'0x8d511014': 'hook', '0x8d510f04': 'hook', '0x11a044e6': 'hook', '0x8d503878': 'hook',
                     '0x8d50fac4': 'hook'}, ('track_hooks', 'floor_hooks')),
    'output_slack': ({'0x8c0c6ffe': 'hook'}, ('dsp_block', 'dsp_block_hooks', 'output_slack', 'output_slack_hooks')),
    # The 193 data moves (tests/test_data_moves.py checks each against its audited site); no unit of its own.
    'fast_memory': ({p['address']: 'move' for p in config()['patches'] if p['kind'] == 'move'}, ()),
}
FIXTURES = ROOT / 'tests/fixtures/machines'


def edits_of(profile, name):
    return {p['address']: p['kind'] for p in profile['patches'] if p.get('service') == name}


def folder(test, capabilities, **fields):
    root = Path(tempfile.mkdtemp())
    test.addCleanup(shutil.rmtree, root)
    data = {'id': 'cpu_test', 'name': 'CPU test', 'description': 'Turns on CPU capabilities.',
            'claims': [], 'actions': [], 'capabilities': list(capabilities), **fields}
    (root / 'extension.json').write_text(json.dumps(data), encoding='utf-8')
    return root


class Machines(list):
    def __init__(self, *extensions_, inputs=None):
        super().__init__()
        self.extensions = extensions_
        self.inputs = inputs or {}


def firmware_with(profile):
    """Replace only the firmware profile, even in a checkout named opxy-sdk."""
    def read(path):
        return profile if path == ROOT / extensions.FIRMWARE_PROFILE else document(path)
    return mock.patch.object(extensions, 'document', read)


def registry_with(**capabilities):
    """extensions.document, answering the extension registry with these capabilities added."""
    real = document

    def fake(path):
        data = real(path)
        if Path(path).name == 'extensions.json':
            data = copy.deepcopy(data)
            data['capabilities'].update(capabilities)
        return data
    return mock.patch.object(extensions, 'document', fake)


class Registry(unittest.TestCase):
    def test_registry_validates(self):
        self.assertEqual(set(extensions.capabilities()), set(REGISTRY))
        self.assertEqual(set(extensions.build_capabilities()), {n for n, c in REGISTRY.items() if c.get('build')})

    def test_a_build_capability_needs_its_service(self):
        with registry_with(missing={'build': True}), self.assertRaises(ValueError):
            extensions.capabilities()

    def test_a_build_capabilitys_limit_edits_are_marked(self):
        """Every fixed-byte (limit) edit of a build capability carries the "build" mark, the
        profile's record that it is a build capability's. An unmarked one is refused."""
        self.assertTrue(all(p.get('build') is True for p in config()['patches']
                            if p['kind'] == 'limit' and REGISTRY.get(p.get('service'), {}).get('build')))
        for marked in (False, True):
            profile = copy.deepcopy(document(ROOT / 'profiles/opxy-1.2.1.json'))
            hook = next(p for p in profile['patches'] if p.get('service') == 'idle')
            extra = {k: v for k, v in hook.items() if k not in ('symbol', 'call')}
            extra.update(kind='limit', address='0x8d5116a8', before='0000', after='0100', length=2)
            if marked:
                extra['build'] = True
            profile['patches'].append(extra)
            with firmware_with(profile):
                if marked:
                    extensions.capabilities()
                else:
                    with self.assertRaisesRegex(ValueError, 'Invalid build capability: idle'):
                        extensions.capabilities()

    def test_an_image_capability_has_no_hooks(self):
        for name, capability in REGISTRY.items():
            if not capability.get('build'):
                self.assertTrue(all(p['kind'] not in ('hook', 'startup') for p in config()['patches']
                                    if p.get('service') == name))


class UnitCapability(unittest.TestCase):
    """fast_helpers: a build capability with no edit and no setting: declared, it chooses SDK units' sources
    (tooling/native.py UNIT_SOURCES)."""
    REAL = REGISTRY['fast_helpers']

    def test_the_registry_entry_and_the_tooling_agree(self):
        self.assertEqual(self.REAL, {'build': True, 'units': ['divide', 'memory']})
        self.assertEqual(extensions.unit_capabilities(), {'fast_helpers': ('divide', 'memory')})
        self.assertEqual(native.UNIT_SOURCES, {'fast_helpers': {'divide': 'sdk/platform/blackfin/divide_fast.s',
                                                                'memory': 'sdk/platform/blackfin/MemoryFast.cpp'}})
        self.assertEqual((native.RUNTIME_ASM, native.RUNTIME_CXX),
                         ('sdk/platform/blackfin/divide.s', 'sdk/platform/blackfin/memory.cpp'))
        self.assertEqual(edits_of(config(), 'fast_helpers'), {})
        self.assertIn('fast_helpers', extensions.build_capabilities())
        native.check_unit_sources()  # configuration() runs it on every build

    def test_the_registry_refuses_other_shapes(self):
        setting = {'label': 'Fast helpers', 'unit': '0 off, 1 on', 'minimum': 0, 'maximum': 1, 'default': 0}
        for shape in ({'build': True, 'units': ['divide'], 'setting': setting},            # a setting
                      {'build': True, 'units': []},                                         # no unit
                      {'build': True, 'units': ['divide', 'divide']},
                      {'build': True, 'units': ['divide'], 'extra': 1},
                      {'units': ['divide']}):                                               # not a build capability
            with self.subTest(shape=shape), registry_with(fast_helpers=shape), self.assertRaises(ValueError):
                extensions.capabilities()
        # A unit capability has no edit: one in the profile is refused.
        profile = copy.deepcopy(document(ROOT / 'profiles/opxy-1.2.1.json'))
        edit = copy.deepcopy(next(p for p in profile['patches'] if p.get('service') == 'load_governor'
                                  and 'choices' not in p))
        edit.update(service='fast_helpers', address='0x8d51e4f2')
        profile['patches'].append(edit)
        with firmware_with(profile):
            with self.assertRaisesRegex(ValueError, 'Invalid build capability: fast_helpers'):
                extensions.capabilities()

    def test_the_tooling_refuses_sources_the_registry_does_not_name(self):
        for sources in ({'fast_helpers': {'divide': native.UNIT_SOURCES['fast_helpers']['divide']}},
                        {**native.UNIT_SOURCES, 'other': {'memory': 'sdk/platform/blackfin/MemoryFast.cpp'}},
                        {'fast_helpers': {**native.UNIT_SOURCES['fast_helpers'],
                                          'divide': 'sdk/platform/blackfin/nothing.s'}},
                        {'fast_helpers': {'memory': 'sdk/platform/blackfin/MemoryFast.cpp',
                                          'nounit': 'sdk/platform/blackfin/divide_fast.s'}}):
            with self.subTest(sources=sources), mock.patch.object(native, 'UNIT_SOURCES', sources):
                with self.assertRaisesRegex(ValueError, 'The unit capabilities and their sources differ'):
                    native.check_unit_sources()

    def test_a_unit_no_build_step_matches_is_refused(self):
        # The names agree and the file exists: only the SDK-unit check refuses it. Without it a build that asks
        # for the capability would compile no step from the chosen source and silently link the plain one.
        source = native.UNIT_SOURCES['fast_helpers']['divide']
        with mock.patch.object(extensions, 'unit_capabilities', lambda: {'fast_helpers': ('divide', 'nounit')}), \
                mock.patch.object(native, 'UNIT_SOURCES', {'fast_helpers': {'divide': source, 'nounit': source}}):
            with self.assertRaisesRegex(ValueError, 'The unit capabilities and their sources differ'):
                native.check_unit_sources()

    def test_every_configuration_checks_the_unit_sources(self):
        # configuration(), which every compile and build runs first, refuses sources the registry does not name.
        entries = [{'path': str(ROOT / 'tests/fixtures/machines/probesynth')}]
        native.configuration(entries)
        divide = {'divide': native.UNIT_SOURCES['fast_helpers']['divide']}
        with mock.patch.object(native, 'UNIT_SOURCES', {'fast_helpers': divide}):
            with self.assertRaisesRegex(ValueError, 'The unit capabilities and their sources differ'):
                native.configuration(entries)

    def test_declaring_it_chooses_the_fast_sources(self):
        # No setting: declared, the fast sources; a build without it, the plain ones.
        self.assertEqual(native.unit_sources(Machines(), config()), {})
        e = extension_at(folder(self, ['fast_helpers']))
        self.assertEqual(native.unit_sources(Machines(e), config()), native.UNIT_SOURCES['fast_helpers'])
        cpu = extension_at(ROOT / 'extensions' / 'cpu')
        self.assertEqual(native.unit_sources(Machines(cpu), config()), native.UNIT_SOURCES['fast_helpers'])
        # An extension.json written when it had a setting still loads: the value is ignored, with a warning, so
        # even 0 cannot turn it off.
        for value in (0, 1, 2, '1'):
            with self.subTest(value=value):
                err = io.StringIO()
                with contextlib.redirect_stderr(err):
                    old = extension_at(folder(self, ['fast_helpers'], settings={'fast_helpers': value}))
                self.assertIn('ignoring settings for fast_helpers', err.getvalue())
                self.assertEqual(old.settings, {})
                self.assertEqual(native.unit_sources(Machines(old), config()), native.UNIT_SOURCES['fast_helpers'])

    def test_an_image_cannot_take_it_and_cannot_be_read_for_it(self):
        e = extension_at(folder(self, ['fast_helpers']))
        with self.assertRaisesRegex(ValueError, 'Chosen when the firmware is built.*fast_helpers'):
            image_settings.apply(b'', [e])
        # A browser kit carries it: its units' objects for each value (tooling/browser_kit.py unit_sources).
        from tooling import browser_kit
        browser_kit.refuse_adapter_capabilities([e])
        # No site: settings.built leaves it out rather than report it off (the compile report says it).
        with mock.patch.object(image_settings, 'build_capabilities', lambda: ('fast_helpers',)):
            self.assertEqual(image_settings.built(loader(bytes(range(16))), dict(stock_bytes=16, patches=[])), {})


class Coverage(unittest.TestCase):
    def test_a_capability_without_sites_in_the_profile_fails(self):
        for name in REGISTRY:
            e = extension_at(folder(self, [name]))
            extensions.check_coverage(config(), [e])
            profile = copy.deepcopy(config())
            del profile['services'][name]
            with self.assertRaisesRegex(ValueError, f'the {name} capability has no firmware sites for OP-XY OS 1.2.1'):
                extensions.check_coverage(profile, [e])


class Switches(unittest.TestCase):
    def test_each_capability_is_exactly_its_edits(self):
        for name, (sites, _units) in CPU.items():
            self.assertTrue(REGISTRY[name].get('build'), name)
            self.assertEqual(edits_of(config(), name), sites, name)

    def test_off_every_site_is_stock_and_no_unit_is_linked(self):
        services = active_services(config(), native.service_users(Machines()))
        for name, (_sites, units) in CPU.items():
            self.assertNotIn(name, services)
            for patch in config()['patches']:
                if patch.get('service') == name:
                    for profiling in (True, False):
                        self.assertFalse(patch_active(patch, services, profiling), patch['address'])
            for unit in units:
                self.assertEqual(native.UNIT_SERVICES[unit], name)
        planned = {step for _n, _m, step in native.plan(Machines())}
        self.assertFalse(planned & {u for _s, units in CPU.values() for u in units})

    def test_on_exactly_its_own_sites_and_units(self):
        for name, (sites, units) in CPU.items():
            machines = Machines(extension_at(folder(self, [name])))
            services = active_services(config(), native.service_users(machines))
            self.assertEqual(services & set(CPU), {name})
            for patch in config()['patches']:
                if patch.get('service') in CPU:
                    on = patch['service'] == name
                    self.assertEqual(patch_active(patch, services, False), on, patch['address'])
                    self.assertEqual(patch_active(patch, services, True), on and 'profiling' not in patch)
            planned = {step for _n, _m, step in native.plan(machines)}
            self.assertEqual(planned & {u for _s, us in CPU.values() for u in us}, set(units))

    def test_an_image_cannot_take_a_build_capability(self):
        e = extension_at(folder(self, ['idle']))
        with self.assertRaisesRegex(ValueError, 'Chosen when the firmware is built'):
            image_settings.apply(b'', [e])

    def test_a_browser_kit_refuses_only_what_changes_machines_code(self):
        # A kit's objects serve every selection, so it cannot carry a capability that changes every
        # machine's generated code: the registry marks those (`"adapters": true`: idle, and l2_data, whose effect
        # adapters take their buffer from the on-chip loader).
        from tooling import browser_kit
        self.assertEqual(extensions.adapter_capabilities(), ('idle', 'l2_data'))
        for shape in ({'adapters': True}, {'build': True, 'adapters': False}, {'build': True, 'units': ['divide'],
                      'adapters': True}):
            with self.subTest(shape=shape), registry_with(fast_helpers=shape, idle=shape), self.assertRaises(ValueError):
                extensions.capabilities()
        browser_kit.refuse_adapter_capabilities([extension_at(folder(self, ['long_samples', 'block_trims', 'fast_helpers']))])
        with self.assertRaisesRegex(ValueError, "change every machine's generated code.*sdk.py build.*: idle"):
            browser_kit.refuse_adapter_capabilities([extension_at(folder(self, ['idle', 'block_trims']))])
        with self.assertRaisesRegex(ValueError, "change every machine's generated code.*: l2_data"):
            browser_kit.refuse_adapter_capabilities([extension_at(folder(self, ['l2_loader', 'l2_wide', 'l2_data']))])
        # The SDK's cpu extension declares none of them, so a kit carries it whole.
        browser_kit.refuse_adapter_capabilities([extension_at(ROOT / 'extensions' / 'cpu')])

    def test_the_sdk_extensions_are_official_without_a_catalog_entry(self):
        # Independent of this checkout's git state: git's answers are given (tracked, then clean).
        import subprocess as process
        from tooling import browser_kit
        cpu = extension_at(ROOT / 'extensions' / 'cpu')
        other = extension_at(folder(self, ['long_samples']))

        def git(tracked, changed):
            def run(command, **_options):
                out = {'ls-files': 'extensions/cpu/extension.json\n' if tracked else '',
                       'status': ' M extensions/cpu/extension.json\n' if changed else ''}[command[1]]
                return process.CompletedProcess(command, 0, out, '')
            return mock.patch.object(browser_kit.subprocess, 'run', run)
        with git(True, False):
            self.assertTrue(browser_kit.sdk_extension(cpu))
            self.assertFalse(browser_kit.sdk_extension(other))
            self.assertEqual(browser_kit.extension_origins([cpu], personal=False), {'cpu': 'official'})
            self.assertEqual(browser_kit.extension_origins([cpu, other], personal=True), {'cpu': 'official', 'cpu_test': 'personal'})
            with self.assertRaisesRegex(ValueError, 'catalog machines and extensions at their pinned commits'):
                browser_kit.extension_origins([cpu, other], personal=False)
        # Untracked or changed, it is a folder like any other: no published kit takes it.
        for tracked, changed in ((False, False), (True, True)):
            with self.subTest(tracked=tracked, changed=changed), git(tracked, changed):
                self.assertFalse(browser_kit.sdk_extension(cpu))
                with self.assertRaisesRegex(ValueError, 'pinned commits'):
                    browser_kit.extension_origins([cpu], personal=False)

    def test_only_the_registry_mark_changes_generated_adapters(self):
        # For every fixture machine, the generated adapter sources with a build capability's service
        # differ from those without it exactly when the registry marks it `adapters` (idle): the mark
        # that keeps it out of browser kits is the code generation's own behavior. The effect declares a buffer
        # (l2_data changes only a buffered effect's init).
        from dataclasses import replace
        entries = [{'path': str(FIXTURES / name)} for name in
                   ('probesynth', 'probefx', 'probesample', 'probeshift', 'probesources', 'probekit21', 'probecanvas')]
        profile, machines, _definitions = native.configuration(entries)
        def buffered(m):
            definition = copy.deepcopy(m.definition)
            definition['resources']['bufferBytes'] = 65536
            return replace(m, definition=definition)
        machines = [buffered(m) if m.kind == 'effect' else m for m in machines]
        base = native.selected_services(profile, machines)

        def sources(services):
            found = {}
            with tempfile.TemporaryDirectory() as work:
                for n, m, step in native.plan(machines, profile):
                    if m is None or ':' in step:
                        continue
                    where = Path(work) / n.replace('/', '_')
                    where.mkdir(parents=True, exist_ok=True)
                    found[n] = Path(native.adapter_source(where, m, step, False, services)).read_text(encoding='utf-8')
            return found
        plain = sources(base)
        for name in extensions.build_capabilities():
            with self.subTest(capability=name):
                self.assertEqual(sources(base | {name}) != plain, bool(REGISTRY[name].get('adapters')))

    def test_sdk_py_kit_refuses_an_adapters_capability_before_building(self):
        # sdk.py kit refuses it from the collection alone, before the native build or any output.
        from tooling import browser_kit
        output = Path(tempfile.mkdtemp()) / 'kit'
        self.addCleanup(shutil.rmtree, output.parent)
        idle = folder(self, ['idle'])
        with mock.patch.object(browser_kit, 'resolve_toolchain', return_value=('tools', 'compiler')), \
                mock.patch.object(native, 'build', side_effect=AssertionError('built first')), \
                mock.patch('sys.stderr', new_callable=io.StringIO) as err, self.assertRaises(SystemExit) as exit_:
            browser_kit.main(['--personal', '--stock-os', 'os.ldr', '--out', str(output),
                              '--machine', str(FIXTURES / 'probesynth'), '--extension', str(idle)])
        self.assertEqual(exit_.exception.code, 1)
        self.assertRegex(err.getvalue(), "change every machine's generated code.*: idle")
        self.assertFalse(output.exists())

    def test_exporting_a_browser_kit_refuses_an_adapters_capability_before_writing(self):
        # browser_kit.export itself refuses, before reading the catalog or writing anything.
        from tooling import browser_kit
        output = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, output)
        machines = Machines(extension_at(folder(self, ['idle'])))
        with mock.patch.object(native, 'package_collection'),                 mock.patch.object(native, 'configuration', return_value=(config(), machines, {})),                 mock.patch.object(browser_kit, 'catalog_sources', side_effect=AssertionError('read the catalog first')):
            with self.assertRaisesRegex(ValueError, "change every machine's generated code.*: idle"):
                browser_kit.export(output, output, None, stock_catalog=b'')
        self.assertEqual(list(output.iterdir()), [])

    def test_an_image_capability_is_fixed_limit_edits(self):
        # A hook in an image capability would let an image setting reach SDK code the build did
        # not choose; the registry refuses it.
        profile = copy.deepcopy(document(ROOT / 'profiles/opxy-1.2.1.json'))
        for p in profile['patches']:
            if p.get('service') == 'long_samples':
                p['kind'] = 'hook'
                break
        with firmware_with(profile):
            with self.assertRaisesRegex(ValueError, 'Invalid capability: long_samples'):
                extensions.capabilities()


@unittest.skipUnless(off_path_code.toolchain(), 'No Blackfin toolchain')
class IdleSwitch(unittest.TestCase):
    """compile_collection generates the voice and effect adapters with their idle pieces exactly when the build
    has the idle capability (a dropped `idle=` argument would silently lose the voice idle cut)."""
    def test_the_adapters_take_their_idle_pieces_only_with_idle(self):
        import subprocess, sys
        out = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, out)
        compiler = off_path_code.toolchain()
        for idle in (False, True):
            with self.subTest(idle=idle):
                command = [sys.executable, str(ROOT / 'sdk.py'), 'compile', '--toolchain', str(compiler / 'bin'),
                           '--compiler', str(compiler), '--out', str(out / str(idle)), '--overwrite',
                           '--machine', str(ROOT / 'tests/fixtures/machines/probesynth'),
                           '--machine', str(ROOT / 'tests/fixtures/machines/probefx')]
                if idle:
                    command += ['--extension', str(folder(self, ['idle']))]
                run = subprocess.run(command, capture_output=True, text=True)
                self.assertEqual(run.returncode, 0, run.stdout[-2000:] + run.stderr[-2000:])
                voice = next((out / str(idle)).rglob('voice.cpp')).read_text(encoding='utf-8')
                self.assertEqual('sdk_idle_floor' in voice, idle)
        effects = [next((out / str(idle)).rglob('fx_object_*.cpp')).read_text(encoding='utf-8') for idle in (False, True)]
        self.assertNotEqual(effects[0], effects[1])


def loader(payload):
    """A loader image: FIRST, one data record of `payload` at 0x1000, FINAL."""
    body = header(4, 0x1000, len(payload), 0) + payload + header(0x8004, 0, 0, 0)
    return header(0x5004, 0x1000, 0, len(body)) + body


class Built(unittest.TestCase):
    """settings.built: a build capability is on in an image when every site holds its bytes."""
    def profile(self):
        edit = lambda at, before, after: dict(kind='limit', service='fast', address=hex(0x1000 + at),
                                              file_offset=hex(32 + at), length=2, before=before, after=after)
        return dict(stock_bytes=16, patches=[edit(0, '0102', 'aabb'), edit(4, '0506', 'ccdd')])

    def built(self, payload):
        with mock.patch.object(image_settings, 'build_capabilities', lambda: ('fast',)):
            return image_settings.built(loader(bytes(payload)), self.profile())

    def test_all_stock_all_built_and_partly_built(self):
        stock = [1, 2, 3, 4, 5, 6, 7, 8]
        self.assertEqual(self.built(stock), {'fast': False})
        self.assertEqual(self.built([0xaa, 0xbb, 3, 4, 0xcc, 0xdd, 7, 8]), {'fast': True})
        with self.assertRaisesRegex(ValueError, 'Capability only partly built: fast'):
            self.built([0xaa, 0xbb, 3, 4, 5, 6, 7, 8])
        with self.assertRaisesRegex(ValueError, 'Unexpected bytes at a capability site'):
            self.built([0xaa, 0xbc, 3, 4, 0xcc, 0xdd, 7, 8])


class Extensions(unittest.TestCase):
    def test_one_cpu_extension_labelled_experimental(self):
        # One CPU extension, labelled experimental, always; it carries the
        # load governor (a switch: named, it is on), the fast helpers, hot code and the on-chip loader: no settings,
        # every capability it names is on.
        self.assertEqual(sorted(p.name for p in (ROOT / 'extensions').iterdir() if p.is_dir()), ['cpu', 'dev'])
        cpu = extension_at(ROOT / 'extensions' / 'cpu')
        # idle is deprecated: not shipped in cpu (docs/cpu-capabilities.md#idle), still in the registry.
        self.assertEqual((cpu.id, cpu.text['name'], cpu.capabilities, cpu.linked, cpu.settings),
                         ('cpu', 'CPU (experimental)',
                          ('block_trims', 'output_slack', 'load_governor', 'pitch_constants',
                           'fast_helpers', 'hot_code', 'l2_loader', 'l2_wide', 'fast_memory'),
                          False, {}))
        self.assertNotIn('settings', document(ROOT / 'extensions/cpu/extension.json'))
        for key in ('description', 'note'):
            self.assertIn('experimental', cpu.text[key].lower(), key)
            self.assertNotIn('idle', cpu.text[key].lower(), key)
            self.assertNotIn('(off)', cpu.text[key], key)
        self.assertIn('Governor on', cpu.text['note'])
        for words in ('fast helpers', 'hot code', 'on-chip L2', 'all on'):
            self.assertIn(words, cpu.text['description'])
        self.assertNotIn('release_floor', cpu.capabilities)
        services = active_services(config(), native.service_users(Machines(cpu)))
        self.assertEqual(services, set(CPU) - {'idle'} | {'load_governor', 'pitch_constants', 'fast_helpers',
                                                          'hot_code', 'l2_loader', 'l2_wide',
                                                          'audio_tick'})   # the loader's tick shares its site
        # Without a plan the hot-code step cannot run (sdk.py build warns); with the collection's plan it does.
        self.assertFalse(native.hot_code_on(Machines(cpu), config()))
        self.assertTrue(native.hot_code_on(Machines(cpu, inputs={'hot_code': 'plan.json'}), config()))
        self.assertFalse({'send_fx', 'idle_cut'} & {step for _n, _m, step in native.plan(Machines(cpu))})

    def test_a_collection_may_select_a_subset_with_its_own_extension(self):
        # A collection's own settings extension in place of cpu: only what it names is on.
        subset = extension_at(folder(self, ('idle', 'block_trims')))
        services = active_services(config(), native.service_users(Machines(subset)))
        self.assertEqual(services & (set(CPU) | {'load_governor', 'fast_helpers', 'pitch_constants'}),
                         {'idle', 'block_trims'})

    def test_every_build_stops_the_gui_log_forwarding(self):
        # One data byte, in every build whatever it selects: no capability turns it on or off.
        profile = config()
        edit = next(p for p in profile['patches'] if p['address'] == '0x8400ea65')
        self.assertEqual((edit['kind'], edit['before'], edit['after']), ('limit', '01', '00'))
        self.assertNotIn('service', edit)
        self.assertNotIn('boot_log_fix', extensions.capabilities())
        self.assertTrue(patch_active(edit, set(), True) and patch_active(edit, set(), False))


@unittest.skipUnless(off_path_code.toolchain(), 'No Blackfin toolchain')
class FastHelpersLink(unittest.TestCase):
    """What each build links as its divide and memory units: the plain helpers without fast_helpers, the fast files
    with it (even from an extension.json that still sets it to 0, which is ignored), under the same object names and
    the same global symbols; the compile report names the fast sources only then. Nothing here pins the plain
    helpers' own bytes or sizes: a change to them that keeps their symbols passes."""
    def test_off_links_the_public_helpers_and_on_the_fast_ones(self):
        import re, subprocess, sys
        out = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, out)
        compiler = off_path_code.toolchain()
        objdump = next((compiler / 'bin').glob('bfin-elf-objdump*'))
        units = ('memory', 'divide')
        found = {}
        for case, setting in (('none', None), ('zero', 0), ('one', 1)):
            command = [sys.executable, str(ROOT / 'sdk.py'), 'compile', '--toolchain', str(compiler / 'bin'),
                       '--compiler', str(compiler), '--out', str(out / case), '--overwrite',
                       '--machine', str(ROOT / 'tests/fixtures/machines/probesynth')]
            if setting is not None:
                command += ['--extension', str(folder(self, ['fast_helpers'], settings={'fast_helpers': setting}))]
            run = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout[-2000:] + run.stderr[-2000:])

            def functions(path):
                table = subprocess.run([str(objdump), '-t', str(path)], capture_output=True, text=True).stdout
                return {name: int(size, 16) for size, name in
                        re.findall(r'\sg\s+F \.text\s+([0-9a-f]{8}) (\S+)$', table, re.M)}
            objects = {unit: functions(out / case / 'sdk' / (unit + '.o')) for unit in units}
            module = functions(out / case / 'module.elf')
            found[case] = (objects, module, document(out / case / 'compile-report.json').get('unit_sources'),
                           {unit: (out / case / 'sdk' / (unit + '.o')).read_bytes() for unit in units})
        # Off: no unit sources in the report. Declared, with or without an old setting of 0: the fast sources.
        self.assertEqual(found['zero'][3], found['one'][3], 'an old setting of 0 links the very objects of one of 1')
        self.assertIsNone(found['none'][2])
        self.assertEqual(found['zero'][2], native.UNIT_SOURCES['fast_helpers'])
        self.assertEqual(found['one'][2], native.UNIT_SOURCES['fast_helpers'])
        for unit in units:
            with self.subTest(unit=unit):
                # On, each unit is another object with the same global functions; both define the helpers the
                # compiler calls.
                self.assertNotEqual(found['one'][3][unit], found['none'][3][unit])
                self.assertEqual(set(found['one'][0][unit]), set(found['none'][0][unit]))
        self.assertTrue({'_memset', '_memcpy'} <= set(found['none'][0]['memory']))
        self.assertIn('___udivsi3', found['none'][0]['divide'])
        # The module links the helpers from those objects: each one's size in the module is its object's.
        for case in found:
            objects, module = found[case][:2]
            for unit in units:
                for name, size in objects[unit].items():
                    self.assertEqual(module.get(name), size, f'{case}: {name}')


class StockAddresses(unittest.TestCase):
    """Each hook reaches stock where stock's own replaced instruction did: the address that instruction calls or
    loads, decoded from its bytes (the profile's `before`), is the one the hook's unit names, in the form it uses;
    a hook that resumes stock right after the replaced bytes names that address. With a stock OS image, every CPU
    edit's `before` is checked against the image's bytes, not only the profile's own copy."""
    # address -> (unit source, the text that must name the decoded stock address there)
    TARGETS = {
        '0x8d5116a0': ('SendFx.cpp', 'OPXY_STOCK_AT(kProcessSend, {address:08x});'),
        '0x8d511908': ('SendFx.cpp', 'OPXY_STOCK_AT(kProcessSend, {address:08x});'),
        '0x8d51c7a6': ('IdleCut.cpp', 'stock<int(unsigned char*, i32*)>(OPXY_STOCK({address:08x}))(voice, output);'),
        '0x8d503878': ('floor_hooks.s', 'P2.L = stock_{address:08x}; P2.H = stock_{address:08x};\n    CALL (P2);'),
        '0x8d50fac4': ('floor_hooks.s', 'P1.L = 0x{low:04x}; P1.H = 0x{high:04x};'),
        '0x8c0c6ffe': ('dsp_block_hooks.s', 'P1 = {address:#x};\n    CALL (P1);'),
    }
    # address -> (unit source, the text that resumes stock at the address right after the replaced bytes)
    RESUMES = {
        '0x8d503878': ('floor_hooks.s', 'P1.L = stock_{address:08x}; P1.H = stock_{address:08x};\n    JUMP (P1);'),
        '0x8d50fac4': ('floor_hooks.s', 'P2.L = stock_{address:08x}; P2.H = stock_{address:08x};'),
    }

    @staticmethod
    def stock_target(patch):
        """What the replaced instruction calls (a 32-bit CALL) or loads (a 64-bit immediate load)."""
        data = bytes.fromhex(patch['before'])
        first = int.from_bytes(data[:2], 'little')
        if first & 0xfe00 == 0xe200:
            return decode_branch(int(patch['address'], 16), data[:4])[0]
        if first & 0xff00 in (0xde00, 0xda00) and len(data) == 8:
            return int.from_bytes(data[2:4], 'little') << 16 | int.from_bytes(data[4:6], 'little')
        raise AssertionError('not a call or an immediate load: ' + patch['address'])

    @staticmethod
    def text(form, address):
        return form.format(address=address, low=address & 0xffff, high=address >> 16)

    def test_each_hook_names_the_stock_address_it_replaces(self):
        hooks = {p['address']: p for p in config()['patches'] if p.get('service') in CPU and p['kind'] == 'hook'}
        checked = set()
        for address, (unit, form) in self.TARGETS.items():
            source = (ROOT / 'sdk/platform/opxy-1.2.1' / platform_files.relative(unit)).read_text(encoding='utf-8')
            want = self.text(form, self.stock_target(hooks[address]))
            with self.subTest(address=address):
                self.assertIn(want, source)
            checked.add(address)
        for address, (unit, form) in self.RESUMES.items():
            source = (ROOT / 'sdk/platform/opxy-1.2.1' / platform_files.relative(unit)).read_text(encoding='utf-8')
            after = int(address, 16) + hooks[address]['length']
            with self.subTest(resume=address):
                self.assertIn(self.text(form, after), source)
        # The others: the two jump hooks of the track mixes (tests/test_track_hooks.py: back to 8d511182, or to
        # 8d511088 for a track whose key sends its own amount) and the
        # LFO pass check, which replaces its helper call with the helper's own work (tests/test_floor_hooks.py).
        self.assertEqual(set(hooks) - checked, {'0x8d511014', '0x8d510f04', '0x11a044e6'})

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
    def test_every_edit_replaces_the_stock_image_bytes(self):
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        names = set(CPU) | {'load_governor', 'pitch_constants'}
        edits = [p for p in config()['patches'] if p.get('service') in names]
        self.assertGreaterEqual(len(edits), 10)
        for p in edits:
            offset = int(p['file_offset'], 16)
            with self.subTest(address=p['address']):
                self.assertEqual(data[offset:offset + p['length']].hex(), p['before'])


class DataLayout(unittest.TestCase):
    """fast_memory's decisions outside its edits: what the loader fills and where the data symbols point."""
    def test_the_loader_fills_the_moved_ranges_only_with_the_capability(self):
        from tooling import data_moves
        profile = config()
        self.assertEqual(data_moves.build_fills(profile, {'block_trims'}), [])
        self.assertEqual(data_moves.build_fills(profile, {'fast_memory'}), data_moves.fill_records(profile))
        self.assertEqual(len(data_moves.fill_records(profile)), 2)

    def test_assemble_adds_the_moves_fills_exactly_with_fast_memory(self):
        # A synthetic stock image (FIRST, a zero fill over the module reservation, one data record,
        # FINAL) assembled with and without the capability: the fill records follow the services,
        # and the image still restores to stock byte for byte.
        from tooling import data_moves, firmware
        from tooling.formats import ldr
        payload = bytes(range(32))
        body = header(0x0104, 0x8d000000, 0x10000, 0) + header(4, 0x1000, len(payload), 0) + payload + header(0x8004, 0, 0, 0)
        stock = header(0x5004, 0x1000, 0, len(body)) + body
        profile = dict(stock_sha256=hashlib.sha256(stock).hexdigest(), stock_bytes=len(stock), reserved_bytes=0x100,
                       module_base=0x8d000000, patches=[], stock_records=4, heap_fill_base=0x8d000000,
                       heap_fill_bytes=0x10000, data_moves=copy.deepcopy(config()['data_moves']))
        module = bytes(range(1, 5)) * 8
        for services, fills in ((set(), []), ({data_moves.SERVICE}, data_moves.fill_records(profile))):
            with self.subTest(services=services):
                image = firmware.assemble(stock, module, profile, profile, 0, services)
                records = ldr(image)
                added = [(r['target'], r['count']) for r in records if r['fill'] and r['target'] != 0x8d000000]
                self.assertEqual(added, fills)
                self.assertEqual(len(records), 5 + len(fills))

    def test_every_link_defines_the_data_symbols_where_its_selection_keeps_the_data(self):
        # The SDK names stock data through link-time symbols (sdk/platform/opxy-1.2.1/runtime/Stock.hpp): a
        # link with fast_memory places them where the moves put the data, any other at stock's addresses.
        from tooling import data_moves
        for capabilities, moved in (([], False), (['block_trims'], False), (['fast_memory'], True)):
            machines = native.Collection([], [extension_at(folder(self, capabilities))] if capabilities else [])
            commands = []
            run = lambda command, **_options: commands.append(command)
            with mock.patch.object(native, 'records_object'), mock.patch.object(native.subprocess, 'check_output', run):
                native.link(tempfile.mkdtemp(), {'ld': 'ld'}, config(), {}, machines, [])
            defined = dict(a[len('--defsym='):].split('=') for a in commands[0] if a.startswith('--defsym='))
            want = data_moves.symbols(config(), {'fast_memory'} if moved else set())
            with self.subTest(capabilities=capabilities):
                self.assertEqual({k: int(defined[k], 16) for k in want}, want)
                self.assertEqual(defined['stock_fx1_bus'], '0x11906140' if moved else '0x84caa140')

    def test_the_deprecated_idle_is_refused_beside_it(self):
        # idle's send hook (SendFx.cpp) reads moved data at stock's addresses.
        e = extension_at(folder(self, ['idle', 'fast_memory']))
        with self.assertRaisesRegex(ValueError, 'fast_memory and the deprecated idle cannot be built together'):
            native.configuration([{'path': str(FIXTURES / 'probesynth')}, {'extension': str(e.root)}])


class LinkOrder(unittest.TestCase):
    def test_no_capability_changes_the_pinned_layout(self):
        # The module links in the base's order and layout: the linker script is the one the firmware profile
        # pins (its linker_sha256, which the build checks), and no capability names it among its edits,
        # units or unit sources.
        profile = document(ROOT / 'profiles/opxy-1.2.1.json')
        self.assertEqual(hashlib.sha256((ROOT / native.LINKER).read_bytes()).hexdigest(), profile['linker_sha256'])
        names = set(off_path_code.cpu_capabilities(ROOT))
        self.assertFalse([p for p in profile['patches'] if p.get('service') in names and 'linker' in json.dumps(p)])
        owned = [s for chosen in native.UNIT_SOURCES.values() for s in chosen.values()]
        owned += [u for u, service in native.UNIT_SERVICES.items() if service in names]
        self.assertFalse([o for o in owned if Path(o).suffix == '.ld' or Path(o).name == Path(native.LINKER).name])


if __name__ == '__main__':
    unittest.main()
