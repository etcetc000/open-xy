"""SDK boundaries. Attribute includes to their actual parent in the compiler's -H tree."""
from functools import lru_cache
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

from . import platform_files
from .formats import require
from .pipeline import ROOT, NO_WINDOW

PUBLIC = ROOT / 'sdk/include/opxy'
FREESTANDING = ROOT / 'sdk/platform/blackfin/freestanding'
INTERNAL_NAMES = re.compile(r'\bopxy\s*::\s*(?:platform|detail)\s*::')
EXTENSIONS = frozenset(('extension', 'double_tap', 'live_input', 'usb_host', 'drumline_page',
                        'master_processor', 'master_filter', 'sample_studio'))
TRACE = re.compile(r'^(\.+) (.+)$')
DISPLAY = ('opxy_display_tempo', 'opxy_display_send_levels', 'opxy_sample_overview', 'opxy_synth_shift', 'sdk_control_copies', 'sdk_control_display',
           'sdk_control_project_name', 'sdk_control_project_copied')


def violation(message, strict):
    require(not strict, message)
    print('warning: ' + message, file=sys.stderr)


def warn_qualified(source, name, strict=False):
    code = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', '', source, flags=re.S)
    if strict and re.search(r'^\s*#\s*include\s*[<"]opxy/(?:detail/|v1/|extension/|(?:[^>"]*/)?(?:segments|master_filter)\.hpp)', source, re.M):
        violation(f'{name} includes a private or v1-only SDK header', strict)
    if INTERNAL_NAMES.search(code):
        violation(f'{name} names an SDK implementation namespace', strict)


def public_header(path):
    if not path.is_relative_to(PUBLIC):
        return False
    parts = path.relative_to(PUBLIC).parts
    return (parts[0] not in ('extension', 'detail', 'testing') and
            not ((len(parts) == 1 or parts[0] == 'v1') and path.stem in EXTENSIONS))


def check_edges(trace, source, root, generated=(), compiler_headers=None, *, strict=False):
    """Generated adapters may include platform headers, even before including a machine .cpp."""
    root = Path(root).resolve()
    source = Path(source).resolve()
    stack = [source]
    generated = set(generated)
    for line in trace.splitlines():
        match = TRACE.match(line)
        if not match:
            continue
        depth = len(match[1])
        del stack[depth:]
        if not stack:
            continue
        path = (source.parent / match[2]).resolve()
        parent = stack[-1]
        stack.append(path)
        from . import local_platform
        if parent.is_relative_to(root) and local_platform.private_source(path):
            require(any(path.is_relative_to(folder) for folder in local_platform.headers(root)),
                    f'{parent} cannot include private prototype code')
        if not parent.is_relative_to(root) or path.is_relative_to(root):
            continue
        if compiler_headers and path.is_relative_to(compiler_headers):
            continue
        public = public_header(path)
        if strict and (path.is_relative_to(PUBLIC / 'v1') or path.name in ('segments.hpp', 'master_filter.hpp')):
            public = False
        if public or path.is_relative_to(FREESTANDING) or path in generated:
            continue
        violation(f'{parent} includes {path} outside the public machine SDK', strict)


@lru_cache(maxsize=1)
def allowed_symbols():
    # C entry points declared behind the public API. An arbitrary platform definition
    # in the firmware is never sufficient to grant access.
    symbols = set()
    for path in (PUBLIC / 'detail').rglob('*.hpp'):
        text = path.read_text(encoding='utf-8')
        symbols.update(re.findall(r'^\s*extern "C" [^;\n]*?\b((?:opxy|sdk)_\w+)\s*\(', text, re.M))
    return frozenset(symbols)


def check_symbols(machine, symbols):
    for symbol in symbols:
        if symbol.startswith(machine + '_native_'):
            continue
        if (symbol.startswith(('sdk_', 'opxy_')) or INTERNAL_NAMES.search(symbol) or
                re.search(r'@(?:platform|detail)@opxy@@', symbol)):
            require(symbol in allowed_symbols(), f'{machine}: private SDK symbol {symbol}')


def host_imports(machine, objects):
    """Read demangled undefined references before linking the host tests with any SDK providers."""
    nm = shutil.which('llvm-nm') or shutil.which('nm')
    require(nm, 'Machine host tests require llvm-nm or nm on PATH')
    symbols = set()
    for obj in objects:
        result = subprocess.run([nm, '-u', '-C', str(obj)], capture_output=True, text=True,
                                timeout=60, creationflags=NO_WINDOW)
        require(not result.returncode, f'Cannot list undefined symbols for {obj}: {result.stderr}')
        for line in result.stdout.splitlines():
            match = re.search(r'(?:^|\s)[Uwv] (.+)$', line)
            # On Mach-O, both Apple nm and llvm-nm can print just the undefined name.
            if match:
                symbol = match[1]
            elif sys.platform == 'darwin' and line.strip():
                symbol = line.strip()
            else:
                continue
            if sys.platform == 'darwin':
                symbol = symbol.removeprefix('_')
            symbols.add(symbol)
    check_symbols(machine, symbols)
    return symbols


def host_tables(imports):
    """LLVM includes the type when demangling a Microsoft C++ data symbol."""
    tables = ('draw::sine_q10', 'math::sine_q31', 'math::exp_q30', 'text::note_names', 'music::octave_q16')
    result = []
    for table in tables:
        namespace, symbol = table.split('::')
        name = 'opxy::' + table
        suffix = re.compile(r'(?:^| )' + re.escape(name) + r'(?:\)(?:\[\d+\])+)?$')
        if any(suffix.search(s) or s.startswith(f'?{symbol}@{namespace}@opxy@@') for s in imports):
            result.append(str(ROOT / f'sdk/src/{platform_files.cpp_stem(symbol)}.cpp'))
    return result


def host_providers(imports):
    """Keep a test's own definitions. Only supply the missing display hooks."""
    if not imports.intersection(DISPLAY):
        return []
    return [*('-DOPXY_PROVIDES_' + name for name in DISPLAY if name not in imports),
            str(ROOT / 'sdk/host/display_doubles.cpp')]


def internal_includes(source, platform):
    """Resolve only SDK-owned includes in a freshly generated file. Never rewrite machine files."""
    text = source.read_text(encoding='utf-8')

    def replace(match):
        header = platform / platform_files.relative(match[1])
        if not header.is_file():
            return match[0]
        try:
            # The compiler runs in the physical directory. A logical temp path
            # such as macOS /var can change how many parents ".." must climb.
            path = Path(os.path.relpath(header.resolve(), source.parent.resolve()))
        except ValueError:  # Windows builds can target another volume.
            path = header
        return '#include "' + path.as_posix() + '"'

    updated = re.sub(r'^#include "([\w.-]+\.hpp)"', replace, text, flags=re.M)
    if updated != text:
        source.write_text(updated, encoding='utf-8', newline='\n')
    return source
