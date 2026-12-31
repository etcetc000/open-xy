"""Opt-in access, input replay and checked changes for one built-in Player editor."""
import json
import os
from pathlib import Path
from types import SimpleNamespace
import subprocess
import tempfile
import unittest
from dataclasses import replace

from tooling import extensions, native
from tooling.language import PORTABLE_STD
from tooling.loadable.eligible import disqualified_extension
from tooling.pipeline import ROOT

CASES = ROOT / 'tests/player_editor'


class PlayerEditor(unittest.TestCase):
    def test_editor_boundary(self):
        compiler = os.environ.get('OPXY_TEST_HOST_CXX') or os.environ.get('CXX') or 'c++'
        with tempfile.TemporaryDirectory() as folder:
            for case in sorted(CASES.glob('*.cpp')):
                with self.subTest(case=case.name):
                    binary = Path(folder) / (case.stem + ('.exe' if os.name == 'nt' else ''))
                    subprocess.run([compiler, PORTABLE_STD, '-Wall', '-Wextra', '-Werror',
                                    '-I', ROOT / 'sdk/include', '-I', ROOT / 'sdk/platform/common/extension',
                                    case, '-o', binary], check=True)
                    subprocess.run([binary], check=True, timeout=60)

    def test_deselect_editor_in_a_shared_kit(self):
        ordinary = native.service_fallbacks({'extensions'})['extensions']
        self.assertNotIn('sdk_player_editor_frame', ordinary)
        fallback = native.service_fallbacks({'extensions'}, editor=True)
        self.assertEqual(fallback['extensions'], dict(ordinary, sdk_player_editor_frame='kit_absent',
                                                      sdk_player_editor_plan='kit_absent'))
        with tempfile.TemporaryDirectory() as folder:
            plain = extensions.generate_collection(Path(folder), [], input_features=False,
                                                   editor_variant=True).read_text()
            self.assertIn('registration() { return nullptr; }', plain)
            self.assertNotIn('sdk_extension_gesture_entry', plain)

    def test_one_built_in_owner_and_explicit_opt_in(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            data = dict(id='gesture', sdk='^2.0', name='Gesture', description='Use Player',
                        claims=['player_menu'], actions=[])
            def read(**options):
                (root / 'extension.json').write_text(json.dumps(dict(data, **options)), encoding='utf-8')
                return extensions.extension_at(root)

            (root / 'extension.cpp').write_text('#include <opxy/extension/PlayerEditor.hpp>\n', encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'playerEditor'):
                read()
            with self.assertRaisesRegex(ValueError, 'player_menu'):
                read(claims=[], experimental=['playerEditor'])
            owner = read(experimental=['playerEditor'])
            self.assertIn('built-in', disqualified_extension(owner))
            with self.assertRaisesRegex(ValueError, 'multiple owners'):
                extensions.check_collection([owner, replace(owner, id='second')])
            machine = SimpleNamespace(kind='player', prefix='test', definition={'resources': {}})
            policy = '\n'.join(extensions.player_editor_source(owner, [machine]))
            self.assertIn('row->type_id == test_player_id', policy)
            self.assertNotIn('test_player()', policy)
            for full in (False, True):
                source = extensions.generate_collection(root, [owner], input_features=full).read_text()
                self.assertIn('sdk_extension_gesture_entry()', source)
                self.assertIn('return reinterpret_cast<const Registration*>(row);', source)
                without = extensions.generate_collection(root, [], input_features=full).read_text()
                self.assertNotIn('PlayerEditing.hpp', without)
            (root / 'extension.cpp').unlink()
            with self.assertRaisesRegex(ValueError, 'playerEditor'):
                read(experimental=['playerEditor'])
