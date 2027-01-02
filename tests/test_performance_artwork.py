"""Shared panel packaging requires no firmware, controller or device."""
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
import xml.etree.ElementTree as ET

from tooling.native.artwork import performance_asset


class PerformanceArtwork(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def panel(self, name, shapes=0, shade='white', extra=''):
        root = self.root / name
        root.mkdir()
        bank = ET.Element('svg', xmlns='http://www.w3.org/2000/svg', viewBox='0 0 480 220')
        for i in range(48):
            ET.SubElement(bank, 'text', id=f'panel_text_{i}', fill=shade,
                          attrib={'font-family': 'sans', 'font-size': '12'})
        for i in reversed(range(shapes)):
            ET.SubElement(bank, 'rect', id=f'panel_node_{i}', fill='black')
        for i in range(8):
            ET.SubElement(bank, 'rect', id=f'panel_palette_{i}', fill='white')
        data = ET.tostring(bank).replace(b'</svg>', extra.encode() + b'</svg>')
        (root / 'performance.svg').write_bytes(data)
        return SimpleNamespace(root=root, performance=('performancePanel',))

    def test_orders_and_subsets(self):
        labels = self.panel('labels')
        shapes = self.panel('shapes', 89)
        same = self.panel('same', 89)
        self.assertIsNone(performance_asset([]))
        self.assertIsNone(performance_asset([SimpleNamespace(root=shapes.root, performance=())]))
        self.assertIsNone(performance_asset([SimpleNamespace(root=self.root, performance=labels.performance)]))
        self.assertEqual(len(ET.fromstring(performance_asset([labels]))), 56)
        result = performance_asset([shapes])
        self.assertEqual(result, performance_asset([labels, shapes, same]))
        self.assertEqual(result, performance_asset([shapes, labels]))
        expected = ([f'panel_palette_{i}' for i in range(8)] +
                    [f'panel_node_{i}' for i in reversed(range(89))] +
                    [f'panel_text_{i}' for i in range(48)])
        self.assertEqual([x.get('id') for x in ET.fromstring(result)], expected)

    def test_incomplete_or_incompatible(self):
        with self.assertRaisesRegex(ValueError, 'Incomplete shape'):
            performance_asset([self.panel('partial', 1)])
        with self.assertRaisesRegex(ValueError, 'Incompatible panel captions'):
            performance_asset([self.panel('labels'), self.panel('other', shade='black')])
        with self.assertRaisesRegex(ValueError, 'Duplicate'):
            performance_asset([self.panel('repeat', extra='<rect id="panel_text_0" fill="white"/>')])
        with self.assertRaisesRegex(ValueError, 'namespace'):
            performance_asset([self.panel('foreign', extra='<g xmlns="urn:other" />')])
        with self.assertRaisesRegex(ValueError, 'external reference'):
            performance_asset([self.panel('link', extra='<rect href="other" fill="white"/>')])
