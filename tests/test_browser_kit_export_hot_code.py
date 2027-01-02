"""hot_code on the site as sdk.py build builds it: alone, with On-chip L2, and with a Drumline page.

One of the test_browser_kit_export_*.py modules: the browser builder export (`sdk.py kit`) run end to end, split so
the parallel suite runs the parts side by side. Their helpers are in browser_kit_export_support.py."""
import base64
import json
import unittest

from browser_kit_export_support import KitExport, needs_tools
from off_path_code import FIXTURES


@needs_tools
class BrowserKitExport(KitExport, unittest.TestCase):
    def test_the_site_builds_hot_code_as_sdk_py_build(self):
        # A kit exported from a collection that declares hot_code and names its plan: selecting the extension, the
        # builder places the audio code and runs the step as sdk.py build does, profiling on and off. hot_code has no
        # setting, so the kit's row carries none.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        collection = self.hot_collection(*machines)
        kit_dir = self.export(collection=collection)
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        entry = next(e for e in kit['extensions'] if e['id'] == 'hot_test')
        self.assertNotIn('settings', entry)
        self.assertEqual(kit['hotCode']['regions'][0]['entry'], '0x8d51c480')
        # The export's own check linked the selections with the extension (the step on) in the browser and with GNU
        # ld and the placed script, and their modules were the same: a placed link orders every group's objects as
        # GNU ld reads the script. It linked them with hot_code 0 too, as only recovery of an earlier OS does.
        checked = json.loads((kit_dir / 'reference/selections.json').read_text(encoding='utf-8'))
        self.assertTrue(any('hot_test' in r['extensions'] and 'settings' not in r for r in checked),
                        'no selection checked with the extension')
        self.assertTrue(any(r.get('settings', {}).get('hot_code') == 0 for r in checked), 'no recovery link checked')
        for profiling in ('on', 'off'):
            with self.subTest(profiling=profiling):
                on = self.build(collection=collection, profiling=profiling)
                self.assertGreater(json.loads((on / 'analysis/compile-report.json').read_text(
                    encoding='utf-8'))['code_placement']['sections'], 0)
                module, firmware = self.link(kit_dir, on, ['hot_test'], {}, profiling)
                self.assertEqual(module, (on / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (on / 'candidate/os.ldr').read_bytes())
                self.assertNotEqual(firmware, (on / 'analysis/linked-os.ldr').read_bytes())

    def test_hot_code_and_on_chip_l2_together_build_as_sdk_py_build(self):
        # A site offering hot_code with On-chip L2 declared: with both on the builder places the audio code first and
        # runs the loader's two links over that placed order, as sdk.py build's links reuse the placed script, and the
        # moved log ring is a free-tail claim on both sides (Drumline's home goes below it). hot_code alone too, as
        # recovery links it (On-chip L2 0) and sdk.py build builds an extension declaring hot_code without the loader.
        from tooling import l2_loader
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        kit_dir = self.export(collection=self.hot_collection(*machines, also=['l2_loader']))
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertEqual(sorted(kit['l2']['plans']), ['probefx', 'probesynth'])
        def startup(objects):
            return base64.b64decode(next(o['bytes'] for o in objects if o['name'] == 'sdk/startup.o'))

        # The registration call belongs only to the enabled variant, including during recovery.
        self.assertNotIn(b'sdk_l2_startup', startup(kit['objects']))
        self.assertIn(b'sdk_l2_startup', startup(kit['switchUnits']['l2_loader']))
        self.assertEqual(kit['tailClaims']['l2_loader'],
                         [[l2_loader.RING_HOME, l2_loader.RING_HOME + l2_loader.RING_BYTES]])
        for loader in (True, False):
            with self.subTest(l2_loader=loader):
                built = self.build(collection=self.hot_collection(*machines, also=['l2_loader'] if loader else []),
                                   profiling='off')
                report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                self.assertIn('code_placement', report)
                self.assertEqual('l2_loader' in report, loader)
                if loader:
                    record = json.loads((built / 'analysis/hot-code.json').read_text(encoding='utf-8'))
                    home = int(record['report']['drumline']['moved_to'], 16)
                    self.assertLessEqual(home + record['report']['drumline']['bytes'], l2_loader.RING_HOME)
                module, firmware = self.link(kit_dir, built, ['hot_test'], {} if loader else {'l2_loader': 0}, 'off')
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())

    def test_an_offering_site_with_a_drumline_page_builds_as_sdk_py_build(self):
        # A collection offering hot_code (every SDK unit with OPXY_HOT_CODE) with a kit, a Drumline page extension and
        # a master processor: its kit carries those objects, and the builder's OS is sdk.py build's, the page's whole
        # loads of stock's render pointed at the render's new place as the native step points them.
        import off_path_code
        from tooling import native
        work = self.work()
        kit, page, master = work / 'kit', work / 'probepage', work / 'probemaster'
        off_path_code.kit_folder(kit, {})
        off_path_code.page_folder(page)
        off_path_code.master_folder(master)
        machines, extensions = (FIXTURES / 'probesynth', FIXTURES / 'probefx', kit), (page, master)
        selected = ['hot_test', 'probepage', 'probemaster']
        collection = self.hot_collection(*machines, extensions=extensions)
        kit_dir = self.export(collection=collection)
        on = self.build(collection=collection, profiling='off')
        record = json.loads((on / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        self.assertTrue(record['report']['drumline']['module_loads'], 'no whole load of the render was pointed')
        self.assertTrue((on / native.HOT_CODE_PLAN).is_file())
        module, firmware = self.link(kit_dir, on, selected, {}, 'off')
        self.assertEqual(module, (on / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (on / 'candidate/os.ldr').read_bytes())


if __name__ == '__main__':
    unittest.main()
