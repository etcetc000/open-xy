"""Exported objects: what both linkers receive after normalization."""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

from tooling.formats import elf_sections
from tooling.pipeline import NO_WINDOW, ROOT
from tooling.toolchain import TOOLCHAIN_HOME
from tooling.native import (fold_inline_definitions, folded_imports, global_definitions, normalize_object,
                            object_tables, one_definition, variant_inline,
                            readable_symbol)

ALLOC, MERGE_STRINGS, GROUP, WRITE = 0x2, 0x30, 0x200, 0x1
SYMTAB = object()


def obj(sections, symbols):
    """A Blackfin ET_REL object: (name, type, flags, data) sections after the null one,
    then .symtab with (binding, section[, name[, type]]) symbols, functions unless
    typed, then .shstrtab, which also names the symbols."""
    names = b'\0'
    def name(text):
        nonlocal names
        at = len(names); names += text.encode() + b'\0'; return at
    def symbol(binding, section, symbol_name='', kind=2):
        return struct.pack('<IIIBBH', name(symbol_name) if symbol_name else 0, 0, 0, binding << 4 | kind, 0, section)
    table = b'\0' * 16 + b''.join(symbol(*s) for s in symbols)
    symtab = len(sections) + 1
    # A section may give its link and info: SYMTAB for the symbol table's index.
    entries = [(name(n), kind, flags, data, *([symtab if v is SYMTAB else v for v in rest] or (0, 0)))
               for n, kind, flags, data, *rest in sections]
    entries.append((name('.symtab'), 2, 0, table, symtab + 1, 1))
    entries.append((name('.shstrtab'), 3, 0, None, 0, 0))
    body, headers = bytearray(), [b'\0' * 40]
    for n, kind, flags, data, link, info in entries:
        data = names if data is None else data
        headers.append(struct.pack('<10I', n, kind, flags, 0, 52 + len(body), len(data), link, info, 1,
                                   {2: 16, 4: 12, 9: 8}.get(kind, 0)))
        body += data
    header = bytearray(52)
    header[:6] = b'\x7fELF\x01\x01'
    struct.pack_into('<HHI', header, 16, 1, 106, 1)
    struct.pack_into('<I', header, 32, 52 + len(body))
    struct.pack_into('<HHHHH', header, 42, 40, 0, 40, len(headers), len(headers) - 1)
    return bytes(header + body + b''.join(headers))


class Normalize(unittest.TestCase):
    def test_comdat_groups_become_plain_sections_and_global_definitions(self):
        # An out-of-line inline function: .group naming it, its .text.* member and a weak symbol.
        data = obj([('.group', 17, 0, struct.pack('<II', 1, 2)),
                    ('.text._Z6renderv', 1, ALLOC | 0x4 | GROUP, b'\0\0'),
                    ('.rodata.str', 1, ALLOC | MERGE_STRINGS, b'a\0'),
                    ('.comment', 1, MERGE_STRINGS, b'GCC\0')],
                   [(2, 2), (2, 0), (1, 3)])
        out = normalize_object(data)
        headers = [h for _at, h in elf_sections(out)]
        self.assertEqual(headers[1][1:3], (0, 0), 'the group header is inactive (SHT_NULL)')
        self.assertEqual(headers[2][2], ALLOC | 0x4)
        self.assertEqual(headers[3][2], ALLOC)
        self.assertEqual(headers[4][2], MERGE_STRINGS, 'unallocated sections keep their pooling flags')
        symtab = headers[5][4]
        bindings = [out[symtab + 16 * i + 12] >> 4 for i in range(1, 4)]
        self.assertEqual(bindings, [1, 2, 1], 'defined weak symbols become global; weak imports stay weak')
        # Contents and everything else in each header are untouched.
        self.assertEqual(len(out), len(data))
        for (_at, before), after in zip(elf_sections(data), headers):
            self.assertEqual(before[3:], after[3:])
        self.assertEqual(normalize_object(out), out)

    def test_multiple_groups_leave_no_linkable_group_records(self):
        data = obj([('.group', 17, 0, struct.pack('<II', 1, 3)),
                    ('.group', 17, 0, struct.pack('<II', 1, 4)),
                    ('.text.first', 1, ALLOC | 0x4 | GROUP, b'\x01\x02'),
                    ('.text.second', 1, ALLOC | 0x4 | GROUP, b'\x03\x04')],
                   [(2, 3), (2, 4)])
        out = normalize_object(data)
        before = [h for _at, h in elf_sections(data)]
        after = [h for _at, h in elf_sections(out)]
        # Both GNU and the browser must ignore every obsolete group record;
        # making them PROGBITS instead produces duplicate .group output sections.
        self.assertEqual([h[1:3] for h in after[1:3]], [(0, 0), (0, 0)])
        self.assertEqual([h[2] for h in after[3:5]], [ALLOC | 0x4] * 2)
        self.assertEqual(len(out), len(data))
        for original, normalized in zip(before, after):
            self.assertEqual(original[3:], normalized[3:])
        table = after[5][4]
        self.assertEqual([struct.unpack_from('<H', out, table + 16 * i + 14)[0]
                          for i in (1, 2)], [3, 4], 'symbol section indices stay fixed')
        self.assertEqual(normalize_object(out), out)



