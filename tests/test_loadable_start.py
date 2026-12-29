"""What a start reads of each file, and what its load then finds (docs/loadable.md "Loading"), with the loader's own code
on the host (fixtures/loadable_start.cpp): every kind, damaged, cut, foreign and replaced."""
import json
import os
from pathlib import Path
import random
import struct
import subprocess
import tempfile
import unittest
import zlib

from tooling import platform_files
from tooling.language import PORTABLE_STD
from tooling.loadable import container, reference_loader, xymod
import loadable_source
from test_sample_services import HOST_CXX

ENGINES, EFFECTS, PLAYERS, EXTENSIONS = 0, 1, 2, 4
# Each kind of machine: head code, manifest kind, pool, and the marks a package of it may state.
KINDS = ((0, 'synth', ENGINES, (0,)), (1, 'drum', ENGINES, (2, 6)), (2, 'sample', ENGINES, (8, 16, 32)),
         (3, 'effect', EFFECTS, (0,)), (4, 'player', PLAYERS, (0,)), (16, 'synth', ENGINES, (0,)))


def package(kind='synth', code=0, marks=0, body=b'\x5a' * 40000, id='mod', rewrite={}, spelled=(), **more):
    """A package's file: its head, one section's row, the manifest (with each (text, as written) of `spelled` written so)
    and the section."""
    manifest = container.manifest(id, 'Mod', kind, needs=('content.presets',), **more)
    if marks is not None:
        manifest['start_marks'] = marks
    manifest.update(rewrite)
    text = json.dumps(manifest).encode()
    for plain, written in spelled:
        text = text.replace(plain, written)
    at = 48
    section = (at + len(text) + 15) & ~15
    data = bytearray(struct.pack('<4s2H2I2H3I', b'XYMD', 4, 32, section + len(body), 0, 1, 0, at, len(text), code) +
                     struct.pack('<4s3I', b'MACH', section, len(body), 0x10100) + text)
    data += bytes(section - len(data)) + body
    return sealed(data)


def sealed(data):
    data = bytearray(data)
    data[12:16] = bytes(4)
    data[12:16] = struct.pack('<I', zlib.crc32(data))
    return bytes(data)


