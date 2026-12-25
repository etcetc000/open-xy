"""Drive a running OP-XY OS 1.2.1 over USB MIDI: python sdk.py dev --help (docs/dev-tools.md). Requires python-rtmidi.

    synth --track 1 --engine organ
    note --channel 1 --note 60 [--velocity 100] [--seconds 0.5]
    key --key KSeq [--key KShift+KPlay ...] [--seconds 0.1]
    screenshot shot.png
    state [--patches]
    pattern --track 1 [--pattern 2]

synth and note work on any OS; the rest need the dev_tools capability in the build (key also takes stock's developer
marker). Nothing here writes to the device's storage; an engine or pattern change is project state, which the OS
saves like a change made by hand.

The OS never acknowledges these messages. Its receiver hands frames to the MIDI command handler in arrival order, the
echo (type 1, answered with type 2 and the same payload) included, so every command sends an echo first, which proves
the link carries messages both ways, and one last, whose answer means the OS has everything sent before it.
"""
import argparse
import itertools
import json
from pathlib import Path
import re
import struct
import sys
import time
import zlib
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.benchmark import HEAD, VERIFIED_BENCHMARK_ROUTE as ROUTE, frame, frames, unpack  # noqa: E402

SET_SYNTH_ENGINE = 0xbe  # Stock's: [track index, engine number]
# Requests of the dev_tools capability (sdk/platform/opxy-1.2.1/extension/DevTools.cpp), each answered with its type
SCREEN, REMOTE_REQUEST, STATE, PATTERN = 0xd0, 0xd1, 0xd2, 0xd3
MISSING = "the build does not have the developer tools (sdk.py build --extension extensions/dev)"
# SysEx F0 00 20 76 21 70 [1|0] F7: stock's own switch of its MIDI remote mode. It works only when the file
# /yaffs2/op1.dev was there at start-up (8d576f26, 8c0b8634), which also turns on a readout in the screen's corner.
# REMOTE_REQUEST switches the same mode without it; the SysEx is the fallback for a build without dev_tools. Without
# either, the control changes below reach the track as plain MIDI.
REMOTE = HEAD[:5] + b'\x70'
ANSWER_SECONDS = 1.5  # no answer by then: the OS ignores the request
KEY_CC_OFFSET = 5  # In remote mode, control change number n >= 5 is key n - 5: value 127 presses, 0 releases
ECHO, ECHO_REPLY, REPLY_ROUTE = 1, 2, 0x12  # The OS echoes the payload back on the reverse route
REPLY_SECONDS = 3.0  # Bound on waiting for the echo
RESEND_SECONDS = 0.5  # An echo not answered by then is sent again, with a new token
# The stock 1.2.1 synth engines and the numbers its start-up registers them under (also tooling/benchmark.py
# STOCK). Sample, drum and MIDI engines (sampler 2, drum 3, drumline 4, midi 29, multisampler 30) are left out.
SYNTH_ENGINES = {'organ': 6, 'epiano': 7, 'prism': 18, 'hardsync': 19, 'dissolve': 20, 'axis': 22,
                 'wavetable': 31, 'simple': 32}
# The stock 1.2.1 key enum, as its name table (0x840acac8) lists it and the UI's key switch (8c092628) numbers it:
# KHelp..KMixer 0..5, KTrack1..4 6..9, encoder clicks 10..13, KSound1..8 14..21, then these, KStep16 71; 72 is
# KeyCount. Remote mode passes key n - 5 on unchanged (8d58e3c0). On the OP-XY, KSynth and KDrum open the instrument
# and auxiliary tracks, KSound1..8 are the track keys and KEncClick1 confirms a list.
KEYS = {name: number for number, name in enumerate(
    ['KHelp', 'KTempo', 'KSynth', 'KDrum', 'KTape', 'KMixer'] + [f'KTrack{i}' for i in range(1, 5)]
    + [f'KEncClick{i}' for i in range(1, 5)] + [f'KSound{i}' for i in range(1, 9)]
    + ['KSeq', 'KMic', 'KUsb', 'KBar'] + ['KF3', 'KFs3', 'KG3', 'KGs3', 'KA3', 'KAs3', 'KB3', 'KC4', 'KCs4', 'KD4',
                                          'KDs4', 'KE4', 'KF4', 'KFs4', 'KG4', 'KGs4', 'KA4', 'KAs4', 'KB4', 'KC5',
                                          'KCs5', 'KD5', 'KDs5', 'KE5']
    + ['KRec', 'KPlay', 'KStop', 'KLeft', 'KRight', 'KShift'] + [f'KStep{i}' for i in range(1, 17)])}
