"""Project companions: the `.oxy` file beside a `.xy` project that says which machine
each of its numbers meant.

Projects save a track's machine by engine, effect and page number, and those numbers
belong to the layout of the firmware that saved them. A companion records them by
machine ID, so firmware with another layout can open the project with the right
machines. Stock never reads it. The format is in docs/projects.md."""
import argparse
import base64
import binascii
import json
from pathlib import Path
import re
import struct
import zlib

from .formats import require
from .machines import check_layout_numbers, read_layout, reject_constant
from .pipeline import config
from .stock_tables import EFFECT_COUNT, ENGINE_COUNT

FORMAT = 'open-xy-project'
VERSION = 1
SUFFIX = '.oxy'
LIMIT = 144 * 1024
MACHINES = 'open-xy.machines'
MACHINES_VERSION = 1
# What track control machines keep with a project, base64 by machine ID, and
# the stock role's controls kept aside for each aux track pattern a machine took
# over, by track and pattern index.
CONTROL = 'open-xy.control'
CONTROL_VERSION = 1
# What each instrument track's note player keeps with the project (SDK 1.41, projectState):
# its machine ID and its bytes, base64, by track index "0".."7".
PLAYERS = 'open-xy.players'
PLAYERS_VERSION = 1
PLAYER_KEYS = {str(i) for i in range(8)}
# A player's bytes: at most 1024, or the more it declares (resources.projectStateBytes, SDK 1.44).
PLAYER_STATE_BYTES = 1024
# What each player type number of the saving firmware meant, by machine ID (ProjectCompanion.cpp
# write_player_types). A section of its own: a row with "player" in open-xy.machines voids that section,
# and with it the whole companion, for a reader before it.
PLAYER_TYPES = 'open-xy.player-types'
PLAYER_TYPES_VERSION = 1
# The types a build gives its own players; stock's (0..4) are never translated.
OWN_PLAYER_TYPES = range(6, 32)
# What a listed player this firmware lacks, or a type two listed players claim, becomes: stock's own
# fallback for a type no player has, Arpeggio.
PLAYER_FALLBACK = 2
# Distinct players open-xy.player-types may list, as many as the firmware reader holds (kMostPlayers).
PLAYER_LIMIT = 32
# The track and pattern keys of open-xy.control's aux section: indices 0..15.
AUX_KEYS = {str(i) for i in range(16)}
# owner.name: the owner is a GitHub user or organisation, lowercased; `open-xy` is the SDK's.
SECTION_NAME = re.compile(r'[a-z0-9][a-z0-9-]*(\.[a-z0-9][a-z0-9-]*)+')
# The machine IDs a companion may list, the firmware reader's rule (ProjectCompanion.cpp
# machine_name): a lowercase letter, then lowercase letters, digits or _, at most 15.
MACHINE_ID = re.compile(r'[a-z][a-z0-9_]{0,14}')
# Distinct machines one section may list, as many as the firmware reader holds: more
# than one firmware numbers (test_stock_tables), so it reads every companion it writes.
MACHINE_LIMIT = 256
# Engine and effect numbers a pattern can hold registered, the relocated tables' counts
# (ProjectCompanion.cpp kNumbers and kEffectNumbers); others are never mapped.
NUMBERS, EFFECT_NUMBERS = ENGINE_COUNT, EFFECT_COUNT
# What a listed machine missing here, or a number two listed machines claim, becomes:
# Prism on an instrument track, no effect on a send.
FALLBACK = {'engine': 18, 'effect': 0}



def version_is(value, number):
    """Whether an object's version is that integer: a boolean is not one, as the firmware reader's natural() says."""
    return type(value.get('version')) is int and value['version'] == number

def companion_path(project):
    project = Path(project)
    require(project.suffix == '.xy', f'{project} is not a .xy project')
    return project.with_suffix(SUFFIX)


# A companion whose players did not fit beside its step locks names its players' part
# (song@players.oxy: the same envelope, binding the same project, holding open-xy.players) by the
# part's size and CRC-32 (ProjectCompanion.cpp write_part), so a part from another save is never
# read with it; or says "unwritten" when the save could not write it.
PARTS = 'open-xy.parts'
PART_NAME = '@players.oxy'


