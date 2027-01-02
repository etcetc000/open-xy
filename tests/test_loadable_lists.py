"""The menus' lists of machines, which are built once (docs/abi-1.2.1.md "Stock browser")."""
import json
import unittest

from tooling.loadable import xymod


class Lists(unittest.TestCase):
    def test_only_a_build_with_the_loader_has_the_edits(self):
        edits = {p['address']: p for p in json.loads((xymod.ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))['patches']}
        # The list that is built once, and no log line for a name stock doesn't know: hundreds in one go halt the OS.
        for address, after in (('0x8d4e7fa2', '3220'), ('0x8d506d62', '0000'), ('0x8d506e42', '0000')):
            self.assertEqual((edits[address]['service'], edits[address]['after']), ('loadable', after))


if __name__ == '__main__':
    unittest.main()