PORT = re.compile(r'OP[\s_-]*XY', re.I)
_sequence = itertools.count(int(time.monotonic() * 1000))
WINDOW = 16  # requests in flight
RETRY_SECONDS = 0.5  # ask again for an answer that has not come back by then
FIRST_SECONDS = 1.5  # no first answer by then: the OS ignores the request
SCREEN_SECONDS = 10.0  # bound on the whole screenshot (it takes about a quarter of a second)
SUMMARY, TRACK, LIST, PATCH = 0, 1, 2, 3
# As the OP-XY shows them: 1-8 the instrument tracks, 9-16 the auxiliary ones, FX I and II among them
TRACKS, INSTRUMENT_TRACKS, FX_TRACKS = 16, 8, {'I': 15, 'II': 16}
PATCH_HEAD = HEAD[:5] + b'\x72'
PATCH_SECONDS = 3.0
# The controller on screen (stock's screen word): docs/abi-1.2.1.md names most.
SCREENS = {0: 'instrument', 1: 'auxiliary', 4: 'sample browser', 5: 'project', 7: 'mixer', 8: 'player', 9: 'list',
           13: 'bar', 25: 'preferences', 26: 'project preferences', 40: 'arrange', 41: 'song'}
INSTRUMENT_PAGES = ('engine', 'envelope', 'filter', 'lfo')  # M1..M4 on tracks 1-8
TRANSPORT = {1: 'stopped', 2: 'playing'}


def message(kind, payload, sequence):
    """One te-serial message to the OS's command handler, in its SysEx (tools/benchmark.py frame)."""
    return frame(ROUTE, kind, sequence & 0xff, payload)


def synth_message(track, engine, sequence):
    """SET_SYNTH_ENGINE for instrument track 1..8 and a stock synth engine name."""
    if not 1 <= track <= INSTRUMENT_TRACKS:
        raise ValueError(f'Track must be 1 to {INSTRUMENT_TRACKS}')
    if engine not in SYNTH_ENGINES:
        raise ValueError('Engine must be one of ' + ', '.join(sorted(SYNTH_ENGINES)))
    return message(SET_SYNTH_ENGINE, bytes([track - 1, SYNTH_ENGINES[engine]]), sequence)


def remote_message(on):
    return REMOTE + bytes([1 if on else 0, 0xf7])


def key_messages(name, channel=1):
    """Press and release of one stock key, by name (case-insensitive, the leading K optional), as the OS's remote
    mode takes them. te-serial's own key message (type 0xbb) queues the key without waking the OS, so it can go
    unnoticed."""
    lookup = {key.lower(): number for key, number in KEYS.items()}
    number = lookup.get(name.lower(), lookup.get('k' + name.lower()))
    if number is None:
        raise ValueError(f'Unknown key {name!r}; keys are ' + ', '.join(KEYS))
    cc = bytes([0xb0 | channel - 1, number + KEY_CC_OFFSET])
    return cc + b'\x7f', cc + b'\x00'


def echo_message(token, sequence):
    return message(ECHO, token, sequence)


def replies(received, pending):
    """te-serial frames in one received SysEx: (route, type, payload). pending holds a frame split across messages."""
    if not (received[:len(HEAD)] == HEAD and received[-1:] == b'\xf7'):
        return []
    try:
        pending.extend(unpack(received[len(HEAD):-1]))
    except ValueError:
        return []
    return [(f[0], f[2], f[3]) for f in frames(pending) if not isinstance(f, str)]


def note_messages(channel, note, velocity):
    """Plain MIDI note on and note off."""
    if not (1 <= channel <= 16 and 0 <= note <= 127 and 1 <= velocity <= 127):
        raise ValueError('Channel 1-16, note 0-127, velocity 1-127')
    return bytes([0x90 | channel - 1, note, velocity]), bytes([0x80 | channel - 1, note, 0])


