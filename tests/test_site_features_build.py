"""Site features (catalog/bundles.json "features", tooling/machines.py site_features) on real objects, with the pinned
Blackfin compiler: a site that declares none compiles its module byte for byte as one without the catalog, and every
SDK unit each feature changes still compiles in its "on" form."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

from machine_fixtures import fixture
from off_path_code import FIXTURES, toolchain
from tooling import native
from tooling.machines import SITE_FEATURES
from tooling.pipeline import ROOT, config

# The direct native compile (sdk.py compile) with catalog/bundles.json read from the file given first.
COMPILE = '''
import sys
from pathlib import Path
from unittest import mock
sys.path.insert(0, sys.argv[1])
from tooling import native
with mock.patch('tooling.machines.BUNDLE_CATALOG', Path(sys.argv[2])):
    raise SystemExit(native.main(sys.argv[3:], 'compile'))
'''
# A site's kinds without any machine using a feature: a synth, a sample engine, an effect, a drum kit.
MACHINES = ('probesynth', 'probesample', 'probefx', 'probekit16')
# The shared units each feature compiles in another form (docs/catalog.md#site-features).
FEATURE_UNITS = {'kit_controls': ('sample_cache', 'drum_values_stock', 'drum_synthesis_stock'),
                 'model_edit': ('drum_synthesis_stock',), 'control_interaction': ('synth_controls',)}


@unittest.skipUnless(toolchain(), 'needs the pinned Blackfin tools (OPXY_TEST_COMPILER)')
class SiteFeatureBuilds(unittest.TestCase):
    def work(self):
        folder = Path(tempfile.mkdtemp(prefix='site-features-'))
        self.addCleanup(shutil.rmtree, folder, ignore_errors=True)
        return folder

    def catalog(self, folder, features):
        path = folder / 'bundles.json'
        if features is not None:
            path.write_text(json.dumps(dict(schema=1, features=features)), encoding='utf-8')
        return path

    def module(self, features):
        folder = self.work()
        out = folder / 'out'
        command = [sys.executable, '-c', COMPILE, str(ROOT), str(self.catalog(folder, features)),
                   '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()), '--out', str(out),
                   '--overwrite', *(a for m in MACHINES for a in ('--machine', str(FIXTURES / m)))]
        run = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=1800)
        self.assertEqual(run.returncode, 0, run.stdout[-3000:] + run.stderr[-3000:])
        return {p.relative_to(out).as_posix(): p.read_bytes() for p in sorted(out.rglob('*'))
                if p.is_file() and p.suffix in ('.bin', '.elf', '.o')}

    def test_no_features_compiles_the_same_module_as_no_catalog(self):
        without, empty = self.module(None), self.module([])
        self.assertTrue(any(name.endswith('.bin') for name in without))
        self.assertEqual(sorted(empty), sorted(without))
        for name in without:
            with self.subTest(name):
                self.assertEqual(empty[name], without[name])

    def test_every_unit_a_feature_changes_compiles_in_its_on_form(self):
        machines = [fixture(name) for name in MACHINES]
        profile, gcc = config(), native.compiler_paths(toolchain())
        assembler = str(toolchain() / 'bin' / ('bfin-elf-as' + ('.exe' if os.name == 'nt' else '')))

        def units(folder, features):
            with mock.patch('tooling.machines.BUNDLE_CATALOG', self.catalog(folder, features)):
                services = native.active_services(profile, native.service_users(machines))
                defines = native.sdk_unit_defines(profile, machines)
                source = native.sdk_unit_source(machines, defines, native.shared_headers(machines), services, '0.0.1')
                made = {}
                for _name, m, step in native.plan(machines, profile):
                    if m is None:
                        unit = source(folder, step)
                        path = Path(unit[1])
                        made[step] = (unit, path.read_bytes() if path.is_absolute() and path.is_relative_to(folder)
                                      else None)
                return made

        for feature in SITE_FEATURES:
            with self.subTest(feature):
                off_folder, on_folder = self.work(), self.work()
                off, on = units(off_folder, []), units(on_folder, [feature])
                # Each of its units is made otherwise with the feature on, and compiles.
                for step in FEATURE_UNITS[feature]:
                    self.assertNotEqual(on[step], off[step], step)
                    _kind, source, includes, defines = on[step][0]
                    native.compile_cxx(gcc['cxx'], assembler, source, on_folder / (step + '.o'), includes, defines)
                    self.assertTrue((on_folder / (step + '.o')).stat().st_size > 0, step)


if __name__ == '__main__':
    unittest.main()
