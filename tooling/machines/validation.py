"""Open-XY machines / validation."""
import json
import re
from ..contributors import validate_native_assembly
from ..definitions import (
    KEPT_POOL_BYTES, KEPT_RECORD_BYTES, PLAYERS_PART_LIMIT, PLAYER_TIMED_STEP_SDK,
    PROJECT_STATE_DEFAULT
)
from ..formats import require
from .discovery import _relative
from .model import (
    ASSEMBLY_SUFFIXES, NATIVE, NATIVE_FIELDS, NATIVE_NAME, NATIVE_SOURCE_BYTES, NATIVE_STACK_BYTES,
    NATIVE_STATE_BYTES, NATIVE_UNITS, NativeUnit, PRESET_BYTES, PRESET_COUNT, PRESET_NAME,
    REGION_FLAGS, REGION_GAIN, REGION_INTEGERS, REGION_NEUTRAL, REGION_REQUIRED, SAMPLE_BASES,
    SAMPLE_BYTES, SAMPLE_COUNT, SAMPLE_NAME, SAMPLE_RATE, Sample, WAVE_FORMAT_EXTENSIBLE,
    WAVE_FORMAT_PCM, tree
)
from .versions import require_sdk


def sample_path(identity, name):
    """Where a machine's own sample is installed, and how its presets name it."""
    return f'content/samples/{identity}/{name}.wav'


def wav_format(data):
    """(format tag, channels, rate, bits per sample, data bytes, block align) of a RIFF
    WAVE file, from its chunks. Python's wave module isn't used: whether it reads
    WAVE_FORMAT_EXTENSIBLE depends on the Python version (3.12 added it)."""
    require(len(data) >= 12 and data[:4] == b'RIFF' and data[8:12] == b'WAVE', 'no RIFF WAVE header')
    fmt = size = None
    at = 12
    while at + 8 <= len(data):
        tag, length = data[at:at + 4], int.from_bytes(data[at + 4:at + 8], 'little')
        require(at + 8 + length <= len(data), f'its {tag.decode("latin-1")!r} chunk runs past the end of the file')
        if tag == b'fmt ':
            require(fmt is None and length >= 16, 'one fmt chunk of at least 16 bytes')
            body = data[at + 8:at + 24]
            fmt = tuple(int.from_bytes(body[a:b], 'little') for a, b in ((0, 2), (2, 4), (4, 8), (14, 16), (12, 14)))
        elif tag == b'data':
            require(fmt is not None and size is None, 'one data chunk, after the fmt chunk')
            size = length
        at += 8 + length + (length & 1)
    require(fmt is not None and size is not None, 'no fmt or data chunk')
    return (*fmt[:4], size, fmt[4])


