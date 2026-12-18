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

The whole forms belong to collections offering hot_code (naming a plan, at 0 or 1) alone: they compile with
OPXY_HOT_CODE (native.HOT_CODE_DEFINE, and native.HOT_CODE_ASM for assembly), and every other build compiles each unit as before. The second check compiles
every fixed unit without it against the same checkout with ordinary stock loads in place of the optional
whole-load forms, and finds the objects byte-identical. Unrelated SDK changes belong in both trees.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import re
import shutil
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

from tooling import native
from tooling.pipeline import ROOT
from test_divide import blackfin_compiler
from off_path_code import IGNORED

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


def without_whole_loads(target):
    """Current SDK with ordinary stock loads instead of optional whole-load forms.

    Keep every other SDK change, as off_path_code.without_capabilities does. A
    historical merge base would wrongly require unrelated native PRs to leave
    every object and firmware byte unchanged. Fail if the reference transforms
    no longer recognize the load helpers; never silently compare identical trees.
    """
    target = Path(target)
    shutil.copytree(ROOT, target, ignore=IGNORED)
    stock = target / native.TEMPLATES / 'runtime/stock.hpp'
    text, count = re.subn(
        r'template <class Function, u32 kAddress> Function\* stock_whole\(\) \{\n.*?\n\}',
        'template <class Function, u32 kAddress> Function* stock_whole() {\n'
        '    return stock<Function>(kAddress);\n}',
        stock.read_text(encoding='utf-8'), flags=re.S)
    if count != 1:
        raise AssertionError('ordinary-load reference: stock_whole helper changed')
    stock.write_text(text, encoding='utf-8', newline='\n')

    profiling = target / native.TEMPLATES / 'runtime/profiling.s'
    text = profiling.read_text(encoding='utf-8')
    def halves(match):
        register, address = match[1], int(match[2], 16)
        return f'    {register}.H = 0x{address >> 16:04x};\n    {register}.L = 0x{address & 0xffff:04x};\n'
    text, count = re.subn(
        r'\.ifdef OPXY_HOT_CODE\n    (P[0-5]) = (0x[0-9a-fA-F]{8});\n\.else\n.*?\.endif\n',
        halves, text, flags=re.S)
    if not count or re.search(r'^\s*\.if.*\bOPXY_HOT_CODE\b', text, flags=re.M):
        raise AssertionError('ordinary-load reference: profiling load guards changed')
    profiling.write_text(text, encoding='utf-8', newline='\n')
    return target


def compile_unit(root, source, obj, tools, gcc, hot_code):
    """One fixed SDK unit of the tree at `root` into `obj`, as a build compiles it (native.compile_cxx, relative
    source, cwd the root), with the flag a unit's guard names; with OPXY_HOT_CODE when `hot_code`."""
    root, obj = Path(root), Path(obj).resolve()

    def run(args):
        subprocess.run([str(a) for a in args], cwd=root, check=True, capture_output=True, timeout=300,
                       **native.hidden_process())
    if source.endswith('.s'):
        run([tools['as'], '-mcpu=bf707', *(native.HOT_CODE_ASM if hot_code else ()), '-I', '.', '-o', obj, source])
        return obj
    # As native.compile_cxx, with the flag a unit that compiles only in the builds that link it names in its
    # guard (#ifndef FLAG / #error) defined.
    assembly = obj.with_suffix('.s')
    run([gcc['cxx'], *native.CXX_FLAGS, *guard_flags(root / source), *((native.HOT_CODE_DEFINE,) if hot_code else ()),
         *('-I' + str((root / p).resolve()) for p in native.includes()), '-S', source, '-o', assembly])
    run([tools['as'], '-mcpu=bf707', '-o', obj, assembly])
    return obj


def fixed_units():
    """(name, source relative to the root) of every SDK unit whose source is a fixed file."""
    units = []
    for name in native.SDK_UNITS:
        for suffix in ('.cpp', '.s'):
            if (ROOT / native.TEMPLATES / native.platform_files.relative(name + suffix)).is_file():
                units.append((name, native.TEMPLATES + native.platform_files.relative(name + suffix)))
                break
    return units + [('divide', native.RUNTIME_ASM), ('memory', native.RUNTIME_CXX),
                    ('extension_runtime', 'sdk/platform/common/extension/extension_runtime.cpp')]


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
        self.assertIn(('profiling', native.TEMPLATES + 'runtime/profiling.s'), units)
        self.assertIn(('drum_controls_stock', native.TEMPLATES + 'drum/drum_controls_stock.cpp'), units)
        self.assertIn(('drumline', native.TEMPLATES + 'drum/drumline.cpp'), units)
        self.assertIn(('master_filter_stock', native.TEMPLATES + 'extension/master_filter_stock.cpp'), units)
        self.assertIn(('master_bus', native.TEMPLATES + 'audio/master_bus.cpp'), units)
        self.assertIn(('sample_studio_audio', native.TEMPLATES + 'extension/sample_studio_audio.cpp'), units)
        with tempfile.TemporaryDirectory() as work:
            def build(unit):
                name, source = unit
                obj = compile_unit(ROOT, source, Path(work) / (name + '.o'), tools, gcc, hot_code=True)
                return name, object_hits(obj, pages)
            with ThreadPoolExecutor(max_workers=8) as pool:
                found = {name: hits for name, hits in pool.map(build, units) if hits}
        self.assertEqual(found, {}, 'SDK units of a collection offering hot_code load half of a stock L1 address (load it whole: '
                                    'stock.hpp stock_whole, or Pn = imm32 in assembly): %s' % found)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_without_hot_code_every_unit_matches_ordinary_stock_loads(self):
        home = blackfin_compiler().parents[1]
        tools = native.tool_paths(home / 'bin')
        gcc = native.compiler_paths(home)
        with tempfile.TemporaryDirectory() as work:
            work = Path(work)
            base = without_whole_loads(work / 'base')
            units = [(n, s) for n, s in fixed_units() if (base / s).is_file()]
            names = {n for n, _s in units}
            # Every unit that names a stock L1 address is compared.
            self.assertTrue({'profiling', 'drumline', 'drum_controls_stock', 'master_filter_stock', 'master_bus',
                             'sample_studio_audio', 'telemetry_native'} <= names, names)
            (work / 'here').mkdir()
            (work / 'there').mkdir()

            def build(unit):
                name, source = unit
                here = compile_unit(ROOT, source, work / 'here' / (name + '.o'), tools, gcc, hot_code=False)
                there = compile_unit(base, source, work / 'there' / (name + '.o'), tools, gcc, hot_code=False)
                return name, here.read_bytes() == there.read_bytes()
            with ThreadPoolExecutor(max_workers=8) as pool:
                differ = sorted(name for name, same in pool.map(build, units) if not same)
        self.assertEqual(differ, [], 'Without hot_code these SDK units differ from ordinary stock loads')


if __name__ == '__main__':
    unittest.main()
