"""Module reuse for the parallel check suite (docs/build.md#module-reuse).

A test module that passed is recorded with everything it was seen to depend on; a later suite skips it only when
every one of those inputs is unchanged. Failures are never recorded, and a module whose inputs cannot all be seen is
keyed on the whole checkout:

- The context: this record's format, the checkout's path, the kind of run (public or native), Python (version and
  interpreter), the platform, every Python file of the test folder (each module's process imports them all), the
  environment (fixture paths by their contents), the compilers and other programs found on PATH (a compiler driver
  also by its own report: its -v output and the assembler, linker and runtime library it resolves; a report that
  cannot be read in full turns reuse and recording off for the run), and the simulator install the tests use.
  Another context never sees this one's records.
- The paths: the name of every file and folder in the checkout (a test may only ask whether a file exists, which
  Python does not report), outside .git, __pycache__, local/checks and node_modules (whose lock file stands for it).
- What the module's own Python process read (each file's contents when it first read it, and each folder it listed),
  traced with an audit hook (sys.addaudithook) from before it imports the tests.
- A module that starts any program (a compiler, Node, git, another Python) cannot be traced into that program: it is
  also keyed on the contents of every file of the checkout (as for the paths, but with ignored files such as
  local/toolchain too) and on git's view of it (HEAD's and the index's files, the base tree, git's settings except
  other branches': every worktree shares those, and making a branch anywhere would change them). Only the contents
  of docs/ and of the Markdown files at the root are left out: no program the tests start reads them
  (test_check_cache guards it), and a module whose Python reads one is keyed on it.
- A module that reaches the network, or whose trace failed, is never recorded; nor are the package tests
  (checks.PACKAGE_TESTS), which always run on the package in hand.

Passes are held until the suite ends and written only if the context (every compiler driver asked again), the
paths, the contents and git's view are then what they were when it began: an edit during the run records nothing.

Records live outside the checkout (OPXY_CHECK_CACHE, or the user's local app data), expire after MAX_AGE, and are
capped per module and in total.
"""
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
FORMAT = 2  # Domain-qualified SDK paths and generated dependencies.
MAX_AGE = 21 * 24 * 3600
PER_MODULE = 4
MAX_BYTES = 128 << 20
# The simulator install the stock-code tests run (tests/test_floor_hooks.py CCES).
CCES = r'C:/Analog Devices/CrossCore Embedded Studio 2.12.1'
# Programs the tests or the tools they start may run by name: each is keyed by the file PATH finds.
PROGRAMS = ('g++', 'gcc', 'c++', 'cc', 'clang++', 'clang', 'wasm-ld', 'ld.lld', 'llvm-ar', 'llvm-objcopy', 'node',
            'npm', 'git', 'python', 'python3', 'make', 'cmake', 'ninja')
# A compiler driver (gcc, g++, cc, c++, clang, clang++, optionally target-prefixed or versioned) is keyed by what it
# reports too: an MSYS2 or LLVM binutils or runtime update changes the tools behind an unchanged driver binary.
DRIVER = re.compile(r'(^|-)(g\+\+|gcc|c\+\+|cc|clang\+\+|clang)(-[0-9.]+)?(\.exe)?$', re.IGNORECASE)
DRIVER_QUERIES = (('-v',), ('-print-prog-name=as',), ('-print-prog-name=ld',), ('-print-libgcc-file-name',))
# A clang driver that finds no libgcc reports its own runtime library instead.
COMPILER_RT_QUERY = ('--rtlib=compiler-rt', '-print-libgcc-file-name')
QUERY_TIMEOUT = 60
# Each driver's report, by its path and contents, for one snapshot (Cache.snapshot clears it: at the start of a
# suite and again at its end, so a tool changed during the run is seen).
IDENTITIES = {}
IDENTITIES_LOCK = threading.Lock()
# Variables whose values change between shells and terminal or agent sessions without changing what a test sees.
VOLATILE = ('_', 'OLDPWD', 'PWD', 'SHLVL', 'PS1', 'PS2', 'PROMPT')
VOLATILE_PATTERN = re.compile(r'SESSION|SOCKET|TOKEN|THREAD_ID|CALL_ID|NOTES|(^|_)PID$', re.IGNORECASE)
# Fixtures only the package tests read (checks.PACKAGE_TESTS, test_checks PackageTests): never in the context.
PACKAGE_VARIABLES = ('OPXY_TEST_NATIVE_PACKAGE', 'OPXY_TEST_NATIVE_ELF')
SKIPPED_FOLDERS = ('.git', 'local/checks', 'node_modules')
SPAWNING = ('subprocess.Popen', '_winapi.CreateProcess', 'os.system', 'os.posix_spawn', 'os.spawn', 'os.exec',
            'os.startfile', 'os.fork', 'os.forkpty', 'ctypes.dlopen', 'sqlite3.connect')