def read_samples(root, folder):
    """Each <name>.wav in the machine's samples folder, by name: 16-bit PCM (format 1) at
    44.1 kHz, mono or stereo, at most SAMPLE_BYTES each."""
    path = root / _relative(root, folder)
    require(path.is_dir(), 'samples names a folder: ' + folder)
    files = sorted(p for p in path.iterdir() if p.suffix != '.md' and not p.name.startswith('.'))
    require(0 < len(files) <= SAMPLE_COUNT, f'A samples folder holds 1 to {SAMPLE_COUNT} samples')
    samples = {}
    for file in files:
        require(file.is_file() and file.resolve() == file and file.suffix == '.wav' and SAMPLE_NAME.fullmatch(file.stem),
                f'Invalid sample file {file.name}: <name>.wav, the name lowercase letters, digits, - and _, at most 24')
        require(file.stat().st_size <= SAMPLE_BYTES, f'{file.name}: a sample is at most {SAMPLE_BYTES} bytes')
        try:
            tag, channels, rate, bits, size, align = wav_format(file.read_bytes())
        except ValueError as error:
            raise ValueError(f'{file.name}: not a PCM WAV file: {error}') from error
        require(tag != WAVE_FORMAT_EXTENSIBLE,
                f'{file.name}: WAVE_FORMAT_EXTENSIBLE; save it as plain 16-bit PCM (format 1)')
        require(tag == WAVE_FORMAT_PCM and bits == 16 and rate == SAMPLE_RATE and channels in (1, 2) and
                align == channels * 2 and 0 < size and size % align == 0,
                f'{file.name}: a sample is 16-bit PCM at {SAMPLE_RATE} Hz, mono or stereo')
        samples[file.stem] = Sample(file, size // align, channels)
    return samples


def check_region(region, identity, samples):
    """The sampler region of a machine's own preset, as stock saves it, pointing at one of
    the machine's own samples by its installed path."""
    require(isinstance(region, dict) and REGION_REQUIRED <= set(region) <=
            REGION_REQUIRED | REGION_INTEGERS | REGION_FLAGS, 'A sample region holds stock region fields only')
    require(all(type(region[k]) is int for k in REGION_INTEGERS & set(region)) and
            all(type(region[k]) is bool for k in REGION_FLAGS & set(region)), 'Invalid sample region values')
    named = {sample_path(identity, name): sample for name, sample in samples.items()}
    require(region['sample'] in named, f'A region names one of the machine\'s own samples, as '
            f'{sample_path(identity, "<name>")}')
    frames = named[region['sample']].frames
    start, end = region.get('sample.start', 0), region['sample.end']
    require(region['framecount'] == frames and 0 <= start < end <= frames,
            f'A region\'s framecount is its sample\'s ({frames}) and its range lies inside it')
    if 'loop.start' in region or 'loop.end' in region:
        require(start <= region.get('loop.start', start) <= region.get('loop.end', end) <= end,
                f'A region\'s loop lies inside its sample.start..sample.end ({start}..{end})')
    require(all(0 <= region[k] <= 127 for k in ('hikey', 'pitch.keycenter') if k in region), 'Region keys are 0..127')
    low, high = REGION_GAIN
    require(low <= region.get('gain', 0) <= high, f'A region\'s gain is {low}..{high} dB')
    require(all(region.get(k, 0) == 0 for k in REGION_NEUTRAL),
            'A region keeps ' + ', '.join(REGION_NEUTRAL) + ' at 0: the SDK doesn\'t record their saved ranges; '
            'pitch.keycenter tunes it')
    return region


def drum_preset_regions(regions):
    """Sample-free Drumline records carrying the public kit's packed pad words."""
    return isinstance(regions, list) and len(regions) == 24 and all(
        isinstance(region, dict) and {'model', 'params'} <= set(region) and
        set(region) <= {'model', 'params', 'playmode', 'hikey'} and region['model'] == 'fm slap' and
        isinstance(region['params'], list) and len(region['params']) == 4 and
        all(type(n) is int and 0 <= n <= 32767 for n in region['params']) and
        region.get('playmode', 'oneshot') in ('gate', 'oneshot', 'mute1', 'loop', 'mute2', 'mute3') and
        ('hikey' not in region or type(region['hikey']) is int and region['hikey'] == 53 + index)
        for index, region in enumerate(regions))


def check_preset(value, identity, samples=None, shift=False, kind='synth', pad_mix=False):
    """A preset as the device saves it (version 4), for this machine, pointing at no samples
    or, for a sample engine shipping its own (SDK 1.10), at one of them. A synth with a
    Shift row (SDK 1.13) saves it as Drumline saves its keys, in sample-less regions
    (docs/abi-1.2.1.md#a-synths-shift-row), which it may keep. A drum kit without padMix
    (SDK 1.21) may keep its 24 pad records; a padMix kit's records also carry each key's
    level and pad word (`gain`, `random`), whose saved form the SDK does not check yet, so
    its presets keep empty regions."""
    engine = value.get('engine') if isinstance(value, dict) else None
    params = engine.get('params') if isinstance(engine, dict) else None
    found = value.get('regions') if isinstance(value, dict) else None
    require(isinstance(value, dict) and value.get('version') == 4 and value.get('platform') == 'OP-XY' and
            value.get('type') == identity and isinstance(found, list) and isinstance(params, list) and
            len(params) == 8 and all(type(n) is int and 0 <= n <= 32767 for n in params),
            f'A preset is a version 4 OP-XY preset of {identity}, with eight engine params')
    if kind == 'drum' and found:
        require(not pad_mix, f"A preset of the padMix kit {identity} has no regions: its keys' level, "
                'pad controls and sends are not checked in shipped presets')
        require(drum_preset_regions(found), f'A drum preset of {identity} holds 24 sample-free packed pad records')
    elif samples:
        require(len(found) <= 1, f'A preset of {identity} has at most 1 sample region')
        for region in found:
            check_region(region, identity, samples)
    elif shift:
        require(len(found) <= 24 and all(isinstance(r, dict) and not r.get('sample') for r in found),
                f'A preset of {identity} keeps its Shift row in at most 24 regions, none pointing at a sample')
    else:
        require(found == [], f'A preset of {identity} has no sample regions: only a sample engine '
                'shipping its own samples ("samples") points at them')
    return value


def reject_constant(name):
    raise ValueError(f'{name} is not JSON')


def read_presets(root, folder, identity, samples=None, shift=False, kind='synth', pad_mix=False):
    """Each <name>.json in the machine's presets folder, by name."""
    path = root / _relative(root, folder)
    require(path.is_dir(), 'presets names a folder: ' + folder)
    # Notes and hidden files, such as a Finder .DS_Store, are not presets.
    files = sorted(p for p in path.iterdir() if p.suffix != '.md' and not p.name.startswith('.'))
    require(0 < len(files) <= PRESET_COUNT, f'A presets folder holds 1 to {PRESET_COUNT} presets')
    presets = {}
    for file in files:
        require(file.is_file() and file.suffix == '.json' and PRESET_NAME.fullmatch(file.stem),
                f'Invalid preset file {file.name}: <name>.json, the name lowercase letters, digits, - and _, '
                'at most 24')
        data = file.read_bytes()
        require(len(data) <= PRESET_BYTES, f'{file.name}: a preset is at most {PRESET_BYTES} bytes')
        try:
            value = json.loads(data.decode('utf-8'), parse_constant=reject_constant)
        except ValueError as error:
            raise ValueError(f'{file.name}: invalid JSON: {error}') from error
        presets[file.stem] = check_preset(value, identity, samples, shift, kind=kind, pad_mix=pad_mix)
    return presets


def check_identity(rules, kind, value, display=None):
    """IDs a machine may claim under the profile's identity rules (the browser builder applies the same rules).

    Engines take a free entry of the relocated table, never the stock "none" value; a
    synth draws its own page above the stock "none" page, a sample engine an ID only
    the relocated table holds and a stock sample page or, drawing its own screen (display
    "drawing"), a relocated page, an effect a free FX ID on the FX page or, drawing its
    own, on a relocated page.
    """
    require(isinstance(value, dict), 'machine.json needs an identity')
    if kind == 'player':
        require(set(value) == {'player', 'page'} and all(type(v) is int for v in value.values()),
                'Players need a player type and their own page')
        require(value['player'] in rules['players'], 'Players use a type stock leaves unused')
        require(rules['page_none'] < value['page'] < rules['pages'], 'Players need a relocated page')
        return dict(value)
    slot = 'effect' if kind == 'effect' else 'engine'
    require(set(value) == {slot, 'page'}, 'Unexpected identity fields')
    number, page = value[slot], value['page']
    require(type(number) is int and type(page) is int, 'IDs must be integers')
    if kind == 'effect':
        own = display == 'drawing' or display is None and page != rules['effect_page']
        require(number in rules['effects'] and (rules['page_none'] < page < rules['pages'] if own
                                                 else page == rules['effect_page']),
                'Effects use an FX ID stock leaves unregistered, on the stock FX page or, drawing their own, '
                'a relocated page')
        return {slot: number, 'page': page}
    require(0 < number < rules['engines'] and number != rules['engine_none'] and number not in rules['stock_engines'],
            'Engine ID outside the relocated table, the stock "none" value or registered by stock')
    if kind == 'sample':
        own = display == 'drawing' or display is None and page not in rules['sample_pages']
        require(rules['engine_none'] < number and (rules['page_none'] < page < rules['pages'] if own
                                                   else page in rules['sample_pages']),
                'Sample engines need a relocated-table engine ID and a stock sample page or, drawing their own '
                'screen, a relocated page')
    else:
        require(rules['page_none'] < page < rules['pages'], 'A machine with its own screen needs a relocated page')
    return {slot: number, 'page': page}


def requested_numbers(rules, kind, value, version, display='stock'):
    """The numbers machine.json asks for. Before SDK 1.5 it lists them, as preferences a
    layout gives when free; from 1.5 it lists none (None) and a sample engine names its
    base, the stock sampler whose page it shares, or (SDK 1.8, display "drawing", only
    forking the sampler) asks for a page of its own as a synth does. An effect uses the
    stock FX page, or (SDK 1.7, display "drawing") asks for a page of its own too."""
    if kind == 'player':
        require_sdk(version, (1, 8), 'Note players')
        require('identity' not in value and 'base' not in value, 'Players leave their type and page to the layout')
        return {'player': None, 'page': None}
    if version < (1, 5):
        if 'base' in value:
            require_sdk(version, (1, 5), 'A sample base ("base")')
        return check_identity(rules, kind, value.get('identity'), display)
    bases = SAMPLE_BASES
    names = ' or '.join('"%s"' % name for name in bases)
    require('identity' not in value, 'From SDK 1.5 machine.json has no identity: each build gives the numbers. '
            'Remove "identity"; a sample engine names its base instead ("base": %s)' % names)
    if kind != 'sample':
        require('base' not in value, 'Only a sample engine names a base')
        if kind == 'effect':
            return {'effect': None, 'page': None if display == 'drawing' else rules['effect_page']}
        return {'engine': None, 'page': None}
    # A list or object is no name; checked first, since it cannot be looked up.
    require(isinstance(value.get('base'), str) and value['base'] in bases, 'A sample engine names the stock sampler it forks: "base": ' + names)
    if display == 'drawing':
        require(value['base'] == 'sampler', 'Only a sample engine forking the sampler ("base": "sampler") draws its own screen')
        return {'engine': None, 'page': None}
    return {'engine': None, 'page': bases[value['base']]}


def check_request(rules, kind, value):
    """Numbers a machine may ask for, as a builder kit lists them (builder/core.mjs
    validRequest): valid ones, or the SDK 1.5 forms that leave them to the layout."""
    if kind == 'player':
        forms = [{'player': None, 'page': None}]
    elif kind == 'effect':
        forms = [{'effect': None, 'page': rules['effect_page']}, {'effect': None, 'page': None}]
    else:
        forms = [{'engine': None, 'page': None}]
        if kind == 'sample':
            forms += [{'engine': None, 'page': page} for page in SAMPLE_BASES.values()]
    return value if value in forms else check_identity(rules, kind, value)


def fits(requested, numbers):
    """Whether numbers are what a machine asks for: the same fields, equal where it names one."""
    return set(requested) == set(numbers) and all(v is None or numbers[k] == v for k, v in requested.items())


def read_native(root, identity):
    """A machine's native units, each checked against its manifest. Assembly lives only
    in native/ (vendored code, never built, aside)."""
    folder = root / NATIVE
    for path in tree(root):
        parts = path.relative_to(root).parts
        if path.suffix.lower() in ASSEMBLY_SUFFIXES and parts[0] != 'vendor':
            require(len(parts) == 2 and parts[0] == NATIVE and path.suffix == '.s',
                    f'{identity}: assembly lives in native/<name>.s, not {"/".join(parts)}')
    if not folder.exists():
        return ()
    require(folder.is_dir() and folder.resolve() == folder, f'{identity}: native/ is a folder')
    names = sorted(p.stem for p in folder.iterdir() if p.suffix == '.s')
    manifests = sorted(p.stem for p in folder.iterdir() if p.suffix == '.json')
    require(names == manifests, f'{identity}: each native/<name>.s has its manifest native/<name>.json, and only those')
    require(len(names) <= NATIVE_UNITS, f'{identity}: at most {NATIVE_UNITS} native units')
    units = []
    for name in names:
        source, manifest = folder / (name + '.s'), folder / (name + '.json')
        where = f'{identity}/native/{name}'
        require(NATIVE_NAME.fullmatch(name) is not None, where + ': native unit names are lowercase C identifiers')
        require(source.resolve() == source and manifest.resolve() == manifest and
                0 < source.stat().st_size <= NATIVE_SOURCE_BYTES, where + ': missing, redirected or oversized')
        record = json.loads(manifest.read_text(encoding='utf-8'))
        require(isinstance(record, dict) and {'symbol', 'stackBytes', 'range'} <= set(record) <= NATIVE_FIELDS,
                where + '.json: symbol, stackBytes and range, and optionally stateBytes and reference')
        symbol, stack, state = record['symbol'], record['stackBytes'], record.get('stateBytes', 0)
        require(isinstance(symbol, str) and re.fullmatch(identity + r'_native_[a-z0-9_]+', symbol) and len(symbol) <= 64,
                where + f'.json: symbol starts with {identity}_native_, its machine\'s own prefix')
        require(type(stack) is int and 0 <= stack <= NATIVE_STACK_BYTES and stack % 4 == 0,
                where + f'.json: stackBytes is a multiple of 4 from 0 to {NATIVE_STACK_BYTES}')
        require(type(state) is int and 0 <= state <= NATIVE_STATE_BYTES,
                where + f'.json: stateBytes is 0 to {NATIVE_STATE_BYTES}')
        for field in ('range', 'reference'):
            require(isinstance(record.get(field, ''), str) and len(record.get(field, '')) <= 400,
                    where + f'.json: {field} is text of at most 400 characters')
        require(record['range'].strip(), where + '.json: range says which inputs the routine supports')
        validate_native_assembly(source.read_text(encoding='utf-8'), where + '.s', identity, symbol, state > 0)
        units.append(NativeUnit(name=name, path=source, symbol=symbol, stack_bytes=stack, state_bytes=state,
                                range=record['range'], reference=record.get('reference', '')))
    require(len({u.symbol for u in units}) == len(units), f'{identity}: each native unit exports its own symbol')
    return tuple(units)


def reads_sample_overview(root, header='sample_overview'):
    """Whether a machine's own C++, its tests and tools aside, includes the overview header
    (or another SDK header named by `header`)."""
    public = {'sample_overview': 'sampling/SampleOverview', 'synth_shift': 'synth/synth',
              'control_interaction': 'ui/ControlInteraction', 'sample_kernel': 'sampling/kernel',
              'device_identity': 'system/device_identity', 'rom_float': 'math/rom_float'}
    paths = (header, 'v1/' + header, public.get(header, header))
    include = re.compile(r'^\s*#\s*include\s*[<"]opxy/(?:' + '|'.join(map(re.escape, paths)) + r')\.hpp[>"]', re.M)
    return any(include.search(path.read_text(encoding='utf-8', errors='replace')) for path in tree(root)
               if path.suffix in ('.cc', '.cpp', '.h', '.hpp') and path.relative_to(root).parts[0] not in ('tests', 'tools'))


# The kinds of Controls.instrument (opxy/player.hpp), outside comments. Reading the member
# itself without the declaration does not compile: the member exists only with it.
TRACK_INSTRUMENT = re.compile(r'\b(?:Other|Drum)Instrument\b')
COMMENTS = re.compile(r'//[^\n]*|/\*.*?\*/', re.S)


def reads_track_instrument(root):
    """Whether a machine's own C++, its tests and tools aside, names the kinds of
    Controls.instrument, which only a player declaring resources.trackInstrument has."""
    return any(TRACK_INSTRUMENT.search(COMMENTS.sub(' ', path.read_text(encoding='utf-8', errors='replace')))
               for path in tree(root)
               if path.suffix in ('.cc', '.cpp', '.h', '.hpp') and path.relative_to(root).parts[0] not in ('tests', 'tools'))


# A player's running(const State&) (opxy/player.hpp, lifecycle), outside comments.
RUNNING = re.compile(r'\bbool\s+running\s*\(\s*const\s+State\s*&')


def defines_running(root):
    """Whether a machine's own C++, its tests and tools aside, defines running(const State&), which
    the SDK asks only of a player declaring resources.lifecycle."""
    return any(RUNNING.search(COMMENTS.sub(' ', path.read_text(encoding='utf-8', errors='replace')))
               for path in tree(root)
               if path.suffix in ('.cc', '.cpp', '.h', '.hpp') and path.relative_to(root).parts[0] not in ('tests', 'tools'))


# A player's step(State&) (opxy/player.hpp, SDK 1.42): the one form the SDK calls, the whole
# declaration from its first word to its body or semicolon, spaces collapsed.
TIMED_STEP = re.compile(r'(?:(?:static|inline)\s+)*void\s+step\s*\(\s*(?:::)?(?:\w+::)*State\s*&\s*\w*\s*\)\s*(?:noexcept\s*)?[{;]')
# Every name `step` that is not a member access or a qualified name's last part.
STEP_NAME = re.compile(r'(?<![\w.:>])(?<!->)step\b')
# What namespace_steps blanks before reading: preprocessor lines, string and character literals.
PREPROCESSOR = re.compile(r'^[ \t]*#(?:[^\n]*\\\n)*[^\n]*', re.M)
LITERALS = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'')
# The words before a brace that open a namespace (group 2 its name, none for an unnamed one), an
# inline namespace (group 1) or an extern "C" block.
NAMESPACE_BLOCK = re.compile(r'(?:^|\s)(inline\s+)?namespace(?:\s+([\w:]+))?\s*$|(?:^|\s)extern\s*""\s*$')
UNNAMED = '(unnamed)'


