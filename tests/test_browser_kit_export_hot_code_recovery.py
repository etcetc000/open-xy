"""hot_code beside the capabilities that claim the free tail or move stock data, and the
builder's recovery of an OS built with it.

One of the test_browser_kit_export_*.py modules: the browser builder export (`sdk.py kit`) run end to end, split so
the parallel suite runs the parts side by side. Their helpers are in browser_kit_export_support.py."""
import json
import unittest

from browser_kit_export_support import KitExport, needs_tools, has_setting, stock_os
from off_path_code import FIXTURES


@needs_tools
class BrowserKitExport(KitExport, unittest.TestCase):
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


if __name__ == '__main__':
    unittest.main()