LOOPBACK = ('localhost', '127.0.0.1', '::1', '', '0.0.0.0', None)


def home():
    if os.environ.get('OPXY_CHECK_CACHE'):
        return Path(os.environ['OPXY_CHECK_CACHE'])
    if os.environ.get('LOCALAPPDATA'):
        return Path(os.environ['LOCALAPPDATA']) / 'OPXY-SDK/check-cache'
    return Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'opxy-sdk/check-cache'


def digest_text(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, default=str).encode('utf-8')).hexdigest()


def file_state(path):
    """A file's contents' SHA-256, 'folder', or 'absent'."""
    try:
        digest = hashlib.sha256()
        with open(path, 'rb') as data:
            for block in iter(lambda: data.read(1 << 20), b''):
                digest.update(block)
        return digest.hexdigest()
    except IsADirectoryError:
        return 'folder'
    except PermissionError:
        return 'folder' if os.path.isdir(path) else 'unreadable'
    except (FileNotFoundError, NotADirectoryError):
        return 'absent'
    except OSError as error:
        return f'unreadable {error.errno}'


def listing_state(path):
    """A digest of a folder's names, but for Python's own __pycache__ (made as modules are first imported)."""
    try:
        names = sorted(name for name in os.listdir(path) if name != '__pycache__')
        return hashlib.sha256('\0'.join(names).encode('utf-8')).hexdigest()
    except FileNotFoundError:
        return 'absent'
    except OSError as error:
        return f'unreadable {error.errno}'


def folder_contents(folder, stat_only=False):
    """Every file's relative path and contents (or, stat_only, size and time) under folder, links followed."""
    folder, digest, seen = os.path.realpath(folder), hashlib.sha256(), set()
    if not os.path.isdir(folder):
        return file_state(folder)
    for top, directories, names in os.walk(folder, followlinks=True):
        directories[:] = sorted(d for d in directories if d != '__pycache__')  # Python's own, from the sources
        real = os.path.realpath(top)
        if real in seen:
            directories[:] = []
            continue
        seen.add(real)
        for name in sorted(names):
            path = os.path.join(top, name)
            if stat_only:
                try:
                    info = os.stat(path)
                    state = f'{info.st_size}:{info.st_mtime_ns}'
                except OSError:
                    state = 'unreadable'
            else:
                state = file_state(path)
            digest.update(f'{os.path.relpath(path, folder)}\0{state}\n'.encode('utf-8'))
    return digest.hexdigest()


def query(driver, arguments, path):
    """Starts the driver with each set of arguments at once; returns each one's [code, output]."""
    env = dict(os.environ, **({'PATH': path} if path is not None else {}))
    started = []
    for extra in arguments:
        try:
            started.append(subprocess.Popen([driver, *extra], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                            stderr=subprocess.STDOUT, env=env, errors='replace', text=True))
        except OSError as error:
            started.append(error)
    results = []
    for process in started:
        if isinstance(process, OSError):
            results.append([None, f'not started: {type(process).__name__}'])
            continue
        try:
            output, _ = process.communicate(timeout=QUERY_TIMEOUT)
            results.append([process.returncode, output])
        except subprocess.TimeoutExpired:
            process.kill()
            process.communicate()
            results.append([None, 'timed out'])
    return results


class DriverUnreadable(Exception):
    """A compiler driver's report could not be read in full: no record can stand for its tools, so the suite runs
    every module and records none (checks.suite_cache, Cache.commit)."""


def resolved_tool(printed, driver, path):
    """[path, state] of a tool the driver printed: a path, or a bare name it would look up itself (its own folder,
    then PATH), or None when neither has it."""
    printed = printed.strip().splitlines()[-1].strip() if printed.strip() else ''
    if not printed:
        return None
    if os.path.isfile(printed):
        return [printed, file_state(printed)]
    search = os.pathsep.join(filter(None, (os.path.dirname(driver), path if path is not None else
                                           os.environ.get('PATH'))))
    found = shutil.which(printed, path=search)
    if not found and os.path.dirname(printed):  # a path printed without its extension (clang on Windows)
        found = shutil.which(os.path.basename(printed), path=os.path.dirname(printed))
    return [found, file_state(found)] if found else None


