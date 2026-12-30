"""Local-only platform extensions. Only C++ compilation sees a patched SDK tree."""
from contextlib import contextmanager
from contextvars import ContextVar
from copy import copy
from dataclasses import dataclass
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from . import hook_points
from .formats import ldr, mapped_offset, require, sha
from .pipeline import NO_WINDOW, PROTECTED, ROOT, check_patch_boundaries, document, read

ACTIVE = ContextVar('local_platform', default=None)
FLAG = '--allow-local-platform-extensions'
POLICY = 'sdk/protected.json'
ID = re.compile('[a-z][a-z0-9_]{0,31}')
HASH = re.compile('[0-9a-f]{64}')


def declare(parser):
    parser.add_argument(FLAG, action='store_true', help='allow explicitly declared local prototypes in a DEV build')


def checked(root, name, *, folder=False):
    """Resolve a portable relative name without following links or Windows alternate streams."""
    require(isinstance(name, str) and re.fullmatch(r'[a-zA-Z0-9_./-]+', name)
            and all(part and not part.endswith('.') for part in name.split('/')), 'Invalid platform extension path')
    path = root / name
    require(path.resolve() == path and path.is_relative_to(root) and
            (path.is_dir() if folder else path.is_file()), 'Missing or redirected platform extension file: ' + name)
    return path


def validate_target(name):
    policy = document(ROOT / POLICY)
    require(isinstance(name, str) and name.startswith(tuple(policy['editable']))
            and not name.startswith(tuple(policy['protected'])) and name.endswith(('.cpp', '.hpp'))
            and name == name.replace('../', '') and 'registration' not in name.casefold(),
            f'Protected SDK input: {name}')
    path = checked(ROOT, name)
    require(path.resolve().relative_to(ROOT).as_posix() == name, 'Use the canonical SDK spelling')
    return path


def apply_diff(source, data, name):
    """Single-file unified diff. Require exact hunk positions, context and counts. Never run patch commands."""
    lines = data.decode('utf-8').splitlines(keepends=True)
    if lines and lines[0].startswith('diff --git '):
        lines.pop(0)
        if lines and lines[0].startswith('index '):
            lines.pop(0)
    require(len(lines) > 2 and lines[0].strip() == '--- a/' + name and lines[1].strip() == '+++ b/' + name,
            'Patch paths must match the declared baseline')
    original = source.decode('utf-8').splitlines(keepends=True)
    result, pos, i = [], 0, 2
    while i < len(lines):
        match = re.fullmatch(r'@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@[^\n]*\n?', lines[i])
        require(match, 'Expected one unified diff with exact hunk ranges')
        old, count, new, size = (int(v or '1') for v in match.groups())
        start = old - int(count != 0)
        require(pos <= start <= len(original), 'Overlapping or out-of-range patch')
        result.extend(original[pos:start])
        pos, begin, i = start, len(result), i + 1
        require(new - int(size != 0) == begin, 'Patch target position differs')
        while i < len(lines) and not lines[i].startswith('@@ '):
            op, line = lines[i][0], lines[i][1:]
            require(op in ('+', '-', ' '), 'Unexpected patch directive')
            if op != '+':
                require(pos < len(original) and original[pos] == line, 'Patch context differs, rebase this extension')
                pos += 1
            if op != '-':
                result.append(line)
            i += 1
        require(pos - start == count and len(result) - begin == size, 'Patch hunk counts differ')
    updated = ''.join(result + original[pos:]).encode()
    require(updated != source, 'Empty platform extension patch')
    return updated


def raw_hook(hook, stock, profile):
    """Validate a local redirect before passing it to the SDK's normal linker and verifier."""
    require(set(hook) == {'at', 'expect', 'kind', 'to', 'reason'} and all(isinstance(x, str) for x in hook.values())
            and re.fullmatch('0x[0-9a-f]{8}', hook['at']) and re.fullmatch('[0-9a-f]{8}', hook['expect'])
            and hook['kind'] in ('call', 'jump') and hook['reason'].strip() and ID.fullmatch(hook['to']),
            'Invalid local hook. Supply a four-byte expected instruction, target and reason')
    start = int(hook['at'], 16)
    require(not start % 2 and not any(start < hi and lo < start + 4 for lo, hi in PROTECTED),
            'Local hook intersects protected code or data')
    low = profile['module_base']
    require(start + 4 <= low or start >= low + profile['reserved_bytes'], 'Local hook intersects reserved memory')
    require(stock and len(stock) == profile['stock_bytes'] and sha(stock) == profile['stock_sha256'],
            'Local address hooks require --stock-os with authenticated stock firmware')
    blocks = ldr(stock)
    offset = mapped_offset(blocks, start, 4)
    require(any(b['offset'] + 16 <= offset and offset + 4 <= b['offset'] + 16 + b['stored']
                and b['code'] & 0xffff == 4 for b in blocks[1:-1]), 'Local hook outside normal payload')
    require(stock[offset:offset + 4].hex() == hook['expect'], 'Wrong local hook preimage')
    return dict(kind='hook', address=hook['at'], file_offset=hex(offset), length=4, before=hook['expect'],
                symbol=hook['to'], call=hook['kind'] == 'call')


