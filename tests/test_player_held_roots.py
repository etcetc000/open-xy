"""Opt-in root ownership through the actual generated adapter methods."""
from dataclasses import replace
from pathlib import Path
import subprocess
import unittest
import json

from tooling import adapters, definition_v2, native, platform_files
from test_sample_services import HOST_CXX
from test_players import LIFE_STOCK
import test_players

ROOT = Path(__file__).resolve().parents[1]


class HeldRootUpdates(unittest.TestCase):
    def setUp(self):
        self.factory = test_players.PlayerEncoderTurns()
        self.factory.setUp()
        self.addCleanup(self.factory.doCleanups)

    def player(self, name='proberoots', sdk='^2.0', **extra):
        root = self.factory.root / name
        self.factory.player(name=name, turns=None)
        record = root / 'machine.json'
        obj = dict(json.loads(record.read_text()), sdk=sdk)
        if sdk == '^2.0' and extra.get('heldRootUpdates') == 1:
            obj['experimental'] = ['heldRootUpdates']
        record.write_text(json.dumps(obj))
        definition = root / 'definition.json'
        data = json.loads(definition.read_text())
        if sdk == '^2.0':
            data = definition_v2.upgrade(data)
        data['resources'].update(extra)
        definition.write_text(json.dumps(data))
        return test_players.assign_numbers([test_players.machine_at(root)])[0][0]

    def test_opt_in(self):
        m = self.player(heldRootUpdates=1, lifecycle=1)
        self.assertIn('-DOPXY_PLAYER_HELD_ROOTS=1', native.own_unit_defines(m))
        from tooling.loadable import eligible
        self.assertIsNone(eligible.disqualified(m))
        record = self.factory.root / 'proberoots' / 'machine.json'
        obj = json.loads(record.read_text())
        del obj['experimental']
        record.write_text(json.dumps(obj))
        with self.assertRaisesRegex(ValueError, 'heldRootUpdates'):
            test_players.machine_at(record.parent)
        off = self.player('proberootsoff', heldRootUpdates=0)
        self.assertNotIn('-DOPXY_PLAYER_HELD_ROOTS=1', native.own_unit_defines(off))
        with self.assertRaisesRegex(ValueError, 'heldRootUpdates needs lifecycle'):
            self.player('rootsnolife', heldRootUpdates=1)
        with self.assertRaisesRegex(ValueError, 'heldRootUpdates.*2.0'):
            self.player('proberootsold', sdk='1.47', heldRootUpdates=1, lifecycle=1)
        with self.assertRaisesRegex(ValueError, 'heldRootUpdates must be 0 or 1'):
            self.player('proberootsbad', heldRootUpdates=2, lifecycle=1)

    def test_package_requires_a_compatible_loader(self):
        from unittest.mock import patch
        from tooling.loadable import packing, reference_loader, xymod
        for enabled in (0, 1):
            m = self.player(name='proberoots' + str(enabled), heldRootUpdates=enabled, lifecycle=1)
            with patch.object(packing, 'encode_part', return_value=b''), \
                 patch.object(packing, 'stated', side_effect=lambda head, sections: head), \
                 patch.object(packing, 'pack', side_effect=lambda head, sections: head):
                header = packing.pack_mach(m, {'requests': []})
            self.assertEqual('player.heldRoots' in header['needs'], bool(enabled))
            raw = json.dumps(header).encode()
            self.assertEqual(reference_loader.manifest_reason(raw, m.id, 4), (0, ''))
            old = tuple(c for c in xymod.CAPABILITIES if c != 'player.heldRoots')
            with patch.object(reference_loader, 'CAPABILITIES', old):
                self.assertEqual(reference_loader.manifest_reason(raw, m.id, 4),
                                 (21, 'player.heldRoots') if enabled else (0, ''))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_generated_adapter_root_ownership(self):
        m = self.player(heldRootUpdates=1, lifecycle=1)
        folder = self.factory.root / 'adapter'
        folder.mkdir()
        adapters.generate_player_object(folder, replace(m, display='stock'))
        (folder/'Stock.hpp').write_text(LIFE_STOCK)
        (folder/'player.cpp').write_text('''#include <opxy/player.hpp>
namespace proberoots {
using namespace opxy; using namespace opxy::player;
struct State { u32 pending, consume, latch; Update next; };
bool press(State&, const Controls&, u32 note, u32 velocity, Plan& p) {
    p.count=0; if(note>=100) return false; if(note!=60) {p.count=1;p.tones[0]={static_cast<u8>(note),static_cast<u8>(velocity),0};} return true;
}
bool release(State& s,u32) {return s.consume;}
bool retain_root(const State& s,u32 root) {return s.latch==root;}
bool update(State& s,const Controls&,Update& u) {if(!s.pending)return false;s.pending=0;u=s.next;return true;}
}
''')
        binary = folder / 'probe.exe'
        command = [HOST_CXX, '-std=c++17', '-O2', '-Wall', '-Werror', *native.own_unit_defines(m),
                   '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                   str(ROOT / 'tests/fixtures/player_held_roots.cpp'), '-o', str(binary)]
        for args, timeout in ((command, 120), ([str(binary)], 30)):
            result = subprocess.run(args, capture_output=True, text=True, timeout=timeout)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
