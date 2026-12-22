"""Stock SDRAM addresses as link-time symbols (sdk/platform/opxy-1.2.1/runtime/StockSymbol.hpp OPXY_STOCK): SDK
source names none by a number, and both linkers define the symbols a link imports alike."""
from collections import namedtuple
import json
from pathlib import Path
import subprocess
import unittest

from tooling import data_moves, native

ROOT = Path(__file__).resolve().parents[1]
# Stock's loaded SDRAM image spans 84000000..8fed8db0; below it the SDK's values are masks and constants (0x80000000).
SDRAM = namedtuple('Range', 'start end')(0x84000000, 0x90000000)


class StockSymbols(unittest.TestCase):
    def test_sdk_source_names_stock_sdram_only_through_symbols(self):
        self.assertEqual(data_moves.raw_references(blocks=[SDRAM], named=False), [])

    def test_both_linkers_define_a_links_stock_symbols_alike(self):
        names = ['stock_8d4d2910', 'stock_840a0534', 'stock_8d4d2910', 'stock_audio_engine', 'stock_8D4D2910',
                 'stock_8d4d291', 'stock_8d4d29100', 'kit_absent']
        expected = {'stock_840a0534': 0x840a0534, 'stock_8d4d2910': 0x8d4d2910}
        self.assertEqual(native.stock_symbols(names), expected)
        # A layout that places stock elsewhere passes where each address goes.
        moved = {name: value + 0x100 for name, value in expected.items()}
        self.assertEqual(native.stock_symbols(names, lambda address: address + 0x100), moved)
        script = ("import {stockSymbols} from './builder/core.mjs';\n"
                  f"const names = {json.dumps(names)};\n"
                  "console.log(JSON.stringify([stockSymbols(names), stockSymbols(names, a => a + 0x100)]));")
        result = subprocess.run(['node', '--input-type=module', '-e', script], cwd=ROOT, capture_output=True,
                                text=True, encoding='utf-8', timeout=60)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout), [expected, moved])


if __name__ == '__main__':
    unittest.main()
