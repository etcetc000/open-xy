"""Part 4: Startup loader base in native builds, release kits, and the browser linker.

Verifies:
- Byte-for-byte ELF parity between bfin-elf-as and builder/core.mjs for empty machine_records.o
  and sdk/loadable_records.o (occupied engine/page bitmasks, export bindings, offered capabilities,
  L2 support flag, and searched-table row budget/space).
- Native (sdk.py build --loader-base) vs browser (builder/core.mjs linkKit + patchFirmware) exact
  os.ldr byte parity, with standard and with full memory, for:
    1. empty loader base (0 built-ins, no L2),
    2. mixed non-synth loader base WITH L2 extension,
    3. mixed non-synth loader base WITHOUT L2 extension.
- Never installing anything below content/ for the loader or its synths (the base serves the generic page and
  each .xymod's content itself): stock's catalog stays stock's.
- Synth-selection invariance (0 synths vs two disjoint .xymod selections produce byte-identical
  os.ldr) and clean rejection of missing artifacts, unmet service needs, and interface mismatches.
"""
import dataclasses
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest

from browser_kit_export_support import KitExport, needs_tools, stock_os
from off_path_code import FIXTURES, toolchain
from test_divide import blackfin_compiler
from tooling import native, records
from tooling.formats import sha
from tooling.loadable import loader_source, xymod
from tooling.machines import FIXED_NUMBERS, site_reserved
from tooling.memory import memory_profile
from tooling.pipeline import ROOT, config


VERIFY_LOADER_BASE = r'''
import {readFileSync, writeFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, buildAssets, readLayout, planLoadableBuild, validateLoadableSelection, fullMemoryKit, recoverFirmware, sha256} from './builder/core.mjs';

const spec = JSON.parse(readFileSync(process.argv[1], 'utf8'));
const opened = await openKit(JSON.parse(readFileSync(spec.kitFile, 'utf8')));
const kit = spec.memory === 'full' ? fullMemoryKit(opened) : opened;
const stock = new Uint8Array(readFileSync(spec.stockFile));
const catalog = new Uint8Array(readFileSync(spec.catalogFile));
const layout = spec.layoutFile ? readLayout(kit, JSON.parse(readFileSync(spec.layoutFile, 'utf8'))).machines : null;

const artifacts = spec.packagesDir ? Object.fromEntries(
  (kit.packages?.packages ?? []).map(p => [p.file, new Uint8Array(readFileSync(`${spec.packagesDir}/${p.file}`))])
) : null;

const plan = await planLoadableBuild(kit, {
  selection: spec.selection,
  loadable: spec.loadable ?? [],
  layout,
  extensions: spec.extensions ?? [],
  settings: spec.settings ?? {},
  artifacts,
});
const firmware = await patchFirmware(kit, plan.linked, stock, {profiling: spec.profiling === true, settings: spec.settings ?? {}});
const assets = await buildAssets(kit, spec.selection, catalog, plan.linked.numbers, {}, spec.extensions ?? [], {loadablePackages: plan.xymods ?? []});

if (spec.outPrefix) {
  writeFileSync(spec.outPrefix + '.bin', plan.linked.module);
  writeFileSync(spec.outPrefix + '.ldr', firmware);
}
const exportAddrs = Object.fromEntries(kit.loader.exports.map((e, i) => {
  const sym = plan.linked.loader.exports[i];
  return [e.name, plan.linked.globals.get(sym) ?? plan.linked.aliases.get(sym)];
}));
const result = {
  module_sha256: await sha256(plan.linked.module),
  os_sha256: await sha256(firmware),
  has_xymod_svg: Object.hasOwn(assets, 'content/display/xymod.svg'),
  xymod_svg_sha256: assets['content/display/xymod.svg'] ? await sha256(assets['content/display/xymod.svg']) : null,
  asset_paths: Object.keys(assets).sort(),
  op1_factory_sha256: await sha256(assets['content/op1_factory.json']),
  loader: plan.linked.loader,
  exports: exportAddrs,
  packages: plan.packages.map(p => p.id),
  recovered_memory: (await recoverFirmware(opened, firmware)).memory,
  services: [...plan.linked.services].sort(),
};

if (spec.checkRejections) {
  const rejected = {};
  const expectFail = async (label, fn) => {
    try { await fn(); throw new Error('expected rejection for ' + label); }
    catch (error) { rejected[label] = error.message; }
  };
  await expectFail('missing_pkg', () => validateLoadableSelection(kit, plan.linked, ['nonexistent'], artifacts));
  if (kit.packages?.packages?.length) {
    const first = kit.packages.packages[0];
    await expectFail('missing_artifact', () => validateLoadableSelection(kit, plan.linked, [first.id], {}));
    const badHash = {...artifacts, [first.file]: new Uint8Array(first.bytes)};
    await expectFail('bad_sha256', () => validateLoadableSelection(kit, plan.linked, [first.id], badHash));
    const badIfaceKit = {...kit, packages: {...kit.packages, packages: [{...first, interface: '999.0', imports: {'open-xy': '999.0'}}]}};
    await expectFail('bad_interface', () => validateLoadableSelection(badIfaceKit, plan.linked, [first.id], artifacts));
    const unmetNeedKit = {...kit, packages: {...kit.packages, packages: [{...first, needs: ['content.someday']}]}};
    await expectFail('unmet_need', () => validateLoadableSelection(unmetNeedKit, plan.linked, [first.id], artifacts));
  }
  result.rejected = rejected;
}

console.log(JSON.stringify(result));
'''


