"""Shared local build utilities and stock firmware compatibility boundary."""
import argparse
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import sysconfig
import xml.etree.ElementTree as ET

from .formats import elf32, header, ldr, mapped_offset, require, sha

# Child processes never open a console window on Windows.
NO_WINDOW = getattr(subprocess, 'CREATE_NO_WINDOW', 0)

ROOT = Path(__file__).resolve().parents[1]
MAX_FILE = 16 * 1024 * 1024
PROFILE = 'profiles/opxy-1.2.1.json'
TOOLCHAINS = 'profiles/toolchains.json'
TOOLCHAIN_HOME = 'local/toolchain'  # where `sdk.py toolchain fetch` installs
TOOLCHAINS_SHA256 = '9731ace30295d43b845f742c2863ac30320bbc1bdfed368c0903fca4666f6e82'
# Additional exclusions, not a complete map of critical code. The exact source,
# module and whole-output pins remain the stronger reference boundary.
PROTECTED = (
    (0x11a00000, 0x11a0c000),  # Startup/entry payload
    (0x8c03d000, 0x8c0d0380),  # OS block containing storage/partition/reboot code
    (0x8d517b94, 0x8d517d64),  # Simple factory/callbacks
    (0x8d5051c4, 0x8d505220),  # Shared default voice callbacks
    (0x8d506896, 0x8d5068bc),  # Simple registration
    (0x84050780, 0x840507ac),  # Simple method table
    (0x840479f4, 0x840479f8),  # Stock amplitude constant
    (0x84047f8c, 0x84047f94),  # Simple name
    (0x840481e8, 0x84048208),  # Simple label pointers
    (0x84047b6c, 0x84047b74),  # Stock shape label
)


PATCH_KINDS = ('heap', 'table', 'limit', 'text', 'hook', 'startup', 'move')


def reviewed_protected_edit(patch, profile=None):
    """A fixed-byte edit reviewed inside protected code: one of the l2_loader capability's moves of stock's
    debug-log ring (tooling/l2_loader.py RING_SITES, check_profile: each changes only the immediate of
    `R0/R1 = imm32`, from the ring's start to its new home), and only as that capability's build edit."""
    from .full_memory import place_for
    from .l2_loader import RING_SITES, SERVICE
    place = place_for(profile) if profile else (lambda a: a)
    sites = {place(site) for site in RING_SITES}
    return (patch.get('kind') == 'limit' and patch.get('service') == SERVICE and patch.get('build') is True and
            int(patch['address'], 16) in sites and patch.get('length') == 8)


