"""The browser builder export (`sdk.py kit`) run end to end: the native package, the kit's objects and
fallbacks, the subset check against GNU ld (tools/check_browser_kit.mjs) and the builder page: without it a
broken export could pass every other test, since none runs it past its refusals."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from off_path_code import FIXTURES, kit_folder, player_folder, toolchain
from tooling.pipeline import ROOT


def stock_os():
    path = os.environ.get('OPXY_TEST_STOCK_OS')
    return Path(path) if path and Path(path).is_file() else None


# Links the kit's whole collection as the builder does, numbered with a native package's layout, with the
# extensions and settings given, and writes the module and the firmware (profiling on or off).
LINK = '''
import {readFileSync, writeFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, readLayout} from './builder/core.mjs';
const [kitFile, stockFile, layoutFile, extensions, settings, profiling, out] = process.argv.slice(1);
const kit = await openKit(JSON.parse(readFileSync(kitFile, 'utf8')));
const numbers = readLayout(kit, JSON.parse(readFileSync(layoutFile, 'utf8'))).machines;
const linked = linkKit(kit, kit.machines.map(m => m.id), numbers, JSON.parse(extensions), JSON.parse(settings));
writeFileSync(out + '.bin', linked.module);
writeFileSync(out + '.ldr', await patchFirmware(kit, linked, new Uint8Array(readFileSync(stockFile)),
  {settings: JSON.parse(settings), profiling: profiling === 'on'}));
'''

# Imports a machine pack into a site kit and links every selection of the result and of a kit exported
# natively with the same machines: modules, numbers and firmware must be the same. Prints the count.
IMPORT = '''
import {readFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, readMachinePack, importMachinePack} from './builder/core.mjs';
const [siteFile, packFile, nativeFile, stockFile] = process.argv.slice(1);
const imported = await importMachinePack(JSON.parse(readFileSync(siteFile, 'utf8')), readMachinePack(readFileSync(packFile)));
const native = await openKit(JSON.parse(readFileSync(nativeFile, 'utf8')));
const stock = new Uint8Array(readFileSync(stockFile));
const ids = native.machines.map(m => m.id), same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
if (imported.machines.map(m => m.id).join() !== ids.join()) throw new Error('machine order');
let compared = 0;
for (let mask = 1; mask < 2 ** ids.length; mask++) {
  const selection = ids.filter((_, i) => mask & 2 ** i);
  const a = linkKit(imported, selection), b = linkKit(native, selection);
  if (!same(a.module, b.module) || JSON.stringify(a.numbers) !== JSON.stringify(b.numbers))
    throw new Error('module differs: ' + selection.join('+'));
  if (!same(await patchFirmware(imported, a, stock, {profiling:false}), await patchFirmware(native, b, stock, {profiling:false})))
    throw new Error('firmware differs: ' + selection.join('+'));
  compared++;
}
console.log(JSON.stringify({compared, build:imported.build}));
'''

# Links the kit's whole collection at the settings given, patches the stock OS and recovers it: prints whether the
# recovered stock is the stock OS, and the selection, extensions and settings recovery reports.
RECOVER = '''
import {readFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, recoverFirmware, readLayout} from './builder/core.mjs';
const [kitFile, stockFile, layoutFile, extensions, settings, profiling] = process.argv.slice(1);
const kit = await openKit(JSON.parse(readFileSync(kitFile, 'utf8')));
const stock = new Uint8Array(readFileSync(stockFile)), chosen = JSON.parse(settings);
const numbers = readLayout(kit, JSON.parse(readFileSync(layoutFile, 'utf8'))).machines;
const linked = linkKit(kit, kit.machines.map(m => m.id), numbers, JSON.parse(extensions), chosen);
const firmware = await patchFirmware(kit, linked, stock, {settings: chosen, profiling: profiling === 'on'});
const recovered = await recoverFirmware(kit, firmware, numbers);
console.log(JSON.stringify({stock: recovered.stock.length === stock.length && recovered.stock.every((v, i) => v === stock[i]),
  changed: firmware.length !== stock.length, selected: recovered.selected, extensions: recovered.extensions,
  settings: recovered.settings ?? {}}));
'''

# Imports a machine pack into a site kit and links every selection of both with the extensions and settings
# given: modules and firmware (profiling off) must be the same. Prints the count.
IMPORT_SETTINGS = '''
import {readFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, readMachinePack, importMachinePack} from './builder/core.mjs';
const [siteFile, packFile, nativeFile, stockFile, extensions, settings] = process.argv.slice(1);
const imported = await importMachinePack(JSON.parse(readFileSync(siteFile, 'utf8')), readMachinePack(readFileSync(packFile)));
const native = await openKit(JSON.parse(readFileSync(nativeFile, 'utf8')));
const stock = new Uint8Array(readFileSync(stockFile)), chosen = JSON.parse(settings), ids = native.machines.map(m => m.id);
const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
let compared = 0;
for (let mask = 1; mask < 2 ** ids.length; mask++) {
  const selection = ids.filter((_, i) => mask & 2 ** i);
  const a = linkKit(imported, selection, null, JSON.parse(extensions), chosen);
  const b = linkKit(native, selection, null, JSON.parse(extensions), chosen);
  if (!same(a.module, b.module)) throw new Error('module differs: ' + selection.join('+'));
  if (!same(await patchFirmware(imported, a, stock, {profiling: false, settings: chosen}),
            await patchFirmware(native, b, stock, {profiling: false, settings: chosen})))
    throw new Error('firmware differs: ' + selection.join('+'));
  compared++;
}
console.log(JSON.stringify({compared}));
'''


@unittest.skipUnless(toolchain() and stock_os(), 'needs the pinned Blackfin tools (OPXY_TEST_COMPILER) and the '
                                                 'stock OS (OPXY_TEST_STOCK_OS)')
class BrowserKitExport(unittest.TestCase):
    def work(self):
        folder = Path(tempfile.mkdtemp(prefix='kit-export-'))
        self.addCleanup(shutil.rmtree, folder, ignore_errors=True)
        return folder

    def export(self, *machines, extensions=(), collection=None):
        out = self.work() / 'kit'
        command = [sys.executable, str(ROOT / 'sdk.py'), 'kit', '--personal', '--stock-os', str(stock_os()),
                   '--out', str(out), '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()),
                   '--host-cxx', os.environ.get('OPXY_TEST_HOST_CXX', 'g++'),
                   *(['--collection', str(collection)] if collection else []),
                   *(a for m in machines for a in ('--machine', str(m))),
                   *(a for e in extensions for a in ('--extension', str(e)))]
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        self.assertTrue((out / 'opxy-builder.html').is_file(), 'no builder page written')
        self.assertTrue((out / 'kit.json').is_file())
        return out

    def build(self, *machines, extensions=(), profiling='on', collection=None):
        """sdk.py build of these folders (or a collection file), without the control sweep, as the kit's own
        native build."""
        out = self.work() / 'build'
        command = [sys.executable, str(ROOT / 'sdk.py'), 'build', '--stock-os', str(stock_os()), '--out', str(out),
                   '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()), '--sweep', 'off',
                   '--profiling', profiling, *(['--collection', str(collection)] if collection else []),
                   *(a for m in machines for a in ('--machine', str(m))),
                   *(a for e in extensions for a in ('--extension', str(e)))]
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        return out

    def link(self, kit, package, extensions, settings, profiling='on'):
        """The builder's module and OS for the kit's collection, numbered as `package` numbers it."""
        out = self.work() / 'site'
        result = subprocess.run(['node', '--input-type=module', '-e', LINK, str(kit / 'kit.json'), str(stock_os()),
                                 str(package / 'layout.json'), json.dumps(extensions), json.dumps(settings), profiling, str(out)],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        return out.with_suffix('.bin').read_bytes(), out.with_suffix('.ldr').read_bytes()

    def test_a_public_kit_collection_exports(self):
        with tempfile.TemporaryDirectory(prefix='kit-src-') as folder:
            kit = Path(folder) / 'probekit'
            kit_folder(kit, {'padMix': 1})
            self.export(kit, FIXTURES / 'probesynth')

    def test_sdk_1_25_machines_export_beside_older_ones(self):
        # A player reading Controls.instrument and a modelEdit kit, beside an older player and kit:
        # the kit's subset check links every selection of them (tools/check_browser_kit.mjs), so
        # the builder builds each alone or with the others from the one set of objects.
        with tempfile.TemporaryDirectory(prefix='kit-src-') as folder:
            player = Path(folder) / 'probeplayer'
            player_folder(player)
            self.export(FIXTURES / 'probepads', FIXTURES / 'probekit25', FIXTURES / 'probekit21', player)

    def test_the_cpu_extension_on_the_site_is_sdk_py_build(self):
        # The SDK's cpu extension in a kit, whole. The export's own checks link every checked selection with
        # and without it, and with fast_helpers at 1, against GNU ld, and the whole collection with it against
        # the kit's native package.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        cpu = ROOT / 'extensions/cpu'
        kit_dir = self.export(*machines, extensions=[cpu])
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        declared = json.loads((cpu / 'extension.json').read_text(encoding='utf-8'))['capabilities']
        entry = next(e for e in kit['extensions'] if e['id'] == 'cpu')
        # A kit without audio snapshots carries the transport's stock calls too, so a machine pack's
        # addresses equal its site's whatever either's catalog holds.
        self.assertTrue({'stock_telemetry_tick', 'stock_telemetry_receive'} <= set(kit['definitions']))
        self.assertEqual((entry['capabilities'], entry['origin']), (declared, 'official'))
        self.assertEqual(sorted(o.get('service') for o in kit['objects'] if o.get('service') in
                                ('idle', 'block_trims', 'output_slack')),
                         ['block_trims'] * 2 + ['output_slack'] * 4)
        self.assertEqual({c: sorted(o['name'] for o in v['1']) for c, v in kit['unitSources'].items()},
                         {'fast_helpers': ['sdk/divide.o', 'sdk/memory.o']})

        # Without the extension: the same OS as sdk.py build of the machines alone, so a kit that offers
        # cpu costs a build that leaves it out nothing.
        plain = self.build(*machines)
        module, firmware = self.link(kit_dir, plain, [], {})
        self.assertEqual(module, (plain / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (plain / 'candidate/os.ldr').read_bytes())

        # With it and fast_helpers at 1, profiling off as the site's downloads: the same OS as sdk.py build
        # with a settings extension naming cpu's capabilities at that setting.
        settings = self.work() / 'cpu-fast'
        settings.mkdir()
        (settings / 'extension.json').write_text(json.dumps({
            'id': 'cpu', 'name': 'CPU, fast helpers on', 'description': 'Test: cpu with fast helpers on.',
            'claims': [], 'actions': [], 'capabilities': declared, 'settings': {'fast_helpers': 1}}), encoding='utf-8')
        fast = self.build(*machines, extensions=[settings], profiling='off')
        self.assertIn('unit_sources', json.loads((fast / 'analysis/compile-report.json').read_text(encoding='utf-8')))
        module, firmware = self.link(kit_dir, fast, ['cpu'], {'fast_helpers': 1}, 'off')
        self.assertEqual(module, (fast / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (fast / 'candidate/os.ldr').read_bytes())

    def hot_collection(self, setting, *machines, also=None, extensions=()):
        """A collection of these machines with a settings extension selecting load_governor and hot_code at
        `setting` (and the capabilities `also` names, at its settings), and the one-region hot-code plan
        test_hot_code makes from the stock OS."""
        from test_hot_code import smoother_plan
        root = self.work()
        (root / 'cpu').mkdir()
        (root / 'cpu/extension.json').write_text(json.dumps({
            'id': 'hot_test', 'name': 'Hot test', 'description': 'Test: hot code.', 'claims': [], 'actions': [],
            'capabilities': ['load_governor', 'hot_code', *(also or {})],
            'settings': {'hot_code': setting, **(also or {})}}), encoding='utf-8')
        (root / 'plan.json').write_text(json.dumps(smoother_plan(stock_os().read_bytes())), encoding='utf-8')
        (root / 'collection.json').write_text(json.dumps({
            'schema': 1, 'machines': [{'path': str(m)} for m in machines],
            'extensions': [{'path': str(root / 'cpu')}, *({'path': str(e)} for e in extensions)],
            'hot_code': 'plan.json'}), encoding='utf-8')
        return root / 'collection.json'

    def test_the_site_builds_hot_code_as_sdk_py_build(self):
        # A kit exported with hot_code at 0 and the collection's plan offers 1: the builder places the audio code
        # and runs the step as sdk.py build does, profiling on and off, and at 0 links sdk.py build's image at 0.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        kit_dir = self.export(collection=self.hot_collection(0, *machines))
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        entry = next(e for e in kit['extensions'] if e['id'] == 'hot_test')
        self.assertEqual(entry['settings']['hot_code']['value'], 0)
        self.assertEqual(kit['hotCode']['regions'][0]['entry'], '0x8d51c480')
        # The export's own check linked selections at 1 in the browser and with GNU ld and the placed script, and
        # their modules were the same: a placed link orders every group's objects as GNU ld reads the script.
        checked = json.loads((kit_dir / 'reference/selections.json').read_text(encoding='utf-8'))
        self.assertTrue(any(r.get('settings', {}).get('hot_code') == 1 for r in checked), 'no selection checked at 1')
        off = self.build(collection=self.hot_collection(0, *machines))
        module, firmware = self.link(kit_dir, off, ['hot_test'], {'hot_code': 0})
        self.assertEqual(module, (off / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (off / 'candidate/os.ldr').read_bytes())
        for profiling in ('on', 'off'):
            with self.subTest(profiling=profiling):
                on = self.build(collection=self.hot_collection(1, *machines), profiling=profiling)
                self.assertGreater(json.loads((on / 'analysis/compile-report.json').read_text(
                    encoding='utf-8'))['code_placement']['sections'], 0)
                module, firmware = self.link(kit_dir, on, ['hot_test'], {'hot_code': 1}, profiling)
                self.assertEqual(module, (on / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (on / 'candidate/os.ldr').read_bytes())
                self.assertNotEqual(firmware, (on / 'analysis/linked-os.ldr').read_bytes())

    def test_an_offering_site_with_a_drumline_page_builds_as_sdk_py_build_at_0_and_1(self):
        # A collection offering hot_code (every SDK unit with OPXY_HOT_CODE) with a kit, a Drumline page extension and
        # a master processor: its kit, exported at 0, carries those objects and the define in its build record, and
        # the builder's OS at 0 and at 1 is sdk.py build's, the page's whole loads of stock's render pointed at the
        # render's new place at 1 as the native step points them.
        import off_path_code
        from tooling import native
        work = self.work()
        kit, page, master = work / 'kit', work / 'probepage', work / 'probemaster'
        off_path_code.kit_folder(kit, {})
        off_path_code.page_folder(page)
        off_path_code.master_folder(master)
        machines, extensions = (FIXTURES / 'probesynth', FIXTURES / 'probefx', kit), (page, master)
        selected = ['hot_test', 'probepage', 'probemaster']
        kit_dir = self.export(collection=self.hot_collection(0, *machines, extensions=extensions))
        exported = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertIn(native.HOT_CODE_DEFINE, exported['build']['defines'])
        off = self.build(collection=self.hot_collection(0, *machines, extensions=extensions), profiling='off')
        module, firmware = self.link(kit_dir, off, selected, {'hot_code': 0}, 'off')
        self.assertEqual(module, (off / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (off / 'candidate/os.ldr').read_bytes())
        on = self.build(collection=self.hot_collection(1, *machines, extensions=extensions), profiling='off')
        record = json.loads((on / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        self.assertTrue(record['report']['drumline']['module_loads'], 'no whole load of the render was pointed')
        self.assertTrue((on / native.HOT_CODE_PLAN).is_file())
        module, firmware = self.link(kit_dir, on, selected, {'hot_code': 1}, 'off')
        self.assertEqual(module, (on / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (on / 'candidate/os.ldr').read_bytes())

    def test_hot_code_beside_every_capability_that_claims_the_free_tail(self):
        # Each capability that keeps something in the module reservation's free tail at run time (native.TAIL_CLAIMS)
        # at 1 beside hot_code at 1: the step's home stays clear of its range, and the site's OS is sdk.py build's.
        from tooling import native
        if not native.TAIL_CLAIMS:
            self.skipTest('no capability claims the free tail')
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        for service in native.TAIL_CLAIMS:
            with self.subTest(service=service):
                kit_dir = self.export(collection=self.hot_collection(0, *machines, also={service: 0}))
                kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
                claimed = kit['tailClaims'][service]
                built = self.build(collection=self.hot_collection(1, *machines, also={service: 1}), profiling='off')
                record = json.loads((built / 'analysis/hot-code.json').read_text(encoding='utf-8'))
                home, size = int(record['report']['drumline']['moved_to'], 16), record['report']['drumline']['bytes']
                self.assertFalse(any(lo < home + size and home < hi for lo, hi in claimed), (hex(home), claimed))
                module, firmware = self.link(kit_dir, built, ['hot_test'], {'hot_code': 1, service: 1}, 'off')
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())

    def recover(self, kit, package, extensions, settings, profiling='off'):
        result = subprocess.run(['node', '--input-type=module', '-e', RECOVER, str(kit / 'kit.json'), str(stock_os()),
                                 str(package / 'layout.json'), json.dumps(extensions), json.dumps(settings), profiling],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        return json.loads(result.stdout)

    def test_an_os_built_with_hot_code_recovers_stock_and_its_build(self):
        # The builder undoes the step (builder/hot_code.mjs unplace) and recovers stock byte for byte, and the build:
        # the selection, its extensions and hot_code at 1. So does it with each capability that adds its own records
        # or moves stock data (fast_memory, l2_loader) at 1 beside it, where the SDK has them.
        from tooling import extensions
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        present = [c for c in ('fast_memory', 'l2_loader') if c in extensions.capabilities()]
        for also in [{}] + [{c: 1} for c in present]:
            with self.subTest(also=also):
                kit_dir = self.export(collection=self.hot_collection(0, *machines, also={c: 0 for c in also}))
                package = kit_dir / 'source'
                for profiling in ('on', 'off'):
                    recovered = self.recover(kit_dir, package, ['hot_test'], {'hot_code': 1, **also}, profiling)
                    self.assertTrue(recovered['stock'] and recovered['changed'], recovered)
                    self.assertEqual(sorted(recovered['selected']), ['probefx', 'probesynth'])
                    self.assertEqual(recovered['extensions'], ['hot_test'])
                    self.assertEqual(recovered['settings'].get('hot_code'), 1)
                    self.assertTrue(all(recovered['settings'].get(c) == v for c, v in also.items()), recovered)
                recovered = self.recover(kit_dir, package, ['hot_test'], {'hot_code': 0})
                self.assertTrue(recovered['stock'])
                self.assertEqual(recovered['settings'].get('hot_code'), 0)

    def test_a_pack_machine_takes_hot_code_as_a_native_kit(self):
        # A pack's machine carries what the step and the placement need in its objects (their sections and
        # relocations): imported into a site offering hot_code, every selection at 1 links and steps as a kit
        # exported natively with all the machines does.
        from tooling import machine_pack
        site_dir = self.export(collection=self.hot_collection(0, FIXTURES / 'probesynth'))
        native_dir = self.export(collection=self.hot_collection(0, FIXTURES / 'probesynth', FIXTURES / 'probefx'))
        whole = json.loads((native_dir / 'kit.json').read_text(encoding='utf-8'))
        for m in whole['machines']:
            if m['id'] == 'probesynth':
                m['origin'] = 'catalog'
        pack_file = machine_pack.write(whole, self.work(), 'Test pack')
        result = subprocess.run(['node', '--input-type=module', '-e', IMPORT_SETTINGS, str(site_dir / 'kit.json'),
                                 str(pack_file), str(native_dir / 'kit.json'), str(stock_os()), json.dumps(['hot_test']),
                                 json.dumps({'hot_code': 1})], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        self.assertEqual(json.loads(result.stdout)['compared'], 3)

    def test_a_site_kit_takes_a_pack_needing_its_variants_as_a_native_kit(self):
        # A site with a synth, a player and a kit of earlier SDKs carries what a pack of a player
        # reading its track instrument, kits with the drum-kit controls and modelEdit, and a synth
        # reading the last control touched needs: the services' units and its SDK objects built so. Imported, every selection links as a kit exported with all of them does;
        # without the pack, the site's own build is unchanged.
        from test_machine_pack import ci_synth_folder
        from tooling import machine_pack, native
        work = self.work()
        player_folder(work / 'probeplayer')
        ci_synth_folder(work / 'probeci')
        site = (FIXTURES / 'probesynth', work / 'probeplayer', FIXTURES / 'probekit16')
        pack = (FIXTURES / 'probepads', FIXTURES / 'probekit23', FIXTURES / 'probekit25', work / 'probeci')
        site_dir = self.export(*site)
        kit = json.loads((site_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertEqual(kit['variants']['build'], dict(services=['amp_envelope', 'kit_controls', 'played_pad',
                                                                  'track_instrument'],
                                                        defines=[d for d in native.DEFINE_ORDER if d in native.VARIANT_DEFINES], headers=['control_interaction']))
        built = {o['name'] for o in kit['variants']['objects']}
        self.assertTrue({'sdk/synth_controls.o', 'sdk/drum_kit_controls.o', 'sdk/drum_amp_envelope.o',
                         'sdk/drum_trigger.o', 'sdk/track_instrument.o', 'sdk/track_instrument_hooks.o'} <= built, built)
        # Neither the players' bridge nor any machine's own object has a variant.
        self.assertFalse(built & {'sdk/players.o', 'probeplayer/player_object.o'}, built)
        self.assertTrue(all(o['owner'] is None for o in kit['variants']['objects']))
        # Without a pack, the site's build: its kit links the same image as sdk.py build of its machines.
        plain = self.build(*site)
        module, firmware = self.link(site_dir, plain, [], {})
        self.assertEqual(module, (plain / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (plain / 'candidate/os.ldr').read_bytes())
        # The pack, as its author exports it from the site's collection with the pack's machines.
        native_dir = self.export(*site, *pack)
        whole = json.loads((native_dir / 'kit.json').read_text(encoding='utf-8'))
        for m in whole['machines']:
            if m['id'] in ('probesynth', 'probeplayer', 'probekit16'):
                m['origin'] = 'catalog'
        pack_file = machine_pack.write(whole, self.work(), 'Test pack')
        result = subprocess.run(['node', '--input-type=module', '-e', IMPORT, str(site_dir / 'kit.json'), str(pack_file),
                                 str(native_dir / 'kit.json'), str(stock_os())], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        outcome = json.loads(result.stdout)
        self.assertEqual(outcome['compared'], 2 ** 7 - 1)
        self.assertEqual(outcome['build'], {key: whole['build'][key] for key in ('services', 'defines', 'headers')})

    def test_audio_snapshot_machines_export_and_link_in_any_selection(self):
        # A synth and an effect showing their own audio, beside a machine without: the export's
        # GNU ld parity check links the whole selection and each machine alone, so each owner is also linked left out,
        # its record and its registry row with it.
        kit_dir = self.export(FIXTURES / 'probescope', FIXTURES / 'probemeter', FIXTURES / 'probesynth')
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        machines = {m['id']: m for m in kit['machines']}
        for owner in ('probescope', 'probemeter'):
            self.assertIn('audioTransport', machines[owner]['features'])
        self.assertTrue(all('absent' not in m for m in kit['machines']))
        # The transport's objects link only with its service; its hooks continue to stock.
        services = {o['name']: o.get('service') for o in kit['objects']}
        self.assertEqual({name for name, service in services.items() if service == 'telemetry'},
                         {'sdk/telemetry_protocol.o', 'sdk/telemetry_native.o', 'sdk/telemetry_hooks.o',
                          'sdk/telemetry_registry.o'})
        self.assertTrue({'stock_telemetry_tick', 'stock_telemetry_receive'} <= set(kit['definitions']))


if __name__ == '__main__':
    unittest.main()
