"""The host_message glue of the 1.2.1 adapter: the event, its reply and the screen, with stock doubles
and no device."""
import tempfile
import unittest
from pathlib import Path
from test_extension_runtime import PLATFORM, ROOT, build_and_run, map_stock
from test_sample_services import HOST_CXX


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class HostMessage(unittest.TestCase):
    def test_types_reply_and_screen(self):
        with tempfile.TemporaryDirectory(prefix='host-message-test-') as name:
            folder = Path(name)
            map_stock(folder)
            (folder / 'HostMessage.cpp').write_text((PLATFORM / 'extension/HostMessage.cpp').read_text().replace(
                '#include "../runtime/Stock.hpp"', '#include "Stock.hpp"').replace(
                '#include "../../common/extension/ExtensionRuntime.hpp"', '#include <ExtensionRuntime.hpp>'))
            build_and_run(self, ROOT / 'tests/fixtures/host_message.cpp', folder)

    def test_hook_site_is_the_dispatcher_call_and_the_event_is_listed(self):
        from tooling.extensions import events
        from tooling.pipeline import config
        patch = next(p for p in config()['patches'] if p.get('symbol') == 'sdk_extensions_host_message')
        # CALL 0x8d5aeb58 in the USB MIDI command handler's update, which the hook repeats for stock types.
        self.assertEqual((patch['address'], patch['length'], patch['before'], patch['call'], patch['events']),
                         ('0x8d577530', 4, '01e314bb', True, ['host_message']))
        self.assertIn('host_message', events())


if __name__ == '__main__':
    unittest.main()
