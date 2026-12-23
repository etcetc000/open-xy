"""Version selection, opt-in features and compiler boundaries across SDK majors."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest

from machine_fixtures import FOLDER
from tooling import boundary, extensions, native
from tooling.machines import machine_at, sdk_version
from tooling.machines.features import machine_features


class Contracts(unittest.TestCase):
    def copy(self, source):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        return shutil.copytree(source, Path(scratch.name).resolve() / 'copy')

    def declare(self, folder, file='machine.json', **changes):
        path = folder / file
        data = json.loads(path.read_text(encoding='utf-8'))
        path.write_text(json.dumps({**data, **changes}), encoding='utf-8')

    def test_range_selects_only_the_supported_major(self):
        self.assertEqual(sdk_version('1.47'), (1, 47))
        for text in ('^2.0', '^2.0.0', '>=2.0 <3', '>=2.0.0 <3'):
            self.assertEqual(sdk_version(text), (2, 0))
        for text in ('^2.1', '2.0', '^2.0.1', '^2.00', '>=2.0 <4', '^1.47', '1.48', [], None):
            with self.subTest(text=text), self.assertRaises(ValueError):
                sdk_version(text)

    def test_opt_in_does_not_change_v1_or_depend_on_definition_schema(self):
        root = self.copy(FOLDER / 'probefloat')
        original = machine_at(root)
        self.assertFalse(native.includes(original).strict)
        self.assertNotIn('-DOPXY_SDK_V2=1', native.own_unit_defines(original))
        self.declare(root, experimental=['romFloat'])
        with self.assertRaisesRegex(ValueError, 'SDK 2'):
            machine_at(root)
        for invalid in ([], ['romFloat', 'romFloat'], 'romFloat', [{}], ['new'], ['usbHost'], ['hostMessage']):
            self.declare(root, sdk='^2.0', experimental=invalid)
            with self.subTest(invalid=invalid), self.assertRaisesRegex(ValueError, 'experimental'):
                machine_at(root)
        self.declare(root, experimental=['romFloat'])
        m = machine_at(root)
        self.assertEqual(m.definition, original.definition)
        self.assertTrue(native.includes(m).strict)
        self.assertIn('-DOPXY_SDK_V2=1', native.own_unit_defines(m))
        self.assertEqual(m.experimental, ('romFloat',))

    def test_resources_and_callbacks(self):
        for key in ('step', 'globalState', 'ampEnvelope', 'hidePages'):
            definition = {'resources': {key: 1} if key in ('globalState', 'ampEnvelope') else {}}
            if key == 'hidePages':
                definition[key] = [1]
            with self.assertRaisesRegex(ValueError, key):
                machine_features({}, (2, 0), definition, key == 'step')
            self.assertEqual(machine_features({'experimental': [key]}, (2, 0), definition, key == 'step'), (key,))
        legacy = {'resources': {'parameterEdit': 1}}
        self.assertEqual(machine_features({}, (1, 47), legacy, False), ())
        with self.assertRaisesRegex(ValueError, 'modelEdit'):
            machine_features({}, (2, 0), legacy, False)

    def test_extension_requires_opt_in_only_on_v2(self):
        root = self.copy(FOLDER.parent / 'extension_probe')
        with (root / 'extension.cpp').open('a', encoding='utf-8') as f:
            f.write('\nusing Callback = opxy::usb::OnUsbHostReady;\n')
        extensions.extension_at(root)
        self.declare(root, 'extension.json', sdk='^2.0')
        with self.assertRaisesRegex(ValueError, 'usbHost'):
            extensions.extension_at(root)
        self.declare(root, 'extension.json', experimental=['usbHost'])
        extensions.extension_at(root)

    def test_host_message_needs_v2_and_its_opt_in(self):
        root = self.copy(FOLDER.parent / 'extension_probe')
        with (root / 'extension.cpp').open('a', encoding='utf-8') as f:
            f.write('\nusing Callback = opxy::extensions::OnHostMessage;\n')
        with self.assertRaisesRegex(ValueError, 'SDK 2.x range and "hostMessage"'):
            extensions.extension_at(root)
        self.declare(root, 'extension.json', sdk='^2.0')
        with self.assertRaisesRegex(ValueError, 'hostMessage'):
            extensions.extension_at(root)
        self.declare(root, 'extension.json', experimental=['hostMessage'])
        extensions.extension_at(root)

    def test_v2_rejects_private_dependencies_in_the_machine_only(self):
        root = self.copy(FOLDER / 'probefloat')
        self.declare(root, sdk='^2.0', experimental=['romFloat'])
        machine = machine_at(root)
        with (root / 'display.cpp').open('a', encoding='utf-8') as f:
            f.write('\nvoid f() { opxy::detail::call(); }\n')
        with self.assertRaisesRegex(ValueError, 'implementation namespace'):
            native.check_sources([machine])
        source = root.parent / 'adapter.cpp'
        for header in ('v1/draw.hpp', 'segments.hpp', 'extension.hpp', 'detail/target/Q31.hpp'):
            path = boundary.PUBLIC / header
            boundary.check_edges(f'. {path}', source, root, strict=True)
            with self.assertRaisesRegex(ValueError, 'outside the public'):
                boundary.check_edges(f'. {root / "display.cpp"}\n.. {path}', source, root, strict=True)
