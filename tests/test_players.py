"""Player ABI and integration contracts; musical tests live with each player."""
from tooling import platform_files
from dataclasses import replace
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import shutil
import unittest

from tooling import adapters, native, records
from tooling.formats import ldr, mapped_offset
from tooling.machines import machine_at, assign_numbers, number_layout
from tooling.pipeline import config
from test_sample_services import HOST_CXX
from test_divide import blackfin_compiler
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]


def changed_lines(before, after):
    """The lines of `after` that differ from `before`'s, the Player's (which names the calls) aside."""
    old = before.splitlines()
    return [line for line in after.splitlines() if line not in old and 'opxy::platform::Player player =' not in line]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'


def chord_storage_layout():
    """Read the actual Maestro layout even with documentation between declarations."""
    source = (PLATFORM / 'player/Players.cpp').read_text(encoding='utf-8')
    code = re.sub(r'/\*.*?\*/|//[^\n]*', ' ', source, flags=re.S)
    layout = re.search(r'\bkRecords\s*=\s*(0x[0-9a-f]+)\s*,\s*kHeld\s*=\s*(0x[0-9a-f]+)\s*,'
                       r'\s*kMaxHeld\s*=\s*(\d+)\s*;', code)
    if layout is None:
        raise AssertionError('Cannot read kRecords, kHeld and kMaxHeld in Players.cpp')
    return tuple(int(value, 0) for value in layout.groups())


def vtable():
    """The template's method table as a player declaring none of the lifecycle options (SDK 1.38)
    has it: +0x0c and +0x2c are macros, whose last definitions (the #else branches) are its."""
    source = (PLATFORM / 'player/player_object.cpp.in').read_text(encoding='utf-8')
    start = source.index('_player_vtable[16] = {')
    body = source[start:source.index('};', start)].split('{', 1)[1]
    for macro in ('OPXY_PLAYER_ROUTING', 'OPXY_PLAYER_ACTIVE'):
        body = body.replace(macro, re.findall(r'^#define %s (.+)$' % macro, source, re.M)[-1])
    return [entry.strip() for entry in body.split(',') if entry.strip()]