def driver_identity(driver, path):
    """A compiler driver as its runs see it: its -v report, and the assembler, linker and runtime library it
    resolves (each by contents). Queried once per driver per snapshot, a failure too. Raises DriverUnreadable when a query fails
    or a tool cannot be found: a constant stand-in would hide a change to it. A clang driver's assembler is built
    in when none is found (the driver's own contents key it), and its runtime is compiler-rt when it finds no
    libgcc."""
    key = (driver, file_state(driver), path)
    with IDENTITIES_LOCK:
        if key in IDENTITIES:
            known = IDENTITIES[key]
            if isinstance(known, DriverUnreadable):  # asked before in this snapshot: the same answer
                raise DriverUnreadable(str(known))
            return known
    try:
        identity = _driver_identity(driver, path)
    except DriverUnreadable as error:
        with IDENTITIES_LOCK:
            IDENTITIES[key] = error
        raise
    with IDENTITIES_LOCK:
        IDENTITIES[key] = identity
    return identity


def _driver_identity(driver, path):
    answers = dict(zip(('version', 'assembler', 'linker', 'runtime'), query(driver, DRIVER_QUERIES, path)))
    for part, (code, output) in answers.items():
        if code != 0:
            raise DriverUnreadable(f'{driver} could not report its {part} (code {code}: {output.strip()[-200:]})')
    clang = 'clang version' in answers['version'][1]
    identity = dict(version=answers['version'][1])
    for part in ('assembler', 'linker', 'runtime'):
        identity[part] = resolved_tool(answers[part][1], driver, path)
        if identity[part] is None and clang and part == 'assembler':
            identity[part] = 'built in'
        elif identity[part] is None and clang and part == 'runtime':
            (code, output), = query(driver, (COMPILER_RT_QUERY,), path)
            identity[part] = resolved_tool(output, driver, path) if code == 0 else None
        if identity[part] is None:
            raise DriverUnreadable(f'{driver} reports a {part} that cannot be found '
                                   f'({answers[part][1].strip()[-200:]!r})')
    return identity


def program(name, path, driver=None):
    """The file PATH finds for name, by contents; a compiler driver (by name, or driver=True) also by its report."""
    found = shutil.which(name, path=path)
    if not found:
        return None
    if driver or (driver is None and DRIVER.search(os.path.basename(found))):
        return [found, file_state(found), driver_identity(found, path)]
    return [found, file_state(found)]


def environment_facts(env):
    """The environment as a test sees it: fixture paths by contents, commands by the file they run."""
    facts = {}
    for name, value in sorted(env.items()):
        if name in VOLATILE or VOLATILE_PATTERN.search(name):
            continue
        if name in PACKAGE_VARIABLES:
            facts[name] = 'set'
        elif name == 'OPXY_TEST_CCES':
            facts[name] = folder_contents(value, stat_only=True)
        elif name.startswith('OPXY_') and value and os.path.exists(value):
            facts[name] = folder_contents(value)
        elif name.startswith('OPXY_') and value:
            # A command: the host compiler (OPXY_TEST_HOST_CXX) by its report too.
            facts[name] = [value, program(value, env.get('PATH'), driver=True if name.endswith('_CXX') else None)]
        else:
            facts[name] = value
    return facts


def context_facts(kind, start, env, cces=None):
    return dict(format=FORMAT, kind=kind, root=str(ROOT), python=sys.version, executable=sys.executable,
                interpreter=file_state(sys.executable), platform=platform.platform(), machine=platform.machine(),
                tests={p.name: file_state(p) for p in sorted(Path(start).glob('*.py'))},
                environment=environment_facts(env),
                programs={name: program(name, env.get('PATH')) for name in PROGRAMS},
                cces=folder_contents(env.get('OPXY_TEST_CCES') or cces or CCES, stat_only=True))


def contents_left_out(relative):
    """Files whose contents no program the tests start reads (test_check_cache): only their names count."""
    return relative.startswith('docs/') or ('/' not in relative and relative.endswith('.md'))


