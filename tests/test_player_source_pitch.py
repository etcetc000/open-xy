"""A note player's note source and tone pitch (SDK 1.46, resources.noteSource and
resources.tonePitch): declared opt-ins whose services, hooks and header members exist only in a
build with a declaring player, the host execution of both, and the stock bytes they stand on."""
from tooling import platform_files
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path

from tooling import adapters, native
from tooling.firmware import patch_active
from tooling.formats import mapped_offset
from tooling.machines import machine_at
from tooling.pipeline import config

from test_players import HOST_CXX, LIFE_STOCK, PLATFORM, ROOT, ldr
from tooling.language import PORTABLE_STD

HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
SERVICES = {'player_source': ('player_source_hooks',), 'tone_pitch': ('tone_pitch', 'tone_pitch_hooks'),
            'tone_voices': ('tone_voices', 'tone_voices_hooks')}
HOOKS = (  # address, symbol, service, length, stock bytes there
    ('0x8d595b6e', 'sdk_player_source_call', 'player_source', 4, 'ffe33949'),
    ('0x8d57d6c8', 'sdk_tone_start_hook', 'tone_pitch', 4, '00e338c0'),
    ('0x8d5b1298', 'sdk_tone_receive_hook', 'tone_voices', 8, '04cc0040b5ad0000'),
    ('0x8d50e954', 'sdk_tone_note_on', 'pitch_events', 4, '00e3387a'),
    ('0x8d51abf6', 'sdk_tone_target', 'tone_voices', 4, 'ffe36efd'),
    ('0x8d51ac7e', 'sdk_tone_target', 'tone_voices', 4, 'ffe32afd'),
    ('0x8d51acf4', 'sdk_tone_target', 'pitch_events', 4, 'ffe3effc'),
    ('0x8d51adf2', 'sdk_tone_pitch', 'pitch_events', 4, 'ffe33ffe'),
    ('0x8d51aed6', 'sdk_tone_pitch', 'pitch_events', 4, 'ffe3cdfd'),
)


def run(command, timeout=120):
    result = subprocess.run(command, capture_output=True, timeout=timeout, **HIDDEN)
    return result.returncode, (result.stdout + result.stderr).decode(errors='replace')


