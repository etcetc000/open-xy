"""The catalog: machines and extensions published from their own repositories, by ID.

catalog/machines lists each machine once, for good, and catalog/extensions
each firmware extension, in the same format (kind "extension", no cpu):

- reserved: an ID held for a machine being written;
- draft: a release pinned for review, like a published one, but not built yet;
- published: also a repository, the release tag and its commit, and the
  machine's folder in that repository. Builds fetch exactly that commit;
- retired: no longer built, but its ID is never given to another machine.

Open-XY's own machines are catalog entries like any other. A machine's engine,
effect and page numbers are not the catalog's: each firmware's layout gives them
(tooling.machines.assign_numbers).
"""
import argparse
import contextlib
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import time

from .definitions import stock_name
from . import cpu_measurement, stock_content, track_stage
from .formats import require
from .machines import machine_at, relative_path
from .machines.model import KINDS as MACHINE_KINDS, implementation_kind
from .pipeline import NO_WINDOW, ROOT, add_overwrite_argument, resolve_toolchain

CATALOG = ROOT / 'catalog/machines'
EXTENSION_CATALOG = ROOT / 'catalog/extensions'
# Each catalog directory's list and the kinds its entries may have.
KINDS = {'machines': MACHINE_KINDS, 'extensions': ('extension',)}
# Fetched machine sources: third-party code, never firmware, so it may live in local/.
CACHE = ROOT / 'local/catalog'
STATUSES = ('reserved', 'draft', 'published', 'retired')
COMMON = {'id', 'kind', 'maintainer', 'status'}
RELEASE = {'repository', 'tag', 'commit', 'path'}
# Words the builder lets people browse machines by. An entry may list up to
# MAX_KEYWORDS of them; builder/core.mjs MACHINE_KEYWORDS holds the same list
# (tests/test_catalog.py compares them). Keywords describe; they never change a release.
KEYWORDS = ('additive', 'ambient', 'analog', 'bass', 'bell', 'chord', 'delay', 'drone', 'emulation',
        'experimental', 'fm', 'granular', 'lofi', 'modulation', 'noise', 'pad', 'percussion',
        'physical', 'pluck', 'reverb', 'vocal')
MAX_KEYWORDS = 5
# A release's fields; builder/core.mjs validSource checks kits with the same patterns
# (tests/test_catalog.py compares them).
REPOSITORY = r'https://github\.com/[A-Za-z0-9-]+/(?!\.\.?$)[A-Za-z0-9._-]+'
TAG = r'[A-Za-z0-9._/-]{1,64}'
COMMIT = r'[0-9a-f]{40}'
MAINTAINER = r'[A-Za-z0-9-]{1,39}'
# Catalog machines that are Open-XY's own rather than community ones, by
# ID. Maintainers keep this list; a catalog entry has no field to claim it, and
# who hosts the repository does not decide it.
OFFICIAL = ('fm2op', 'macroosc', 'karplus', 'timestretch', 'ringmod', 'pingpong', 'chords', 'resonator',
            'barcode', 'ether', 'twist', 'gem', 'txkit')
OFFICIAL_EXTENSIONS = ('capture', 'long_samples', 'aux_brain', 'multi_lfo')


def official(entry):
    """Whether a catalog entry is one of Open-XY's own machines or extensions."""
    return entry['id'] in (OFFICIAL_EXTENSIONS if entry.get('kind') == 'extension' else OFFICIAL)


def validate(value, listed='machines'):
    """A catalog document's entries, checked against each other. `listed` is its
    list: machines, or extensions."""
    require(isinstance(value, dict) and set(value) == {'schema', listed} and value['schema'] == 1 and
            isinstance(value[listed], list), 'Unsupported catalog')
    names = {}
    for entry in value[listed]:
        require(isinstance(entry, dict) and isinstance(entry.get('id'), str), 'Catalog entries need an id')
        name = entry['id']
        status = entry.get('status')
        require(status in STATUSES, f'{name}: status is one of {", ".join(STATUSES)}')
        required = COMMON | (RELEASE if status in ('draft', 'published') else set())
        # A retired machine keeps its whole last release, or none of it.
        if status == 'retired' and RELEASE & set(entry):
            required = COMMON | RELEASE
        if 'cpu' in entry:
            require(listed == 'machines' and entry.get('kind') != 'player', f'{name}: extensions and players carry no audio cpu measurement')
            require('commit' in entry and status != 'reserved', f'{name}: cpu needs a pinned release')
            cpu_measurement.validate(entry['cpu'], implementation_kind(entry.get('kind')))
            required = required | {'cpu'}
        if 'keywords' in entry:
            keywords = entry['keywords']
            require(listed == 'machines', f'{name}: only machines carry keywords')
            # Words first, so a list or object among them fails cleanly rather than as unhashable.
            require(isinstance(keywords, list) and all(isinstance(keyword, str) for keyword in keywords)
                    and 0 < len(keywords) <= MAX_KEYWORDS and len(set(keywords)) == len(keywords)
                    and all(keyword in KEYWORDS for keyword in keywords),
                    f'{name}: keywords are 1 to {MAX_KEYWORDS} different words from: ' + ', '.join(KEYWORDS))
            required = required | {'keywords'}
        require(set(entry) == required, f'{name}: catalog fields for a {status} machine: '
                + ', '.join(sorted(required)))
        if listed == 'machines':
            stock_name(name)
            # A retired machine is never built again, so it installs nothing.
            if status != 'retired':
                stock_content.check_identity(name)
        else:
            from .extensions import NAME, RESERVED
            require(NAME.fullmatch(name) and name not in RESERVED, f'{name}: invalid extension ID')
        require(name not in names, f'{name}: the ID is already {names.get(name)}')
        names[name] = 'listed in the catalog'
        require(entry['kind'] in KINDS[listed], f'{name}: unknown kind')
        require(isinstance(entry['maintainer'], str) and re.fullmatch(MAINTAINER, entry['maintainer']),
                f'{name}: maintainer is a GitHub user name')
        if 'repository' in entry:
            require(isinstance(entry['repository'], str) and re.fullmatch(REPOSITORY, entry['repository']),
                    f'{name}: repository is https://github.com/<owner>/<repo>')
            require(isinstance(entry['commit'], str) and re.fullmatch(COMMIT, entry['commit']),
                    f'{name}: commit is the full SHA of the tagged commit')
            require(isinstance(entry['tag'], str) and re.fullmatch(TAG, entry['tag']),
                    f'{name}: invalid tag')
            require(relative_path(entry['path']),
                    f'{name}: path is the {listed[:-1]} folder inside the repository, such as "." or "{listed}/<id>"')
    return value[listed]


