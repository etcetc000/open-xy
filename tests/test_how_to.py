"""Optional module instructions, shared by linked and packaged modules."""
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest

from tooling.extensions import extension_at, metadata
from tooling.how_to import read_how_to
from tooling.loadable import container, interface, packing, verifier
from tooling.native.loaded import package_record
from test_loadable import synthetic_file


class HowTo(unittest.TestCase):
    def test_file(self):
        with TemporaryDirectory() as folder:
            root = Path(folder)
            self.assertEqual(read_how_to(root), '')
            path = root / 'HOWTO.txt'
            for data in (b'', b' ', b'a' * 241, b' ' * 512 + b'x', b'bad\x00', b'bad\xff'):
                path.write_bytes(data)
                with self.assertRaises(ValueError):
                    read_how_to(root)
            path.write_bytes(b' Hold MIX.\r\n Tap REC. ')
            self.assertEqual(read_how_to(root), 'Hold MIX. Tap REC.')
            path.write_bytes(b'a' * 240)
            self.assertEqual(len(read_how_to(root)), 240)

    def test_settings_guide(self):
        with TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'extension.json').write_text(
                '{"id":"guide","name":"Guide","description":"Longer samples.",'
                '"claims":[],"actions":[],"capabilities":["long_samples"],"sdk":"^2.0"}')
            (root / 'HOWTO.txt').write_text('Load a long sample.')
            extension = extension_at(root)
            self.assertFalse(extension.linked)
            self.assertEqual(metadata([extension], {'guide': 'personal'})[0]['how_to'], 'Load a long sample.')
            (root / 'extra.txt').write_text('not a guide')
            with self.assertRaisesRegex(ValueError, 'capabilities only'):
                extension_at(root)

    def test_package(self):
        m = SimpleNamespace(id='sift', title=None, how_to='')
        self.assertNotIn('how_to', packing.package_metadata(m))
        m.how_to = 'Play a low note.'
        data = synthetic_file(how_to=packing.package_metadata(m)['how_to'])
        parsed = container.unpack(data)
        plain = container.unpack(synthetic_file())
        def imports(file):
            return interface.stated(file['manifest'], file['sections'])['imports']
        self.assertEqual(imports(parsed), imports(plain))
        row = package_record(m, data, verifier.verify_package(data, m.id), None)
        self.assertEqual(row['how_to'], m.how_to)