class Ports:
    """The OP-XY's MIDI output and input, opened together."""

    def __init__(self):
        try:
            import rtmidi
        except ImportError:
            raise SystemExit('Install python-rtmidi: python -m pip install python-rtmidi')
        self.out, self.inp = rtmidi.MidiOut(), rtmidi.MidiIn()
        found = [[i for i, name in enumerate(x.get_ports()) if PORT.search(name)] for x in (self.out, self.inp)]
        if [len(x) for x in found] != [1, 1]:
            raise RuntimeError('Expected one OP-XY MIDI output and input (the OP-XY running its OS, connected over '
                               f'USB); found {self.out.get_ports()}, {self.inp.get_ports()}')
        self.inp.ignore_types(sysex=False, timing=True, active_sense=True)
        self.inp.open_port(found[1][0])
        self.out.open_port(found[0][0])

    def send(self, message):
        self.out.send_message(list(message))

    def receive(self):
        """The next received message, or None."""
        got = self.inp.get_message()
        return bytes(got[0]) if got else None

    def close(self):
        self.out.close_port()
        self.inp.close_port()


def confirm(ports, sleep, clock=time.monotonic):
    """Send an echo and wait for its answer: everything sent before it has reached the OS's command handler. The first
    message after the port opens can be lost, and an answer the OS sent the last command can arrive after it closed,
    so each echo carries a token of its own, and one that is not answered in time is sent again with a new one."""
    tokens, pending, deadline = [], bytearray(), clock() + REPLY_SECONDS
    resend = clock()
    while clock() < deadline:
        if clock() >= resend:
            tokens.append(next(_sequence).to_bytes(8, 'little'))
            ports.send(echo_message(tokens[-1], next(_sequence)))
            resend = clock() + RESEND_SECONDS
        received = ports.receive()
        if received is None:
            sleep(0.002)
        elif any((route, kind) == (REPLY_ROUTE, ECHO_REPLY) and payload in tokens
                 for route, kind, payload in replies(received, pending)):
            return
    raise RuntimeError(f'The OS did not answer within {REPLY_SECONDS:g} s; what was sent may not have arrived')


def ask(ports, kind, payload, sleep, clock, seconds=ANSWER_SECONDS, prefix=b''):
    """Send one request to dev_tools and return its answer's payload (the first one that starts with prefix), or None
    if none came within seconds."""
    ports.send(message(kind, payload, next(_sequence)))
    pending, deadline = bytearray(), clock() + seconds
    while clock() < deadline:
        received = ports.receive()
        if received is None:
            sleep(0.002)
            continue
        for route, got, answer in replies(received, pending):
            if (route, got) == (REPLY_ROUTE, kind) and answer.startswith(prefix):
                return answer
    return None


def enter_remote(ports, sleep, clock):
    """Remote mode on for the USB MIDI port: through dev_tools, else through stock's SysEx, which needs
    /yaffs2/op1.dev. Returns whether dev_tools answered."""
    answer = ask(ports, REMOTE_REQUEST, b'\x01', sleep, clock)
    if answer is None:
        ports.send(remote_message(True))
        return False
    if answer[:1] != b'\x01':
        raise RuntimeError('The OS found no USB MIDI port to switch')
    return True


def chord_messages(chord):
    """Press and release of keys joined with '+' (KShift+KSound7): pressed in order, released in reverse."""
    pairs = [key_messages(name) for name in chord.split('+')]
    return [press for press, _ in pairs] + [release for _, release in reversed(pairs)]


def leave_remote(ports, tools, sleep, clock):
    """Remote mode off, by every way it may have been turned on. tools: whether dev_tools answered that it turned it on.
    Without its answer it may still have done so, so it is asked too; the caller's echo then shows both arrived."""
    if not tools:
        ports.send(message(REMOTE_REQUEST, b'\x00', next(_sequence)))
        ports.send(remote_message(False))
        return
    for _ in range(2):
        if ask(ports, REMOTE_REQUEST, b'\x00', sleep, clock) is not None:
            return
    raise RuntimeError('The OS did not confirm that remote mode is off: until it restarts, MIDI from this computer may '
                       'press keys instead of playing notes')


def press_keys(ports, names, seconds, sleep, clock):
    """Remote mode on, each key (or chord) pressed and released, remote mode off (plain notes play again only then)."""
    messages = [m for name in names for m in chord_messages(name)]
    tools = enter_remote(ports, sleep, clock)
    try:
        for index, message in enumerate(messages):
            if index:
                sleep(seconds)
            ports.send(message)
    finally:
        leave_remote(ports, tools, sleep, clock)


def screen_answer(payload):
    """(first, width, height, pixels) of one screen answer, or None if it is malformed."""
    if len(payload) < 8 or len(payload) % 2:
        return None
    first, width, height = struct.unpack_from('<IHH', payload)
    return first, width, height, payload[8:]


