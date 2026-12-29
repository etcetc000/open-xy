"""Loadable synths, package format 4 (tooling/loadable/, tooling/contract.py): package, reference loader,
the contract's files, glue."""
import dataclasses
import json
import os
from pathlib import Path
from random import Random
import re
import shutil
import struct
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock
import zlib

from tooling import loadable_abi, native, platform_files, rom_float, startup
from tooling.language import PORTABLE_STD
from tooling.loadable import (
    budgets, container, descriptors, eligible, interface, loader_source, packing, part_link, reference_loader, verifier, xymod
)
from tooling.pipeline import ROOT, config
import loadable_source
from test_divide import blackfin_compiler

LOADER_INCLUDES = [f'-I{xymod.ROOT / "sdk/include"}', f'-I{platform_files.PLATFORM / "loadable"}']
EXPORTS = [0x8d000100 + 0x10 * k for k in range(len(xymod.EXPORT_NAMES))]
# A voice record (DESC 1.4): 16-byte voices, 4-aligned, all zeroed, capacity 2, no shared state.
VOICE = (16, 4, 16, 2, 0, 4, 0)


def machine(id='sift', is_loadable=True, resources=None):
    return SimpleNamespace(id=id, prefix=id, native_name=id, kind='synth', loadable=is_loadable,
                           definition={'parameters': [{'label': 'Harmonic', 'mapping': {'kind': 'linear'}},
                                                      {'label': 'Body', 'mapping': {'kind': 'enum', 'labels': ['Soft', 'Hard']}}],
                                       'resources': resources or {'outputPeakQ31': 5}})


def synthetic_part(fixups=None, imports=(xymod.EXPORT_NAMES.index('_memset'),)):
    """A 24-byte part by hand: a word to the part (+8) at 0, a low/high pair to request 1
    (+0x10) at 4/6, a word to import 0 at 8, a CALL to import 0 at 12, a CALL in the
    part's own code at 16 (needs nothing)."""
    image = bytearray(24)
    struct.pack_into('<HH', image, 12, 0xe300, 0)
    struct.pack_into('<HH', image, 16, 0xe300, 2)
    return dict(image=bytes(image), bss=32, align=32, entries=[0, 16], imports=list(imports),
                requests=[(xymod.VOICES, 40, 8), (xymod.SHARED, 64, 4)],
                fixups=fixups if fixups is not None else [(0, xymod.WORD, xymod.BASE_PART, 0, 8), (4, xymod.LOW, xymod.BASE_REQUEST, 1, 0x10),
                                                          (6, xymod.HIGH, xymod.BASE_REQUEST, 1, 0x10), (8, xymod.WORD, xymod.BASE_IMPORT, 0, 0),
                                                          (12, xymod.CALL, xymod.BASE_IMPORT, 0, 0)])


def synthetic_file(part=None, id='sift', drop=(), need=('memory.shared',), extra=(), standard=xymod.STANDARD, flags=0,
                   name='Sift', **fields):
    """A package by hand; `fields` replace the manifest's (device, os, kind, imports, ...)."""
    part = part or synthetic_part()
    sections = [(b'DESC', descriptors.encode_desc(machine().definition, voice=VOICE)), (b'REQS', container.encode_reqs(part['requests'])),
                (b'AUDP', container.encode_part(part)), (b'CONT', container.encode_cont({}))]
    head = container.manifest(id, name, needs=need, licence='MIT', **fields)
    return container.pack(head, [s for s in sections if s[0] not in drop] + list(extra), flags=flags, standard=standard)


DISPLAY = {'stateBytes': 12, 'stateAlignment': 4, 'paths': 1, 'points': 2, 'nodes': 2, 'texts': 1, 'palette': 1}
ARTWORK = ('sift', 'sift.svg', 0)


def gui_part(fixups=None, imports=(xymod.EXPORT_NAMES.index('___divsi3'),), **fields):
    """A 16-byte GUI part by hand: three entries (0, 4, 8), a word to the part (+12) at 0,
    a CALL to import 0 at 8."""
    image = bytearray(16)
    struct.pack_into('<HH', image, 8, 0xe300, 0)
    return dict(dict(image=bytes(image), bss=8, align=32, entries=[0, 4, 8], imports=list(imports), requests=[],
                     fixups=fixups if fixups is not None else [(0, xymod.WORD, xymod.BASE_PART, 0, 12),
                                                               (8, xymod.CALL, xymod.BASE_IMPORT, 0, 0)]), **fields)


def gui_file(gui=None, display=DISPLAY, artwork=ARTWORK, state=True, guip_word=None, **header):
    """synthetic_file with a GUI part, its display record and its display state request."""
    definition = machine().definition
    definition['resources'] = dict(definition['resources'], display=display)
    part = synthetic_part()
    gui = gui or gui_part()
    sections = [(b'DESC', descriptors.encode_desc(definition, artwork=artwork, voice=VOICE)),
                (b'REQS', container.encode_reqs(part['requests'], gui=[(xymod.DISPLAY_STATE, 12, 4)] if state else [])),
                (b'AUDP', container.encode_part(part)),
                (b'GUIP', container.encode_part(gui), *([guip_word] if guip_word is not None else []))]
    return container.pack(container.manifest('sift', 'Sift', needs=['memory.shared'], **header), sections, flags=xymod.HAS_GUI_PART)


def refused(data, at=0x8d110000, end=0x8d200000, line='sift'):
    try:
        reference_loader.place(data, at, end, EXPORTS, line)
    except xymod.Refused as error:
        return error.reason
    return 0



def numbered(id, n, display='stock'):
    """A loaded machine with layout numbers `n`, as tooling/native/loaded.py state_entry takes it."""
    kind = 'player' if 'player' in n else 'effect' if 'effect' in n else 'sample' if n['page'] in (2, 7) else 'synth'
    return SimpleNamespace(id=id, kind=kind, display=display, identity=n)


class File(unittest.TestCase):
    def test_round_trip(self):
        content = {'display/sift.svg': b'<svg/>', 'presets/sift/a.json': b'{}\n'}
        data = packing.with_content(synthetic_file(), content)
        fields = container.unpack(data)
        m = fields['manifest']
        self.assertEqual((m['id'], m['name'], m['kind'], m['device'], 'os' in m, m['imports'], fields['standard']),
                         ('sift', 'Sift', 'synth', 'op-xy', False, {'open-xy': '1.0'}, 4))
        self.assertEqual(m['content'], [{'path': 'display/sift.svg', 'bytes': 6}, {'path': 'presets/sift/a.json', 'bytes': 3}])
        self.assertEqual([t for t, *_ in fields['sections']], [b'DESC', b'REQS', b'AUDP', b'CONT'])
        sections = {t: (d, w) for t, d, w in fields['sections']}
        self.assertEqual(container.decode_cont(sections[b'CONT'][0]), content)
        self.assertEqual((sections[b'AUDP'][1], sections[b'CONT'][1]), (xymod.CRITICAL | xymod.FOR_AUDIO | 0x100, 0x100))
        self.assertEqual(container.pack(sections=fields.pop('sections'), **fields), data)
        # The head: 32 bytes; the CRC at 12, so the first 16 bytes keep their meaning.
        self.assertEqual(xymod.HEADER.size, 32)
        magic, standard, head, size, crc, count, flags, at, n, zero = xymod.HEADER.unpack_from(data)
        self.assertEqual((magic, standard, head, size, count, zero), (b'XYMD', 4, 32, len(data), 5, 0))
        self.assertEqual(crc, zlib.crc32(data[:12] + bytes(4) + data[16:]))
        self.assertEqual(json.loads(data[at:at + n]), m)
        self.assertEqual(at % 16, 0)
        for _tag, offset, _length, _word in (xymod.SECTION.unpack_from(data, 32 + 16 * k) for k in range(count)):
            self.assertEqual(offset % 16, 0)

    def test_a_base_without_an_export_refuses_the_file_that_imports_it(self):
        # A build without an export's service binds it to kit_missing (None here): the file that imports it is refused
        # before anything of it runs (32), and one that doesn't loads.
        for name, refused in (('_memset', True), ('sdk_track_octaves', False)):
            exports = list(EXPORTS)
            exports[xymod.EXPORT_NAMES.index(name)] = None
            with self.subTest(name):
                if refused:
                    with self.assertRaises(xymod.Refused) as caught:
                        reference_loader.place(synthetic_file(), 0x8d110000, 0x8d200000, exports, 'sift')
                    self.assertEqual(caught.exception.reason, 32)
                else:
                    reference_loader.place(synthetic_file(), 0x8d110000, 0x8d200000, exports, 'sift')
        # Each import in order, as the device checks them: the first one wrong decides.
        exports, memset = list(EXPORTS), xymod.EXPORT_NAMES.index('_memset')
        exports[memset] = None
        for imports, reason in (((memset, len(exports)), 32), ((len(exports), memset), 16)):
            part = synthetic_part(imports=imports, fixups=[])
            with self.subTest(imports=imports), self.assertRaises(xymod.Refused) as caught:
                reference_loader.place(synthetic_file(part), 0x8d110000, 0x8d200000, exports, 'sift')
            self.assertEqual(caught.exception.reason, reason)
        self.assertEqual((xymod.REASONS[32], xymod.WHY[32], xymod.MESSAGES[32]),
                         ('export not in this base', 'missing-export', 'not in this Open-XY'))
        # The device names a missing service export in its refusal, in its 31 characters.
        names = [loader_source.short_export(n) for n in xymod.EXPORT_NAMES if n in xymod.EXPORTS['services']]
        self.assertTrue(all(0 < len(n) <= 31 for n in names))
        self.assertIn('platform::player_state', names)
        text = loadable_source.unit()
        self.assertIn('if (kExports[ordinal] == reinterpret_cast<const void*>(&kitMissing)) {', text)
        self.assertIn('kResting = 64, kLeaving = 65;', (loadable_source.FOLDER / 'LoadWanted.hpp').read_text(encoding='utf-8'))

    def test_lfo_pool_waits_for_gui_verdict(self):
        # The audio role may accept Four LFOs while the GUI cannot allocate its room.
        loader = loadable_source.unit()
        finish = 'multi_lfo::filesReady();'
        self.assertEqual(loader.count(finish), 1)
        compare = loader.split('void compare() {', 1)[1].split('\n}', 1)[0]
        self.assertLess(compare.index('giveBack(s);'), compare.index(finish))

    def test_reference_loader_binds_each_base(self):
        placed = reference_loader.place(synthetic_file(), 0x8d10fff1, 0x8d200000, EXPORTS, 'sift')
        at, image = placed['at'], placed['image']
        self.assertEqual(at, 0x8d110000)
        # part image 24 + bss 32 = 56; voices at 0x8d110038 (8-aligned), 40 bytes; shared at 0x8d110060
        self.assertEqual(placed['blocks'], [(0x8d110038, 40, xymod.VOICES), (0x8d110060, 64, xymod.SHARED)])
        self.assertEqual(placed['end'], 0x8d1100a0)
        self.assertEqual(struct.unpack_from('<I', image, 0)[0], at + 8)
        self.assertEqual(struct.unpack_from('<HH', image, 4), (0x0070, 0x8d11))
        memset = EXPORTS[xymod.EXPORT_NAMES.index('_memset')]
        self.assertEqual(struct.unpack_from('<I', image, 8)[0], memset)
        self.assertEqual(part_link.call_target(image, 12, at), memset)
        self.assertEqual(part_link.call_target(image, 16, at), at + 20)
        self.assertEqual((placed['entries'], placed['name'], placed['record_flag']), ([at, at + 16], 'Sift', 0))

    def test_refusals(self):
        good = synthetic_file()
        self.assertEqual(refused(good), 0)
        for os, reason in ((['1.2.1'], 0), (['1.2.6', '1.2.1'], 0), (['1.2.6'], 9), ([], 9), ('1.2.1', 9), (None, 9)):
            self.assertEqual(refused(synthetic_file(os=os)), reason, os)
        bad_crc = bytearray(good)
        bad_crc[-1] ^= 1
        version = lambda major, minor: {'imports': {'open-xy': f'{major}.{minor}'}}
        cases = {
            2: good[:20], 3: good[:-4], 4: bytes(bad_crc), 5: synthetic_file(standard=5),
            6: synthetic_file(**version(xymod.ABI_MAJOR + 1, 0)), 7: synthetic_file(**version(xymod.ABI_MAJOR, xymod.ABI_MINOR + 1)),
            8: synthetic_file(device='op-z'), 9: synthetic_file(os=['1.2.5']), 10: synthetic_file(kind='controller'),
            11: synthetic_file(id='karplus'), 12: synthetic_file(drop=(b'REQS',)),
            13: synthetic_file(synthetic_part() | dict(align=16)),
            14: synthetic_file(synthetic_part([(22, xymod.WORD, xymod.BASE_PART, 0, 0)])),
            16: synthetic_file(synthetic_part(imports=[len(xymod.EXPORT_NAMES)])),
            20: synthetic_file(extra=[(b'XTRA', b'', xymod.CRITICAL | 0x100)]),
            21: synthetic_file(need=('memory.shared', 'ui.shift-row')),
            27: synthetic_file(imports={'open-xy': f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}', 'opxy.params': '2'}),
        }
        for reason, data in cases.items():
            self.assertEqual(refused(data), reason, xymod.REASONS[reason])
        with mock.patch.object(xymod, 'ABI_MINOR', 5):  # any older minor loads, no newer one
            self.assertEqual([refused(synthetic_file(**version(xymod.ABI_MAJOR, minor))) for minor in (0, 4, 5, 6, 10)], [0, 0, 0, 7, 7])
        self.assertEqual([refused(synthetic_file(**version(1, minor))) for minor in (0, 1)], [0, 0])  # packed for 1.0, 1.1
        self.assertEqual(refused(synthetic_file(schema_version=2)), 5)
        # The kind in the head, which the loader numbers a mod by, must be the manifest's.
        other_code = bytearray(good)
        struct.pack_into('<I', other_code, 28, 9)
        struct.pack_into('<I', other_code, 12, zlib.crc32(other_code[:12] + bytes(4) + other_code[16:]))
        self.assertEqual(refused(bytes(other_code)), 10)
        self.assertEqual(refused(synthetic_file(name='')), 12)
        # The part, its blocks (0xa0 bytes) and a veneer's room for its one call out (10 bytes).
        self.assertEqual(refused(good, end=0x8d110000 + 0xaa), 0)
        self.assertEqual(refused(good, end=0x8d110000 + 0xa9), 17)  # the heap block would be too small
        self.assertEqual(refused(synthetic_file(synthetic_part([(0, xymod.WORD, xymod.BASE_REQUEST, 2, 0)]))), 14)
        self.assertEqual(refused(synthetic_file(synthetic_part([(0, xymod.WORD, xymod.BASE_PART, 0, 999)]))), 14)
        self.assertEqual(refused(synthetic_file(synthetic_part([(0, xymod.CALL, xymod.BASE_PART, 0, 0)]))), 14)
        # Evolution: an unknown non-critical section, or a known one at a newer major, is skipped;
        # a critical one at a newer major refuses; records may grow (size-prefixed).
        self.assertEqual(refused(synthetic_file(extra=[(b'XTRA', b'1234', 0x100)])), 0)
        self.assertEqual(refused(synthetic_file(drop=(b'CONT',), extra=[(b'CONT', b'', 0x200)])), 0)
        self.assertEqual(refused(synthetic_file(drop=(b'CONT',), extra=[(b'CONT', b'', xymod.CRITICAL | 0x200)])), 20)
        self.assertEqual(refused(synthetic_file(drop=(b'DESC',), extra=[(b'DESC', b'', xymod.CRITICAL | 0x200)])), 20)
        part = synthetic_part()
        grown = container.encode_part(part)
        image = grown[xymod.PART.size + 8:]
        grown = struct.pack('<8I', 24, 32, 32, 40, 2, 1, 0, 16) + bytes(8) + struct.pack('<2I', 0, 16) + image[:24] + \
            struct.pack('<I', part['imports'][0])
        self.assertEqual(refused(synthetic_file(drop=(b'AUDP',), extra=[(b'AUDP', grown)])), 0)
        reqs = struct.pack('<2I', 2, 20) + xymod.REQUEST.pack(1, 1, 0, 40, 8, 0) + bytes(4) + xymod.REQUEST.pack(1, 2, 0, 64, 4, 0) + bytes(4)
        self.assertEqual(refused(synthetic_file(drop=(b'REQS',), extra=[(b'REQS', reqs)])), 0)

    def test_the_reference_loader_refuses_in_the_runtimes_order(self):
        part = container.encode_part(synthetic_part())
        requests = container.encode_reqs([(xymod.VOICES, (1 << 28) - 4, 4)] * 4)
        self.assertEqual(refused(synthetic_file(drop=(b'REQS',), extra=[(b'REQS', requests)]), end=1 << 32), 13)  # 1 GiB and more
        both = dict(drop=(b'DESC', b'AUDP'), extra=[(b'DESC', bytes(8)), (b'AUDP', part[:-4])])
        self.assertEqual(refused(synthetic_file(**both)), 13)  # the audio part's head before the descriptor
        # An empty section shares no byte with another.
        self.assertEqual(refused(synthetic_file(extra=[(b'NONE', b'')])), 0)

    def test_the_audio_parts_first_entry_is_a_whole_aligned_table(self):
        self.assertEqual(refused(synthetic_file()), 0)
        for entry in (2, 8, 22):  # not on a word, past the image with its five words, both
            with self.subTest(entry=entry):
                self.assertEqual(refused(synthetic_file(dict(synthetic_part(), entries=[entry, 16]))), 13)

    def test_call_reach(self):
        image = bytearray(struct.pack('<HH', 0xe200, 0))
        self.assertTrue(part_link.encode_call(image, 0, 0x01000000, 0x01000000 + (1 << 24) - 2))
        self.assertEqual(part_link.call_target(image, 0, 0x01000000), 0x01000000 + (1 << 24) - 2)
        self.assertFalse(part_link.encode_call(image, 0, 0x01000000, 0x01000000 + (1 << 24)))
        self.assertFalse(part_link.encode_call(bytearray(4), 0, 0, 2))


@unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
class LinkedPart(unittest.TestCase):
    """link_part on assembled parts: what it records of each symbol a part uses."""

    @staticmethod
    def link(source, address=part_link.SYNTHETIC_LINK_ADDRESS, **given):
        """The part linked from `source`, whose entry is `_entry`, and it placed against other exports."""
        bin_ = blackfin_compiler().parent
        tools = {'ld': bin_ / 'bfin-elf-ld', 'as': bin_ / 'bfin-elf-as'}
        execute = lambda args: subprocess.run([str(a) for a in args], check=True, capture_output=True, text=True, timeout=60)
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'part.s').write_text(source, encoding='utf-8')
            execute([tools['as'], '-mcpu=bf707', '-o', folder / 'part.o', folder / 'part.s'])
            symbols, _exports = part_link.write_exports_object(folder, tools, execute)
            return part_link.link_part(folder, tools, execute, 'part', [folder / 'part.o'], symbols, address, 0x10000, ['_entry'],
                                       **given)

    def test_code_that_holds_an_address_in_the_chips_memory_is_refused(self):
        def body(code):
            return f'.text\n.global _entry\n.type _entry, STT_FUNC\n_entry:\n    R0 = 0;\n    {code}\n    RTS;\n'
        for code, at, value in (('P2.H = 0x0803; P2.L = 0xb9c4;', 6, '0x0803b9c4'), ('R0.L = 0x2c00; R1 = R0; R0.H = 0x1190;', 8, '0x11902c00'),
                                ('P1 = 0x11b01dc0;', 2, '0x11b01dc0'), ('.hword 0xd800, 0x1190, 0x3400, 0; /* R0 = [0x11903400] */', 2, '0x11903400'),
                                ('R3.H = 0x1190; R3.L = 0x3400; R4 = R3; R3.L = 0x3500;', 6, '0x11903400'),
                                ('P1 = 0x04021ac0;', 2, '0x04021ac0, an address in the chip.s boot ROM'),
                                # As a compiler makes them: a filling low half, a shifted number, and indexed addresses.
                                ('R0 = 16 (X); R0.H = 0x11b0;', 4, '0x11b00010'), ('R0 = 281 (X); R0 <<= 20;', 6, '0x11900000'),
                                ('P1.H = 0x046c; P1.L = 0x0752; P2 = R0; P2 = (P2 + P1) << 2;', 12, '0x11b01d48'),
                                ('P1.H = 0x0464; P1.L = 0; P0 = P2 + (P1 << 2);', 10, '0x11900000')):
            with self.subTest(code=code), self.assertRaisesRegex(ValueError, f'part: _entry\\+{at:#x} holds the number {value}'):
                self.link(body(code))
        for routine in native.config()['boot_rom']['routines'].values():
            self.assertTrue(rom_float.ROM_ROUTINES[0] <= int(routine['address'], 16) < rom_float.ROM_ROUTINES[1], routine)
        # An import, numbers of a sound (2^26, 2^27, and a Q31 one just past the chip's code memory) and any number in data.
        part = self.link(body('P2.H = stock_0803b9c4; P2.L = stock_0803b9c4; R1.H = 0x0800; R1.L = 0xffff; R2.H = 0x11a7; R2.L = 0xb960; R3.H = 0x0400; R3.L = 0;') +
                         '.data\n    .long 0x11902c00\n')
        self.assertEqual([xymod.EXPORT_NAMES[i] for i in part['imports']], ['stock_0803b9c4'])

    def test_an_address_past_an_import_stays_that_import(self):
        # Stock data 8 bytes apart: one's third word is not the other.
        first, second = 'stock_84eb3dd4', 'stock_84eb3ddc'
        part = self.link(f'''.text
.global _entry
_entry:
    P0.L = {first} + 8;
    P0.H = {first} + 8;
    CALL _memset;
    RTS;
.data
    .long {second}, {first} + 0x20
''')
        self.assertEqual([xymod.EXPORT_NAMES[i] for i in part['imports']], [first, '_memset', second])
        self.assertEqual(sorted((base, xymod.EXPORT_NAMES[part['imports'][index]], addend)
                                for _at, _kind, base, index, addend in part['fixups']),
                         sorted([(xymod.BASE_IMPORT, first, 8)] * 2 + [(xymod.BASE_IMPORT, first, 0x20), (xymod.BASE_IMPORT, second, 0),
                                                                       (xymod.BASE_IMPORT, '_memset', 0)]))
        exports = list(EXPORTS)
        exports[xymod.EXPORT_NAMES.index(first)], exports[xymod.EXPORT_NAMES.index(second)] = 0x91000000, 0x92000000
        placed = reference_loader.place_part(container.encode_part(part), 0x8d110000, 0x8d200000, exports, [], 1)
        self.assertEqual(struct.unpack_from('<2I', placed['image'], len(placed['image']) - 8), (0x92000000, 0x91000020))


