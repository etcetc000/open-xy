"""Projects on a card: names, history, failed saves, a power cut anywhere, and files that can't be opened
(tests/fixtures/project_card.cpp, the firmware's real units)."""
import json
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

from project_fixture import LEFT_OUT, as_pair, opened, stored
from test_projects import host_writer
from tooling import project_file
from tooling.pipeline import config

SONG = '/fat32/projects/a/song.openxy'
OLD = '/fat32/projects/a/song.xy'
WORKSPACE = '/fat32/projects/workspace.openxy'
STOCK_WORKSPACE = '/fat32/projects/workspace.xy'  # what a start asks for
HISTORY = '/fat32/projects/a/backups/song.openxy/'
NOT_SAVED = 'popup:not saved:0'
CANT_OPEN = 'popup:can\'t open project:0'
TOO_NEW = 'popup:needs newer Open-XY:0'
POWER_CUT = 9


class Card(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from test_sample_services import HOST_CXX
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        folder = tempfile.TemporaryDirectory(prefix='project-card-')
        cls.addClassCleanup(folder.cleanup)
        cls.binary = host_writer(Path(folder.name), 'project_card.cpp')

    def setUp(self):
        self.insert_card()

    def insert_card(self):
        card = tempfile.TemporaryDirectory(prefix='card-')
        self.addCleanup(card.cleanup)
        self.card = Path(card.name)
        for name in ('projects/a', 'projects/user', 'autosave'):
            (self.card / 'fat32' / name).mkdir(parents=True)

    def path(self, name):
        return self.card / name[1:]

    def files(self):
        return {'/' + path.relative_to(self.card).as_posix(): path.read_bytes()
                for path in self.card.rglob('*') if path.is_file()}

    def run_card(self, *steps, code=0, **env):
        """What the steps print; the project left open, and the calls that changed the card, are in self.open and self.calls."""
        result = subprocess.run([str(self.binary), str(self.card), *map(str, steps)], capture_output=True, text=True, timeout=30,
                                env={**os.environ, **{key: str(value) for key, value in env.items()}})
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        if code:
            return []
        *lines, last, calls = result.stdout.splitlines()
        self.open, self.calls = last.removeprefix('open:'), int(calls.removeprefix('calls:'))
        return lines

    def saved_song(self, text='old'):
        self.run_card('save', SONG, text)
        return self.path(SONG).read_bytes()


class Saving(Card):
    def test_a_save_replaces_the_song_and_keeps_the_version_before(self):
        before = self.saved_song()
        self.assertEqual(self.run_card('save-open', 'new', OPEN=SONG), ['popup:saved'])
        self.assertEqual(self.run_card('load', SONG), ['new number 41'])
        self.assertEqual(set(self.files()), {SONG, HISTORY + '0000.openxy'})
        self.assertEqual(self.files()[HISTORY + '0000.openxy'], before)

    def test_a_failed_save_changes_nothing_and_says_so(self):
        self.saved_song()
        before = self.files()
        self.run_card('save-open', 'new', OPEN=SONG)
        calls = self.calls
        self.assertGreater(calls, 20)
        for full in ('', '1'):
            for at in range(1, calls + 1):
                with self.subTest(full=full, call=at):
                    self.insert_card()
                    self.path(SONG).write_bytes(before[SONG])
                    said = self.run_card('save-open', 'new', OPEN=SONG, FAIL=at, FULL=full)
                    files = self.files()
                    partial = files.pop(SONG + '.tmp', None)
                    if said == ['popup:saved']:
                        self.assertEqual(self.run_card('load', SONG), ['new number 41'])
                        self.assertIn(HISTORY + '0000.openxy', files)
                    else:
                        self.assertEqual(said, [NOT_SAVED])
                        if not full:  # the failed call may have been the one that tidies up; a full card can still delete
                            self.assertIsNone(partial)
                            self.assertEqual(files, before)
                        self.assertEqual(files[SONG], before[SONG])

    def test_the_power_can_go_at_any_moment_of_a_save(self):
        self.saved_song()
        self.run_card('save', WORKSPACE, 'workspace')
        before = self.files()
        for path, start in ((SONG, SONG), (WORKSPACE, STOCK_WORKSPACE)):
            old = 'old' if path == SONG else 'workspace'
            step = ('save-open', 'new') if path == SONG else ('save', STOCK_WORKSPACE, 'new')
            self.run_card(*step, OPEN=SONG)
            calls, seen = self.calls, set()
            for halfway in ('', '1'):
                for at in range(1, calls + 1):
                    with self.subTest(path=path, halfway=halfway, call=at):
                        self.insert_card()
                        for name, data in before.items():
                            self.path(name).write_bytes(data)
                        self.run_card(*step, code=POWER_CUT, OPEN=SONG, CUT=at, HALFWAY=halfway)
                        # The next start loads the workspace, and then somebody opens the song.
                        first = self.run_card('load', STOCK_WORKSPACE, OPEN=SONG)
                        self.assertIn(first, [['workspace number 41'], ['new number 41']])
                        now = self.run_card('load', start)
                        self.assertIn(now, [[f'{old} number 41'], ['new number 41']])
                        seen.add(now[0].split()[0])
            self.assertEqual(seen, {old, 'new'})

    def test_a_song_from_before_gets_a_file_of_its_own(self):
        project = project_file.read(self.saved_song())
        self.path(SONG).unlink()
        as_pair(self.path(OLD), project)
        before = self.files()
        self.assertEqual(self.run_card('load', OLD, 'save-open', 'new', OPEN=OLD), ['old number 41', 'popup:saved'])
        self.assertEqual(self.open, SONG)
        files = self.files()
        files.pop(SONG)
        self.assertEqual(files, before)
        # The name is taken: another one, and nothing is replaced.
        song = self.path(SONG).read_bytes()
        self.assertEqual(self.run_card('save-open', 'other', OPEN=OLD), ['popup:saved'])
        self.assertEqual(self.open, '/fat32/projects/a/song 1.openxy')
        self.assertEqual(self.path(SONG).read_bytes(), song)

    def test_one_notice_for_a_series_of_automatic_saves_that_fail(self):
        for path in (WORKSPACE, '/fat32/autosave/autosave 1.openxy'):
            said = self.run_card('save', path, 'a', 'save', path, 'a', FAIL=1, FULL=1)
            self.assertEqual(said, ['failed', NOT_SAVED, 'failed'])
        self.assertEqual(self.run_card('save', SONG, 'a', 'save', SONG, 'a', FAIL=1, FULL=1), ['failed', NOT_SAVED] * 2)

    def test_a_write_that_got_lost_unnoticed_doesnt_cost_the_song(self):
        self.saved_song()
        before = self.files()
        self.run_card('save-open', 'new', OPEN=SONG)
        said = set()
        for at in range(1, self.calls + 1):
            with self.subTest(call=at):
                self.insert_card()
                self.path(SONG).write_bytes(before[SONG])
                notice, = self.run_card('save-open', 'new', OPEN=SONG, LOSE=at)
                said.add(notice)
                if notice == NOT_SAVED:
                    self.assertEqual(self.files(), before)
                else:
                    self.assertEqual(self.run_card('load', SONG), ['new number 41'])
        self.assertEqual(said, {NOT_SAVED, 'popup:saved'})

    def test_a_replacement_that_stops_halfway_is_finished_by_the_next_start(self):
        """The card's rename doesn't replace: the old file goes first."""
        self.saved_song()
        self.run_card('save', SONG, 'new')
        halfway = 0
        for at in range(1, self.calls + 1):
            with self.subTest(call=at):
                self.insert_card()
                self.saved_song()
                self.assertEqual(self.run_card('save', SONG, 'new', FAIL=at, HALFWAY=1), ['failed', NOT_SAVED])
                if self.path(SONG).exists():
                    self.assertEqual(set(self.files()), {SONG})
                    continue
                halfway += 1
                self.assertEqual(set(self.files()), {SONG + '.tmp'})
                self.run_card('load', STOCK_WORKSPACE, OPEN=SONG)
                self.assertEqual(self.run_card('load', SONG), ['new number 41'])
        self.assertEqual(halfway, 1)

    def test_a_save_after_a_rename_that_was_cut_off_keeps_the_song(self):
        """Such a rename leaves the song's data under both names: writing or deleting one is the end of the other."""
        song = self.saved_song()
        def linked(ending, **env):
            self.insert_card()
            self.path(SONG).write_bytes(song)
            os.link(self.path(SONG), self.path(SONG + ending))
            return self.run_card('save-open', 'new', OPEN=SONG, **env)
        for ending in ('.tmp', '.tmp.tmp'):
            self.assertEqual(linked(ending), ['popup:saved'])
            self.assertEqual(self.run_card('load', SONG), ['new number 41'])
            self.assertEqual(set(self.files()), {SONG, HISTORY + '0000.openxy'})
            linked(ending)
            calls = self.calls
            for setting, code in (('FAIL', 0), ('CUT', POWER_CUT)):
                seen = set()
                for at in range(1, calls + 1):
                    with self.subTest(ending=ending, setting=setting, call=at):
                        linked(ending, code=code, **{setting: at})
                        self.run_card('load', STOCK_WORKSPACE, OPEN=SONG)
                        now, = self.run_card('load', SONG)
                        self.assertIn(now, ['old number 41', 'new number 41'])
                        seen.add(now)
                self.assertEqual(len(seen), 2)

    def test_a_version_whose_path_has_no_room_is_not_made(self):
        song = self.saved_song()
        for length, said in ((200, 'copied'), (250, 'failed')):
            folder = '/fat32/projects/user/' + 'n' * (length - 21)
            self.path(folder).mkdir()
            self.assertEqual(self.run_card('remember', SONG, folder + '/0000.openxy'), [said])
            self.assertEqual(self.files().get(folder + '/0000.openxy'), song if said == 'copied' else None)

    def test_a_failed_save_to_a_new_name_leaves_nothing_broken(self):
        self.run_card('save', SONG, 'new')
        for at in range(1, self.calls + 1):
            with self.subTest(call=at):
                self.insert_card()
                self.assertEqual(self.run_card('save', SONG, 'new', FAIL=at), ['failed', NOT_SAVED])
                for name in self.files():  # only the name failed
                    self.assertEqual(name, SONG + '.tmp')
                    self.assertEqual(opened(self.path(name)).data[4:], b'new.')

    def test_only_a_whole_file_takes_the_place_of_a_song(self):
        whole = self.saved_song()
        self.path(SONG).unlink()
        self.path(SONG + '.tmp').write_bytes(whole[:-9])
        self.run_card('load', STOCK_WORKSPACE, OPEN=SONG)
        self.assertEqual(self.files(), {SONG + '.tmp': whole[:-9]})

    def test_the_newer_of_two_whole_files_takes_the_place_of_a_song(self):
        old, new = self.saved_song('old'), self.saved_song('new')
        self.path(SONG).unlink()
        self.path(SONG + '.tmp').write_bytes(old)
        self.path(SONG + '.tmp.tmp').write_bytes(new)
        self.run_card('load', STOCK_WORKSPACE, OPEN=SONG)
        self.assertEqual(self.run_card('load', SONG), ['new number 41'])

    def test_a_project_can_name_any_number_of_mods(self):
        self.assertEqual(self.run_card('full', 5000, 'save', SONG, 'new'), ['saved'])
        self.assertEqual(len(opened(self.path(SONG)).mods), 5001)
        self.assertEqual(self.run_card('load', SONG), ['new number 41'])
        # Many need stock's heap. Without room there, nothing is saved or opened without its mods.
        before = self.files()
        self.assertEqual(self.run_card('heap', 'full', 'full', 32, 'save', SONG, 'a'), ['failed', NOT_SAVED])
        self.assertEqual(self.run_card('heap', 'full', 'load', SONG), ['refused', CANT_OPEN])
        self.assertEqual(self.files(), before)
        self.assertEqual(self.run_card('heap', 'full', 'full', 31, 'save', SONG, 'a', 'load', SONG), ['saved', 'a number 41'])

    def test_a_mod_that_writes_its_data_writes_its_name_and_version(self):
        mod = lambda: opened(self.path(SONG)).mods
        self.run_card('mod', '1.2.0', 'save', SONG, 'a')
        stated = [{'engine': 41, 'id': 'karplus', 'name': 'Karplus', 'version': '1.2.0'}]
        self.assertEqual(mod(), stated)
        self.run_card('load', SONG, 'save', SONG, 'a')  # it isn't running here
        self.assertEqual(mod(), stated)
        self.run_card('load', SONG, 'mod', '1.3.0', 'save', SONG, 'a')
        self.assertEqual(mod(), [{**stated[0], 'version': '1.3.0'}])
        self.run_card('engine', 42, 'save', SONG, 'a')  # built in
        self.assertEqual(mod(), [{'engine': 42, 'id': 'strings', 'name': 'Strings', 'version': '2.0.0'}])

    def test_a_mod_that_ran_with_the_project_keeps_its_version_when_it_is_turned_off(self):
        self.run_card('mod', '1.2.0', 'save', SONG, 'a')
        self.run_card('load', SONG, 'mod', '1.3.0', 'mod', 'stops', 'save', SONG, 'a')
        self.assertEqual(opened(self.path(SONG)).mods[0]['version'], '1.3.0')

    def test_every_mod_with_data_in_a_part_is_listed(self):
        self.run_card('writes', 'test.eq', 'holds', 'own.eq', 'save', SONG, 'a')
        eq = {'id': 'test.eq', 'name': 'Test EQ', 'version': '1.1.0'}
        self.assertEqual(opened(self.path(SONG)).mods[1:], [{'id': 'own.eq'}, eq])
        self.run_card('writes', 'own.eq', 'save', SONG, 'a')  # a folder of one's own has no version
        self.assertEqual(opened(self.path(SONG)).mods[1:], [{'id': 'own.eq', 'name': 'Own EQ'}])

    def test_data_that_is_only_held_keeps_the_version_it_was_written_with(self):
        self.saved_song()
        whole = opened(self.path(SONG))
        old = {'id': 'test.eq', 'name': 'Old EQ', 'version': '1.0.0'}
        stored(self.path(SONG), whole._replace(mods=[*whole.mods, old]))
        self.run_card('load', SONG, 'holds', 'test.eq', 'save', SONG, 'a')
        self.assertEqual(opened(self.path(SONG)).mods[1:], [old])

    def test_long_names_and_versions_are_cut(self):
        self.run_card('engine', 43, 'save', SONG, 'a')  # built in
        cut = {'engine': 43, 'id': 'wordy', 'name': 'n' * 63, 'version': '1' * 64}
        self.assertEqual(opened(self.path(SONG)).mods, [cut])
        whole = opened(self.path(SONG))
        for name, version, kept in (('n' * 63 + '\u00e9', '1' * 65, cut), (7, None, {'engine': 41, 'id': 'karplus'})):
            with self.subTest(name):
                stored(self.path(SONG), whole._replace(data=b'\x29' + whole.data[1:],
                                                       mods=[{'engine': 41, 'id': 'karplus', 'name': name, 'version': version}]))
                self.assertEqual(self.run_card('load', SONG, 'save', SONG, 'a'), ['a number 41', 'saved'])
                self.assertEqual(opened(self.path(SONG)).mods, [{**kept, 'engine': 41, 'id': 'karplus'}])

    def test_a_save_that_failed_changes_no_version(self):
        self.run_card('mod', '1.2.0', 'save', SONG, 'a')
        said = self.run_card('load', SONG, 'mod', '1.3.0', 'save', SONG, 'a', 'mod', 'off', 'save', SONG, 'a', FAIL=1)
        self.assertEqual(said, ['a number 41', 'failed', NOT_SAVED, 'saved'])
        self.assertEqual(opened(self.path(SONG)).mods[0]['version'], '1.2.0')


class Opening(Card):
    def damaged(self):
        """Files that can't be opened, and what the user reads."""
        whole = self.saved_song()
        project = opened(self.path(SONG))
        manifest = project_file.document(project_file.contents(whole, project_file.directory(whole), 'openxy.json'), '')
        newer = project_file.pack([('project.xy', project.data), ('openxy.json', json.dumps({**manifest, 'schema_version': 2}).encode())])
        return {'empty': (b'', CANT_OPEN), 'cut short': (whole[:-9], CANT_OPEN), 'one byte': (whole[:42] + b'?' + whole[43:], CANT_OPEN),
                "stock's data": (project.data, CANT_OPEN), 'newer': (newer, TOO_NEW)}

    def test_a_file_that_cant_be_opened_is_left_alone(self):
        for name, (raw, notice) in self.damaged().items():
            with self.subTest(name):
                self.path(SONG).write_bytes(raw)
                self.assertEqual(self.run_card('load', SONG), ['refused', notice])
                self.assertEqual(self.files(), {SONG: raw})

    def test_nothing_of_it_stays_behind(self):
        """Neither its parts, which are read first, nor its numbers in the next project that is opened."""
        self.saved_song()
        whole = opened(self.path(SONG))
        other = '/fat32/projects/a/other.openxy'
        stored(self.path(other), whole._replace(data=b'\x24' + whole.data[1:], mods=[]))
        stored(self.path(SONG), whole._replace(data=b'\x24' + whole.data[1:], mods=[{'id': 'karplus', 'engine': 36}],
                                               parts={'open-xy.locks': {'pool': 'AAAA', 'version': 1}}))
        self.assertEqual(self.run_card('load', SONG, 'load', other, 'load', SONG),
                         ['old number 41', 'old number 36', 'old number 41'])
        raw = self.path(SONG).read_bytes()
        self.path(SONG).write_bytes(raw[:42] + b'?' + raw[43:])
        self.assertEqual(self.run_card('load', SONG), ['refused', CANT_OPEN])

    def test_a_duplicate_that_had_no_room_gets_one_notice(self):
        self.saved_song()
        two = '/fat32/projects/a/two.openxy'
        self.assertEqual(self.run_card('copy', SONG, two, FAIL=2), ['failed', NOT_SAVED])
        self.assertEqual(self.run_card('load', two), ['refused'])

    def test_such_a_workspace_is_copied_to_the_projects(self):
        cases = self.damaged()
        self.path(SONG).unlink()
        kept = {}
        for i, (name, (raw, notice)) in enumerate(cases.items()):
            with self.subTest(name):
                self.path(WORKSPACE).write_bytes(raw)
                kept['/fat32/projects/user/workspace' + (f' {i}' if i else '') + '.openxy'] = raw
                # Stock goes on with an empty project and saves that as the workspace.
                self.assertEqual(self.run_card('load', STOCK_WORKSPACE, 'save', STOCK_WORKSPACE, 'empty'), ['refused', notice, 'saved'])
                files = self.files()
                files.pop(WORKSPACE)
                self.assertEqual(files, kept)

    def test_so_does_one_with_something_that_isnt_for_this_firmware(self):
        """A start saves the workspace right after opening it, without what was left out."""
        self.run_card('save', STOCK_WORKSPACE, 'old')
        whole = opened(self.path(WORKSPACE))
        start = 'load', STOCK_WORKSPACE, 'save', STOCK_WORKSPACE, 'old'
        for i, changed in enumerate((whole._replace(parts={'open-xy.unknown': {'version': 1}}),
                                     whole._replace(mods=[{'id': 'gone', 'engine': 41}]))):
            with self.subTest(i):
                self.insert_card()
                stored(self.path(WORKSPACE), changed)
                before = self.path(WORKSPACE).read_bytes()
                self.assertEqual(self.run_card(*start)[1:], [LEFT_OUT, 'saved'])
                files = self.files()
                self.assertEqual(set(files), {WORKSPACE, '/fat32/projects/user/workspace.openxy'})
                self.assertEqual(files['/fat32/projects/user/workspace.openxy'], before)
                self.assertEqual(self.run_card(*start)[1:], ['saved'])
                self.path(WORKSPACE).write_bytes(before)
                self.assertEqual(self.run_card(*start, FAIL=1)[1:], [LEFT_OUT, 'failed', NOT_SAVED])
                self.assertEqual(self.path(WORKSPACE).read_bytes(), before)

    def test_it_stays_until_the_save_has_replaced_it(self):
        self.path(WORKSPACE).write_bytes(b'damaged')
        start = 'load', STOCK_WORKSPACE, 'save', STOCK_WORKSPACE, 'empty'
        self.run_card(*start)
        calls = self.calls
        for setting, code in (('FAIL', 0), ('CUT', POWER_CUT)):
            for at in range(1, calls + 1):
                with self.subTest(setting=setting, call=at):
                    self.insert_card()
                    self.path(WORKSPACE).write_bytes(b'damaged')
                    self.run_card(*start, code=code, **{setting: at})
                    files = self.files()
                    self.assertIn(b'damaged', files.values())
                    self.assertTrue(WORKSPACE in files or WORKSPACE + '.tmp' in files)

    def test_nothing_is_saved_over_one_that_cant_be_copied(self):
        self.path(WORKSPACE).write_bytes(b'damaged')
        said = self.run_card('load', STOCK_WORKSPACE, 'save', STOCK_WORKSPACE, 'empty', FAIL=1)
        self.assertEqual(said, ['refused', CANT_OPEN, 'failed', NOT_SAVED])
        self.assertEqual(self.files(), {WORKSPACE: b'damaged'})

    def test_a_start_opens_stocks_workspace_only_while_there_is_no_other(self):
        self.path(STOCK_WORKSPACE).write_bytes(b'\x29\0\0\0stock')
        self.assertEqual(self.run_card('load', STOCK_WORKSPACE, STOCK_OPEN=OLD), ['stock number 41'])
        self.assertEqual(self.open, OLD)
        self.run_card('save', STOCK_WORKSPACE, 'ours')
        self.assertEqual(self.path(STOCK_WORKSPACE).read_bytes(), b'\x29\0\0\0stock')
        self.assertEqual(self.run_card('load', STOCK_WORKSPACE, OPEN=SONG, STOCK_OPEN=OLD), ['ours number 41'])
        self.assertEqual(self.open, SONG)

    def test_the_open_project_has_a_name_after_every_start(self):
        """op1.json can be missing, new or from before `.openxy`, and the power can go in the first start after 0.9."""
        new = '/fat32/projects/user/unnamed'
        for ours in (False, True):
            with self.subTest(workspace=ours):
                self.insert_card()
                self.path(STOCK_WORKSPACE).write_bytes(b'\x29\0\0\0stock.')
                if ours:
                    self.run_card('save', STOCK_WORKSPACE, 'ours')
                self.run_card('load', STOCK_WORKSPACE, STOCK_OPEN=OLD)
                self.assertEqual(self.open, OLD)
                self.run_card('load', STOCK_WORKSPACE)
                self.assertEqual(self.open, new + '.openxy')
                self.path(new + '.xy').write_bytes(b'')
                self.path(new + ' 1.openxy').write_bytes(b'')
                said = self.run_card('load', STOCK_WORKSPACE, 'save-open', 'mine')
                self.assertEqual((self.open, said[1:]), (new + ' 2.openxy', ['popup:saved']))
                self.assertEqual(self.run_card('load', new + ' 2.openxy'), ['mine number 41'])

    def test_an_earlier_version_from_the_history_finds_the_songs_companion(self):
        """Stock moved the song into its history and saved over it: the companion is still the old version's."""
        project = project_file.read(self.saved_song())
        self.path(SONG).unlink()
        project.mods[0]['engine'] = 36
        as_pair(self.path(OLD), project._replace(data=b'\x24' + project.data[1:]))
        version = self.path('/fat32/projects/a/backups/song.xy/0003.xy')
        version.parent.mkdir(parents=True)
        self.path(OLD).rename(version)
        self.path(OLD).write_bytes(b'\x24\0\0\0stock.')
        self.assertEqual(self.run_card('load', '/fat32/projects/a/backups/song.xy/0003.xy'), ['old number 41'])
        self.assertEqual(self.run_card('load', OLD), ['stock number 36'])

    def test_what_isnt_for_this_firmware_is_left_out_with_a_notice(self):
        self.saved_song()
        whole = opened(self.path(SONG))
        for name, part in (('open-xy.unknown', {'version': 1}), ('open-xy.control', {'version': 2}), ('open-xy.locks', {}),
                           ('open-xy.master-filter', 'no JSON')):
            with self.subTest(name):
                stored(self.path(SONG), whole._replace(parts={name: part}))
                self.assertEqual(self.run_card('load', SONG), ['old number 41', LEFT_OUT])
        with self.subTest('a mod that is not here'):
            stored(self.path(SONG), whole._replace(mods=[{'id': 'gone', 'engine': 41}]))
            self.assertEqual(self.run_card('load', SONG), ['old number 18', LEFT_OUT])
        with self.subTest('an entry that is no part'):
            entries = [('project.xy', whole.data), ('openxy.json', b'{"mods": [], "schema": "open-xy.project", "schema_version": 1}'),
                       ('notes.txt', b'mine')]
            self.path(SONG).write_bytes(project_file.pack(entries))
            self.assertEqual(self.run_card('load', SONG), ['old number 41'])


class Names(Card):
    def test_new_names_have_the_new_ending(self):
        self.assertEqual(self.run_card('name', 'dusk', 'number', 'dusk', 'ending', '0012.xy', 'ending', '.xy'),
                         ['dusk.openxy', 'dusk 2.openxy', '0012.openxy', '.openxy'])

    def test_a_name_is_taken_whichever_ending_it_has(self):
        self.path(SONG).write_bytes(b'')
        self.path('/fat32/projects/a/older.xy').write_bytes(b'')
        ask = [step for name in ('song', 'older', 'free') for step in ('taken', f'/fat32/projects/a/{name}.openxy')]
        self.assertEqual(self.run_card(*ask), ['1', '1', '0'])
        self.assertEqual(self.run_card('next', 'older.xy', 'next', 'song.openxy', 'next', 'notes.txt'),
                         ['older.openxy', 'song.openxy', 'notes.txt'])
        long = 'a' * 125 + '.xy'  # its ending has no room to change
        self.assertEqual(self.run_card('next', long), [long])

    def test_the_list_has_both(self):
        endings = ('.openxy', '.xy', '.oxy', '.tmp', '')
        self.assertEqual(self.run_card(*(step for ending in endings for step in ('listed', ending))), ['1', '1', '0', '0', '0'])

    def test_file_transfer_shows_both_with_their_history(self):
        rules = {'files': [], 'folders': []}
        for edit in config()['patches']:
            rule = bytes.fromhex(edit['after']).rstrip(b'\0') if edit.get('kind') == 'text' else b''
            if rule.startswith(b'^/projects/'):
                rules['folders' if '(folders)' in edit['name'] else 'files'].append(rule.decode())
        self.assertEqual([len(rules['files']), len(rules['folders'])], [5, 2])
        for rule in rules['files'] + rules['folders']:
            # Stock's matcher takes neither groups nor counts: such a rule shows nothing.
            self.assertNotRegex(re.sub(r'\[.*?[^\\]\]', '', rule), r'[({]')

        def shown(kind, path):
            return any(re.fullmatch(rule, path) for rule in rules[kind])
        for ending in ('.openxy', '.xy'):
            for path in ('/projects/workspace', '/projects/user/a song (2)', '/projects/user/more/song',
                         '/projects/user/backups/song.openxy/0003', '/projects/user/more/backups/song.xy/0003'):
                self.assertTrue(shown('files', path + ending), path + ending)
            self.assertFalse(shown('files', '/projects/user/song' + ending + '.tmp'))
            for path in ('/projects/user/backups/song', '/projects/user/more/backups/song'):
                self.assertTrue(shown('folders', path + ending), path + ending)
        self.assertTrue(shown('files', '/projects/user/song.oxy'))

    def test_a_history_forgets_its_oldest_version_whichever_ending_it_has(self):
        for name in ('0000.xy', '0001.openxy', '0002.openxy'):
            self.path(HISTORY + name).parent.mkdir(parents=True, exist_ok=True)
            self.path(HISTORY + name).write_bytes(b'')
        self.run_card('history', HISTORY + '0000.openxy', 'history', HISTORY + '0001.openxy')
        self.assertEqual(set(self.files()), {HISTORY + '0002.openxy'})

    def test_a_copy_of_a_project_keeps_its_ending_and_all_its_files(self):
        song = self.saved_song()
        two = '/fat32/projects/a/two'
        self.assertEqual(self.run_card('copy', SONG, two + '.openxy'), ['copied'])
        self.assertEqual(self.files(), {SONG: song, two + '.openxy': song})
        self.insert_card()
        old = {ending: ending.encode() for ending in ('.xy', '.oxy', '@players.oxy')}
        for ending, data in old.items():
            self.path('/fat32/projects/a/song' + ending).write_bytes(data)
        before = self.files()
        self.assertEqual(self.run_card('copy', OLD, two + '.openxy'), ['copied'])
        self.assertEqual(self.files(), {**before, **{two + ending: data for ending, data in old.items()}})
        calls = self.calls
        # Stock opens the copy by the name it asked for.
        self.path(two + '.xy').write_bytes(b'\x29\0\0\0copy.')
        self.assertEqual(self.run_card('load', two + '.openxy', 'save-open', 'mine', OPEN=two + '.openxy'),
                         ['copy number 41', 'popup:saved'])
        self.assertEqual(self.open, two + '.openxy')
        self.assertEqual(self.run_card('load', two + '.openxy'), ['mine number 41'])
        self.path(two + '.openxy').unlink()
        # No room for all of it: no copy.
        for name in old:
            self.path(two + name).unlink()
        for at in range(1, calls + 1):
            with self.subTest(call=at):
                self.assertEqual(self.run_card('copy', OLD, two + '.openxy', FAIL=at), ['failed', NOT_SAVED])
                self.assertEqual(self.files(), before)


if __name__ == '__main__':
    unittest.main()
