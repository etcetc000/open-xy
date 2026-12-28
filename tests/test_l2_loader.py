"""The l2_loader capability (docs/cpu-capabilities.md#l2_loader): its build side (tooling/l2_loader.py, l2_hot.py),
its profile edits against stock, its state machine on the host (tests/fixtures/l2_loader.cpp) and its device code
on the BF707 simulator in both board roles (tests/fixtures/l2_loader_sim)."""
from tooling import platform_files
import copy
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
from unittest import mock

from test_divide import blackfin_compiler
import test_floor_hooks
from test_sample_services import HOST_CXX
from tooling import extensions, l2_escape, l2_hot, l2_loader, pipeline
from tooling.formats import elf32, ldr
from tooling.pipeline import config, document
from tooling.language import DEVICE_STD, PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
SIM = ROOT / 'tests/fixtures/l2_loader_sim'
CCES = Path(os.environ.get('OPXY_TEST_CCES') or r'C:/Analog Devices/CrossCore Embedded Studio 2.12.1')
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
MODULE = 0x8d0d0380

MAP = """
.text           0x000000008d0d0380   0x14c1e4
 *(.text .text.*)
 .text          0x000000008d0d0380       0x40 sdk/startup.o
                0x000000008d0d0380                sdk_startup
 .text._ZN3foo6renderEv
                0x000000008d0d03c0      0x120 foo/voice.o
                0x000000008d0d03c0                _ZN3foo6renderEv
 .text._ZN3foo4stepEv
                0x000000008d0d04e0       0x80 foo/voice.o
 *fill*         0x000000008d0d0560        0x4
 .text.cachehot.native
                0x000000008d0d0564       0x10 foo/native.o
"""


# One machine's plan and a link of it (test_finalize_is_the_builders): two code sections in one run, a call out of
# the blob (a veneer), a call inside it, a constant table loaded by an address pair, and its vtable.
FAKE = dict(
    plan=dict(owner='m', cls=0, number='num', code=[['m.o', '.text.a'], ['m.o', '.text.b']],
              tables=[['m.o', '.rodata.t', 0, 64, 'tab']], vtable=['m.o', '.data.vt', 0, 'vt'], slots=[4]),
    sections=[['m.o', '.text.a', 0x8d000010, 0x40], ['m.o', '.text.b', 0x8d000060, 0x20],
              ['s.o', '.text', 0x8d001000, 0x10], ['m.o', '.rodata.t', 0x8d002004, 0x40],
              ['m.o', '.data.vt', 0x8d003000, 8]],
    relocations={'m.o|.text.a': [[6, 10, 0x8d001000], [0x12, 6, 0x8d002008], [0x16, 7, 0x8d002008]],
                 'm.o|.text.b': [[2, 10, 0x8d000010]], 'm.o|.data.vt': [[4, 18, 0x8d000060]]},
    halves={0x8d000014: 0xe300, 0x8d000016: 0x07f6, 0x8d000022: 0x2008, 0x8d000026: 0x8d00,
            0x8d000060: 0xe3ff, 0x8d000062: 0xffd8},
    words={0x8d003004: 0x8d000060}, symbols={'num': 5},
    verdicts={'m.o|.text.a|18': '', 'm.o|.text.a|22': ''})


class FakeLink:
    def __init__(self, fake):
        self.f = fake

    def section(self, obj, name):
        return next(((a, n) for o, s, a, n in self.f['sections'] if (o, s) == (obj, name)), None)

    def placed(self):
        return [tuple(s) for s in self.f['sections']]

    def relocations(self, obj, name):
        return [tuple(r) for r in self.f['relocations'].get(obj + '|' + name, [])]

    def half(self, address):
        return self.f['halves'].get(address, 0)

    def word(self, address):
        return self.f['words'][address]

    def symbol(self, name):
        return self.f['symbols'].get(name)

    def identity(self, obj):
        # An object's verdict identity (l2_loader.Link.identity): its name here unless the fake names one.
        return self.f.get('identities', {}).get(obj, obj)


FAKE_JS = '''
import {l2Finalize, l2RecordsData} from './builder/core.mjs';
const f = JSON.parse(process.argv[1]), key = (o, s) => o + '|' + s;
const link = {
  section: (o, s) => { const x = f.sections.find(x => x[0] === o && x[1] === s); return x ? [x[2], x[3]] : null; },
  placed: () => f.sections,
  relocations: (o, s) => f.relocations[key(o, s)] ?? [],
  half: a => f.halves[a] ?? 0, word: a => f.words[a], symbol: n => f.symbols[n] ?? null,
  identity: o => f.identities?.[o] ?? o,
};
const [blob, reason] = l2Finalize(f.plan, f.verdicts, link, 0x08034c00 - 0x08025000);
if (!blob) throw new Error(reason);
process.stdout.write(Buffer.from(l2RecordsData([blob], 0x8d0c0000)).toString('hex'));
'''