# A machine's status moves forward, except that a published machine may go back to
# draft until it is ready, keeping its ID; retired is final.
MOVES = {'reserved': {'reserved', 'draft', 'published', 'retired'},
         'draft': {'draft', 'published', 'retired'}, 'published': {'published', 'draft', 'retired'},
         'retired': {'retired'}}


def release_fields(entry):
    """An entry without its keywords: what decides whether its release changed."""
    return None if entry is None else {k: v for k, v in entry.items() if k != 'keywords'}


def audio_changes(entry, previous, allow_carried_cpu=False):
    """A new or updated synth, drum, sample or effect release carries a hardware cpu
    measurement of its pinned commit, unless a catalog maintainer lets it keep its previous one.
    Changing only keywords is not an update: it needs no new measurement."""
    if entry['status'] not in ('draft', 'published') or release_fields(entry) == release_fields(previous):
        return
    require('cpu' in entry, f"{entry['id']}: new or updated submissions require hardware cpu measurements "
            "of average and worst observed block peak; run sdk.py profile report and copy its cpu member "
            "into the catalog entry (docs/profiling.md)")
    earlier = (previous or {}).get('cpu')
    # With a maintainer's approval, an update may carry its previous measurement over
    # unchanged, still naming the commit it measured; otherwise it measures the pinned commit.
    measured = lambda cpu: {k: v for k, v in cpu.items() if k != 'report'} if isinstance(cpu, dict) else cpu
    unchanged = measured(entry['cpu']) == measured(earlier)
    # Carrying a record over takes the record exactly as it was, evidence link included.
    carried = allow_carried_cpu and entry['cpu'] == earlier
    # Fresh measurements include peaks and synth control sweeps; unchanged records may predate them.
    cpu_measurement.validate(entry['cpu'], implementation_kind(entry['kind']), legacy=unchanged)
    require(carried or entry['cpu']['commit'] == entry['commit'],
            f"{entry['id']}: cpu must measure the pinned commit; remeasure when updating "
            "(a catalog maintainer can approve keeping the previous measurement)")


def controller_transition(old, new, cache):
    """Check both pinned sources before allowing an existing Aux synth to change its role."""
    if not (old['kind'] == 'synth' and new['kind'] == 'controller'
            and old['status'] == new['status'] == 'published'
            and old['commit'] != new['commit'] and old['repository'] == new['repository']
            and old['maintainer'] == new['maintainer']):
        return False
    first, second = fetch(old, cache), fetch(new, cache)
    left, right = first.definition, second.definition
    a = left['resources'].get('trackControl', {})
    b = right['resources'].get('trackControl', {})
    if not (first.sdk[0] == 1 and second.sdk[0] == 2 and first.id == second.id == old['id']
            and first.identity == second.identity and a.get('aux')
            and a['aux'] == b.get('aux') and a.get('savedBytes') == b.get('savedBytes')):
        return False
    for group in ('parameters', 'shift'):
        x, y = left.get(group, ()), right.get(group, ())
        if len(x) != len(y) or control_changes(x, y)[0]:
            return False
    return True


def changes(before, after, allow_carried_cpu=False, *, cache=CACHE):
    """An update keeps every ID and only moves a status forward. Only compatible
    Aux synths can change kind. A catalog maintainer may let an update keep its previous cpu record.
    A new or updated machine lists at least one keyword."""
    current = {e['id']: e for e in after}
    previous = {e['id']: e for e in before}
    for entry in after:
        # The machine CPU schema applies to audio-rendering machine kinds.
        if entry['kind'] not in ('extension', 'player'):
            audio_changes(entry, previous.get(entry['id']), allow_carried_cpu)
        # A machine submitted for the builder is listed there under at least one keyword; entries
        # from before keywords can stay as they are until they change.
        submitted = entry['status'] in ('draft', 'published') and entry != previous.get(entry['id'])
        require(not submitted or entry['kind'] == 'extension' or 'keywords' in entry,
                f"{entry['id']}: new or updated machines list at least one keyword (docs/catalog.md#entries): "
                + ', '.join(KEYWORDS))
    for entry in before:
        name = entry['id']
        require(name in current, f'{name}: catalog entries are never removed; retire the machine instead')
        now = current[name]
        require(now['kind'] == entry['kind'] or controller_transition(entry, now, cache),
                f'{name}: a published ID keeps its kind. Only a compatible Aux synth can migrate to controller.')
        # A new repository or maintainer is a handover, which a maintainer of the
        # catalog approves on its own, never as part of an update.
        for key in ('repository', 'maintainer'):
            require(key not in entry or now.get(key, entry[key]) == entry[key],
                    f'{name}: {key} changed; hand a machine over in a pull request of its own, approved by a catalog maintainer')
        require(now['status'] in MOVES[entry['status']], f"{name}: {entry['status']} cannot become {now['status']}")


def control_changes(before, after):
    """How a release changes a machine's parameters, which projects save by index: changes
    that alter what a saved value means, and notes on those that do not."""
    changed, notes = [], []
    ids = [p['id'] for p in after]
    for index, old in enumerate(before):
        name = f"parameter {index} ({old['id']})"
        new = after[index] if index < len(after) else None
        if new is None or new['id'] != old['id']:
            if old['id'] in ids:
                changed.append(f"{name}: moved to parameter {ids.index(old['id'])}")
            elif new is not None and new['id'] not in {p['id'] for p in before}:
                changed.append(f"{name}: id changed to {new['id']}")
            else:
                changed.append(f'{name}: removed')
            continue
        if bool(old.get('absent')) != bool(new.get('absent')):
            changed.append(f'{name}: slot availability changed')
        if 'savedChoices' in old and 'savedChoices' in new:
            if old['savedChoices'] != new['savedChoices']:
                changed.append(f'{name}: saved choice IDs changed')
            elif old['mapping']['labels'] != new['mapping']['labels']:
                notes.append(f'{name}: choice labels changed')
        elif new['mapping'] != old['mapping']:
            changed.append(f"{name}: mapping changed from {json.dumps(old['mapping'])} to {json.dumps(new['mapping'])}")
        if new.get('control') != old.get('control'):
            changed.append(f"{name}: control position changed from {old.get('control')} to {new.get('control')}")
        for key in ('label', 'display', 'default'):
            if new[key] != old[key]:
                notes.append(f'{name}: {key} {old[key]} -> {new[key]}')
    notes += [f"parameter {index} ({p['id']}): added" for index, p in enumerate(after) if index >= len(before)]
    return changed, notes


