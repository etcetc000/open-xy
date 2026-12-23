"""Compiled units kept between builds (docs/build.md#kept-units).

With OPXY_BUILD_CACHE naming a folder, each firmware C++ unit native.compile_cxx compiles is kept there under a key of
everything that decides its files, and a later compile with the same key copies the kept files instead of compiling.
Without the variable nothing is kept or read: every build compiles every unit, as before.

The key:
- this format;
- the compiler: every reviewed compiler file (profiles/toolchains.json) under the driver's folder, by contents. A
  driver outside such a folder, or one whose files differ from the review, compiles without the cache;
- the assembler, by contents;
- the driver's arguments but for the output path, which names no byte of the output: flags, defines, include folders
  and the source as passed;
- the hot functions the unit's sections are renamed for (native.mark_hot_functions), when it has them;
- the unit as the preprocessor sees it: the driver with the same arguments and -E, in the same folder. That text holds
  every header the unit includes, by contents and path, every macro, and every __FILE__ it expands;
- the environment variables GCC reads that could change its programs or output (ENVIRONMENT).

Kept per unit: the object, its assembly, its stack-usage file (-fstack-usage) and, for a unit with hot functions, the
names the assembly defines. An entry is written whole in a temporary folder and renamed into place, so a build stopped
part way keeps every unit it finished, and two builds at once write each key once.

Bounded (trim): entries unused for MAX_AGE go first, then the least recently used until at most MAX_ENTRIES entries and
MAX_BYTES remain; OPXY_BUILD_CACHE_MAX_BYTES, _MAX_ENTRIES and _MAX_DAYS override them. Each process that used the cache
trims it as it exits; temporary folders an hour old (a stopped build's) go then too.

A package's verification (native.verification, verifying) compiles again every unit this build compiled and every
kept unit no earlier verification proved, and compares the package byte for byte; a match marks those entries proven,
so later verifications take them instead of compiling them again.
"""
import atexit
import contextlib
import hashlib
import json
import os
from pathlib import Path
import pickle
import re
import shutil
import subprocess
import threading
import time

from .pipeline import ROOT, hidden_process, host_pins

VARIABLE = 'OPXY_BUILD_CACHE'
FORMAT = 2  # Domain-qualified SDK paths and generated dependencies.
MAX_BYTES = 4 << 30
MAX_ENTRIES = 200000
MAX_AGE = 30 * 24 * 3600
# A temporary entry folder this old belongs to a build that stopped.
STALE = 3600
# What GCC's driver reads from the environment that could change which programs it runs or what they write.
ENVIRONMENT = ('GCC_EXEC_PREFIX', 'COMPILER_PATH', 'LIBRARY_PATH', 'GCC_COMPARE_DEBUG', 'DEPENDENCIES_OUTPUT',
               'SUNPRO_DEPENDENCIES', 'SOURCE_DATE_EPOCH', 'CPATH', 'CPLUS_INCLUDE_PATH', 'C_INCLUDE_PATH')
# Each kept file: its suffix beside the object.
KEPT = ('.o', '.s', '.su')

_lock = threading.Lock()
# Callables told of each unit's preprocessed text (command, folder, text), such as a kit export's trace
# (kit_reuse.Trace.preprocessed), which reads the unit's headers from it instead of asking the driver again.
observers = []
_identities = {}
_used = set()


def folder():
    """The cache folder, or None when caching is off."""
    value = os.environ.get(VARIABLE)
    if not value:
        return None
    return Path(value)


class Verifying:
    """A package verification's rebuild (verifying): the units it compiled again, those it took from entries an
    earlier verification proved, and the entries it found equal to its own fresh compile (matched)."""

    def __init__(self):
        self.compiled, self.skipped, self.matched = set(), set(), {}

    def passed(self):
        """The rebuild matched the package: each entry found equal to this rebuild's fresh compile is marked proven
        (VERIFIED, holding its meta.json's sha256), so later verifications take it instead of compiling it again.
        Returns (compiled, skipped) counts."""
        for key, digest in self.matched.items():
            place = folder_of_key(key)
            try:
                if hashlib.sha256((place / 'meta.json').read_bytes()).hexdigest() == digest:
                    (place / VERIFIED).write_text(digest, encoding='utf-8')  # still the entry keep() compared
            except (OSError, TypeError):
                pass
        return len(self.compiled), len(self.skipped)


VERIFIED = 'verified'
_verifying = None


def folder_of_key(key):
    value = os.environ.get(VARIABLE)
    return Path(value) / key[:2] / key if value else None


