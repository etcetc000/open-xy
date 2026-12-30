"""Private-fixture package verifier attack tests; never write a device or original package.

The CLI's real independent compile is exercised by build/verify. These tests
cache that known-good compiler output and isolate the package comparison logic,
so each corruption need not launch the compiler again.
"""
import ast
import copy
import json
import os
from pathlib import Path
import shutil
import struct
import tempfile
from types import SimpleNamespace
import unittest

from tooling.adapters import aux_preset_files, catalog_entry
from unittest.mock import patch

from tooling import native
from tooling.native.artwork import own_artwork
from tooling.adapters import preset_files
from tooling.firmware import hook_symbol
from tooling.formats import elf32, elf_sections, sha
from tooling.machines import sample_path
from tooling.pipeline import document, read, save_json


def display_names(machines):
    """Installed assets exclude device artwork and include any custom M2 page."""
    for m in machines:
        if own_artwork(m):
            yield m.native_name
        if 'envelopeDisplay' in m.definition['resources']:
            yield m.native_name + '_env'


# The build capabilities whose units a machine's own objects reach in a build that selects them: idle only.
# Every effect's init records itself in the send hook's table (SendBus.hpp), and the adapters write that only
# in a build that selected idle, the only builds that link it. Any other selected capability stays outside every
# machine's uses, so a machine object that reached its units fails test_service_hooks.
MACHINE_CAPABILITIES = frozenset({'idle'})


def machine_capability_uses(extensions):
    """The capabilities the build's settings extensions select that count as each machine's use."""
    return {c for e in extensions for c in e.capabilities} & MACHINE_CAPABILITIES


def kit_reads_tone_offset(service, symbol, machine_uses, selection_uses):
    """Only a player enables tone_voices. A kit can read the offset when that player is present."""
    return (service == 'tone_voices' and symbol == 'sdk_tone_voice_offset' and
            'kitTonePitch' in machine_uses and 'tonePitch' in selection_uses)


def object_symbols(data):
    """(defined global names, undefined names) of a relocatable ELF32 object."""
    headers = [h for _at, h in elf_sections(data)]
    defined, undefined = set(), set()
    for h in headers:
        if h[1] != 2:  # SHT_SYMTAB
            continue
        strings = headers[h[6]]
        for at in range(h[4], h[4] + h[5], 16):
            index, _value, _size, info, _other, section = struct.unpack_from('<IIIBBH', data, at)
            end = data.index(b'\0', strings[4] + index)
            name = data[strings[4] + index:end].decode('ascii')
            if name and section == 0:
                undefined.add(name)
            elif name and info >> 4 in (1, 2):  # global or weak
                defined.add(name)
    return defined, undefined


@unittest.skipUnless(os.environ.get('OPXY_TEST_NATIVE_PACKAGE') and os.environ.get('OPXY_TEST_STOCK_OS') and
                     os.environ.get('OPXY_TEST_STOCK_CONTENT'), 'Private package and stock inputs not supplied')
