"""Open-XY loadable / descriptors: a synth's DESC section: its parameters and the records after them."""
import math
import re
import struct

from ..formats import require
from .xymod import MAX_ALIGN

DESC_HEAD = struct.Struct('<8I')  # record-flag peak flags hide-pages parameters head-bytes parameter-bytes choices
# DESC 1.2 appends two head words: the display record's offset in DESC and its bytes (0, 0: none).
DESC_TAIL = struct.Struct('<2I')
# DESC 1.3 appends four more: the track control record's offset and bytes, then the Shift
# row record's (0, 0: none); DESC 1.4 two more, the voice record's; DESC 1.5 two more, the
# captions'.
DESC_MORE = struct.Struct('<8I')
# The voice record (DESC 1.4, LoadedVoices.hpp Shape): what the base's voice pool holds for
# the synth's engine: the voice's bytes, alignment and zeroed prefix, the voice capacity, the
# shared state's bytes and alignment, and (DESC 1.5) the Q31 level stock gives each voice
# after its render (outputGainDb, definitions.output_level), 0 for stock's own.
VOICE = struct.Struct('<7I')
# The captions (DESC 1.5): a row per saved slot (the eight parameters, then the eight Shift
# entries), then the 32-bit values some rows use. A row: its style, decimal places, flags
# (1: always show the sign), 0, count and first (choices of DESC's pool, or values after the
# rows), and the unit's text.
CAPTION = struct.Struct('<4B2H8s')
CAPTIONS = 16
# The styles, as the SDK formats a built-in synth's (SynthControls.hpp LegacyStyle for a
# schema 1 definition, opxy::parameters::Caption for schema 2). STOCK leaves the caption to
# stock's own text.
STOCK, CHOICE, DIVISION, RATIO, AMOUNT, NUMBER, VALUE, VALUE_WITH_UNIT = range(8)
ALWAYS_SIGN = 1
SCHEMA_2_STYLES = dict(custom=STOCK, enumLabel=CHOICE, division=DIVISION, stock00to99=NUMBER, value=VALUE,
                       valueWithUnit=VALUE_WITH_UNIT)
# Track control (DESC 1.3): saved bytes, the aux tracks it may take over (a bit per track
# index), flags (CONTROL_FLAGS), the eight controls' defaults on an aux track (Q15 << 16);
# then (DESC 1.4) the control state's bytes and alignment, which the base holds a copy of per
# track (one for a unique machine) in the GUI request CONTROL_STATE.
CONTROL = struct.Struct('<3I8i2I')
CONTROL_UNIQUE, CONTROL_SHARED_LFO, CONTROL_INPUT_NOTES = 1, 2, 4
# A synth's Shift row (DESC 1.3, SynthControls.hpp SynthShift): count, each control's
# choices and default field, then eight 16-byte titles.
SHIFT = struct.Struct('<B8B8B3x128s')
# The display record (DESC 1.2): what the GUI role's run-time renderer needs to draw a GUI
# part's frames on the machine's own artwork: record bytes, the display budget (paths,
# points, nodes, texts, palette), flags, the frame's bytes (draw::Frame, from the budget),
# the artwork ID stem (IDs <stem>_node_<i>, <stem>_text_<i>, <stem>_palette_<i>) and the
# artwork's file name in content/display/, each NUL-terminated.
DISPLAY = struct.Struct('<8I32s32s')
DISPLAY_LIMITS = dict(paths=(0, 4), points=(0, 64), nodes=(1, 512), texts=(0, 32), palette=(1, 16))  # the SDK's
PERCENT_SENDS = 1  # display flag: pad[2..3] as percent + 1 (SDK 1.15)
AFFINE, COUNTED, QUADRATIC, FULL_CANVAS = 2, 4, 8, 16
DISPLAY_FLAGS = {'affine': AFFINE, 'countedPaths': COUNTED, 'quadratic': QUADRATIC, 'fullCanvas': FULL_CANVAS}
ARTWORK_ID = re.compile(r'[a-z][a-z0-9_]{0,30}')
LABEL = 16
# DESC 1.1: per parameter its label, then the GUI role's control data (the synth control and
# LFO rows a built-in machine's record gives): the slot an encoder press moves to, the
# enum's step count, the LFO strip position and flags. The pool of choices (16-byte labels)
# follows the records. Head flags: 1 stereo, 2 release callback, 4 press, 8 paged.
PARAMETER = struct.Struct('<16sBBBB')  # label next steps lfo flags
CONTINUOUS, ABSENT = 1, 2  # parameter flags


