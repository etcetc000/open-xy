"""Project companions: what each saved machine number meant, by machine ID."""
import base64
import json
import os
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest import mock

from platform_fixture import PROJECT_UNITS, copy_unit
from project_fixture import as_pair, opened, states, stored, told

from tooling.machines import LAYOUT_FORMAT
from tooling import native, platform_files, project_file, projects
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



def host_writer(folder, fixture='project_companion.cpp', flags=()):
    """A fixture of the firmware's real project units, built for the host."""
    from test_sample_services import HOST_CXX
    platform = ROOT / 'sdk/platform/opxy-1.2.1'
    stock = (platform / platform_files.relative('Stock.hpp')).read_text(encoding='utf-8')
    stock = stock.replace('typedef __UINTPTR_TYPE__ Address;', 'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
    for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
        stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                              'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
    (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
    for name in (*PROJECT_UNITS, 'TrackControlProject.cpp', 'PlayerProject.cpp', 'PlayerLoops.cpp', 'PlayerGlobal.cpp'):
        copy_unit(folder, name)
    # Use the SDK's host implementation of InterruptsMasked in all included units.
    binary = folder / (Path(fixture).stem + ('.exe' if os.name == 'nt' else ''))
    result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(folder),
                             '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                             '-I' + str(ROOT / 'tests/fixtures'), *flags,
                             str(ROOT / 'tests/fixtures' / fixture), '-o', str(binary)],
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
    """Players' project state (SDK 1.41): the real project units with the real player_project service
    (tests/fixtures/player_project.cpp)."""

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
        self.song = Path(self.temp.name) / 'song.openxy'

    def save(self):
        self.assertEqual(subprocess.run([str(self.binary), 'save', str(self.song)], timeout=30).returncode, 0)
        return opened(self.song)

    def load(self, *extra, left_out=False):
        lines, notice = told(self.run_fixture('load', str(self.song), *extra))
        self.assertEqual(notice, left_out)
        return lines

    NONE = ['0:none', '1:none', '2:none', '3:none', '5:none', 'again:none']

    def test_each_track_saves_its_players_bytes_whole_or_not_at_all(self):
        project = self.save()
        # Track 0's 300 bytes and track 5's full 1024; track 1's answer of 2000 is too large and
        # track 3's 0 is nothing: neither is listed, nor beta's track, which keeps none.
        self.assertEqual(states(project), {0: ('alpha', player_bytes(1, 300)), 5: ('gamma', player_bytes(5, 1024))})
        self.assertEqual(list(project.parts), [projects.PLAYERS])
        # The list of mods has them, though no pattern does.
        self.assertEqual(project.mods, [{'id': 'alpha'}, {'id': 'gamma'}])

    def run_fixture(self, *args):
        result = subprocess.run([str(self.binary), *args], capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def test_a_player_inside_a_change_of_its_state_keeps_the_bytes_last_saved(self):
        # Track 0's writing count stays odd through the second save (the sequencer inside a
        # change the GUI waits on in vain) after its State changed: the first save's bytes
        # stay, never a half-changed copy; gamma's are saved again.
        self.run_fixture('save', str(self.song), 'busy')
        self.assertEqual(states(opened(self.song)), {0: ('alpha', player_bytes(1, 300)), 5: ('gamma', player_bytes(5, 1024))})
        # With nothing saved before, the track is left out.
        self.run_fixture('save', str(self.song), 'busy-first')
        self.assertEqual(states(opened(self.song)), {5: ('gamma', player_bytes(5, 1024))})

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

    def test_a_refused_load_does_not_reach_the_next_project_in_its_buffer(self):
        # Stock refused the load after reading it, and the buffer holds another project when
        # it is published: nothing is restored.
        self.save()
        self.assertEqual(self.load('moved'), self.NONE)

    def test_a_load_gives_the_saved_bytes_to_each_tracks_next_build_once(self):
        self.save()
        self.assertEqual(self.load(), ['0:alpha:300:%d' % player_sum(player_bytes(1, 300)), '1:none', '2:none',
                                       '3:none', '5:gamma:1024:%d' % player_sum(player_bytes(5, 1024)), 'again:none'])

    def test_a_save_while_the_tracks_bytes_wait_has_them(self):
        whole, again = states(self.save()), self.song.with_name('again.openxy')
        self.load('waiting', str(again))
        self.assertEqual(states(opened(again)), whole)

    def test_another_project_published_gets_nothing(self):
        self.save()
        self.assertEqual(self.load('other'), self.NONE)

    def test_a_project_without_the_part_gets_nothing(self):
        project = self.save()
        del project.parts[projects.PLAYERS]
        stored(self.song, project)
        self.assertEqual(self.load(), self.NONE)

    def test_a_song_of_an_earlier_version_loads_its_players_unless_it_was_saved_since(self):
        project, whole = self.save(), self.load()
        song = self.song.with_suffix('.xy')
        for part in (False, True):
            as_pair(song, project, part)
            self.assertEqual(self.run_fixture('load', str(song)), whole)
        with song.open('ab') as f:
            f.write(b'\0')  # by stock, which doesn't touch the companion
        self.assertEqual(self.run_fixture('load', str(song)), self.NONE)

    def test_entries_beyond_the_limit_or_invalid_are_dropped_and_the_rest_kept(self):
        project = self.save()
        tracks = project.parts[projects.PLAYERS]['tracks']
        full = tracks['5']
        tracks['0'] = {'player': 'alpha', 'state': base64.b64encode(bytes(1025)).decode()}  # one byte over
        tracks['1'] = {'player': 'alpha', 'state': 'not base64!'}
        tracks['2'] = {'player': 'unknown', 'state': base64.b64encode(b'x').decode()}
        tracks['3'] = {'player': 'alpha', 'state': ''}
        tracks['9'] = full
        stored(self.song, project)
        self.assertEqual(self.load(left_out=True), ['0:none', '1:none', '2:none', '3:none',
                                       '5:gamma:1024:%d' % player_sum(player_bytes(5, 1024)), 'again:none'])
        project.parts[projects.PLAYERS]['version'] = 2  # a newer version: nothing
        stored(self.song, project)
        self.assertEqual(self.load(left_out=True), self.NONE)

    def kept_words(self):
        return ':'.join(str((k + 1) << 16) for k in range(8))

    def test_kept_copies_of_other_players_go_with_the_project_and_come_back(self):
        # Kept copies: track 0 keeps gamma (state and words) and delta (words); track 4, alpha
        # (state at full size) and gamma (an answer too large: only its words).
        self.run_fixture('kept', 'save', str(self.song))
        project = opened(self.song)
        section = project.parts[projects.PLAYERS]
        words = base64.b64encode(b''.join(((k + 1) << 16).to_bytes(4, 'little') for k in range(8))).decode()
        self.assertEqual(section['kept'], {
            '0': {'gamma': {'state': base64.b64encode(player_bytes(9, 40)).decode(), 'words': words},
                  'longest-machine': {'words': words}},
            '4': {'alpha': {'state': base64.b64encode(player_bytes(11, 1024)).decode()},
                  'gamma': {'words': words}},
        })
        self.assertEqual(section['tracks'], {'0': {'player': 'alpha', 'state': base64.b64encode(player_bytes(1, 300)).decode()}})
        own = '0:alpha:state:300:%d' % player_sum(player_bytes(1, 300))  # its own player's, until it is built
        self.assertEqual(self.run_fixture('kept', 'load', str(self.song)), [
            own,
            '0:gamma:state:40:%d' % player_sum(player_bytes(9, 40)),
            '0:gamma:words:' + self.kept_words(),
            '0:longest-machine:words:' + self.kept_words(),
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
        stored(self.song, project)
        # An ID given twice counts once, its last value deciding (as Python's json reads it).
        words = '"4": {'
        twice = json.dumps(section).replace(words, words + '"gamma": {"state": "%s"}, ' % base64.b64encode(b'old').decode(), 1)
        project.parts[projects.PLAYERS] = twice
        stored(self.song, project)
        self.assertEqual(self.run_fixture('kept', 'load', str(self.song)), [own, '4:gamma:words:' + self.kept_words()])

    def test_what_is_no_whole_base64_is_left_out(self):
        # Data after '=' padding; a part without a version gives nothing.
        project = self.save()
        tracks = project.parts[projects.PLAYERS]['tracks']
        tracks['0'] = {'player': 'alpha', 'state': 'AA==AAAA'}
        tracks['1'] = {'player': 'alpha', 'state': 'AAA='}
        stored(self.song, project)
        self.assertEqual(self.load(left_out=True)[:2], ['0:none', '1:alpha:2:0'])
        del project.parts[projects.PLAYERS]['version']
        stored(self.song, project)
        self.assertEqual(self.load(left_out=True), self.NONE)

    def test_a_state_before_its_player_is_left_out(self):
        # Sorted keys put the ID first, which says where the bytes go.
        project = self.save()
        tracks = project.parts[projects.PLAYERS]['tracks']
        tracks['0'] = {'state': 'AQI=', 'player': 'alpha'}
        tracks['1'] = {'player': 'alpha', 'state': 'AQI='}
        stored(self.song, project)
        lines = self.load(left_out=True)
        self.assertEqual(lines[0], '0:none')
        self.assertTrue(lines[1].startswith('1:alpha:2:'), lines[1])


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
        self.song = Path(self.temp.name) / 'song.openxy'

    def run_fixture(self, *args):
        result = subprocess.run([str(self.binary), *args], capture_output=True, text=True, timeout=30,
                                cwd=self.temp.name)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def test_the_declaring_player_saves_and_loads_up_to_its_room(self):
        # Track 1's alpha answers 2000: within its room now, saved whole and given back.
        self.run_fixture('save', str(self.song))
        self.assertEqual(states(opened(self.song)), {
            0: ('alpha', player_bytes(1, 300)), 1: ('alpha', player_bytes(2, 2000)), 5: ('gamma', player_bytes(5, 1024))})
        self.assertEqual(self.run_fixture('load', str(self.song)), [
            '0:alpha:300:%d' % player_sum(player_bytes(1, 300)), '1:alpha:2000:%d' % player_sum(player_bytes(2, 2000)),
            '2:none', '3:none', '5:gamma:1024:%d' % player_sum(player_bytes(5, 1024)), 'again:none'])

    def test_every_other_player_keeps_the_default_room(self):
        # gamma is given 1024 in the same build: more is refused on save and on load.
        self.run_fixture('save', str(self.song))
        project = opened(self.song)
        tracks = project.parts[projects.PLAYERS]['tracks']
        tracks['0'] = {'player': 'alpha', 'state': base64.b64encode(bytes(2001)).decode()}  # one byte over its room
        tracks['5'] = {'player': 'gamma', 'state': base64.b64encode(bytes(1025)).decode()}  # over the default
        stored(self.song, project)
        self.assertEqual(told(self.run_fixture('load', str(self.song))), ([
            '0:none', '1:alpha:2000:%d' % player_sum(player_bytes(2, 2000)), '2:none', '3:none', '5:none',
            'again:none'], True))
        # Kept copies: gamma's answer of 2000 is still too large (its words alone go), alpha's 1024 goes whole.
        self.run_fixture('kept', 'save', str(self.song))
        project = opened(self.song)
        kept = project.parts[projects.PLAYERS]['kept']
        self.assertEqual(sorted(kept['4']['gamma']), ['words'])
        self.assertEqual(base64.b64decode(kept['4']['alpha']['state']), player_bytes(11, 1024))
        # A kept alpha of its full room comes back; a kept gamma over the default is left out whole.
        kept['4']['alpha']['state'] = base64.b64encode(player_bytes(11, 2000)).decode()
        kept['4']['gamma']['state'] = base64.b64encode(bytes(1025)).decode()
        stored(self.song, project)
        lines = self.run_fixture('kept', 'load', str(self.song))
        self.assertIn('4:alpha:state:2000:%d' % player_sum(player_bytes(11, 2000)), lines)
        self.assertEqual([line for line in lines if line.startswith('4:gamma')], [])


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
        self.song = self.path('song.openxy')
        self.run_fixture(self.built, 'big', 'save', str(self.song))

    def path(self, name):
        return Path(self.temp.name) / name

    def run_fixture(self, binary, *args):
        result = subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=30, cwd=self.temp.name)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout.splitlines()

    def players(self, song):
        """Track 0's entry and the kept alpha copies on tracks 4 and 5 (state and words), as saved (base64)."""
        section = opened(song).parts.get(projects.PLAYERS, {})
        entry = section.get('tracks', {}).get('0', {})
        kept = {track: section.get('kept', {}).get(track, {}).get('alpha') for track in ('4', '5')}
        return (entry.get('player'), entry.get('state')), kept

    def test_a_loaded_player_reads_what_a_built_in_one_does(self):
        built = self.run_fixture(self.built, 'big', 'load', str(self.song))
        self.assertEqual(built[0].split(':')[:3], ['0', 'alpha', '3000'])
        self.assertEqual([line.split(':')[:2] for line in built[1:]], [['kept4', '2500'], ['kept5', '3000']])
        # Its room grows from the service's buffers as the entry and the kept copies pass 1024 bytes, and the staged
        # copies are installed from the room.
        loaded = self.run_fixture(self.loaded, 'big', 'load', str(self.song), 'room', str(self.path('again.openxy')))
        self.assertEqual(loaded[:3], built)
        self.assertEqual(loaded[3], 'refused:0 spills:0 blocks:0')
        self.assertEqual(self.players(self.path('again.openxy')), self.players(self.song))

    def test_without_a_room_the_bytes_are_kept_as_they_came(self):
        # No room for it (the heap refused it, or its file is missing): the entry and each kept copy are spilled, given
        # to no load (the stand-in cannot hold them; a kept copy keeps its words) and saved again whole, twice over.
        for case, refused in (('nomem', 3), ('unknown', 0)):  # the room asked for once by the entry and each copy
            with self.subTest(case):
                first, second = self.path(case + '1.openxy'), self.path(case + '2.openxy')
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
        other = self.path('other.openxy')
        self.run_fixture(self.loaded, 'save', str(other))  # nothing of alpha's above 1024 bytes
        lines = self.run_fixture(self.loaded, 'big', 'switch', str(self.song), str(other), str(self.path('again.openxy')))
        self.assertEqual(lines, ['blocks:0', 'blocks:3', 'blocks:0'])
        # (The fixture forgets no old kept copy at a publication, as the device does: their words stay, never the bytes.)
        self.assertFalse([copy for copy in self.players(self.path('again.openxy'))[1].values() if copy and 'state' in copy])

    def test_with_no_memory_at_all_the_bytes_are_lost_and_counted(self):
        lines = self.run_fixture(self.loaded, 'big', 'load', str(self.song), 'nospill', str(self.path('again.openxy')))
        self.assertEqual(lines, ['0:none', 'kept4:none', 'kept5:none', 'refused:6 spills:0 blocks:0'])
        self.assertEqual(self.players(self.path('again.openxy')), ((None, None), {'4': None, '5': None}))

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
            song = folder / 'song.openxy'
            run = lambda *args: subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=30, cwd=directory)
            self.assertEqual(run('save', str(song)).returncode, 0)
            # gamma's 1024 bytes pass its room: not saved; alpha's 300 are.
            project = opened(song)
            self.assertEqual(states(project), {0: ('alpha', player_bytes(1, 300))})
            # An entry over its room is refused on load; one within it comes back.
            tracks = project.parts[projects.PLAYERS]['tracks']
            tracks['5'] = {'player': 'gamma', 'state': base64.b64encode(player_bytes(5, 101)).decode()}
            tracks['3'] = {'player': 'alpha', 'state': base64.b64encode(player_bytes(4, 1024)).decode()}
            stored(song, project)
            out = run('load', str(song))
            self.assertEqual(out.returncode, 0, out.stderr)
            self.assertEqual(told(out.stdout.splitlines()), ([
                '0:alpha:300:%d' % player_sum(player_bytes(1, 300)), '1:none', '2:none',
                '3:alpha:1024:%d' % player_sum(player_bytes(4, 1024)), '5:none', 'again:none'], True))
            tracks['5'] = {'player': 'gamma', 'state': base64.b64encode(player_bytes(5, 100)).decode()}
            stored(song, project)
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
        # A save writes tracks 0 and 3 and track 4's kept copy, each with its own track's bytes. With tracks 0's and 3's swapped, they see the other's.
        self.assertEqual(self.run_in(folder, binary, 'extras'), ['saves:3 mismatched:0'])
        self.assertEqual(self.run_in(folder, binary, 'extras', 'swapped'), ['saves:3 mismatched:2'])
        # The rest of the service is as without the extras.
        song = folder / 'song.openxy'
        self.run_in(folder, binary, 'save', str(song))
        self.assertEqual(states(opened(song)), {0: ('alpha', player_bytes(1, 300)), 1: ('alpha', player_bytes(2, 2000)),
                                                5: ('gamma', player_bytes(5, 1024))})

    def test_a_big_rooms_kept_copies_wait_in_its_own_buffers(self):
        # alpha declares 4000 bytes: its kept copy (4044 bytes staged) waits in alpha's own buffers,
        # so the slot's 5024 still hold gamma's (1068): both come back, gamma's words too.
        flags = ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(alpha,4000)', '-DFIXTURE_ALPHA_ROOM=4000')
        folder, binary = self.build('big', flags)
        song = folder / 'song.openxy'
        self.run_in(folder, binary, 'kept', 'save', str(song))
        project = opened(song)
        copies = project.parts[projects.PLAYERS]['kept']['4']
        copies['alpha']['state'] = base64.b64encode(player_bytes(11, 4000)).decode()
        copies['gamma']['state'] = base64.b64encode(player_bytes(12, 1024)).decode()
        stored(song, project)
        lines = [line for line in self.run_in(folder, binary, 'kept', 'load', str(song)) if line.startswith('4:')]
        # The fixture prints the sum of the bytes a State holds (2044 at most).
        self.assertEqual(lines, ['4:alpha:state:4000:%d' % player_sum(player_bytes(11, 4000)[:2044]),
                                 '4:gamma:state:1024:%d' % player_sum(player_bytes(12, 1024)),
                                 '4:gamma:words:' + PlayerProjectState.kept_words(None)])
        # Over its room it is left out whole; published for another project, nothing is installed.
        copies['alpha']['state'] = base64.b64encode(player_bytes(11, 4001)).decode()
        stored(song, project)
        lines = [line for line in self.run_in(folder, binary, 'kept', 'load', str(song)) if line.startswith('4:')]
        self.assertEqual([line for line in lines if line.startswith('4:alpha')], [])
        self.assertEqual(self.run_in(folder, binary, 'kept', 'load', str(song), 'other'), [])


class PlayerProjectFull(unittest.TestCase):
    """Everything a project can hold at once: alpha at 3728 bytes on all eight tracks, each keeping gamma (1024 bytes
    and its words), the step locks at their most (24 KiB), and 176 of 300 installed machines in its patterns."""

    FLAGS = ('-DOPXY_PLAYER_PROJECT_SIZES=OPXY_PROJECT_BIG(alpha,3728)', '-DFIXTURE_ALPHA_ROOM=3728', '-DFIXTURE_LOCKS',
             '-DFIXTURE_MACHINES=300')

    def test_all_of_it_comes_back(self):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        with tempfile.TemporaryDirectory(prefix='players-full-') as directory:
            folder = Path(directory)
            binary = host_writer(folder, 'player_project.cpp', self.FLAGS)

            def run(how, song):
                result = subprocess.run([str(binary), 'full', how, str(song)], capture_output=True, text=True, timeout=60)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                return result.stdout.splitlines()
            song, old = folder / 'song.openxy', folder / 'old.xy'
            run('save', song)
            project = opened(song)
            self.assertEqual([mod['id'] for mod in project.mods],
                             sorted(['alpha', 'gamma', *('m%03d' % i for i in (*range(144), *range(200, 232)))]))
            tracks = ['%d:3728:%d' % (t, player_sum(player_bytes((17 * t + 1) & 255, 3728))) for t in range(8)]
            locks = 'locks:%d:1' % (24 * 1024)
            whole = tracks + ['%d:gamma:1024:%d' % (t, 8 << 16) for t in range(8)] + [locks]
            self.assertEqual(run('load', song), whole)
            # Open-XY up to 0.9 put what its companion had no room for in a file of its own.
            document = as_pair(old, project, part=True)
            self.assertEqual(projects.part_status(document, old), 'ok')
            self.assertEqual(run('load', old), whole)
            none = ['%d:none' % t for t in range(8)] + [locks]
            # Another save's part, one that is no JSON, and none.
            part = projects.part_path(old)
            for raw in (part.read_bytes().replace(b'"A', b'"B', 1), b'{"format": ', None):
                part.unlink() if raw is None else part.write_bytes(raw)
                self.assertEqual(run('load', old), none)
                self.assertNotEqual(projects.part_status(document, old), 'ok')


class FirmwareWriter(unittest.TestCase):
    def setUp(self):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')

    # The fixture's numbers as the file lists them, a kit machine left out of the selection omitted.
    LISTED = [{'id': 'karplus', 'engine': 36}, {'id': 'pingpong', 'effect': 40}, {'id': 'timestretch', 'engine': 35}]
    MINE = base64.b64encode(b'stat\xff').decode()

    def control(self, machines=None, aux=None):
        """What track control and the aux tracks keep, as `kept` finds it."""
        part = {'version': 1}
        if machines:
            part['machines'] = machines
        if aux:
            part['aux'] = {str(track): {str(pattern): base64.b64encode(struct.pack('<8i', *controls)).decode()
                                        for pattern, controls in patterns.items()} for track, patterns in aux.items()}
        return part

    def kept(self, song):
        """The same of a file, without which project it is."""
        return {key: value for key, value in opened(song).parts['open-xy.control'].items() if not key.startswith('home')}

    def song(self, fixture='project_companion.cpp'):
        """A fixture, the song it saves, and a function that runs it on that song and gives what it prints."""
        folder = tempfile.TemporaryDirectory(prefix='project-')
        self.addCleanup(folder.cleanup)
        writer, song = host_writer(Path(folder.name), fixture), Path(folder.name) / 'song.openxy'

        def run(*args, path=song, **env):
            result = subprocess.run([str(writer), str(path), *args], capture_output=True, text=True, timeout=30,
                                    env=dict(os.environ, **env))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            return result.stdout
        return song, run

    def test_writes_the_file_the_reference_writes(self):
        song, run = self.song()
        run('1')
        project = opened(song)
        self.assertEqual(project.mods, sorted(self.LISTED + [{'id': 'morph'}], key=lambda mod: mod['id']))
        self.assertEqual(list(project.parts), ['open-xy.control'])
        self.assertEqual(self.kept(song), self.control({'morph': self.MINE}))
        self.assertEqual(len(project.data), 5000)
        self.assertEqual(song.read_bytes(), project_file.write(project.data, project.mods, project.parts, '0.9.9'))

    def test_track_control_keeps_its_bytes_with_the_project(self):
        song, run = self.song()
        run('1')
        self.assertEqual(run('1', 'read'), '73746174ff/5\n')
        # A new project, clean or random, gives the machine nothing; nor does a new
        # project stock refuses while one is loading, which leaves the machine alone.
        self.assertEqual(run('1', 'clear'), '/0\n')
        self.assertEqual(run('1', 'random'), '/0\n')
        self.assertEqual(run('1', 'busy'), 'none\n')
        self.assertEqual(run('0', 'read'), 'none\n')  # a failed load
        project = opened(song)
        old = song.with_suffix('.xy')
        as_pair(old, project)
        self.assertEqual(run('1', 'read', path=old), '73746174ff/5\n')
        old.write_bytes(project.data + b'!')  # saved since by stock
        self.assertEqual(run('1', 'read', path=old), '/0\n')
        old.with_suffix('.oxy').unlink()
        self.assertEqual(run('1', 'read', path=old), '/0\n')
        project.parts['open-xy.control']['version'] = 2  # from a newer Open-XY
        stored(song, project)
        self.assertEqual(run('1', 'read'), '/0\n')

    def test_a_save_keeps_the_data_of_machines_that_are_not_running(self):
        song, run = self.song()
        run('1')
        project = opened(song)

        def again(machines, mode='again', **env):
            """What track control machines have after a load and a save, and how many were held between them."""
            project.parts['open-xy.control'] = self.control(machines)
            stored(song, project)
            _, held, *self.left_out = run('1', mode, **env).split()
            return int(held), opened(song).parts.get('open-xy.control', {}).get('machines', {})

        # Off: its bytes come back as they were, among machines this firmware lacks, in ID order.
        others = {'absent': 'QUJD', 'a-long.name_' + 'x' * 51: 'QQ==', 'morph': 'eHl6', 'zebra': 'QQ=='}
        self.assertEqual(again(others, OFF='1'), (4, others))
        # They are in the list of mods, so that a computer can say what the project needs.
        self.assertLessEqual({'absent', 'zebra'}, {mod['id'] for mod in opened(song).mods})
        # On: it keeps its own, and the others' stay.
        self.assertEqual(again(others), (3, dict(others, morph=self.MINE)))
        self.assertEqual(again({'morph': 'eHl6'}), (0, {'morph': self.MINE}))
        self.assertFalse(self.left_out)
        # What it holds need not fit the machine.
        long = {'morph': 'QUJD' * 1000}
        self.assertEqual(again(long, OFF='1'), (1, long))
        # What is no machine's data is left out.
        self.assertEqual(again({'Bad': 'QQ==', 'x' * 64: 'QQ==', '1st': 'QQ==', 'num': 5, 'esc': 'a"b', 'odd': '%not base64', 'ok': 'QQ=='},
                               OFF='1'), (1, {'ok': 'QQ=='}))
        self.assertTrue(self.left_out)
        # A new project has nothing of the last one's; without room, the project still opens and saves.
        self.assertEqual(again(others, 'next', OFF='1'), (4, {}))
        self.assertEqual(again(others, OFF='1', FULL='1'), (0, {}))
        self.assertTrue(self.left_out)
        # A machine here that has no room for its bytes doesn't take them.
        self.assertEqual(again(long), (0, {'morph': self.MINE}))
        self.assertTrue(self.left_out)
        # Nor does the aux service take controls it can't place.
        project.parts['open-xy.control'] = {'version': 1, 'aux': {'11': {'16': 'AAAA'}}}
        stored(song, project)
        self.assertIn('left-out', run('1', 'again'))

    def test_a_machine_hears_that_its_project_is_a_copy(self):
        song, run = self.song()
        folder = song.parent
        name = lambda stem, ending='.openxy': (folder / (stem + ending)).as_posix()
        part = lambda stem: opened(folder / f'{stem}.openxy').parts['open-xy.control']
        home = lambda stem: base64.b64decode(part(stem)['home']).decode()
        copy = lambda stem, to: shutil.copyfile(name(stem), name(to))
        duplicate = lambda stem, to, ending='.openxy', **env: run('1', 'copy', path=name(stem, ending), TO=name(to), **env).strip()
        heard = lambda stem, open=None, **env: run('1', 'heard', path=name(stem), OPEN=name(open or stem), **env).strip()
        save_as = lambda stem, to, **env: run('1', 'as', path=name(stem), OPEN=name(stem), TO=name(to), **env).strip()
        none, new = '00000000/5', '^(?!0{8})[0-9a-f]{8}/5$'
        run('1')
        self.assertEqual(home('song'), name('song'))
        self.assertEqual(heard('song'), none)

        # Duplicated on the OP-XY: the same file under another name, with a number of its own.
        self.assertEqual(duplicate('song', 'two', TIME='5'), '1')
        self.assertEqual(duplicate('song', 'three', TIME='5'), '1')
        first, second = opened(song), opened(folder / 'two.openxy')
        self.assertNotEqual(part('two')['home-stamp'], part('song')['home-stamp'])
        second.parts['open-xy.control']['home-stamp'] = part('song')['home-stamp']
        self.assertEqual((second.data, second.mods, second.parts), (first.data, first.mods, first.parts))
        self.assertEqual(subprocess.run(['unzip', '-tqq', name('two')]).returncode if shutil.which('unzip') else 0, 0)
        two = heard('two')
        self.assertRegex(two, new)
        self.assertEqual(heard('two'), two)  # the same until it is saved
        self.assertRegex(heard('three'), new)
        self.assertNotEqual(heard('three'), two)
        # Another copy under a name used before, after the first was saved and renamed.
        self.assertEqual(duplicate('song', 'four', TIME='5'), '1')
        four = heard('four', SAVE='1')
        (folder / 'four.openxy').rename(name('tune'))
        self.assertEqual(duplicate('song', 'four', TIME='6'), '1')
        self.assertRegex(heard('four'), new)
        self.assertNotEqual(heard('four'), four)
        # A card that fails at any call leaves no copy that can't be opened.
        for call in range(1, 200):
            said = duplicate('song', 'five', FAIL=str(call)).split()[0]
            if (folder / 'five.openxy').exists():
                opened(folder / 'five.openxy')
                (folder / 'five.openxy').unlink()
            if said == '1' and call > 1:
                break
        self.assertGreater(call, 5)
        self.assertLess(call, 199)
        # Copied on a computer.
        copy('song', 'five')
        self.assertRegex(heard('five'), new)
        # Another program's shorter number stays, wherever it is: 8 digits would run into what follows.
        control = part('song')
        for stamp in ('ab', 'abc', '1234567'):
            for order in (sorted(control), [*sorted(set(control) - {'home-stamp'}), 'home-stamp']):
                project = opened(song)
                text = json.dumps({key: control[key] for key in order}, indent=2).replace(control['home-stamp'], stamp)
                project.parts['open-xy.control'] = text
                stored(folder / 'short.openxy', project)
                self.assertEqual(duplicate('short', 'six'), '1')
                self.assertEqual((folder / 'six.openxy').read_bytes(), (folder / 'short.openxy').read_bytes())
        # Opened from stock's working copy, or as a backup of its own, it is what the settings say is open.
        self.assertEqual(run('1', 'heard', path=name('song'), OPEN='/fat32/projects/workspace.openxy').strip(), none)
        (folder / 'backups').mkdir()
        copy('song', 'backups/song')
        self.assertEqual(heard('backups/song', open='song'), none)
        # Saved, it is itself.
        self.assertEqual(heard('two', SAVE='1'), two)
        self.assertEqual(home('two'), name('two'))
        self.assertEqual(heard('two'), none)
        self.assertEqual(heard('song'), none)

        # A machine that is off hears it when it is on, however often the copy is saved before that.
        self.assertEqual(heard('three', OFF='1', SAVE='1'), '00000000/0')
        held = part('three')['copies']
        self.assertEqual(list(held), ['morph'])
        heard('three', OFF='1', SAVE='1')
        self.assertEqual(part('three')['copies'], held)
        self.assertEqual(heard('three', OFF='1', LATE='1'), held['morph'] + '/5')
        self.assertEqual(heard('three', SAVE='1'), held['morph'] + '/5')
        # Whichever of its number and its bytes the file has first.
        project = opened(folder / 'three.openxy')
        control = project.parts['open-xy.control']
        for order in (('copies', 'machines'), ('machines', 'copies')):
            project.parts['open-xy.control'] = {**{key: value for key, value in control.items() if key not in order},
                                                **{key: {**control, 'copies': held}[key] for key in order}}
            stored(folder / 'three.openxy', project)
            self.assertEqual(heard('three', OFF='1', SAVE='1'), '00000000/0')
            self.assertEqual((part('three')['copies'], part('three')['machines']), (held, control['machines']))
            stored(folder / 'three.openxy', project)
            self.assertEqual(heard('three', SAVE='1'), held['morph'] + '/5')
        self.assertNotIn('copies', part('three'))
        self.assertEqual(heard('three'), none)

        # Renamed or moved: the old one is gone, so it is no copy.
        song.rename(name('moved'))
        self.assertEqual(heard('moved', SAVE='1'), none)
        self.assertEqual(home('moved'), name('moved'))

        # The device's rename names it anew, so a new project under the old name changes nothing.
        self.assertEqual(run('1', 'rename', path=name('moved'), TO='a longer name for it').strip(), '00000000')
        self.assertEqual(home('a longer name for it'), name('a longer name for it'))
        run('1', path=name('moved'))
        self.assertEqual(heard('a longer name for it'), none)

        # Saved under another name while it is open: the machine hears it then, and the new one is itself.
        self.assertRegex(save_as('moved', 'later'), new)
        self.assertEqual(home('later'), name('later'))
        self.assertEqual(heard('later'), none)
        # A new project made while this one was open is no copy of it; neither is this one's backup.
        self.assertRegex(save_as('moved', 'new', CLEAR='1'), '^00000000/')
        self.assertEqual(heard('new'), none)
        self.assertRegex(save_as('moved', 'backups/moved'), '^00000000/')
        self.assertEqual(home('backups/moved'), name('moved'))
        # A backup opened, then saved: as the project it is of, or under a name of its own as a copy.
        self.assertRegex(save_as('backups/moved', 'moved'), '^00000000/')
        self.assertRegex(save_as('backups/moved', 'from a backup'), new)
        # A machine that is off then hears it later.
        self.assertRegex(save_as('moved', 'off', OFF='1'), '^00000000/')
        self.assertRegex(heard('off'), new)

        # An .xy with its companion saved as one file, both there: the same project.
        old = folder / 'early.xy'
        project = opened(folder / 'moved.openxy')
        project.parts['open-xy.control']['home'] = base64.b64encode(name('early', '.xy').encode()).decode()
        as_pair(old, project)
        self.assertRegex(run('1', 'as', path=old, OPEN=old.as_posix(), TO=name('early')).strip(), '^00000000/')
        self.assertEqual(heard('early'), none)
        # One of them duplicated twice under one name.
        numbers = []
        for time in ('5', '6'):
            self.assertEqual(duplicate('early', 'early 2', '.xy', TIME=time), '1')
            numbers.append(run('1', 'heard', path=folder / 'early 2.xy', OPEN=name('early 2', '.xy')).strip())
            self.assertRegex(numbers[-1], new)
        self.assertNotEqual(*numbers)
        # And copied on a computer, companion and all.
        for ending in ('.xy', '.oxy'):
            shutil.copyfile(old.with_suffix(ending), folder / ('early 1' + ending))
        self.assertRegex(run('1', 'heard', path=folder / 'early 1.xy', OPEN=name('early 1', '.xy')).strip(), new)
        # A copy that a machine had not heard of when it was saved as two files.
        project.parts['open-xy.control'].update(home=base64.b64encode(old.as_posix().encode()).decode(), copies={'morph': '00000abc'})
        as_pair(old, project)
        self.assertEqual(run('1', 'as', path=old, OPEN=old.as_posix(), TO=name('early'), OFF='1').strip(), '00000000/0')
        self.assertEqual(part('early')['copies'], {'morph': '00000abc'})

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
        song, run = self.song()
        run('1', HOLD='1')
        # Aux patterns sort as text.
        kept = {11: {0: [1, 2, 3, -4, 0x7fffffff, 6, 7, 8], 10: [9, 0, 0, 0, 0, 0, 0, -1]}}
        self.assertEqual(self.kept(song), self.control({'morph': self.MINE}, kept))
        # Loading gives back each pattern's role controls, after what the machine
        # kept; with no pattern held, nothing is restored.
        self.assertEqual(run('1', 'read'), 'aux 11 0 1 2 3 -4 2147483647 6 7 8\naux 11 10 9 0 0 0 0 0 0 -1\n73746174ff/5\n')
        without = self.control({'morph': self.MINE})
        run('1')
        self.assertEqual(run('1', 'read'), '73746174ff/5\n')
        self.assertEqual(self.kept(song), without)
        # A build without the aux service keeps no aux track.
        run('1', HOLD='1', NOAUX='1')
        self.assertEqual(self.kept(song), without)

    def test_a_project_can_use_an_engine_in_every_pattern(self):
        layout = {f'm{i:03d}': 34 + i for i in range(9 * 16)}
        source = (ROOT / 'tests/fixtures/project_companion.cpp').read_text(encoding='utf-8')
        rows = 'static const opxy::platform::CompanionMachine sdk_companion_machines_rows[] = {\n'
        start = source.index(rows)
        end = source.index('    {nullptr, nullptr, nullptr, false}', start)
        with tempfile.TemporaryDirectory(prefix='project-') as directory:
            many = Path(directory) / 'project_companion_many.cpp'
            many.write_text(source[:start] + rows + ''.join(f'    {{"{name}", number({number}), number(100), false}},\n'
                                                           for name, number in layout.items()) + source[end:], encoding='utf-8')
            song, run = self.song(many)
            run('1')
        self.assertEqual({mod['id']: mod['engine'] for mod in opened(song).mods if 'engine' in mod}, layout)

    def test_a_failed_save_leaves_nothing(self):
        song, run = self.song()
        run('0')
        self.assertFalse(list(song.parent.glob('song*')))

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

    def test_a_computer_sees_project_files(self):
        edits = [p for p in config()['patches'] if p['kind'] == 'text' and 'service' not in p and
                 bytes.fromhex(p['before']).startswith(b'^/projects/')]
        # The workspace; a song and its companion, in a folder or one in it; a history's files; and its folders.
        self.assertEqual(len(edits), 7)
        text = lambda edit, key: bytes.fromhex(edit[key]).split(b'\0')[0].decode()
        shown = lambda path, key: any(re.fullmatch(text(edit, key), path) for edit in edits)
        for edit in edits:  # each in the stock string's own place, with an end
            for key in ('before', 'after'):
                self.assertEqual(len(bytes.fromhex(edit[key])), edit['length'])
                self.assertIn(b'\0', bytes.fromhex(edit[key]))
        songs = ('/projects/workspace', '/projects/a b/song', "/projects/x+y/z!/so-ng [1] #2 (3) 'a' @")
        for name in songs:
            self.assertTrue(shown(name + '.xy', 'before'), name)
            for ending in ('.xy', '.oxy', '.openxy', '@players.oxy'):
                self.assertTrue(shown(name + ending, 'after'), name + ending)
        for folder in ('/projects/x/backups/song', '/projects/x/y/backups/song'):
            for ending in ('.xy', '.openxy'):
                self.assertEqual(shown(folder + ending, 'before'), ending == '.xy')
                self.assertTrue(shown(folder + ending, 'after'), folder + ending)
                self.assertEqual(shown(f'{folder}{ending}/0012{ending}', 'before'), ending == '.xy')
                self.assertTrue(shown(f'{folder}{ending}/0012{ending}', 'after'), folder + ending)
        for name in (*songs, '/projects/x/backups/song.openxy/0012', '/projects/x/backups/song.openxy/12'):
            for ending in ('.txt', '.xy.wav', '.openxy.tmp', '@players.txt', ''):
                self.assertFalse(shown(name + ending, 'after'), name + ending)
        for path in ('/projects/song.xy', '/projects/song.openxy', '/samples/workspace.xy'):
            self.assertFalse(shown(path, 'after'), path)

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

    def load(self, raw, data=PROJECT, tracks=TRACKS, result=1, project=PROJECT, loader=False):
        """The tracks after the firmware loads `project` beside companion bytes `raw`, with a `loader` or without."""
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            song = Path(directory) / 'song.xy'
            song.write_bytes(project)
            if raw is not None:
                (Path(directory) / 'song.oxy').write_bytes(raw)
            specs = [f"{t}:{','.join(map(str, n))}" for t, n in tracks.items()]
            run = subprocess.run([str(self.reader), str(song), str(result), *specs], capture_output=True, text=True,
                                 timeout=30, env={**os.environ, **({'LOADER': '32'} if loader else {})})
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

    def test_a_project_file_opens_with_the_same_machines(self):
        mods = [{'id': name, kind: numbers[kind]} for name, numbers in SAVED.items()
                for kind in ('engine', 'effect') if kind in numbers]
        with tempfile.TemporaryDirectory(prefix='project-file-') as directory:
            song = Path(directory) / 'song.openxy'
            song.write_bytes(project_file.write(PROJECT, mods))
            specs = [f"{t}:{','.join(map(str, n))}" for t, n in TRACKS.items()]
            run = subprocess.run([str(self.reader), str(song), '1', *specs], capture_output=True, text=True, timeout=30)
        self.assertEqual(run.returncode, 0, run.stderr)
        expected = reference(companion(PROJECT, SAVED), PROJECT, TRACKS)
        self.assertEqual(run.stdout.split(), [f"{t}:{','.join(map(str, n))}" for t, n in expected.items()])
        self.assertEqual(run.stderr.split(), ['companion=2', 'left-out'], 'timestretch is not in this firmware')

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

    def test_the_loader_numbers_what_is_missing(self):
        # Each missing ID and kind gets a number of its own (player_machines.hpp: 0x10020 on, as they are asked for),
        # wherever the project uses it; a machine that is here keeps its own, whatever the project's was.
        saved = {'gone': {'engine': 0x10007, 'page': 99}, 'karplus': {'engine': 0x10008, 'page': 84},
                 'lost': {'engine': 50, 'page': 98}, 'pingpong': {'engine': 39, 'page': 21},
                 'gonefx': {'effect': 0x10007, 'page': 21}}
        self.assertEqual(self.load(companion(PROJECT, saved), loader=True, tracks={
            0: [0x10007, 0x10008, 50, 0x10007], 5: [50, 39], 11: [0x10007], 14: [0x10007], 15: [0x10007, 40]}), {
                0: [0x10020, 41, 0x10021, 0x10020], 5: [0x10021, 0x10022], 11: [0x10020], 14: [0x10023], 15: [0x10023, 40]})

    def test_the_loader_says_what_an_unlisted_number_means(self):
        # Without a companion, with another project's, and beside one that doesn't list the number. Stock's stay. One from
        # 0x10000 up never opens as the mod that has that slot now.
        tracks = {0: [200, 0x10003, 18, 36], 14: [200, 0x10003]}
        expected = {0: [0x10020, PRISM, 18, 36], 14: [200, 0]}
        for raw, project in ((None, PROJECT), (companion(PROJECT, SAVED), PROJECT + b'!'), (companion(PROJECT, {}), PROJECT)):
            self.assertEqual(self.load(raw, tracks=tracks, project=project, loader=True), expected)
        self.assertEqual(self.load(None, tracks=tracks), {0: [200, PRISM, 18, 36], 14: [200, 0]})

    def test_two_machines_at_one_number_trust_neither(self):
        raw = companion(PROJECT, SAVED).replace(b'"engine": 35', b'"engine": 36')
        self.check(raw, {0: [PRISM, 35], 14: [40]}, tracks={0: [36, 35], 14: [40]})
        # Engines and effects alike, whether or not each machine is here.
        saved = {'karplus': {'engine': 36, 'page': 84}, 'twin': {'engine': 36, 'page': 85},
                 'pingpong': {'effect': 40, 'page': 21}, 'ringmod': {'effect': 40, 'page': 21}}
        self.check(companion(PROJECT, saved), {0: [PRISM], 14: [NO_EFFECT]}, tracks={0: [36], 14: [40]})

    def test_both_readers_use_one_machine_id_rule_and_limit(self):
        tracks = {0: [36, 50]}
        listed = lambda *names: [(name, '{"engine": 50, "page": 99}') for name in names]
        for names, expected in (((), {0: [36, 50]}),
                                (('int', 'prism', 'sdk_x', 'a', 'a-b.c', 'a' * 63), {0: [36, PRISM]}),
                                (('Karplus',), tracks), (('a' * 64,), tracks), (('_a',), tracks),
                                (('caf\\u00e9',), tracks), (('9lives',), tracks), (('',), tracks)):
            with self.subTest(names=names):
                self.check(raw_companion(listed(*names)), expected, tracks=tracks)
        many = [(f'm{i}', '{"engine": 99, "page": 99}') for i in range(MACHINE_LIMIT - 1)]
        karplus = ('karplus', '{"engine": 36, "page": 84}')
        self.check(raw_companion(many + [karplus]), {0: [41, 50]}, tracks=tracks)

    def test_numbers_beyond_the_records_are_never_mapped(self):
        tracks = {0: [36, 62]}
        machines = [('karplus', '{"engine": 36, "page": 84}'), ('macroosc', '{"engine": 256, "page": 61}'),
                    ('gone', '{"engine": 62, "page": 61}')]
        self.check(raw_companion(machines), {0: [41, PRISM]}, tracks=tracks)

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
        def outcome(raw, project=PROJECT, engine=41):
            with tempfile.TemporaryDirectory(prefix='companion-') as directory:
                song = Path(directory) / 'song.xy'
                song.write_bytes(project)
                if raw is not None:
                    (Path(directory) / 'song.oxy').write_bytes(raw)
                run = subprocess.run([str(self.reader), str(song), '1', f'0:{engine}'], capture_output=True, text=True,
                                     timeout=30)
            self.assertEqual(run.returncode, 0, run.stderr)
            return run.stderr.split()
        self.assertEqual(outcome(None), ['companion=0'])
        self.assertEqual(outcome(b'{'), ['companion=0'])
        self.assertEqual(outcome(companion(PROJECT, SAVED), project=PROJECT + b'!'), ['companion=0'])  # saved since by stock
        self.assertEqual(outcome(companion(PROJECT, SAVED, profile='opxy-9.9.9')), ['companion=1'])
        # It lists timestretch, which isn't here: no pattern has it, so nothing is lost.
        self.assertEqual(outcome(companion(PROJECT, SAVED)), ['companion=2'])
        self.assertEqual(outcome(companion(PROJECT, SAVED), engine=35), ['companion=2', 'left-out'])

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

    def load(self, raw, players, here=HERE_PLAYERS, project=PROJECT, machines=None, current=None):
        """Each track's pattern player types after the firmware with players `here` loads `project`,
        saved with types `players` by track, beside companion bytes `raw`;
        `machines` gives tracks' engine numbers, `current` their patterns in the current scene."""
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

    def check(self, raw, players, expected, here=HERE_PLAYERS, **kwargs):
        loaded = self.load(raw, players, here, **kwargs)
        self.assertEqual(loaded, expected)
        # tooling/projects.py agrees: the same translation of every saved type.
        try:
            document = parse(raw)
        except (ValueError, TypeError):
            document = None
        layout = player_layout(here, HERE)
        table = projects.player_translation(document, kwargs.get('project', PROJECT), layout) if document else {}
        self.assertEqual(loaded, {t: [table.get(n, n) for n in types] for t, types in players.items()}, 'tooling/projects.py agrees')

    def test_players_keep_their_machines_whatever_their_numbers(self):
        raw = companion(PROJECT, player_layout(SAVING_PLAYERS))
        saved = {t: [n] for t, n in enumerate(SAVING_PLAYERS.values())}
        self.check(raw, saved, {t: [n] for t, n in enumerate(HERE_PLAYERS.values())})
        # Without the companion, as stock reads them: types no player has here.
        self.assertEqual(self.load(None, saved), saved)

    def test_the_loader_numbers_players_that_are_missing(self):
        raw = companion(PROJECT, player_layout({'probeplayer': 7, 'probegone': 8, 'probelost': 9}))
        with mock.patch.dict(os.environ, LOADER='32'):
            self.assertEqual(self.load(raw, {0: [7, 8, 9, 3], 4: [8]}), {0: [6, 0x10020, 0x10021, 3], 4: [0x10020]})
            self.assertEqual(self.load(None, {0: [0x10001, 3]}), {0: [ARPEGGIO, 3]})  # no companion says whose
        self.check(raw, {0: [7, 8, 9, 3]}, {0: [6, ARPEGGIO, ARPEGGIO, 3]})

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
                        {'probeplayer': '6'}, []):
            with self.subTest(players=players):
                document['sections'][projects.PLAYER_TYPES]['players'] = players
                raw = json.dumps(document).encode()
                self.check(raw, {0: [31, 19]}, {0: [31, 19]})

    def before_the_section(self, players, *args, state='AQID', types=None, **kwargs):
        """load() with a companion as 0.0.8.9 wrote it, whose open-xy.players names `players` by track."""
        document = parse(companion(PROJECT, SAVED))
        document['sections'][projects.PLAYERS] = {'version': 1, 'tracks': {
            str(t): {'player': player, 'state': state} for t, player in players.items()}}
        if types:
            document['sections'][projects.PLAYER_TYPES] = types
        return self.load(projects.canonical_json(document), *args, **kwargs)

    def test_a_companion_from_before_the_section_names_its_players(self):
        # 6 and 7 are other players here. The type means the player in every pattern.
        self.assertEqual(self.before_the_section(
            {0: 'probesaved', 5: 'probeheld'}, {0: [8, 6], 2: [7], 5: [7], 6: [6]},
            {'probesaved': 7, 'probeheld': 9, 'probeplayer': 6}, current={0: 1}), {0: [8, 7], 2: [9], 5: [9], 6: [7]})
        # One that is missing here becomes Arpeggio.
        self.assertEqual(self.before_the_section({0: 'probegone'}, {0: [12]}), {0: [ARPEGGIO]})

    def test_a_companion_from_before_the_section_counts_only_where_certain(self):
        here = {'probesaved': 10, 'probeheld': 8, 'probeloop': 9}
        players = {0: 'probesaved', 1: 'probeheld', 2: 'probesaved', 3: 'probeloop'}
        saved = {0: [20], 1: [21], 2: [20], 3: [22], 6: [21]}
        self.assertEqual(self.before_the_section(players, saved, here), {0: [10], 1: [8], 2: [10], 3: [9], 6: [8]})
        # 21 for two players, and probeloop at both 22 and 21.
        self.assertEqual(self.before_the_section(players | {6: 'probeloop'}, saved, here),
                         {0: [10], 1: [21], 2: [10], 3: [22], 6: [21]})
        # A stock type, or a current pattern the track does not have.
        self.assertEqual(self.before_the_section(players, {0: [3, 31]}, here), {0: [3, 31]})
        self.assertEqual(self.before_the_section(players, {0: [31]}, here, current={0: 1}), {0: [31]})
        # Players without data, and a companion that has the section, in a version this reader doesn't know.
        self.assertEqual(self.before_the_section(players, saved, here, state=''), saved)
        self.assertEqual(self.before_the_section(players, saved, here, types={'version': 2}), saved)

    def test_every_save_lists_each_player(self):
        with tempfile.TemporaryDirectory(prefix='project-') as directory:
            song = Path(directory) / 'song.openxy'
            writer = host_writer(Path(directory), 'project_companion.cpp')
            for players in ({'probetones': 7, 'probeplayer': 31}, {}):
                run = subprocess.run([str(writer), str(song), '1'], timeout=30, env=players_env(players))
                self.assertEqual(run.returncode, 0)
                self.assertEqual({mod['id']: mod['player'] for mod in opened(song).mods if 'player' in mod}, players)

    def test_a_control_reads_the_open_projects_name(self):
        with tempfile.TemporaryDirectory(prefix='companion-') as directory:
            writer = host_writer(Path(directory), 'project_companion.cpp')
            for name in ('', 'dusk', 'exactly fifteen', 'sixteen letters.', 'a name longer than sixteen'):
                run = subprocess.run([str(writer), name, '1', 'name'], capture_output=True, text=True, timeout=30)
                self.assertEqual(run.returncode, 0, name)
                self.assertEqual(run.stdout.strip('\n'), f'{name}|{name[:12]}||0')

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

    @staticmethod
    def listed(song):
        return {mod['id']: mod['player'] for mod in opened(song).mods if 'player' in mod}

    def test_state_and_kept_copies_follow_their_players_and_saving_again_gives_the_same_bytes(self):
        song, again, last, same = (self.path(name + '.openxy') for name in ('song', 'again', 'last', 'same'))
        self.run_build(self.FIRST, 'save', str(song), patterns='0:6,8;5:8')
        # Only the players a pattern has, so never beta.
        self.assertEqual(self.listed(song), {name: self.FIRST[name] for name in ('alpha', 'gamma')})
        # Opened where the players have other numbers: each pattern keeps its player, each player its
        # bytes and the track's kept copies theirs; then saved there.
        lines = self.run_build(self.SECOND, 'load', str(song), str(again), patterns='0:6,8;5:8')
        self.assertEqual(lines, self.expected(9, 6))
        self.assertEqual(self.listed(again), {name: self.SECOND[name] for name in ('alpha', 'gamma')})
        # Back in the first build, from the second's numbers: the same, and the same bytes saved.
        self.assertEqual(self.run_build(self.FIRST, 'load', str(again), str(last), patterns='0:9,6;5:6'),
                         self.expected(6, 8))
        self.assertEqual(last.read_bytes(), song.read_bytes())
        # And saved again in the same build: the same bytes.
        self.run_build(self.SECOND, 'load', str(again), str(same), patterns='0:9,6;5:6')
        self.assertEqual(same.read_bytes(), again.read_bytes())

    def test_the_list_has_no_player_the_project_does_not_use(self):
        song = self.path('song.openxy')
        self.run_build(self.FIRST, 'save', str(song), patterns='0:1,2;9:7')  # stock players, and beta on an aux track
        self.assertEqual(self.listed(song), {'beta': 7})


class PlayerBytesAcrossBuilds(unittest.TestCase):
    """A project's player bytes, tracks' and kept copies', through a loader base where the players do not run, for
    every reason one may not, and back to a build that has them built in: the same bytes
    (tests/fixtures/waiting_players.cpp, with the loader's own stand-ins and rooms)."""

    # Five players as a built-in image numbers them. A loader base goes by their slots.
    BUILT = 'probeplayer:31:64,probetones:30:1024,probeheld:29:3728,probeloop:27:1024,probesaved:19:64'
    REASONS = ('running', 'nomodules', 'off', 'missing', 'refused', 'crash', 'nomemory', 'absent')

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
            lifecycle = (out / 'PlayerLifecycle.cpp').read_text(encoding='utf-8')
            word = '*reinterpret_cast<const u32*>(static_cast<const char*>(object) + 4)'
            assert lifecycle.count(word) == 1
            (out / 'PlayerLifecycle.cpp').write_text(lifecycle.replace(word, 'host_track(object)'), encoding='utf-8')
            (out / 'loader_players.inc').write_text(
                '\n'.join(map(loadable_source.piece, ('slot lookup', 'slot names', 'waiting player', 'player rooms'))), encoding='utf-8')
            (out / 'loader_answers.inc').write_text(loadable_source.piece('player room answers'), encoding='utf-8')
            # As many slots for missing players as two of these projects can name, whose tracks have 4 patterns.
            missing = ''.join(map(loadable_source.piece, ('missing slots', 'missing')))
            assert missing.count('2 * (16 * 8 + 8) + 1') == 1
            (out / 'loader_missing.inc').write_text(missing.replace('2 * (16 * 8 + 8) + 1', '2 * (4 * 8 + 8) + 1'), encoding='utf-8')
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
        before = self.run_build(self.built, self.BUILT, 'builtin', edit, 'save', 'song.openxy', 'print')
        self.assertEqual(self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.openxy', 'print'), before)
        return before

    def saved(self, name):
        return opened(Path(self.work) / (name + '.openxy'))

    def reopened(self):
        return self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.openxy', 'print')

    def trip(self, edit, reason, first, opening='open'):
        """The built-in image's edits, saved; opened and saved twice in the loader base; opened in the built-in image."""
        before = self.edited(edit)
        self.run_build(self.loader, self.BUILT, f'loader:{reason}:{first}', opening, 'song.openxy', 'save', 'song.openxy',
                       'save', 'song.openxy')
        # Saved there: its own numbers.
        players = {mod['id']: mod['player'] for mod in self.saved('song').mods if 'player' in mod}
        self.assertEqual({p.split(':')[0] for p in self.BUILT.split(',')}, set(players))
        self.assertEqual(sorted(players.values()), [0x10000 + first + i for i in range(5)])
        return before, self.reopened()

    def test_every_reason_a_player_may_not_run_keeps_its_bytes(self):
        for reason in self.REASONS:
            for first in (0, 9, 400):  # the players first, or after other mods
                with self.subTest(reason=reason, first=first):
                    before, after = self.trip('edit', reason, first)
                    self.assertIn('5:probeheld:3728:3003069944', before)
                    self.assertEqual(after, before)

    def test_a_player_only_a_track_has_keeps_its_bytes(self):
        self.edited()
        project = self.saved('song')
        del project.parts[projects.PLAYERS]['kept']
        stored(Path(self.work) / 'song.openxy', project)
        before = self.reopened()
        self.assertIn('5:probeheld:3728:3003069944', before)
        self.run_build(self.loader, self.BUILT, 'loader:absent:0', 'open', 'song.openxy', 'save', 'song.openxy')
        self.assertEqual(self.reopened(), before)

    def test_a_copy_of_every_player_on_every_track_comes_back(self):
        for reason in self.REASONS:
            with self.subTest(reason=reason):
                before, after = self.trip('edit-all', reason, 0)
                self.assertEqual(len([line for line in before if line.startswith('kept')]), 40)
                self.assertEqual(after, before)

    # Saved before the tracks' players are built. Publication keeps each track's entry for its player's next build
    # there. A save in between writes what is kept, not the empty player the track holds until then.
    def test_a_save_before_the_tracks_players_are_built_keeps_their_bytes(self):
        for reason in self.REASONS:
            with self.subTest(reason=reason):
                before, after = self.trip('edit', reason, 0, opening='open-lazy')
                self.assertIn('3:probeplayer:64:233663456', before)
                self.assertEqual(after, before)
        with self.subTest(build='builtin'):
            before = self.edited()
            self.run_build(self.built, self.BUILT, 'builtin', 'open-lazy', 'song.openxy', 'save', 'song.openxy', 'save',
                           'song.openxy')
            self.assertEqual(self.reopened(), before)

    def test_a_build_or_a_change_during_the_save_loses_nothing_else(self):
        for reason in ('running', 'nomodules'):
            with self.subTest(reason=reason, between='update'):
                before = self.edited()
                self.run_build(self.loader, self.BUILT, f'loader:{reason}:0', 'open-lazy', 'song.openxy', 'save',
                               'song.openxy', between='update')
                self.assertEqual(self.reopened(), before)
            # Another player picked on track 5 (its big entry, spilled without modules) between stock's copy of the
            # project and the write, in the menu or by the sequencer's pattern change: the track keeps what the old player
            # had, which has it again as the saved project opens. The block a spilled entry leaves is given back later on the
            # worker, never on the sequencer (the fixture's heap ends the run there).
            for between in ('pick:5:0', 'seqpick:5:0'):
                with self.subTest(reason=reason, between=between):
                    before = self.edited()
                    self.run_build(self.loader, self.BUILT, f'loader:{reason}:0', 'open-lazy', 'song.openxy', 'save',
                                   'song.openxy', between=between)
                    self.assertEqual(self.reopened(), before)

    @staticmethod
    def without_track_5(lines, player):
        """What a build prints when track 5 has `player`, with nothing kept."""
        return [line.replace('5:probeheld:3728:3003069944', f'5:{player}:0:0') for line in lines]

    # A track's entry its player has taken (a spilled one: kept as the entry's, the stand-in having no room), and the
    # sequencer's pattern change to another player: during the save, or before it.
    def test_the_sequencer_s_player_change_takes_and_gives_no_memory(self):
        before = self.edited()
        self.run_build(self.loader, self.BUILT, 'loader:nomodules:0', 'open', 'song.openxy', 'save', 'song.openxy',
                       between='seqpick:5:0')
        self.assertEqual(self.reopened(), before)
        before = self.edited()
        self.run_build(self.loader, self.BUILT, 'loader:nomodules:0', 'open', 'song.openxy', 'seqpick', '5', '0', 'save',
                       'song.openxy')
        # The player that left has them still, as the track's kept copy.
        after = self.without_track_5(before, 'probeplayer')
        self.assertEqual(sorted(self.reopened()), sorted([*after, 'kept5:probeheld:3728:3003069944']))
        # And the track has them again once the pattern with it is back.
        before = self.edited()
        self.run_build(self.loader, self.BUILT, 'loader:nomodules:0', 'open', 'song.openxy', 'seqpick', '5', '0',
                       'seqpick', '5', '2', 'save', 'song.openxy')
        self.assertEqual(self.reopened(), before)

    # Kept copies of players that aren't here, more than a track's slot and its staging room have a place for: each
    # is saved again as it came, twice over, with those of the players that are here.
    def test_a_track_keeps_any_number_of_players_copies(self):
        for reason in ('running', 'missing'):
            with self.subTest(reason=reason):
                self.edited()
                project = self.saved('song')
                copies = project.parts[projects.PLAYERS]['kept'].setdefault('0', {})
                for n in range(60):
                    copy = copies[f'elsewhere{n:02}'] = {}
                    if n % 3:
                        copy['state'] = base64.b64encode(player_bytes(n, 3000 if n == 1 else 100 + n)).decode()
                    if n % 3 != 1:
                        copy['words'] = base64.b64encode(player_bytes(n, 32)).decode()
                elsewhere = [{'id': f'elsewhere{n:02}', 'name': f'Elsewhere {n}', 'version': '1.0.0'} for n in range(60)]
                project.mods[:] = sorted([*project.mods, *elsewhere], key=lambda mod: mod['id'])
                stored(Path(self.work) / 'song.openxy', project)
                self.run_build(self.loader, self.BUILT, f'loader:{reason}:0', 'open', 'song.openxy', 'save', 'song.openxy',
                               'open', 'song.openxy', 'save', 'song.openxy')
                saved = self.saved('song')
                self.assertEqual(saved.parts[projects.PLAYERS]['kept'], project.parts[projects.PLAYERS]['kept'])
                # They take no slot and stay listed as they were.
                self.assertEqual([mod for mod in saved.mods if mod['id'].startswith('elsewhere')], elsewhere)


    def song(self, name, letter, kept=None):
        """A project with a player that isn't here in each pattern, and what its tracks keep of others."""
        ids = [f'{letter}-{n:02}' for n in range(32)]
        data = b''.join(struct.pack('<5I', 4, *(0x10000 + track * 4 + k for k in range(4))) for track in range(8))
        mods = [{'id': i, 'name': i.upper(), 'version': '1.0', 'player': 0x10000 + n} for n, i in enumerate(ids)]
        mods += [{'id': i, 'name': i.upper(), 'version': '1.0'} for i in sorted({i for copies in (kept or {}).values() for i in copies} - {*ids})]
        parts = {projects.PLAYERS: {'version': 1, 'kept': kept, 'tracks': {}}} if kept else {}
        data += bytes(i * 13 % 251 for i in range(1000))
        stored(Path(self.work) / f'{name}.openxy', project_file.Project(data, mods, parts, None))
        return ids

    @staticmethod
    def copies(letter, count=32):
        """Settings of a project's players, which say whose they are, on the tracks that had them."""
        kept = {}
        for n in range(count):
            i = f'{letter}-{n:02}'
            kept.setdefault(str(n // 4), {})[i] = {'state': base64.b64encode(i.encode() * 9).decode(),
                                                  'words': base64.b64encode(player_bytes(n, 32)).decode()}
        return kept

    def assert_holds(self, name, ids, kept):
        saved = self.saved(name)
        players = {mod['player']: mod['id'] for mod in saved.mods if 'player' in mod}
        numbers = struct.unpack('<40I', saved.data[:160])
        self.assertEqual([players.get(n) for at, n in enumerate(numbers) if at % 5], ids)
        self.assertEqual(saved.parts.get(projects.PLAYERS, {}).get('kept', {}), kept)

    # One project after another, each with as many players that aren't here as it can name, and tracks that keep settings
    # of the first one's: those need no slot, so each project has its own players, and the settings stay their players'.
    def test_projects_that_follow_each_other_keep_their_players_and_settings(self):
        for keeps in ('b', 'c'):
            with self.subTest(keeps=keeps):
                self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
                self.addCleanup(shutil.rmtree, self.work, True)
                kept = {letter: self.copies('a') if letter == keeps else {} for letter in 'abc'}
                ids = {letter: self.song(letter, letter, kept[letter]) for letter in 'abc'}
                self.run_build(self.loader, self.BUILT, 'loader:off:3', *(step for letter in 'abc' for step in
                                                                           ('open', f'{letter}.openxy', 'save', f'{letter}2.openxy')))
                for letter in 'abc':
                    self.assert_holds(letter + '2', ids[letter], kept[letter])

    # Players with nothing but their knobs, one by the menu and one by a pattern, its knobs all at 0: another player
    # chosen and back, before the save and after it.
    def test_the_knobs_of_a_player_the_menu_left_come_back(self):
        self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
        self.addCleanup(shutil.rmtree, self.work, True)
        for binary, build in ((self.built, 'builtin'), (self.loader, 'loader:running:0')):
            with self.subTest(build=build):
                out = self.run_build(binary, self.BUILT, build, 'pick', '1', '0', 'menu', '1', '1', 'menu', '2', '0', 'knobs',
                                     '2', '9', 'menu', '2', '1', 'save', 'song.openxy', 'menu', '1', '0', 'menu', '2', '0')
                back = ['menu1:probeplayer' + ':0' * 8, 'menu2:probeplayer' + ':9' * 8]
                self.assertEqual(out[-2:], back)
                out = self.run_build(binary, self.BUILT, build, 'open', 'song.openxy', 'menu', '1', '0', 'menu', '2', '0')
                self.assertEqual(out[-2:], back)

    # The settings a track keeps of a player that isn't here are the player's again on a pattern that has it, and the
    # track's once more on the next.
    def test_a_kept_player_that_is_not_here_comes_onto_its_track_and_leaves(self):
        self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
        self.addCleanup(shutil.rmtree, self.work, True)
        kept = {'0': {'d-01': self.copies('d')['0']['d-01']}, '1': {'d-05': {'words': self.copies('d')['1']['d-05']['words']}}}
        ids = self.song('d', 'd', kept)
        self.run_build(self.loader, self.BUILT, 'loader:off:0', 'open', 'd.openxy', 'scene', '1', 'save', 'on.openxy', 'scene', '0',
                       'save', 'off.openxy', 'open', 'on.openxy', 'save', 'again.openxy')
        self.assert_holds('off', ids, kept)
        on = self.saved('on').parts[projects.PLAYERS]
        self.assertEqual(on['tracks']['0'], {'player': 'd-01', 'state': kept['0']['d-01']['state']})

    # A project with a spilled kept copy (no room without modules), then one without kept copies: the first project's
    # block goes at that publication, and no copy of the second's is written with the first project's bytes.
    def test_the_last_project_s_spilled_copies_go_with_it(self):
        self.edited()
        first = self.saved('song').parts[projects.PLAYERS]['kept']['0']
        self.run_build(self.built, self.BUILT, 'builtin', 'save', 'empty.openxy')
        out = self.run_build(self.loader, self.BUILT, 'loader:nomodules:0', 'open', 'song.openxy', 'open', 'empty.openxy',
                             'heap', 'open', 'song.openxy', 'heap', 'open', 'empty.openxy', 'heap', 'pick', '0', '2',
                             'change', '0', '9', 'pick', '0', '0', 'save', 'other.openxy')
        # The records the blocks were in stay for the next project's.
        self.assertNotEqual(out[1], out[0])
        self.assertEqual(out[2], out[0])
        kept = self.saved('other').parts.get(projects.PLAYERS, {}).get('kept', {})

        self.assertNotEqual(kept.get('0', {}).get('probeheld', {}).get('state'), first['probeheld']['state'])

    def test_a_project_that_cant_be_opened_takes_nothing_from_the_open_one(self):
        before = self.edited()
        whole = (Path(self.work) / 'song.openxy').read_bytes()
        stored(Path(self.work) / 'stock.openxy', self.saved('song')._replace(data=b'\xff' * 4))
        for name, raw in (("stock's data", whole[:42] + b'?' + whole[43:]),
                          ("stock can't read it", (Path(self.work) / 'stock.openxy').read_bytes())):
            for opening in ('open', 'open-lazy'):
                with self.subTest(name, opening=opening):
                    (Path(self.work) / 'song.openxy').write_bytes(whole)
                    (Path(self.work) / 'damaged.openxy').write_bytes(raw)
                    self.run_build(self.loader, self.BUILT, 'loader:nomodules:0', opening, 'song.openxy', 'refuse',
                                   'damaged.openxy', 'save', 'song.openxy')
                    self.assertEqual(self.reopened(), before)

    # A big room's entry waiting for its track's build when the player's file leaves (its room given back, no copy
    # of it kept anywhere): its bytes go to a spilled block, which the next save writes.
    def test_a_room_given_back_keeps_the_entries_waiting_in_it(self):
        self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
        self.addCleanup(shutil.rmtree, self.work, True)
        before = self.run_build(self.built, self.BUILT, 'builtin', 'edit-tracks', 'save', 'song.openxy', 'print')
        self.assertIn('5:probeheld:3728:3003069944', before)
        self.run_build(self.loader, self.BUILT, 'loader:running:0', 'open-lazy', 'song.openxy', 'leave', '2', 'save',
                       'song.openxy')
        self.assertEqual(self.reopened(), before)
        # With no budget past what the start counts: the room's own bytes make way for the entry's.
        with self.subTest('a full budget'):
            self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.openxy', 'save', 'song.openxy')
            self.run_build(self.loader, self.BUILT, 'loader:running:0', 'open-lazy', 'song.openxy', 'leave', '2', 'save',
                           'song.openxy', tight='1')
            self.assertEqual(self.reopened(), before)
        # The sequencer builds the tracks' players while the worker takes that block: whole bytes still.
        with self.subTest('the players built meanwhile'):
            self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.openxy', 'save', 'song.openxy')
            self.run_build(self.loader, self.BUILT, 'loader:running:0', 'open-lazy', 'song.openxy', 'arm', 'leave', '2',
                           'save', 'song.openxy', taking='update')
            self.assertEqual(self.reopened(), before)

    # Settings the budget has no room for: the screen says so.
    def test_the_screen_says_when_a_players_settings_did_not_fit(self):
        self.edited()
        for tight in (None, '1'):
            out = self.run_build(self.loader, self.BUILT, 'loader:nomodules:0', 'open', 'song.openxy', tight=tight)
            self.assertEqual('popup:players not kept:0' in out, tight is not None, out)

    # A spilled entry whose player has its room again: the save gives the block back, and the sequencer's pattern change
    # lets the same entry go while it does. The block goes back once (the fixture's heap ends the run otherwise).
    def test_a_block_given_back_as_the_sequencer_lets_its_entry_go_goes_once(self):
        self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
        self.addCleanup(shutil.rmtree, self.work, True)
        self.run_build(self.built, self.BUILT, 'builtin', 'edit-tracks', 'save', 'song.openxy')
        out = self.run_build(self.loader, self.BUILT, 'loader:nomemory:0', 'open', 'song.openxy', 'place', '2', 'change', '5', '9', 'heap',
                             'arm', 'save', 'song.openxy', 'save', 'song.openxy', 'heap', giving='5:0')
        self.assertEqual(int(out[1].split(':')[1]), int(out[0].split(':')[1]) - 1)

    # Saved on a scene that isn't the one the project opens with, whose patterns name other players: each player that was
    # on a track keeps its bytes through opens and saves on the first scene, and has them on the scene it was saved on.
    def test_a_project_saved_on_another_scene_keeps_its_players_bytes(self):
        builds = [(self.built, 'builtin'), *((self.loader, f'loader:{reason}:0') for reason in self.REASONS)]
        for binary, build in builds:
            for opening in ('open', 'open-lazy'):
                with self.subTest(build=build, opening=opening):
                    self.work = tempfile.mkdtemp(prefix='player-bytes-song-')
                    self.addCleanup(shutil.rmtree, self.work, True)
                    before = self.run_build(self.built, self.BUILT, 'builtin', 'edit-tracks', 'on-scene-1', 'save',
                                            'song.openxy', 'print')
                    self.assertIn('5:probeheld:3728:3003069944', before)
                    for _ in range(2):
                        self.run_build(binary, self.BUILT, build, opening, 'song.openxy', 'save', 'song.openxy')
                    after = self.run_build(self.built, self.BUILT, 'builtin', 'open', 'song.openxy', 'scene', '1', 'print')
                    self.assertEqual([line for line in after if not line.startswith('kept')], before)

    # A file that gives a track's own player a kept copy too, which no save does: the track's bytes count.
    def test_a_track_s_own_bytes_win_over_a_kept_copy_of_its_player(self):
        for reason in ('running', 'nomodules'):
            with self.subTest(reason=reason):
                before = self.edited()
                project = self.saved('song')
                kept = project.parts[projects.PLAYERS]['kept']
                kept['5'] = {'probeheld': {'state': kept['0']['probeheld']['state']}}
                stored(Path(self.work) / 'song.openxy', project)
                self.run_build(self.loader, self.BUILT, f'loader:{reason}:0', 'open', 'song.openxy', 'save', 'song.openxy')
                self.assertEqual(self.reopened(), before)

    def test_what_the_user_does_while_an_entry_waits_wins(self):
        with self.subTest('another player picked'):
            before = self.edited()
            self.run_build(self.loader, self.BUILT, 'loader:running:0', 'open-lazy', 'song.openxy', 'pick', '4', '0',
                           'save', 'song.openxy')
            old = '4:probetones:1024:3827728896'  # the track's kept copy from here on
            self.assertEqual(self.reopened(), [new for line in before for new in
                                               (['4:probeplayer:0:0', 'kept' + old] if line == old else [line])])
        with self.subTest('the player built, then edited'):
            before = self.edited()
            self.run_build(self.loader, self.BUILT, 'loader:running:0', 'open-lazy', 'song.openxy', 'update', 'change',
                           '3', '55', 'save', 'song.openxy')
            after = self.reopened()
            self.assertNotIn('3:probeplayer:64:233663456', after)
            self.assertEqual([line for line in after if not line.startswith('3:')],
                             [line for line in before if not line.startswith('3:')])
        with self.subTest('another project opened'):
            self.edited()
            self.run_build(self.built, self.BUILT, 'builtin', 'save', 'empty.openxy')
            self.run_build(self.built, self.BUILT, 'builtin', 'open-lazy', 'song.openxy', 'open', 'empty.openxy', 'save',
                           'other.openxy')
            self.assertNotIn(projects.PLAYERS, self.saved('other').parts)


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