class Records(unittest.TestCase):
    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_finalize_is_the_builders(self):
        # tooling/l2_loader.py finalize and records_data, and builder/core.mjs l2Finalize and l2RecordsData, make the
        # same bytes from one plan and link: the browser builder's image is sdk.py build's.
        blob, reason = l2_loader.finalize(FAKE['plan'], FAKE['verdicts'], FakeLink(FAKE), 0x08034c00 - 0x08025000)
        self.assertIsNone(reason)
        self.assertEqual(blob['veneers'], 1)
        self.assertEqual([t['name'] for t in blob['tables']], ['tab'])
        self.assertEqual(len(blob['addresses']), 2)
        data = l2_loader.records_data([blob], 0x8d0c0000)
        js = json.dumps({**FAKE, 'halves': {str(k): v for k, v in FAKE['halves'].items()},
                         'words': {str(k): v for k, v in FAKE['words'].items()}})
        out = subprocess.run(['node', '--input-type=module', '-e', FAKE_JS, js], cwd=ROOT, capture_output=True,
                             text=True)
        self.assertEqual(out.returncode, 0, out.stderr[-2000:])
        self.assertEqual(out.stdout, data.hex())
        # Without a verdict the table stays in DDR, in both.
        kept, _ = l2_loader.finalize(FAKE['plan'], {}, FakeLink(FAKE), 0x08034c00 - 0x08025000)
        self.assertEqual((kept['tables'], kept['addresses']), ([], []))

    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_a_verdict_stands_only_for_the_bytes_it_was_proven_on(self):
        # One object name may stand for two builds of it (a heap synth's units for the larger layout,
        # native.layout_objects, which the builder links in place of the standard ones). A verdict's key names the
        # object's bytes (Link.identity), so the standard unit's proofs never copy a table for the other build's
        # address pairs at the same offsets: that table stays in DDR, in both builders, until its own proofs come.
        def finalize_both(fake):
            blob, reason = l2_loader.finalize(fake['plan'], fake['verdicts'], FakeLink(fake), 0x08034c00 - 0x08025000)
            self.assertIsNone(reason)
            js = json.dumps({**fake, 'halves': {str(k): v for k, v in fake['halves'].items()},
                             'words': {str(k): v for k, v in fake['words'].items()}})
            out = subprocess.run(['node', '--input-type=module', '-e', FAKE_JS, js], cwd=ROOT, capture_output=True,
                                 text=True)
            self.assertEqual(out.returncode, 0, out.stderr[-2000:])
            self.assertEqual(out.stdout, l2_loader.records_data([blob], 0x8d0c0000).hex())
            return blob
        standard, variant = 'm.o@' + '1' * 64, 'm.o@' + '2' * 64
        proven = {f'{standard}|.text.a|18': '', f'{standard}|.text.a|22': ''}
        for identity, copied in ((standard, True), (variant, False)):
            with self.subTest(identity=identity):
                fake = {**FAKE, 'verdicts': proven, 'identities': {'m.o': identity}}
                blob = finalize_both(fake)
                self.assertEqual([t['name'] for t in blob['tables']], ['tab'] if copied else [])
                self.assertEqual(len(blob['addresses']), 2 if copied else 0)

    def test_package_rebinds_only_a_proven_render_tail_jump(self):
        start, target = 0x8d000010, 0x8d000060
        fake = copy.deepcopy(FAKE)
        fake['words'][0x8d003004] = start
        fake['relocations']['m.o|.text.a'] = [[6, 7, target], [10, 6, target]]
        words = [0xe14a, target >> 16, 0xe10a, target & 65535, 0x0052]
        fake['halves'].update({start + 4 + 2 * i: value for i, value in enumerate(words)})

        def build(case, prefix='R0 = [SP + 0x10]', compiled=('m.o',)):
            lines = [f'{start:08x} <entry>:', f'{start:08x}:\t00 00 00 00 \t{prefix};',
                     f'{start+4:08x}:\t4a e1 00 8d \tP2.H = 0x8d00;',
                     f'{start+8:08x}:\t0a e1 60 00 \tP2.L = 0x60;',
                     f'{start+12:08x}:\t52 00 \tJUMP (P2);',
                     f'{target:08x} <render>:', f'{target:08x}:\t10 00 \tRTS;']
            code = l2_escape.Code('\n'.join(lines))
            blob, reason = l2_loader.finalize_package(case['plan'], {}, FakeLink(case), code, compiled)
            self.assertIsNone(reason)
            return blob

        blob = build(fake)
        entry = blob['entries'][0]
        self.assertEqual(entry[1], start)  # Eviction restores the original DDR adapter.
        at = entry[2] + 4
        dest = next(o + target - a for a, n, o in blob['segments'] if a <= target < a + n)
        self.assertEqual(blob['addresses'], [(at + 2, 1, dest), (at + 6, 0, dest)])
        for base in (0x08025000, 0x08040000):
            data = l2_loader.apply([bytes(n) for _, n, _ in blob['segments']], blob, base)
            self.assertEqual(struct.unpack_from('<H', data, at + 2)[0] << 16 |
                             struct.unpack_from('<H', data, at + 6)[0], base + dest)
        self.assertFalse(build(fake, 'IF CC JUMP 0x8d000018')['addresses'])
        self.assertFalse(build(fake, compiled=())['addresses'])
        broken = copy.deepcopy(fake)
        broken['relocations']['m.o|.text.a'].pop()
        self.assertFalse(build(broken)['addresses'])
        for i in range(4):
            broken = copy.deepcopy(fake)
            broken['halves'][start + 4 + i * 2] ^= 1
            self.assertFalse(build(broken)['addresses'])

    def test_package_stage_requires_a_linked_word_and_a_portable_copy(self):
        case = copy.deepcopy(FAKE)
        word, target = 0x8d003000, 0x8d000010
        case['symbols'].update(pointer=word, process=target)
        case['words'][word] = target
        code = l2_escape.Code(f'{target:08x} <process>:\n{target:08x}:\t10 00 \tRTS;')

        def build(stage=('pointer', 'process')):
            return l2_loader.finalize_package(case['plan'], {}, FakeLink(case), code, (), stage)[0]

        blob = build()
        self.assertEqual(blob['entries'][-1], (word, target, blob['segments'][0][2]))
        self.assertEqual(len(build(None)['entries']), 1)
        case['words'][word] += 4
        self.assertIsNone(build())
        case['words'][word] = target
        case['plan']['code'].append(['m.o', '.text.extra'])
        case['sections'].append(['m.o', '.text.extra', 0x8d010000, l2_loader.blob_limit(False)])
        self.assertIsNone(build())
        self.assertIsNotNone(build(None))

    def test_package_uses_extra_capacity_only_if_the_normal_plan_cannot_fit(self):
        def package(link):
            return l2_loader.finalize_package(link['plan'], link['verdicts'], FakeLink(link), None, ())

        narrow = l2_loader.blob_limit(False)
        self.assertEqual(package(FAKE), l2_loader.finalize(FAKE['plan'], FAKE['verdicts'], FakeLink(FAKE), narrow))
        large = copy.deepcopy(FAKE)
        large['plan']['code'].append(['m.o', '.text.extra'])
        large['sections'].append(['m.o', '.text.extra', 0x8d010000, narrow])
        blob, reason = package(large)
        self.assertIsNone(reason)
        self.assertGreater(blob['bytes'], narrow)
        large['sections'][-1][-1] = l2_loader.BLOB_LIMIT
        blob, reason = package(large)
        self.assertIsNone(blob)
        self.assertIn('larger than the arena', reason)

    def test_an_objects_identity_is_its_name_and_content_hash(self):
        # Link.identity, what a verdict key names: two builds of one object name are two identities (the builder's
        # l2Link.identity names the kit object's sha256 the same way).
        import hashlib
        compiler = blackfin_compiler()
        if compiler is None:
            self.skipTest('needs the pinned Blackfin tools')
        with tempfile.TemporaryDirectory() as folder:
            identities = []
            for n, body in enumerate(('nop;', 'nop; nop;')):
                build = Path(folder) / str(n)
                build.mkdir()
                (build / 'u.s').write_text(f'.text;\n.global _f;\n_f:\n\t{body}\n\trts;\n', encoding='utf-8')
                subprocess.run([str(compiler.parent / ('bfin-elf-as' + compiler.suffix)), '-o', str(build / 'u.o'),
                                str(build / 'u.s')], check=True, **HIDDEN)
                link = l2_loader.Link(l2_hot.read_objects(build, ['u.o'], ()), {}, None, {})
                self.assertEqual(link.identity('u.o'), 'u.o@' + hashlib.sha256((build / 'u.o').read_bytes()).hexdigest())
                self.assertIsNone(link.identity('absent.o'))
                identities.append(link.identity('u.o'))
            self.assertNotEqual(*identities)

    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_a_table_over_the_cap_stays_in_ddr_without_wide(self):
        # A table over TABLE_CAP (16 KiB) stays in DDR in both builders, as one the plan does not take; with l2_wide
        # (cap l2_hot.TABLE_LIMIT, blob BLOB_LIMIT) it is copied.
        big = copy.deepcopy(FAKE)
        big['plan']['tables'] = [['m.o', '.rodata.t', 0, 20000, 'tab']]
        big['sections'][3] = ['m.o', '.rodata.t', 0x8d002004, 20000]
        blob, reason = l2_loader.finalize(big['plan'], big['verdicts'], FakeLink(big), 0x08034c00 - 0x08025000)
        self.assertIsNone(reason)
        self.assertEqual((blob['tables'], blob['addresses']), ([], []))
        self.assertEqual(blob['tables_kept'][0]['reason'], 'over 16384 bytes')
        plain, _ = l2_loader.finalize(FAKE['plan'], {}, FakeLink(FAKE), 0x08034c00 - 0x08025000)
        self.assertEqual(l2_loader.records_data([blob], 0x8d0c0000), l2_loader.records_data([plain], 0x8d0c0000))
        js = json.dumps({**big, 'halves': {str(k): v for k, v in big['halves'].items()},
                         'words': {str(k): v for k, v in big['words'].items()}})
        out = subprocess.run(['node', '--input-type=module', '-e', FAKE_JS, js], cwd=ROOT, capture_output=True,
                             text=True)
        self.assertEqual(out.returncode, 0, out.stderr[-2000:])
        self.assertEqual(out.stdout, l2_loader.records_data([blob], 0x8d0c0000).hex())
        wide, reason = l2_loader.finalize(big['plan'], big['verdicts'], FakeLink(big), l2_loader.BLOB_LIMIT,
                                          l2_hot.TABLE_LIMIT)
        self.assertIsNone(reason)
        self.assertEqual([t['bytes'] for t in wide['tables']], [20000])

    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_a_table_off_halfwords_stays_in_ddr(self):
        # The loader copies halfwords: a table at an odd address (a byte table, say) stays in DDR in both builders.
        odd = copy.deepcopy(FAKE)
        odd['sections'][3] = ['m.o', '.rodata.t', 0x8d002005, 0x40]
        blob, reason = l2_loader.finalize(odd['plan'], odd['verdicts'], FakeLink(odd), 0x08034c00 - 0x08025000)
        self.assertIsNone(reason)
        self.assertEqual((blob['tables'], blob['addresses']), ([], []))
        self.assertEqual(blob['tables_kept'][0]['reason'], 'not on halfwords (the loader copies halfwords)')
        js = json.dumps({**odd, 'halves': {str(k): v for k, v in odd['halves'].items()},
                         'words': {str(k): v for k, v in odd['words'].items()}})
        out = subprocess.run(['node', '--input-type=module', '-e', FAKE_JS, js], cwd=ROOT, capture_output=True,
                             text=True)
        self.assertEqual(out.returncode, 0, out.stderr[-2000:])
        self.assertEqual(out.stdout, l2_loader.records_data([blob], 0x8d0c0000).hex())

    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_a_blob_over_64_kib(self):
        # With l2_wide a blob may pass 64 KiB (32-bit record offsets): a 72 KiB code section whose last instruction
        # calls out of the blob (a veneer), and a 48 KiB table after it. The patch, the table and its address records
        # sit past 64 KiB; both builders make the same records, and the loader's writes land where the offsets say.
        big = copy.deepcopy(FAKE)
        size = 72 * 1024
        big['plan']['code'] = [['m.o', '.text.a']]
        big['plan']['tables'] = [['m.o', '.rodata.t', 0, 48 * 1024, 'tab']]
        big['sections'] = [['m.o', '.text.a', 0x8d000000, size], ['m.o', '.rodata.t', 0x8d100000, 48 * 1024],
                           ['m.o', '.data.vt', 0x8d200000, 8]]
        call, out, far = 0x8d000000 + size - 8, 0x8d300000, 0x8d100000 + 0x100
        big['relocations'] = {'m.o|.text.a': [[size - 6, 10, out], [size - 14, 6, far], [size - 10, 7, far]],
                              'm.o|.data.vt': [[4, 18, 0x8d000000]]}
        span = ((out - call) >> 1) & 0xffffff
        big['halves'] = {call: 0xe300 | span >> 16, call + 2: span & 0xffff, 0x8d000000 + size - 14: far & 0xffff,
                         0x8d000000 + size - 10: far >> 16}
        big['words'] = {0x8d200004: 0x8d000000}
        big['verdicts'] = {f'm.o|.text.a|{size - 14}': '', f'm.o|.text.a|{size - 10}': ''}
        blob, reason = l2_loader.finalize(big['plan'], big['verdicts'], FakeLink(big), l2_loader.BLOB_LIMIT,
                                          l2_hot.TABLE_LIMIT)
        self.assertIsNone(reason)
        self.assertGreater(blob['bytes'], 0x10000)
        self.assertEqual(blob['veneers'], 1)
        self.assertEqual([t['bytes'] for t in blob['tables']], [48 * 1024])
        self.assertTrue(all(off > 0xffff for off, _h, _t in blob['addresses']))
        self.assertTrue(all(off > 0xffff for off, _v in blob['patches']))
        # Without l2_wide (the 64,512-byte arena) it has none.
        self.assertIsNone(l2_loader.finalize(big['plan'], big['verdicts'], FakeLink(big),
                                             l2_loader.ARENA_END - l2_loader.ARENA_START)[0])
        at = l2_loader.WIDE_START
        self.assertEqual(blob['segments'][0][2], 0)
        image = l2_loader.apply([bytes(n) for _s, n, _o in blob['segments']], blob, at)
        copy_at = at + blob['tables'][0]['offset'] + 0x100
        self.assertEqual(struct.unpack_from('<H', image, size - 14)[0], copy_at & 0xffff)
        self.assertEqual(struct.unpack_from('<H', image, size - 10)[0], copy_at >> 16)
        js = FAKE_JS.replace('link, 0x08034c00 - 0x08025000)', f'link, {l2_loader.BLOB_LIMIT}, {l2_hot.TABLE_LIMIT})')
        self.assertNotEqual(js, FAKE_JS)
        data = json.dumps({**big, 'halves': {str(k): v for k, v in big['halves'].items()},
                           'words': {str(k): v for k, v in big['words'].items()}})
        run = subprocess.run(['node', '--input-type=module', '-e', js, data], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stderr[-2000:])
        self.assertEqual(run.stdout, l2_loader.records_data([blob], 0x8d0c0000).hex())
        # With l2_wide the records name both ranges, in both builders (core.mjs l2RecordsData's `wide`).
        js = js.replace('l2RecordsData([blob], 0x8d0c0000)', 'l2RecordsData([blob], 0x8d0c0000, true)')
        run = subprocess.run(['node', '--input-type=module', '-e', js, data], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stderr[-2000:])
        self.assertEqual(run.stdout, l2_loader.records_data([blob], 0x8d0c0000, True).hex())
        self.assertNotEqual(run.stdout, l2_loader.records_data([blob], 0x8d0c0000).hex())

    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_the_builders_limits_are_the_tooling_s(self):
        # builder/core.mjs L2: its arena, second range and table limits are tooling/l2_loader.py's and l2_hot's.
        script = ("import {L2} from './builder/core.mjs';\n"
                  "process.stdout.write(JSON.stringify([L2.arenaStart, L2.arenaEnd, L2.wideStart, L2.wideEnd, "
                  "L2.tableCap, L2.tableLimit]));")
        out = subprocess.run(['node', '--input-type=module', '-e', script], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stderr[-2000:])
        self.assertEqual(json.loads(out.stdout), [l2_loader.ARENA_START, l2_loader.ARENA_END, l2_loader.WIDE_START,
                                                  l2_loader.WIDE_END, l2_loader.TABLE_CAP, l2_hot.TABLE_LIMIT])
        self.assertEqual(l2_loader.WIDE_END - l2_loader.WIDE_START, l2_loader.BLOB_LIMIT)

    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_the_table_limit_with_wide_is_the_same_in_both_builders(self):
        # With l2_wide, linkKit finalizes with L2's own second range and table limit: a table of exactly
        # l2_hot.TABLE_LIMIT bytes is copied and one 4 bytes larger stays in DDR, in both builders, with the same records.
        js = FAKE_JS.replace('link, 0x08034c00 - 0x08025000)', 'link, L2.wideEnd - L2.wideStart, L2.tableLimit)')
        js = js.replace('import {l2Finalize, l2RecordsData}', 'import {L2, l2Finalize, l2RecordsData}')
        js = js.replace('l2RecordsData([blob], 0x8d0c0000)', 'l2RecordsData([blob], 0x8d0c0000, true)')
        self.assertNotEqual(js, FAKE_JS)
        for size, copied in ((l2_hot.TABLE_LIMIT, True), (l2_hot.TABLE_LIMIT + 4, False)):
            with self.subTest(size=size):
                big = copy.deepcopy(FAKE)
                big['plan']['tables'] = [['m.o', '.rodata.t', 0, size, 'tab']]
                big['sections'][3] = ['m.o', '.rodata.t', 0x8d002004, size]
                blobs, left = l2_loader.finalize_all({'m': big['plan']}, [], big['verdicts'], FakeLink(big), ['m'], True)
                self.assertEqual((len(blobs), left), (1, []))
                blob = blobs[0]
                self.assertEqual(bool(blob['tables']), copied)
                data = json.dumps({**big, 'halves': {str(k): v for k, v in big['halves'].items()},
                                   'words': {str(k): v for k, v in big['words'].items()}})
                run = subprocess.run(['node', '--input-type=module', '-e', js, data], cwd=ROOT, capture_output=True,
                                     text=True)
                self.assertEqual(run.returncode, 0, run.stderr[-2000:])
                self.assertEqual(run.stdout, l2_loader.records_data([blob], 0x8d0c0000, True).hex())

    def test_map(self):
        found = l2_loader.input_sections(MAP)
        self.assertEqual(found[('sdk/startup.o', '.text')], (0x8d0d0380, 0x40))
        self.assertEqual(found[('foo/voice.o', '.text._ZN3foo6renderEv')], (0x8d0d03c0, 0x120))
        self.assertEqual(found[('foo/voice.o', '.text._ZN3foo4stepEv')], (0x8d0d04e0, 0x80))
        self.assertEqual(found[('foo/native.o', '.text.cachehot.native')], (0x8d0d0564, 0x10))
        self.assertEqual(len(found), 4)

    def test_layout_merges_neighbours_and_keeps_line_offsets(self):
        runs, size = l2_loader.layout([(0x1004, 0x20, 'a', 1), (0x1030, 0x10, 'a', 2), (0x2010, 0x40, 'b', 1)])
        self.assertEqual(runs, [(0x1004, 0x1040, 4), (0x2010, 0x2050, 0x50)])
        self.assertEqual(size, 0x90)
        for start, _end, offset in runs:
            self.assertEqual(start % l2_loader.ALIGN, offset % l2_loader.ALIGN)
        self.assertEqual(l2_loader.blob_offset(runs, 0x1030), 0x30)
        self.assertEqual(l2_loader.blob_offset(runs, 0x2048), 0x88)
        self.assertIsNone(l2_loader.blob_offset(runs, 0x1800))

    def test_pcrel24(self):
        # CALL +10 bytes is `00 e3 05 00` (bfin-elf-as/ld); JUMP.L -4 is `ff e2 fe ff`.
        self.assertEqual(l2_loader.pcrel24(0xe3ff, 10), (0xe300, 0x0005))
        self.assertEqual(l2_loader.pcrel24(0xe200, -4), (0xe2ff, 0xfffe))
        self.assertEqual(l2_loader.pcrel24(0xe3ab, 0x2fffe), (0xe301, 0x7fff))

    def test_apply_is_position_independent(self):
        record = dict(bytes=64, segments=[(0x8d000000, 8, 0), (0x8d100000, 4, 32)], patches=[(2, 0xbeef), (40, 0x1234)])
        out = l2_loader.apply([b'\x01\x02\x03\x04\x05\x06\x07\x08', b'\x09\x0a\x0b\x0c'], record)
        self.assertEqual(out[:8], b'\x01\x02\xef\xbe\x05\x06\x07\x08')
        self.assertEqual(out[32:36], b'\x09\x0a\x0b\x0c')
        self.assertEqual(out[40:42], b'\x34\x12')
        self.assertEqual(len(out), 64)

    def test_table_addresses_follow_the_arena_address(self):
        # A copied table's address pair (L2Loader.hpp Address): the blob's arena address plus the table byte's offset.
        record = dict(bytes=64, segments=[(0x8d000000, 8, 0), (0x8d300040, 4, 32)], patches=[],
                      addresses=[(0, 0, 34), (4, 1, 34)])
        out = l2_loader.apply([bytes(8), b'\x09\x0a\x0b\x0c'], record, at=0x08025020)
        self.assertEqual(struct.unpack_from('<H', out, 0)[0], (0x08025020 + 34) & 0xffff)
        self.assertEqual(struct.unpack_from('<H', out, 4)[0], (0x08025020 + 34) >> 16)
        self.assertEqual(out[32:36], b'\x09\x0a\x0b\x0c')

    def test_tables_only_while_the_blob_fits(self):
        tables = [(0x8d300004, 4000, 'o', 'big'), (0x8d310010, 100, 'o', 'a'), (0x8d320000, 200, 'o', 'b')]
        # Everything fits: address order, each keeping its address modulo 32, after the code.
        placed, left = l2_loader.place_tables(tables, [0, 1, 2], 1000, 8192)
        self.assertEqual(left, set())
        self.assertEqual([k for k, _ in placed], [0, 1, 2])
        for k, at in placed:
            self.assertEqual(at % 32, tables[k][0] % 32)
            self.assertGreaterEqual(at, 1000)
        ends = [at + tables[k][1] for k, at in placed]
        self.assertTrue(all(placed[n + 1][1] >= ends[n] for n in range(len(placed) - 1)))
        # Too big with all of them: the small ones are copied, the big one stays in DDR, the blob fits.
        placed, left = l2_loader.place_tables(tables, [0, 1, 2], 1000, 2048)
        self.assertEqual(left, {0})
        self.assertEqual(sorted(k for k, _ in placed), [1, 2])
        self.assertLessEqual(max(-(-(at + tables[k][1]) // 32) * 32 for k, at in placed), 2048)
        # Code alone at the limit: no table, the code still makes a blob.
        self.assertEqual(l2_loader.place_tables(tables, [0, 1, 2], 2048, 2048), ([], {0, 1, 2}))
        self.assertEqual(l2_loader.place_tables(tables, [0, 1, 2], 1000, None)[1], set())

    def test_records_size_and_layout(self):
        blobs = [dict(owner='a', number=52, cls=0, bytes=96, segments=[(0x8d000000, 40, 0), (0x8d100000, 8, 64)],
                      entries=[(0x8d200008, 0x8d000004, 4)], patches=[(10, 1), (12, 2), (40, 3)],
                      addresses=[(20, 0, 66), (24, 1, 66)]),
                 dict(owner='b', number=23, cls=1, bytes=32, segments=[(0x8d000100, 20, 0)],
                      entries=[(0x8d200110, 0x8d000100, 0)], patches=[], addresses=[])]
        text = l2_loader.records_text(blobs)
        longs = sum(len(re.findall(r',', line)) + 1 for line in text.splitlines() if line.strip().startswith('.long'))
        shorts = sum(len(re.findall(r',', line)) + 1 for line in text.splitlines() if line.strip().startswith('.short'))
        self.assertEqual(4 * longs + 2 * shorts, l2_loader.records_bytes(blobs))
        self.assertIn('.Lpat0, 2, .Ladr0\n', text)   # the record ends at its addresses (L2Loader.hpp Blob)
        # Every record member is 32 bits (L2Loader.hpp): a segment 12 bytes, a patch 8, an address 12.
        self.assertIn('    .long 0x8d100000, 8, 64', text)
        self.assertNotIn('.short', text)
        self.assertEqual(l2_loader.records_bytes(blobs) -
                         l2_loader.records_bytes([dict(b, segments=[]) for b in blobs]), 12 * 3)
        self.assertEqual(l2_loader.records_bytes(blobs) -
                         l2_loader.records_bytes([dict(b, patches=[]) for b in blobs]), 8 * 3)
        self.assertEqual(l2_loader.records_bytes(blobs) -
                         l2_loader.records_bytes([dict(b, addresses=[]) for b in blobs]), 12 * 2)
        header = (PLATFORM / 'runtime/L2Loader.hpp').read_text(encoding='utf-8')
        self.assertIn('struct Segment { u32 source, bytes, offset; };', header)
        self.assertIn('struct Patch { u32 offset, value; };', header)
        self.assertIn('struct Address { u32 offset, high, target; };', header)
        self.assertIn('const u32 kRanges = 1;', header)
        self.assertIn('#ifdef OPXY_L2_WIDE' + chr(10) + '// The arena', header)
        self.assertIn('const u32 kRanges = 2;', header)
        # With l2_wide: a second range, the page above stock's L2, in the table and its size.
        self.assertEqual(l2_loader.records_bytes([], True), 4 + 16)
        self.assertIn(f'    .long {l2_loader.WIDE_START:#x}, {l2_loader.WIDE_END - l2_loader.WIDE_START}',
                      l2_loader.records_text([], True))
        self.assertNotIn(f'{l2_loader.WIDE_START:#x}', l2_loader.records_text([]))
        self.assertEqual(l2_loader.records_data(blobs, 0x8d400000, True)[:20],
                         struct.pack('<5I', 2, l2_loader.ARENA_START, l2_loader.ARENA_END - l2_loader.ARENA_START,
                                     l2_loader.WIDE_START, l2_loader.WIDE_END - l2_loader.WIDE_START))
        # A segment past 64 KiB has a record; one past the largest blob (l2_wide's range) has none.
        self.assertIn('.long 0x8d000100, 70000, 0', l2_loader.records_text([dict(blobs[1], segments=[(0x8d000100, 70000, 0)])]))
        with self.assertRaises(ValueError):
            l2_loader.records_text([dict(blobs[1], segments=[(0x8d000100, l2_loader.BLOB_LIMIT + 32, 0)])])
        # bfin-elf-as reads `.align n` as n bytes: the records' words need 4.
        self.assertNotIn('.align 2', text)
        self.assertEqual(text.count('.align 4'), 1)
        # The empty table (the first link's) is the count and the arena.
        self.assertEqual(l2_loader.records_bytes([]), 4 + 8)
        self.assertIn(f'    .long {l2_loader.ARENA_START:#x}, {l2_loader.ARENA_END - l2_loader.ARENA_START}',
                      l2_loader.records_text([]))

    def test_no_machine_names(self):
        # Generic: every machine is served by what the link shows, none by name.
        for name in ('l2_loader.py', 'l2_hot.py', 'l2_escape.py'):
            source = (ROOT / 'tooling' / name).read_text(encoding='utf-8')
            for machine in ('timestretch', 'macroosc', 'karplus', 'wavetable'):
                self.assertNotIn(machine, source.lower(), name)


class Profile(unittest.TestCase):
    def test_ring_moves_and_hooks(self):
        profile = config()
        l2_loader.check_profile(profile)
        moves = [p for p in profile['patches'] if p.get('service') == l2_loader.SERVICE and p['kind'] == 'limit']
        self.assertEqual([int(p['address'], 16) for p in moves], list(l2_loader.RING_SITES))
        # The arena lies inside the ring, keeping a guard each side; the ring's home inside the module reservation,
        # below stock's relocated tables, at the ring's address modulo a cache line.
        self.assertTrue(l2_loader.RING[0] < l2_loader.ARENA_START < l2_loader.ARENA_END < l2_loader.RING[1])
        self.assertEqual(l2_loader.ARENA_START % 32, 0)
        self.assertLessEqual(l2_loader.RING_HOME + l2_loader.RING_BYTES,
                             profile['module_base'] + profile['reserved_bytes'] - profile['table_bytes'])
        # Each edit changes the immediate only; anything else is refused.
        for change in (lambda p: p.update(length=4), lambda p: p.update(after=p['after'][:-4] + 'ffff'),
                       lambda p: p.pop('build'), lambda p: p.update(address='0x8c0ba0ea')):
            bad = copy.deepcopy(profile)
            change([p for p in bad['patches'] if p.get('service') == l2_loader.SERVICE and p['kind'] == 'limit'][0])
            with self.assertRaises(ValueError):
                l2_loader.check_profile(bad)

    def test_protected_code_admits_only_the_ring_moves(self):
        profile = config()
        moves = [p for p in profile['patches'] if p.get('service') == l2_loader.SERVICE and p['kind'] == 'limit']
        self.assertTrue(all(pipeline.reviewed_protected_edit(p) for p in moves))
        inside = [p for p in moves if any(lo <= int(p['address'], 16) < hi for lo, hi in pipeline.PROTECTED)]
        self.assertEqual(len(inside), 7)
        for change in ({'service': 'telemetry'}, {'build': False}, {'kind': 'text'}, {'address': '0x8c0ba0ec'}):
            self.assertFalse(pipeline.reviewed_protected_edit(dict(moves[0], **change)))

    def test_stock_voice_wrappers_are_read_through_a_data_symbol(self):
        # The loader reads stock's voice wrapper pointers (84c69838) to keep a sounding machine resident. They sit in
        # the block of stock's engine state (84c6899c..84c69aa4) a capability may move to L1 (fast_memory), so the
        # loader names them only through the profile's data symbol, which every link defines where they are.
        from tooling import native
        profile = document(ROOT / 'profiles/opxy-1.2.1.json')
        self.assertEqual(profile['data_symbols']['stock_voice_wrappers'], '0x84c69838')
        self.assertEqual(native.data_symbols(profile, set())['stock_voice_wrappers'], 0x84c69838)
        loader = (PLATFORM / 'runtime/L2Loader.cpp').read_text(encoding='utf-8')
        self.assertIn('__asm__("stock_voice_wrappers")', loader)
        for name in ('L2Loader.cpp', 'L2Loader.hpp', 'l2_loader_hooks.s'):
            source = (PLATFORM / platform_files.relative(name)).read_text(encoding='utf-8')
            for literal in re.findall(r'0x([0-9a-fA-F]{8})\b', source):
                self.assertFalse(0x84c6899c <= int(literal, 16) < 0x84c69aa4, f'{name}: 0x{literal}')
        # With the block moved, the browser builder's link (and the native one, data_moves) defines the symbol at the
        # moved address: the loader then reads the moved words.
        moved = dict(data_symbols=profile['data_symbols'],
                     data_moves=[dict(service='fast_memory', address='0x84c6899c', bytes=4360, to='0x11906d9c')])
        script = ("import {dataSymbols} from './builder/core.mjs';"
                  "const p = JSON.parse(process.argv[1]);"
                  "console.log(JSON.stringify([dataSymbols(p, new Set()), dataSymbols(p, new Set(['fast_memory']))]));")
        if shutil.which('node'):
            out = subprocess.run(['node', '--input-type=module', '-e', script, json.dumps(moved)], cwd=ROOT,
                                 capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stderr)
            off, on = json.loads(out.stdout)
            self.assertEqual(off['stock_voice_wrappers'], 0x84c69838)
            self.assertEqual(on['stock_voice_wrappers'], 0x11906d9c + 0x84c69838 - 0x84c6899c)

    def test_the_ring_is_a_free_tail_claim_when_on(self):
        # The moved ring is the loader's claim on the reservation's free tail (native.TAIL_CLAIMS): hot_code's home
        # search, in sdk.py build and the builder alike, places nothing over it while l2_loader is on.
        from tooling import hot_code, native
        from tooling.pipeline import config
        ring = (l2_loader.RING_HOME, l2_loader.RING_HOME + l2_loader.RING_BYTES)
        self.assertEqual(native.tail_claims(config(), {'block_trims'}), [])
        self.assertEqual(native.tail_claims(config(), {'l2_loader'}), [ring])
        self.assertEqual(l2_loader.ring_limit(), l2_loader.RING_HOME)
        top, size = 0x8d4cc380, 12304
        self.assertGreater(hot_code.home_address(top, 0x8d000000, size), ring[0])
        home = hot_code.home_address(top, 0x8d000000, size, [ring])
        self.assertLessEqual(home + size, ring[0])

    def test_l2_wide_without_the_loader_is_refused_before_compiling(self):
        # An extension declaring l2_wide without l2_loader would apply the page-table edits with no loader to use
        # them: refused, first thing in compile_collection (no toolchain is reached: the paths given here do not exist).
        import dataclasses
        from unittest import mock
        from tooling import native
        e = extensions.extension_at(ROOT / 'extensions/cpu')
        alone = extensions.active_capabilities(dataclasses.replace(
            e, capabilities=tuple(c for c in e.capabilities if c != 'l2_loader')))
        both = extensions.active_capabilities(e)
        self.assertIn('l2_wide', alone)
        self.assertNotIn('l2_loader', alone)
        with self.assertRaisesRegex(ValueError, 'l2_wide needs l2_loader'):
            native.check_l2_services(set(alone))
        native.check_l2_services(set(both))
        native.check_l2_services(set())
        with mock.patch.object(native, 'selected_services', return_value={'l2_wide'}), \
                self.assertRaisesRegex(ValueError, 'l2_wide needs l2_loader'):
            native.compile_collection(tempfile.gettempdir(), Path('missing-toolchain'), Path('missing-compiler'),
                                      config(), [], {}, '0.0.0')

    def test_a_switch_in_the_cpu_extension_on_without_a_setting(self):
        registry = document(ROOT / 'profiles/extensions.json')['capabilities']
        self.assertEqual(registry['l2_loader'], {'build': True, 'switch': True})
        self.assertEqual(registry['l2_wide'], {'build': True, 'switch': True})
        self.assertEqual(extensions.switch_capabilities(), ('l2_loader', 'l2_wide', 'l2_data'))
        cpu = document(ROOT / 'extensions/cpu/extension.json')
        self.assertTrue({'l2_loader', 'l2_wide', 'l2_data'} <= set(cpu['capabilities']))
        self.assertNotIn('settings', cpu)
        # Declared, it turns its service on.
        e = extensions.extension_at(ROOT / 'extensions/cpu')
        self.assertTrue({'l2_loader', 'l2_wide'} <= set(extensions.active_capabilities(e)))

    def test_tick_shares_the_background_site(self):
        profile = config()
        tick = [p for p in profile['patches'] if p['address'] == '0x8c0ba4f4']
        self.assertEqual(len(tick), 1)
        self.assertEqual(tick[0]['service'], 'audio_tick')
        self.assertEqual(tick[0]['symbols'], {'loadable': 'sdk_loader_tick_hook', 'l2_loader': 'sdk_l2_tick_hook',
                                             'telemetry': 'sdk_telemetry_tick'})
        hooks = (PLATFORM / 'runtime/l2_loader_hooks.s').read_text(encoding='utf-8')
        body = hooks[hooks.index('sdk_l2_tick_hook:'):]
        # Stock's work (the transport's handler, else stock's routine: sdk_telemetry_tick falls back to kit_absent)
        # first, then the loader's tick.
        self.assertLess(body.index('CALL (P1);'), body.index('CALL sdk_l2_tick;'))
        self.assertIn('P1.L = stock_8d4d6a10;', body)
        from tooling import native
        self.assertEqual(native.service_fallbacks({'l2_loader'})['telemetry'], {'sdk_telemetry_tick': 'kit_absent'})
        self.assertNotIn('telemetry', native.service_fallbacks(set()))

    def test_case_status_hook(self):
        profile = config()
        hook = [p for p in profile['patches'] if p.get('symbol') == 'sdk_l2_note_hook']
        self.assertEqual(len(hook), 1)
        hook = hook[0]
        self.assertEqual((hook['address'], hook['length'], hook['before'], hook['call'], hook['service']),
                         ('0x8d57c9ea', 4, 'fce3198f', True, 'l2_loader'))
        h0, h1 = struct.unpack('<HH', bytes.fromhex(hook['before']))
        offset = ((h0 & 0xff) << 16) | h1
        offset -= (1 << 24) if offset & 0x800000 else 0
        self.assertEqual(int(hook['address'], 16) + 2 * offset, 0x8d50e81c)
        source = (PLATFORM / 'runtime/l2_loader_hooks.s').read_text(encoding='utf-8')
        body = source[source.index('sdk_l2_note_hook:'):]
        self.assertIn('P1.L = stock_8d50e81c;', body)
        self.assertIn('P1.H = stock_8d50e81c;', body)
        loader = (PLATFORM / 'runtime/L2Loader.cpp').read_text(encoding='utf-8')
        self.assertIn('if (post && !skipped) { sdk_l2_state.pending = 0; post = false; }', loader)
        self.assertIn('if (gui && from != kBenchmarkCall) return;', loader)
        self.assertIn('if (post && gui) { sdk_l2_state.pending = 0; post = false; }', loader)

    def test_flush_comes_before_the_words(self):
        header = (PLATFORM / 'runtime/L2Loader.hpp').read_text(encoding='utf-8')
        flush = header.index('p.flush(at, at + b.bytes);')
        self.assertLess(flush, header.index('p.store(', flush))
        loader = (PLATFORM / 'runtime/L2Loader.cpp').read_text(encoding='utf-8')
        self.assertIn('void flush(u32 first, u32 end) { opxy::platform::publishCode(first, end); }', loader)
        shared = (PLATFORM / 'runtime/CodeCache.hpp').read_text(encoding='utf-8')
        body = shared[shared.index('void publishCode(u32 first, u32 end)'):]
        body = body[:body.index('#else\n')]
        self.assertLess(body.index('FLUSHINV'), body.index('IFLUSH'))
        # Then the branch predictor is cleared (a stale prediction from code loaded there before crashed a device).
        self.assertTrue(body.rstrip().endswith('__asm__ __volatile__("SSYNC; CSYNC;" : : : "memory");\n'
                                               '    clearBranchPredictor();'))

    def test_a_load_clears_the_branch_predictor_as_the_vendor_library_does(self):
        # The device flush, compiled: after the last IFLUSH it clears the Blackfin+ branch predictor (BP_CFG at
        # 0x1fc0a000, CLRBP bit 0) with interrupts off, SYSCFG's predictor-enable bit (8) set for the write and clear
        # for the clear's wait, then SYSCFG restored (as adi_code_cache_invalidate). Without it a blob loaded where
        # another machine's code ran followed a stale prediction into its own loop with a null pointer (device crash
        # in the mixed workload, a data CPLB miss at address 0 in arena code).
        compiler = blackfin_compiler()
        if compiler is None:
            self.skipTest('needs the pinned Blackfin compiler (set OPXY_TEST_COMPILER)')
        from tooling.native import CXX_FLAGS, includes
        with tempfile.TemporaryDirectory(prefix='l2-flush-') as folder:
            listing = Path(folder) / 'l2_loader.s'
            subprocess.run([str(compiler), *CXX_FLAGS, *('-I' + str(ROOT / path) for path in includes()), '-S',
                            str(PLATFORM / 'runtime/L2Loader.cpp'), '-o', str(listing)], check=True, capture_output=True,
                           timeout=300, **HIDDEN)
            text = listing.read_text(encoding='utf-8')
        start = text.index('__ZN12_GLOBAL__N_15flushEjj:')
        flush = text[start:text.index('.size\t__ZN12_GLOBAL__N_15flushEjj', start)]
        name = '__ZN4opxy8platformL20clearBranchPredictorEv'
        # Called out of line, after the last IFLUSH: the one copy whose place in its cache lines is fixed.
        self.assertGreater(flush.rindex(name), flush.rindex('IFLUSH'))
        start = text.index(name + ':')
        clear = text[start:text.index('.size\t' + name, start)]
        self.assertIn('8128', clear)   # BP_CFG's halves
        self.assertRegex(clear, r'-24576|40960')
        steps = re.findall(r'CLI|STI|CSYNC|SSYNC|BITSET \(R\d, ?[08]\)|BITCLR \(R\d, ?8\)|R\d = SYSCFG|SYSCFG = R\d|LSETUP', clear)
        self.assertEqual([re.sub(r'R\d, ?|R\d', '', step) for step in steps],
                         ['CLI', 'CSYNC', ' = SYSCFG', 'BITSET (8)', 'SYSCFG = ', 'CSYNC', 'BITSET (0)', 'SSYNC', 'BITCLR (8)',
                          'SYSCFG = ', 'CSYNC', 'LSETUP', 'SYSCFG = ', 'CSYNC', 'STI'], clear)

    def test_the_predictor_is_off_within_one_cache_line(self):
        # A copy whose CSYNC after switching the predictor off ended its 32-byte cache line stopped a device for good at
        # every start; moved within the line, or left out, the same image ran. So the assembled routine keeps everything
        # from that switch to the restored SYSCFG in one line, and its section keeps that place in any image.
        compiler = blackfin_compiler()
        assembler = compiler and compiler.with_name(compiler.name.replace('g++', 'as'))
        if compiler is None or not assembler.is_file():
            self.skipTest('needs the pinned Blackfin compiler and assembler (set OPXY_TEST_COMPILER)')
        from tooling.native import CXX_FLAGS, includes
        with tempfile.TemporaryDirectory(prefix='predictor-') as folder:
            unit, listing, built = (Path(folder) / name for name in ('unit.cpp', 'unit.s', 'unit.o'))
            unit.write_text('#include "CodeCache.hpp"\nvoid run() { opxy::platform::clearBranchPredictor(); }\n')
            subprocess.run([str(compiler), *CXX_FLAGS, *('-I' + str(ROOT / path) for path in includes()), '-S', str(unit),
                            '-o', str(listing)], check=True, capture_output=True, timeout=300, **HIDDEN)
            subprocess.run([str(assembler), '-mcpu=bf707', '-o', str(built), str(listing)], check=True, capture_output=True,
                           timeout=60, **HIDDEN)
            data = built.read_bytes()
        table, size, count = struct.unpack_from('<I', data, 32)[0], *struct.unpack_from('<HH', data, 46)
        sections = [struct.unpack_from('<10I', data, table + size * i) for i in range(count)]
        code = [(data[s[4]:s[4] + s[5]], s[8]) for s in sections if s[2] & 4 and b'\x24\x00' in data[s[4]:s[4] + s[5]]]
        self.assertEqual(len(code), 1)
        code, alignment = code[0]
        self.assertEqual(alignment % 32, 0)
        words = struct.unpack(f'<{len(code) // 2}H', code[:len(code) // 2 * 2])
        writes = [2 * i for i in range(len(words) - 1) if words[i] & 0xfff8 == 0x3e10 and words[i + 1] == 0x23]  # SYSCFG = Rn; CSYNC
        self.assertEqual(len(writes), 3, code.hex())   # enabled, disabled for the wait, restored
        self.assertEqual(writes[1] // 32, (writes[2] + 3) // 32, code.hex())

    def test_unchanged_requests_post_nothing(self):
        header = (PLATFORM / 'runtime/L2Loader.hpp').read_text(encoding='utf-8')
        body = header[header.index('inline bool request('):]
        self.assertLess(body.index('if (unchanged(s, t, slot, number))'), body.index('s.generation = s.generation + 1;'))


@unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
class Stock(unittest.TestCase):
    def setUp(self):
        self.image = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()

    def bytes_at(self, address, count):
        for b in ldr(self.image):
            if b['count'] and not b['fill'] and b['target'] <= address and address + count <= b['target'] + b['count']:
                at = b['offset'] + 16 + address - b['target']
                return self.image[at:at + count]
        raise AssertionError(f'No stock bytes at {address:#x}')

    def test_the_profile_edits_are_the_ring_sites(self):
        moves = [p for p in config()['patches'] if p.get('service') == l2_loader.SERVICE and p['kind'] == 'limit']
        expected = l2_loader.ring_edits(self.bytes_at)
        self.assertEqual([(int(p['address'], 16), bytes.fromhex(p['before']), bytes.fromhex(p['after'])) for p in moves],
                         expected)

    def test_only_the_eight_sites_name_the_ring(self):
        hits = l2_loader.scan(self.image, [l2_loader.RING])
        # The 64-bit instructions (first halfword 0xd800-0xdfff) whose immediate names any byte of the ring: the eight
        # sites, each loading its start. (Other halfword pairs that read as such a value are not immediates.)
        wide = [(a, v) for kind, a, v in hits if kind == 'Q' and
                struct.unpack('<H', self.bytes_at(a - 2, 2))[0] & 0xf800 == 0xd800]
        self.assertEqual(sorted(a for a, _v in wide), [s + 2 for s in l2_loader.RING_SITES])
        self.assertTrue(all(v == l2_loader.RING[0] for _a, v in wide))
        self.assertFalse([h for h in hits if h[0] == 'S'])
        # No data word holds its start (the data words inside its range are its neighbours' contents).
        self.assertFalse([h for h in hits if h[0] == 'W' and h[2] == l2_loader.RING[0]])

    def test_the_arena_is_cacheable_on_both_sides(self):
        pages = l2_loader.check_pages(self.image)
        self.assertTrue(pages['data'] and pages['instruction'])

    def test_wide_maps_the_page_above_stock_s_l2_on_both_sides(self):
        # l2_wide: each table's two boot-ROM pages become one 1 MB page (the ROM keeps its attributes) and the freed
        # entry maps 0x08040000-0x0807FFFF, L1-cacheable like stock's L2; no two entries overlap; the edits name
        # exactly stock's entries; the first range is mapped as before.
        pages = l2_loader.check_pages(self.image, wide=True)
        for side in ('data', 'instruction'):
            self.assertEqual(pages[side][-1]['start'], hex(l2_loader.WIDE_START))
            self.assertEqual(pages[side][-1]['bytes'], l2_loader.WIDE_END - l2_loader.WIDE_START)
            self.assertEqual(pages[side][:-1], l2_loader.check_pages(self.image)[side])
        edited = l2_loader.wide_tables(self.image)
        blocks = ldr(edited)
        for name, at in (('data', l2_loader.DCPLB_TABLE), ('instruction', l2_loader.ICPLB_TABLE)):
            before, after = l2_loader.page_table(self.image, ldr(self.image), at), l2_loader.page_table(edited, blocks, at)
            self.assertEqual(len(before), len(after))
            rom = [e for e in after if e[0] == 0x04000000]
            self.assertEqual(len(rom), 1)
            self.assertEqual(rom[0][1], 1 << 20)
            self.assertEqual(rom[0][2] & 0xfff0ffff, [e for e in before if e[0] == 0x04000000][0][2] & 0xfff0ffff)
            self.assertEqual([e for e in before if e[0] not in (0x04000000, 0x04040000)],
                             [e for e in after if e[0] not in (0x04000000, l2_loader.WIDE_START)])
        profile = config()
        edits = [p for p in profile['patches'] if p.get('service') == l2_loader.WIDE_SERVICE]
        self.assertEqual(len(edits), 4)
        for p in edits:
            self.assertEqual(self.bytes_at(int(p['address'], 16), 8).hex(), p['before'])

    def test_the_hooks_replace_stock_instructions(self):
        for p in config()['patches']:
            if p.get('service') == l2_loader.SERVICE and p['kind'] == 'hook':
                self.assertEqual(self.bytes_at(int(p['address'], 16), p['length']).hex(), p['before'])


class Loader(unittest.TestCase):
    def test_state_machine(self):
        # The loader's state-machine test: a missing compiler is a failure, not a skip.
        self.assertTrue(HOST_CXX, 'No working host C++ compiler: set OPXY_TEST_HOST_CXX (the on-chip loader state '
                                  'machine test cannot run, and must not be reported as passed)')
        # As every build compiles it, with l2_wide's second range (-DOPXY_L2_WIDE), and both again with the cache-aware
        # placement a profiling build's mixed workload compiles in (-DOPXY_L2_PLACEMENT).
        for defines in ((), ('-DOPXY_L2_WIDE=1',), ('-DOPXY_L2_PLACEMENT=1',), ('-DOPXY_L2_WIDE=1', '-DOPXY_L2_PLACEMENT=1')):
            with self.subTest(defines=defines), tempfile.TemporaryDirectory(prefix='l2-loader-') as folder:
                binary = Path(folder) / ('loader.exe' if os.name == 'nt' else 'loader')
                command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *defines, *platform_files.FLAGS,
                           str(ROOT / 'tests/fixtures/l2_loader.cpp'), '-o', str(binary)]
                result = subprocess.run(command, capture_output=True, text=True, timeout=120, **HIDDEN)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                # A few seconds: the fixture keeps its memory in flat arrays.
                result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600, **HIDDEN)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertTrue(result.stdout.startswith('ok'), result.stdout)
                # With the second range every machine fits: loaded once, never evicted (the pressure cases run without);
                # refused, the same pressure stays in the first range.
                wide = '-DOPXY_L2_WIDE=1' in defines
                self.assertIn('wide refused ok:' if wide else 're-adoption ok:', result.stdout)
                if not wide:
                    self.assertIn('shared pool ok:', result.stdout)
                if wide:
                    self.assertIn('wide ok:', result.stdout)
                if '-DOPXY_L2_PLACEMENT=1' in defines:
                    self.assertIn('placement ok:', result.stdout)

    def test_the_refused_case_catches_placement_that_ignores_the_refusal(self):
        # The fixture's refused case fails against a loader whose placement takes the second range whatever
        # wide_check decided (L2Loader.hpp usable made always true): the test would see that mistake.
        self.assertTrue(HOST_CXX, 'No working host C++ compiler: set OPXY_TEST_HOST_CXX')
        source = (PLATFORM / 'runtime/L2Loader.hpp').read_text(encoding='utf-8')
        honest = 'inline bool usable(const State& s, u32 r) { return r == 0 || s.wide == 1; }'
        self.assertIn(honest, source)
        with tempfile.TemporaryDirectory(prefix='l2-loader-mutant-') as folder:
            (Path(folder) / 'L2Loader.hpp').write_text(source.replace(
                honest, 'inline bool usable(const State&, u32) { return true; }'), encoding='utf-8')
            binary = Path(folder) / ('loader.exe' if os.name == 'nt' else 'loader')
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-DOPXY_L2_WIDE=1', '-I' + folder,
                       str(ROOT / 'tests/fixtures/l2_loader.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600, **HIDDEN)
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn('wide ok:', result.stdout)        # usable: the mutant behaves the same
            self.assertNotIn('wide refused ok:', result.stdout)
            self.assertRegex(result.stderr, 'second range|outside the arena')


class Build(unittest.TestCase):
    @unittest.skipUnless(os.environ.get('OPXY_TEST_COMPILER'), 'needs the pinned Blackfin tools (set OPXY_TEST_COMPILER)')
    def test_a_build_with_it_serves_every_machine_it_can(self):
        """sdk.py compile of a synth and an effect with a settings extension declaring l2_loader: both get a blob from
        the two links, the records are the module's last initialised data, and the module ends below the ring."""
        import json
        import shutil
        import sys
        home = Path(os.environ['OPXY_TEST_COMPILER'])
        with tempfile.TemporaryDirectory(prefix='l2-loader-build-') as work:
            work = Path(work)
            for name in ('probesynth', 'probefx'):
                shutil.copytree(ROOT / 'tests/fixtures/machines' / name, work / name)
            (work / 'loader').mkdir()
            (work / 'loader/extension.json').write_text(json.dumps({
                'id': 'loader', 'name': 'On-chip loader', 'description': 'Runs selected machines from on-chip L2.',
                'claims': [], 'actions': [], 'capabilities': ['l2_loader']}), encoding='utf-8')
            out = work / 'out'
            command = [sys.executable, str(ROOT / 'sdk.py'), 'compile', '--toolchain', str(home / 'bin'),
                       '--compiler', str(home), '--out', str(out), '--overwrite', '--profiling', 'on',
                       '--machine', str(work / 'probesynth'), '--machine', str(work / 'probefx'),
                       '--extension', str(work / 'loader')]
            run = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=1800, **HIDDEN)
            self.assertEqual(run.returncode, 0, run.stdout[-2000:] + run.stderr[-4000:])
            report = json.loads(next(out.rglob('compile-report.json')).read_text(encoding='utf-8'))
            loader = report['l2_loader']
            self.assertEqual(sorted(b['owner'] for b in loader['blobs']), ['probefx', 'probesynth'], loader['left'])
            for b in loader['blobs']:
                self.assertLessEqual(b['bytes'], l2_loader.ARENA_END - l2_loader.ARENA_START)
                self.assertGreater(b['entries'], 0)
            sections, symbols = elf32(next(out.rglob('module.elf')).read_bytes())
            table = symbols[l2_loader.TABLE]['value']
            data = sections['.data']
            self.assertEqual(table + loader['records_bytes'], data['address'] + data['size'])
            self.assertEqual(int(loader['records_address'], 16), table)
            end = max(s['address'] + s['size'] for s in sections.values() if s['flags'] & 2)
            self.assertLessEqual(end, l2_loader.RING_HOME)


# ----------------------------------------------------------------------------------------- callees no list names
CALLEES = ROOT / 'tests/fixtures/l2_callees'


def build_callees(work):
    """tests/fixtures/l2_callees compiled with the build's flags and linked at a module address: (program, link,
    disassembly text). Objects are named as a build names them (`<machine>/<unit>.o`)."""
    from types import SimpleNamespace
    from tooling import native
    compiler = blackfin_compiler()
    tools = compiler.parent
    (work / 'callee').mkdir()
    asm = work / 'callee/voice.s'
    subprocess.run([str(compiler), *native.CXX_FLAGS, '-S', str(CALLEES / 'voice.cpp'), '-o', str(asm)], check=True,
                   **HIDDEN)
    assembler = tools / ('bfin-elf-as.exe' if os.name == 'nt' else 'bfin-elf-as')
    for source, obj in ((asm, 'voice'), (CALLEES / 'native_count.s', 'native_count'),
                        (CALLEES / 'native_out.s', 'native_out')):
        subprocess.run([str(assembler), '-mcpu=bf707', str(source), '-o', str(work / 'callee' / (obj + '.o'))],
                       check=True, **HIDDEN)
    names = ['callee/voice.o', 'callee/native_count.o', 'callee/native_out.o']
    ld = tools / ('bfin-elf-ld.exe' if os.name == 'nt' else 'bfin-elf-ld')
    subprocess.run([str(ld), '-e', '0', '-Ttext', f'{MODULE:#x}', '-Map', 'module.map', '-o', 'module.elf', *names],
                   cwd=work, check=True, **HIDDEN)
    objdump = tools / ('bfin-elf-objdump.exe' if os.name == 'nt' else 'bfin-elf-objdump')
    text = subprocess.run([str(objdump), '-d', 'module.elf'], cwd=work, check=True, capture_output=True, text=True,
                          **HIDDEN).stdout
    objects = l2_hot.read_objects(work, names, ())
    program = l2_hot.Program(objects, {'callee/voice.o': asm}, (), ())
    sections, symbols = elf32((work / 'module.elf').read_bytes())
    link = l2_loader.Link(objects, l2_loader.input_sections((work / 'module.map').read_text(encoding='utf-8')),
                          l2_loader.Image(sections), symbols)
    machines = [SimpleNamespace(id=m, prefix=m, kind='synth') for m in ('callee', 'outcall')]
    return program, link, text, machines, sections


@unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
class Callees(unittest.TestCase):
    """A render loop calling the machine's own functions, none of them listed anywhere: the planner follows the calls
    itself, copies a callee holding a switch with its jump table, and calls one that cannot be copied through a
    veneer; a call out of a fixed object is still refused."""

    @classmethod
    def setUpClass(cls):
        cls.work = tempfile.TemporaryDirectory(prefix='l2-callees-')
        cls.program, cls.link, cls.text, cls.machines, cls.sections = build_callees(Path(cls.work.name))
        cls.found, cls.left = l2_loader.plans(cls.program, cls.machines)

    @classmethod
    def tearDownClass(cls):
        cls.work.cleanup()

    def test_the_switch_callee_is_copied_and_the_fixed_one_is_a_long_call(self):
        plan = self.found['callee']
        switch = [plan['tables'][k] for group in plan['switches'] for k in group]
        self.assertEqual(len(switch), 1)
        self.assertEqual(switch[0][3], 8 * 4)                 # eight cases
        # The switch's table is named by index in the plan's `switches`; the long call inside the loop is in the
        # compile report only.
        self.assertEqual(sorted(plan), ['cls', 'code', 'number', 'owner', 'slots', 'switches', 'tables', 'vtable'])
        self.assertEqual(plan['switches'], [[plan['tables'].index(switch[0])]])
        looped = l2_loader.loop_calls(self.program, self.machines)
        self.assertEqual({k: [t for _f, t in v] for k, v in looped.items()}, {'callee': ['_native_count']})

    def test_a_switch_table_whose_length_differs_from_the_assembly_is_not_taken(self):
        # switch_tables locates each table from the relocations; when their number or lengths are not the ones the
        # assembly shows, it takes none: the plan has no `switches`, so the copy's dispatch enters the DDR original.
        unit = self.program.units['callee/voice.o']
        block = next(b for b in unit.blocks.values() if b.switches)
        node = ('F', 'callee/voice.o', block.name)
        self.assertEqual([t[2] for t in l2_loader.switch_tables(self.program, node)], [8 * 4])
        kept = list(block.switches)
        try:
            label, entries, section = kept[0]
            block.switches = [(label, entries[:-1], section)]          # one case fewer than the relocations
            self.assertIsNone(l2_loader.switch_tables(self.program, node))
            block.switches = kept + [kept[0]]                          # one table more than the relocations
            self.assertIsNone(l2_loader.switch_tables(self.program, node))
            found, _left = l2_loader.plans(self.program, self.machines)
            self.assertNotIn('switches', found['callee'])
            self.assertFalse([t for t in found['callee']['tables'] if 'jump table' in t[4]])
        finally:
            block.switches = kept

    def test_a_call_out_of_a_fixed_object_is_still_refused(self):
        self.assertEqual([x['owner'] for x in self.left], ['outcall'])
        self.assertIn('no veneer in a fixed object', self.left[0]['reason'])

    def test_an_arithmetic_helper_that_calls_out_stays_in_memory(self):
        # The same machine with its fixed object taken for one of the compiler's helpers (a file's 64-bit division
        # calls the base's 32-bit one): the rest is copied, and the helper is a call out of it.
        with mock.patch.object(l2_loader.l2_hot.runtime, 'PREFIX', 'callee/native_out'):
            found, left = l2_loader.plans(self.program, self.machines)
        self.assertEqual(left, [])
        self.assertEqual(found['callee'], self.found['callee'])
        self.assertTrue(found['outcall']['code'])
        self.assertFalse([obj for obj, _section in found['outcall']['code'] if 'native_out' in obj])

    def blob(self, code):
        plan = self.found['callee']
        proven = l2_loader.verdicts(plan, self.link, code)
        blob, reason = l2_loader.finalize(plan, proven, self.link, l2_loader.ARENA_END - l2_loader.ARENA_START)
        self.assertIsNone(reason)
        return plan, blob

    @staticmethod
    def switch_label(plan):
        return plan['tables'][plan['switches'][0][0]][4]

    def case_words(self, plan, blob, at):
        """The copied jump table's words for arena address `at`, and its DDR words, or None when it stayed in DDR."""
        label = self.switch_label(plan)
        obj, name, value, size, _ = next(t for t in plan['tables'] if t[4] == label)
        ddr = self.link.section(obj, name)[0] + value
        segments = [self.link.image.read(start, n) for start, n, _off in blob['segments']]
        image = l2_loader.apply(segments, blob, at)
        copy = next((off for start, n, off in blob['segments'] if start == ddr), None)
        words = lambda data, o: list(struct.unpack_from(f'<{size // 4}I', data, o))
        return (None if copy is None else words(image, copy)), [self.link.word(ddr + j) for j in range(0, size, 4)]

    def test_the_jump_table_names_the_copy_when_proven(self):
        from tooling import l2_escape
        plan, blob = self.blob(l2_escape.Code(self.text))
        self.assertIn(self.switch_label(plan), [t['name'] for t in blob['tables']])
        at = l2_loader.ARENA_START
        copied, ddr = self.case_words(plan, blob, at)
        runs = [(s, s + n, off) for s, n, off in blob['segments'][:len(blob['segments']) - len(blob['tables'])]]
        self.assertEqual(copied, [at + l2_loader.blob_offset(runs, w) for w in ddr])

    def test_without_the_proof_the_table_and_its_words_stay_in_ddr(self):
        # The escape proof without the switch's targets fails closed (an indirect jump): the table is not copied, so
        # the copy's dispatch reads the DDR table and enters the DDR original, the same code.
        from tooling import l2_escape
        code = l2_escape.Code(self.text)
        code.dispatch = type('NoDispatch', (dict,), {'setdefault': lambda self, k, v: v})()
        plan, blob = self.blob(code)
        self.assertNotIn(self.switch_label(plan), [t['name'] for t in blob['tables']])
        kept = next(t for t in blob['tables_kept'] if t['name'] == self.switch_label(plan))
        self.assertIn('indirect jump', kept['reason'])
        copied, _ddr = self.case_words(plan, blob, l2_loader.ARENA_START)
        self.assertIsNone(copied)

    def test_a_table_inside_a_body_with_anything_else_keeps_it_in_ddr(self):
        text = '\n'.join(['.text;', '.align 4', '.global _f;', '.type _f, STT_FUNC;', '_f:', '\tP0.H = .L4;',
                          '\tP0.L = .L4;', '\tP2 = [P0];', '\tjump (P2);', '\t.section\t.rodata', '.L4:',
                          '\t.dd\t.L5;', '\t.long\t7;', '.text;', '.L5:', '\trts;', '\t.size\t_f, .-_f'])
        unit = l2_hot.Unit('x.o', text)
        self.assertEqual(unit.blocks['_f'].problem, 'switches section inside its body')
        good = unit.lines[:12] + unit.lines[13:]
        self.assertIsNone(l2_hot.Unit('x.o', '\n'.join(good)).blocks['_f'].problem)
        # A code label whose address the body forms itself (a computed goto) is not a switch.
        goto = good[:7] + ['\tP1.H = .L5;', '\tP1.L = .L5;'] + good[7:]
        self.assertEqual(l2_hot.Unit('x.o', '\n'.join(goto)).blocks['_f'].problem, 'a code label of its body is addressed')

    @unittest.skipUnless(shutil.which('node'), 'needs node')
    def test_the_builders_agree_on_the_jump_table(self):
        from tooling import l2_escape
        plan, blob = self.blob(l2_escape.Code(self.text))
        proven = l2_loader.verdicts(plan, self.link, l2_escape.Code(self.text))
        self.assertTrue(blob['tables'])
        keys = {(o, n) for o, n in plan['code']} | {(t[0], t[1]) for t in plan['tables']} | {tuple(plan['vtable'][:2])}
        sections = [[o, n, a, s] for (o, n), (a, s) in ((k, self.link.section(*k)) for k in keys)]
        for o, n, a, s in self.link.placed():
            if [o, n, a, s] not in sections and a >= MODULE:
                sections.append([o, n, a, s])
        relocations = {f'{o}|{n}': [list(r) for r in self.link.relocations(o, n) or []] for o, n, _a, _s in sections}
        halves, words = {}, {}
        for o, n, a, s in sections:
            data = self.link.image.read(a, s) if s else b''
            for j in range(0, s - 1, 2):
                halves[str(a + j)] = struct.unpack_from('<H', data, j)[0]
            for j in range(0, s - 3, 2):
                words[str(a + j)] = struct.unpack_from('<I', data, j)[0]
        fake = dict(plan=plan, sections=sections, relocations=relocations, halves=halves, words=words,
                    symbols={plan['number']: self.link.symbol(plan['number'])}, verdicts=proven,
                    identities={o: self.link.identity(o) for o, _n, _a, _s in sections})
        out = subprocess.run(['node', '--input-type=module', '-e', FAKE_JS, json.dumps(fake)], cwd=ROOT,
                             capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stderr[-2000:])
        self.assertEqual(out.stdout, l2_loader.records_data([blob], 0x8d0c0000).hex())


class KitOrder(unittest.TestCase):
    def test_a_loaded_record_is_checked_with_interrupts_on(self):
        # Thousands of patches take tens of microseconds, in which the audio task could not wake.
        loader = (PLATFORM / 'runtime/L2Loader.cpp').read_text(encoding='utf-8')
        body = loader[loader.index('u32 sdk_l2_add(const ll::Blob* blob, bool uses_pool, u32* entry) {'):]
        body = body[:body.index('\n}\n')]
        self.assertLess(body.index('ll::check('), body.index('Masked m;'))
        self.assertNotIn('ll::add(', body)

    def test_the_kit_links_the_loader_units_where_a_native_build_does(self):
        # A kit carries the loader's units off (tooling/browser_kit.py loader_objects) and inserts them where a native
        # build with the loader on links them (native.sdk_plan): after every SDK unit, the SDK's own extension units
        # (sdk/extension_runtime.o and the like) included, and before the linked extensions' objects and the
        # arithmetic runtime. Placed among the SDK units instead, every SDK unit after them moves.
        from types import SimpleNamespace
        from tooling import browser_kit, native
        linked = [SimpleNamespace(id='probe'), SimpleNamespace(id='capture')]
        # Every service an SDK unit belongs to, so a unit added after the loader's in SDK_UNITS fails here.
        services = set(native.units.UNIT_SERVICES.values()) - {l2_loader.SERVICE, native.units.full_memory.SERVICE}
        self.assertLessEqual({'extensions', 'loadable', 'tape'}, services)
        runtime = [dict(name='sdk/runtime/_muldi3.o', owner=None, runtime=True)]
        on = [name for name, _m, _step in native.sdk_plan(services | {l2_loader.SERVICE}, [], linked)]
        self.assertIn('sdk/extension_runtime.o', on)
        objects = [dict(name=name, owner=None, **({'extension': step.split(':')[1]} if step.startswith('extension:')
                                                  else {}))
                   for name, _m, step in native.sdk_plan(services, [], linked)] + runtime
        units = [name for name in on if name.startswith('sdk/l2_loader')]
        self.assertEqual(len(units), 2)
        at = browser_kit.loader_position(objects)
        kit = [o['name'] for o in objects[:at]] + units + [o['name'] for o in objects[at:]]
        self.assertEqual(kit, on + [o['name'] for o in runtime])
        # Without linked extensions or runtime members the units go last.
        plain = [o for o in objects if 'extension' not in o and not o.get('runtime')]
        self.assertEqual(browser_kit.loader_position(plain), len(plain))


# ------------------------------------------------------------------------------------------------- the simulator
MACHINES = (('blob_a', 40, 0), ('blob_b', 41, 0), ('blob_e', 72, 1), ('blob_c', 42, 0), ('blob_d', 43, 0))
VALUES = {'blob_a': 0x1234, 'blob_b': 0x0100, 'blob_e': 0x0777, 'blob_c': 0x0c00, 'blob_d': 0x0d00}


def sim_blobs(sections, symbols):
    """The probe's five blobs as tooling/l2_loader.py lays them out (layout, blob_offset): each function and its
    table, the vtable word, and the table's address pair (the P0.L and P0.H immediates) as address records."""
    text = sections['.text']
    out = []
    for name, number, cls in MACHINES:
        code, table = symbols[name], symbols[name + '_table']
        # P0.L = table; P0.H = table: each immediate is the instruction's second halfword.
        at = code['value'] - text['address']
        low, high = struct.unpack_from('<H', text['data'], at + 2)[0], struct.unpack_from('<H', text['data'], at + 6)[0]
        assert (high << 16 | low) == table['value'], name
        runs, size = l2_loader.layout(sorted([(code['value'], code['size'], 'probe', 0),
                                              (table['value'], table['size'], 'probe', 1)]))
        target = l2_loader.blob_offset(runs, table['value'])
        out.append(dict(owner=name, number=number, cls=cls, bytes=-(-size // 32) * 32,
                        segments=[(start, end - start, offset) for start, end, offset in runs],
                        entries=[(symbols[name + '_word']['value'], code['value'],
                                  l2_loader.blob_offset(runs, code['value']))],
                        patches=[], addresses=[(l2_loader.blob_offset(runs, code['value'] + 2), 0, target),
                                               (l2_loader.blob_offset(runs, code['value'] + 6), 1, target)]))
    return out


def run_simulator(out=None):
    """Build the probe (tests/fixtures/l2_loader_sim) with the records for its blobs and run it; returns its words."""
    compiler = blackfin_compiler()

    def tool(name):
        return compiler.with_name('bfin-elf-' + name + compiler.suffix)
    flags = ['-mcpu=bf707', '-O2', DEVICE_STD, '-ffreestanding', '-fno-exceptions', '-fno-rtti',
             '-fno-threadsafe-statics', '-fno-use-cxa-atexit', '-fno-asynchronous-unwind-tables', '-fno-unwind-tables',
             '-fno-common', '-fno-tree-loop-distribute-patterns', '-fomit-frame-pointer', '-nostdinc++',
             '-ffunction-sections', '-fdata-sections']
    with tempfile.TemporaryDirectory(prefix='l2-loader-sim-') as scratch:
        folder = Path(out or scratch)
        folder.mkdir(parents=True, exist_ok=True)

        def run(command, timeout=600):
            r = subprocess.run([str(c) for c in command], cwd=folder, capture_output=True, timeout=timeout, **HIDDEN)
            if r.returncode:
                raise AssertionError(f'{command[0]} failed:\n' + (r.stdout + r.stderr).decode(errors='replace')[-3000:])
            return r.stdout + r.stderr

        for source, obj in ((SIM / 'probe.cpp', 'probe'), (PLATFORM / 'runtime/L2Loader.cpp', 'loader')):
            run([compiler, *flags, *platform_files.FLAGS, f'-I{ROOT / "sdk/include"}', '-S', source, '-o', obj + '.gs'])
            run([tool('as'), '-mcpu=bf707', obj + '.gs', '-o', obj + '.o'])
        run([tool('as'), '-mcpu=bf707', SIM / 'blobs.s', '-o', 'blobs.o'])
        (folder / 'native.ld').write_text(
            test_floor_hooks.stock_definitions(folder, ('probe.o', 'loader.o', 'blobs.o')) +
            f'OUTPUT_ARCH(bfin)\nENTRY(sim_probe)\nSECTIONS {{ .text {MODULE:#x} : {{ *(.text.sim_probe) *(.text*) }} '
            '.rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { __sim_bss_start = .; *(.bss*) *(COMMON) '
            '. = ALIGN(4); __sim_bss_end = .; } /DISCARD/ : { *(.comment .note* .eh_frame*) } }\n')
        libgcc = next(compiler.parent.parent.glob('lib/gcc/bfin-elf/*/libgcc.a'))

        def link(blobs):
            (folder / 'records.s').write_text(l2_loader.records_text(blobs), encoding='utf-8', newline='\n')
            run([tool('as'), '-mcpu=bf707', 'records.s', '-o', 'records.o'])
            run([tool('ld'), '--gc-sections', '--defsym=stock_voice_wrappers=0x84c69838', '-T', 'native.ld',
                 '-o', 'native.elf',
                 'probe.o', 'loader.o', 'blobs.o', libgcc, 'records.o'])
            return elf32((folder / 'native.elf').read_bytes())
        # Two links, as a build does (tooling/native.py l2_loader_step): the records last, nothing else moves.
        sections, symbols = link([])
        blobs = sim_blobs(sections, symbols)
        sections2, symbols2 = link(blobs)
        for name, _n, _c in MACHINES:
            for s in (name, name + '_table', name + '_word'):
                assert symbols[s]['value'] == symbols2[s]['value'], s
        run([tool('objcopy'), '-O', 'binary', 'native.elf', 'native.bin'])
        entry = symbols2['sim_probe']['value']
        blob = (folder / 'native.bin').read_bytes()
        blob += b'\0' * (-len(blob) % 4)
        (folder / 'native_pad.bin').write_bytes(blob)
        # The simulator resets to 0x11a00000: P0 = 0x080a0000; JUMP (P0), the CCES runtime's start.
        (folder / 'reset.bin').write_bytes(bytes.fromhex('08e1000048e10a08500000000000'))
        (folder / 'code.s').write_text('\n'.join([
            '.section candidate;', '.global _candidate;', '_candidate:', '.INC/BINARY "native_pad.bin";',
            '.section reset_jump;', '.global _reset_jump;', '_reset_jump:', '.INC/BINARY "reset.bin";']) + '\n')
        mem = [f'MEM_CANDIDATE {{START({MODULE:#010x}) END(0x8d4d037f) TYPE(RAM) WIDTH(8)}}',
               'MEM_RESET_JUMP {START(0x11a00000) END(0x11a0000f) TYPE(RAM) WIDTH(8)}']
        sec = ['candidate {INPUT_SECTIONS($OBJECTS(candidate))}>MEM_CANDIDATE',
               'reset_jump {INPUT_SECTIONS($OBJECTS(reset_jump))}>MEM_RESET_JUMP']
        (folder / 'probe.c').write_text(
            '#include <stdio.h>\nstatic unsigned a[256];\nint main(){*(volatile unsigned*)0x1FC00004&=~2u;asm("ssync;");'
            '*(volatile unsigned*)0x1FC01004&=~2u;asm("csync;");unsigned n=((unsigned(*)(unsigned*))' + hex(entry) +
            ')(a),i;puts("L2_BEGIN");for(i=0;i<n;++i)printf("%08x\\n",a[i]);puts("L2_END");return 0;}\n')
        # The CCES runtime moves out of L1, the arena's L2 and the stock DDR words the probe sets.
        ldf = (CCES / 'Blackfin/ldf/ADSP-BF707.ldf').read_text()
        ldf = re.sub(r'^\s*MEM_L1_\w+\s*\{[^}]*\}\s*$', '', ldf, flags=re.M)
        for old, new in (('START(0x08002000)', 'START(0x080a0000)'),
                         ('START(0x84000000) END(0x85FFFFFF)', 'START(0x87000000) END(0x873FFFFF)'),
                         ('START(0x86000000) END(0x87FFFFFF)', 'START(0x87400000) END(0x877FFFFF)'),
                         ('#define START_ADDR 0x11A00000', '#define START_ADDR 0x080A0000'),
                         ('MEMORY {', 'MEMORY {\n' + '\n'.join(mem) + '\n'),
                         ('  SECTIONS {', '  SECTIONS {\n' + '\n'.join(sec) + '\n')):
            assert old in ldf, old
            ldf = ldf.replace(old, new, 1)
        ldf = re.sub(r'>\s*MEM_L1_\w+', '>MEM_L2_SRAM', ldf)
        (folder / 'probe.ldf').write_text(ldf)
        run([CCES / 'ccblkfn.exe', '-proc', 'ADSP-BF707', '-si-revision', '1.0', 'probe.c', 'code.s', '-T', 'probe.ldf',
             '-o', 'probe.dxe'], timeout=900)
        r = subprocess.run([str(CCES / 'System/chipfactory.exe'), '-proc', 'ADSP-BF707', '-sim-type', 'Functional-Sim',
                            '-bound-exe-time', '4000000000', '-exit-value', 'probe.dxe'],
                           cwd=folder, capture_output=True, timeout=3600, **HIDDEN)
        log = r.stdout + r.stderr
        found = re.search(rb'L2_BEGIN\s+(.*?)L2_END', log, re.S)
        if not found:
            raise AssertionError('No probe output:\n' + log.decode(errors='replace')[-2000:])
        return [int(v, 16) for v in found[1].split()], blobs, symbols2


def encoded(value):
    # L2Loader.cpp put: the fewest cycles that encode to `value` in a benchmark report.
    return (value * 580352 + 65534) // 65535


class Simulator(unittest.TestCase):
    @unittest.skipIf(test_floor_hooks.cces_unlicensed(), test_floor_hooks.SIMULATOR_UNLICENSED)
    @unittest.skipUnless(blackfin_compiler() and (CCES / 'System/chipfactory.exe').is_file(),
                         'Needs the Blackfin compiler and CCES')
    def test_both_board_roles_on_the_bf707_simulator(self):
        words, blobs, symbols = run_simulator()
        self.assertEqual(words[0], 0xf2000001)
        v = words[1:]
        self.assertEqual(len(v), 31)
        arena = lambda word: l2_loader.ARENA_START <= word < l2_loader.ARENA_END
        c, d = symbols['blob_c']['value'], symbols['blob_d']['value']
        # The DSP board: a request posts one job; the job loads; the word names the copy, at the DDR address modulo
        # a cache line; the copy runs with its copied table after the DDR original is made wrong.
        self.assertEqual(v[0], 3 + VALUES['blob_a'])
        self.assertEqual(v[1], 1)
        self.assertTrue(arena(v[3]), hex(v[3]))
        self.assertEqual(v[3] % 32, symbols['blob_a']['value'] % 32)
        self.assertEqual(v[4], 3 + VALUES['blob_a'])
        # A switch with room to spare evicts nothing: the old machine's copy stays and still runs.
        self.assertEqual((v[5], v[6], v[7]), (0, v[3], 3 + VALUES['blob_a']))
        self.assertTrue(arena(v[8]))
        self.assertEqual(v[9], 10 + VALUES['blob_b'])
        # A send effect.
        self.assertTrue(arena(v[10]))
        self.assertEqual(v[11], 5 + VALUES['blob_e'])
        # The tick's reconcile: a difference on two ticks in a row requests it, one job.
        self.assertEqual((v[12], v[13], v[14]), (0, 42, 1))
        self.assertTrue(arena(v[15]))
        # A switch that needs room: c's word goes back to DDR, two block flips pass, then d takes its space.
        self.assertGreaterEqual(v[16], 2)
        self.assertEqual(v[17], v[15])
        self.assertEqual(v[18], c)
        # The GUI board: other requests and the tick change nothing; the benchmark's synchronous load posts nothing,
        # evicts d (its drain completed without flips: forced) and runs c's copy after c's DDR original is made wrong.
        self.assertEqual((v[19], v[20], v[21]), (0, 0, 0))
        self.assertTrue(arena(v[22]))
        self.assertEqual(v[23], d)
        self.assertGreaterEqual(v[24], 1)
        self.assertEqual(v[25], 7 + VALUES['blob_c'])
        # Its status in the benchmark report: from the arena, on the GUI board (role + 1), one note call.
        self.assertEqual((v[26], v[27], v[28]), (encoded(1), encoded(2), encoded(1)))
        self.assertEqual(v[29], 6)
        self.assertGreaterEqual(v[30], 2)
        # The two copies certainly loaded at the end (c, just loaded; e, in use, never evicted) do not overlap.
        loaded = {'blob_e': v[10], 'blob_c': v[22]}
        spans = sorted((loaded[b['owner']] - b['entries'][0][2], b['bytes']) for b in blobs if b['owner'] in loaded)
        self.assertTrue(all(spans[k][0] + spans[k][1] <= spans[k + 1][0] for k in range(len(spans) - 1)), spans)


if __name__ == '__main__':
    unittest.main()