def release_controls(before, after, cache=CACHE, allow=False):
    """Fetches both releases of every published machine whose commit moved and compares
    their parameters. Control changes fail unless `allow` (a catalog maintainer's approval);
    returns the lines to report."""
    previous = {e['id']: e for e in before if 'commit' in e}
    report, refused = [], []
    for entry in after:
        old = previous.get(entry['id'])
        if (entry['kind'] == 'extension' or entry['status'] != 'published' or old is None or
                old['commit'] == entry['commit']):
            continue
        source, target = fetch(old, cache).definition, fetch(entry, cache).definition
        changed, notes = control_changes(source['parameters'], target['parameters'])
        shift, info = control_changes(source.get('shift', []), target.get('shift', []))
        changed.extend('Shift ' + line for line in shift)
        notes.extend('Shift ' + line for line in info)
        release = f"{entry['id']} {old['tag']} -> {entry['tag']}"
        report += [f'{release}: {line}' for line in changed + notes]
        refused += [f'{release}: {line}' for line in changed]
    require(allow or not refused, 'saved projects would load different controls:\n  ' + '\n  '.join(refused) +
            '\nKeep each parameter at its index with its id and mapping, or have a catalog maintainer '
            'approve the change with the controls-changed label')
    return report


def stage_records(before, after, cache=CACHE):
    """A synth record of a new or moved release, or a new or changed sweep record, has its
    track stage's run (stage_percent and stage_peak_percent) exactly when the entry's
    release declares a stage (docs/profiling.md): each such release is fetched at the
    entry's pinned commit to see. A record carried onto a release that adds a stage, an
    older one included, is refused: the stage's cost was never measured."""
    measured = lambda cpu: {k: v for k, v in cpu.items() if k != 'report'} if isinstance(cpu, dict) else cpu
    previous = {e['id']: e for e in before}
    for entry in after:
        cpu = entry.get('cpu')
        if implementation_kind(entry.get('kind')) != 'synth' or not isinstance(cpu, dict) or 'commit' not in entry:
            continue
        old = previous.get(entry['id'], {})
        moved = entry['commit'] != old.get('commit')
        sweep = cpu.get('benchmark') == cpu_measurement.BENCHMARKS['synth']
        if not moved and (not sweep or measured(cpu) == measured(old.get('cpu'))):
            continue
        staged = track_stage.track_stage(fetch(entry, cache)) is not None
        require(staged == ('stage_percent' in cpu),
                f"{entry['id']}: " + ('its release declares a track stage, so its cpu record needs stage_percent and '
                                      'stage_peak_percent' if staged else
                                      'its release declares no track stage, so its cpu record has no stage fields') +
                '; run sdk.py profile report on a package built from that release (docs/profiling.md)')


def _entry(name, data):
    entry = json.loads(data)
    require(isinstance(entry, dict) and isinstance(entry.get('id'), str) and name == entry['id'] + '.json',
            f'Catalog filename must match the entry ID: {name}')
    # A catalog accepted on Linux must also check out on Windows.
    require(not re.fullmatch(r'con|prn|aux|nul|(?:com|lpt)[1-9]', entry['id'], re.IGNORECASE),
            f'Windows reserves this catalog filename: {name}')
    return entry


def _load(path, listed):
    path = Path(path)
    # An explicit file remains useful for standalone listings and older checkouts.
    if path.is_file() and path.suffix == '.json':
        return validate(json.loads(path.read_bytes()), listed)
    require(path.is_dir() and not path.is_symlink(), f'Expected a catalog directory: {path}')
    require(not path.with_suffix('.json').exists(), f'Remove the old combined catalog for {listed}')
    entries = {}
    for file in path.iterdir():
        require(file.is_file() and not file.is_symlink(), f'Expected a regular catalog file: {file.name}')
        if file.name in {'.DS_Store', 'Thumbs.db'}:
            continue
        require(file.suffix == '.json', f'Expected one JSON file per catalog entry: {file.name}')
        entry = _entry(file.name, file.read_bytes())
        entries[entry['id']] = entry
    # Preserve the existing link order. New submissions never edit this snapshot.
    snapshot = path.parent / 'initial-order.json'
    require(snapshot.is_file() and not snapshot.is_symlink(), 'Missing initial catalog order')
    record = json.loads(snapshot.read_bytes())
    require(isinstance(record, dict) and listed in record, f'Missing initial order for {listed}')
    initial = record[listed]
    require(isinstance(initial, list) and all(isinstance(k, str) and k in entries for k in initial)
            and len(set(initial)) == len(initial), f'Invalid initial catalog order for {listed}')
    ordered = initial + sorted(entries.keys() - set(initial))
    return validate({'schema': 1, listed: [entries[k] for k in ordered]}, listed)


def load(path=CATALOG):
    return _load(path, 'machines')


def load_extensions(path=EXTENSION_CATALOG):
    """Read extensions in build order."""
    return _load(path, 'extensions')


# Remote machine repositories are public: never ask for credentials, which would
# wait invisibly for input, and check files out exactly as committed on every host.
GIT_ENVIRONMENT = dict(os.environ, GIT_TERMINAL_PROMPT='0', GCM_INTERACTIVE='never')
# No automatic gc either: a kept repository (--repositories) is read by other fetches at the same time.
GIT_SETTINGS = ('-c', 'credential.helper=', '-c', 'core.autocrlf=false', '-c', 'core.eol=lf', '-c', 'gc.auto=0',
                '-c', 'maintenance.auto=false', '-c', 'http.lowSpeedLimit=1000', '-c', 'http.lowSpeedTime=30')


class Timeout(ValueError):
    """A git command that gave no answer in time: it and every process it started were stopped."""


