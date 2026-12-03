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

# Imports a machine pack into a site kit whose variants leave out what `strip` names ('runtime': its
# arithmetic runtime members; otherwise a service, its units and the fallbacks it brings) and prints
# the importer's message.
REFUSE = '''
import {readFileSync} from 'node:fs';
import {readMachinePack, importMachinePack} from './builder/core.mjs';
const [siteFile, packFile, strip] = process.argv.slice(1);
const site = JSON.parse(readFileSync(siteFile, 'utf8')), v = site.variants;
if (strip === 'runtime') v.objects = v.objects.filter(o => !o.runtime);
else {
  v.build.services = v.build.services.filter(s => s !== strip);
  v.objects = v.objects.filter(o => o.service !== strip);
  delete v.serviceFallbacks[strip];
}
try { await importMachinePack(site, readMachinePack(readFileSync(packFile))); console.log('imported'); }
catch (error) { console.log(error.message); }
'''


def float_synth_folder(folder):
    """The probesynth fixture as a synth dividing floats at note start, which links soft-float
    arithmetic runtime members (tooling/runtime.py) that no other fixture machine needs."""
    shutil.copytree(FIXTURES / 'probesynth', folder)
    for f in folder.iterdir():
        f.write_text(f.read_text(encoding='utf-8').replace('probesynth', 'probediv'), encoding='utf-8', newline='\n')
    engine = folder / 'engine.cpp'
    source = engine.read_text(encoding='utf-8')
    start = 'inline void start(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }'
    if start not in source:
        raise AssertionError('probesynth start() changed')
    engine.write_text(source.replace(start, 'inline void start(Voice& voice, Shared&, opxy::u32 owner) {\n'
                                            '    voice.phase = static_cast<opxy::u32>(static_cast<float>(owner) / 3.0f);\n}'),
                      encoding='utf-8', newline='\n')
    definition = json.loads((folder / 'definition.json').read_text(encoding='utf-8'))
    definition.update(id='probediv', name='Probe Div')
    (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
    machine = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
    machine['sdk'] = '1.20'  # the layout numbers it (probesynth's SDK 1.1 needs fixed numbers)
    machine.pop('identity', None)
    (folder / 'machine.json').write_text(json.dumps(machine), encoding='utf-8')


# IMPORT at both memory layouts: a pack imported into a site kit links every selection, with standard
# memory and with the experimental 4 MiB, as the kit exported natively with the pack's machines does.
IMPORT_LAYOUTS = """
import {readFileSync} from 'node:fs';
import {openKit, linkKit, memoryKit, patchFirmware, readMachinePack, importMachinePack} from './builder/core.mjs';
const [siteFile, packFile, nativeFile, stockFile] = process.argv.slice(1);
const imported = await importMachinePack(JSON.parse(readFileSync(siteFile, 'utf8')), readMachinePack(readFileSync(packFile)));
const native = await openKit(JSON.parse(readFileSync(nativeFile, 'utf8')));
const stock = new Uint8Array(readFileSync(stockFile));
const ids = native.machines.map(m => m.id), same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
if (imported.machines.map(m => m.id).join() !== ids.join()) throw new Error('machine order');
const compared = {standard: 0, expanded: 0};
for (const expanded of [false, true]) {
  const a = memoryKit(imported, expanded), b = memoryKit(native, expanded);
  for (let mask = 1; mask < 2 ** ids.length; mask++) {
    const selection = ids.filter((_, i) => mask & 2 ** i);
    const x = linkKit(a, selection), y = linkKit(b, selection);
    if (!same(x.module, y.module) || Object.keys(x.sizes).some(k => x.sizes[k] !== y.sizes[k])) throw new Error('module differs: ' + selection.join('+'));
    if (!same(await patchFirmware(a, x, stock, {profiling:false}), await patchFirmware(b, y, stock, {profiling:false})))
      throw new Error('firmware differs: ' + selection.join('+'));
    compared[expanded ? 'expanded' : 'standard']++;
  }
}
console.log(compared.standard, compared.expanded, (imported.layoutObjects?.expanded ?? []).map(o => o.name).join(','));
"""

# Imports a machine pack into a site kit carrying cpu and links every selection of the result and of a kit exported
# natively with the same machines, On-chip L2 at 1: modules, numbers and firmware must be the same. Then the whole
# collection with the native package's numbers (written for the caller to compare with sdk.py build), and the
# refusals: a pack without plans (an earlier release's), and one whose plan names a shared object that differs.
IMPORT_L2 = '''
import {readFileSync, writeFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, readMachinePack, importMachinePack, readLayout} from './builder/core.mjs';
const [siteFile, packFile, nativeFile, stockFile, layoutFile, out] = process.argv.slice(1);
const site = JSON.parse(readFileSync(siteFile, 'utf8')), pack = readMachinePack(readFileSync(packFile));
const imported = await importMachinePack(site, pack);
const native = await openKit(JSON.parse(readFileSync(nativeFile, 'utf8')));
const stock = new Uint8Array(readFileSync(stockFile));
const on = {l2_loader: 1}, same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
const ids = native.machines.map(m => m.id);
if (imported.machines.map(m => m.id).join() !== ids.join()) throw new Error('machine order');
let compared = 0, blobs = 0;
for (let mask = 1; mask < 2 ** ids.length; mask++) {
  const selection = ids.filter((_, i) => mask & 2 ** i);
  const a = linkKit(imported, selection, null, ['cpu'], on), b = linkKit(native, selection, null, ['cpu'], on);
  if (!same(a.module, b.module) || JSON.stringify(a.numbers) !== JSON.stringify(b.numbers) ||
      JSON.stringify(a.l2.blobs) !== JSON.stringify(b.l2.blobs))
    throw new Error('module differs: ' + selection.join('+'));
  for (const profiling of [false, true])
    if (!same(await patchFirmware(imported, a, stock, {profiling, settings: on}),
              await patchFirmware(native, b, stock, {profiling, settings: on})))
      throw new Error('firmware differs: ' + selection.join('+'));
  blobs = Math.max(blobs, a.l2.blobs.length);
  compared++;
}
const numbers = readLayout(imported, JSON.parse(readFileSync(layoutFile, 'utf8'))).machines;
const whole = linkKit(imported, ids, numbers, ['cpu'], on);
writeFileSync(out + '.bin', whole.module);
writeFileSync(out + '.ldr', await patchFirmware(imported, whole, stock, {profiling: false, settings: on}));
const refusal = async changed => {
  const kit = await importMachinePack(site, changed);
  linkKit(kit, ids, null, ['cpu'], {});           // off: unaffected
  try { linkKit(kit, ids, null, ['cpu'], on); } catch (error) { return error.message; }
  throw new Error('not refused');
};
const {l2, ...older} = pack;
const earlier = await refusal(older);
const shared = Object.keys(l2.objects);
const differs = shared.length ? await refusal({...pack, l2: {...l2, objects: {...l2.objects, [shared[0]]: '0'.repeat(64)}}}) : '';
console.log(JSON.stringify({compared, blobs, packPlans: Object.keys(l2.plans).sort(), earlier, differs, shared}));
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

        # The on-chip loader at 1 (a switch, kit.l2): the builder finalizes the same blobs and records from the
        # kit's plans and its own link, so the OS is sdk.py build's with cpu at that setting.
        self.assertEqual(kit['switches'], ['l2_loader'])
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
        from test_machine_pack import FEATURE_SERVICES
        self.assertEqual(kit['variants']['build'], dict(services=sorted(['amp_envelope', 'kit_controls', 'played_pad',
                                                                         'track_instrument', *FEATURE_SERVICES]),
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

    def test_a_pack_machine_with_on_chip_l2_is_sdk_py_build(self):
        # A pack carries its machines' on-chip loader plans (tooling/machine_pack.py loader_part): imported into a
        # site carrying cpu, every selection with On-chip L2 at 1 links as the kit exported natively with all the
        # machines does, and the whole collection is sdk.py build's. A pack without plans, or whose plan names a
        # shared object the site holds otherwise, is refused with On-chip L2 on and links with it off. The pack's
        # author need not carry cpu: its plans then come from the native package (browser_kit.loader_plans).
        from tooling import browser_kit, machine_pack
        from tooling.pipeline import tool_paths
        cpu = ROOT / 'extensions/cpu'
        # The effect divides by a value known only at run time, so its hot set takes an SDK object (the arithmetic
        # runtime's division) and its plan names one the site must hold the same.
        effect = self.work() / 'probefx'
        shutil.copytree(FIXTURES / 'probefx', effect)
        source = (effect / 'fx.cpp').read_text(encoding='utf-8')
        constant = 'step = difference / 64;'
        self.assertIn(constant, source)
        (effect / 'fx.cpp').write_text(source.replace(
            constant, 'step = difference / (64 + (target & 1));'), encoding='utf-8')
        # The site holds the sample engine: a pack never adds a service (samples) its site does not link.
        site = (FIXTURES / 'probesample',)
        pack = (effect, FIXTURES / 'probesynth')
        site_dir = self.export(*site, extensions=[cpu])
        native_dir = self.export(*site, *pack, extensions=[cpu])
        whole = json.loads((native_dir / 'kit.json').read_text(encoding='utf-8'))
        for m in whole['machines']:
            if m['id'] == 'probesample':
                m['origin'] = 'catalog'
        pack_file = machine_pack.write(whole, self.work(), 'Test pack')
        # The same pack from its author's collection without cpu.
        plain_dir = self.export(*site, *pack)
        plain = json.loads((plain_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertNotIn('l2', plain)
        for m in plain['machines']:
            if m['id'] == 'probesample':
                m['origin'] = 'catalog'
        plans = browser_kit.loader_plans(plain_dir / 'source', tool_paths(toolchain() / 'bin'), toolchain())
        owners = {'probefx', 'probesynth'}
        part = machine_pack.loader_part(plain, owners, plans)
        self.assertEqual(sorted(part['plans']), sorted(owners))
        self.assertTrue(part['objects'], 'no plan names an SDK object')
        site_kit = json.loads((site_dir / 'kit.json').read_text(encoding='utf-8'))
        site_hashes = {o['name']: o['sha256'] for o in site_kit['objects']}
        self.assertEqual(part['objects'], {name: site_hashes.get(name) for name in part['objects']})
        plain_pack = machine_pack.write(plain, self.work(), 'Test pack', plans)
        declared = json.loads((cpu / 'extension.json').read_text(encoding='utf-8'))['capabilities']
        loader = self.work() / 'cpu-l2'
        loader.mkdir()
        (loader / 'extension.json').write_text(json.dumps({
            'id': 'cpu', 'name': 'CPU, on-chip L2 on', 'description': 'Test: cpu with on-chip L2 on.',
            'claims': [], 'actions': [], 'capabilities': declared, 'settings': {'l2_loader': 1}}), encoding='utf-8')
        built = self.build(*site, *pack, extensions=[loader], profiling='off')
        report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))['l2_loader']
        for packed in (pack_file, plain_pack):
            out = self.work() / 'imported'
            result = subprocess.run(['node', '--input-type=module', '-e', IMPORT_L2, str(site_dir / 'kit.json'),
                                     str(packed), str(native_dir / 'kit.json'), str(stock_os()),
                                     str(built / 'layout.json'), str(out)], cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr[-3000:])
            outcome = json.loads(result.stdout)
            self.assertEqual(outcome['compared'], 2 ** 3 - 1)
            self.assertEqual(outcome['packPlans'], ['probefx', 'probesynth'])
            self.assertEqual(outcome['blobs'], len(report['blobs']))
            self.assertGreaterEqual(outcome['blobs'], 2)
            self.assertEqual(out.with_suffix('.bin').read_bytes(), (built / 'analysis/module.bin').read_bytes())
            self.assertEqual(out.with_suffix('.ldr').read_bytes(), (built / 'candidate/os.ldr').read_bytes())
            self.assertIn('comes from an earlier Open-XY release', outcome['earlier'])
            self.assertTrue(outcome['shared'], 'no plan names an SDK object')
            self.assertIn("this site's differs", outcome['differs'])

    def test_a_site_kit_takes_a_pack_using_services_its_own_machines_do_not(self):
        # A site of a synth and an effect links no audio snapshots, track stage, device identity or
        # arithmetic runtime. Its kit carries them, so a pack of synths and an effect showing their own
        # audio, a synth with a track stage, one reading the device identity and one dividing floats
        # imports: every selection then links as a kit exported with all of them does. Without the
        # pack, the site's own build is unchanged; a kit carrying less refuses what it lacks.
        from test_machine_pack import FEATURE_SERVICES
        import base64
        from tooling import machine_pack, native
        from tooling.formats import elf_sections
        work = self.work()
        float_synth_folder(work / 'probediv')
        site = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        pack = (FIXTURES / 'probescope', FIXTURES / 'probemeter', FIXTURES / 'probestage', FIXTURES / 'probeident',
                work / 'probediv')
        site_dir = self.export(*site)
        kit = json.loads((site_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertEqual(kit['variants']['build'], dict(services=FEATURE_SERVICES, defines=[], headers=['control_interaction']))
        self.assertFalse(any(o.get('runtime') for o in kit['objects']))
        carried = kit['variants']['objects']
        self.assertTrue(all(o['owner'] is None for o in carried))
        self.assertEqual({o['name'] for o in carried if o.get('service') in FEATURE_SERVICES},
                         {'sdk/telemetry_protocol.o', 'sdk/telemetry_native.o', 'sdk/telemetry_hooks.o',
                          'sdk/telemetry_registry.o', 'sdk/track_call.o', 'sdk/track_stage.o', 'sdk/device_identity.o',
                          'sdk/device_identity_hooks.o'})
        self.assertIn('sdk/runtime/_div_sf.o', {o['name'] for o in carried if o.get('runtime')})
        # Every reviewed runtime member, carried without the debug information no link places
        # (runtime.strip_metadata): the images below link them and equal the native build's.
        members = [base64.b64decode(o['bytes']) for o in carried if o.get('runtime')]
        self.assertEqual(len(members), len(native.runtime.MEMBERS))
        self.assertTrue(all(h[5] == 0 for data in members for _at, h in elf_sections(data) if h[1] == 1 and not h[2] & 2))
        self.assertLess(sum(len(data) for data in members), 128 * 1024)
        self.assertEqual(kit['variants']['serviceFallbacks'],
                         {'track_stage': {'mixer': {'sdk_mixer_begin': 'kit_absent'}},
                          'device_identity': {'master_bus': {'sdk_master_receive': 'kit_absent'}}})
        # Without a pack, the site's build: its kit links the same image as sdk.py build of its machines.
        plain = self.build(*site)
        module, firmware = self.link(site_dir, plain, [], {})
        self.assertEqual(module, (plain / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (plain / 'candidate/os.ldr').read_bytes())
        # The pack, as its author exports it from the site's collection with the pack's machines.
        native_dir = self.export(*site, *pack)
        whole = json.loads((native_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertTrue(any(o['name'] == 'sdk/runtime/_div_sf.o' for o in whole['objects']))
        for m in whole['machines']:
            if m['id'] in ('probesynth', 'probefx'):
                m['origin'] = 'catalog'
        pack_file = machine_pack.write(whole, self.work(), 'Test pack')
        result = subprocess.run(['node', '--input-type=module', '-e', IMPORT, str(site_dir / 'kit.json'), str(pack_file),
                                 str(native_dir / 'kit.json'), str(stock_os())], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        outcome = json.loads(result.stdout)
        self.assertEqual(outcome['compared'], 2 ** 7 - 1)
        self.assertEqual(outcome['build'], {key: whole['build'][key] for key in ('services', 'defines', 'headers')})
        # A site kit without the runtime members or a service (one exported before kits carried
        # them) refuses the machine needing it, and says to export the site's kit again.
        for strip, refusal in (('runtime', r'probediv needs ___\w+, which this site.s SDK objects do not provide\. '
                                           r'Export the site.s kit again'),
                               ('telemetry', r'probescope needs the telemetry service, which this site does not link.*'
                                             r'export the site.s kit again')):
            result = subprocess.run(['node', '--input-type=module', '-e', REFUSE, str(site_dir / 'kit.json'), str(pack_file),
                                     strip], cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr[-3000:])
            self.assertRegex(result.stdout, refusal)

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


    def test_a_pack_heap_synth_links_into_module_memory_with_the_4_mib_layout(self):
        # A pack carries its heap synth's units for the 4 MiB layout (tooling.machine_pack.write); imported into a
        # site without it, every selection links at both layouts as the kit exported with the synth does.
        from tooling import machine_pack
        site_dir = self.export(FIXTURES / 'probesynth')
        native_dir = self.export(FIXTURES / 'probesynth', FIXTURES / 'voiceheap')
        whole = json.loads((native_dir / 'kit.json').read_text(encoding='utf-8'))
        for m in whole['machines']:
            if m['id'] == 'probesynth':
                m['origin'] = 'catalog'
        pack_file = machine_pack.write(whole, self.work(), 'Test pack')
        result = subprocess.run(['node', '--input-type=module', '-e', IMPORT_LAYOUTS, str(site_dir / 'kit.json'), str(pack_file),
                                 str(native_dir / 'kit.json'), str(stock_os())], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        # Selections compared with standard memory, with the 4 MiB layout, and the units the pack moved.
        self.assertEqual(result.stdout.split(), ['3', '3', 'voiceheap/voice.o,voiceheap/registration.o'])


if __name__ == '__main__':
    unittest.main()
