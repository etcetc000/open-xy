"""Stock L1 code addresses are loaded whole in SDK code (stock.hpp stock_whole; `Pn = imm32` in assembly).

Stock's own code reaches its L1 code memory (the profile's l1_code) only by whole forms: absolute calls and jumps
and 64-bit immediate loads. The compiler builds most constant addresses from two 16-bit halves (`reg.H = high`,
then `reg.L = low`, often several instructions apart), which leaves the high half of an L1 address in the image
with its low half somewhere else, and an address whose low 13 or more bits are zero from a 16-bit immediate and a
shift (`R0 = 36099 (Z); R0 <<= 13` for 0x11a06000). Loaded whole, every reference SDK code makes to stock L1 is one
instruction that image tools read exactly. This test reads the half form only; SDK sources name no stock L1
address of the shift kind.

The check: every SDK unit whose source is a fixed file (native.SDK_UNITS with a template .cpp or .s, and the
runtime units) is compiled or assembled with the pinned Blackfin tools as a build does, and every halfword of
each object's allocated sections is read: no high-half immediate load (1110 0001 0 1 0 reg(5), then imm16) whose
immediate is a 64 KiB page of the profile's l1_code. Not covered: units the build generates per collection
(startup, tables) and machines' own code; an address computed at run time.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import re
from pathlib import Path
import struct
import tempfile
import unittest

from tooling import native
from tooling.pipeline import ROOT
from test_divide import blackfin_compiler

PROFILE = json.loads((ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))
SHF_ALLOC, SHT_NOBITS = 0x2, 8


def l1_pages(profile):
    """The 64 KiB pages (address >> 16) of the profile's L1 code memory."""
    lo, hi = (int(v, 16) for v in profile['l1_code'])
    return set(range(lo >> 16, ((hi - 1) >> 16) + 1))


def high_half_loads(data, pages):
    """(offset, register, page) of every halfword pair of `data` (2-byte aligned) that reads as a high-half
    immediate load of a page in `pages`."""
    n = len(data) // 2
    hw = struct.unpack('<%dH' % n, data[:2 * n])
    return [(2 * k, hw[k] & 0x1f, hw[k + 1]) for k in range(n - 1) if hw[k] & 0xffe0 == 0xe140 and hw[k + 1] in pages]


def object_hits(path, pages):
    """Each high-half load of a page in `pages` in a relocatable object's allocated sections, as text."""
    data = Path(path).read_bytes()
    shoff, = struct.unpack_from('<I', data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from('<HHH', data, 0x2e)
    sections = [struct.unpack_from('<10I', data, shoff + i * shentsize) for i in range(shnum)]
    names = sections[shstrndx][4]
    hits = []
    for s in sections:
        if s[2] & SHF_ALLOC and s[1] != SHT_NOBITS and s[5]:
            name = data[names + s[0]:data.index(b'\0', names + s[0])].decode()
            hits += ['%s+%#x: register %d high half %#06x' % (name, *h)
                     for h in high_half_loads(data[s[4]:s[4] + s[5]], pages)]
    return hits


def guard_flags(source):
    """-DFLAG=1 for a unit that refuses to compile without FLAG (#ifndef FLAG, then #error), as only the builds
    that link it compile it."""
    return ['-D%s=1' % m for m in re.findall(r'^#ifndef (\w+)\n#error ', source.read_text(encoding='utf-8'), re.M)]


def fixed_units():
    """(name, source relative to the root) of every SDK unit whose source is a fixed file."""
    units = []
    for name in native.SDK_UNITS:
        for suffix in ('.cpp', '.s'):
            if (ROOT / native.TEMPLATES / (name + suffix)).is_file():
                units.append((name, native.TEMPLATES + name + suffix))
                break
    return units + [('divide', native.RUNTIME_ASM), ('memory', native.RUNTIME_CXX),
                    ('extension_runtime', 'sdk/platform/extension_runtime.cpp')]


class StockL1Loads(unittest.TestCase):
    def test_the_scan_reads_a_split_load_and_not_a_whole_one(self):
        pages = l1_pages(PROFILE)
        self.assertEqual(pages, {0x11a0})
        split = struct.pack('<4H', 0xe14a, 0x11a0, 0xe10a, 0x0ec0)                  # P2.H = 0x11a0; P2.L = 0xec0
        whole = struct.pack('<4H', 0xda0a, 0x11a0, 0x0ec0, 0)                       # P2 = 0x11a00ec0
        elsewhere = struct.pack('<4H', 0xe14a, 0x8d50, 0xe10a, 0x11a0)              # P2 = 0x8d5011a0
        self.assertEqual(high_half_loads(split, pages), [(0, 10, 0x11a0)])
        self.assertEqual(high_half_loads(whole + elsewhere, pages), [])
        self.assertEqual(high_half_loads(b'\0\0' + split, pages), [(2, 10, 0x11a0)])

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_no_sdk_unit_loads_half_of_a_stock_l1_address(self):
        home = blackfin_compiler().parents[1]
        tools = native.tool_paths(home / 'bin')
        gcc = native.compiler_paths(home)
        pages = l1_pages(PROFILE)
        units = fixed_units()
        self.assertIn(('profiling', native.TEMPLATES + 'profiling.s'), units)
        self.assertIn(('drum_controls_stock', native.TEMPLATES + 'drum_controls_stock.cpp'), units)
        self.assertIn(('drumline', native.TEMPLATES + 'drumline.cpp'), units)
        self.assertIn(('master_filter_stock', native.TEMPLATES + 'master_filter_stock.cpp'), units)
        self.assertIn(('master_bus', native.TEMPLATES + 'master_bus.cpp'), units)
        self.assertIn(('sample_studio_audio', native.TEMPLATES + 'sample_studio_audio.cpp'), units)
        with tempfile.TemporaryDirectory() as work:
            def build(unit):
                name, source = unit
                obj = Path(work) / (name + '.o')
                if source.endswith('.s'):
                    native.execute([tools['as'], '-mcpu=bf707', '-I', ROOT, '-o', obj, ROOT / source])
                else:
                    # As native.compile_cxx, with the flag a unit that compiles only in the builds that link it
                    # names in its guard (#ifndef FLAG / #error) defined.
                    assembly = obj.with_suffix('.s')
                    native.execute([gcc['cxx'], *native.CXX_FLAGS, *guard_flags(ROOT / source),
                                    *('-I' + str((ROOT / p).resolve()) for p in native.includes()),
                                    '-S', ROOT / source, '-o', assembly])
                    native.execute([tools['as'], '-mcpu=bf707', '-o', obj, assembly])
                return name, object_hits(obj, pages)
            with ThreadPoolExecutor(max_workers=8) as pool:
                found = {name: hits for name, hits in pool.map(build, units) if hits}
        self.assertEqual(found, {}, 'SDK units load half of a stock L1 address (load it whole: stock.hpp '
                                    'stock_whole, or Pn = imm32 in assembly): %s' % found)


if __name__ == '__main__':
    unittest.main()
