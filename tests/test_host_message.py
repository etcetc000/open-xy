"""The host_message glue of the 1.2.1 adapter: the event, its reply and the screen, with stock doubles
and no device."""
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from tooling import browser_kit, native
from tooling.machine_test import check_extension
from test_extension_runtime import PLATFORM, ROOT, build_and_run, map_stock
from test_sample_services import HOST_CXX


class DeviceTestBuild(unittest.TestCase):
    def test_a_shared_collection_or_extension_argument_cannot_enable_usb_control(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'shared.json'
            path.write_text(json.dumps(dict(schema=1, machines=[], extensions=[dict(path=str(native.DEVICE_TESTS))])),
                            encoding='utf-8')
            for collection, extra in ((path, []), (None, [native.DEVICE_TESTS])):
                args = SimpleNamespace(collection=collection, machine=[], extension=extra, device_tests=False)
                with self.assertRaisesRegex(ValueError, '--device-tests'):
                    native.selected_collection(args)

    def test_device_tests_are_explicit_and_native_only(self):
        for enabled in (False, True):
            args = SimpleNamespace(collection=None, machine=[], extension=[ROOT / 'tests/fixtures/extension_probe'],
                                   device_tests=enabled)
            profile, machines, _ = native.configuration(native.selected_collection(args))
            services = native.selected_services(profile, machines)
            self.assertIn('extensions', services)
            self.assertEqual('host_message' in services, enabled)
            steps = {step for _, _, step in native.plan(machines, profile)}
            self.assertEqual('host_message' in steps, enabled)
            self.assertEqual('extension:opxy_dev' in steps, enabled)
            defines = native.sdk_unit_defines(profile, machines)
            self.assertEqual(native.HOST_MESSAGES_DEFINE in defines, enabled)
            source = native.sdk_unit_source(machines, defines, (), services, 'test')
            with tempfile.TemporaryDirectory() as d:
                for step in ('extension:probe', 'extension_runtime', 'extension_collection'):
                    self.assertEqual(native.HOST_MESSAGES_DEFINE in source(Path(d), step)[3], enabled)
            if enabled:
                with self.assertRaisesRegex(ValueError, 'local firmware builds only'):
                    browser_kit.refuse_adapter_capabilities(machines.extensions)
            else:
                browser_kit.refuse_adapter_capabilities(machines.extensions)


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class HostMessage(unittest.TestCase):
    def test_device_protocol(self):
        with tempfile.TemporaryDirectory() as d:
            check_extension(native.DEVICE_TESTS, HOST_CXX, Path(d) / 'protocol')

    def test_types_reply_and_screen(self):
        with tempfile.TemporaryDirectory(prefix='host-message-test-') as name:
            folder = Path(name)
            map_stock(folder)
            (folder / 'host_message.cpp').write_text((PLATFORM / 'host_message.cpp').read_text().replace(
                '#include "../extension_runtime.hpp"', '#include <extension_runtime.hpp>'))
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