def stop_tree(process):
    """Stops `process` and every process it started (git's transport helpers, index-pack, ssh)."""
    if os.name == 'nt':
        try:
            subprocess.run(['taskkill', '/T', '/F', '/PID', str(process.pid)], capture_output=True, timeout=60,
                           creationflags=NO_WINDOW)
        except (OSError, subprocess.TimeoutExpired):
            pass
    else:
        try:
            os.killpg(process.pid, 9)
        except OSError:
            pass
    process.kill()


def git(*arguments, cwd=None, timeout=600, batch=None):
    """git with the catalog's settings, its output read from files (so a helper process left holding a pipe can never
    keep it waiting); within `timeout` seconds and what is left of a fetch's deadline (fetch_deadline), else it and
    its processes are stopped (Timeout)."""
    named = [str(a) for a in arguments if not str(a).startswith('--git-dir=')]
    left, limit = time_left(), f'no answer within {timeout:.0f} s'
    if left is not None:
        if left <= 0:
            raise Timeout(f'the catalog fetch ran past its {deadline_seconds()} s deadline (OPXY_CATALOG_FETCH_DEADLINE)')
        if left < timeout:
            timeout, limit = left, f'the catalog fetch reached its {deadline_seconds()} s deadline'
    input_file = tempfile.TemporaryFile() if batch is not None else contextlib.nullcontext(subprocess.DEVNULL)
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err, input_file as requests:
        if batch is not None:
            requests.write(batch)
            requests.seek(0)
        process = subprocess.Popen(['git', *GIT_SETTINGS, *arguments], cwd=cwd, stdout=out,
                                   stdin=requests,
                                   stderr=err, env=GIT_ENVIRONMENT, creationflags=NO_WINDOW | NEW_GROUP,
                                   start_new_session=os.name != 'nt')
        try:
            process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            try:
                stop_tree(process)
                process.wait(timeout=60)
            except subprocess.TimeoutExpired:
                pass
            raise Timeout('git ' + ' '.join(named[:2]) + f' failed: {limit}') from None
        except BaseException:  # interrupted: git and its helpers go too
            stop_tree(process)
            raise
        out.seek(0)
        err.seek(0)
        stderr = err.read().decode('utf-8', 'replace').replace('\r\n', '\n')
        stdout = out.read() if batch is not None else out.read().decode('utf-8', 'replace').replace('\r\n', '\n')
    require(process.returncode == 0, 'git ' + ' '.join(named[:2]) + ' failed: ' + stderr.strip())
    return stdout


# A command that reads a repository over the network is tried this many times more after any failure, waiting
# NETWORK_WAIT, then twice that, so a host that drops one connection (an empty reply, a reset) does not fail the fetch.
# A failure that is another process's git lock is not retried here: kept_commit waits it out.
NETWORK_RETRIES = 2
NETWORK_WAIT = 2.0


def pause(seconds):
    """The waits between tries; tests replace this, not time.sleep, which subprocess's own waits use."""
    time.sleep(seconds)
# What git says when another process is writing the same repository.
LOCKED = re.compile(r"Unable to create '[^']*\.lock'|cannot lock ref|shallow file has changed")


# Each network command must finish within NETWORK_TIMEOUT (git also drops a transfer slower than 1 KB/s for 30 s,
# GIT_SETTINGS), and a whole fetch_all within FETCH_DEADLINE (OPXY_CATALOG_FETCH_DEADLINE, seconds): a host that stops
# answering fails the fetch in minutes, never hangs it.
NETWORK_TIMEOUT = 180
FETCH_DEADLINE = 1200
NEW_GROUP = getattr(subprocess, 'CREATE_NEW_PROCESS_GROUP', 0)
_deadline, _depth, _deadline_lock = None, 0, threading.Lock()


def deadline_seconds():
    value = os.environ.get('OPXY_CATALOG_FETCH_DEADLINE')
    if value is None:
        return FETCH_DEADLINE
    require(value.isascii() and value.isdigit() and int(value) >= 1,
            'OPXY_CATALOG_FETCH_DEADLINE is a whole number of seconds, 1 or more')
    return int(value)


def time_left():
    deadline = _deadline
    return None if deadline is None else deadline - time.monotonic()


@contextlib.contextmanager
def fetch_deadline():
    """Every git command inside, from any thread, finishes by deadline_seconds() from the outermost entry."""
    global _deadline, _depth
    seconds = deadline_seconds()
    with _deadline_lock:
        if _depth == 0:
            _deadline = time.monotonic() + seconds
        _depth += 1
    try:
        yield
    finally:
        with _deadline_lock:
            _depth -= 1
            if _depth == 0:
                _deadline = None


def over_network(*arguments, cwd=None):
    """git for a command that reads a remote repository, tried again after a quick failure (NETWORK_RETRIES), each
    try within NETWORK_TIMEOUT and the fetch's deadline. A try that timed out is not repeated: a silent host fails
    once."""
    for attempt in range(NETWORK_RETRIES + 1):
        try:
            return git(*arguments, cwd=cwd, timeout=NETWORK_TIMEOUT)
        except Timeout:
            raise
        except ValueError as error:
            if attempt == NETWORK_RETRIES or LOCKED.search(str(error)):
                raise
            pause(NETWORK_WAIT * 2 ** attempt)


def tag_commits(repository, tags):
    """The commit each of a repository's remote tags names, peeled through an annotated tag (None for a tag it lacks),
    from one ls-remote for them all."""
    patterns = [p for tag in tags for p in (f'refs/tags/{tag}', f'refs/tags/{tag}^{{}}')]
    lines = over_network('ls-remote', '--tags', repository, *patterns).split('\n')
    found = dict(line.split('\t')[::-1] for line in lines if '\t' in line)
    return {tag: found.get(f'refs/tags/{tag}^{{}}') or found.get(f'refs/tags/{tag}') for tag in tags}


def tag_commit(repository, tag):
    """The commit a remote tag names, peeled through an annotated tag."""
    return tag_commits(repository, [tag])[tag]


# The SDK's hot-code plan for its firmware (docs/cpu-capabilities.md#hot_code). Every fetched collection names it,
# so a build or kit of the catalog offers hot_code, as the site does.
HOT_CODE_PLAN = ROOT / 'profiles/opxy-1.2.1-hot-code.json'