def check_patch_boundaries(profile, count):
    """Well-formed, non-overlapping edits; hooks are the only kind whose bytes the build computes."""
    from .startup_label import allowed as startup_label_allowed
    occupied = set()
    require(len(profile['patches']) == count, f'Expected {count} reviewed edit intervals')
    for patch in profile['patches']:
        kind = patch.get('kind')
        require(kind in PATCH_KINDS, 'Unknown edit kind')
        start = int(patch['address'], 16)
        before = bytes.fromhex(patch['before'])
        end = start + len(before)
        require(before and len(before) == patch['length'] and 0 <= start < end <= 0x100000000, 'Invalid instruction edit')
        require('service' not in patch or patch['service'] in profile.get('services', {}), 'Undeclared service')
        require('profiling' not in patch or (patch['profiling'] is False and kind == 'hook'),
                'Invalid profiling hook')
        if 'after' in patch:
            after = bytes.fromhex(patch['after'])
            # Optional hooks, and a service's text, limit and move edits, stay stock in builds that leave them out.
            require(len(after) == len(before) and (after != before or
                    (kind == 'hook' and ('service' in patch or 'profiling' in patch)) or
                    (kind in ('text', 'limit', 'move') and 'service' in patch)),
                    'Invalid instruction edit')
        else:
            require(kind in ('hook', 'startup'), 'Heap, table, limit, text and move edits carry their reviewed bytes')
        if kind == 'text':
            # A stock string rewritten in place: printable text, then at least one NUL.
            for data in (before, bytes.fromhex(patch['after'])):
                text = data.rstrip(b'\0')
                require(len(text) < len(data) and all(0x20 <= c < 0x7f for c in text), 'Invalid text edit')
        if kind == 'hook':
            require(isinstance(patch.get('symbol'), str) and patch['symbol'] and type(patch.get('call')) is bool,
                    'A hook names its module symbol and call/jump form')
        # A site several services need has one hook (firmware.hook_symbol): `symbols` maps
        # each service to the handler a build with it enters, the first active one winning.
        # Whenever the record's service is active one of them is, so `symbol` is one of them.
        # A hook every build applies (no service) may also map services to handlers that
        # replace its own in a build with one of them; `symbol` is then none of those.
        if 'symbols' in patch:
            shared, services = patch['symbols'], profile.get('services', {})
            require(kind == 'hook' and isinstance(shared, dict) and shared and
                    all(s in services and isinstance(v, str) and v for s, v in shared.items()) and
                    (patch['symbol'] in shared.values() and 'service' in patch and
                     set(services[patch['service']]) == {u for s in shared for u in services[s]} or
                     patch['symbol'] not in shared.values() and 'service' not in patch and 'profiling' not in patch),
                    'A shared hook maps the services that use its site to module symbols')
        # Protected code is only ever redirected into the module by a hook whose
        # destination the build verifies, or by the separately reviewed startup label.
        require(kind != 'startup' or startup_label_allowed(profile, patch), 'Unexpected startup label edit')
        # A data move may change the immediate of exactly the audited sites listed in data_moves.PROTECTED_SITES
        # (data_moves.check_profile verifies that only the immediate changes, by the block's delta).
        from .data_moves import PROTECTED_SITES
        from .full_memory import place_for
        place = place_for(profile)
        protected = tuple((place(lo), place(lo) + (hi - lo)) for lo, hi in PROTECTED)
        require(kind in ('hook', 'startup') or reviewed_protected_edit(patch, profile) or
                (kind == 'move' and start in PROTECTED_SITES and end - start == 8) or
                not any(start < hi and lo < end for lo, hi in protected), 'Protected code/data edit')
        positions = set(range(start, end))
        require(not occupied.intersection(positions), 'Overlapping instruction edits')
        occupied.update(positions)


def read(path):
    path = Path(path)
    require(path.is_file() and path.stat().st_size <= MAX_FILE, f'Missing/oversized input: {path}')
    return path.read_bytes()


def document(path):
    return json.loads(read(path))


def save_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def child(root, relative):
    require(isinstance(relative, str) and relative and '\\' not in relative and ':' not in relative,
            'Expected relative POSIX path')
    require(not relative.startswith('/') and all(p not in ('', '.', '..') for p in relative.split('/')),
            'Unsafe relative path')
    path = (root / relative).resolve()
    require(path.is_relative_to(root.resolve()), 'Path escapes its root')
    return path


def reviewed_profile_sha256():
    """The reviewed profile digest. One constant, shared with the browser builder that enforces it too."""
    # Not a kit input of its own (kit_reuse): the profile it must match is read and recorded, so a reused kit still
    # stands only while this digest names it.
    from .kit_reuse import untraced
    with untraced():
        text = read(ROOT / 'builder/core.mjs').decode('utf-8')
    match = re.search(r"^export const PROFILE_SHA256 = '([0-9a-f]{64})';$", text, re.MULTILINE)
    require(match, 'Missing reviewed profile digest')
    return match.group(1)


def config():
    """The firmware profile: stock 1.2.1 hashes, the reservation, every edit and the identity rules."""
    data = read(ROOT / PROFILE)
    require(sha(data) == reviewed_profile_sha256(), 'Reviewed firmware profile changed')
    profile = json.loads(data)
    require(profile['schema'] == 1 and profile['id'] == 'opxy-1.2.1', 'Incompatible profile')
    check_patch_boundaries(profile, len(profile['patches']))
    return profile


def host_platform():
    """Pin key of the running host, such as windows-x86_64 or darwin-arm64."""
    system, machine = platform.system().lower(), platform.machine().lower()
    if system.startswith(('msys_nt', 'cygwin', 'mingw')):
        system = 'windows'  # MSYS2/Cygwin Python runs the same Windows executables
    if system == 'windows' and not machine:
        # Windows Python asks WMI for the processor and falls back to PROCESSOR_ARCHITECTURE;
        # under parallel builds the query can fail in a shell without that variable, leaving
        # it empty. A native Windows interpreter's own build platform (win-amd64, win-arm64)
        # still holds; MinGW and 32-bit builds keep failing with the no-tools message.
        machine = sysconfig.get_platform().rpartition('-')[2]
    return system + '-' + {'amd64': 'x86_64', 'aarch64': 'arm64'}.get(machine, machine)


