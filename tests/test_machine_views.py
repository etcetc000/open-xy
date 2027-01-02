"""Use the same callback types in real device wrappers and browser previews."""
import json
from pathlib import Path
import sys
import shutil
import tempfile
import unittest

from test_cpp_modules import HOST, PREVIEW
from browser_kit_export_support import KitExport, needs_tools
from tooling import native, preview
from tooling.machines.versions import V2_VERSION
from tooling.pipeline import ROOT
from test_service_links import TOOLS, run
from v2_fixtures import FOLDER, PORTS, port


class MachineViews(unittest.TestCase):
    @unittest.skipUnless(shutil.which(HOST[0]), 'Host C++ compiler required')
    def test_player_snapshots(self):
        flags = ('INSTRUMENT', 'BUTTONS', 'TURNS', 'NOTE_SOURCE')
        source = ROOT / 'tests/fixtures/v2_player_snapshot.cpp'
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / 'player.exe'
            for bits in range(16):
                with self.subTest(bits=bits):
                    defines = ['-DOPXY_SDK_V2=1', f'-DOPXY_PLAYER_FEATURES={bits}']
                    defines.extend('-DOPXY_PLAYER_' + key + '=1' for i, key in enumerate(flags) if bits & (1 << i))
                    compiled = run([*HOST, '-I', ROOT / 'sdk/platform/opxy-1.2.1/player', *defines,
                                    source, '-o', binary])
                    self.assertEqual(compiled.returncode, 0, compiled.stderr[-2000:])
                    result = run([binary])
                    self.assertEqual(result.returncode, 0, result.stderr[-2000:])

    @unittest.skipUnless(shutil.which(HOST[0]), 'Host C++ compiler required')
    def test_typed_player_draws_over_a_held_key(self):
        from tooling.machine_test import drawn_player
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            player = port(root, 'probeplayer')
            self.assertEqual(drawn_player(player, HOST[0], root), 720)

    @unittest.skipUnless(shutil.which(PREVIEW), 'WebAssembly compiler required')
    def test_every_kind(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            for name in PORTS:
                with self.subTest(machine=name):
                    machine = port(root, name)
                    self.assertEqual(machine.sdk, V2_VERSION[:2])
                    self.assertIn('-DOPXY_SDK_V2=1', native.own_unit_defines(machine))
                    out = root / ('out-' + name)
                    out.mkdir()
                    if machine.kind == 'player':
                        preview.compile_player_preview(PREVIEW, machine, out)
                    elif machine.kind == 'effect':
                        preview.compile_effect_preview(PREVIEW, machine, out)
                    elif machine.kind != 'sample':
                        preview.compile_preview(PREVIEW, machine.definition, out, machine.root, machine.sources,
                                                machine.includes, kind=machine.kind, machine=machine)
                    else:
                        self.assertEqual(machine.kind, 'sample')

    @unittest.skipUnless(TOOLS.is_dir(), 'Blackfin compiler required')
    def test_both_contracts_link_in_one_module(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            v2 = [port(root, name) for name in PORTS]
            v1 = ['probesynth', 'probefx', 'probepads', 'probekit16', 'probesample']
            paths = [m.root for m in v2] + [FOLDER / name for name in v1]
            out = root / 'native'
            result = run([sys.executable, 'sdk.py', 'compile', '--toolchain', TOOLS, '--compiler', TOOLS.parent,
                          '--profiling', 'off', '--out', out, *(arg for p in paths for arg in ('--machine', p))])
            self.assertEqual(result.returncode, 0, result.stdout[-1000:] + result.stderr[-3000:])
            report = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            self.assertCountEqual(report['linked'], [m.id for m in v2] + v1)


@needs_tools
class BrowserContracts(KitExport, unittest.TestCase):
    def test_mixed_kit_matches_native(self):
        root = self.work()
        folders = [port(root, name).root for name in PORTS]
        folders.extend(FOLDER / name for name in ('probesynth', 'probefx', 'probepads', 'probekit16', 'probesample'))
        kit = self.export(*folders)
        package = self.build(*folders, profiling='off')
        module, firmware = self.link(kit, package, [], {}, 'off')
        self.assertEqual(module, (package / 'analysis/module.bin').read_bytes())
        self.assertEqual(firmware, (package / 'candidate/os.ldr').read_bytes())