def png(width, height, rgb565):
    """A PNG of row-major little-endian RGB565 pixels."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for (v,) in struct.iter_unpack('<H', rgb565[2 * width * y:2 * width * (y + 1)]):
            rows += bytes(((v >> 11) << 3 | v >> 13, (v >> 5 & 63) << 2 | (v >> 9 & 3), (v & 31) << 3 | (v >> 2 & 7)))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(bytes(rows), 6)) + chunk(b'IEND', b''))


def read_screen(ports, sleep, clock):
    """The screen's pixels: (width, height, row-major RGB565 bytes). Raises RuntimeError on timeout.
    Confirm the OS answers (an echo) first, so that silence here means no dev_tools."""
    started = clock()
    deadline = started + SCREEN_SECONDS
    pending = bytearray()
    got, asked = {}, {}   # first pixel -> its pixel bytes; first pixel -> when it was last asked for
    size = per = None     # (width, height); pixels per answer
    todo = [0]
    while True:
        now = clock()
        if per is None and now - started > FIRST_SECONDS:
            raise RuntimeError('The OS answers but not the screen request: ' + MISSING)
        if now > deadline:
            raise RuntimeError(f'The screen did not arrive within {SCREEN_SECONDS:g} s')
        for first in [f for f, t in asked.items() if now - t > RETRY_SECONDS]:
            del asked[first]
            todo.insert(0, first)
        while todo and len(asked) < (WINDOW if per else 1):
            first = todo.pop(0)
            ports.send(message(SCREEN, struct.pack('<I', first), next(_sequence)))
            asked[first] = now
        received = ports.receive()
        if received is None:
            sleep(0.001)
            continue
        for route, kind, payload in replies(received, pending):
            parsed = screen_answer(payload) if kind == SCREEN else None
            if not parsed or parsed[0] not in asked:
                continue
            first, width, height, pixels = parsed
            del asked[first]
            got[first] = pixels
            if per is None:
                if not pixels:
                    raise RuntimeError('The OS sent an empty screen')
                size, per = (width, height), len(pixels) // 2
                todo = list(range(per, width * height, per))
        if per and not todo and not asked:
            width, height = size
            data = b''.join(got[f] for f in range(0, width * height, per))
            if len(data) != 2 * width * height:
                raise RuntimeError('The screen arrived incomplete')
            return width, height, data


def _text(payload, at):
    n = payload[at] if at < len(payload) else 0
    if at + 1 + n > len(payload):
        raise ValueError('Malformed state answer')
    return payload[at + 1:at + 1 + n].decode('latin-1'), at + 1 + n


def _check(payload, request, least):
    if payload is None:
        raise RuntimeError('No answer to the state request: ' + MISSING)
    if payload[:2] != request[:2] or len(payload) < least:
        raise ValueError('Malformed state answer')


def decode_summary(payload):
    _check(payload, bytes([SUMMARY, 0]), 10)
    track, screen, instrument_page, aux_page, shift, playing, limit = payload[2:9]
    project, at = _text(payload, 9)
    if len(payload) != at + 5:
        raise ValueError('Malformed state answer')
    transport = TRANSPORT.get(payload[at])
    pattern = int.from_bytes(payload[at + 1:at + 5], 'little')
    page = instrument_page if screen == 0 else aux_page if screen == 1 else None
    return {
        'project': project,
        'track': track + 1,
        'screen': {'id': screen, 'name': SCREENS.get(screen),
                   'page': None if page is None else page + 1,
                   'page_name': INSTRUMENT_PAGES[page] if screen == 0 and page < 4 else None},
        'shift': bool(shift),
        'voices': {'playing': playing, 'limit': limit},
        'transport': transport,
        'pattern': f'{pattern:08x}' if pattern else None,
    }


def decode_track(payload, track):
    _check(payload, bytes([TRACK, track - 1]), 5)
    kind, number = payload[2:4]
    name, at = _text(payload, 4)
    player = payload[at] if at < len(payload) else 0  # _text refuses a payload that ends here
    player_name, at = _text(payload, at + 1)
    if len(payload) != at + 32:
        raise ValueError('Malformed state answer')
    values = [int.from_bytes(payload[at + 4 * i:at + 4 * i + 4], 'little', signed=True) for i in range(8)]
    # Stock keeps an engine and a player word for every track, but only tracks 1-8 play an engine through a player
    # and only the sends run an effect; the other auxiliary tracks leave theirs at a default.
    entry = {'track': track}
    if track <= INSTRUMENT_TRACKS:
        entry['engine'] = {'id': number, 'name': name or None}
        entry['player'] = {'type': player, 'name': player_name or None}
    elif kind:
        entry['effect'] = {'id': number, 'name': name or None}
    entry['values'] = values
    return entry


def decode_list(payload, first):
    _check(payload, bytes([LIST, first & 0xff]), 8)
    count, highlighted, echoed = (int.from_bytes(payload[i:i + 2], 'little') for i in (2, 4, 6))
    if echoed != first:
        raise ValueError('Malformed state answer')
    names, at = [], 8
    while at < len(payload):
        name, at = _text(payload, at)
        names.append(name)
    return count, highlighted, names


def read_list(request):
    """The open list's entries and the highlighted one, or None when no list is open."""
    count, highlighted, names = decode_list(request(bytes([LIST, 0, 0])), 0)
    while len(names) < count:
        first = len(names)
        _, _, more = decode_list(request(bytes([LIST, first & 0xff, first >> 8])), first)
        if not more:
            raise ValueError('Malformed state answer')
        names += more
    if not count:
        return None
    return {'entries': names[:count], 'selected': highlighted, 'entry': names[highlighted]}