def namespace_steps(text):
    """Each name `step` at namespace scope in C++ `text`, comments already blanked: (its
    namespace as a tuple of names, () for the global namespace and UNNAMED for an unnamed one;
    its declaration from its first word to its `{` or `;`, spaces collapsed). Names inside a
    class, enum, function body or parentheses are not at namespace scope and are skipped; so are
    member accesses and qualified names. An inline namespace and an extern "C" block belong to
    the namespace around them."""
    text = LITERALS.sub('""', PREPROCESSOR.sub(' ', text))
    found = []
    scopes = []  # per open brace: its namespace, or None for a class, function or other block
    parens = 0
    start = 0  # where the current declaration starts: after the last ; { or } outside parentheses
    events = sorted([(m.start(), m.group()) for m in re.finditer(r'[{}();]', text)] +
                    [(m.start(), 'step') for m in STEP_NAME.finditer(text)])
    for at, token in events:
        outer = scopes[-1] if scopes else ()
        if token == '(':
            parens += 1
        elif token == ')':
            parens = max(parens - 1, 0)
        elif parens:
            continue
        elif token == '{':
            opened = NAMESPACE_BLOCK.search(text[start:at])
            if outer is None or opened is None:
                scopes.append(None)
            elif opened.group(1) or opened.group(0).strip().startswith('extern'):
                scopes.append(outer)
            else:
                scopes.append(outer + (tuple(opened.group(2).split('::')) if opened.group(2) else (UNNAMED,)))
            start = at + 1
        elif token == '}':
            if scopes:
                scopes.pop()
            start = at + 1
        elif token == ';':
            start = at + 1
        elif outer is not None:
            end = re.compile(r'[{;]').search(text, at)
            found.append((outer, ' '.join(text[start:end.end() if end else len(text)].split())))
    return found


