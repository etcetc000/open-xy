"""Project files (docs/project-file.md): the firmware's writer and reader (ProjectZipWriter.hpp, ProjectZipReader.hpp),
built for the host, against the reference ones (tooling/project_file.py) and the files in fixtures/project_files.json,
which every later version has to go on reading."""
import base64
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest
import zipfile

from platform_fixture import PROJECT_UNITS, copy_unit
from tooling import platform_files
from tooling.language import PORTABLE_STD
from tooling.project_file import ENTRY, MANIFEST, PROJECT, NewerProject, Project, pack, part_name, read, write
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


def build(case, fixture):
    """A fixture of the firmware's project units for the host, in a folder that goes with the test case."""
    from test_sample_services import HOST_CXX
    if not HOST_CXX:
        raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    temporary = tempfile.TemporaryDirectory(prefix='project-file-')
    case.addClassCleanup(temporary.cleanup)
    case.folder = folder = Path(temporary.name)
    stock = (platform_files.PLATFORM / 'runtime/Stock.hpp').read_text(encoding='utf-8')
    stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                          'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
    stock = stock.replace('reinterpret_cast<T*>(address)', 'reinterpret_cast<T*>(host_stock_address(address))')
    (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
    for name in ('StockSymbol.hpp', *PROJECT_UNITS):
        copy_unit(folder, name)
    case.binary = folder / (fixture + ('.exe' if os.name == 'nt' else ''))
    result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Wextra', '-Werror', '-I' + str(folder),
                             '-I' + str(ROOT / 'sdk/include'), str(ROOT / f'tests/fixtures/{fixture}.cpp'),
                             '-o', str(case.binary)], capture_output=True, text=True, timeout=120)
    if result.returncode:
        raise AssertionError(result.stdout + result.stderr)


class Documents(unittest.TestCase):
    """The parser (ProjectJson.hpp) and the writer of parts (ProjectPart.hpp), one behind the other."""

    @classmethod
    def setUpClass(cls):
        build(cls, 'project_json')

    def copies(self, documents):
        """What the firmware makes of each document: the part it writes, or None when it refuses it."""
        for i, document in enumerate(documents):
            (self.folder / f'{i}.json').write_bytes(document)
        (self.folder / f'{len(documents)}.json').unlink(missing_ok=True)
        said = subprocess.run([str(self.binary), str(self.folder)], capture_output=True, text=True, timeout=60, check=True)
        lines = said.stdout.split()
        self.assertEqual(len(lines), len(documents))
        return [zipfile.ZipFile(self.folder / f'{i}.openxy').read('part') if line == 'read' else None
                for i, line in enumerate(lines)]

    def test_a_part_is_canonical_json(self):
        documents = [{'a': 1}, {'a': 0, 'b': 4294967295, 'c': 'text', 'd': {}, 'e': {'x': {'y': {'z': 7}}}, 'f': 2},
                     {'list': [{'id': 'karplus', 'number': 3}, {'id': 'other'}], 'more': 1},
                     {'text': 'quote " slash \\ line \n tab \t bell \x07 \u00e9 \u20ac \U0001f3b9 \x7f'},
                     *({'bytes': base64.b64encode(bytes(range(200, 200 + n))).decode()} for n in range(5)),
                     {f'key{i:03}': 'x' * i for i in range(64)}]
        for document, copy in zip(documents, self.copies([json.dumps(d, ensure_ascii=False).encode() for d in documents])):
            with self.subTest(document=document):
                self.assertEqual(copy, canonical_json(document))

    def test_the_parser_takes_and_refuses_what_pythons_does(self):
        values = ['1', '-1', '0', '01', '-', '1.', '1.5', '.5', '1e5', '1e', '1E+2', '+1', 'true', 'false', 'null', 'nul',
                  'NaN', '"a"', '"a', "'a'", '"\\u00e9"', '"\\u00g0"', '"\\ud83c\\udfb9"', '"\\x"', '"\t"', '"\\t"', '[]', '[,]', '[1,2]',
                  '[1 2]', '[{}]', '{}', '{"b"}', '{"b":}', '{"b":1,}', '{"b":1 "c":2}', '{b:1}', '', ' 1 ', '1,', '1}', '1 2']
        documents = [('{"list": {"skipped": %s}}' % value).encode() for value in values]
        documents += [b'', b'{', b'[]', b'{"a": 1} x', b' \r\n\t{ "a" : 1 } \n', b'{"a": "\xff"}', b'{"a": "\xc3"}',
                      b'{"a": "\xc0\x80"}']
        for document, copy in zip(documents, self.copies(documents)):
            with self.subTest(document=document):
                def constant(name):
                    raise ValueError(name)
                try:
                    good = isinstance(json.loads(document, parse_constant=constant), dict)
                except ValueError:
                    good = False
                self.assertEqual(copy is not None, good)


