"""python sdk.py dev (tools/dev_tools.py): the bytes sent to a running OS, checked against the stock receiver's rules,
and its answers, played by a fake device."""
import contextlib
import io
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest
import zlib

from tools import dev_tools
from tools.benchmark import HEAD, cobs, crc, pack, uncobs, unpack


def received(message):
    """What the stock OS's te-serial receiver hands its MIDI command handler: route, sequence, type, payload."""
    assert message[:6] == HEAD and message[-1] == 0xf7 and all(x < 0x80 for x in message[6:-1])
    wire = unpack(message[6:-1])
    assert wire[-1] == 0 and 0 not in wire[:-1]
    body = uncobs(wire[:-1])
    assert crc(body[:-1]) == body[-1] and body[3] == len(body) - 5
    return body[0], body[1], body[2], body[4:-1]


def from_os(route, kind, payload, sequence=0, damage=0):
    """A te-serial frame as the OS sends it (damage: XORed into its CRC)."""
    body = bytes([route, sequence, kind, len(payload), *payload])
    return HEAD + pack(cobs(body + bytes([crc(body) ^ damage])) + b'\x00') + b'\xf7'


PONG = from_os(0x12, 6, b'\x40')


def kinds(sent):
    """What was sent: 'echo' for an echo, (type, payload) for another te-serial frame, else the bytes."""
    out = []
    for message in sent:
        if message[:6] != HEAD:
            out.append(message)
        else:
            kind, payload = received(message)[2:]
            out.append('echo' if kind == dev_tools.ECHO else (kind, payload))
    return out


class FakePorts:
    """The OP-XY's ports; the OS answers each echo unless answer is False (lose: how many to lose first). With ports
    (the number dev_tools finds to switch), dev_tools answers the remote request and remote records each switch."""

    def __init__(self, answer=True, ports=None, lose=0):
        self.sent, self.inbox, self.closed, self.answer, self.ports, self.remote = [], [], False, answer, ports, []
        self.lose = lose

    def send(self, message):
        self.sent.append(bytes(message))
        if not (self.answer and message[:6] == HEAD):
            return
        kind, payload = received(message)[2:]
        if kind == dev_tools.ECHO and self.lose:
            self.lose -= 1
        elif kind == dev_tools.ECHO:
            # Before the answer: a note, a damaged answer, another type, a ping's answer and an earlier echo's.
            self.inbox += [bytes([0x90, 1, 1]), from_os(0x12, 2, payload, damage=1), from_os(0x12, 10, b'x'), PONG,
                           from_os(0x12, 2, b'earlier!'), from_os(0x12, 2, payload)]
        elif kind == dev_tools.REMOTE_REQUEST and self.ports is not None:
            self.inbox.append(from_os(0x12, dev_tools.REMOTE_REQUEST, bytes([self.ports])))
            self.remote.append(payload[0])

    def receive(self):
        return self.inbox.pop(0) if self.inbox else None

    def close(self):
        self.closed = True


