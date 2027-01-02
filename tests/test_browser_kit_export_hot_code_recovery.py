"""hot_code beside the capabilities that claim the free tail or move stock data, and the
builder's recovery of an OS built with it.

One of the test_browser_kit_export_*.py modules: the browser builder export (`sdk.py kit`) run end to end, split so
the parallel suite runs the parts side by side. Their helpers are in browser_kit_export_support.py."""
import json
import unittest

from browser_kit_export_support import KitExport, needs_tools, stock_os
from off_path_code import FIXTURES


@needs_tools
class BrowserKitExport(KitExport, unittest.TestCase):
    def test_hot_code_beside_every_capability_that_claims_the_free_tail(self):
        # Each capability that keeps something in the module reservation's free tail at run time (native.TAIL_CLAIMS)
        # on beside hot_code: the step's home stays clear of its range, and the site's OS is sdk.py build's.
        from tooling import native
        if not native.TAIL_CLAIMS:
            self.skipTest('no capability claims the free tail')
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        for service in native.TAIL_CLAIMS:
            with self.subTest(service=service):
                collection = self.hot_collection(*machines, also=[service])
                kit_dir = self.export(collection=collection)
                kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
                claimed = kit['tailClaims'][service]
                built = self.build(collection=collection, profiling='off')
                record = json.loads((built / 'analysis/hot-code.json').read_text(encoding='utf-8'))
                home, size = int(record['report']['drumline']['moved_to'], 16), record['report']['drumline']['bytes']
                self.assertFalse(any(lo < home + size and home < hi for lo, hi in claimed), (hex(home), claimed))
                module, firmware = self.link(kit_dir, built, ['hot_test'], {}, 'off')
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())

    def test_an_os_built_with_hot_code_recovers_stock_and_its_build(self):
        # The builder undoes the step (builder/hot_code.mjs unplace) and recovers stock byte for byte, and the build:
        # the selection, its extensions and hot_code on (1). So does it with each capability that adds its own records
        # or moves stock data (fast_memory, l2_loader) on beside it, where the SDK has them. An OS made when hot_code
        # had a setting, at 0, is recovered too, with that value.
        from tooling import extensions
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        present = [c for c in ('fast_memory', 'l2_loader') if c in extensions.capabilities()]
        for also in [[]] + [[c] for c in present]:
            with self.subTest(also=also):
                kit_dir = self.export(collection=self.hot_collection(*machines, also=also))
                package = kit_dir / 'source'
                for profiling in ('on', 'off'):
                    recovered = self.recover(kit_dir, package, ['hot_test'], {}, profiling)
                    self.assertTrue(recovered['stock'] and recovered['changed'], recovered)
                    self.assertEqual(sorted(recovered['selected']), ['probefx', 'probesynth'])
                    self.assertEqual(recovered['extensions'], ['hot_test'])
                    self.assertEqual(recovered['settings'].get('hot_code'), 1)
                    # A switch (l2_loader) is read from the image: on. fast_memory has no value to report.
                    if 'l2_loader' in also:
                        self.assertEqual(recovered['settings'].get('l2_loader'), 1, recovered)
                recovered = self.recover(kit_dir, package, ['hot_test'], {'hot_code': 0})
                self.assertTrue(recovered['stock'])
                self.assertEqual(recovered['settings'].get('hot_code'), 0)

    def test_full_memory_with_hot_code_builds_as_sdk_py_build_and_recovers(self):
        # Full memory moves the stock code the hot-code plan names, so the builder moves the plan too, both to run the
        # step and to undo it. The site's OS is sdk.py build's, and recovery gives back stock 1.2.1 itself.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        from tooling import extensions
        present = [c for c in ('fast_memory', 'l2_loader') if c in extensions.capabilities()]
        for also in ([], present):
            with self.subTest(also=also):
                collection = self.hot_collection(*machines, also=also)
                kit_dir = self.export(collection=collection)
                built = self.build(collection=collection, profiling='off', memory='full')
                module, firmware = self.link(kit_dir, built, ['hot_test'], {}, 'off', 'full')
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())
                for value in (1, 0):  # 0: an OS made when hot_code had a setting
                    settings = {} if value else {'hot_code': 0}
                    recovered = self.recover(kit_dir, built, ['hot_test'], settings, memory='full')
                    self.assertTrue(recovered['stock'], recovered)
                    self.assertEqual((sorted(recovered['selected']), recovered['extensions'], recovered['memory'],
                                      recovered['settings'].get('hot_code')),
                                     (['probefx', 'probesynth'], ['hot_test'], 'full', value))

    def test_a_fast_memory_move_inside_a_hot_code_region_builds_as_sdk_py_build(self):
        # The plan's second region (test_hot_code.MOVE_REGION) holds six of fast_memory's move sites. With both, the
        # builder's step takes them as the build's fixed bytes and copies the moved instructions, as sdk.py build's
        # step does: the site's module and OS are sdk.py build's, and the OS recovers to the selection, hot_code on.
        from test_hot_code import move_plan
        plan = move_plan(stock_os().read_bytes())
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        collection = self.hot_collection(*machines, also=['fast_memory'], plan=plan)
        kit_dir = self.export(collection=collection)
        built = self.build(collection=collection, profiling='off')
        record = json.loads((built / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        self.assertEqual(len([a for a in record['pinned']['regions'][1]['absorbed'] if a['kind'] == 'move']), 6)
        module, firmware = self.link(kit_dir, built, ['hot_test'], {}, 'off')
        self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())
        recovered = self.recover(kit_dir, kit_dir / 'source', ['hot_test'], {})
        self.assertTrue(recovered['stock'], recovered)
        self.assertEqual((recovered['extensions'], recovered['settings'].get('hot_code')), (['hot_test'], 1))


if __name__ == '__main__':
    unittest.main()