class Firmware(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        build(cls, 'project_file')

    def run_fixture(self, *args):
        result = subprocess.run([str(self.binary), *map(str, args)], capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def file(self, raw, name='song'):
        path = self.folder / name
        path.write_bytes(raw)
        return path

    def firmware_reads(self, raw, names=NAMES):
        """None when it refuses the file, or the entries it found, by name."""
        output = self.run_fixture('read', self.file(raw), *names)
        if output == 'refused':
            return None
        found = dict(line.split(' ', 1) for line in output.splitlines())
        return {name: bytes.fromhex(data) for name, data in found.items() if data != 'missing'}

    def given(self, entries):
        return [f'{name}={self.file(data, str(i))}' for i, (name, data) in enumerate(entries)]

    def test_it_writes_what_the_reference_writes(self):
        for sample in ('no-mods', 'mods'):
            with zipfile.ZipFile(io.BytesIO(SAMPLES[sample])) as archive:
                entries = [(name, archive.read(name)) for name in archive.namelist()]
            written = self.folder / 'written.openxy'
            self.run_fixture('write', written, *self.given(entries))
            self.assertEqual(written.read_bytes(), SAMPLES[sample])
        if shutil.which('unzip'):
            result = subprocess.run(['unzip', '-t', str(written)], capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_it_reads_what_the_reference_writes(self):
        for name, raw in SAMPLES.items():
            with self.subTest(sample=name), zipfile.ZipFile(io.BytesIO(raw)) as archive:
                self.assertEqual(self.firmware_reads(raw), {entry: archive.read(entry) for entry in NAMES
                                                            if entry in archive.namelist()})
        for raw in (DATA, b'PK\x03', b''):   # stock's data is no project file, whatever the name says
            self.assertIsNone(self.firmware_reads(raw))
            self.assertTrue(refused(raw))

    def test_both_readers_agree_on_unusual_files(self):
        entries = [(PROJECT, DATA), (MANIFEST, manifest())]
        whole = pack(entries)

        def changed(entry, field, value):
            """`whole` with one field of an entry's directory record changed."""
            raw, at = bytearray(whole), whole.index(b'PK\x01\x02')
            for _ in range(entry):
                at += ENTRY.size + struct.unpack_from('<H', raw, at + 28)[0]
            struct.pack_into('<I' if field >= 16 else '<H', raw, at + field, value)
            return bytes(raw)

        class Pipe(io.RawIOBase):
            """Can't seek back, so zipfile puts lengths and checksums behind the data."""
            raw = b''

            def writable(self):
                return True

            def write(self, data):
                self.raw += bytes(data)
                return len(data)

        def zipped(target, method=zipfile.ZIP_STORED, comment=b'', more=()):
            with zipfile.ZipFile(target, 'w', method) as archive:
                archive.comment = comment
                for name, data in [*entries, *more]:
                    archive.writestr(zipfile.ZipInfo(name), data, method)
            return target.raw if isinstance(target, Pipe) else target.getvalue()

        directory = whole.index(b'PK\x01\x02')
        for name, raw, opens in (
                ('another order', pack(entries[::-1]), True),
                ('written to a pipe', zipped(Pipe()), True),
                ('no list of mods', pack(entries[:1]), False),
                ('no project', pack(entries[1:]), False),
                ('compressed', zipped(io.BytesIO(), zipfile.ZIP_DEFLATED), False),
                ('a comment', zipped(io.BytesIO(), comment=b'made by hand'), False),
                ('an entry twice', pack([*entries, ('openxy.jsoN', manifest())]).replace(b'jsoN', b'json'), False),
                ('an unknown entry twice', pack([*entries, ('notes.txt', b'a'), ('notes.txT', b'b')]).replace(b'txT', b'txt'), True),
                ('bytes in front', b'PK\x03\x04' + whole, False),
                ('bytes behind', whole + b'\0', False),
                ('bytes before the end record', whole[:-22] + b'\0' + whole[-22:], False),
                ('encrypted', changed(0, 8, 1), False),
                ('the offset of another entry', changed(1, 42, 0), False),
                ('an offset outside the file', changed(1, 42, 0xffffffff), False),
                ('data into the directory', changed(1, 20, directory), False),
                ('sizes that differ', changed(0, 24, len(DATA) - 1), False),
        ):
            with self.subTest(name):
                self.assertEqual(not refused(raw), opens)
                found = self.firmware_reads(raw)
                self.assertEqual(found is not None and {PROJECT, MANIFEST} <= set(found), opens)
                if opens:
                    self.assertEqual((found[PROJECT], read(raw).data), (DATA, DATA))

    def test_no_cut_or_flipped_bit_gives_wrong_data(self):
        cuts, flips = self.run_fixture('damage', self.file(WHOLE), *NAMES).splitlines()
        self.assertEqual(cuts, 'r' * len(WHOLE))
        self.assertEqual(set(flips), {'r', '='})
        whole = read(WHOLE, KNOWN)
        for length in range(len(WHOLE)):
            self.assertTrue(refused(WHOLE[:length]), length)
        for bit, firmware in enumerate(flips):
            raw = bytearray(WHOLE)
            raw[bit // 8] ^= 1 << bit % 8
            try:
                verdict = '=' if read(bytes(raw), KNOWN) == whole else '!'
            except ValueError:
                verdict = 'r'
            self.assertEqual(verdict, firmware, f'bit {bit % 8} of byte {bit // 8}')

    def test_no_failed_call_goes_unnoticed(self):
        with zipfile.ZipFile(io.BytesIO(WHOLE)) as archive:
            entries = [(name, archive.read(name)) for name in NAMES]
        self.assertGreater(int(self.run_fixture('write-faults', self.folder / 'faults', *self.given(entries))), 100)
        self.assertGreater(int(self.run_fixture('read-faults', self.file(WHOLE), *NAMES)), 100)


if __name__ == '__main__':
    unittest.main()
