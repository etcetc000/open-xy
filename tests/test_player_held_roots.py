"""Opt-in root ownership through the actual generated adapter methods."""
from dataclasses import replace
from pathlib import Path
import subprocess
import unittest
from tooling import adapters, native
from test_sample_services import HOST_CXX
from test_players import LIFE_STOCK
import test_players
ROOT = Path(__file__).resolve().parents[1]
class HeldRootUpdates(unittest.TestCase):
    def setUp(self):
        self.factory=test_players.PlayerEncoderTurns(); self.factory.setUp(); self.addCleanup(self.factory.doCleanups)
    def player(self,name='proberoots',sdk='1.45',**extra):
        return self.factory.player(name=name,sdk=sdk,turns=None,extra=extra)
    def test_opt_in(self):
        m=self.player(heldRootUpdates=1,lifecycle=1)
        self.assertIn('-DOPXY_PLAYER_HELD_ROOTS=1',native.own_unit_defines(m))
        off=self.player('proberootsoff',heldRootUpdates=0)
        self.assertNotIn('-DOPXY_PLAYER_HELD_ROOTS=1',native.own_unit_defines(off))
        with self.assertRaisesRegex(ValueError,'heldRootUpdates needs lifecycle'):
            self.player('rootsnolife',heldRootUpdates=1)
        with self.assertRaisesRegex(ValueError,'heldRootUpdates.*1.45'):
            self.player('proberootsold',sdk='1.44',heldRootUpdates=1,lifecycle=1)
        with self.assertRaisesRegex(ValueError,'heldRootUpdates must be 0 or 1'):
            self.player('proberootsbad',heldRootUpdates=2,lifecycle=1)
    @unittest.skipUnless(HOST_CXX,'No working host C++ compiler')
    def test_generated_adapter_root_ownership(self):
        m=self.player(heldRootUpdates=1,lifecycle=1)
        folder=self.factory.root/'adapter'; folder.mkdir()
        adapters.generate_player_object(folder,replace(m,display='stock'))
        (folder/'stock.hpp').write_text(LIFE_STOCK)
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
        binary=folder/'probe.exe'
        r=subprocess.run([HOST_CXX,'-std=c++11','-O2','-Wall','-Werror',*native.own_unit_defines(m),'-I'+str(folder),'-I'+str(ROOT/'sdk/include'),'-I'+str(ROOT/'sdk/platform/opxy-1.2.1'),str(ROOT/'tests/fixtures/player_held_roots.cpp'),'-o',str(binary)],capture_output=True,text=True,timeout=120)
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)
        r=subprocess.run([str(binary)],capture_output=True,text=True,timeout=30)
        self.assertEqual(r.returncode,0,r.stdout+r.stderr)