def part_path(project):
    """song.xy -> song@players.oxy: an .oxy, so whatever shows or copies companions takes it too."""
    project = Path(project)
    return project.with_name(project.stem + PART_NAME)


def part_status(document, project):
    """None for a companion without a players' part (none named, open-xy.parts not version 1, or
    its own open-xy.players, which the firmware reads instead); else 'ok', 'missing', 'stale'
    (another save's part, another project's, or not a valid part) or 'unwritten' (the save could
    not write it), as the firmware reader decides (apply_companion, parts_section, read_part)."""
    section = document['sections'].get(PARTS)
    if not isinstance(section, dict) or type(section.get('version')) is not int or section['version'] != 1:
        return None
    named = section.get('players')
    if named == 'unwritten':
        return 'unwritten'
    if not isinstance(named, dict) or PLAYERS in document['sections']:
        return None
    path = part_path(project)
    if not path.is_file():
        return 'missing'
    raw = path.read_bytes()
    if named.get('bytes') != len(raw) or named.get('crc32') != '%08x' % zlib.crc32(raw):
        return 'stale'
    try:
        part = json.loads(raw)
    except ValueError:
        return 'stale'
    if not isinstance(part, dict) or part.get('format') != FORMAT or not version_is(part, VERSION):
        return 'stale'
    sections = part.get('sections')
    players = sections.get(PLAYERS) if isinstance(sections, dict) else None
    if part.get('project') != document.get('project') or not isinstance(players, dict) or not version_is(players, 1) \
            or not isinstance(players.get('tracks'), dict):
        return 'stale'
    return 'ok'


def binding(data):
    """What ties a companion to the project bytes it describes."""
    return {'bytes': len(data), 'crc32': f'{zlib.crc32(data):08x}'}


def parse(raw):
    """A companion's document, checked. ValueError means a reader ignores the whole file
    and trusts the project's numbers, as stock does."""
    require(len(raw) <= LIMIT, f'a companion is at most {LIMIT} bytes')
    value = json.loads(raw.decode('utf-8'), parse_constant=reject_constant)
    require(isinstance(value, dict) and value.get('format') == FORMAT, f'not an {FORMAT} companion')
    require(type(value.get('version')) is int and 1 <= value['version'], 'invalid companion version')
    require(value['version'] <= VERSION, f"companion version {value['version']} is newer than {VERSION}")
    project = value.get('project')
    require(isinstance(project, dict) and type(project.get('bytes')) is int and project['bytes'] >= 0 and
            isinstance(project.get('crc32'), str) and re.fullmatch(r'[0-9a-f]{8}', project['crc32']),
            'invalid project binding')
    sections = value.get('sections')
    require(isinstance(sections, dict), 'sections must be an object')
    for name, section in sections.items():
        require(SECTION_NAME.fullmatch(name), f'invalid section name {name!r}: use owner.name')
        require(isinstance(section, dict) and type(section.get('version')) is int and section['version'] >= 1,
                f'{name}: a section is an object with a positive integer version')
    machines = sections.get(MACHINES)
    if machines and machines['version'] <= MACHINES_VERSION:
        require(isinstance(machines.get('profile'), str) and isinstance(machines.get('machines'), dict),
                f'{MACHINES}: needs a profile and machines')
        check_machines(machines['machines'])
    # open-xy.control's entries are read one by one, as the firmware reads them,
    # skipping a malformed one (kept_data, aux_kept): none voids the companion.
    return value


def check_machines(machines):
    """A machines section's numbers by machine ID: an engine and page, or an effect and
    page, each an integer."""
    require(len(machines) <= MACHINE_LIMIT, f'{MACHINES}: lists more than {MACHINE_LIMIT} machines')
    for name, identity in machines.items():
        require(MACHINE_ID.fullmatch(name), f'{MACHINES}: invalid machine ID {name!r}')
        require(isinstance(identity, dict) and set(identity) in ({'engine', 'page'}, {'effect', 'page'}) and
                all(type(n) is int for n in identity.values()), f'{name}: invalid numbers in {MACHINES}')
    return machines


def describes(document, data):
    return document['project'] == binding(data)