ROTATION = '__ZN4opxy4draw8rotationEl'
TEXT = [('.text', 1, ALLOC | 0x4, b'\0\0')]


class OneDefinition(unittest.TestCase):
    """Two machines defining one global symbol can't share a firmware: the build says which."""

    def test_definitions_are_the_named_defined_global_and_weak_symbols(self):
        data = obj(TEXT, [(1, 1, '_render'), (2, 1, ROTATION), (1, 0, '_imported'), (0, 1, '_local'),
                          (1, 1, 'display.cpp', 4), (1, 1)])
        self.assertEqual(global_definitions(data), {'_render', ROTATION})

    def test_readable_names(self):
        self.assertEqual(readable_symbol(ROTATION), 'opxy::draw::rotation')
        self.assertEqual(readable_symbol('__ZN4opxy4draw11NoteTracker6updateERKNS0_5InputE'),
                         'opxy::draw::NoteTracker::update')
        self.assertEqual(readable_symbol('__Z4sinel'), 'sine')
        self.assertEqual(readable_symbol('_moth_register'), '_moth_register')

    def test_two_machines_defining_one_symbol_name_both(self):
        # An inline helper each kept out of line, made global by normalize_object.
        moth = normalize_object(obj(TEXT, [(2, 1, ROTATION), (1, 1, '_moth_register')]))
        mdkit = normalize_object(obj(TEXT, [(2, 1, ROTATION), (1, 1, '_mdkit_register')]))
        with self.assertRaises(ValueError) as caught:
            one_definition([('moth', moth), ('mdkit', mdkit)], {'moth': 'Moth', 'mdkit': 'MD KIT'})
        self.assertEqual(str(caught.exception), "Moth and MD KIT can't be in one OS: both define opxy::draw::rotation")

    def test_every_pair_of_machines_is_named(self):
        objects = [(m, obj(TEXT, [(1, 1, ROTATION)])) for m in ('a', 'b', 'c')]
        with self.assertRaises(ValueError) as caught:
            one_definition(objects, {'a': 'A', 'b': 'B', 'c': 'C'})
        self.assertEqual(str(caught.exception).splitlines(), [
            f"{x} and {y} can't be in one OS: both define opxy::draw::rotation" for x, y in (('A', 'B'), ('A', 'C'), ('B', 'C'))])

    def test_distinct_names_one_machine_and_the_sdk_pass(self):
        one_definition([('moth', obj(TEXT, [(1, 1, '_moth_register')])),
                        ('mdkit', obj(TEXT, [(1, 1, '_mdkit_register'), (0, 1, '_local')])),
                        # One machine's own objects, and the SDK's beside a machine, are for the linker to judge.
                        ('mdkit', obj(TEXT, [(1, 1, ROTATION)])), ('mdkit', obj(TEXT, [(1, 1, ROTATION)])),
                        (None, obj(TEXT, [(1, 1, '_moth_register')]))],
                       {'moth': 'Moth', 'mdkit': 'MD KIT'})


