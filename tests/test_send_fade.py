"""A send effect's source dry follows the send's fade on an effect change (SendFade.hpp)."""
import os
import re
import subprocess
import tempfile
import unittest
from platform_fixture import copy_unit
from dataclasses import replace
from pathlib import Path

from tooling import adapters, data_moves
from test_sample_services import HOST_CXX
from machine_fixtures import fixture
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'


def constants(path):
    """Each named address: a number, or a stock symbol (runtime/StockSymbol.hpp OPXY_STOCK_AT)."""
    text = path.read_text(encoding='utf-8')
    return {**{name: int(value, 16) for name, value in re.findall(r'\b(k[A-Z]\w*) = (0x[0-9a-f]+);', text)},
            **{name: int(value, 16) for name, value in re.findall(r'OPXY_STOCK_AT\((k[A-Z]\w*), ([0-9a-f]{8})\);', text)}}


def shimmed_stock(folder):
    """Stock.hpp with every stock address resolved through host_stock_address."""
    stock = (PLATFORM / 'runtime/Stock.hpp').read_text(encoding='utf-8')
    stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                          'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
    stock = stock.replace('reinterpret_cast<T*>(address)', 'reinterpret_cast<T*>(host_stock_address(address))')
    (folder / 'Stock.hpp').write_text(stock, encoding='utf-8')
    for header in ('SendFade.hpp', 'StockSymbol.hpp'):
        copy_unit(folder, header)


def run_host(folder, source):
    binary = folder / ('test.exe' if os.name == 'nt' else 'test')
    hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
    command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(folder),
               '-I' + str(ROOT / 'sdk/include'), str(source), '-o', str(binary)]
    result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
    if result.returncode:
        return result.returncode, result.stdout + result.stderr
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30, **hidden)
    return result.returncode, result.stdout + result.stderr


class StockWords(unittest.TestCase):
    def test_the_fade_gain_and_effect_words_are_stocks(self):
        # The same words the send hook (SendFx.cpp) and the ABI notes name.
        fade, send = constants(PLATFORM / 'audio/SendFade.hpp'), constants(PLATFORM / 'audio/SendFx.cpp')
        self.assertEqual(fade['kGain'], 0x8404caf8)
        self.assertEqual(fade['kRequested'], 0x84042700)
        self.assertEqual(fade['kCurrent'], 0x8404cb38)
        self.assertEqual(fade['kObjects'], 0x11b01d88)
        for name in ('kGain', 'kRequested', 'kCurrent', 'kObjects'):
            self.assertEqual(fade[name], send[name], name)
        abi = (ROOT / 'docs/abi-1.2.1.md').read_text(encoding='utf-8')
        for address in ('8404caf8', '84042700', '8404cb38', '11b01d88'):
            self.assertIn(address, abi)

    def test_no_word_is_in_a_block_fast_memory_moves(self):
        # Read at stock's address in every build: none may move with fast_memory.
        for name, address in constants(PLATFORM / 'audio/SendFade.hpp').items():
            for block in data_moves.BLOCKS.values():
                self.assertFalse(block.start <= address + 4 * 15 and address < block.end, (name, block.name))


class Generation(unittest.TestCase):
    def generated(self, **changes):
        with tempfile.TemporaryDirectory() as directory:
            return adapters.generate_fx_object(directory, replace(fixture('probefx'), **changes)).read_text()

    def test_a_declared_dry_follows_the_fade(self):
        text = self.generated(dry_parameter=3)
        self.assertIn('#include "SendFade.hpp"', text)
        self.assertIn('return opxy::platform::send_fade::dry(self, parameters[3]);', text)
        text = self.generated(dry_parameter=None, dry_level=0)
        self.assertIn('return opxy::platform::send_fade::dry(self, 0x0);', text)

    def test_unity_dry_reads_nothing(self):
        text = self.generated(dry_parameter=None, dry_level=None)
        self.assertNotIn('#include "SendFade.hpp"', text)
        self.assertNotIn('send_fade::dry', text)
        self.assertIn('return 0x7fffffff;', text)


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class Continuity(unittest.TestCase):
    def test_dry_and_return_sum_to_the_input_through_every_change(self):
        # Own-dry effect to a stock unity-dry one and back, the reverse, and a change turned
        # back mid-fade, at three send levels; and the plain answer shown to dip.
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            shimmed_stock(folder)
            code, output = run_host(folder, ROOT / 'tests/fixtures/send_fade.cpp')
        self.assertEqual(code, 0, output)


if __name__ == '__main__':
    unittest.main()