class PackageVerification(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.package = Path(os.environ['OPXY_TEST_NATIVE_PACKAGE']).resolve()
        cls.stock = read(Path(os.environ['OPXY_TEST_STOCK_OS']))
        cls.catalog = read(Path(os.environ['OPXY_TEST_STOCK_CONTENT']) / 'op1_factory.json')
        cls.module = read(cls.package / 'analysis/module.bin')
        cls.report = document(cls.package / 'analysis/compile-report.json')
        cls.elf = read(cls.package / 'analysis/module.elf')
        # A hardware-profiling package's late-block counter, as its manifest records it (native.verification).
        manifest = document(cls.package / 'manifest.json')
        late = manifest.get('late_blocks', False)
        cls.mix = manifest.get('benchmark_mix', False)
        # A release kit can contain only the loader base. Its services still own their hooks
        # even when the collection contains no built-in machines.
        cls.patch_profile, cls.machines, _definitions = native.configuration(
            native.package_collection(cls.package), native.package_layout(cls.package), native.package_memory(cls.package),
            late=late, loader_base=native.package_loadable_base(cls.package),
            loadable=manifest.get('loadable', {}).get('machines', ()))
        # A collection larger than the module links only what fits (native.linked_machines).
        cls.linked = native.linked_in(cls.machines, cls.report)
        cls.patch_profile['patches'] = cls.report['patches']

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='opxy-tamper-')
        self.addCleanup(self.temporary.cleanup)
        self.copy = Path(self.temporary.name) / 'package'
        shutil.copytree(self.package, self.copy)

    def fresh_compile(self, directory, *_args, **_options):
        (directory / 'module.elf').write_bytes(self.elf)
        return self.module, copy.deepcopy(self.report), copy.deepcopy(self.patch_profile)

    def verify(self):
        with patch.object(native, 'compile_collection', self.fresh_compile):
            options = [Path('unused-mocked-toolchain')] * 2
            return native.verification(self.stock, self.catalog, self.copy, *options)

    def change_hash(self, name):
        manifest = document(self.copy / 'manifest.json')
        manifest['files'][name] = sha(read(self.copy / name))
        save_json(self.copy / 'manifest.json', manifest)

    def test_original_fixture_verifies(self):
        result = self.verify()
        self.assertTrue(result['fresh_source_rebuild_matches'])
        self.assertFalse(result['hardware_tested'])

    def test_verification_requires_the_original_build_platform(self):
        name = 'analysis/compile-report.json'
        other = 'windows-x86_64' if self.report['host'] == 'darwin-arm64' else 'darwin-arm64'
        save_json(self.copy / name, dict(self.report, host=other))
        self.change_hash(name)
        with patch.object(native, 'compile_collection') as compile_collection, self.assertRaisesRegex(
                ValueError, 'original build platform'):
            native.verification(self.stock, self.catalog, self.copy, None, None)
        compile_collection.assert_not_called()

    def test_malformed_compile_report_is_rejected(self):
        name = 'analysis/compile-report.json'
        save_json(self.copy / name, [])
        self.change_hash(name)
        with self.assertRaisesRegex(ValueError, 'Unexpected compile report'):
            self.verify()

    def test_profiling_mode_is_part_of_verified_provenance(self):
        path = self.copy / 'manifest.json'
        manifest = document(path)
        original = manifest['profiling']
        for value in (not original, None, 0, 1, 'off'):
            with self.subTest(profiling=value):
                manifest['profiling'] = value
                save_json(path, manifest)
                with self.assertRaises(ValueError):
                    self.verify()

    def test_profiling_hooks_match_mode_and_stay_in_platform_unit(self):
        symbols, _undefined = object_symbols(read(self.package / 'analysis/sdk/profiling.o'))
        services, owner_of = native.object_services(self.machines), self.owners()
        for edit in self.report['patches']:
            if edit.get('profiling') is False:
                if 'service' in edit:
                    # A service's own bypass without profiling (block_trims: sdk_track_mix) lives in that
                    # service's units and is applied only when the service is; a package without that
                    # service does not link the symbol at all.
                    active = edit['service'] in self.report['services']
                    if active:
                        self.assertEqual(services.get(owner_of[edit['symbol']]), edit['service'], edit['symbol'])
                    else:
                        self.assertNotIn(edit['symbol'], owner_of, edit['symbol'])
                else:
                    self.assertIn(edit['symbol'], symbols)
                    active = True
                self.assertEqual(edit['after'] == edit['before'], self.report['profiling'] or not active, edit['symbol'])

    def owners(self):
        """Symbol -> the package object defining it."""
        owner_of = {}
        for name in self.report['objects']:
            defined, _undefined = object_symbols(read(self.package / 'analysis' / name))
            owner_of.update(dict.fromkeys(defined, name))
        return owner_of

    def test_service_hooks_live_in_their_units_and_only_their_users_reach_them(self):
        services = native.object_services(self.machines, self.patch_profile)
        # A build capability a settings extension selects counts as each machine's use only if it is one of
        # MACHINE_CAPABILITIES (idle); no other service is added to a machine's uses.
        chosen = machine_capability_uses(native.extensions_of(self.machines))
        uses = {m.id: set(native.service_users([m])) | chosen for m in self.machines}
        # A linked extension's own object (sdk/extension_<id>.o, no machine owner) uses what that extension adds to
        # the build's users: 'extension' and the capabilities it declares (sampleStudio, master_filter, ...).
        alone = set(native.service_users(native.subset(self.machines, list(self.machines), [])))
        extension_uses = {f'sdk/extension_{e.id}.o':
                          set(native.service_users(native.subset(self.machines, list(self.machines), [e]))) - alone
                          for e in native.linked_extensions(self.machines)}
        owner_of, needs = {}, {}
        for name, owner in self.report['objects'].items():
            defined, undefined = object_symbols(read(self.package / 'analysis' / name))
            owner_of.update(dict.fromkeys(defined, name))
            needs[name] = (owner, undefined)
        for patch in self.report['patches']:
            # Service hooks call into their service's units; service text edits call nothing. A
            # site several services share enters the handler of the first of them the build has.
            if patch.get('service') and patch['kind'] == 'hook' and patch['after'] != patch['before']:
                symbol = hook_symbol(patch, set(self.report['services']))
                expected = next((s for s in patch.get('symbols', {}) if s in self.report['services']), patch['service'])
                self.assertEqual(services.get(owner_of[symbol]), expected, symbol)
        # Only a service's own units and machines of the kinds or features it serves may use its symbols.
        users = self.patch_profile['services']
        # The entry points the SDK resolves to a fallback when their service is not linked
        # (native.service_fallbacks): the build-wide shared SDK units may name them.
        fallbacks = {(service, symbol) for service, table in native.service_fallbacks(set(users)).items()
                     for symbol in table}
        # Benchmark.cpp borrows the effect buffer for a run. Only the optional mixed
        # workload in BenchmarkMix.hpp can request placement of a group of machines.
        benchmark_imports = set()
        if 'l2_data' in self.report['services']:
            benchmark_imports.update(('sdk_l2_data_borrow', 'sdk_l2_data_return', 'sdk_l2_data_case', 'sdk_l2_effects'))
        if self.mix and 'l2_loader' in self.report['services']:
            benchmark_imports.add('sdk_l2_mix_load')
        for name, (owner, undefined) in needs.items():
            for symbol in undefined:
                service = services.get(owner_of.get(symbol))
                if name == 'sdk/benchmark.o' and symbol in benchmark_imports:
                    self.assertIsNone(owner)
                    self.assertEqual(service, 'l2_loader', symbol)
                    continue
                if (name, symbol, service) == ('sdk/screen_order.o', 'sdk_input_monitor_frame', 'input_overlay'):
                    # Screen order is shared. Selections without the overlay link its no-op fallback.
                    self.assertEqual(native.service_fallbacks({service})[service][symbol], 'kit_absent')
                    continue
                if service and name not in services:
                    if owner is None and (service, symbol) in fallbacks:
                        continue
                    # Startup and synth controls are compiled for the whole selection.
                    selection = (name == 'sdk/startup.o' or
                                 (name == 'sdk/synth_controls.o' and service == 'stock_voices'))
                    user = (set(native.service_users(self.machines)) if selection else
                            extension_uses[name] if name in extension_uses else uses.get(owner, set()))
                    if owner is not None and kit_reads_tone_offset(service, symbol, user, alone):
                        # Without a pitch provider the same kit must resolve this read to zero.
                        self.assertEqual(native.service_fallbacks({'kit_tone'})[service][symbol], 'kit_absent')
                        continue
                    self.assertTrue(user & set(users[service]), (name, symbol))

    def test_only_curated_engines_are_linked_and_added_to_stock_content(self):
        _, symbols = elf32(self.elf)
        for m in self.linked:
            suffix = '_player' if m.kind == 'player' else '_fx_factory' if m.kind == 'effect' else '_factory'
            self.assertIn(m.prefix + suffix, symbols)
        factories = {name for name in symbols if name.endswith('_factory')}
        self.assertEqual(factories, {m.prefix + ('_fx_factory' if m.kind == 'effect' else '_factory')
                                     for m in self.linked if m.kind != 'player'})
        original = json.loads(self.catalog)
        current = json.loads((self.package / 'candidate/content/op1_factory.json').read_bytes())
        # Machines that take over aux tracks are chosen there, not in these lists.
        for key, kinds in (('engine_types', ('synth', 'drum', 'sample')), ('fx_types', ('effect',)), ('seq_types', ('player',))):
            names = [m.native_name for m in self.linked if m.kind in kinds and catalog_entry(m)]
            cut = len(original[key])
            self.assertEqual(current[key][:cut], original[key])
            self.assertEqual([e['type'] for e in current[key][cut:]], names)
        displays = list(display_names(self.linked))
        displays += [Path(e.master_filter['artwork']).stem for e in native.extensions_of(self.linked) if e.master_filter]
        presets = {path for m in self.linked for path in preset_files(m)}
        files = {p.relative_to(self.package / 'candidate').as_posix()
                 for p in (self.package / 'candidate').rglob('*') if p.is_file()}
        presets |= {path for m in self.linked for path in aux_preset_files(m)}
        # A sample engine's own samples (SDK 1.10), as its collection folder declares them; nothing else.
        samples = {sample_path(m.id, name) for m in self.linked for name in (m.samples or {})}
        # A Sample Studio extension's screen artwork (native.prepare_assets).
        studio = {native.SAMPLE_STUDIO_ASSET} if any(e.sample_studio for e in native.extensions_of(self.linked)) else set()
        self.assertEqual(files, {'os.ldr', 'content/op1_factory.json'} | {f'content/display/{n}.svg' for n in displays} |
                         presets | samples | studio)

    def test_changed_os_elf_module_and_asset_fail_even_with_new_hash(self):
        names = ['candidate/os.ldr', 'analysis/module.elf', 'analysis/module.bin', 'candidate/content/op1_factory.json',
                 *(f'candidate/content/display/{name}.svg' for name in display_names(self.linked))]
        names += ['candidate/content/display/' + Path(e.master_filter['artwork']).name
                  for e in native.extensions_of(self.linked) if e.master_filter]
        names += [f'candidate/{path}' for m in self.linked for path in preset_files(m)]
        if any(e.sample_studio for e in native.extensions_of(self.linked)):
            names.append('candidate/' + native.SAMPLE_STUDIO_ASSET)
        for name in names:
            with self.subTest(name=name):
                path = self.copy / name
                original = path.read_bytes()
                changed = bytearray(original); changed[len(changed) // 2] ^= 1
                path.write_bytes(changed); self.change_hash(name)
                with self.assertRaises(ValueError): self.verify()
                path.write_bytes(original); self.change_hash(name)

    def test_false_hardware_and_native_provenance_fail(self):
        cases = (('verification.json', 'hardware_tested'),
                 ('analysis/compile-report.json', 'hardware_tested'))
        for name, key in cases:
            with self.subTest(name=name):
                path = self.copy / name; original = path.read_bytes()
                value = json.loads(original); value[key] = True; save_json(path, value)
                if name.startswith('analysis/'):
                    self.change_hash(name)
                with self.assertRaises(ValueError): self.verify()
                path.write_bytes(original)
                if name.startswith('analysis/'):
                    self.change_hash(name)

    def test_additional_deployment_file_and_manifest_escape_fail(self):
        (self.copy / 'candidate/bootloader.ldr').write_bytes(b'not deployment evidence')
        with self.assertRaises(ValueError): self.verify()
        (self.copy / 'candidate/bootloader.ldr').unlink()
        manifest = document(self.copy / 'manifest.json')
        manifest['files']['../outside'] = '0' * 64
        save_json(self.copy / 'manifest.json', manifest)
        with self.assertRaises(ValueError): self.verify()



class KitToneAccess(unittest.TestCase):
    def test_only_declared_kits_can_read_the_offset_from_a_selected_provider(self):
        kit = {'kitTonePitch'}
        both = kit | {'tonePitch'}
        symbol = 'sdk_tone_voice_offset'
        self.assertTrue(kit_reads_tone_offset('tone_voices', symbol, kit, both))
        self.assertFalse(kit_reads_tone_offset('tone_voices', symbol, set(), both))
        self.assertFalse(kit_reads_tone_offset('tone_voices', symbol, kit, kit))
        self.assertFalse(kit_reads_tone_offset('tone_pitch', symbol, kit, both))
        self.assertFalse(kit_reads_tone_offset('tone_voices', 'sdk_tone_receive_hook', kit, both))


class CapabilityUses(unittest.TestCase):
    """The service-reach rule's capability uses (no package needed)."""

    def test_only_idle_counts_as_a_machines_use(self):
        every = SimpleNamespace(capabilities=('boot_log_fix', 'idle', 'block_trims', 'output_slack', 'load_governor',
                                              'pitch_constants', 'fast_helpers'))
        self.assertEqual(machine_capability_uses([every]), {'idle'})
        # A capability outside the list is refused as a machine's use, selected or not.
        for capability in ('boot_log_fix', 'block_trims', 'output_slack', 'load_governor', 'pitch_constants', 'fast_helpers',
                           'anything'):
            with self.subTest(capability=capability):
                self.assertEqual(machine_capability_uses([SimpleNamespace(capabilities=(capability,))]), set())
        self.assertEqual(machine_capability_uses([]), set())
        self.assertEqual(MACHINE_CAPABILITIES, {'idle'})

    def test_the_rule_takes_its_capability_uses_from_the_helper(self):
        """The call site, not only the helper: the service-reach rule adds exactly
        machine_capability_uses(...) to each machine's uses and reads no extension's capabilities itself, so a
        wider filter written back into the rule (every selected capability) fails here, without a package."""
        tree = ast.parse(Path(__file__).read_text(encoding='utf-8'))
        rule, = [node for node in ast.walk(tree) if isinstance(node, ast.FunctionDef) and
                 node.name == 'test_service_hooks_live_in_their_units_and_only_their_users_reach_them']
        calls = [node for node in ast.walk(rule) if isinstance(node, ast.Call) and
                 isinstance(node.func, ast.Name) and node.func.id == 'machine_capability_uses']
        self.assertEqual(len(calls), 1, 'the rule asks machine_capability_uses once')
        assigned = [node for node in ast.walk(rule) if isinstance(node, ast.Assign) and node.value is calls[0]]
        self.assertEqual([t.id for node in assigned for t in node.targets], ['chosen'])
        self.assertFalse([node for node in ast.walk(rule) if isinstance(node, ast.Attribute) and
                          node.attr == 'capabilities'], 'the rule reads capabilities only through the helper')
        uses = [node for node in ast.walk(rule) if isinstance(node, ast.Assign) and
                [t.id for t in node.targets if isinstance(t, ast.Name)] == ['uses']]
        self.assertEqual(len(uses), 1)
        self.assertIn('chosen', {n.id for n in ast.walk(uses[0].value) if isinstance(n, ast.Name)})

if __name__ == '__main__':
    unittest.main()
