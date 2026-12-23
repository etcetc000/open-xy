"""Full-memory layout option (tooling/full_memory.py, builder/core.mjs): Python and JS produce
identical translated profiles, base images and linker symbols, while standard and expanded
layouts stay unchanged."""
import json
import os
from pathlib import Path
import re
import subprocess
import unittest
from unittest.mock import patch

from tooling import full_memory, memory, pipeline, stock_tables
from tooling.formats import sha
from tooling.native import package

ROOT = Path(__file__).resolve().parents[1]


def run_node(script):
    result = subprocess.run(['node', '--input-type=module', '-e', script], cwd=ROOT, capture_output=True,
                            text=True, encoding='utf-8', timeout=60)
    if result.returncode != 0:
        raise AssertionError(result.stderr or result.stdout)
    return result.stdout


class FullMemory(unittest.TestCase):
    def test_boot_file_limit_before_and_after_optional_hot_code(self):
        limit = 8 * 1024 * 1024
        image = bytes(limit)
        oversized = bytes(limit + 1)
        with patch.object(package, 'hot_code_on', return_value=False):
            self.assertEqual(package.hot_code_step(None, None, image, {}, {}, []), (image, {}))
            with self.assertRaisesRegex(ValueError, '8 MiB boot limit.*8388609'):
                package.hot_code_step(None, None, oversized, {}, {}, [])
        with patch.object(package, 'hot_code_on', return_value=True), \
                patch.object(package.hot_code, 'run', return_value=(oversized, {})):
            with self.assertRaisesRegex(ValueError, '8 MiB boot limit.*8388609'):
                package.hot_code_step(ROOT, None, image, {}, {}, [], plan=Path(__file__))

    def test_map_digest_pinned_in_python_and_js(self):
        raw = (ROOT / full_memory.PROFILE).read_bytes()
        digest = sha(raw)
        self.assertEqual(full_memory.MAP_SHA256, digest)
        core = (ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        match = re.search(r"^export const FULL_MEMORY_MAP_SHA256 = '([0-9a-f]{64})';$", core, re.MULTILINE)
        self.assertIsNotNone(match)
        self.assertEqual(match.group(1), digest)

    def test_offset_codec_parity(self):
        sample = [0, 2, 10, 128, 130, 0x10004, 0x8d500000, 0x8fed8da8]
        encoded = full_memory.encode_offsets(sample)
        self.assertEqual(full_memory.decode_offsets(encoded), sample)
        out = run_node(f"import {{decodeFullMemoryOffsets}} from './builder/core.mjs';\n"
                       f"console.log(JSON.stringify(decodeFullMemoryOffsets({json.dumps(encoded)})));")
        self.assertEqual(json.loads(out), sample)

    def test_full_profile_matches_between_python_and_js(self):
        reviewed = pipeline.config()
        full_map = full_memory.load_map()
        py_profile = memory.memory_profile(reviewed, memory.FULL)
        self.assertEqual(memory.memory_of(py_profile, reviewed), memory.FULL)
        self.assertEqual(memory.memory_of(reviewed, reviewed), memory.STANDARD)
        self.assertEqual(memory.memory_of(memory.memory_profile(reviewed, memory.EXPANDED), reviewed), memory.EXPANDED)
        pipeline.check_patch_boundaries(py_profile, len(py_profile['patches']))

        js_out = run_node(
            "import fs from 'node:fs';\n"
            "import {fullProfile} from './builder/core.mjs';\n"
            "const reviewed = JSON.parse(fs.readFileSync('profiles/opxy-1.2.1.json', 'utf8'));\n"
            "const fullMap = JSON.parse(fs.readFileSync('profiles/opxy-1.2.1-full-memory.json', 'utf8'));\n"
            "console.log(JSON.stringify(fullProfile(reviewed, fullMap)));\n"
        )
        js_profile = json.loads(js_out)
        self.assertEqual(py_profile, js_profile)

    def test_linker_text_and_table_symbols(self):
        reviewed = pipeline.config()
        script = (ROOT / 'linker/opxy-1.2.1.ld').read_text(encoding='utf-8')
        full = memory.memory_profile(reviewed, memory.FULL)
        text = memory.linker_text(script, reviewed, full)
        eff, eng, scr = full_memory.table_addresses(full)
        self.assertIn(f'ORIGIN = 0x{full["module_base"]:x}', text)
        self.assertIn(f'__stock_effect_records = 0x{eff:x};', text)
        self.assertIn(f'__stock_engine_records = 0x{eng:x};', text)
        self.assertIn(f'__stock_screen_slots = 0x{scr:x};', text)
        self.assertIn(f'<= 0x{full["full_memory"]["table_end"]:x},', text)
        # Standard linker script stays untouched for expanded memory's table addresses.
        exp = memory.memory_profile(reviewed, memory.EXPANDED)
        exp_text = memory.linker_text(script, reviewed, exp)
        self.assertIn(f'__stock_engine_records = 0x{stock_tables.ENGINE_RECORDS:x};', exp_text)

        js_syms = json.loads(run_node(
            "import {stockTableSymbols} from './builder/core.mjs';\n"
            f"console.log(JSON.stringify(stockTableSymbols({json.dumps({'module_base': full['module_base'], 'reserved_bytes': full['reserved_bytes'], 'full_memory': full['full_memory']})})));"
        ))
        self.assertEqual(js_syms, {
            '__stock_effect_records': eff,
            '__stock_engine_records': eng,
            '__stock_screen_slots': scr,
        })
        # Dynamic pool starts immediately after the linked module (64 KiB aligned), leaving ~220 MiB minus module.
        small_base, small_size = full_memory.pool_layout(full, 512 * 1024)
        big_base, big_size = full_memory.pool_layout(full, 24 * 1024 * 1024)
        self.assertEqual(small_base, full['module_base'] + 512 * 1024)
        self.assertGreater(small_size, 219 * 1024 * 1024)
        self.assertEqual(big_base, full['module_base'] + 24 * 1024 * 1024)
        self.assertEqual(small_size - big_size, big_base - small_base)
        js_pool = json.loads(run_node(
            "import {fullPoolLayout} from './builder/core.mjs';\n"
            f"const p = {json.dumps({'module_base': full['module_base'], 'full_memory': full['full_memory']})};\n"
            "console.log(JSON.stringify([fullPoolLayout(p, 512 * 1024), fullPoolLayout(p, 24 * 1024 * 1024)]));"
        ))
        self.assertEqual(js_pool, [
            {'poolBase': small_base, 'poolSize': small_size},
            {'poolBase': big_base, 'poolSize': big_size},
        ])

    def test_hot_code_plan_moves_the_same_in_python_and_js(self):
        # Made-up images whose bytes follow their address: each region is checked where stock holds it and
        # re-hashed where the layout moved it.
        from types import SimpleNamespace
        from tooling import hot_code
        full = memory.memory_profile(pipeline.config(), memory.FULL)
        plan = json.loads((ROOT / 'profiles/opxy-1.2.1-hot-code.json').read_text(encoding='utf-8'))
        image = lambda salt: SimpleNamespace(read=lambda a, n: bytes((a + i + salt) & 0xff for i in range(n)))
        for region in plan['regions']:
            entry = int(region['entry'], 16)
            region['stock_sha256'] = sha(image(0).read(entry, int(region['end'], 16) - entry))
        moved = hot_code.translate_plan(plan, full, image(0), image(1))
        self.assertNotEqual([r['entry'] for r in moved['regions']], [r['entry'] for r in plan['regions']])
        out = json.loads(run_node(
            "import {translatePlan, sha256Sync as sha} from './builder/hot_code.mjs';\n"
            "import {fullMemoryPlace} from './builder/core.mjs';\n"
            f"const plan = {json.dumps(plan)}, place = fullMemoryPlace({json.dumps({'full_memory': full['full_memory']})});\n"
            "const image = salt => ({read: (a, n) => Uint8Array.from({length: n}, (_, i) => (a + i + salt) & 0xff)});\n"
            "let refused = false;\n"
            "try { translatePlan(plan, place, {original: image(2), base: image(1), sha}); } catch { refused = true; }\n"
            "console.log(JSON.stringify([translatePlan(plan, place, {original: image(0), base: image(1), sha}),"
            " translatePlan(plan, place), refused]));"))
        self.assertEqual(out[0], moved)
        # Without images (unplace) only the addresses move.
        addresses = lambda p: [{k: v for k, v in r.items() if k != 'stock_sha256'} for r in p['regions']]
        self.assertEqual(addresses(out[1]), addresses(moved))
        self.assertTrue(out[2], 'a plan for other stock bytes was accepted')

    def test_standard_and_expanded_do_not_activate_full_memory_service(self):
        from tooling.firmware import active_services
        reviewed = pipeline.config()
        self.assertNotIn(full_memory.SERVICE, active_services(reviewed, ['synth']))
        expanded = memory.memory_profile(reviewed, memory.EXPANDED)
        self.assertNotIn(full_memory.SERVICE, active_services(expanded, ['synth']))
        full = memory.memory_profile(reviewed, memory.FULL)
        self.assertIn(full_memory.SERVICE, active_services(full, ['synth']))

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Private stock input not supplied')
    def test_base_image_parity_when_stock_available(self):
        stock_path = Path(os.environ['OPXY_TEST_STOCK_OS'])
        stock = stock_path.read_bytes()
        py_base = full_memory.apply_base(stock)
        full_map = full_memory.load_map()
        self.assertEqual(sha(py_base), full_map['base_sha256'])
        self.assertEqual(len(py_base), full_map['base_bytes'])
        js_sha = run_node(
            "import fs from 'node:fs';\n"
            "import {applyFullMemoryBase, revertFullMemoryBase, sha256} from './builder/core.mjs';\n"
            f"const stock = new Uint8Array(fs.readFileSync({json.dumps(str(stock_path))}));\n"
            "const fullMap = JSON.parse(fs.readFileSync('profiles/opxy-1.2.1-full-memory.json', 'utf8'));\n"
            "const out = await applyFullMemoryBase(stock, fullMap);\n"
            "const back = await revertFullMemoryBase(out, fullMap);\n"
            "console.log(JSON.stringify({sha: await sha256(out), len: out.length, stock: await sha256(back)}));\n"
        )
        self.assertEqual(json.loads(js_sha), {'sha': full_map['base_sha256'], 'len': full_map['base_bytes'],
                                             'stock': full_map['stock_sha256']})


if __name__ == '__main__':
    unittest.main()
