"""The catalog: unique IDs, and fetching exactly the pinned commit."""
import contextlib
import copy
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest import mock

from tooling import catalog, cpu_measurement
from tooling.machines import FIXED_NUMBERS, ROOT
from machine_fixtures import FOLDER

PUBLISHED = dict(id='probe', kind='synth', maintainer='someone',
                 status='published', repository='https://github.com/someone/opxy-probe', tag='v1.0.0',
                 commit='0' * 40, path='.', keywords=['fm'])
# An entry from before keywords, as most catalog entries were.
UNLISTED = {k: v for k, v in PUBLISHED.items() if k != 'keywords'}


def document(*entries):
    return {'schema': 1, 'machines': list(entries)}


class EntryFiles(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.folder = self.root / 'catalog/machines'
        self.folder.mkdir(parents=True)
        self.snapshot = self.folder.parent / 'initial-order.json'
        self.snapshot.write_text('{"machines": ["probe"]}', encoding='utf-8')
        self.add_entry('probe')

    def add_entry(self, name):
        entry = dict(PUBLISHED, id=name)
        (self.folder / (name + '.json')).write_text(json.dumps(entry), encoding='utf-8')

    def git(self, *args):
        return catalog.git('-c', 'user.name=Test', '-c', 'user.email=test@example.org', '-c', 'commit.gpgsign=false',
                           *args, cwd=self.root).strip()

    def commit(self, msg):
        self.git('add', 'catalog')
        self.git('commit', '-q', '-m', msg)

    def test_independent_submissions_merge_and_compare_with_both_catalog_formats(self):
        self.git('init', '-q', '-b', 'base')
        legacy = self.folder.with_suffix('.json')
        legacy.write_text(json.dumps(document(PUBLISHED)), encoding='utf-8')
        self.git('add', 'catalog/machines.json')
        self.git('commit', '-q', '-m', 'legacy')
        legacy.unlink()
        self.commit('split')
        self.git('checkout', '-q', '-b', 'left')
        self.add_entry('beta')
        self.commit('beta')
        self.git('checkout', '-q', '-b', 'right', 'base')
        self.add_entry('alpha')
        self.commit('alpha')
        self.git('merge', '-q', '--no-edit', 'left')
        merged = catalog.load(self.folder)
        self.assertEqual([e['id'] for e in merged], ['probe', 'alpha', 'beta'])
        with mock.patch.object(catalog, 'ROOT', self.root):
            def previous(ref):
                return catalog.base_entries(ref, 'machines', self.folder)
            self.assertEqual(previous('base^'), [PUBLISHED])
            self.assertEqual(previous('base'), [PUBLISHED])
            self.assertCountEqual(previous('HEAD'), merged)
            self.assertCountEqual(previous('left'), [PUBLISHED, dict(PUBLISHED, id='beta')])

    def test_refuse_mismatched_names_and_unexpected_files(self):
        for name in ('other.json', 'probe.txt', 'Probe.json'):
            if name == 'Probe.json' and (self.folder / name).exists():
                continue  # A case-insensitive host cannot create both spellings.
            file = self.folder / name
            file.write_text(json.dumps(PUBLISHED), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'filename|JSON file'):
                catalog.load(self.folder)
            file.unlink()

    def test_ignore_only_regular_desktop_metadata(self):
        for name in ('.DS_Store', 'Thumbs.db'):
            file = self.folder / name
            file.write_bytes(b'not JSON')
            self.assertEqual(catalog.load(self.folder), [PUBLISHED])
            file.unlink()
            file.mkdir()
            with self.assertRaisesRegex(ValueError, 'regular catalog file'):
                catalog.load(self.folder)
            file.rmdir()

    def test_reject_windows_device_names_on_every_host(self):
        # Check the parser directly. Never open a device on Windows.
        for kind in ('extension', 'synth'):
            for name in ('con', 'aux', 'prn', 'nul', 'com1', 'lpt9'):
                entry = dict(id=name, kind=kind, maintainer='someone', status='reserved')
                with self.subTest(kind=kind, name=name), self.assertRaisesRegex(ValueError, 'Windows reserves'):
                    catalog._entry(name + '.json', json.dumps(entry))
        self.add_entry('aux_control')
        self.assertEqual(catalog.load(self.folder)[-1]['id'], 'aux_control')

    def test_no_silent_reordering_or_ignored_combined_file(self):
        legacy = self.folder.with_suffix('.json')
        legacy.write_text(json.dumps(document(PUBLISHED)), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'combined'):
            catalog.load(self.folder)
        legacy.unlink()
        for order in (['missing'], ['probe', 'probe'], 'probe'):
            self.snapshot.write_text(json.dumps({'machines': order}), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'order'):
                catalog.load(self.folder)

    def test_extensions_have_their_own_namespace(self):
        extensions = self.folder.parent / 'extensions'
        extensions.mkdir()
        self.snapshot.write_text('{"machines":["probe"],"extensions":[]}', encoding='utf-8')
        entry = dict(PUBLISHED, kind='extension')
        entry.pop('keywords')
        (extensions / 'probe.json').write_text(json.dumps(entry), encoding='utf-8')
        self.assertEqual(catalog.load_extensions(extensions), [entry])
        self.assertEqual(catalog.load(self.folder), [PUBLISHED])


class Validation(unittest.TestCase):
    def test_the_repository_catalog_is_valid(self):
        entries = catalog.load()
        self.assertTrue(all(e['status'] in catalog.STATUSES for e in entries))

    def test_entries_by_status(self):
        catalog.validate(document(PUBLISHED))
        reserved = {k: PUBLISHED[k] for k in catalog.COMMON} | {'status': 'reserved'}
        catalog.validate(document(reserved))
        catalog.validate(document(dict(PUBLISHED, status='retired')))
        catalog.validate(document(dict(PUBLISHED, status='draft')))
        for broken in (dict(reserved, tag='v1'), dict(reserved, status='retired', repository=PUBLISHED['repository']),
                       dict(reserved, status='retired', commit='xyz'), {k: v for k, v in PUBLISHED.items() if k != 'commit'},
                       dict(reserved, status='draft'), dict(PUBLISHED, status='beta'), dict(PUBLISHED, extra=1)):
            with self.subTest(entry=broken), self.assertRaises(ValueError):
                catalog.validate(document(broken))

    def test_fields_are_checked(self):
        for change in (dict(id='Bad'), dict(id='sdk_probe'), dict(kind='unknown'), dict(identity=dict(engine=36, page=85)),
                       dict(maintainer='not a user'), dict(repository='https://example.com/a/b'),
                       dict(repository='https://github.com/someone/..'),
                       dict(repository='git@github.com:a/b'), dict(commit='abc'), dict(tag='v 1'),
                       dict(path='../x'), dict(path='/x')):
            with self.subTest(change=change), self.assertRaises(ValueError):
                catalog.validate(document(dict(PUBLISHED, **change)))

    def test_keywords_are_words_from_the_list(self):
        reserved = {k: PUBLISHED[k] for k in catalog.COMMON} | {'status': 'reserved'}
        for entry in (dict(PUBLISHED, keywords=['fm', 'bell']), dict(reserved, keywords=['pad']),
                      dict(PUBLISHED, keywords=list(catalog.KEYWORDS[:catalog.MAX_KEYWORDS]))):
            catalog.validate(document(entry))
        for keywords in ([], ['fm', 'fm'], ['FM'], ['unknown'], 'fm', [1], [['fm']], [{}], [None], list(catalog.KEYWORDS[:catalog.MAX_KEYWORDS + 1])):
            with self.subTest(keywords=keywords), self.assertRaisesRegex(ValueError, 'keywords'):
                catalog.validate(document(dict(PUBLISHED, keywords=keywords)))
        extension = dict(PUBLISHED, id='probe_extension', kind='extension', keywords=['fm'])
        with self.assertRaisesRegex(ValueError, 'only machines'):
            catalog.validate({'schema': 1, 'extensions': [extension]}, 'extensions')

    def test_a_controller_preserves_cpu_and_kind_checks(self):
        controller = dict(PUBLISHED, kind='controller')
        catalog.validate(document(controller))
        with self.assertRaisesRegex(ValueError, 'cpu'):
            catalog.changes([], [controller])
        with self.assertRaisesRegex(ValueError, 'benchmark'):
            catalog.validate(document(dict(controller, cpu={'benchmark': 'unknown'})))
        with self.assertRaisesRegex(ValueError, 'keeps its kind'):
            catalog.changes([controller], [dict(controller, kind='player')])

    def test_player_catalog_has_no_audio_render_cpu_record(self):
        player = dict(PUBLISHED, kind='player')
        catalog.validate(document(player))
        catalog.changes([], [player])
        with self.assertRaisesRegex(ValueError, 'audio cpu'):
            catalog.validate(document(dict(player, cpu={})))

    def test_ids_are_held_once(self):
        other = dict(PUBLISHED, id='other')
        catalog.validate(document(PUBLISHED, other))
        for clash in (dict(other, id='probe'), dict(other, status='retired', id='probe')):
            with self.subTest(clash=clash), self.assertRaisesRegex(ValueError, 'already'):
                catalog.validate(document(PUBLISHED, clash))
        # Open-XY's own machines are catalog entries like any other, so their IDs are held there.
        entries = catalog.load()
        self.assertLessEqual(set(FIXED_NUMBERS), {e['id'] for e in entries})
        with self.assertRaisesRegex(ValueError, 'already'):
            catalog.validate(document(*entries, dict(PUBLISHED, id='fm2op')))


class Official(unittest.TestCase):
    def test_additive_is_a_published_community_synth(self):
        additive = next(e for e in catalog.load() if e['id'] == 'additive')
        self.assertEqual((additive['kind'], additive['status']), ('synth', 'published'))
        self.assertFalse(catalog.official(additive))

    def test_tx_kit_is_a_core_drum_machine(self):
        kit = next(e for e in catalog.load() if e['id'] == 'txkit')
        self.assertEqual(kit['kind'], 'drum')
        self.assertTrue(catalog.official(kit))

    def test_only_listed_ids_are_open_xys_own_whoever_hosts_them(self):
        karplus = next(e for e in catalog.load() if e['id'] == 'karplus')
        self.assertTrue(catalog.official(karplus))
        # The same account hosting a machine someone else wrote does not make it official.
        self.assertFalse(catalog.official(dict(karplus, id='helper')))
        self.assertFalse(catalog.official(PUBLISHED))


class BuilderPatterns(unittest.TestCase):
    def test_the_builder_checks_kits_with_the_catalogs_patterns(self):
        source = (ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        for key, pattern in (('repository', catalog.REPOSITORY), ('tag', catalog.TAG), ('commit', catalog.COMMIT),
                             ('maintainer', catalog.MAINTAINER)):
            found = re.search(key + r": /\^(.*?)\$/[,}]", source)
            self.assertIsNotNone(found, key)
            self.assertEqual(found.group(1).replace('\\/', '/'), pattern, key)
        keywords = re.search(r'export const MACHINE_KEYWORDS = \[(.*?)\];', source, re.S)
        self.assertIsNotNone(keywords)
        self.assertEqual(tuple(re.findall(r"'([a-z]+)'", keywords.group(1))), catalog.KEYWORDS)
        self.assertIn(f'const MAX_KEYWORDS = {catalog.MAX_KEYWORDS};', source)
        # The CPU-high label's threshold, in one constant on each side.
        self.assertIn(f'export const CPU_HIGH_PERCENT = {cpu_measurement.HIGH_PERCENT};', source)
        for guide in ('docs/catalog.md', 'docs/builder.md'):
            self.assertIn(f'above {cpu_measurement.HIGH_PERCENT}% of an audio block', ' '.join(
                (ROOT / guide).read_text(encoding='utf-8').split()), guide)
        # docs/catalog.md explains each word, in the same order.
        docs = (ROOT / 'docs/catalog.md').read_text(encoding='utf-8')
        table = re.search(r'^\| Keyword \| A machine that \|\n\| --- \| --- \|\n((?:\|.*\n)+)', docs, re.M)
        self.assertIsNotNone(table)
        self.assertEqual(tuple(re.findall(r'^\| `([a-z]+)` \|', table.group(1), re.M)), catalog.KEYWORDS)


class Changes(unittest.TestCase):
    def test_entries_keep_their_kind_and_only_move_forward(self):
        reserved = {k: PUBLISHED[k] for k in catalog.COMMON} | {'status': 'reserved'}
        from test_cpu_measurement import measurement
        measured = dict(PUBLISHED, cpu=measurement())
        catalog.changes([reserved], [measured])
        catalog.changes([PUBLISHED], [dict(measured, tag='v1.1.0', commit='1' * 40, cpu=measurement(commit='1'*40))])
        catalog.changes([PUBLISHED], [dict(PUBLISHED, status='retired')])
        catalog.changes([], [measured])
        # A draft is not built yet; a published machine may go back to draft.
        draft = dict(measured, status='draft')
        catalog.changes([PUBLISHED], [draft])
        catalog.changes([draft], [measured])
        catalog.changes([reserved], [draft])
        for after in ([], [dict(PUBLISHED, kind='effect')],
                      [dict(reserved)], [dict(PUBLISHED, id='other')],
                      [dict(PUBLISHED, repository='https://github.com/other/opxy-probe')],
                      [dict(PUBLISHED, maintainer='other')]):
            with self.subTest(after=after), self.assertRaises(ValueError):
                catalog.changes([PUBLISHED], after)
        with self.assertRaises(ValueError):
            catalog.changes([dict(PUBLISHED, status='retired')], [PUBLISHED])

    def test_changing_only_keywords_is_not_an_update(self):
        from test_cpu_measurement import measurement
        # An entry from before measurements were required, and one measured at an earlier commit.
        legacy = UNLISTED
        carried = dict(UNLISTED, commit='1' * 40, cpu=measurement())
        for entry in (legacy, carried):
            with self.subTest(entry=entry['commit']):
                catalog.changes([entry], [dict(entry, keywords=['fm'])])
                catalog.changes([dict(entry, keywords=['fm'])], [dict(entry, keywords=['pad', 'bass'])])
                # A release change alongside a keyword change still needs its measurement.
                with self.assertRaisesRegex(ValueError, 'cpu'):
                    catalog.changes([entry], [dict(entry, keywords=['fm'], tag='v2.0.0')])

    def test_new_and_updated_machines_list_a_keyword(self):
        from test_cpu_measurement import measurement
        measured = dict(UNLISTED, cpu=measurement())
        reserved = {k: PUBLISHED[k] for k in catalog.COMMON} | {'status': 'reserved'}
        # Entries from before keywords stay valid while unchanged, or as they retire.
        catalog.changes([UNLISTED], [UNLISTED])
        catalog.changes([UNLISTED], [dict(UNLISTED, status='retired')])
        catalog.changes([], [reserved])
        for before, after in (([], measured), ([reserved], measured), ([reserved], dict(measured, status='draft')),
                              ([UNLISTED], dict(measured, tag='v1.1.0')), ([PUBLISHED], UNLISTED),
                              ([], dict(UNLISTED, kind='player'))):
            with self.subTest(after=after), self.assertRaisesRegex(ValueError, 'at least one keyword'):
                catalog.changes(before, [after])
            catalog.changes(before, [dict(after, keywords=['pad'])])
        # Extensions are not listed by keyword.
        extension = dict(UNLISTED, id='probe_extension', kind='extension')
        catalog.changes([], [extension])


class Fetching(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        root = Path(self.temporary.name).resolve()
        # A machine repository: the probesynth fixture renamed to probe, committed and tagged.
        self.repository = root / 'opxy-probe'
        shutil.copytree(FOLDER / 'probesynth', self.repository)
        definition = json.loads((self.repository / 'definition.json').read_text(encoding='utf-8'))
        definition['id'] = 'probe'
        (self.repository / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
        record = json.loads((self.repository / 'machine.json').read_text(encoding='utf-8'))
        record['identity'] = dict(engine=5, page=85)
        (self.repository / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
        for command in (['init', '-q', '-b', 'main'], ['add', '-A'],
                        ['-c', 'user.name=t', '-c', 'user.email=t@t', 'commit', '-q', '-m', 'probe'],
                        ['tag', 'v1.0.0']):
            subprocess.run(['git', *command], cwd=self.repository, check=True, capture_output=True,
                           creationflags=catalog.NO_WINDOW)
        commit = catalog.git('rev-parse', 'HEAD', cwd=self.repository).strip()
        self.entry = dict(PUBLISHED, repository=self.repository.as_uri(), commit=commit)
        self.cache = root / 'cache'

    def test_fetch_takes_exactly_the_pinned_commit(self):
        self.assertEqual(catalog.tag_commit(self.entry['repository'], 'v1.0.0'), self.entry['commit'])
        m = catalog.fetch(self.entry, self.cache)
        self.assertEqual((m.id, m.identity), ('probe', dict(engine=5, page=85)))
        self.assertEqual(catalog.fetch(self.entry, self.cache).root, m.root)  # reused when unchanged
        (m.root / 'engine.cpp').write_text('// changed\n', encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'changed'):
            catalog.fetch(self.entry, self.cache)
        # An edit git status cannot see is still a change.
        catalog.git('checkout', '--', 'engine.cpp', cwd=m.root)
        catalog.git('update-index', '--assume-unchanged', 'engine.cpp', cwd=m.root)
        (m.root / 'engine.cpp').write_text('// hidden\n', encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'changed'):
            catalog.fetch(self.entry, self.cache)

    def test_prune_keeps_only_the_pinned_folders(self):
        m = catalog.fetch(self.entry, self.cache)
        earlier = self.cache / 'probe-0123456789ab'
        catalog.git('clone', '-q', str(self.repository), str(earlier))
        (self.cache / 'probe-fedcba987654.partial').mkdir()
        (self.cache / 'collection.json').write_text('{}', encoding='utf-8')
        self.assertEqual(catalog.prune(self.cache, [m.root]), ['probe-0123456789ab', 'probe-fedcba987654.partial'])
        self.assertEqual(sorted(p.name for p in self.cache.iterdir()),
                         sorted(['collection.json', m.root.relative_to(self.cache.resolve()).parts[0]]))
        self.assertEqual(catalog.fetch(self.entry, self.cache).root, m.root)

    def test_overlapping_fetches_never_replace_the_enclosing_checkout(self):
        self.cache.mkdir(parents=True, exist_ok=True)
        catalog.git('init', '-q', cwd=self.cache)
        network = catalog.over_network

        def overlap(*args, cwd):
            with mock.patch.object(catalog, 'over_network', network):
                winner = catalog.fetch(self.entry, self.cache)
            self.assertTrue((cwd / '.git').is_dir())
            self.assertNotEqual(cwd, winner.root)
            return network(*args, cwd=cwd)

        with mock.patch.object(catalog, 'over_network', overlap):
            machine = catalog.fetch(self.entry, self.cache)
        self.assertIsNone(catalog.head(self.cache))
        self.assertEqual(catalog.head(machine.root), self.entry['commit'])
        self.assertEqual(list(self.cache.glob('*.partial*')), [])

    def test_an_interrupted_fetch_is_started_again(self):
        broken = self.cache / f"probe-{self.entry['commit'][:12]}"
        broken.mkdir(parents=True)
        catalog.git('init', '--quiet', cwd=broken)
        self.assertEqual(catalog.fetch(self.entry, self.cache).root, broken)

    def test_fetch_refuses_a_machine_that_differs_from_its_entry(self):
        for change in (dict(kind='effect'), dict(kind='sample')):
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, 'differs'):
                catalog.fetch(dict(self.entry, **change), self.cache / str(len(change)))

    def test_pinned_means_fetched_and_unchanged(self):
        m = catalog.fetch(self.entry, self.cache)
        listing = Path(self.temporary.name) / 'machines.json'
        listed = dict(self.entry, repository=PUBLISHED['repository'])  # pinned() never contacts it
        listing.write_text(json.dumps(document(listed)), encoding='utf-8')
        self.assertTrue(catalog.pinned(m, catalog.load(listing)))
        listing.write_text(json.dumps(document(dict(listed, commit='1' * 40))), encoding='utf-8')
        self.assertFalse(catalog.pinned(m, catalog.load(listing)))

    def test_a_pinned_machine_is_dated_by_its_release_commit(self):
        # The committer's own day, not UTC's: the same for every build of that commit.
        (self.repository / 'engine.cpp').write_text('// v2\n', encoding='utf-8')
        subprocess.run(['git', '-c', 'user.name=t', '-c', 'user.email=t@t', 'commit', '-q', '-am', 'v2'],
                       cwd=self.repository, check=True, capture_output=True, creationflags=catalog.NO_WINDOW,
                       env=dict(os.environ, GIT_COMMITTER_DATE='2026-03-04T23:30:00-08:00'))
        commit = catalog.git('rev-parse', 'HEAD', cwd=self.repository).strip()
        m = catalog.fetch(dict(self.entry, commit=commit), self.cache)
        self.assertEqual(catalog.commit_date(m), '2026-03-04')


class KeptRepositories(Fetching):
    """--repositories: each repository kept between fetches; the network is read only for a commit it lacks."""
    def setUp(self):
        super().setUp()
        waiting = mock.patch.object(catalog, 'NETWORK_WAIT', 0)
        waiting.start()
        self.addCleanup(waiting.stop)

    def test_a_kept_commit_is_fetched_once_and_checked(self):
        kept = Path(self.temporary.name) / 'repositories'
        # A later release kept too, whose commit a wrong pin will name below.
        (self.repository / 'engine.cpp').write_text('// v2\n', encoding='utf-8')
        subprocess.run(['git', '-c', 'user.name=t', '-c', 'user.email=t@t', 'commit', '-q', '-am', 'v2'],
                       cwd=self.repository, check=True, capture_output=True, creationflags=catalog.NO_WINDOW)
        later = catalog.git('rev-parse', 'HEAD', cwd=self.repository).strip()
        catalog.fetch(dict(self.entry, commit=later), self.cache, kept)
        m = catalog.fetch(self.entry, self.cache, kept)
        self.assertEqual(catalog.head(m.root), self.entry['commit'])
        folder = catalog.repository_folder(kept, self.entry['repository'])
        self.assertTrue(catalog.kept(folder, self.entry['commit']))
        # Another cache (another checkout) takes the commit from the kept repository, with the original gone.
        moved = self.repository.with_name('moved')
        self.repository.rename(moved)
        other = catalog.fetch(self.entry, Path(self.temporary.name) / 'other', kept)
        self.assertEqual(catalog.head(other.root), self.entry['commit'])
        self.assertTrue(catalog.untouched(other.root))
        # Without it the fetch needs the network repository.
        with self.assertRaisesRegex(ValueError, 'git fetch'):
            catalog.fetch(self.entry, Path(self.temporary.name) / 'third')
        # A pin that names another commit is not taken as the commit: it is fetched again (here the address is gone).
        catalog.git('update-ref', f"refs/pinned/{self.entry['commit']}", later, cwd=folder)
        self.assertFalse(catalog.kept(folder, self.entry['commit']))
        with self.assertRaisesRegex(ValueError, 'git fetch'):
            catalog.fetch(self.entry, Path(self.temporary.name) / 'fourth', kept)

    def test_another_fetchs_lock_is_waited_out(self):
        kept = Path(self.temporary.name) / 'repositories'
        folder = catalog.kept_folder(kept, self.entry['repository'])
        calls = []
        real = catalog.git
        def git(*arguments, cwd=None, timeout=None):
            if 'fetch' in arguments:
                calls.append(arguments)
                if len(calls) < 3:
                    raise ValueError("git fetch failed: fatal: Unable to create 'x/shallow.lock': File exists.")
            return real(*arguments, cwd=cwd)
        with mock.patch.object(catalog, 'git', git), mock.patch.object(catalog, 'pause') as sleep:
            self.assertEqual(catalog.kept_commit(kept, self.entry['repository'], self.entry['commit']), folder)
        self.assertEqual(len(calls), 3)  # a lock is not also retried as a network failure
        self.assertEqual([c.args[0] for c in sleep.call_args_list], [0.5, 1.0])
        self.assertTrue(all(c[0] == f'--git-dir={folder}' for c in calls))
        # A commit another process brought in meanwhile is not fetched again.
        with mock.patch.object(catalog, 'git', mock.Mock(side_effect=AssertionError('no git fetch'))) as none:
            with mock.patch.object(catalog, 'kept', lambda folder, commit: True):
                catalog.kept_commit(kept, self.entry['repository'], self.entry['commit'])
        # A lock that never clears names itself.
        locked = mock.Mock(side_effect=ValueError("git fetch failed: Unable to create 'x/shallow.lock'"))
        with mock.patch.object(catalog, 'over_network', locked), mock.patch.object(catalog, 'pause'), \
                mock.patch.object(catalog, 'kept', lambda folder, commit: False):
            with self.assertRaisesRegex(ValueError, 'stayed locked'):
                catalog.kept_commit(kept, self.entry['repository'], '1' * 40)
        self.assertEqual(locked.call_count, catalog.LOCK_WAITS + 1)

    def test_a_kept_folder_that_is_no_repository_is_replaced_not_its_parent(self):
        kept = Path(self.temporary.name) / 'repositories'
        folder = catalog.repository_folder(kept, self.entry['repository'])
        folder.mkdir(parents=True)  # emptied: git run inside it would find an enclosing repository
        catalog.git('init', '-q', str(kept))  # the enclosing repository
        catalog.kept_commit(kept, self.entry['repository'], self.entry['commit'])
        self.assertTrue((folder / 'HEAD').is_file())
        self.assertEqual(catalog.git('for-each-ref', 'refs/pinned', cwd=kept).strip(), '')
        self.assertFalse((kept / '.git' / 'shallow').exists())

    def test_a_dropped_connection_is_tried_again(self):
        answers = [ValueError('git ls-remote failed: Empty reply from server'), 'abc\trefs/tags/v1\n']
        def git(*arguments, cwd=None, timeout=None):
            answer = answers.pop(0)
            if isinstance(answer, Exception):
                raise answer
            return answer
        with mock.patch.object(catalog, 'git', git):
            self.assertEqual(catalog.tag_commits('https://github.com/a/b', ['v1']), {'v1': 'abc'})
        failing = mock.Mock(side_effect=ValueError('git ls-remote failed: Empty reply from server'))
        with mock.patch.object(catalog, 'git', failing), self.assertRaisesRegex(ValueError, 'Empty reply'):
            catalog.tag_commits('https://github.com/a/b', ['v1'])
        self.assertEqual(failing.call_count, catalog.NETWORK_RETRIES + 1)

    def test_a_silent_host_times_out_and_the_fetch_has_a_deadline(self):
        # git that never answers and leaves a helper holding its output, as a stalled transport helper would.
        script = ('import subprocess, sys, time; '
                  'subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"]); time.sleep(120)')
        real = subprocess.Popen
        # Only git is replaced: stopping it (taskkill) goes through Popen too.
        silent = lambda argv, **options: real([sys.executable, '-c', script] if argv[0] == 'git' else argv, **options)
        started = time.monotonic()
        with mock.patch.object(catalog.subprocess, 'Popen', silent), mock.patch.object(catalog, 'NETWORK_TIMEOUT', 2), \
                mock.patch.object(catalog, 'pause') as slept, \
                self.assertRaisesRegex(catalog.Timeout, r'git ls-remote .*no answer within 2 s'):
            catalog.tag_commits('https://github.com/a/b', ['v1'])
        self.assertLess(time.monotonic() - started, 60)
        slept.assert_not_called()  # a timeout is not tried again
        self.assertIn('http.lowSpeedTime=30', catalog.GIT_SETTINGS)
        # Every git command, local ones too, fits in what is left of the deadline, and none starts after it.
        # The real process timeout is exercised above. Test the deadline arithmetic without
        # assuming a second Python interpreter starts within one second on a busy build host.
        with mock.patch.dict(os.environ, {'OPXY_CATALOG_FETCH_DEADLINE': '1'}), \
                mock.patch.object(catalog, 'time') as clock, mock.patch.object(catalog.subprocess, 'Popen') as launch:
            clock.monotonic.return_value = 10
            launch.return_value.returncode = 0
            with catalog.fetch_deadline():
                clock.monotonic.return_value = 10.25
                catalog.git('status')
                launch.return_value.wait.assert_called_once_with(timeout=0.75)
                clock.monotonic.return_value = 11.1
                with self.assertRaisesRegex(catalog.Timeout, 'ran past its 1 s deadline'):
                    catalog.git('status')
            self.assertIsNone(catalog.time_left())
            launch.assert_called_once()
        for value in ('0', 'soon'):
            with mock.patch.dict(os.environ, {'OPXY_CATALOG_FETCH_DEADLINE': value}), \
                    self.assertRaisesRegex(ValueError, 'OPXY_CATALOG_FETCH_DEADLINE'):
                catalog.deadline_seconds()

    def test_a_stale_lock_is_removed_and_a_live_one_kept(self):
        repositories = Path(self.temporary.name) / 'kept-stale'
        folder = catalog.kept_folder(repositories, self.entry['repository'])
        stale, live = folder / 'shallow.lock', folder / 'refs' / 'live.lock'
        stale.write_text('')
        live.write_text('')
        os.utime(stale, (time.time() - 3600,) * 2)
        catalog.remove_stale_locks(folder)
        self.assertFalse(stale.exists())
        self.assertTrue(live.exists())  # another fetch may hold it

    def test_addresses_get_their_own_folders(self):
        a = catalog.repository_folder('kept', 'https://github.com/a/opxy-x')
        self.assertEqual(a.parent, Path('kept'))
        self.assertTrue(a.name.startswith('github.com_a_opxy-x-') and a.name.endswith('.git'))
        self.assertNotEqual(a, catalog.repository_folder('kept', 'https://github.com/a/opxy-x.git'))


class FetchingAll(unittest.TestCase):
    """fetch_all: one tag listing per repository, repositories side by side, results and failures in entry order."""
    ENTRIES = [dict(PUBLISHED, id=name, repository=f'https://github.com/someone/{repo}', tag=tag, commit=commit)
               for name, repo, tag, commit in (('a', 'one', 'v1', 'a' * 40), ('b', 'two', 'v2', 'b' * 40),
                                               ('c', 'one', 'v1', 'a' * 40), ('d', 'two', 'v3', 'd' * 40))]

    def test_tags_are_listed_once_per_repository(self):
        listed = []
        def tag_commits(repository, tags):
            listed.append((repository, tags))
            return {'v1': 'a' * 40, 'v2': 'b' * 40, 'v3': 'd' * 40}
        fetched = lambda entry, cache, repositories: SimpleNamespace(id=entry['id'], via=repositories)
        with mock.patch.object(catalog, 'tag_commits', tag_commits), mock.patch.object(catalog, 'fetch', fetched):
            found = catalog.fetch_all(self.ENTRIES, 'cache', 'kept', tags=True)
        self.assertEqual([m.id for m in found], ['a', 'b', 'c', 'd'])
        self.assertEqual({m.via for m in found}, {'kept'})
        self.assertEqual(sorted(listed), [('https://github.com/someone/one', ['v1']),
                                          ('https://github.com/someone/two', ['v2', 'v3'])])

    def test_keep_going_checks_later_entries_in_the_same_repository(self):
        def fetched(entry, cache, repositories):
            if entry['id'] == 'a':
                raise ValueError('bad records')
            return entry['id']
        with mock.patch.object(catalog, 'fetch', fetched):
            results = catalog.fetch_all(self.ENTRIES, 'cache', keep_going=True)
        self.assertIsInstance(results[0], ValueError)
        self.assertEqual(results[1:], ['b', 'c', 'd'])

    def test_the_first_failure_in_entry_order_is_raised(self):
        moved = {'v1': 'a' * 40, 'v2': 'b' * 40, 'v3': 'e' * 40}
        def fetched(entry, cache, repositories):
            if entry['id'] == 'c':
                raise ValueError('c: the fetched commit differs')
            return SimpleNamespace(id=entry['id'])
        with mock.patch.object(catalog, 'tag_commits', lambda repository, tags: moved), \
                mock.patch.object(catalog, 'fetch', fetched):
            with self.assertRaisesRegex(ValueError, 'c: the fetched commit differs'):
                catalog.fetch_all(self.ENTRIES, 'cache', tags=True)
            with self.assertRaisesRegex(ValueError, 'd: tag v3 no longer names'):
                catalog.fetch_all([e for e in self.ENTRIES if e['id'] != 'c'], 'cache', tags=True)
        # A listing that fails stops its repository's entries, as a failed tag would.
        with mock.patch.object(catalog, 'tag_commits', mock.Mock(side_effect=ValueError('git ls-remote failed'))), \
                mock.patch.object(catalog, 'fetch', fetched):
            with self.assertRaisesRegex(ValueError, 'ls-remote'):
                catalog.fetch_all(self.ENTRIES, 'cache', tags=True)


class KeywordOnlyChanges(unittest.TestCase):
    """`check --base` and `test --changed-from` pass over an entry whose keywords alone
    changed, and still take one whose release moved with them."""
    def setUp(self):
        from test_cpu_measurement import measurement
        # Above the recommended CPU, so check names each entry it reviews with a warning.
        self.before = [dict(PUBLISHED, id='same', cpu=measurement()), dict(PUBLISHED, id='moved', cpu=measurement())]
        self.after = [dict(self.before[0], keywords=['pad']),
                      dict(self.before[1], keywords=['pad'], tag='v2.0.0', commit='1' * 40, cpu=measurement(commit='1' * 40))]
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.cache = Path(temporary.name)
        # No git, network or machine build: the catalogs, their base and fetching are given.
        self.patches = [mock.patch.object(catalog, 'load', lambda: self.after),
                        mock.patch.object(catalog, 'load_extensions', lambda: []),
                        mock.patch.object(catalog, 'base_entries',
                                          lambda base, listed, path: copy.deepcopy(self.before) if listed == 'machines' else []),
                        mock.patch.object(catalog, 'release_controls', lambda *args: []),
                        mock.patch.object(catalog, 'stage_records', lambda *args: None),
                        mock.patch.object(catalog, 'fetch',
                                          lambda entry, cache, repositories=None:
                                          SimpleNamespace(id=entry['id'], root=self.cache / entry['id']))]
        for patcher in self.patches:
            patcher.start()
            self.addCleanup(patcher.stop)

    def run_main(self, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            return catalog.main(list(argv)), out.getvalue()

    def test_check_reviews_only_the_moved_release(self):
        status, out = self.run_main('check', '--base', 'base')
        self.assertEqual(status, 0, out)
        self.assertIn('WARNING: moved:', out)
        self.assertNotIn('WARNING: same:', out)
        # Its peak is above the CPU-high threshold, so check says the builder labels it.
        self.assertIn('NOTE: moved: the builder labels it CPU-high: worst observed block peak', out)
        self.assertNotIn('NOTE: same:', out)
        # The moved release still needs its measurement; the keyword change alone does not.
        self.after[1] = {k: v for k, v in self.after[1].items() if k != 'cpu'}
        status, out = self.run_main('check', '--base', 'base')
        self.assertEqual(status, 1)
        self.assertIn('moved: new or updated submissions require hardware cpu', out)

    def test_changed_from_tests_only_the_moved_release(self):
        with mock.patch('tooling.machine_test.main', return_value=0) as machine_test:
            status, out = self.run_main('test', '--changed-from', 'base', '--cache', str(self.cache))
        self.assertEqual(status, 0, out)
        self.assertIn('Testing 1 machine and 0 extension entries', out)
        machines = [a for a in machine_test.call_args.args[0] if a.startswith('--machine=')]
        self.assertEqual(machines, [f'--machine={self.cache / "moved"}'])


class Controls(unittest.TestCase):
    """A moved release keeps what each saved parameter value means."""

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        root = Path(self.temporary.name).resolve()
        self.repository = root / 'opxy-probe'
        shutil.copytree(FOLDER / 'probesynth', self.repository)
        record = json.loads((self.repository / 'machine.json').read_text(encoding='utf-8'))
        record['identity'] = dict(engine=5, page=85)
        (self.repository / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
        self.definition = json.loads((self.repository / 'definition.json').read_text(encoding='utf-8'))
        self.definition['id'] = 'probe'
        # Four positions and one alternate, so a release can remove a parameter.
        self.parameters = self.definition['parameters'] + [self.alternate('spread')]
        subprocess.run(['git', 'init', '-q', '-b', 'main'], cwd=self.repository, check=True, capture_output=True,
                       creationflags=catalog.NO_WINDOW)
        self.before = dict(PUBLISHED, repository=self.repository.as_uri(), commit=self.release(self.parameters))
        self.cache = root / 'cache'

    @staticmethod
    def alternate(name):
        return dict(id=name, label=name.title(), default=0.5, mapping=dict(kind='linear', minimum=0, maximum=1),
                    display='percent', control=0)

    def release(self, parameters):
        definition = dict(self.definition, parameters=parameters,
                          presets={'Init': {p['id']: p['default'] for p in parameters}})
        (self.repository / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
        for command in (['add', '-A'], ['-c', 'user.name=t', '-c', 'user.email=t@t', 'commit', '-q',
                                        '--allow-empty', '-m', 'release']):
            subprocess.run(['git', *command], cwd=self.repository, check=True, capture_output=True,
                           creationflags=catalog.NO_WINDOW)
        return catalog.git('rev-parse', 'HEAD', cwd=self.repository).strip()

    def update(self, parameters, allow=False):
        after = dict(self.before, tag='v1.1.0', commit=self.release(parameters))
        return catalog.release_controls([self.before], [after], self.cache, allow)

    def test_unchanged_controls_pass_and_new_text_is_reported(self):
        self.assertEqual(self.update(copy.deepcopy(self.parameters)), [])
        relabelled = copy.deepcopy(self.parameters)
        relabelled[0].update(label='Harmonic', default=0.5)
        self.assertEqual(self.update(relabelled), ['probe v1.0.0 -> v1.1.0: parameter 0 (shape): label Shape -> Harmonic',
                                                   'probe v1.0.0 -> v1.1.0: parameter 0 (shape): default 0.3333333333333333 -> 0.5'])
        # A release that keeps its commit is not fetched.
        self.assertEqual(catalog.release_controls([self.before], [dict(self.before, repository='file:///missing')]), [])

    def test_saved_choice_ids_and_shift_slots(self):
        def compare(old, new, allow=False):
            releases = [SimpleNamespace(definition=d) for d in (old, new)]
            entry = dict(self.before, commit='1' * 40, tag='v1.1.0')
            with mock.patch.object(catalog, 'fetch', side_effect=releases):
                return catalog.release_controls([self.before], [entry], self.cache, allow)

        choice = dict(self.parameters[0], mapping=dict(kind='enum', labels=['1', '2']),
                      savedChoices=['one', 'two'])
        for group in ('parameters', 'shift'):
            old = dict(parameters=[])
            old[group] = [choice]
            new = copy.deepcopy(old)
            new[group][0]['savedChoices'].reverse()
            with self.assertRaisesRegex(ValueError, 'choice IDs'):
                compare(old, new)
            self.assertTrue(compare(old, new, allow=True))
            new = copy.deepcopy(old)
            new[group][0]['mapping']['labels'] = ['One', 'Two']
            self.assertIn('choice labels', compare(old, new)[0])
            new[group][0]['absent'] = True
            with self.assertRaisesRegex(ValueError, 'availability'):
                compare(old, new)
        with self.assertRaisesRegex(ValueError, 'Shift parameter 0'):
            compare(old, dict(parameters=[]))

    def test_an_appended_parameter_passes(self):
        report = self.update(self.parameters + [self.alternate('depth')])
        self.assertEqual(report, ['probe v1.0.0 -> v1.1.0: parameter 5 (depth): added'])

    def test_control_changes_fail_naming_the_parameter(self):
        reordered = copy.deepcopy(self.parameters)
        reordered[1], reordered[2] = reordered[2], reordered[1]
        remapped = copy.deepcopy(self.parameters)
        remapped[3]['mapping']['maximum'] = 8000
        renamed = copy.deepcopy(self.parameters)
        renamed[3]['id'] = 'release'
        moved = copy.deepcopy(self.parameters)
        moved[4]['control'] = 2
        for parameters, message in ((self.parameters[:4], r'parameter 4 \(spread\): removed'),
                                    (reordered, r'parameter 1 \(width\): moved to parameter 2'),
                                    (remapped, r'parameter 3 \(motion\): mapping changed'),
                                    (renamed, r'parameter 3 \(motion\): id changed to release'),
                                    (moved, r'parameter 4 \(spread\): control position changed from 0 to 2')):
            with self.subTest(message=message):
                with self.assertRaisesRegex(ValueError, '(?s)' + message + '.*controls-changed'):
                    self.update(parameters)
                # A catalog maintainer's approval lets it through, still reported.
                self.assertTrue(any(re.search(message, line) for line in self.update(parameters, allow=True)))

    def test_the_check_command_compares_with_the_base_catalog(self):
        # Without a moved release, check --base needs no network or flag.
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(catalog.main(['check', '--base', 'HEAD', '--cache', str(self.cache)]), 0)


class FetchedCollection(unittest.TestCase):
    def test_the_fetched_collection_names_the_sdks_hot_code_plan(self):
        from tooling import hot_code
        from tooling.machines import read_collection
        with tempfile.TemporaryDirectory() as temp:
            cache = Path(temp) / 'catalog'
            folder = cache / 'probe-0123456789ab'
            folder.mkdir(parents=True)
            path = catalog.write_collection(cache, [folder], [])
            self.assertEqual(json.loads(path.read_text(encoding='utf-8'))['machines'], [{'path': 'probe-0123456789ab'}])
            self.assertIn({'hot_code': str(catalog.HOT_CODE_PLAN.resolve())}, read_collection(path))
            without = catalog.write_collection(cache, [folder], [], plan=None)
            self.assertNotIn('hot_code', json.loads(without.read_text(encoding='utf-8')))
            # A plan on another drive than the cache (Windows: no relative path between them) is named absolutely.
            def other_drive(path, start):
                raise ValueError("path is on mount 'D:', start on mount 'C:'")
            with mock.patch('tooling.catalog.os.path.relpath', other_drive):
                apart = catalog.write_collection(cache, [folder], [])
            self.assertEqual(json.loads(apart.read_text(encoding='utf-8'))['hot_code'],
                             catalog.HOT_CODE_PLAN.resolve().as_posix())
            self.assertIn({'hot_code': str(catalog.HOT_CODE_PLAN.resolve())}, read_collection(apart))
            self.assertIn({'path': str(folder.resolve())}, read_collection(apart))
            tagged = catalog.write_collection(cache, [folder], [], versions={folder: 'v1.2.0'})
            self.assertIn({'path': str(folder.resolve()), 'version': 'v1.2.0'}, read_collection(tagged))
            tagged = catalog.write_collection(cache, [], [folder], versions={folder: 'v1.2.0'})
            self.assertIn({'extension': str(folder.resolve()), 'version': 'v1.2.0'}, read_collection(tagged))
        # The plan is the SDK's firmware's, in the shape the step reads.
        profile = json.loads((ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))
        self.assertTrue(hot_code.read_plan(catalog.HOT_CODE_PLAN, profile)['regions'])


class CatalogPackaging(unittest.TestCase):
    """`sdk.py catalog package` builds standalone .xymod files for published catalog synths."""

    def test_package_selects_published_synths_beyond_slot_limit(self):
        entries = [dict(PUBLISHED, id=f'synth{i}') for i in range(40)] + [
            dict(PUBLISHED, id='draft_synth', status='draft'),
            dict(PUBLISHED, id='retired_synth', status='retired'),
            dict(PUBLISHED, id='aux_one', kind='controller'),  # packed as the synth it is built as
        ]
        listed = [dict(PUBLISHED, id='ext_one', kind='extension'),
                  dict(PUBLISHED, id='ext_old', kind='extension', status='retired')]
        captured, refusals, unlinkable = {}, {}, {}

        def fake_package_machines(out, toolchain, compiler, machines, *, catalog_entries=None, overwrite=False, refused=None,
                                  preview_cxx=None, no_preview=None):
            captured['preview_cxx'] = preview_cxx
            for id in unlinkable:
                machines = [m for m in machines if m.id != id]
                refused[id] = unlinkable[id]
            captured['ids'] = [m.id for m in machines]
            captured['entries'] = catalog_entries
            captured['overwrite'] = overwrite
            return dict(schema='open-xy.catalog-packages', schema_version=1, format=4, interface='1.2',
                        packages=[{'id': m.id} for m in machines])

        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            cache = root / 'cache'
            cache.mkdir()
            with (mock.patch.object(catalog, 'load', lambda: entries),
                  mock.patch.object(catalog, 'load_extensions', lambda: listed),
                  mock.patch.object(catalog, 'fetch', lambda entry, c: SimpleNamespace(id=entry['id'], root=c / entry['id'])),
                  mock.patch.object(catalog, 'commit_date', lambda m: '2026-03-04'),
                  mock.patch.object(catalog, 'resolve_toolchain', lambda tc, comp: (root / 'bin', root / 'tc')),
                  mock.patch('tooling.native.package_refusal', lambda m: refusals.get(m.id)),
                  mock.patch('tooling.native.package_machines', side_effect=fake_package_machines) as packaging):
                out = io.StringIO()
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                    status = catalog.main(['package', '--cache', str(cache), '--out', str(root / 'out'), '--overwrite'])
                self.assertEqual(status, 0, out.getvalue())
                self.assertEqual(captured['ids'], [*(f'synth{i}' for i in range(40)), 'aux_one', 'ext_one'])
                self.assertEqual(set(captured['entries']), set(captured['ids']))
                self.assertEqual({e['updated'] for e in captured['entries'].values()}, {'2026-03-04'})
                self.assertTrue(captured['overwrite'])
                self.assertEqual(captured['preview_cxx'], 'clang++')  # each package with its browser preview file
                self.assertIn('PASS: packaged 42 modules (format 4, interface 1.2)', out.getvalue())

                # Filtering with --id selects only the named published machines; any other name fails.
                out = io.StringIO()
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                    status = catalog.main(['package', '--cache', str(cache), '--out', str(root / 'one'), '--id', 'synth3'])
                self.assertEqual(status, 0, out.getvalue())
                self.assertEqual(captured['ids'], ['synth3'])

                out = io.StringIO()
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                    status = catalog.main(['package', '--cache', str(cache), '--out', str(root / 'bad'), '--id', 'ext_old'])
                self.assertEqual(status, 1)
                self.assertIn('Not a published catalog machine or extension the loader loads: ext_old', out.getvalue())

                # A machine that cannot be a file is skipped by name with its reason, and the rest are packaged.
                refusals['synth7'] = 'cannot be loadable: a track stage'
                out = io.StringIO()
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                    status = catalog.main(['package', '--cache', str(cache), '--out', str(root / 'skip')])
                self.assertEqual(status, 0, out.getvalue())
                self.assertEqual(captured['ids'], [*(f'synth{i}' for i in range(40) if i != 7), 'aux_one', 'ext_one'])
                self.assertIn('SKIPPED: synth7: cannot be loadable: a track stage\n', out.getvalue())
                self.assertIn('PASS: packaged 41 modules', out.getvalue())

                # So is one that only its link shows the export table can't serve.
                unlinkable['synth8'] = 'cannot be loadable: it calls sdk_other'
                out = io.StringIO()
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                    status = catalog.main(['package', '--cache', str(cache), '--out', str(root / 'late')])
                self.assertEqual(status, 0, out.getvalue())
                self.assertNotIn('synth8', captured['ids'])
                self.assertIn('SKIPPED: synth8: cannot be loadable: it calls sdk_other\n', out.getvalue())
                unlinkable.clear()

                # Named with --id it is not skipped: package_machines gets it, and refuses it.
                with contextlib.redirect_stdout(io.StringIO()):
                    catalog.main(['package', '--cache', str(cache), '--out', str(root / 'named'), '--id', 'synth7'])
                self.assertEqual(captured['ids'], ['synth7'])

                # Any other failure still fails the command.
                packaging.side_effect = ValueError('synth3: does not link')
                out = io.StringIO()
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                    status = catalog.main(['package', '--cache', str(cache), '--out', str(root / 'broken')])
                self.assertEqual(status, 1)
                self.assertIn('synth3: does not link', out.getvalue())

    def test_catalog_workflow_packages_verifies_and_uploads_xymod_artifacts(self):
        workflow = (ROOT / '.github/workflows/catalog.yml').read_text(encoding='utf-8')
        self.assertIn('python sdk.py catalog package --cache local/catalog --out ${{ runner.temp }}/xymod', workflow)
        self.assertIn('python -m tooling.loadable verify ${{ runner.temp }}/xymod', workflow)
        self.assertIn('actions/upload-artifact@v4', workflow)
        self.assertIn('name: catalog-xymod-packages', workflow)


if __name__ == '__main__':
    unittest.main()
