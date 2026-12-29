"""Project files (docs/project-file.md): the reference reader and writer (tooling/project_file.py) against the files in
fixtures/project_files.json, which every later version has to go on reading."""
import base64
import io
import json
from pathlib import Path
import unittest
import zipfile

from tooling.project_file import MANIFEST, PROJECT, NewerProject, Project, pack, part_name, read, write
from tooling.projects import canonical_json

ROOT = Path(__file__).resolve().parents[1]
DATA = b'not from a real project ' + bytes(range(256)) * 3
LOCKS, PLAYERS = 'open-xy.locks', 'open-xy.players'
MODS = [{'effect': 65541, 'id': 'pingpong', 'name': 'Ping Pong', 'version': '1.0.0'},
        {'engine': 65540, 'id': 'karplus', 'name': 'Karplus', 'version': '1.2.0'},
        {'id': 'chords', 'player': 65540}]
PARTS = {PLAYERS: {'version': 1, 'tracks': {'0': {'player': 'chords', 'state': 'AQID'}}}, LOCKS: {'version': 1, 'pool': ''}}
KNOWN = {LOCKS: 1, PLAYERS: 1}
LONGEST = 'a-long.mod_id-' + 'x' * 49
NAMES = [PROJECT, part_name(LOCKS), part_name(PLAYERS), MANIFEST]
SAMPLES = {name: base64.b64decode(''.join(lines))
           for name, lines in json.loads((ROOT / 'tests/fixtures/project_files.json').read_text(encoding='utf-8')).items()}
WHOLE = SAMPLES['mods']


def manifest(**changes):
    return canonical_json({'schema': 'open-xy.project', 'schema_version': 1, 'mods': [], **changes})


def refused(raw):
    try:
        read(raw, KNOWN)
    except ValueError:
        return True
    return False


class Reference(unittest.TestCase):
    def test_samples(self):
        self.assertEqual(write(DATA), SAMPLES['no-mods'])
        self.assertEqual(write(DATA, MODS, PARTS, '0.10.0'), WHOLE)
        self.assertEqual(read(SAMPLES['no-mods']), Project(DATA, [], {}, []))
        self.assertEqual(read(WHOLE, KNOWN), Project(DATA, sorted(MODS, key=lambda mod: mod['id']), PARTS, []))
        self.assertEqual(read(WHOLE), read(WHOLE, KNOWN))
        with self.assertRaises(NewerProject):
            read(SAMPLES['newer'])

    def test_what_a_reader_does_not_know_is_ignored(self):
        # Another entry, compressed; another part, a newer version of a known part, and fields at every level.
        project = read(SAMPLES['later-additions'], KNOWN)
        self.assertEqual(project.data, DATA)
        self.assertEqual([mod['id'] for mod in project.mods], ['karplus'])
        self.assertEqual((set(project.parts), project.left_out), ({LOCKS}, [PLAYERS, 'someone.tuning']))

    def test_every_kind_of_entry_in_the_list_of_mods(self):
        # The longest ID, in no pattern but with data; one ID for two kinds; a kind of mod added later.
        mods = [{'id': LONGEST, 'name': 'Long', 'version': '2.0.0'}, {'id': 'both', 'effect': 7},
                {'id': 'both', 'engine': 7}, {'filter': 7, 'id': 'tape'}]
        self.assertEqual(write(DATA, mods[::-1]), SAMPLES['mod-list'])
        self.assertEqual(read(SAMPLES['mod-list']).mods, mods)
        self.assertEqual(read(pack([(PROJECT, DATA), (MANIFEST, manifest(mods=mods[::-1]))])).mods, mods[::-1])
        for bad in (LONGEST + 'x', 'Karplus', '1st', '-a', ''):
            self.assertTrue(refused(pack([(PROJECT, DATA), (MANIFEST, manifest(mods=[{'engine': 1, 'id': bad}]))])), bad)

    def test_a_long_name_or_version_is_cut(self):
        for given, kept in (('x' * 65, 'x' * 64), ('x' * 63 + 'é', 'x' * 63), ('é' * 32, 'é' * 32)):
            mod = {'id': 'karplus', 'name': given, 'version': given}
            raw = pack([(PROJECT, DATA), (MANIFEST, manifest(mods=[mod]))])
            self.assertEqual(read(raw).mods, [{'id': 'karplus', 'name': kept, 'version': kept}])
            if given != kept:
                with self.assertRaises(ValueError):
                    write(DATA, [mod])

    def test_a_text_for_people_never_keeps_a_project_from_opening(self):
        mod = {'id': 'karplus', 'engine': 65540, 'version': '1.0'}
        for bad in (None, 7, ['Karplus'], {}):
            raw = pack([(PROJECT, DATA), (MANIFEST, manifest(mods=[{**mod, 'name': bad}], written_by=bad))])
            self.assertEqual(read(raw).mods, [mod])
            with self.assertRaises(ValueError):
                write(DATA, [{**mod, 'name': bad}])

    def test_zip_tools_read_it(self):
        with zipfile.ZipFile(io.BytesIO(WHOLE)) as archive:
            self.assertIsNone(archive.testzip())
            self.assertEqual(archive.read(PROJECT), DATA)
            self.assertEqual(archive.namelist(), NAMES)

    def test_a_manifest_it_cannot_use_is_refused(self):
        mod = {'id': 'karplus', 'engine': 65540}
        for bad in (b'no JSON', b'[]', b'[' * 100000, manifest(schema='other'), manifest(schema_version=0),
                    manifest(schema_version=True), manifest(mods={}), manifest(mods=['karplus']),
                    manifest(mods=[{'id': 'karplus'}] * 2), manifest(mods=[{**mod, 'effect': 1}]),
                    manifest(mods=[mod, {**mod, 'engine': 1}]),
                    manifest(mods=[{**mod, 'engine': -1}]), manifest(mods=[{**mod, 'engine': '65540'}]),
                    manifest(mods=[{**mod, 'id': 'Karplus'}]),
                    manifest(mods=[mod, {**mod, 'id': 'other'}])):
            with self.subTest(manifest=bad[:80]):
                self.assertTrue(refused(pack([(PROJECT, DATA), (MANIFEST, bad)])))

    def test_an_intact_part_it_cannot_use_is_left_out(self):
        for bad in (b'no JSON', b'[]', b'{}', b'{"version": 0}'):
            with self.subTest(part=bad):
                raw = pack([(PROJECT, DATA), (MANIFEST, manifest()), (part_name(LOCKS), bad)])
                self.assertEqual(read(raw, KNOWN), Project(DATA, [], {}, [LOCKS]))
        with self.assertRaises(ValueError):
            write(DATA, parts={'nodot': {'version': 1}})


if __name__ == '__main__':
    unittest.main()