def flipped(data, at):
    data = bytearray(data)
    data[at] ^= 0x10
    return bytes(data)


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class StartTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.folder = Path(folder.name)
        root = xymod.ROOT
        text, part = loadable_source.unit(), loadable_source.piece
        rule = text[text.index('bool forNow('):].split('\n')[0] + '\n'
        kit = text[text.index('bool isKit(const Slot& s) {'):].split('\n')[0] + '\n'
        marks = text[text.index('u32 statedMarks('):text.index('\n}\n', text.index('u32 marksOf(')) + 3]
        (cls.folder / 'loader_start.inc').write_text(rule + kit + marks + part('crc32') + part('read manifest') + part('read file') + part('place slot') + part('load slot'),
                                                     encoding='utf-8')
        cls.program = cls.folder / ('start.exe' if os.name == 'nt' else 'start')
        # One minor above what the packages here state, so each of them was built for an older base.
        interface = (f'-DABI_MAJOR={xymod.ABI_MAJOR}', f'-DABI_MINOR={xymod.ABI_MINOR + 1}')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wall', '-Werror', *interface, '-I' + folder.name, '-I' + str(root / 'sdk/include'),
                        *platform_files.FLAGS, str(root / 'tests/fixtures/loadable_start.cpp'), '-o', str(cls.program)],
                       check=True, timeout=120)

    def run_files(self, start, load=None, pool=ENGINES, refused=()):
        """The start's line and the load's, for the file at the start and the one there when it is loaded."""
        paths = []
        for name, data in (('start', start), ('load', start if load is None else load)):
            paths.append(self.folder / f'{name}.xymod')
            paths[-1].unlink(missing_ok=True)
            if data:
                paths[-1].write_bytes(data)
        out = subprocess.run([str(self.program), 'mod', str(pool), *map(str, paths), *map(str, refused)], capture_output=True,
                             text=True, timeout=60, check=True).stdout.splitlines()
        self.content = out[1]
        self.version = out[-1].removeprefix('version ')
        return out[0], out[2] if len(out) > 2 else ''

    def test_the_checksum_is_zlibs_at_any_alignment_length_and_start(self):
        data = random.Random(1).randbytes(50003)
        path = self.folder / 'crc.bin'
        path.write_bytes(data)
        out = subprocess.run([str(self.program), 'crc32', str(path)], capture_output=True, text=True, timeout=60, check=True).stdout
        self.assertEqual([int(line) for line in out.split()],
                         [zlib.crc32(data[at:at + n if n < 71 else None], start)
                          for at in range(8) for n in range(72) for start in (0, 0x89abcdef)])

    def test_a_start_reads_each_machine_no_further_than_its_manifest(self):
        for code, kind, pool, marks in KINDS:
            for mark in marks:
                with self.subTest(kind=kind, code=code, mark=mark):
                    data = package(kind, code, mark)
                    crc, size = struct.unpack_from('<I', data, 12)[0], struct.unpack_from('<I', data, 24)[0]
                    start, load = self.run_files(data, pool=pool)
                    self.assertEqual(start, f'head 0 crc={crc:08x} kind={code} flag={int(kind in ("drum", "sample"))} '
                                            f'marks={mark} name=Mod label= need= read={32 + size} held=0')
                    self.assertEqual(load, '0 stays=0 placed=1 label=label held=0')

    def test_a_start_knows_the_version_of_every_kind(self):
        # A project file states it with the mod's data.
        for code, kind, pool, marks in (*KINDS, (5, 'extension', EXTENSIONS, (None,))):
            with self.subTest(kind=kind, code=code):
                self.run_files(package(kind, code, marks[0], version='1.2.3'), pool=pool)
                self.assertEqual(self.version, '1.2.3')
                self.run_files(package(kind, code, marks[0], version='1' * 24), pool=pool)  # no room for it
                self.assertEqual(self.version, '')

    def test_a_manifest_says_what_the_file_holds_for_stock(self):
        files = lambda *paths: [{'path': p, 'bytes': 9} for p in paths]
        held = files('aux_presets/x/a.json', 'display/mod.svg', 'presets/mod/a.json', 'presets/mod/default.json', 'samples/mod/a.wav')
        listing = ' aux_presets/x/a.json presets/mod/a.json presets/mod/default.json'
        params, centre = [0, 1, 2, 3, 4, 5, 6, 32767], [16384] * 8
        told = lambda presets, aux, listed, v, names='': f'Mod presets={presets} aux={aux} listed={listed} params={",".join(map(str, v))},{names}'
        self.run_files(package(content=held, default_params=params))
        self.assertEqual(self.content, told(2, 1, 1, params, listing))
        self.run_files(package(content=files('presets/mod/a.json', 'presets/other/default.json')))
        self.assertEqual(self.content, told(1, 0, 0, centre, ' presets/mod/a.json'))  # an engine without a default preset isn't in the list
        self.run_files(package('effect', 3, default_params=params), pool=EFFECTS)
        self.assertEqual(self.content, told(0, 0, 1, params))
        # A refused file is still listed, so that its page can say why.
        self.assertTrue(self.run_files(package(content=held, default_params=params, os=['9.9.9']))[0].startswith('whole 9 '))
        self.assertEqual(self.content, told(2, 1, 1, params, listing))

    def test_the_interface_is_read_before_the_os_and_as_written(self):
        # A file for another interface says so whatever OS it names; an escaped digit is no version (27), as the builder
        # and the reference loader read it too.
        self.assertTrue(self.run_files(package(os=['9.9.9'], rewrite={'imports': {'open-xy': '9.0'}}))[0].startswith('whole 6 '))
        self.assertTrue(self.run_files(package(os=['9.9.9']))[0].startswith('whole 9 '))
        version = f'"{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}"'.encode()
        escaped = version[:-2] + b'\\u003' + version[-2:-1] + b'"'
        data = package(spelled=[(version, escaped)])
        self.assertTrue(self.run_files(data)[0].startswith('whole 27 '))
        manifest_at, manifest_bytes = struct.unpack_from('<2I', data, 20)
        text = data[manifest_at:manifest_at + manifest_bytes]
        self.assertEqual(json.loads(text)['imports']['open-xy'], f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}')
        self.assertEqual(reference_loader.manifest_reason(text, 'mod', 0)[0], 27)

    def test_a_manifest_that_is_wrong_about_the_content_gives_only_what_fits(self):
        centre = ','.join(['16384'] * 8)
        for wrong in ([], [1] * 7, [1] * 9, [1] * 7 + [32768], [1] * 7 + [-1], [1] * 7 + ['1'], [1] * 7 + [None], {'a': 1}, 5, None):
            with self.subTest(params=wrong):
                self.assertTrue(self.run_files(package(default_params=wrong))[0].startswith('head 0 '))
                self.assertIn(f'params={centre},', self.content)
        for wrong in (5, None, {'path': 'presets/mod/a.json'}, ['presets/mod/a.json'], [{}], [{'path': 5}], [{'path': ''}],
                      [{'path': 'presets/mod'}], [[{'path': 'presets/mod/a.json'}]]):
            with self.subTest(content=wrong):
                self.assertTrue(self.run_files(package(rewrite={'content': wrong}))[0].startswith('head 0 '))
                self.assertIn('presets=0 aux=0 listed=0 ', self.content)

    def test_an_extension_and_a_file_without_known_marks_are_read_whole(self):
        cases = [(package('extension', 5, 0), EXTENSIONS), (package(marks=None), ENGINES)]
        cases += [(package(kind, code, mark), pool) for kind, code, pool, mark in (
            ('drum', 1, ENGINES, 0), ('drum', 1, ENGINES, 8), ('synth', 0, ENGINES, 2), ('sample', 2, ENGINES, 24),
            ('sample', 2, ENGINES, 64), ('sample', 2, ENGINES, 0), ('synth', 0, ENGINES, 8), ('synth', 16, ENGINES, 32),
            ('effect', 3, EFFECTS, 8), ('player', 4, PLAYERS, 16), ('synth', 0, ENGINES, -1), ('synth', 0, ENGINES, '0'), ('synth', 0, ENGINES, 0.5))]
        for data, pool in cases:
            start, _ = self.run_files(data, pool=pool)
            self.assertTrue(start.startswith('whole 0 '), start)
            read = len(data) if pool == EXTENSIONS else 32 + struct.unpack_from('<I', data, 24)[0] + len(data)
            self.assertIn(f'read={read} ', start)

    def test_a_fault_a_start_can_see_is_refused_then_with_its_reason(self):
        interface = lambda major, minor: {'open-xy': f'{xymod.ABI_MAJOR + major}.{xymod.ABI_MINOR + minor}'}
        self.assertTrue(self.run_files(package(imports=interface(0, 1)))[0].startswith('head 0 '))
        good = package()
        other = bytearray(good)
        other[4] = 9
        cut = struct.unpack_from('<I', good, 24)[0]
        for name, data, reason in (
                ('none', None, 1), ('empty', b'\0', 2), ('head cut', good[:20], 2), ('magic', flipped(good, 0), 2),
                ('head size', flipped(good, 6), 2), ('length', flipped(good, 11), 3), ('manifest cut', good[:48 + cut // 2], 3),
                ('manifest place', flipped(good, 20), 4), ('manifest text', flipped(good, 48), 4), ('version', sealed(other), 5),
                ('newer', package(imports=interface(0, 2)), 7), ('next major', package(imports=interface(1, 0)), 6),
                ('device', package(device='op-z'), 8), ('os', package(os=['9.9.9']), 9), ('kind', package('drum', 0), 10),
                ('name', package(id='another'), 11), ('import', package(imports={'other': '0.4'}), 27)):
            with self.subTest(name):
                start, load = self.run_files(data)
                self.assertTrue(start.startswith(f'whole {reason} '), start)
                self.assertIn('held=0', start)
                self.assertEqual(load, '')
        for os, start in ((['1.2.1'], 'head 0 '), (['1.2.6', '1.2.1'], 'head 0 '), (['1.2.6'], 'whole 9 '), ([], 'whole 9 '),
                          ('1.2.1', 'whole 9 '), (None, 'whole 9 ')):
            with self.subTest(os=os):
                self.assertTrue(self.run_files(package(os=os))[0].startswith(start))
        data = package()
        manifest = data.replace(b'content.presets', b'content.someday')
        self.assertIn('whole 21 ', self.run_files(sealed(manifest))[0])
        self.assertIn('need=content.someday', self.run_files(sealed(manifest))[0])

    def test_a_manifest_whose_marks_are_not_its_parts_is_refused_when_loaded(self):
        for code, kind, pool, marks in KINDS[1:3]:
            for stated in marks:
                for part in marks:
                    with self.subTest(kind=kind, stated=stated, part=part):
                        start, load = self.run_files(package(kind, code, stated), pool=pool, refused=(0, part))
                        self.assertTrue(start.startswith('head 0 '), start)
                        self.assertEqual(load, '0 stays=0 placed=1 label=label held=0' if stated == part else
                                         '4 stays=4 placed=0 label=label held=0')

    def test_a_fault_past_the_manifest_is_refused_when_the_machine_is_loaded(self):
        for code, kind, pool, marks in KINDS:
            good = package(kind, code, marks[0])
            for name, data, reason in (('damaged', flipped(good, len(good) // 2), 4), ('last byte', flipped(good, len(good) - 1), 4),
                                       ('checksum', flipped(good, 12), 4), ('length', flipped(good, 8), 3), ('section row', flipped(good, 40), 4),
                                       ('cut', good[:-1], 3), ('half', good[:len(good) // 2], 3), ('longer', good + b'\0', 3)):
                with self.subTest(kind=kind, name=name):
                    start, load = self.run_files(data, pool=pool)
                    self.assertTrue(start.startswith('head 0 '), start)
                    self.assertEqual(load, f'{reason} stays={reason} placed=0 label= held=0')

    def test_a_file_replaced_since_the_start_is_noticed(self):
        good = package()
        for name, data, reason in (('another build', package(version='2.0.0'), 31), ('one byte', package(body=b'\x5b' * 40000), 31),
                                   ('another kind', package('drum', 1, 2), 31), ('damaged', flipped(good, 5000), 4),
                                   ('cut', good[:5000], 3), ('foreign', b'PK\3\4' * 400, 2), ('gone', b'', 1)):
            with self.subTest(name):
                self.assertEqual(self.run_files(good, data)[1], f'{reason} stays={reason} placed=0 label= held=0')

    def test_only_a_refusal_for_want_of_memory_is_tried_again(self):
        good = package()
        for reason in (15, 17, 28):
            self.assertEqual(self.run_files(good, refused=(reason,))[1],
                             f'{reason} stays=0 0 stays=0 placed=1 label=label held=0')
        for reason in (12, 13, 14, 16, 27):
            self.assertEqual(self.run_files(good, refused=(reason,))[1], f'{reason} stays={reason} ')


if __name__ == '__main__':
    unittest.main()