class Declarations(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def player(self, resources, sdk='1.46', name='tonesvariant'):
        """The probetones fixture with `resources` and `sdk`, renamed `name`."""
        from machine_fixtures import FOLDER
        folder = self.root / name
        shutil.copytree(FOLDER / 'probetones', folder)
        record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
        record['sdk'] = sdk
        (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
        definition = json.loads((folder / 'definition.json').read_text(encoding='utf-8'))
        definition['id'] = name
        definition['resources'] = resources
        (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
        text = (folder / 'player.cpp').read_text(encoding='utf-8').replace('namespace probetones', 'namespace ' + name)
        (folder / 'player.cpp').write_text(text, encoding='utf-8')
        (folder / 'panel.svg.fragment').write_text((folder / 'panel.svg.fragment').read_text(encoding='utf-8')
                                                   .replace('probetones', name), encoding='utf-8')
        return machine_at(folder)

    def test_only_a_declaring_player_gets_the_defines_services_and_hooks(self):
        from tooling.definitions import NOTE_SOURCE_SDK, TONE_PITCH_SDK
        from tooling.machines import SDK_VERSION
        from machine_fixtures import fixture
        from off_path_code import player_folder
        self.assertEqual(NOTE_SOURCE_SDK, (1, 46))
        self.assertEqual(TONE_PITCH_SDK, (1, 46))
        self.assertGreaterEqual(SDK_VERSION, (1, 46))
        tones = fixture('probetones')
        self.assertEqual(tones.definition['resources'], {'noteSource': 1, 'tonePitch': 1})
        self.assertEqual(native.own_unit_defines(tones),
                         (native.PLAYER_NOTE_SOURCE_DEFINE, native.PLAYER_TONE_PITCH_DEFINE))
        player_folder(self.root / 'probeplayer')
        plain = machine_at(self.root / 'probeplayer')
        every = [tones, plain, fixture('probepads'), fixture('probesynth'), fixture('probekit23'),
                 fixture('probesample')]
        for m in every[1:]:
            self.assertFalse(adapters.player_note_source(m) or adapters.player_tone_pitch(m), m.id)
            self.assertNotIn(native.PLAYER_NOTE_SOURCE_DEFINE, native.own_unit_defines(m))
            self.assertNotIn(native.PLAYER_TONE_PITCH_DEFINE, native.own_unit_defines(m))
        # Each alone, and each as 0.
        source_only = self.player({'noteSource': 1}, name='tonessource')
        pitch_only = self.player({'tonePitch': 1}, name='tonespitch')
        zero = self.player({'noteSource': 0, 'tonePitch': 0}, name='toneszero')
        self.assertEqual(native.own_unit_defines(source_only), (native.PLAYER_NOTE_SOURCE_DEFINE,))
        self.assertEqual(native.own_unit_defines(pitch_only), (native.PLAYER_TONE_PITCH_DEFINE,))
        self.assertEqual(native.own_unit_defines(zero), ())
        # No SDK unit compiles with either define.
        defines = native.sdk_unit_defines(config(), every)
        self.assertNotIn(native.PLAYER_NOTE_SOURCE_DEFINE, defines)
        self.assertNotIn(native.PLAYER_TONE_PITCH_DEFINE, defines)
        # The services, and so their units and hooks, only with a declaring player.
        for machines, expected in (([tones], {'player_source', 'tone_pitch', 'tone_voices'}),
                                   ([source_only], {'player_source'}), ([pitch_only], {'tone_pitch', 'tone_voices'}),
                                   ([zero], set()), (every[1:], set())):
            active = set(native.active_services(config(), native.service_users(machines))) & set(SERVICES)
            self.assertEqual(active, expected, [m.id for m in machines])
            names = {name for name, _m, _step in native.plan(machines, config())}
            for service, units in SERVICES.items():
                for unit in units:
                    self.assertEqual('sdk/%s.o' % unit in names, service in expected, (unit, machines))
        for address, symbol, service, length, before in HOOKS:
            patch = next(p for p in config()['patches'] if p['address'] == address)
            self.assertEqual((patch['kind'], patch['symbol'], patch['service'], patch['length'], patch['before']),
                             ('hook', symbol, service, length, before))
            self.assertEqual(patch['call'], address != '0x8d5b1298')
        self.assertEqual(config()['services']['player_source'], ['noteSource'])
        self.assertEqual(config()['services']['tone_pitch'], ['tonePitch'])
        self.assertEqual(config()['services']['tone_voices'], ['tonePitch'])
        self.assertEqual(config()['services']['kit_tone'], ['kitTonePitch'])
        # The header members and the adapter's paths are the only places the defines reach.
        header = (ROOT / 'sdk/include/opxy/player/Player.hpp').read_text(encoding='utf-8')
        self.assertEqual(header.count('#if OPXY_PLAYER_NOTE_SOURCE'), 1)
        self.assertEqual(header.count('#if OPXY_PLAYER_TONE_PITCH'), 1)
        self.assertNotIn('OPXY_PLAYER_NOTE_SOURCE', (PLATFORM / 'player/Players.cpp').read_text(encoding='utf-8'))
        self.assertNotIn('OPXY_PLAYER_TONE_PITCH', (PLATFORM / 'player/Players.cpp').read_text(encoding='utf-8'))
        # A declaring player's generated adapter is any other player's: only the defines differ.
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            new = adapters.generate_player_object(a, tones).read_text(encoding='utf-8')
            old = adapters.generate_player_object(b, zero).read_text(encoding='utf-8')
        self.assertEqual(new, old.replace('toneszero', 'probetones'))

    def test_the_declarations_are_refused_where_they_do_not_apply(self):
        from tooling.definitions import validate_definition
        from machine_fixtures import fixture
        for key in ('noteSource', 'tonePitch'):
            for value in (2, -1, '1'):
                with self.subTest(key=key, value=value):
                    with self.assertRaisesRegex(Exception, key + ' must be 0 or 1|Numeric resource'):
                        self.player({key: value}, name='tonesbad')
                shutil.rmtree(self.root / 'tonesbad')
            for value in (0, 1):
                with self.assertRaisesRegex(Exception, r'\(%s\)' % key):
                    self.player({key: value}, sdk='1.45', name='tonesold')
                shutil.rmtree(self.root / 'tonesold')
            for m in (fixture('probesynth'), fixture('probekit23')):
                if key == 'tonePitch' and m.kind == 'drum':
                    continue  # a drum kit may declare it (test_a_kit_declaring_tone_pitch_links_the_service)
                definition = json.loads(json.dumps(m.definition))
                definition['resources'][key] = 1
                with self.assertRaisesRegex(Exception, 'resources'):
                    validate_definition(definition, m.kind)

    def test_a_kit_declaring_tone_pitch_links_the_service_only_with_a_player(self):
        from machine_fixtures import fixture, FOLDER
        kit = fixture('probekittone')
        self.assertTrue(adapters.kit_tone_pitch(kit))
        self.assertFalse(adapters.player_tone_pitch(kit))
        for m in (fixture('probekit23'), fixture('probekit25'), fixture('probesynth'), fixture('probetones')):
            self.assertFalse(adapters.kit_tone_pitch(m), m.id)
        self.assertEqual(native.own_unit_defines(kit), native.own_unit_defines(fixture('probekit23')))
        # Alone, no player sends offsets: the kit links no tone service (kit_tone links nothing)
        # and its reading resolves to kit_absent, which answers 0. Beside a declaring player it
        # links the audio side, whose reading it calls.
        tones = fixture('probetones')
        for machines, expected in (([kit], {'kit_tone'}), ([fixture('probekit23')], set()),
                                   ([kit, tones], {'kit_tone', 'tone_pitch', 'tone_voices', 'player_source'})):
            active = set(native.active_services(config(), native.service_users(machines))) & (set(SERVICES) | {'kit_tone'})
            self.assertEqual(active, expected, [m.id for m in machines])
            names = {name for name, _m, _step in native.plan(machines, config())}
            linked = 'tone_voices' in expected
            self.assertEqual('sdk/tone_voices.o' in names, linked)
            self.assertEqual('sdk/tone_voices_hooks.o' in names, linked)
            self.assertEqual('sdk/tone_pitch.o' in names, linked)
            for patch in config()['patches']:
                if patch.get('service') in ('tone_voices', 'tone_pitch'):
                    self.assertEqual(patch_active(patch, active), linked, patch['address'])
        self.assertNotIn('kit_tone', {p.get('service') for p in config()['patches']})
        self.assertEqual(native.service_fallbacks({'kit_tone'})['tone_voices'], {'sdk_tone_voice_offset': 'kit_absent'})
        self.assertNotIn('tone_voices', native.service_fallbacks({'tone_pitch', 'tone_voices'}))
        # Before 1.46 the declaration is refused.
        folder = self.root / 'kitold'
        shutil.copytree(FOLDER / 'probekittone', folder)
        record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
        record['sdk'] = '1.45'
        (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
        with self.assertRaisesRegex(Exception, r'\(tonePitch\)'):
            machine_at(folder)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_the_members_exist_only_under_their_defines(self):
        probe = self.root / 'sizes.cpp'
        probe.write_text('#include <cstdio>\n#include <cstddef>\n#include <opxy/player.hpp>\nint main() {\n'
                         '  std::printf("%u %u", (unsigned)sizeof(opxy::player::Controls), (unsigned)sizeof(opxy::player::Plan));\n'
                         '}\n', encoding='utf-8')
        sizes = {}
        for defines in ((), (native.PLAYER_NOTE_SOURCE_DEFINE,), (native.PLAYER_TONE_PITCH_DEFINE,)):
            binary = self.root / ('sizes%d.exe' % len(sizes))
            code, text = run([HOST_CXX, PORTABLE_STD, '-I' + str(ROOT / 'sdk/include'), *defines, str(probe), '-o', str(binary)])
            self.assertEqual(code, 0, text)
            sizes[defines] = tuple(int(x) for x in run([str(binary)])[1].split())
        self.assertEqual(sizes[()], (112, 36))
        self.assertEqual(sizes[(native.PLAYER_NOTE_SOURCE_DEFINE,)], (116, 36))
        self.assertEqual(sizes[(native.PLAYER_TONE_PITCH_DEFINE,)], (112, 44))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_note_source_follows_every_other_declared_member(self):
        # With trackInstrument, shiftButtons and encoderTurns too, note_source is still last and
        # the controls Players.hpp builds outside press read OtherNote.
        probe = self.root / 'all.cpp'
        probe.write_text('''#include <cstddef>
#include <cstring>
#include "Players.hpp"
using namespace opxy;
namespace opxy { namespace platform {
void sdk_instrument_controls_into(void*, void* into) { std::memset(into, 0x5a, offsetof(player::Controls, shift_presses)); }
volatile PlayerInput* player_input(void* object) { return reinterpret_cast<volatile PlayerInput*>(object); }
}}
static_assert(offsetof(player::Controls, note_source) + 4 == sizeof(player::Controls), "note_source is last");
static_assert(offsetof(player::Controls, note_source) > offsetof(player::Controls, turned), "after turned");
alignas(8) static char input[4096];
int main() { return platform::controls_with_presses(input).note_source == player::OtherNote ? 0 : 1; }
''', encoding='utf-8')
        defines = ('-DOPXY_PLAYER_INSTRUMENT=1', native.PLAYER_BUTTONS_DEFINE, native.PLAYER_TURNS_DEFINE,
                   native.PLAYER_NOTE_SOURCE_DEFINE)
        binary = self.root / 'all.exe'
        code, text = run([HOST_CXX, PORTABLE_STD, '-Wall', '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                          *defines, str(probe), '-o', str(binary)])
        self.assertEqual(code, 0, text)
        self.assertEqual(run([str(binary)])[0], 0)


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
class HostExecution(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def test_tone_pitch_service(self):
        # tests/fixtures/tone_pitch_service.cpp: the GUI's records and messages, the audio side's
        # offsets and every voice-pitch call, and a fixture kit's phase following the moved pitch.
        (self.root / 'tone_pitch_under_test.cpp').write_bytes((PLATFORM / 'player/TonePitch.cpp').read_bytes())
        (self.root / 'tone_voices_under_test.cpp').write_bytes((PLATFORM / 'player/ToneVoices.cpp').read_bytes())
        (self.root / 'Stock.hpp').write_text(LIFE_STOCK.replace('extern bool fake_gui;\n', '').replace(
            'inline bool gui_role() { return fake_gui; }\n',
            'template<class F, u32 kAddress> F* stock_whole() { return stock<F>(kAddress); }\n'), encoding='utf-8')
        (self.root / 'kit_tone_engine.hpp').write_text(
            '#include "%s"\n' % (ROOT / 'tests/fixtures/machines/probekittone/engine.cpp').as_posix(), encoding='utf-8')
        binary = self.root / 'tones.exe'
        code, text = run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', native.PLAYER_TONE_PITCH_DEFINE,
                          '-I' + str(self.root), *platform_files.FLAGS, '-I' + str(ROOT / 'sdk/include'),
                          '-I' + str(ROOT / 'tests/fixtures/machines/probekit23'),
                          str(ROOT / 'tests/fixtures/tone_pitch_service.cpp'), '-o', str(binary)])
        self.assertEqual(code, 0, text)
        code, text = run([str(binary)], 30)
        self.assertEqual(code, 0, text)
        self.assertIn('tone pitch service passed', text)

    def test_note_source_in_press(self):
        # tests/fixtures/player_source.cpp: the fixture player's generated adapter, its press
        # reading each source the stub writes, every other Controls reading OtherNote.
        from machine_fixtures import fixture
        m = fixture('probetones')
        adapters.generate_player_object(self.root, replace(m, display='stock'))
        (self.root / 'Stock.hpp').write_text(LIFE_STOCK, encoding='utf-8')
        (self.root / 'player.cpp').write_bytes(Path(m.source('player.cpp')).read_bytes())
        binary = self.root / 'source.exe'
        code, text = run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *native.own_unit_defines(m),
                          '-I' + str(self.root), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                          str(ROOT / 'tests/fixtures/player_source.cpp'), '-o', str(binary)])
        self.assertEqual(code, 0, text)
        code, text = run([str(binary)], 30)
        self.assertEqual(code, 0, text)
        self.assertIn('player note source passed', text)

    def test_the_tone_stubs_read_and_replay_as_documented(self):
        stub = (PLATFORM / 'player/tone_pitch_hooks.s').read_text(encoding='utf-8') + \
            (PLATFORM / 'player/tone_voices_hooks.s').read_text(encoding='utf-8')

        def body(name):
            text = stub[stub.index(name + ':\n'):stub.index('.size ' + name)]
            return [line.split('/*')[0].strip() for line in text.splitlines()[1:] if line.split('/*')[0].strip()]
        self.assertEqual(body('sdk_tone_start_hook'), [
            'P0.H = sdk_tone_stepping;', 'P0.L = sdk_tone_stepping;', 'P0 = [P0];', 'CC = P0 == 0;',
            'IF CC JUMP .Ltone_stock;', 'R3 = B [P5 + 2] (X);', 'CC = R3 == 0;', 'IF CC JUMP .Ltone_stock;',
            'P0.H = sdk_tone_due;', 'P0.L = sdk_tone_due;', 'B [P0] = R3;', 'JUMP.L sdk_tone_start;',
            '.Ltone_stock:', 'P0.H = stock_8d595738;', 'P0.L = stock_8d595738;', 'JUMP (P0);'])
        # The kind at message + 2; the replaced bundle's R0 and P5 and the exit after it.
        self.assertEqual(body('sdk_tone_receive_hook'), [
            'R0 = B [P5 + 2] (Z);', 'R1 = 0x9a (Z);', 'CC = R0 == R1;', 'IF !CC JUMP .Lreceive_none;',
            'R0 = P5;', 'CALL sdk_tone_receive;', 'R0 = 1;', 'JUMP .Lreceive_exit;', '.Lreceive_none:',
            'R0 = 0;', '.Lreceive_exit:', 'P5 = [SP + 0x18];', 'UNLINK;', 'RTS;'])

    def test_the_source_stub_decides_as_documented(self):
        # The stub's decision, as the docs give it: source 0 is the pattern's, source 1 without an
        # event the OP-XY's keyboard, with one MIDI in, anything else other. It reads note start's
        # frame, writes one byte and goes on to stock's call with the registers stock set.
        stub = (PLATFORM / 'player/player_source_hooks.s').read_text(encoding='utf-8')
        body = stub[stub.index('sdk_player_source_call:\n'):stub.index('.size sdk_player_source_call')]
        lines = [line.split('/*')[0].strip() for line in body.splitlines()[1:]]
        self.assertEqual([line for line in lines if line], [
            'P0 = [FP + 0x24];', 'P1 = [FP + 0x34];', 'R3 = 0;', 'CC = P0 == 0;', 'IF CC JUMP .Lsource_store;',
            'R3 = 3;', 'CC = P0 == 1;', 'IF !CC JUMP .Lsource_store;', 'R3 = 1;', 'CC = P1 == 0;',
            'IF CC JUMP .Lsource_store;', 'R3 = 2;', '.Lsource_store:', 'P0.H = sdk_player_note_source;',
            'P0.L = sdk_player_note_source;', 'B [P0] = R3;', 'P0.H = stock_8d57ede0;', 'P0.L = stock_8d57ede0;', 'JUMP (P0);'])


@unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS not supplied')
class StockBytes(unittest.TestCase):
    def setUp(self):
        from tooling.formats import sha
        self.data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(self.data), config()['stock_sha256'])
        self.blocks = ldr(self.data)

    def at(self, address, size):
        offset = mapped_offset(self.blocks, address, size)
        return self.data[offset:offset + size]

    def test_every_hook_site_holds_its_reviewed_bytes(self):
        from tooling.firmware import decode_branch
        for address, _symbol, _service, length, before in HOOKS:
            self.assertEqual(self.at(int(address, 16), length).hex(), before, address)
        calls = {0x8d595b6e: 0x8d57ede0, 0x8d57d6c8: 0x8d595738, 0x8d50e954: 0x8d51ddc4,
                 0x8d51abf6: 0x8d51a6d2, 0x8d51ac7e: 0x8d51a6d2, 0x8d51acf4: 0x8d51a6d2,
                 0x8d51adf2: 0x8d51aa70, 0x8d51aed6: 0x8d51aa70}
        for site, target in calls.items():
            self.assertEqual(decode_branch(site, self.at(site, 4)), (target, True), hex(site))

    def test_note_start_frame_and_the_player_call(self):
        # Note start: LINK 0x4c, so its eighth argument (source) is [FP + 0x24] and its twelfth
        # (event) [FP + 0x34]. Its call of the player's note-on passes (track, note, velocity,
        # source == 1): R2 from velocity, R1 from note.
        self.assertEqual(self.at(0x8d595738, 4).hex(), '00e81300')  # LINK 0x4c
        self.assertEqual(self.at(0x8d57ede0, 4)[:2].hex(), '00e8')  # the player call's own LINK

    def test_maestro_tone_start_and_the_receiver(self):
        import struct
        # The receiver's kind table: 0x98 + n at 0x840ab380 + 4n; the service's kind (0x9a) goes
        # to the no-handler exit the receive hook replaces, as stock's other unused kinds do.
        def entry(kind):
            return struct.unpack('<I', self.at(0x840ab380 + 4 * (kind - 0x98), 4))[0]
        self.assertEqual(entry(0x98), 0x8d5b12a6)  # a note-on's handler
        self.assertEqual(entry(0x9a), 0x8d5b1298)
        self.assertEqual(entry(0x9b), 0x8d5b1298)
        # After the replaced bundle (R0 = 0 || P5 = [SP + 0x18]): UNLINK; RTS, which the hook repeats.
        self.assertEqual(self.at(0x8d5b12a0, 6).hex(), '01e800001000')
        # The receiver reads the kind at message + 2 and hands handlers message + 4.
        self.assertEqual(self.at(0x8d5b127e, 4).hex(), 'abe40200')  # R3 = B[P5 + 2] (Z)
        # Maestro's tone start (8d57d5e8): P5 = record + 4, the first tone's pitch byte
        # (PlayerTone: delay, pitch, velocity, spare), and + 8 a tone; note start's pitch comes
        # from B[P5], so at its call B[P5 + 2] is that tone's first spare byte.
        self.assertEqual(self.at(0x8d57d60a, 4).hex(), '6c32256c')  # P5 = P4; P5 += 4
        self.assertEqual(self.at(0x8d57d626, 2).hex(), '456c')      # P5 += 8
        self.assertEqual(self.at(0x8d57d6a2, 8).hex(), '03c8001830b22a99')  # ... || R2 = B[P5] (Z)
        self.assertEqual(self.at(0x8d57d6cc, 2).hex(), 'ab2f')      # back to the next tone
        # Note start passes its source and event slots to nothing but its reads: the player
        # call's source test, R3 = [FP + 0x24], CC = R3 == 1.
        self.assertEqual(self.at(0x8d595b58, 10).hex(), '03c800187ba238a10b0c')
        # A legato retune computes the new key's pitch (R1 = its key, CALL 8d51aa70) before the
        # voice takes the key (back at 8d51ada4: R3 = the key, then B[P5 + 0x50] = R3); a voice's
        # start passes the key it holds (R1 = B[P4 + 0x50]).
        self.assertEqual(self.at(0x8d51adf0, 8).hex(), '71a3ffe33ffed72f')
        self.assertEqual(self.at(0x8d51ada4, 14).hex(), '04cc0942' '73a30000' '0a60' 'abe65000')
        self.assertEqual(self.at(0x8d51aec4, 4).hex(), 'a1e45000')
        # The renderer's own recompute (not hooked): R2 = 1; R1 = B[P1 + 0x50], the key the
        # voice holds; an absolute CALL 8d51aa70, which the target setter's fallback covers.
        self.assertEqual(self.at(0x11a09f18, 14).hex(), '0a6089e45000' '00de518d70aa0000')
        # The per-voice offsets are indexed by the wrapper's number: the voice manager builds 27
        # wrappers (R6 = 0x1b at 8d51c6dc) and the constructor stores its number argument in the
        # wrapper's byte 0 (P1 = R0 ... B[P1] = R1 at 8d51c552).
        self.assertEqual(self.at(0x8d51c6dc, 2).hex(), 'de60')
        self.assertEqual(self.at(0x8d51c546, 2).hex(), '0832')
        self.assertEqual(self.at(0x8d51c552, 2).hex(), '099a')
        # A voice's start calls the engine factory with the wrapper's number (R2 = B[P4] in the
        # bundle at 8d51aea8; P4 is the wrapper) at 8d51aeb6, before the hooked pitch call at
        # 8d51aed6: an SDK kit's owner is that number plus one, and its entry is written before
        # its start and first render.
        from tooling.firmware import decode_branch
        self.assertEqual(self.at(0x8d51aea8, 8).hex(), '04cc2902f0b02299')
        self.assertEqual(decode_branch(0x8d51aeb6, self.at(0x8d51aeb6, 4)), (0x8d506e92, True))
        self.assertLess(0x8d51aeb6, 0x8d51aed6)

if __name__ == '__main__':
    unittest.main()
