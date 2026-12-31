"""The changes to stock's code a file may switch on (loadable/LoadSites.hpp, tooling/loadable/loader_source.py site_table)."""
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import unittest
from unittest import mock

from tooling import hot_code, native
from tooling.language import PORTABLE_STD
from tooling.extensions import SITES
from tooling.formats import ldr, mapped_offset
from tooling.loadable import loader_source, xymod
from tooling.native import config, package
from tooling.stock_tables import decode
from test_loadable import HOST_CXX

OBJDUMP = xymod.ROOT / f'local/toolchain/bin/bfin-elf-objdump{".exe" if os.name == "nt" else ""}'
STOCK = os.environ.get('OPXY_TEST_STOCK_OS')
# Each site, its length, and the start of stock's function it is in.
FUNCTIONS = {0x8d4fc00e: (8, 0x8d4fbd48), 0x8d50711a: (8, 0x8d507112), 0x8d508418: (8, 0x8d50831c),
             0x8d5084dc: (8, 0x8d50831c), 0x8d595a3c: (4, 0x8d595882), 0x8d59554c: (4, 0x8d595420),
             0x8d59285e: (4, 0x8d592750)}


def edits():
    return [p for p in config()['patches'] if p.get('service') in SITES]


HARNESS = '''#include <cstdio>
#include "LoadSites.hpp"
using namespace opxy::platform::contract;
typedef unsigned short Half;
alignas(4) Half code[8] = {1, 2, 3, 4, 5, 6, 7, 8};
alignas(4) Half hook[2];
const Site sites[] = {
    {reinterpret_cast<unsigned char*>(code), 2, 4, {1, 2, 3, 4}, {1, 9, 9, 4}, nullptr},
    {reinterpret_cast<unsigned char*>(code + 4), 1, 2, {5, 6}, {}, hook},
    {reinterpret_cast<unsigned char*>(code + 6), 1, 2, {7, 8}, {}, hook},
};
opxy::u32 written, published;
void set(opxy::u32 wanted) {
    published = 0;
    sitesSet(sites, 3, wanted, written, [](const unsigned char*, opxy::u32 bytes) { published += bytes; });
    long target = -1;
    if (code[4] >> 8 == 0xe3) {
        long field = (code[4] & 0xff) << 16 | code[5];
        if (field >> 23) field -= 1 << 24;
        target = reinterpret_cast<unsigned char*>(code + 4) + 2 * field == reinterpret_cast<unsigned char*>(hook);
    }
    std::printf("%u %u%u%u%u call=%ld last=%s written=%u published=%u\\n", wanted, code[0], code[1], code[2], code[3],
                target, code[6] == 7 && code[7] == 8 ? "stock" : "changed", written, published);
}
int main() {
    set(0); set(2); set(2); set(3); set(1); set(0);
    code[1] = code[2] = 9;                    // the image came with this group on
    std::printf("ready=%d\\n", sitesReady(sites, 3, 2));
    set(2); set(0);
    code[7] = 80;                             // one site of the other group is neither
    std::printf("ready=%d %d unknown=%d\\n", sitesReady(sites, 3, 1), sitesReady(sites, 3, 3), sitesReady(sites, 3, 4));
    set(1);
    Site s = sites[1];
    s.hook = reinterpret_cast<const void*>(reinterpret_cast<__UINTPTR_TYPE__>(s.at) + (1 << 24));
    std::printf("reach=%d", sitesReady(&s, 1, 1));
    s.hook = reinterpret_cast<const void*>(reinterpret_cast<__UINTPTR_TYPE__>(s.at) + (1 << 24) - 2);
    std::printf("%d", sitesReady(&s, 1, 1));
    s.hook = reinterpret_cast<const void*>(reinterpret_cast<__UINTPTR_TYPE__>(s.at) - (1 << 24));
    std::printf("%d\\n", sitesReady(&s, 1, 1));
}
'''


