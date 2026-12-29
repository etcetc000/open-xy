"""Project companions: what each saved machine number meant, by machine ID."""
from tooling import platform_files
import base64
import json
import zlib
import os
import re
import shutil
import struct
from pathlib import Path
import subprocess
import tempfile
import unittest
from platform_fixture import PROJECT_UNITS, copy_unit

from tooling.machines import LAYOUT_FORMAT
from tooling import native, projects
from tooling.adapters import generate_project_companion_table
from tooling.pipeline import ROOT, config
from machine_fixtures import NAMES, fixture
from tooling.projects import (FALLBACK, LIMIT, MACHINE_LIMIT, MACHINES, aux_kept, binding, canonical, companion,
                              companion_path, kept_data, main, parse, saved_numbers, translation)
from tooling.language import PORTABLE_STD

PROJECT = bytes(range(256)) * 4
SAVED = {'karplus': {'engine': 36, 'page': 84}, 'pingpong': {'effect': 40, 'page': 21},
         'timestretch': {'engine': 35, 'page': 7}}


def edited(document, **changes):
    return json.dumps(dict(document, **changes)).encode()


class Companions(unittest.TestCase):
    def test_round_trip_gives_the_saving_layout(self):
        document = parse(companion(PROJECT, SAVED))
        self.assertEqual(saved_numbers(document, PROJECT), SAVED)
        self.assertEqual(document['sections'][MACHINES]['profile'], config()['id'])

    def test_player_layout_keeps_separate_player_state(self):
        layout = dict(SAVED, sequencer={'player': 21, 'page': 201})
        previous = parse(companion(PROJECT, SAVED))
        tracks = {'0': {'player': 'sequencer', 'state': 'AQID'}}
        previous['sections'][projects.PLAYERS] = {'version': 1, 'tracks': tracks}
        saved = parse(companion(PROJECT, layout, previous))
        self.assertEqual(saved_numbers(saved, PROJECT), SAVED)
        self.assertEqual(projects.player_states(saved, PROJECT), {0: ('sequencer', bytes([1, 2, 3]))})
        with self.assertRaisesRegex(ValueError, 'invalid numbers'):
            companion(PROJECT, dict(SAVED, sequencer={'player': 21}))

    def test_a_boolean_version_is_no_version(self):
        # The firmware reads `true` as no number (Parser::natural), so neither section applies there.
        document = parse(companion(PROJECT, SAVED))
        document['sections'][projects.PLAYERS] = {'version': True, 'tracks': {'0': {'player': 'sequencer', 'state': 'AQID'}}}
        self.assertEqual(projects.player_states(document, PROJECT), {})
        self.assertEqual(projects.named_players(document, PROJECT), {})
        document['sections'][projects.PLAYER_TYPES] = {'version': True, 'profile': config()['id'], 'players': {'sequencer': 21}}
        self.assertIsNone(projects.saved_player_types(document, PROJECT))
        document['sections'][projects.PLAYER_TYPES]['version'] = 1
        self.assertEqual(projects.saved_player_types(document, PROJECT), {'sequencer': 21})

    def test_writers_emit_one_canonical_form(self):
        raw = companion(PROJECT, SAVED)
        self.assertEqual(raw, companion(PROJECT, dict(reversed(SAVED.items()))))
        self.assertEqual(raw, canonical(json.loads(raw)))
        self.assertTrue(raw.endswith(b'}\n') and b'\r' not in raw)
        self.assertGreater(raw.count(b'\n'), 20, 'one value per line')

    def test_project_saved_since_is_read_as_saved(self):
        # Stock, or firmware without companions, rewrote the project after the companion.
        document = parse(companion(PROJECT, SAVED))
        self.assertIsNone(saved_numbers(document, PROJECT + b'\0'))
        self.assertIsNone(saved_numbers(document, bytes(reversed(PROJECT))))

    def test_other_firmware_or_unknown_section_versions_are_ignored(self):
        document = parse(companion(PROJECT, SAVED, profile='opxy-9.9.9'))
        self.assertIsNone(saved_numbers(document, PROJECT))
        document = json.loads(companion(PROJECT, SAVED))
        document['sections'][MACHINES] = {'version': 2, 'anything': True}
        self.assertIsNone(saved_numbers(parse(json.dumps(document).encode()), PROJECT))

    def test_unknown_keys_and_sections_are_ignored_and_kept_while_they_apply(self):
        document = json.loads(companion(PROJECT, SAVED))
        document['written'] = 'later field'
        document['sections']['someone.tuning'] = {'version': 3, 'scale': [0, 2, 4]}
        previous = parse(json.dumps(document).encode())
        self.assertEqual(saved_numbers(previous, PROJECT), SAVED)
        kept = parse(companion(PROJECT, {'karplus': {'engine': 37, 'page': 85}}, previous))
        self.assertEqual(kept['sections']['someone.tuning'], {'version': 3, 'scale': [0, 2, 4]})
        dropped = parse(companion(PROJECT + b'!', SAVED, previous))
        self.assertEqual(set(dropped['sections']), {MACHINES})

    def test_invalid_companions_are_refused_whole(self):
        document = json.loads(companion(PROJECT, SAVED))
        for raw in (b'not json', b'[]', edited(document, format='other'), edited(document, version=2),
                    edited(document, version=0), edited(document, project={'bytes': 1, 'crc32': 'XYZ'}),
                    edited(document, sections={'nodot': {'version': 1}}),
                    edited(document, sections={'a.b': {'version': '1'}}),
                    edited(document, sections={MACHINES: {'version': 1, 'profile': 'x', 'machines': {'k': {'engine': 1}}}}),
                    b' ' * (LIMIT + 1)):
            with self.subTest(raw=raw[:40]), self.assertRaises(ValueError):
                parse(raw)

    def test_translation_follows_machine_ids(self):
        here = {'karplus': {'engine': 41, 'page': 90}, 'pingpong': {'effect': 40, 'page': 21}}
        self.assertEqual(translation(SAVED, here), {
            ('engine', 36): 41, ('page', 84): 90,   # renumbered in this layout
            ('effect', 40): 40,                     # same number
            ('engine', 35): None, ('page', 7): None,  # not installed here
        })

    def test_command_writes_and_checks_beside_each_project(self):
        with tempfile.TemporaryDirectory() as directory:
            project, layout = Path(directory) / 'song.xy', Path(directory) / 'layout.json'
            project.write_bytes(PROJECT)
            layout.write_text(json.dumps({'format': LAYOUT_FORMAT, 'profile': config()['id'], 'machines': SAVED}))
            self.assertEqual(main(['write', '--layout', str(layout), str(project)]), 0)
            self.assertEqual(companion_path(project), Path(directory) / 'song.oxy')
            self.assertEqual(saved_numbers(parse(companion_path(project).read_bytes()), PROJECT), SAVED)
            self.assertEqual(main(['check', str(project)]), 0)



def own_home(raw, project):
    """What companion() takes as home for one the firmware wrote: this project's path, and the stamp it drew."""
    section = parse(raw)['sections']['open-xy.control']
    assert base64.b64decode(section['home']).decode() == str(project)
    return str(project), int(section['home-stamp'], 16)


def host_writer(folder, fixture='project_companion.cpp', flags=()):
    """The real firmware writer and reader built for the host, its stock file calls on host stdio."""
    from test_sample_services import HOST_CXX
    platform = ROOT / 'sdk/platform/opxy-1.2.1'
    stock = (platform / platform_files.relative('Stock.hpp')).read_text(encoding='utf-8')
    stock = stock.replace('typedef __UINTPTR_TYPE__ Address;', 'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
    for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
        stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                              'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
    (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
    for name in ('ProjectCompanion.cpp', 'TrackControlProject.cpp', 'ProjectFiles.hpp', 'FileDelete.hpp', *PROJECT_UNITS,
                 'PlayerProject.cpp', 'PlayerLoops.cpp', 'PlayerGlobal.cpp'):
        copy_unit(folder, name)
    # Use the SDK's host implementation of InterruptsMasked in all included units.
    binary = folder / (Path(fixture).stem + ('.exe' if os.name == 'nt' else ''))
    result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(folder),
                             '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                             '-I' + str(ROOT / 'tests/fixtures'), *flags,
                             str(ROOT / 'tests/fixtures' / fixture), str(folder / 'ProjectZip.cpp'), '-o', str(binary)],
                            capture_output=True, text=True, timeout=120)
    if result.returncode:
        raise AssertionError(result.stdout + result.stderr)
    return binary


def player_bytes(seed, count):
    """What the fixture's player saves (tests/fixtures/player_project.cpp place)."""
    return bytes((seed + i * 7) & 255 for i in range(4, 4 + count))


def player_sum(data):
    total = 0
    for b in data:
        total = (total * 31 + b) & 0xffffffff
    return total


