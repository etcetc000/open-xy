"""A personal kit export kept and reused whole (sdk.py kit --personal --reuse <folder>, docs/builder.md#reuse).

An export that finished is kept with everything it was seen to depend on; a later export with the same arguments copies
it instead of building, only when every one of those inputs is unchanged. What it depends on is observed, not listed:

- The context: this format, the checkout's path, the arguments (but for --out, --overwrite and --reuse), Python
  (version and interpreter), the platform, the OPXY_ and GCC environment variables that can change a build (not
  OPXY_BUILD_JOBS: every object is the same at any job count), and each compiler driver the export starts, by its
  report (check_cache.driver_identity).
- The paths: the name of every file and folder in the checkout (outside .git, __pycache__, node_modules and
  local/checks) and in each collection folder: an export may only ask whether a file exists, which Python does not
  report.
- What the export's Python read (each file's contents when it first read it) and listed, traced with an audit hook
  (check_cache.Trace), the native build, the previews and the kit's objects included: the compiler and tool pins, the
  stock files, every machine file and every SDK file the tooling opens; and every file of tooling/, whose modules may
  read one as they are imported, before the trace began.
- What each program it starts reads: a compiler's every source and header (the driver asked again with -M, as it was
  started), an assembler's source and the files it includes, a linker's or binary tool's input files and scripts, each
  by contents; and every git command's output, asked again when a kept export is checked. Any other program but a
  check (check) leaves the export unkept.

The page (write_builder, from builder/) is not kept: a reused export writes it again, and runs again every check the
kept one ran (preview contracts, the GNU ld subset check, the firmware check), on the copied files. So a change to the
builder alone, or to a check alone, reuses the kit and still writes and checks it as a fresh export would.

An export is kept only if every input is still what it was when first read once the export ends: an edit during the
run keeps nothing. Kept exports expire after MAX_AGE and are capped at MAX_ENTRIES per context and MAX_BYTES in all.
"""
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import threading
import time

from . import check_cache, object_cache
from .pipeline import ROOT

FORMAT = 1
MAX_AGE = 30 * 24 * 3600
MAX_ENTRIES = 2
MAX_BYTES = 6 << 30
# Outputs the reused export writes again rather than copying: the page and its draft.
PAGES = ('builder.pending.html', 'opxy-builder.html')
OUT = '{out}'
SKIPPED = ('.git', 'local/checks', 'node_modules')
# Programs whose inputs are their arguments' files (and a linker's scripts' INCLUDEs).
BINARY_TOOLS = re.compile(r'(^|-)(ld|objdump|objcopy|nm|readelf|ar|strip|wasm-ld|ld\.lld)(\.exe)?$', re.IGNORECASE)
ASSEMBLER = re.compile(r'(^|-)as(\.exe)?$', re.IGNORECASE)
GIT = re.compile(r'^git(\.exe)?$', re.IGNORECASE)
INCLUDE = re.compile(r'^\s*\.(?:include|incbin)\s+"([^"]+)"', re.MULTILINE)
LINKER_INCLUDE = re.compile(r'\bINCLUDE\s+("?)([^\s";]+)\1')
# A preprocessor's line marker: the file the lines after it come from.
MARKER = re.compile(rb'^# \d+ "((?:[^"\\]|\\.)*)"', re.MULTILINE)
# Windows compilers print paths in the ANSI code page.
MARKER_ENCODING = __import__('locale').getencoding()
QUERY_TIMEOUT = 300

_active = None
_lock = threading.Lock()


def normal(path):
    return os.path.normcase(os.path.realpath(path))