def encode_desc(definition, record_flag=0, artwork=None, voice=None, *, strike=False):
    """DESC: the record's flag, the output peak, flags (1 stereo, 2 release callback, 4 press,
    8 paged, 16 synth.velocity), the hidden-pages mask, where its records are, then a PARAMETER record per
    parameter, the pool of enum choices, (with `artwork`, (ID stem, file name, flags), and a
    display in the definition) the display record, the track control and Shift row records,
    the voice record and the captions. The values are those a built-in machine's record gives
    the synth control and LFO tables (adapters.synth_control_row and lfo_row)."""
    from ..adapters import control_cycles, enum_steps
    from ..definitions import control_positions, hidden_pages, paged
    resources, parameters = definition['resources'], definition['parameters']
    flags = (1 if resources.get('stereoOutput') else 0) | (2 if resources.get('releaseCallback') else 0) | \
        (4 if definition.get('press') else 0) | (8 if paged(definition) else 0)
    if strike:
        flags |= 16  # LoadFile.hpp passes the strike with the owner at start.
    mask = hidden_pages(definition)
    following = control_cycles(definition) or list(range(8))
    lfo = [(i if position is None else position) % 4 for i, position in enumerate(control_positions(definition))]
    records = b''
    for i, p in enumerate(parameters):
        flag = ABSENT if p.get('absent') else CONTINUOUS if p['mapping']['kind'] != 'enum' else 0
        records += PARAMETER.pack(p['label'].lower().encode('utf-8')[:LABEL - 1], following[i], enum_steps(p), lfo[i], flag)
    captions, pool = encode_captions(definition)
    head = DESC_HEAD.size + DESC_TAIL.size + DESC_MORE.size
    body = records + b''.join(pool)
    display = encode_display(resources['display'], *artwork) if artwork and resources.get('display') else b''
    control, shift = encode_control(definition), encode_shift(definition)
    voice = VOICE.pack(*voice) if voice else b''
    voice_at = head + len(body) + len(display) + len(control) + len(shift)
    at = head + len(body) + len(display)
    return DESC_HEAD.pack(record_flag, resources.get('outputPeakQ31', 0) & 0xffffffff, flags, mask, len(parameters),
                          head, PARAMETER.size, len(pool)) + \
        DESC_TAIL.pack(head + len(body) if display else 0, len(display)) + \
        DESC_MORE.pack(at if control else 0, len(control), at + len(control) if shift else 0, len(shift),
                       voice_at if voice else 0, len(voice), voice_at + len(voice), len(captions)) + \
        body + display + control + shift + voice + captions