def checkout_facts(root=ROOT):
    """(paths, contents): a digest of every file and folder name in the checkout, and one of those names with every
    file's contents, but for the skipped folders and the contents left out."""
    paths, contents, seen = hashlib.sha256(), hashlib.sha256(), set()
    for top, directories, names in os.walk(root, followlinks=True):
        relative_top = os.path.relpath(top, root).replace(os.sep, '/')
        relative_top = '' if relative_top == '.' else relative_top + '/'
        real = os.path.realpath(top)
        if real in seen:
            directories[:] = []
            continue
        seen.add(real)
        directories[:] = sorted(d for d in directories
                                if d != '__pycache__' and relative_top + d not in SKIPPED_FOLDERS)
        for d in directories:
            paths.update(f'{relative_top}{d}/\n'.encode('utf-8'))
            contents.update(f'{relative_top}{d}/\n'.encode('utf-8'))
        for name in sorted(names):
            relative = relative_top + name
            if relative == '.git':
                continue
            paths.update(f'{relative}\n'.encode('utf-8'))
            state = 'left out' if contents_left_out(relative) else file_state(os.path.join(top, name))
            contents.update(f'{relative}\0{state}\n'.encode('utf-8'))
    lock = file_state(os.path.join(root, 'node_modules/.package-lock.json'))
    paths.update(f'node_modules\0{lock}\n'.encode('utf-8'))
    contents.update(f'node_modules\0{lock}\n'.encode('utf-8'))
    return paths.hexdigest(), contents.hexdigest()


def git_facts(env, root=ROOT):
    """Git's view of the checkout: HEAD's and the index's files, the base tree the history tests compare with
    (checks.BASE_REF) and git's settings. The ids of the files whose contents are left out are left out too."""
    def git(*arguments):
        result = subprocess.run(['git', *arguments], cwd=root, capture_output=True, errors='replace', text=True,
                                timeout=120)
        return [result.returncode, result.stdout]

    def files(lines):
        kept = []
        for line in lines.splitlines():
            info, _tab, path = line.partition('\t')
            kept.append(path if contents_left_out(path) else line)
        return hashlib.sha256('\n'.join(kept).encode('utf-8')).hexdigest()

    try:
        from .checks import BASE_REF
        base = git('merge-base', 'HEAD', env.get('OPXY_TEST_BASE_REF') or BASE_REF)[1].strip()
        return dict(head=files(git('ls-tree', '-r', 'HEAD')[1]), index=files(git('ls-files', '-s')[1]),
                    base=files(git('ls-tree', '-r', base)[1]) if base else 'none',
                    settings=checkout_settings(git('config', '--list', '-z')[1],
                                               git('symbolic-ref', '-q', 'HEAD')[1].strip()))
    except (OSError, subprocess.SubprocessError) as error:
        return f'unreadable: {error}'


def checkout_settings(listed, head):
    """git config --list -z as this checkout sees it: without other branches' settings (branch.<name>.<key>), which
    every worktree of the repository shares and which change whenever any of them makes a branch. The checked-out
    branch's (head: refs/heads/<name>) and the branch section's own (branch.<key>, such as branch.autoSetupMerge)
    stay."""
    own = 'branch.' + head[len('refs/heads/'):] + '.' if head.startswith('refs/heads/') else None

    def kept(entry):
        name = entry.partition('\n')[0]  # git prints the section and key in lower case, the branch name as it is
        if not name.startswith('branch.') or name.count('.') == 1:
            return True
        return bool(own) and name.startswith(own) and '.' not in name[len(own):]
    return '\0'.join(entry for entry in listed.split('\0') if kept(entry))