class PlayerProjectState(unittest.TestCase):
    """Players' project state (SDK 1.41): the real companion writer and reader with the real
    player_project service (tests/fixtures/player_project.cpp)."""

    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='players-')
        cls.binary = host_writer(Path(cls.folder.name), 'player_project.cpp')

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='players-song-')
        self.addCleanup(self.temp.cleanup)
        self.song = Path(self.temp.name) / 'song.xy'

    def save(self):
        self.assertEqual(subprocess.run([str(self.binary), 'save', str(self.song)], timeout=30).returncode, 0)
        return json.loads(self.song.with_suffix('.oxy').read_text(encoding='utf-8'))

    def load(self, *extra):
        result = subprocess.run([str(self.binary), 'load', str(self.song), *extra], capture_output=True, text=True,
                                timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.splitlines()

    def rewrite(self, document):
        self.song.with_suffix('.oxy').write_text(json.dumps(document, indent=2, sort_keys=True) + '\n', encoding='utf-8')

    NONE = ['0:none', '1:none', '2:none', '3:none', '5:none', 'again:none']

    def test_each_track_saves_its_players_bytes_whole_or_not_at_all(self):
        document = self.save()
        raw = self.song.with_suffix('.oxy').read_bytes()
        parsed = projects.parse(raw)
        # Track 0's 300 bytes and track 5's full 1024; track 1's answer of 2000 is too large and
        # track 3's 0 is nothing: neither is listed, nor beta's track, which keeps none.
        self.assertEqual(projects.player_states(parsed, self.song.read_bytes()),
                         {0: ('alpha', player_bytes(1, 300)), 5: ('gamma', player_bytes(5, 1024))})
        self.assertEqual(sorted(document['sections']), ['open-xy.machines', 'open-xy.players'])
        self.assertEqual(document['sections']['open-xy.players']['version'], 1)
        # The canonical form: sorted keys, two-space indentation, a final newline.
        self.assertEqual(raw.decode('utf-8'), json.dumps(document, indent=2, sort_keys=True) + '\n')

    def run_fixture(self, *args):
        result = subprocess.run([str(self.binary), *args], capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def test_a_player_inside_a_change_of_its_state_keeps_the_bytes_last_saved(self):
        # Track 0's writing count stays odd through the second save (the sequencer inside a
        # change the GUI waits on in vain) after its State changed: the first save's bytes
        # stay, never a half-changed copy; gamma's are saved again.
        self.run_fixture('save', str(self.song), 'busy')
        parsed = projects.parse(self.song.with_suffix('.oxy').read_bytes())
        self.assertEqual(projects.player_states(parsed, self.song.read_bytes()),
                         {0: ('alpha', player_bytes(1, 300)), 5: ('gamma', player_bytes(5, 1024))})
        # With nothing saved before, the track is left out.
        self.run_fixture('save', str(self.song), 'busy-first')
        parsed = projects.parse(self.song.with_suffix('.oxy').read_bytes())
        self.assertEqual(projects.player_states(parsed, self.song.read_bytes()), {5: ('gamma', player_bytes(5, 1024))})

    def test_the_copy_is_whole_whatever_the_sequencer_does_in_its_middle(self):
        # One core, as on the device: the sequencer runs whole at a chosen point of the copy.
        # A copy kept is one whole State, the latest; a rebuild (even one whose factory writes
        # the count back) is seen, and another player on the track refuses the copy.
        self.assertEqual(self.run_fixture('copies'), [
            'still:kept:7',
            'change0:kept:8', 'change1:kept:8', 'change2:kept:8', 'change3:kept:8',
            'changing:refused',
            'odd:refused',
            'rebuild:kept:8', 'rebuild0:kept:8', 'rebuilt:kept:8',
            'swap:refused', 'swapped:refused',
        ])

    def test_size_covers_the_longest_section(self):
        # Eight tracks, the longest ID, the full size: size() is exactly what is written.
        out = Path(self.temp.name) / 'section.txt'
        line, = self.run_fixture('full', str(out))
        written, size = (int(part.split(':')[1]) for part in line.split())
        self.assertEqual(written, out.stat().st_size)
        self.assertLessEqual(written, size)
        self.assertEqual(size, 77 + 8 * 1455)
        self.assertEqual(written, size)

    def test_a_refused_load_does_not_reach_the_next_project_in_its_buffer(self):
        # Stock refused the load after reading it, and the buffer holds another project when
        # it is published: nothing is restored.
        self.save()
        self.assertEqual(self.load('moved'), self.NONE)

    def test_a_load_gives_the_saved_bytes_to_each_tracks_next_build_once(self):
        self.save()
        self.assertEqual(self.load(), ['0:alpha:300:%d' % player_sum(player_bytes(1, 300)), '1:none', '2:none',
                                       '3:none', '5:gamma:1024:%d' % player_sum(player_bytes(5, 1024)), 'again:none'])

    def test_another_project_published_gets_nothing(self):
        self.save()
        self.assertEqual(self.load('other'), self.NONE)

    def test_a_project_without_the_section_or_whose_companion_does_not_match_gets_nothing(self):
        document = self.save()
        del document['sections']['open-xy.players']
        self.rewrite(document)
        self.assertEqual(self.load(), self.NONE)
        document = self.save()
        with self.song.open('ab') as f:
            f.write(b'\0')  # saved since by stock: the companion no longer describes it
        self.assertEqual(self.load(), self.NONE)

    def test_entries_beyond_the_limit_or_invalid_are_dropped_and_the_rest_kept(self):
        document = self.save()
        tracks = document['sections']['open-xy.players']['tracks']
        full = tracks['5']
        tracks['0'] = {'player': 'alpha', 'state': base64.b64encode(bytes(1025)).decode()}  # one byte over
        tracks['1'] = {'player': 'alpha', 'state': 'not base64!'}
        tracks['2'] = {'player': 'unknown', 'state': base64.b64encode(b'x').decode()}
        tracks['3'] = {'player': 'alpha', 'state': ''}
        tracks['9'] = full
        self.rewrite(document)
        self.assertEqual(self.load(), ['0:none', '1:none', '2:none', '3:none',
                                       '5:gamma:1024:%d' % player_sum(player_bytes(5, 1024)), 'again:none'])
        self.assertEqual(projects.player_states(projects.parse(self.song.with_suffix('.oxy').read_bytes()),
                                                self.song.read_bytes()),
                         {2: ('unknown', b'x'), 5: ('gamma', player_bytes(5, 1024))})
        document['sections']['open-xy.players']['version'] = 2  # a newer version: nothing
        self.rewrite(document)
        self.assertEqual(self.load(), self.NONE)

    def kept_words(self):
        return ':'.join(str((k + 1) << 16) for k in range(8))

    def test_kept_copies_of_other_players_go_with_the_project_and_come_back(self):
        # Kept copies: track 0 keeps gamma (state and words) and delta (words); track 4, alpha
        # (state at full size) and gamma (an answer too large: only its words).
        self.run_fixture('kept', 'save', str(self.song))
        raw = self.song.with_suffix('.oxy').read_bytes()
        document = json.loads(raw)
        self.assertEqual(raw.decode('utf-8'), json.dumps(document, indent=2, sort_keys=True) + '\n')
        section = document['sections']['open-xy.players']
        words = base64.b64encode(b''.join(((k + 1) << 16).to_bytes(4, 'little') for k in range(8))).decode()
        self.assertEqual(section['kept'], {
            '0': {'gamma': {'state': base64.b64encode(player_bytes(9, 40)).decode(), 'words': words},
                  'longest-machine': {'words': words}},
            '4': {'alpha': {'state': base64.b64encode(player_bytes(11, 1024)).decode()},
                  'gamma': {'words': words}},
        })
        self.assertEqual(section['tracks'], {'0': {'player': 'alpha', 'state': base64.b64encode(player_bytes(1, 300)).decode()}})
        self.assertEqual(self.run_fixture('kept', 'load', str(self.song)), [
            '0:gamma:state:40:%d' % player_sum(player_bytes(9, 40)),
            '0:gamma:words:' + self.kept_words(),
            # delta's ID has a hyphen, which no machine ID has: the reader leaves it out.
            '4:alpha:state:1024:%d' % player_sum(player_bytes(11, 1024)),
            '4:gamma:words:' + self.kept_words(),
        ])
        # Published for another project: nothing installed.
        self.assertEqual(self.run_fixture('kept', 'load', str(self.song), 'other'), [])
        # Invalid copies are left out whole, the rest installed.
        kept = section['kept']
        kept['0']['gamma']['words'] = base64.b64encode(bytes(31)).decode()  # not eight words
        kept['4']['alpha']['state'] = base64.b64encode(bytes(1025)).decode()  # over the limit
        kept['4']['unknown'] = {'words': words}
        kept['9'] = {'gamma': {'words': words}}
        kept['0']['longest-machine'] = {}
        self.rewrite(document)
        # An ID given twice counts once, its last value deciding (as Python's json reads it).
        text = self.song.with_suffix('.oxy').read_text(encoding='utf-8')
        twice = text.replace('"4": {', '"4": {"gamma": {"state": "%s"},' % base64.b64encode(b'old').decode(), 1)
        self.assertNotEqual(twice, text)
        self.song.with_suffix('.oxy').write_text(twice, encoding='utf-8')
        self.assertEqual(self.run_fixture('kept', 'load', str(self.song)), ['4:gamma:words:' + self.kept_words()])
        # The reference reader still reads the tracks' entries beside the kept object.
        self.assertEqual(projects.player_states(projects.parse(self.song.with_suffix('.oxy').read_bytes()),
                                                self.song.read_bytes()), {0: ('alpha', player_bytes(1, 300))})

    def test_kept_copies_take_only_the_room_given(self):
        # room() measures exactly what write() then puts; a copy that does not fit is left out
        # whole, and with no room none is written, the section then the tracks' alone.
        cwd = self.temp.name
        def run(room):
            result = subprocess.run([str(self.binary), 'kept', 'room', str(room)], capture_output=True, text=True,
                                    timeout=30, cwd=cwd)
            self.assertEqual(result.returncode, 0, result.stderr)
            parts = dict(part.split(':') for part in result.stdout.split())
            return int(parts['room']), int(parts['written']), int(parts['size'])
        room, written, size = run(100000)
        whole = room
        self.assertGreater(room, 1500)
        self.assertLessEqual(written, size + room)
        self.assertEqual(json.loads('{' + (Path(cwd) / 'kept-room.txt').read_text()[1:] + '}')['open-xy.players']['kept'].keys(), {'0', '4'})
        room, written, size = run(whole - 1)  # track 4's gamma, the last, no longer fits
        self.assertLess(room, whole - 1)
        self.assertLessEqual(written, size + room)
        section = json.loads('{' + (Path(cwd) / 'kept-room.txt').read_text()[1:] + '}')['open-xy.players']
        self.assertEqual(sorted(section['kept']['4']), ['alpha'])
        self.assertEqual(sorted(section['kept']['0']), ['gamma', 'longest-machine'])
        room, written, size = run(0)
        self.assertEqual(room, 0)
        section = json.loads('{' + (Path(cwd) / 'kept-room.txt').read_text()[1:] + '}')['open-xy.players']
        self.assertNotIn('kept', section)
        self.assertLessEqual(written, size)

    def test_the_reader_takes_what_the_firmware_takes(self):
        # Data after '=' padding is refused by both; a section without a version gives nothing.
        document = self.save()
        tracks = document['sections']['open-xy.players']['tracks']
        tracks['0'] = {'player': 'alpha', 'state': 'AA==AAAA'}
        tracks['1'] = {'player': 'alpha', 'state': 'AAA='}
        self.rewrite(document)
        self.assertEqual(self.load()[:2], ['0:none', '1:alpha:2:0'])
        states = projects.player_states(projects.parse(self.song.with_suffix('.oxy').read_bytes()), self.song.read_bytes())
        self.assertNotIn(0, states)
        self.assertEqual(states[1], ('alpha', bytes(2)))
        parsed = projects.parse(self.song.with_suffix('.oxy').read_bytes())
        del document['sections']['open-xy.players']['version']
        self.rewrite(document)
        self.assertEqual(self.load(), self.NONE)
        # parse() refuses such a section; given one anyway, the reader keeps nothing.
        del parsed['sections']['open-xy.players']['version']
        self.assertEqual(projects.player_states(parsed, self.song.read_bytes()), {})



# alpha declares 2000 bytes of room (resources.projectStateBytes, SDK 1.44); gamma and the others keep 1024.
ROOM_FLAGS = ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(alpha,2000)', '-DFIXTURE_ALPHA_ROOM=2000')
ROOMS = {'alpha': 2000}


class PlayerProjectRoom(unittest.TestCase):
    """A player declaring more room than the default (resources.projectStateBytes, SDK 1.44): the
    player_project unit compiled as tooling/native.py project_state_sizes compiles it. That player's
    save gets its room and its bytes up to it come back; every other player in the same build is
    still given, and read back, 1024 at most (tests/fixtures/player_project.cpp)."""

    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='players-room-')
        cls.binary = host_writer(Path(cls.folder.name), 'player_project.cpp', ROOM_FLAGS)

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='players-room-song-')
        self.addCleanup(self.temp.cleanup)
        self.song = Path(self.temp.name) / 'song.xy'

    def run_fixture(self, *args):
        result = subprocess.run([str(self.binary), *args], capture_output=True, text=True, timeout=30,
                                cwd=self.temp.name)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def states(self):
        return projects.player_states(projects.parse(self.song.with_suffix('.oxy').read_bytes()),
                                      self.song.read_bytes(), ROOMS)

    def rewrite(self, document):
        self.song.with_suffix('.oxy').write_text(json.dumps(document, indent=2, sort_keys=True) + '\n', encoding='utf-8')

    def test_the_declaring_player_saves_and_loads_up_to_its_room(self):
        # Track 1's alpha answers 2000: within its room now, saved whole and given back.
        self.run_fixture('save', str(self.song))
        self.assertEqual(self.states(), {0: ('alpha', player_bytes(1, 300)), 1: ('alpha', player_bytes(2, 2000)),
                                         5: ('gamma', player_bytes(5, 1024))})
        # A reader without alpha's room takes what a build without the option takes.
        self.assertNotIn(1, projects.player_states(projects.parse(self.song.with_suffix('.oxy').read_bytes()),
                                                   self.song.read_bytes()))
        self.assertEqual(self.run_fixture('load', str(self.song)), [
            '0:alpha:300:%d' % player_sum(player_bytes(1, 300)), '1:alpha:2000:%d' % player_sum(player_bytes(2, 2000)),
            '2:none', '3:none', '5:gamma:1024:%d' % player_sum(player_bytes(5, 1024)), 'again:none'])

    def test_every_other_player_keeps_the_default_room(self):
        # gamma is given 1024 in the same build: more is refused on save and on load.
        self.run_fixture('save', str(self.song))
        document = json.loads(self.song.with_suffix('.oxy').read_text(encoding='utf-8'))
        tracks = document['sections']['open-xy.players']['tracks']
        tracks['0'] = {'player': 'alpha', 'state': base64.b64encode(bytes(2001)).decode()}  # one byte over its room
        tracks['5'] = {'player': 'gamma', 'state': base64.b64encode(bytes(1025)).decode()}  # over the default
        self.rewrite(document)
        self.assertEqual(self.run_fixture('load', str(self.song)), [
            '0:none', '1:alpha:2000:%d' % player_sum(player_bytes(2, 2000)), '2:none', '3:none', '5:none', 'again:none'])
        self.assertEqual(self.states(), {1: ('alpha', player_bytes(2, 2000))})
        # Kept copies: gamma's answer of 2000 is still too large (its words alone go), alpha's 1024 goes whole.
        self.run_fixture('kept', 'save', str(self.song))
        document = json.loads(self.song.with_suffix('.oxy').read_text(encoding='utf-8'))
        kept = document['sections']['open-xy.players']['kept']
        self.assertEqual(sorted(kept['4']['gamma']), ['words'])
        self.assertEqual(base64.b64decode(kept['4']['alpha']['state']), player_bytes(11, 1024))
        # A kept alpha of its full room comes back; a kept gamma over the default is left out whole.
        kept['4']['alpha']['state'] = base64.b64encode(player_bytes(11, 2000)).decode()
        kept['4']['gamma']['state'] = base64.b64encode(bytes(1025)).decode()
        self.rewrite(document)
        lines = self.run_fixture('kept', 'load', str(self.song))
        self.assertIn('4:alpha:state:2000:%d' % player_sum(player_bytes(11, 2000)), lines)
        self.assertEqual([line for line in lines if line.startswith('4:gamma')], [])

    def test_size_covers_each_tracks_room(self):
        # Two tracks of alpha at its full room and six of the longest ID at 1024: size() counts each
        # track's saved bytes and ID, exactly what the section writes.
        out = Path(self.temp.name) / 'section.txt'
        line, = self.run_fixture('full', str(out), '2', '2000')
        written, size = (int(part.split(':')[1]) for part in line.split())
        self.assertEqual(written, out.stat().st_size)
        self.assertEqual(size, 77 + 2 * (1455 - 1368 + 2668 - (15 - len('alpha'))) + 6 * 1455)
        self.assertEqual(written, size)
        line, = self.run_fixture('full', str(out))
        self.assertEqual(line, 'written:%d size:%d' % (77 + 8 * 1455, 77 + 8 * 1455))


class PlayerProjectLoadedRoom(unittest.TestCase):
    """A player loaded from its file (OPXY_PLAYER_PROJECT_LOADED, loadable/LoadRooms.hpp): its room is the loader's,
    or, when the loader has none for it, its track's entry and its kept copies are spilled and written again as they
    came (tests/fixtures/player_project.cpp `big`). A project a build with the player built in saved reads the same."""

    BUILT_IN = ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(alpha,3000)', '-DFIXTURE_ALPHA_ROOM=3000')
    LOADED = ('-DOPXY_PLAYER_PROJECT_LOADED=1',)

    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='players-loaded-')
        root = Path(cls.folder.name)
        (root / 'built').mkdir()
        (root / 'loaded').mkdir()
        cls.built = host_writer(root / 'built', 'player_project.cpp', cls.BUILT_IN)
        cls.loaded = host_writer(root / 'loaded', 'player_project.cpp', cls.LOADED)

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='players-loaded-song-')
        self.addCleanup(self.temp.cleanup)
        self.song = self.path('song.xy')
        self.run_fixture(self.built, 'big', 'save', str(self.song))

    def path(self, name):
        return Path(self.temp.name) / name

    def run_fixture(self, binary, *args):
        result = subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=30, cwd=self.temp.name)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def players(self, song):
        """Track 0's entry and the kept alpha copies on tracks 4 and 5 (state and words), as saved (base64)."""
        document = projects.parse(song.with_suffix('.oxy').read_bytes())
        section = document['sections'].get(projects.PLAYERS)
        if section is None and projects.part_status(document, song) == 'ok':
            section = json.loads(projects.part_path(song).read_bytes())['sections'][projects.PLAYERS]
        section = section or {}
        entry = section.get('tracks', {}).get('0', {})
        kept = {track: section.get('kept', {}).get(track, {}).get('alpha') for track in ('4', '5')}
        return (entry.get('player'), entry.get('state')), kept

    def test_a_loaded_player_reads_what_a_built_in_one_does(self):
        built = self.run_fixture(self.built, 'big', 'load', str(self.song))
        self.assertEqual(built[0].split(':')[:3], ['0', 'alpha', '3000'])
        self.assertEqual([line.split(':')[:2] for line in built[1:]], [['kept4', '2500'], ['kept5', '3000']])
        # Its room grows from the service's buffers as the entry and the kept copies pass 1024 bytes, and the staged
        # copies are installed from the room.
        loaded = self.run_fixture(self.loaded, 'big', 'load', str(self.song), 'room', str(self.path('again.xy')))
        self.assertEqual(loaded[:3], built)
        self.assertEqual(loaded[3], 'refused:0 spills:0 blocks:0')
        self.assertEqual(self.players(self.path('again.xy')), self.players(self.song))

    def test_without_a_room_the_bytes_are_kept_as_they_came(self):
        # No room for it (the heap refused it, or its file is missing): the entry and each kept copy are spilled, given
        # to no load (the stand-in cannot hold them; a kept copy keeps its words) and saved again whole, twice over.
        for case, refused in (('nomem', 3), ('unknown', 0)):  # the room asked for once by the entry and each copy
            with self.subTest(case):
                first, second = self.path(case + '1.xy'), self.path(case + '2.xy')
                lines = self.run_fixture(self.loaded, 'big', 'load', str(self.song), case, str(first))
                self.assertEqual(lines[:3], ['0:none', 'kept4:0:0:-1', 'kept5:0:0:524288'])
                self.assertEqual(lines[3], f'refused:{refused} spills:6 blocks:3')  # 2048 bytes then 3072, each
                self.run_fixture(self.loaded, 'big', 'load', str(first), case, str(second))
                self.assertEqual(self.players(first), self.players(self.song))
                self.assertEqual(self.players(second), self.players(self.song))
                # Back where the player has its room, each copy loads on its own track.
                built = self.run_fixture(self.built, 'big', 'load', str(self.song))
                self.assertEqual(self.run_fixture(self.built, 'big', 'load', str(second)), built)

    def test_a_project_switch_gives_the_blocks_back(self):
        # Spilled for a project stock then refused, they are given back at its publication; installed for the open
        # project, they go with it when another opens, which saves none of them.
        other = self.path('other.xy')
        self.run_fixture(self.loaded, 'save', str(other))  # nothing of alpha's above 1024 bytes
        lines = self.run_fixture(self.loaded, 'big', 'switch', str(self.song), str(other), str(self.path('again.xy')))
        self.assertEqual(lines, ['blocks:0', 'blocks:3', 'blocks:0'])
        # (The fixture forgets no old kept copy at a publication, as the device does: their words stay, never the bytes.)
        self.assertFalse([copy for copy in self.players(self.path('again.xy'))[1].values() if copy and 'state' in copy])

    def test_with_no_memory_at_all_the_bytes_are_lost_and_counted(self):
        lines = self.run_fixture(self.loaded, 'big', 'load', str(self.song), 'nospill', str(self.path('again.xy')))
        self.assertEqual(lines, ['0:none', 'kept4:none', 'kept5:none', 'refused:6 spills:0 blocks:0'])
        self.assertEqual(self.players(self.path('again.xy')), ((None, None), {'4': None, '5': None}))

    def test_a_room_given_back_while_it_is_read_drops_what_was_in_it(self):
        lines = self.run_fixture(self.loaded, 'big', 'forget', str(self.song), 'room')
        self.assertEqual(lines[:3], ['0:none', 'kept4:none', 'kept5:none'])


