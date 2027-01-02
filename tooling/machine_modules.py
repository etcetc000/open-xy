"""Opt-in machine modules. Only self-contained copies with the same build inputs share a unit."""
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re

from .formats import elf_sections, require
from .pipeline import ROOT


@dataclass(frozen=True)
class Module:
    name: str
    directory: Path
    sources: tuple
    headers: tuple
    digest: str
    sdk_defines: tuple = ()

    @property
    def namespace(self):
        return self.name + '_' + self.digest[:8]

    @property
    def define(self):
        return '-DOPXY_MODULE_' + self.name + '=' + self.namespace

    @property
    def flags(self):
        return (self.define, *self.sdk_defines)

    def objects(self):
        for i, source in enumerate(self.sources):
            yield f'sdk/modules/{self.namespace}_{i}.o', self.directory / source


def _files(directory, names, suffixes):
    require(isinstance(names, list) and 0 < len(names) <= 64, 'Expected a nonempty module file list')
    for name in names:
        require(isinstance(name, str) and re.fullmatch(r'(?:[\w-]+/)*[\w-]+\.[a-z]+', name, re.ASCII)
                and name.endswith(suffixes), f'Invalid module file {name}')
        path = directory / name
        require(path.is_file() and path.resolve() == path, f'Missing or redirected module file {name}')
    require(len(set(names)) == len(names), 'Duplicate module file')
    return tuple(names)


def _inputs(directory, paths):
    """Hash the entire include closure, including private headers. A machine-specific
    include path must never decide the contents of an otherwise identical module."""
    sdk = ROOT / 'sdk/include'
    todo = [directory / p for p in paths]
    seen = {}
    while todo:
        path = todo.pop()
        public = path.is_relative_to(sdk)
        key = ('sdk/' if public else 'module/') + path.relative_to(sdk if public else directory).as_posix()
        if key in seen:
            continue
        require(path.is_file() and path.resolve() == path, f'Missing or redirected module input {key}')
        data = path.read_bytes()
        seen[key] = hashlib.sha256(data).hexdigest()
        code = re.sub(r'/\*.*?\*/|//[^\n]*', '', data.decode('utf-8').replace('\\\n', ''), flags=re.S)
        for arg in re.findall(r'^\s*#\s*include\s*([^\n]+)', code, re.M):
            arg = arg.strip()
            if re.fullmatch(r'<opxy/(?:[\w.-]+/)*[\w.-]+>', arg) and '..' not in arg:
                todo.append(sdk / arg[1:-1])
            elif re.fullmatch(r'"(?:[\w-]+/)*[\w.-]+"', arg) and '..' not in arg:
                todo.append(path.parent / arg[1:-1])
            else:
                require(public or arg in ('<stdint.h>', '<stddef.h>', '<limits.h>'),
                        f'{key}: module includes must name local headers or public SDK headers')
    return seen


def read(root, entries, sources, *, sdk_defines=()):
    from .native.settings import CXX_FLAGS
    require(isinstance(entries, list) and 0 < len(entries) <= 16, 'Expected a nonempty modules list')
    result = {}
    for row in entries:
        require(isinstance(row, dict) and set(row) == {'name', 'repository', 'sources', 'headers', 'license', 'upstream'},
                'Expected module name, repository, sources, headers, license and upstream')
        name = row['name']
        require(isinstance(name, str) and re.fullmatch('[a-z][a-z0-9_]{0,23}', name) and name not in result,
                'Invalid or duplicate module name')
        for key in ('repository', 'upstream', 'license'):
            value = row[key]
            require(isinstance(value, str) and 0 < len(value) <= 512 and value.strip() == value and value.isprintable(),
                    f'{name}: missing module {key}')
        folder = root / 'modules' / name
        units = _files(folder, row['sources'], ('.cpp', '.cc'))
        headers = _files(folder, row['headers'], ('.hpp', '.h'))
        require(not any(s.startswith(f'modules/{name}/') for s in sources), 'Module sources are compiled separately')
        inputs = _inputs(folder, units + headers)
        # Different SDK contracts must never share a compiled object. Preserve v1 names.
        payload = json.dumps([row, inputs, [*CXX_FLAGS, *sdk_defines]], sort_keys=True).encode()
        result[name] = Module(name, folder, units, headers, hashlib.sha256(payload).hexdigest(), sdk_defines)
    return tuple(result.values())


def flags(machine):
    return [mod.define for mod in getattr(machine, 'modules', ())]


def sources(machine):
    return [mod.directory / path for mod in getattr(machine, 'modules', ()) for path in mod.sources]


def selection(machines):
    """Object name -> (module, source, users), ordered independently of the first selected user."""
    shared = {}
    for machine in machines:
        for mod in getattr(machine, 'modules', ()):
            for name, source in mod.objects():
                existing, _, users = shared.setdefault(name, (mod, source, []))
                require(existing.digest == mod.digest, f'Module namespace collision for {mod.name}')
                users.append(machine.id)
    return dict(sorted(shared.items()))


def check_object(data, name):
    from .native.objects import global_definitions, readable_symbol
    # Reject actual storage, including local statics, even when hidden behind a macro.
    for _, (_, _, flags, _, _, size, *rest) in elf_sections(data):
        require(not (size and flags & 3 == 3), f'{name}: mutable module storage is forbidden. Pass state from the caller')
    for symbol in global_definitions(data):
        require(readable_symbol(symbol).startswith(name + '::'), f'{name}: export outside module namespace: {symbol}')
