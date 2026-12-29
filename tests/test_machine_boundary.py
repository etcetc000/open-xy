"""Direct machine dependencies warn in the first migration phase. Private imports fail."""
import contextlib
import io
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from tooling import boundary, native
from tooling.pipeline import ROOT, NO_WINDOW
from machine_fixtures import fixture


class MachineBoundary(unittest.TestCase):
    def test_machine_search_roots_have_no_platform_or_checkout_root(self):
        m = fixture('probesynth')
        roots = native.includes(m)
        self.assertIn(m.source(), roots)
        self.assertNotIn('.', roots)
        self.assertNotIn('sdk/platform', roots)
        self.assertNotIn(native.TEMPLATES.rstrip('/'), roots)

    def test_generated_include_reaches_the_sdk_from_the_compiler_directory(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            platform = root / 'sdk'
            header = platform / 'runtime/Stock.hpp'
            header.parent.mkdir(parents=True)
            header.touch()
            folder = root / 'physical' / 'build'
            folder.mkdir(parents=True)
            if os.name == 'posix':
                alias = root / 'alias'
                alias.symlink_to(folder, target_is_directory=True)
                folder = alias
            source = folder / 'voice.cpp'
            source.write_text('#include "Stock.hpp"\n', encoding='utf-8')
            boundary.internal_includes(source, platform)
            include = Path(source.read_text(encoding='utf-8').split('"')[1])
            self.assertFalse(include.is_absolute())
            self.assertEqual((folder.resolve() / include).resolve(), header)

    def test_parent_is_the_actual_compiler_includer(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / 'machine'
            root.mkdir()
            generated = Path(tmp) / 'adapter.cpp'
            internal = ROOT / native.TEMPLATES / 'player/PlayerControls.hpp'
            # A player display depends on declarations in the preceding player source.
            (root / 'player.cpp').write_text('struct PlayerState { int note; };\n')
            (root / 'display.cpp').write_text('int draw(PlayerState s) { return s.note; }\n')
            generated.write_text('#include "player.cpp"\n#include "display.cpp"\n')
            def warnings():
                result = subprocess.run(['c++', '-std=c++17', '-H', '-fsyntax-only', '-I', str(root),
                                         '-I', str(ROOT / 'sdk/include'), str(generated)], capture_output=True,
                                        text=True, timeout=60, creationflags=NO_WINDOW)
                self.assertEqual(result.returncode, 0, result.stderr)
                buf = io.StringIO()
                with contextlib.redirect_stderr(buf):
                    boundary.check_edges(result.stderr, generated, root)
                return buf.getvalue()

            self.assertEqual(warnings(), '')
            (root / 'player.cpp').write_text('#include <opxy/q31.hpp>\nstruct PlayerState { int note; };\n')
            self.assertEqual(warnings(), '')
            # Include graph fixture, with the same implementation header reached from different parents.
            for h in (internal, boundary.PUBLIC / 'detail/target/Q31.hpp', boundary.PUBLIC / 'extension.hpp',
                      boundary.PUBLIC / 'v1/double_tap.hpp', boundary.PUBLIC / 'testing/Doubles.hpp'):
                self.assertTrue(h.is_file(), h)
                with contextlib.redirect_stderr(io.StringIO()) as buf:
                    boundary.check_edges(f'. {h}\n. {root / "display.cpp"}\n.. {h}', generated, root)
                self.assertEqual(buf.getvalue().count('warning:'), 1)
                self.assertIn('display.cpp', buf.getvalue())
            with contextlib.redirect_stderr(io.StringIO()) as buf:
                boundary.warn_qualified('// opxy::detail::ignored\nopxy::platform::player_enum_turn();', 'display.cpp')
            self.assertEqual(buf.getvalue().count('warning:'), 1)

    def test_symbol_policy(self):
        boundary.check_symbols('demo', {'opxy_synth_shift', 'sdk_control_display', 'demo_native_tick', 'memcpy'})
        for symbol in ('opxy_private', 'sdk_private', 'opxy::detail::secret()', 'opxy::platform::turn()'):
            with self.assertRaisesRegex(ValueError, 'private SDK symbol'):
                boundary.check_symbols('demo', [symbol])

    def test_table_selection_on_gnu_and_microsoft_hosts(self):
        name = 'opxy::draw::sine_q10'
        for symbol in (name, 'unsigned short const *const ' + name, '?sine_q10@draw@opxy@@3QBGB'):
            self.assertEqual(boundary.host_tables([symbol]), [str(ROOT / 'sdk/src/SineQ10.cpp')])
        self.assertEqual(boundary.host_tables(['other::' + name]), [])
        note = 'char const (*const opxy::text::note_names)[12][3]'
        self.assertEqual(boundary.host_tables([note]), [str(ROOT / 'sdk/src/NoteNames.cpp')])
        self.assertEqual(boundary.host_tables([note.replace('opxy', 'other::opxy')]), [])
        with self.assertRaisesRegex(ValueError, 'private SDK symbol'):
            boundary.check_symbols('demo', ['?turn@platform@opxy@@YAHXZ'])

    def test_macho_imports_with_and_without_symbol_types(self):
        output = '_sdk_control_display\n                 U _memcpy\nopxy::draw::sine_q10\n'
        result = subprocess.CompletedProcess([], 0, output, '')
        with patch.object(boundary.sys, 'platform', 'darwin'), patch.object(boundary.shutil, 'which', return_value='nm'), \
                patch.object(boundary.subprocess, 'run', return_value=result):
            self.assertEqual(boundary.host_imports('demo', ['test.o']),
                             {'sdk_control_display', 'memcpy', 'opxy::draw::sine_q10'})
            for symbol in ('_sdk_private', 'opxy::detail::member()'):
                result.stdout = symbol + '\n'
                with self.assertRaisesRegex(ValueError, 'private SDK symbol'):
                    boundary.host_imports('demo', ['test.o'])

    def test_real_undefined_import_and_legacy_override(self):
        with tempfile.TemporaryDirectory() as tmp:
            obj = Path(tmp) / 'test.o'
            def inspect(text):
                subprocess.run(['c++', '-std=c++17', '-x', 'c++', '-c', '-', '-o', str(obj)], input=text,
                               text=True, check=True, timeout=60, creationflags=NO_WINDOW)
                return boundary.host_imports('demo', [obj])
            with self.assertRaisesRegex(ValueError, 'sdk_private'):
                inspect('extern "C" int sdk_private(); int go() { return sdk_private(); }')
            imports = inspect('extern "C" int sdk_control_display(int); int go() { return sdk_control_display(2); }')
            flags = boundary.host_providers(imports)
            self.assertIn('-DOPXY_PROVIDES_opxy_synth_shift', flags)
            self.assertNotIn('-DOPXY_PROVIDES_sdk_control_display', flags)
            self.assertIn('-DOPXY_PROVIDES_sdk_control_project_name', flags)
