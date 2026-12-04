"""The browser builder export (`sdk.py kit`) run end to end: the native package, the kit's objects and
fallbacks, the subset check against GNU ld (tools/check_browser_kit.mjs) and the builder page: without it a
broken export could pass every other test, since none runs it past its refusals."""
import base64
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
# extensions and settings given, and writes the module and the firmware (profiling on or off), with standard
# memory or the builder's experimental larger memory (memoryKit).
LINK = '''
import {readFileSync, writeFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, readLayout, memoryKit} from './builder/core.mjs';
const [kitFile, stockFile, layoutFile, extensions, settings, profiling, memory, out] = process.argv.slice(1);
const kit = memoryKit(await openKit(JSON.parse(readFileSync(kitFile, 'utf8'))), memory === 'expanded');
const numbers = readLayout(kit, JSON.parse(readFileSync(layoutFile, 'utf8'))).machines;
const linked = linkKit(kit, kit.machines.map(m => m.id), numbers, JSON.parse(extensions), JSON.parse(settings));
writeFileSync(out + '.bin', linked.module);
writeFileSync(out + '.ldr', await patchFirmware(kit, linked, new Uint8Array(readFileSync(stockFile)),
  {settings: JSON.parse(settings), profiling: profiling === 'on'}));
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

# Links the whole collection with every extension at each On-chip L2 setting and recovers the image: the builder
# must find the same machines, extensions and setting (recoverFirmware), with the loader off and on.
RECOVER_L2 = '''
import {readFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, recoverFirmware} from './builder/core.mjs';
const [kitFile, stockFile] = process.argv.slice(1);
const kit = await openKit(JSON.parse(readFileSync(kitFile, 'utf8')));
const stock = new Uint8Array(readFileSync(stockFile));
const ids = kit.machines.map(m => m.id), extensions = kit.extensions.map(e => e.id), out = [];
for (const value of [0, 1]) {
  const linked = linkKit(kit, ids, null, extensions, {l2_loader: value});
  const image = await patchFirmware(kit, linked, stock, {profiling: false, settings: {l2_loader: value}});
  const found = await recoverFirmware(kit, image);
  out.push({selected: found.selected, extensions: found.extensions, l2: found.settings?.l2_loader ?? 0,
            blobs: linked.l2?.blobs.length ?? 0});
}
console.log(JSON.stringify(out));
'''


def has_setting(capability):
    """Whether a capability takes a setting in a settings extension (fast_memory takes none)."""
    from tooling.pipeline import document
    return 'setting' in document(ROOT / 'profiles/extensions.json')['capabilities'][capability]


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
        # The dev server (vite.config.mjs) serves a kit only when it knows every key: builder/core.mjs KIT_JSON_KEYS.
        fields = subprocess.run(['node', '--input-type=module', '-e', "import {KIT_JSON_KEYS} from './builder/core.mjs';"
                                 'process.stdout.write(JSON.stringify(KIT_JSON_KEYS));'], cwd=ROOT, capture_output=True,
                                text=True)
        self.assertEqual(fields.returncode, 0, fields.stderr[-2000:])
        written = set(json.loads((out / 'kit.json').read_text(encoding='utf-8')))
        self.assertEqual(written - set(json.loads(fields.stdout)), set(), 'kit keys the dev server would refuse')
        return out

    def build(self, *machines, extensions=(), profiling='on', collection=None, memory=None):
        """sdk.py build of these folders (or a collection file), without the control sweep, as the kit's own
        native build."""
        out = self.work() / 'build'
        command = [sys.executable, str(ROOT / 'sdk.py'), 'build', '--stock-os', str(stock_os()), '--out', str(out),
                   '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()), '--sweep', 'off',
                   '--profiling', profiling, *(['--collection', str(collection)] if collection else []),
                   *(('--memory', memory) if memory else ()),
                   *(a for m in machines for a in ('--machine', str(m))),
                   *(a for e in extensions for a in ('--extension', str(e)))]
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        return out

    def link(self, kit, package, extensions, settings, profiling='on', memory='standard'):
        """The builder's module and OS for the kit's collection, numbered as `package` numbers it."""
        out = self.work() / 'site'
        result = subprocess.run(['node', '--input-type=module', '-e', LINK, str(kit / 'kit.json'), str(stock_os()),
                                 str(package / 'layout.json'), json.dumps(extensions), json.dumps(settings), profiling,
                                 memory, str(out)],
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
        # Every kit carries the transport's stock calls, whether its collection links them or not.
        self.assertTrue({'stock_telemetry_tick', 'stock_telemetry_receive'} <= set(kit['definitions']))
        self.assertEqual((entry['capabilities'], entry['origin']), (declared, 'official'))
        self.assertEqual(sorted(o.get('service') for o in kit['objects'] if o.get('service') in
                                ('idle', 'block_trims', 'output_slack', 'fast_memory')),
                         ['block_trims'] * 2 + ['output_slack'] * 4)
        # fast_memory's data moves: the browser writes them, adds the fills and places the data symbols
        # (core.mjs dataSymbols), so the profile carries them and the kit defines none of them itself.
        self.assertEqual(len(kit['profile']['data_moves']), 2)
        self.assertFalse(set(kit['profile']['data_symbols']) & set(kit['definitions']))
        self.assertEqual({c: sorted(o['name'] for o in v['1']) for c, v in kit['unitSources'].items()},
                         {'fast_helpers': ['sdk/divide.o', 'sdk/memory.o']})
        # cpu declares hot_code, but this collection names no hot-code plan, so the kit offers only 0 (the builder
        # refuses 1): the export's own check passed and linked cpu at its own 0 alone, never at 1.
        self.assertNotIn('hotCode', kit)
        checked = json.loads((kit_dir / 'reference/selections.json').read_text(encoding='utf-8'))
        self.assertTrue(any('cpu' in r['extensions'] for r in checked), 'cpu never checked')
        self.assertFalse(any('hot_code' in r.get('settings', {}) for r in checked), 'hot_code checked without a plan')

        # Without the extension: the same OS as sdk.py build of the machines alone, so a kit that offers
        # cpu costs a build that leaves it out nothing.
        plain = self.build(*machines)
        module, firmware = self.link(kit_dir, plain, [], {})
        self.assertEqual(module, (plain / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (plain / 'candidate/os.ldr').read_bytes())

        # With it and fast_helpers at 1, profiling off as the site's downloads: the same OS as sdk.py build
        # with a settings extension naming cpu's capabilities at that setting (fast_memory's moves, fills
        # and moved data symbols included).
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
        from tooling.formats import ldr
        self.assertEqual(len(ldr(firmware)), len(ldr((plain / 'candidate/os.ldr').read_bytes())) + 2)  # the fills

        # The on-chip loader at 1 (a switch, kit.l2): the builder finalizes the same blobs and records from the
        # kit's plans and its own link, so the OS is sdk.py build's with cpu at that setting.
        self.assertEqual(kit['switches'], ['l2_loader', 'l2_wide'])
        self.assertEqual(sorted(kit['l2']['plans']), ['probefx', 'probesynth'])
        self.assertEqual(sorted(o['name'] for o in kit['objects'] if o.get('service') == 'l2_loader'),
                         ['sdk/l2_loader.o', 'sdk/l2_loader_hooks.o'])
        loader = self.work() / 'cpu-l2'
        loader.mkdir()
        (loader / 'extension.json').write_text(json.dumps({
            'id': 'cpu', 'name': 'CPU, on-chip L2 on', 'description': 'Test: cpu with on-chip L2 on.',
            'claims': [], 'actions': [], 'capabilities': declared, 'settings': {'l2_loader': 1}}), encoding='utf-8')
        for profiling in ('on', 'off'):
            built = self.build(*machines, extensions=[loader], profiling=profiling)
            plan_ = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))['l2_loader']
            self.assertEqual(sorted(b['owner'] for b in plan_['blobs']), ['probefx', 'probesynth'])
            module, firmware = self.link(kit_dir, built, ['cpu'], {'l2_loader': 1}, profiling)
            self.assertEqual(module, (built / 'analysis/module.bin').read_bytes(), profiling)
            self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes(), profiling)

    def test_recovery_finds_on_chip_l2_off_and_on_among_six_extensions(self):
        # With more extensions than the builder tries every choice of, recovery must see cpu in an image whose
        # On-chip L2 is 0 (its hooks then hold stock's bytes) and relink with the image's setting when it is 1.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        work = self.work()
        extra = []
        for n in range(5):
            folder = work / f'probex{n}'
            folder.mkdir()
            (folder / 'extension.json').write_text(json.dumps({
                'id': f'probex{n}', 'name': f'Probe {n}', 'description': 'Test fixture: a small linked extension.',
                'claims': [], 'actions': []}), encoding='utf-8')
            # Each carries code of its own: recovery finds a linked extension in a kit this size by its code
            # (an extension without any is never guessed, so the export's own check could not recover it).
            (folder / 'extension.cpp').write_text(
                '#include <opxy/extension.hpp>\nnamespace opxy { namespace extensions { namespace probex%d {\n'
                'u32 seen[3];\nnamespace { void activity() { seen[0] += %d; seen[1] ^= seen[0] * %d; '
                'seen[2] = (seen[1] >> %d) + %d; } }\n'
                'extern constexpr Hooks hooks = Hooks().with_input_activity(activity);\n}}}\n'
                % (n, 1001 + n * 7, 37 + n * 2, n + 3, 501 + n * 11), encoding='utf-8')
            extra.append(folder)
        kit_dir = self.export(*machines, extensions=[ROOT / 'extensions/cpu', *extra])
        result = subprocess.run(['node', '--input-type=module', '-e', RECOVER_L2, str(kit_dir / 'kit.json'),
                                 str(stock_os())], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        off, on = json.loads(result.stdout)
        for found in (off, on):
            self.assertEqual(sorted(found['selected']), ['probefx', 'probesynth'])
            self.assertEqual(sorted(found['extensions']), sorted(['cpu'] + [f'probex{n}' for n in range(5)]))
        self.assertEqual((off['l2'], on['l2']), (0, 1))
        self.assertEqual((off['blobs'], on['blobs']), (0, 2))

    def test_on_chip_l2_above_256_kb_on_the_site_is_sdk_py_build(self):
        # l2_wide (docs/cpu-capabilities.md#l2_wide): the kit carries the loader unit a native build with it on compiles
        # (kit.switchUnits), beside the kit's own. With On-chip L2 at 1 and l2_wide at 0 or 1 the builder's module and
        # OS are sdk.py build's with cpu at those settings, and recovery finds the build and both settings again.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        cpu = ROOT / 'extensions/cpu'
        kit_dir = self.export(*machines, extensions=[cpu])
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        declared = json.loads((cpu / 'extension.json').read_text(encoding='utf-8'))['capabilities']
        self.assertEqual(kit['switches'], ['l2_loader', 'l2_wide'])
        self.assertEqual(list(kit['switchUnits']), ['l2_wide'])
        self.assertEqual([o['name'] for o in kit['switchUnits']['l2_wide']], ['sdk/l2_loader.o'])
        units = {0: next(o for o in kit['objects'] if o['name'] == 'sdk/l2_loader.o'), 1: kit['switchUnits']['l2_wide'][0]}
        self.assertNotEqual(units[0]['sha256'], units[1]['sha256'])
        self.assertEqual((kit_dir / 'objects/switch-units/l2_wide/sdk/l2_loader.o').read_bytes(),
                         base64.b64decode(units[1]['bytes']))
        # Exported from a package built with both on (cpu's own settings at 1), the kit carries the same objects and
        # switch units: its own loader unit is the one built with l2_wide off, the wide one only in switchUnits.
        on = self.work() / 'cpu-on'
        on.mkdir()
        (on / 'extension.json').write_text(json.dumps({
            'id': 'cpu', 'name': 'CPU, on-chip L2 wide on', 'description': 'Test: cpu with on-chip L2 wide on.',
            'claims': [], 'actions': [], 'capabilities': declared, 'settings': {'l2_loader': 1, 'l2_wide': 1}}),
            encoding='utf-8')
        both = json.loads((self.export(*machines, extensions=[on]) / 'kit.json').read_text(encoding='utf-8'))
        self.assertEqual([(o['name'], o['sha256']) for o in both['objects']],
                         [(o['name'], o['sha256']) for o in kit['objects']])
        self.assertEqual(both['switchUnits'], kit['switchUnits'])
        self.assertEqual(both['l2'], kit['l2'])
        for wide, profiling in ((0, 'off'), (1, 'off'), (1, 'on')):
            with self.subTest(l2_wide=wide, profiling=profiling):
                settings = {'l2_loader': 1, 'l2_wide': wide}
                folder = self.work() / 'cpu-wide'
                folder.mkdir()
                (folder / 'extension.json').write_text(json.dumps({
                    'id': 'cpu', 'name': 'CPU, on-chip L2 wide', 'description': 'Test: cpu with on-chip L2 settings.',
                    'claims': [], 'actions': [], 'capabilities': declared, 'settings': settings}), encoding='utf-8')
                built = self.build(*machines, extensions=[folder], profiling=profiling)
                report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                self.assertEqual(len(report['l2_loader']['arena']), 1 + wide)
                self.assertEqual(sorted(b['owner'] for b in report['l2_loader']['blobs']), ['probefx', 'probesynth'])
                # sdk.py build linked the very unit the kit carries for this setting.
                self.assertEqual((built / 'analysis/sdk/l2_loader.o').read_bytes(), base64.b64decode(units[wide]['bytes']))
                module, firmware = self.link(kit_dir, built, ['cpu'], settings, profiling)
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())
                recovered = self.recover(kit_dir, built, ['cpu'], settings, profiling)
                self.assertTrue(recovered['stock'] and recovered['changed'], recovered)
                self.assertEqual(sorted(recovered['selected']), ['probefx', 'probesynth'])
                self.assertEqual(recovered['extensions'], ['cpu'])
                self.assertEqual((recovered['settings'].get('l2_loader'), recovered['settings'].get('l2_wide', 0)),
                                 (1, wide), recovered)

    def hot_collection(self, setting, *machines, also=None, extensions=(), plan=None):
        """A collection of these machines with a settings extension selecting load_governor and hot_code at
        `setting` (and the capabilities `also` names, at its settings where they have one), and `plan`, by
        default the one-region hot-code plan test_hot_code makes from the stock OS."""
        from test_hot_code import smoother_plan
        root = self.work()
        (root / 'cpu').mkdir()
        (root / 'cpu/extension.json').write_text(json.dumps({
            'id': 'hot_test', 'name': 'Hot test', 'description': 'Test: hot code.', 'claims': [], 'actions': [],
            'capabilities': ['load_governor', 'hot_code', *(also or {})],
            'settings': {'hot_code': setting, **{c: v for c, v in (also or {}).items() if has_setting(c)}}}),
            encoding='utf-8')
        (root / 'plan.json').write_text(json.dumps(plan or smoother_plan(stock_os().read_bytes())), encoding='utf-8')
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
        self.assertTrue(any('hot_test' in r['extensions'] and 'hot_code' not in r.get('settings', {}) for r in checked),
                        'no selection checked at 0')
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

    def test_hot_code_and_on_chip_l2_together_build_as_sdk_py_build(self):
        # A site offering hot_code with On-chip L2 declared: with both at 1 the builder places the audio code first and
        # runs the loader's two links over that placed order, as sdk.py build's links reuse the placed script, and the
        # moved log ring is a free-tail claim on both sides (Drumline's home goes below it). Each alone too.
        from tooling import l2_loader
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        kit_dir = self.export(collection=self.hot_collection(0, *machines, also={'l2_loader': 0}))
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertEqual(sorted(kit['l2']['plans']), ['probefx', 'probesynth'])
        self.assertEqual(kit['tailClaims']['l2_loader'],
                         [[l2_loader.RING_HOME, l2_loader.RING_HOME + l2_loader.RING_BYTES]])
        for hot, loader in ((1, 1), (1, 0), (0, 1)):
            with self.subTest(hot_code=hot, l2_loader=loader):
                built = self.build(collection=self.hot_collection(hot, *machines, also={'l2_loader': loader}),
                                   profiling='off')
                report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                self.assertEqual('code_placement' in report, bool(hot))
                self.assertEqual('l2_loader' in report, bool(loader))
                if hot and loader:
                    record = json.loads((built / 'analysis/hot-code.json').read_text(encoding='utf-8'))
                    home = int(record['report']['drumline']['moved_to'], 16)
                    self.assertLessEqual(home + record['report']['drumline']['bytes'], l2_loader.RING_HOME)
                module, firmware = self.link(kit_dir, built, ['hot_test'], {'hot_code': hot, 'l2_loader': loader},
                                             'off')
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())

    def test_an_offering_site_with_a_drumline_page_builds_as_sdk_py_build_at_0_and_1(self):
        # A collection offering hot_code (every SDK unit with OPXY_HOT_CODE) with a kit, a Drumline page extension and
        # a master processor: its kit, exported at 0, carries those objects, and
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
                # fast_memory has no setting: the extension selecting it has it on at every hot_code setting.
                also = {c: v for c, v in also.items() if has_setting(c)}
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

    def test_a_fast_memory_move_inside_a_hot_code_region_builds_as_sdk_py_build(self):
        # The plan's second region (test_hot_code.MOVE_REGION) holds six of fast_memory's move sites. With both, the
        # builder's step takes them as the build's fixed bytes and copies the moved instructions, as sdk.py build's
        # step does: the site's module and OS are sdk.py build's, and the OS recovers to the selection at 1.
        from test_hot_code import move_plan
        plan = move_plan(stock_os().read_bytes())
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        kit_dir = self.export(collection=self.hot_collection(0, *machines, also={'fast_memory': 0}, plan=plan))
        built = self.build(collection=self.hot_collection(1, *machines, also={'fast_memory': 0}, plan=plan),
                           profiling='off')
        record = json.loads((built / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        self.assertEqual(len([a for a in record['pinned']['regions'][1]['absorbed'] if a['kind'] == 'move']), 6)
        module, firmware = self.link(kit_dir, built, ['hot_test'], {'hot_code': 1}, 'off')
        self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())
        recovered = self.recover(kit_dir, kit_dir / 'source', ['hot_test'], {'hot_code': 1})
        self.assertTrue(recovered['stock'], recovered)
        self.assertEqual((recovered['extensions'], recovered['settings'].get('hot_code')), (['hot_test'], 1))

    def test_sdk_py_build_with_expanded_memory_is_the_builders_4_mib_build(self):
        # sdk.py build --memory expanded, profiling on and off, gives the same module and OS as the builder's
        # experimental 4 MiB option for the same selection; standard stays the default and records nothing.
        from tooling.profile_report import package_data
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        kit_dir = self.export(*machines)
        standard = self.build(*machines)
        manifest = json.loads((standard / 'manifest.json').read_text(encoding='utf-8'))
        self.assertFalse({'memory', 'reserved_bytes'} & set(manifest))
        self.assertNotIn('memory', json.loads((standard / 'layout.json').read_text(encoding='utf-8')))
        self.assertNotIn('module_memory', json.loads((standard / 'analysis/compile-report.json').read_text(encoding='utf-8')))
        for profiling in ('on', 'off'):
            with self.subTest(profiling=profiling):
                package = self.build(*machines, profiling=profiling, memory='expanded')
                manifest = json.loads((package / 'manifest.json').read_text(encoding='utf-8'))
                self.assertEqual((manifest['memory'], manifest['reserved_bytes']), ('expanded', 4 * 1024 * 1024))
                layout = json.loads((package / 'layout.json').read_text(encoding='utf-8'))
                self.assertEqual((layout['memory'], layout['reserved_bytes']), ('expanded', 4 * 1024 * 1024))
                verification = json.loads((package / 'verification.json').read_text(encoding='utf-8'))
                self.assertIn('experimental', verification['memory'])
                self.assertEqual(verification['single_shared_reservation_bytes'], 4 * 1024 * 1024)
                module, firmware = self.link(kit_dir, package, [], {}, profiling, 'expanded')
                self.assertEqual(module, (package / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (package / 'candidate/os.ldr').read_bytes())
                self.assertNotEqual(firmware, (standard / 'candidate/os.ldr').read_bytes())
                if profiling == 'on':
                    # sdk.py profile benchmark takes the 4 MiB profiling package as it takes a standard one.
                    _manifest, report, _identity = package_data(package)
                    self.assertEqual((report['module_memory'], report['reserved_bytes']), ('expanded', 4 * 1024 * 1024))
                    # The next build restores the layout's memory without --memory.
                    again = self.work() / 'again'
                    result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--out', str(again),
                                             '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()),
                                             '--sweep', 'off', '--layout', str(package / 'layout.json'),
                                             *(a for m in machines for a in ('--machine', str(m)))],
                                            cwd=ROOT, capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
                    self.assertIn('Experimental: 4 MiB experimental memory', result.stdout)
                    self.assertEqual((again / 'module.bin').read_bytes(), module)

    def test_a_heap_synth_at_4_mib_is_the_same_from_sdk_py_build_and_the_builder(self):
        # A synth whose voices standard memory keeps in the stock heap: sdk.py build --memory expanded keeps
        # them in module memory with the units the kit carries for the builder's 4 MiB option (memoryKit),
        # so both give the same module and OS; standard memory still reserves the heap arena.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'voiceheap')
        kit_dir = self.export(*machines)
        standard = self.build(*machines)
        self.assertIn('heap_voices', json.loads((standard / 'analysis/compile-report.json').read_text(encoding='utf-8')))
        for profiling in ('on', 'off'):
            with self.subTest(profiling=profiling):
                package = self.build(*machines, profiling=profiling, memory='expanded')
                report = json.loads((package / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                self.assertNotIn('heap_voices', report)
                module, firmware = self.link(kit_dir, package, [], {}, profiling, 'expanded')
                self.assertEqual(module, (package / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (package / 'candidate/os.ldr').read_bytes())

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


    def test_heap_voices_link_into_module_memory_with_the_4_mib_layout(self):
        # A heap synth's kit carries its voice and registration units built for the experimental 4 MiB
        # layout (tooling.native.layout_objects). The export's own check links every selection at both
        # layouts in the browser and with GNU ld and requires the same module (tools/check_browser_kit.mjs):
        # at 4 MiB the voices are module state, counted in the allocation; with standard memory they stay
        # on the heap, the native build's objects unchanged.
        from tooling import voice_heap
        from machine_fixtures import fixture
        kit_dir = self.export(FIXTURES / 'probesynth', FIXTURES / 'voiceheap')
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        moved = kit['layoutObjects']['expanded']
        self.assertEqual(sorted((o['name'], o['owner']) for o in moved),
                         [('voiceheap/registration.o', 'voiceheap'), ('voiceheap/voice.o', 'voiceheap')])
        for o in moved:
            self.assertEqual((kit_dir / 'objects/layouts/expanded' / o['name']).read_bytes(),
                             base64.b64decode(o['bytes']))
            self.assertNotEqual(next(k['bytes'] for k in kit['objects'] if k['name'] == o['name']), o['bytes'])
        pool = voice_heap.pool_bytes(fixture('voiceheap').definition['resources'])
        reference = kit_dir / 'reference'
        for file, at_least in (('selections-expanded.json', True), ('selections.json', False)):
            results = [r for r in json.loads((reference / file).read_text(encoding='utf-8')) if 'voiceheap' in r['selected']]
            self.assertTrue(results, file)
            for r in results:
                self.assertEqual(r['sizes']['bss'] >= pool, at_least, (file, r['name']))
            # The heap reservation is linked only with standard memory.
            self.assertEqual({'voiceheap_voice_heap_reserve' in r['globals'] for r in results}, {not at_least}, file)


if __name__ == '__main__':
    unittest.main()
