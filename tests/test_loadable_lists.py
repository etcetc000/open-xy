"""The menus' lists of machines, which the loader has stock build once (docs/abi-1.2.1.md "Stock browser")."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling.language import PORTABLE_STD
from tooling.loadable import xymod
import loadable_source
from test_sample_services import HOST_CXX


class Lists(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_menus_lists_are_built_before_a_menu_opens(self):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'menus.inc').write_text(loadable_source.piece('menu lists'), encoding='utf-8')
            program = Path(folder) / ('menus.exe' if os.name == 'nt' else 'menus')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-Wall', '-Werror', '-I' + folder, '-I' + str(xymod.ROOT / 'sdk/include'),
                            str(xymod.ROOT / 'tests/fixtures/loadable_menus.cpp'), '-o', str(program)], check=True, timeout=120)
            out = subprocess.run([str(program)], capture_output=True, text=True, timeout=10).stdout
        # Nothing until the audio processor has the project's machines, then one a frame, each once.
        self.assertEqual(out.split(), ['0', '0', '0', '8d4e7f78', '8d4e0f80', '8d4e1054', '0', '0', '0'])

    def test_only_a_build_with_the_loader_has_the_edits(self):
        edits = {p['address']: p for p in json.loads((xymod.ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))['patches']}
        # The list that is built once, and no log line for a name stock doesn't know: hundreds in one go halt the OS.
        for address, after in (('0x8d4e7fa2', '3220'), ('0x8d506d62', '0000'), ('0x8d506e42', '0000')):
            self.assertEqual((edits[address]['service'], edits[address]['after']), ('loadable', after))


if __name__ == '__main__':
    unittest.main()