def player_steps(root):
    """Each name `step` at namespace scope in a machine's own C++, its tests and tools aside, as
    namespace_steps gives them."""
    return [found for path in tree(root)
            if path.suffix in ('.cc', '.cpp', '.h', '.hpp') and path.relative_to(root).parts[0] not in ('tests', 'tools')
            for found in namespace_steps(COMMENTS.sub(' ', path.read_text(encoding='utf-8', errors='replace')))]


def check_player_steps(root, namespace, lifecycle):
    """From SDK 1.42 the adapter of a player declaring lifecycle calls a void step(State&) found
    in its State's namespace (`namespace`, its definition id) once per sequencer step, and quietly
    calls nothing when there is none. So a 1.42 player names nothing else step at namespace scope:
    a step of another form, or in another namespace (an unnamed one inside its own included),
    would never run, and is refused; and a player without lifecycle, which the SDK never steps,
    defines none."""
    steps = player_steps(root)
    for scope, declaration in steps:
        require(scope == (namespace,) and TIMED_STEP.fullmatch(declaration) is not None,
                'A note player targeting SDK %d.%d names step at namespace scope only for its once-per-step '
                'callback, exactly void step(State&) in namespace %s; the SDK would never call this one: %s'
                % (*PLAYER_TIMED_STEP_SDK, namespace, declaration))
        require(lifecycle, 'A note player defining step(State&) declares resources.lifecycle (SDK %d.%d): '
                'without it the SDK never calls step' % PLAYER_TIMED_STEP_SDK)
    return bool(steps)