def encode_captions(definition):
    """(the captions, the pool of choice labels they index) of a synth's saved slots: what
    adapters.captions gives a built-in one's formatter, as data the base formats from."""
    from ..definitions import synth_shift
    from ..parameters import SUFFIX
    slots = list(definition['parameters'])
    slots += [None] * (8 - len(slots)) + list(synth_shift(definition) or [])
    slots += [None] * (CAPTIONS - len(slots))
    rows, values, pool = b'', [], []
    for p in slots:
        style, count, first, places, sign, suffix = STOCK, 0, 0, 0, 0, ''
        if p and not p.get('absent'):
            mapping = p['mapping']
            if definition.get('schema') == 2:
                style = SCHEMA_2_STYLES[p['caption']]
                if style in (VALUE, VALUE_WITH_UNIT):
                    count, first, places = len(p['samples']), len(values), p['precision']
                    sign, suffix = p['sign'] == 'always', SUFFIX[p['unit']] if style == VALUE_WITH_UNIT else ''
                    values += p['samples']
            elif mapping['kind'] == 'enum':
                style = CHOICE
            elif p.get('display') == 'division':
                style = DIVISION
            elif p.get('display') == 'ratio' and mapping['kind'] == 'anchors' and \
                    0 <= mapping['values'][0] < mapping['values'][-1] <= 1000:
                style, count, first = RATIO, len(mapping['values']), len(values)
                values += [math.floor(v * 10 + 0.5) for v in mapping['values']]
            else:
                style = AMOUNT
            if style == CHOICE:
                count, first = len(mapping['labels']), len(pool)
                pool += [c.encode('utf-8')[:LABEL - 1].ljust(LABEL, b'\0') for c in mapping['labels']]
        rows += CAPTION.pack(style, places, ALWAYS_SIGN if sign else 0, 0, count, first, suffix.encode('ascii'))
    require(len(pool) <= 4096, 'Too many enum choices for DESC')
    return rows + struct.pack(f'<{len(values)}i', *values), pool


def captions_valid(desc):
    """DESC 1.5's captions, as the device checks them (LoadDescriptor.hpp captionsValid): a
    known style in every row, its choices in the pool or its values after the rows, and the
    unit's text ended."""
    rows, size = captions_at(desc)
    if not size:
        return False
    choices, values = DESC_HEAD.unpack_from(desc)[7], (size - CAPTIONS * CAPTION.size) // 4
    for i in range(CAPTIONS):
        style, places, _flags, _zero, count, first, suffix = CAPTION.unpack_from(desc, rows + CAPTION.size * i)
        room = choices if style == CHOICE else values
        if style > VALUE_WITH_UNIT or places > 9 or suffix[-1] or \
                style in (CHOICE, RATIO, VALUE, VALUE_WITH_UNIT) and \
                (count < (1 if style == CHOICE else 2) or first + count > room):
            return False
    return True


def captions_at(desc):
    """(offset, bytes) of DESC's captions, or (0, 0)."""
    if desc_record(desc, 3, struct.Struct(f'{CAPTIONS * CAPTION.size}s')) is None:
        return 0, 0
    return struct.unpack_from('<2I', desc, DESC_HEAD.size + DESC_TAIL.size + 8 * 3)


def encode_control(definition):
    """The track control record (CONTROL), or nothing (adapters.track_control_row's fields)."""
    from ..adapters import catalog_defaults
    control = definition['resources'].get('trackControl')
    if not control:
        return b''
    flags = (CONTROL_UNIQUE if control.get('unique') else 0) | (CONTROL_SHARED_LFO if control.get('sharedLfo') else 0) | \
        (CONTROL_INPUT_NOTES if control.get('inputNotes') else 0)
    aux = sum(1 << (t - 1) for t in control.get('aux', ()))
    return CONTROL.pack(control.get('savedBytes', 0), aux, flags, *(d << 16 for d in catalog_defaults(definition)),
                        control['stateBytes'], control['stateAlignment'])


def encode_shift(definition):
    """The Shift row record (SHIFT), or nothing (adapters.synth_control_row's SynthShift)."""
    from ..adapters import shift_row_tables
    from ..definitions import synth_shift
    shift = synth_shift(definition)
    if not shift:
        return b''
    tables = shift_row_tables(definition)
    titles = b''.join(('' if p.get('absent') else p['label'].lower()).encode('utf-8')[:LABEL - 1].ljust(LABEL, b'\0')
                      for p in shift).ljust(8 * LABEL, b'\0')
    return SHIFT.pack(tables['count'], *map(int, tables['choices'].split(', ')),
                      *map(int, tables['defaults'].split(', ')), titles)


def frame_bytes(budget):
    """The bytes of draw::Frame for a display budget (adapters.drawing_layout)."""
    from ..adapters import drawing_layout
    return drawing_layout(budget)['FRAME_BYTES']


