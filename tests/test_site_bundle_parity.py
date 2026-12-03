"""Encrypted site bundles end to end (heavy: the pinned Blackfin tools and the stock OS): a site kit and a kit
exported with the bundle's machines after the site's, the bundle sealed from them, and the builder's unlock and
splice; a selection with the bundle's machines then links to exactly the OS `sdk.py build` makes of it."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from off_path_code import FIXTURES, toolchain
from tooling import site_bundle
from tooling.pipeline import ROOT

UNLOCK = b'a file its user owns' * 7


def stock_os():
    path = os.environ.get('OPXY_TEST_STOCK_OS')
    return Path(path) if path and Path(path).is_file() else None


# Unlocks the bundle against the site kit as the builder does (site-bundle.mjs), then links every machine of the
# spliced kit numbered with the native package's layout, with the extensions and settings given, and writes the
# module and the OS.
LINK = '''
import {readFileSync, writeFileSync} from 'node:fs';
import {openKit, linkKit, patchFirmware, readLayout} from './builder/core.mjs';
import * as b from './builder/site-bundle.mjs';
const [kitFile, bundleFile, unlockFile, stockFile, layoutFile, extensions, settings, profiling, out] = process.argv.slice(1);
const site = JSON.parse(readFileSync(kitFile, 'utf8'));
const read = b.readBundle(site, new Uint8Array(readFileSync(bundleFile)));
const payload = await b.openBundle(read, await b.bundleKey(read, new Uint8Array(readFileSync(unlockFile))));
const kit = await openKit(b.spliceBundle(site, payload));
const numbers = readLayout(kit, JSON.parse(readFileSync(layoutFile, 'utf8'))).machines;
const linked = linkKit(kit, kit.machines.map(m => m.id), numbers, JSON.parse(extensions), JSON.parse(settings));
writeFileSync(out + '.bin', linked.module);
writeFileSync(out + '.ldr', await patchFirmware(kit, linked, new Uint8Array(readFileSync(stockFile)),
  {settings: JSON.parse(settings), profiling: profiling === 'on'}));
'''


@unittest.skipUnless(toolchain() and stock_os(), 'needs the pinned Blackfin tools (OPXY_TEST_COMPILER) and the '
                                                 'stock OS (OPXY_TEST_STOCK_OS)')
class SiteBundleParity(unittest.TestCase):
    def work(self):
        folder = Path(tempfile.mkdtemp(prefix='site-bundle-'))
        self.addCleanup(shutil.rmtree, folder, ignore_errors=True)
        return folder

    def sdk(self, command, *machines, extensions=(), options=()):
        out = self.work() / command
        result = subprocess.run(
            [sys.executable, str(ROOT / 'sdk.py'), command, '--stock-os', str(stock_os()), '--out', str(out),
             '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()), *options,
             *(a for m in machines for a in ('--machine', str(m))), *(a for e in extensions for a in ('--extension', str(e)))],
            cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        return out

    def settings_extension(self, settings):
        folder = self.work() / 'cpu'
        folder.mkdir()
        declared = json.loads((ROOT / 'extensions/cpu/extension.json').read_text(encoding='utf-8'))['capabilities']
        (folder / 'extension.json').write_text(json.dumps({
            'id': 'cpu', 'name': 'CPU, test settings', 'description': 'Test: cpu at these settings.', 'claims': [],
            'actions': [], 'capabilities': declared, 'settings': settings}), encoding='utf-8')
        return folder

    def test_a_selection_with_bundle_machines_is_sdk_py_build_of_the_combined_collection(self):
        # The bundle's machine uses only what the site's collection already builds (seal refuses otherwise).
        site_machines = [FIXTURES / 'probesynth', FIXTURES / 'probefx', FIXTURES / 'probesample']
        bundle_machines = [FIXTURES / 'probesources']
        cpu = ROOT / 'extensions/cpu'
        host = ('--host-cxx', os.environ.get('OPXY_TEST_HOST_CXX', 'g++'), '--personal')
        site = self.sdk('kit', *site_machines, extensions=[cpu], options=host)
        combined = self.sdk('kit', *site_machines, *bundle_machines, extensions=[cpu], options=host)
        work = self.work()
        unlock = work / 'unlock.bin'
        unlock.write_bytes(UNLOCK)
        site_kit = json.loads((site / 'kit.json').read_text(encoding='utf-8'))
        bundle = work / 'bundle.json'
        bundle.write_bytes(site_bundle.seal(site_kit, json.loads((combined / 'kit.json').read_text(encoding='utf-8')),
                                            UNLOCK, 'the test file'))
        # The site lists it: its kit names its identity (browser_kit.list_bundles).
        site_kit['site'] = site_bundle.site_identity(site_kit)
        listed = work / 'kit.json'
        listed.write_text(json.dumps(site_kit), encoding='utf-8')
        for name, settings, profiling in (('plain', None, 'on'), ('l2', {'l2_loader': 1}, 'on'),
                                          ('fast', {'fast_helpers': 1}, 'off')):
            with self.subTest(name):
                extensions = [self.settings_extension(settings)] if settings else []
                built = self.sdk('build', *site_machines, *bundle_machines, extensions=extensions,
                                 options=('--sweep', 'off', '--profiling', profiling))
                out = work / name
                result = subprocess.run(['node', '--input-type=module', '-e', LINK, str(listed), str(bundle), str(unlock),
                                         str(stock_os()), str(built / 'layout.json'),
                                         json.dumps(['cpu'] if settings else []), json.dumps(settings or {}), profiling,
                                         str(out)], cwd=ROOT, capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr[-3000:])
                self.assertEqual(out.with_suffix('.bin').read_bytes(), (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(out.with_suffix('.ldr').read_bytes(), (built / 'candidate/os.ldr').read_bytes())


if __name__ == '__main__':
    unittest.main()
