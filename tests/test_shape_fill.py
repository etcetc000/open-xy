"""Stock's shapes, faster, in a build with the machine loader: display/ShapeFill.cpp and its hooks."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

from test_sample_services import HOST_CXX
from tooling import platform_files
from tooling.language import PORTABLE_STD
from tooling.pipeline import ROOT, config


class ShapeFill(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'host C++ compiler unavailable')
    def test_every_pixel_is_stocks(self):
        with tempfile.TemporaryDirectory() as directory:
            program = Path(directory) / ('shape_fill' + ('.exe' if os.name == 'nt' else ''))
            includes = [f'-I{path}' for path in (ROOT / 'sdk/include', *sorted(
                {(platform_files.PLATFORM / name).parent for name in platform_files.PATHS.values()}))]
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Wextra', '-Werror', *includes,
                            str(ROOT / 'tests/fixtures/shape_fill.cpp'), '-o', str(program)],
                           check=True, capture_output=True, text=True, timeout=120)
            self.assertEqual(subprocess.run([str(program)], check=True, capture_output=True, text=True,
                                            timeout=120).stdout.split(), ['same'])

    def test_every_way_into_an_outline_is_hooked(self):
        # Kept corners are no cells: an entry left to stock would read or add to cells that are not there.
        hooks = {p['address']: (p['symbol'], p['service'], p['call']) for p in config()['patches']
                 if p.get('symbol', '').startswith('sdk_shape_')}
        self.assertEqual(hooks, {address: ('sdk_shape_' + name, 'loadable', False) for address, name in (
            ('0x8d5ecdfc', 'reset'), ('0x8d5ed8a4', 'line'), ('0x8d5ed96c', 'move'), ('0x8d5eda84', 'sort'),
            ('0x8d5edb28', 'sorted'), ('0x8d5ede3c', 'fill'))})

    def test_stubs_repeat_what_the_hooks_replaced(self):
        # Each hook at a function that goes on in stock replaces its LINK; the stub does it and goes on after it.
        source = (ROOT / platform_files.BASE / 'display/shape_fill_hooks.s').read_text(encoding='utf-8')
        stubs = re.findall(r'^(stock_shape_\w+):\n    LINK (\d+);\n    P1\.H = (\w+); P1\.L = (\w+);\n    JUMP \(P1\);', source, re.M)
        patches = {p['symbol']: p for p in config()['patches'] if p.get('symbol', '').startswith('sdk_shape_')}
        self.assertEqual({s[0][12:] for s in stubs}, {'line', 'move', 'sorted', 'fill'})
        for name, link, high, low in stubs:
            patch = patches['sdk_' + name[6:]]
            self.assertEqual(high, low)
            self.assertEqual(int(high[6:], 16), int(patch['address'], 16) + patch['length'])
            self.assertEqual(bytes.fromhex(patch['before']), b'\x00\xe8' + (int(link) // 4).to_bytes(2, 'little'))


if __name__ == '__main__':
    unittest.main()
