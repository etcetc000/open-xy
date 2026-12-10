"""The SDK's overlay over every page: its startup, artwork and client list."""
from pathlib import Path
import re
import tempfile
import unittest
import xml.etree.ElementTree as ET

from tooling import native, overlay_clients
from tooling.pipeline import ROOT
from tooling.svg_safety import NUMBER

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'


class Overlay(unittest.TestCase):
    def test_every_build_links_it_and_installs_its_artwork(self):
        for unit in ('overlay', 'overlay_clients'):
            self.assertIn(unit, native.SDK_UNITS)
            self.assertNotIn(unit, native.UNIT_SERVICES)
        artwork = (ROOT / native.OVERLAY_ARTWORK).read_bytes()
        root = ET.fromstring(artwork)
        self.assertEqual((root.get('width'), root.get('height')), ('480', '220'))
        source = (PLATFORM / 'display/Overlay.cpp').read_text(encoding='utf-8')
        self.assertIn('const char kAsset[] = "openxy_overlay.svg";', source)

    def test_its_text_is_placed_by_transform(self):
        # The device ignores a text node's x and y, as on a machine's panel (check_bindings).
        root = ET.fromstring((ROOT / native.OVERLAY_ARTWORK).read_bytes())
        texts = [n for n in root.iter() if n.tag.rsplit('}', 1)[-1] == 'text']
        self.assertTrue(texts)
        for node in texts:
            with self.subTest(text=node.get('id')):
                self.assertFalse({'x', 'y'} & set(node.keys()))
                self.assertRegex(node.get('transform', ''), r'^matrix\(1 0 0 1 (%s) (%s)\)$' % (NUMBER, NUMBER))

    def test_it_takes_the_last_page_which_no_machine_is_given(self):
        source = (PLATFORM / 'runtime/registration_stock.cpp.in').read_text(encoding='utf-8')
        self.assertIn('opxy::u32 sdk_overlay_page() { return @PAGE_LIMIT@ - 1; }', source)
        self.assertIn('n === rules.pages - 1', (ROOT / 'builder/core.mjs').read_text(encoding='utf-8'))

    def test_clients_reach_it_through_the_list(self):
        source = (PLATFORM / 'display/Overlay.cpp').read_text(encoding='utf-8')
        self.assertNotRegex(source, r'sdk_cpu_|sdk_third_send|extension')  # it names no client
        self.assertIn('sdk_overlay_clients', source)


class Clients(unittest.TestCase):
    def test_the_build_generates_the_list(self):
        with tempfile.TemporaryDirectory() as directory:
            for services, client in ((set(), None), ({'third_send'}, 'sdk_third_send_marks')):
                unit = native.sdk_unit_source([], (), (), services, '0.0.0')(Path(directory), 'overlay_clients')
                self.assertEqual(unit[0], 'cxx')
                source = Path(unit[1]).read_text(encoding='utf-8')
                self.assertIn('sdk_overlay_clients[]', source)
                if client:
                    self.assertIn(client, source)
                else:
                    self.assertNotIn('sdk_third_send_marks', source)

    def test_none_linked_leaves_an_empty_list(self):
        source = overlay_clients.render({'overlay'}, (('meter', 'sdk_meter_overlay'),))
        self.assertIn('const Client* const sdk_overlay_clients[] = {nullptr};', source)
        self.assertNotIn('sdk_meter_overlay', source)

    def test_a_linked_unit_lists_its_client_in_order(self):
        clients = (('a', 'sdk_a_overlay'), ('b', 'sdk_b_overlay'))
        source = overlay_clients.render({'a', 'b'}, clients)
        self.assertIn('extern const Client sdk_a_overlay __asm__("sdk_a_overlay");', source)
        self.assertIn('{&sdk_a_overlay, &sdk_b_overlay, nullptr};', source)

    def test_a_client_must_be_an_identifier(self):
        with self.assertRaises(Exception):
            overlay_clients.render({'a'}, (('a', 'x); evil('),))

    def test_generate_writes_the_unit(self):
        with tempfile.TemporaryDirectory() as folder:
            path = overlay_clients.generate(folder, set())
            self.assertEqual(path.name, 'overlay_clients.cpp')
            self.assertRegex(path.read_text(encoding='utf-8'), re.escape('{nullptr};'))


if __name__ == '__main__':
    unittest.main()