def saved_numbers(document, data, profile=None):
    """The saving firmware's numbers by machine ID, or None when the companion does not
    describe these project bytes (stock or another tool saved the project since), is for
    another firmware, or has no machines section this reader knows."""
    section = document['sections'].get(MACHINES)
    if not describes(document, data) or not section or section['version'] > MACHINES_VERSION:
        return None
    if section['profile'] != (profile or config()['id']):
        return None
    return section['machines']


def kept_data(document, data):
    """What each track control machine kept with these project bytes, by machine ID."""
    section = document['sections'].get(CONTROL)
    if not describes(document, data) or not section or section['version'] > CONTROL_VERSION:
        return {}
    machines = section.get('machines', {})
    result = {}
    for name, kept in (machines.items() if isinstance(machines, dict) else ()):
        try:
            result[name] = base64.b64decode(kept, validate=True) if isinstance(kept, str) else None
        except binascii.Error:
            continue
        if result[name] is None:
            del result[name]
    return result


def aux_kept(document, data):
    """The stock role's eight controls kept aside for each aux track pattern a machine
    held in these project bytes, by track and pattern index; the firmware gives them
    back on release, or after a load when it lacks the machine."""
    section = document['sections'].get(CONTROL)
    if not describes(document, data) or not section or section['version'] > CONTROL_VERSION:
        return {}
    # As the firmware reads it (TrackControlProject.cpp): an entry that is not a
    # track and pattern index with eight words of base64 is skipped, as are early
    # test builds' per-track entries ("machine", "controls").
    def controls(value):
        try:
            data = base64.b64decode(value, validate=True) if isinstance(value, str) else b''
        except binascii.Error:
            return None
        return list(struct.unpack('<8i', data)) if len(data) == 32 else None
    aux = section.get('aux', {})
    result = {}
    for track, patterns in (aux.items() if isinstance(aux, dict) else ()):
        if track not in AUX_KEYS or not isinstance(patterns, dict):
            continue
        held = {int(pattern): controls(value) for pattern, value in patterns.items() if pattern in AUX_KEYS}
        held = {pattern: value for pattern, value in held.items() if value is not None}
        if held:
            result[int(track)] = held
    return result


# Whole groups of four, '=' only to pad the last (ProjectCompanion.cpp Parser::base64).
PLAYER_STATE_BASE64 = re.compile(r'(?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{2}==|[A-Za-z0-9+/]{3}=)?')


def player_states(document, data, rooms=None, project=None):
    """What each instrument track's note player kept with these project bytes, by track
    index: (player ID, bytes). As the firmware reads it (ProjectCompanion.cpp,
    PlayerProject.cpp), an entry is kept whole or not at all: a track key "0".."7", a
    valid machine ID and 1..PLAYER_STATE_BYTES bytes of base64, or up to the room `rooms`
    gives that ID (a player declaring projectStateBytes, SDK 1.44); anything else is skipped,
    never cut short. A newer section version gives nothing. Given the `project` path, players
    in the companion's part are read from it when part_status finds it 'ok'; without it, or
    any other status, such a companion's players are {}."""
    section = document['sections'].get(PLAYERS)
    if section is None and project is not None and part_status(document, project) == 'ok':
        section = json.loads(part_path(project).read_bytes())['sections'][PLAYERS]
    if not describes(document, data) or not isinstance(section, dict) or not version_is(section, PLAYERS_VERSION):
        return {}
    tracks = section.get('tracks')
    result = {}
    for track, entry in (tracks.items() if isinstance(tracks, dict) else ()):
        if track not in PLAYER_KEYS or not isinstance(entry, dict):
            continue
        player, state = entry.get('player'), entry.get('state')
        if not isinstance(player, str) or not MACHINE_ID.fullmatch(player) or not isinstance(state, str):
            continue
        if not PLAYER_STATE_BASE64.fullmatch(state):  # padding only at the very end
            continue
        try:
            kept = base64.b64decode(state, validate=True)
        except binascii.Error:
            continue
        if 1 <= len(kept) <= (rooms or {}).get(player, PLAYER_STATE_BYTES):
            result[int(track)] = (player, kept)
    return result


