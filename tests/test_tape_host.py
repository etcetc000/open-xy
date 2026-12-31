"""The base's side of a tape machine: a whole-machine file that plays and records tracks (tape/TapeHost.hpp)."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tooling import native
from tooling.firmware import active_services
from tooling.pipeline import ROOT, config

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'


class TapeHost(unittest.TestCase):
    def test_every_loader_base_has_it(self):
        self.assertIn('tape', native.LOADER_BASE_USERS)
        self.assertEqual(native.UNIT_SERVICES['tape_host'], 'tape')
        services = config()['services']
        self.assertEqual(services['tape'], ['tape'])
        for shared in ('master_bus', 'parameter_receive', 'telemetry', 'audio_tick'):
            self.assertIn('tape', services[shared])
        self.assertNotIn('tape', active_services(config(), ['synth', 'trackControl', 'auxTrack']))

    def test_other_builds_link_none_of_it(self):
        self.assertEqual(native.service_fallbacks({'master_bus'}, True)['tape'], dict.fromkeys(native.MASTER_TAPE_BUS, 'kit_absent'))
        self.assertEqual(native.service_fallbacks({'telemetry'})['tape'], {'sdk_tape_owner': 'kit_absent'})
        self.assertNotIn('tape', native.service_fallbacks(set()))

    def test_the_base_asks_its_host(self):
        def plan(*services):
            return native.sdk_unit_source([], (), (), set(services), 'test')
        self.assertEqual(plan('tape')(None, 'track_hooks')[2], ('--defsym', 'OPXY_TAPE_DRY=1'))
        self.assertEqual(plan('tape')(None, 'track_call')[2], ('--defsym', 'OPXY_TAPE_HOST=1'))
        for unit in ('track_hooks', 'track_call'):
            self.assertEqual(len(plan('block_trims')(None, unit)), 2)

    def test_the_loader_keeps_a_tape(self):
        """Its disk task runs in its part, so once active the part stays; and the mixer's calls run for a tape alone,
        which has no stage row."""
        load = PLATFORM / 'loadable'
        leaving = (load / 'LoadLeaving.hpp').read_text(encoding='utf-8')
        self.assertIn('s.pool != contract::Extensions && !s.tape;', leaving)
        self.assertIn('sdk_track_stage_count || sdkTapeNumber() ? 1 : 2;', leaving)
        self.assertIn('s.tape ||', (load / 'LoadFollow.hpp').read_text(encoding='utf-8'))
        self.assertIn('sdkTapeAttach(s.tape);', (load / 'LoadActivate.hpp').read_text(encoding='utf-8'))
        import json
        exports = json.loads((ROOT / 'sdk/abi/exports.json').read_text(encoding='utf-8'))
        self.assertEqual(exports['defined_by']['sdk_tape_attach'], 'sdk_loader_tape_attach')

    @unittest.skipUnless(shutil.which('clang++') or shutil.which('g++'), 'needs a host C++ compiler')
    def test_host(self):
        """tests/fixtures/tape_host/main.cpp: the base's calls without a tape, with one, and with a second offered."""
        cxx = shutil.which('clang++') or shutil.which('g++')
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / 'tape_host.exe'
            # Its runtime headers are the fixture's stand-ins.
            unit = (PLATFORM / 'tape/TapeHost.cpp').read_text(encoding='utf-8').replace('"../runtime/', '"')
            (Path(folder) / 'TapeHost.cpp').write_text(unit, encoding='utf-8')
            subprocess.run([cxx, '-std=c++17', '-O1', '-I', str(ROOT / 'sdk/include'), '-I', str(ROOT / 'tests/fixtures/tape_host'),
                            '-I', folder, '-I', str(PLATFORM / 'tape'),
                            str(ROOT / 'tests/fixtures/tape_host/main.cpp'), '-o', str(out)],
                           check=True, capture_output=True, text=True, timeout=120)
            result = subprocess.run([str(out)], capture_output=True, text=True, timeout=30)
        self.assertEqual((result.returncode, result.stdout.strip()), (0, 'ok'), result.stderr)

    def test_master_bus_order(self):
        bus = (PLATFORM / 'audio/MasterBus.cpp').read_text(encoding='utf-8')
        body = bus[bus.index('void sdk_master_process('):]
        self.assertLess(body.index('sdk_studio_master(left, right);'), body.index('sdk_tape_master(left, right);'))
        # The record source's tap (record_source 1) sees the mix before the master processor and the studio's player.
        self.assertLess(body.index('sdk_tape_source(left, right);'), body.index('if (processor_linked())'))
        receive = bus[bus.index('void sdk_master_receive('):]
        self.assertIn('if (sdk_tape_receive(id, value)) return;', receive)


if __name__ == '__main__':
    unittest.main()