class PlayerNativeLink(unittest.TestCase):
    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_handoff_fixture_compiles_for_blackfin(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        with tempfile.TemporaryDirectory() as directory:
            obj = Path(directory) / 'player_handoffs.o'
            native.compile_cxx(compiler, assembler, Path('tests/fixtures/player_handoffs.cpp'),
                               obj, native.includes())
            native.normalize_object(obj.read_bytes())

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_two_player_keyboards_link_together(self):
        compiler = blackfin_compiler()
        linker = compiler.with_name('bfin-elf-ld' + compiler.suffix)
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            objects = []
            for name in ('first', 'second'):
                source, obj = root / (name + '.cpp'), root / (name + '.o')
                source.write_text('#include <PlayerActivity.hpp>\n'
                                  'opxy::u32 ' + name + '(opxy::u32 note) {\n'
                                  '    return opxy::platform::player_white(note);\n}\n')
                native.compile_cxx(compiler, assembler, source, obj, native.includes())
                # Match firmware/browser objects: ordinary ELF linking would merge the weak table.
                obj.write_bytes(native.normalize_object(obj.read_bytes()))
                objects.append(str(obj))
            result = subprocess.run([str(linker), '-r', *objects, '-o', str(root / 'players.o')],
                                    capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class PlayerContracts(unittest.TestCase):
    def test_chord_array_ends_at_held_count_without_stock_firmware(self):
        records, held, limit = chord_storage_layout()
        self.assertEqual(records + limit * 72, held)

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        (self.root / 'machine.json').write_text(json.dumps(dict(schema=1, sdk='1.8', kind='player',
                                                               description='Player contract fixture.')))
        definition = dict(schema=1, id='probeplayer', name='Player', resources={}, presets={},
                          parameters=[dict(id='p'+str(i), label='P'+str(i), default=0,
                                           mapping=dict(kind='linear', minimum=0, maximum=1), display='percent')
                                      for i in range(4)])
        (self.root / 'definition.json').write_text(json.dumps(definition))
        self.machine = assign_numbers([machine_at(self.root)])[0][0]

    def test_player_requires_its_own_sdk_revision(self):
        path = self.root / 'machine.json'
        value = json.loads(path.read_text(encoding='utf-8'))
        value['sdk'] = '1.7'
        path.write_text(json.dumps(value), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'Note players needs.*1.8'):
            machine_at(self.root)

    def test_press_pages_a_player_with_more_than_four_parameters(self):
        path = self.root / 'definition.json'
        definition = json.loads(path.read_text(encoding='utf-8'))
        definition['parameters'] += [
            dict(id='p4', label='P4', default=0, mapping=dict(kind='enum', labels=['a', 'b', 'c']), display='enum'),
            dict(id='p5', label='P5', default=0, mapping=dict(kind='linear', minimum=0, maximum=1), display='percent')]
        path.write_text(json.dumps(definition), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'more than four parameters pages them'):
            machine_at(self.root)
        definition['press'] = 'page'
        path.write_text(json.dumps(definition), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'press switches the page.*1.16'):
            machine_at(self.root)
        machine = json.loads((self.root / 'machine.json').read_text(encoding='utf-8'))
        machine['sdk'] = '1.16'
        (self.root / 'machine.json').write_text(json.dumps(machine), encoding='utf-8')
        paged = assign_numbers([machine_at(self.root)])[0][0]
        with tempfile.TemporaryDirectory() as directory:
            text = adapters.generate_player_object(directory, paged).read_text(encoding='utf-8')
        # The second page's missing slots are absent: one choice, an empty title.
        self.assertIn('{0, 0, 0, 0, 3, 0, 1, 1}, true, false};', text)
        self.assertIn('titles[8] = {"p0", "p1", "p2", "p3", "p4", "p5", "", ""};', text)
        # Its page also binds the two-row header's eight bars and sixteen texts.
        self.assertIn('static const bool paged = true;', text)
        self.assertIn('Page::ids[305] = {', text)
        self.assertLess(text.index('"probeplayer_played_127"'), text.index('"probeplayer_header_node_0"'))
        self.assertIn('"probeplayer_header_text_15"', text)
        with tempfile.TemporaryDirectory() as directory:
            text = adapters.generate_player_object(directory, self.machine).read_text(encoding='utf-8')
        self.assertIn('{0, 0, 0, 0, 1, 1, 1, 1}, false, false};', text)
        self.assertIn('static const bool paged = false;', text)
        self.assertIn('Page::ids[281] = {', text)
        self.assertNotIn('_header_', text)

    def test_press_click_keeps_encoder_4_a_click_of_a_one_page_player(self):
        # "press": "click": a player of up to four parameters whose presses are only
        # its own clicks, so encoder 4's click skips stock's toggle of parameter 3
        # (Players.cpp, tests/fixtures/player_shift.cpp).
        path = self.root / 'definition.json'
        definition = json.loads(path.read_text(encoding='utf-8'))
        definition['press'] = 'click'
        path.write_text(json.dumps(definition), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, r'presses are only its clicks.*1.16'):
            machine_at(self.root)
        machine = json.loads((self.root / 'machine.json').read_text(encoding='utf-8'))
        machine['sdk'] = '1.16'
        (self.root / 'machine.json').write_text(json.dumps(machine), encoding='utf-8')
        clicking = assign_numbers([machine_at(self.root)])[0][0]
        with tempfile.TemporaryDirectory() as directory:
            text = adapters.generate_player_object(directory, clicking).read_text(encoding='utf-8')
        self.assertIn('{0, 0, 0, 0, 1, 1, 1, 1}, false, true};', text)
        self.assertIn('static const bool paged = false;', text)
        # Not with a second page (other kinds: test_definitions), and no other press value.
        definition['parameters'].append(dict(id='p4', label='P4', default=0,
                                             mapping=dict(kind='linear', minimum=0, maximum=1), display='percent'))
        path.write_text(json.dumps(definition), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, r'"press": "click" is for a note player of up to four parameters'):
            machine_at(self.root)
        from tooling.definitions import validate_definition
        with self.assertRaisesRegex(ValueError, r'"press": "page" needs'):
            validate_definition(dict(definition, press='turn'), 'player')

    def test_paged_player_artwork_gains_the_two_row_header(self):
        nodes = ''.join(f'<circle id="probeplayer_dot_{i}" transform="matrix(1 0 0 1 20 80)" '
                        'r="4" fill="#000000" stroke="#000000" stroke-width="1"/>' for i in range(24))
        nodes += ('<text id="probeplayer_text" transform="matrix(1 0 0 1 240 215)" '
                  'fill="#FFFFFF" font-family="UniversNextPro-Light" font-size="22">chords</text>')
        fragment = '<g id="probeplayer_panel">' + nodes + '</g>'
        (self.root / 'panel.svg.fragment').write_text(fragment, encoding='utf-8')
        self.assertEqual(native.page_artwork(self.machine), fragment.encode('utf-8'))
        paged = replace(self.machine, definition=dict(self.machine.definition, press='page'))
        artwork = native.page_artwork(paged).decode('utf-8')
        # First in the root group: one root still, and the player's own nodes paint over it.
        self.assertTrue(artwork.startswith('<g id="probeplayer_panel">\n<!-- SDK two-page header'))
        self.assertTrue(artwork.endswith('</text>' + nodes + '</g>'))
        for name in native.player_header_ids('probeplayer_header'):
            self.assertEqual(artwork.count(f'id="{name}"'), 1)
        self.assertIn(artwork.encode('utf-8'), native.screen.compose(artwork.encode('utf-8')))

    def test_layout_keeps_player_types_and_shares_page_pool(self):
        m = self.machine
        rules = config()['identities']
        self.assertIn(m.identity['player'], rules['players'])
        requested = dict(player=None, page=None)
        layout = {m.id: m.identity}
        numbered = number_layout(rules, [], layout, [(m.id, 'player', requested), ('other', 'player', requested)])
        self.assertEqual(numbered[m.id], m.identity)
        self.assertNotEqual(numbered['other']['player'], m.identity['player'])
        self.assertNotEqual(numbered['other']['page'], m.identity['page'])
        for invalid in (0, 1, 2, 3, 4, 5, 32):
            with self.assertRaises(ValueError):
                number_layout(rules, [], {m.id: dict(player=invalid, page=90)}, [(m.id, 'player', requested)])

    def test_adapter_is_independent_of_numbers_and_binds_output_keyboard(self):
        m = self.machine
        other = replace(m, identity=dict(player=31, page=255))
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            first = adapters.generate_player_object(a, m).read_text(encoding='utf-8')
            self.assertEqual(first, adapters.generate_player_object(b, other).read_text(encoding='utf-8'))
        self.assertNotIn('@', first)
        self.assertIn('probeplayer_key_127', first)
        self.assertIn('probeplayer_played_127', first)
        self.assertIn('player_output(object, shown)', first)
        source = (PLATFORM / 'player/Players.cpp').read_text(encoding='utf-8')
        self.assertLess(source.index('refresh_keyboard_octaves()'), source.index('if (selected != kMaestroPage)'))
        self.assertEqual(len(vtable()), 16)
        for i, entry in enumerate(vtable()):
            self.assertEqual('.pointer()' not in entry, i in {2, 3, 5, 6, 7, 10, 13})

    def test_catalog_player_is_not_an_instrument(self):
        profile = config()
        catalog = (native.STOCK_CONTENT / 'op1_factory.json').read_bytes()
        before = json.loads(catalog)
        after = json.loads(native.extend_catalog(catalog, profile, [self.machine]))
        self.assertEqual(after['engine_types'], before['engine_types'])
        self.assertEqual(after['fx_types'], before['fx_types'])
        self.assertEqual(after['seq_types'][-1]['id'], self.machine.identity['player'] + 4)
        self.assertEqual(after['seq_types'][-1]['type'], 'probeplayer')

    def test_player_panel_can_omit_the_entire_output_keyboard(self):
        nodes = [f'<circle id="probeplayer_dot_{i}" transform="matrix(1 0 0 1 20 80)" '
                 'r="4" fill="#000000" stroke="#000000" stroke-width="1"/>' for i in range(24)]
        nodes.append('<text id="probeplayer_text" transform="matrix(1 0 0 1 240 215)" '
                     'fill="#FFFFFF" font-family="UniversNextPro-Light" font-size="22">chords</text>')
        native.validate_panel(self.machine, '<g>' + ''.join(nodes) + '</g>')
        nodes.append('<path id="probeplayer_key_0" transform="matrix(1 0 0 1 20 174)" '
                     'd="M0 0 H10 V44 H0 Z" fill="#FFFFFF" stroke="#000000" stroke-width="1"/>')
        with self.assertRaisesRegex(ValueError, 'all 128 keys and activity dots, or none'):
            native.validate_panel(self.machine, '<g>' + ''.join(nodes) + '</g>')

    def test_player_code_and_octave_hook_are_selection_gated(self):
        m = self.machine
        from tooling.firmware import active_services
        profile = config()
        self.assertEqual(active_services(profile, ['player']), {'players', 'octaves'})
        self.assertEqual(active_services(profile, ['synth']), set())
        # Its record (tooling/records.py) names its page and its player; no shared object does.
        record = records.render(m)
        self.assertIn('probeplayer_screen_register, nullptr', record)
        self.assertIn('const opxy::platform::PlayerEntry player_row = {probeplayer_player};', record)
        self.assertEqual([step for _, machine, step in native.plan([m]) if machine], ['player_object', 'record'])

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_adapter_controls_do_not_enable_stock_playback_mode(self):
        adapters.generate_player_object(self.root, replace(self.machine, display='stock'))
        (self.root / 'player.cpp').write_text('''#include <opxy/player.hpp>
namespace probeplayer {
struct State { bool modifier; };
bool press(State& s, const opxy::player::Controls& c, opxy::u32 note,
           opxy::u32 velocity, opxy::player::Plan& plan) {
    plan.count = 0;
    if (note == 65) { s.modifier = true; return true; }
    plan.count = 1;
    plan.tones[0] = {static_cast<opxy::u8>(note + (c.value[3] ? 12 : 0)),
                     static_cast<opxy::u8>(velocity), 0};
    return true;
}
bool release(State& s, opxy::u32 note) {
    if (note != 65) return false;
    s.modifier = false; return true;
}
}
''', encoding='utf-8')
        (self.root / 'Stock.hpp').write_text('''#include <opxy/types.hpp>
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
namespace opxy { namespace platform {
template<class Function> Function* stock(u32 address) { return reinterpret_cast<Function*>(const_cast<void*>(stock_address(address))); }
}}
''', encoding='utf-8')
        binary = self.root / ('adapter.exe' if os.name == 'nt' else 'adapter')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I'+str(self.root),
                        '-I'+str(ROOT/'sdk/include'), *platform_files.FLAGS,
                        str(ROOT/'tests/fixtures/player_adapter.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120, **flags)
        subprocess.run([str(binary)], check=True, capture_output=True, timeout=30, **flags)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_player_handoffs_preserve_ownership(self):
        binary = self.root / ('handoffs.exe' if os.name == 'nt' else 'handoffs')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                        '-I'+str(ROOT/'sdk/include'), *platform_files.FLAGS,
                        str(ROOT/'tests/fixtures/player_handoffs.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120)
        subprocess.run([str(binary)], check=True, capture_output=True, timeout=30)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_live_plan_edits_preserve_queues_and_root_ownership(self):
        binary = self.root / ('plans.exe' if os.name == 'nt' else 'plans')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I'+str(ROOT/'sdk/include'),
                        *platform_files.FLAGS, str(ROOT/'tests/fixtures/player_plans.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120)
        subprocess.run([str(binary)], check=True, capture_output=True, timeout=30)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_player_enum_detents(self):
        binary = self.root / ('controls.exe' if os.name == 'nt' else 'controls')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I'+str(ROOT/'sdk/include'),
                        *platform_files.FLAGS, str(ROOT/'tests/fixtures/player_controls.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120)
        subprocess.run([str(binary)], check=True, capture_output=True, timeout=30)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_owned_turns_never_enter_stock_hold_mode(self):
        write_players_under_test(self.root)
        (self.root / 'KeyboardOctaves.hpp').write_text('''#pragma once
#include <opxy/types.hpp>
void* fixture_player_object(opxy::u32 track);
extern opxy::u32 fake_track;
extern volatile opxy::i32 sdk_track_octaves[8];
namespace opxy { namespace platform {
const u32 kLowestKey=53, kTracks=8;
inline u32 selected_track() { return fake_track; }
inline void refresh_keyboard_octaves() {}
}}
''', encoding='utf-8')
        (self.root / 'Registration.hpp').write_text('''#pragma once
#include "Players.hpp"
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
extern int fake_register;
namespace opxy { namespace platform {
using Address=__UINTPTR_TYPE__;
template<class F> F* stock(u32 a) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(a))); }
struct Record {}; struct Screen {};
inline int sdk_register_screen(const Record*,const Screen*) { return fake_register; }
inline u32 audio_bpm_x10() { return 1200; }
inline bool shift_held() { return false; }
namespace registry { struct StockString { char text[16]; u32 length,capacity; }; }
}}
''', encoding='utf-8')
        binary = self.root / ('turn.exe' if os.name == 'nt' else 'turn')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                        '-I'+str(self.root), '-I'+str(ROOT/'sdk/include'), *platform_files.FLAGS,
                        str(ROOT/'tests/fixtures/player_turn.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120)
        result = subprocess.run([str(binary)], capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_optional_update_and_reset_callbacks(self):
        adapters.generate_player_object(self.root, replace(self.machine, display='stock'))
        (self.root / 'player.cpp').write_text('''#include <opxy/player.hpp>
namespace probeplayer {
struct State { unsigned pending, option; };
bool press(State& s, const opxy::player::Controls&, opxy::u32 note,
           opxy::u32, opxy::player::Plan& plan) {
    plan.count=0; if(note==60) s.pending=2; return true;
}
bool release(State& s, opxy::u32) { s.pending=1; return false; }
bool update(State& s, const opxy::player::Controls&, opxy::player::Update& u) {
    if(!s.pending) return false;
    --s.pending; u.root=60; u.mode=opxy::player::Add; u.plan.count=0; return true;
}
void reset(State& s) { s.pending=0; }
}
''', encoding='utf-8')
        (self.root / 'Stock.hpp').write_text('''#include <opxy/types.hpp>
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
namespace opxy { namespace platform {
template<class F> F* stock(u32 address) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(address))); }
}}
''', encoding='utf-8')
        binary = self.root / ('updates.exe' if os.name == 'nt' else 'updates')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I'+str(self.root),
                        '-I'+str(ROOT/'sdk/include'), *platform_files.FLAGS,
                        str(ROOT/'tests/fixtures/player_updates.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120)
        subprocess.run([str(binary)], check=True, capture_output=True, timeout=30)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_activity_and_keyboard_range(self):
        binary = self.root / ('activity.exe' if os.name == 'nt' else 'activity')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I'+str(ROOT/'sdk/include'),
                        *platform_files.FLAGS, str(ROOT/'tests/fixtures/player_activity.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120, **flags)
        subprocess.run([str(binary)], check=True, capture_output=True, timeout=30, **flags)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_real_renderer_draws_either_header_and_fits_output_notes(self):
        shutil.copy(PLATFORM / 'display/ScreenPlayer.hpp', self.root)
        shutil.copy(ROOT / 'tests/fixtures/screen_player_host.hpp', self.root / 'Screen.hpp')
        binary = self.root / ('screen.exe' if os.name == 'nt' else 'screen')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I'+str(self.root),
                        '-I'+str(ROOT/'sdk/include'), *platform_files.FLAGS,
                        str(ROOT/'tests/fixtures/screen_player.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120, **flags)
        subprocess.run([str(binary)], check=True, capture_output=True, timeout=30, **flags)


# A player's shift row (SDK 1.16).
PROBE_SHIFT = [dict(id='size', label='Size', default=0.5, display='enum',
                    mapping=dict(kind='enum', labels=['S', 'M', 'L']))]


class PlayerShiftRow(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / 'probeplayer'
        self.root.mkdir()

    def machine(self, sdk='1.16', shift=None, parameters=4):
        (self.root / 'machine.json').write_text(json.dumps(dict(schema=1, sdk=sdk, kind='player',
                                                               description='Player page fixture.')))
        definition = dict(schema=1, id='probeplayer', name='Player', presets={},
                          resources={},
                          parameters=[dict(id='p'+str(i), label='P'+str(i), default=0,
                                           mapping=dict(kind='linear', minimum=0, maximum=1), display='percent')
                                      for i in range(parameters)])
        if parameters > 4:
            definition['press'] = 'page'
        if shift is not None:
            definition['shift'] = shift
        (self.root / 'definition.json').write_text(json.dumps(definition))
        return assign_numbers([machine_at(self.root)])[0][0]

    def test_versions_and_limits(self):
        with self.assertRaisesRegex(ValueError, "player's shift row.*1.16"):
            self.machine(sdk='1.15', shift=PROBE_SHIFT)
        wide = [dict(PROBE_SHIFT[0], mapping=dict(kind='enum', labels=[str(i) for i in range(256)]))]
        with self.assertRaisesRegex(ValueError, 'at most 255 choices'):
            self.machine(shift=wide)
        with self.assertRaisesRegex(ValueError, 'one to four'):
            self.machine(shift=[dict(PROBE_SHIFT[0], id='s%d' % i) for i in range(5)])
        # Four controls of 255 choices each take no packing limit.
        self.machine(shift=[dict(PROBE_SHIFT[0], id='s%d' % i,
                                 mapping=dict(kind='enum', labels=[str(n) for n in range(255)]))
                            for i in range(4)])
        # As on a synth, a paged player's row has an entry under each page's encoders: up to eight.
        self.machine(parameters=6, shift=[dict(PROBE_SHIFT[0], id='s%d' % i) for i in range(8)])
        with self.assertRaisesRegex(ValueError, 'one to eight'):
            self.machine(parameters=6, shift=[dict(PROBE_SHIFT[0], id='s%d' % i) for i in range(9)])

    def test_a_paged_players_row_is_generated_in_entry_order(self):
        m = self.machine(parameters=5, shift=[dict(PROBE_SHIFT[0], id='s%d' % i, default=0) for i in range(6)])
        with tempfile.TemporaryDirectory() as folder:
            generated = adapters.generate_player_object(folder, m).read_text(encoding='utf-8')
        centre = 0x7fffffff // 3 // 2
        self.assertIn('static const opxy::platform::PlayerShift player_shift = {6, {3, 3, 3, 3, 3, 3, 0, 0}, '
                      '{%s, 0, 0}};' % ', '.join([str(centre)] * 6), generated)
        # SDK 1.39: the record's Shift buttons (none here) sit before the row, where padding was.
        self.assertIn('{0, 0, 0, 0, 0, 1, 1, 1}, true, false, 0, &player_shift};', generated)

    def test_exactly_one_click_function_the_hook_calls(self):
        # The encoder 4 click hook calls sdk_player_click from assembly and reads R0
        # as "skip stock's toggle". Exactly one C++ function may own that name, and it
        # must return a u32 and take nothing; the press dispatch is another name.
        declarations = []
        for path in sorted((ROOT / 'sdk').rglob('*')):
            if path.is_file() and path.suffix in ('.cpp', '.hpp', '.in', '.h'):
                for line in path.read_text(encoding='utf-8').splitlines():
                    if '"sdk_player_click"' in line:
                        declarations.append((path.name, line.strip()))
        self.assertEqual(declarations,
                         [('Players.cpp', 'opxy::u32 sdk_player_click() __asm__("sdk_player_click");')])
        source = (PLATFORM / 'player/Players.cpp').read_text(encoding='utf-8')
        self.assertEqual(re.findall(r'^\S.*\bsdk_player_click\(.*\)\s*\{', source, re.M),
                         ['u32 sdk_player_click() {'])
        hook = (PLATFORM / 'player/player_hooks.s').read_text(encoding='utf-8')
        self.assertRegex(hook, r'CALL sdk_player_click;\s*\n\s*CC = R0 == 0;')
        # One press dispatch: the press handler calls the players service once, on the
        # player controller only, with the encoder.
        press = (PLATFORM / 'synth/SynthControls.cpp').read_text(encoding='utf-8')
        self.assertEqual(re.findall(r'.*\bsdk_player_press\(.*', press),
                         ['        sdk_player_press(encoder);'])
        self.assertIn('} else if (controller == kPlayerController && sdk_player_press) {\n'
                      '        sdk_player_press(encoder);', press)

    def test_player_without_shift_generates_as_before(self):
        # The source is the template's expansion with the SDK 1.16, 1.39, 1.41 and 1.44 placeholders left out.
        m = self.machine(sdk='1.8')
        template = (PLATFORM / 'player/player_object.cpp.in').read_text(encoding='utf-8')
        before = template.replace('@SHIFT_TABLE@', '').replace('@SHIFT@', '').replace('@BUTTONS@', '')
        before = before.replace('@SAVED_TABLE@', '').replace('@SAVED@', '').replace('@LOOP@', '')
        before = before.replace('@GLOBAL_TABLE@', '').replace('@GLOBAL@', '')
        before = before.replace('@TURNS_TABLE@', '').replace('@TURNS@', '')
        with tempfile.TemporaryDirectory() as folder:
            generated = adapters.generate_player_object(folder, m).read_text(encoding='utf-8')
        values = dict(PREFIX=m.prefix, NAMESPACE='probeplayer', NAME=m.native_name,
                      STEPS='0, 0, 0, 0, 1, 1, 1, 1', PAGED='false', CLICKS='false',
                      PAGE=f'{m.prefix}_page_id', PAGE_READY=f'{m.prefix}_screen_ready')
        for key, value in values.items():
            before = before.replace('@' + key + '@', value)
        self.assertEqual(generated[:generated.index('extern const char probeplayer_page_id[]')],
                         before[:before.index('@PAGE_DECLARATIONS@')])
        tail = before[before.index('@PAGE_DECLARATIONS@') + len('@PAGE_DECLARATIONS@'):before.index('@PAGE_UNIT@')]
        self.assertIn(tail, generated)
        self.assertIn('opxy::screen::PlayerPage<Page>', generated)
        self.assertNotIn('player_shift', generated)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_clock_ticks_keeps_another_resolution_on_steps(self):
        # clock_ticks: after n steps a clock of t ticks per quarter has ticked
        # ceil(n * t / 240) times, so it never drifts, and never more than
        # ceil(t / 240) times on one step; a 96-tick clock ticks on steps 0, 2, 5, 7, 10.
        (self.root / 'clock.cpp').write_text(r'''
#include <opxy/player.hpp>
using opxy::u32;
int main() {
    const u32 rates[] = {24, 96, 240, 480, 1000, 1920};
    for (u32 t : rates) {
        opxy::u16 phase = 0; u32 total = 0;
        const u32 most = (t + opxy::player::steps_per_quarter - 1) / opxy::player::steps_per_quarter;
        for (u32 n = 1; n <= 1000; ++n) {
            const u32 ticks = opxy::player::clock_ticks(phase, t);
            if (ticks > most) return 1;
            total += ticks;
            if (total != (n * t + opxy::player::steps_per_quarter - 1) / opxy::player::steps_per_quarter) return 2;
        }
    }
    opxy::u16 phase = 0; u32 seen = 0;
    for (u32 step = 0; step < 11; ++step)
        if (opxy::player::clock_ticks(phase, 96)) seen |= 1u << step;
    return seen == ((1u << 0) | (1u << 2) | (1u << 5) | (1u << 7) | (1u << 10)) ? 0 : 3;
}
''', encoding='utf-8')
        binary = self.root / ('clock.exe' if os.name == 'nt' else 'clock')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I'+str(ROOT/'sdk/include'),
                        str(self.root / 'clock.cpp'), '-o', str(binary)], check=True, capture_output=True, timeout=120, **flags)
        self.assertEqual(subprocess.run([str(binary)], timeout=30, **flags).returncode, 0)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_shift_layer_turns_flag_and_clicks(self):
        write_players_under_test(self.root)
        (self.root / 'KeyboardOctaves.hpp').write_text('''#pragma once
#include <opxy/types.hpp>
void* fixture_player_object(opxy::u32 track);
extern opxy::u32 fake_track;
extern volatile opxy::i32 sdk_track_octaves[8];
namespace opxy { namespace platform {
const u32 kLowestKey=53, kTracks=8;
inline u32 selected_track() { return fake_track; }
inline void refresh_keyboard_octaves() {}
}}
''', encoding='utf-8')
        (self.root / 'Registration.hpp').write_text('''#pragma once
#include "Players.hpp"
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
extern bool fake_shift;
extern opxy::u32 fake_bpm;
extern int fake_register;
namespace opxy { namespace platform {
using Address=__UINTPTR_TYPE__;
template<class F> F* stock(u32 a) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(a))); }
struct Record {}; struct Screen {};
inline int sdk_register_screen(const Record*,const Screen*) { return fake_register; }
inline u32 audio_bpm_x10() { return fake_bpm; }
inline bool shift_held() { return fake_shift; }
namespace registry { struct StockString { char text[16]; u32 length,capacity; }; }
}}
''', encoding='utf-8')
        binary = self.root / ('shift.exe' if os.name == 'nt' else 'shift')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror',
                        '-I'+str(self.root), '-I'+str(ROOT/'sdk/include'), *platform_files.FLAGS,
                        str(ROOT/'tests/fixtures/player_shift.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120, **flags)
        result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

def write_players_under_test(root):
    """Players.cpp as the GUI-editor fixtures compile it: stock's table of each track's player
    object sits at a fixed device address, so the copy reads the fixture's
    fixture_player_object(track) instead, and the fixtures run on any host."""
    source = (PLATFORM / 'player/Players.cpp').read_bytes().decode()
    table_read = '*reinterpret_cast<void* const volatile*>(kPlayers + 4 * track)'
    assert source.count(table_read) == 1, 'Players.cpp reads the player table elsewhere'
    (Path(root) / 'players_under_test.cpp').write_bytes(source.replace(table_read, 'fixture_player_object(track)').encode())


# Stock.hpp's track engine getter, which the host doubles of Registration.hpp repeat word for
# word (PlayerInstrument checks it).
TRACK_ENGINE = 'inline u32 track_engine(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d58781c))(track); }'


class PlayerInstrument(unittest.TestCase):
    """Controls.instrument (resources.trackInstrument, SDK 1.31): the kind of instrument a player's
    track holds, for a player declaring it. Its own units compile with the define and its build links
    the track_instrument service; every other unit, and every build without such a player, stays as
    it was."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, sdk='1.31', declared=1, name='probepads', source=None):
        """The probepads fixture, declaring SDK `sdk` and trackInstrument `declared` (None: no
        such key), its player.cpp replaced by `source` when given."""
        from machine_fixtures import FOLDER
        folder = self.root / name
        shutil.copytree(FOLDER / 'probepads', folder)
        record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
        record['sdk'] = sdk
        (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
        definition = json.loads((folder / 'definition.json').read_text(encoding='utf-8'))
        definition['id'] = name
        definition['resources'].pop('trackInstrument', None)
        if declared is not None:
            definition['resources']['trackInstrument'] = declared
        (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
        text = (folder / 'player.cpp').read_text(encoding='utf-8') if source is None else source
        (folder / 'player.cpp').write_text(text.replace('namespace probepads', 'namespace ' + name), encoding='utf-8')
        return machine_at(folder)

    @staticmethod
    def unread():
        """The fixture player's source, reading nothing of its track's instrument."""
        return ((ROOT / 'tests/fixtures/machines/probepads/player.cpp').read_text(encoding='utf-8')
                .replace('.instrument', '.lowest_key').replace('opxy::player::DrumInstrument', '1'))

    def test_only_a_player_declaring_it_reads_the_instrument(self):
        from tooling.adapters import player_instrument
        from tooling.definitions import TRACK_INSTRUMENT_SDK
        from tooling.machines import SDK_VERSION
        from machine_fixtures import fixture
        self.assertEqual(TRACK_INSTRUMENT_SDK, (1, 31))
        self.assertGreaterEqual(SDK_VERSION, TRACK_INSTRUMENT_SDK)
        pads = fixture('probepads')
        self.assertEqual(pads.definition['resources'], {'trackInstrument': 1})
        self.assertTrue(player_instrument(pads))
        # A player that does not declare it, one declaring 0, and every other kind do not.
        from off_path_code import player_folder
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        self.assertFalse(player_instrument(plain))
        self.assertFalse(player_instrument(self.player(declared=0, name='padszero', source=self.unread())))
        for m in (fixture('probesynth'), fixture('probefx'), fixture('probekit23'), fixture('probekit25')):
            self.assertFalse(player_instrument(m))
        # A player declaring SDK 1.25 to 1.30 reads it without declaring anything, as those SDKs gave it.
        for sdk in ('1.25', '1.30'):
            self.assertTrue(player_instrument(self.player(sdk=sdk, declared=None, name='padsimplicit' + sdk[2:])))
        self.assertFalse(player_instrument(self.player(sdk='1.24', declared=None, name='padsearly', source=self.unread())))
        # No SDK unit compiles with the define: only the declaring player's own units do.
        every = [pads, plain, fixture('probesynth'), fixture('probekit23'), fixture('probekit25')]
        self.assertNotIn(native.PLAYER_INSTRUMENT_DEFINE, native.sdk_unit_defines(config(), every))
        self.assertEqual(native.own_unit_defines(pads), (native.PLAYER_INSTRUMENT_DEFINE,))
        for m in every[1:]:
            self.assertEqual(native.own_unit_defines(m), ())
        source = (ROOT / 'tooling/native/compile.py').read_text(encoding='utf-8')
        self.assertIn('paths = includes(m)', source)
        self.assertIn("source, obj, paths, own_unit_defines(m),\n", source)
        # The build links the track instrument's units only with a declaring player.
        services = native.active_services(config(), native.service_users([pads, plain]))
        self.assertIn('track_instrument', services)
        self.assertNotIn('track_instrument', native.active_services(config(), native.service_users([plain])))
        names = [name for name, _m, _step in native.plan([pads, plain], config())]
        self.assertIn('sdk/track_instrument.o', names)
        self.assertIn('sdk/track_instrument_hooks.o', names)
        self.assertEqual([n for n in native.plan([plain], config()) if 'track_instrument' in n[0]], [])
        # Only the header member and the declaring player's controls depend on the define.
        self.assertEqual((ROOT / 'sdk/include/opxy/player/Player.hpp').read_text(encoding='utf-8').count(
            '#if OPXY_PLAYER_INSTRUMENT'), 1)
        self.assertEqual((PLATFORM / 'player/Players.hpp').read_text(encoding='utf-8').count('#if OPXY_PLAYER_INSTRUMENT'), 1)
        self.assertNotIn('OPXY_PLAYER_INSTRUMENT', (PLATFORM / 'player/Players.cpp').read_text(encoding='utf-8'))
        # A declaring player's generated adapter is the one any other player gets: only the define differs.
        undeclared = self.player(declared=None, name='padsplain', source=self.unread())
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            new_source = adapters.generate_player_object(a, pads).read_text(encoding='utf-8')
            old_source = adapters.generate_player_object(b, undeclared).read_text(encoding='utf-8')
        self.assertEqual(new_source, old_source.replace('padsplain', 'probepads'))

    def test_the_declaration_is_refused_where_it_does_not_apply(self):
        from tooling.definitions import validate_definition
        from machine_fixtures import fixture
        # 0 or 1, a player's alone, from SDK 1.31: the key itself, even as 0.
        for value in (2, -1, True, '1'):
            with self.assertRaisesRegex(Exception, 'trackInstrument must be 0 or 1|Numeric resource'):
                self.player(declared=value, name='padsbad')
            shutil.rmtree(self.root / 'padsbad')
        with self.assertRaisesRegex(Exception, r"track instrument \(trackInstrument\)"):
            self.player(sdk='1.30', name='padsold')
        with self.assertRaisesRegex(Exception, r"track instrument \(trackInstrument\)"):
            self.player(sdk='1.30', declared=0, name='padszeroold', source=self.unread())
        for m in (fixture('probesynth'), fixture('probekit25')):
            definition = json.loads(json.dumps(m.definition))
            definition['resources']['trackInstrument'] = 1
            with self.assertRaisesRegex(Exception, 'resources'):
                validate_definition(definition, m.kind)
        # Reading Controls.instrument, or naming its kinds, without declaring it is refused.
        source = ((ROOT / 'tests/fixtures/machines/probepads') / 'player.cpp').read_text(encoding='utf-8')
        for declared in (None, 0):
            with self.assertRaisesRegex(Exception, 'declares resources.trackInstrument'):
                self.player(declared=declared, name='padsundeclared')
            shutil.rmtree(self.root / 'padsundeclared')
        unread = self.unread()
        for text in ('const opxy::u32 k = opxy::player::DrumInstrument;', 'const opxy::u32 k = OtherInstrument;'):
            with self.assertRaisesRegex(Exception, 'declares resources.trackInstrument'):
                self.player(declared=None, name='padsread', source=unread.replace('namespace probepads {',
                                                                                  'namespace probepads {\n' + text, 1))
            shutil.rmtree(self.root / 'padsread')
        # A comment naming them, or a member of the player's own called instrument, is no reading.
        for text in ('// DrumInstrument on a drum track', '/* OtherInstrument */',
                     'struct Mine { opxy::u32 instrument; }; inline opxy::u32 k(const Mine& m) { return m.instrument; }'):
            self.player(declared=None, name='padsfine', source=unread.replace('namespace probepads {',
                                                                              'namespace probepads {\n' + text, 1))
            shutil.rmtree(self.root / 'padsfine')
        # Its own tests and tools may name it.
        m = self.player(declared=None, name='padstests', source=self.unread())
        (Path(m.root) / 'tests').mkdir()
        (Path(m.root) / 'tests/check.cpp').write_text('int k(int instrument) { return DrumInstrument; }\n', encoding='utf-8')
        machine_at(m.root)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_controls_keeps_its_size_without_the_define_and_a_player_needs_it_to_read_the_kind(self):
        check = self.root / 'size.cpp'
        check.write_text('#include <opxy/player.hpp>\n'
                         'static_assert(sizeof(opxy::player::Controls) == SIZE, "Controls size");\n', encoding='utf-8')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        for defines, size in (((), 112), (('-DOPXY_PLAYER_INSTRUMENT=1',), 116)):
            result = subprocess.run([HOST_CXX, PORTABLE_STD, '-fsyntax-only', '-I' + str(ROOT / 'sdk/include'),
                                     *defines, '-DSIZE=%d' % size, str(check)], capture_output=True, timeout=60, **flags)
            self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        # The fixture player reads Controls.instrument: it compiles only with the define.
        source = (ROOT / 'tests/fixtures/machines/probepads') / 'player.cpp'
        for defines, ok in (((), False), (('-DOPXY_PLAYER_INSTRUMENT=1',), True)):
            result = subprocess.run([HOST_CXX, PORTABLE_STD, '-fsyntax-only', '-I' + str(ROOT / 'sdk/include'),
                                     *defines, str(source)], capture_output=True, timeout=60, **flags)
            self.assertEqual(result.returncode == 0, ok, result.stderr.decode(errors='replace'))

    def test_the_compositor_enters_the_track_instrument_only_with_its_service(self):
        # The loop advance's hook enters sdk_instrument_advance in a build with the service,
        # sdk_screen_advance in any other; the two handlers differ in the C++ they call alone.
        from tooling.firmware import hook_symbol
        patch = next(p for p in config()['patches'] if p.get('symbol') == 'sdk_screen_advance')
        self.assertEqual(patch.get('symbols'), {'track_instrument': 'sdk_instrument_advance'})
        self.assertNotIn('service', patch)
        self.assertEqual(hook_symbol(patch, {'players', 'octaves'}), 'sdk_screen_advance')
        self.assertEqual(hook_symbol(patch, {'players', 'octaves', 'track_instrument'}), 'sdk_instrument_advance')
        self.assertEqual(config()['services']['track_instrument'], ['trackInstrument'])

        def body(text, name):
            start = text.index(name + ':\n')
            return text[start:text.index('.size ' + name, start)].replace(name, 'HANDLER').splitlines()
        screen = body((PLATFORM / 'display/screen_hooks.s').read_text(encoding='utf-8'), 'sdk_screen_advance')
        instrument = body((PLATFORM / 'player/track_instrument_hooks.s').read_text(encoding='utf-8'), 'sdk_instrument_advance')
        self.assertEqual([line for line in screen if 'CALL sdk_screen_next' not in line],
                         [line for line in instrument if 'CALL sdk_instrument_next' not in line])
        self.assertEqual(sum('CALL sdk_screen_next' in line for line in screen), 1)
        self.assertEqual(sum('CALL sdk_instrument_next' in line for line in instrument), 1)

    def test_a_sample_engine_track_is_not_a_drum_track(self):
        # Decided: an SDK sample engine, even one built on stock's drum sampler, holds a track
        # that a note player sees as OtherInstrument, as a synth. The kind is stock's drum
        # predicate on the track's engine (TrackInstrument.cpp): engine 3 or 4, or an engine
        # the drums service aliases to 4, which it does only for a machine in the drum table.
        # A sample engine has its own engine number and no row there, and nothing else hooks the
        # predicate. Giving sample engines the drum kind would change what players do on their
        # tracks: change this test only with that decision.
        from machine_fixtures import fixture
        sample = fixture('probesample')
        self.assertEqual(sample.kind, 'sample')
        self.assertIsNone(adapters.drum_row(sample))
        self.assertIsNotNone(adapters.sample_row(sample))
        unit = (PLATFORM / 'player/TrackInstrument.cpp').read_text(encoding='utf-8')
        self.assertIn('OPXY_STOCK_AT(kDrumPredicate, 8d5b79f0);', unit)
        self.assertIn('stock<u32(u32)>(kDrumPredicate)(track_engine(track))', unit)
        # The alias, whole: a drum-table machine is 4, any other engine itself.
        alias = (PLATFORM / 'drum/DrumMachines.cpp').read_text(encoding='utf-8')
        self.assertEqual(re.findall(r'\nopxy::u32 sdk_drum_alias\(opxy::u32 engine\) \{([^\n]*)\}', alias),
                         [' return sdk_drum_kit_engine(engine) ? 4 : engine; '])
        lookup = alias[alias.index('sdk_drum_machine(opxy::u32 engine) {'):]
        lookup = lookup[:lookup.index('\n}\n')]
        self.assertEqual(re.findall(r'sdk_\w+_machines\b', lookup), ['sdk_drum_machines'])  # the drum table only
        # The only patch on the predicate (its 36 bytes) or the engine getter (its 18) is the drums
        # service's, which calls that alias first.
        profile = json.loads((ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))
        def within(start, size):
            return [(p.get('symbol'), p.get('service')) for p in profile['patches']
                    if 'address' in p and int(p['address'], 16) < start + size
                    and start < int(p['address'], 16) + p.get('length', 1)]
        self.assertEqual(within(0x8d5b79f0, 36), [('extensions_drum_classify', 'drums')])
        self.assertEqual(within(0x8d58781c, 18), [])
        hooks = (PLATFORM / 'drum/drum_hooks.s').read_text(encoding='utf-8')
        entry = hooks[hooks.index('extensions_drum_classify:'):]
        self.assertIn('DRUM_ALIAS_R0', entry[:entry.index('.size')])
        macro = hooks[hooks.index('.macro DRUM_ALIAS_R0'):]
        self.assertEqual(re.findall(r'CALL (\w+);', macro[:macro.index('.endm')]), ['sdk_drum_alias'])
        # A sample engine's number never is stock's drum sampler or drum synth: those are stock's.
        self.assertTrue({3, 4} <= set(profile['identities']['stock_engines']))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_instrument_kind_is_published_per_track(self):
        # The GUI publishes each instrument track's kind at a frame's first slot, from stock's
        # engine getter and its drum predicate; a declaring player's callbacks read the
        # published byte (tests/fixtures/player_instrument.cpp), beside players.cpp compiled
        # as every build compiles it.
        stock = (PLATFORM / 'runtime/Stock.hpp').read_text(encoding='utf-8')
        self.assertEqual(stock.count(TRACK_ENGINE), 1)
        (self.root / 'players_under_test.cpp').write_bytes((PLATFORM / 'player/Players.cpp').read_bytes())
        (self.root / 'track_instrument_under_test.cpp').write_bytes((PLATFORM / 'player/TrackInstrument.cpp').read_bytes())
        (self.root / 'KeyboardOctaves.hpp').write_text('''#pragma once
#include <opxy/types.hpp>
extern opxy::u32 fake_track;
extern volatile opxy::i32 sdk_track_octaves[8];
namespace opxy { namespace platform {
const u32 kLowestKey=53, kTracks=8;
inline u32 selected_track() { return fake_track; }
inline void refresh_keyboard_octaves() {}
}}
''', encoding='utf-8')
        (self.root / 'Registration.hpp').write_text('''#pragma once
#include "Players.hpp"
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
extern bool fake_shift;
extern int fake_register;
namespace opxy { namespace platform {
using Address=__UINTPTR_TYPE__;
template<class F> F* stock(u32 a) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(a))); }
''' + TRACK_ENGINE + '''
struct Record {}; struct Screen {};
inline int sdk_register_screen(const Record*,const Screen*) { return fake_register; }
inline u32 audio_bpm_x10() { return 1200; }
inline bool shift_held() { return fake_shift; }
namespace registry { struct StockString { char text[16]; u32 length,capacity; }; }
}}
''', encoding='utf-8')
        # The copied units here (the track instrument's and Players.cpp) see this Stock.hpp first.
        (self.root / 'Stock.hpp').write_text('''#pragma once
#include <opxy/types.hpp>
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
namespace opxy { namespace platform {
const u32 kTracks=8;
template<class F> F* stock(u32 a) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(a))); }
''' + TRACK_ENGINE + '''
}}
''', encoding='utf-8')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        common = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(self.root), '-I' + str(ROOT / 'sdk/include'),
                  *platform_files.FLAGS]
        objects = []
        for source, defines in ((self.root / 'players_under_test.cpp', ()),
                                (self.root / 'track_instrument_under_test.cpp', ()),
                                (ROOT / 'tests/fixtures/player_instrument.cpp', (native.PLAYER_INSTRUMENT_DEFINE,))):
            obj = self.root / (source.stem + '.o')
            built = subprocess.run([*common, *defines, '-c', str(source), '-o', str(obj)], capture_output=True,
                                   timeout=120, **flags)
            self.assertEqual(built.returncode, 0, built.stderr.decode(errors='replace'))
            objects.append(str(obj))
        binary = self.root / ('instrument.exe' if os.name == 'nt' else 'instrument')
        subprocess.run([HOST_CXX, *objects, '-o', str(binary)], check=True, capture_output=True, timeout=120, **flags)
        result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        # The same units over the SDK's drum-kit registry with four fixture kits
        # (tests/fixtures/player_instrument_kits.cpp): each kit's track reads as a drum, as the
        # drum sampler's and the drum synth's do, and a synth's and a sample engine's as another.
        from machine_fixtures import fixture
        (self.root / 'kits').mkdir()
        kits = adapters.generate_drum_callbacks(self.root / 'kits', [fixture(name) for name in
                                                                     ('probekit16', 'probekit21', 'probekit23', 'probekit25')])
        objects = objects[:2]
        for source, defines in ((kits, ()), (PLATFORM / 'drum/DrumMachines.cpp', ()),
                                (ROOT / 'tests/fixtures/player_instrument_kits.cpp', (native.PLAYER_INSTRUMENT_DEFINE,))):
            obj = self.root / (Path(source).stem + '.o')
            built = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                                    *platform_files.FLAGS, *defines, '-c', str(source), '-o', str(obj)],
                                   capture_output=True, timeout=120, **flags)
            self.assertEqual(built.returncode, 0, built.stderr.decode(errors='replace'))
            objects.append(str(obj))
        binary = self.root / ('kits_binary.exe' if os.name == 'nt' else 'kits_binary')
        linked = subprocess.run([HOST_CXX, *objects, '-o', str(binary)], capture_output=True, timeout=120, **flags)
        self.assertEqual(linked.returncode, 0, linked.stderr.decode(errors='replace'))
        result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))


LIFE_PLAYER = r'''#include <opxy/player.hpp>
namespace probelife {
// A minimal test player: it counts update() calls, records the shift row a press sees,
// keeps `keep` across reset and runs on its own while `run` is set.
struct State { opxy::u32 updates, keep, run; opxy::i32 shift[3]; };
bool press(State& s, const opxy::player::Controls& c, opxy::u32, opxy::u32, opxy::player::Plan& plan) {
    plan.count = 0; s.keep = 1;
    for (opxy::u32 k = 0; k < 3; ++k) s.shift[k] = c.shift_value[k];
    return true;
}
bool release(State&, opxy::u32) { return true; }
bool update(State& s, const opxy::player::Controls&, opxy::player::Update&) { ++s.updates; return false; }
void reset(State& s) { s.run = 0; }
bool running(const State& s) { return s.run != 0; }
}
'''
RUNNING_LINE = 'bool running(const State& s) { return s.run != 0; }'
LIFE_STOCK = '''#pragma once
#include <opxy/types.hpp>
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
extern bool fake_gui;
namespace opxy { namespace platform {
template<class F> F* stock(u32 a) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(a))); }
inline bool gui_role() { return fake_gui; }
}}
'''
SERVICE_STOCK = '''#pragma once
#include <opxy/types.hpp>
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
extern bool fake_shift;
extern opxy::u32 fake_track;
namespace opxy { namespace platform {
const u32 kTracks = 8;
template<class F> F* stock(u32 a) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(a))); }
inline u32 selected_track() { return fake_track; }
inline bool shift_held() { return fake_shift; }
}}
'''


class PlayerLifecycle(unittest.TestCase):
    """A note player's lifecycle options (SDK 1.38): controlUpdates, lifecycle and saveShift. A
    declaring player's own units compile with their defines and its build links the
    player_lifecycle service; every other unit, and every build without such a player, stays
    as it was."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, name='probelife', sdk='1.38', options=('controlUpdates', 'lifecycle', 'saveShift'),
               shift=2, parameters=4, source=None, values=None):
        """The test player: `parameters` linear controls, a `shift`-entry enum shift row (3, 4, 5 and 6
        choices) and resources declaring `options` at 1 (or as `values` gives them). Its running()
        is left out unless it declares lifecycle."""
        resources = dict(values if values is not None else {k: 1 for k in options})
        if source is None:
            source = LIFE_PLAYER if resources.get('lifecycle') == 1 else LIFE_PLAYER.replace(RUNNING_LINE, '')
        folder = self.root / name
        folder.mkdir()
        (folder / 'machine.json').write_text(json.dumps(dict(schema=1, sdk=sdk, kind='player',
                                                             description='Player lifecycle fixture.')), encoding='utf-8')
        definition = dict(schema=1, id=name, name='Life', presets={},
                          resources=resources,
                          parameters=[dict(id='p%d' % i, label='P%d' % i, default=0.25 * (i % 4),
                                           mapping=dict(kind='linear', minimum=0, maximum=1), display='percent')
                                      for i in range(parameters)])
        if parameters > 4:
            definition['press'] = 'page'
        if shift:
            definition['shift'] = [dict(id='s%d' % i, label='S%d' % i, default=0.5, display='enum',
                                        mapping=dict(kind='enum', labels=[str(n) for n in range(3 + i)]))
                                   for i in range(shift)]
        (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
        (folder / 'player.cpp').write_text(source.replace('namespace probelife', 'namespace ' + name), encoding='utf-8')
        return assign_numbers([machine_at(folder)])[0][0]

    def test_declarations_select_the_service_and_the_defines(self):
        from tooling.adapters import player_lifecycle
        from tooling.definitions import PLAYER_LIFECYCLE_SDK
        from tooling.firmware import hook_symbol
        from tooling.machines import SDK_VERSION
        from off_path_code import player_folder
        self.assertEqual(PLAYER_LIFECYCLE_SDK, (1, 38))
        self.assertGreaterEqual(SDK_VERSION, PLAYER_LIFECYCLE_SDK)
        life = self.player()
        self.assertEqual(player_lifecycle(life), ('controlUpdates', 'lifecycle', 'saveShift'))
        self.assertEqual(native.own_unit_defines(life), ('-DOPXY_PLAYER_CONTROL_UPDATES=1', '-DOPXY_PLAYER_LIFECYCLE=1',
                                                         '-DOPXY_PLAYER_SAVE_SHIFT=2'))
        each = {k: self.player(name='life' + k[:4].lower(), options=(k,)) for k in ('controlUpdates', 'lifecycle', 'saveShift')}
        self.assertEqual(native.own_unit_defines(each['lifecycle']), ('-DOPXY_PLAYER_LIFECYCLE=1',))
        zero = self.player(name='lifezero', values=dict(controlUpdates=0, lifecycle=1, saveShift=0))
        self.assertEqual(player_lifecycle(zero), ('lifecycle',))
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        self.assertEqual(player_lifecycle(plain), ())
        self.assertEqual(native.own_unit_defines(plain), ())
        self.assertNotIn('OPXY_PLAYER_LIFECYCLE', ' '.join(native.sdk_unit_defines(config(), [life, plain])))
        # Only a build with a declaring player links the service, its hooks among its units.
        profile = config()
        for m in (life, *each.values()):
            services = native.active_services(profile, native.service_users([m, plain]))
            self.assertIn('player_lifecycle', services)
            self.assertIn('players', services)
        plain_services = native.active_services(profile, native.service_users([plain]))
        self.assertNotIn('player_lifecycle', plain_services)
        names = [name for name, _m, _step in native.plan([life, plain], profile)]
        self.assertIn('sdk/player_lifecycle.o', names)
        self.assertIn('sdk/player_lifecycle_hooks.o', names)
        self.assertEqual([n for n in native.plan([plain], profile) if 'player_lifecycle' in n[0]], [])
        # With the service the factory and turn hooks enter its entries; without, Players.cpp's.
        for symbol, entry in (('extensions_player_build', 'sdk_life_player_build'),
                              ('extensions_player_turn', 'sdk_life_player_turn')):
            patch = next(p for p in profile['patches'] if p.get('symbol') == symbol)
            self.assertEqual(patch['symbols'], {'player_lifecycle': entry, 'players': symbol})
            self.assertEqual(hook_symbol(patch, plain_services), symbol)
            self.assertEqual(hook_symbol(patch, plain_services | {'player_lifecycle'}), entry)
        self.assertEqual(profile['services']['player_lifecycle'], ['controlUpdates', 'lifecycle', 'saveShift'])

        # Each entry is Players.cpp's own, instruction for instruction, but for the C++ it calls.
        def body(text, name):
            start = text.index(name + ':\n')
            return text[start:text.index('.size ' + name, start)].replace(name, 'HANDLER').splitlines()
        hooks = (PLATFORM / 'player/player_hooks.s').read_text(encoding='utf-8')
        life_hooks = (PLATFORM / 'player/lifecycle/player_lifecycle_hooks.s').read_text(encoding='utf-8')
        for own, entry, own_call, call in (('extensions_player_build', 'sdk_life_player_build', 'sdk_player_build', 'sdk_life_build'),
                                           ('extensions_player_turn', 'sdk_life_player_turn', 'sdk_player_turn', 'sdk_life_turn')):
            stock, mine = body(hooks, own), body(life_hooks, entry)
            self.assertEqual([l for l in stock if 'CALL ' + own_call not in l], [l for l in mine if 'CALL ' + call not in l])
            self.assertEqual(sum(('CALL ' + own_call + ';') in l for l in stock), 1)
            self.assertEqual(sum(('CALL ' + call + ';') in l for l in mine), 1)

    def test_save_shift_catalog_defaults_are_the_rows(self):
        # Selecting a player stores its eight catalog defaults through stock's setter
        # (StockPlayer.test_selecting_a_type_stores_eight_catalog_defaults): a saveShift
        # player's words 4..7 start at its shift row's defaults; any other player's stay 0.
        saved = self.player(options=('saveShift',))
        plain = self.player(name='lifeplain', options=('lifecycle',))
        self.assertEqual(adapters.catalog_defaults(saved.definition), [0, 8192, 16384, 24575, 16384, 16384, 0, 0])
        self.assertEqual(adapters.catalog_defaults(plain.definition), [0, 8192, 16384, 24575, 0, 0, 0, 0])
        # The default word chooses the row's default choice, as the input's default does.
        choice = lambda word, choices: ((word >> 16) * choices) >> 15
        for k, choices in ((0, 3), (1, 4)):
            self.assertEqual(choice(adapters.catalog_defaults(saved.definition)[4 + k] << 16, choices),
                             choice(adapters.player_shift_row(saved)[1][k], choices))

    def test_the_declarations_are_refused_where_they_do_not_apply(self):
        from tooling.definitions import validate_definition
        from machine_fixtures import fixture
        for k in ('controlUpdates', 'lifecycle', 'saveShift'):
            with self.assertRaisesRegex(Exception, r"player's lifecycle"):
                self.player(name='old' + k[:4].lower(), sdk='1.36', options=(k,))
            for i, value in enumerate((2, -1, True, '1')):
                with self.assertRaisesRegex(Exception, k + ' must be 0 or 1|Numeric resource'):
                    self.player(name='bad%s%d' % (k[:4].lower(), i), values={k: value})
            for m in (fixture('probesynth'), fixture('probekit25')):
                definition = json.loads(json.dumps(m.definition))
                definition['resources'][k] = 1
                with self.assertRaisesRegex(Exception, 'resources'):
                    validate_definition(definition, m.kind)
        # saveShift needs a shift row on a one-page player: words 4..7 are free only there.
        with self.assertRaisesRegex(Exception, 'saveShift needs a shift row'):
            self.player(name='lifenorow', options=('saveShift',), shift=0)
        with self.assertRaisesRegex(Exception, 'saveShift needs a shift row'):
            self.player(name='lifepaged', options=('saveShift',), parameters=6)
        # running() without lifecycle would never be asked: refused, outside comments only.
        with self.assertRaisesRegex(Exception, 'declares resources.lifecycle'):
            self.player(name='liferun', options=('controlUpdates',), source=LIFE_PLAYER)
        with self.assertRaisesRegex(Exception, 'declares resources.lifecycle'):
            self.player(name='liferunzero', values=dict(lifecycle=0), source=LIFE_PLAYER)
        quiet = LIFE_PLAYER.replace(RUNNING_LINE, '// ' + RUNNING_LINE)
        self.player(name='lifecomment', options=('controlUpdates',), source=quiet)

    def test_step_is_refused_where_the_sdk_would_never_call_it(self):
        # From SDK 1.42 the adapter calls void step(State&) in the State's namespace, with
        # lifecycle, and quietly nothing else: any other step at namespace scope is refused.
        from tooling.definitions import PLAYER_TIMED_STEP_SDK
        from tooling.machines import SDK_VERSION
        self.assertEqual(PLAYER_TIMED_STEP_SDK, (1, 42))
        self.assertGreaterEqual(SDK_VERSION, PLAYER_TIMED_STEP_SDK)
        sdk = '%d.%d' % PLAYER_TIMED_STEP_SDK
        own = 'void step(State& s) { ++s.updates; }'

        def with_step(text, inside=True):
            body = LIFE_PLAYER.rstrip()
            assert body.endswith('}')
            return body[:-1] + text + '\n}\n' if inside else body + '\n' + text + '\n'

        for i, (text, inside) in enumerate((('void step(const State& s) { (void)s; }', True),
                                            ('int step(State& s) { return ++s.updates; }', True),
                                            ('void step(State& s, opxy::u32 n) { s.updates += n; }', True),
                                            ('void step(State* s) { ++s->updates; }', True),
                                            ('template<class S> void step(S& s) { ++s.updates; }', True),
                                            ('const opxy::u32 step = 4;', True),
                                            ('namespace { void step(State& s) { ++s.updates; } }', True),
                                            ('namespace other { struct State; void step(State&); }', False),
                                            ('void step(probelife::State& s) { ++s.updates; }', False))):
            with self.subTest(step=text):
                source = with_step(text, inside).replace('probelife::State', 'stepbad%d::State' % i)
                with self.assertRaisesRegex(Exception, r'exactly void step\(State&\) in namespace stepbad%d' % i):
                    self.player(name='stepbad%d' % i, sdk=sdk, options=('lifecycle',), source=source)
        # Without lifecycle the SDK never steps the player: its step is refused too.
        plain = with_step(own).replace(RUNNING_LINE, '')
        with self.assertRaisesRegex(Exception, r'step\(State&\) declares resources.lifecycle'):
            self.player(name='stepnolife', sdk=sdk, options=('controlUpdates',), source=plain)
        with self.assertRaisesRegex(Exception, r'step\(State&\) declares resources.lifecycle'):
            self.player(name='stepzero', sdk=sdk, values=dict(lifecycle=0), source=plain)
        # The one form, written any usual way, a step in a comment, a member function or
        # parameter named step, and calls of it: accepted.
        for i, text in enumerate((own, 'static void step(State&);', 'inline void step(stepok2::State &s) noexcept {}',
                                  own + '\n// int step(State&);\nstruct Lfo { opxy::u32 step; void step_on(); void step2() {} };\n'
                                  'struct Clock { void step(); };\n'
                                  'inline void tick(State& s, opxy::u32 step) { s.updates += step; }\n'
                                  'void twice(State& s) { step(s); step(s); }')):
            with self.subTest(accepted=text):
                self.player(name='stepok%d' % i, sdk=sdk, options=('lifecycle',), source=with_step(text))
        # Before 1.42 step was never the SDK's: a player's own step stays its business.
        self.player(name='stepold', sdk='1.41', options=('controlUpdates',), source=plain)
        self.player(name='stepoldlife', sdk='1.41', options=('lifecycle',),
                    source=with_step('int step(const State& s) { return s.run; }'))

    def test_valid_players_build_as_before(self):
        # A 1.38 lifecycle player, a 1.41 one keeping project state and a 1.42 one with step:
        # each is accepted with the defines it had.
        source = (ROOT / 'tests/fixtures/timed_tap_player.cpp').read_text(encoding='utf-8')
        for version, options, timed, saves in (('1.38', ('controlUpdates', 'lifecycle', 'saveShift'), False, False),
                                               ('1.41', ('lifecycle', 'projectState'), False, True),
                                               ('1.42', ('lifecycle',), True, False),
                                               ('1.42', ('lifecycle', 'projectState'), True, True)):
            with self.subTest(sdk=version, options=options):
                name = 'valid' + version.replace('.', '') + ('saved' if saves else '')
                machine = self.player(name=name, sdk=version, options=options,
                                      source=source if version != '1.38' else LIFE_PLAYER)
                defines = native.own_unit_defines(machine)
                self.assertEqual('-DOPXY_PLAYER_TIMED_STEP=1' in defines, timed)
                self.assertEqual('-DOPXY_PLAYER_PROJECT_STATE=1' in defines, saves)
                self.assertIn('-DOPXY_PLAYER_LIFECYCLE=1', defines)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_timed_short_tap_runs_after_release_until_both_deadlines(self):
        source = (ROOT / 'tests/fixtures/timed_tap_player.cpp').read_text(encoding='utf-8')
        for version, saves in (('1.38', False), ('1.41', True), ('1.42', False), ('1.42', True)):
            options = ('controlUpdates', 'lifecycle', 'saveShift') + (('projectState',) if saves else ())
            machine = self.player(sdk=version, options=options, source=source)
            defines = native.own_unit_defines(machine)
            self.assertEqual('-DOPXY_PLAYER_TIMED_STEP=1' in defines, version == '1.42')
            self.assertEqual('-DOPXY_PLAYER_PROJECT_STATE=1' in defines, saves)
            folder = self.root / (version + ('-saved' if saves else ''))
            folder.mkdir()
            adapters.generate_player_object(folder, replace(machine, display='stock'))
            (folder / 'Stock.hpp').write_text(LIFE_STOCK, encoding='utf-8')
            (folder / 'player.cpp').write_text(source, encoding='utf-8')
            # Not plain 'timed': that is macOS's clock daemon, and endpoint security flags a
            # binary of that name running from a temporary folder as one disguised as Apple's.
            binary = folder / ('timed_tap_test.exe' if os.name == 'nt' else 'timed_tap_test')
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-DTEST_TIMED_TAP',
                       *defines, '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'),
                       *platform_files.FLAGS, str(ROOT / 'tests/fixtures/player_lifecycle.cpp'), '-o', str(binary)]
            built = subprocess.run(command, capture_output=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stderr.decode(errors='replace'))
            subprocess.run([str(binary)], check=True, timeout=30)
            (self.root / 'probelife').rename(folder / 'machine')

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_the_adapter_runs_each_option_and_none_without_them(self):
        life = self.player()
        folder = self.root / 'adapter'
        folder.mkdir()
        adapters.generate_player_object(folder, replace(life, display='stock'))
        (folder / 'player.cpp').write_text(LIFE_PLAYER, encoding='utf-8')
        (folder / 'Stock.hpp').write_text(LIFE_STOCK, encoding='utf-8')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        for name, defines in (('every', native.own_unit_defines(life)), ('none', ()),
                              ('updates', ('-DOPXY_PLAYER_CONTROL_UPDATES=1',)), ('lifecycle', ('-DOPXY_PLAYER_LIFECYCLE=1',)),
                              ('shift', ('-DOPXY_PLAYER_SAVE_SHIFT=2',))):
            with self.subTest(defines=name):
                binary = folder / (name + ('.exe' if os.name == 'nt' else ''))
                subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *defines, '-I' + str(folder),
                                '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                                str(ROOT / 'tests/fixtures/player_lifecycle.cpp'), '-o', str(binary)],
                               check=True, capture_output=True, timeout=120, **flags)
                result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
                self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_a_player_without_the_options_preprocesses_without_their_code(self):
        # A player declaring none: its adapter, preprocessed, has none of their code, and its
        # +0x0c and +0x2c are its own routing mode and stock's record query.
        from off_path_code import player_folder
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        folder = self.root / 'plain'
        folder.mkdir()
        source = adapters.generate_player_object(folder, replace(plain, display='stock'))
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        result = subprocess.run([HOST_CXX, PORTABLE_STD, '-E', '-P', '-I' + plain.source(), '-I' + str(ROOT / 'sdk/include'),
                                 *platform_files.FLAGS, str(source)], capture_output=True, timeout=120, **flags)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        text = result.stdout.decode(errors='replace')
        for absent in ('saved_shift_controls', 'keeps_running', 'note_read', 'u32 active(', 'player_keep_state(object',
                       'sdk_life_routing)', 'OPXY_PLAYER'):
            self.assertNotIn(absent, text)
        table = re.sub(r'\s+', ' ', text[text.index('_player_vtable[16] = {'):])
        self.assertIn('reinterpret_cast<const void*>(&type), reinterpret_cast<const void*>(&routing_mode),', table)
        self.assertIn('reinterpret_cast<const void*>(&all_off), opxy::platform::kMaestroActive.pointer(),', table)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_the_service_keeps_states_and_saves_the_shift_row(self):
        folder = self.root / 'service'
        folder.mkdir()
        (folder / 'lifecycle_under_test.cpp').write_bytes((PLATFORM / 'player/lifecycle/PlayerLifecycle.cpp').read_bytes())
        (folder / 'Stock.hpp').write_text(SERVICE_STOCK, encoding='utf-8')
        (folder / 'MachineRecord.hpp').write_text('#pragma once\nvoid sdk_machine_tables();\n', encoding='utf-8')
        binary = folder / ('service.exe' if os.name == 'nt' else 'service')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(folder),
                        '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                        str(ROOT / 'tests/fixtures/player_lifecycle_service.cpp'), '-o', str(binary)],
                       check=True, capture_output=True, timeout=120, **flags)
        result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_timed_player_links_with_lifecycle_for_blackfin(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        linker = compiler.with_name('bfin-elf-ld' + compiler.suffix)
        source = (ROOT / 'tests/fixtures/timed_tap_player.cpp').read_text(encoding='utf-8')
        player = self.player(sdk='1.42', source=source)
        folder = self.root / 'native-tap'
        folder.mkdir()
        unit = native.adapter_source(folder, replace(player, display='stock'), 'player_object', False, ())
        adapter, service = folder / 'adapter.o', folder / 'service.o'
        native.compile_cxx(compiler, assembler, unit, adapter, native.includes(player), native.own_unit_defines(player))
        native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/lifecycle/PlayerLifecycle.cpp', service, native.includes())
        for obj in (adapter, service):
            obj.write_bytes(native.normalize_object(obj.read_bytes()))
        result = subprocess.run([str(linker), '-r', str(adapter), str(service), '-o', str(folder / 'tap.o')],
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_declaring_adapter_and_the_service_compile_for_the_device(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        life = self.player()
        folder = self.root / 'device'
        folder.mkdir()
        source = native.adapter_source(folder, replace(life, display='stock'), 'player_object', False, ())
        native.compile_cxx(compiler, assembler, source, folder / 'adapter.o', native.includes(life), native.own_unit_defines(life))
        native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/lifecycle/PlayerLifecycle.cpp', folder / 'service.o',
                           native.includes())
        for name in ('adapter.o', 'service.o'):
            self.assertGreater((folder / name).stat().st_size, 0)


SAVED_PLAYER = LIFE_PLAYER.replace('bool running(const State& s) { return s.run != 0; }', r"""bool running(const State& s) { return s.run != 0; }
// projectState: its keep word, as four bytes.
opxy::u32 save(const State& s, opxy::u8* out, opxy::u32 capacity) {
    if (capacity < 4) return 4;
    for (opxy::u32 i = 0; i < 4; ++i) out[i] = static_cast<opxy::u8>(s.keep >> (8 * i));
    return 4;
}
bool load(State& s, const opxy::u8* in, opxy::u32 size) {
    if (size != 4) return false;
    s.keep = in[0] | in[1] << 8 | in[2] << 16 | static_cast<opxy::u32>(in[3]) << 24;
    return true;
}""")


class PlayerProjectStateDeclaration(unittest.TestCase):
    """A note player's project state (SDK 1.41): resources.projectState, with lifecycle. A
    declaring player's Player names its save and load and its build links the player_project
    service, which startup.cpp's sdk_project_players_* calls reach; every other player's source
    and every build without one stay as they were."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, name='probesaved', sdk='1.41', values=None, source=SAVED_PLAYER, shift=2):
        return PlayerLifecycle.player(self, name=name, sdk=sdk, values=values or dict(lifecycle=1, projectState=1),
                                      source=source, shift=shift)

    def test_the_declaration_needs_lifecycle_and_sdk_1_41(self):
        from tooling.definitions import PLAYER_PROJECT_STATE_SDK
        from tooling.machines import SDK_VERSION
        self.assertEqual(PLAYER_PROJECT_STATE_SDK, (1, 41))
        self.assertGreaterEqual(SDK_VERSION, PLAYER_PROJECT_STATE_SDK)
        self.assertTrue(adapters.player_project_state(self.player()))
        self.assertFalse(adapters.player_project_state(self.player(name='savedzero', values=dict(lifecycle=1, projectState=0))))
        with self.assertRaisesRegex(Exception, 'projectState needs lifecycle'):
            self.player(name='savednolife', values=dict(projectState=1))
        with self.assertRaisesRegex(Exception, "project state"):
            self.player(name='savedold', sdk='1.39')
        for i, value in enumerate((2, -1)):
            with self.assertRaisesRegex(Exception, 'projectState must be 0 or 1'):
                self.player(name='savedbad%d' % i, values=dict(lifecycle=1, projectState=value))

    def test_only_a_declaring_player_links_the_service_and_names_its_calls(self):
        from tooling import startup
        saved = self.player()
        life = self.player(name='savedlife', values=dict(lifecycle=1), source=LIFE_PLAYER)
        profile = config()
        self.assertEqual(profile['services']['player_project'], ['projectState'])
        services = native.active_services(profile, native.service_users([saved]))
        self.assertIn('player_project', services)
        self.assertIn('player_lifecycle', services)
        self.assertNotIn('player_project', native.active_services(profile, native.service_users([life])))
        self.assertIn('sdk/player_project.o', [n for n, _m, _s in native.plan([saved, life], profile)])
        self.assertEqual([n for n, _m, _s in native.plan([life], profile) if 'player_project' in n], [])
        # The declaring player's Player ends with its calls; any other player's source is as before.
        (self.root / 'mine').mkdir()
        (self.root / 'other').mkdir()
        mine = adapters.generate_player_object(self.root / 'mine', replace(saved, display='stock')).read_text(encoding='utf-8')
        self.assertIn('static const opxy::platform::PlayerSaved player_saved = {"probesaved", &saved_save, &saved_load};', mine)
        self.assertIn(', false, 0, &player_shift, &player_saved};', mine)
        # Without a shift row or Shift buttons, the members before it are written out.
        bare = self.player(name='savedbare', shift=0)
        (self.root / 'bare').mkdir()
        bare_source = adapters.generate_player_object(self.root / 'bare', replace(bare, display='stock')).read_text(encoding='utf-8')
        self.assertIn(', false, false, 0, nullptr, &player_saved};', bare_source)
        other = adapters.generate_player_object(self.root / 'other', replace(life, display='stock')).read_text(encoding='utf-8')
        self.assertNotIn('player_saved', other)
        self.assertIn(', false, false, 0, &player_shift};', other)
        # startup.cpp calls the service in every build; a selection without it links kit_absent there.
        plain = startup.render()
        for _result, name, _types, _empty in startup.PLAYER_CALLS:
            self.assertIn('sdk_player_project_' + name + '(', plain)
            self.assertIn('sdk_project_players_' + name + '(', plain)
        for services in ({'player_project'}, set()):
            fallbacks = native.service_fallbacks(services)
            self.assertEqual(fallbacks['player_project'], dict.fromkeys(
                ('sdk_player_project_' + c[1] for c in startup.PLAYER_CALLS), 'kit_absent'))

    def shared_units(self, machines, tag=''):
        """How every shared SDK unit of a build of `machines` is made (source, a generated one's
        text, include paths and flags), and its fallbacks, as test_site_bundle SiteFeatureTests plans them."""
        profile = config()
        services = native.active_services(profile, native.service_users(machines))
        defines, headers = native.sdk_unit_defines(profile, machines), native.shared_headers(machines)
        folder = self.root / ('plan%d%s' % (len(machines), tag))
        folder.mkdir()
        source = native.sdk_unit_source(machines, defines, headers, services, '0.0.1')
        units = {}
        for _name, m, step in native.plan(machines, profile):
            if m is None:
                made = source(folder, step)
                path = Path(made[1]).resolve()
                generated = path.is_relative_to(folder.resolve())
                units[step] = ((made[0], path.name if generated else made[1], *made[2:]),
                               path.read_text(encoding='utf-8') if generated else None)
        return units, native.service_fallbacks(services, native.master_shared(machines))

    def test_shared_units_are_the_same_with_or_without_a_declaring_player(self):
        # A sealed bundle may add SDK objects, never change one: every shared unit (startup's
        # included) is made the same way whether or not a machine declares projectState; the
        # declaring collection adds only the service's own unit.
        life = self.player(name='savedlife', values=dict(lifecycle=1), source=LIFE_PLAYER)
        saved = self.player()
        without, without_fallbacks = self.shared_units([life])
        with_, with_fallbacks = self.shared_units([life, saved])
        self.assertEqual(set(with_) - set(without), {'player_project'})
        for step, made in without.items():
            self.assertEqual(with_[step], made, step)
        self.assertEqual(with_fallbacks, without_fallbacks)
        self.assertIn('sdk_player_project_size()', without['startup'][1])

    def test_more_room_is_declared_with_project_state_on_sdk_1_44(self):
        # resources.projectStateBytes (SDK 1.44): 1 to 4096, with projectState.
        from tooling.definitions import PROJECT_STATE_DEFAULT, PROJECT_STATE_MOST
        self.assertEqual((PROJECT_STATE_DEFAULT, PROJECT_STATE_MOST), (1024, 4096))
        roomy = self.player(name='roomy', sdk='1.44', values=dict(lifecycle=1, projectState=1, projectStateBytes=2048))
        self.assertEqual(adapters.player_project_bytes(roomy), 2048)
        self.assertEqual(adapters.player_project_bytes(self.player()), 1024)
        life = self.player(name='roomlife', values=dict(lifecycle=1), source=LIFE_PLAYER)
        self.assertEqual(adapters.player_project_bytes(life), 0)
        with self.assertRaisesRegex(Exception, 'project state room'):
            self.player(name='roomold', sdk='1.43', values=dict(lifecycle=1, projectState=1, projectStateBytes=2000))
        with self.assertRaisesRegex(Exception, 'projectStateBytes needs projectState'):
            self.player(name='roomnone', sdk='1.44', values=dict(lifecycle=1, projectStateBytes=2000))
        small = self.player(name='roomsmall', sdk='1.44', values=dict(lifecycle=1, projectState=1, projectStateBytes=3))
        self.assertEqual(adapters.player_project_bytes(small), 3)
        roomiest = self.player(name='roomiest', sdk='1.44', values=dict(lifecycle=1, projectState=1, projectStateBytes=4096))
        self.assertEqual(adapters.player_project_bytes(roomiest), 4096)
        for i, value in enumerate((4097, 0, -1)):
            with self.assertRaisesRegex(Exception, 'projectStateBytes must be 1 to 4096'):
                self.player(name='roombad%d' % i, sdk='1.44',
                            values=dict(lifecycle=1, projectState=1, projectStateBytes=value))

    def test_more_room_changes_only_the_project_unit(self):
        # Every shared unit, the adapters' sources and the fallbacks are as a build whose player keeps
        # the default makes them; only player_project gains the sizes, and a build declaring 1024
        # explicitly makes that unit as without the option too.
        from tooling.native import project_state_sizes
        life = self.player(name='savedlife', values=dict(lifecycle=1), source=LIFE_PLAYER)
        saved = self.player()
        resources = dict(saved.definition['resources'])
        roomy = replace(saved, definition={**saved.definition, 'resources': {**resources, 'projectStateBytes': 1800}})
        same = replace(saved, definition={**saved.definition, 'resources': {**resources, 'projectStateBytes': 1024}})
        self.assertEqual(project_state_sizes([life, saved]), ())
        self.assertEqual(project_state_sizes([life, same]), ())
        self.assertEqual(project_state_sizes([life, roomy]), ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(probesaved,1800)',))
        without, without_fallbacks = self.shared_units([life, saved])
        explicit, _fallbacks = self.shared_units([life, same], 'same')
        with_, with_fallbacks = self.shared_units([life, roomy], 'roomy')
        self.assertEqual(explicit, without)
        self.assertEqual(set(with_), set(without))
        for step, made in without.items():
            if step != 'player_project':
                self.assertEqual(with_[step], made, step)
        (kind, source, paths, defines), text = with_['player_project']
        self.assertEqual((kind, source, paths, text), without['player_project'][0][:3] + (without['player_project'][1],))
        self.assertEqual(tuple(defines), tuple(without['player_project'][0][3]) + project_state_sizes([roomy]))
        self.assertEqual(with_fallbacks, without_fallbacks)
        for folder, m in (('plain', saved), ('roomy', roomy)):
            (self.root / folder).mkdir()
        # The adapters differ only in the calls' table: the larger room's buffers (PlayerSavedMore).
        plain = adapters.generate_player_object(self.root / 'plain', replace(saved, display='stock')).read_text(encoding='utf-8')
        sized = adapters.generate_player_object(self.root / 'roomy', replace(roomy, display='stock')).read_text(encoding='utf-8')
        self.assertEqual(changed_lines(plain, sized), [
            'static const opxy::platform::PlayerSavedMore player_saved = {{"probesaved", &saved_save, &saved_load}, project_room, nullptr};'])
        self.assertIn('&player_saved.saved}', sized)
        # A room above the default: its own units hold the service's buffers for it (OPXY_PLAYER_PROJECT_ROOM).
        self.assertEqual(native.own_unit_defines(roomy), native.own_unit_defines(saved) + ('-DOPXY_PLAYER_PROJECT_ROOM=1800',))
        self.assertEqual(native.own_unit_defines(same), native.own_unit_defines(saved))
        self.assertEqual(native.controls_defines(roomy), native.controls_defines(saved))
        # Two such players: the buffers take the larger room, each player its own.
        other = replace(saved, id='bigger', definition={**saved.definition, 'id': 'bigger',
                                                        'resources': {**resources, 'projectStateBytes': 2048}})
        self.assertEqual(project_state_sizes([roomy, other]), (
            '-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(bigger,2048)OPXY_PROJECT_BIG(probesaved,1800)',))

    def test_a_collection_whose_kept_copies_could_not_all_be_staged_is_refused(self):
        # A project load stages a track's kept copies in KEPT_POOL_BYTES (5024) of its slot, each taking 44
        # bytes and its bytes rounded to 4; one that does not fit would be lost. Every projectState player
        # at a room up to the default counts at its room; one with more stages its own in its own memory.
        from tooling.definitions import KEPT_POOL_BYTES, KEPT_RECORD_BYTES
        from tooling.machines import check_kept_room, collection, kept_room
        self.assertEqual((KEPT_POOL_BYTES, KEPT_RECORD_BYTES), (5024, 44))
        def roomed(name, room):
            values = dict(lifecycle=1, projectState=1, **({'projectStateBytes': room} if room != 1024 else {}))
            return self.player(name=name, sdk='1.44', values=values)
        # Four at the default and two declaring 3 and 4 bytes: 4368 bytes, which fit.
        fits = [roomed('keptone', 1024), roomed('kepttwo', 1024), roomed('keptsix', 1024), roomed('keptsev', 1024),
                roomed('keptthree', 3), roomed('keptfour', 4)]
        check_kept_room(fits)
        self.assertEqual(kept_room(fits), 4 * 1068 + 2 * 48)
        self.assertEqual([m.id for m in collection([{'path': str(self.root / m.id)} for m in fits])], [m.id for m in fits])
        # A big room beside them takes none of it: its copies wait in its own buffers.
        big = roomed('keptbig', 4096)
        check_kept_room(fits + [big])
        self.assertEqual(kept_room(fits + [big]), kept_room(fits))
        # A fifth at the default: 5436 bytes, more than a track has.
        over = fits + [roomed('keptmore', 1024)]
        with self.assertRaisesRegex(Exception, r'keep more with a project than a track can stage on load: '
                                               r'.*keptone 1024 bytes, .* need 5436 bytes of the 5024'):
            check_kept_room(over)
        with self.assertRaisesRegex(Exception, 'need 5436 bytes of the 5024'):
            collection([{'path': str(self.root / m.id)} for m in over])
        # Players without projectState, and other kinds, take none of it.
        check_kept_room(fits + [self.player(name='keptlife', values=dict(lifecycle=1), source=LIFE_PLAYER)])
        # Rooms below the default: each player its own room, the buffers as without the option.
        self.assertEqual(native.project_state_sizes(fits[4:]), (
            '-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_SIZE(keptfour,4)OPXY_PROJECT_SIZE(keptthree,3)',))

    def test_a_whole_extra_state_player_compiles_for_the_device(self):
        # Every unit of a player declaring a big room and extra state, at the device's flags
        # (sdk.py compile): its adapter and the units the SDK compiles for it (its catalog record
        # among them), which see the state_extra declaration but not the adapter's definition; in a
        # profiling build (per-voice timing, the control sweep and the mixed workload's units) and in
        # one without. The build's memory report (the site's and the builder's per-machine figure)
        # counts the buffers and banks as its own.
        import sys
        compiler = blackfin_compiler()
        if not compiler:
            self.skipTest('No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
        def build(name, values, profiling=('--profiling', 'on', '--sweep', 'on', '--mix', 'on')):
            # A drawing player, as a whole build has one (its page and display among its units).
            source = SAVED_PLAYER.replace('bool release(', 'void display(const State&, const opxy::player::Controls&, '
                                          'opxy::player::Display&) {}\nbool release(')
            folder = self.root / name
            if not folder.exists():
                self.player(name=name, sdk='1.44', values=values, source=source)
            (folder / 'panel.svg.fragment').write_text(
                f'<g id="{name}_panel">' + ''.join(
                    f'<circle id="{name}_dot_{i}" transform="matrix(1 0 0 1 20 80)" r="4" fill="#000000" '
                    'stroke="#000000" stroke-width="1"/>' for i in range(24)) +
                f'<text id="{name}_text" transform="matrix(1 0 0 1 240 215)" fill="#FFFFFF" '
                'font-family="UniversNextPro-Light" font-size="22">probe</text></g>', encoding='utf-8')
            out = self.root / (name + '-' + profiling[1] + '-module')
            result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--machine', str(folder),
                                     '--toolchain', str(compiler.parent), '--compiler', str(compiler.parent.parent),
                                     *profiling, '--out', str(out)], capture_output=True, text=True, timeout=900)
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            return json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))['memory']
        plain = build('wholeplain', dict(lifecycle=1, projectState=1))
        big = build('wholebig', dict(lifecycle=1, projectState=1, projectStateBytes=3728, stateExtraBytes=1696))
        room = 10 * 3728 + 8 * (44 + 3728)
        self.assertEqual(big['wholebig']['state_bytes'] - plain['wholeplain']['state_bytes'], room + 9 * 1696)
        self.assertLess(abs(big['sdk']['state_bytes'] - plain['sdk']['state_bytes']), 256)
        # Without profiling too, the player's figure the same.
        quiet = build('wholebig', None, ('--profiling', 'off'))
        self.assertEqual(quiet['wholebig'], big['wholebig'])

    def test_a_collection_whose_players_could_outgrow_their_part_is_refused(self):
        # A save writes every track's bytes and every kept copy, in the companion or all in its
        # players' part (256 KiB); a collection that could need more is refused, never cut short.
        from tooling.definitions import PLAYERS_PART_LIMIT
        from tooling.machines import check_players_part, players_part_bytes
        self.assertEqual(PLAYERS_PART_LIMIT, 256 * 1024)
        def roomed(name, room):
            values = dict(lifecycle=1, projectState=1, **({'projectStateBytes': room} if room != 1024 else {}))
            return self.player(name=name, sdk='1.44', values=values)
        # One player at 3728, two at 1024 and two at 64 (the shape of a real five-player collection).
        five = [roomed('partbig', 3728), roomed('partone', 1024), roomed('parttwo', 1024),
                roomed('partsmall', 64), roomed('partless', 64)]
        check_players_part(five)
        self.assertEqual(players_part_bytes(five), 512 + 8 * (96 + 4972 + (192 + 4972) + 2 * (192 + 1368) + 2 * (192 + 88)))
        # Six players at 4096: each track could keep all six, more than the part takes.
        six = [roomed('partmax%d' % i, 4096) for i in range(6)]
        with self.assertRaisesRegex(Exception, 'could keep more with a project than its companion holds: .* need up to'):
            check_players_part(six)
        self.assertEqual(players_part_bytes([self.player(name='partlife', values=dict(lifecycle=1), source=LIFE_PLAYER)]), 0)

    def test_extra_state_is_refused_with_global_state(self):
        # save_global runs on a State outside any track, where state_extra would give another
        # State's bytes: the two are not declared together.
        with self.assertRaisesRegex(Exception, 'stateExtraBytes cannot be declared with globalState'):
            self.player(name='extraglobal', sdk='1.44',
                        values=dict(lifecycle=1, projectState=1, globalState=1, stateExtraBytes=16))
        self.player(name='extraalone', sdk='1.44', values=dict(lifecycle=1, projectState=1, stateExtraBytes=16))

    def test_step_locks_always_fit_in_the_companion(self):
        # With the step-lock service, the companion keeps all of open-xy.locks (24 KiB of pool in
        # base64) beside its machines; a collection whose machines would leave less is refused.
        saved = self.player()
        # With open-xy.parts beside them (tests/test_projects.py PlayerProjectWorstCase saves at 237).
        native.check_companion_room([saved] * 237, {'drum_locks'})
        with self.assertRaisesRegex(Exception, '238 machines leave a project companion less room than its step locks'):
            native.check_companion_room([saved] * 238, {'drum_locks'})
        native.check_companion_room([saved] * 219, {'drum_locks', 'multi_lfo'})
        with self.assertRaisesRegex(Exception, '220 machines leave a project companion less room'):
            native.check_companion_room([saved] * 220, {'drum_locks', 'multi_lfo'})
        native.check_companion_room([saved] * 256, set())  # no step locks to keep

    def test_a_big_rooms_memory_is_its_own_machines(self):
        # The site and the builder count each machine's memory by the objects it owns
        # (native.memory_by_owner, builder core.mjs). A room above the default puts the project
        # service's buffers for that player in its own adapter object, and extra state its banks,
        # so its machine's figure holds them; the shared service keeps the default's buffers.
        from tooling.native import object_memory
        compiler = blackfin_compiler()
        if not compiler:
            self.skipTest('No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        def state(folder, m):  # the zero-initialized bytes of m's adapter and of the build's service
            folder.mkdir()
            source = native.adapter_source(folder, replace(m, display='stock'), 'player_object', False, ())
            native.compile_cxx(compiler, assembler, source, folder / 'adapter.o', native.includes(m), native.own_unit_defines(m))
            native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/lifecycle/PlayerProject.cpp', folder / 'service.o',
                               native.includes(), native.project_state_sizes([m]))
            return tuple(object_memory((folder / name).read_bytes())[1] for name in ('adapter.o', 'service.o'))
        def adapter_and_service_state(_test, _compiler, folder, m, _machines):
            return state(folder, m)
        saved = self.player()
        resources = dict(saved.definition['resources'])
        big = replace(saved, definition={**saved.definition, 'resources': {**resources, 'projectStateBytes': 3728, 'stateExtraBytes': 1696}})
        folder = self.root / 'owned'
        folder.mkdir()
        plain_adapter, plain_service = adapter_and_service_state(self, compiler, folder / 'plain', saved, [saved])
        big_adapter, big_service = adapter_and_service_state(self, compiler, folder / 'big', big, [big])
        room = 10 * 3728 + 8 * (44 + 3728)
        self.assertEqual(big_adapter - plain_adapter, room + 9 * 1696)
        # The service of the sized build keeps the default's buffers, give or take its tables.
        self.assertLess(abs(big_service - plain_service), 256)

    def test_extra_state_is_declared_with_project_state_on_sdk_1_44(self):
        # resources.stateExtraBytes (SDK 1.44): 1 to 4096, with projectState.
        from tooling.definitions import STATE_EXTRA_MOST
        self.assertEqual(STATE_EXTRA_MOST, 4096)
        extra = self.player(name='extra', sdk='1.44', values=dict(lifecycle=1, projectState=1, stateExtraBytes=1700))
        self.assertEqual(adapters.player_state_extra(extra), 1700)
        self.assertEqual(adapters.player_state_extra(self.player()), 0)
        with self.assertRaisesRegex(Exception, 'extra state'):
            self.player(name='extraold', sdk='1.43', values=dict(lifecycle=1, projectState=1, stateExtraBytes=16))
        with self.assertRaisesRegex(Exception, 'stateExtraBytes needs projectState'):
            self.player(name='extranone', sdk='1.44', values=dict(lifecycle=1, stateExtraBytes=16))
        for i, value in enumerate((4097, 0, -1)):
            with self.assertRaisesRegex(Exception, 'stateExtraBytes must be 1 to 4096'):
                self.player(name='extrabad%d' % i, sdk='1.44', values=dict(lifecycle=1, projectState=1, stateExtraBytes=value))

    def test_extra_state_changes_only_its_player_and_the_project_unit(self):
        # The declaring player's units (its own, its preview, its page check) compile with
        # OPXY_PLAYER_STATE_EXTRA; its adapter's text holds the banks under that define alone. Every
        # other player compiles as before, and every shared unit but player_project is as without it.
        saved = self.player()
        resources = dict(saved.definition['resources'])
        extra = replace(saved, definition={**saved.definition, 'resources': {**resources, 'stateExtraBytes': 1700}})
        self.assertEqual(native.controls_defines(extra), native.controls_defines(saved) + ('-DOPXY_PLAYER_STATE_EXTRA=1700',))
        self.assertEqual(native.own_unit_defines(extra), native.controls_defines(extra) + native.own_unit_defines(saved)[len(native.controls_defines(saved)):])
        self.assertNotIn('STATE_EXTRA', ' '.join(native.own_unit_defines(saved)))
        for folder in ('plain', 'extra'):
            (self.root / folder).mkdir()
        plain = adapters.generate_player_object(self.root / 'plain', replace(saved, display='stock')).read_text(encoding='utf-8')
        sized = adapters.generate_player_object(self.root / 'extra', replace(extra, display='stock')).read_text(encoding='utf-8')
        self.assertEqual(changed_lines(plain, sized), [
            'static const opxy::platform::PlayerSavedMore player_saved = {{"probesaved", &saved_save, &saved_load}, nullptr, &state_extra_bank};'])
        self.assertIn('#if OPXY_PLAYER_STATE_EXTRA', plain)
        self.assertEqual(native.project_state_sizes([extra]), (
            '-DOPXY_PLAYER_PROJECT_SIZES=', '-DOPXY_PLAYER_PROJECT_EXTRAS=OPXY_PROJECT_EXTRA(probesaved,1700)'))
        life = self.player(name='extralife', values=dict(lifecycle=1), source=LIFE_PLAYER)
        without, without_fallbacks = self.shared_units([life, saved])
        with_, with_fallbacks = self.shared_units([life, extra], 'extra')
        self.assertEqual(set(with_), set(without))
        for step, made in without.items():
            if step != 'player_project':
                self.assertEqual(with_[step], made, step)
        self.assertEqual(tuple(with_['player_project'][0][3]), tuple(without['player_project'][0][3]) + native.project_state_sizes([extra]))
        self.assertEqual(with_fallbacks, without_fallbacks)

    def test_a_players_host_code_gets_extra_bytes_of_its_own_per_state(self):
        # On a host (a player's tests, its page preview) each State address has its own extra bytes,
        # zeroed at first use, and state_extra_copy gives a copy the original's.
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        probe = self.root / 'extra_host.cpp'
        probe.write_text(r"""#include <opxy/player.hpp>
#include <cstdio>
using namespace opxy;
int main() {
    static u32 a[4], b[4];
    u8* x = player::state_extra(a);
    for (unsigned i = 0; i < player::state_extra_bytes; ++i) if (x[i]) return 1;
    x[0] = 7; x[99] = 9;
    if (player::state_extra(a) != x || player::state_extra(b) == x || player::state_extra(b)[0]) return 2;
    player::state_extra_copy(b, a);
    if (player::state_extra(b)[0] != 7 || player::state_extra(b)[99] != 9) return 3;
    std::puts("ok");
    return 0;
}
""", encoding='utf-8')
        binary = self.root / ('extra_host' + ('.exe' if os.name == 'nt' else ''))
        result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-DOPXY_PLAYER_STATE_EXTRA=100',
                                 '-I' + str(ROOT / 'sdk/include'), str(probe), '-o', str(binary)], capture_output=True, text=True, timeout=300)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(subprocess.run([str(binary)], capture_output=True, text=True, timeout=60).stdout.strip(), 'ok')

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_declaring_adapter_and_the_service_compile_for_the_device(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        saved = self.player()
        folder = self.root / 'device'
        folder.mkdir()
        source = native.adapter_source(folder, replace(saved, display='stock'), 'player_object', False, ())
        native.compile_cxx(compiler, assembler, source, folder / 'adapter.o', native.includes(saved), native.own_unit_defines(saved))
        for unit in ('player_project', 'player_lifecycle', 'project_companion'):
            native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/' + platform_files.relative(unit + '.cpp'), folder / (unit + '.o'),
                               native.includes())
        # With a player declaring more room (projectStateBytes, SDK 1.44).
        resources = dict(saved.definition['resources'], projectStateBytes=2048)
        roomy = replace(saved, definition={**saved.definition, 'resources': resources})
        native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/lifecycle/PlayerProject.cpp', folder / 'player_room.o',
                           native.includes(), native.project_state_sizes([roomy]))
        # With a player declaring extra state (stateExtraBytes) and a big room: its adapter (the banks,
        # the buffers and state_extra) and the service listing it.
        resources = dict(saved.definition['resources'], projectStateBytes=4096, stateExtraBytes=1700)
        extra = replace(saved, definition={**saved.definition, 'resources': resources})
        (folder / 'extra').mkdir()
        source = native.adapter_source(folder / 'extra', replace(extra, display='stock'), 'player_object', False, ())
        native.compile_cxx(compiler, assembler, source, folder / 'adapter_extra.o', native.includes(extra), native.own_unit_defines(extra))
        # Any other of its units (a record or display file) sees the declaration but not the
        # adapter's definition, under -Werror.
        (folder / 'extra' / 'other.cpp').write_text('#include "opxy/player.hpp"\nint other_unit() { return 1; }\n', encoding='utf-8')
        native.compile_cxx(compiler, assembler, folder / 'extra' / 'other.cpp', folder / 'other_extra.o', native.includes(extra),
                           native.own_unit_defines(extra))
        native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/lifecycle/PlayerProject.cpp', folder / 'player_extra.o',
                           native.includes(), native.project_state_sizes([extra]))
        for name in ('adapter.o', 'player_project.o', 'player_room.o', 'player_lifecycle.o', 'project_companion.o',
                     'adapter_extra.o', 'player_extra.o'):
            self.assertGreater((folder / name).stat().st_size, 0)


LOOP_PLAYER = LIFE_PLAYER.replace('bool running(const State& s) { return s.run != 0; }', r"""bool running(const State& s) { return s.run != 0; }
// patternLoop: counts the passes it was told of, and the transport starts in run.
void loop(State& s, bool start) { ++s.updates; s.run += start; }""")


class PlayerLoopDeclaration(unittest.TestCase):
    """A note player's pattern loop (SDK 1.44): resources.patternLoop, with lifecycle. A declaring
    player's Player names its loop call and its build links the player_loops service, which shares
    the sequencer's step pass hook with the step-lock handles."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, name='probeloop', sdk='1.44', values=None, source=LOOP_PLAYER, shift=2):
        return PlayerLifecycle.player(self, name=name, sdk=sdk, values=values or dict(lifecycle=1, patternLoop=1),
                                      source=source, shift=shift)

    def test_the_declaration_needs_lifecycle_and_sdk_1_44(self):
        from tooling.definitions import PLAYER_LOOP_SDK
        from tooling.machines import SDK_VERSION
        self.assertEqual(PLAYER_LOOP_SDK, (1, 44))
        self.assertGreaterEqual(SDK_VERSION, PLAYER_LOOP_SDK)
        self.assertTrue(adapters.player_pattern_loop(self.player()))
        self.assertFalse(adapters.player_pattern_loop(self.player(name='loopzero', values=dict(lifecycle=1, patternLoop=0))))
        with self.assertRaisesRegex(Exception, 'patternLoop needs lifecycle'):
            self.player(name='loopnolife', values=dict(patternLoop=1))
        with self.assertRaisesRegex(Exception, 'pattern loop'):
            self.player(name='loopold', sdk='1.43')
        with self.assertRaisesRegex(Exception, 'patternLoop must be 0 or 1'):
            self.player(name='loopbad', values=dict(lifecycle=1, patternLoop=2))

    def test_only_a_declaring_player_links_the_service_and_the_shared_hook_enters_the_right_handler(self):
        from tooling import firmware
        looping = self.player()
        life = self.player(name='looplife', values=dict(lifecycle=1), source=LIFE_PLAYER)
        profile = config()
        self.assertEqual(profile['services']['player_loops'], ['patternLoop'])
        services = native.active_services(profile, native.service_users([looping]))
        self.assertIn('player_loops', services)
        self.assertNotIn('player_loops', native.active_services(profile, native.service_users([life])))
        self.assertIn('sdk/player_loops.o', [n for n, _m, _s in native.plan([looping, life], profile)])
        self.assertEqual([n for n, _m, _s in native.plan([life], profile) if 'player_loops' in n], [])
        site, = [p for p in profile['patches'] if p.get('address') == '0x8d5939aa']
        self.assertEqual(firmware.hook_symbol(site, services), 'sdk_loop_step')
        self.assertEqual(firmware.hook_symbol(site, services | {'drum_locks'}), 'sdk_lock_step')
        # With the step-lock handles and no looping player, their hook's call into the loops does nothing.
        self.assertEqual(native.service_fallbacks({'drum_locks'})['player_loops'], {'sdk_player_loop_note': 'kit_absent'})
        (self.root / 'mine').mkdir()
        (self.root / 'other').mkdir()
        mine = adapters.generate_player_object(self.root / 'mine', replace(looping, display='stock')).read_text(encoding='utf-8')
        self.assertIn(', false, 0, &player_shift, nullptr, &loop_player};', mine)
        other = adapters.generate_player_object(self.root / 'other', replace(life, display='stock')).read_text(encoding='utf-8')
        self.assertNotIn('loop_player}', other)
        self.assertIn('-DOPXY_PLAYER_LOOP=1', native.own_unit_defines(looping))
        self.assertNotIn('-DOPXY_PLAYER_LOOP=1', native.own_unit_defines(life))

    def test_passes_and_transport_starts_reach_the_player_before_their_first_note(self):
        from test_projects import host_writer
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        binary = host_writer(self.root, 'player_loops.cpp')
        out = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
        self.assertEqual(out.returncode, 0, out.stderr)
        self.assertEqual(out.stdout.split(), [
            '0:0:0', 'start:0',           # the first note since boot: a start
            '0:0:0', '0:960:48',          # the chord's second note and the next step: nothing
            '0:0:96', 'loop:0', '0:0:96', '0:960:144',
            '0:0:192', 'loop:0', '0:0:192', '0:960:240',
            '0:960:48', 'start:0',        # the song position went back: a transport start
            '2:480:24', 'start:2', '2:480:120', 'loop:2',  # one note a pass at the same place
            '3:0:500', 'start:3', '3:960:500', '3:0:500', 'loop:3',  # an earlier step: a pass
            '1:0:0', '1:0:96',            # a player without loop()
            '9:0:0',
            'passes:18'])

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_declaring_adapter_and_the_service_compile_for_the_device(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        looping = self.player()
        folder = self.root / 'device'
        folder.mkdir()
        source = native.adapter_source(folder, replace(looping, display='stock'), 'player_object', False, ())
        native.compile_cxx(compiler, assembler, source, folder / 'adapter.o', native.includes(looping), native.own_unit_defines(looping))
        for unit in ('player_loops', 'lock_handles'):
            native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/' + platform_files.relative(unit + '.cpp'), folder / (unit + '.o'),
                               native.includes())
        for name in ('adapter.o', 'player_loops.o', 'lock_handles.o'):
            self.assertGreater((folder / name).stat().st_size, 0)


GLOBAL_PLAYER = SAVED_PLAYER.replace('// projectState: its keep word, as four bytes.', r"""// globalState: its run word, as four bytes.
opxy::u32 save_global(const State& s, opxy::u8* out, opxy::u32 capacity) {
    if (capacity < 4) return 4;
    for (opxy::u32 i = 0; i < 4; ++i) out[i] = static_cast<opxy::u8>(s.run >> (8 * i));
    return 4;
}
void load_global(State& s, const opxy::u8* in, opxy::u32 size) {
    s.run = size == 4 ? in[0] | in[1] << 8 | in[2] << 16 | static_cast<opxy::u32>(in[3]) << 24 : 0;
}
// projectState: its keep word, as four bytes.""")


class PlayerRunAfterReset(unittest.TestCase):
    """A running player that keeps stepping after stock's reset or all-notes-off (SDK 1.44,
    resources.runAfterReset, with lifecycle and running())."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, name='proberun', sdk='1.44', values=None, source=LIFE_PLAYER):
        return PlayerLifecycle.player(self, name=name, sdk=sdk, values=values or dict(lifecycle=1, runAfterReset=1),
                                      source=source)

    def test_the_declaration_needs_lifecycle_running_and_sdk_1_44(self):
        self.assertTrue(adapters.player_run_after_reset(self.player()))
        self.assertIn('-DOPXY_PLAYER_RUN_AFTER_RESET=1', native.own_unit_defines(self.player(name='runtwo')))
        life = self.player(name='runlife', values=dict(lifecycle=1))
        self.assertNotIn('-DOPXY_PLAYER_RUN_AFTER_RESET=1', native.own_unit_defines(life))
        with self.assertRaisesRegex(Exception, 'runAfterReset needs lifecycle'):
            self.player(name='runnolife', values=dict(runAfterReset=1), source=LIFE_PLAYER.replace(RUNNING_LINE, ''))
        with self.assertRaisesRegex(Exception, 'runAfterReset needs running'):
            self.player(name='runnorun', source=LIFE_PLAYER.replace(RUNNING_LINE, ''))
        with self.assertRaisesRegex(Exception, 'keeps running after a reset'):
            self.player(name='runold', sdk='1.43')
        with self.assertRaisesRegex(Exception, 'runAfterReset must be 0 or 1'):
            self.player(name='runbad', values=dict(lifecycle=1, runAfterReset=2))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_declaring_adapter_compiles_for_the_device(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        m = self.player()
        folder = self.root / 'device'
        folder.mkdir()
        source = native.adapter_source(folder, replace(m, display='stock'), 'player_object', False, ())
        native.compile_cxx(compiler, assembler, source, folder / 'adapter.o', native.includes(m), native.own_unit_defines(m))
        self.assertGreater((folder / 'adapter.o').stat().st_size, 0)


class PlayerGlobalState(unittest.TestCase):
    """A note player's device-wide state (SDK 1.44): resources.globalState, with projectState. Its
    Player names its save_global and load_global and its build links the player_global service,
    which keeps the bytes in two alternating files of user storage."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, name='probeglobal', sdk='1.44', values=None, source=GLOBAL_PLAYER, shift=2):
        return PlayerLifecycle.player(self, name=name, sdk=sdk,
                                      values=values or dict(lifecycle=1, projectState=1, globalState=1),
                                      source=source, shift=shift)

    def test_the_declaration_needs_project_state_and_sdk_1_44(self):
        self.assertTrue(adapters.player_global_state(self.player()))
        with self.assertRaisesRegex(Exception, 'globalState needs projectState'):
            self.player(name='globalnosave', values=dict(lifecycle=1, globalState=1))
        with self.assertRaisesRegex(Exception, 'device-wide state'):
            self.player(name='globalold', sdk='1.43')
        with self.assertRaisesRegex(Exception, 'globalState must be 0 or 1'):
            self.player(name='globalbad', values=dict(lifecycle=1, projectState=1, globalState=3))

    def test_only_a_declaring_player_links_the_service_and_names_its_calls(self):
        mine = self.player()
        life = self.player(name='globallife', values=dict(lifecycle=1), source=LIFE_PLAYER)
        profile = config()
        self.assertEqual(profile['services']['player_global'], ['globalState'])
        self.assertIn('player_global', native.active_services(profile, native.service_users([mine])))
        services = native.active_services(profile, native.service_users([life]))
        self.assertNotIn('player_global', services)
        self.assertEqual(native.service_fallbacks(services)['player_global'], {'sdk_player_global_frame': 'kit_absent'})
        self.assertIn('-DOPXY_PLAYER_GLOBAL=1', native.own_unit_defines(mine))
        (self.root / 'mine').mkdir()
        text = adapters.generate_player_object(self.root / 'mine', replace(mine, display='stock')).read_text(encoding='utf-8')
        self.assertIn('static const opxy::platform::PlayerGlobal player_global = {"probeglobal", &global_save, &global_load};', text)
        self.assertIn(', &player_shift, &player_saved, nullptr, &player_global};', text)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_declaring_adapter_and_the_service_compile_for_the_device(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        mine = self.player()
        folder = self.root / 'device'
        folder.mkdir()
        source = native.adapter_source(folder, replace(mine, display='stock'), 'player_object', False, ())
        native.compile_cxx(compiler, assembler, source, folder / 'adapter.o', native.includes(mine), native.own_unit_defines(mine))
        native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/lifecycle/PlayerGlobal.cpp', folder / 'player_global.o',
                           native.includes())
        self.assertGreater((folder / 'player_global.o').stat().st_size, 0)

    # The service on host stdio (tests/fixtures/player_global.cpp).
    def run_global(self, mode):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        if not hasattr(self, 'binary'):
            from test_projects import host_writer
            build = self.root / 'build'
            build.mkdir()
            self.binary = host_writer(build, 'player_global.cpp')
            (self.root / 'run' / 'user').mkdir(parents=True)
        out = subprocess.run([str(self.binary), mode], capture_output=True, text=True, timeout=30, cwd=self.root / 'run')
        self.assertEqual(out.returncode, 0, out.stderr)
        return out.stdout.split()

    @staticmethod
    def stored(data, sequence, format_=1, magic=0x4759584f, extra=b'', count=None, sum_=None):
        import struct
        def fnv(b):
            h = 2166136261
            for x in b:
                h = ((h ^ x) * 16777619) & 0xffffffff
            return h
        return struct.pack('<5I', magic, format_, sequence, len(data) if count is None else count,
                           fnv(data) if sum_ is None else sum_) + data + extra

    @staticmethod
    def sum31(data):
        total = 0
        for b in data:
            total = (total * 31 + b) & 0xffffffff
        return total

    def put(self, n, data):
        (self.root / 'run' / 'user' / ('probeglobal.g%d' % n)).write_bytes(data)

    def test_a_first_boot_gives_none_and_an_edit_reaches_every_track_and_user_storage(self):
        self.assertEqual(self.run_global('boot'), ['take:0:0:0', 'take:1:0:0'])
        edited = bytes((i * 7 + 1) & 255 for i in range(300))
        s = self.sum31(edited)
        self.assertEqual(self.run_global('edit'), [
            'take:0:0:0', 'take:1:0:0',
            'generation:1',   # copied inside a change: not kept
            'generation:2',   # the edit, kept
            'generation:2',   # track 1 had not taken it: its older bytes are not asked for
            'take:1:300:%d' % s, 'take:0:300:%d' % s,
            'file:1:320'])    # a second after the change, the first sequence's file
        # The next boot reads it.
        self.assertEqual(self.run_global('boot'), ['take:0:300:%d' % s, 'take:1:300:%d' % s])

    def test_an_unreadable_file_is_none_and_the_later_valid_one_wins(self):
        good = bytes(range(40))
        s = self.sum31(good)
        self.run_global('boot')
        for bad in (self.stored(good, 3)[:-1],                  # short
                    self.stored(good, 3, extra=b'\0'),          # longer than its count
                    self.stored(good, 3, format_=2),            # a newer format
                    self.stored(good, 3, magic=0),
                    self.stored(good, 3, sum_=1),               # corrupt
                    self.stored(bytes(2049), 3),                # over the limit
                    b''):
            self.put(0, bad)
            self.assertEqual(self.run_global('boot'), ['take:0:0:0', 'take:1:0:0'], bad[:24])
        other = bytes(range(10, 30))
        # Both valid: the later sequence; a corrupt later one leaves the earlier.
        self.put(0, self.stored(good, 5))
        self.put(1, self.stored(other, 4))
        self.assertEqual(self.run_global('boot')[0], 'take:0:40:%d' % s)
        self.put(1, self.stored(other, 6, sum_=7))
        self.assertEqual(self.run_global('boot')[0], 'take:0:40:%d' % s)
        # Sequence numbers wrap.
        self.put(0, self.stored(good, 0xffffffff))
        self.put(1, self.stored(other, 0))
        self.assertEqual(self.run_global('boot')[0], 'take:0:20:%d' % self.sum31(other))


BUTTONS_PLAYER = r"""#include <opxy/player.hpp>
namespace probebuttons {
// A minimal test player: it records the first control word and the Shift + button
// presses each press and update() sees, and counts update() calls.
struct State { opxy::u32 marker, minus, plus, updates; };
void see(State& s, const opxy::player::Controls& c) {
    s.marker = static_cast<opxy::u32>(c.value[0]);
    s.minus = c.shift_presses[opxy::player::minus_button];
    s.plus = c.shift_presses[opxy::player::plus_button];
}
bool press(State& s, const opxy::player::Controls& c, opxy::u32, opxy::u32, opxy::player::Plan& plan) {
    plan.count = 0; see(s, c); return true;
}
bool release(State&, opxy::u32) { return true; }
bool update(State& s, const opxy::player::Controls& c, opxy::player::Update&) { ++s.updates; see(s, c); return false; }
}
"""
BUTTONS_STOCK = """#pragma once
#include <opxy/types.hpp>
#include <cstdlib>
const void* stock_address(opxy::u32);
#include "StockSymbol.hpp"  // OPXY_STOCK
extern bool fake_shift;
extern opxy::u32 fake_track, fake_input, fake_screen;
namespace opxy { namespace platform {
typedef __UINTPTR_TYPE__ Address;
const u32 kTracks = 8;
template<class F> F* stock(u32 a) { return reinterpret_cast<F*>(const_cast<void*>(stock_address(a))); }
inline u32 selected_track() { return fake_track; }
inline bool shift_held() { return fake_shift; }
const u32 kScreen = 0x8400b9d0;
inline u32 byte(u32 a) { if (a != 0x08023c48) std::abort(); return fake_input; }
inline u32 word(u32 a) { if (a != kScreen) std::abort(); return fake_screen; }
}}
"""
KEY_HOOK = 'sdk_extensions_key_queue'


class PlayerShiftButtons(unittest.TestCase):
    """A note player's Shift buttons (SDK 1.39): resources.shiftButtons. A declaring player's
    own units compile with OPXY_PLAYER_BUTTONS (Controls.shift_presses) and its build links the
    player_buttons service at the queued key dispatch, which the extensions share; every other
    player keeps its Controls and code, and a build without one keeps that site as it was."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, name='probebuttons', sdk='1.39', buttons=('minus', 'plus'), extra=None, shift=0):
        resources = {'shiftButtons': list(buttons) if isinstance(buttons, tuple) else buttons} if buttons is not None else {}
        resources.update(extra or {})
        folder = self.root / name
        folder.mkdir()
        (folder / 'machine.json').write_text(json.dumps(dict(schema=1, sdk=sdk, kind='player',
                                                             description='Player buttons fixture.')), encoding='utf-8')
        definition = dict(schema=1, id=name, name='Buttons', presets={}, resources=resources,
                          parameters=[dict(id='p%d' % i, label='P%d' % i, default=0,
                                           mapping=dict(kind='linear', minimum=0, maximum=1), display='percent')
                                      for i in range(4)])
        if shift:
            definition['shift'] = [dict(id='s%d' % i, label='S%d' % i, default=0, display='enum',
                                        mapping=dict(kind='enum', labels=['a', 'b'])) for i in range(shift)]
        (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
        (folder / 'player.cpp').write_text(BUTTONS_PLAYER.replace('namespace probebuttons', 'namespace ' + name),
                                           encoding='utf-8')
        return assign_numbers([machine_at(folder)])[0][0]

    def test_declarations_select_the_service_the_define_and_the_key_entry(self):
        from tooling.adapters import player_buttons
        from tooling.definitions import PLAYER_BUTTONS_SDK, SHIFT_BUTTONS
        from tooling.firmware import hook_symbol, patch_active
        from tooling.machines import SDK_VERSION
        from off_path_code import player_folder
        self.assertEqual(PLAYER_BUTTONS_SDK, (1, 39))
        self.assertGreaterEqual(SDK_VERSION, PLAYER_BUTTONS_SDK)
        self.assertEqual(SHIFT_BUTTONS, ('minus', 'plus'))
        both, minus = self.player(), self.player(name='buttonsminus', buttons=('minus',))
        self.assertEqual((player_buttons(both), player_buttons(minus)), (3, 1))
        self.assertEqual(native.own_unit_defines(both), (native.PLAYER_BUTTONS_DEFINE,))
        self.assertEqual(native.controls_defines(both), (native.PLAYER_BUTTONS_DEFINE,))
        mixed = self.player(name='buttonsmixed', extra=dict(trackInstrument=1, controlUpdates=1))
        self.assertEqual(native.own_unit_defines(mixed), (native.PLAYER_INSTRUMENT_DEFINE, native.PLAYER_BUTTONS_DEFINE,
                                                          '-DOPXY_PLAYER_CONTROL_UPDATES=1'))
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        self.assertEqual((player_buttons(plain), native.own_unit_defines(plain)), (0, ()))
        self.assertNotIn('OPXY_PLAYER_BUTTONS', ' '.join(native.sdk_unit_defines(config(), [both, plain])))
        profile = config()
        services = native.active_services(profile, native.service_users([both, plain]))
        self.assertTrue({'player_buttons', 'control_keys', 'players'} <= services)
        self.assertNotIn('extensions', services)
        plain_services = native.active_services(profile, native.service_users([plain]))
        self.assertFalse({'player_buttons', 'control_keys'} & plain_services)
        names = [name for name, _m, _step in native.plan([both, plain], profile)]
        self.assertIn('sdk/player_buttons.o', names)
        self.assertEqual([n for n in native.plan([plain], profile) if 'player_buttons' in n[0]], [])
        # One stock site, the queued key dispatch: applied only with a declaring player, an
        # extension or a track control taking input notes, entering the buttons' entry whenever the build has the service.
        patch = next(p for p in profile['patches'] if p.get('symbol') == KEY_HOOK)
        self.assertEqual(patch['service'], 'control_keys')
        self.assertEqual(patch['symbols'], {'player_buttons': 'sdk_buttons_key_queue', 'extensions': KEY_HOOK})
        self.assertEqual(profile['services']['control_keys'], ['multi_lfo', 'extension', 'shiftButtons', 'controlNotes', 'instrumentInput'])
        self.assertEqual(profile['services']['player_buttons'], ['shiftButtons'])
        self.assertFalse(patch_active(patch, plain_services))
        self.assertTrue(patch_active(patch, services))
        self.assertEqual(hook_symbol(patch, services), 'sdk_buttons_key_queue')
        self.assertEqual(hook_symbol(patch, {'control_keys', 'extensions'}), KEY_HOOK)
        self.assertEqual(hook_symbol(patch, {'control_keys', 'extensions', 'player_buttons'}), 'sdk_buttons_key_queue')
        # Its next step: the extensions' router, or kit_absent (stock's dispatcher) without them.
        self.assertEqual(native.service_fallbacks(services)['extensions'],
                         {'sdk_extensions_master': 'kit_absent', 'sdk_extensions_key': 'kit_absent'})
        self.assertNotIn('sdk_extensions_key', native.service_fallbacks(plain_services)['extensions'])
        # The extensions still feed queued_control from that site.
        from tooling.extensions import check_profile
        check_profile(profile)

    def test_the_declaration_is_refused_where_it_does_not_apply(self):
        from tooling.definitions import validate_definition
        from machine_fixtures import fixture
        with self.assertRaisesRegex(Exception, "player's Shift buttons"):
            self.player(name='buttonsold', sdk='1.38')
        for i, value in enumerate(([], ['record'], ['minus', 'minus'], 'minus', 3, [1], ['Minus'])):
            with self.assertRaisesRegex(Exception, 'shiftButtons lists the buttons'):
                self.player(name='buttonsbad%d' % i, buttons=value)
        for m in (fixture('probesynth'), fixture('probekit25')):
            definition = json.loads(json.dumps(m.definition))
            definition['resources']['shiftButtons'] = ['minus']
            with self.assertRaisesRegex(Exception, 'resources'):
                validate_definition(definition, m.kind)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_the_adapter_appends_the_counted_presses(self):
        m = self.player(extra=dict(controlUpdates=1))
        folder = self.root / 'adapter'
        folder.mkdir()
        source = adapters.generate_player_object(folder, replace(m, display='stock'))
        self.assertIn('false, false, 3, nullptr};', source.read_text(encoding='utf-8'))
        (folder / 'player.cpp').write_text(BUTTONS_PLAYER, encoding='utf-8')
        (folder / 'Stock.hpp').write_text(LIFE_STOCK, encoding='utf-8')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        for name, defines in (('buttons', (native.PLAYER_BUTTONS_DEFINE,)),
                              ('instrument', (native.PLAYER_BUTTONS_DEFINE, native.PLAYER_INSTRUMENT_DEFINE)),
                              ('updates', native.own_unit_defines(m))):
            with self.subTest(defines=name):
                binary = folder / (name + ('.exe' if os.name == 'nt' else ''))
                subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *defines, '-I' + str(folder),
                                '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                                str(ROOT / 'tests/fixtures/player_buttons.cpp'), '-o', str(binary)],
                               check=True, capture_output=True, timeout=120, **flags)
                result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
                self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_a_player_without_it_keeps_its_source_and_controls(self):
        # A player declaring none: its generated adapter is as before the option (its record's
        # initializer names no buttons) and preprocesses without any of its code.
        from off_path_code import player_folder
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        folder = self.root / 'plain'
        folder.mkdir()
        source = adapters.generate_player_object(folder, replace(plain, display='stock'))
        text = source.read_text(encoding='utf-8')
        self.assertRegex(text, r'_player_vtable, nullptr, nullptr, \{[0-9, ]+\}, false, false\};')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        result = subprocess.run([HOST_CXX, PORTABLE_STD, '-E', '-P', '-I' + plain.source(), '-I' + str(ROOT / 'sdk/include'),
                                 *platform_files.FLAGS, str(source)], capture_output=True, timeout=120, **flags)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        preprocessed = result.stdout.decode(errors='replace')
        self.assertNotIn('controls_with_presses(object)', preprocessed)
        self.assertNotIn('life->shift_presses', preprocessed)
        self.assertIn('opxy::platform::player_controls(object)', preprocessed)
        # A shift row's player gets an explicit 0 where the record's padding was.
        row = self.player(name='buttonsrow', buttons=None, shift=2)
        text = adapters.generate_player_object(folder, replace(row, display='stock')).read_text(encoding='utf-8')
        self.assertIn('false, false, 0, &player_shift};', text)
        both = self.player(name='buttonsboth', shift=1)
        text = adapters.generate_player_object(folder, replace(both, display='stock')).read_text(encoding='utf-8')
        self.assertIn('false, false, 3, &player_shift};', text)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_the_service_takes_only_its_players_presses(self):
        folder = self.root / 'service'
        folder.mkdir()
        (folder / 'buttons_under_test.cpp').write_bytes((PLATFORM / 'player/PlayerButtons.cpp').read_bytes())
        (folder / 'Stock.hpp').write_text(BUTTONS_STOCK, encoding='utf-8')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        for name, defines in (('stock', ()), ('extensions', ('-DFIXTURE_EXTENSIONS=1',))):
            with self.subTest(next_step=name):
                binary = folder / (name + ('.exe' if os.name == 'nt' else ''))
                subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *defines, '-I' + str(folder),
                                '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                                str(ROOT / 'tests/fixtures/player_buttons_service.cpp'), '-o', str(binary)],
                               check=True, capture_output=True, timeout=120, **flags)
                result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
                self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_declaring_adapter_and_the_service_compile_for_the_device(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        folder = self.root / 'device'
        folder.mkdir()
        for m in (self.player(extra=dict(controlUpdates=1, lifecycle=1)),
                  self.player(name='buttonsinst', extra=dict(trackInstrument=1), shift=2)):
            source = native.adapter_source(folder, replace(m, display='stock'), 'player_object', False, ())
            native.compile_cxx(compiler, assembler, source, folder / (m.id + '.o'), native.includes(m), native.own_unit_defines(m))
        native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/PlayerButtons.cpp', folder / 'service.o',
                           native.includes())
        for name in ('probebuttons.o', 'buttonsinst.o', 'service.o'):
            self.assertGreater((folder / name).stat().st_size, 0)



TURNS_PLAYER = r"""#include <opxy/player.hpp>
namespace probeturns {
// A minimal test player: it records the first control word and encoder 1's and the second
// page's encoder 4's turns each press and update() sees, and counts update() calls.
struct State { opxy::u32 marker; opxy::i32 first, last; opxy::u32 updates; opxy::i32 turned; opxy::u32 only, resets; };
void see(State& s, const opxy::player::Controls& c) {
    s.marker = static_cast<opxy::u32>(c.value[0]);
    s.first = c.turns[0];
    s.last = c.turns[7];
    s.turned += c.turned[0];  // every detent once, across a press and the updates after it
}
#if PROBE_RESET
void reset(State& s) { ++s.resets; }
#endif
#if PROBE_PENDING
// The encoders whose turns the SDK only counts, now, and encoder 8 while the pending Shift
// row's first entry is set (a mode the next tick would enter).
opxy::u32 turns_only(const State& s, const opxy::player::Controls& c) { return s.only | (c.shift_value[0] ? 0x80u : 0u); }
#endif
#if !PROBE_NO_TURNS_ONLY
// The encoders whose turns the SDK only counts, now (with PROBE_PENDING, never asked: the
// two-argument form is preferred).
opxy::u32 turns_only(const State& s) { return s.only; }
#endif
bool press(State& s, const opxy::player::Controls& c, opxy::u32, opxy::u32, opxy::player::Plan& plan) {
    plan.count = 0; see(s, c); return true;
}
bool release(State&, opxy::u32) { return true; }
// Its page (display "player"): encoder 1's turns not yet taken, on the screen.
void display(const State&, const opxy::player::Controls& c, opxy::player::Display& d) { d.lit = static_cast<opxy::u32>(c.turned[0]); }
#if !PROBE_NO_UPDATE
bool update(State& s, const opxy::player::Controls& c, opxy::player::Update&) { ++s.updates; see(s, c); return false; }
#endif
}
"""


class PlayerEncoderTurns(unittest.TestCase):
    """A note player's encoder turns (SDK 1.44): resources.encoderTurns. Players.cpp counts every
    turn without Shift (tests/fixtures/player_shift.cpp); a declaring player's own units compile
    with OPXY_PLAYER_TURNS (Controls.turns, appended last) and link nothing more; every other
    player keeps its Controls and code."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, name='probeturns', sdk='1.44', turns=1, extra=None, shift=False, folder=None):
        resources = {'encoderTurns': turns} if turns is not None else {}
        resources.update(extra or {})
        folder = self.root / (folder or name)
        folder.mkdir()
        (folder / 'machine.json').write_text(json.dumps(dict(schema=1, sdk=sdk, kind='player',
                                                             description='Player turns fixture.')), encoding='utf-8')
        definition = dict(schema=1, id=name, name='Turns', presets={}, resources=resources,
                          parameters=[dict(id='p%d' % i, label='P%d' % i, default=0,
                                           mapping=dict(kind='linear', minimum=0, maximum=1), display='percent')
                                      for i in range(4)])
        if shift:  # a one-entry shift row, which saveShift keeps in parameter word 4
            definition['shift'] = [dict(id='s0', label='S0', default=0,
                                        mapping=dict(kind='enum', labels=['a', 'b']), display='enum')]
        (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
        (folder / 'player.cpp').write_text(TURNS_PLAYER.replace('namespace probeturns', 'namespace ' + name),
                                           encoding='utf-8')
        return assign_numbers([machine_at(folder)])[0][0]

    def test_the_declaration_selects_the_define_and_nothing_else(self):
        from tooling.adapters import player_turns
        from tooling.definitions import PLAYER_TURNS_SDK
        from tooling.machines import SDK_VERSION
        from off_path_code import player_folder
        self.assertEqual(PLAYER_TURNS_SDK, (1, 44))
        self.assertGreaterEqual(SDK_VERSION, PLAYER_TURNS_SDK)
        m = self.player()
        self.assertTrue(player_turns(m))
        self.assertEqual(native.own_unit_defines(m), (native.PLAYER_TURNS_DEFINE,))
        self.assertEqual(native.controls_defines(m), (native.PLAYER_TURNS_DEFINE,))
        mixed = self.player(name='turnsmixed', extra=dict(trackInstrument=1, shiftButtons=['minus'], controlUpdates=1))
        self.assertEqual(native.own_unit_defines(mixed), (native.PLAYER_INSTRUMENT_DEFINE, native.PLAYER_BUTTONS_DEFINE,
                                                          native.PLAYER_TURNS_DEFINE, '-DOPXY_PLAYER_CONTROL_UPDATES=1'))
        off = self.player(name='turnsoff', turns=0)
        self.assertFalse(player_turns(off))
        self.assertEqual(native.own_unit_defines(off), ())
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        self.assertFalse(player_turns(plain))
        self.assertNotIn('OPXY_PLAYER_TURNS', ' '.join(native.sdk_unit_defines(config(), [m, plain])))
        # No service of its own: the build's services are a plain player's.
        profile = config()
        self.assertEqual(native.active_services(profile, native.service_users([m])),
                         native.active_services(profile, native.service_users([plain])))

    def test_the_declaration_is_refused_where_it_does_not_apply(self):
        from tooling.definitions import validate_definition
        from machine_fixtures import fixture
        with self.assertRaisesRegex(Exception, "player's encoder turns"):
            self.player(name='turnsold', sdk='1.43')
        for i, value in enumerate((2, -1, True, 'yes', [1])):
            with self.assertRaisesRegex(Exception, 'encoderTurns must be 0 or 1|Numeric resource'):
                self.player(name='turnsbad%d' % i, turns=value)
        for m in (fixture('probesynth'), fixture('probekit25')):
            definition = json.loads(json.dumps(m.definition))
            definition['resources']['encoderTurns'] = 1
            with self.assertRaisesRegex(Exception, 'resources'):
                validate_definition(definition, m.kind)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_the_adapter_appends_the_counted_turns(self):
        m = self.player(extra=dict(controlUpdates=1))
        saved = self.player(name='probeturns', extra=dict(saveShift=1), shift=True, folder='saved')
        # The fixture's display() look stands for the player's page, which hands display the same
        # controls (player_page.cpp.in).
        self.assertIn('display(state(object), OPXY_PLAYER_CONTROLS(object), shown)',
                      (PLATFORM / 'player/player_page.cpp.in').read_text(encoding='utf-8'))
        folder = self.root / 'adapter'
        folder.mkdir()
        adapters.generate_player_object(folder, replace(m, display='stock'))
        (folder / 'player.cpp').write_text(TURNS_PLAYER, encoding='utf-8')
        (folder / 'Stock.hpp').write_text(LIFE_STOCK, encoding='utf-8')
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        turns = native.PLAYER_TURNS_DEFINE
        for name, defines in (('turns', (turns,)),
                              ('instrument', (turns, native.PLAYER_INSTRUMENT_DEFINE)),
                              ('buttons', (turns, native.PLAYER_BUTTONS_DEFINE, native.PLAYER_INSTRUMENT_DEFINE)),
                              ('updates', native.own_unit_defines(m)),
                              ('no-turns-only', (turns, '-DPROBE_NO_TURNS_ONLY=1')),
                              ('pending', (turns, '-DPROBE_PENDING=1')),
                              ('own-reset', (turns, '-DPROBE_RESET=1')),
                              ('no-update', (turns, '-DPROBE_NO_UPDATE=1')),
                              # saveShift: the row is parameter words 4..7 (saved_shift_controls)
                              ('saved-shift', (*native.own_unit_defines(saved), '-DPROBE_PENDING=1'))):
            with self.subTest(defines=name):
                if name == 'saved-shift':
                    source = adapters.generate_player_object(folder, replace(saved, display='stock'))
                    self.assertIn('saved_shift_controls', source.read_text(encoding='utf-8'))
                binary = folder / (name + ('.exe' if os.name == 'nt' else ''))
                subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *defines, '-I' + str(folder),
                                '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                                str(ROOT / 'tests/fixtures/player_turns.cpp'), '-o', str(binary)],
                               check=True, capture_output=True, timeout=120, **flags)
                result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
                self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_a_player_without_it_keeps_its_source_and_controls(self):
        from off_path_code import player_folder
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        folder = self.root / 'plain'
        folder.mkdir()
        source = adapters.generate_player_object(folder, replace(plain, display='stock'))
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        result = subprocess.run([HOST_CXX, PORTABLE_STD, '-E', '-P', '-I' + plain.source(), '-I' + str(ROOT / 'sdk/include'),
                                 *platform_files.FLAGS, str(source)], capture_output=True, timeout=120, **flags)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        preprocessed = result.stdout.decode(errors='replace')
        self.assertNotIn('->turns_seen', preprocessed)
        self.assertNotIn('controls.turns', preprocessed)
        self.assertRegex(preprocessed, r'struct Controls \{[^}]*u8 clicks\[4\];\s*\};')
        self.assertNotIn('controls_with_presses(object)', preprocessed)
        self.assertIn('opxy::platform::player_controls(object)', preprocessed)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_declaring_adapter_compiles_for_the_device(self):
        compiler = blackfin_compiler()
        assembler = compiler.with_name('bfin-elf-as' + compiler.suffix)
        folder = self.root / 'device'
        folder.mkdir()
        for m, display in ((self.player(extra=dict(controlUpdates=1, lifecycle=1)), 'stock'),
                           (self.player(name='turnsinst', extra=dict(trackInstrument=1, shiftButtons=['plus'])), 'stock'),
                           # its own page, and the shift row saved with the pattern (saveShift's controls)
                           (self.player(name='turnspage', extra=dict(lifecycle=1, saveShift=1), shift=True), 'player')):
            source = native.adapter_source(folder, replace(m, display=display), 'player_object', False, ())
            native.compile_cxx(compiler, assembler, source, folder / (m.id + '.o'), native.includes(m), native.own_unit_defines(m))
        native.compile_cxx(compiler, assembler, 'sdk/platform/opxy-1.2.1/player/Players.cpp', folder / 'players.o', native.includes())
        for name in ('probeturns.o', 'turnsinst.o', 'turnspage.o', 'players.o'):
            self.assertGreater((folder / name).stat().st_size, 0)

def player_trace(m, folder, defines=()):
    """Everything player `m` decides over tests/fixtures/player_parity.cpp's seeded sequence, its own
    source compiled for the host with `defines`."""
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    wrapper = folder / 'trace.cpp'
    wrapper.write_text(f'#include "{m.source("player.cpp")}"' + chr(10) + f'namespace subject = {m.definition["id"]};' + chr(10) +
                       f'#include "{(ROOT / "tests/fixtures/player_parity.cpp").as_posix()}"' + chr(10), encoding='utf-8')
    binary = folder / ('trace.exe' if os.name == 'nt' else 'trace')
    flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
    subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-I' + str(ROOT / 'sdk/include'), '-I' + m.source(),
                    *('-I' + m.source(extra) for extra in m.includes), *defines, str(wrapper), '-o', str(binary)],
                   check=True, capture_output=True, timeout=300, **flags)
    return subprocess.run([str(binary)], check=True, capture_output=True, timeout=120, **flags).stdout


class PlayerInstrumentParity(unittest.TestCase):
    """Controls.instrument changes nothing for a player that does not read it: compiled with
    OPXY_PLAYER_INSTRUMENT, which no build gives it (native.own_unit_defines), it decides exactly
    what it decides without, whatever the instrument; the fixture that reads it decides otherwise.
    So the member alone, and not its declaration, shapes a player's behaviour."""

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_a_player_not_reading_the_instrument_plays_the_same_with_the_define(self):
        from off_path_code import player_folder
        from machine_fixtures import fixture
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            player_folder(root / 'probeplayer')
            m = machine_at(root / 'probeplayer')
            plain = player_trace(m, root / 'plain')
            self.assertGreater(plain.count(b'press '), 10000)
            self.assertIn(b'-> 1 2:', plain)  # it plays chords
            for kind in (0, 1, 2):
                self.assertEqual(player_trace(m, root / str(kind), (native.PLAYER_INSTRUMENT_DEFINE, f'-DINSTRUMENT={kind}')),
                                 plain, kind)
            # The sequence reaches the kind: the fixture that reads it plays otherwise on a drum track.
            pads = fixture('probepads')
            other = player_trace(pads, root / 'other', (native.PLAYER_INSTRUMENT_DEFINE, '-DINSTRUMENT=0'))
            drum = player_trace(pads, root / 'drum', (native.PLAYER_INSTRUMENT_DEFINE, '-DINSTRUMENT=1'))
            self.assertNotEqual(other, drum)


class PlayerTrackMute(unittest.TestCase):
    """A muted track's player (Players.hpp player_mute_gate): stock's sequencer and its
    arpeggiator start no note on a muted track and stop nothing, so a player keeps running, the
    tones due while its track is muted are dropped, its sounding notes end at their own release
    and it plays again from the first tone due after the unmute. Every player's step runs the
    gate; tests/fixtures/player_mute.cpp runs it through the generated adapter over a model of
    stock's Maestro step and release, for a free-running player (stepped by running(), as a
    physics engine) and for one that keeps its key's record after the release (a hold)."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_mute_drops_due_notes_lets_sounding_ones_end_and_unmute_resumes_in_time(self):
        source = (ROOT / 'tests/fixtures/mute_probe_player.cpp').read_text(encoding='utf-8')
        running = re.compile(r'#ifdef PROBE_RUNNING\n(.*?)#endif\n', re.S)
        flags = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
        for shape, text in (('running', running.sub(r'\1', source)), ('held', running.sub('', source))):
            with self.subTest(shape=shape):
                self.assertEqual('bool running(' in text, shape == 'running')
                folder = self.root / shape
                folder.mkdir()
                shutil.rmtree(self.root / 'probemute', ignore_errors=True)  # the other shape's machine
                machine = PlayerLifecycle.player(self, name='probemute', sdk='1.44', options=('lifecycle',),
                                                 shift=0, source=text)
                defines = native.own_unit_defines(machine)
                self.assertIn('-DOPXY_PLAYER_LIFECYCLE=1', defines)
                adapters.generate_player_object(folder, replace(machine, display='stock'))
                (folder / 'Stock.hpp').write_text(LIFE_STOCK, encoding='utf-8')
                (folder / 'player.cpp').write_text(text, encoding='utf-8')
                binary = folder / ('mute.exe' if os.name == 'nt' else 'mute')
                built = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *defines, '-I' + str(folder),
                                        '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                                        str(ROOT / 'tests/fixtures/player_mute.cpp'), '-o', str(binary)],
                                       capture_output=True, timeout=120, **flags)
                self.assertEqual(built.returncode, 0, built.stderr.decode(errors='replace'))
                result = subprocess.run([str(binary)], capture_output=True, timeout=30, **flags)
                self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))

    def test_every_step_runs_the_gate_before_stock_plays_and_the_gate_asks_stocks_scene_flags(self):
        adapter = (PLATFORM / 'player/player_object.cpp.in').read_text(encoding='utf-8')
        body = adapter[adapter.index('static void step_player(void* object) {'):]
        body = body[:body.index('\n}\n')]
        self.assertLess(body.index('apply_updates(object);'), body.index('player_mute_gate(object);'))
        self.assertLess(body.index('player_mute_gate(object);'), body.index('OPXY_PLAYER_STOCK_STEP(object);'))
        # Stock's step, directly, or (tonePitch, SDK 1.46) through the tone pitch service's tone_step, which calls it.
        self.assertIn('#define OPXY_PLAYER_STOCK_STEP(object) opxy::platform::stock<void(void*)>'
                      '(opxy::platform::kMaestroStep)(object)\n', adapter)
        self.assertIn('#define OPXY_PLAYER_STOCK_STEP(object) opxy::platform::tone_step(object)\n', adapter)
        self.assertIn('    stock<void(void*)>(kMaestroStep)(object);\n',
                      (PLATFORM / 'player/TonePitch.cpp').read_text(encoding='utf-8'))
        # Players.cpp hands stock's getter to the decision the host test runs (PlayerPlans.hpp).
        players = (PLATFORM / 'player/Players.cpp').read_text(encoding='utf-8')
        self.assertIn('OPXY_STOCK_AT(kTrackSceneFlags, 8d584474);', players)
        self.assertIn('player_mute_gate_at(object, [](u32 track) { return stock<u32(u32)>(kTrackSceneFlags)(track); });',
                      players)
        self.assertEqual(players.count('player_mute_gate_at('), 1)


@unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS not supplied')
class StockPlayer(unittest.TestCase):
    def test_instrument_kind_stands_on_stock_engine_getter_and_drum_predicate(self):
        # Controls.instrument (SDK 1.25) calls, on the GUI, the engine getter the drum services
        # already call and stock's drum predicate, whose entry the drums service hooks.
        from tooling.formats import sha
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        source = (PLATFORM / 'player/TrackInstrument.cpp').read_text(encoding='utf-8')
        self.assertIn('stock<u32(u32)>(kDrumPredicate)(track_engine(track))', source)
        self.assertIn('OPXY_STOCK_AT(kDrumPredicate, 8d5b79f0);', source)
        image = ldr(data)
        at = mapped_offset(image, 0x8d58781c, 18)
        # LINK 0xc; CALL 0x8d587708 (the track's object); P1 = R0; R0 = [P1 + 0x18]; UNLINK; RTS
        self.assertEqual(data[at:at+18].hex(), '00e80300ffe374ff083288a101e800001000')
        at = mapped_offset(image, 0x8d5b79f0, 36)
        # CC = R0 < 3 (IU); LINK 0; IF CC JUMP no; CC = R0 == 3; IF CC JUMP yes; R1 = 4;
        # CC = R0 == R1; IF !CC JUMP no; yes: UNLINK; R0 = 1; RTS; NOP; no: UNLINK; R0 = 0; RTS
        self.assertEqual(data[at:at+36].hex(),
                         '980d00e800000b18180c041821600808061001e8000008601000000001e8000000601000')
        # The drums service hooks the predicate's first two instructions, aliasing an SDK kit to 4
        # before repeating them (drum_hooks.s), and returns to the third.
        hook = [p for p in config()['patches'] if p.get('symbol') == 'extensions_drum_classify']
        self.assertEqual([(p['address'], p['before'], p['service']) for p in hook],
                         [('0x8d5b79f0', '980d00e80000', 'drums')])
        asm = (PLATFORM / 'drum/drum_hooks.s').read_text(encoding='utf-8')
        self.assertIn('    IF CC JUMP .Lclassify;\n    DRUM_ALIAS_R0\n.Lclassify:\n    CC = R0 < 3 (IU);\n    LINK 0;\n'
                      '    JUMP.L stock_drum_classify_tail;', asm)

    def test_enum_turn_hook_matches_stock_frame_and_continuations(self):
        from tooling.formats import sha
        from tooling.firmware import decode_branch
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        blocks = ldr(data)

        def read_at(address, size):
            offset = mapped_offset(blocks, address, size)
            return data[offset:offset + size]

        patch = next(p for p in config()['patches'] if p.get('symbol') == 'extensions_player_turn')
        self.assertTrue(patch['call'])
        self.assertEqual(patch['length'], 8)
        site = int(patch['address'], 16)
        self.assertEqual(site, 0x8c084d18)
        # Existing LINK frame, saved registers, index in R5, and outgoing space.
        self.assertEqual(read_at(0x8c084d0c, 12), bytes.fromhex('00e80000e50529302030a66f'))
        self.assertEqual(read_at(site, 4), bytes.fromhex('05301930'))  # R0=R5; R3=R1
        self.assertEqual(decode_branch(site + 4, read_at(site + 4, 4)), (0x8c084afc, True))
        # Handled enums skip stock's mode-transition helper and return through
        # the original frame: SP+=12, restore registers, UNLINK, RTS.
        self.assertEqual(read_at(0x8c084d46, 10), bytes.fromhex('666ca50501e800001000'))

    def test_click_hook_replaces_the_hold_mode_query_of_an_encoder_4_click(self):
        from tooling.formats import sha
        from tooling.firmware import absolute_target, decode_branch
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        blocks = ldr(data)

        def read_at(address, size):
            offset = mapped_offset(blocks, address, size)
            return data[offset:offset + size]

        patch = next(p for p in config()['patches'] if p.get('symbol') == 'extensions_player_click')
        self.assertTrue(patch['call'])
        self.assertEqual(patch['length'], 8)
        site = int(patch['address'], 16)
        self.assertEqual(site, 0x8c084e14)
        # The call before it leaves the track's player in R0 for the query.
        self.assertEqual(decode_branch(site - 4, read_at(site - 4, 4)), (0x8c084bc8, True))
        self.assertEqual(absolute_target(read_at(site, 8)), 0x8d57d478)
        # A paged player returns through the handler's own exit: R0 = 0,
        # restore R7, UNLINK, RTS.
        self.assertEqual(read_at(0x8c084e44, 14), bytes.fromhex('04cc0040f7a0000001e800001000'))

    def test_selecting_a_type_stores_eight_catalog_defaults(self):
        from tooling.formats import sha
        from tooling.firmware import absolute_target
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        blocks = ldr(data)

        def read_at(address, size):
            offset = mapped_offset(blocks, address, size)
            return data[offset:offset + size]

        # The player controller's selection loop: R4 = 8 bounds it, and each
        # pass calls the parameter setter with (track, index, default << 16).
        self.assertEqual(read_at(0x8c0af366, 2), bytes.fromhex('4460'))
        self.assertEqual(absolute_target(read_at(0x8c0af380, 8)), 0x8d586474)
        self.assertEqual(read_at(0x8c0af388, 4), bytes.fromhex('a508ef1f'))

    def test_effective_keyboard_octave_scales_the_stored_value(self):
        from tooling.formats import sha
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        source = (PLATFORM / 'synth/KeyboardOctaves.cpp').read_text(encoding='utf-8')
        self.assertIn('stock<i32(u32)>(OPXY_STOCK(8d58f65c))(track)', source)
        at = mapped_offset(ldr(data), 0x8d58f67c, 10)
        # The stock getter selects a multiplier of one or two by instrument
        # type, then multiplies the stored octave before returning it.
        self.assertEqual(data[at:at+10], struct.pack('<5H', 0x6012, 0x6009, 0x060a, 0x40c8, 0x0010))

    def test_chord_storage_matches_stock_step_and_release(self):
        from tooling.formats import sha
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        records, held, limit = chord_storage_layout()
        self.assertEqual(held - records, limit * 72)

        def instruction(address, opcode, immediate):
            at = mapped_offset(ldr(data), address, 4)
            self.assertEqual(data[at:at+4], struct.pack('<HH', opcode, immediate),
                             f'Player chord layout disagrees with stock at {address:#x}')

        # Decode the SDK's layout against both stock consumers, not against
        # another copy of the assumed offsets. OS 1.2.1 moved these fields.
        instruction(0x8d57d8d4, 0xe121, records)  # step: R1 = record-array offset
        instruction(0x8d57d8e0, 0xe428, held // 4)  # step: R0 = [P5 + held]
        instruction(0x8d57d8dc, 0xe125, 72)  # step: chord stride
        instruction(0x8d57d74c, 0xe122, records)  # release: R2 = record-array offset
        instruction(0x8d57d758, 0xe428, held // 4)  # release: R0 = [P5 + held]
        instruction(0x8d57d754, 0xe124, 72)  # release: chord stride

    def test_mute_gate_stands_on_stocks_scene_flags_and_its_arpeggiator(self):
        # Players.hpp player_mute_gate: stock's note start drops a muted track's sequenced notes,
        # but not live ones nor a player's tones; its arpeggiator (method table 8409f54c, step
        # 8d57d034) asks the track's scene flags before each note-on and starts none at 2, except
        # for keys pressed live. Maestro's step, which plays an SDK player's records, asks nothing:
        # the gate parks the tones it would start, which its release never ends.
        from tooling.formats import sha
        from tooling.firmware import decode_branch
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        blocks = ldr(data)

        def read_at(address, size):
            offset = mapped_offset(blocks, address, size)
            return data[offset:offset + size]

        def half(address):
            return struct.unpack('<H', read_at(address, 2))[0]

        def short_branch(address):
            # IF [!]CC JUMP: 0001 T B offset10 (halfwords); returns (target, taken when CC).
            op = half(address)
            self.assertEqual(op & 0xf000, 0x1000, hex(address))
            offset = op & 0x3ff
            offset -= 0x400 if offset & 0x200 else 0
            return address + offset * 2, bool(op & 0x800)

        # 8d584474(track): the current scene's record (project + 0x98 + scene * 0x21), past the
        # sixteen pattern bytes (+0x10), plus the track (R0 = R1 + R0).
        self.assertEqual(read_at(0x8d584478, 16).hex(), read_at(0x8d58423c, 16).hex())  # project word, as the pattern getter
        self.assertEqual(half(0x8d58449a), 0x6481)  # R1 += 0x10
        self.assertEqual(half(0x8d58449c), 0x5001)  # R0 = R1 + R0: the track's byte
        # Note start (8d595738): flags with bit 5 or 3 (a player's tones) skip the track loop...
        self.assertEqual((half(0x8d5957be), short_branch(0x8d5957c2)), (0x492e, (0x8d595814, True)))
        self.assertEqual((half(0x8d5957c4), short_branch(0x8d5957c6)), (0x491e, (0x8d595814, True)))
        # ...in which a muted target (CC = R0 == 2) plays the note only when its source is not 0.
        self.assertEqual(decode_branch(0x8d5957e2, read_at(0x8d5957e2, 4)), (0x8d584474, True))
        self.assertEqual(half(0x8d5957f2), 0x0c10)  # CC = R0 == 2
        self.assertEqual((half(0x8d5957f4), short_branch(0x8d5957f6)), (0x600a, (0x8d5957fc, False)))  # R2 = 1 unless muted
        self.assertEqual((half(0x8d5957f8), half(0x8d5957fa)), (0x0c01, 0x0212))  # CC = source == 0; R2 = !CC
        self.assertEqual(short_branch(0x8d5957fe), (0x8d595802, True))  # R2 == 0: next track
        self.assertEqual(half(0x8d595800), 0x2280)  # else JUMP.S 8d595d00: play on this track
        # The arpeggiator's note-on: its next-note flag (the held key came live) skips the test...
        self.assertEqual(struct.unpack('<16I', read_at(0x8409f54c, 64))[13], 0x8d57d034)
        self.assertEqual(short_branch(0x8d57cfcc), (0x8d57d020, True))  # flag == 0: ask the getter
        # ...else the getter, CC = R0 == 2, R1 = 1 and back to the test that returns on R1.
        self.assertEqual(decode_branch(0x8d57d020, read_at(0x8d57d020, 4)), (0x8d584474, True))
        self.assertEqual((half(0x8d57d024), half(0x8d57d026)), (0x0c10, 0x6009))  # CC = R0 == 2; R1 = 1
        self.assertEqual(short_branch(0x8d57d028), (0x8d57cfce, True))
        self.assertEqual((half(0x8d57cfce), short_branch(0x8d57cfd0)), (0x0c01, (0x8d57cf60, False)))  # R1 != 0: return
        self.assertEqual(half(0x8d57cf68), 0x0010)  # RTS: no note-on
        # The sequencer's lock pass skips a muted track the same way (8d593972 -> 8d593738).
        self.assertEqual(decode_branch(0x8d593972, read_at(0x8d593972, 4)), (0x8d584474, True))
        self.assertEqual((half(0x8d593976), short_branch(0x8d593978)), (0x0c10, (0x8d593738, True)))
        # Maestro's tone (8d57d5e8): starts the tone whose delay is 0, then counts it down; its
        # release (8d57d6d0) ends the tones at or below 0, so a parked one (positive) never ends.
        self.assertEqual(read_at(0x8d57d618, 4), struct.pack('<HH', 0x0c00, 0x67f8))  # CC = R0 == 0; R0 += -1
        self.assertEqual(half(0x8d57d6fc), 0x0d00)  # CC = R0 <= 0

    def test_kept_methods_are_authenticated_stock_maestro(self):
        from tooling.formats import sha
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(data), config()['stock_sha256'])
        at = mapped_offset(ldr(data), 0x8409f6d0, 64)
        words = struct.unpack('<16I', data[at:at+64])
        # The addresses behind the names the player table and Players.hpp use.
        named = {name: int(address, 16) for file in ('player/Players.hpp', 'player/player_object.cpp.in')
                 for name, address in re.findall(r'^OPXY_STOCK_AT\((\w+), ([0-9a-f]{8})\);',
                                                 (PLATFORM / file).read_text(encoding='utf-8'), re.M)}
        for i, entry in enumerate(vtable()):
            if i not in {2, 3, 5, 6, 7, 10, 13}:
                name = re.fullmatch(r'(?:opxy::platform::)?(\w+)\.pointer\(\)', entry)[1]
                self.assertEqual(named[name], words[i])
        for index, name in ((6, 'Release'), (7, 'Reset'), (10, 'AllOff'), (11, 'Active'), (13, 'Step')):
            self.assertEqual(named['kMaestro' + name], words[index])
