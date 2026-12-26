"""Stock SDRAM addresses as link-time symbols (sdk/platform/opxy-1.2.1/runtime/StockSymbol.hpp OPXY_STOCK): SDK
source names none by a number, and both linkers define the symbols a link imports alike."""
from collections import namedtuple
import json
from pathlib import Path
from types import SimpleNamespace
import subprocess
import unittest

from tooling import contributors, data_moves, native
from tooling.native.services import stock_imports

ROOT = Path(__file__).resolve().parents[1]
# Stock's loaded SDRAM image spans 84000000..8fed8db0; below it the SDK's values are masks and constants (0x80000000).
SDRAM = namedtuple('Range', 'start end')(0x84000000, 0x90000000)


class StockSymbols(unittest.TestCase):
    def test_sdk_source_names_stock_sdram_only_through_symbols(self):
        self.assertEqual(data_moves.raw_references(blocks=[SDRAM], named=False), [])

    def test_contributor_sources_cannot_use_private_stock_symbols(self):
        with self.assertRaisesRegex(ValueError, 'stock symbols are private'):
            contributors.validate_source_boundary('extern int stock_840a0534;')
        with self.assertRaisesRegex(ValueError, 'stock symbols are private'):
            contributors.validate_native_assembly('.global _m_native_run; .long stock_840a0534;',
                                                  'run.s', 'm', 'm_native_run', False)

    def test_stock_import_permissions_match_per_object(self):
        # The same symbol is valid in a platform unit and invalid in the machine linked beside it.
        symbol = 'stock_840a0534'
        cases = [
            ('sdk/startup.o', 'startup', None, {}, symbol, True),
            ('sdk/plain/startup.o', 'startup', None, {}, symbol, True),
            ('m/screen.o', 'screen', 'm', {}, symbol, True),
            ('m/native_run.o', 'native:run', 'm', {}, symbol, False),
            ('m/extra.o', 'source:extra.cpp', 'm', {}, symbol, False),
            ('sdk/extension_probe.o', 'extension:probe', None, {'extension': 'probe'}, symbol, False),
            ('sdk/extension_panel.o', 'extension:panel', None, {'extension': 'panel'}, symbol, True),
            ('sdk/extension_other.o', 'extension:other', None, {'extension': 'panel'}, symbol, False),
            ('sdk/modules/foo.o', 'module:foo', None, {'moduleUsers': ['m']}, symbol, False),
            ('sdk/startup.o', 'startup', None, {}, 'stock_83ffffff', False),
            ('sdk/startup.o', 'startup', None, {}, 'stock_90000000', False),
            ('m/sample_voice.o', 'sample_voice', 'm', {}, 'stock_0803b9c4', True),
            ('m/voice.o', 'voice', 'm', {}, 'stock_11902c00', True),
            ('m/voice.o', 'voice', 'm', {}, 'stock_08040000', False),
            ('m/voice.o', 'voice', 'm', {}, 'stock_11b02000', False),
        ]
        extensions = [SimpleNamespace(id='panel', master_processor={}), SimpleNamespace(id='probe', master_processor=None)]
        for name, step, _, _, imported, allowed in cases:
            with self.subTest(name=name, imported=imported):
                if allowed:
                    self.assertEqual(stock_imports(name, step, [imported, 'other'], extensions), {imported})
                else:
                    with self.assertRaisesRegex(ValueError, "private|outside stock's memory"):
                        stock_imports(name, step, [imported], extensions)
        script = """
import assert from 'node:assert/strict';
import {stockImports} from './builder/core.mjs';
for (const [name, step, owner, tags, symbol, allowed] of CASES) {
  const object = {name, owner, ...tags, symbols: [
    {name: symbol, binding: 1, section: 0}, {name: 'other', binding: 1, section: 0}]};
  for (const key of ['master_filter', 'master_processor']) {
    const read = () => stockImports(object, [{id: 'panel', [key]: {}}, {id: 'probe'}]);
    if (allowed) assert.deepEqual(read(), [symbol]);
    else assert.throws(read, /private|outside stock's memory/);
  }
}
""".replace('CASES', json.dumps(cases))
        result = subprocess.run(['node', '--input-type=module', '-e', script], cwd=ROOT, capture_output=True,
                                text=True, timeout=60, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        self.assertEqual(result.returncode, 0, result.stderr)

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