class PlayerProjectSmallRoom(unittest.TestCase):
    """A player declaring less room than the default (resources.projectStateBytes below 1024): gamma
    declares 100 bytes; the buffers keep 1024 for everyone else."""

    def test_the_declaring_player_gets_only_its_room(self):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        with tempfile.TemporaryDirectory(prefix='players-small-') as directory:
            folder = Path(directory)
            binary = host_writer(folder, 'player_project.cpp',
                                 ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_SIZE(gamma,100)',))
            song = folder / 'song.xy'
            run = lambda *args: subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=30, cwd=directory)
            self.assertEqual(run('save', str(song)).returncode, 0)
            # gamma's 1024 bytes pass its room: not saved; alpha's 300 are.
            parsed = projects.parse(song.with_suffix('.oxy').read_bytes())
            self.assertEqual(projects.player_states(parsed, song.read_bytes(), {'gamma': 100}),
                             {0: ('alpha', player_bytes(1, 300))})
            # An entry over its room is refused on load; one within it comes back.
            document = json.loads(song.with_suffix('.oxy').read_text(encoding='utf-8'))
            tracks = document['sections']['open-xy.players']['tracks']
            tracks['5'] = {'player': 'gamma', 'state': base64.b64encode(player_bytes(5, 101)).decode()}
            tracks['3'] = {'player': 'alpha', 'state': base64.b64encode(player_bytes(4, 1024)).decode()}
            song.with_suffix('.oxy').write_text(json.dumps(document, indent=2, sort_keys=True) + '\n', encoding='utf-8')
            out = run('load', str(song))
            self.assertEqual(out.returncode, 0, out.stderr)
            self.assertEqual(out.stdout.splitlines(), [
                '0:alpha:300:%d' % player_sum(player_bytes(1, 300)), '1:none', '2:none',
                '3:alpha:1024:%d' % player_sum(player_bytes(4, 1024)), '5:none', 'again:none'])
            tracks['5'] = {'player': 'gamma', 'state': base64.b64encode(player_bytes(5, 100)).decode()}
            song.with_suffix('.oxy').write_text(json.dumps(document, indent=2, sort_keys=True) + '\n', encoding='utf-8')
            self.assertIn('5:gamma:100:%d' % player_sum(player_bytes(5, 100)), run('load', str(song)).stdout.splitlines())

class PlayerProjectExtras(unittest.TestCase):
    """A player declaring extra state (resources.stateExtraBytes, SDK 1.44): its adapter keeps the
    bytes a track, and the project service copies the track's beside each copy of State its save
    runs on, live and kept (tooling/native.py project_state_sizes). A player with a room above the
    default holds the service's buffers for it in its own object, its staged kept copies among them."""

    def setUp(self):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        self.temp = tempfile.TemporaryDirectory(prefix='players-extra-')
        self.addCleanup(self.temp.cleanup)

    def build(self, name, flags):
        folder = Path(self.temp.name) / name
        folder.mkdir()
        return folder, host_writer(folder, 'player_project.cpp', flags)

    def run_in(self, folder, binary, *args):
        result = subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=30, cwd=folder)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def test_each_save_sees_its_tracks_extra_bytes(self):
        folder, binary = self.build('extras', ROOM_FLAGS + ('-DOPXY_PLAYER_PROJECT_EXTRAS=OPXY_PROJECT_EXTRA(alpha,16)',))
        # size() saves tracks 0 and 3, room() and write() track 4's kept copy: every one with its own
        # track's bytes; with tracks 0's and 3's bytes swapped, their saves see the other's.
        self.assertEqual(self.run_in(folder, binary, 'extras'), ['saves:4 mismatched:0'])
        self.assertEqual(self.run_in(folder, binary, 'extras', 'swapped'), ['saves:4 mismatched:2'])
        # The rest of the service is as without the extras.
        song = folder / 'song.xy'
        self.run_in(folder, binary, 'save', str(song))
        self.assertEqual(projects.player_states(projects.parse(song.with_suffix('.oxy').read_bytes()), song.read_bytes(), ROOMS),
                         {0: ('alpha', player_bytes(1, 300)), 1: ('alpha', player_bytes(2, 2000)),
                          5: ('gamma', player_bytes(5, 1024))})

    def test_a_big_rooms_kept_copies_wait_in_its_own_buffers(self):
        # alpha declares 4000 bytes: its kept copy (4044 bytes staged) waits in alpha's own buffers,
        # so the slot's 5024 still hold gamma's (1068): both come back, gamma's words too.
        flags = ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(alpha,4000)', '-DFIXTURE_ALPHA_ROOM=4000')
        folder, binary = self.build('big', flags)
        song = folder / 'song.xy'
        self.run_in(folder, binary, 'kept', 'save', str(song))
        document = json.loads(song.with_suffix('.oxy').read_text(encoding='utf-8'))
        copies = document['sections']['open-xy.players']['kept']['4']
        copies['alpha']['state'] = base64.b64encode(player_bytes(11, 4000)).decode()
        copies['gamma']['state'] = base64.b64encode(player_bytes(12, 1024)).decode()
        song.with_suffix('.oxy').write_text(json.dumps(document, indent=2, sort_keys=True) + '\n', encoding='utf-8')
        lines = [line for line in self.run_in(folder, binary, 'kept', 'load', str(song)) if line.startswith('4:')]
        # The fixture prints the sum of the bytes a State holds (2044 at most).
        self.assertEqual(lines, ['4:alpha:state:4000:%d' % player_sum(player_bytes(11, 4000)[:2044]),
                                 '4:gamma:state:1024:%d' % player_sum(player_bytes(12, 1024)),
                                 '4:gamma:words:' + PlayerProjectState.kept_words(None)])
        # Over its room it is left out whole; published for another project, nothing is installed.
        copies['alpha']['state'] = base64.b64encode(player_bytes(11, 4001)).decode()
        song.with_suffix('.oxy').write_text(json.dumps(document, indent=2, sort_keys=True) + '\n', encoding='utf-8')
        lines = [line for line in self.run_in(folder, binary, 'kept', 'load', str(song)) if line.startswith('4:')]
        self.assertEqual([line for line in lines if line.startswith('4:alpha')], [])
        self.assertEqual(self.run_in(folder, binary, 'kept', 'load', str(song), 'other'), [])