class Clock:
    def __init__(self):
        self.now = 0.0

    def __call__(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class OsControlTest(unittest.TestCase):
    def test_synth_message(self):
        # The exact bytes the OS took as "track 1: organ" on a device (stock 1.2.1).
        self.assertEqual(dev_tools.synth_message(1, 'organ', 0).hex(), 'f00020762166080221033e020306012200f7')
        for track in range(1, 9):
            for name, number in dev_tools.SYNTH_ENGINES.items():
                self.assertEqual(received(dev_tools.synth_message(track, name, 300)),
                                 (0x21, 300 & 0xff, 0xbe, bytes([track - 1, number])))

    def test_synth_refuses_what_stock_does_not_check(self):
        for track, engine in [(0, 'organ'), (9, 'organ'), (1, 'sampler'), (1, 'none'), (1, 'Organ')]:
            with self.assertRaises(ValueError):
                dev_tools.synth_message(track, engine, 0)

    def test_note_messages(self):
        self.assertEqual(dev_tools.note_messages(1, 60, 100), (bytes([0x90, 60, 100]), bytes([0x80, 60, 0])))
        self.assertEqual(dev_tools.note_messages(16, 127, 1)[0], bytes([0x9f, 127, 1]))
        for args in [(0, 60, 100), (17, 60, 100), (1, 128, 100), (1, 60, 0)]:
            with self.assertRaises(ValueError):
                dev_tools.note_messages(*args)

    def test_key_messages(self):
        # The stock enum (name table 0x840acac8): KHelp 0 .. KMixer 5 come first, so KTrack1 is 6, KC4 33,
        # KShift 55, KStep16 71, and 72 is KeyCount.
        self.assertEqual({k: dev_tools.KEYS[k] for k in ('KHelp', 'KDrum', 'KMixer', 'KTrack1', 'KEncClick1',
                                                           'KEncClick4', 'KSound1', 'KSound7', 'KSeq', 'KC4', 'KRec',
                                                           'KPlay', 'KShift', 'KStep1', 'KStep16')},
                         dict(KHelp=0, KDrum=3, KMixer=5, KTrack1=6, KEncClick1=10, KEncClick4=13, KSound1=14,
                              KSound7=20, KSeq=22, KC4=33, KRec=50, KPlay=51, KShift=55, KStep1=56, KStep16=71))
        self.assertEqual(sorted(dev_tools.KEYS.values()), list(range(72)))
        self.assertEqual(dev_tools.key_messages('play'), (bytes([0xb0, 56, 127]), bytes([0xb0, 56, 0])))
        self.assertEqual(dev_tools.key_messages('KStep16', 3), (bytes([0xb2, 76, 127]), bytes([0xb2, 76, 0])))
        self.assertEqual(dev_tools.remote_message(True).hex(), 'f000207621' + '7001f7')
        self.assertEqual(dev_tools.remote_message(False).hex(), 'f000207621' + '7000f7')
        with self.assertRaises(ValueError):
            dev_tools.key_messages('KNope')

    def test_key_command_switches_remote_mode_through_dev_tools(self):
        code, ports, waits = self.run_main(['key', '--key', 'KSeq', '--key', 'step3', '--seconds', '0.2'],
                                           FakePorts(ports=1))
        self.assertEqual(code, 0)
        remote = dev_tools.REMOTE_REQUEST
        self.assertEqual(kinds(ports.sent), ['echo', (remote, b'\x01'), bytes([0xb0, 27, 127]), bytes([0xb0, 27, 0]),
                                             bytes([0xb0, 63, 127]), bytes([0xb0, 63, 0]), (remote, b'\x00'), 'echo'])
        self.assertEqual(ports.remote, [1, 0])  # no stock SysEx: it needs op1.dev and makes the OS send a patch
        self.assertEqual(waits.count(0.2), 3)
        code, ports, _ = self.run_main(['key', '--key', 'KSeq', '--key', 'nope'])
        self.assertEqual((code, ports.sent), (1, []))

    def test_chords(self):
        shift, sound7 = dev_tools.key_messages('KShift'), dev_tools.key_messages('KSound7')
        self.assertEqual(dev_tools.chord_messages('KShift+KSound7'), [shift[0], sound7[0], sound7[1], shift[1]])
        self.assertEqual(dev_tools.chord_messages('play'), list(dev_tools.key_messages('play')))
        code, ports, waits = self.run_main(['key', '--key', 'shift+sound7', '--key', 'KPlay'], FakePorts(ports=1))
        self.assertEqual(code, 0)
        self.assertEqual(kinds(ports.sent)[2:8], [shift[0], sound7[0], sound7[1], shift[1], *dev_tools.key_messages('KPlay')])
        for bad in ('KShift+', 'KShift+KNope'):
            with self.assertRaises(ValueError):
                dev_tools.chord_messages(bad)

    def test_key_command_fails_when_dev_tools_finds_no_port(self):
        code, ports, _ = self.run_main(['key', '--key', 'KPlay'], FakePorts(ports=0))
        self.assertEqual(code, 1)
        self.assertNotIn(bytes([0xb0, 56, 127]), ports.sent)
        self.assertTrue(ports.closed)

    def test_key_command_without_dev_tools(self):
        # The OS ignores the request: stock's SysEx is sent instead (it works on an OS started with op1.dev), and the
        # dev_tools is asked only once.
        code, ports, waits = self.run_main(['key', '--key', 'KPlay'])
        self.assertEqual(code, 0)
        self.assertEqual(kinds(ports.sent), ['echo', (dev_tools.REMOTE_REQUEST, b'\x01'), dev_tools.remote_message(True),
                                             bytes([0xb0, 56, 127]), bytes([0xb0, 56, 0]),
                                             (dev_tools.REMOTE_REQUEST, b'\x00'), dev_tools.remote_message(False), 'echo'])
        self.assertLessEqual(sum(waits), dev_tools.ANSWER_SECONDS + 0.11)

    def test_remote_mode_is_left_when_an_answer_is_lost(self):
        class Deaf(FakePorts):  # dev_tools does what it is asked; its answers from `heard` on are lost
            heard = 0

            def send(self, message):
                before = len(self.remote)
                super().send(message)
                if len(self.remote) > before and before >= self.heard:
                    self.inbox.pop()

        code, ports, _ = self.run_main(['key', '--key', 'KPlay'], Deaf(ports=1))
        self.assertEqual((code, ports.remote), (0, [1, 0]))
        ports = Deaf(ports=1)
        ports.heard = 1  # "on" was answered, "off" is not: asked again, and never reported as done
        code, ports, _ = self.run_main(['key', '--key', 'KPlay'], ports)
        self.assertEqual((code, ports.remote), (1, [1, 0, 0]))
        self.assertTrue(ports.closed)

    def run_main(self, argv, ports=None):
        ports, clock, waits = ports or FakePorts(), Clock(), []
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            try:
                code = dev_tools.main(argv, open_ports=lambda: ports, sleep=lambda s: (waits.append(s), clock.sleep(s)),
                                       clock=clock)
            except SystemExit as e:
                code = e.code
        return code, ports, waits

    def test_commands_end_with_a_ping_and_wait_for_its_answer(self):
        code, ports, _ = self.run_main(['synth', '--track', '2', '--engine', 'simple'])
        self.assertEqual(code, 0)
        self.assertEqual(kinds(ports.sent), ['echo', (0xbe, bytes([1, 32])), 'echo'])
        self.assertTrue(ports.closed)
        code, ports, waits = self.run_main(['note', '--channel', '3', '--note', '64', '--seconds', '1.5'])
        self.assertEqual(ports.sent[1:3], [bytes([0x92, 64, 100]), bytes([0x82, 64, 0])])
        self.assertEqual([kinds(ports.sent)[i] for i in (0, 3)], ['echo', 'echo'])
        self.assertEqual(waits, [1.5])

    def test_a_lost_echo_is_sent_again(self):
        code, ports, waits = self.run_main(['synth', '--track', '2', '--engine', 'simple'], FakePorts(lose=2))
        self.assertEqual(code, 0)
        self.assertEqual(kinds(ports.sent), ['echo', 'echo', 'echo', (0xbe, bytes([1, 32])), 'echo'])
        tokens = [received(x)[3] for x in ports.sent if received(x)[2] == dev_tools.ECHO]
        self.assertEqual(len(set(tokens)), 4)  # an answer to an earlier echo never stands for a later one
        self.assertLess(sum(waits), 2 * dev_tools.RESEND_SECONDS + 0.1)

    def test_no_answer_fails_within_the_bound(self):
        code, ports, waits = self.run_main(['synth', '--track', '1', '--engine', 'organ'], FakePorts(answer=False))
        self.assertEqual(code, 1)
        self.assertTrue(ports.closed)
        self.assertEqual(set(kinds(ports.sent)), {'echo'})  # nothing that matters is sent over a link that does not answer
        self.assertLessEqual(sum(waits), dev_tools.REPLY_SECONDS + 0.01)

    def test_replies(self):
        pending = bytearray()
        self.assertEqual(dev_tools.replies(PONG, pending), [(0x12, 6, b'\x40')])
        self.assertEqual(dev_tools.replies(bytes([0x90, 60, 1]), pending), [])
        self.assertEqual(dev_tools.replies(from_os(0x12, 6, b'\x40', damage=1), pending), [])
        split = PONG[6:-1]
        self.assertEqual(dev_tools.replies(HEAD + split[:8] + b'\xf7', pending), [])  # a frame split across messages
        self.assertEqual(dev_tools.replies(HEAD + split[8:] + b'\xf7', pending), [(0x12, 6, b'\x40')])

    def test_new_sequence_each_message(self):
        first, second = (received(dev_tools.synth_message(1, 'prism', next(dev_tools._sequence)))[1] for _ in '12')
        self.assertNotEqual(first, second)

    def test_bad_values_send_nothing(self):
        code, ports, _ = self.run_main(['note', '--channel', '17'])
        self.assertEqual((code, ports.sent), (1, []))


class PatternDevice(FakePorts):
    """A running OS with dev_tools and a project whose tracks have `counts` patterns, pattern 1 selected."""

    def __init__(self, counts, tools=True):
        super().__init__()
        self.counts, self.selected, self.requests, self.tools = counts, [0] * 16, [], tools

    def send(self, message):
        super().send(message)
        if not (self.tools and message[:6] == HEAD):
            return
        kind, payload = received(message)[2:]
        if kind != dev_tools.PATTERN:
            return
        self.requests.append(payload)
        track, wanted = payload
        ok = wanted != 0xff and wanted < self.counts[track]
        if ok:
            self.selected[track] = wanted
        self.inbox.append(from_os(0x12, dev_tools.PATTERN, bytes([track, ok, self.selected[track], self.counts[track]])))


class PatternTest(unittest.TestCase):
    def run_main(self, argv, ports):
        clock, out, err = Clock(), io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                code = dev_tools.main(argv, open_ports=lambda: ports, sleep=clock.sleep, clock=clock)
            except SystemExit as e:
                code = e.code
        return code, out.getvalue(), err.getvalue()

    def test_select(self):
        device = PatternDevice([5] * 16)
        code, out, _ = self.run_main(['pattern', '--track', '3', '--pattern', '4'], device)
        self.assertEqual(code, 0)
        self.assertEqual(device.requests, [bytes([2, 3])])
        self.assertEqual(json.loads(out), {'track': 3, 'pattern': 4, 'patterns': 5})

    def test_read(self):
        device = PatternDevice([2] * 16)
        code, out, _ = self.run_main(['pattern', '--track', '16'], device)
        self.assertEqual(code, 0)
        self.assertEqual(device.requests, [bytes([15, 0xff])])
        self.assertEqual(json.loads(out), {'track': 16, 'pattern': 1, 'patterns': 2})

    def test_a_pattern_the_track_lacks(self):
        code, _, err = self.run_main(['pattern', '--track', '1', '--pattern', '3'], PatternDevice([2] * 16))
        self.assertEqual(code, 1)
        self.assertIn('track 1 has 2 patterns', err)

    def test_out_of_range(self):
        for argv in (['pattern', '--track', '0'], ['pattern', '--track', '17'], ['pattern', '--track', '1', '--pattern', '0']):
            code, _, err = self.run_main(argv, PatternDevice([2] * 16))
            self.assertEqual(code, 1)
            self.assertIn('--track is 1-16', err)

    def test_without_dev_tools(self):
        code, _, err = self.run_main(['pattern', '--track', '1'], PatternDevice([2] * 16, tools=False))
        self.assertEqual(code, 1)
        self.assertIn('does not have the developer tools', err)


WIDTH, HEIGHT = 480, 222
PIXELS = [(i * 37 + 11) & 0xffff for i in range(WIDTH * HEIGHT)]


class ScreenDevice:
    """Answers pings and screen requests as dev_tools does; drops the answers listed in lose once."""

    def __init__(self, lose=()):
        self.inbox, self.lose, self.requests, self.closed = [], set(lose), [], False

    def send(self, message):
        route, _, kind, payload = received(message)
        if kind == dev_tools.ECHO:
            self.inbox.append(from_os(0x12, dev_tools.ECHO_REPLY, payload))
        elif kind == dev_tools.SCREEN:
            (first,) = struct.unpack('<I', payload)
            self.requests.append(first)
            if first in self.lose:
                self.lose.discard(first)
                return
            count = max(0, min(120, WIDTH * HEIGHT - first))
            body = struct.pack('<IHH', first, WIDTH, HEIGHT) + struct.pack(f'<{count}H', *PIXELS[first:first + count])
            self.inbox += [from_os(0x12, dev_tools.SCREEN, b'x'), from_os(0x12, dev_tools.SCREEN, body)]

    def receive(self):
        return self.inbox.pop(0) if self.inbox else None

    def close(self):
        self.closed = True


def decode_png(data):
    """Width, height and RGB rows of the PNGs dev_tools.png writes (filter 0 only)."""
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    width, height = struct.unpack('>II', data[16:24])
    idat = data[data.index(b'IDAT') + 4:data.index(b'IEND') - 8]
    raw = zlib.decompress(idat)
    rows = [raw[y * (3 * width + 1):(y + 1) * (3 * width + 1)] for y in range(height)]
    assert all(r[0] == 0 for r in rows)
    return width, height, [r[1:] for r in rows]


class ScreenTest(unittest.TestCase):
    def take(self, device):
        clock = Clock()
        return dev_tools.read_screen(device, clock.sleep, clock)

    def test_whole_screen_with_a_lost_answer(self):
        device = ScreenDevice(lose={120 * 50})
        width, height, data = self.take(device)
        self.assertEqual((width, height), (WIDTH, HEIGHT))
        self.assertEqual(list(struct.unpack(f'<{WIDTH * HEIGHT}H', data)), PIXELS)
        self.assertEqual(device.requests.count(120 * 50), 2)  # asked again after the timeout
        self.assertEqual(len(device.requests), -(-WIDTH * HEIGHT // 120) + 1)

    def test_without_dev_tools_fails_fast(self):
        class WithoutTools(ScreenDevice):  # the OS ignores the screen request
            def send(self, message):
                if received(message)[2] != dev_tools.SCREEN:
                    super().send(message)
        device, clock = WithoutTools(), Clock()
        with self.assertRaisesRegex(RuntimeError, 'does not have the developer tools'):
            dev_tools.read_screen(device, clock.sleep, clock)
        self.assertLess(clock(), 2)
        self.assertEqual(device.requests, [])

    def test_answers_that_stop_coming_time_out(self):
        class Stalls(ScreenDevice):  # answers the first request, then nothing
            def send(self, message):
                if not self.requests:
                    super().send(message)
                else:
                    self.requests.append(None)
        clock = Clock()
        with self.assertRaisesRegex(RuntimeError, 'did not arrive'):
            dev_tools.read_screen(Stalls(), clock.sleep, clock)
        self.assertGreater(clock(), dev_tools.FIRST_SECONDS)

    def test_png_colours(self):
        data = dev_tools.png(2, 1, struct.pack('<2H', 0xffff, 0xf800))
        self.assertEqual(decode_png(data), (2, 1, [bytes([255, 255, 255, 255, 0, 0])]))

    def test_command_writes_the_png(self):
        with tempfile.TemporaryDirectory() as folder:
            out = os.path.join(folder, 'shot.png')
            clock = Clock()
            with contextlib.redirect_stdout(io.StringIO()) as printed:
                self.assertEqual(dev_tools.main(['screenshot', out], open_ports=ScreenDevice, sleep=clock.sleep, clock=clock), 0)
            self.assertIn('SAVED', printed.getvalue())
            width, height, rows = decode_png(Path(out).read_bytes())
            self.assertEqual((width, height, len(rows[0])), (WIDTH, HEIGHT, 3 * WIDTH))


def text(name):
    return bytes([len(name)]) + name.encode()


class StateDevice(FakePorts):
    """A running OS with dev_tools: answers pings and state requests from its fields."""

    def __init__(self, rows=(), highlighted=0, patch=None, answer=True):
        super().__init__(answer=answer)
        self.rows, self.highlighted, self.patch, self.requests = list(rows), highlighted, patch, []

    def send(self, message):
        super().send(message)
        if not (self.answer and message[:6] == HEAD):
            return
        kind, payload = received(message)[2:]
        if kind != dev_tools.STATE:
            return
        self.requests.append(payload)
        what = payload[0]
        if what == dev_tools.SUMMARY:
            body = bytes([2, 9 if self.rows else 0, 1, 0, 0, 3, 24]) + text('workspace') + bytes([2]) + \
                (0x84a01234).to_bytes(4, 'little')
        elif what == dev_tools.TRACK:
            track = payload[1]
            effect = track >= 14
            name = ('reverb' if track == 14 else 'delay') if effect else 'prism' if track == 0 else ''
            body = bytes([effect, 5 if track == 14 else 18]) + text(name) + bytes([2 if track == 0 else 0])
            body += text('arpeggio' if track == 0 else '') + b''.join(
                (v - 1 if v == 7 else v * 100).to_bytes(4, 'little', signed=True) for v in range(8))
        elif what == dev_tools.LIST:
            first = payload[1] | payload[2] << 8
            body = b''.join(x.to_bytes(2, 'little') for x in (len(self.rows), self.highlighted, first))
            for row in self.rows[first:first + 3]:  # three per answer here
                body += text(row)
        else:
            body = b'\x01'
            if self.patch is not None:
                data = str(payload[1]).encode() + json.dumps(self.patch, indent=1).encode()
                for i in range(0, len(data), 40):
                    self.inbox.append(dev_tools.PATCH_HEAD + pack(data[i:i + 40]) + b'\xf7')
        self.inbox.append(from_os(0x12, dev_tools.STATE, payload[:2] + body))


class StateTest(unittest.TestCase):
    def run_main(self, argv, ports):
        clock, out = Clock(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            try:
                code = dev_tools.main(argv, open_ports=lambda: ports, sleep=clock.sleep, clock=clock)
            except SystemExit as e:
                code = e.code
        return code, out.getvalue()

    def test_state_without_a_list(self):
        code, out = self.run_main(['state'], StateDevice())
        self.assertEqual(code, 0)
        result = json.loads(out)
        self.assertEqual({k: result[k] for k in ('project', 'track', 'screen', 'shift', 'voices', 'transport',
                                                 'pattern', 'list')}, {
            'project': 'workspace', 'track': 3,
            'screen': {'id': 0, 'name': 'instrument', 'page': 2, 'page_name': 'envelope'},
            'shift': False, 'voices': {'playing': 3, 'limit': 24}, 'transport': 'playing', 'pattern': '84a01234',
            'list': None})
        self.assertEqual(len(result['tracks']), 16)
        self.assertEqual(result['tracks'][0], {'track': 1, 'engine': {'id': 18, 'name': 'prism'},
                                               'player': {'type': 2, 'name': 'arpeggio'},
                                               'values': [0, 100, 200, 300, 400, 500, 600, 6]})
        self.assertEqual(result['tracks'][1]['engine'], {'id': 18, 'name': None})
        self.assertEqual(result['tracks'][1]['player'], {'type': 0, 'name': None})
        self.assertEqual(result['fx'], {'I': {'id': 5, 'name': 'reverb'}, 'II': {'id': 18, 'name': 'delay'}})
        self.assertEqual(sorted(result['tracks'][8]), ['track', 'values'])  # an auxiliary track's are unused
        self.assertEqual(sorted(result['tracks'][14]), ['effect', 'track', 'values'])
        self.assertNotIn('patch', result['tracks'][0])

    def test_state_with_a_list_over_several_answers(self):
        rows = ['chorus', 'delay', 'dist', 'lofi', 'phaser', 'reverb', 'a seventh']
        ports = StateDevice(rows, highlighted=3)
        code, out = self.run_main(['state'], ports)
        self.assertEqual(code, 0)
        result = json.loads(out)
        self.assertEqual(result['screen']['name'], 'list')
        self.assertEqual(result['list'], {'entries': rows, 'selected': 3, 'entry': 'lofi'})
        self.assertEqual([p for p in ports.requests if p[0] == dev_tools.LIST],
                         [bytes([2, 0, 0]), bytes([2, 3, 0]), bytes([2, 6, 0])])

    def test_patches(self):
        patch = {'engine': {'params': [1, 2]}, 'type': 'prism', 'version': 4}
        code, out = self.run_main(['state', '--patches'], StateDevice(patch=patch))
        self.assertEqual(code, 0)
        result = json.loads(out)
        self.assertEqual([t.get('patch') for t in result['tracks']], [patch] * 8 + [None] * 8)

    def test_without_dev_tools(self):
        ports = FakePorts()
        code, _ = self.run_main(['state'], ports)
        self.assertEqual(code, 1)
        self.assertTrue(ports.closed)

    def test_malformed_answers(self):
        with self.assertRaises(ValueError):
            dev_tools.decode_summary(bytes([0, 0, 1, 2, 3, 4, 5, 6, 7, 9]) + b'abc')  # name runs past the end
        with self.assertRaises(ValueError):
            dev_tools.decode_summary(bytes([0, 0, 1, 2, 3, 4, 5, 6, 7, 3]) + b'abc' + bytes([1]))  # transport cut short
        self.assertIsNone(dev_tools.decode_summary(bytes([0, 0, 1, 2, 3, 4, 5, 6, 7, 0, 0, 0, 0, 0, 0]))['pattern'])
        with self.assertRaises(ValueError):
            dev_tools.decode_track(bytes([1, 4, 0, 1, 0, 0, 0]), 1)  # an answer for another track
        with self.assertRaises(ValueError):
            dev_tools.decode_track(bytes([1, 0, 0, 1, 2]) + b'ab', 1)  # ends after the engine's name
        with self.assertRaises(ValueError):
            dev_tools.decode_list(bytes([2, 0, 0, 0, 0, 0, 5, 0]), 0)  # from another first row
        self.assertIsNone(dev_tools.parse_patch(b'1{"type": "pri'))
        self.assertEqual(dev_tools.parse_patch(b'12{"a": 1}\n'), {'a': 1})


if __name__ == '__main__':
    unittest.main()