def names_digest(folder, skipped=()):
    """A digest of every file and folder name under folder (links followed), outside the skipped relative folders,
    Python's __pycache__ and git's own folders (a fetched machine's included)."""
    digest, seen = hashlib.sha256(), set()
    if not os.path.isdir(folder):
        return check_cache.file_state(folder)
    for top, directories, names in os.walk(folder, followlinks=True):
        real = os.path.realpath(top)
        if real in seen:
            directories[:] = []
            continue
        seen.add(real)
        relative = os.path.relpath(top, folder).replace(os.sep, '/')
        relative = '' if relative == '.' else relative + '/'
        directories[:] = sorted(d for d in directories
                                if d not in ('__pycache__', '.git') and relative + d not in skipped)
        for d in directories:
            digest.update(f'{relative}{d}/\n'.encode('utf-8'))
        for name in sorted(names):
            digest.update(f'{relative}{name}\n'.encode('utf-8'))
    return digest.hexdigest()


def dependencies(text, cwd):
    """The files of a make rule (a compiler's -M output), as absolute paths."""
    text = text.replace('\\\r\n', ' ').replace('\\\n', ' ')
    found = []
    for line in text.splitlines():
        _target, colon, rest = line.partition(': ')
        if not colon:
            continue
        for match in re.finditer(r'((?:\\ |[^ ])+)', rest):
            name = match.group(1).replace('\\ ', ' ').replace('$$', '$')
            if name:
                # A drive path (C:/...) is absolute on every host: a Windows compiler's rule read anywhere.
                absolute = os.path.isabs(name) or re.match(r'[A-Za-z]:[/\\]', name)
                found.append(name if absolute else os.path.join(cwd, name))
    return found


def query_arguments(argv, clang):
    """A compile's driver arguments made into a dependency query: its output, compile-only and link options dropped,
    -M added (and, for Clang, its notice that a link option went unused kept from failing the query)."""
    kept, skip = [], False
    for argument in argv[1:]:
        if skip:
            skip = False
            continue
        if argument == '-o':
            skip = True
            continue
        if argument in ('-S', '-c', '-E') or argument.startswith(('-Wl,', '-o')):
            continue
        kept.append(argument)
    return [argv[0], *kept, '-M', *(['-Wno-unused-command-line-argument'] if clang else [])]