class Sites(unittest.TestCase):
    def test_the_table_is_the_profiles_seven_edits(self):
        self.assertEqual({int(p['address'], 16): p['length'] for p in edits()}, {a: n for a, (n, _f) in FUNCTIONS.items()})
        table = loader_source.site_table(config())
        rows = re.findall(r'\{kSite(\d)\.pointer\(\), (\d), (\d), \{([^}]*)\}, \{([^}]*)\}, (\w+)\}', table)
        self.assertEqual(len(rows), 7)
        code = config()['hot_code']['stock_code']  # stock's code in SDRAM, which each layout's link relocates
        for (index, group, halves, before, after, hook), p in zip(rows, edits()):
            address = p['address'][2:]
            self.assertIn(f'OPXY_STOCK_AT(kSite{index}, {address});', table)
            self.assertTrue(any(int(a, 16) <= int(address, 16) < int(b, 16) for a, b in code), address)
            data = lambda text: struct.pack(f'<{halves}H', *(int(h, 16) for h in text.split(', '))).hex()
            self.assertEqual((1 << SITES.index(p['service']), 2 * int(halves), data(before)), (int(group), p['length'], p['before']))
            if p['kind'] == 'hook':
                self.assertIn(f'{hook}[] __asm__("{p["symbol"]}");', table)
            else:
                self.assertEqual((data(after), hook), (p['after'], 'nullptr'))
        # Only what replaces whole instructions with fixed bytes or a call can be switched.
        for change in (dict(length=6), dict(kind='move'), dict(address='0x8d4fc00f')):
            with self.subTest(change=change), self.assertRaises(ValueError):
                loader_source.site_table({'patches': [{**edits()[0], **change}]})

    def test_a_site_is_one_whole_instruction_by_its_encoding(self):
        for p in edits():
            for data in (p['before'], *([p['after']] if 'after' in p else [])):
                if p['length'] == 8:
                    decode('imm32', bytes.fromhex(data))  # Rn = imm32, the 64-bit form
                else:  # R1 = B [SP + n] (Z), 32 bits: replaced by a CALL, 32 bits
                    self.assertEqual(struct.unpack_from('<H', bytes.fromhex(data))[0], 0xe4b1)

    @unittest.skipUnless(STOCK and OBJDUMP.is_file(), 'Needs the stock OS and the Blackfin binutils')
    def test_a_site_is_one_whole_instruction_of_stocks_code(self):
        stock = Path(STOCK).read_bytes()
        blocks = ldr(stock)
        for address, (length, function) in FUNCTIONS.items():
            size = address + length + 8 - function
            at = mapped_offset(blocks, function, size)
            with tempfile.TemporaryDirectory() as temporary:
                part = Path(temporary) / 'code.bin'
                part.write_bytes(stock[at:at + size])
                text = subprocess.run([OBJDUMP, '-D', '-b', 'binary', '-m', 'bfin', '-Mbf707', f'--adjust-vma={function:#x}',
                                       part], check=True, capture_output=True, text=True).stdout
            starts = [int(line.split(':')[0], 16) for line in text.splitlines() if re.match(r'[0-9a-f]{8}:\t[^\t]*\t\S', line)]
            self.assertEqual([a for a in starts if address <= a <= address + length], [address, address + length], hex(address))

    def test_no_site_is_in_code_that_is_copied_elsewhere(self):
        """Code hot_code runs from L1 keeps its copy, so a site there would do nothing."""
        plan = hot_code.read_plan(xymod.ROOT / 'profiles/opxy-1.2.1-hot-code.json', config())
        copied = [(int(r['entry'], 16), int(r['end'], 16)) for r in plan['regions']]
        # Stock Drumline, which hot_code moves out of L1, and the data fast_memory moves.
        copied.append(tuple(int(a, 16) for a in config()['hot_code']['slot']))
        copied += [(int(m['address'], 16), int(m['address'], 16) + m['bytes']) for m in config()['data_moves']]
        for address, (length, _function) in FUNCTIONS.items():
            self.assertFalse([r for r in copied if r[0] < address + length and address < r[1]], hex(address))

    def test_a_loader_build_refuses_a_hot_code_plan_that_copies_a_site(self):
        plan = json.loads((xymod.ROOT / 'profiles/opxy-1.2.1-hot-code.json').read_text(encoding='utf-8'))
        plan['regions'].append({'entry': '0x8d595882', 'end': '0x8d595a3e', 'stock_sha256': '0' * 64})
        with tempfile.TemporaryDirectory() as temporary, \
                mock.patch.object(package, 'hot_code_on', return_value=True), \
                mock.patch.object(package, 'check_boot_size'), \
                mock.patch.object(hot_code, 'run', return_value=(b'image', {})) as run:
            path = Path(temporary) / 'plan.json'
            path.write_text(json.dumps(plan), encoding='utf-8')
            step = lambda machines: package.hot_code_step(temporary, b'', b'linked', config(), config(), machines, plan=path)
            with self.assertRaisesRegex(ValueError, 'copies 0x8d595a3c, which the startup loader changes for aux_brain'):
                step(native.Collection([], [], {'loadable_base': True}))
            run.assert_not_called()
            self.assertEqual(step(native.Collection([], []))[0], b'image')  # built in, the copy has the change too

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_groups_switch_on_and_off_whole_or_not_at_all(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'h.cpp').write_text(HARNESS, encoding='utf-8')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-Wno-unused-function', f'-I{xymod.ROOT / "sdk/include"}',
                            f'-I{xymod.ROOT / "sdk/platform/opxy-1.2.1/loadable"}', '-o', str(root / 'h'), str(root / 'h.cpp')],
                           check=True, capture_output=True)
            said = subprocess.run([str(root / 'h')], check=True, capture_output=True, text=True).stdout
        self.assertEqual(said.splitlines(), [
            '0 1234 call=-1 last=stock written=0 published=0',
            '2 1994 call=-1 last=stock written=1 published=8',
            '2 1994 call=-1 last=stock written=1 published=0',
            '3 1994 call=1 last=changed written=7 published=8',
            '1 1234 call=1 last=changed written=6 published=8',
            '0 1234 call=-1 last=stock written=0 published=8',
            'ready=1',
            '2 1994 call=-1 last=stock written=0 published=0',
            '0 1994 call=-1 last=stock written=0 published=0',
            'ready=0 0 unknown=0',
            '1 1994 call=-1 last=changed written=0 published=0',
            'reach=011'])
