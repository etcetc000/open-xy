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
from tooling import catalog
from tooling.pipeline import ROOT


@needs_tools
class BrowserKitExport(KitExport, unittest.TestCase):
    def test_the_cpu_extension_on_the_site_is_sdk_py_build(self):
        # The SDK's cpu extension in a kit, whole. The export's own checks link every checked selection with
        # and without it (with it, every capability on), and with fast_helpers 0 as recovery of an earlier OS links
        # it, against GNU ld, and the whole collection with it against the kit's native package.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        cpu = ROOT / 'extensions/cpu'
        kit_dir = self.export(*machines, extensions=[cpu])
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        declared = json.loads((cpu / 'extension.json').read_text(encoding='utf-8'))['capabilities']
        entry = next(e for e in kit['extensions'] if e['id'] == 'cpu')
        # Every kit carries the transport's stock calls, whether its collection links them or not.
        self.assertTrue({'stock_telemetry_tick', 'stock_telemetry_receive'} <= set(kit['definitions']))
        self.assertEqual((entry['capabilities'], entry['origin']), (declared, 'official'))
        self.assertNotIn('settings', entry)   # one switch: nothing to set
        self.assertEqual(sorted(o.get('service') for o in kit['objects'] if o.get('service') in
                                ('idle', 'block_trims', 'output_slack', 'fast_memory')),
                         ['block_trims'] * 2 + ['output_slack'] * 4)
        # fast_memory's data moves: the browser writes them, adds the fills and places the data symbols
        # (core.mjs dataSymbols), so the profile carries them and the kit defines none of them itself.
        self.assertEqual(len(kit['profile']['data_moves']), 2)
        self.assertFalse(set(kit['profile']['data_symbols']) & set(kit['definitions']))
        self.assertEqual({c: sorted(o['name'] for o in v['1']) for c, v in kit['unitSources'].items()},
                         {'fast_helpers': ['sdk/divide.o', 'sdk/memory.o']})
        # The kit's own copies of those units are the plain ones, though its package links the fast ones.
        plain_units = {o['name']: o['sha256'] for o in kit['unitSources']['fast_helpers']['0']}
        self.assertEqual({o['name']: o['sha256'] for o in kit['objects'] if o['name'] in plain_units}, plain_units)
        # cpu declares hot_code and this collection names no hot-code plan, so the export's build took the SDK's
        # shipped plan and the kit carries it: the builder runs the step with cpu, as sdk.py build does. The kit's
        # objects are compiled for hot code (native.hot_code_offered), so its build without cpu is not sdk.py build of
        # the machines alone, as for every kit that offers hot code (the release's site kit included).
        self.assertEqual(kit['hotCode'], json.loads(catalog.HOT_CODE_PLAN.read_text(encoding='utf-8')))
        checked = json.loads((kit_dir / 'reference/selections.json').read_text(encoding='utf-8'))
        self.assertTrue(any('cpu' in r['extensions'] and 'settings' not in r for r in checked), 'cpu never checked')
        self.assertTrue(any(r.get('settings', {}).get('hot_code') == 0 for r in checked), 'no recovery link checked')

        # With it, selected as the builder selects it (no settings), profiling on and off: the same OS as sdk.py
        # build with the cpu extension, every capability it names on: the fast helpers' units, fast_memory's moves,
        # fills and moved data symbols, and the on-chip loader (a switch, kit.l2) and its range above 256 KB, whose
        # blobs and records the builder finalizes from the kit's plans and its own link.
        self.assertEqual(kit['switches'], ['l2_loader', 'l2_wide', 'l2_data'])
        self.assertEqual(sorted(kit['l2']['plans']), ['probefx', 'probesynth'])
        self.assertEqual(sorted(o['name'] for o in kit['objects'] if o.get('service') == 'l2_loader'),
                         ['sdk/l2_loader.o', 'sdk/l2_loader_hooks.o'])
        for profiling in ('on', 'off'):
            built = self.build(*machines, extensions=[cpu], profiling=profiling)
            report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
            self.assertIn('unit_sources', report)
            self.assertEqual(sorted(b['owner'] for b in report['l2_loader']['blobs']), ['probefx', 'probesynth'])
            self.assertEqual(len(report['l2_loader']['arena']), 2)   # l2_wide's second range
            module, firmware = self.link(kit_dir, built, ['cpu'], {}, profiling)
            self.assertEqual(module, (built / 'analysis/module.bin').read_bytes(), profiling)
            self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes(), profiling)

    def test_buffered_effect_uses_the_same_full_l2_image_in_the_kit(self):
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefxpage')
        cpu = ROOT / 'extensions/cpu'
        kit_dir = self.export(*machines, extensions=[cpu])
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        self.assertEqual({o['name'] for o in kit['switchUnits']['l2_data']},
                         {'sdk/l2_loader.o', 'sdk/benchmark.o', 'probefxpage/fx_object.o'})
        built = self.build(*machines, extensions=[cpu])
        report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
        self.assertIn('l2_data', report['services'])
        self.assertEqual(int(report['l2_loader']['arena'][1][1], 16), 0x08080000)
        module, firmware = self.link(kit_dir, built, ['cpu'], {}, 'on')
        self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())

    def test_recovery_finds_on_chip_l2_off_and_on_among_six_extensions(self):
        # With more extensions than the builder tries every choice of, recovery must see cpu in an image whose
        # On-chip L2 is off (an OS made when it had a setting: its hooks then hold stock's bytes) and relink with
        # the image's value, on as every build now makes it, or off.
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
        # (kit.switchUnits), beside the kit's own. With On-chip L2 on and l2_wide on (the cpu extension) or off (an
        # extension declaring the rest of cpu's capabilities; recovery links it so) the builder's module and OS are
        # sdk.py build's, and recovery finds the build and both values again.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        cpu = ROOT / 'extensions/cpu'
        kit_dir = self.export(*machines, extensions=[cpu])
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        declared = json.loads((cpu / 'extension.json').read_text(encoding='utf-8'))['capabilities']
        self.assertEqual(kit['switches'], ['l2_loader', 'l2_wide', 'l2_data'])
        self.assertEqual(set(kit['switchUnits']), {'l2_loader', 'l2_wide', 'l2_data'})
        self.assertEqual([o['name'] for o in kit['switchUnits']['l2_loader']], ['sdk/startup.o'])
        self.assertEqual([o['name'] for o in kit['switchUnits']['l2_wide']], ['sdk/l2_loader.o'])
        units = {0: next(o for o in kit['objects'] if o['name'] == 'sdk/l2_loader.o'), 1: kit['switchUnits']['l2_wide'][0]}
        self.assertNotEqual(units[0]['sha256'], units[1]['sha256'])
        self.assertEqual((kit_dir / 'objects/switch-units/l2_wide/sdk/l2_loader.o').read_bytes(),
                         base64.b64decode(units[1]['bytes']))
        narrow = self.work() / 'cpu-narrow'
        narrow.mkdir()
        (narrow / 'extension.json').write_text(json.dumps({
            'id': 'cpu', 'name': 'CPU, on-chip L2 below 256 KB', 'description': 'Test: cpu without l2_wide.',
            'claims': [], 'actions': [], 'capabilities': [c for c in declared if c not in ('l2_wide', 'l2_data')]}), encoding='utf-8')
        for wide, profiling in ((0, 'off'), (1, 'off'), (1, 'on')):
            with self.subTest(l2_wide=wide, profiling=profiling):
                settings = {} if wide else {'l2_wide': 0, 'l2_data': 0}
                built = self.build(*machines, extensions=[cpu if wide else narrow], profiling=profiling)
                report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                self.assertEqual(len(report['l2_loader']['arena']), 1 + wide)
                self.assertEqual(sorted(b['owner'] for b in report['l2_loader']['blobs']), ['probefx', 'probesynth'])
                # sdk.py build linked the very unit the kit carries for this build.
                self.assertEqual((built / 'analysis/sdk/l2_loader.o').read_bytes(), base64.b64decode((kit['switchUnits']['l2_data'][0] if wide else units[0])['bytes']))
                module, firmware = self.link(kit_dir, built, ['cpu'], settings, profiling)
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())
                recovered = self.recover(kit_dir, built, ['cpu'], settings, profiling)
                self.assertTrue(recovered['stock'] and recovered['changed'], recovered)
                self.assertEqual(sorted(recovered['selected']), ['probefx', 'probesynth'])
                self.assertEqual(recovered['extensions'], ['cpu'])
                self.assertEqual((recovered['settings'].get('l2_loader'), recovered['settings'].get('l2_wide')),
                                 (1, wide), recovered)


    def test_with_linked_extensions_and_a_heap_synth_at_larger_memory_on_chip_l2_is_sdk_py_build(self):
        # The builder's link and sdk.py build agree on the on-chip loader's place and on what it copies:
        # - with a linked extension, the SDK's own extension units link before the loader's units, which go after
        #   every SDK unit and before the extension's objects (browser_kit.loader_position, native.sdk_plan), with the
        #   full-memory pool's units after the loader's;
        # - a heap synth's units for the larger layout share their names with the standard units (memoryKit): the
        #   kit's verdicts name each build's bytes, and the export proves those of the larger-memory build too, so its level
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
        pool = [o['name'] for o in kit['objects'] if o.get('service') == 'full_memory']
        self.assertEqual(pool, ['sdk/shared_pool.o', 'sdk/shared_pool_hooks.o'])
        names = [o['name'] for o in kit['objects']]
        self.assertLess(names.index('sdk/extension_runtime.o'), names.index('sdk/l2_loader.o'))
        # Only the full-memory pool's units, which this link leaves out, come between the loader and the extension.
        at = names.index('sdk/l2_loader_hooks.o')
        self.assertEqual(names[at + 1:at + 4],
                         ['sdk/shared_pool.o', 'sdk/shared_pool_hooks.o', 'sdk/extension_probe.o'])
        self.assertTrue(kit['layoutObjects']['expanded'])
        for memory in ('standard', 'expanded', 'full'):
            with self.subTest(memory=memory):
                built = self.build(*machines, extensions=[cpu, probe], profiling='off', memory=memory)
                report = json.loads((built / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                blobs = {b['owner']: b for b in report['l2_loader']['blobs']}
                self.assertEqual(sorted(blobs), ['probesynth', 'voiceheap'])
                self.assertTrue(blobs['voiceheap']['tables'], blobs['voiceheap'])
                module, firmware = self.link(kit_dir, built, ['cpu', 'probe'], {}, 'off', memory)
                self.assertEqual(module, (built / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (built / 'candidate/os.ldr').read_bytes())

if __name__ == '__main__':
    unittest.main()
