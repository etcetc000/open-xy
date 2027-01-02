"""Pure compositor clock and focus bookkeeping, independent of a stock OS."""
from pathlib import Path
import subprocess
import tempfile
import unittest

from test_sample_services import HOST_CXX
from tooling.language import PORTABLE_STD
from tooling import platform_files

ROOT = Path(__file__).resolve().parents[1]


class PlayerUiClock(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_frame_focus_and_rollover(self):
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / 'player_ui_clock.exe'
            result = subprocess.run([
                HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                '-I' + str(ROOT / 'sdk/include'),
                *platform_files.FLAGS,
                str(ROOT / 'tests/fixtures/player_ui_clock.cpp'), '-o', str(binary),
            ], capture_output=True, text=True, timeout=120)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('PASS: frame clock', result.stdout)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_optional_controls_layouts(self):
        from itertools import product
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / 'ui_controls.exe'
            for flags in product((0, 1), repeat=4):
                with self.subTest(flags=flags):
                    names = ('INSTRUMENT', 'BUTTONS', 'TURNS', 'NOTE_SOURCE')
                    result = subprocess.run([
                        HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                        '-DOPXY_SDK_V2=1', '-DOPXY_PLAYER_UI_CLOCK=1',
                        '-DOPXY_PLAYER_FEATURES=%d' % sum(bit << i for i, bit in enumerate(flags)),
                        *['-DOPXY_PLAYER_%s=%d' % pair for pair in zip(names, flags)],
                        '-I' + str(ROOT / 'sdk/include'),
                        *platform_files.FLAGS,
                        str(ROOT / 'tests/fixtures/player_ui_controls.cpp'),
                        '-o', str(binary),
                    ], capture_output=True, text=True, timeout=120)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_resource_declaration_and_native_update_gate(self):
        from test_player_drawing import PlayerDrawnPage, DISPLAY
        from tooling import adapters, native
        from dataclasses import replace
        import json
        factory = PlayerDrawnPage()
        factory.setUp()
        self.addCleanup(factory.doCleanups)
        def make(sdk='^2.1', **resources):
            factory.write_machine(sdk)
            factory.write_definition(display=DISPLAY)
            p = factory.root / 'definition.json'
            d = json.loads(p.read_text())
            d['resources'].update(resources)
            p.write_text(json.dumps(d))
            return factory.machine()
        player = make(controlUpdates=1, playerUiClock=1)
        self.assertIn('-DOPXY_PLAYER_UI_CLOCK=1', native.controls_defines(player))
        self.assertIn('-DOPXY_PLAYER_CONTROL_UPDATES=1', native.own_unit_defines(player))
        off = make(playerUiClock=0)
        self.assertNotIn('-DOPXY_PLAYER_UI_CLOCK=1', native.controls_defines(off))
        with self.assertRaisesRegex(ValueError, 'playerUiClock needs controlUpdates'):
            make(playerUiClock=1)
        with self.assertRaisesRegex(ValueError, 'UI clock'):
            make(sdk='1.47', playerUiClock=1, controlUpdates=1)
        with self.assertRaisesRegex(ValueError, 'playerUiClock must be 0 or 1|Numeric resource'):
            make(playerUiClock=2)
        folder = factory.root / 'uiadapter'
        folder.mkdir()
        source = adapters.generate_player_object(folder, replace(player, display='stock')).read_text()
        self.assertIn('playerUiDue(opxy::platform::player_ui_stamp_seen(object)', source)
        self.assertIn('player_ui_stamp_seen(object) = opxy::platform::playerUiStamp', source)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_generated_adapter_delivers_clock_and_focus(self):
        from test_players import PlayerEncoderTurns, LIFE_STOCK
        from tooling import adapters, native
        from dataclasses import replace
        factory = PlayerEncoderTurns()
        factory.setUp()
        self.addCleanup(factory.doCleanups)
        m = factory.player(name='probeuiclock', turns=None, extra=dict(controlUpdates=1))
        m.definition['resources']['playerUiClock'] = 1
        m = replace(m, sdk=(2, 1))
        folder = factory.root / 'adapter'
        folder.mkdir()
        adapters.generate_player_object(folder, replace(m, display='stock'))
        (folder / 'Stock.hpp').write_text(LIFE_STOCK, encoding='utf-8')
        (folder / 'player.cpp').write_text('''#include <opxy/player.hpp>
namespace probeuiclock {
struct State { opxy::u32 updates, frame, epoch, focused; };
bool press(State&, const opxy::player::Controls&, opxy::u32, opxy::u32, opxy::player::Plan&) { return false; }
bool release(State&, opxy::u32) { return false; }
bool update(State& s, const opxy::player::UiControls& c, opxy::player::Update&) {
    ++s.updates; s.frame = c.ui_frame; s.epoch = c.ui_focus_epoch; s.focused = c.ui_focused; return false;
}
}
''', encoding='utf-8')
        binary = folder / 'ui_adapter.exe'
        result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                                 *native.own_unit_defines(m), '-I' + str(folder),
                                 '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                                 str(ROOT / 'tests/fixtures/player_ui_adapter.cpp'), '-o', str(binary)],
                                capture_output=True, text=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_browser_preview_clock_without_musical_steps(self):
        import json
        import shutil
        from test_player_drawing import PlayerDrawnPage, DISPLAY
        from tooling.preview import compile_player_preview
        clang = shutil.which('clang++')
        if not clang or not shutil.which('node') or not shutil.which('wasm-ld'):
            self.skipTest('No clang++, wasm-ld or Node.js')
        factory = PlayerDrawnPage()
        factory.setUp()
        self.addCleanup(factory.doCleanups)
        factory.write_machine('^2.1')
        factory.write_definition(display=dict(DISPLAY, stateBytes=16))
        p = factory.root / 'definition.json'
        d = json.loads(p.read_text())
        d['resources'].update(playerUiClock=1, controlUpdates=1)
        p.write_text(json.dumps(d))
        (factory.root / 'player.cpp').write_text('''#include <opxy/player.hpp>
namespace probedraw {
struct State { opxy::u32 updates, frame, epoch, focused; };
bool press(State&, const opxy::player::Controls&, opxy::u32, opxy::u32, opxy::player::Plan&) { return false; }
bool release(State&, opxy::u32) { return false; }
bool update(State& s, const opxy::player::UiControls& c, opxy::player::Update&) {
    ++s.updates; s.frame = c.ui_frame; s.epoch = c.ui_focus_epoch; s.focused = c.ui_focused; return false;
}
}
''')
        (factory.root / 'display.h').write_text('''#pragma once
#include <opxy/draw.hpp>
namespace probedraw {
using Frame = opxy::draw::Frame<0, 0, 1, 0, 1>;
struct DisplayState { opxy::u32 updates, frame, epoch, focused; };
}
''')
        (factory.root / 'display.cpp').write_text('''#include "display.h"
namespace probedraw {
void display_reset(DisplayState& d) { d = {}; }
void display(DisplayState& d, const State& s, const opxy::player::UiControls&, const opxy::PlayerScreenInput&, Frame& f) {
    d = {s.updates, s.frame, s.epoch, s.focused};
    opxy::draw::place(f, 0, 240 << 10, 120 << 10, 1024, 0, opxy::draw::Paint::fill_and_stroke);
}
}
''')
        out = Path(factory.temp.name) / 'wasm'
        out.mkdir()
        compile_player_preview(clang, factory.machine(), out)
        script = out / 'check.mjs'
        script.write_text('''import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {PreviewDisplay} from ''' + json.dumps((ROOT / 'sdk/browser/display.mjs').as_uri()) + ''';
import {shownControls} from ''' + json.dumps((ROOT / 'sdk/browser/controls.mjs').as_uri()) + ''';
const display = new PreviewDisplay(await WebAssembly.compile(readFileSync(process.argv[2])));
const state = new Uint32Array(display.memory, display.api.opxy_display_state(), 4);
const tick = () => display.tick(shownControls(Array(8).fill(0), [0,1,2,3]), 34, 0);
const check = (...expected) => assert.deepEqual([...state], expected);
// No notes or musical steps at all: the clock drives updates independently.
tick(); check(1,1,1,1);
tick(); check(2,2,1,1);
display.setPlayerUiFocus(false);
tick(); check(3,2,2,0);
display.setPlayerUiFocus(false);
tick(); check(3,2,2,0);
display.setPlayerUiFocus(true);
tick(); check(4,3,3,1);
display.reset();
tick(); check(6,4,5,1);
''')
        result = subprocess.run(['node', str(script), str(out / 'engine.wasm')],
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