class Trace:
    """What one module's process reads, lists and starts, from an audit hook (module_process)."""

    def __init__(self, root=ROOT):
        import tempfile
        self.root = os.path.normcase(os.path.realpath(root))
        self.ignored = {os.path.normcase(os.path.realpath(p)) for p in
                        (tempfile.gettempdir(), sys.prefix, sys.base_prefix, sys.exec_prefix, sys.base_exec_prefix)}
        self.files, self.folders, self.written = {}, {}, set()
        self.spawns, self.refusals = set(), set()
        self.local = threading.local()

    def place(self, path):
        """The path's normalised form, or None when it is not an input: Python's own files, temporary files."""
        if isinstance(path, int) or path is None:
            return None
        path = os.fsdecode(os.fspath(path))
        path = os.path.normcase(os.path.realpath(path))
        if path == self.root or path.startswith(self.root + os.sep):
            parts = path.split(os.sep)
            if '__pycache__' in parts:  # the source it was compiled from
                head = os.sep.join(parts[:parts.index('__pycache__')])
                path = os.path.join(head, parts[-1].split('.')[0] + '.py')
            return path
        for ignored in self.ignored:
            if path == ignored or path.startswith(ignored + os.sep):
                return None
        return path

    def read(self, path):
        path = self.place(path)
        if path and path not in self.files and path not in self.written:
            self.files[path] = file_state(path)

    def write(self, path):
        path = self.place(path)
        if path:
            self.written.add(path)

    def hook(self, event, args):
        if getattr(self.local, 'busy', False):
            return
        self.local.busy = True
        try:
            if event == 'open':
                path, mode, flags = (tuple(args) + (None, None))[:3]
                if isinstance(mode, str):
                    writes = any(c in mode for c in 'wax+')
                else:
                    writes = bool((flags or 0) & (os.O_WRONLY | os.O_RDWR | os.O_APPEND | os.O_CREAT | os.O_TRUNC))
                (self.write if writes else self.read)(path)
            elif event in ('os.listdir', 'os.scandir'):
                path = self.place(args[0] if args and args[0] is not None else os.getcwd())
                if path and path not in self.folders:
                    self.folders[path] = listing_state(path)
            elif event == 'shutil.copyfile':
                self.read(args[0])
                self.write(args[1])
            elif event in ('os.rename', 'os.replace', 'os.link', 'os.symlink'):
                self.write(args[1])
            elif event in ('os.remove', 'os.truncate'):
                self.write(args[0])
            elif event in SPAWNING or event.startswith(('os.exec', 'os.spawn')):
                self.spawns.add(event)
            elif event in ('socket.getaddrinfo', 'socket.gethostbyname', 'socket.gethostbyname_ex'):
                if args and args[0] not in LOOPBACK:
                    self.refusals.add(f'{event} {args[0]}')
            elif event in ('socket.connect', 'socket.sendto'):
                address = args[1] if len(args) > 1 else None
                host = address[0] if isinstance(address, tuple) and address else address
                if not isinstance(host, str) or host not in LOOPBACK:
                    self.refusals.add(f'{event} {address}')
            elif event == 'urllib.Request':
                self.refusals.add(f'{event} {args[0] if args else ""}')
        except Exception as error:  # a trace that may be incomplete records nothing
            self.refusals.add(f'trace failed at {event}: {type(error).__name__}: {error}')
        finally:
            self.local.busy = False

    def start(self):
        sys.addaudithook(self.hook)
        return self

    def report(self):
        self.local.busy = True  # the hook stays installed: nothing below is traced
        for module in list(sys.modules.values()):
            source = getattr(module, '__file__', None)
            if source:
                path = self.place(source)
                if path and path not in self.files:
                    self.files[path] = file_state(path)
        return dict(files=dict(self.files), folders=dict(self.folders), spawns=sorted(self.spawns),
                    refusals=sorted(self.refusals))


