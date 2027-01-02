"""What the test_browser_kit_export_*.py modules share: the export, build and link helpers and the builder's link and
recovery scripts. The tests were one module, about 45 minutes alone and so a floor under the parallel suite, which runs
a module per process; split, they run side by side. Not a test module: the suite collects test_*.py only.

The browser builder export (`sdk.py kit`) run end to end: the native package, the kit's objects and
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

from off_path_code import toolchain
from tooling.pipeline import ROOT


def stock_os():
    path = os.environ.get('OPXY_TEST_STOCK_OS')
    return Path(path) if path and Path(path).is_file() else None


# Links the kit's whole collection as the builder does, numbered with a native package's layout, with the
# extensions and settings given, and writes the module and the firmware (profiling on or off), with standard
# memory, the builder's experimental larger memory (memoryKit) or full memory (fullMemoryKit).
LINK = '''
import {readFileSync, writeFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, readLayout, memoryKit, fullMemoryKit} from './builder/core.mjs';
const [kitFile, stockFile, layoutFile, extensions, settings, profiling, memory, out] = process.argv.slice(1);
const opened = await openKit(JSON.parse(readFileSync(kitFile, 'utf8')));
const kit = memory === 'full' ? fullMemoryKit(opened) : memoryKit(opened, memory === 'expanded');
const numbers = readLayout(kit, JSON.parse(readFileSync(layoutFile, 'utf8'))).machines;
const linked = linkKit(kit, kit.machines.map(m => m.id), numbers, JSON.parse(extensions), JSON.parse(settings));
writeFileSync(out + '.bin', linked.module);
writeFileSync(out + '.ldr', await patchFirmware(kit, linked, new Uint8Array(readFileSync(stockFile)),
  {settings: JSON.parse(settings), profiling: profiling === 'on'}));
'''

# Links the kit's whole collection at the settings given, with standard or full memory, patches the stock OS and
# recovers it: prints whether the recovered stock is the stock OS, and the selection, extensions, memory and settings
# recovery reports.
RECOVER = '''
import {readFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, recoverFirmware, readLayout, fullMemoryKit} from './builder/core.mjs';
const [kitFile, stockFile, layoutFile, extensions, settings, profiling, memory] = process.argv.slice(1);
const kit = await openKit(JSON.parse(readFileSync(kitFile, 'utf8'))), used = memory === 'full' ? fullMemoryKit(kit) : kit;
const stock = new Uint8Array(readFileSync(stockFile)), chosen = JSON.parse(settings);
const numbers = readLayout(kit, JSON.parse(readFileSync(layoutFile, 'utf8'))).machines;
const linked = linkKit(used, kit.machines.map(m => m.id), numbers, JSON.parse(extensions), chosen);
const firmware = await patchFirmware(used, linked, stock, {settings: chosen, profiling: profiling === 'on'});
const recovered = await recoverFirmware(kit, firmware, numbers);
console.log(JSON.stringify({stock: recovered.stock.length === stock.length && recovered.stock.every((v, i) => v === stock[i]),
  changed: firmware.length !== stock.length, selected: recovered.selected, extensions: recovered.extensions,
  memory: recovered.memory, settings: recovered.settings ?? {}}));
'''

# Links the whole collection with every extension with On-chip L2 off (as an OS made when it had a setting may hold
# it, with its range above 256 KB off too) and on (every build now) and recovers the image: the builder must find the
# same machines, extensions and value (recoverFirmware).
RECOVER_L2 = '''
import {readFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, recoverFirmware} from './builder/core.mjs';
const [kitFile, stockFile] = process.argv.slice(1);
const kit = await openKit(JSON.parse(readFileSync(kitFile, 'utf8')));
const stock = new Uint8Array(readFileSync(stockFile));
const ids = kit.machines.map(m => m.id), extensions = kit.extensions.map(e => e.id), out = [];
for (const value of [0, 1]) {
  const chosen = {l2_loader: value, l2_wide: value, l2_data: value};
  const linked = linkKit(kit, ids, null, extensions, chosen);
  const image = await patchFirmware(kit, linked, stock, {profiling: false, settings: chosen});
  const found = await recoverFirmware(kit, image);
  out.push({selected: found.selected, extensions: found.extensions, l2: found.settings?.l2_loader ?? 0,
            blobs: linked.l2?.blobs.length ?? 0});
}
console.log(JSON.stringify(out));
'''


# Each test module's class: skipped, as the one module's class was, without the tools or the stock OS.
needs_tools = unittest.skipUnless(toolchain() and stock_os(), 'needs the pinned Blackfin tools (OPXY_TEST_COMPILER) '
                                  'and the stock OS (OPXY_TEST_STOCK_OS)')


class KitExport:
    """The helpers of each module's BrowserKitExport (a unittest.TestCase): a mixin, so this module adds no tests."""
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
        native build; with profiling, without the mixed workload and the late-block counter, which the builder's
        profiling image never has (docs/profiling.md)."""
        out = self.work() / 'build'
        command = [sys.executable, str(ROOT / 'sdk.py'), 'build', '--stock-os', str(stock_os()), '--out', str(out),
                   '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()), '--sweep', 'off',
                   '--profiling', profiling, *(('--mix', 'off', '--late', 'off') if profiling == 'on' else ()),
                   *(['--collection', str(collection)] if collection else []),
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

    def hot_collection(self, *machines, also=(), extensions=(), plan=None):
        """A collection of these machines with a settings extension selecting load_governor, hot_code and the
        capabilities `also` names (each on: none has a setting), and `plan`, by default the one-region hot-code plan
        test_hot_code makes from the stock OS."""
        from test_hot_code import smoother_plan
        root = self.work()
        (root / 'cpu').mkdir()
        (root / 'cpu/extension.json').write_text(json.dumps({
            'id': 'hot_test', 'name': 'Hot test', 'description': 'Test: hot code.', 'claims': [], 'actions': [],
            'capabilities': ['load_governor', 'hot_code', *also]}),
            encoding='utf-8')
        (root / 'plan.json').write_text(json.dumps(plan or smoother_plan(stock_os().read_bytes())), encoding='utf-8')
        (root / 'collection.json').write_text(json.dumps({
            'schema': 1, 'machines': [{'path': str(m)} for m in machines],
            'extensions': [{'path': str(root / 'cpu')}, *({'path': str(e)} for e in extensions)],
            'hot_code': 'plan.json'}), encoding='utf-8')
        return root / 'collection.json'

    def recover(self, kit, package, extensions, settings, profiling='off', memory='standard'):
        result = subprocess.run(['node', '--input-type=module', '-e', RECOVER, str(kit / 'kit.json'), str(stock_os()),
                                 str(package / 'layout.json'), json.dumps(extensions), json.dumps(settings), profiling,
                                 memory],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-3000:])
        return json.loads(result.stdout)