class Trace(check_cache.Trace):
    """What one export reads, lists and starts (check_cache.Trace), with each program it starts read through."""

    def __init__(self, out, roots=()):
        super().__init__(ROOT)
        import tempfile
        self.out = normal(out)
        self.ignored |= {self.out, normal(tempfile.gettempdir())}
        # The collection's folders are inputs wherever they are, a temporary folder included.
        self.roots = [normal(r) for r in roots]
        self.gits, self.queries, self.drivers, self.pending = {}, set(), {}, set()
        self.checks = []
        self.stopped = False  # audit hooks stay installed: a stopped trace ignores every event

    def place(self, path):
        if isinstance(path, int) or path is None:
            return None
        real = normal(os.fsdecode(os.fspath(path)))
        if real == self.out or real.startswith(self.out + os.sep):
            return None
        if any(real == r or real.startswith(r + os.sep) for r in self.roots):
            return real
        cache = object_cache.folder()
        if cache is not None and (real == normal(cache) or real.startswith(normal(cache) + os.sep)):
            return None  # a kept unit's files: its own inputs are recorded from its preprocessed text
        return super().place(path)

    def hook(self, event, args):
        if self.stopped or getattr(self.local, 'busy', False):
            return
        if event not in ('os.posix_spawn', 'subprocess.Popen', 'open'):
            self.local.popen = False
        if event == 'subprocess.Popen':
            self.local.busy = True
            self.local.popen = True  # until this thread's next event other than its own posix_spawn
            try:
                self.spawn(*args[:4])
            except Exception as error:  # a program read through only in part keeps nothing
                self.refusals.add(f'trace failed at a program: {type(error).__name__}: {error}')
            finally:
                self.local.busy = False
            return
        if event == '_winapi.CreateProcess':
            return  # subprocess.Popen's own, seen above
        if event == 'os.posix_spawn' and getattr(self.local, 'popen', False):
            return  # subprocess starting the program it reported as subprocess.Popen (Linux)
        if event in check_cache.SPAWNING and event != 'ctypes.dlopen' or event.startswith(('os.exec', 'os.spawn')):
            self.refusals.add(f'a program started without subprocess ({event})')
            return
        super().hook(event, args)

    def spawn(self, executable, args, cwd, env):
        if isinstance(args, bytes):
            args = os.fsdecode(args)
        if isinstance(args, str):
            # Windows reports the command line subprocess made of the arguments (list2cmdline); elsewhere a string is
            # a shell's command, which nothing here reads through.
            if os.name != 'nt':
                self.refusals.add('a program started from a shell command')
                return
            args = command_line_arguments(args)
        argv = [os.fsdecode(a) if isinstance(a, (bytes, os.PathLike)) else str(a) for a in args]
        if not argv:
            self.refusals.add('a program started without arguments')
            return
        cwd = os.fsdecode(cwd) if cwd is not None else os.getcwd()
        path = (env or os.environ).get('PATH')
        program = shutil.which(os.fsdecode(executable) if executable else argv[0], path=path)
        if program is None and os.path.isfile(argv[0]):
            program = argv[0]
        if program is None:
            self.refusals.add(f'a program that cannot be found: {argv[0]}')
            return
        name = os.path.basename(program)
        if GIT.search(name):
            self.gits.setdefault((tuple(argv[1:]), normal(cwd)), None)
            return
        self.read(program)
        if check_cache.DRIVER.search(name):
            self.compile(program, argv, cwd, path)
        elif ASSEMBLER.search(name):
            self.assemble(argv, cwd)
        elif BINARY_TOOLS.search(name):
            self.binary(argv, cwd)
        else:
            self.refusals.add(f'a program it cannot read through: {name}')

    def compile(self, program, argv, cwd, path):
        if program not in self.drivers:
            identity = check_cache.driver_identity(program, path)
            self.drivers[program] = identity
            # Clang links WebAssembly with the wasm-ld beside it.
            beside = shutil.which('wasm-ld', path=os.path.dirname(program))
            if 'clang version' in identity['version'] and beside:
                self.read(beside)
        sources = [a for a in argv[1:] if not a.startswith('-') and os.path.splitext(a)[1].lower() in
                   ('.c', '.cc', '.cpp', '.cxx', '.s', '.S')]
        if not sources and not any(a == '-E' for a in argv):
            return  # a question for the driver (such as --version): its identity stands for it
        query = query_arguments([program, *argv[1:]], 'clang' in os.path.basename(program).lower())
        with _lock:
            if (tuple(query), normal(cwd)) in self.queries:
                return
            self.queries.add((tuple(query), normal(cwd)))
            if '-E' in argv and '-o' not in argv:
                # object_cache's preprocess: its text names every file the unit reads (preprocessed).
                self.pending.add((tuple(query), normal(cwd)))
                return
        result = subprocess.run(query, cwd=cwd, capture_output=True, text=True, timeout=QUERY_TIMEOUT,
                                **({'creationflags': subprocess.CREATE_NO_WINDOW} if os.name == 'nt' else {}))
        if result.returncode != 0:
            self.refusals.add(f'a compile whose inputs could not be listed: {result.stderr.strip()[-200:]}')
            return
        for dependency in dependencies(result.stdout, cwd):
            self.dependency(dependency)

    def dependency(self, path):
        """A file a compile read: recorded, or a refusal when it cannot be found (a name the trace misread)."""
        if os.path.isfile(path):
            self.read(path)
        else:
            self.refusals.add(f'a compile input that cannot be found: {path}')

    def preprocessed(self, command, cwd, text):
        """object_cache's preprocessed text of a unit (object_cache.observers): every file its line markers name."""
        busy = getattr(self.local, 'busy', False)
        self.local.busy = True
        try:
            query = query_arguments([shutil.which(command[0]) or command[0], *command[1:]],
                                    'clang' in os.path.basename(command[0]).lower())
            for name in dict.fromkeys(MARKER.findall(text)):
                name = os.fsdecode(re.sub(rb'\\(.)', rb'\1', name)) if os.name != 'nt' else \
                    re.sub(rb'\\(.)', rb'\1', name).decode(MARKER_ENCODING, 'replace')
                if not name.startswith('<'):
                    self.dependency(name if os.path.isabs(name) else os.path.join(cwd, name))
            with _lock:
                self.pending.discard((tuple(query), normal(cwd)))
        finally:
            self.local.busy = busy

    def read_through(self, cwd, files):
        """A kept unit's reads, which gave its key instead of its preprocessed text (object_cache.Reads): each file."""
        busy = getattr(self.local, 'busy', False)
        self.local.busy = True
        try:
            for name in files:
                self.dependency(name)
        finally:
            self.local.busy = busy

    def assemble(self, argv, cwd):
        folders, sources, skip = [cwd], [], False
        for index, argument in enumerate(argv[1:], 1):
            if skip:
                skip = False
                continue
            if argument == '-I':
                folders.append(argv[index + 1])
                skip = True
            elif argument.startswith('-I'):
                folders.append(argument[2:])
            elif argument == '-o':
                skip = True
            elif not argument.startswith('-'):
                sources.append(argument if os.path.isabs(argument) else os.path.join(cwd, argument))
        pending, seen = list(sources), set()
        while pending:
            source = pending.pop()
            if normal(source) in seen:
                continue
            seen.add(normal(source))
            self.read(source)
            try:
                text = Path(source).read_text(encoding='utf-8', errors='replace')
            except OSError:
                continue
            for included in INCLUDE.findall(text):
                # gas looks beside the including file's working folder, then in each -I folder, in order.
                found = next((os.path.join(folder, included) for folder in folders
                              if os.path.isfile(os.path.join(folder, included))), None)
                if found is None:
                    self.refusals.add(f'an assembler include that cannot be found: {included}')
                else:
                    pending.append(found)

    def binary(self, argv, cwd):
        for index, argument in enumerate(argv[1:], 1):
            for candidate in (argument, argument.partition('=')[2]):
                if candidate and not candidate.startswith('-'):
                    path = candidate if os.path.isabs(candidate) else os.path.join(cwd, candidate)
                    if os.path.isfile(path):
                        self.read(path)
                        if path.endswith(('.ld', '.x')) or argv[index - 1] == '-T':
                            self.script(path, cwd)

    def script(self, path, cwd):
        try:
            text = Path(path).read_text(encoding='utf-8', errors='replace')
        except OSError:
            return
        for _quote, included in LINKER_INCLUDE.findall(text):
            found = included if os.path.isabs(included) else os.path.join(cwd, included)
            if not os.path.isfile(found):
                found = os.path.join(os.path.dirname(path), included)
            self.read(found)
            self.script(found, cwd)

    def report(self):
        report = super().report()
        if self.pending:
            self.refusals.add(f'{len(self.pending)} preprocessed units whose text never came')
            report['refusals'] = sorted(self.refusals)
        # The tooling's own files, data included: a module may read one as it is imported, before any trace began.
        for path in sorted((ROOT / 'tooling').rglob('*')):
            if path.is_file() and '__pycache__' not in path.parts:
                placed = self.place(path)
                if placed and placed not in report['files']:
                    report['files'][placed] = check_cache.file_state(placed)
        asked = sorted(self.gits)
        report['gits'] = [[list(argv), cwd, answer] for (argv, cwd), answer in zip(asked, git_outputs(asked))]
        report['drivers'] = {k: v for k, v in sorted(self.drivers.items())}
        report['checks'] = list(self.checks)
        return report