def from_collection(path, cache):
    """A path as the collection file names it: relative to the file's folder, or absolute when it is on another
    drive (Windows has no relative path between drives); tooling.machines.read_collection resolves both."""
    try:
        return os.path.relpath(path, cache)
    except ValueError:
        return str(Path(path).resolve())


def write_collection(cache, machines, extensions, plan=HOT_CODE_PLAN, versions=None):
    """The collection file of fetched machine and extension folders, in catalog order, naming the hot-code plan
    relative to the file (as tooling.machines.read_collection resolves it). `versions`: the folders' release
    tags, which a build gives project files as the mods' versions."""
    cache = Path(cache).resolve()
    relative = lambda folders: [{'path': from_collection(f, cache)} for f in folders]
    value = {'schema': 1, 'machines': relative(machines), 'extensions': relative(extensions)}
    for folder, entry in zip([*machines, *extensions], [*value['machines'], *value['extensions']]):
        if folder in (versions or {}):
            entry['version'] = versions[folder]
    if plan is not None:
        value['hot_code'] = Path(from_collection(plan, cache)).as_posix()
    collection = cache / 'collection.json'
    collection.parent.mkdir(parents=True, exist_ok=True)
    collection.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')
    return collection


# Repositories kept between fetches (--repositories, or the OPXY_CATALOG_REPOSITORIES folder): one bare repository per
# catalog repository, holding each commit a fetch pinned under refs/pinned/<commit>. A commit is taken over the network
# only when its repository there lacks it; every fetched folder is then made from it locally. The folders hold only
# what a fetch without them would: the commit, checked out and checked against its entry.
REPOSITORIES_VARIABLE = 'OPXY_CATALOG_REPOSITORIES'
# Repositories read at once (each repository's entries one after another, so no two fetches share one).
FETCH_JOBS = 8
# Another fetch writing the same kept repository holds git's lock files: wait for it, this many times, doubling.
LOCK_WAITS = 6


def repository_folder(repositories, repository):
    """The bare repository under `repositories` that keeps `repository`: its name for reading, its address's hash
    for uniqueness."""
    name = re.sub(r'[^A-Za-z0-9._-]+', '_', repository.split('://', 1)[-1]).strip('_.')[-60:]
    return Path(repositories) / f"{name}-{hashlib.sha256(repository.encode('utf-8')).hexdigest()[:12]}.git"


def kept_git(folder, *arguments):
    """git on a kept repository by its own folder (--git-dir), never one that encloses it."""
    return f'--git-dir={folder}', *arguments


def kept(folder, commit):
    """Whether a kept repository holds `commit` under its pin."""
    try:
        return git(*kept_git(folder, 'rev-parse', '--verify', '--quiet', f'refs/pinned/{commit}^{{commit}}')).strip() == commit
    except ValueError:
        return False


def kept_folder(repositories, repository):
    """The kept repository of `repository`, made when absent; a folder there that is no repository is replaced."""
    folder = repository_folder(repositories, repository)
    if folder.exists() and not (folder / 'HEAD').is_file():
        remove_tree(folder)  # a damaged or emptied one
    if not (folder / 'HEAD').is_file():
        folder.parent.mkdir(parents=True, exist_ok=True)
        # A stopped fetch's leftovers (an hour old) go first.
        for stale in folder.parent.glob(folder.name + '.partial-*'):
            try:
                if time.time() - stale.stat().st_mtime > 3600:
                    remove_tree(stale)
            except OSError:
                pass
        partial = folder.with_name(f'{folder.name}.partial-{os.getpid()}-{threading.get_ident()}')
        if partial.exists():
            remove_tree(partial)
        git('init', '--quiet', '--bare', str(partial))
        try:
            partial.rename(folder)
        except OSError:
            remove_tree(partial)
            # Another fetch made it first, or the rename was refused (such as a scanner holding a new file).
            require((folder / 'HEAD').is_file(), f'{repository}: could not make its kept repository {folder}')
    return folder


def remove_stale_locks(folder, now=None):
    """Lock files in kept repository `folder` older than any git command of a fetch can live (NETWORK_TIMEOUT, then
    stopped): left by one that was stopped or died, so they no longer keep every later fetch out."""
    now = time.time() if now is None else now
    for path in folder.rglob('*.lock'):
        try:
            if path.is_file() and path.stat().st_mtime < now - NETWORK_TIMEOUT - 60:
                path.unlink()
        except OSError:
            pass


def kept_commit(repositories, repository, commit):
    """The kept repository of `repository`, holding `commit`: fetched over the network only when absent. Another
    process writing the same repository is waited out (LOCK_WAITS), and the commit is not fetched again if it
    brought it meanwhile."""
    folder = kept_folder(repositories, repository)
    for attempt in range(LOCK_WAITS + 1):
        if kept(folder, commit):
            break
        try:
            over_network(*kept_git(folder, 'fetch', '--quiet', '--no-write-fetch-head', '--depth', '1', repository,
                                   f'+{commit}:refs/pinned/{commit}'))
            break
        except Timeout:
            raise
        except ValueError as error:
            if not LOCKED.search(str(error)):
                raise
            remove_stale_locks(folder)
            if attempt == LOCK_WAITS:
                raise ValueError(f'{error}\n{folder} stayed locked; if no other fetch is running, delete its .lock file')
            pause(0.5 * 2 ** attempt)
    require(kept(folder, commit), f'{repository}: the fetched commit is not {commit}')
    return folder


def fetch(entry, cache=CACHE, repositories=None):
    """One published machine's or extension's folder at exactly its catalog commit,
    checked against its entry. With `repositories` (REPOSITORIES_VARIABLE), the commit comes
    from the repository kept there, fetched into it first when it lacks it."""
    with fetch_deadline():
        return fetched(entry, cache, repositories)