# The device identity's reader by name: code that declares it itself, without the header.
DEVICE_IDENTITY_READER = re.compile(r'\bopxy_device_identity\b')


def reads_device_identity(root):
    """Whether a machine's own C++, its tests and tools aside, names the device identity's reader."""
    return any(DEVICE_IDENTITY_READER.search(path.read_text(encoding='utf-8', errors='replace')) for path in tree(root)
               if path.suffix in ('.cc', '.cpp', '.h', '.hpp') and path.relative_to(root).parts[0] not in ('tests', 'tools'))


def project_room(m):
    """The most a projectState player's save may write (resources.projectStateBytes, else the
    default); 0 for any other machine (adapters.player_project_bytes, without importing it)."""
    resources = m.definition.get('resources', {}) if m.kind == 'player' else {}
    return resources.get('projectStateBytes', PROJECT_STATE_DEFAULT) if resources.get('projectState') else 0


def kept_room(machines):
    """What a project load needs to stage each track's kept copies in the track's slot: KEPT_RECORD_BYTES
    and the room rounded to 4 for each projectState player at a room up to the default. A player with
    more stages its kept copies in its own memory (player_project.cpp big rooms)."""
    return sum(KEPT_RECORD_BYTES + (project_room(m) + 3) // 4 * 4 for m in machines
               if 0 < project_room(m) <= PROJECT_STATE_DEFAULT)


