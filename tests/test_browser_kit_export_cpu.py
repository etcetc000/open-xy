"""The cpu extension and On-chip L2 on the site, as sdk.py build builds them, and their recovery.

One of the test_browser_kit_export_*.py modules: the browser builder export (`sdk.py kit`) run end to end, split so
the parallel suite runs the parts side by side. Their helpers are in browser_kit_export_support.py."""
import base64
import json
import shutil
import subprocess
import unittest

from browser_kit_export_support import RECOVER_L2, KitExport, needs_tools, stock_os
from off_path_code import FIXTURES
from tooling.pipeline import ROOT


@needs_tools
class BrowserKitExport(KitExport, unittest.TestCase):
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


    def test_with_linked_extensions_and_a_heap_synth_at_4_mib_on_chip_l2_is_sdk_py_build(self):
        # The builder's link and sdk.py build agree on the on-chip loader's place and on what it copies:
        # - with a linked extension, the SDK's own extension units link before the loader's units, which go after
        #   every SDK unit and before the extension's objects (browser_kit.loader_position, native.sdk_plan);
        # - a heap synth's units for the 4 MiB layout share their names with the standard units (memoryKit): the
        #   kit's verdicts name each build's bytes, and the export proves those of the 4 MiB build too, so its level
        #   table is copied to L2 in both (l2_loader.Link.identity, native.l2_loader_layout).
        work = self.work()
        heap = work / 'voiceheap'
        shutil.copytree(FIXTURES / 'voiceheap', heap)
        engine = (heap / 'engine.cpp').read_text(encoding='utf-8')
        table = ('// Output levels, a constant table the audio code reads (on-chip L2 copies it).\n'
                 'const opxy::i32 kLevels[8] = {0x7fffffff, 0x6fffffff, 0x5fffffff, 0x4fffffff,\n'
                 '                              0x3fffffff, 0x2fffffff, 0x1fffffff, 0x0fffffff};\n')
        engine = engine.replace('namespace voiceheap {\n', 'namespace voiceheap {\n' + table, 1)
        played = 'output[i] = opxy::q31::multiply((dry >> 1) + (wet >> 1), parameters[2]);'
        self.assertIn(played, engine)
        engine = engine.replace(played, 'output[i] = opxy::q31::multiply(opxy::q31::multiply((dry >> 1) + (wet >> 1), '
                                        'parameters[2]), kLevels[(voice.write >> 9) & 7]);')
        (heap / 'engine.cpp').write_text(engine, encoding='utf-8')
        machines = (FIXTURES / 'probesynth', heap)
        probe = ROOT / 'tests/fixtures/extension_probe'
        cpu = ROOT / 'extensions/cpu'
        kit_dir = self.export(*machines, extensions=[cpu, probe])
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        names = [o['name'] for o in kit['objects']]
        self.assertLess(names.index('sdk/extension_runtime.o'), names.index('sdk/l2_loader.o'))
        self.assertEqual(names.index('sdk/l2_loader_hooks.o') + 1, names.index('sdk/extension_probe.o'))
        self.assertTrue(kit['layoutObjects']['expanded'])
        declared = json.loads((cpu / 'extension.json').read_text(encoding='utf-8'))['capabilities']
        loader = work / 'cpu-l2'
        loader.mkdir()
        (loader / 'extension.json').write_text(json.dumps({
            'id': 'cpu', 'name': 'CPU, on-chip L2 on', 'description': 'Test: cpu with on-chip L2 on.',
            'claims': [], 'actions': [], 'capabilities': declared, 'settings': {'l2_loader': 1}}), encoding='utf-8')
        for memory in ('standard', 'expanded'):
            with self.subTest(memory=memory):
                built = self.build(*machines, extensions=[loader, probe], profiling='off', memory=memory)
                report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                blobs = {b['owner']: b for b in report['l2_loader']['blobs']}
                self.assertEqual(sorted(blobs), ['probesynth', 'voiceheap'])
                self.assertTrue(blobs['voiceheap']['tables'], blobs['voiceheap'])
                module, firmware = self.link(kit_dir, built, ['cpu', 'probe'], {'l2_loader': 1}, 'off', memory)
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())

if __name__ == '__main__':
    unittest.main()