def renderer_bytes(budget):
    """The GUI role's run-time renderer for one part page, beside the frame: per node its
    leaf, per text slot its leaf and applied characters, per palette entry its IDs, per
    path its validated geometry and applied key (LoadPages.hpp PartPage)."""
    visibility = (budget['nodes'] + 3) & ~3 if budget.get('affine') else 0
    return 4 * budget['nodes'] + visibility + 28 * budget['texts'] + 4 * budget['palette'] + 8 * budget['paths']


def encode_display(budget, stem, asset, flags=0):
    require(ARTWORK_ID.fullmatch(stem) and re.fullmatch(r'[A-Za-z0-9_.-]{1,27}\.svg', asset), 'Bad display artwork names')
    flags |= sum(mask for key, mask in DISPLAY_FLAGS.items() if budget.get(key))
    path_units = budget['commands'] if flags & QUADRATIC else budget['points']
    return DISPLAY.pack(DISPLAY.size, budget['paths'], path_units, budget['nodes'], budget['texts'], budget['palette'],
                        flags, frame_bytes(budget),
                        stem.encode('ascii'), asset.encode('ascii'))


def display_budget(counts, flags):
    paths, units, nodes, texts, palette = counts
    if flags & ~(PERCENT_SENDS | AFFINE | COUNTED | QUADRATIC | FULL_CANVAS):
        return None
    affine, counted, quadratic = (bool(flags & bit) for bit in (AFFINE, COUNTED, QUADRATIC))
    if (not 1 <= nodes <= 512 or paths > nodes or texts > 32 or not (0 if affine else 1) <= palette <= 16
            or (units >= 2 if paths else units != 0) != bool(paths)
            or (counted or quadratic or flags & FULL_CANVAS) and not affine or counted and quadratic):
        return None
    if affine:
        if (paths > 32 or units > 256 or (counted or quadratic) and not paths
                or quadratic and (units > 128 or paths * units * 2 > 256)
                or counted and paths * (8 + 8 * units) > 2816
                or not counted and not quadratic and paths * units > 256):
            return None
    elif paths > 4 or units > 64:
        return None
    budget = dict(paths=paths, points=0 if quadratic else units, nodes=nodes, texts=texts, palette=palette)
    budget.update({key: 1 for key, bit in DISPLAY_FLAGS.items() if flags & bit})
    if quadratic:
        budget['commands'] = units
    return budget


def display_of(desc):
    """(display record as a dict, 0), or (None, the DISPLAY_REASONS code): the checks the GUI
    role makes before it places a GUI part (LoadDescriptor.hpp displayRecord)."""
    head = DESC_HEAD.unpack_from(desc)[5]
    at, size = DESC_TAIL.unpack_from(desc, DESC_HEAD.size) if head >= DESC_HEAD.size + DESC_TAIL.size else (0, 0)
    if not size:
        return None, 2
    if at % 4 or at < head or size < DISPLAY.size or at > len(desc) or size > len(desc) - at:
        return None, 2
    record, *counts, flags, frame, stem, asset = DISPLAY.unpack_from(desc, at)
    stem, asset = stem.split(b'\0', 1)[0], asset.split(b'\0', 1)[0]
    if record < DISPLAY.size or record % 4 or not stem or not asset or not ARTWORK_ID.fullmatch(stem.decode('latin-1')) or \
            len(asset) > 31:
        return None, 2
    budget = display_budget(counts, flags)
    if budget is None or frame != frame_bytes(budget):
        return None, 3
    return dict(budget, flags=flags, frame_bytes=frame, stem=stem.decode('ascii'), asset=asset.decode('latin-1')), 0