def fetched(entry, cache, repositories):
    extension = entry['kind'] == 'extension'
    folder = Path(cache) / f"{'extension-' if extension else ''}{entry['id']}-{entry['commit'][:12]}"
    if folder.exists() and not head(folder):
        shutil.rmtree(folder)  # an interrupted fetch: start again
    if not folder.exists():
        # A concurrent release must never remove another fetch's .git and
        # let its checkout fall back to the enclosing SDK repository.
        folder.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=folder.parent, prefix=folder.name + '.partial-') as temporary:
            partial = Path(temporary)
            git('init', '--quiet', cwd=partial)
            local = ('--git-dir=.git',)
            if repositories is None:
                over_network(*local, 'fetch', '--quiet', '--depth', '1', entry['repository'], entry['commit'], cwd=partial)
            else:
                source = kept_commit(repositories, entry['repository'], entry['commit'])
                git(*local, 'fetch', '--quiet', '--depth', '1', source.resolve().as_uri(),
                    f"refs/pinned/{entry['commit']}", cwd=partial)
            git(*local, '-c', 'advice.detachedHead=false', 'checkout', '--quiet', 'FETCH_HEAD', cwd=partial)
            try:
                partial.rename(folder)
            except OSError:
                if not folder.is_dir():
                    raise
                # Another fetch won the race. Verify its checkout below.
    require(head(folder) == entry['commit'], f"{entry['id']}: the fetched commit differs from the catalog's")
    require(untouched(folder), f"{entry['id']}: the fetched folder {folder} was changed; delete it to fetch again")
    if extension:
        from .extensions import extension_at
        e = extension_at(folder / entry['path'])
        require(e.id == entry['id'], f"{entry['id']}: the extension at the pinned commit differs from its catalog entry")
        return e
    m = machine_at(folder / entry['path'])
    require(m.id == entry['id'] and m.manifest_kind == entry['kind'],
            f"{entry['id']}: the machine at the pinned commit differs from its catalog entry")
    return m


def fetch_all(entries, cache=CACHE, repositories=None, tags=False, jobs=FETCH_JOBS, keep_going=False):
    """fetch() of each entry, in their order; with `tags`, first confirms each release tag still names its commit
    (one ls-remote per repository). Repositories are read side by side, each one's entries one after another;
    the first failure in entry order is raised once all have run. With keep_going each failed entry returns
    its exception in place of its folder, and later entries in that repository are checked too."""
    groups = {}
    for index, entry in enumerate(entries):
        groups.setdefault(entry['repository'], []).append(index)

    def repository(indexes):
        results = {}
        if tags:
            try:
                named = tag_commits(entries[indexes[0]]['repository'], sorted({entries[j]['tag'] for j in indexes}))
            except Exception as error:
                return dict.fromkeys(indexes, error)
        for i in indexes:
            entry = entries[i]
            try:
                if tags:
                    require(named[entry['tag']] == entry['commit'],
                            f"{entry['id']}: tag {entry['tag']} no longer names the catalog's commit")
                results[i] = fetch(entry, cache, repositories)
            except Exception as error:
                results[i] = error
                if not keep_going:
                    break
        return results

    found = {}
    with fetch_deadline(), ThreadPoolExecutor(max_workers=max(1, min(jobs, len(groups) or 1))) as pool:
        for results in pool.map(repository, groups.values()):
            found.update(results)
    failed = [found[i] for i in sorted(found) if isinstance(found[i], BaseException)]
    if failed and not keep_going:
        raise failed[0]
    return [found[i] for i in range(len(entries))]


def remove_tree(folder):
    """Deletes a fetched folder, including the files git keeps read-only on Windows."""
    def writable(function, path, _info):
        os.chmod(path, stat.S_IWRITE)
        function(path)
    shutil.rmtree(folder, onerror=writable)


def prune(cache, kept):
    """Deletes the cache's fetched folders that hold none of `kept`; their names."""
    cache = Path(cache).resolve()
    keep = {Path(folder).resolve().relative_to(cache).parts[0] for folder in kept}
    removed = [folder for folder in sorted(cache.iterdir()) if folder.is_dir() and folder.name not in keep]
    for folder in removed:
        remove_tree(folder)
    return [folder.name for folder in removed]


def head(folder):
    """The commit a git folder has checked out, or None."""
    try:
        return git('rev-parse', '--verify', '--quiet', 'HEAD', cwd=folder).strip() or None
    except ValueError:
        return None


def untouched(folder):
    """No file differs from the commit, none is added or ignored, and none is hidden from
    git status by assume-unchanged or skip-worktree."""
    flags = [line[:1] for line in git('ls-files', '-v', cwd=folder).splitlines()]
    return (not git('status', '--porcelain', '--ignored', cwd=folder).strip() and
            all(flag == 'H' for flag in flags))


def pinned(m, entries):
    """Whether a machine or extension folder is a published catalog entry (of `entries`,
    from load() or load_extensions()) at its pinned commit, unchanged."""
    entry = next((e for e in entries if e['id'] == m.id and e['status'] == 'published'), None)
    if entry is None:
        return False
    root = m.root
    while root != root.parent and not (root / '.git').exists():
        root = root.parent
    try:
        return head(root) == entry['commit'] and untouched(root) and m.root == (root / entry['path']).resolve()
    except (ValueError, OSError, subprocess.SubprocessError):
        return False


def commit_date(m):
    """The day (YYYY-MM-DD, in the committer's time zone) the commit a pinned machine's folder holds was committed:
    when its release was made. The same for every build of that commit."""
    root = m.root
    while root != root.parent and not (root / '.git').exists():
        root = root.parent
    day = git('log', '-1', '--format=%cs', 'HEAD', cwd=root).strip()
    require(re.fullmatch(r'\d{4}-\d{2}-\d{2}', day) is not None, f'{m.id}: no commit date at its pinned commit')
    return day


def base_entries(base, listed, path):
    """Compare by ID against a split catalog or a pre-migration revision."""
    name = path.relative_to(ROOT).as_posix()
    # Read all blobs in one batch instead of starting a Git process per machine.
    tree = git('ls-tree', '-r', '-z', base, '--', name, name + '.json', cwd=ROOT)
    records = [line.split('\t', 1) for line in tree.split('\0') if line]
    if not records:
        return []
    if len(records) == 1 and records[0][1] == name + '.json':
        return _legacy_entries(json.loads(git('show', f'{base}:{name}.json', cwd=ROOT)), listed)
    objects = [meta.split()[-1] for meta, _ in records]
    data = git('cat-file', '--batch', batch=''.join(oid + '\n' for oid in objects).encode(), cwd=ROOT)
    entries = []
    offset = 0
    for (meta, filename), oid in zip(records, objects):
        require(meta.startswith('100') and filename.startswith(name + '/'), f'Invalid catalog path: {filename}')
        end = data.index(b'\n', offset)
        blob, kind, size = data[offset:end].split()
        require(blob.decode() == oid and kind == b'blob', f'Invalid catalog object: {filename}')
        offset = end + 1 + int(size)
        entries.append(_entry(filename[len(name) + 1:], data[end + 1:offset]))
        offset += 1
    require(offset == len(data), 'Incomplete catalog response from Git')
    return validate({'schema': 1, listed: entries}, listed)