def symbols_of(data):
    """(name offset, binding, visibility, section) of each symbol after the null one, and the table's first global."""
    headers = [h for _at, h in elf_sections(data)]
    table = next(h for h in headers if h[1] == 2)
    entries = [struct.unpack_from('<IIIBBH', data, table[4] + 16 * i) for i in range(1, table[5] // 16)]
    return [(e[0], e[3] >> 4, e[4] & 3, e[5]) for e in entries], table[7]


def relocation_symbols(data, index):
    header = [h for _at, h in elf_sections(data)][index]
    return [struct.unpack_from('<I', data, header[4] + at + 4)[0] >> 8 for at in range(0, header[5], 12)]


GAIN = '__ZN10probesynth6Tables5kGainE'


class InlineDefinitions(unittest.TestCase):
    """A read-only inline definition has one address across a machine."""

    def grouped(self, writable=False, extra=()):
        # .group naming the constant, its .rodata.* member, .text referring to it, and the relocations.
        flags = ALLOC | GROUP | (WRITE if writable else 0)
        return obj([('.group', 17, 0, struct.pack('<II', 1, 2), SYMTAB, 2),
                     ('.rodata._ZN10probesynth6Tables5kGainE', 1, flags, b'\0' * 16),
                     ('.text', 1, ALLOC | 0x4, b'\0' * 8),
                     ('.rela.text', 4, 0, struct.pack('<IIi', 0, 2 << 8 | 6, 0) + struct.pack('<IIi', 4, 1 << 8 | 6, 0),
                      SYMTAB, 3)],
                    [(1, 3, '_render'), (2, 2, GAIN, 1), *extra])

    def test_later_unit_imports_the_first_definition_at_the_same_symbol_index(self):
        data = self.grouped()
        seen = {}
        first = normalize_object(fold_inline_definitions(data, seen))
        other = normalize_object(fold_inline_definitions(data, seen))
        self.assertEqual(global_definitions(first), {'_render', GAIN})
        self.assertEqual(global_definitions(other), {'_render'})
        self.assertEqual(folded_imports(other), {GAIN})
        self.assertEqual(relocation_symbols(other, 4), [2, 1])
        self.assertEqual(object_tables(other)[1][2], (GAIN, 0, 1, 0))
        self.assertEqual(elf_sections(other)[2][1][1:3], (0, 0))
        self.assertEqual(elf_sections(first)[2][1][1:3], (1, ALLOC))

    def test_different_constants_fail(self):
        data = self.grouped()
        seen = {}
        fold_inline_definitions(data, seen)
        changed = bytearray(data)
        changed[elf_sections(data)[2][1][4]] = 42
        with self.assertRaisesRegex(ValueError, 'Cannot share'):
            fold_inline_definitions(bytes(changed), seen)

    def test_equal_code_must_relocate_to_the_same_target_even_when_indices_differ(self):
        def function(target, extra=(), addend=0, binding=1):
            return obj([('.group', 17, 0, struct.pack('<III', 1, 2, 3), SYMTAB, 1),
                        ('.text.fn', 1, ALLOC | GROUP | 4, b'\0' * 8),
                        ('.rela.text.fn', 4, GROUP, struct.pack('<IIi', 0, (2 + len(extra)) << 8 | 6, addend),
                         SYMTAB, 2)],
                       [(2, 2, '_fn'), *extra, (binding, 0, target)])
        seen = {}
        fold_inline_definitions(function('_gain'), seen)
        other = fold_inline_definitions(function('_gain', [(1, 0, '_another')]), seen)
        self.assertEqual(folded_imports(other), {'_fn'})
        self.assertFalse(object_tables(other)[2])
        for invalid in (function('_offset'), function('_gain', addend=2), function('_gain', binding=0)):
            with self.assertRaisesRegex(ValueError, 'Cannot share'):
                fold_inline_definitions(invalid, seen)

    def test_writable_or_ungrouped_symbols_are_never_folded(self):
        for data in (self.grouped(writable=True), obj(TEXT, [(2, 1, '_weak_without_group')])):
            seen = {}
            self.assertEqual(fold_inline_definitions(data, seen), data)
            self.assertFalse(seen)

    def test_two_machines_may_not_share_an_inline_definition(self):
        engine = normalize_object(fold_inline_definitions(self.grouped(), {}))
        with self.assertRaisesRegex(ValueError, "can't be in one OS: both define"):
            one_definition([('probesynth', engine), ('other', engine)], {'probesynth': 'Probe', 'other': 'Other'})

    def test_partial_rebuild_replays_the_fold_and_refuses_a_different_shared_constant(self):
        from types import SimpleNamespace
        m = SimpleNamespace(definition={'resources': {}})
        data, seen = self.grouped(), {}
        objects = {name: normalize_object(fold_inline_definitions(data, seen)) for name in ('engine', 'display')}
        finish = variant_inline(objects, [(name, m, name) for name in objects])
        for name in objects:
            self.assertEqual(finish(data, name, m, name, True), objects[name])
            self.assertEqual(finish(data, name, m, name, False), objects[name])
            changed = bytearray(data)
            changed[elf_sections(data)[2][1][4]] = 42
            with self.assertRaisesRegex(ValueError, 'changes a shared'):
                finish(bytes(changed), name, m, name, False)


TOOLS = Path(os.environ.get('OPXY_TEST_COMPILER') or ROOT / TOOLCHAIN_HOME) / 'bin'


@unittest.skipUnless((TOOLS / ('bfin-elf-g++' + ('.exe' if os.name == 'nt' else ''))).is_file(),
                     'Needs the pinned Blackfin toolchain (python sdk.py toolchain fetch)')
class NativeInlineDefinitions(unittest.TestCase):
    """A machine whose units each define one inline constant links (probeinline)."""

    def test_engine_and_display_use_one_table_and_callback(self):
        with tempfile.TemporaryDirectory(prefix='inline-') as folder:
            out = Path(folder) / 'module'
            result = subprocess.run([sys.executable, ROOT / 'sdk.py', 'compile', '--profiling', 'off',
                                     '--machine', ROOT / 'tests/fixtures/machines/probeinline',
                                     '--machine', ROOT / 'tests/fixtures/machines/probesynth',
                                     '--toolchain', TOOLS, '--compiler', TOOLS.parent, '--out', out],
                                    capture_output=True, text=True, timeout=900, creationflags=NO_WINDOW)
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            report = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            self.assertIn('probeinline', report['linked'])
            objects = [path.read_bytes() for path in (out / 'probeinline').glob('*.o')]
            for part in ('5kGainE', '6lookupE'):
                definitions = [name for data in objects for name in global_definitions(data) if part in name]
                self.assertEqual(len(definitions), 1, definitions)
                name = definitions[0]
                self.assertTrue(any(name in folded_imports(data) for data in objects))
                # The address-taking relocations in both units resolve to this one named definition.
                references = 0
                for data in objects:
                    _, symbols, relocations = object_tables(data)
                    references += any(symbols[i][0] == name for _, _, _, i in relocations)
                self.assertGreaterEqual(references, 2)


if __name__ == '__main__':
    unittest.main()