class PlayerProjectWorstCase(unittest.TestCase):
    """The companion's worst case for a build with a big-room player (the reviews of #758 and the
    follow-up): alpha at 3728 bytes on all eight tracks, each keeping gamma (1024 bytes and its
    words), open-xy.locks at its most (24 KiB of pool) and 237 machines listed, the most a build
    with step locks takes (native.check_companion_room). Each player's entry takes its saved bytes;
    what does not fit beside the locks goes, all of it, to the players' part (song@players.oxy),
    which the companion names by size and CRC-32; nothing is lost and the companion stays within
    the original 64 KiB write budget."""

    FLAGS = ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(alpha,3728)', '-DFIXTURE_ALPHA_ROOM=3728', '-DFIXTURE_LOCKS',
             '-DFIXTURE_MACHINES=237')
    LOCKS = 'locks:%d:1' % (24 * 1024)

    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='players-worst-')
        cls.binary = host_writer(Path(cls.folder.name), 'player_project.cpp', cls.FLAGS)

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='players-worst-song-')
        self.addCleanup(self.temp.cleanup)
        self.song = Path(self.temp.name) / 'song.xy'
        self.companion, self.part = self.song.with_suffix('.oxy'), self.song.with_name('song@players.oxy')

    def run_fixture(self, *args, env=None):
        result = subprocess.run([str(self.binary), *args], capture_output=True, text=True, timeout=60, cwd=self.temp.name,
                                env={**os.environ, **(env or {})})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def save(self, shape='worst', song=None, env=None):
        lines = self.run_fixture('worst', 'save', str(song or self.song), shape, env=env)
        # What the screen showed in the four GUI frames after the save: stock's own popup is up for the
        # first two, so a notice shows in the third, for two seconds (binary32 2.0).
        self.popups = [line for line in lines if line.startswith('popup:')]
        self.gamma_saves = [line for line in lines if line.startswith('gamma-saves:')]
        return projects.parse((song or self.song).with_suffix('.oxy').read_bytes())  # the tooling's bounded reader

    NOT_SAVED = ['popup:players not saved:2:1:40000000']
    # gamma's save after which track 2's copy grows: after the second write measured it, before it is
    # written (gamma saves twice in each measuring and once in each write: 6 a write).
    RACE_AT = 10

    def load(self):
        return self.run_fixture('worst', 'load', str(self.song))

    def none(self):
        return ['%d:none' % t for t in range(8)] + [self.LOCKS]

    def expected(self):
        tracks = ['%d:3728:%d' % (t, player_sum(player_bytes((17 * t + 1) & 255, 3728))) for t in range(8)]
        return tracks + ['%d:gamma:1024:%d' % (t, 8 << 16) for t in range(8)] + [self.LOCKS]

    def rewrite(self, path, document):
        path.write_bytes((json.dumps(document, indent=2, sort_keys=True) + '\n').encode('utf-8'))

    def test_eight_worst_tracks_kept_copies_and_full_locks_come_back(self):
        document = self.save()
        self.assertLessEqual(len(self.companion.read_bytes()), 64 * 1024)
        self.assertEqual(len(document['sections']['open-xy.machines']['machines']), 237)
        # The companion names its part by the part's size and CRC-32; its own readers skip the section.
        data = self.part.read_bytes()
        self.assertNotIn('open-xy.players', document['sections'])
        self.assertEqual(document['sections']['open-xy.parts'],
                         {'players': {'bytes': len(data), 'crc32': '%08x' % zlib.crc32(data)}, 'version': 1})
        part = json.loads(data)
        self.assertEqual(part['project'], document['project'])
        players = part['sections']['open-xy.players']
        self.assertEqual(sorted(players['tracks']), [str(t) for t in range(8)])
        self.assertEqual(sorted(players['kept']), [str(t) for t in range(8)])
        self.assertLess(len(data), 256 * 1024)
        self.assertEqual(self.load(), self.expected())
        self.assertEqual(self.popups, [])
        self.assertEqual(projects.part_status(document, self.song), 'ok')  # sdk.py project check
        # The tooling reads the players from the part, as the firmware does.
        states = projects.player_states(document, self.song.read_bytes(), {'alpha': 3728}, project=self.song)
        self.assertEqual(sorted(states), list(range(8)))
        self.assertEqual(states[3], ('alpha', player_bytes((17 * 3 + 1) & 255, 3728)))
        self.assertEqual(projects.player_states(document, self.song.read_bytes(), {'alpha': 3728}), {})
        # The part is an .oxy beside the project, which the MTP view shows in a project folder (the
        # profile's allowlist patches, as patched), and no project's companion: song@players.xy does not exist.
        self.assertEqual(projects.part_path(self.song), self.part)
        self.assertFalse(self.song.with_name('song@players.xy').exists())
        profile = json.loads((ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))
        allowed = [re.compile(bytes.fromhex(patch['after']).split(b'\0')[0].decode('ascii'))
                   for patch in profile['patches'] if patch.get('name', '').startswith('MTP path allowlist')]
        self.assertTrue(any(a.match('/projects/live set/' + self.part.name) for a in allowed))
        self.assertTrue(any(a.match('/projects/workspace@players.oxy') for a in allowed))
        self.assertTrue(any(a.match('/projects/live set/song.oxy') for a in allowed))
        self.assertFalse(any(a.match('/projects/live set/song.players.oxy') for a in allowed))  # why "@"
        # Without its part: the locks and machines still load, the players nothing.
        self.part.unlink()
        self.assertEqual(projects.part_status(document, self.song), 'missing')
        self.assertEqual(projects.player_states(document, self.song.read_bytes(), {'alpha': 3728}, project=self.song), {})
        self.assertEqual(self.load(), self.none())

    def test_a_part_another_save_or_project_wrote_is_not_read(self):
        self.save()
        saved, companion = self.part.read_bytes(), self.companion.read_bytes()
        # Another save's part of the same project: valid, binding the same project, not the one named.
        document = json.loads(saved)
        state = document['sections']['open-xy.players']['tracks']['3']['state']
        document['sections']['open-xy.players']['tracks']['3']['state'] = ('B' if state[0] == 'A' else 'A') + state[1:]
        self.rewrite(self.part, document)
        self.assertEqual(self.load(), self.none())
        self.assertEqual(projects.part_status(projects.parse(companion), self.song), 'stale')
        # Another project's part, named by this companion (its digest rewritten to the part's): the
        # part's own binding refuses it (read_part).
        document = json.loads(saved)
        document['project']['crc32'] = '00000000'
        self.rewrite(self.part, document)
        named = json.loads(companion)
        data = self.part.read_bytes()
        named['sections']['open-xy.parts']['players'] = {'bytes': len(data), 'crc32': '%08x' % zlib.crc32(data)}
        self.rewrite(self.companion, named)
        self.assertEqual(self.load(), self.none())
        self.assertEqual(projects.part_status(named, self.song), 'stale')
        # Not JSON, or not an object: nothing, no crash, in the firmware and the tooling.
        for raw in (b'{"format": ', b'[1, 2]'):
            self.part.write_bytes(raw)
            named['sections']['open-xy.parts']['players'] = {'bytes': len(raw), 'crc32': '%08x' % zlib.crc32(raw)}
            self.rewrite(self.companion, named)
            self.assertEqual(self.load(), self.none())
            self.assertEqual(projects.part_status(named, self.song), 'stale')
        # The pair as saved loads again.
        self.part.write_bytes(saved)
        self.companion.write_bytes(companion)
        self.assertEqual(self.load(), self.expected())

    def test_saves_switch_between_the_companion_and_the_part(self):
        # small: track 0 alone and no step locks, so its players fit in the companion.
        small = ['0:300:%d' % player_sum(player_bytes(1, 300))] + ['%d:none' % t for t in range(1, 8)] + ['locks:0:0']
        # Part, then companion: the later save's players are in its companion; the earlier part is
        # emptied, and in any case not named.
        self.save()
        self.assertTrue(self.part.read_bytes())
        document = self.save('small')
        self.assertIn('open-xy.players', document['sections'])
        self.assertNotIn('open-xy.parts', document['sections'])
        self.assertEqual(self.part.read_bytes(), b'')
        self.assertIsNone(projects.part_status(document, self.song))
        self.assertEqual(self.load(), small)
        # Companion, then part.
        document = self.save()
        self.assertIn('open-xy.parts', document['sections'])
        self.assertEqual(self.load(), self.expected())

    def test_kept_copies_alone_go_to_the_part(self):
        # Every track's player keeps nothing with the project; each keeps alpha (3728 bytes) and gamma.
        document = self.save('kept')
        self.assertIn('open-xy.parts', document['sections'])
        players = json.loads(self.part.read_bytes())['sections']['open-xy.players']
        self.assertEqual(players['tracks'], {})
        self.assertEqual([sorted(players['kept'][str(t)]) for t in range(8)], [['alpha', 'gamma']] * 8)
        lines = self.load()
        self.assertEqual(lines[:8], ['%d:none' % t for t in range(8)])
        self.assertEqual(lines[8:-1], [line for t in range(8) for line in
                                       ('%d:alpha:3728:%d' % (t, 8 << 16), '%d:gamma:1024:%d' % (t, 8 << 16))])

    def test_a_kept_copy_that_grew_after_measuring_goes_to_the_part(self):
        # A project whose players fit in the companion (no step locks), until track 1's kept gamma
        # grows from 40 to 1024 bytes between the companion measuring its kept copies and writing
        # them: rather than leave it out, the save writes them all to the part.
        document = self.save('grow')
        self.assertIn('open-xy.parts', document['sections'])
        kept = json.loads(self.part.read_bytes())['sections']['open-xy.players']['kept']
        self.assertEqual(len(base64.b64decode(kept['1']['gamma']['state'])), 1024)
        self.assertIn('1:gamma:1024:%d' % (8 << 16), self.load())

    def test_a_part_that_cannot_be_written_is_said_and_never_named(self):
        # The part's name is taken (a folder there): the companion names no part, says the part went
        # unwritten, and keeps its locks; the players start fresh, as the tooling reports.
        self.part.mkdir()
        document = self.save()
        self.assertEqual(document['sections']['open-xy.parts'], {'players': 'unwritten', 'version': 1})
        self.assertNotIn('open-xy.players', document['sections'])
        self.assertEqual(projects.part_status(document, self.song), 'unwritten')
        self.assertEqual(self.popups, self.NOT_SAVED)  # on screen, after stock's own popup
        self.assertEqual(self.load(), self.none())
        self.part.rmdir()
        # The grown copy with no part to go to: the companion keeps what fits whole, here all of it,
        # and then has nothing to say about a part.
        self.part.mkdir()
        document = self.save('grow')
        self.assertNotIn('open-xy.parts', document['sections'])
        kept = document['sections']['open-xy.players']['kept']
        self.assertEqual(len(base64.b64decode(kept['1']['gamma']['state'])), 1024)
        self.assertEqual(self.popups, [])  # nothing was left out
        self.part.rmdir()
        # song@players.xy, a project of that name: its companion is never taken for a part, nor
        # overwritten or emptied by song.xy's saves.
        other = self.song.with_name('song@players.xy')
        other.write_bytes(b'other project')
        self.part.write_bytes(b'{"other": "companion"}\n')
        document = self.save()
        self.assertEqual(document['sections']['open-xy.parts'], {'players': 'unwritten', 'version': 1})
        self.assertEqual(self.part.read_bytes(), b'{"other": "companion"}\n')
        self.assertEqual(self.popups, self.NOT_SAVED)
        self.save('small')
        self.assertEqual(self.part.read_bytes(), b'{"other": "companion"}\n')

    def test_a_part_left_unwritten_keeps_the_tracks_and_the_kept_copies_that_fit(self):
        # Six tracks of alpha at its room and every track keeping gamma, no step locks: more than the
        # companion holds, so a part; its name taken, the companion keeps all six tracks and as many
        # kept copies as fit after them, each whole, and says the rest went unwritten.
        self.part.mkdir()
        document = self.save('middle')
        self.assertEqual(document['sections']['open-xy.parts'], {'players': 'unwritten', 'version': 1})
        players = document['sections']['open-xy.players']
        self.assertEqual(sorted(players['tracks']), [str(t) for t in range(6)])
        kept = sorted(players['kept'])
        self.assertTrue(0 < len(kept) < 8, kept)
        for track in kept:
            self.assertEqual(len(base64.b64decode(players['kept'][track]['gamma']['state'])), 1024)
        self.assertEqual(self.popups, self.NOT_SAVED)
        self.assertEqual(projects.part_status(document, self.song), 'unwritten')
        lines = self.load()
        self.assertEqual(lines[:8], ['%d:3728:%d' % (t, player_sum(player_bytes((17 * t + 1) & 255, 3728)))
                                     for t in range(6)] + ['6:none', '7:none'])
        self.assertEqual(lines[8:-1], ['%s:gamma:1024:%d' % (t, 8 << 16) for t in kept])

    def test_a_part_cut_short_is_never_named(self):
        # The card fills part way through the part: the companion names none and says so, the players
        # start fresh, and the screen says so; a later save with room writes and names the part.
        document = self.save(env={'FIXTURE_SHORT_PART': '5000'})
        self.assertEqual(len(self.part.read_bytes()), 5000)
        self.assertEqual(document['sections']['open-xy.parts'], {'players': 'unwritten', 'version': 1})
        self.assertNotIn('open-xy.players', document['sections'])
        self.assertEqual(self.popups, self.NOT_SAVED)
        self.assertEqual(self.load(), self.none())
        document = self.save()
        self.assertEqual(projects.part_status(document, self.song), 'ok')
        self.assertEqual(self.load(), self.expected())

    def test_a_companion_the_card_has_no_room_for_is_said(self):
        # The card fills at any point of it: the project would open without it, and the screen says so while everything
        # is still there to save again; a later save with room is whole and says nothing.
        self.save('small')
        size = self.companion.stat().st_size
        for room in (0, 1, 700, 1024, size // 2, size - 2):
            with self.assertRaises(ValueError):
                self.save('small', env={'FIXTURE_SHORT_COMPANION': str(room)})
            self.assertEqual(self.popups, ['popup:disk full, save again:2:1:40000000'], room)
        self.save('small')
        self.assertEqual(self.popups, [])

    def test_a_copy_that_grows_while_the_part_is_unwritten_is_said(self):
        # Track 1's kept gamma grows after measuring, so the save goes again for the part; the part's
        # name taken, all of it now fits in the companion, until track 2's grows between measuring
        # and writing too: that copy is left out, and the companion, written again, says so.
        self.part.mkdir()
        document = self.save('race', env={'FIXTURE_GROW_AGAIN': str(self.RACE_AT)})
        self.assertEqual(document['sections']['open-xy.parts'], {'players': 'unwritten', 'version': 1})
        kept = document['sections']['open-xy.players']['kept']
        self.assertEqual(len(base64.b64decode(kept['1']['gamma']['state'])), 1024)
        self.assertNotIn('2', kept)
        self.assertEqual(self.popups, self.NOT_SAVED)
        self.assertEqual(self.gamma_saves, ['gamma-saves:18'])  # three writes
        # Without track 2's growth the same save keeps everything and says nothing.
        document = self.save('race')
        self.assertNotIn('open-xy.parts', document['sections'])
        self.assertEqual(sorted(document['sections']['open-xy.players']['kept']), ['1', '2'])
        self.assertEqual(self.popups, [])
        self.assertEqual(self.gamma_saves, ['gamma-saves:12'])

    def test_a_project_named_for_anothers_part_says_it_replaced_it(self):
        # song.xy saves its part; then a project is saved as song@players.xy, whose companion has the
        # part's name. Its companion is written; the screen says song's players went, and song loads
        # with its machines and locks and its players fresh.
        self.save()
        other = self.song.with_name('song@players.xy')
        document = self.save('small', song=other)
        self.assertIn('open-xy.players', document['sections'])
        self.assertEqual(self.popups, ['popup:players overwritten:2:1:40000000'])
        self.assertEqual(projects.part_status(projects.parse(self.companion.read_bytes()), self.song), 'stale')
        self.assertEqual(self.load(), self.none())
        # Saved again, its own companion was no part: nothing to say.
        self.save('small', song=other)
        self.assertEqual(self.popups, [])
        # A part song no longer binds (song.xy saved since, here by another tool): nothing it held
        # would load, so replacing it is no loss to tell.
        other.unlink()
        self.save()
        self.assertTrue(json.loads(self.part.read_bytes())['sections']['open-xy.part'])
        self.song.write_bytes(self.song.read_bytes() + b'changed')
        self.save('small', song=other)
        self.assertEqual(self.popups, [])

    def test_a_notice_an_earlier_save_left_unshown_goes_with_a_good_save(self):
        # The part's name taken by a 5000-byte card: the first save's players went unsaved; the
        # second, before any GUI frame, saved them all: nothing on screen.
        document = self.save(env={'FIXTURE_SHORT_PART': '5000', 'FIXTURE_SAVE_TWICE': '1'})
        self.assertEqual(projects.part_status(document, self.song), 'ok')
        self.assertEqual(self.popups, [])

    def test_a_notice_waits_for_stocks_popup_at_most_300_frames(self):
        # Stock's popup up far longer: the notice shows at the 300th frame anyway (frame 299).
        self.part.mkdir()
        self.save(env={'FIXTURE_POPUP_BUSY': '1000'})
        self.assertEqual(self.popups, ['popup:players not saved:299:1:40000000'])
        self.save(env={'FIXTURE_POPUP_BUSY': '298'})
        self.assertEqual(self.popups, ['popup:players not saved:298:1:40000000'])

    def test_notices_fit_the_screen(self):
        # Each notice no longer than the longest text stock's popup shows (21 characters).
        source = (ROOT / 'sdk/platform/opxy-1.2.1/project/ProjectCompanion.cpp').read_text(encoding='utf-8')
        texts = re.findall(r'const char k(?:PlayersNotSaved|OtherPlayersLost|DiskFull|DiskFullCopy)\[\] = "([^"]*)";', source)
        self.assertEqual(texts, ['players not saved', 'players overwritten', 'disk full, save again', 'no room, copy failed'])
        for text in texts:
            self.assertLessEqual(len(text), 21, text)


class FirmwareWriter(unittest.TestCase):
    def setUp(self):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')

    def test_writes_the_companion_the_reference_writes_after_a_save(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory)
            writer, project = host_writer(folder), folder / 'song.xy'
            self.assertEqual(subprocess.run([str(writer), str(project), '1'], timeout=30).returncode, 0)
            # The fixture's table: what its numbers mean, a kit machine left out omitted, and
            # what its track control machine keeps.
            raw = (folder / 'song.oxy').read_bytes()
            self.assertEqual(raw, companion(project.read_bytes(), SAVED, kept={'morph': b'stat\xff'}, home=own_home(raw, project)))

    def test_track_control_keeps_its_bytes_with_the_project(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory)
            writer, project = host_writer(folder), folder / 'song.xy'
            run = lambda *args: subprocess.run([str(writer), str(project), *args], capture_output=True, text=True,
                                               timeout=30)
            # Without a companion, a load gives the machine nothing.
            project.write_bytes(b'xy')
            self.assertEqual(run('1', 'read').stdout, '/0\n')
            self.assertEqual(run('1').returncode, 0)
            raw = (folder / 'song.oxy').read_bytes()
            self.assertEqual(raw, companion(project.read_bytes(), SAVED, kept={'morph': b'stat\xff'}, home=own_home(raw, project)))
            self.assertEqual(kept_data(parse(raw), project.read_bytes()), {'morph': b'stat\xff'})
            self.assertEqual(run('1', 'read').stdout, '73746174ff/5\n')
            # A new project, clean or random, gives the machine nothing; nor does a new
            # project stock refuses while one is loading, which leaves the machine alone.
            self.assertEqual(run('1', 'clear').stdout, '/0\n')
            self.assertEqual(run('1', 'random').stdout, '/0\n')
            self.assertEqual(run('1', 'busy').stdout, 'none\n')
            # Any writer's spacing reads the same; a failed load gives nothing either way.
            (folder / 'song.oxy').write_bytes(json.dumps(json.loads(raw)).encode())
            self.assertEqual(run('1', 'read').stdout, '73746174ff/5\n')
            self.assertEqual(run('0', 'read').stdout, 'none\n')
            # A project saved since, or a section version this firmware does not know, gives nothing.
            project.write_bytes(project.read_bytes() + b'!')
            self.assertEqual(run('1', 'read').stdout, '/0\n')
            document = json.loads(raw)
            document['sections']['open-xy.control']['version'] = 2
            project.write_bytes(project.read_bytes()[:-1])
            (folder / 'song.oxy').write_bytes(json.dumps(document).encode())
            self.assertEqual(run('1', 'read').stdout, '/0\n')

    def test_a_save_keeps_the_data_of_machines_that_are_not_running(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory)
            writer, project = host_writer(folder), folder / 'song.xy'
            self.assertEqual(subprocess.run([str(writer), str(project), '1'], timeout=30).returncode, 0)
            data = project.read_bytes()

            def again(machines, mode='again', **env):
                """The control section's machines after a load and a save, and what was held between them."""
                document = json.loads(companion(data, SAVED, kept={'morph': b'k'}))
                document['sections']['open-xy.control']['machines'] = machines
                (folder / 'song.oxy').write_bytes(json.dumps(document).encode())
                run = subprocess.run([str(writer), str(project), '1', mode], capture_output=True, text=True,
                                     timeout=30, env=dict(os.environ, **env))
                self.assertEqual(run.returncode, 0, run.stdout)
                raw = (folder / 'song.oxy').read_bytes()
                section = parse(raw)['sections'].get('open-xy.control', {}).get('machines', {})
                return int(run.stdout.split()[1]), section

            mine = base64.b64encode(b'stat\xff').decode()
            # Off: its bytes come back as they were, among machines this firmware lacks, in ID order.
            others = {'absent': 'QUJD', 'morph': 'eHl6', 'zebra': 'QQ=='}
            self.assertEqual(again(others, OFF='1'), (3, others))
            # On: it keeps its own, and the others' stay.
            self.assertEqual(again(others), (2, dict(others, morph=mine)))
            self.assertEqual(again({'morph': 'eHl6'}), (0, {'morph': mine}))
            # What it holds need not decode, nor fit the machine.
            odd = {'morph': '%not base64', 'zebra': 'QUJD' * 1000}
            self.assertEqual(again(odd, OFF='1'), (2, odd))
            # What could spoil the companion, or is no machine's data, is left out.
            self.assertEqual(again({'Bad': 'QQ==', 'x' * 16: 'QQ==', '1st': 'QQ==', 'num': 5, 'esc': 'a"b', 'ok': 'QQ=='},
                                   OFF='1'), (1, {'ok': 'QQ=='}))
            # A new project has nothing of the last one's; without room, the project still opens and saves.
            self.assertEqual(again(others, 'next', OFF='1'), (3, {}))
            self.assertEqual(again(others, OFF='1', FULL='1'), (0, {}))

    def test_a_machine_hears_that_its_project_is_a_copy(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory).resolve()
            writer = host_writer(folder)
            name = lambda stem: (folder / f'{stem}.xy').as_posix()

            def run(stem, mode, ok=True, opened=None, **env):
                """OPEN is the open project, as stock's settings name it: the one given, but for a test that says."""
                env = {k: str(v) for k, v in env.items()}
                done = subprocess.run([str(writer), name(stem), '1', *([mode] if mode else [])], capture_output=True, text=True,
                                      timeout=30, env=dict(os.environ, OPEN=name(opened or stem), **env))
                self.assertEqual(done.returncode == 0, ok, done.stdout + done.stderr)
                return done.stdout.strip()

            section = lambda stem: parse((folder / f'{stem}.oxy').read_bytes())['sections']['open-xy.control']
            heard = lambda stem, **env: run(stem, 'heard', **env)
            none = '00000000/5'
            run('song', None)
            first = section('song')
            self.assertEqual(base64.b64decode(first['home']).decode(), name('song'))
            data = (folder / 'song.xy').read_bytes()
            self.assertEqual((folder / 'song.oxy').read_bytes(),
                             companion(data, SAVED, kept={'morph': b'stat\xff'}, home=(name('song'), int(first['home-stamp'], 16))))
            self.assertEqual(heard('song'), none)

            # Duplicated while another is open: the file and the companion go, with a stamp of its own.
            self.assertEqual(run('song', 'copy', TO=name('two'), TIME=5), '-1')
            self.assertEqual(section('two')['home'], first['home'])
            self.assertNotEqual(section('two')['home-stamp'], first['home-stamp'])
            two = heard('two')
            self.assertRegex(two, '^(?!0{8})[0-9a-f]{8}/5$')
            self.assertEqual(heard('two'), two)  # the same until it is saved
            run('song', 'copy', TO=name('three'), TIME=5)
            self.assertNotIn(heard('three'), (two, none))
            (folder / 'two.xy').unlink()
            run('song', 'copy', TO=name('two'), TIME=6)
            self.assertNotEqual(heard('two'), two)  # another copy under a name used before
            # Opened from stock's working copy, or as a backup of its own, it is what the settings say is open.
            self.assertEqual(heard('song', opened='two'), none)
            (folder / 'backups').mkdir()
            run('song', 'copy', TO=name('backups/song'))
            self.assertEqual(heard('backups/song', opened='song'), none)
            # Saved, it is itself.
            self.assertNotEqual(heard('two', SAVE=1), none)
            self.assertEqual(base64.b64decode(section('two')['home']).decode(), name('two'))
            self.assertEqual(heard('two'), none)
            self.assertEqual(heard('song'), none)

            # A machine that is off hears it when it is on, however often the copy is saved before that.
            number = heard('three', OFF=1, SAVE=1)
            self.assertEqual(number, '00000000/0')
            held = section('three')['copies']['morph']
            self.assertEqual((folder / 'three.oxy').read_bytes(),
                             companion(data, SAVED, kept={'morph': b'stat\xff'}, copies={'morph': int(held, 16)},
                                       home=(name('three'), int(section('three')['home-stamp'], 16))))
            heard('three', OFF=1, SAVE=1)
            self.assertEqual(section('three')['copies'], {'morph': held})
            self.assertEqual(heard('three', OFF=1, LATE=1), held + '/5')
            self.assertEqual(heard('three', SAVE=1), held + '/5')
            self.assertNotIn('copies', section('three'))
            self.assertEqual(heard('three'), none)

            # Renamed: its companion follows and names it, so a new project under the old name changes nothing.
            stamp = section('song')['home-stamp']
            run('song', 'rename', TO=name('a longer name for it'))
            self.assertFalse((folder / 'song.oxy').exists())
            self.assertEqual((folder / 'a longer name for it.oxy').read_bytes(),
                             companion(data, SAVED, kept={'morph': b'stat\xff'},
                                       home=(name('a longer name for it'), int(stamp, 16))))
            run('song', None)
            self.assertEqual(heard('a longer name for it'), none)
            # Renamed or moved on a computer, where only its files change: the old one is gone, so it is no copy.
            for suffix in ('.xy', '.oxy'):
                (folder / f'song{suffix}').rename(folder / f'moved{suffix}')
            self.assertEqual(heard('moved'), none)

            # Saved under another name while it is open: the machine hears it then, and the new one is itself.
            self.assertEqual(run('moved', 'as', TO=name('later')), '1')
            self.assertEqual(base64.b64decode(section('later')['home']).decode(), name('later'))
            self.assertEqual(heard('later'), none)
            self.assertEqual(run('gone', 'as', TO=name('fresh')), '-1')
            # A new project made while this one was open is no copy of it; neither is this one's backup or working copy.
            self.assertEqual(run('moved', 'as', CLEAR=1, TO=name('new')), '-1')
            self.assertEqual(heard('new'), none)
            self.assertEqual(run('moved', 'as', TO=name('backups/moved')), '-1')
            self.assertEqual(base64.b64decode(section('backups/moved')['home']).decode(), name('moved'))
            # A backup opened, then saved: as the project it is of, or under a name of its own as a copy.
            self.assertEqual(run('backups/moved', 'as', TO=name('moved')), '-1')
            self.assertEqual(run('backups/moved', 'as', TO=name('from a backup')), '1')
            # A machine that is off then hears it later.
            self.assertEqual(run('moved', 'as', OFF=1, TO=name('off')), '-1')
            self.assertNotEqual(heard('off'), none)

            # On a full card the copy says so, and a rename keeps the companion there is.
            size = (folder / 'later.oxy').stat().st_size
            for room in (0, 9, size - 1):
                self.assertEqual(run('later', 'copy', TO=name('full'), ROOM=room), '-1\nno room, copy failed')
            self.assertEqual(run('later', 'copy', TO=name('full'), ROOM=size), '-1')
            before = (folder / 'later.oxy').read_bytes()
            run('later', 'rename', TO=name('cramped'), ROOM=9)
            self.assertEqual((folder / 'cramped.oxy').read_bytes(), before)
            self.assertFalse((folder / 'later.oxy').exists())
            self.assertEqual(heard('cramped'), none)

            # A project an earlier Open-XY saved doesn't say which one it is: its copy does.
            for kept in ({'morph': b'stat\xff'}, {}):
                (folder / 'early.xy').write_bytes(data)
                (folder / 'early.oxy').write_bytes(companion(data, SAVED, kept=kept))
                run('early', 'copy', TO=name('early 1'), TIME=7)
                copy = (folder / 'early 1.oxy').read_bytes()
                if not kept:
                    self.assertEqual(copy, (folder / 'early.oxy').read_bytes())
                    continue
                self.assertEqual(copy, companion(data, SAVED, kept=kept, home=(name('early'), int(section('early 1')['home-stamp'], 16))))
                self.assertRegex(heard('early 1'), '^(?!0{8})[0-9a-f]{8}/5$')
                self.assertEqual(heard('early'), none)

            # A project without a companion copies and renames as before.
            (folder / 'bare.xy').write_bytes(b'xy')
            run('bare', 'copy', TO=name('bare 1'))
            run('bare', 'rename', TO=name('bare 2'))
            self.assertEqual({p.name for p in folder.glob('bare*')}, {'bare 1.xy', 'bare 2.xy'})
            run('bare', 'copy', ok=False, TO=name('none'))

    def test_aux_entries_the_firmware_skips_are_skipped(self):
        data = b'xy'
        good = base64.b64encode(struct.pack('<8i', 1, 2, 3, 4, 5, 6, 7, -8)).decode()
        document = json.loads(companion(data, SAVED, kept={'morph': b'k'}))
        document['sections']['open-xy.control']['aux'] = {
            '11': {'0': good, '1': 'AAAA', '2': '!', '16': good, 'x': good, '3': 5},
            'x': {'0': good}, '12': {'machine': 'morph', 'controls': good}, '13': 'bad'}
        raw = json.dumps(document).encode()
        self.assertEqual(aux_kept(parse(raw), data), {11: {0: [1, 2, 3, 4, 5, 6, 7, -8]}})
        # A machine's malformed entry is no data, as the firmware reads it; the rest stands.
        document['sections']['open-xy.control']['machines'] = {'morph': 'a!==', 'plain': 5, 'other': 'aw=='}
        raw = json.dumps(document).encode()
        self.assertEqual(kept_data(parse(raw), data), {'other': b'k'})
        self.assertEqual(saved_numbers(parse(raw), data), SAVED)

    def test_the_role_controls_of_aux_patterns_a_machine_holds_are_kept_with_the_project(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory)
            writer, project = host_writer(folder), folder / 'song.xy'
            held = dict(os.environ, HOLD='1')
            run = lambda *args, env=None: subprocess.run([str(writer), str(project), *args], capture_output=True,
                                                         text=True, timeout=30, env=env)
            self.assertEqual(run('1', env=held).returncode, 0)
            raw = (folder / 'song.oxy').read_bytes()
            kept = {11: {0: [1, 2, 3, -4, 0x7fffffff, 6, 7, 8], 10: [9, 0, 0, 0, 0, 0, 0, -1]}}
            # The reference writer's bytes: aux patterns sort as strings, before what machines keep.
            self.assertEqual(raw, companion(project.read_bytes(), SAVED, kept={'morph': b'stat\xff'}, aux=kept,
                                            home=own_home(raw, project)))
            self.assertEqual(aux_kept(parse(raw), project.read_bytes()), kept)
            # Loading gives back each pattern's role controls, after what the machine
            # kept; with no pattern held, nothing is restored.
            self.assertEqual(run('1', 'read').stdout, 'aux 11 0 1 2 3 -4 2147483647 6 7 8\n'
                                                      'aux 11 10 9 0 0 0 0 0 0 -1\n73746174ff/5\n')
            self.assertEqual(run('1').returncode, 0)
            self.assertEqual(run('1', 'read').stdout, '73746174ff/5\n')
            self.assertEqual(aux_kept(parse((folder / 'song.oxy').read_bytes()), project.read_bytes()), {})
            # A build without the aux service keeps no aux track, and loading restores none.
            noaux = dict(os.environ, HOLD='1', NOAUX='1')
            self.assertEqual(run('1', env=noaux).returncode, 0)
            self.assertEqual(aux_kept(parse((folder / 'song.oxy').read_bytes()), project.read_bytes()), {})

    def test_a_companion_larger_than_the_write_buffer_is_written_whole(self):
        # 220 machines numbered past the stock imm7 bound: the writer streams through its
        # 8 KiB buffer, and a reader takes every machine.
        layout = {f'm{i:03d}': {'engine': 34 + i, 'page': 100} for i in range(220)}
        table = ''.join(f'    {{"{name}", number({n["engine"]}), number({n["page"]}), false}},\n'
                        for name, n in layout.items())
        source = (ROOT / 'tests/fixtures/project_companion.cpp').read_text(encoding='utf-8')
        start = source.index('static const opxy::platform::CompanionMachine sdk_companion_machines_rows[] = {\n')
        end = source.index('    {nullptr, nullptr, nullptr, false}', start)
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory)
            many = folder / 'project_companion_many.cpp'
            many.write_text(source[:start] + 'static const opxy::platform::CompanionMachine sdk_companion_machines_rows[] = {\n' +
                            table + source[end:], encoding='utf-8')
            writer, project = host_writer(folder, many), folder / 'song.xy'
            self.assertEqual(subprocess.run([str(writer), str(project), '1'], timeout=30).returncode, 0)
            written = (folder / 'song.oxy').read_bytes()
            self.assertGreater(len(written), 8 * 1024)  # several writer buffers
            # With what the fixture's track control machine keeps, written between them.
            self.assertEqual(written, companion(project.read_bytes(), layout, kept={'morph': b'stat\xff'}, home=own_home(written, project)))

    def test_a_failed_save_or_other_name_writes_nothing(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory)
            writer = host_writer(folder)
            self.assertEqual(subprocess.run([str(writer), str(folder / 'song.xy'), '0'], timeout=30).returncode, 0)
            self.assertEqual(subprocess.run([str(writer), str(folder / 'song.bin'), '1'], timeout=30).returncode, 0)
            self.assertEqual(sorted(p.name for p in folder.glob('song*')), ['song.bin'])

    def test_a_copy_and_a_rename_reach_the_companion_through_reviewed_calls(self):
        # Stock's file copy in its duplicate and its rename of the open project.
        hooks = {p['symbol']: (p['address'], p['file_offset'], p['before'], p['call'], p.get('service'))
                 for p in config()['patches'] if p.get('symbol') in ('sdk_project_copy', 'sdk_project_rename')}
        self.assertEqual(hooks, {'sdk_project_copy': ('0x8d56e4a6', '0x1a5702', '00de048c6c0a0000', True, None),
                                 'sdk_project_rename': ('0x8d572966', '0x1a9bc2', '00de048c780c0000', True, None)})

    def test_every_save_reaches_the_writer_through_one_reviewed_call(self):
        hooks = [p for p in config()['patches'] if p.get('symbol') == 'sdk_project_save']
        self.assertEqual([(p['address'], p['before'], p['call']) for p in hooks], [('0x8d585eda', '00e3cd98', True)])

    def test_track_control_loads_through_the_companions_load_hook(self):
        # Track control has no hook of its own there: startup routes the companion's
        # load hook (sdk_project_load) to it in builds with the control service.
        self.assertFalse([p for p in config()['patches'] if p.get('symbol') == 'sdk_project_read'])
        self.assertIn('track_control_project', native.SDK_UNITS)
        self.assertEqual(native.UNIT_SERVICES['track_control_project'], 'control')

    def test_a_new_project_reaches_the_reader_through_two_reviewed_calls(self):
        # A new project reads no file: CALL 0x8d588114 (clear) in 8d572f6c and CALL
        # 0x8d588988 (clear at random) in 8d572ff4, their only callers but the boot
        # fallback, which starts with every machine empty anyway.
        hooks = [(p['address'], p['before'], p['symbol'], p['call'], p.get('service')) for p in config()['patches']
                 if p.get('symbol') in ('sdk_project_clear', 'sdk_project_clear_random')]
        self.assertEqual(hooks, [('0x8d572f70', '00e3d2a8', 'sdk_project_clear', True, 'control_or_lfo'),
                                 ('0x8d572ff8', '00e3c8ac', 'sdk_project_clear_random', True, 'control_or_lfo')])

    def test_mtp_shows_companions_beside_projects(self):
        import re
        edits = [p for p in config()['patches'] if p['kind'] == 'text' and 'service' not in p]
        self.assertEqual(len(edits), 3)
        for edit in edits:
            before = bytes.fromhex(edit['before']).rstrip(b'\0').decode()
            after = bytes.fromhex(edit['after']).rstrip(b'\0').decode()
            # The patched bytes: the pattern, NUL-terminated, in the stock string's own slot.
            raw = bytes.fromhex(edit['after'])
            self.assertEqual(len(raw), edit['length'])
            self.assertEqual(len(bytes.fromhex(edit['before'])), edit['length'])
            self.assertIn(b'\0', raw)
            for name in ('/projects/workspace', '/projects/a b/song', '/projects/x/y 2/song'):
                for suffix, stock, ours in (('.xy', True, True), ('.oxy', False, True), ('.txt', False, False),
                                            ('@players.oxy', False, True), ('@players.txt', False, False)):
                    if re.fullmatch(before, name + '.xy'):
                        self.assertEqual(bool(re.fullmatch(before, name + suffix)), stock)
                        self.assertEqual(bool(re.fullmatch(after, name + suffix)), ours, (after, name + suffix))
        # The workspace's pattern, wider than the workspace's own files: any path under /projects
        # starting "workspace" and ending "xy". What it adds to the view, besides workspace.oxy and
        # workspace@players.oxy: other top-level files so named (workspace2.xy, workspace-old.oxy,
        # workspace.foxy, workspacexy), and files at any depth under a top-level folder so named. The
        # firmware itself writes there only projects and their backups (.xy, NNNN.xy), which stock's
        # own patterns show already; a deeper file sits in a folder the folder patterns do not list,
        # so it is matched but never reached. Nothing stock writes and hides matches.
        workspace = next(bytes.fromhex(e['after']).split(b'\0')[0].decode() for e in edits
                         if bytes.fromhex(e['before']).startswith(b'^/projects/workspace'))
        self.assertEqual(workspace, '^/projects/workspace.*xy$')
        for path, shown in (('/projects/workspace.xy', True), ('/projects/workspace.oxy', True),
                            ('/projects/workspace@players.oxy', True), ('/projects/song.xy', False),
                            ('/projects/song@players.oxy', False), ('/projects/workspace.txt', False),
                            ('/samples/workspace.xy', False), ('/projects/workspace.xy.wav', False),
                            ('/projects/workspace2.xy', True), ('/projects/workspace-old.oxy', True),
                            ('/projects/workspace.foxy', True), ('/projects/workspacexy', True),
                            ('/projects/workspace set/song.xy', True), ('/projects/workspace/a/b/c.xy', True),
                            ('/projects/workspace set/backups/song.xy/0001.xy', True),
                            ('/projects/workspace set/song.wav', False), ('/projects/workspace', False)):
            self.assertEqual(bool(re.fullmatch(workspace, path)), shown, path)

    def test_table_lists_each_machine_by_id_with_its_number_symbols(self):
        with tempfile.TemporaryDirectory() as directory:
            machines = [fixture(name) for name in NAMES]
            source = generate_project_companion_table(directory, machines).read_text()
        ids = re.findall(r'\{"([a-z0-9]+)", ', source)
        self.assertEqual(ids, sorted(m.id for m in machines))
        self.assertIn('{"probefx", probefx_fx_id, probefx_fx_page_id, true},', source)