class L2Part(unittest.TestCase):
    """L2PL: a part's on-chip-loader blob, made part-relative from its link and resolved where the part is placed."""
    LINKED, IMAGE = 0x8d300000, 0x2000

    def blob(self, veneers):
        # finalize's shape: 0x100 code bytes, then a veneer per target (P2.H, hi, P2.L, lo, JUMP (P2)).
        patches = [(0x10, 0xe300), (0x12, 0x40)]
        for n, target in enumerate(veneers):
            at = 0x100 + 10 * n
            patches += [(at, 0xe14a), (at + 2, target >> 16), (at + 4, 0xe10a), (at + 6, target & 0xffff),
                        (at + 8, 0x0052)]
        return dict(bytes=0x140, code_bytes=0x100, veneers=len(veneers), patches=sorted(patches),
                    segments=[(self.LINKED + 0x40, 0x100, 0), (self.LINKED + 0x1800, 0x20, 0x120)],
                    entries=[(self.LINKED + 0x1900, self.LINKED + 0x60, 0x20)], addresses=[(0x30, 1, 0x120)])

    def test_resolved_where_the_part_is_placed(self):
        stock, inside = 0x8d4dd728, self.LINKED + 0x800   # a veneer to stock, one into the part's DDR code
        data = container.encode_l2pl(self.blob([stock, inside]), self.LINKED, self.IMAGE)
        placed = 0x8c0e1ca0
        got = container.decode_l2pl(data, placed)
        self.assertEqual(got['segments'], [(placed + 0x40, 0x100, 0), (placed + 0x1800, 0x20, 0x120)])
        self.assertEqual(got['entries'], [(placed + 0x1900, placed + 0x60, 0x20)])
        self.assertEqual(got['addresses'], [(0x30, 1, 0x120)])
        want = dict(self.blob([stock, placed + 0x800])['patches'])
        self.assertEqual(dict(got['patches']), want)
        # Placed where it was linked, it is the blob finalize made.
        same = container.decode_l2pl(data, self.LINKED)
        self.assertEqual(same['patches'], self.blob([stock, inside])['patches'])

    def test_refused(self):
        blob = self.blob([])
        blob['segments'] = [(self.LINKED + self.IMAGE - 0x10, 0x20, 0)]
        with self.assertRaises(ValueError):
            container.encode_l2pl(blob, self.LINKED, self.IMAGE)
        blob = self.blob([])
        blob['entries'] = [(self.LINKED - 4, self.LINKED, 0)]
        with self.assertRaises(ValueError):
            container.encode_l2pl(blob, self.LINKED, self.IMAGE)

    def test_export_veneers_relocate_to_any_base_export_table(self):
        udiv = xymod.EXPORT_NAMES.index('___udivsi3')
        memset = xymod.EXPORT_NAMES.index('_memset')
        inside = self.LINKED + 0x800
        blob = self.blob([EXPORTS[udiv], inside, EXPORTS[memset]])
        data = container.encode_l2pl(blob, self.LINKED, self.IMAGE, exports=EXPORTS)
        base_a = [0x8d100200 + 0x20 * k for k in range(len(xymod.EXPORT_NAMES))]
        base_b = [0x8d520400 + 0x40 * k for k in range(len(xymod.EXPORT_NAMES))]
        for placed, base in ((0x8c0e1ca0, base_a), (0x8c240080, base_b)):
            got = container.decode_l2pl(data, placed, exports=base)
            want = dict(self.blob([base[udiv], placed + 0x800, base[memset]])['patches'])
            self.assertEqual(dict(got['patches']), want)
        # Unknown external veneer target (neither inside part nor in exports) is refused.
        with self.assertRaisesRegex(ValueError, 'outside the part and export table'):
            container.encode_l2pl(self.blob([0x8d999998]), self.LINKED, self.IMAGE, exports=EXPORTS)
        # Export veneer halves require an export table and valid ordinals/lengths.
        with self.assertRaisesRegex(ValueError, 'require an export table'):
            container.decode_l2pl(data, 0x8c0e1ca0)
        with self.assertRaisesRegex(ValueError, 'out of range'):
            container.decode_l2pl(data, 0x8c0e1ca0, exports=base_a[:memset])
        with self.assertRaisesRegex(ValueError, 'truncated export veneer count'):
            container.decode_l2pl(container.encode_l2pl(self.blob([inside]), self.LINKED, self.IMAGE, exports=EXPORTS) + b'\x01\x00',
                                  0x8c0e1ca0, exports=base_a)
        with self.assertRaisesRegex(ValueError, 'bad export veneer table length'):
            container.decode_l2pl(data[:-4], 0x8c0e1ca0, exports=base_a)
        with self.assertRaisesRegex(ValueError, 'bad export veneer table length'):
            container.decode_l2pl(data + bytes(4), 0x8c0e1ca0, exports=base_a)

    def test_runtime_reads_it(self):
        text = loadable_source.unit()
        prepare = text[text.index('u32 l2Prepare('):text.index('// The display record\'s flags')]
        # The record's own length, export veneer relocation, every part offset inside the image, blob numbered by slot.
        self.assertIn('const u32 base = 24 + 12 * (segments + entries + addresses + halves) + 8 * patches;', prepare)
        self.assertIn('if (high > 1 || ordinal >= kExportCount)', prepare)
        self.assertIn('value(static_cast<const char*>(kExports[ordinal]))', prepare)
        self.assertIn('*b = {s.number, s.effect ? 1u : 0u, get32(d)', prepare)
        self.assertEqual(xymod.KNOWN[b'L2PL'], (1, 1, False, xymod.FOR_AUDIO))
        self.assertIn('"L2PL"', text)