def read_patch(ports, track, sleep, clock, seconds=PATCH_SECONDS):
    """Stock's patch JSON for a track (1-16), or None if it sent none in time."""
    ports.send(message(STATE, bytes([PATCH, track - 1]), next(_sequence)))
    pending, parts, answered, deadline = bytearray(), [], False, clock() + seconds
    while clock() < deadline:
        received = ports.receive()
        if received is None:
            sleep(0.002)
            continue
        if received[:len(PATCH_HEAD)] == PATCH_HEAD and received[-1:] == b'\xf7':
            parts.append(unpack(received[len(PATCH_HEAD):-1]))
        else:
            answered |= any(route == REPLY_ROUTE and kind == STATE for route, kind, _ in replies(received, pending))
        patch = parse_patch(b''.join(parts))
        if answered and patch is not None:
            return patch
    if not answered:
        raise RuntimeError('No answer to the patch request: ' + MISSING)
    return None


def parse_patch(text):
    """The JSON in stock's patch text (it starts after the track's character), or None while incomplete."""
    start = text.find(b'{')
    if start < 0:
        return None
    try:
        return json.loads(text[start:].decode('utf-8'))
    except (ValueError, UnicodeDecodeError):
        return None


def read_state(ports, sleep, clock, patches=False):
    """The whole state as one dict (JSON-ready)."""
    def request(payload):  # an answer to an earlier request, arriving late, starts differently
        return ask(ports, STATE, payload, sleep, clock, prefix=payload[:2])
    state = decode_summary(request(bytes([SUMMARY, 0])))
    state['list'] = read_list(request)
    state['tracks'] = [decode_track(request(bytes([TRACK, t - 1])), t) for t in range(1, TRACKS + 1)]
    state['fx'] = {name: state['tracks'][track - 1]['effect'] for name, track in FX_TRACKS.items()}
    if patches:
        for entry in state['tracks'][:INSTRUMENT_TRACKS]:
            entry['patch'] = read_patch(ports, entry['track'], sleep, clock)
    return state


def print_state(parser, args, open_ports, sleep, clock):
    try:
        ports = open_ports()
        try:
            confirm(ports, sleep, clock)
            result = read_state(ports, sleep, clock, args.patches)
        finally:
            ports.close()
    except (ValueError, RuntimeError, OSError) as error:
        parser.exit(1, 'FAIL: ' + str(error) + '\n')
    print(json.dumps(result, indent=2))
    return 0


def take_screenshot(parser, args, open_ports, sleep, clock):
    try:
        started = clock()
        ports = open_ports()
        try:
            confirm(ports, sleep, clock)
            width, height, pixels = read_screen(ports, sleep, clock)
        finally:
            ports.close()
        with open(args.out, 'wb') as out:
            out.write(png(width, height, pixels))
    except (ValueError, RuntimeError, OSError) as error:
        parser.exit(1, 'FAIL: ' + str(error) + '\n')
    print(f'SAVED: {args.out} ({width}x{height}) in {clock() - started:.2f} s')
    return 0