def players_part_bytes(machines):
    """An upper bound of open-xy.players for `machines` in the players' part (project_companion.cpp
    write_part): its envelope; on each of the eight instrument tracks, the entry of the largest room
    and a kept copy (state and words) of every projectState player at its room; each a base64 of
    its bytes and less than the ID and framing allowed here."""
    rooms = [project_room(m) for m in machines if project_room(m)]
    if not rooms:
        return 0
    encoded = lambda n: (n + 2) // 3 * 4
    entry = 96 + encoded(max(rooms))
    kept = sum(192 + encoded(room) for room in rooms)
    return 512 + 8 * (entry + kept)


def check_players_part(machines):
    """A save writes every projectState track's bytes and every kept copy, in the companion or,
    when they do not fit there, all in its players' part, which a reader takes up to
    PLAYERS_PART_LIMIT. A collection whose players could need more is refused rather than have a
    save leave any of it out (docs/machines/player.md#more-room)."""
    need = players_part_bytes(machines)
    require(need <= PLAYERS_PART_LIMIT,
            'These note players could keep more with a project than its companion holds: '
            + ', '.join(f'{m.id} {project_room(m)} bytes' for m in machines if project_room(m))
            + f' need up to {need} bytes of the {PLAYERS_PART_LIMIT} a project keeps for players (eight '
              'tracks, each with every such player kept). Declare smaller rooms with resources.projectStateBytes, '
              'or select fewer of these players')


def check_kept_room(machines):
    """A project load stages each track's kept copies of projectState players in a fixed room
    (KEPT_POOL_BYTES) of the track's slot, and leaves out whole a copy that does not fit: that
    player's state on the track would be lost. Players with a room above the default stage theirs
    in their own memory. A collection whose other players, each at its declared room, could not
    all fit is refused (docs/machines/player.md#more-room)."""
    rooms = sorted(((project_room(m), m.id) for m in machines if 0 < project_room(m) <= PROJECT_STATE_DEFAULT), reverse=True)
    need = kept_room(machines)
    require(need <= KEPT_POOL_BYTES,
            'These note players keep more with a project than a track can stage on load: '
            + ', '.join(f'{name} {room} bytes' for room, name in rooms)
            + f' need {need} bytes of the {KEPT_POOL_BYTES} each track has ({KEPT_RECORD_BYTES} per player plus its '
              'room). Declare smaller rooms with resources.projectStateBytes, or select fewer of these players')
