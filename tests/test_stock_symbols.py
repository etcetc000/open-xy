"""Stock SDRAM addresses as link-time symbols (sdk/platform/opxy-1.2.1/runtime/StockSymbol.hpp OPXY_STOCK): SDK
source names none by a number, nor any of the chip's memory in what a machine's file can hold, and both linkers define
the symbols a link imports alike."""
from collections import namedtuple
import json
from pathlib import Path
import re
from types import SimpleNamespace
import subprocess
import unittest

from tooling import contributors, data_moves, native
from tooling.l1_decode import ON_CHIP
from tooling.native.services import stock_imports

ROOT = Path(__file__).resolve().parents[1]
# Stock's loaded SDRAM image spans 84000000..8fed8db0; below it the SDK's values are masks and constants (0x80000000).
SDRAM = namedtuple('Range', 'start end')(0x84000000, 0x90000000)
# The SDK's templates that only a base builds, for itself: none of their code goes into a machine's file.
BASE_TEMPLATES = {'loadable.cpp.in', 'startup.cpp.in', 'registration_stock.cpp.in', 'screen_order.cpp.in',
                  'voice_heap_arena.cpp.in', 'benchmark_drum.cpp.in', 'benchmark_effect.cpp.in', 'benchmark_sample.cpp.in'}


def file_sources():
    """Every SDK file whose code a machine's file (.xymod) can hold: the public headers, the templates its units are
    made from (the SDK's and tooling/adapters/templates) and the headers the adapters include, and all they include
    (every file of that name, wherever it is). The packer's scan of a part's code (part_link.check_addresses) is a
    heuristic for what a compiler makes; this rule is what keeps the chip's addresses out of a file."""
    platform = [p for folder in ('sdk/platform/opxy-1.2.1', 'sdk/platform/common') for p in (ROOT / folder).rglob('*')
                if p.is_file()]
    named = {}
    for path in platform:
        named.setdefault(path.name, []).append(path)
    roots = [p for p in (ROOT / 'sdk/include').rglob('*') if p.is_file()]
    roots += [p for p in platform if p.name.endswith('.cpp.in') and p.name not in BASE_TEMPLATES]
    roots += sorted((ROOT / 'tooling/adapters/templates').glob('*.cpp.in'))
    for script in sorted((ROOT / 'tooling/adapters').glob('*.py')):
        roots += [p for name in re.findall(r'#include "([\w.]+\.hpp)"', script.read_text(encoding='utf-8'))
                  for p in named.get(name, [])]
    seen, waiting = set(), roots
    while waiting:
        path = waiting.pop()
        if path in seen:
            continue
        seen.add(path)
        for name in re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', path.read_text(encoding='utf-8', errors='replace'), re.M):
            public = ROOT / 'sdk/include' / name
            waiting += [public] if public.is_file() else named.get(Path(name).name, [])
    return {p.relative_to(ROOT).as_posix() for p in seen}


class StockSymbols(unittest.TestCase):
    def test_sdk_source_names_stock_sdram_only_through_symbols(self):
        self.assertEqual(data_moves.raw_references(blocks=[SDRAM], named=False), [])

    def test_what_a_file_can_hold_names_no_on_chip_address_by_a_number(self):
        # Another base has other things in the chip's memory, and no base can correct a number inside a file: SDK code a
        # file can hold names stock's on-chip memory only through its symbols (OPXY_STOCK), which the base binds.
        sources = file_sources()
        self.assertTrue({'sdk/platform/opxy-1.2.1/player/Players.hpp', 'sdk/include/opxy/audio.hpp',
                         'sdk/platform/opxy-1.2.1/loadable/loaded_voice.cpp.in'} <= sources)
        self.assertNotIn('sdk/platform/opxy-1.2.1/loadable/LoadPackage.hpp', sources)
        blocks = [SDRAM._make(block) for block in ON_CHIP]
        self.assertEqual([found for found in data_moves.raw_references(blocks=blocks, named=False) if found[0] in sources], [])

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
            ('m/envelope_screen.o', 'envelope_screen', 'm', {}, symbol, True),
            ('m/envelope_display.o', 'envelope_display', 'm', {}, symbol, False),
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