def _legacy_entries(before, listed):
    # Entries before layouts gave machine numbers also listed an identity.
    for entry in before.get(listed, []):
        if isinstance(entry, dict):
            entry.pop('identity', None)
    return validate(before, listed)


def main(argv=None):
    parser = argparse.ArgumentParser(prog='sdk.py catalog', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    command = parser.add_subparsers(dest='command', required=True)
    checking = command.add_parser('check', help='validate catalog/machines and catalog/extensions')
    checking.add_argument('--base', help='a git revision to compare with, such as the pull request target')
    checking.add_argument('--allow-control-changes', action='store_true',
                          help="accept releases that change what saved parameter values mean (a catalog maintainer's approval)")
    checking.add_argument('--allow-carried-cpu', action='store_true',
                          help="accept updates that keep their previous cpu measurement (a catalog maintainer's approval)")
    checking.add_argument('--cache', type=Path, default=CACHE, help='fetched machines (default: local/catalog)')
    fetching = command.add_parser('fetch', help='fetch every published machine and extension at its pinned commit')
    testing = command.add_parser('test', help='fetch, then check every published machine and extension with sdk.py test')
    packaging = command.add_parser('package', help='build and verify standalone .xymod packages for published catalog machines and extensions the loader loads')
    for sub in (fetching, testing):
        sub.add_argument('--cache', type=Path, default=CACHE, help='fetched machines (default: local/catalog)')
        sub.add_argument('--tags', action='store_true', help='also confirm each release tag still names its commit')
        sub.add_argument('--prune', action='store_true',
                         help='then delete fetched folders the catalog no longer pins, such as earlier releases')
        sub.add_argument('--repositories', type=Path, default=os.environ.get(REPOSITORIES_VARIABLE) or None,
                         help='keep each catalog repository in this folder between fetches and take a pinned commit '
                              f'over the network only when it lacks it (default: ${REPOSITORIES_VARIABLE}, else none)')
    packaging.add_argument('--out', type=Path, required=True, help='output folder for <id>.xymod files and index.json')
    add_overwrite_argument(packaging)
    packaging.add_argument('--cache', type=Path, default=CACHE, help='fetched machines (default: local/catalog)')
    packaging.add_argument('--tags', action='store_true', help='also confirm each release tag still names its commit')
    packaging.add_argument('--toolchain', type=Path, help='pinned binutils directory (default: local/toolchain/bin)')
    packaging.add_argument('--compiler', type=Path, help='pinned Blackfin GCC bundle root (default: local/toolchain)')
    packaging.add_argument('--cxx', default='clang++',
                           help='Clang++ with wasm32/wasm-ld, for the browser preview file beside each package')
    packaging.add_argument('--no-previews', action='store_true', help='write no browser preview files')
    previewing = command.add_parser('previews', help="copy a folder of packages (sdk.py catalog package) with each "
                                    "machine's browser preview file, built from the catalog release it was packaged from")
    previewing.add_argument('--packages', type=Path, required=True, help='the verified packages folder (with index.json)')
    previewing.add_argument('--out', type=Path, required=True, help='a new folder for the packages and their previews')
    add_overwrite_argument(previewing)
    previewing.add_argument('--cache', type=Path, default=CACHE, help='fetched machines (default: local/catalog)')
    previewing.add_argument('--cxx', default='clang++', help='Clang++ with wasm32/wasm-ld')
    previewing.add_argument('--jobs', type=int, default=2, help='previews built at once (default: 2)')
    previewing.add_argument('--id', action='append', default=[], metavar='ID',
                            help="build only this machine's preview (repeatable; default: every one); the others are "
                                 'listed with their controls and no preview')
    packaging.add_argument('--id', action='append', default=[], metavar='ID',
                           help='package only this published catalog machine or extension ID (repeatable; default: every one of a kind '
                                'the loader loads that can be a file, naming the others)')
    testing.add_argument('--cxx', default='clang++', help='Clang++ with wasm32/wasm-ld, for synth previews')
    testing.add_argument('--host-cxx', default='c++', help="host C++17 compiler for each machine's tests")
    testing.add_argument('--changed-from', metavar='REVISION',
                         help='test only the entries that differ from the catalog at this git revision '
                              '(every entry is still fetched and in the collection)')
    testing.add_argument('--jobs', type=int, default=1, help='folders checked at once (default: 1)')
    testing.add_argument('--no-cpu', action='store_true', help='skip the CPU estimates')
    testing.add_argument('--keep-going', action='store_true',
                         help='test every entry even after one fails, then fail if any did (the catalog canary)')
    testing.add_argument('--report', type=Path, help="write each entry's result to this JSON file")
    args = parser.parse_args(argv)
    try:
        catalogs = (('machines', CATALOG, load()), ('extensions', EXTENSION_CATALOG, load_extensions()))
        if args.command == 'check':
            for listed, path, entries in catalogs:
                if args.base:
                    before = base_entries(args.base, listed, path)
                    changes(before, entries, args.allow_carried_cpu, cache=args.cache)
                    # A moved release is fetched at both commits to compare its controls.
                    if listed == 'machines':
                        for line in release_controls(before, entries, args.cache, args.allow_control_changes):
                            print(line)
                        stage_records(before, entries, args.cache)
                # Against a base, only the entries this change touches; alone, every entry.
                earlier = {e['id']: e for e in before} if args.base else {}
                for entry in entries:
                    if args.base and release_fields(earlier.get(entry['id'])) == release_fields(entry):
                        continue
                    warning = 'cpu' in entry and cpu_measurement.above_recommended(entry['cpu'])
                    if warning:
                        print(f"WARNING: {entry['id']}: {warning}")
                    labelled = 'cpu' in entry and cpu_measurement.high(entry['cpu'])
                    if labelled:
                        print(f"NOTE: {entry['id']}: {labelled}")
                print(f'PASS: {len(entries)} {listed[:-1]} entr{"y" if len(entries) == 1 else "ies"}; '
                      'IDs are unique.')
            return 0
        if args.command == 'package':
            from . import native
            from .loadable import xymod
            entries = [e for e in catalogs[0][2] if e['status'] == 'published' and implementation_kind(e['kind']) in xymod.KINDS]
            entries += [e for e in catalogs[1][2] if e['status'] == 'published']
            if args.id:
                by_id = {e['id']: e for e in entries}
                require(len(set(args.id)) == len(args.id), 'Duplicate machine ID in --id')
                unknown = [name for name in args.id if name not in by_id]
                require(not unknown, 'Not a published catalog machine or extension the loader loads: ' + ', '.join(unknown))
                entries = [by_id[name] for name in args.id]
            fetched = []
            for entry in entries:
                if args.tags:
                    require(tag_commit(entry['repository'], entry['tag']) == entry['commit'],
                            f"{entry['id']}: tag {entry['tag']} no longer names the catalog's commit")
                fetched.append(fetch(entry, args.cache.resolve()))
            if not args.id:  # a machine named with --id that cannot be a file is refused by package_machines
                reasons = {m.id: native.package_refusal(m) for m in fetched}
                for name, reason in reasons.items():
                    if reason is not None:
                        print(f'SKIPPED: {name}: {reason}')
                fetched = [m for m in fetched if reasons[m.id] is None]
            tools = resolve_toolchain(args.toolchain, args.compiler)
            refused, no_preview = None if args.id else {}, {}
            index = native.package_machines(args.out, *tools, fetched,
                                            catalog_entries={m.id: {**e, 'updated': commit_date(m)}
                                                             for m in fetched for e in entries if e['id'] == m.id},
                                            overwrite=args.overwrite, refused=refused,
                                            preview_cxx=None if args.no_previews else args.cxx, no_preview=no_preview)
            for name, reason in sorted((refused or {}).items()):
                print(f'SKIPPED: {name}: {reason}')
            for name, reason in sorted(no_preview.items()):
                print(f'NO PREVIEW: {name}: {reason}')
            print(f"PASS: packaged {len(index['packages'])} modules "
                  f"(format {index['format']}, interface {index['interface']}): {args.out / 'index.json'}")
            return 0
        if args.command == 'previews':
            from . import package_preview
            from .loadable import verifier
            index, _verified = verifier.verify_package_index(args.packages)
            published = {e['id']: e for e in catalogs[0][2] if e['status'] == 'published'}
            machines, left = {}, {}
            for row in index['packages']:
                entry = published.get(row['id'])
                if row['kind'] == 'extension':
                    continue
                # The release the package was built from, and only that one.
                if entry is None or row.get('source', {}).get('commit') != entry['commit']:
                    left[row['id']] = 'packaged from a release the catalog no longer pins'
                    continue
                machines[row['id']] = fetch(entry, args.cache.resolve())
            unknown = sorted(set(args.id) - {row['id'] for row in index['packages']})
            require(not unknown, 'Not a package in this folder: ' + ', '.join(unknown))
            index, missing = package_preview.add_previews(args.packages, args.out, machines, args.cxx,
                                                          overwrite=args.overwrite, jobs=args.jobs,
                                                          only=set(args.id) or None)
            for name, reason in sorted({**missing, **{k: v for k, v in left.items() if not args.id or k in args.id}}.items()):
                print(f'NO PREVIEW: {name}: {reason}')
            shown = sum('preview' in row for row in index['packages'])
            print(f"PASS: {shown} of {len(index['packages'])} packages have a browser preview: {args.out / 'index.json'}")
            return 0
        found, tested, failures, versions = {}, {}, [], {}
        keep_going = args.command == 'test' and args.keep_going
        for listed, path, entries in catalogs:
            found[listed], tested[listed] = [], []
            earlier = ({e['id']: e for e in base_entries(args.changed_from, listed, path)}
                       if getattr(args, 'changed_from', None) else {})
            published = [e for e in entries if e['status'] == 'published']
            folders = fetch_all(published, args.cache, args.repositories, args.tags, keep_going=keep_going)
            for entry, fetched in zip(published, folders):
                if isinstance(fetched, Exception):
                    failures.append(dict(kind=listed[:-1], id=entry['id'], root=entry['path'], status='fail',
                                         error=f"{entry['id']}: {fetched}"))
                    continue
                found[listed].append(fetched.root)
                versions[fetched.root] = entry['tag']
                # An entry whose keywords alone changed builds as before, so it needs no test of its own.
                if not earlier or release_fields(earlier.get(entry['id'])) != release_fields(entry):
                    tested[listed].append(fetched.root)
                print(f"Fetched {fetched.id} {entry['tag']} ({entry['commit'][:12]}): {fetched.root}")
        # Every published machine and extension, in catalog order: a collection for any build command.
        if not failures:
            collection = write_collection(args.cache, found['machines'], found['extensions'], versions=versions)
            print(f'Collection: {collection} (pass it to build, compile or kit with --collection)')
        if args.prune and not failures:
            for name in prune(args.cache, [f for folders in found.values() for f in folders]):
                print(f'Removed {name}: the catalog no longer pins it')
        if args.command != 'test':
            return 0
        if args.changed_from:
            # For a change to the catalog alone: the other entries passed against this same SDK.
            print(f"Testing {len(tested['machines'])} machine and {len(tested['extensions'])} extension "
                  f'entries that differ from {args.changed_from}')
        if tested['machines'] or tested['extensions'] or failures:
            from .machine_test import main as test
            return test([*(f'--machine={folder}' for folder in tested['machines']),
                         *(f'--extension={folder}' for folder in tested['extensions']),
                         '--cxx', args.cxx, '--host-cxx', args.host_cxx, '--jobs', str(args.jobs),
                         *(['--no-cpu'] if args.no_cpu else []),
                         *(['--keep-going'] if args.keep_going else []),
                         *(['--report', str(args.report)] if args.report else [])], fetch_failures=failures)
        return 0
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print('FAIL: ' + str(error), file=sys.stderr)
        return 1
