"""hot_code on the site as sdk.py build builds it: alone, with On-chip L2, and with a Drumline page.

One of the test_browser_kit_export_*.py modules: the browser builder export (`sdk.py kit`) run end to end, split so
the parallel suite runs the parts side by side. Their helpers are in browser_kit_export_support.py."""
import json
import unittest

from browser_kit_export_support import KitExport, needs_tools
from off_path_code import FIXTURES


@needs_tools
class BrowserKitExport(KitExport, unittest.TestCase):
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


if __name__ == '__main__':
    unittest.main()