class GuiPart(unittest.TestCase):
    def test_round_trip(self):
        data = gui_file()
        fields = container.unpack(data)
        self.assertEqual(fields['flags'], xymod.HAS_GUI_PART)
        sections = {t: (d, w) for t, d, w in fields['sections']}
        self.assertEqual(sections[b'GUIP'], (container.encode_part(gui_part()), xymod.FOR_GUI | 0x100))  # 1.0, not required
        self.assertEqual(sections[b'DESC'][1], xymod.CRITICAL | xymod.FOR_AUDIO | xymod.FOR_GUI | 0x105)  # DESC 1.5: the captions
        display = descriptors.decode_desc(sections[b'DESC'][0])['display']
        self.assertEqual({k: display[k] for k in descriptors.DISPLAY_LIMITS}, {k: DISPLAY[k] for k in descriptors.DISPLAY_LIMITS})
        self.assertEqual((display['stem'], display['asset'], display['frame_bytes']), ('sift', 'sift.svg', 20 + 56 + 36 + 32))
        self.assertEqual(container.pack(sections=fields.pop('sections'), **fields), data)
        plain = container.unpack(packing.without_gui(data, 'plain', 'Plain'))
        self.assertEqual((plain['manifest']['id'], plain['manifest']['name'], plain['flags']), ('plain', 'Plain', 0))
        self.assertNotIn(b'GUIP', [t for t, *_ in plain['sections']])

    def test_reference_loader_places_the_gui_part(self):
        data = gui_file()
        placed = reference_loader.place_gui(data, 0x8d110001, 0x8d200000, EXPORTS, 'sift')
        desc = dict((t, d) for t, d, _w in container.unpack(data)['sections'])[b'DESC']
        self.assertEqual((placed['display'], placed['why'], placed['desc_at']), ('part', 0, 0x8d110004))
        part = placed['part']
        at = -(-(0x8d110004 + len(desc)) // 32) * 32
        self.assertEqual(part['at'], at)
        self.assertEqual(part['entries'], [at, at + 4, at + 8])
        self.assertEqual(struct.unpack_from('<I', part['image'], 0)[0], at + 12)
        self.assertEqual(part_link.call_target(part['image'], 8, at), EXPORTS[xymod.EXPORT_NAMES.index('___divsi3')])
        self.assertEqual(placed['state'], at + 16 + 8)  # after image and bss
        self.assertEqual(part['blocks'], [(at + 24, 12, xymod.DISPLAY_STATE)])
        size = descriptors.renderer_bytes(DISPLAY) + descriptors.frame_bytes(DISPLAY)
        self.assertEqual(placed['renderer'], (at + 36, size))
        self.assertEqual((placed['end'], placed['gui_bytes']), (at + 36 + size, 36 + size))
        # The audio role places the same file's audio part as before.
        self.assertEqual(reference_loader.place(data, 0x8d110000, 0x8d200000, EXPORTS, 'sift')['at'], 0x8d110000)

    def test_affine_counted_and_quadratic_displays_place_their_gui_parts(self):
        counted = dict(DISPLAY, paths=1, points=16, nodes=63, texts=8, palette=15,
                       affine=1, countedPaths=1, fullCanvas=1)
        quadratic = dict(DISPLAY, paths=7, points=0, nodes=19, texts=8, palette=1,
                         affine=1, quadratic=1, commands=18)
        for display in (counted, quadratic):
            with self.subTest(display=display):
                data = gui_file(display=display)
                desc = {tag: body for tag, body, _word in container.unpack(data)['sections']}[b'DESC']
                budget, why = descriptors.display_of(desc)
                self.assertEqual(why, 0)
                self.assertEqual({key: budget[key] for key in budget.keys() & display.keys()},
                                 {key: value for key, value in display.items() if key not in ('stateBytes', 'stateAlignment')})
                placed = reference_loader.place_gui(data, 0x8D110000, 0x8D200000, EXPORTS, 'sift')
                self.assertEqual(placed['display'], 'part')
                self.assertEqual(placed['renderer'][1], descriptors.renderer_bytes(display) + descriptors.frame_bytes(display))

    def test_a_synth_uses_parts_unless_they_cannot_hold_what_it_declares(self):
        display = dict(DISPLAY, affine=1)
        for resources, whole in (({}, False), ({'display': display}, False), ({'trackControl': True}, False),
                                 ({'display': dict(display, openPaths=1)}, True),  # an option the base does not draw
                                 ({'display': dict(display, audioTransport=1)}, True), ({'trackStage': 48}, True)):
            with self.subTest(resources=resources):
                m = machine(resources=resources)
                m.loadable = 1
                eligible.check_machines([m])
                self.assertEqual((eligible.whole(m), eligible.in_parts(m)), (whole, not whole))

    def test_fallbacks(self):
        def why(data, end=0x8d200000):
            return reference_loader.place_gui(data, 0x8d110000, end, EXPORTS, 'sift')['why']
        no_part = packing.without_gui(gui_file())
        self.assertEqual(why(no_part), 1)
        self.assertEqual(why(gui_file(guip_word=0x200)), 1)  # a newer GUIP major: skipped, not refused
        self.assertEqual(why(gui_file(artwork=None)), 2)  # no display record
        self.assertEqual(why(gui_file(display=dict(DISPLAY, paths=5))), 3)  # beyond the SDK's budget
        self.assertEqual(why(gui_file(state=False)), 4)
        self.assertEqual(why(gui_file(gui_part(align=16))), 13)
        self.assertEqual(why(gui_file(gui_part(entries=[0]))), 13)  # two entries at least
        self.assertEqual(why(gui_file(gui_part([(14, xymod.WORD, xymod.BASE_PART, 0, 0)]))), 14)
        self.assertEqual(why(gui_file(gui_part(imports=[len(xymod.EXPORT_NAMES)]))), 16)  # needs a newer export table
        data = gui_file()
        full = reference_loader.place_gui(data, 0x8d110000, 0x8d200000, EXPORTS, 'sift')['end'] - 0x8d110000
        self.assertEqual(why(data, 0x8d110000 + -(-full // 32) * 32 + len(data)), 0)
        self.assertEqual(why(data, 0x8d110000 + -(-full // 32) * 32 + len(data) - 4), 17)
        # Every fallback still registers the machine from its descriptor (no Refused); a
        # damaged file is refused and shows its failure page.
        bad = bytearray(data)
        bad[-8] ^= 1
        with self.assertRaises(xymod.Refused) as refusal:
            reference_loader.place_gui(bytes(bad), 0x8d110000, 0x8d200000, EXPORTS, 'sift')
        self.assertEqual(refusal.exception.reason, 4)
        # A runtime that does not read GUIP (test 9's) skips it: the section is not critical.
        reads = reference_loader.READS
        try:
            reference_loader.READS = {t: m for t, m in reads.items() if t != b'GUIP'}
            self.assertEqual(reference_loader.place_gui(data, 0x8d110000, 0x8d200000, EXPORTS, 'sift')['why'], 1)
            self.assertEqual(refused(data), 0)
        finally:
            reference_loader.READS = reads
        # The old reader's DESC checks (1.1, a 32-byte head) still pass on a 1.2 descriptor.
        desc = dict((t, d) for t, d, _w in container.unpack(data)['sections'])[b'DESC']
        self.assertTrue(descriptors.desc_valid(desc))
        self.assertEqual(descriptors.DESC_HEAD.unpack_from(desc)[5], descriptors.DESC_HEAD.size + descriptors.DESC_TAIL.size + descriptors.DESC_MORE.size)


class Contract(unittest.TestCase):
    """The contract's files (tooling/contract.py)."""
    POOLS = (dict(engine=list(range(63, 256)), effect=[1, 8, 34, 35], player=[6, 7, 8], page=list(range(82, 255))),
             dict(engine={35, 63, 64}, effect={35}, player={6}, page={82}))

    def test_settings_next_start_and_state(self):
        from tooling import contract as C
        settings = b'{"schema": "open-xy.settings", "schema_version": 1, "modules": {"zeta": {"enabled": true}, ' \
                   b'"b": {"enabled": false}, "a": {"enabled": true}}, "options": {"x": 1}}'
        self.assertEqual(C.settings(settings), (['a', 'zeta'], {'x': 1}, C.OK))
        self.assertEqual(C.settings(None)[2], C.MISSING)
        self.assertEqual(C.settings(settings.replace(b'"schema_version": 1', b'"schema_version": 2'))[:2], ([], {}))
        self.assertEqual(C.settings(b'{"a": 1, "a": 2}')[2], C.INVALID)  # a key given twice
        self.assertEqual(C.next_start(b'{"schema": "open-xy.next-start", "schema_version": 1, "no_modules": true}'),
                         (True, C.OK))
        self.assertEqual(C.next_start(b'{"schema": "open-xy.next-start", "schema_version": 9}'), (True, C.TOO_NEW))
        self.assertEqual(C.next_start(b'nonsense'), (False, C.INVALID))
        state = C.write_state({'karplus': (191, 251)}, {'weave': (0x9f3a12bc, 'crashed')})
        self.assertEqual(C.state(state), ({'karplus': C.Numbers(191, 251)}, {'weave': (0x9f3a12bc, 'crashed')}, C.OK))
        clash = C.write_state({'a': (100, 100), 'b': (100, 101)}, {})
        self.assertEqual(C.state(clash), ({}, {}, C.INVALID))  # a number held twice is damage, never resolved here
        self.assertEqual(C.salvage(clash), {'a': C.Numbers(100, 100)})  # what can be read stays registered, silent
        self.assertEqual(C.salvage(state[:-9]), {'karplus': C.Numbers(191, 251)})
        self.assertEqual(C.salvage(b'nonsense'), {})

    # A file of this version with what a later one may add: fields, forms of an entry, and names.
    LATER = b'''{ "later" : {"a": [1, 2.50]}, "schema":"open-xy.state","schema_version":1,
 "skipped":{"zeta":{"sha256":"77","reason":"crashed"}, "off":{"crc32":"00000001","reason":"crashed", "at":3},"fxb":"too-big"},
 "numbers":{"zed": {"kit":100, "page" :101,"more":[{"b":120}]},"mine":{"engine":90,"page":91, "seen" : "\\u00e9\xc3\xa9 7","second":92},
  "Its Name":5,"a":{"engine":93,"effect":8,"page":94},"off":{"effect":1,"page":95}},"next":null}'''

    def test_what_a_later_version_adds_is_kept(self):
        from tooling import contract as C
        numbers, skipped, how = C.state(self.LATER)
        self.assertEqual((numbers, skipped, how), ({'mine': C.Numbers(90, 91), 'off': C.Numbers(1, 95, 'effect')}, {'off': (1, 'crashed')}, C.OK))
        kept = C.kept(self.LATER)
        # Every number there may be a mod's; the 7 in a text, 2.50 and the 1 outside "numbers" are none.
        self.assertEqual(kept, C.Kept(frozenset({'zed', 'a'}), frozenset({100, 101, 120, 92, 5, 93, 8, 94})))
        pools = dict(self.POOLS[0], engine=[90, 92, 93, 100, 102], effect=[1, 8, 34], page=[91, 94, 101, 103, 104, 105])
        given = C.assign(['a', 'fxa', 'fxb', 'new', 'zed'], numbers, pools, self.POOLS[1], {'fxa': 'effect', 'fxb': 'effect'}, kept=kept)
        self.assertEqual({id: n.number for id, n in given.items()}, {'fxa': 34, 'new': 102})  # fxb: no effect number is left
        # A fixed machine gets its own all the same: no other is ever given that.
        own = C.assign(['new'], numbers, pools, self.POOLS[1], fixed={'new': C.Numbers(100, 101)}, kept=kept)
        self.assertEqual(own, {'new': C.Numbers(100, 101)})
        written = C.write_state({**numbers, 'new': (102, 103)}, {**skipped, 'zeta': (9, 'crashed')}, self.LATER)
        self.assertEqual(written.decode(), '''{"schema": "open-xy.state", "schema_version": 1,
"numbers": {
  "mine": {"engine": 90, "page": 91, "seen" : "\\u00e9é 7", "second":92},
  "new": {"engine": 102, "page": 103},
  "off": {"effect": 1, "page": 95},
  "zed": {"kit":100, "page" :101,"more":[{"b":120}]},
  "Its Name":5,
  "a":{"engine":93,"effect":8,"page":94}
},
"skipped": {
  "off": {"crc32": "00000001", "reason": "crashed", "at":3},
  "zeta": {"crc32": "00000009", "reason": "crashed", "sha256":"77"},
  "fxb":"too-big"
},
"later" : {"a": [1, 2.50]},
"next":null}
''')
        self.assertEqual(C.write_state(*C.state(written)[:2], written), written)
        # A seed keeps it too, and gives none of its numbers.
        seeded = C.seed(self.LATER, {'a': (110, 110), 'b': (100, 111), 'c': (93, 112), 'd': (113, 113)})
        self.assertEqual(set(C.state(seeded)[0]), {'mine', 'off', 'd'})
        self.assertEqual(C.kept(seeded), kept)

    def test_a_mod_gets_a_number_when_no_page_is_free(self):
        from tooling import contract as C
        pools, taken = dict(self.POOLS[0], effect=[1, 8], page=[83, 84]), self.POOLS[1]
        full = {'x': C.Numbers(90, 83), 'y': C.Numbers(1, 84, 'effect')}
        new = C.assign(['new'], full, pools, taken)
        self.assertEqual((list(new), new['new'].page), (['new'], None))
        written = C.write_state({**full, **new}, {})
        self.assertIn(f'  "new": {{"engine": {new["new"].number}}},\n'.encode(), written)
        self.assertEqual(C.state(written), ({**full, **new}, {}, C.OK))
        self.assertEqual(C.assign(['new'], {**full, **new}, pools, taken), {})
        # It takes a page once one is free, and an effect the site's reserved number when no other is left.
        del full['x']
        self.assertEqual(C.assign(['new'], {**full, **new}, pools, taken), {'new': new['new']._replace(page=83)})
        self.assertEqual(C.assign(['fx'], full, pools, taken, {'fx': 'effect'}, reserved={'effect': {8}})['fx'].number, 8)

    def test_what_a_later_version_adds_is_not_mistaken_for_damage(self):
        from tooling import contract as C
        for old, new in ((b'"page" :101', b'"page" :256'), (b'"kit":100', b'"engine":"100"'), (b'"engine":93', b'"engine":0'),
                         (b'"page":95', b'"page":91'), (b'"effect":1,', b'"effect":90,'), (b'"00000001"', b'"0000001"'),
                         (b'"sha256":"77"', b'"crc32":77'), (b'"kit":100,', b'"kit":100,"kit":100,'), (b'"next":null}', b'"next":null'),
                         (b'"numbers":', b'"numbers":[],"other":')):
            with self.subTest(new=new):
                damaged = self.LATER.replace(old, new)
                self.assertNotEqual(damaged, self.LATER)
                self.assertEqual(C.state(damaged), ({}, {}, C.INVALID))
                self.assertIsNone(C.seed(damaged, {'d': (113, 113)}))
        # A later schema_version may change what a field can have: what can be read counts, and the file isn't damaged.
        newer = self.LATER.replace(b'"schema_version":1', b'"schema_version":2').replace(b'"page":95', b'"page":1000')
        self.assertEqual(C.state(newer), ({'mine': C.Numbers(90, 91)}, {'off': (1, 'crashed')}, C.TOO_NEW))

    def test_numbers_are_held_for_good(self):
        from tooling import contract as C
        given = C.assign(['karplus', 'zeta'], {}, *self.POOLS)
        self.assertEqual(given['karplus'][0], 63 + (C.fnv1a('karplus') % 193) if 63 + (C.fnv1a('karplus') % 193) > 64
                         else given['karplus'][0])
        again = C.assign(['karplus', 'zeta', 'new'], given, *self.POOLS)
        self.assertEqual(set(again), {'new'})  # held numbers are never given again
        self.assertNotIn(again['new'][0], {n.number for n in given.values()} | {63, 64})
        # A seed adds a layout's numbers without renumbering what the device holds.
        held = C.write_state({'karplus': (100, 100)}, {})
        seeded = C.state(C.seed(held, {'karplus': (200, 200), 'sift': (100, 101), 'tide': (150, 150)}))[0]
        self.assertEqual(seeded, {'karplus': C.Numbers(100, 100), 'tide': C.Numbers(150, 150)})
        self.assertIsNone(C.seed(held, {'karplus': (200, 200)}))  # nothing to add
        self.assertIsNone(C.seed(b'{"schema": "open-xy.state", "schema_version": 7}', {'a': (90, 90)}))  # too new
        merged = json.loads(C.merge_settings(b'{"schema": "open-xy.settings", "schema_version": 1, '
                                             b'"modules": {"old": {"enabled": false, "x": 1}}, "options": {"o": 2}}', ['new']))
        self.assertEqual(merged['modules'], {'old': {'enabled': False, 'x': 1}, 'new': {'enabled': True}})
        self.assertEqual(merged['options'], {'o': 2})
        self.assertIsNone(C.merge_settings(b'{"schema": "open-xy.settings", "schema_version": 3}', ['new']))

    def test_fixed_numbers_stay_their_machines(self):
        # As a base without built-in machines gives numbers, the profile's own pools.
        from tooling import contract as C
        rules = config()['identities']
        fixed = C.fixed_numbers(rules)
        self.assertEqual({id: tuple(n) for id, n in fixed.items()}, {
            'fm2op': (34, 82, 'engine'), 'macroosc': (26, 83, 'engine'), 'ringmod': (1, None, 'effect'),
            'timestretch': (35, None, 'engine')})
        kinds = {id: n.pool for id, n in fixed.items()}
        base = dict(zip(('pools', 'taken'), loader_source.base_numbers(())), fixed=fixed,
                    reserved=loader_source.reserved_numbers(reserved=[{'machine': 'a' * 16, 'numbers': {'engine': 250, 'page': 246}}]))
        start = lambda ids, held, **more: {**held, **C.assign(ids, held, **{**base, **more}, kinds=kinds)}
        numbers = lambda held: {id: held[id].number for id in fixed}
        own = {id: n.number for id, n in fixed.items()}
        fresh = start(fixed, {})
        self.assertEqual(numbers(fresh), own)
        self.assertEqual((fresh['fm2op'].page, fresh['macroosc'].page), (82, 83))
        self.assertTrue({fresh['ringmod'].page, fresh['timestretch'].page} <= set(base['pools']['page']))
        self.assertEqual(start(fixed, fresh), fresh)
        # What a start gave them before they had their own there.
        wrong = {'fm2op': C.Numbers(203, 239), 'macroosc': C.Numbers(241, 181), 'ringmod': C.Numbers(56, 171, 'effect'),
                 'timestretch': C.Numbers(205, 151)}
        self.assertEqual(start(fixed, wrong), {**wrong, 'fm2op': fixed['fm2op'], 'macroosc': fixed['macroosc'],
                                               'ringmod': C.Numbers(1, 171, 'effect'), 'timestretch': C.Numbers(35, 151)})
        # No other mod gets or keeps one, whether or not its machine is there.
        others = start([f'm{i}' for i in range(120)], {'x': C.Numbers(34, 83, 'effect')})
        self.assertFalse({n.number for n in others.values()} & {*own.values(), 250})
        self.assertFalse({n.page for n in others.values()} & {82, 83, 246})
        # A reserved number that is held stays.
        kept = {'theirs': C.Numbers(250, 246)}
        self.assertEqual(start(['theirs'], kept), kept)
        # The base's own machine of that ID keeps its numbers from the file.
        pools, taken = loader_source.base_numbers([SimpleNamespace(id='fm2op', kind='synth', loadable=False,
                                                                   identity={'engine': 34, 'page': 82})])
        moved = start(['fm2op'], {'fm2op': C.Numbers(34, 82)}, pools=pools, taken=taken)['fm2op']
        self.assertTrue(moved.number != 34 and moved.page != 82)

    def test_a_seed_keeps_the_number_and_finds_a_page(self):
        from tooling import contract as C
        held = C.write_state({'mine': (100, 90), 'other': (8, 91, 'effect')}, {})
        given = {'a': C.Numbers(61, None, 'effect'), 'b': C.Numbers(42, None, 'effect'), 'c': C.Numbers(101, 90),
                 'd': C.Numbers(8, None, 'effect'), 'e': C.Numbers(102, 92)}
        seeded = C.state(C.seed(held, given))[0]
        self.assertEqual({id: n.number for id, n in seeded.items()},
                         {'mine': 100, 'other': 8, 'a': 61, 'b': 42, 'c': 101, 'e': 102})  # not d: its number is held
        self.assertEqual((seeded['mine'].page, seeded['e'].page), (90, 92))
        self.assertTrue({seeded[id].page for id in 'abc'} <= set(C.own_pages()))
        # With no page free it has the number alone.
        full = C.write_state({f'm{i}': (i + 103, p) for i, p in enumerate(C.own_pages())}, {})
        self.assertEqual(C.state(C.seed(full, {'a': C.Numbers(61, None, 'effect'), 'c': C.Numbers(101, C.own_pages()[0])}))[0]['c'],
                         C.Numbers(101, None))

    def test_each_kind_takes_its_pools_numbers(self):
        from tooling import contract as C
        kinds = {'fxa': 'effect', 'npa': 'player', 'ena': 'engine'}
        given = C.assign(['ena', 'fxa', 'npa', 'zeta'], {}, *self.POOLS, kinds)
        self.assertEqual({id: n.pool for id, n in given.items()},
                         {'ena': 'engine', 'fxa': 'effect', 'npa': 'player', 'zeta': 'engine'})
        self.assertIn(given['fxa'].number, (1, 8, 34))
        self.assertIn(given['npa'].number, (7, 8))
        state = C.write_state(given, {})
        self.assertIn(b'"fxa": {"effect": ', state)
        self.assertIn(b'"ena": {"engine": ', state)
        self.assertEqual(C.state(state)[0], given)
        # An extension takes no number, and gives back one its ID holds from a machine it replaces.
        self.assertEqual(C.assign(['ena', 'xta'], {'xta': (90, 90)}, *self.POOLS, {**kinds, 'xta': 'extension'}),
                         {'ena': given['ena'], 'xta': None})
        # Held numbers stay, unless the installed package is of a kind numbered from another pool.
        self.assertEqual(C.assign([], given, *self.POOLS, kinds), {})
        moved = C.assign([], given, *self.POOLS, {**kinds, 'fxa': 'engine'})
        self.assertEqual(set(moved), {'fxa'})
        self.assertEqual((moved['fxa'].pool, moved['fxa'].page), ('engine', given['fxa'].page))
        # Stock reads an effect's number as its engine, so the two never share one; a player may.
        self.assertEqual(C.state(C.write_state({'a': (34, 100), 'b': (34, 101, 'effect')}, {}))[2], C.INVALID)
        self.assertEqual(C.state(C.write_state({'a': (34, 100), 'b': (34, 101, 'player')}, {}))[2], C.OK)
        # A base's built-in effect takes its number from both pools.
        _pools, taken = loader_source.base_numbers([SimpleNamespace(id='x', kind='effect', loadable=False,
                                                                    identity={'effect': 1, 'page': 21})])
        self.assertTrue(1 in taken['effect'] and 1 in taken['engine'] and 21 not in taken['page'])

    def test_plan(self):
        from tooling import contract as C
        held = {'a': (90, 90), 'b': (91, 91), 'off': (92, 92)}
        slots, left = C.plan(['a', 'b', 'c'], {**held, 'gone': (93, 93)}, {'b': (7, 'crashed')}, C.OK, {'b': 7, 'off': 8}, False)
        self.assertEqual(slots, [('a', 90, 90, 'load'), ('b', 91, 91, 'skipped'), ('gone', 93, 93, 'not-installed'), ('off', 92, 92, 'off')])
        self.assertEqual(C.plan(['a', 'aa'], {'a': (90, 90)}, {}, C.OK, {}, False, extensions=['aa']),
                         ([('a', 90, 90, 'load'), ('aa', 0, 0, 'load')], []))
        self.assertEqual(left, [('c', 0, 0, 'no-number')])
        self.assertEqual(C.plan(['b'], held, {'b': (7, 'crashed')}, C.OK, {'b': 8}, False)[0][0][3], 'load')  # changed
        self.assertEqual(C.plan(['a'], held, {}, C.OK, {}, True)[0][0][3], 'no-modules')


class RuntimeLayoutVersion(unittest.TestCase):
    MACHINE, INPUT = 'runtime/MachineRecord.hpp MachineRecord', 'ui/ScreenInput.hpp Input'
    OLD = {MACHINE: 'u32 kind ;', INPUT: 'u32 track ;', 'ui/Frame.hpp Point': 'i32 x , y ;', 'sdk_a': 'u32 sdk_a ( u32 )'}

    def verify(self, abi, exports=('sdk_a', 'sdk_b'), sizes='', **changes):
        names = {'machine': self.MACHINE, 'input': self.INPUT, 'point': 'ui/Frame.hpp Point'}
        layout = {**self.OLD, **{names.get(name, name): text for name, text in changes.items()}}
        layout = {name: text for name, text in layout.items() if text}
        minors = [{'exports': 2}] * 4
        now = [*minors, *[{'exports': len(exports)}] * (abi[1] - 3)] if abi[0] == 1 else [{'exports': len(exports)}]
        loadable_abi.verify({'abi': abi, 'exports': list(exports)}, layout, layout,
                            ({'abi': [1, 3], 'exports': ['sdk_a', 'sdk_b']}, self.OLD), sizes, now, minors)

    def test_the_recorded_layout_is_the_current_one(self):
        recorded = json.loads((xymod.ROOT / loadable_abi.LAYOUT_FILE).read_text())
        observed = loadable_abi.snapshot()
        loadable_abi.verify(xymod.EXPORTS, recorded, observed, minors=interface.MINORS)
        with self.assertRaisesRegex(ValueError, r'changed: sdk_voice_ticks\. If you meant it, run `python -m tooling\.loadable_abi --record`'):
            loadable_abi.verify(xymod.EXPORTS, recorded, {**observed, 'sdk_voice_ticks': 'i32 sdk_voice_ticks ( )'})

    def test_a_minor_version_only_adds(self):
        self.verify([1, 3])
        self.verify([1, 4], ('sdk_a', 'sdk_b', 'sdk_c'), sdk_c='void sdk_c ( )', input='u32 track ; u32 more ;')
        sizes = 'constexpr RecordSize kMachineSizes[] = {{0, 4}, {4, sizeof(opxy::platform::MachineRecord)}};'
        self.verify([1, 4], sizes=sizes, machine='u32 kind ; u32 more ;')
        for message, abi, change in (
                (r'Added to interface 1\.3: export sdk_c\. Raise "abi" .* to 1\.4', [1, 3], {'exports': ('sdk_a', 'sdk_b', 'sdk_c')}),
                (r'MachineRecord grew: keep its size for 1.3 in kMachineSizes', [1, 5], {'sizes': sizes, 'machine': 'u32 kind ; u32 more ;'}),
                ('went back from 1.3', [1, 2], {})):
            with self.subTest(message), self.assertRaisesRegex(ValueError, message):
                self.verify(abi, **change)

    def test_what_would_break_older_mods_takes_a_new_major_version(self):
        for message, change in (
                ('export 0, sdk_a, moved or went: .*add new ones at the end', {'exports': ('sdk_b', 'sdk_a')}),
                ('export 1, sdk_b, moved or went', {'exports': ('sdk_a',)}),
                ('Point changed: keep it, and put new data behind a new pointer', {'point': 'i32 x , y , z ;'}),
                ('Input changed: only add at its end', {'input': 'u32 more ; u32 track ;'}),
                ('sdk_a changed', {'sdk_a': 'u32 sdk_a ( i32 )'}), ('Point went: keep it', {'point': ''})):
            with self.subTest(message):
                with self.assertRaisesRegex(ValueError, rf'(?s)interface 1\.3 would break:.*{message}.*to 2\.0'):
                    self.verify([1, 4], **change)
                self.verify([2, 0], **change)

    def test_what_may_grow_at_its_end(self):
        paint, stage = 'sdk/include/opxy/ui/Frame.hpp enum Paint', 'synth/TrackStage.hpp Stage'
        self.OLD = {**self.OLD, paint: ': u32 { keep = 0 , stroke = 1 , }', stage: 'u32 hold ;', 'GUI_ENTRIES': 'display_reset display_render',
                    'track_control/TrackControl.hpp Overlay': 'u32 count ;', 'LoadedVoices.hpp Audio': 'Note initialize ;'}
        stage_sizes = 'constexpr RecordSize kStageSizes[] = {{0, 4}, {4, sizeof(op::track_stage::Stage)}};'
        # An enumerator at the end, a field at the end of what the base fills, a table with its sizes, another entry.
        self.verify([1, 4], **{paint: ': u32 { keep = 0 , stroke = 1 , fill = 2 , }'})
        self.verify([1, 4], **{'track_control/TrackControl.hpp Overlay': 'u32 count ; u32 sources ;'})
        self.verify([1, 4], sizes=stage_sizes, **{stage: 'u32 hold ; u32 more ;'})
        self.verify([1, 4], GUI_ENTRIES='display_reset display_render display_more')
        for message, change in (
                ('Paint changed: only add at its end', {paint: ': u32 { keep = 0 , fill = 2 , stroke = 1 , }'}),
                ('GUI_ENTRIES changed: only add at its end', {'GUI_ENTRIES': 'display_reset display_render_v2'}),
                ('Stage changed: x holds it whole, so it can\'t grow', {stage: 'u32 hold ; u32 more ;', 'x': 'Stage stage ; u32 after ;'}),
                ('Audio changed: keep it, .* a synth\'s new callback is a new entry at the end of ENTRIES',
                 {'LoadedVoices.hpp Audio': 'Note initialize ; Note more ;'})):
            with self.subTest(message), self.assertRaisesRegex(ValueError, rf'(?s)would break:.*{message}'):
                self.verify([1, 4], sizes=stage_sizes, **change)
        # A longer table keeps its old size, as a number for the minor versions before.
        for listed in ('', 'constexpr RecordSize kStageSizes[] = {{4, sizeof(op::track_stage::Stage)}};',
                       'constexpr RecordSize kStageSizes[] = {{0, sizeof(op::track_stage::Stage)}};'):
            with self.subTest(listed), self.assertRaisesRegex(ValueError, r'Stage grew: keep its size for 1.3 in kStageSizes'):
                self.verify([1, 4], sizes=listed, **{stage: 'u32 hold ; u32 more ;'})
        # An enumeration the base hands to a mod grows only while it says what a mod reads an unknown value as; one no
        # list names doesn't grow.
        source, kinds = loadable_abi.source, 'sdk/include/opxy/player/Player.hpp enum InstrumentKind'
        self.OLD = {**self.OLD, kinds: ': u32 { OtherInstrument , DrumInstrument , }', 'x.hpp enum Other': '{ a , }'}
        grown = {kinds: ': u32 { OtherInstrument , DrumInstrument , PadInstrument , }'}
        self.verify([1, 4], **grown)
        unnoted = lambda name: source(name).replace(loadable_abi.UNKNOWN_NOTE, 'A mod reads')
        with mock.patch.object(loadable_abi, 'source', unnoted), \
                self.assertRaisesRegex(ValueError, 'InstrumentKind changed: say just before it what a mod reads an unknown value as'):
            self.verify([1, 4], **grown)
        with self.assertRaisesRegex(ValueError, 'Other changed: an enumeration may grow only if WRITTEN_ENUMS or HANDED_ENUMS'):
            self.verify([1, 4], **{'x.hpp enum Other': '{ a , b , }'})
        self.assertEqual({name for name in loadable_abi.snapshot() if ' enum ' in name},
                         loadable_abi.WRITTEN_ENUMS | loadable_abi.HANDED_ENUMS)

    def test_every_list_of_sizes_is_the_loaders(self):
        loader = loadable_abi.code(loadable_abi.PLATFORM + 'loadable/LoadFile.hpp')
        observed = loadable_abi.snapshot()
        for name, sizes in loadable_abi.SIZES.items():
            with self.subTest(name):
                self.assertIn(name, observed)
                # From minor 0, ending at this base's size, as the procedure for a longer one keeps (sizesKept checks the rest).
                self.assertRegex(loader, rf'\bconstexpr RecordSize {sizes}\[\] = \{{\{{0, [^;]*sizeof\([\w:]+\)\}}\}};')
                self.assertRegex(loader, rf'static_assert\(sizesKept<[\w:]+>\({sizes}\),')
                self.assertRegex(loader, rf'placedTable\(r, {sizes},')

    def test_what_the_shared_structures_reach_is_recorded(self):
        # A type an export gives or a record points to, a callback's type and a constant an array is sized by.
        now, source = loadable_abi.snapshot(), loadable_abi.source
        for path, old, new in (
                ('sdk/platform/opxy-1.2.1/player/Players.hpp', '    /// 1 while that page is in its slot.\n', '    u32 inserted;\n'),
                ('sdk/platform/opxy-1.2.1/synth/SynthControls.hpp', 'struct SendView {', 'struct SendView { u32 inserted;'),
                ('sdk/include/opxy/extension/Extension.hpp', 'using OnContext = void (*)(const Context&);',
                 'using OnContext = void (*)(const Context&, u32);'),
                ('sdk/platform/opxy-1.2.1/player/Players.hpp', 'struct PlayerInput {', 'struct PlayerInput { u32 inserted;'),
                ('sdk/include/opxy/hardware/Facts.hpp', 'kTrackWords = 58', 'kTrackWords = 60')):
            self.assertIn(old, source(path))
            patched = lambda name, path=path, old=old, new=new: source(name).replace(old, new) if Path(name).as_posix() == path else source(name)
            with self.subTest(path=path, change=new), mock.patch.object(loadable_abi, 'source', patched):
                self.assertNotEqual(loadable_abi.snapshot(), now)
        undefined = lambda name: source(name).replace('struct SendView {', 'struct SendView { Missing* m;') \
            if Path(name).name == 'SynthControls.hpp' else source(name)
        with mock.patch.object(loadable_abi, 'source', undefined), self.assertRaisesRegex(ValueError, r'no SDK header defines: Missing'):
            loadable_abi.snapshot()

    def test_a_c_routines_arguments_are_recorded_without_their_names(self):
        sign = lambda text: loadable_abi.signature('sdk_x', text + ' __asm__("sdk_x");')
        self.assertEqual(sign('extern "C" void sdk_x(opxy::u32 track, const opxy::u8* held)'), 'void sdk_x ( u32 , const u8 * )')
        self.assertEqual(sign('void sdk_x(u32, const u8 *other)'), 'void sdk_x ( u32 , const u8 * )')
        self.assertNotEqual(sign('void sdk_x(u32, u8* held)'), sign('void sdk_x(u32, const u8* held)'))

    def test_an_expression_that_calls_a_c_routine_is_not_its_declaration(self):
        declared = 'extern "C" i32 sdk_x(u32 index);'
        for call in ('i32 f() { return sdk_x(1); }', 'bool g() { while (ready && sdk_x(1) - at < 4 && more()) {} }',
                     'bool h() { return x; ready && sdk_x(1); }', 'void i() { sdk_x(1); }'):
            with self.subTest(call):
                self.assertEqual(loadable_abi.signature('_sdk_x', call + declared), 'i32 sdk_x ( u32 )')
                with self.assertRaisesRegex(ValueError, 'declare this export'):
                    loadable_abi.signature('_sdk_x', call)

    def test_the_shift_row_is_part_of_the_layout(self):
        now, code = loadable_abi.snapshot(), loadable_abi.code
        for old, new in (('u32 held;', 'u32 held; u32 more;'), ('shift_entries = 8;', 'shift_entries = 12;')):
            self.assertIn(old, code('sdk/include/opxy/synth/Synth.hpp'))
            with self.subTest(change=new), mock.patch.object(loadable_abi, 'code', lambda path: code(path).replace(old, new)):
                self.assertNotEqual(loadable_abi.snapshot(), now)


class Glue(unittest.TestCase):
    def test_a_base_without_the_services_its_calls_need_still_links(self):
        # `--loadable <id>` alone: a selection with no extension, master processor, input monitor or sample engine.
        fallbacks = native.service_fallbacks({'loadable', 'extensions'})
        for service, name in (('extensions', 'sdk_extension_parts'), ('extensions', 'sdk_extensions_running'),
                              ('input_monitor', 'sdk_input_monitor_startup'), ('master_filter', 'sdk_master_loaded'),
                              ('samples', '_sdk_sample_cache_again')):
            self.assertEqual(native.service_fallbacks({'loadable'})[service][name], 'kit_absent', name)
            self.assertEqual(fallbacks[service][name], 'kit_absent', name)

    def test_startup_without_loadable_is_unchanged(self):
        self.assertNotIn('sdk_loader', startup.render())
        self.assertNotIn('@', startup.render())
        self.assertEqual(startup.render(), startup.render(loadable=False))

    def test_both_roles_take_loaded_engines_from_the_runtime(self):
        # The base registers its built-in machines from their records; the runtime answers for its slots.
        text = startup.render(loadable=True)
        self.assertIn('        if (is_engine(record(i))) record(i).register_machine();\n    sdk_loader_event(1);\n}', text)
        self.assertIn('        if (record(i).kind == kind::kPlayer) record(i).register_screen();\n    sdk_loader_event(3);\n', text)
        self.assertIn('    if (const int loaded = sdk_loader_catalog(name, id))\n        return loaded > 0 ? '
                      'stock_catalog_insert(catalog, name, id) : 0;\n    return stock_catalog_insert', text)
        self.assertIn('    if (sdk_loader_owned(page)) return 1;\n    return 0;', text)
        self.assertIn('    if (sdk_loader_installed(name)) return 1;\n    return 0;', text)
        self.assertIn('    if (const int waits = sdk_loader_waiting(engine)) return waits;\n    return 0;', text)
        self.assertIn('    if (const u32 own = sdk_loader_sample_screen(engine)) return own;\n    return 0;', text)
        self.assertIn('    sdk_machine_tables();\n    if (stock_gui_role()) sdk_loader_event(2);\n', text)
        self.assertIn('void sdk_project_locks_frame() { sdk_loader_frame();', text)
        self.assertIn('u32 sdk_project_locks_loaded(void* a0, u32 a1) { sdk_loader_project(a0);', text)

    def test_a_build_with_a_loaded_synth_generates_startup_with_the_hooks(self):
        from tooling import native
        with tempfile.TemporaryDirectory() as folder:
            for services, hooked in (({'loadable'}, True), (set(), False)):
                make = native.sdk_unit_source([], (), [], services, '0.0.0')
                text = Path(make(Path(folder), 'startup')[1]).read_text()
                self.assertEqual('sdk_loader_event(1);' in text, hooked)

    def test_naming_loadable_machines_keeps_the_collections_inputs(self):
        # The late-block counter (--profiling on) is one of them: losing it dropped its hooks from the image.
        from tooling import native
        machines = native.Collection([machine('fm2op', False), machine('sift', False)], (), {native.LATE_BLOCKS: True})
        self.assertEqual(native.collection_inputs(native.with_loadable(machines, [])), {native.LATE_BLOCKS: True})

    def test_default_build_has_no_loadable_part(self):
        from tooling import native
        machines = [machine('fm2op', False), machine('sift', False)]
        self.assertEqual(native.with_loadable(machines, []), machines)
        self.assertEqual(native.loadable_files(tempfile.gettempdir(), machines, {}, {}), {})
        self.assertFalse(any(eligible.is_body(m, 'voice') for m in machines))
        from tooling.adapters import generate_loaded_voice, generate_voice
        definition = {'id': 'sift', 'parameters': [{'label': 'A'}],
                      'resources': {'voiceBytes': 8, 'voiceAlignment': 4, 'voiceCapacity': 2, 'sharedBytes': 0,
                                    'outputPeakQ31': 1}}
        plain = SimpleNamespace(id='sift', prefix='sift', native_name='sift', kind='synth', loadable=False,
                                definition=definition)
        with tempfile.TemporaryDirectory() as folder:
            text = generate_voice(folder, plain).read_text()
            self.assertIn('static opxy::platform::pool::Pool<SdkVoices> sdk_pool;', text)
            self.assertIn('static Shared shared;', text)
            # A loaded synth's voice unit is its callback table only: the base holds the pool.
            loaded = generate_loaded_voice(folder, SimpleNamespace(**{**vars(plain), 'loadable': 1})).read_text()
            self.assertIn('const void* const sift_audio[5] = {', loaded)
            for text in ('Pool<', 'Shared shared;', 'vtable'):
                self.assertNotIn(text, loaded)

    def test_stock_edits_for_loading(self):
        # Every machine loads at start: the loadable service edits stock for the
        # content it serves, for drawing shapes faster and for the processors' agreement: the board receiver's default case, which takes its
        # message, and the audio role's background tick, which it shares with the audio transport
        # and the L2 loader, its handler running theirs too. Builds without a machine file are unchanged.
        from tooling import native
        from tooling.firmware import active_services, hook_symbol
        from tooling.pipeline import config
        profile = config()
        own = [p for p in profile['patches'] if p.get('service') in ('loadable', 'lfo_board')]
        board = next(p for p in own if p['address'] == '0x8d5b18c4')
        self.assertEqual(hook_symbol(board, {'multi_lfo'}), 'sdk_lfo_board')
        self.assertEqual(hook_symbol(board, {'loadable', 'multi_lfo'}), 'sdk_loader_board')
        self.assertEqual([(p['address'], p['symbol']) for p in own], [
            ('0x8d5b18c4', 'sdk_loader_board'),
            # The content a mod's .xymod carries (docs/loadable.md "Content"): artwork, the engine chooser's
            # entries, presets read through FileManager::read_file, samples the WAV reader opens, the preset scan's folders.
            ('0x8d56d6b6', 'sdk_loader_svg'), ('0x8d4e06e4', 'sdk_loader_factory_json'),
            ('0x8c0414a0', 'sdk_loader_file_size_hook'), ('0x8c0414fc', 'sdk_loader_file_open'),
            ('0x8c041554', 'sdk_loader_file_read'), ('0x8d4fda5c', 'sdk_loader_wav_open'),
            ('0x8d4fd85a', 'sdk_loader_wav_seek'), ('0x8d4eb948', 'sdk_loader_dir_open'),
            ('0x8d4eb97c', 'sdk_loader_dir_next'), ('0x8d4ebbf4', 'sdk_loader_dir_close'),
            # Stock's preset jobs: the preset's machine is loaded before the job ends.
            ('0x8d4e56e4', 'sdk_loader_preset'), ('0x8d4df15c', 'sdk_loader_preset_end'),
            # Stock's shapes, faster (display/ShapeFill.cpp): entered by a jump, at the functions' entries.
            ('0x8d5ecdfc', 'sdk_shape_reset'), ('0x8d5ed8a4', 'sdk_shape_line'), ('0x8d5ed96c', 'sdk_shape_move'),
            ('0x8d5eda84', 'sdk_shape_sort'), ('0x8d5edb28', 'sdk_shape_sorted'), ('0x8d5ede3c', 'sdk_shape_fill')])
        self.assertTrue(all(p['call'] != p['symbol'].startswith('sdk_shape_') for p in own))
        tick = next(p for p in profile['patches'] if p['address'] == '0x8c0ba4f4')
        self.assertIn('loadable', profile['services']['audio_tick'])
        for services, symbol in (({'loadable'}, 'sdk_loader_tick_hook'), ({'loadable', 'l2_loader'}, 'sdk_loader_tick_hook'),
                                 ({'l2_loader', 'telemetry'}, 'sdk_l2_tick_hook'), ({'telemetry'}, 'sdk_telemetry_tick')):
            self.assertEqual(hook_symbol(tick, services), symbol)
        fallbacks = native.service_fallbacks({'loadable'})
        self.assertEqual(fallbacks['telemetry']['sdk_telemetry_audio_service'], 'kit_absent')
        self.assertEqual(fallbacks['l2_loader']['sdk_l2_tick'], 'kit_absent')
        plain = [machine('fm2op', False), machine('sift', False)]
        loaded = [machine('fm2op', False), machine('sift')]
        self.assertNotIn('loadable', active_services(profile, native.service_users(plain)))
        self.assertIn('loadable', active_services(profile, native.service_users(loaded)))

    def test_call_out_of_reach_goes_through_a_veneer(self):
        # A part the heap puts more than 16 MiB from an export reaches it through a veneer
        # after its blocks (P2.H, P2.L, JUMP (P2)); a call it reaches stays direct.
        part = synthetic_part()
        far = 0x8b000000
        near = reference_loader.place(synthetic_file(part), 0x8d110000, 0x8d200000, EXPORTS, 'sift')
        self.assertEqual(near['veneers'], b'')
        placed = reference_loader.place(synthetic_file(part), far, far + 0x100000, EXPORTS, 'sift')
        target = EXPORTS[part['imports'][0]]
        veneer = -(-placed['end'] // 4) * 4
        self.assertEqual(placed['veneers'], struct.pack('<5H', 0xe14a, target >> 16, 0xe10a, target & 0xffff, 0x0052))
        self.assertEqual(part_link.call_target(placed['image'], 12, placed['at']), veneer)
        self.assertEqual(part_link.call_target(placed['image'], 16, placed['at']), placed['at'] + 20)

    def test_generated_runtime(self):
        machines = [machine('qqbuilt', False), machine('qqsift'), machine('qqother')]
        with tempfile.TemporaryDirectory() as folder:
            text = loadable_source.unit(loader_source.generate(folder, machines, '/yaffs2/x'))
            same = loadable_source.unit(loader_source.generate(folder, [], '/yaffs2/x'))
        # Shared SDK unit: invariant across built-in machines, services and L2 state.
        self.assertEqual(text, same)
        for name, path in (('kModules', 'modules'), ('kLog', 'logs/gui.log'), ('kAudioLog', 'logs/audio.log'),
                           ('kSettings', 'settings.json'), ('kNextStart', 'next-start.json'), ('kState', 'state.json'),
                           ('kStatusAudio', 'logs/status-audio.json'), ('kCrash', 'crash.json')):
            self.assertIn(f'const char {name}[] = "/yaffs2/x/open-xy/{path}";', text)
        self.assertNotIn('machines.txt', text)
        self.assertIn(f'const u32 kAbiMajor = {xymod.ABI_MAJOR}, kAbiMinor = {xymod.ABI_MINOR};', text)
        self.assertIn(f'extern const void* const kExports[{len(xymod.EXPORT_NAMES)}] __asm__("sdk_loader_exports");', text)
        self.assertIn('extern const opxy::u32 sdk_loader_table_rows __asm__("sdk_loader_table_rows");', text)
        self.assertIn('const char kAsset[] = "xymod.svg";', text)
        # Base-specific records live in sdk/loadable_records.o (records_assembly).
        asm = loader_source.records_assembly(machines, services={'audio_tick', 'loadable'}, l2=False)
        self.assertIn('.long _memset', asm)
        self.assertIn('.long kit_missing', asm)  # _sdk_control_display without control service
        self.assertIn('sdk_loader_table_rows:\n    .long 2', asm)  # the built-in rows: slots' rows are on the heap
        self.assertIn('sdk_loader_l2:\n    .long 0', asm)
        asm_l2_ctrl = loader_source.records_assembly(machines, services={'audio_tick', 'control', 'l2_loader', 'loadable'}, l2=True)
        self.assertIn('.long _sdk_control_display', asm_l2_ctrl)
        self.assertIn('sdk_loader_l2:\n    .long 1', asm_l2_ctrl)
        self.assertNotIn('service.', asm_l2_ctrl)
        # The GUI role reads GUIP (all majors 1) and logs why a slot got the generic page.
        self.assertIn('const char* const kTags[] = {"DESC", "REQS", "AUDP", "GUIP", "L2PL", "CONT", "MACH"};', text)
        self.assertIn('const u32 kStandardMin = 4, kStandardMax = 4', text)
        self.assertIn('const char* const kDisplayReasons[64] = {"ok", "no-part", "no-display", "budget", "no-state", ', text)
        self.assertEqual({t: v for t, v in reference_loader.READS.items()}, dict.fromkeys(reference_loader.READS, 1))
        for name in ('qqbuilt', 'qqsift', 'qqother'):  # nothing per machine, on either role
            self.assertNotIn(name, text)
        with self.assertRaises(ValueError):
            loader_source.generate(tempfile.gettempdir(), machines, 'loaded')

    def test_a_slot_may_hold_every_block_it_takes(self):
        # A preloading GUI role takes the audio role's blocks (part, voice pool, L2 blob) and its
        # own (descriptor, GUI part, renderer): with room for five, every renderer was refused
        # (display=generic reason=no-room) once the voice pool took a block of its own.
        with tempfile.TemporaryDirectory() as folder:
            text = loadable_source.unit(loader_source.generate(folder, [machine('sift')], '/yaffs2'))
        taken = int(text.split('const u32 kTaken = ')[1].split(';')[0])
        sites = text.count('= take(s, ')
        self.assertEqual(text.count('placePart(section['), 3)  # AUDP and GUIP, or MACH alone, one block each
        self.assertGreaterEqual(taken, sites + 1)

    def test_a_placed_part_is_not_predicted_from_the_code_before_it(self):
        # The Blackfin+ branch predictor keeps branches by address. A part goes where another one ran, so placing it
        # forgets them all, after its caches are synced and before anything can call it (CodeCache.hpp).
        source = loadable_source.unit()
        body = source[source.index('u32 placePart('):]
        body = body[:body.index('\n}\n')]
        clear = body.find('opxy::platform::clearBranchPredictor();')
        self.assertGreater(clear, body.rindex('sdkLoaderSync('))
        self.assertLess(clear, body.index('o.at = start;'))

    def test_preset_check_answers_from_the_plan(self):
        # Device test 8: stock's preset scan asks before the GUI role registers anything,
        # so an answer that waited for registration hid every loaded machine's presets.
        with tempfile.TemporaryDirectory() as folder:
            text = loadable_source.unit(loader_source.generate(folder, [machine('sift')], '/yaffs2'))
        body = text[text.index('int sdkLoaderInstalled(const void* name) {'):]
        body = body[:body.index('\n}\n')]
        self.assertNotIn('registered) >= 1 &&', body)
        self.assertIn('readContract();', body)
        self.assertIn('r.name = slots[k].id;', body)
        self.assertIn('bool readContract() {\n    if (contract_read) return contract_ok;', text)  # once per role
        self.assertIn('const bool damagedWaiting = o.state == contract::Missing && fileExists(kStateDamaged);', text)
        self.assertIn('if (damagedWaiting) contract::salvageState(o, text, readWhole(kStateDamaged, text, contract::kJsonBytes), tokens);', text)
        self.assertIn('if (audio_role && (o.state == contract::Ok || (o.state == contract::Missing && !damagedWaiting)) &&',
                      text)

    def test_activated_only_when_wanted_and_the_same_on_both(self):
        # Each role prepares and the GUI role sends its results and what it wants. The audio role frees
        # what the two prepared differently, activates what is wanted and answers, and the GUI role follows
        # the answer. Until then a slot's factory is the silent one; its page is its own as soon as the GUI role has its part.
        with tempfile.TemporaryDirectory() as folder:
            text = loadable_source.unit(loader_source.generate(folder, [machine('sift')], '/yaffs2'))
            forced = loadable_source.unit(loader_source.generate(folder, [machine('sift')], '/yaffs2', disagree='sift'))
            lost = loadable_source.unit(loader_source.generate(folder, drop='answer'))
            leaving = loadable_source.unit(loader_source.generate(folder, leave=50))
            for wrong in (dict(drop='other'), dict(leave=0), dict(leave=True)):
                with self.assertRaises(ValueError):
                    loader_source.generate(folder, **wrong)
        # Only a development build shortens the time a synth stays, and fills what it gives back.
        self.assertIn('const u32 kRest = 9147;', text)
        self.assertIn('const bool kFill = false;', text)
        self.assertIn('const u32 kRest = 153;', leaving)
        self.assertIn('const bool kFill = true;', leaving)
        self.assertIn('const u32 kDrop = 0;', text)
        types = dict(re.findall(r'(kResults|kAnswer|kWant) = (\d)', text))
        self.assertEqual({'results': types['kResults'], 'answer': types['kAnswer'], 'want': types['kWant']},
                         {name: str(number) for name, number in loader_source.DROPS.items()})
        self.assertIn(f"const u32 kDrop = {types['kAnswer']};", lost)
        body = lambda head: text[text.index(head):][:text[text.index(head):].index('\n}\n')]
        self.assertIn('const char kForceDisagree[] = "";', text)
        self.assertIn('const char kForceDisagree[] = "sift";', forced)
        register = body('void registerSlot(u32 k) {')
        self.assertNotIn('loaded::byEngine[s.number] =', register)  # prepared, not activated
        self.assertIn('endStart(s);', register)  # a machine's part goes back; it is loaded again when it is asked for
        self.assertIn('s.pool != contract::Extensions && (audio_role || !kPreload)) giveBack(s);', body('void endStart(Slot& s) {'))
        self.assertIn('prepared = true;', body('void loadAll() {'))
        gui_load = body('void guiLoadAll() {')
        self.assertLess(gui_load.index('guiSlot(k);'), gui_load.index('sendResults();'))
        # The same: both prepared it (reason 0) with the same engine, page and file CRC.
        verdict = body('u32 verdict(u32 k, u32 count) {')
        self.assertIn('!g[0] && g[1] == (s.number & 255) && g[2] == (s.page & 255) && get32(g + 3) == s.crc', verdict)
        compare = body('void compare() {')
        self.assertNotIn('activate', compare)
        self.assertIn('giveBack(s);\n            s.reason = v;', compare)
        # The audio role works in bg_worker, never in the receiver or the audio task.
        tick = body('void sdkLoaderTick() {')
        # A page's updates are sent for a tape machine alone too: it has no row of its own to count.
        self.assertIn('if (sdk_audio_owner_count || sdkTapeNumber()) sdkTelemetryAudioService();', tick)
        self.assertIn('if (results_heard && (!compared || newest.heard != handled || leave_due)) job = &wantJob;', tick)
        self.assertIn('(OPXY_STOCK(8d4dd728))(nullptr, 0, job, 0);', tick)
        receiver = body('u32 sdkLoaderBoard(void* board, const unsigned char* message) {')
        self.assertIn('stock<u32(void*, const unsigned char*)>(OPXY_STOCK(8d5aeb58))(board, message)', receiver)
        self.assertNotIn('give_back', receiver)
        self.assertIn('displays[k].record = kept[k];\n        rebuildPage(k);', body('const char* activateGui(u32 k) {'))
        # The frame never loads or frees: it asks, and the worker does both.
        for head in ('void followAudio() {', 'void ask(u32 k) {', 'void followTracks() {', 'void followUse() {', 'void stopGui(u32 k) {', 'void sdkLoaderFrame() {'):
            for word in ('giveBack(', 'loadSlot(', 'workGui('):
                self.assertNotIn(word, body(head))
        self.assertIn('(OPXY_STOCK(8d4dd728))(nullptr, 0, work ? guiJob : writeJob, 0);', body('void postGui() {'))
        # A mod that ran with the open project is known to have, before a save can miss it running.
        stops = body('void stopGui(u32 k) {')
        self.assertLess(stops.index('s.ran = true;'), stops.index('stopMachine(s);'))
        self.assertIn('slots[k].ran = false;', body('void sdkLoaderProject(void* project) {'))
        show = body('void rebuildPage(u32 k) {')
        # Built with ID 0 (stock asserts on an occupied page slot), then given its page back.
        self.assertIn('base_construct(&o->base, 0, assetOf(k));', show)
        self.assertIn('o->base.page = slots[k].page;', show)
        # Only the page that shows has its artwork and a place in stock's table: showing another frees them.
        self.assertIn('stock_screen_slots[kShownPlace] = nullptr;', body('void leavePage(u32 k) {'))
        shown = body('void showPage(u32 page) {')
        # As stock starts a screen (8d520d34): artwork loaded, texts spaced by their size, then the page's init.
        steps = [shown.index(s) for s in ('leavePage(art_slot);', 'stock_screen_slots[kShownPlace] = o;', '(OPXY_STOCK(8d520ce0))(o)', '(OPXY_STOCK(8d521028))(o->svg)',
                                          '(o->vtable)[4])(o)')]
        self.assertEqual(steps, sorted(steps))
        frame = body('void sdkLoaderFrame() {')
        self.assertLess(frame.index('followAudio();'), frame.index('postGui();'))
        self.assertEqual(xymod.MESSAGES[23], 'processors disagree')
        self.assertEqual(xymod.REASONS[17], 'no room')

    def test_a_loader_base_has_full_memory_unless_standard_is_asked_for_and_never_expanded(self):
        from tooling import memory, native
        choose = memory.build_memory
        self.assertEqual([choose(asked, loader=True) for asked in (None, 'full', 'standard')], ['full', 'full', 'standard'])
        self.assertEqual(choose(None, 'expanded', loader=True), 'full')  # whatever its layout records
        self.assertEqual([choose(None), choose(None, 'expanded'), choose('standard', 'full')],
                         ['standard', 'expanded', 'standard'])
        with self.assertRaisesRegex(ValueError, 'Loaded synths need full or standard memory, not expanded'):
            choose('expanded', loader=True)
        profile, machines, definitions = native.configuration([], memory='expanded', loader_base=True)
        with self.assertRaisesRegex(ValueError, 'Loaded synths need full or standard memory, not expanded'):
            native.compile_collection(tempfile.gettempdir(), None, None, profile, machines, definitions, '0.0.0')

    def test_the_full_memory_budget_leaves_samples_what_stock_has_and_the_crash_record_a_free_page(self):
        import re
        from tooling import full_memory
        root = Path(__file__).resolve().parents[1]
        layout = full_memory.load_map()
        number = lambda value: int(value, 0) if isinstance(value, str) else value
        end, start = number(layout['pool_end']), number(layout['bootloader_base'])
        # The largest module a build accepts ends at the bootloader; stock's own sample pool is 63 MiB.
        self.assertGreaterEqual(end - start - number(layout['guarantee_bytes']) - budgets.FULL_BUDGET, 63 << 20)
        source = loadable_source.unit()
        home = int(re.search(r'kFullCrashAt = (0x[0-9a-f]+);', source).group(1), 16)
        self.assertGreater(home, 0x800c0004)  # the project conversion slots (SharedPool.cpp)
        self.assertLess(home + 0x1000, 0x80100000)  # the moved stock image
        for first, last, target in layout['ranges']:
            low, high = number(target), number(target) + number(last) - number(first)
            self.assertFalse(low < home + 0x1000 and home < high, target)
        # The runtime tells the layouts apart by where the module region starts.
        self.assertIn('extensions_reserved_start)) >> 26 == kFirstSdram;', source)
        split = 0x80000000 + (64 << 20)
        standard = json.loads((root / 'profiles/opxy-1.2.1.json').read_text())
        self.assertLess(number(layout['module_base']), split)
        self.assertGreater(number(standard['module_base']), split)

    def test_a_part_that_names_a_stock_address_is_refused(self):
        from unittest import mock
        # One file serves both memory layouts because it reaches stock through the base's export table alone.
        names = {xymod.EXPORT_NAMES[0], 'stock_8c000000'}
        with mock.patch('tooling.runtime.symbols', return_value=(set(), names)), \
                mock.patch.object(part_link, 'referenced', return_value=names):
            with self.assertRaisesRegex(ValueError, 'gem: its audio part imports stock_8c000000, outside the export table'):
                part_link.check_imports(SimpleNamespace(id='gem'), [b''])

    def test_a_helper_that_is_only_declared_is_no_import(self):
        # GCC names ___umulsi3_highpart for a multiplication it then does in place: undefined, but nothing calls it.
        compiler = blackfin_compiler()
        if not compiler:
            self.skipTest('No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
        with tempfile.TemporaryDirectory() as folder:
            obj = Path(folder) / 'part.o'
            for call, refused in (('', False), ('CALL ___umulsi3_highpart;\n', True)):
                source = Path(folder) / 'part.s'
                source.write_text(f'.text\n.global _f\n_f:\n{call}RTS;\n.global ___umulsi3_highpart;\n', encoding='ascii')
                subprocess.run([compiler.with_name('bfin-elf-as' + compiler.suffix), '-mcpu=bf707', source, '-o', obj], check=True, timeout=30)
                with self.subTest(refused=refused):
                    if refused:
                        with self.assertRaisesRegex(part_link.OutsideExports, '___umulsi3_highpart'):
                            part_link.check_imports(SimpleNamespace(id='gem'), [obj.read_bytes()])
                    else:
                        part_link.check_imports(SimpleNamespace(id='gem'), [obj.read_bytes()])

    def test_a_gui_parts_sizes_count_only_once_its_head_is_checked(self):
        # Unchecked sizes could wrap the sum, so a file would fit any budget.
        text = loadable_source.unit()
        self.assertIn('if (section[kGuip] && !partHead(section[kGuip], bytes[kGuip], 1, guiHead)) countedGui += guiHead.image + guiHead.bss;',
                      text)
        self.assertNotIn('get32(section[kGuip])', text)

    def test_failure_messages(self):
        self.assertEqual(set(xymod.MESSAGES), set(xymod.REASONS))
        self.assertEqual(xymod.failure_message('sift', 1), 'sift: not installed')
        self.assertEqual(xymod.failure_message('choir', 17), 'choir: does not fit in memory')
        self.assertEqual(xymod.failure_message('broken', 4), 'broken: damaged file')
        self.assertTrue(all(len(f'{"x" * 15}: {m}') <= 39 for m in xymod.MESSAGES.values()))  # the page's line
        with tempfile.TemporaryDirectory() as folder:
            text = loadable_source.unit(loader_source.generate(folder, [machine('sift')], '/yaffs2'))
        table = text[text.index('kMessages[64] = {') + 17:].split('};')[0]
        self.assertEqual([t.strip().strip('"') for t in table.split(',')],
                         [xymod.MESSAGES.get(r, 'did not load') for r in range(64)])

    def test_generic_page_layout(self):
        import re
        import xml.etree.ElementTree as ET
        svg = loader_source.generic_page().decode('utf-8')
        root = ET.fromstring(svg)
        texts = {e.get('id'): e for e in root.iter('{http://www.w3.org/2000/svg}text') if e.get('id')}
        self.assertEqual(tuple(t for t in texts if t.startswith('xymod_')), loader_source.PAGE_TEXTS)
        groups = {e.get('id') for e in root.iter('{http://www.w3.org/2000/svg}g')}
        self.assertLessEqual({'values', 'titles'}, groups)  # stock's four controls, as every synth page
        for id, x, y, size in loader_source.page_layout():
            self.assertTrue(0 <= x < 480 and 20 + size <= y <= 220, id)
        self.assertIsNone(re.search(r'\d\.\d{5}', svg))  # stock's parser halts on five decimals

    def test_descriptor_round_trip(self):
        from tooling.adapters import control_cycles
        parameters = [{'label': f'P{i}', 'mapping': {'kind': 'linear'}} for i in range(4)]
        parameters += [{'label': 'Mode', 'control': 1, 'mapping': {'kind': 'enum', 'labels': ['Saw', 'Square', 'Noise']}},
                       {'label': 'Gap', 'absent': True, 'mapping': {'kind': 'linear'}}]
        definition = {'parameters': parameters, 'press': 'page', 'resources': {'outputPeakQ31': 7, 'stereoOutput': True}}
        d = descriptors.decode_desc(descriptors.encode_desc(definition, 1))
        self.assertEqual((d['record_flag'], d['peak'], d['flags'], d['hide_pages']), (1, 7, 1 | 4 | 8, 0))
        following = control_cycles(definition)
        self.assertEqual([p['next'] for p in d['parameters']], following[:6])
        self.assertEqual([p['label'] for p in d['parameters']], ['p0', 'p1', 'p2', 'p3', 'mode', 'gap'])
        self.assertEqual([p['lfo'] for p in d['parameters']], [0, 1, 2, 3, 1, 1])
        self.assertEqual([p['steps'] for p in d['parameters']], [0, 0, 0, 0, 3, 0])
        self.assertEqual([p['flags'] for p in d['parameters']], [1, 1, 1, 1, 0, descriptors.ABSENT])
        self.assertEqual([c['style'] for c in d['captions']], [descriptors.AMOUNT] * 4 + [descriptors.CHOICE] + [descriptors.STOCK] * 11)
        self.assertEqual(d['captions'][4]['choices'], ['Saw', 'Square', 'Noise'])
        self.assertTrue(descriptors.desc_valid(descriptors.encode_desc(definition, voice=VOICE)))
        self.assertEqual(descriptors.decode_desc(descriptors.encode_desc(definition, voice=VOICE))['voice'], VOICE)
        # The base holds the voices, so a descriptor without a usable voice record is refused.
        self.assertFalse(descriptors.desc_valid(descriptors.encode_desc(definition)))
        for bad_voice in ((18, 4, 16, 2, 0, 4, 0), (16, 3, 16, 2, 0, 4, 0), (16, 4, 20, 2, 0, 4, 0), (16, 4, 16, 0, 0, 4, 0),
                          (16, 4, 16, 2, 0, 8192, 0), (16, 4, 16, 2, 0, 4, 1 << 31)):
            self.assertFalse(descriptors.desc_valid(descriptors.encode_desc(definition, voice=bad_voice)), bad_voice)
        bad = bytearray(descriptors.encode_desc(definition, voice=VOICE))
        struct.pack_into('<H', bad, descriptors.captions_at(bytes(bad))[0] + 4 * descriptors.CAPTION.size + 4, 0)  # an enum with no choices
        self.assertFalse(descriptors.desc_valid(bytes(bad)))

    def test_track_control_and_shift_row_records(self):
        control = {'stateBytes': 4, 'stateAlignment': 4, 'unique': True, 'aux': [12], 'savedBytes': 572, 'sharedLfo': True}
        definition = {'parameters': [{'label': 'Rate', 'default': 0.5, 'mapping': {'kind': 'linear'}}],
                      'resources': {'outputPeakQ31': 5, 'voiceBytes': 4, 'trackControl': control},
                      'shift': [{'id': 'oct', 'label': 'Octave', 'default': 0.375,
                                 'mapping': {'kind': 'enum', 'labels': ['16ft', '8ft', '4ft', '2ft']}}]}
        desc = descriptors.decode_desc(descriptors.encode_desc(definition))
        saved, aux, flags, *defaults, state_bytes, state_align = desc['control']
        self.assertEqual((saved, aux, flags), (572, 1 << 11, descriptors.CONTROL_UNIQUE | descriptors.CONTROL_SHARED_LFO))
        self.assertEqual(defaults, [16384 << 16] + [0] * 7)
        self.assertEqual((state_bytes, state_align), (4, 4))
        count, *rest = desc['shift']
        self.assertEqual((count, rest[:8]), (1, [4, 1, 1, 1, 1, 1, 1, 1]))
        self.assertEqual(rest[16][:16].rstrip(b'\0'), b'octave')
        plain = descriptors.decode_desc(descriptors.encode_desc(machine().definition))
        self.assertEqual((plain['control'], plain['shift']), (None, None))

    def test_control_requests_and_service_exports(self):
        from tooling.pipeline import config
        conductor = machine(resources={'outputPeakQ31': 5, 'voiceBytes': 4,
                                       'trackControl': {'stateBytes': 4, 'stateAlignment': 4, 'unique': True, 'aux': [12]}})
        self.assertEqual(packing.gui_entries(conductor)[2:], ['sift_control_reset', 'sift_control'])
        # The base holds the control states: one for a unique machine, else one per track, each rounded to its alignment.
        conductor.definition['resources']['display'] = DISPLAY
        self.assertEqual(packing.gui_requests(conductor)[1:], [(xymod.CONTROL_STATE, 4, 4)])
        shared = machine(resources={'outputPeakQ31': 5, 'voiceBytes': 4, 'display': DISPLAY,
                                    'trackControl': {'stateBytes': 6, 'stateAlignment': 4, 'aux': [12]}})
        self.assertEqual(packing.gui_requests(shared)[1:], [(xymod.CONTROL_STATE, 16 * 8, 4)])
        bare = loader_source.export_symbols(())
        scratch = xymod.EXPORT_NAMES.index('stock_8d50e048')
        self.assertEqual(bare[scratch], 'stock_8d50e048')
        self.assertEqual(loader_source.export_symbols({'l2_loader', 'l2_wide'})[scratch], bare[scratch])
        self.assertEqual(loader_source.export_symbols({'l2_loader', 'l2_wide', 'l2_data'})[scratch],
                         'sdk_l2_file_buffer')
        self.assertEqual(bare[xymod.EXPORT_NAMES.index('_sdk_control_display')], 'kit_missing')
        # A file-only Four LFOs build has no controller to supply the page keys.
        keys = xymod.EXPORT_NAMES.index('sdk_control_page_keys')
        self.assertEqual(bare[keys], 'kit_missing')
        self.assertEqual(loader_source.export_symbols({'control'})[keys], 'sdk_control_page_keys')
        self.assertEqual(loader_source.export_symbols({'control'})[xymod.EXPORT_NAMES.index('_sdk_control_display')], '_sdk_control_display')
        services = {name: service for name, service in xymod.EXPORTS['services'].items() if name != 'comment'}
        # Left out: kit_absent for an export whose 0 means none (a kit's tone offset without a player giving one), else
        # kit_missing, which the loader refuses a file for importing.
        none = loader_source.answers_none()
        self.assertIn('sdk_tone_voice_offset', none)
        self.assertEqual({name for name, symbol in zip(xymod.EXPORT_NAMES, bare) if symbol == 'kit_absent'}, set(none))
        self.assertEqual({name for name, symbol in zip(xymod.EXPORT_NAMES, bare) if symbol == 'kit_missing'}, set(services) - none)
        self.assertEqual(loader_source.export_symbols(set(services.values())), xymod.EXPORT_SYMBOLS)
        self.assertLessEqual(set(services.values()), set(config()['services']))

    def test_qualification(self):
        self.assertIsNone(eligible.disqualified(machine(resources={'sharedBytes': 131332})))
        self.assertIsNone(eligible.disqualified(machine(resources={'trackControl': True})))  # the GUI part runs it
        # Hidden pages are the control service's, which every loader base links; the mask is in DESC.
        hidden = machine()
        hidden.definition['hidePages'] = ['envelope']
        self.assertIsNone(eligible.disqualified(hidden))


BODY = r"""
    .text
    .global _body_factory
_body_factory:
    CALL ___udivsi3;
    JUMP.L ___udivsi3;
    CALL _body_name;
    P0.L = _table;
    P0.H = _table;
    P1.L = _voices + 8;
    P1.H = _voices + 8;
    RTS;
    .global _body_name
_body_name:
    RTS;
    .data
    .align 4
_table:
    .long _body_name
    .long _memset
    .long _state + 4
    .long _voices + 36
    .bss
    .align 4
_state:
    .space 64
    .section .bss.~oxl_voices,"aw",@nobits
    .align 8
_voices:
    .space 40
"""
GUI = r"""
    .text
    .global _gui_reset
_gui_reset:
    CALL ___udivsi3;
    RTS;
    .global _gui_render
_gui_render:
    CALL _gui_reset;
    P0.L = _shapes;
    P0.H = _shapes;
    RTS;
    .global _gui_valid
_gui_valid:
    JUMP.L _memset;
    .data
    .align 4
_shapes:
    .long _gui_valid
    .long _memset
    .long _scratch + 8
    .bss
    .align 4
_scratch:
    .space 24
"""
FIRMWARE = r"""
    .text
    .global ___udivsi3
___udivsi3:
    RTS;
    .global _memset
_memset:
    RTS;
"""


def toolchain():
    """The pinned tools' folder and the compiler's, as package_machines takes them, or None."""
    home = Path(os.environ.get('OPXY_TEST_COMPILER') or Path(__file__).parents[1] / 'local/toolchain')
    return (home / 'bin', home) if list((home / 'bin').glob('bfin-elf-g++*')) else None


def blackfin_tools():
    home = Path(os.environ.get('OPXY_TEST_COMPILER') or Path(__file__).parents[1] / 'local/toolchain') / 'bin'
    tools = {name: home / f'bfin-elf-{name}{".exe" if os.name == "nt" else ""}' for name in ('as', 'ld')}
    return tools if all(p.is_file() for p in tools.values()) else None


# The real machines' room (loader-test-11's log: `used=`), for the residency simulation.
FOOTPRINTS = {'karplus': 80984, 'sift': 20561, 'acidline': 30604, 'macroosc': 242624, 'choir': 408317, 'bitflip': 120397,
              'atlas': 65805, 'crease': 307657, 'mando': 213857, 'tandem': 37573, 'vader': 186241}


if __name__ == '__main__':
    unittest.main()


from test_sample_services import HOST_CXX  # noqa: E402


START_HARNESS = r'''
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace opxy { using u8 = uint8_t; using u32 = uint32_t; }
using opxy::u32;
#include "LoadContract.hpp"
using namespace opxy::platform::contract;
namespace contract = opxy::platform::contract;
static u32 read_all(const char* path, unsigned char* to, u32 room) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return ~0u;
    const u32 n = static_cast<u32>(std::fread(to, 1, room, f));
    std::fclose(f);
    return n;
}
static u32 no_crc(const char*, void*) { return ~0u; }
static const Kind* package(const char* id, void*) {
@PACKAGES@    (void)id;
    return nullptr;
}
int main(int argc, char** argv) {
    if (argc != 4) return 1;
    static Start s;
    static unsigned char text[kJsonBytes + 1], saved[kJsonBytes + 1];
    static Token tokens[kTokens];
    readSettings(s, text, read_all(argv[1], text, sizeof text), tokens);
    readNextStart(s, text, ~0u, tokens);
    readState(s, saved, read_all(argv[2], saved, sizeof saved), tokens);
@NUMBERS@
    assign(s, {pools, fixed, sizeof fixed / sizeof *fixed}, package, nullptr);
    static Planned slots[@SLOTS@];
    const u32 count = plan(s, slots, @SLOTS@, no_crc, package, [](const char*, void*) { return true; }, nullptr);
    std::printf("%s %u %u\n", kHows[s.state], s.given, count);
    for (u32 k = 0; k < count; ++k)
        std::printf("%s %u %u %u\n", slots[k].id, slots[k].number, slots[k].page, slots[k].outcome);
    if ((s.state == Ok || s.state == Missing) && s.given) {
        const u32 n = writeState(s, reinterpret_cast<char*>(text), sizeof text, saved, tokens);
        FILE* out = std::fopen(argv[3], "wb");
        if (!out || std::fwrite(text, 1, n, out) != n) return 2;
        std::fclose(out);
    }
}
'''


CONTRACT_HARNESS = r'''
#include <cstdio>
#include <cstring>
typedef unsigned int u32;
#include "LoadContract.hpp"

using namespace opxy::platform::contract;

u32 read(const char* path, unsigned char* text, u32 room) {
    FILE* file = std::fopen(path, "rb");
    if (!file) return ~0u;
    const u32 n = std::fread(text, 1, room, file);
    std::fclose(file);
    return n;
}

u32 packageCrc(const char* id, void*) {
    static const char crashy[kIdBytes] = "crashy";
    return compare(id, crashy) ? ~0u : 0x9f3a12bcu;
}

// The installed packages' kinds, by the first letters of their ids.
const Kind* packageKind(const char* id, void*) {
    static const Kind kinds[] = {{0, "en", Engines}, {3, "fx", Effects}, {4, "np", Players}, {5, "xt", Extensions}};
    for (const Kind& kind : kinds)
        if (!std::strncmp(id, kind.name, 2)) return &kind;
    return nullptr;
}

// `off` has a file that isn't a package; `crashy` and those of a kind have one that is.
bool isInstalled(const char* id, void*) {
    return packageKind(id, nullptr) || !std::strcmp(id, "crashy") || !std::strcmp(id, "off");
}

int startup_policy() {
    static Token tokens[kTokens];
    const char one[] = "{\"schema\":\"open-xy.starting\",\"schema_version\":1,\"attempts\":1}";
    const char two[] = "{\"schema\":\"open-xy.starting\",\"schema_version\":1,\"attempts\":2}";
    const char* records[] = {nullptr, one, two, "{\"schema\":\"open-xy.starting\",\"attempts\":1"};
    for (const char* text : records) {
        const u32 bytes = text ? std::strlen(text) : ~0u;
        const u32 prior = priorStartupAttempts(reinterpret_cast<const unsigned char*>(text), bytes, tokens);
        std::printf("%u %u %u\n", startupFallback(prior), armStartupAttempt(prior, true),
                    armStartupAttempt(prior, false));
    }
    const u32 before_wrap = ~0u - kStartupTicks / 2;
    std::printf("%u %u %u %u\n", startupComplete(false, before_wrap, before_wrap + kStartupTicks, kStartupTicks),
                startupComplete(true, before_wrap, before_wrap + kStartupTicks - 1, kStartupTicks),
                startupComplete(true, before_wrap, before_wrap + kStartupTicks, kStartupTicks),
                startupComplete(true, before_wrap, before_wrap + kStartupTicks + 1, kStartupTicks));
    return 0;
}

// The board messages (contract::chunk, take) for `total` rows of `per` bytes: per message
// "<total> <per> <chunks> <largest>", then what take made of every chunk in order, and of
// every chunk but the second, the message then sent again whole.
int chunks() {
    static unsigned char rows[@SLOTS@ * 7], got[@SLOTS@ * 7], m[kBoardBytes];
    const unsigned char tail[kTailBytes] = {1, 2, 3, 4, 5, 6};
    const u32 totals[] = {0, 1, 31, 32, 33, 34, 35, 64, 65, 72, 144, 164, 254, 255, 256, @SLOTS@};
    const u32 pers[] = {7, 1}, drops[] = {~0u, 1};
    for (u32 per : pers)
        for (u32 total : totals) {
            for (u32 i = 0; i < total * per; ++i) rows[i] = static_cast<unsigned char>(i * 31 + 7);
            for (u32 drop : drops) {
                Assembly a = {};
                std::memset(got, 0, sizeof got);
                u32 count = 0, largest = 0, whole = 0;
                for (u32 index = 0;; ++index) {
                    const u32 bytes = chunk(m, 1, rows, total, per, index, per == 7 ? tail : nullptr, per == 7 ? 6 : 0);
                    if (!bytes) break;
                    ++count;
                    largest = bytes > largest ? bytes : largest;
                    if (index != drop) whole += take(a, m, bytes, got, per, @SLOTS@);
                }
                if (drop != ~0u && count > 1) {
                    if (whole) return 3;
                    for (u32 index = 0; const u32 bytes = chunk(m, 1, rows, total, per, index, per == 7 ? tail : nullptr, per == 7 ? 6 : 0); ++index)
                        whole += take(a, m, bytes, got, per, @SLOTS@);
                }
                const bool same = !std::memcmp(rows, got, a.got * per);
                const bool tailed = a.tailBytes == (per == 7 ? 6u : 0u) && (per != 7 || !std::memcmp(a.tail, tail, 6));
                std::printf("%u %u %u %u %s whole=%u got=%u same=%d tail=%d\n", total, per, count, largest,
                            drop == ~0u ? "all" : "lost", whole, a.got, same, tailed);
            }
        }
    unsigned char bad[kBoardBytes] = {1, 3, 0, 2, 0, 2};  // two rows from row 2 of 3: past the end
    Assembly a = {};
    std::printf("bad %d %d\n", take(a, bad, kChunkHead + 14, got, 7, @SLOTS@), take(a, bad, 3, got, 7, @SLOTS@));
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 2 && !std::strcmp(argv[1], "startup")) return startup_policy();
    if (argc == 2 && !std::strcmp(argv[1], "chunks")) return chunks();
    if (argc != 4) return 1;
    static Start start;
    if (leftReason(start, "xt1", true, packageKind, nullptr) != 19 ||
        leftReason(start, "xt1", false, packageKind, nullptr) != 17 ||
        leftReason(start, "en1", true, packageKind, nullptr) != 26) return 4;
    static unsigned char text[kJsonBytes + 1], saved[kJsonBytes + 1];
    static Token tokens[kTokens];
    readSettings(start, text, read(argv[1], text, sizeof text), tokens);
    readNextStart(start, text, read(argv[2], text, sizeof text), tokens);
    readState(start, saved, read(argv[3], saved, sizeof saved), tokens);
    std::printf("%s %s %d %s\n", kHows[start.settings], kHows[start.nextStart], start.noModules, kHows[start.state]);
    for (u32 i = 0; i < start.enabledCount; ++i) std::printf("enabled %s\n", start.enabled[i]);

    u32 engines[193], pages[173], taken[4][8] = {}, reserved[4][8] = {};
    const u32 effects[] = {1, 8, 34, 35}, players[] = {6, 7, 8};
    if (start.salvaged) std::printf("salvaged\n");
    for (u32 i = 0; i < 193; ++i) engines[i] = 63 + i;
    for (u32 i = 0; i < 173; ++i) pages[i] = 82 + i;
    taken[Engines][1] = 1u << 31 | 1u << 3;
    taken[Engines][2] = 1u;
    taken[Effects][1] = 1u << 3;
    taken[Players][0] = 1u << 6;
    taken[Pages][2] = 1u << 18;
    reserved[Engines][3] = 1u << 4;
    reserved[Pages][3] = 1u << 5;
    const Pool pools[] = {{engines, 193, taken[Engines], reserved[Engines]}, {effects, 4, taken[Effects], reserved[Effects]},
                          {players, 3, taken[Players], reserved[Players]}, {pages, 173, taken[Pages], reserved[Pages]}};
    // enbase's number is one the base has.
    const Fixed fixed[] = {{"enfix", Engines, 34, 83}, {"fxfix", Effects, 1, 0}, {"enbase", Engines, 35, 82}};
    assign(start, {pools, fixed, 3}, packageKind, nullptr);
    std::printf("given %u\n", start.given);
    for (u32 i = 0; i < start.heldCount; ++i)
        if (start.held[i].moved) std::printf("moved %s\n", start.held[i].id);

    static Planned slots[@SLOTS@];
    const u32 count = plan(start, slots, @SLOTS@, packageCrc, packageKind, isInstalled, nullptr);
    for (u32 i = 0; i < count; ++i) {
        const Planned& slot = slots[i];
        std::printf("slot %s %u %u %u %s\n", slot.id, slot.number, slot.page, slot.outcome, slot.kind ? slot.kind->name : "none");
    }
    if (start.state == Ok || (start.state == Missing && start.given)) {
        const u32 n = writeState(start, reinterpret_cast<char*>(text), sizeof text, saved, tokens);
        std::fwrite(text, 1, n, stdout);
    }
}
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeContractTests(unittest.TestCase):
    @staticmethod
    def start_program(root, base, kinds=None):
        """A program that makes a start of a base's loader on the host: `base` is contract.assign's pools, taken,
        fixed and reserved numbers, `kinds` the pool of each installed package. Arguments: settings.json, state.json
        and where to write the new one. Prints how the state read, what was given, and each slot."""
        bits = lambda numbers: ', '.join(f'{w:#010x}u' for w in loader_source.bitmask_words(numbers))
        taken, reserved = base['taken'], base.get('reserved') or {}
        rows = ''.join(f'    const u32 pool_{p}[] = {{{", ".join(map(str, base["pools"][p]))}}}, '
                       f'taken_{p}[8] = {{{bits(taken[p])}}}, reserved_{p}[8] = {{{bits(reserved.get(p, ()))}}};\n'
                       for p in loader_source.TAKEN_POOLS)
        pools = ', '.join(f'{{pool_{p}, sizeof pool_{p} / 4, taken_{p}, reserved_{p}}}' for p in loader_source.TAKEN_POOLS)
        packages = ''.join(f'    if (!std::strcmp(id, "{id}")) {{ static const Kind kind{{1, "{pool}", {pool.capitalize()}s}}; return &kind; }}\n'
                           for id, pool in (kinds or {}).items())
        source = root / 'start.cpp'
        program = source.with_suffix('.exe' if os.name == 'nt' else '')
        source.write_text(START_HARNESS.replace('@SLOTS@', str(xymod.SLOTS)).replace('@PACKAGES@', packages).replace(
            '@NUMBERS@', f'{rows}    const Pool pools[] = {{{pools}}};\n'
                         f'    const Fixed fixed[] = {{{loader_source.fixed_rows()}}};'), encoding='utf-8')
        subprocess.run([HOST_CXX, PORTABLE_STD, *LOADER_INCLUDES, '-O1', '-o', str(program), str(source)], check=True, capture_output=True)
        return program

    @staticmethod
    def build_contract(root):
        harness, program = root / 'contract_test.cpp', root / ('contract_test.exe' if os.name == 'nt' else 'contract_test')
        harness.write_text(CONTRACT_HARNESS.replace('@SLOTS@', str(xymod.SLOTS)), encoding='utf-8')
        subprocess.run([HOST_CXX, PORTABLE_STD, *LOADER_INCLUDES, '-O1', '-o', str(program), str(harness)], check=True, capture_output=True)
        return program

    def test_firmware_reads_the_same_contract_files_and_makes_the_same_start_plan(self):
        from tooling import contract as C

        def document(schema, **fields):
            return json.dumps(dict(schema=f'open-xy.{schema}', schema_version=1, **fields)).encode()

        enabled = document('settings', modules={'zeta': {'enabled': True}, 'a': {'enabled': True},
                                               'crashy': {'enabled': True}, 'off': {'enabled': False}})
        held = C.write_state({'crashy': (200, 220), 'off': (95, 96)}, {'crashy': (0x9F3A12BC, 'crashed')})
        several = C.write_state({'a': (90, 91), 'crashy': (200, 220), 'off': (95, 96), 'zeta': (97, 98)},
                                {'crashy': (0x9F3A12BC, 'crashed')})
        no_modules = document('next-start', no_modules=True)
        newer = held.replace(b'"schema_version": 1', b'"schema_version": 2')
        duplicate = enabled.replace(b'"zeta":', b'"a":')
        escaped_key = enabled.replace(b'"a":', b'"\\u0061":').replace(b'"enabled"', b'"enabl\\u0065d"')
        escaped_duplicate = duplicate.replace(b'"a":', b'"\\u0061":', 1)
        bad_types = document('settings', modules={'a': {'enabled': 1}}, options=[])
        clash = C.write_state({'a': (100, 100), 'b': (100, 101)}, {})
        overflow = document('settings', modules={'a': {'enabled': True}}, options={'huge': 'z' * 32768})
        many = document('settings', modules={f'm{i:03d}': {'enabled': True} for i in range(100)})
        over_old_limit = document('settings', modules={f'en{i:03d}': {'enabled': True} for i in range(164)})
        kinds = document('settings', modules={id: {'enabled': True} for id in ('fxa', 'fxb', 'npa', 'npb', 'ena', 'zeta')})
        fixed = document('settings', modules={id: {'enabled': True} for id in ('enfix', 'fxfix', 'fxa', 'enbase')})
        extensions = document('settings', modules={id: {'enabled': id != 'xtc'} for id in ('xta', 'xtb', 'xtc', 'ena', 'zeta',
                                                                                    'xt' + 'x' * 17, 'xt' + 'x' * 18)})
        effects = document('settings', modules={f'fx{i}': {'enabled': True} for i in range(6)})
        kinds_held = C.write_state({'fxa': (8, 90, 'effect'), 'fxb': (35, 91, 'effect'), 'npa': (6, 92, 'player'),
                                    'npb': (8, 93, 'player'), 'ena': (90, 82)}, {})
        kinds_moved = C.write_state({'fxa': (90, 90), 'npa': (8, 91, 'effect'), 'ena': (7, 92, 'player'),
                                     'fxz': (91, 93)}, {})
        shared = C.write_state({'a': (34, 100), 'b': (34, 101, 'effect')}, {})
        apart = C.write_state({'a': (34, 100), 'b': (34, 101, 'player')}, {})
        two_kinds = apart.replace(b'"player": 34', b'"player": 34, "engine": 35')
        no_kind = apart.replace(b'"player": 34', b'"kit": 34')
        cases = {
            'missing': (None, None, None),
            'normal': (enabled, None, held),
            'unsorted held and skipped with interleaved new IDs': (enabled, None, document(
                'state', numbers={k: dict(engine=i, page=i) for i, k in enumerate(('zzz', 'off', 'crashy', 'bbb'), 101)},
                skipped={k: dict(crc32='9f3a12bc', reason='crashed') for k in ('zzz', 'crashy', 'aaa')})),
            'reverse order with more held than enabled': (many, None, document(
                'state', numbers={f'm{i:03d}': dict(engine=i, page=i) for i in range(150, 0, -1)})),
            'missing state assigns fresh numbers': (enabled, None, None),
            'damaged state holds no new numbers': (enabled, None, b'{not json'),
            'one-shot safe boot': (enabled, no_modules, held),
            'newer state is read without assigning': (enabled, None, newer),
            'newer next-start defaults to safe boot': (enabled, no_modules.replace(b': 1', b': 7'), held),
            'duplicate keys': (duplicate, None, held),
            'escaped names': (escaped_key, None, held),
            'equivalent duplicate keys': (escaped_duplicate, None, held),
            'wrong types': (bad_types, document('next-start', no_modules='yes'), held),
            'colliding held engine IDs': (enabled, None, clash),
            'damage among the pools': (enabled, None, several.replace(b'"engine": 90', b'"effect": 97').replace(
                b'"engine": 95', b'"player": 97') + b'}'),
            'one bad entry': (enabled, None, held.replace(b'"engine": 95', b'"engine": 999')),
            'state cut off': (enabled, None, several[:several.index(b'"zeta"') + 9]),
            'a quote lost in state': (enabled, None, several.replace(b'"a":', b'a":')),
            'a skip that is damaged': (enabled, None, several.replace(b'9f3a12bc', b'9f3a12b')),
            'a damaged state holds a number the base has': (enabled, None, several.replace(b'"engine": 90', b'"engine": 64') + b'}'),
            'held numbers the base has now': (enabled, None, C.write_state({'a': (64, 100), 'zeta': (101, 82), 'off': (102, 103)}, {})),
            'oversized settings': (overflow, None, held),
            'more than 64 slots': (many, None, None),
            'past the former slot limit': (over_old_limit, None, None),
            'more extensions than rows': (document('settings', modules={
                f'xt{i:03d}': {'enabled': True} for i in range(17)}), None, None),
            'each kind from its pool': (kinds, None, None),
            'more effects than numbers': (effects, None, None),
            'held numbers of every kind': (kinds, None, kinds_held),
            'another kind installed under a held id': (kinds, None, kinds_moved),
            'an effect holding an engine number': (enabled, None, shared),
            'a player beside an engine of its number': (enabled, None, apart),
            'a number of two kinds': (enabled, None, two_kinds),
            'a number of no kind': (enabled, None, no_kind),
            'fixed machines that hold their numbers': (fixed, None, C.write_state(
                {'enfix': (34, 83), 'fxfix': (1, 90, 'effect')}, {})),
            'fixed machines that hold none': (fixed, None, None),
            'fixed machines that hold others': (fixed, None, C.write_state(
                {'enfix': (203, 239), 'fxfix': (35, 171, 'effect'), 'enbase': (90, 91)}, {})),
            'fixed numbers another mod holds': (fixed, None, C.write_state(
                {'enfix': (203, 239), 'fxa': (34, 83, 'effect'), 'zeta': (91, 92)}, {})),
            'a fixed number another mod cannot leave': (document('settings', modules={'enfix': {'enabled': True}}), None, C.write_state(
                {'fxa': (34, 90, 'effect'), 'fxb': (1, 91, 'effect'), 'fxc': (8, 92, 'effect'), 'enfix': (203, 239)}, {})),
            'fixed numbers of machines that are not there': (enabled, None, C.write_state(
                {'a': (34, 83, 'effect'), 'off': (1, 96, 'effect')}, {})),
            'a fixed machine of another kind': (document('settings', modules={'fxfix': {'enabled': True}}), None,
                                                C.write_state({'fxfix': (1, 90)}, {})),
            'a damaged state of fixed machines': (fixed, None, C.write_state(
                {'enfix': (34, 83), 'fxa': (1, 90, 'effect'), 'zeta': (91, 92)}, {}) + b'}'),
            'reserved numbers that are held': (enabled, None, C.write_state({'a': (100, 101), 'zeta': (97, 98)}, {})),
            'reserved numbers are given last': (document('settings', modules={f'm{i:03d}': {'enabled': True} for i in range(140)}), None, None),
            'no page is left': (enabled, None, C.write_state({f'm{i:03d}': (66 + i, 83 + i) for i in range(172)}, {})),
            'the reserved page is the last one left': (enabled, None, C.write_state(
                {f'm{i:03d}': (66 + i, 84 + i) for i in range(171) if 84 + i != 101}, {})),
            'held numbers without a page': (enabled, None, C.write_state({'a': (90, None), 'off': (95, None), 'zeta': (97, 98)}, {})),
            'a damaged state without a page': (enabled, None, C.write_state({'a': (90, None), 'zeta': (97, 98)}, {}) + b'}'),
            'extensions among the machines': (extensions, None, C.write_state({'zeta': (90, 90)}, {'xtb': (7, 'crashed')})),
            'extensions with no state': (extensions, None, None),
            'extensions with a damaged state': (extensions, None, b'{not json'),
            'extensions this start without modules': (extensions, no_modules, None),
            'an extension installed under a held id': (extensions, None, C.write_state(
                {'xta': (90, 90), 'xtz': (91, 91)}, {})),
            'what a later version adds': (enabled, None, Contract.LATER),
            'what a later version adds, by kind': (kinds, None, Contract.LATER),
            'a number given back that an addition may hold': (kinds, None, Contract.LATER.replace(b'"mine"', b'"fxa"').replace(b'"second":92', b'"second":90')),
            'a fixed number that an addition may hold': (fixed, None, Contract.LATER.replace(b'"second":92', b'"second":34')),
            'a later version with another range': (enabled, None, Contract.LATER.replace(
                b'"schema_version":1', b'"schema_version":2').replace(b'"page":95', b'"page":1000')),
            'more entries of another form than mods': (enabled, None, document('state', numbers={f'k{i}': i for i in range(257)})),
            'an addition that fills the file': (enabled, None, Contract.LATER.replace(b'null', b'"' + b'x' * 32150 + b'"')),
        }
        # What the harness's base has of these; enbase it has itself.
        numbers_of_base = dict(fixed={'enfix': C.Numbers(34, 83), 'fxfix': C.Numbers(1, None, 'effect'),
                                      'enbase': C.Numbers(35, 82)}, reserved={'engine': {100}, 'page': {101}})
        # The same with a byte lost, doubled or changed, or a piece moved: Python and the firmware agree on each.
        random, whole = Random(1), Contract.LATER
        for i in range(200):
            at, end = sorted(random.sample(range(len(whole)), 2))
            to = random.randrange(len(whole))
            cases[f'mutated {i}'] = (enabled, None, (
                whole[:at] + whole[at + 1:], whole[:at] + whole[at:at + 1] + whole[at:],
                whole[:at] + random.choice(b'{}[]",:0129eaz\\ -.').to_bytes(1, 'big') + whole[at + 1:],
                whole[:to] + whole[at:min(end, at + 30)] + whole[to:])[i % 4])
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            program = self.build_contract(root)
            for label, (settings, next_start, state) in cases.items():
                with self.subTest(label=label):
                    paths = [root / f'{name}.json' for name in ('settings', 'next-start', 'state')]
                    for path, data in zip(paths, (settings, next_start, state)):
                        if data is None:
                            path.unlink(missing_ok=True)
                        else:
                            path.write_bytes(data)
                    out = subprocess.run([str(program), *map(str, paths)], check=True, capture_output=True, text=True, encoding='utf-8',
                                         timeout=10).stdout
                    ids, _, settings_how = C.settings(settings)
                    no_mods, next_how = C.next_start(next_start)
                    numbers, skipped, state_how = C.state(state)
                    kinds = {'fx': 'effect', 'np': 'player', 'en': 'engine', 'xt': 'extension'}
                    kinds = {id: kinds[id[:2]] for id in {*ids, *numbers} if id[:2] in kinds}
                    damaged = state_how == C.INVALID
                    if damaged:
                        taken = Contract.POOLS[1]
                        others = lambda id: set().union(*(f.slots() for other, f in numbers_of_base['fixed'].items() if other != id))
                        numbers = {id: n for id, n in C.salvage(state).items()
                                   if n.number not in taken[n.pool] and n.page not in taken[C.PAGE] and
                                   not n.slots() & others(id) and kinds.get(id) != 'extension'}
                    assigned = C.assign(ids, numbers, *Contract.POOLS, kinds, kept=C.kept(state), **numbers_of_base) if C.can_assign(state_how) else {}
                    # One that only gets the page it lacked has not moved.
                    moved = [id for id in sorted(assigned) if id in numbers and assigned[id] is not None and
                             assigned[id] != numbers[id]._replace(page=numbers[id].page or assigned[id].page)]
                    numbers.update(assigned)
                    numbers = {id: held for id, held in numbers.items() if held is not None}
                    slots, _ = C.plan(ids, numbers, skipped, state_how, {**dict.fromkeys([*kinds, 'off'], 0), 'crashy': 0x9F3A12BC}, no_mods,
                                      extensions=[id for id, kind in kinds.items() if kind == 'extension'])
                    outcomes = {'load': 0, 'off': 22, 'not-installed': 1, 'skipped': 24, 'no-modules': 25, 'damaged': 26}
                    lines = [f'{settings_how} {next_how} {int(no_mods)} {state_how}']
                    lines += [f'enabled {id}' for id in ids] + ['salvaged'] * damaged + [f'given {len(assigned)}']
                    lines += [f'moved {id}' for id in moved]
                    lines += [f'slot {id} {number} {page} {outcomes[outcome]} {id[:2] if id in kinds else "none"}'
                              for id, number, page, outcome in slots]
                    expected = '\n'.join(lines) + '\n'
                    if state_how == C.OK or (state_how == C.MISSING and assigned):
                        after = C.write_state(numbers, skipped, state)
                        expected += after.decode('utf-8') if C.state(after)[2] == C.OK else ''  # too long: not written
                    self.assertEqual(out, expected)

    def test_every_saved_machine_and_extension_fits_even_when_the_last_machine_is_disabled(self):
        from tooling import contract as C
        pools, taken = loader_source.base_numbers(())
        from tooling.pipeline import config
        fixed = C.fixed_numbers(config()['identities'])
        kinds = {id: n.pool for id, n in fixed.items()}
        kinds.update({f'm{i:03d}': pool for i, pool in enumerate(
            [C.ENGINE] * 193 + [C.EFFECT] * 33 + [C.PLAYER] * 26)})
        held = C.assign(sorted(kinds), {}, pools, taken, kinds, fixed=fixed)
        self.assertEqual(len(held), C.MAX_HELD)
        extensions = [f'xt{i:02d}' for i in range(C.MAX_EXTENSIONS)]
        enabled = sorted([*list(held)[:C.MAX_ENABLED - len(extensions)], *extensions])
        kinds.update(dict.fromkeys(extensions, 'extension'))
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            program = self.start_program(root, dict(pools=pools, taken=taken), kinds)
            settings, state, after = (root / s for s in ('settings', 'state', 'after'))
            state.write_bytes(C.write_state(held, {}))
            for ids in (sorted(held), enabled):
                settings.write_bytes(C.merge_settings(None, ids))
                lines = subprocess.run([program, settings, state, after], check=True, timeout=10,
                                       capture_output=True, text=True).stdout.splitlines()
                plan, left = C.plan(ids, held, {}, C.OK, kinds, False, extensions=extensions)
                self.assertFalse(left)
                self.assertEqual(len(plan), len(set(held) | set(ids)))
                self.assertEqual(lines, [f'ok 0 {len(plan)}', *[
                    f'{id} {number} {page} {0 if outcome == "load" else 22}' for id, number, page, outcome in plan]])
                self.assertFalse(after.exists())

    def test_fresh_device_missing_state_assigns_numbers_with_base_bitmasks(self):
        # Regression: a fresh device (state.json absent, e.g. WebUSB/ZIP loader-base install)
        # must assign deterministic numbers from the base's pools and taken bitmasks, write
        # state.json, and plan the exact same numbers on the next read (GUI-after-audio or reboot).
        from tooling import contract as C
        built_in = [SimpleNamespace(id='ringmod', kind='effect', loadable=False, identity={'effect': 1, 'page': 21})]
        pools, taken = loader_source.base_numbers(built_in)
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            exe = self.start_program(root, dict(pools=pools, taken=taken))
            settings_path = root / 'settings.json'
            state_path = root / 'state.json'
            settings_path.write_bytes(C.merge_settings(None, ['additive', 'gem']))
            # Boot 1: state.json absent -> assigns fresh numbers for both synths and writes state.json.
            boot1 = subprocess.run([str(exe), str(settings_path), str(state_path), str(state_path)],
                                   check=True, capture_output=True, text=True, timeout=10).stdout.splitlines()
            expected = C.assign(['additive', 'gem'], {}, pools, taken)
            self.assertEqual(set(expected), {'additive', 'gem'})
            self.assertEqual(boot1, [
                'missing 2 2',
                f"additive {expected['additive'][0]} {expected['additive'][1]} 0",
                f"gem {expected['gem'][0]} {expected['gem'][1]} 0",
            ])
            self.assertTrue(state_path.is_file())
            written_numbers, written_skipped, written_how = C.state(state_path.read_bytes())
            self.assertEqual((written_numbers, written_skipped, written_how), (expected, {}, C.OK))
            for mod_id, (eng, page, _pool) in written_numbers.items():
                self.assertIn(eng, pools['engine'], mod_id)
                self.assertIn(page, pools['page'], mod_id)
                self.assertNotIn(eng, taken['engine'], mod_id)
                self.assertNotIn(page, taken['page'], mod_id)
            # Boot 2 (or GUI reading after audio writes): state=ok, given=0, identical numbers.
            boot2 = subprocess.run([str(exe), str(settings_path), str(state_path), str(state_path)],
                                   check=True, capture_output=True, text=True, timeout=10).stdout.splitlines()
            self.assertEqual(boot2, [
                'ok 0 2',
                f"additive {expected['additive'][0]} {expected['additive'][1]} 0",
                f"gem {expected['gem'][0]} {expected['gem'][1]} 0",
            ])

    def test_a_stock_page_is_one_rule_for_sdk_build_and_the_builder(self):
        # sdk.py build (tooling/native/loaded.py) and the site (builder/core.mjs packagedNumbers) seed state.json from the
        # same layout: a machine is on a stock page by its page number alone, whatever its display says.
        layout = json.loads((xymod.ROOT / 'tests/fixtures/layout_0_0_8.json').read_text(encoding='utf-8'))
        rules = config()['identities']
        script = '''
import {packagedNumbers} from './builder/core.mjs';
const {machines, rules} = JSON.parse(process.argv[1]);
process.stdout.write(JSON.stringify(packagedNumbers(machines, Object.keys(machines), rules)));
'''
        site = json.loads(subprocess.run(['node', '--input-type=module', '-e', script, json.dumps(dict(machines=layout['machines'], rules=rules))],
                                         cwd=xymod.ROOT, check=True, capture_output=True, timeout=30).stdout)
        for display in ('stock', 'own'):
            for id, n in layout['machines'].items():
                with self.subTest(id=id, display=display):
                    held = native.loaded.state_entry(numbered(id, n, display), rules)
                    self.assertEqual({held.pool: held.number, 'page': held.page}, site[id])

    def test_numbers_of_an_older_open_xy_stay_through_the_first_start(self):
        # An Open-XY with its machines built in is replaced by one that loads them from files: the builder writes its
        # numbers into state.json, then the first start reads them. Projects find a machine by its number.
        from tooling import contract as C
        from tooling.machines import FIXED_NUMBERS, site_reserved
        layout = json.loads((xymod.ROOT / 'tests/fixtures/layout_0_0_8.json').read_text(encoding='utf-8'))
        pool = lambda n: next(p for p in C.NUMBER_POOLS if p in n)
        old = {id: (pool(n), n[pool(n)]) for id, n in layout['machines'].items()}
        rules = config()['identities']
        script = '''
import {ownPages, packagedNumbers, seedState} from './builder/core.mjs';
const {kit, machines, ids} = JSON.parse(process.argv[1]);
process.stdout.write(seedState(null, packagedNumbers(machines, ids, kit.profile.identities), ownPages(kit)));
'''
        kit = dict(profile=dict(identities=rules), fixed=FIXED_NUMBERS, reserved=site_reserved())
        base = dict(zip(('pools', 'taken'), loader_source.base_numbers(())), reserved=loader_source.reserved_numbers())
        for ids in (list(old), layout['selected'], ['karplus']):  # what the state holds; the fixed machines' may be missing
            with self.subTest(ids=len(ids)), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                seeded = subprocess.run(['node', '--input-type=module', '-e', script, json.dumps(dict(kit=kit, machines=layout['machines'], ids=ids))],
                                        cwd=xymod.ROOT, check=True, capture_output=True, timeout=30).stdout
                seeds = {id: native.loaded.state_entry(numbered(id, n), rules) for id, n in layout['machines'].items() if id in ids}
                self.assertEqual(seeded, C.seed(None, seeds))  # sdk.py build's
                settings, state = root / 'settings.json', root / 'state.json'
                settings.write_bytes(C.merge_settings(None, layout['selected']))
                state.write_bytes(seeded)
                program = self.start_program(root, base, {id: old[id][0] for id in layout['selected']})
                subprocess.run([str(program), str(settings), str(state), str(state)], check=True, capture_output=True, timeout=10)
                now, _skipped, how = C.state(state.read_bytes())
                self.assertEqual(how, C.OK)
                if len(ids) == 1:
                    self.assertEqual({id: now[id].number for id in FIXED_NUMBERS}, {id: old[id][1] for id in FIXED_NUMBERS})
                    continue
                self.assertEqual({id: (n.pool, n.number) for id, n in now.items()}, {id: old[id] for id in ids})
                for id, n in now.items():
                    if (page := layout['machines'][id]['page']) not in (2, 7, 21):
                        self.assertEqual(n.page, page, id)

    def test_held_numbers_colliding_with_new_base_are_reassigned_deterministically(self):
        # Regression: when a user flashes a new base containing built-in machines (e.g. players
        # such as chords/scales) whose page or engine numbers collide with entries already held
        # in state.json from an earlier base, both roles must deterministically move only the
        # colliding number(s) to free pool slots and persist the repaired state.json; and
        # sdk_startup_screen must register built-in screens before loaded synths.
        from tooling import contract as C, startup as S
        rendered = S.render(control=True, aux=True, loadable=True)
        self.assertLess(rendered.index('kind::kPlayer) record(i).register_screen();'),
                        rendered.index('sdk_loader_event(3);'))
        self.assertLess(rendered.index('sdk_loader_event(3);'), rendered.index('sdk_aux_startup();'))
        built_in = [
            SimpleNamespace(id='chords', kind='player', loadable=False, identity={'player': 20, 'page': 172}),
            SimpleNamespace(id='scales', kind='player', loadable=False, identity={'player': 24, 'page': 142}),
            SimpleNamespace(id='dust', kind='drum', loadable=False, identity={'engine': 100, 'page': 101}),
        ]
        pools, taken = loader_source.base_numbers(built_in)
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            exe = self.start_program(root, dict(pools=pools, taken=taken))
            settings_path, state_path = root / 'settings.json', root / 'state.json'
            ids = ['alpha', 'hwander', 'mmens', 'safe']
            settings_path.write_bytes(C.merge_settings(None, ids))
            # Deliberately write unsorted keys in state.json to verify key-order independence.
            prior = {'safe': (115, 116), 'mmens': (112, 172), 'hwander': (113, 142), 'alpha': (100, 105)}
            state_path.write_bytes(json.dumps({
                'schema': C.SCHEMAS[C.STATE], 'schema_version': 1,
                'numbers': {k: {'engine': v[0], 'page': v[1]} for k, v in prior.items()}, 'skipped': {},
            }).encode('utf-8'))
            repaired = C.assign(ids, prior, pools, taken)
            self.assertEqual(set(repaired), {'alpha', 'hwander', 'mmens'})
            # Page-only collisions keep their engine numbers untouched; engine-only collision keeps its page.
            self.assertEqual(repaired['mmens'][0], 112)
            self.assertNotEqual(repaired['mmens'][1], 172)
            self.assertEqual(repaired['hwander'][0], 113)
            self.assertNotEqual(repaired['hwander'][1], 142)
            self.assertNotEqual(repaired['alpha'][0], 100)
            self.assertEqual(repaired['alpha'][1], 105)
            after = {**{id: C.Numbers(*n) for id, n in prior.items()}, **repaired}
            boot1 = subprocess.run([str(exe), str(settings_path), str(state_path), str(state_path)],
                                   check=True, capture_output=True, text=True, timeout=10).stdout.splitlines()
            self.assertEqual(boot1, [
                'ok 3 4',
                *[f'{k} {after[k][0]} {after[k][1]} 0' for k in sorted(ids)],
            ])
            written, _, how = C.state(state_path.read_bytes())
            self.assertEqual((written, how), (after, C.OK))
            self.assertEqual(len({n.number for n in written.values()}), 4)
            self.assertEqual(len({n.page for n in written.values()}), 4)
            for mod_id, (e, p, _pool) in written.items():
                self.assertNotIn(e, taken['engine'], mod_id)
                self.assertNotIn(p, taken['page'], mod_id)
            # Second boot with repaired state.json: given=0, stable numbers.
            boot2 = subprocess.run([str(exe), str(settings_path), str(state_path), str(state_path)],
                                   check=True, capture_output=True, text=True, timeout=10).stdout.splitlines()
            self.assertEqual(boot2, [
                'ok 0 4',
                *[f'{k} {after[k][0]} {after[k][1]} 0' for k in sorted(ids)],
            ])

    def test_board_messages_go_in_chunks_of_at_most_249_bytes(self):
        # Each chunk fits the board link and a whole message comes back row for row with its tail.
        # With a chunk lost it isn't whole, and the same message sent again is.
        with tempfile.TemporaryDirectory() as temp:
            program = self.build_contract(Path(temp))
            lines = subprocess.run([str(program), 'chunks'], check=True, capture_output=True, text=True,
                                   timeout=10).stdout.splitlines()
        expected = []
        for per in (7, 1):
            rows = (249 - 6 - 6) // per
            for total in (0, 1, 31, 32, 33, 34, 35, 64, 65, 72, 144, 164, 254, 255, 256, xymod.SLOTS):
                count = max(1, -(-total // rows))
                largest = 6 + min(total, rows) * per + (6 if per == 7 and count == 1 else 0)
                if per == 7 and count > 1:
                    largest = max(largest, 6 + (total - (count - 1) * rows) * per + 6)
                expected += [f'{total} {per} {count} {largest} {case} whole=1 got={total} same=1 tail=1'
                             for case in ('all', 'lost')]
        expected.append('bad 0 0')
        self.assertEqual(lines, expected)
        self.assertTrue(all(int(line.split()[3]) <= 249 for line in lines[:-1]))

    def test_two_unfinished_starts_fall_back_and_only_a_completed_started_run_clears(self):
        with tempfile.TemporaryDirectory() as temp:
            program = self.build_contract(Path(temp))
            run = subprocess.run([str(program), 'startup'], check=True, capture_output=True, text=True, timeout=10)
        self.assertEqual(run.stdout.splitlines(), [
            '0 1 0',  # No file: arm attempt one only if loading modules.
            '0 2 0',  # One unfinished start: a no-modules boot leaves the marker alone.
            '1 0 0',  # Two unfinished starts: fallback, without arming a third.
            '1 0 0',  # An interrupted or malformed published record also holds modules off.
            '0 0 1 1',  # No completion before agreement or the elapsed threshold, including wrap.
        ])


PRESET_TYPE_HARNESS = r'''
#include <cstdio>
#include <cstring>
#include "Registration.hpp"
using opxy::u32;
using opxy::platform::registry::StockString;
struct { char name[16]; } slots[1] = {{"Sift"}};
const char* after(const char* text, const char* prefix) {
    const size_t n = std::strlen(prefix);
    return std::strncmp(text, prefix, n) ? nullptr : text + n;
}
const char* contentPath(const char* path) { return after(path, "content/"); }
bool contentSlots() { return true; }
u32 slotOf(const char* name, u32 n) { return n == 4 && !std::strncmp(name, "sift", n) ? 0 : 1; }
bool virtualPresets(u32 k) { return k == 0; }
#include "preset_type.cpp"
int main() {
    char path_text[] = "content/presets/sift/a.json";
    char* const at = path_text;
    StockString path = {}, type;
    std::memcpy(path.text, &at, sizeof at);
    path.length = sizeof path_text - 1, path.capacity = 31;
    std::memset(&type, 0xfe, sizeof type);
    const int wrote = sdkLoaderPresetType(&type, &path);
    std::printf("%d %s %u %u\n", wrote, type.text, type.length, type.capacity);
}
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimePresetTypeTests(unittest.TestCase):
    def test_the_type_is_built_in_an_uninitialized_return_slot(self):
        platform = xymod.ROOT / 'sdk/platform/opxy-1.2.1'
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'preset_type.cpp').write_text(
                loadable_source.piece('preset_type'), encoding='utf-8')
            (root / 'h.cpp').write_text(PRESET_TYPE_HARNESS, encoding='utf-8')
            program = root / 'h'
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', *platform_files.FLAGS, f'-I{xymod.ROOT / "sdk/include"}', '-o',
                            str(program), str(root / 'h.cpp')], check=True, capture_output=True)
            out = subprocess.run([str(program)], check=True, capture_output=True, text=True).stdout
        self.assertEqual(out, '1 Sift 4 15\n')


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeMultiplyTests(unittest.TestCase):
    def test_the_runtime_multiply_is_the_low_64_bits_of_the_product(self):
        # The export ___muldi3 is the runtime's own (sdk_muldi3), so the base needs no compiler archive.
        body = loadable_source.piece('sdk_muldi3')
        values = [0, 1, 2, 0xffff, 0x10000, 0xffffffff, 0x100000000, 0x123456789abcdef0, 0xfedcba9876543210,
                  0x7fffffffffffffff, 0x8000000000000000, 0xffffffffffffffff, 0x00000000deadbeef, 0xcafef00d00000000]
        cases = [(a, b) for a in values for b in values]
        main = ('#include <cstdio>\ntypedef unsigned int u32;\n' + body + 'int main() {\n' +
                ''.join(f'    std::printf("%llu\\n", sdkMuldi3({a}ull, {b}ull));\n' for a, b in cases) + '}\n')
        with tempfile.TemporaryDirectory() as temp:
            source, program = Path(temp) / 'm.cpp', Path(temp) / 'm'
            source.write_text(main, encoding='utf-8')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-o', str(program), str(source)], check=True, capture_output=True)
            out = subprocess.run([str(program)], check=True, capture_output=True, text=True).stdout.split()
        self.assertEqual([int(x) for x in out], [a * b % 2 ** 64 for a, b in cases])

    def test_the_export_table_binds_the_runtimes_own_definitions(self):
        own = {name: symbol for name, symbol in zip(xymod.EXPORT_NAMES, xymod.EXPORT_SYMBOLS) if symbol != name}
        self.assertEqual(own, {'___muldi3': 'sdk_muldi3', 'sdk_register_engine': 'sdk_loader_register_engine',
                               'sdk_register_effect': 'sdk_loader_register_effect',
                               'sdk_engine_ready': 'sdk_loader_engine_ready',
                               'sdk_effect_ready': 'sdk_loader_effect_ready',
                               'sdk_screen_ready': 'sdk_loader_screen_ready',
                               '__ZN4opxy8platform17descriptorCaptionERKNS_10parameters19ParameterDescriptorElPc':
                                   'sdk_loader_descriptor_caption',
                               'sdk_tape_attach': 'sdk_loader_tape_attach'})


CAPTION_HARNESS = r'''#include <cstdio>
#include <cstring>
#include "SynthControls.hpp"
#include <opxy/parameters/Caption.hpp>
using opxy::u32; using opxy::u8; typedef __UINTPTR_TYPE__ Address;
#include "legacy.cpp"
bool opxy::platform::descriptorCaption(const parameters::ParameterDescriptor& item, i32 word, char* out) {
    return parameters::caption(item, word, out, 16);
}
u32 get32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<u32>(p[3]) << 24; }
const unsigned char* descRecord(const unsigned char* d, u32, u32 which, u32) { return d + get32(d + 40 + 8 * which); }
#include "captions.cpp"
#include "built.cpp"
template <class Format> int same(const char* path, Format format) {
    alignas(4) static unsigned char d[1 << 16];
    std::FILE* f = std::fopen(path, "rb");
    const u32 bytes = static_cast<u32>(std::fread(d, 1, sizeof d, f));
    std::fclose(f);
    if (!captionsValid(d, bytes)) return 1;
    for (u32 slot = 0; slot < 17; ++slot)
        for (u32 k = 0; k <= 2000; ++k) {
            const opxy::i32 word = static_cast<opxy::i32>(k == 2000 ? 0x7fffffff : k * 1073741u);
            char a[16] = {}, b[16] = {};
            const bool built = format(slot, word, a), loaded = captionOf(d, bytes, slot, word, b);
            if (built != loaded || std::strcmp(a, b)) {
                std::printf("slot %u word %d: built in %d '%s', loaded %d '%s'\\n", slot, word, built, a, loaded, b);
                return 2;
            }
        }
    return 0;
}
int main(int, char** argv) { return same(argv[1], one_format) || same(argv[2], two_format); }
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class CaptionTests(unittest.TestCase):
    """A loaded synth's values read as a built-in one's do (adapters.captions), in both definition versions."""

    @staticmethod
    def definition(id):
        def knob(id, display, **mapping):
            return dict(id=id, label=id.title(), default=0, display=display, mapping=mapping)
        linear = dict(kind='linear', minimum=0, maximum=1)
        return dict(schema=1, id=id, name=id, press='page', parameters=[
            knob('blend', 'percent', **linear),
            knob('rate', 'division', **linear),
            knob('ratio', 'ratio', kind='anchors', values=[0.5, 1, 2, 3.5, 14]),
            knob('mode', 'enum', kind='enum', labels=['Saw', 'Square', 'Noise']),
            dict(id='gap', label='', absent=True, default=0, display='percent', mapping=linear),
            dict(knob('tune', 'semitones', kind='linear', minimum=-12, maximum=12), control=1),
            dict(knob('decay', 'duration', kind='exponential', minimum=20, maximum=4000), control=2)],
            shift=[knob('octave', 'enum', kind='enum', labels=['16ft', '8ft', '4ft']), knob('drive', 'percent', **linear)],
            presets={}, resources=dict(voiceBytes=4, voiceAlignment=4, voiceCapacity=8, sharedBytes=0,
                                       outputPeakQ31=1 << 30, display=DISPLAY))

    def test_every_style_reads_as_built_in(self):
        from tooling import definition_v2, definitions, parameters
        from tooling.adapters.controls import captions
        controls = (platform_files.PLATFORM / platform_files.relative('SynthControls.cpp')).read_text(encoding='utf-8')
        legacy = 'namespace opxy { namespace platform {\n' + controls[controls.index('bool legacyCaption('):]
        one = self.definition('one')
        two = definitions.validate_definition(definition_v2.upgrade(self.definition('two')), 'synth')
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            parameters.write(root, two, 'synth')
            built = []
            for d in (one, two):
                built += captions(SimpleNamespace(kind='synth', prefix=d['id'], definition=d))
                (root / f"{d['id']}.desc").write_bytes(descriptors.encode_desc(d, voice=VOICE))
            (root / 'legacy.cpp').write_text(legacy, encoding='utf-8')
            (root / 'captions.cpp').write_text(loadable_source.piece('captions'),
                                               encoding='utf-8')
            (root / 'built.cpp').write_text('\n'.join(built) + '\n', encoding='utf-8')
            (root / 'h.cpp').write_text(CAPTION_HARNESS, encoding='utf-8')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', *platform_files.FLAGS, f'-I{xymod.ROOT / "sdk/include"}', f'-I{root}',
                            '-o', str(root / 'h'), str(root / 'h.cpp')], check=True, capture_output=True, text=True)
            result = subprocess.run([str(root / 'h'), str(root / 'one.desc'), str(root / 'two.desc')],
                                    capture_output=True, text=True)
        self.assertEqual((result.returncode, result.stdout), (0, ''))
        styles = [{c['style'] for c in descriptors.decode_desc(descriptors.encode_desc(d, voice=VOICE))['captions']} for d in (one, two)]
        self.assertEqual(styles[0], {descriptors.STOCK, descriptors.CHOICE, descriptors.DIVISION, descriptors.RATIO, descriptors.AMOUNT})
        self.assertGreaterEqual(styles[1], {descriptors.STOCK, descriptors.CHOICE, descriptors.DIVISION, descriptors.VALUE_WITH_UNIT})


CONT_HARNESS = r'''
#include <cstdio>
typedef unsigned int u32;
#include "LoadContent.hpp"
namespace cont = opxy::platform::cont;
bool read_at(void* file, u32 at, unsigned char* to, u32 n) {
    FILE* f = static_cast<FILE*>(file);
    return !std::fseek(f, at, SEEK_SET) && std::fread(to, 1, n, f) == n;
}
int main(int, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    cont::Walk w;
    if (f && cont::start(w, f, &read_at))
        while (cont::next(w)) std::printf("%s %u %u\n", w.name, w.data, w.size);
    return 0;
}
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeContTests(unittest.TestCase):
    def test_the_runtime_walks_cont_as_decode_cont_reads_it_and_stops_at_damage(self):
        content = {'display/sift.svg': b'<svg/>', 'presets/sift/default.json': b'{"type": "Sift"}\n',
                   'presets/sift/a.json': b'{}', 'aux_presets/sift/b.json': b'x' * 7, 'presets/sift/' + 'n' * 60 + '.json': b''}
        data = packing.with_content(synthetic_file(), content)
        sections = {t: d for t, d, _w in container.unpack(data)['sections']}
        cont_at = data.index(sections[b'CONT'])
        bad_count = bytearray(data)
        struct.pack_into('<I', bad_count, cont_at, 9)  # more entries than the section holds: the walk ends
        bad_name = bytearray(data)
        struct.pack_into('<H', bad_name, cont_at + 4, 0xfff)  # a path past the section
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'h.cpp').write_text(CONT_HARNESS, encoding='utf-8')
            program = root / 'h'
            subprocess.run([HOST_CXX, PORTABLE_STD, *LOADER_INCLUDES, '-O1', '-Wall', '-Werror', '-o', str(program), str(root / 'h.cpp')], check=True,
                           capture_output=True)

            def walk(blob):
                (root / 'f.xymod').write_bytes(blob)
                out = subprocess.run([str(program), str(root / 'f.xymod')], check=True, capture_output=True,
                                     text=True).stdout.split('\n')[:-1]
                return {name: bytes(blob[int(at):int(at) + int(size)]) for name, at, size in map(str.split, out)}

            self.assertEqual(walk(data), container.decode_cont(sections[b'CONT']))
            self.assertEqual(walk(bad_count), container.decode_cont(sections[b'CONT']))
            self.assertEqual(walk(bad_name), {})
            self.assertEqual(walk(data[:cont_at]), {})
            self.assertEqual(walk(packing.with_content(synthetic_file(), {})), {})


class StartContentTests(unittest.TestCase):
    """What a start takes from the manifest instead of CONT is what CONT has."""
    @staticmethod
    def preset(params):
        return json.dumps({'type': 'Sift', 'engine': {'params': params}}).encode()

    def test_an_engine_states_its_default_presets_parameters(self):
        fields = lambda files, data=None: container.unpack(packing.with_content(data or synthetic_file(), files))['manifest']
        data = packing.with_content(synthetic_file(), {'presets/sift/default.json': self.preset(list(range(8)))})
        self.assertEqual(container.unpack(data)['manifest']['default_params'], list(range(8)))
        self.assertEqual(fields({'presets/sift/default.json': self.preset([7] * 8)}, data)['default_params'], [7] * 8)
        for files in ({}, {'presets/sift/a.json': self.preset([7] * 8)}, {'presets/sift/default.json': b'[]'}):
            self.assertNotIn('default_params', fields(files, data))

    def test_verify_compares_them(self):
        files = {'presets/sift/default.json': self.preset(list(range(8)))}
        data = packing.with_content(synthetic_file(), files)
        verifier.verify_package(data, 'sift')
        fields = container.unpack(data)
        for wrong in ({}, {'default_params': [0] * 8}):
            manifest = {**{k: v for k, v in fields['manifest'].items() if k != 'default_params'}, **wrong}
            with self.assertRaisesRegex(ValueError, 'default_params are not those'):
                verifier.verify_package(container.pack(manifest, fields['sections'], fields['flags']), 'sift')
        with self.assertRaisesRegex(ValueError, 'the manifest cannot give as it is'):
            verifier.verify_package(packing.with_content(synthetic_file(), {**files, 'presets/sift/\u00e9.json': files['presets/sift/default.json']}), 'sift')


CONTROLLER = '''#include <opxy/track_control/TrackControl.hpp>
namespace auxtwo {
struct ControlState { opxy::u32 ticks; };
void control_reset(ControlState& state) { state.ticks = 0; }
void control(ControlState& state, const opxy::track_control::Input& input, opxy::track_control::Overlay& overlay) {
    using namespace opxy::hardware;
    const InstrumentTrack track{InstrumentTrack::Id::Track5};
    overlay.add(track, TrackParameter::FilterCutoff, input.value(track, TrackParameter::FilterCutoff));
    ++state.ticks;
}
}
'''


class StandalonePackaging(unittest.TestCase):
    """Standalone per-synth `.xymod` packaging, CONT naming, metadata, index and >32-synth support."""

    def test_the_heap_budget_loads_in_slot_order_and_leaves_the_rest_off(self):
        packages = [('zeta', 100), ('alpha', 600), ('beta', 300), ('gamma', 50), ('delta', 10)]
        # alpha 600 + beta 300 = 900; delta (10) would fit, but gamma, the next in slot order, would not:
        # from there on every mod stays off, whatever its size.
        self.assertEqual(budgets.budget_plan(packages, 950), (['alpha', 'beta', 'delta'], ['gamma', 'zeta'], 910, 0))
        self.assertEqual(budgets.budget_plan(packages, 2000), (['alpha', 'beta', 'delta', 'gamma', 'zeta'], [], 1060, 0))
        self.assertEqual(budgets.budget_plan(packages, 0), ([], ['alpha', 'beta', 'delta', 'gamma', 'zeta'], 0, 0))
        # The GUI processor's budget ends the list the same way: beta's page (20) would cross it.
        pages = [('zeta', 100, 1), ('alpha', 600, 10), ('beta', 300, 20), ('gamma', 50, 1), ('delta', 10, 1)]
        self.assertEqual(budgets.budget_plan(pages, 2000, 29), (['alpha'], ['beta', 'delta', 'gamma', 'zeta'], 600, 10))
        self.assertEqual(budgets.budget_plan(pages, 2000, 33), (['alpha', 'beta', 'delta', 'gamma', 'zeta'], [], 1060, 33))
        self.assertEqual((xymod.REASONS[budgets.HEAP_BUDGET_REASON], xymod.WHY[budgets.HEAP_BUDGET_REASON]), ('heap budget', 'heap-budget'))
        self.assertLessEqual(len(xymod.failure_message('a' * 15, budgets.HEAP_BUDGET_REASON)), 39)  # a page's status line

    def test_artwork_counts_what_the_os_keeps_of_a_page_by_its_elements_attributes_and_path_commands(self):
        svg = b'<svg width="8"><g id="a"><path d="M0 0L1 1zC" fill="none"/><text x="1">Lazy</text></g></svg>'
        # 4 elements (a closing tag is none), 5 attributes, and the 4 commands of the one `d` attribute: letters
        # in another attribute (id="a") or in text count nothing.
        self.assertEqual(budgets.artwork_bytes(svg), budgets.ARTWORK + 4 * budgets.ARTWORK_ELEMENT + 5 * budgets.ARTWORK_ATTRIBUTE +
                         4 * budgets.ARTWORK_COMMAND)
        self.assertEqual(budgets.artwork_bytes(svg), 5328)
        self.assertEqual(budgets.artwork_bytes(b''), budgets.ARTWORK)

    def test_the_builder_has_the_same_artwork_limit_and_it_comes_out_of_the_gui_budget(self):
        builder = (ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        self.assertIn(f'const ARTWORK_ROOM = {budgets.ARTWORK_ROOM >> 10} << 10;', builder)
        self.assertEqual(budgets.ARTWORK_ROOM + budgets.GUI_BUDGET, 5_767_168)

    def test_the_runtime_has_an_entry_point_of_each_kind_per_slot_and_the_budget(self):
        from tooling import contract, l2_hot
        with tempfile.TemporaryDirectory() as folder:
            text = loadable_source.unit(loader_source.generate(folder))
            tested = loadable_source.unit(loader_source.generate(folder, heap_budget=5 << 20))
        self.assertIn(f'const u32 kSlots = {xymod.SLOTS},', text)
        self.assertIn(f'#define OPXY_LOAD_EACH(f) {{&f<0>, &f<1>, ', text)
        self.assertIn(f'&f<{xymod.SLOTS - 1}>}}', text)
        self.assertIn(f'kHeapBudget = {budgets.HEAP_BUDGET}u, kGuiBudget = {budgets.GUI_BUDGET}u, kFullBudget = {budgets.FULL_BUDGET}u', text)
        self.assertIn(f'kHeapBudget = {5 << 20}u, kGuiBudget = {5 << 20}u, kFullBudget = {5 << 20}u', tested)
        self.assertIn(f'kArtwork = {budgets.ARTWORK}, kArtworkElement = {budgets.ARTWORK_ELEMENT}, kArtworkAttribute = '
                      f'{budgets.ARTWORK_ATTRIBUTE}, kArtworkCommand = {budgets.ARTWORK_COMMAND};', text)
        self.assertIn(f'kArtworkRoom = {budgets.ARTWORK_ROOM}u;', text)
        self.assertEqual(l2_hot.POOL_VTABLES[1], tuple(range(8, 8 * 44, 44)))
        # Every slot's state is on the heap: no per-slot array in the base but the entry points' tables.
        self.assertNotIn('slots[kSlots]', text)
        self.assertNotIn('pages[kSlots]', text)
        self.assertEqual(xymod.SLOTS, contract.MAX_HELD + contract.MAX_EXTENSIONS)

    def test_synthetic_exports_are_unique_and_reachable(self):
        exports = part_link.synthetic_exports()
        self.assertEqual(len(exports), len(xymod.EXPORT_NAMES))
        self.assertEqual(len(set(exports)), len(exports))
        for addr in exports:
            self.assertLess(abs(addr - part_link.SYNTHETIC_LINK_ADDRESS), 1 << 24)
            self.assertLess(abs(addr - (part_link.SYNTHETIC_LINK_ADDRESS + part_link.DELTA)), 1 << 24)

    def test_check_machines_allows_more_than_slots_when_unbounded(self):
        many = [machine(f'm{i}', is_loadable=i + 1) for i in range(xymod.SLOTS + 8)]
        with self.assertRaisesRegex(ValueError, f'At most {xymod.SLOTS}'):
            eligible.check_machines(many)
        eligible.check_machines(many, limit=None)

    def test_loadable_files_carry_the_synths_own_content_and_prepare_none_below_content(self):
        from unittest import mock
        from tooling import contract, native
        m = SimpleNamespace(id='alpha', prefix='alpha', native_name='alpha_screen', kind='synth', loadable=1,
                            definition={'parameters': [], 'resources': {'outputPeakQ31': 1}})
        content = {'display/alpha_screen.svg': b'<svg id="screen"/>', 'presets/alpha/default.json': b'{}\n'}
        with tempfile.TemporaryDirectory() as temp, mock.patch.object(native.loaded, 'machine_content', lambda *a: content):
            root = Path(temp)
            (root / 'alpha.xymod').write_bytes(synthetic_file(id='alpha', name='alpha_screen'))
            (root / contract.SETTINGS).write_bytes(b'{}')
            (root / contract.STATE).write_bytes(b'{}')
            report = {'loadable': {'folder': '/yaffs2/open-xy', 'machines': {'alpha': {}}}}
            files = native.loadable_files(root, [m], report, {})
            pkg = files['open-xy/modules/alpha.xymod']
            sections = {tag: body for tag, body, _word in container.unpack(pkg)['sections']}
            self.assertEqual(container.decode_cont(sections[b'CONT']), content)
            self.assertEqual(container.unpack(pkg)['manifest']['needs'][-3:], ['content.artwork', 'content.presets', 'content.catalog'])
            self.assertFalse([name for name in files if name.startswith('content/')])

    def test_manifest_authoring_fields_and_licence_detection(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            sub = root / 'machines' / 'sift'
            sub.mkdir(parents=True)
            (root / '.git').mkdir()
            (root / 'LICENSE').write_text('MIT License\n\nCopyright (c) 2026 Example\n', encoding='utf-8')
            m = SimpleNamespace(**{**vars(machine(resources={'outputPeakQ31': 5, 'display': DISPLAY})),
                                   'root': sub, 'sdk': (1, 13), 'description': 'A crisp synth.'})
            self.assertEqual(packing.machine_licence(m), 'MIT')
            data = packing.pack_machine(m, synthetic_part(), gui_part(), voice=VOICE,
                                        metadata=dict(version='v1.2.0', source='https://github.com/someone/sift'))
            head = container.unpack(data)['manifest']
            self.assertEqual((head['version'], head['source'], head['licence'], head['description'], head['sdk']),
                             ('v1.2.0', 'https://github.com/someone/sift', 'MIT', 'A crisp synth.', '1.13'))
            self.assertTrue(head['own_page'])
            # Non-SPDX permission record preserves its first line rather than mislabelling as MIT.
            (sub / 'LICENSE').write_text('Distribution permission record\n\nCustom text.\n', encoding='utf-8')
            self.assertEqual(packing.machine_licence(m), 'Distribution permission record')

    def test_verify_package_requires_desc_artwork_in_cont(self):
        data = gui_file()
        with self.assertRaisesRegex(ValueError, 'CONT is missing DESC artwork asset display/sift.svg'):
            verifier.verify_package(data, 'sift', exports=EXPORTS, address=0x8d110000)
        with_art = packing.with_content(data, {'display/sift.svg': b'<svg/>'})
        info = verifier.verify_package(with_art, 'sift', exports=EXPORTS, address=0x8d110000)
        self.assertEqual((info['format'], info['interface'], info['content']),
                         (xymod.STANDARD, '1.0', ['display/sift.svg']))
        # Missing or mismatched index metadata fails verify_package_index.
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            (folder / 'sift.xymod').write_bytes(with_art)
            index = dict(schema=verifier.INDEX_SCHEMA, schema_version=1, device=xymod.DEVICE, format=xymod.STANDARD,
                         interface=info['interface'], imports={xymod.IMPORT: info['interface']},
                         packages=[dict(id='sift', file='sift.xymod', bytes=info['bytes'], sha256=info['sha256'],
                                        crc32=info['crc32'], format=xymod.STANDARD, interface=info['interface'],
                                        imports={xymod.IMPORT: info['interface']})])
            (folder / 'index.json').write_text(json.dumps(index), encoding='utf-8')
            loaded_index, results = verifier.verify_package_index(folder, exports=EXPORTS, address=0x8d110000)
            self.assertEqual(len(results), 1)
            self.assertEqual(loaded_index['packages'][0]['crc32'], info['crc32'])
            index['packages'][0]['sha256'] = '0' * 64
            (folder / 'index.json').write_text(json.dumps(index), encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'index metadata does not match'):
                verifier.verify_package_index(folder, exports=EXPORTS, address=0x8d110000)

    def test_the_reference_loader_has_the_runtime_parsers_limits(self):
        from tooling.loadable import reference_loader as R
        contract = ''.join((loadable_source.FOLDER / name).read_text(encoding='utf-8') for name in ('LoadJson.hpp', 'LoadManifest.hpp'))
        limits = {name: int(re.search(rf'\b{name} = (\d+)', contract)[1]) for name in ('kTokens', 'kDepth', 'kMaxNeeds')}
        self.assertEqual((R.JSON_VALUES, R.JSON_DEPTH, R.MAX_NEEDS), (limits['kTokens'], limits['kDepth'], limits['kMaxNeeds']))
        for count, reason in ((R.MAX_NEEDS, 0), (R.MAX_NEEDS + 1, 12)):
            data = json.dumps(container.manifest('a', 'A', needs=['memory.voices'] * count, licence='MIT')).encode()
            self.assertEqual(R.manifest_reason(data, 'a')[0], reason)
        self.assertEqual(R.json_fits({'a': [1, 2]}), 5)  # as the parser counts: the object, its key, the list, two numbers
        self.assertEqual(R.json_fits([0] * 2047), 2048)
        self.assertIsNone(R.json_fits([0] * 2048))
        deep = 0
        for _ in range(16):
            deep = [deep]
        self.assertIsNotNone(R.json_fits(deep))
        self.assertIsNone(R.json_fits([deep]))
        manifest = {'schema': xymod.MANIFEST_SCHEMA, 'schema_version': 1, 'extra': [0] * 2048}
        self.assertEqual(R.manifest_reason(json.dumps(manifest).encode(), 'a')[0], 12)
        self.assertNotIn(b'SUMS', R.READS)

    @unittest.skipUnless(toolchain(), 'No Blackfin toolchain in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_synth_that_needs_more_than_the_export_table_is_left_out_of_a_catalog_run(self):
        from tooling import native
        from tooling.native import loaded
        from machine_fixtures import fixture
        good, parts, compile_unit = fixture('probesynth'), loaded.machine_parts, loaded.compile_unit
        bad = dataclasses.replace(good, id='probeother')

        def outside(directory, gcc, tools, units, m, compiled):
            if m.id == bad.id:
                raise part_link.OutsideExports('probeother: its GUI part imports native_latest, outside the export table')
            return parts(directory, gcc, tools, units, m, compiled)

        with tempfile.TemporaryDirectory() as temp, mock.patch.object(loaded, 'machine_parts', outside), \
                mock.patch.object(loaded, 'validate_panel'), \
                mock.patch.object(loaded, 'compile_unit', lambda work, gcc, tools, name, m, step:
                                  b'' if m.id == bad.id else compile_unit(work, gcc, tools, name, m, step)):
            refused = {}
            index = native.package_machines(Path(temp) / 'out', *toolchain(), [good, bad], refused=refused)
            self.assertEqual([(p['id'], p['name'], p['title']) for p in index['packages']], [('probesynth', 'probesynth', 'Probe Synth')])
            self.assertEqual(refused, {'probeother': 'its GUI part imports native_latest, outside the export table'})
            with self.assertRaisesRegex(ValueError, 'native_latest, outside the export table'):
                native.package_machines(Path(temp) / 'again', *toolchain(), [good, bad])

    @unittest.skipUnless(toolchain(), 'No Blackfin toolchain in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_synth_with_a_table_aligned_to_2_kib_has_room_for_the_gap_before_it(self):
        from tooling import native
        from tooling.machines import machine_at
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            shutil.copytree(xymod.ROOT / 'tests/fixtures/machines/probesynth', root / 'probesynth')
            engine = root / 'probesynth/engine.cpp'
            text = engine.read_text(encoding='utf-8')
            words = ', '.join(str(k * k) for k in range(512))
            text = text.replace('namespace probesynth {\n', 'namespace probesynth {\nalignas(2048) const opxy::i32 squares[512] = {'
                                f'{words}}};\n', 1).replace('voice.phase += pitch[i];', 'voice.phase += pitch[i] + squares[i & 511];')
            engine.write_text(text, encoding='utf-8')
            index = native.package_machines(root / 'out', *toolchain(), [machine_at(root / 'probesynth')])
            self.assertEqual([(p['id'], p['name'], p['title']) for p in index['packages']], [('probesynth', 'probesynth', 'Probe Synth')])
            sections = {t: b for t, b, _w in container.unpack((root / 'out/probesynth.xymod').read_bytes())['sections']}
            self.assertEqual(xymod.PART.unpack_from(sections[b'AUDP'])[2], 2048)

    def test_the_device_identity_is_a_service_every_base_offers(self):
        from tooling import native
        offered = native.active_services(native.config(), native.LOADER_BASE_USERS)
        for resource in ('deviceIdentity', 'deviceSeed'):
            with self.subTest(resource=resource):
                m = machine(resources={'outputPeakQ31': 1, 'voiceBytes': 4, resource: 1})
                eligible.check_machine(m)
        self.assertIn('device_identity', offered)
        self.assertEqual(xymod.EXPORTS['services']['_opxy_device_identity'], 'device_identity')

    @unittest.skipUnless(blackfin_tools(), 'No Blackfin toolchain in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_sdk_2_synths_and_controllers_package(self):
        from tooling import custom_preview, native
        from tooling.machines import machine_at
        from tooling.pipeline import resolve_toolchain
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for name in ('sdktwo', 'auxtwo'):
                custom_preview.main(['--id', name, '--name', name, '--out', str(root / name)])
            # A controller: the same machine with a typed callback on the external CV track, whose overlay
            # keeps only what it declares (trackControl.writes).
            folder = root / 'auxtwo'
            for name, change in (('machine.json', dict(kind='controller')), ('definition.json', None)):
                value = json.loads((folder / name).read_text(encoding='utf-8'))
                value.update(change or {})
                if name == 'definition.json':
                    value['resources']['trackControl'] = dict(stateBytes=4, stateAlignment=4, unique=True,
                                                              aux=['externalCv'], writes=['modulate'])
                (folder / name).write_text(json.dumps(value), encoding='utf-8')
            (folder / 'control.cpp').write_text(CONTROLLER, encoding='utf-8')
            synth, controller = machine_at(root / 'sdktwo'), machine_at(folder)
            self.assertEqual([m.sdk[0] for m in (synth, controller)], [2, 2])
            index = native.package_machines(root / 'out', *resolve_toolchain(), [synth, controller])
            self.assertEqual(sorted(p['id'] for p in index['packages'] if p['has_gui_part']), ['auxtwo', 'sdktwo'])
            for m in (synth, controller):
                data = (root / f'out/{m.id}.xymod').read_bytes()
                self.assertEqual(verifier.verify_package(data, m.id)['interface'], '1.0')
                desc = descriptors.decode_desc({t: b for t, b, _w in container.unpack(data)['sections']}[b'DESC'])
                self.assertEqual([c['style'] for c in desc['captions']], [descriptors.NUMBER] * 4 + [descriptors.STOCK] * 12)
            self.assertEqual((desc['control'][1], desc['control'][2]), (1 << 11, descriptors.CONTROL_UNIQUE))

    @unittest.skipUnless(blackfin_tools(), 'No Blackfin toolchain in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_standalone_packages_build_with_cont_and_is_deterministic(self):
        from tooling import native
        from tooling.pipeline import resolve_toolchain
        from machine_fixtures import fixture
        m = fixture('probesynth')
        tools = resolve_toolchain()
        entry = {
            'id': m.id,
            'kind': 'synth',
            'maintainer': 'someone',
            'status': 'published',
            'repository': 'https://github.com/someone/opxy-probesynth',
            'tag': 'v1.0.0',
            'commit': 'a' * 40,
            'path': '.',
            'updated': '2026-03-04',
            'cpu': {'peak_percent': 9.5},
            'keywords': ['bass'],
        }
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            out1, out2 = root / 'run1', root / 'run2'
            idx1 = native.package_machines(out1, *tools, [m], catalog_entries={m.id: entry})
            idx2 = native.package_machines(out2, *tools, [m], catalog_entries={m.id: entry})
            self.assertEqual(idx1, idx2)
            self.assertEqual((out1 / f'{m.id}.xymod').read_bytes(), (out2 / f'{m.id}.xymod').read_bytes())
            self.assertEqual((out1 / 'index.json').read_bytes(), (out2 / 'index.json').read_bytes())
            pkg = idx1['packages'][0]
            self.assertEqual((pkg['id'], pkg['format'], pkg['interface'], pkg['version']),
                             (m.id, 4, '1.0', 'v1.0.0'))
            self.assertEqual(idx1['interface'], f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}')
            self.assertEqual(pkg['source'], {k: entry[k] for k in ('repository', 'tag', 'commit', 'path', 'maintainer')})
            # What the builder shows and sorts by, as a linked machine's kit entry has it.
            self.assertEqual({k: pkg[k] for k in ('origin', 'updated', 'cpu', 'keywords')},
                             {'origin': 'catalog', **{k: entry[k] for k in ('updated', 'cpu', 'keywords')}})
            from tooling.native.loaded import package_record
            verified = {k: pkg[k] for k in ('bytes', 'sha256', 'crc32', 'format', 'interface', 'has_gui_part', 'has_l2')}
            own = package_record(m, (out1 / f'{m.id}.xymod').read_bytes(), verified, {**entry, 'id': 'karplus'})
            self.assertEqual(own['origin'], 'official')   # catalog.OFFICIAL
            self.assertNotIn('origin', package_record(m, (out1 / f'{m.id}.xymod').read_bytes(), verified, None))
            self.assertTrue(pkg['has_gui_part'])
            self.assertIn(f'display/{m.native_name}.svg', [c['path'] for c in pkg['content']])
            self.assertIn(f'presets/{m.id}/default.json', [c['path'] for c in pkg['content']])
            # Manifest inside the file carries the authoring metadata and final memory figures.
            head = container.unpack((out1 / f'{m.id}.xymod').read_bytes())['manifest']
            self.assertEqual(head['version'], 'v1.0.0')
            self.assertEqual(head['source'], entry['repository'])
            self.assertEqual(head['description'], m.description)
            self.assertEqual(head['memory'], pkg['memory'])
            # What the device counts against the heap budget is the manifest's audio memory, exactly.
            audio = head['memory']['audio']
            self.assertEqual(budgets.counted_bytes((out1 / f'{m.id}.xymod').read_bytes()),
                             audio['code'] + audio['data'] + audio['working'])
            # And against the GUI processor's: its page, without the artwork it has only while it shows.
            gui = head['memory']['gui']
            packed = container.unpack((out1 / f'{m.id}.xymod').read_bytes())
            art = container.decode_cont(dict((t, b) for t, b, _w in packed['sections'])[b'CONT'])[f'display/{m.native_name}.svg']
            self.assertEqual(budgets.counted_gui_bytes((out1 / f'{m.id}.xymod').read_bytes()),
                             gui['code'] + gui['data'] + gui['working'] + gui['page'])
            self.assertLess(gui['page'], budgets.artwork_bytes(art))
            self.assertEqual(verifier.main(['verify', str(out1)]), 0)
            # If the fixture produced L2PL, it must resolve cleanly against two distinct base export tables.
            sections = {tag: body for tag, body, _word in container.unpack((out1 / f'{m.id}.xymod').read_bytes())['sections']}
            if b'L2PL' in sections:
                base_a = [0x8d100200 + 0x20 * k for k in range(len(xymod.EXPORT_NAMES))]
                base_b = [0x8d420800 + 0x40 * k for k in range(len(xymod.EXPORT_NAMES))]
                container.decode_l2pl(sections[b'L2PL'], 0x8c100000, exports=base_a)
                container.decode_l2pl(sections[b'L2PL'], 0x8c200000, exports=base_b)


L2_PREPARE_HARNESS = r'''
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "L2Loader.hpp"

namespace ll = opxy::platform::l2_loader;
typedef uint32_t u32;
typedef uintptr_t Address;

static u32 get32(const unsigned char* p) {
    return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
}
static u32 value(const char* symbol) { return static_cast<u32>(reinterpret_cast<Address>(symbol)); }

static unsigned char heap_arena[1 << 18];
static u32 heapUsed = 0, heap_last = 0, allocations = 0, frees = 0;
struct Slot { u32 number, l2; bool effect; };
struct Part { u32 at, image; };

static u32 take(Slot&, u32 bytes, u32 align) {
    const u32 at = (heapUsed + align - 1) & ~(align - 1);
    if (at + bytes > sizeof heap_arena) return 0;
    heap_last = heapUsed;
    heapUsed = at + bytes;
    ++allocations;
    return at + 1;  // non-zero handle; atAddress converts back to host pointer
}
static void giveLast(Slot&) {
    heapUsed = heap_last;
    ++frees;
}
static unsigned char* atAddress(u32 handle) { return heap_arena + (handle - 1); }

static const void* kExports[512];
static u32 kExportCount = 0;

#include "l2Prepare.cpp"

int main(int argc, char** argv) {
    if (argc < 5) return 2;
    const u32 part_at = static_cast<u32>(std::strtoul(argv[2], nullptr, 0));
    const u32 part_image = static_cast<u32>(std::strtoul(argv[3], nullptr, 0));
    kExportCount = static_cast<u32>(argc - 4);
    if (kExportCount > sizeof kExports / sizeof *kExports) return 4;
    for (u32 i = 0; i < kExportCount; ++i)
        kExports[i] = reinterpret_cast<const void*>(static_cast<Address>(std::strtoul(argv[4 + i], nullptr, 0)));
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 3;
    static unsigned char buf[1 << 17];
    const u32 n = static_cast<u32>(std::fread(buf, 1, sizeof buf, f));
    std::fclose(f);
    Slot s = {191, 0};
    Part p = {part_at, part_image};
    const u32 rc = l2Prepare(buf, n, s, p);
    std::printf("rc=%u l2=%u alloc=%u free=%u\n", rc, s.l2 ? 1u : 0u, allocations, frees);
    if (rc == 0 && s.l2) {
        const ll::Blob* b = reinterpret_cast<const ll::Blob*>(atAddress(s.l2));
        ll::Table table = {0, {{0x08000000, 0x10000}}};
        const u32 valid = ll::check(b, table);
        std::printf("check=%u patches=%u\n", valid, b->patches);
        for (u32 i = 0; i < b->patches; ++i)
            std::printf("p %x %x\n", b->patch[i].offset, b->patch[i].value);
    }
    return 0;
}
'''


READY_HARNESS = r'''
#include <cstdio>
#include "ModPages.hpp"
using opxy::u32;
namespace opxy { namespace screen { struct Base { const void* svg; }; } namespace platform {
struct Record { const char* page; }; struct Screen { char* state; };
} }
using opxy::platform::Record;
u32 value(const char* symbol) { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(symbol)); }
struct Slot { int record; };
opxy::screen::Base base = {nullptr}, other;
char* page_objects[3] = {reinterpret_cast<char*>(&base), reinterpret_cast<char*>(&base), nullptr};  // hidden: no artwork
// A machine or player, one without its record, and one whose page is missing.
Slot slots[3] = {{1}, {0}, {1}};
const u32 slot_count = 3;
bool audio_role;
int recordReady(const Slot& s, const opxy::platform::Screen*) { return s.record; }
int engine_record, effect_record;  // stock's checks: asked for the record alone, as a page's artwork would fail them
int sdk_engine_ready(const Record*, const opxy::platform::Screen* screen) { return screen ? 0 : engine_record; }
int sdk_effect_ready(const Record*, const opxy::platform::Screen* screen) { return screen ? 0 : effect_record; }
#include "ready.inc"
int main() {
    for (int role = 0; role < 2; ++role) {
        audio_role = role;
        for (u32 k = 0; k < 4; ++k) std::printf("%d", readyOf(k));
        std::printf("\n");
    }
    // What a part's own page_ready asks: its page in its place, another there, and none.
    const Record first = {reinterpret_cast<const char*>(0x10000)}, second = {reinterpret_cast<const char*>(0x10002)};
    const opxy::platform::Screen own = {reinterpret_cast<char*>(&base)}, wrong = {reinterpret_cast<char*>(&other)};
    std::printf("%d%d%d\n", sdkLoaderScreenReady(&first, &own), sdkLoaderScreenReady(&first, &wrong),
                sdkLoaderScreenReady(&second, &own));
    // And its own ready, for an engine then an effect, by role: its page, another there, a stock page, no record.
    for (int role = 0; role < 2; ++role) {
        audio_role = role;
        int* const records[2] = {&engine_record, &effect_record};
        for (u32 kind = 0; kind < 2; ++kind) {
            int (*const ready)(const Record*, const opxy::platform::Screen*) =
                kind ? sdkLoaderEffectReady : sdkLoaderEngineReady;
            *records[kind] = 1;
            std::printf("%d%d%d", ready(&first, &own), ready(&first, &wrong), ready(&first, nullptr));
            *records[kind] = 0;
            std::printf("%d ", ready(&first, &own));
        }
        std::printf("\n");
    }
}
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeReadyTests(unittest.TestCase):
    def test_a_machine_and_its_page_are_ready_while_the_artwork_is_away(self):
        # The compositor asks a player's page and a sample engine's own whether they are ready before it names the
        # page, and naming it is what loads the artwork.
        text = loadable_source.unit().replace('; }\n', ';\n}\n')
        parts = [head + text.split('\n' + head)[1].split('\n}\n')[0] + '\n}\n'
                 for head in ('opxy::screen::Base* pageObject(u32 k) {', 'int readyOf(u32 k) {',
                              'int sdkLoaderScreenReady(const Record* record, const opxy::platform::Screen* screen) {',
                              'bool ownPageReady(const Record* record, const opxy::platform::Screen* screen) {',
                              'int sdkLoaderEngineReady(const Record* record, const opxy::platform::Screen* screen) {',
                              'int sdkLoaderEffectReady(const Record* record, const opxy::platform::Screen* screen) {')]
        with tempfile.TemporaryDirectory() as temp:
            root, program = Path(temp), Path(temp) / ('ready.exe' if os.name == 'nt' else 'ready')
            (root / 'ready.inc').write_text('\n'.join(parts), encoding='utf-8')
            (root / 'ready.cpp').write_text(READY_HARNESS, encoding='utf-8')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-Wall', '-Werror', *platform_files.FLAGS, f'-I{xymod.ROOT / "sdk/include"}', '-o',
                            str(program), str(root / 'ready.cpp')],
                           check=True, capture_output=True, text=True)
            out = subprocess.run([str(program)], check=True, capture_output=True, text=True, timeout=10).stdout
        # By role, GUI first: only a missing record or page counts.
        self.assertEqual(out, '1000\n1010\n100\n1010 1010 \n1110 1110 \n')


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeStartTests(unittest.TestCase):
    """The loader's own marker and crash functions over files in memory (fixtures/loadable_startup.cpp)."""

    def test_the_gui_processors_marker_is_settled_on_its_worker(self):
        text = loadable_source.unit()
        body = lambda head: text.split('\n' + head)[1].split('\n}\n')[0]
        self.assertIn('startupSettles()', body('void postGui() {'))
        self.assertIn('if (startupSettles()) {\n        settleStartup();', body('void guiJob(void*) {'))
        self.assertNotIn('settleStartup', body('void sdkLoaderFrame() {'))
        self.assertRegex(body('void sdkLoaderFrame() {'), r'followAudio\(\);[^;]*if \(!startup_agreed && answered && frames >= 2\) \{'
                         r'\s*startup_agreed_at = sdk_voice_ticks\(\);\s*startup_agreed = true;')

    def test_markers_and_crash_rows_from_one_start_to_the_next(self):
        text = loadable_source.unit()
        def function(head):
            return head + text.split('\n' + head)[1].split('\n}\n')[0] + '\n}\n'
        states = text[text.index('enum StartupState {'):text.index('bool startup_agreed;')] + 'bool startup_agreed;\n'
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            heads = ('u32 crashCheck(const CrashRecord& r) {', 'void crashHandler(u32 exception, u32 arg) {',
                     'void addSkip(contract::Start& o, const char* id, u32 crc) {',
                     'void crashPolicy(contract::Start& o, unsigned char* text, contract::Token* tokens) {',
                     'bool readSaved(contract::Start& o, unsigned char* text, contract::Token* tokens) {',
                     'void endCrashRow() {', 'bool writeAttempts(u32 attempts) {', 'void settleStartup() {',
                     'bool startupSettles() {',
                     'void recordAttempt(u32 prior, contract::Start& start, contract::Planned* planned, u32 count) {')
            (root / 'loadable_startup.inc').write_text(states + '\n'.join(map(function, heads)), encoding='utf-8')
            program = root / ('start.exe' if os.name == 'nt' else 'start')
            built = subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wno-int-to-pointer-cast', '-I', str(root), '-I', str(xymod.ROOT / 'sdk/include'),
                                    '-I', str(loadable_source.FOLDER), '-o', str(program),
                                    str(xymod.ROOT / 'tests/fixtures/loadable_startup.cpp')], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stderr)
            run = subprocess.run([str(program)], capture_output=True, text=True, timeout=10)
        self.assertEqual(run.returncode, 0, run.stdout)
        self.assertEqual(run.stdout.splitlines(), [
            # Two unfinished starts hold the third without mods, and a held start that isn't finished holds on. One that
            # finishes lets the next try again, once: unfinished, it is held again, and that start clears the way too.
            'audio: 11 held=00 retry=1 after=0 next=1 marker=0 other=0 quick=111111',
            'gui: 11 held=00 retry=1 after=0 next=1 marker=0 other=0 quick=111111',
            'damaged marker: 0 then 1',
            'marker not written: 0',
            'crash mod=b crc=101 mods=2',
            'crash mod=b crc=101 mods=2',  # its copy in on-chip memory
            'crash mod= crc=0 mods=2',  # another machine's copy there
            'crash mod= crc=0 mods=2',
            'extension running: mod=b',
            'extension running: mod=a',
            'one off: mods=1',
            'none active: mods=0',
            'none active, start over: mods=1',
            'saved 0: restored=0 held=0 missing=0 invalid=0',
            'saved 1: restored=1 held=1 missing=0 invalid=0',
            'saved 2: restored=0 held=0 missing=1 invalid=0',  # held off until a manager repairs it
            'saved 3: restored=0 held=0 missing=1 invalid=0',  # the copy itself cut short
            'saved 4: restored=0 held=0 missing=1 invalid=0',
            'saved 5: restored=1 held=1 missing=0 invalid=0',  # state.json cut short
            'saved 6: restored=0 held=0 missing=0 invalid=1',
            'saved 7: restored=0 held=1 missing=0 invalid=0',  # a newer Open-XY's copy is read, not written
            'kept: {"schema": "open-xy.state", "schema_version": 1, "numbers": {   "b":{"kit":9} }, "skipped": {   '
            '"b": {"crc32": "00000101", "reason": "crashed", "sha256":"77"},   "a":{"sha256":"78"} }, "later":[1]} ',
            'no room: 0',
            'row: 0 row=1 1 row=0 0 row=1 11',
            'row: 0 row=1 1 row=1 0 row=2 00',  # 3 s clear the marker, not the row
            'row: 0 row=1 1 row=1 0 row=2 00',
        ])


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeControlOffTests(unittest.TestCase):
    """The loader's track control rows under the real project writer (fixtures/loaded_control_off.cpp)."""

    def test_a_project_saved_after_the_audio_processor_turns_a_synth_off_keeps_its_data_and_never_calls_it(self):
        from test_projects import host_writer
        text = loadable_source.unit()
        parts = [loadable_source.piece(name) for name in ('control entries', 'control rows')]
        parts += [text[text.index('bool forNow('):].split('\n')[0] + '\n']
        parts += [head + text.split('\n' + head)[1].split('\n}\n')[0] + '\n}\n'
                  for head in ('void giveBack(Slot& s) {', 'void followAudio() {')]
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'loaded_control.inc').write_text('\n'.join(parts), encoding='utf-8')
            program = host_writer(root, 'loaded_control_off.cpp')
            refused, damaged, silent, again, extension, saving = (
                subprocess.run([str(program), case], capture_output=True, text=True, timeout=10)
                for case in ('refused', 'damaged', 'silent', 'again', 'extension', 'saving'))
        # The audio processor refused the first synth, or never answered and both are off: the
        # project has what each kept until then ('a', 'b').
        for case in (refused, damaged, silent):
            self.assertEqual(case.returncode, 0, case.stdout)
            self.assertIn('"machines": {\n    "first": "YQ==",\n    "second": "Yg=="\n  }', case.stdout)
        # One that goes and comes back has its row where it was.
        self.assertEqual((again.returncode, again.stdout), (0, ''))
        # An extension whose callbacks run keeps its row and memory; one only held gives both back.
        self.assertEqual((extension.returncode, extension.stdout), (0, '01 10 '))
        # One the main task stops while the worker saves it: that save is whole, the next has nothing.
        self.assertEqual((saving.returncode, saving.stdout), (0, '1a0'))


class RuntimeL2PrepareTests(unittest.TestCase):
    """Run the device C++ `l2Prepare` on the host against L2PL 1.0/1.1 records and two base export tables."""

    @staticmethod
    def build_l2_prepare(root):
        platform = xymod.ROOT / 'sdk/platform/opxy-1.2.1'
        body = loadable_source.piece('l2_prepare')
        (root / 'l2Prepare.cpp').write_text(body, encoding='utf-8')
        harness = root / 'l2_prepare_test.cpp'
        program = root / ('l2_prepare_test.exe' if os.name == 'nt' else 'l2_prepare_test')
        harness.write_text(L2_PREPARE_HARNESS, encoding='utf-8')
        subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wall', '-Werror', *platform_files.FLAGS,
                        '-I' + str(xymod.ROOT / 'sdk/include'), '-I' + str(root), '-o', str(program), str(harness)],
                       check=True, capture_output=True)
        return program

    def run_prepare(self, program, root, data, part_at, part_image, exports):
        path = root / 'blob.l2pl'
        path.write_bytes(data)
        out = subprocess.run([str(program), str(path), hex(part_at), hex(part_image), *(hex(e) for e in exports)],
                             check=True, capture_output=True, text=True, timeout=10).stdout.splitlines()
        head = dict(item.split('=') for item in out[0].split())
        meta = dict(item.split('=') for item in out[1].split()) if len(out) > 1 else {}
        patches = sorted((int(a, 16), int(b, 16)) for line in out[2:] for _, a, b in [line.split()])
        return {k: int(v) for k, v in head.items()}, {k: int(v) for k, v in meta.items()}, patches

    def test_l2_prepare_patches_export_veneers_for_two_different_bases(self):
        helper = L2Part()
        udiv = xymod.EXPORT_NAMES.index('___udivsi3')
        memset = xymod.EXPORT_NAMES.index('_memset')
        inside = L2Part.LINKED + 0x800
        # Build one L2PL 1.1 section against synthetic exports (base-independent).
        synth = part_link.synthetic_exports()
        data_v11 = container.encode_l2pl(helper.blob([synth[udiv], inside, synth[memset]]),
                                         L2Part.LINKED, L2Part.IMAGE, exports=synth)
        # Legacy L2PL 1.0 section (no export veneers).
        data_v10 = container.encode_l2pl(helper.blob([inside]), L2Part.LINKED, L2Part.IMAGE, exports=synth)
        base_a = [0x8d110040 + 0x20 * k for k in range(len(xymod.EXPORT_NAMES))]
        base_b = [0x8d540180 + 0x30 * k for k in range(len(xymod.EXPORT_NAMES))]
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            program = self.build_l2_prepare(root)
            for placed, base in ((0x8c0e1ca0, base_a), (0x8c240080, base_b)):
                head, meta, patches = self.run_prepare(program, root, data_v11, placed, L2Part.IMAGE, base)
                self.assertEqual((head['rc'], head['l2'], meta['check']), (0, 1, 0))
                self.assertEqual(patches, container.decode_l2pl(data_v11, placed, exports=base)['patches'])
                # Confirm the two bases produce distinct veneer addresses from the exact same L2PL bytes.
                patch_map = dict(patches)
                self.assertEqual((patch_map[0x102] << 16) | patch_map[0x106], base[udiv])
                self.assertEqual((patch_map[0x10c] << 16) | patch_map[0x110], placed + 0x800)
                self.assertEqual((patch_map[0x116] << 16) | patch_map[0x11a], base[memset])
            # L2PL 1.0 (no export table) still loads cleanly.
            head, meta, patches = self.run_prepare(program, root, data_v10, 0x8c0e1ca0, L2Part.IMAGE, base_a)
            self.assertEqual((head['rc'], head['l2'], meta['check']), (0, 1, 0))
            self.assertEqual(patches, container.decode_l2pl(data_v10, 0x8c0e1ca0, exports=base_a)['patches'])

    def test_l2_prepare_rejects_invalid_ordinals_and_truncated_export_tables(self):
        helper = L2Part()
        synth = part_link.synthetic_exports()
        memset = xymod.EXPORT_NAMES.index('_memset')
        data = container.encode_l2pl(helper.blob([synth[memset]]), L2Part.LINKED, L2Part.IMAGE, exports=synth)
        base = [0x8d110040 + 0x20 * k for k in range(len(xymod.EXPORT_NAMES))]
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            program = self.build_l2_prepare(root)
            # Out-of-range ordinal (fewer exports than the veneer's ordinal): returns 1 and gives back the block.
            head, _meta, _patches = self.run_prepare(program, root, data, 0x8c0e1ca0, L2Part.IMAGE, base[:memset])
            self.assertEqual((head['rc'], head['l2'], head['alloc'], head['free']), (1, 0, 1, 1))
            # Bad high selector (2 instead of 0/1) in export half: returns 1 and gives back the block.
            bad_high = bytearray(data)
            struct.pack_into('<I', bad_high, len(bad_high) - 8, 2)
            head, _meta, _patches = self.run_prepare(program, root, bytes(bad_high), 0x8c0e1ca0, L2Part.IMAGE, base)
            self.assertEqual((head['rc'], head['l2'], head['alloc'], head['free']), (1, 0, 1, 1))
            # Truncated export-halves count (2 bytes after base) or truncated rows or trailing bytes: rejected before take().
            for malformed in (data[:-4], data + bytes(4),
                              container.encode_l2pl(helper.blob([]), L2Part.LINKED, L2Part.IMAGE, exports=synth) + b'\x01\x00'):
                head, _meta, _patches = self.run_prepare(program, root, malformed, 0x8c0e1ca0, L2Part.IMAGE, base)
                self.assertEqual((head['rc'], head['l2'], head['alloc']), (1, 0, 0))
            # Overflowing export_halves count (> kMaxPatches - patches - halves): rejected before take().
            overflow = container.encode_l2pl(helper.blob([]), L2Part.LINKED, L2Part.IMAGE, exports=synth) + \
                struct.pack('<I', container.L2PL_LIMITS['patches'] + 1)
            head, _meta, _patches = self.run_prepare(program, root, overflow, 0x8c0e1ca0, L2Part.IMAGE, base)
            self.assertEqual((head['rc'], head['l2'], head['alloc']), (1, 0, 0))
