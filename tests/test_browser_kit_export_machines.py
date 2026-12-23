"""Collections of machines, and the experimental 3.84 MiB memory, exported and linked as sdk.py build links them.

One of the test_browser_kit_export_*.py modules: the browser builder export (`sdk.py kit`) run end to end, split so
the parallel suite runs the parts side by side. Their helpers are in browser_kit_export_support.py."""
import base64
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from browser_kit_export_support import KitExport, needs_tools
from off_path_code import FIXTURES, kit_folder, player_folder, toolchain
from tooling.pipeline import ROOT


@needs_tools
class BrowserKitExport(KitExport, unittest.TestCase):
    def test_shared_display_table_links_once_and_only_with_a_user(self):
        # export checks each subset against GNU ld, including the plain machine alone.
        other = self.work() / 'probesynth'
        shutil.copytree(FIXTURES / 'probesynth', other)
        source = other / 'display.cpp'
        text = source.read_text(encoding='utf-8')
        source.write_text(text.replace('    place(frame, 1,', '    turn(frame, 0, sweep(input.parameters[0], 900));\n    place(frame, 1,'),
                          encoding='utf-8')
        out = self.export(FIXTURES / 'probesources', other, FIXTURES / 'probeinline')
        kit = json.loads((out / 'kit.json').read_bytes())
        tables = [o['name'] for o in kit['objects'] if o.get('runtime') and '_opxy_' in o['name']]
        self.assertEqual(tables, ['sdk/runtime/_opxy_sine_q10.o'])

    def test_module_users_and_referenced_math_tables(self):
        # Export also links subsets against GNU ld, including the unrelated machine.
        machines = []
        for name in ('probesynth', 'probesources'):
            folder = self.work() / name
            shutil.copytree(FIXTURES / name, folder)
            machines.append(folder)
            manifest = folder / 'machine.json'
            data = json.loads(manifest.read_bytes())
            data['modules'] = [dict(name='meter', repository='example/meters', license='MIT', upstream='example',
                                    sources=['level.cpp'], headers=['level.hpp'])]
            manifest.write_text(json.dumps(data), encoding='utf-8')
            module = folder / 'modules/meter'
            module.mkdir(parents=True)
            (module / 'level.hpp').write_text('#include <opxy/core/Module.hpp>\nOPXY_MODULE_NAMESPACE_BEGIN(meter)\n'
                                               'int peak(unsigned);\nOPXY_MODULE_NAMESPACE_END\n')
            (module / 'level.cpp').write_text('#include "level.hpp"\n#include <opxy/math/Oscillator.hpp>\n'
                                               'OPXY_MODULE_NAMESPACE_BEGIN(meter)\n'
                                               'int peak(unsigned x) { return opxy::math::sinQ15(x); }\n'
                                               'OPXY_MODULE_NAMESPACE_END\n')
        display = machines[0] / 'display.cpp'
        code = display.read_text(encoding='utf-8')
        display.write_text('#include "modules/meter/level.hpp"\n' + code.replace('    place(frame, 1,',
                           '    frame.nodes[0].x = meter::peak(input.parameters[0]);\n    place(frame, 1,'),
                           encoding='utf-8')
        kit = json.loads((self.export(*machines, FIXTURES / 'probeinline') / 'kit.json').read_bytes())
        shared = [o for o in kit['objects'] if o.get('moduleUsers')]
        self.assertEqual(len(shared), 1)
        self.assertIsNone(shared[0]['owner'])
        self.assertCountEqual(shared[0]['moduleUsers'], ['probesynth', 'probesources'])
        self.assertEqual(sum(o['name'].endswith('/_opxy_sine_q31.o') for o in kit['objects']), 1)

    def test_a_public_kit_collection_exports(self):
        with tempfile.TemporaryDirectory(prefix='kit-src-') as folder:
            kit = Path(folder) / 'probekit'
            kit_folder(kit, {'padMix': 1})
            self.export(kit, FIXTURES / 'probesynth')

    def test_a_machine_with_inline_definitions_in_two_units_links_alike_in_both_linkers(self):
        # probeinline's engine and screen share an inline callback and a constexpr table
        # (tooling/native.py fold_inline_definitions): the export's check links each selection in the
        # browser and with GNU ld and requires the same module.
        self.export(FIXTURES / 'probeinline', FIXTURES / 'probesynth')

    def test_sdk_1_25_machines_export_beside_older_ones(self):
        # A player reading Controls.instrument and a modelEdit kit, beside an older player and kit:
        # the kit's check links each alone and all together (tools/check_browser_kit.mjs), so
        # the builder builds each alone or with the others from the one set of objects.
        with tempfile.TemporaryDirectory(prefix='kit-src-') as folder:
            player = Path(folder) / 'probeplayer'
            player_folder(player)
            self.export(FIXTURES / 'probepads', FIXTURES / 'probekit25', FIXTURES / 'probekit21', player)

    def test_audio_snapshot_machines_export_and_link_in_any_selection(self):
        # A synth and an effect showing their own audio, beside a machine without: the export's
        # GNU ld parity check links the whole selection and each machine alone, so each owner is also linked left out,
        # its record and its registry row with it.
        kit_dir = self.export(FIXTURES / 'probescope', FIXTURES / 'probemeter', FIXTURES / 'probesynth')
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        machines = {m['id']: m for m in kit['machines']}
        for owner in ('probescope', 'probemeter'):
            self.assertIn('audioTransport', machines[owner]['features'])
        self.assertTrue(all('absent' not in m for m in kit['machines']))
        # The transport's objects link only with its service; its hooks continue to stock.
        services = {o['name']: o.get('service') for o in kit['objects']}
        self.assertEqual({name for name, service in services.items() if service == 'telemetry'},
                         {'sdk/telemetry_protocol.o', 'sdk/telemetry_native.o', 'sdk/telemetry_hooks.o',
                          'sdk/telemetry_registry.o'})
        self.assertTrue({'stock_telemetry_tick', 'stock_telemetry_receive'} <= set(kit['definitions']))

    def test_sdk_py_build_with_expanded_memory_is_the_builders_larger_memory_build(self):
        # sdk.py build --memory expanded, profiling on and off, gives the same module and OS as the builder's
        # experimental 3.84 MiB option for the same selection; standard stays the default and records nothing.
        from tooling.profile_report import package_data
        machines = (FIXTURES / 'probesynth', FIXTURES / 'probefx')
        kit_dir = self.export(*machines)
        standard = self.build(*machines)
        manifest = json.loads((standard / 'manifest.json').read_text(encoding='utf-8'))
        self.assertFalse({'memory', 'reserved_bytes'} & set(manifest))
        self.assertNotIn('memory', json.loads((standard / 'layout.json').read_text(encoding='utf-8')))
        self.assertNotIn('module_memory', json.loads((standard / 'analysis/compile-report.json').read_text(encoding='utf-8')))
        for profiling in ('on', 'off'):
            with self.subTest(profiling=profiling):
                package = self.build(*machines, profiling=profiling, memory='expanded')
                manifest = json.loads((package / 'manifest.json').read_text(encoding='utf-8'))
                self.assertEqual((manifest['memory'], manifest['reserved_bytes']), ('expanded', 3936 * 1024))
                layout = json.loads((package / 'layout.json').read_text(encoding='utf-8'))
                self.assertEqual((layout['memory'], layout['reserved_bytes']), ('expanded', 3936 * 1024))
                verification = json.loads((package / 'verification.json').read_text(encoding='utf-8'))
                self.assertIn('experimental', verification['memory'])
                self.assertEqual(verification['single_shared_reservation_bytes'], 3936 * 1024)
                module, firmware = self.link(kit_dir, package, [], {}, profiling, 'expanded')
                self.assertEqual(module, (package / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (package / 'candidate/os.ldr').read_bytes())
                self.assertNotEqual(firmware, (standard / 'candidate/os.ldr').read_bytes())
                if profiling == 'on':
                    # sdk.py profile benchmark takes the larger-memory profiling package as it takes a standard one.
                    _manifest, report, _identity = package_data(package)
                    self.assertEqual((report['module_memory'], report['reserved_bytes']), ('expanded', 3936 * 1024))
                    # The next build restores the layout's memory without --memory.
                    again = self.work() / 'again'
                    result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--out', str(again),
                                             '--toolchain', str(toolchain() / 'bin'), '--compiler', str(toolchain()),
                                             '--sweep', 'off', '--mix', 'off', '--layout', str(package / 'layout.json'),
                                             *(a for m in machines for a in ('--machine', str(m)))],
                                            cwd=ROOT, capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
                    self.assertIn('Experimental: 3.84 MiB experimental memory', result.stdout)
                    self.assertEqual((again / 'module.bin').read_bytes(), module)

    def test_a_heap_synth_at_larger_memory_is_the_same_from_sdk_py_build_and_the_builder(self):
        # A synth whose voices standard memory keeps in the stock heap: sdk.py build --memory expanded keeps
        # them in module memory with the units the kit carries for the builder's larger-memory option (memoryKit),
        # so both give the same module and OS; standard memory still reserves the heap arena.
        machines = (FIXTURES / 'probesynth', FIXTURES / 'voiceheap')
        kit_dir = self.export(*machines)
        standard = self.build(*machines)
        self.assertIn('heap_voices', json.loads((standard / 'analysis/compile-report.json').read_text(encoding='utf-8')))
        for profiling in ('on', 'off'):
            with self.subTest(profiling=profiling):
                package = self.build(*machines, profiling=profiling, memory='expanded')
                report = json.loads((package / 'analysis/compile-report.json').read_text(encoding='utf-8'))
                self.assertNotIn('heap_voices', report)
                module, firmware = self.link(kit_dir, package, [], {}, profiling, 'expanded')
                self.assertEqual(module, (package / 'analysis/module.bin').read_bytes())
                self.assertEqual(firmware, (package / 'candidate/os.ldr').read_bytes())

    def test_heap_voices_link_into_module_memory_with_the_larger_memory_layout(self):
        # A heap synth's kit carries its voice and registration units built for the experimental 3.84 MiB
        # layout (tooling.native.layout_objects). The export's own check links every selection at both
        # layouts in the browser and with GNU ld and requires the same module (tools/check_browser_kit.mjs):
        # in the larger layout the voices are module state, counted in the allocation; with standard memory they stay
        # on the heap, the native build's objects unchanged.
        from tooling import voice_heap
        from machine_fixtures import fixture
        kit_dir = self.export(FIXTURES / 'probesynth', FIXTURES / 'voiceheap')
        kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
        moved = kit['layoutObjects']['expanded']
        self.assertEqual(sorted((o['name'], o['owner']) for o in moved),
                         [('voiceheap/registration.o', 'voiceheap'), ('voiceheap/voice.o', 'voiceheap')])
        for o in moved:
            self.assertEqual((kit_dir / 'objects/layouts/expanded' / o['name']).read_bytes(),
                             base64.b64decode(o['bytes']))
            self.assertNotEqual(next(k['bytes'] for k in kit['objects'] if k['name'] == o['name']), o['bytes'])
        pool = voice_heap.pool_bytes(fixture('voiceheap').definition['resources'])
        reference = kit_dir / 'reference'
        for file, at_least in (('selections-expanded.json', True), ('selections.json', False)):
            results = [r for r in json.loads((reference / file).read_text(encoding='utf-8')) if 'voiceheap' in r['selected']]
            self.assertTrue(results, file)
            for r in results:
                self.assertEqual(r['sizes']['bss'] >= pool, at_least, (file, r['name']))
            # The heap reservation is linked only with standard memory.
            self.assertEqual({'voiceheap_voice_heap_reserve' in r['globals'] for r in results}, {not at_least}, file)


if __name__ == '__main__':
    unittest.main()