# The profile names the Windows reference build. Each additional release host
# must reproduce its own bytes with its pinned tools (docs/toolchain.md).
ADDITIONAL_RELEASE_HOSTS = ('darwin-arm64',)


def check_toolchains(pins):
    require(pins['schema'] == 1, 'Incompatible toolchain pins')
    require(all('executable_suffix' in host for host in pins['hosts'].values()), 'Missing executable suffix')
    for name in (pins['release'], *ADDITIONAL_RELEASE_HOSTS):
        host = pins['hosts'].get(name, {})
        require(host.get('tools') and host.get('compiler'), f'Release host {name} needs pinned tools and compiler')
    return pins


def toolchains():
    """Reviewed tool pins for each build host."""
    data = read(ROOT / TOOLCHAINS)
    require(sha(data) == TOOLCHAINS_SHA256, 'Reviewed toolchain pins changed')
    return check_toolchains(json.loads(data))


def require_release_host():
    """Publishing and independent verification use the same pinned host family."""
    hosts = (toolchains()['release'], *ADDITIONAL_RELEASE_HOSTS)
    host = host_platform()
    require(host in hosts, f'Release packages and browser kits require {" or ".join(hosts)} (running on {host})')


def host_pins(kind):
    """Reviewed file hashes of this host's 'tools' or 'compiler', and its executable suffix."""
    host = toolchains()['hosts'].get(host_platform(), {})
    require(kind in host, f'No reviewed Blackfin {kind} for {host_platform()} (docs/toolchain.md)')
    return host[kind], host['executable_suffix']


def resolve_toolchain(toolchain=None, compiler=None):
    """--toolchain and --compiler, defaulting to the fetched toolchain folder."""
    home = ROOT / TOOLCHAIN_HOME
    if toolchain is None or compiler is None:
        require(home.is_dir(), 'No --toolchain/--compiler given and nothing in local/toolchain; '
                'run: python sdk.py toolchain fetch')
    return Path(toolchain or home / 'bin'), Path(compiler or home)


def tool_paths(directory):
    directory = Path(directory).resolve()
    pins, suffix = host_pins('tools')
    result = {}
    for name, expected in pins.items():
        path = directory / ('bfin-elf-' + name + suffix)
        require(sha(read(path)) == expected, f'Tool hash mismatch: {path}')
        result[name] = path
    return result


def execute(args):
    return subprocess.check_output([str(a) for a in args], stderr=subprocess.STDOUT, text=True, timeout=120,
                                   **hidden_process())


def hidden_process():
    return dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}


def add_overwrite_argument(parser):
    parser.add_argument('--overwrite', action='store_true',
                        help='first delete --out with everything in it if it already exists')


def wipe_output(path, keep):
    """Delete an existing output folder, refusing any that holds the checkout, the working folder, home or an input."""
    require(path.is_dir(), f'Output exists and is not a folder: {path}')
    protected = [Path.cwd().resolve(), Path.home().resolve(), ROOT, *(Path(os.path.abspath(k)).resolve() for k in keep)]
    require(not any(p.is_relative_to(path) for p in protected),
            f'Refusing to overwrite a folder holding the working folder, the checkout, your home or an input: {path}')
    require(not path.is_relative_to(ROOT) or path.is_relative_to(ROOT / 'local'),
            'Inside the checkout, only local/ can be overwritten')
    shutil.rmtree(path)


def fresh_output(path, overwrite=False, keep=()):
    """A new empty folder; with `overwrite`, an existing one is deleted first. `keep` lists inputs it must not hold."""
    given = Path(os.path.abspath(path))
    if overwrite and given.exists():
        require(not given.is_symlink(), f'Refusing to overwrite a link: {given}')
        wipe_output(given.resolve(), keep)
    path = Path(path).resolve()
    require(not path.exists(), f'Output already exists; choose a new directory or pass --overwrite: {path}')
    path.mkdir(parents=True)
    return path