def command_line_arguments(line):
    """A Windows command line split as the C runtime splits it (the inverse of subprocess.list2cmdline): whitespace
    separates arguments outside quotes; 2n backslashes before a quote are n and the quote opens or closes, 2n+1 are n
    and a quote; other backslashes are themselves."""
    arguments, current, quoted, started, index = [], [], False, False, 0
    while index < len(line):
        c = line[index]
        if c == '\\':
            count = 0
            while index < len(line) and line[index] == '\\':
                count += 1
                index += 1
            if index < len(line) and line[index] == '"':
                current.append('\\' * (count // 2))
                if count % 2:
                    current.append('"')
                    index += 1
            else:
                current.append('\\' * count)
            started = True
            continue
        if c == '"':
            quoted = not quoted
            started = True
        elif c in ' \t' and not quoted:
            if started:
                arguments.append(''.join(current))
                current, started = [], False
        else:
            current.append(c)
            started = True
        index += 1
    if started:
        arguments.append(''.join(current))
    return arguments


def git_output(argv, cwd):
    """A git command's code and output, by digest: what a kept export saw git answer."""
    try:
        result = subprocess.run(['git', *argv], cwd=cwd, capture_output=True, timeout=QUERY_TIMEOUT,
                                **({'creationflags': subprocess.CREATE_NO_WINDOW} if os.name == 'nt' else {}))
        return [result.returncode, hashlib.sha256(result.stdout).hexdigest()]
    except (OSError, subprocess.SubprocessError) as error:
        return f'unreadable: {type(error).__name__}'


def git_outputs(commands):
    """git_output of each (argv, cwd), side by side (each is a short read of one folder), in order."""
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(max_workers=8) as pool:
        return [answer if isinstance(answer, str) else list(answer)
                for answer in pool.map(lambda command: git_output(*command), commands)]


@contextlib.contextmanager
def untraced():
    """Nothing inside is traced (the page, which a reused export writes again)."""
    trace = _active
    if trace is None:
        yield
        return
    busy = getattr(trace.local, 'busy', False)
    trace.local.busy = True
    try:
        yield
    finally:
        trace.local.busy = busy


def tracing():
    """Whether a kit export's trace is recording (native.in_folders then has its job processes report their events)."""
    return _active is not None


def replay(events):
    """Events a job process of this export saw (native.in_folders), recorded as if this process had seen them."""
    trace = _active
    if trace is None:
        return
    for event, args in events:
        trace.hook(event, tuple(args))


def check(command, **options):
    """subprocess.run for a check of the export (a program that only reads it and reports): not traced, and recorded
    to run again on a reused copy."""
    trace = _active
    if trace is not None:
        def placed(value):
            text = str(value)
            if os.path.isabs(text):
                real = os.path.realpath(text)
                if os.path.normcase(real) == trace.out or os.path.normcase(real).startswith(trace.out + os.sep):
                    return OUT + real[len(trace.out):].replace(os.sep, '/')
            return text
        with _lock:
            trace.checks.append(dict(command=[placed(c) for c in command],
                                     cwd=placed(options['cwd']) if options.get('cwd') is not None else None))
    with untraced():
        return subprocess.run([str(c) for c in command], **options)


def home():
    if os.environ.get('LOCALAPPDATA'):
        return Path(os.environ['LOCALAPPDATA']) / 'OPXY-SDK/kit-reuse'
    return Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'opxy-sdk/kit-reuse'


def environment():
    return {k: v for k, v in sorted(os.environ.items())
            if (k.startswith('OPXY_') and not k.startswith('OPXY_BUILD_CACHE') and k != 'OPXY_BUILD_JOBS')
            or k in object_cache.ENVIRONMENT or k == 'CCC_OVERRIDE_OPTIONS'}


def context_digest(arguments, roots):
    facts = dict(format=FORMAT, root=str(ROOT), arguments=arguments, python=sys.version,
                 executable=sys.executable, interpreter=check_cache.file_state(sys.executable),
                 platform=check_cache.platform.platform(), environment=environment(),
                 roots=[normal(r) for r in roots])
    return check_cache.digest_text(facts)


class Damaged(ValueError):
    """A kept export whose files are not those it recorded: removed, and the export built afresh."""


class Store:
    """The kept exports of one context (arguments and collection folders) under folder."""

    def __init__(self, folder, arguments, roots):
        self.folder = Path(folder)
        self.roots = [Path(r) for r in roots]
        self.context = context_digest(arguments, roots)
        self.place = self.folder / self.context[:24]
        self.trace = None

    def paths(self):
        # local/ holds the toolchain (read and so recorded by contents), caches and builds, not sources: a fetched
        # collection there is digested on its own below.
        return dict(root=names_digest(ROOT, SKIPPED + ('local',)),
                    collection={normal(r): names_digest(r) for r in self.roots})

    def matches(self, entry):
        if entry.get('format') != FORMAT or entry.get('paths') != self.paths():
            return False
        if any(check_cache.driver_identity(d, os.environ.get('PATH')) != identity
               for d, identity in entry['drivers'].items()):
            return False
        files = sorted(entry['files'])
        if states(files) != [entry['files'][p] for p in files]:
            return False
        if not all(check_cache.listing_state(p) == s for p, s in entry['folders'].items()):
            return False
        return git_outputs([(tuple(argv), cwd) for argv, cwd, _answer in entry['gits']]) == \
            [answer for _argv, _cwd, answer in entry['gits']]

    def lookup(self):
        """The newest kept export whose inputs all match, or None."""
        try:
            entries = sorted(self.place.glob('*/entry.json'), key=lambda p: -p.stat().st_mtime)
        except OSError:
            return None
        for path in entries:
            try:
                entry = json.loads(path.read_text(encoding='utf-8'))
                if time.time() - path.stat().st_mtime < MAX_AGE and self.matches(entry):
                    os.utime(path)
                    return path.parent
            except (OSError, ValueError, KeyError, TypeError, AttributeError, check_cache.DriverUnreadable):
                continue
        return None

    def restore(self, kept, out):
        """Copies a kept export's files into out (an empty folder); returns its entry."""
        entry = json.loads((kept / 'entry.json').read_text(encoding='utf-8'))
        files = kept / 'files'
        for path in sorted(files.rglob('*')):
            target = Path(out) / path.relative_to(files)
            if path.is_dir():
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, target)
        digest = tree_digest(out, PAGES)
        if digest != entry['outputs']:
            raise Damaged(f'the kept export in {kept} differs from its record')
        return entry

    def start(self, out):
        """Traces the export writing out from here (stop)."""
        global _active
        self.trace = Trace(out, self.roots)
        self.began = self.paths()
        with _lock:
            _active = self.trace
        object_cache.observers.append(self.trace.preprocessed)
        object_cache.read_observers.append(self.trace.read_through)
        self.trace.start()

    def stop(self):
        global _active
        with _lock:
            _active = None
        trace, self.trace = self.trace, None
        if trace is None:
            return None
        trace.stopped = True
        if trace.preprocessed in object_cache.observers:
            object_cache.observers.remove(trace.preprocessed)
        if trace.read_through in object_cache.read_observers:
            object_cache.read_observers.remove(trace.read_through)
        return trace.report()

    def keep(self, out, report):
        """Keeps the finished export in out with its inputs, when they could all be seen and none changed during it.
        Returns why it was not kept, or None."""
        if report['refusals']:
            return 'its inputs could not all be seen: ' + '; '.join(report['refusals'][:3])
        entry = dict(format=FORMAT, paths=self.began, files=report['files'], folders=report['folders'],
                     gits=report['gits'], drivers=report['drivers'], checks=report['checks'],
                     outputs=tree_digest(out, PAGES), made=time.strftime('%Y-%m-%d %H:%M:%S'))
        try:
            if not self.matches(entry):
                return 'an input changed during the export'
        except check_cache.DriverUnreadable as error:
            return str(error)
        name = hashlib.sha256(json.dumps(entry, sort_keys=True).encode('utf-8')).hexdigest()[:24]
        partial = self.place / f'{name}.{os.getpid()}.tmp'
        try:
            shutil.rmtree(partial, ignore_errors=True)
            shutil.copytree(out, partial / 'files', ignore=lambda folder, names: [n for n in names if n in PAGES]
                            if normal(folder) == normal(out) else [])
            (partial / 'entry.json').write_text(json.dumps(entry, sort_keys=True), encoding='utf-8')
            if (self.place / name).exists():
                shutil.rmtree(partial, ignore_errors=True)
            else:
                os.rename(partial, self.place / name)
        except OSError as error:
            shutil.rmtree(partial, ignore_errors=True)
            return f'it could not be written: {error}'
        try:
            trim(self.folder, self.place / name)
        except OSError:
            pass  # another export trimming at once: the next one trims again
        return None


def states(paths):
    """check_cache.file_state of each path, in order, hashed side by side (reading a file waits on the disk, not on
    Python)."""
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(max_workers=8) as pool:
        return list(pool.map(check_cache.file_state, paths))


def tree_digest(folder, skipped_top=()):
    """Every file under folder, by relative path and contents (but the named top-level files)."""
    digest = hashlib.sha256()
    folder = Path(folder)
    found = [(path.relative_to(folder).as_posix(), path) for path in sorted(p for p in folder.rglob('*') if p.is_file())]
    found = [(relative, path) for relative, path in found if relative not in skipped_top]
    for (relative, _path), state in zip(found, states([path for _relative, path in found])):
        digest.update(f'{relative}\0{state}\n'.encode('utf-8'))
    return digest.hexdigest()


def run_checks(entry, out):
    """Runs again every check the kept export ran, on the copied files in out; raises on the first that fails."""
    for recorded in entry['checks']:
        command = [c.replace(OUT, str(out)) if c.startswith(OUT) else c for c in recorded['command']]
        cwd = recorded['cwd']
        if cwd is not None and cwd.startswith(OUT):
            cwd = cwd.replace(OUT, str(out))
        result = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=QUERY_TIMEOUT * 4,
                                **({'creationflags': subprocess.CREATE_NO_WINDOW} if os.name == 'nt' else {}))
        if result.returncode != 0:
            raise ValueError('A check of the reused export failed:\n' + result.stdout + result.stderr)


