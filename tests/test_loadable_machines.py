"""Packages of any kind but a synth (tooling/loadable/, loadable.cpp.in): the numbers the device
gives a part and the entries stock's lists get."""
import struct
import subprocess
import tempfile
from pathlib import Path
import unittest

from tooling import platform_files
from tooling.language import PORTABLE_STD
from tooling.loadable import container, reference_loader, xymod
import loadable_source
from test_divide import blackfin_compiler
from test_loadable import EXPORTS, HOST_CXX, LinkedPart

FX, FX_PAGE, STOCK_PAGE = 'echo_fx_id', 'echo_fx_page_id', 21
KIND = 3
# Its record (kind, then the 25 words after it) in .data, after code that reads its number and its page.
SOURCE = f'''.text
_code:
    R0.L = {FX};
    R0.H = {FX};
    R1.L = {FX_PAGE};
    R1.H = {FX_PAGE};
    CALL _memset;
    RTS;
.data
.global _entry
_entry:
    .long {KIND}, _code
    .space {reference_loader.MACHINE_RECORD_BYTES - 16}
    .long {FX} + 2, {FX_PAGE}
'''
AT, END = 0x8d110000, 0x8d200000


def linked(page=xymod.GIVEN_PAGE):
    return LinkedPart.link(SOURCE, numbers={FX: xymod.GIVEN_NUMBER, FX_PAGE: page})


class GivenNumbers(unittest.TestCase):
    """A part is linked without the number and page its slot gets: each use of one is a fix-up."""

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_each_use_of_a_number_is_a_fix_up(self):
        part = linked()
        given = sorted((kind, index, addend) for _at, kind, base, index, addend in part['fixups'] if base == xymod.BASE_NUMBER)
        self.assertEqual(given, sorted([(xymod.LOW, 0, 0), (xymod.HIGH, 0, 0), (xymod.LOW, 1, 0), (xymod.HIGH, 1, 0),
                                        (xymod.WORD, 0, 2), (xymod.WORD, 1, 0)]))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_one_file_takes_the_numbers_of_each_device(self):
        data = container.encode_part(linked())
        for number, page in ((11, 251), (62, 186)):
            image = reference_loader.place_part(data, AT, END, EXPORTS, [], 1, (number, page))['image']
            self.assertEqual(struct.unpack_from('<2I', image, len(image) - 8), (number + 2, page))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_stock_page_is_a_constant(self):
        part = linked(page=(STOCK_PAGE,))
        self.assertNotIn(xymod.GIVEN_PAGE, [index for _at, _kind, base, index, _a in part['fixups'] if base == xymod.BASE_NUMBER])
        self.assertEqual(struct.unpack_from('<I', part['image'], len(part['image']) - 4), (STOCK_PAGE,))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_part_that_uses_a_number_it_is_not_given_is_refused(self):
        with self.assertRaises(xymod.Refused) as caught:
            reference_loader.place_part(container.encode_part(linked()), AT, END, EXPORTS, [], 1)
        self.assertEqual(caught.exception.reason, 14)



def section(name):
    return loadable_source.piece(name)


FIX_HARNESS = r'''#include <cstdio>
typedef unsigned int u32; typedef unsigned char u8; typedef __UINTPTR_TYPE__ Address;
u32 get16(const u8* p) { return p[0] | p[1] << 8; }
u32 get32(const u8* p) { return get16(p) | get16(p + 2) << 16; }
void put16(u8* p, u32 v) { p[0] = static_cast<u8>(v); p[1] = static_cast<u8>(v >> 8); }
u32 value(const char*) { return 0; }
u8* atAddress(u32) { return nullptr; }
const void* const kExports[1] = {};
const u32 kVeneer = 10;
bool needsVeneer(const u8*) { return false; }
#include "section.cpp"
int main() {
    const u32 given[2] = {62, 186};
    for (u32 kind = 1; kind <= 3; ++kind)
        for (u32 index = 0; index < 3; ++index) {
            u8 record[12] = {4, 0, 0, 0, static_cast<u8>(kind), 3, static_cast<u8>(index), 0, 2, 0, 1, 0}, image[8] = {};
            u32 veneer = 0;
            const u32 reason = fix(record, image, 0x1000, 8, 0, nullptr, 0, nullptr, nullptr, 0, given, veneer);
            std::printf("%u %u %u %x\n", kind, index, reason, get32(image + 4));
        }
}
'''


SPLICE_HARNESS = r'''#include <cstdio>
#include <cstring>
typedef unsigned int u32;
#include "section.cpp"
int main(int, char** argv) {
    char to[256] = {};
    std::strcpy(to, argv[1]);
    const bool found = spliceList(to, static_cast<u32>(std::strlen(to)), argv[2], argv[3], static_cast<u32>(std::strlen(argv[3])));
    std::printf("%d %s", found, to);
}
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeMachines(unittest.TestCase):
    """The device's own code, cut from its files (loadable_source.py) and run on the host."""

    def program(self, name, harness):
        folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        (folder / 'section.cpp').write_text(section(name), encoding='utf-8')
        (folder / 'h.cpp').write_text(harness, encoding='utf-8')
        platform = xymod.ROOT / 'sdk/platform/opxy-1.2.1'
        done = subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', *platform_files.FLAGS, f'-I{xymod.ROOT / "sdk/include"}',
                               *(f'-I{p}' for p in (platform, *platform.iterdir()) if p.is_dir()), '-o', str(folder / 'h'),
                               str(folder / 'h.cpp')], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr[:2000])
        return lambda *args: subprocess.run([str(folder / 'h'), *args], check=True, capture_output=True, text=True).stdout

    def test_a_fix_up_takes_the_slots_number_or_page(self):
        lines = [line.split() for line in self.program('fix', FIX_HARNESS)().splitlines()]
        for kind, index, reason, got in lines:
            value = {'0': 62, '1': 186}.get(index)
            if value is None:
                self.assertEqual((reason, got), ('14', '0'))
                continue
            value += 0x10002
            self.assertEqual((reason, int(got, 16)), ('0', {'1': value, '2': value & 0xffff, '3': value >> 16}[kind]))


    def test_entries_join_the_list_they_belong_to(self):
        run = self.program('catalog splice', SPLICE_HARNESS)
        lists = '{"engine_types":[{"a":[1,2]}],"fx_types" : [{"n":"x]"}] ,"seq_types":[]}'
        self.assertEqual(run(lists, '"fx_types"', ',{"n":"echo"}'),
                         '1 ' + lists.replace('"x]"}]', '"x]"},{"n":"echo"}]'))
        self.assertEqual(run(lists, '"engine_types"', ',{}'), '1 ' + lists.replace('[1,2]}]', '[1,2]},{}]'))
        self.assertEqual(run(lists, '"none"', 'abc'), f'0 {lists}   ')


if __name__ == '__main__':
    unittest.main()