def proven(place):
    """Whether an earlier verification proved the entry at `place` as it is now (VERIFIED names its meta.json)."""
    try:
        return (place / VERIFIED).read_text(encoding='utf-8') == \
            hashlib.sha256((place / 'meta.json').read_bytes()).hexdigest()
    except OSError:
        return False


@contextlib.contextmanager
def verifying():
    """A package verification's rebuild: a unit is taken from the cache only when an earlier verification proved its
    entry as it is now (proven); every other unit is compiled again, and its fresh files must equal its entry's (or
    become a new entry), so the comparison that follows proves them. One at a time. Yields the Verifying tally."""
    global _verifying
    tally = Verifying()
    with _lock:
        if _verifying is not None:
            raise ValueError('One package verification at a time uses the kept units')
        _verifying = tally
    try:
        yield tally
    finally:
        with _lock:
            _verifying = None


def file_digest(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as data:
        for block in iter(lambda: data.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def _stat(path):
    info = os.stat(path)
    return info.st_size, info.st_mtime_ns


def file_identity(path):
    """Reuse a file digest only after the file system can distinguish a later write."""
    path = os.path.realpath(path)
    stamp = _stat(path)
    # Two same-size writes can share a timestamp. As in Reads.record, allow
    # one second for coarse file clocks before remembering the digest.
    if stamp[1] >= time.time_ns() - 1_000_000_000:
        return file_digest(path)
    with _lock:
        known = _identities.get(('file', path))
        if known and known[0] == stamp:
            return known[1]
    value = file_digest(path)
    with _lock:
        _identities[('file', path)] = (stamp, value)
    return value


def compiler_identity(cxx):
    """The reviewed compiler files under the driver's folder, by contents; None when the driver is not in such a
    folder or a file differs from its review (such a compile does not use the cache)."""
    try:
        pins, _suffix = host_pins('compiler')
        root = Path(os.path.realpath(cxx)).parents[1]
        found = {}
        for relative, expected in sorted(pins.items()):
            path = root / relative
            if not path.is_file() or file_identity(path) != expected:
                return None
            found[relative] = expected
        if not any(os.path.realpath(root / r) == os.path.realpath(cxx) for r in pins):
            return None
        return found
    except (ValueError, OSError, IndexError):
        return None


# A preprocessor's line marker: the file the lines after it come from.
MARKER = re.compile(rb'^# \d+ "((?:[^"\\]|\\.)*)"', re.MULTILINE)
# Windows compilers print paths in the ANSI code page.
MARKER_ENCODING = __import__('locale').getencoding()
# What a unit's compile writes beside its object (KEPT, and the object's own rewrites): never a file it includes, so
# left out of a folder's names (Reads), where units of one folder compile side by side.
WRITTEN = ('.o', '.s', '.su', '.tmp')
# The checkout's folders a unit never includes from: ignored outputs, tools and caches (kit_reuse.SKIPPED and local/).
ROOT_SKIPPED = ('.git', 'local', 'node_modules')


def preprocessed_files(text, cwd):
    """Every file a unit's preprocessed text names in its line markers (each file it read), as absolute paths."""
    found = []
    for name in dict.fromkeys(MARKER.findall(text)):
        name = os.fsdecode(re.sub(rb'\\(.)', rb'\1', name)) if os.name != 'nt' else \
            re.sub(rb'\\(.)', rb'\1', name).decode(MARKER_ENCODING, 'replace')
        if not name.startswith('<'):
            found.append(os.path.normpath(name if os.path.isabs(name) else os.path.join(cwd, name)))
    return found


def names_digest(folder, skipped=(), written=False):
    """A digest of every file and folder name under folder (links followed), outside the skipped relative folders,
    __pycache__ and .git; with `written`, without the files a compile writes (WRITTEN)."""
    digest, seen = hashlib.sha256(), set()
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
            if not (written and name.endswith(WRITTEN)):
                digest.update(f'{relative}{name}\n'.encode('utf-8'))
    return digest.hexdigest()


_names = {}


def folder_names(path, cwd):
    """names_digest of a folder a unit's includes are looked up in: the checkout outside ROOT_SKIPPED, the unit's own
    folder (a generated source's, where its build writes) without WRITTEN files, any other folder whole. Each folder
    but the unit's own is listed once per process: a kept unit's reads are checked against the tree the build began
    with, and the build's provenance check refuses sources that change while it runs."""
    real = os.path.normcase(os.path.realpath(path))
    if real == os.path.normcase(os.path.realpath(cwd)) and real != os.path.normcase(os.path.realpath(ROOT)):
        return names_digest(real, written=True)
    with _lock:
        if real in _names:
            return _names[real]
    value = names_digest(real, ROOT_SKIPPED if real == os.path.normcase(os.path.realpath(ROOT)) else ())
    with _lock:
        _names[real] = value
    return value


# Callables told of the files a unit read when its reads, not its preprocessed text, gave its key (Reads.key): (cwd,
# [absolute paths]), such as a kit export's trace (kit_reuse.Trace.read_through).
read_observers = []
READS = 'reads'


class Reads:
    """What gave a unit's key last time (as ccache's direct mode): every file its preprocessed text named, by contents,
    and the names in every folder its includes could be found in (its -I folders, its own folder and each read file's
    folder), which a new file shadowing an included one changes. While all are unchanged its preprocessed text is too,
    so its key is the one recorded, and the preprocessor need not run. Kept under the cache's READS folder by the
    unit's facts but its text (Unit)."""

    def __init__(self, cache, facts, cwd, flags, toolchain=None):
        self.cwd = os.path.realpath(cwd)
        self.includes = [f[2:] for f in (str(f) for f in flags) if f.startswith('-I') and len(f) > 2]
        # Where the compiler is, too: its unpinned headers and include folders are read by their recorded paths.
        name = hashlib.sha256(json.dumps(dict(facts, own_folder=self.cwd == os.path.realpath(ROOT),
                                              toolchain=toolchain),
                                         sort_keys=True).encode('utf-8')).hexdigest()
        self.path = Path(cache) / READS / name[:2] / (name + '.json')

    def place(self, path):
        """A read file as recorded: relative to the unit's folder when in it (a generated source's folder moves)."""
        try:
            relative = os.path.relpath(path, self.cwd)
        except ValueError:  # another drive
            return path
        return relative.replace(os.sep, '/') if not relative.startswith('..') and not os.path.isabs(relative) else path

    def resolve(self, name):
        return os.path.normpath(os.path.join(self.cwd, name))

    def folders(self, files):
        return sorted({self.cwd, *self.includes, *(os.path.dirname(f) for f in files)},
                      key=lambda f: self.place(f))

    def names(self, files):
        return {self.place(f): folder_names(f, self.cwd) for f in self.folders(files) if os.path.isdir(f)}

    def key(self):
        """The recorded key when every read and folder is as recorded, else None."""
        try:
            record = json.loads(self.path.read_text(encoding='utf-8'))
            files = [self.resolve(name) for name in record['files']]
            if any(file_identity(f) != digest for f, digest in zip(files, record['files'].values())):
                return None
            if self.names(files) != record['names']:
                return None
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            return None
        try:
            os.utime(self.path)
        except OSError:
            pass
        for observe in list(read_observers):
            observe(self.cwd, files)
        return record['key']

    def record(self, key, files, began):
        """Records the key the preprocessor gave and the files it read, unless one changed after it began (the record
        would pair new contents with the old text's key). A failure to record never fails the build."""
        try:
            stamps = {f: os.stat(f).st_mtime for f in files}
            # A source edited as the build ran (a second of slack: some file systems keep coarse times); the unit's
            # own folder holds the build's generated sources, written just before.
            own = os.path.normcase(self.cwd) + os.sep if self.cwd != os.path.realpath(ROOT) else '\0'
            if any(t >= began - 1 and not os.path.normcase(f).startswith(own) for f, t in stamps.items()):
                return
            record = dict(key=key, files={self.place(f): file_identity(f) for f in files}, names=self.names(files))
            if any(os.stat(f).st_mtime != t for f, t in stamps.items()):
                return
            self.path.parent.mkdir(parents=True, exist_ok=True)
            partial = self.path.with_name(f'{self.path.name}.{os.getpid()}.{threading.get_ident()}.tmp')
            partial.write_text(json.dumps(record, sort_keys=True), encoding='utf-8')
            os.replace(partial, self.path)
        except (OSError, ValueError):
            pass


FACTS = 'facts'


def _fact(parts):
    cache = folder()
    if cache is None:
        return None
    name = hashlib.sha256(json.dumps([FORMAT, *parts]).encode('utf-8')).hexdigest()
    return cache / FACTS / name[:2] / name


def known(*parts):
    """Whether a check of a build's output (a JSON-able description naming what decides it: the checking tool's and
    the checked file's contents) passed before, as learn recorded. Always False with the cache off."""
    path = _fact(parts)
    try:
        if path is None or not path.is_file():
            return False
        os.utime(path)
        return True
    except OSError:
        return False


def learn(*parts):
    """Records that the check `parts` describe passed (known). A failure to record never fails the build."""
    path = _fact(parts)
    if path is None:
        return
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
    except OSError:
        pass


_tooling = []


def tooling_identity():
    """Every file of tooling/ by contents, read once per process: the code that computes a kept result (remembered)."""
    with _lock:
        if _tooling:
            return _tooling[0]
    digest = hashlib.sha256()
    for path in sorted((ROOT / 'tooling').rglob('*')):
        if path.is_file() and '__pycache__' not in path.parts:
            digest.update(f'{path.relative_to(ROOT).as_posix()}\0{file_digest(path)}\n'.encode('utf-8'))
    with _lock:
        _tooling[:] = [digest.hexdigest()]
    return _tooling[0]


_sdk = []


def sdk_identity():
    """The SDK as a kept result reads it, once per process: every file of sdk/ and tools/ by contents, and the
    checkout's names (a header that would shadow an included one)."""
    with _lock:
        if _sdk:
            return _sdk[0]
    files = [p for top in ('sdk', 'tools') for p in sorted((ROOT / top).rglob('*'))
             if p.is_file() and '__pycache__' not in p.parts]
    value = dict(files={p.relative_to(ROOT).as_posix(): file_identity(p) for p in files},
                 names=folder_names(ROOT, ROOT))
    with _lock:
        _sdk[:] = [value]
    return value


def machine_identity(m):
    """A machine's folder as a kept result reads it: every file by contents, by its name in the folder (not where
    the folder is), and every name in it."""
    return dict(files={p.relative_to(m.root).as_posix(): file_identity(p)
                       for p in sorted(Path(m.root).rglob('*'))
                       if p.is_file() and not {'.git', '__pycache__'} & set(p.relative_to(m.root).parts)},
                names=names_digest(m.root))


RESULT = 'result.pickle'


def remembered(facts, folder_, names, compute, stands=None):
    """compute()'s result, kept under a key of `facts` (JSON-able: everything but files that decides it), the tooling
    (tooling_identity) and the contents of each of `names`, files in `folder_` that compute reads, by their names in
    it; a later call with the same key returns the kept result instead (pickled: the cache folder is the user's own).
    With the cache off, compute() alone. Kept as a unit entry is (a folder under its key's shard), so trim bounds both
    alike. With `stands`, a kept result for which stands(result) is false is computed again and replaces it."""
    cache = folder()
    if cache is None:
        return compute()
    try:
        files = {name: file_identity(Path(folder_) / name) for name in sorted(set(names))}
    except OSError:
        return compute()
    key = hashlib.sha256(json.dumps(dict(format=FORMAT, kind='result', facts=facts, tooling=tooling_identity(),
                                         files=files), sort_keys=True).encode('utf-8')).hexdigest()
    place = cache / key[:2] / key
    try:
        meta = json.loads((place / 'meta.json').read_text(encoding='utf-8'))
        data = (place / RESULT).read_bytes()
        if meta.get('key') == key and meta.get('files', {}).get(RESULT) == hashlib.sha256(data).hexdigest():
            kept = pickle.loads(data)
            if stands is None or stands(kept):
                os.utime(place / 'meta.json')
                return kept
    except (OSError, ValueError, KeyError, TypeError, AttributeError, pickle.UnpicklingError, EOFError):
        pass
    # Damaged, or no longer standing: out of the way of the result computed below.
    stale = place.with_name(f'{key}.{os.getpid()}.{threading.get_ident()}.stale.tmp')
    try:
        os.rename(place, stale)
    except OSError:
        pass  # none kept (or another build moved it first)
    shutil.rmtree(stale, ignore_errors=True)
    result = compute()
    with _lock:
        if not _used:
            atexit.register(trim_used)
        _used.add(cache)
    partial = place.with_name(f'{key}.{os.getpid()}.{threading.get_ident()}.tmp')
    try:
        data = pickle.dumps(result)
        partial.mkdir(parents=True)
        (partial / RESULT).write_bytes(data)
        (partial / 'meta.json').write_text(json.dumps(dict(key=key, files={RESULT: hashlib.sha256(data).hexdigest()}),
                                                      sort_keys=True), encoding='utf-8')
        os.rename(partial, place)
    except (OSError, pickle.PicklingError, TypeError, AttributeError):
        pass  # kept by another build first, or not kept: the next one computes it again
    finally:
        shutil.rmtree(partial, ignore_errors=True)
    return result


class Unit:
    """One compile_cxx unit's place in the cache: its key, or none when the cache is off for it."""

    def __init__(self, cxx, assembler, flags, source, cwd, hot, recipe=''):
        self.key, self.place = None, None
        cache = folder()
        if cache is None:
            return
        compiler = compiler_identity(cxx)
        if compiler is None:
            return
        try:
            assembler_state = file_identity(assembler)
        except OSError:
            return
        facts = dict(format=FORMAT, compiler=compiler, driver=os.path.relpath(os.path.realpath(cxx),
                                                                              Path(os.path.realpath(cxx)).parents[1]),
                     assembler=assembler_state, recipe=recipe, flags=[str(f) for f in flags], source=str(source),
                     hot=list(hot) if hot is not None else None,
                     environment={name: os.environ.get(name) for name in ENVIRONMENT})
        # The unit's reads as an earlier compile listed them (Reads): its key without running the preprocessor.
        reads = Reads(cache, facts, cwd, flags, os.path.normcase(str(Path(os.path.realpath(cxx)).parents[1])))
        # A package's verification preprocesses every unit (verifying): its key never rests on recorded reads.
        self.key = reads.key() if _verifying is None else None
        if self.key is None:
            # The preprocessor's view of the unit, with the compile's own arguments.
            began = time.time()
            seen = subprocess.run([str(cxx), *flags, '-E', source], cwd=cwd, capture_output=True, timeout=300,
                                  **hidden_process())
            if seen.returncode != 0:
                return  # the compile itself reports it
            for observe in list(observers):
                observe([str(cxx), *flags, '-E', source], cwd, seen.stdout)
            self.key = hashlib.sha256(json.dumps(dict(facts, preprocessed=hashlib.sha256(seen.stdout).hexdigest()),
                                                 sort_keys=True).encode('utf-8')).hexdigest()
            reads.record(self.key, preprocessed_files(seen.stdout, cwd), began)
        self.place = cache / self.key[:2] / self.key
        with _lock:
            if not _used:
                atexit.register(trim_used)
            _used.add(cache)

    def restore(self, obj):
        """Copies a kept entry beside obj (its object, assembly and stack usage); returns (True, the hot names it
        found) or (False, None) when nothing is kept under the key."""
        if self.place is None:
            return False, None
        tally = _verifying
        if tally is not None and not proven(self.place):
            with _lock:
                tally.compiled.add(self.key)
            return False, None
        try:
            meta = json.loads((self.place / 'meta.json').read_text(encoding='utf-8'))
            if meta.get('key') != self.key:
                return False, None
            for suffix in KEPT:
                if meta['files'].get(suffix) is not None:
                    data = (self.place / ('unit' + suffix)).read_bytes()
                    if hashlib.sha256(data).hexdigest() != meta['files'][suffix]:
                        shutil.rmtree(self.place, ignore_errors=True)  # damaged: compiled and kept again
                        return False, None
            for suffix in KEPT:
                target = Path(obj).with_suffix(suffix)
                if meta['files'].get(suffix) is None:
                    target.unlink(missing_ok=True)
                else:
                    shutil.copyfile(self.place / ('unit' + suffix), target)
            os.utime(self.place / 'meta.json')  # the newest used is the last trimmed
            if tally is not None:
                with _lock:
                    tally.skipped.add(self.key)
        except (OSError, ValueError, KeyError, TypeError):
            return False, None
        found = meta.get('found')
        return True, (tuple(set(part) for part in found) if found is not None else None)

    def keep(self, obj, found=None):
        """Keeps the files a fresh compile wrote beside obj under the key; a failure to keep never fails the build.
        In a verification (verifying), an entry already under the key must hold exactly these files, else the
        verification fails: a kept unit differs from a fresh compile."""
        if self.place is None or (_verifying is None and self.place.exists()):
            return
        data, files = {}, {}
        for suffix in KEPT:
            source = Path(obj).with_suffix(suffix)
            if source.is_file():
                data[suffix] = source.read_bytes()
                if suffix == '.s' and (b'.incbin' in data[suffix] or b'.include' in data[suffix]):
                    return  # the assembler read a file the preprocessed text does not name: never kept
                files[suffix] = hashlib.sha256(data[suffix]).hexdigest()
            else:
                files[suffix] = None
        meta = dict(key=self.key, files=files, found=[sorted(part) for part in found] if found is not None else None)
        tally = _verifying
        if tally is not None:
            with _lock:
                tally.compiled.add(self.key)
        if self.place.exists():
            if tally is not None:
                try:
                    text = (self.place / 'meta.json').read_bytes()
                    kept = json.loads(text)
                except (OSError, ValueError):
                    return  # being removed (trim, a damaged entry): nothing to compare, nothing proven
                if kept != meta:
                    raise ValueError(f'A kept unit differs from a fresh compile of {Path(obj).name} ({self.place}); '
                                     'delete the kept units folder and build again')
                with _lock:
                    tally.matched[self.key] = hashlib.sha256(text).hexdigest()
            return
        partial = self.place.with_name(f'{self.key}.{os.getpid()}.{threading.get_ident()}.tmp')
        try:
            partial.mkdir(parents=True)
            for suffix, content in data.items():
                (partial / ('unit' + suffix)).write_bytes(content)
            text = json.dumps(meta, sort_keys=True).encode('utf-8')
            (partial / 'meta.json').write_bytes(text)
            os.rename(partial, self.place)
            if tally is not None:
                with _lock:
                    tally.matched[self.key] = hashlib.sha256(text).hexdigest()
        except OSError:
            pass  # another build kept it first, or the disk refused: the next build compiles it again
        finally:
            shutil.rmtree(partial, ignore_errors=True)


def limits():
    def number(name, default):
        value = os.environ.get(f'{VARIABLE}_{name}')
        return int(value) if value and value.isdigit() and int(value) > 0 else default
    return number('MAX_BYTES', MAX_BYTES), number('MAX_ENTRIES', MAX_ENTRIES), number('MAX_DAYS', MAX_AGE // 86400) * 86400


def entry_size(place):
    return sum(p.stat().st_size for p in place.iterdir() if p.is_file())


def trim(cache, max_bytes=None, max_entries=None, max_age=None, now=None):
    """Bounds the cache: removes stale temporary folders, entries unused for max_age, then the least recently used
    until at most max_entries and max_bytes remain. Returns (entries, bytes) kept."""
    default_bytes, default_entries, default_age = limits()
    max_bytes = default_bytes if max_bytes is None else max_bytes
    max_entries = default_entries if max_entries is None else max_entries
    max_age = default_age if max_age is None else max_age
    now = time.time() if now is None else now
    entries = []
    cache = Path(cache)
    if not cache.is_dir():
        return 0, 0
    for shard in cache.iterdir():
        if not shard.is_dir() or len(shard.name) != 2:
            continue
        for place in shard.iterdir():
            try:
                if place.name.endswith('.tmp'):
                    if now - place.stat().st_mtime > STALE:
                        shutil.rmtree(place, ignore_errors=True)
                    continue
                used = (place / 'meta.json').stat().st_mtime
                entries.append((used, entry_size(place), place))
            except OSError:
                shutil.rmtree(place, ignore_errors=True)  # an entry without its record is never read
    # The units' reads (Reads) and the checks known passed (known): small records, kept while used, at most as many
    # of each as the entries.
    for small in (READS, FACTS):
        records = []
        for shard in (cache / small).iterdir() if (cache / small).is_dir() else ():
            for record in shard.iterdir() if shard.is_dir() else ():
                try:
                    if record.name.endswith('.tmp'):
                        if now - record.stat().st_mtime > STALE:
                            record.unlink()
                        continue
                    records.append((record.stat().st_mtime, record))
                except OSError:
                    pass
        records.sort(reverse=True)
        for index, (used, record) in enumerate(records):
            if now - used > max_age or index >= max_entries:
                try:
                    record.unlink()
                except OSError:
                    pass
    entries.sort(key=lambda e: e[0], reverse=True)
    kept, total = [], 0
    for used, size, place in entries:
        if now - used > max_age or len(kept) >= max_entries or total + size > max_bytes:
            shutil.rmtree(place, ignore_errors=True)
            continue
        kept.append(place)
        total += size
    return len(kept), total


# A cache is trimmed by at most one process an hour (its stamp file's time), not by every build that used it.
TRIM_EVERY = 3600


def trim_used(now=None):
    now = time.time() if now is None else now
    for cache in sorted(_used):
        stamp = Path(cache) / 'trimmed'
        try:
            if stamp.is_file() and now - stamp.stat().st_mtime < TRIM_EVERY:
                continue
            stamp.parent.mkdir(parents=True, exist_ok=True)
            stamp.touch()
            trim(cache)
        except OSError:
            pass