@dataclass
class Prototype:
    root: Path
    name: str
    record: dict
    files: dict
    symbols: tuple
    redirects: list

    @property
    def headers(self):
        return self.root / 'include'

    def evidence(self):
        return dict(id=self.name, files=self.files, requires=self.record.get('requires', []),
                    units=self.record['units'], hooks=self.record.get('hooks', []), sdk=self.record['sdk'])


def parse(root):
    from .machines.versions import V2_VERSION
    data = document(checked(root, 'platform-extension.json'))
    keys = {'schema', 'id', 'profile', 'sdk', 'status', 'units'}
    require(isinstance(data, dict) and keys <= data.keys() <= keys | {'requires', 'patches', 'hooks', 'headers'}
            and type(data['schema']) is int and data['schema'] == 1 and data['status'] == 'prototype'
            and isinstance(data['id'], str) and ID.fullmatch(data['id']) and data['profile'] == 'opxy-1.2.1',
            'Unknown or malformed platform extension')
    name, sdk = data['id'], data['sdk']
    current = '.'.join(map(str, V2_VERSION))
    require(isinstance(sdk, dict) and {'version'} <= sdk.keys() <= {'version', 'commit'}
            and sdk['version'] == current, f'Rebase this extension onto SDK {current}')
    if 'commit' in sdk:
        require(isinstance(sdk['commit'], str) and re.fullmatch('[a-f0-9]{40}', sdk['commit']),
                'Expected a full SDK commit')
        if data.get('patches'):
            result = subprocess.run(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True, capture_output=True,
                                    timeout=15, creationflags=NO_WINDOW)
            require(result.returncode == 0 and result.stdout.strip() == sdk['commit'],
                    f'Rebase this extension onto SDK {current}')
    for key in ('units', 'requires', 'patches', 'hooks'):
        require(isinstance(data.get(key, []), list) and len(data.get(key, [])) <= 64, f'Invalid {key} list')
    require(all(isinstance(x, str) and ID.fullmatch(x) for x in data.get('requires', [])), 'Invalid dependency')
    files = {}
    for path in root.rglob('*'):
        relative = path.relative_to(root).as_posix()
        require(path.resolve() == path and not path.is_symlink(), 'Redirected platform extension input')
        if path.is_file():
            require(len(files) < 256, 'Too many local extension files')
            files[relative] = sha(read(checked(root, relative)))
            if relative.startswith('include/'):
                require(data.get('headers') == 'include' and relative.startswith(f'include/opxy/experimental/{name}/')
                        and path.suffix == '.hpp', 'Use include/opxy/experimental/<id>/ for experimental headers')
    if 'headers' in data:
        require(data['headers'] == 'include', 'Expected headers under include')
        checked(root, 'include/opxy/experimental/' + name, folder=True)
    seen = set()
    for unit in data['units']:
        require(isinstance(unit, dict) and set(unit) == {'source', 'role'}
                and unit['role'] in ('gui', 'audio', 'sequencer', 'hook'), 'Invalid unit or role')
        source = checked(root, unit['source'])
        require(source.suffix in ('.cpp', '.s') and source not in seen, 'Expected distinct .cpp or .s units')
        seen.add(source)
    hooks = data.get('hooks', [])
    require(all(isinstance(hook, dict) for hook in hooks), 'Invalid local hook')
    symbols = hook_points.subscriptions([h for h in hooks if 'site' in h])
    return Prototype(root, name, data, files, symbols, [h for h in hooks if 'site' not in h])


def declarations(root, data):
    if not isinstance(data, dict) or 'platformExtensions' not in data:
        return
    stage = ACTIVE.get()
    names = data['platformExtensions']
    require(stage and stage.owners.get(root) == names,
            f'{root.name}: local prototypes {names} require {FLAG} and cannot be distributed')


def private_source(path):
    stage = ACTIVE.get()
    return stage and any(path.is_relative_to(item.root) for item in stage.items)


def headers(root):
    stage = ACTIVE.get()
    return [] if not stage else [item.headers for item in stage.items
                                 if 'headers' in item.record and item.root.parent == root / 'platform']


def evidence():
    stage = ACTIVE.get()
    return {'platformExtensions': [p.evidence() for p in stage.items]} if stage else {}


def subscribers():
    from .extensions import Extension
    stage = ACTIVE.get()
    return [] if not stage else [Extension(p.name, p.root, (), (), {}, hooks=p.symbols, prototype=stage.handlers[p.name])
                                 for p in stage.items if p.symbols]