def saved_player_types(document, data, profile=None):
    """The saving firmware's player types by machine ID (open-xy.player-types), or None when the
    companion does not describe these bytes or has no such section that applies: one of another version
    or profile, or whose players are not each a valid ID with a non-negative integer, at most
    PLAYER_LIMIT, translates nothing (ProjectCompanion.cpp player_types_section)."""
    section = document['sections'].get(PLAYER_TYPES)
    if not describes(document, data) or not isinstance(section, dict) or not version_is(section, PLAYER_TYPES_VERSION):
        return None
    players = section.get('players')
    if section.get('profile') != (profile or config()['id']) or not isinstance(players, dict) or len(players) > PLAYER_LIMIT:
        return None
    if not all(MACHINE_ID.fullmatch(name) and type(n) is int and n >= 0 for name, n in players.items()):
        return None
    return players


def named_players(document, data, project=None):
    """The player ID open-xy.players gives each instrument track's entry the firmware takes whole (a valid
    ID and at least one byte of valid base64, whatever that player's room), by track index; from the
    players' part too when given the project's path, as player_states reads it."""
    section = document['sections'].get(PLAYERS)
    if section is None and project is not None and part_status(document, project) == 'ok':
        section = json.loads(part_path(project).read_bytes())['sections'][PLAYERS]
    if not describes(document, data) or not isinstance(section, dict) or not version_is(section, PLAYERS_VERSION):
        return {}
    tracks = section.get('tracks')
    if not isinstance(tracks, dict):
        return {}
    named = {}
    for track, entry in tracks.items():
        if track not in PLAYER_KEYS or not isinstance(entry, dict):
            continue
        player, state = entry.get('player'), entry.get('state')
        if isinstance(player, str) and MACHINE_ID.fullmatch(player) and isinstance(state, str) and \
                PLAYER_STATE_BASE64.fullmatch(state) and base64.b64decode(state):
            named[int(track)] = player
    return named


def player_translation(document, data, layout, current=None, project=None, profile=None):
    """Each saved player type and this firmware's for it, as the firmware reader translates a project's
    player types (ProjectCompanion.cpp fill_player_map), for a companion whose machines apply: by
    open-xy.player-types; or, without that section, by what open-xy.players names, where `current` gives the
    type each track's current pattern holds: that type meant the track's player, where no other track gives
    the type another ID and the ID no other type. A player missing from `layout`, or a type two listed
    players claim, becomes PLAYER_FALLBACK. Types not given, and stock's, are read as saved."""
    if saved_numbers(document, data, profile) is None:
        return {}
    here = {name: row['player'] for name, row in layout.items() if 'player' in row}
    if PLAYER_TYPES in document['sections']:
        saved = saved_player_types(document, data, profile) or {}
        claims, result = {}, {}
        for name, old in saved.items():
            if old in OWN_PLAYER_TYPES:
                claims[old] = claims.get(old, 0) + 1
                result[old] = here.get(name, PLAYER_FALLBACK)
        return {old: PLAYER_FALLBACK if claims[old] > 1 else n for old, n in result.items()}
    owners = {}
    for track, player in named_players(document, data, project).items():
        if (current or {}).get(track) in OWN_PLAYER_TYPES:
            owners.setdefault(current[track], set()).add(player)
    types_of = {}
    for old, players in owners.items():
        for player in players:
            types_of.setdefault(player, set()).add(old)
    return {old: here.get(next(iter(players)), PLAYER_FALLBACK) for old, players in owners.items()
            if len(players) == 1 and len(types_of[next(iter(players))]) == 1}


def translation(saved, layout):
    """Each saved (slot, number) and what it is in `layout`: the machine's own number
    there, or None when the machine is not in it, which a reader opens as FALLBACK.
    An engine or effect number two listed machines claim is None too: neither can be
    trusted. Numbers not listed, or outside the records (NUMBERS, EFFECT_NUMBERS), stay as they are.
    Pages, which projects do not save and sample engines share, map without that rule."""
    result, claims = {}, {}
    for name, identity in saved.items():
        here = layout.get(name)
        for slot, number in identity.items():
            # Effects share stock's FX page; a page means nothing without its engine.
            if slot == 'page' and 'effect' in identity:
                continue
            if slot != 'page' and not 0 <= number < (EFFECT_NUMBERS if slot == 'effect' else NUMBERS):
                continue
            claims[(slot, number)] = claims.get((slot, number), 0) + 1
            result[(slot, number)] = here.get(slot) if here and set(here) == set(identity) else None
    return {key: None if key[0] != 'page' and claims[key] > 1 else number for key, number in result.items()}