# The reader fixture's firmware (tests/fixtures/project_load.cpp): what each machine is here.
HERE = {'fm2op': {'engine': 35, 'page': 60}, 'karplus': {'engine': 41, 'page': 90},
        'macroosc': {'engine': 36, 'page': 61}, 'pingpong': {'effect': 40, 'page': 21},
        'ringmod': {'effect': 36, 'page': 21}}
# Saved patterns by track: instrument tracks 0-7 and the CV track 11 hold engines, sends
# 14 and 15 effects, the other aux tracks no machine. 36 is karplus's old engine and
# ringmod's effect here.
TRACKS = {0: [36, 35, 18, 41, 50], 7: [36], 9: [36, 35], 11: [36, 18], 14: [40, 36, 5], 15: [36]}
PRISM, NO_EFFECT = FALLBACK['engine'], FALLBACK['effect']


def reference(raw, data, tracks):
    """What tooling/projects.py makes of the project's numbers: a missing machine, or a
    number two listed machines claim, becomes stock's fallback for the track."""
    try:
        saved = saved_numbers(parse(raw), data)
    except ValueError:
        saved = None
    if saved is None:
        return tracks
    table = translation(saved, HERE)
    slot = lambda track: 'engine' if track < 14 else 'effect'
    return {t: [n if (8 <= t < 14 and t != 11) or (slot(t), n) not in table else
                FALLBACK[slot(t)] if table[(slot(t), n)] is None else table[(slot(t), n)] for n in numbers]
            for t, numbers in tracks.items()}