def decode_desc(data):
    """DESC as the GUI role reads it: a dict of the head and each parameter's record."""
    flag, peak, flags, mask, count, head, stride, choices = DESC_HEAD.unpack_from(data)
    require(head >= DESC_HEAD.size and stride >= PARAMETER.size and count <= 8 and
            head + stride * count + LABEL * choices <= len(data), 'Bad DESC')
    pool = [data[head + stride * count + LABEL * k:][:LABEL].rstrip(b'\0').decode('utf-8') for k in range(choices)]
    parameters = []
    for i in range(count):
        label, following, steps, lfo, pflags = PARAMETER.unpack_from(data, head + stride * i)
        require(following < 8 and lfo < 4, 'Bad DESC parameter')
        parameters.append(dict(label=label.rstrip(b'\0').decode('utf-8'), next=following, steps=steps, lfo=lfo,
                               flags=pflags))
    rows, size = captions_at(data)
    require(not size or captions_valid(data), 'Bad DESC captions')
    values = struct.unpack_from(f'<{(size - CAPTIONS * CAPTION.size) // 4}i', data, rows + CAPTIONS * CAPTION.size) if size else ()
    captions = []
    for i in range(CAPTIONS if size else 0):
        style, places, sign, _zero, n, first, suffix = CAPTION.unpack_from(data, rows + CAPTION.size * i)
        captions.append(dict(style=style, places=places, sign=sign, suffix=suffix.rstrip(b'\0').decode('ascii'),
                             choices=pool[first:first + n] if style == CHOICE else [],
                             values=list(values[first:first + n]) if style != CHOICE else []))
    return dict(record_flag=flag, peak=peak, flags=flags, hide_pages=mask, parameters=parameters,
                display=display_of(data)[0], control=desc_record(data, 0, CONTROL), shift=desc_record(data, 1, SHIFT),
                voice=desc_record(data, 2, VOICE), captions=captions)


def desc_record(data, which, record):
    """DESC's track control (0) or Shift row (1) record (1.3), voice record (2, 1.4) or
    captions (3, 1.5), unpacked, or None, with the checks the runtime makes (LoadDescriptor.hpp descRecord)."""
    head = DESC_HEAD.unpack_from(data)[5]
    if head < DESC_HEAD.size + DESC_TAIL.size + 8 * (which + 1):
        return None
    at, size = struct.unpack_from('<2I', data, DESC_HEAD.size + DESC_TAIL.size + 8 * which)
    if not at or size < record.size or at % 4 or at < head or at > len(data) or size > len(data) - at:
        return None
    return record.unpack_from(data, at)


def power_of_two(value, low, high):
    return low <= value <= high and not value & (value - 1)


def desc_valid(desc):
    """DESC 1.1's checks, as the device makes them (LoadFile.hpp place)."""
    _flag, _peak, _flags, _mask, count, head, stride, choices = DESC_HEAD.unpack_from(desc)
    if count > 8 or head < 32 or head % 4 or head > 256 or stride < PARAMETER.size or stride % 4 or stride > 256 or \
            choices > 4096 or head + stride * count + LABEL * choices > len(desc):
        return False
    for i in range(count):
        r = desc[head + stride * i:]
        if r[15] or r[16] > 7 or r[18] > 3:
            return False
    return all(desc[head + stride * count + LABEL * c + 15] == 0 for c in range(choices)) and \
        voice_valid(desc) and captions_valid(desc)


def voice_valid(desc):
    """DESC 1.4's voice record, as the device checks it (LoadedVoices.hpp valid): present,
    alignments powers of two up to 4 KiB, a voice of whole words with its zeroed prefix
    inside it, a capacity of 1-256, a Q31 level."""
    record = desc_record(desc, 2, VOICE)
    if record is None:
        return False
    voice, voice_align, zeroed, capacity, shared, shared_align, level = record
    return power_of_two(voice_align, 1, MAX_ALIGN) and power_of_two(shared_align, 1, MAX_ALIGN) and \
        0 < voice < 1 << 20 and voice % 4 == 0 and zeroed <= voice and 1 <= capacity <= 256 and shared < 1 << 24 and \
        level <= 0x7fffffff


def artwork(m):
    """A machine's display record names: its artwork ID stem, its artwork file and flags
    (generate_screen's Machine, for a synth)."""
    return m.prefix, f'{m.native_name}.svg', PERCENT_SENDS if getattr(m, 'sdk', (1, 0)) >= (1, 15) else 0
