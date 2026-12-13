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
import shutil
import subprocess
import threading
import time

from .pipeline import hidden_process, host_pins

VARIABLE = 'OPXY_BUILD_CACHE'
FORMAT = 1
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
    """A file's contents' SHA-256, hashed once per process while its size and time stay the same."""
    path = os.path.realpath(path)
    stamp = _stat(path)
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
        # The preprocessor's view of the unit, with the compile's own arguments.
        seen = subprocess.run([str(cxx), *flags, '-E', source], cwd=cwd, capture_output=True, timeout=300,
                              **hidden_process())
        if seen.returncode != 0:
            return  # the compile itself reports it
        for observe in list(observers):
            observe([str(cxx), *flags, '-E', source], cwd, seen.stdout)
        facts = dict(format=FORMAT, compiler=compiler, driver=os.path.relpath(os.path.realpath(cxx),
                                                                              Path(os.path.realpath(cxx)).parents[1]),
                     assembler=assembler_state, recipe=recipe, flags=[str(f) for f in flags], source=str(source),
                     hot=list(hot) if hot is not None else None,
                     environment={name: os.environ.get(name) for name in ENVIRONMENT},
                     preprocessed=hashlib.sha256(seen.stdout).hexdigest())
        self.key = hashlib.sha256(json.dumps(facts, sort_keys=True).encode('utf-8')).hexdigest()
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
