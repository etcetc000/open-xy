"""Compile freestanding module tests for each target, then run one host binary per module."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tooling.language import PORTABLE_STD
from tooling.native import CXX_FLAGS, compiler_paths
from tooling.pipeline import NO_WINDOW, ROOT
from tooling.preview import FLAGS as PREVIEW_FLAGS
from tooling.runtime import TABLES

CPP = ROOT / 'tests/cpp'
MODULES = sorted(path for path in CPP.glob('*.cpp') if path.name != 'require.cpp')
INCLUDE = ['-I', ROOT / 'sdk/include']
HOST = [os.environ.get('OPXY_TEST_HOST_CXX') or os.environ.get('CXX') or 'c++', PORTABLE_STD,
        '-fno-exceptions', '-fno-rtti', '-Wall', '-Wextra', '-Werror', '-DNDEBUG', *INCLUDE]
PREVIEW = os.environ.get('OPXY_TEST_PREVIEW_CXX') or os.environ.get('OPXY_WASM_CXX') or 'clang++'
COMPILER = Path(os.environ.get('OPXY_TEST_COMPILER') or ROOT / 'local/toolchain')


def run(*args, source=None):
    return subprocess.run([str(arg) for arg in args], text=True, input=source, capture_output=True,
                          timeout=180, creationflags=NO_WINDOW)


class CppModules(unittest.TestCase):
    def check_command(self, *args):
        result = run(*args)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_host(self):
        self.assertIn(CPP / 'core.cpp', MODULES)
        with tempfile.TemporaryDirectory() as folder:
            for module in MODULES:
                with self.subTest(module=module.name):
                    binary = Path(folder) / (module.stem + ('.exe' if os.name == 'nt' else ''))
                    self.check_command(*HOST, module, CPP / 'require.cpp', '-o', binary)
                    self.check_command(binary)

    def check_target(self, compiler, flags):
        # Each public header gets a translation unit of its own, before any other includes.
        # Host-only doubles and implementation details are covered by test_public_headers.
        include = ROOT / 'sdk/include'
        with tempfile.TemporaryDirectory() as folder:
            units = list(MODULES)
            for header in sorted((include / 'opxy').rglob('*.hpp')):
                relative = header.relative_to(include)
                if relative.parts[1] in ('detail', 'testing') or header.name == 'segments.hpp':
                    continue
                unit = Path(folder) / f'header{len(units)}.cpp'
                unit.write_text(f'#include <{relative.as_posix()}>\n', encoding='utf-8')
                units.append(unit)
            # Keep compiler command lines within the Windows length limit.
            for i in range(0, len(units), 48):
                self.check_command(compiler, *flags, *INCLUDE, '-I', ROOT / 'sdk/platform/blackfin/freestanding',
                                   '-fsyntax-only', *units[i:i + 48])

    @unittest.skipUnless(shutil.which(PREVIEW), 'WebAssembly compiler required')
    def test_preview(self):
        self.check_target(PREVIEW, [*PREVIEW_FLAGS, TABLES])

    @unittest.skipUnless((COMPILER / 'bin').is_dir(), 'Blackfin compiler required')
    def test_device(self):
        self.check_target(compiler_paths(COMPILER)['cxx'], CXX_FLAGS)

    def test_invalid_uses_are_rejected(self):
        for code, reason in [
            ('struct X { ~X() {} }; Optional<X> bad;', 'trivially copyable'),
            ('enum E { Bad }; Result<int, E> bad = Result<int, E>::failure(Bad);', 'enum class'),
            # GCC and Clang use different warning groups for discarding a nodiscard result.
            ('enum class E { Bad }; void f() { Result<void, E>::success(); }', 'nodiscard'),
            ('constexpr auto bad = Optional<int>{}.value();', 'constant expression'),
            ('enum class E { Bad }; constexpr auto bad = Result<int,E>::success(1).error();',
             'constant expression'),
            ('constexpr int bad = Span<int>{}[0];', 'constant expression'),
        ]:
            with self.subTest(code=code):
                source = ('#include <opxy/core/Result.hpp>\n#include <opxy/core/Span.hpp>\n'
                          'using namespace opxy::core;\n' + code + '\n')
                result = run(*HOST, '-fsyntax-only', '-x', 'c++', '-', source=source)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(reason, result.stderr)