def prepare(entries):
    """Read only explicit declarations. Resolve dependencies before selecting any compiler inputs."""
    owners, pending, ordered = {}, {}, {}
    for entry in entries:
        for key, filename in [('path', 'machine.json'), ('extension', 'extension.json')]:
            if key not in entry:
                continue
            root = Path(entry[key]).resolve()
            data = document(root / filename)
            if not isinstance(data, dict) or 'platformExtensions' not in data:
                continue
            names = data['platformExtensions']
            require(isinstance(names, list) and 0 < len(names) <= 32, 'Expected local platform extension folders')
            owners[root] = names
            for folder in names:
                require(isinstance(folder, str) and re.fullmatch(r'platform/[\w-]+', folder, re.ASCII),
                        'Use platform/<folder> for each local platform extension')
                item = parse(checked(root, folder, folder=True))
                require(item.name not in pending, 'Duplicate platform extension: ' + item.name)
                pending[item.name] = item
    while pending:
        ready = [name for name, item in pending.items() if set(item.record.get('requires', [])) <= ordered.keys()]
        require(ready, f'Missing or cyclic platform dependency: {list(pending)}')
        for name in ready:
            ordered[name] = pending.pop(name)
    return owners, tuple(ordered.values())


class Stage:
    """A single invocation. All verification, linker scripts and profiles still come from ROOT."""

    def __init__(self, folder, owners, items, stock_os):
        self.root, self.owners, self.items = folder, owners, items
        self.units, self.handlers, self.patched = {}, {}, {}
        self.stock = read(stock_os) if stock_os and any(p.redirects for p in items) else None
        if any(p.record.get('patches') for p in items):
            shutil.copytree(ROOT / 'sdk/platform', folder / 'sdk/platform')
        for item in items:
            for patch in item.record.get('patches', []):
                self.patch(item, patch)
            for index, unit in enumerate(item.record['units']):
                source = item.root / unit['source']
                if item.symbols and unit['role'] == 'hook' and source.suffix == '.cpp':
                    require(item.name not in self.handlers, 'Declare a single C++ hook unit for named subscriptions')
                    self.handlers[item.name] = source
                else:
                    self.units[f'prototype_{item.name}_{index}'] = (source, item)
            require(not item.symbols or item.name in self.handlers, 'Named subscriptions require a C++ hook unit')

    def patch(self, item, patch):
        require(isinstance(patch, dict) and set(patch) == {'file', 'baseline'}
                and isinstance(patch['baseline'], dict) and len(patch['baseline']) == 1, 'Expected one baseline per diff')
        name, digest = next(iter(patch['baseline'].items()))
        path = validate_target(name)
        source = read(path)
        require(name not in self.patched, 'Overlapping prototype patches')
        require(isinstance(digest, str) and HASH.fullmatch(digest) and digest == sha(source),
                f'{name}: stale baseline, rebase this extension onto SDK ' + item.record['sdk']['version'])
        data = read(checked(item.root, patch['file']))
        require(sha(data) == item.files[patch['file']], 'Prototype patch changed')
        result = apply_diff(source, data, name)
        (self.root / name).write_bytes(result)
        self.patched[name] = sha(result)

    def verify(self):
        for item in self.items:
            require(parse(item.root) == item, f'{item.name}: prototype changed during build')
        for name, digest in self.patched.items():
            require(sha(read(self.root / name)) == digest, 'Staged SDK file changed')

    def profile(self, profile):
        extra = [raw_hook(hook, self.stock, profile) for item in self.items for hook in item.redirects]
        if not extra:
            return profile
        updated = {**profile, 'patches': [*profile['patches'], *extra]}
        check_patch_boundaries(updated, len(profile['patches']) + len(extra))
        return updated

    def paths(self, item):
        return [str(p.headers) for p in self.items if 'headers' in p.record and
                (p is item or p.name in item.record.get('requires', []))]

    def compile_input(self, how):
        if how[0] != 'cxx' or not self.patched:
            return how
        _, source, includes, defines = how

        def staged(name):
            path = (ROOT / name).resolve()
            if path.is_relative_to(ROOT / 'sdk/platform'):
                return str(self.root / path.relative_to(ROOT))
            return name

        # Preserve MachineIncludes and its SDK 2 boundary for an adapter that includes extension code.
        paths = copy(includes) if isinstance(includes, list) else []
        paths[:] = [str(self.root), *map(staged, includes)]
        return 'cxx', staged(source), paths, defines


@contextmanager
def session(entries, enabled, stock_os=None):
    if not enabled:
        yield None
        return
    owners, items = prepare(entries)
    require(items, f'{FLAG} needs a local prototype declaration')
    (ROOT / 'local').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='platform-', dir=ROOT / 'local') as folder:
        stage = Stage(Path(folder), owners, items, stock_os)
        token = ACTIVE.set(stage)
        try:
            yield stage
        finally:
            ACTIVE.reset(token)