def machines_section(machines, profile=None):
    """An open-xy.machines section's text: `machines` as (ID, value text) pairs, kept in
    order and repeated as given, which json.dumps cannot write."""
    listed = ', '.join(f'"{name}": {value}' for name, value in machines)
    return '{"version": 1, "profile": "%s", "machines": {%s}}' % (profile or config()['id'], listed)


def raw_companion(machines, sections=None, data=PROJECT):
    """A companion for `data` whose machines section lists `machines`, then `sections`
    as (name, value text) pairs."""
    members = [(MACHINES, machines_section(machines))] + list(sections or ())
    listed = ', '.join(f'"{name}": {value}' for name, value in members)
    return ('{"format": "open-xy-project", "version": 1, "project": %s, "sections": {%s}}' %
            (json.dumps(binding(data)), listed)).encode()


class FirmwareReader(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='companion-reader-')
        cls.reader = host_writer(Path(cls.folder.name), 'project_load.cpp')

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def load(self, raw, data=PROJECT, tracks=TRACKS, result=1, project=PROJECT):
        """The tracks after the firmware loads `project` beside companion bytes `raw`."""
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            song = Path(directory) / 'song.xy'
            song.write_bytes(project)
            if raw is not None:
                (Path(directory) / 'song.oxy').write_bytes(raw)
            specs = [f"{t}:{','.join(map(str, n))}" for t, n in tracks.items()]
            run = subprocess.run([str(self.reader), str(song), str(result), *specs], capture_output=True, text=True,
                                 timeout=30)
        self.assertEqual(run.returncode, 0, run.stderr)
        return {int(t): [int(n) for n in numbers.split(',')]
                for t, numbers in (line.split(':') for line in run.stdout.split())}

    def check(self, raw, expected, **kwargs):
        loaded = self.load(raw, **kwargs)
        self.assertEqual(loaded, expected)
        self.assertEqual(loaded, reference(raw, PROJECT, kwargs.get('tracks', TRACKS)), 'tooling/projects.py agrees')

    def test_maps_listed_numbers_by_machine_id_per_track_kind(self):
        self.check(companion(PROJECT, SAVED), {
            0: [41, PRISM, 18, 41, 50],       # karplus renumbered; timestretch missing, its 35 now fm2op's
            7: [41],                            # every instrument track
            9: [36, 35],                        # the other aux tracks hold no machine
            11: [41, 18],                       # the CV track: a machine per pattern, or CV (18)
            14: [40, 36, 5],                    # pingpong kept; effect 36 is not karplus's engine 36
            15: [36]})

    def test_numbers_trade_places_at_once(self):
        saved = {'fm2op': {'engine': 41, 'page': 60}, 'karplus': {'engine': 35, 'page': 90},
                 'pingpong': {'effect': 36, 'page': 21}, 'ringmod': {'effect': 40, 'page': 21}}
        self.check(companion(PROJECT, saved), {0: [35, 41], 14: [36, 40]}, tracks={0: [41, 35], 14: [40, 36]})

    def test_missing_machines_fall_back_and_never_open_another(self):
        saved = {'gone': {'engine': 50, 'page': 99},       # free here
                 'macroosc': {'engine': 37, 'page': 61},
                 'skipped': {'engine': 38, 'page': 98},    # in this kit but left out
                 'pingpong': {'engine': 39, 'page': 21},   # an effect here
                 'ringmod': {'effect': 40, 'page': 21}}    # 40 is pingpong's here
        self.check(companion(PROJECT, saved), {0: [PRISM, 36, PRISM, PRISM], 14: [36]},
                   tracks={0: [50, 37, 38, 39], 14: [40]})

    def test_two_machines_at_one_number_trust_neither(self):
        raw = companion(PROJECT, SAVED).replace(b'"engine": 35', b'"engine": 36')
        self.check(raw, {0: [PRISM, 35], 14: [40]}, tracks={0: [36, 35], 14: [40]})
        # Engines and effects alike, whether or not each machine is here.
        saved = {'karplus': {'engine': 36, 'page': 84}, 'twin': {'engine': 36, 'page': 85},
                 'pingpong': {'effect': 40, 'page': 21}, 'ringmod': {'effect': 40, 'page': 21}}
        self.check(companion(PROJECT, saved), {0: [PRISM], 14: [NO_EFFECT]}, tracks={0: [36], 14: [40]})

    def test_a_repeated_key_counts_once_its_last_value_deciding(self):
        engine = lambda n, page=84: '{"engine": %s, "page": %s}' % (n, page)
        cases = {
            'a machine listed again': ([('karplus', engine(36)), ('karplus', engine(37))], None),
            'an invalid entry replaced': ([('karplus', '5'), ('karplus', engine(37))], None),
            'a valid entry replaced by an invalid one': ([('karplus', engine(37)), ('karplus', engine(1.5))], None),
            'a field given twice': ([('karplus', '{"engine": 1.5, "engine": 37, "page": 84}')], None),
            'a claim withdrawn': ([('karplus', engine(36)), ('twin', engine(36)), ('twin', engine(37))], None),
            'a claim added': ([('karplus', engine(37)), ('twin', engine(38)), ('twin', engine(37))], None),
            'an invalid section replaced': ([('karplus', engine(37))], [('a.b', '{}'), ('a.b', '{"version": 1}')]),
            'a valid section replaced by an invalid one': ([('karplus', engine(37))],
                                                         [('a.b', '{"version": 1}'), ('a.b', '[]')]),
            'the machines section given twice': ([('karplus', engine(36))],
                                                 [(MACHINES, machines_section([('karplus', engine(37))]))]),
        }
        tracks = {0: [36, 37, 38]}
        expected = {'a machine listed again': {0: [36, 41, 38]},
                    'an invalid entry replaced': {0: [36, 41, 38]},
                    'a valid entry replaced by an invalid one': tracks,
                    'a field given twice': {0: [36, 41, 38]},
                    'a claim withdrawn': {0: [41, PRISM, 38]},
                    'a claim added': {0: [36, PRISM, 38]},
                    'an invalid section replaced': {0: [36, 41, 38]},
                    'a valid section replaced by an invalid one': tracks,
                    'the machines section given twice': {0: [36, 41, 38]}}
        for name, (machines, sections) in cases.items():
            with self.subTest(name):
                self.check(raw_companion(machines, sections), expected[name], tracks=tracks)
        # Only the last sections object counts, and the last binding.
        raw = raw_companion([('karplus', engine(37))]).decode()
        self.check(('{"sections": {}, ' + raw[1:]).encode(), {0: [36, 41, 38]}, tracks=tracks)
        self.check((raw[:-1] + ', "sections": {}}').encode(), tracks, tracks=tracks)
        self.check((raw[:-1] + ', "project": {"bytes": 1, "crc32": "00000000"}}').encode(), tracks, tracks=tracks)

    def test_both_readers_use_one_machine_id_rule_and_limit(self):
        tracks = {0: [36, 50]}
        listed = lambda *names: [(name, '{"engine": 50, "page": 99}') for name in names]
        for names, expected in (((), {0: [36, 50]}),
                                (('int', 'prism', 'sdk_x', 'a', 'a_2345678901234'), {0: [36, PRISM]}),
                                (('Karplus',), tracks), (('a23456789012345x',), tracks), (('_a',), tracks),
                                (('caf\\u00e9',), tracks), (('9lives',), tracks), (('',), tracks)):
            with self.subTest(names=names):
                self.check(raw_companion(listed(*names)), expected, tracks=tracks)
        many = [(f'm{i}', '{"engine": 99, "page": 99}') for i in range(MACHINE_LIMIT - 1)]
        karplus = ('karplus', '{"engine": 36, "page": 84}')
        self.check(raw_companion(many + [karplus, ('m0', '{"engine": 98, "page": 1}')]), {0: [41, 50]}, tracks=tracks)
        self.check(raw_companion(many + [karplus, ('m', '{"engine": 99, "page": 1}')]), tracks, tracks=tracks)

    def test_numbers_beyond_the_records_are_never_mapped(self):
        tracks = {0: [36, 0, 62]}
        machines = [('karplus', '{"engine": -36, "page": 84}'), ('fm2op', '{"engine": -0, "page": 60}'),
                    ('macroosc', '{"engine": 256, "page": 61}'), ('gone', '{"engine": 62, "page": 61}')]
        self.check(raw_companion(machines), {0: [36, 35, PRISM]}, tracks=tracks)

    def test_numbers_above_the_stock_imm7_bound_are_mapped(self):
        # The relocated engine table runs to 256: a machine numbered past 63 there that
        # this firmware lacks falls back like any other.
        tracks = {0: [36, 200, 255]}
        machines = [('karplus', '{"engine": 36, "page": 84}'), ('high', '{"engine": 200, "page": 200}'),
                    ('top', '{"engine": 255, "page": 255}')]
        self.check(raw_companion(machines), {0: [41, PRISM, PRISM]}, tracks=tracks)

    def test_any_json_form_reads_the_same(self):
        document = json.loads(companion(PROJECT, SAVED))
        document['later'] = [1, {'nested': [True, None, -2.5e3]}]
        document['sections']['someone.tuning'] = {'version': 3, 'scale': [0, 2, 4], 'name': 'café \U0001d11e'}
        compact = json.dumps(dict(reversed(list(document.items()))), separators=(',', ':'), ensure_ascii=True)
        compact = compact.replace('open-xy-project', 'open-xy-pr\\u006fject')
        expected = self.load(companion(PROJECT, SAVED))
        # Lone surrogate halves, kept as Python keeps them, whatever escape follows.
        lone = compact[:-1] + r', "lone": "\ud800\n\udbff\ud800\udc00x\udc00\ud800\"\ud800"}'
        for raw in (compact.encode(), json.dumps(document, ensure_ascii=False, indent='\t').encode('utf-8'),
                    b'\r\n ' + compact.encode() + b' \n', lone.encode()):
            with self.subTest(raw=raw[:40]):
                self.check(raw, expected)

    def test_a_companion_that_does_not_apply_leaves_the_project_as_saved(self):
        document = json.loads(companion(PROJECT, SAVED))
        machines = document['sections'][MACHINES]
        cases = {
            'binding: project saved since': companion(PROJECT + b'!', SAVED),
            'binding: same size, other bytes': companion(bytes(reversed(PROJECT)), SAVED),
            'newer envelope': edited(document, version=2),
            'newer section': edited(document, sections={MACHINES: dict(machines, version=2)}),
            'other profile': companion(PROJECT, SAVED, profile='opxy-9.9.9'),
            'other format': edited(document, format='other'),
            'no binding': json.dumps({k: v for k, v in document.items() if k != 'project'}).encode(),
            'uppercase crc': edited(document, project={'bytes': len(PROJECT), 'crc32': document['project']['crc32'].upper()}),
            'float bytes': edited(document, project={'bytes': float(len(PROJECT)), 'crc32': document['project']['crc32']}),
            'bad section name': edited(document, sections=dict(document['sections'], Bad={'version': 1})),
            'section without version': edited(document, sections=dict(document['sections'], **{'a.b': {}})),
            'machine with a float': edited(document, sections={MACHINES: dict(machines, machines={'karplus': {'engine': 41.0, 'page': 90}})}),
            'machine without page': edited(document, sections={MACHINES: dict(machines, machines={'karplus': {'engine': 41}})}),
            'truncated': companion(PROJECT, SAVED)[:-3],
            'trailing data': companion(PROJECT, SAVED) + b'{}',
            'invalid utf-8': companion(PROJECT, SAVED).replace(b'"version": 1\n}', b'"version": 1, "x": "\xc0\xaf"\n}'),
            'over the reader limit': companion(PROJECT, SAVED) + b' ' * LIMIT,
            'NaN': edited(document, later=float('nan')),
            'Infinity': edited(document, later=[float('-inf'), float('inf')]),
            'a lone high half before an invalid escape':
                companion(PROJECT, SAVED).replace(b'"version": 1\n}', b'"version": 1, "x": "\\ud800\\q"\n}'),
            'empty': b'',
        }
        for name, raw in cases.items():
            with self.subTest(name):
                self.check(raw, TRACKS)

    def test_the_loader_log_learns_what_the_reader_made_of_the_companion(self):
        # sdk_companion_outcome (ProjectCompanion.hpp), which the machine loader logs.
        def outcome(raw, project=PROJECT):
            with tempfile.TemporaryDirectory(prefix='companion-') as directory:
                song = Path(directory) / 'song.xy'
                song.write_bytes(project)
                if raw is not None:
                    (Path(directory) / 'song.oxy').write_bytes(raw)
                run = subprocess.run([str(self.reader), str(song), '1', '0:41'], capture_output=True, text=True,
                                     timeout=30)
            self.assertEqual(run.returncode, 0, run.stderr)
            return run.stderr.split()
        self.assertEqual(outcome(None), ['companion=0'])
        self.assertEqual(outcome(b'{'), ['companion=1'])
        self.assertEqual(outcome(companion(PROJECT, SAVED, profile='opxy-9.9.9')), ['companion=1'])
        # Saved since without it (as stock saves): the numbers stay as saved.
        self.assertEqual(outcome(companion(PROJECT, SAVED), project=PROJECT + b'!'), ['companion=2'])
        self.assertEqual(outcome(companion(PROJECT, SAVED)), ['companion=4'])

    def test_exactly_64_kib_is_read(self):
        raw = companion(PROJECT, SAVED)
        raw += b' ' * (LIMIT - len(raw))
        self.check(raw, self.load(companion(PROJECT, SAVED)))

    def test_no_companion_or_a_failed_load_changes_nothing(self):
        self.assertEqual(self.load(None), TRACKS)
        self.assertEqual(self.load(companion(PROJECT, SAVED), result=0), TRACKS)

    def test_every_load_reaches_the_reader_through_one_reviewed_call(self):
        hooks = [p for p in config()['patches'] if p.get('symbol') == 'sdk_project_load']
        self.assertEqual([(p['address'], p['file_offset'], p['before'], p['call']) for p in hooks],
                         [('0x8d58913e', '0x1c039a', '00e3e984', True)])


# Players' type numbers (open-xy.player-types): the saving firmware's and this one's. The report that
# found it: five players at 31, 30, 29, 27 and 19 opened where they are 6..10.
SAVING_PLAYERS = {'probeplayer': 31, 'probetones': 30, 'probeheld': 29, 'probeloop': 27, 'probesaved': 19}
HERE_PLAYERS = {'probeplayer': 6, 'probetones': 7, 'probeheld': 8, 'probeloop': 9, 'probesaved': 10}
ARPEGGIO = projects.PLAYER_FALLBACK


def player_layout(players, machines=SAVED):
    """A layout of `machines` and `players` (their types; pages 201 on)."""
    return dict(machines, **{name: {'player': n, 'page': 201 + i} for i, (name, n) in enumerate(sorted(players.items()))})


def players_env(players):
    return dict(os.environ, PLAYERS=','.join(f'{name}:{n}' for name, n in players.items()))