class LoaderRecordsParity(unittest.TestCase):
    def test_prepare_assets_installs_only_stocks_catalog_for_a_zero_synth_loader_base(self):
        profile = config()
        catalog = (native.STOCK_CONTENT / 'op1_factory.json').read_bytes()
        machines = native.Collection([], (), {native.LOADABLE_BASE: True})
        self.assertEqual(native.prepare_assets(catalog, profile, machines), {'content/op1_factory.json': catalog})

    def test_js_settings_merge_agrees_with_python_contract(self):
        from tooling import contract
        cases = [
            ('missing', None, ['additive', 'gem']),
            ('existing_preserve',
             b'{"schema":"open-xy.settings","schema_version":1,"extra":true,"modules":{"additive":{"enabled":true,"tag":"keep"}},"options":{"foo":1}}\n',
             ['gem']),
            ('already_enabled',
             b'{"schema":"open-xy.settings","schema_version":1,"modules":{"additive":{"enabled":true}},"options":{}}\n',
             ['additive']),
            ('too_new',
             b'{"schema":"open-xy.settings","schema_version":2,"modules":{},"options":{}}\n',
             ['additive']),
            ('invalid_dup_key',
             b'{"schema":"open-xy.settings","schema_version":1,"a":1,"a":2}\n',
             ['additive']),
            ('invalid_oversize',
             b'x' * (contract.JSON_BYTES + 1),
             ['additive']),
        ]
        payload = [dict(name=n, raw=None if d is None else d.decode('latin1'), enable=e) for n, d, e in cases]
        script = r'''
import {readFileSync} from 'node:fs';
import {parseSettings, mergeSettings} from './builder/core.mjs';
const cases = JSON.parse(readFileSync(0, 'utf8'));
const enc = s => Uint8Array.from(s, c => c.charCodeAt(0));
const dec = b => b === null ? null : Buffer.from(b).toString('base64');
const out = {};
for (const c of cases) {
  const bytes = c.raw === null ? null : enc(c.raw);
  const parsed = parseSettings(bytes);
  const mergedAdditive = mergeSettings(bytes, c.enable);
  const mergedSync = mergeSettings(bytes, c.enable, {packaged: ['additive', 'gem']});
  out[c.name] = {
    how: parsed.how, enabled: parsed.enabled, options: parsed.options,
    additive: dec(mergedAdditive), sync: dec(mergedSync),
  };
}
console.log(JSON.stringify(out));
'''
        result = subprocess.run(['node', '--input-type=module', '-e', script], input=json.dumps(payload),  # past Windows' command line
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        js = json.loads(result.stdout)
        import base64
        for name, raw, enable in cases:
            py_en, py_opt, py_how = contract.settings(raw)
            self.assertEqual(js[name]['how'], py_how, name)
            self.assertEqual(js[name]['enabled'], py_en, name)
            self.assertEqual(js[name]['options'], py_opt, name)
            py_merged = contract.merge_settings(raw, enable)
            js_merged = None if js[name]['additive'] is None else base64.b64decode(js[name]['additive'])
            self.assertEqual(js_merged, py_merged, name)
            if name == 'existing_preserve':
                sync_doc = json.loads(base64.b64decode(js[name]['sync']).decode('utf-8'))
                self.assertEqual(sync_doc['options'], {'foo': 1})
                self.assertTrue(sync_doc['extra'])
                self.assertEqual(sync_doc['modules']['additive'], {'enabled': False, 'tag': 'keep'})
                self.assertEqual(sync_doc['modules']['gem'], {'enabled': True})

    def test_seeding_numbers_matches_contract_python(self):
        from test_loadable import Contract
        from tooling import contract
        held = contract.write_state({'gem': (70, 71), 'mine': (41, 72)}, {'mine': (0x123abcd, 'crashed')})
        full = contract.write_state({f'm{i}': (i + 1, i + 1) for i in range(200)}, {})
        numbers = {'gem': (40, 90), 'additive': (42, 91), 'clash': (41, 95), 'twin': (42, 96), 'fx': (8, 97, 'effect'),
                   'np': (41, 98, 'player'), 'np2': (41, 99, 'player'), 'shared': (42, 100, 'effect'),
                   'stock': (8, None, 'effect'), 'paged': (43, 71), 'stock2': (61, None, 'effect')}
        numbers = {id: contract.Numbers(*n) for id, n in numbers.items()}
        pools = contract.write_state({'fx': contract.Numbers(8, 97, 'effect'), 'np': contract.Numbers(8, 98, 'player')}, {})
        cases = [None, held, full, b'broken', held.replace(b'"schema_version": 1', b'"schema_version": 2'),
                 held.replace(b'"mine"', b'"gem"', 1), held.replace(b'41', b'70'), held.replace(b'0123abcd', b'0123ABCD'),
                 contract.seed(held, numbers), pools, pools.replace(b'"player"', b'"engine"'),
                 pools.replace(b'"player": 8', b'"player": 8, "engine": 9')]
        # No page left: a mod in the file without one, and those seeded, have only their number.
        filled = contract.write_state({f'p{i}': (i + 101, p, 'player' if i > 99 else 'engine') for i, p in enumerate(contract.own_pages())}
                                      | {'bare': (43, None), 'bare_np': (90, None, 'player')}, {})
        cases += [filled, contract.seed(filled, numbers), filled.replace(b'"engine": 43', b'"engine": 101')]
        later = Contract.LATER  # what a later version adds is kept, and a value a field can't have is damage
        cases += [later, contract.seed(later, numbers), later.replace(b'"page" :101', b'"page" :256'), later.replace(b'"page":95', b'"page":91'),
                  later.replace(b'"00000001"', b'"0000001"'), later.replace(b'"schema_version":1', b'"schema_version":2').replace(b':95', b':1000')]
        script = '''
import {readFileSync} from 'node:fs';
import {ownPages, seedState, parseState} from './builder/core.mjs';
const {cases, numbers, kit} = JSON.parse(readFileSync(0, 'utf8'));
const enc = s => s === null ? null : Uint8Array.from(s, c => c.charCodeAt(0));
console.log(JSON.stringify(cases.map(c => [parseState(enc(c)).how, (b => b && Buffer.from(b).toString('utf8'))(seedState(enc(c), numbers, ownPages(kit)))])));
'''
        payload = dict(cases=[c if c is None else c.decode('latin1') for c in cases],
                       numbers={k: {n.pool: n.number, 'page': n.page} for k, n in numbers.items()},
                       kit=dict(profile=dict(identities=config()['identities']), fixed=FIXED_NUMBERS, reserved=site_reserved()))
        result = subprocess.run(['node', '--input-type=module', '-e', script], input=json.dumps(payload),
                                cwd=ROOT, capture_output=True, text=True, encoding='utf-8')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for case, (how, seeded) in zip(cases, json.loads(result.stdout)):
            expected = contract.seed(case, numbers)
            self.assertEqual((how, seeded), (contract.state(case)[2], expected and expected.decode('utf-8')), case)

    def test_the_builder_knows_each_kinds_head_code(self):
        text = (ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        codes = text.split('const XYMD_KIND_CODES = {')[1].split('}')[0]
        self.assertEqual({k.strip(): int(v) for k, v in (c.split(':') for c in codes.split(','))},
                         {name: kind.code for name, kind in xymod.KINDS.items()})

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_browser_loader_records_match_assembler_byte_for_byte(self):
        as_bin = blackfin_compiler().parent / ('bfin-elf-as' + blackfin_compiler().suffix)
        profile = config()
        loader_meta = dict(
            interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}',
            abi=[xymod.ABI_MAJOR, xymod.ABI_MINOR],
            format=xymod.STANDARD, device=xymod.DEVICE, os=xymod.OS,
            slots=xymod.SLOTS, rowBytes=loader_source.LOADER_ROW_BYTES, companionBytes=loader_source.COMPANION_ROW_BYTES,
            asset=loader_source.GENERIC_ASSET, capabilities=list(xymod.CAPABILITIES),
            exports=[loader_source.export_binding(n, s)
                     for n, s in zip(xymod.EXPORT_NAMES, xymod.EXPORT_SYMBOLS)],
        )
        kit = dict(profile=profile, fixed=FIXED_NUMBERS, reserved=site_reserved(), loader=loader_meta)
        cases = [
            ('empty-no-l2', [], {}, ['audio_tick', 'loadable'], False),
            ('empty-with-l2', [], {}, ['audio_tick', 'l2_loader', 'loadable'], True),
            ('file-buffers', [], {}, ['audio_tick', 'l2_loader', 'l2_wide', 'l2_data', 'loadable'], True),
            ('mixed-no-l2',
             [SimpleNamespace(id='probefx', prefix='probefx', kind='effect', identity={'effect': 25, 'page': 120}, loadable=False),
              SimpleNamespace(id='probepads', prefix='probepads', kind='player', identity={'player': 5, 'page': 121}, loadable=False)],
             {'probefx': {'effect': 25, 'page': 120}, 'probepads': {'player': 5, 'page': 121}},
             ['audio_tick', 'loadable', 'octaves', 'players'], False),
            ('mixed-with-l2-and-control',
             [SimpleNamespace(id='probefx', prefix='probefx', kind='effect', identity={'effect': 25, 'page': 120},
                              loadable=False, gui_page_bytes=123456)],
             {'probefx': {'effect': 25, 'page': 120}},
             ['audio_tick', 'control', 'l2_loader', 'loadable'], True),
        ]
        with tempfile.TemporaryDirectory(prefix='loader-records-') as folder:
            folder = Path(folder)
            empty_s, empty_o = folder / 'empty.s', folder / 'empty.o'
            empty_s.write_text(records.assembly([], loaded=True), encoding='utf-8', newline='\n')
            subprocess.run([str(as_bin), '-mcpu=bf707', '-o', str(empty_o), str(empty_s)], check=True)
            self.assertEqual(native.normalize_object(empty_o.read_bytes()), empty_o.read_bytes())
            checks = []
            for name, machines, numbers, services, l2 in cases:
                src, obj = folder / f'{name}.s', folder / f'{name}.o'
                src.write_text(loader_source.records_assembly(machines, services=services, l2=l2, rules=profile['identities']),
                               encoding='utf-8', newline='\n')
                subprocess.run([str(as_bin), '-mcpu=bf707', '-o', str(obj), str(src)], check=True)
                self.assertEqual(native.normalize_object(obj.read_bytes()), obj.read_bytes())
                checks.append(dict(name=name, path=obj.as_posix(),
                                   machines=[dict(id=m.id, prefix=m.prefix, kind=m.kind,
                                                  guiPageBytes=getattr(m, 'gui_page_bytes', 0)) for m in machines],
                                   numbers=numbers, services=services))
            spec = folder / 'spec.json'
            spec.write_text(json.dumps(dict(kit=kit, empty=empty_o.as_posix(), checks=checks)), encoding='utf-8')
            script = '''
import {readFileSync} from 'node:fs';
import {recordsObject, loaderRecordsObject} from './builder/core.mjs';
const spec = JSON.parse(readFileSync(process.argv[1], 'utf8'));
const emptyActual = recordsObject([], {allowEmpty: true});
const emptyExpected = new Uint8Array(readFileSync(spec.empty));
if (emptyActual.length !== emptyExpected.length || emptyActual.some((v, i) => v !== emptyExpected[i]))
  throw new Error('empty recordsObject differs');
for (const c of spec.checks) {
  const {elf} = loaderRecordsObject(spec.kit, c.machines, c.numbers, new Set(c.services));
  const exp = new Uint8Array(readFileSync(c.path));
  if (elf.length !== exp.length || elf.some((v, i) => v !== exp[i]))
    throw new Error('loaderRecordsObject differs: ' + c.name);
}
'''
            result = subprocess.run(['node', '--input-type=module', '-e', script, str(spec)],
                                    cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


@needs_tools
class BrowserLoaderBaseParity(KitExport, unittest.TestCase):
    def build_loader(self, *machines, extensions=(), profiling='off', memory='standard'):
        out = self.work() / 'native'
        command = [sys.executable, str(ROOT / 'sdk.py'), 'build', '--loader-base',
                   '--stock-os', str(stock_os()), '--out', str(out),
                   '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()),
                   '--sweep', 'off', '--profiling', profiling, *(('--memory', memory) if memory != 'full' else ()),
                   *(('--mix', 'off', '--late', 'off') if profiling == 'on' else ()),
                   *(a for m in machines for a in ('--machine', str(m))),
                   *(a for e in extensions for a in ('--extension', str(e)))]
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        return out

    def export_loader(self, *machines, extensions=(), packages_dir=None):
        out = self.work() / 'kit'
        command = [sys.executable, str(ROOT / 'sdk.py'), 'kit', '--personal', '--loader-base',
                   '--stock-os', str(stock_os()), '--out', str(out),
                   '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()),
                   '--host-cxx', os.environ.get('OPXY_TEST_HOST_CXX', 'g++'),
                   *(('--packages', str(packages_dir)) if packages_dir is not None else ()),
                   *(a for m in machines for a in ('--machine', str(m))),
                   *(a for e in extensions for a in ('--extension', str(e)))]
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        return out

    def run_browser(self, kit_dir, selection, *, layout_file=None, extensions=(), loadable_ids=(),
                    packages_dir=None, profiling=False, check_rejections=False, memory='standard'):
        work = self.work()
        spec = work / 'spec.json'
        out_prefix = work / 'browser'
        spec.write_text(json.dumps(dict(
            kitFile=str(kit_dir / 'kit.json'),
            stockFile=str(stock_os()),
            catalogFile=str(native.STOCK_CONTENT / 'op1_factory.json'),
            layoutFile=str(layout_file) if layout_file else None,
            selection=list(selection),
            extensions=list(extensions),
            loadable=list(loadable_ids),
            packagesDir=str(packages_dir) if packages_dir else None,
            profiling=profiling,
            outPrefix=str(out_prefix),
            checkRejections=check_rejections,
            memory=memory,
        )), encoding='utf-8')
        result = subprocess.run(['node', '--input-type=module', '-e', VERIFY_LOADER_BASE, str(spec)],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-2000:] + result.stderr[-2000:])
        return json.loads(result.stdout), out_prefix.with_suffix('.bin').read_bytes(), out_prefix.with_suffix('.ldr').read_bytes()

    def make_l2_extension(self):
        ext = self.work() / 'l2_only'
        ext.mkdir()
        (ext / 'extension.json').write_text(json.dumps({
            'id': 'l2_only', 'name': 'On-chip L2', 'description': 'Test extension selecting on-chip L2.',
            'claims': [], 'actions': [], 'capabilities': ['load_governor', 'l2_loader', 'l2_wide'],
        }), encoding='utf-8')
        return ext

    def make_packages(self):
        """Package a synth, and another with a drum kit, a sample engine and an extension, for invariance and validation checks."""
        from machine_fixtures import fixture
        from tooling.extensions import extension_at
        synth, *others = fixture('probesynth'), *map(fixture, ('probesources', 'probekit16', 'probesample'))
        others.append(extension_at(ROOT / 'tests/fixtures/extension_probe'))
        out = self.work() / 'packages'
        native.package_machines(out, toolchain() / 'bin', toolchain(), [synth, *others])
        return out, [synth.id], sorted(m.id for m in others)

    def test_empty_and_mixed_loader_bases_match_native_byte_for_byte_and_stay_synth_invariant(self):
        # 1. Empty loader base (0 built-ins, no L2): native vs browser os.ldr exact byte parity.
        native_empty = self.build_loader(profiling='off')
        kit_empty = self.export_loader()
        self.assertFalse((native_empty / 'candidate/content/display').exists())
        info_empty, mod_empty, ldr_empty = self.run_browser(kit_empty, [], layout_file=native_empty / 'layout.json')
        self.assertEqual(mod_empty, (native_empty / 'analysis/module.bin').read_bytes())
        self.assertEqual(ldr_empty, (native_empty / 'candidate/os.ldr').read_bytes())
        self.assertFalse(info_empty['has_xymod_svg'])
        empty_report = json.loads((native_empty / 'analysis/compile-report.json').read_text(encoding='utf-8'))['loadable']
        self.assertEqual(info_empty['loader']['taken'], empty_report['taken'])
        self.assertEqual(info_empty['exports'], empty_report['exports'])
        self.assertFalse(info_empty['loader']['l2'])
        # With full memory, a loader base's default, the same kit gives the native module and OS too.
        native_full = self.build_loader(memory='full')
        info_full, mod_full, ldr_full = self.run_browser(kit_empty, [], layout_file=native_full / 'layout.json',
                                                         memory='full')
        self.assertEqual(json.loads((native_full / 'layout.json').read_text(encoding='utf-8'))['memory'], 'full')
        self.assertEqual(mod_full, (native_full / 'analysis/module.bin').read_bytes())
        self.assertEqual(ldr_full, (native_full / 'candidate/os.ldr').read_bytes())
        self.assertEqual((info_empty['recovered_memory'], info_full['recovered_memory']), ('standard', 'full'))
        # Without output slack the base cannot supply recorder files.
        self.assertEqual(info_empty['loader']['capabilities'], empty_report['capabilities'])
        self.assertNotIn('recorder.stereo', empty_report['capabilities'])
        self.assertEqual(empty_report['capabilities'], [c for c in xymod.CAPABILITIES if c != 'recorder.stereo'])
        # Single-file kit without packages keeps connect-src 'none'.
        self.assertIn("connect-src 'none'", (kit_empty / 'opxy-builder.html').read_text(encoding='utf-8'))

        # 2 & 3. Mixed non-synth loader base WITH and WITHOUT L2 extension + standalone .xymod packages.
        l2_ext = self.make_l2_extension()
        pkgs_dir, sel_a, sel_b = self.make_packages()
        non_synths = (FIXTURES / 'probefx', FIXTURES / 'probekit21', FIXTURES / 'probepads')
        kit_mixed = self.export_loader(*non_synths, extensions=[l2_ext], packages_dir=pkgs_dir)
        # Loader+packages builder allows same-origin fetch('packages/<id>.xymod').
        self.assertIn("connect-src 'self'", (kit_mixed / 'opxy-builder.html').read_text(encoding='utf-8'))
        ids = ['probefx', 'probekit21', 'probepads']

        for with_l2, memory in ((True, 'standard'), (False, 'standard'), (True, 'full')):
            with self.subTest(l2=with_l2, memory=memory):
                exts = [l2_ext] if with_l2 else []
                ext_ids = ['l2_only'] if with_l2 else []
                built = self.build_loader(*non_synths, extensions=exts, memory=memory)
                self.assertFalse((built / 'candidate/content/display/xymod.svg').exists())
                report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))['loadable']

                # No packages vs two disjoint selections of them -> byte-identical os.ldr!
                info0, mod0, ldr0 = self.run_browser(
                    kit_mixed, ids, layout_file=built / 'layout.json', extensions=ext_ids,
                    loadable_ids=[], packages_dir=kit_mixed / 'packages', check_rejections=not with_l2, memory=memory)
                info_a, mod_a, ldr_a = self.run_browser(
                    kit_mixed, ids, layout_file=built / 'layout.json', extensions=ext_ids,
                    loadable_ids=sel_a, packages_dir=kit_mixed / 'packages', memory=memory)
                info_b, mod_b, ldr_b = self.run_browser(
                    kit_mixed, ids, layout_file=built / 'layout.json', extensions=ext_ids,
                    loadable_ids=sel_b, packages_dir=kit_mixed / 'packages', memory=memory)

                self.assertEqual(mod0, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(ldr0, (built / 'candidate/os.ldr').read_bytes())
                self.assertEqual(ldr0, ldr_a)
                self.assertEqual(ldr0, ldr_b)
                self.assertEqual(mod0, mod_a)
                self.assertEqual(mod0, mod_b)
                self.assertEqual(info_a['packages'], sel_a)
                self.assertEqual(info_b['packages'], sel_b)
                # A .xymod's content stays in it: the same files below content/ and the same catalog with
                # or without loaded synths.
                self.assertEqual(info_a['asset_paths'], info0['asset_paths'])
                self.assertEqual(info_b['asset_paths'], info0['asset_paths'])
                self.assertEqual(info_a['op1_factory_sha256'], info0['op1_factory_sha256'])
                self.assertEqual(info_b['op1_factory_sha256'], info0['op1_factory_sha256'])
                self.assertEqual(info0['loader']['l2'], with_l2)
                self.assertEqual(info0['loader']['taken'], report['taken'])
                self.assertEqual(info0['loader']['capabilities'], report['capabilities'])
                self.assertEqual(info0['exports'], report['exports'])
                self.assertFalse(info0['has_xymod_svg'])
                # Verify the linked Blackfin binary encodes the exact taken bitmask words in module.bin
                # and leaves fresh numbers available for loadable synths on a fresh device (state=missing).
                from tooling import contract
                from tooling.formats import elf32
                _sections, symbols = elf32((built / 'analysis/module.elf').read_bytes())
                base_addr = memory_profile(config(), memory)['module_base']
                offset = symbols['sdk_loader_taken']['value'] - base_addr
                actual_words = [int.from_bytes(mod0[offset + 4 * i:offset + 4 * (i + 1)], 'little') for i in range(32)]
                self.assertEqual(actual_words, [w for words in report['taken'].values() for w in words])
                self.assertEqual(info0['loader']['reserved'], report['reserved'])
                pools, _taken = contract.pools(config()['identities'])
                taken = {pool: {w * 32 + b for w, word in enumerate(words) for b in range(32) if word & (1 << b)}
                         for pool, words in report['taken'].items()}
                assigned = contract.assign(['additive', 'gem'], {}, pools, taken)
                self.assertEqual(set(assigned), {'additive', 'gem'})
                if not with_l2:
                    self.assertEqual(set(info0['rejected']),
                                     {'missing_pkg', 'missing_artifact', 'bad_sha256', 'bad_interface', 'unmet_need'})

    def test_kit_collection_entries_filters_packaged_synths_from_collection_only(self):
        from types import SimpleNamespace
        from tooling import browser_kit, machines
        collection_path = self.work() / 'collection.json'
        collection_path.write_text(json.dumps({
            'schema': 1,
            'machines': [
                {'path': str(FIXTURES / 'probesynth')},
                {'path': str(FIXTURES / 'probefx')},
            ],
            'extensions': [],
        }), encoding='utf-8')
        args = SimpleNamespace(collection=collection_path, machine=[], extension=[])
        entries = browser_kit.kit_collection_entries(args, {'probesynth'})
        self.assertEqual([machines.machine_at(e['path']).id for e in entries if 'path' in e], ['probefx'])
        # An explicit --machine collision is still preserved so export() refuses it.
        args_explicit = SimpleNamespace(collection=collection_path, machine=[FIXTURES / 'probesynth'], extension=[])
        entries_explicit = browser_kit.kit_collection_entries(args_explicit, {'probesynth'})
        self.assertEqual([machines.machine_at(e['path']).id for e in entries_explicit if 'path' in e],
                         ['probefx', 'probesynth'])


if __name__ == '__main__':
    unittest.main()
