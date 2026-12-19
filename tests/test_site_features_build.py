"""Site features (catalog/bundles.json "features", tooling/machines.py site_features) on real objects, with the pinned
Blackfin compiler: a site that declares none compiles its module byte for byte as one without the catalog, and each
feature compiles exactly its own units in another form, every other object byte for byte the same."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from off_path_code import FIXTURES, toolchain
from tooling.machines import SITE_FEATURES
from tooling.pipeline import ROOT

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
# A site's kinds without any machine using a feature: a synth, a sample engine, an effect, a drum kit with the
# played-pad snapshot (SDK 1.21), and a synth with a Shift row (which links the step locks' unit, as a padMix kit does).
MACHINES = ('probesynth', 'probesample', 'probefx', 'probekit21', 'probeshift')
# Every SDK unit each feature compiles in another form (docs/catalog.md#site-features); every other object of the
# build stays byte for byte the same. drum_values.hpp's unpack (OPXY_KIT_CONTROLS) reaches the played-pad snapshot
# (drum_trigger) and the step locks' note-start pad payload (drum_locks).
FEATURE_UNITS = {'kit_controls': ('drum_locks', 'drum_synthesis_stock', 'drum_trigger', 'drum_values_stock',
                                  'sample_cache'),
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

    def test_each_feature_changes_exactly_its_units(self):
        off = self.module([])
        units = sorted(name for name in off if name.endswith('.o'))
        for feature in SITE_FEATURES:
            with self.subTest(feature):
                on = self.module([feature])
                self.assertEqual(sorted(name for name in on if name.endswith('.o')), units)
                changed = sorted(name for name in units if on[name] != off[name])
                self.assertEqual(changed, sorted(self.object(units, unit) for unit in FEATURE_UNITS[feature]))

    def object(self, objects, unit):
        """The one object the build writes for an SDK unit (sdk/<unit>.o in its plan)."""
        found = [name for name in objects if name == f'sdk/{unit}.o' or name.endswith(f'/sdk/{unit}.o')]
        self.assertEqual(len(found), 1, unit)
        return found[0]


if __name__ == '__main__':
    unittest.main()