class PlayerTypes(unittest.TestCase):
    """A project's player types follow their players by machine ID (open-xy.player-types), with
    the real reader (tests/fixtures/project_load.cpp) and tooling/projects.py agreeing."""

    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='player-types-')
        cls.reader = host_writer(Path(cls.folder.name), 'project_load.cpp')

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def load(self, raw, players, here=HERE_PLAYERS, current=None, project=PROJECT, machines=None):
        """Each track's pattern player types after the firmware with players `here` loads `project`,
        saved with types `players` by track, beside companion bytes `raw`; `current` selects tracks'
        patterns in the current scene, `machines` gives tracks' engine numbers."""
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            song = Path(directory) / 'song.xy'
            song.write_bytes(project)
            if raw is not None:
                (Path(directory) / 'song.oxy').write_bytes(raw)
            specs = [f"{t}:{','.join(map(str, n))}" for t, n in (machines or {}).items()]
            specs += [f"p{t}:{','.join(map(str, n))}" for t, n in players.items()]
            specs += [f's{t}:{k}' for t, k in (current or {}).items()]
            run = subprocess.run([str(self.reader), str(song), '1', *specs], capture_output=True, text=True,
                                 timeout=30, env=players_env(here))
        self.assertEqual(run.returncode, 0, run.stderr)
        return {int(t[1:]): [int(n) for n in numbers.split(',')]
                for t, numbers in (line.split(':') for line in run.stdout.split()) if t.startswith('p')}

    def check(self, raw, players, expected, here=HERE_PLAYERS, current=None, **kwargs):
        loaded = self.load(raw, players, here, current, **kwargs)
        self.assertEqual(loaded, expected)
        # tooling/projects.py agrees: the same translation of every saved type.
        try:
            document = parse(raw)
        except (ValueError, TypeError):
            document = None
        layout = player_layout(here, HERE)
        selected = {t: types[(current or {}).get(t, 0)] for t, types in players.items() if (current or {}).get(t, 0) < len(types)}
        table = projects.player_translation(document, kwargs.get('project', PROJECT), layout, selected) if document else {}
        self.assertEqual(loaded, {t: [table.get(n, n) for n in types] for t, types in players.items()}, 'tooling/projects.py agrees')

    def test_players_keep_their_machines_whatever_their_numbers(self):
        raw = companion(PROJECT, player_layout(SAVING_PLAYERS))
        saved = {t: [n] for t, n in enumerate(SAVING_PLAYERS.values())}
        self.check(raw, saved, {t: [n] for t, n in enumerate(HERE_PLAYERS.values())})
        # Without the companion, as stock reads them: types no player has here.
        self.assertEqual(self.load(None, saved), saved)

    def test_two_players_trade_numbers_at_once(self):
        saving = {'probeplayer': 7, 'probetones': 6}
        here = {'probeplayer': 6, 'probetones': 7}
        self.check(companion(PROJECT, player_layout(saving)), {0: [6, 7, 6], 3: [7]}, {0: [7, 6, 7], 3: [6]}, here)

    def test_several_patterns_of_one_track_each_keep_their_player(self):
        raw = companion(PROJECT, player_layout(SAVING_PLAYERS))
        self.check(raw, {2: [31, 0, 19, 30, 3, 27, 29, 31]}, {2: [6, 0, 10, 7, 3, 9, 8, 6]})

    def test_a_missing_player_never_opens_whatever_holds_its_number(self):
        saving = {'probeplayer': 6, 'probegone': 7, 'probetones': 8}
        here = {'probeplayer': 7, 'probetones': 6}  # probegone's 7 is probeplayer's here
        self.check(companion(PROJECT, player_layout(saving)), {0: [6, 7, 8], 4: [7]}, {0: [7, ARPEGGIO, 6], 4: [ARPEGGIO]},
                   here)
        # Its type free here: Arpeggio all the same, which stock would also make of it.
        self.check(companion(PROJECT, player_layout(saving)), {0: [7]}, {0: [ARPEGGIO]}, {'probeplayer': 6})

    def test_a_player_whose_file_is_off_or_missing_keeps_its_number(self):
        # A loaded player's slot holds its number whether or not its file is there (the loader
        # answers for it, PlayerMachines.cpp): it is not missing.
        saving = {'probeplayer': 12, 'probetones': 13}
        self.check(companion(PROJECT, player_layout(saving)), {0: [12, 13]}, {0: [12, 13]}, saving)

    def test_a_number_two_listed_players_claim_trusts_neither(self):
        raw = companion(PROJECT, player_layout({'probeplayer': 9, 'probetones': 11}))
        raw = raw.replace(b'"probetones": 11', b'"probetones": 9')
        self.check(raw, {0: [9]}, {0: [ARPEGGIO]})

    def test_stock_types_and_unlisted_numbers_are_read_as_saved(self):
        raw = companion(PROJECT, player_layout({'probeplayer': 2, 'probetones': 31}))
        self.check(raw, {0: [0, 1, 2, 3, 4, 5, 30, 31, 32]}, {0: [0, 1, 2, 3, 4, 5, 30, 7, 32]})

    def test_a_companion_for_another_project_or_firmware_translates_nothing(self):
        raw = companion(PROJECT, player_layout(SAVING_PLAYERS))
        self.check(raw, {0: [31, 19]}, {0: [31, 19]}, project=PROJECT + b'!')
        other = companion(PROJECT, player_layout(SAVING_PLAYERS), profile='opxy-9.9.9')
        self.check(other, {0: [31, 19]}, {0: [31, 19]})
        # The section alone for other firmware, or a newer version: the machines still apply.
        for edit in (b'"profile": "opxy-9.9.9",\n      "version": 1\n    }\n  },',
                     b'"profile": "opxy-1.2.1",\n      "version": 2\n    }\n  },'):
            with self.subTest(edit=edit):
                changed = raw.replace(b'"profile": "opxy-1.2.1",\n      "version": 1\n    }\n  },', edit)
                self.assertNotEqual(changed, raw)
                self.check(changed, {0: [31, 19]}, {0: [31, 19]})
                self.assertEqual(self.engines(changed), ['0:41'])

    def test_an_invalid_entry_voids_the_section_and_nothing_else(self):
        document = parse(companion(PROJECT, player_layout(SAVING_PLAYERS)))
        for players in ({'probeplayer': 6, 'Bad': 7}, {'probeplayer': 1.5}, {'probeplayer': -1}, {'probeplayer': True},
                        {'probeplayer': '6'}, [], {f'p{i}': 6 + i % 26 for i in range(33)}):
            with self.subTest(players=players):
                document['sections'][projects.PLAYER_TYPES]['players'] = players
                raw = json.dumps(document).encode()
                self.check(raw, {0: [31, 19]}, {0: [31, 19]})
        # A valid section repeated: the last counts.
        valid = parse(companion(PROJECT, player_layout(SAVING_PLAYERS)))
        valid['sections'][projects.PLAYER_TYPES]['players'] = {'probeplayer': 19, 'probeplayer2': 6}
        text = json.dumps(valid)
        self.check(text.replace('"probeplayer2": 6', '"probeplayer": 31').encode(), {0: [31, 19]}, {0: [6, 19]})

    def test_a_project_saved_before_the_section_follows_the_players_it_names(self):
        # open-xy.players names track 0's and 5's players: each one's current pattern's type was it.
        document = parse(companion(PROJECT, SAVED))
        document['sections'][projects.PLAYERS] = {'version': 1, 'tracks': {
            '0': {'player': 'probesaved', 'state': 'AQID'}, '5': {'player': 'probegone', 'state': 'AQ=='}}}
        raw = json.dumps(document).encode()
        here = {'probesaved': 19, 'probeplayer': 31}
        # The type means that player in every pattern; a player missing here becomes Arpeggio.
        self.check(raw, {0: [8, 31], 5: [12], 6: [31]}, {0: [8, 19], 5: [ARPEGGIO], 6: [19]}, here, current={0: 1})
        # A stock type, or a current pattern the track does not have: nothing is certain.
        self.check(raw, {0: [3, 31], 5: [3]}, {0: [3, 31], 5: [3]}, here, current={0: 0})
        self.check(raw, {0: [31]}, {0: [31]}, here, current={0: 1})
        # Without player state, as saved.
        self.check(companion(PROJECT, SAVED), {0: [31], 5: [12]}, {0: [31], 5: [12]}, here)

    def test_a_project_saved_before_the_section_acts_only_where_certain(self):
        document = parse(companion(PROJECT, SAVED))
        tracks = {'0': {'player': 'probesaved', 'state': 'AQID'}, '1': {'player': 'probeheld', 'state': 'AQID'},
                  '2': {'player': 'probesaved', 'state': 'AQID'}, '3': {'player': 'probeloop', 'state': 'AQID'},
                  '4': {'player': 'probetones', 'state': ''}, '7': {'player': 'probeplayer', 'state': 'AQ'}}
        document['sections'][projects.PLAYERS] = {'version': 1, 'tracks': tracks}
        raw = json.dumps(document).encode()
        here = {'probesaved': 10, 'probeheld': 8, 'probeloop': 9, 'probetones': 7, 'probeplayer': 6}
        # 20 named twice for one player, 21 and 22 once each: certain. No bytes, or invalid base64: not named.
        saved = {0: [20], 1: [21], 2: [20], 3: [22], 6: [21], 4: [23], 7: [24]}
        self.check(raw, saved, {0: [10], 1: [8], 2: [10], 3: [9], 6: [8], 4: [23], 7: [24]}, here)
        # Then 21 named for two players, and probeloop at both 22 and 21: neither is certain.
        document['sections'][projects.PLAYERS]['tracks']['6'] = {'player': 'probeloop', 'state': 'AQID'}
        self.check(json.dumps(document).encode(), saved, {0: [10], 1: [21], 2: [10], 3: [22], 6: [21], 4: [23], 7: [24]}, here)
        # A section of the player types, even one that does not apply, is never second-guessed.
        document['sections'][projects.PLAYER_TYPES] = {'version': 2}
        self.check(json.dumps(document).encode(), saved, saved, here)

    def test_every_save_lists_each_players_type_by_id(self):
        players = {'probetones': 7, 'probeplayer': 31}
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            folder = Path(directory)
            writer, project = host_writer(folder, 'project_companion.cpp'), folder / 'song.xy'
            run = subprocess.run([str(writer), str(project), '1'], timeout=30, env=players_env(players))
            self.assertEqual(run.returncode, 0)
            raw = (folder / 'song.oxy').read_bytes()
            # The reference writer's bytes, from the same layout: sorted by ID, in canonical form.
            self.assertEqual(raw, companion(project.read_bytes(), player_layout(players), kept={'morph': b'stat\xff'}, home=own_home(raw, project)))
            self.assertLess(raw.index(b'"open-xy.player-types"'), len(raw))
            # Without players, no section: the companion before it.
            run = subprocess.run([str(writer), str(project), '1'], timeout=30, env=players_env({}))
            raw = (folder / 'song.oxy').read_bytes()
            self.assertEqual(raw, companion(project.read_bytes(), SAVED, kept={'morph': b'stat\xff'}, home=own_home(raw, project)))
            self.assertNotIn(b'player-types', raw)

    def test_a_control_reads_the_open_projects_name(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            writer = host_writer(Path(directory), 'project_companion.cpp')
            for name in ('', 'dusk', 'exactly fifteen', 'sixteen letters.', 'a name longer than sixteen'):
                run = subprocess.run([str(writer), name, '1', 'name'], capture_output=True, text=True, timeout=30)
                self.assertEqual(run.returncode, 0, name)
                self.assertEqual(run.stdout.strip('\n'), f'{name}|{name[:12]}||0')

    def test_an_older_reader_keeps_the_companion(self):
        # open-xy.player-types is any other owner's section to a reader before it, which then still
        # applies the machines; a player row in open-xy.machines would void the whole companion.
        raw = companion(PROJECT, player_layout(SAVING_PLAYERS))
        document = parse(raw)
        self.assertEqual(document['sections'][projects.PLAYER_TYPES],
                         {'players': SAVING_PLAYERS, 'profile': config()['id'], 'version': 1})
        self.assertNotIn('probeplayer', document['sections'][MACHINES]['machines'])
        with_row = json.loads(raw)
        with_row['sections'][MACHINES]['machines']['probeplayer'] = {'player': 31, 'page': 201}
        with self.assertRaisesRegex(ValueError, 'invalid numbers'):
            parse(json.dumps(with_row).encode())
        # The firmware reader: karplus's 36 is 41 here; a row with "player" voids the whole companion.
        self.assertEqual(self.engines(raw), ['0:41'])
        self.assertEqual(self.engines(json.dumps(with_row).encode()), ['0:36'])

    def engines(self, raw):
        """Track 0's engine 36 after a load beside companion bytes `raw`, as the reader prints it."""
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            song = Path(directory) / 'song.xy'
            song.write_bytes(PROJECT)
            (Path(directory) / 'song.oxy').write_bytes(raw)
            run = subprocess.run([str(self.reader), str(song), '1', '0:36'], capture_output=True, text=True, timeout=30,
                                 env=players_env(HERE_PLAYERS))
        self.assertEqual(run.returncode, 0, run.stderr)
        return run.stdout.split()


class PlayerTypesWithState(unittest.TestCase):
    """Players' project state and kept copies follow their players across builds that number them
    differently, and a project saved again comes back the same (tests/fixtures/player_project.cpp
    `types`, the real companion and player_project service)."""

    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='player-types-state-')
        cls.binary = host_writer(Path(cls.folder.name), 'player_project.cpp')

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    # The fixture's players in two builds: its own numbers, and another build's.
    FIRST = {'alpha': 6, 'beta': 7, 'gamma': 8, 'longest-machine': 9}
    SECOND = {'alpha': 9, 'beta': 8, 'gamma': 6, 'longest-machine': 7}

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='player-types-song-')
        self.addCleanup(self.temp.cleanup)
        self.path = lambda name: Path(self.temp.name) / name

    def run_build(self, build, *args, patterns=''):
        order = ('alpha', 'beta', 'gamma', 'longest-machine')
        env = dict(players_env(build), FIXTURE_TYPES=','.join(str(build[name]) for name in order),
                   FIXTURE_PATTERNS=patterns)
        result = subprocess.run([str(self.binary), 'types', *args], capture_output=True, text=True, timeout=30, env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.splitlines()

    def expected(self, alpha, gamma):
        """What the second build loads: track 0's patterns alpha then gamma, track 5's gamma, in its numbers."""
        words = str(8 << 16)
        return [f'types0:{alpha},{gamma}', f'types5:{gamma}',
                f'0:alpha:300:{player_sum(player_bytes(1, 300))}',
                f'0:gamma:state:40:{player_sum(player_bytes(9, 40))}', f'0:gamma:words:{words}',
                f'5:gamma:1024:{player_sum(player_bytes(5, 1024))}']

    def test_state_and_kept_copies_follow_their_players_and_saving_again_gives_the_same_bytes(self):
        song = self.path('song.xy')
        self.run_build(self.FIRST, 'save', str(song))
        first = song.with_suffix('.oxy').read_bytes()
        # delta's ID (longest-machine) is no machine ID, which a reader would refuse: never listed.
        listed = lambda build: {name: n for name, n in build.items() if name != 'longest-machine'}
        self.assertEqual(parse(first)['sections'][projects.PLAYER_TYPES]['players'], listed(self.FIRST))
        # Opened where the players have other numbers: each pattern keeps its player, each player its
        # bytes and the track's kept copies theirs; then saved there.
        again = self.path('again.xy')
        lines = self.run_build(self.SECOND, 'load', str(song), str(again), patterns='0:6,8;5:8')
        self.assertEqual(lines, self.expected(9, 6))
        second = again.with_suffix('.oxy').read_bytes()
        self.assertEqual(parse(second)['sections'][projects.PLAYER_TYPES]['players'], listed(self.SECOND))
        # Back in the first build, from the second's numbers: the same, and the same bytes saved.
        last = self.path('last.xy')
        self.assertEqual(self.run_build(self.FIRST, 'load', str(again), str(last), patterns='0:9,6;5:6'),
                         self.expected(6, 8))
        self.assertEqual(last.with_suffix('.oxy').read_bytes(), first)
        # And saved again in the same build: the same bytes.
        same = self.path('same.xy')
        self.run_build(self.SECOND, 'load', str(again), str(same), patterns='0:9,6;5:6')
        self.assertEqual(same.with_suffix('.oxy').read_bytes(), second)

    def test_a_project_saved_before_the_section_follows_its_players_state(self):
        song = self.path('song.xy')
        self.run_build(self.FIRST, 'save', str(song))
        document = parse(song.with_suffix('.oxy').read_bytes())
        del document['sections'][projects.PLAYER_TYPES]
        song.with_suffix('.oxy').write_text(json.dumps(document, indent=2, sort_keys=True) + '\n', encoding='utf-8')
        # Track 0's entry names alpha at its current pattern's 6, track 5's gamma at 8: certain.
        self.assertEqual(self.run_build(self.SECOND, 'load', str(song), patterns='0:6,8;5:8'), self.expected(9, 6))


class PlayerBytesAcrossBuilds(unittest.TestCase):
    """A project's player bytes, tracks' and kept copies', through a loader base where the players do not run, for
    every reason one may not, and back to a build that has them built in: the same bytes
    (tests/fixtures/waiting_players.cpp, with the loader's own stand-ins and rooms)."""

    # Five players as a built-in image numbers them, and as a loader base's state.json does.
    BUILT = 'probeplayer:31:64,probetones:30:1024,probeheld:29:3728,probeloop:27:1024,probesaved:19:64'
    LOADER = 'probeplayer:6:64,probetones:7:1024,probeheld:8:3728,probeloop:9:1024,probesaved:10:64'
    REASONS = ('running', 'nomodules', 'off', 'missing', 'refused', 'crash', 'nomemory')

    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        import loadable_source
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.folder = tempfile.TemporaryDirectory(prefix='player-bytes-')
        root = Path(cls.folder.name)

        def build(name, flags):
            out = root / name
            out.mkdir()
            for unit in ('PlayerMachines.cpp', 'PlayerLifecycle.cpp'):
                copy_unit(out, unit)
            (out / 'loader_players.inc').write_text(
                loadable_source.piece('waiting player') + '\n' + loadable_source.piece('player rooms'), encoding='utf-8')
            (out / 'loader_answers.inc').write_text(loadable_source.piece('player room answers'), encoding='utf-8')
            return host_writer(out, 'waiting_players.cpp', flags)
        cls.built = build('built', ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_SIZE(probeplayer,64) '
                                    'OPXY_PROJECT_BIG(probeheld,3728) OPXY_PROJECT_SIZE(probesaved,64)',))
        cls.loader = build('loader', ('-DOPXY_PLAYER_PROJECT_LOADED=1', '-DFIXTURE_LOADER=1'))

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def run_build(self, binary, players, *args, **moments):
        env = {k: v for k, v in os.environ.items() if not k.startswith('FIXTURE_')}
        env.update({'FIXTURE_PLAYERS': players, **{f'FIXTURE_{k.upper()}': v for k, v in moments.items() if v}})
        result = subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=60, cwd=self.work,
                                env=env)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def edited(self, edit='edit'):
        """The built-in image's edits, saved: what it prints of them."""
        self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
        self.addCleanup(shutil.rmtree, self.work, True)
        before = self.run_build(self.built, self.BUILT, 'builtin', edit, 'save', 'song.xy', 'print')
        self.assertEqual(self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.xy', 'print'), before)
        return before

    def reopened(self):
        return self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.xy', 'print')

    def trip(self, edit, reason, first, opening='open'):
        """The built-in image's edits, saved; opened and saved twice in the loader base; opened in the built-in image."""
        before = self.edited(edit)
        first_companion = (Path(self.work) / 'song.oxy').read_bytes()
        self.run_build(self.loader, self.LOADER, f'loader:{reason}:{first}', opening, 'song.xy', 'save', 'song.xy',
                       'save', 'song.xy')
        # Saved there: its own numbers, so a companion of its own.
        companion = parse((Path(self.work) / 'song.oxy').read_bytes())
        self.assertNotEqual(companion, parse(first_companion))
        self.assertEqual(companion['sections'][projects.PLAYER_TYPES]['players'],
                         {p.split(':')[0]: int(p.split(':')[1]) for p in self.LOADER.split(',')})
        return before, self.reopened()

    def test_every_reason_a_player_may_not_run_keeps_its_bytes(self):
        for reason in self.REASONS:
            for first in (0, 37):  # the players first (a start of enabled mods), or after held slots
                with self.subTest(reason=reason, first=first):
                    before, after = self.trip('edit', reason, first)
                    self.assertIn('5:probeheld:3728:3003069944', before)
                    self.assertEqual(after, before)

    def test_bytes_in_the_players_part_come_back_too(self):
        for reason in self.REASONS:
            with self.subTest(reason=reason):
                before, after = self.trip('edit-all', reason, 0)
                self.assertTrue((Path(self.work) / 'song@players.oxy').exists())
                self.assertEqual(len([line for line in before if line.startswith('kept')]), 40)
                self.assertEqual(after, before)

    # Saved before the tracks' players are built. Publication hands each track its entry; the track's next build
    # takes it. A save in between writes the entry as it came, not the empty player the track holds until then.
    def test_a_save_before_the_tracks_players_are_built_keeps_their_bytes(self):
        for reason in self.REASONS:
            with self.subTest(reason=reason):
                before, after = self.trip('edit', reason, 0, opening='open-lazy')
                self.assertIn('3:probeplayer:64:233663456', before)
                self.assertEqual(after, before)
        with self.subTest(build='builtin'):
            before = self.edited()
            self.run_build(self.built, self.BUILT, 'builtin', 'open-lazy', 'song.xy', 'save', 'song.xy', 'save',
                           'song.xy')
            self.assertEqual(self.reopened(), before)

    def test_a_build_during_the_save_writes_what_it_measured(self):
        for reason in ('running', 'nomodules'):
            with self.subTest(reason=reason, between='update'):
                before = self.edited()
                self.run_build(self.loader, self.LOADER, f'loader:{reason}:0', 'open-lazy', 'song.xy', 'save',
                               'song.xy', between='update')
                self.assertEqual(self.reopened(), before)
            # Another player picked on track 5 (its big entry, spilled without modules) between the save's measure and
            # its write, in the menu or by the sequencer's pattern change: the song file, written before, names the old
            # player, and the companion its bytes as measured. The block a spilled entry leaves is given back later on
            # the worker, never on the sequencer (the fixture's heap ends the run there).
            for between in ('pick:5:0', 'seqpick:5:0'):
                with self.subTest(reason=reason, between=between):
                    before = self.edited()
                    self.run_build(self.loader, self.LOADER, f'loader:{reason}:0', 'open-lazy', 'song.xy', 'save',
                                   'song.xy', between=between)
                    self.assertEqual(self.reopened(), before)

    # A track's entry its player has taken (a spilled one: kept as the entry's, the stand-in having no room), and the
    # sequencer's pattern change to another player: between the save's measure and write, or before the save.
    def test_the_sequencer_s_player_change_takes_and_gives_no_memory(self):
        before = self.edited()
        self.run_build(self.loader, self.LOADER, 'loader:nomodules:0', 'open', 'song.xy', 'save', 'song.xy',
                       between='seqpick:5:0')
        self.assertEqual(self.reopened(), before)
        before = self.edited()
        self.run_build(self.loader, self.LOADER, 'loader:nomodules:0', 'open', 'song.xy', 'seqpick', '5', '0', 'save',
                       'song.xy')
        self.assertEqual(self.reopened(), [line.replace('5:probeheld:3728:3003069944', '5:probeplayer:0:0')
                                           for line in before])

    # A project with a spilled kept copy (no room without modules), then one without kept copies: the first project's
    # block goes at that publication, and no copy of the second's is written with the first project's bytes.
    def test_the_last_project_s_spilled_copies_go_with_it(self):
        self.edited()
        first = parse((Path(self.work) / 'song.oxy').read_bytes())['sections'][projects.PLAYERS]['kept']['0']
        self.run_build(self.built, self.BUILT, 'builtin', 'save', 'empty.xy')
        out = self.run_build(self.loader, self.LOADER, 'loader:nomodules:0', 'open', 'song.xy', 'heap', 'open',
                             'empty.xy', 'heap', 'pick', '0', '2', 'change', '0', '9', 'pick', '0', '0', 'save',
                             'other.xy')
        self.assertNotEqual(out[0], 'heap:0')
        self.assertEqual(out[1], 'heap:0')
        kept = parse((Path(self.work) / 'other.oxy').read_bytes())['sections'].get(projects.PLAYERS, {}).get('kept', {})
        self.assertNotEqual(kept.get('0', {}).get('probeheld', {}).get('state'), first['probeheld']['state'])

    # A big room's entry waiting for its track's build when the player's file leaves (its room given back, no copy
    # of it kept anywhere): its bytes go to a spilled block, which the next save writes.
    def test_a_room_given_back_keeps_the_entries_waiting_in_it(self):
        self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
        self.addCleanup(shutil.rmtree, self.work, True)
        before = self.run_build(self.built, self.BUILT, 'builtin', 'edit-tracks', 'save', 'song.xy', 'print')
        self.assertIn('5:probeheld:3728:3003069944', before)
        self.run_build(self.loader, self.LOADER, 'loader:running:0', 'open-lazy', 'song.xy', 'leave', '2', 'save',
                       'song.xy')
        self.assertEqual(self.reopened(), before)
        # With no budget past what the start counts: the room's own bytes make way for the entry's.
        with self.subTest('a full budget'):
            self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.xy', 'save', 'song.xy')
            self.run_build(self.loader, self.LOADER, 'loader:running:0', 'open-lazy', 'song.xy', 'leave', '2', 'save',
                           'song.xy', tight='1')
            self.assertEqual(self.reopened(), before)
        # The sequencer builds the tracks' players while the worker takes that block: whole bytes still.
        with self.subTest('the players built meanwhile'):
            self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.xy', 'save', 'song.xy')
            self.run_build(self.loader, self.LOADER, 'loader:running:0', 'open-lazy', 'song.xy', 'arm', 'leave', '2',
                           'save', 'song.xy', taking='update')
            self.assertEqual(self.reopened(), before)

    # A spilled entry whose player has its room again: the save gives the block back, and the sequencer's pattern change
    # lets the same entry go while it does. The block goes back once (the fixture's heap ends the run otherwise).
    def test_a_block_given_back_as_the_sequencer_lets_its_entry_go_goes_once(self):
        self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
        self.addCleanup(shutil.rmtree, self.work, True)
        self.run_build(self.built, self.BUILT, 'builtin', 'edit-tracks', 'save', 'song.xy')
        out = self.run_build(self.loader, self.LOADER, 'loader:running:0', 'open-lazy', 'song.xy', 'leave', '2',
                             'update', 'place', '2', 'change', '5', '9', 'heap', 'arm', 'save', 'song.xy', 'save', 'song.xy',
                             'heap', giving='5:0')
        self.assertEqual(int(out[1].split(':')[1]), int(out[0].split(':')[1]) - 1)

    def test_what_the_user_does_while_an_entry_waits_wins(self):
        with self.subTest('another player picked'):
            before = self.edited()
            self.run_build(self.loader, self.LOADER, 'loader:running:0', 'open-lazy', 'song.xy', 'pick', '4', '0',
                           'save', 'song.xy')
            expect = ['4:probeplayer:0:0' if line.startswith('4:') else line for line in before]
            self.assertEqual(self.reopened(), expect)
        with self.subTest('the player built, then edited'):
            before = self.edited()
            self.run_build(self.loader, self.LOADER, 'loader:running:0', 'open-lazy', 'song.xy', 'update', 'change',
                           '3', '55', 'save', 'song.xy')
            after = self.reopened()
            self.assertNotIn('3:probeplayer:64:233663456', after)
            self.assertEqual([line for line in after if not line.startswith('3:')],
                             [line for line in before if not line.startswith('3:')])
        with self.subTest('another project opened'):
            self.edited()
            self.run_build(self.built, self.BUILT, 'builtin', 'save', 'empty.xy')
            self.run_build(self.built, self.BUILT, 'builtin', 'open-lazy', 'song.xy', 'open', 'empty.xy', 'save',
                           'other.xy')
            self.assertNotIn(projects.PLAYERS, parse((Path(self.work) / 'other.oxy').read_bytes())['sections'])


class EffectNumbersGivenUp(unittest.TestCase):
    """Earlier SDKs gave engines effect numbers; a layout now lets those go (tooling.machines
    number_layout). A project an earlier firmware saved reopens with its machines on the
    firmware built from that firmware's layout, through the companion the earlier one wrote."""

    def test_a_project_saved_before_the_move_opens_with_the_same_machines(self):
        from test_sample_services import HOST_CXX
        from tooling.machines import FIXED_NUMBERS, number_layout
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        rules = config()['identities']
        fixed = [(name, None, identity) for name, identity in FIXED_NUMBERS.items()]
        # The earlier firmware's layout.json, and the machines its companion lists: two synths
        # and a sample engine at effect numbers, one since dropped, and others outside them.
        earlier = {'bells': {'engine': 52, 'page': 130}, 'drone': {'engine': 40, 'page': 120},
                   'echo': {'effect': 23, 'page': 21}, 'fm2op': {'engine': 34, 'page': 82},
                   'gone': {'engine': 41, 'page': 140}, 'keys': {'engine': 45, 'page': 2},
                   'pad': {'engine': 98, 'page': 248}}
        # This build: the same machines less the dropped one, and an effect asking for drone's old
        # number, as an SDK 1.4 effect may.
        machines = [('bells', 'synth', {'engine': None, 'page': None}), ('drone', 'synth', {'engine': None, 'page': None}),
                    ('echo', 'effect', {'effect': None, 'page': 21}), ('fm2op', 'synth', {'engine': None, 'page': None}),
                    ('keys', 'sample', {'engine': None, 'page': 2}), ('pad', 'synth', {'engine': None, 'page': None}),
                    ('shimmer', 'effect', {'effect': 40, 'page': 21})]
        now = number_layout(rules, fixed, earlier, machines)
        for name in ('bells', 'drone', 'keys', 'gone'):
            self.assertEqual(now[name]['page'], earlier[name]['page'], name)
            self.assertNotIn(now[name]['engine'], rules['effects'], name)
        for name in ('echo', 'fm2op', 'pad'):
            self.assertEqual(now[name], earlier[name], name)
        self.assertEqual(now['shimmer'], {'effect': 40, 'page': 21})
        here = {name: now[name] for name, _kind, _requested in machines}
        rows = ''.join('{"%s", number(%d), number(%d), %s},\n' % (name, n.get('engine', n.get('effect')), n['page'],
                                                                  'true' if 'effect' in n else 'false')
                       for name, n in sorted(here.items()))
        # Instrument tracks and the CV track hold engines, sends effects (FirmwareReader).
        tracks = {0: [52, 40, 98, 34, 45, 41], 11: [40, 18], 14: [23, 40]}
        expected = {0: [here['bells']['engine'], here['drone']['engine'], 98, 34, here['keys']['engine'], PRISM],
                    11: [here['drone']['engine'], 18],
                    # Effect 40 was no machine's on the earlier firmware: a send never held it.
                    14: [23, 40]}
        with tempfile.TemporaryDirectory(prefix='companion-moved-') as directory:
            folder = Path(directory)
            (folder / 'rows.hpp').write_text(rows, encoding='utf-8')
            reader = host_writer(folder, 'project_load.cpp', ['-DCOMPANION_ROWS=<rows.hpp>'])
            song = folder / 'song.xy'
            song.write_bytes(PROJECT)
            (folder / 'song.oxy').write_bytes(companion(PROJECT, earlier))
            run = subprocess.run([str(reader), str(song), '1', *[f"{t}:{','.join(map(str, n))}" for t, n in tracks.items()]],
                                 capture_output=True, text=True, timeout=30)
        self.assertEqual(run.returncode, 0, run.stderr)
        loaded = {int(t): [int(n) for n in numbers.split(',')]
                  for t, numbers in (line.split(':') for line in run.stdout.split())}
        self.assertEqual(loaded, expected)
        # tooling/projects.py, the reference reader, agrees.
        table = translation(earlier, here)
        slot = lambda track: 'engine' if track < 14 else 'effect'
        self.assertEqual({t: [n if (slot(t), n) not in table else FALLBACK[slot(t)] if table[(slot(t), n)] is None
                              else table[(slot(t), n)] for n in numbers] for t, numbers in tracks.items()}, expected)


if __name__ == '__main__':
    unittest.main()