def companion(data, layout, previous=None, profile=None, kept=None, aux=None, home=None, copies=None):
    """The companion for project bytes `data` saved with `layout`, what track control
    machines `kept` (bytes by machine ID) and the role's eight controls kept for `aux`
    track patterns machines held (by track and pattern index), as the firmware writes
    it. `home` is the project's path on the device and its stamp, `copies` the numbers of the
    machines yet to hear that it is a copy. Other sections are kept from `previous` only while it
    still describes the same bytes."""
    sections = {}
    if previous and describes(previous, data):
        sections = {name: section for name, section in previous['sections'].items() if name not in (MACHINES, PLAYER_TYPES)}
    # Match the device's companion table: engines and effects in open-xy.machines, players' types by ID in
    # open-xy.player-types (only with players). Players keep state in their own section.
    numbers = check_layout_numbers(layout, 'the layout')
    sections[MACHINES] = {'version': MACHINES_VERSION, 'profile': profile or config()['id'],
                          'machines': {name: row for name, row in numbers.items() if 'player' not in row}}
    players = {name: row['player'] for name, row in numbers.items() if 'player' in row}
    if players:
        sections[PLAYER_TYPES] = {'version': PLAYER_TYPES_VERSION, 'profile': profile or config()['id'],
                                  'players': players}
    if kept or aux:
        sections[CONTROL] = {'version': CONTROL_VERSION}
    if kept:
        sections[CONTROL]['machines'] = {name: base64.b64encode(value).decode() for name, value in kept.items()}
        if home:
            sections[CONTROL]['home'] = base64.b64encode(home[0].encode()).decode()
            sections[CONTROL]['home-stamp'] = '%08x' % home[1]
        if copies:
            sections[CONTROL]['copies'] = {name: '%08x' % number for name, number in copies.items()}
    if aux:
        sections[CONTROL]['aux'] = {str(track): {str(pattern): base64.b64encode(struct.pack('<8i', *controls)).decode()
                                                 for pattern, controls in patterns.items()}
                                    for track, patterns in aux.items()}
    return canonical({'format': FORMAT, 'version': VERSION, 'project': binding(data), 'sections': sections})


def canonical_json(document):
    """The one form writers emit, so equal documents are equal bytes and diff line by line."""
    return (json.dumps(document, indent=2, sort_keys=True) + '\n').encode('utf-8')


def canonical(document):
    """A companion's bytes."""
    raw = canonical_json(document)
    require(len(raw) <= LIMIT, f'the companion would exceed {LIMIT} bytes')
    return raw


def main(argv=None):
    parser = argparse.ArgumentParser(prog='sdk.py project', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    command = parser.add_subparsers(dest='command', required=True)
    writing = command.add_parser('write', help="write each project's companion from the layout that saved it")
    writing.add_argument('--layout', type=Path, required=True, help='layout.json of the firmware that saved the projects')
    checking = command.add_parser('check', help="report whether each project's companion applies to it")
    for sub in (writing, checking):
        sub.add_argument('projects', type=Path, nargs='+', help='.xy project files')
    args = parser.parse_args(argv)
    try:
        layout = read_layout(args.layout) if args.command == 'write' else None
        for project in args.projects:
            data, path = project.read_bytes(), companion_path(project)
            previous = None
            if path.exists():
                try:
                    previous = parse(path.read_bytes())
                except ValueError as error:
                    if args.command == 'check':
                        raise ValueError(f'{path}: {error}') from error
            if args.command == 'write':
                path.write_bytes(companion(data, layout, previous))
                print(f'wrote {path}')
            elif previous is None:
                print(f'{project}: no companion; its numbers are read as saved')
            else:
                saved = saved_numbers(previous, data)
                print(f'{project}: ' + (f"companion applies: {', '.join(sorted(saved))}" if saved is not None else
                                        'companion does not describe this project; its numbers are read as saved'))
                players = saved_player_types(previous, data) if saved is not None else None
                if players:
                    print(f"{project}: players: {', '.join(sorted(players))}")
                status = part_status(previous, project)
                if status:
                    print(f'{project}: players part {status}' + ('' if status == 'ok' else '; players not in the companion start fresh'))
    except (ValueError, OSError) as error:
        parser.exit(1, f'FAIL: {error}\n')
    return 0