class Cache:
    """The records of one kind of run for one test folder (start) and environment."""

    def __init__(self, kind, start, env, folder=None, root=ROOT):
        self.folder, self.start, self.env = Path(folder or home()), Path(start), dict(env)
        self.kind, self.root, self.cces = kind, root, CCES
        began = time.monotonic()
        self.context, self.paths, self.contents, self.git = self.snapshot()
        self.place = self.folder / self.context[:24]
        self.states, self.listings = {}, {}
        self.held, self.held_lock = {}, threading.Lock()
        self.seconds = time.monotonic() - began

    def snapshot(self):
        """(context, paths, contents, git): the run's state, as records are keyed on it. Every compiler driver is
        asked again, so a tool changed since the last snapshot is seen."""
        with IDENTITIES_LOCK:
            IDENTITIES.clear()
        context = digest_text(context_facts(self.kind, self.start, self.env, self.cces))
        paths, contents = checkout_facts(self.root)
        return context, paths, contents, digest_text(git_facts(self.env, self.root))

    def state(self, path):
        if path not in self.states:
            self.states[path] = file_state(path)
        return self.states[path]

    def listing(self, path):
        if path not in self.listings:
            self.listings[path] = listing_state(path)
        return self.listings[path]

    def matches(self, entry):
        if entry.get('format') != FORMAT or entry.get('paths') != self.paths:
            return False
        if entry.get('spawns') and (entry.get('contents') != self.contents or entry.get('git') != self.git):
            return False
        return (all(self.state(p) == s for p, s in entry['files'].items()) and
                all(self.listing(p) == s for p, s in entry['folders'].items()))

    def lookup(self, name):
        """The record of an earlier pass of the module with these same inputs, or None."""
        try:
            entries = sorted((self.place / name).glob('*.json'), key=lambda p: -p.stat().st_mtime)
        except OSError:
            return None
        for path in entries:
            try:
                entry = json.loads(path.read_text(encoding='utf-8'))
                if time.time() - path.stat().st_mtime < MAX_AGE and self.matches(entry):
                    os.utime(path)  # the newest used is the last pruned
                    return entry
            except (OSError, ValueError, KeyError, TypeError, AttributeError):
                continue
        return None

    def store(self, name, result, trace):
        """Holds a module's pass for commit. Returns why it will not be recorded, or None."""
        if not result.get('ok') or result.get('cut'):
            return 'it did not pass'
        if trace is None:
            return 'it was not traced'
        if trace['refusals']:
            return 'its inputs could not all be seen: ' + '; '.join(trace['refusals'][:3])
        entry = dict(format=FORMAT, module=name, paths=self.paths, files=trace['files'], folders=trace['folders'],
                     spawns=trace['spawns'], run=result['run'], skipped=result['skipped'],
                     seconds=round(result['seconds'], 1))
        if trace['spawns']:
            entry.update(contents=self.contents, git=self.git)
        with self.held_lock:
            self.held[name] = entry
        return None

    def commit(self):
        """Writes the held passes if the state is still the one the suite began in; otherwise none. Returns
        {module: why it was not recorded}."""
        with self.held_lock:
            held, self.held = self.held, {}
        if not held:
            return {}
        try:
            now = self.snapshot()
        except Exception as error:  # an unreadable state cannot vouch for the passes
            now, changed = None, f'the inputs could not be read again ({type(error).__name__}: {error})'
        else:
            changed = None if now == (self.context, self.paths, self.contents, self.git) else \
                'the checkout, environment or tools changed during the run'
        if changed:
            return {name: changed for name in held}
        unwritten = {}
        for name, entry in sorted(held.items()):
            why = self.write(name, entry)
            if why:
                unwritten[name] = why
        return unwritten

    def write(self, name, entry):
        text = json.dumps(entry, sort_keys=True)
        path = self.place / name / (hashlib.sha256(text.encode('utf-8')).hexdigest()[:24] + '.json')
        partial = path.with_name(f'{path.name}.{os.getpid()}.{threading.get_ident()}.tmp')
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            partial.write_text(text, encoding='utf-8')
            os.replace(partial, path)
        except OSError as error:
            try:
                partial.unlink(missing_ok=True)
            except OSError:
                pass
            return f'the record could not be written ({error})'
        return None

    def prune(self):
        prune(self.folder)


def prune(folder):
    """Removes records older than MAX_AGE, all but the newest PER_MODULE of each module, then the oldest until the
    records fit MAX_BYTES. A record removed only costs a module a rerun."""
    now, kept = time.time(), []
    try:
        modules = [m for c in Path(folder).iterdir() if c.is_dir() for m in c.iterdir() if m.is_dir()]
    except OSError:
        return
    for module in modules:
        try:
            entries = sorted(((p.stat().st_mtime, p.stat().st_size, p) for p in module.iterdir()), reverse=True)
        except OSError:
            continue
        for index, (when, size, path) in enumerate(entries):
            stale = path.suffix != '.json' and now - when > 3600  # a write that never finished
            if stale or (path.suffix == '.json' and (now - when > MAX_AGE or index >= PER_MODULE)):
                try:
                    path.unlink()
                except OSError:
                    pass
            elif path.suffix == '.json':
                kept.append((when, size, path))
    total = sum(size for _when, size, _path in kept)
    for when, size, path in sorted(kept):
        if total <= MAX_BYTES:
            break
        try:
            path.unlink()
            total -= size
        except OSError:
            pass
    for module in modules:
        for empty in (module, module.parent):
            try:
                empty.rmdir()
            except OSError:
                pass