def trim(folder, keep=None, now=None):
    """Removes kept exports older than MAX_AGE, beyond MAX_ENTRIES per context and, oldest first, beyond MAX_BYTES in
    all; and temporary folders an hour old."""
    now = time.time() if now is None else now
    folder = Path(folder)
    entries = []
    for context in (p for p in folder.iterdir() if p.is_dir()) if folder.is_dir() else ():
        listed = []
        for place in context.iterdir():
            try:
                if place.name.endswith('.tmp'):
                    if now - place.stat().st_mtime > 3600:
                        shutil.rmtree(place, ignore_errors=True)
                    continue
                used = (place / 'entry.json').stat().st_mtime
            except OSError:
                shutil.rmtree(place, ignore_errors=True)
                continue
            listed.append((used, place))
        listed.sort(reverse=True)
        for index, (used, place) in enumerate(listed):
            if now - used > MAX_AGE or index >= MAX_ENTRIES:
                shutil.rmtree(place, ignore_errors=True)
            else:
                entries.append((used, place))
    entries.sort(reverse=True)
    total = 0
    for used, place in entries:
        try:
            size = sum(p.stat().st_size for p in place.rglob('*') if p.is_file())
        except OSError:
            continue  # removed by another export's trim
        if total + size > MAX_BYTES and place != keep:
            shutil.rmtree(place, ignore_errors=True)
        else:
            total += size