def select_pattern(parser, args, open_ports, sleep, clock):
    """Stock's own pattern setter for a track in the current scene (request 0xd3), or only a read: prints
    the selected pattern and the track's pattern count as JSON."""
    if not 1 <= args.track <= 16 or (args.pattern is not None and not 1 <= args.pattern <= 255):
        parser.exit(1, 'FAIL: --track is 1-16 and --pattern 1 or more\n')
    wanted = 0xff if args.pattern is None else args.pattern - 1
    try:
        ports = open_ports()
        try:
            confirm(ports, sleep, clock)
            answer = ask(ports, PATTERN, bytes([args.track - 1, wanted]), sleep, clock, prefix=bytes([args.track - 1]))
        finally:
            ports.close()
        if answer is None:
            raise RuntimeError('No answer to the pattern request: ' + MISSING)
        if len(answer) != 4:
            raise ValueError('Malformed pattern answer')
    except (ValueError, RuntimeError, OSError) as error:
        parser.exit(1, 'FAIL: ' + str(error) + '\n')
    result = {'track': args.track, 'pattern': answer[2] + 1, 'patterns': answer[3]}
    if args.pattern is not None and not answer[1]:
        parser.exit(1, f'FAIL: track {args.track} has {answer[3]} patterns (or no project is open)\n')
    print(json.dumps(result))
    return 0


def main(argv=None, open_ports=Ports, sleep=time.sleep, clock=time.monotonic):
    parser = argparse.ArgumentParser(prog='sdk.py dev', description='Drive a running OP-XY OS over USB MIDI')
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('synth', help="Set an instrument track's synth engine on the running OS")
    p.add_argument('--track', type=int, required=True, help='instrument track 1-8')
    p.add_argument('--engine', required=True, choices=sorted(SYNTH_ENGINES))
    p = commands.add_parser('note', help='Play one note on the running OS over USB MIDI')
    p.add_argument('--channel', type=int, default=1, help='MIDI channel 1-16 (default 1)')
    p.add_argument('--note', type=int, default=60, help='MIDI note 0-127 (default 60)')
    p.add_argument('--velocity', type=int, default=100, help='1-127 (default 100)')
    p.add_argument('--seconds', type=float, default=0.5, help='time between note on and note off (default 0.5)')
    p = commands.add_parser('screenshot', help="Save the OP-XY's screen as a PNG (needs dev_tools in the build)")
    p.add_argument('out', help='PNG file to write')
    p = commands.add_parser('key', help='Press and release OP-XY keys on the running OS, in the order given')
    p.add_argument('--key', action='append', required=True,
                   help="stock key name, e.g. KSeq, KPlay, KStep3, KTrack2; keys held together joined with '+', e.g. "
                        'KShift+KSound7')
    p.add_argument('--seconds', type=float, default=0.1, help='time between key events (default 0.1)')
    p = commands.add_parser('state', help="Print the OS's state as JSON: project, tracks, page, open list "
                                          '(needs dev_tools in the build)')
    p.add_argument('--patches', action='store_true', help="add stock's patch JSON for tracks 1-8")
    p = commands.add_parser('pattern', help="Select a track's pattern in the current scene, or print the selection "
                                            '(needs dev_tools in the build)')
    p.add_argument('--track', type=int, required=True, help='track 1-16')
    p.add_argument('--pattern', type=int, help='pattern number, from 1; without it, only print the selection')
    args = parser.parse_args(argv)
    if args.command == 'screenshot':
        return take_screenshot(parser, args, open_ports, sleep, clock)
    if args.command == 'state':
        return print_state(parser, args, open_ports, sleep, clock)
    if args.command == 'pattern':
        return select_pattern(parser, args, open_ports, sleep, clock)
    try:
        if args.command == 'synth':
            messages = [synth_message(args.track, args.engine, next(_sequence))]
        elif args.command == 'note':
            messages = note_messages(args.channel, args.note, args.velocity)
        else:
            [chord_messages(name) for name in args.key]  # an unknown key sends nothing
        ports = open_ports()
        try:
            confirm(ports, sleep, clock)  # The link carries messages both ways before the first one that matters
            if args.command == 'key':
                press_keys(ports, args.key, args.seconds, sleep, clock)
            else:
                for index, message in enumerate(messages):
                    if index:
                        sleep(args.seconds)
                    ports.send(message)
            confirm(ports, sleep, clock)
        finally:
            ports.close()
    except (ValueError, RuntimeError, OSError) as error:
        parser.exit(1, 'FAIL: ' + str(error) + '\n')
    print({'synth': lambda: f'RECEIVED: track {args.track} engine {args.engine}',
           'note': lambda: f'RECEIVED: note {args.note} on channel {args.channel}, {args.seconds} s',
           'key': lambda: 'RECEIVED: keys ' + ', '.join(args.key)}[args.command]())
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
