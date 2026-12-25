"""Stress a running loader base the way someone who enabled every synth would use it, over USB MIDI.

Projects load first (--project, once or more: a heavy one, and a switch to another). Nothing reports that a
load finished, so each gets PROJECT_SECONDS, and they come before any note: sent after notes had played, a
LOAD_PROJECT often changed nothing. Then
every loaded engine goes on an instrument track, seven at a time on tracks 2-8: each plays a chord alone as it
arrives, then the seven play at once at full polyphony; every master effect goes on both FX tracks (FX I and II)
under a held chord; each aux track's page is visited; the transport starts and every track steps through its
patterns (on the arrange page: a new one on each track, then deleted again); and every engine plays again. The OP-XY's USB audio is recorded throughout. It fails when the OS stops answering pings (it crashed or hung), a played step is silent (an engine
alone: that engine is), or the recording does not cover a step. The device's own records say the rest: read
status-audio.json (`startup`, `budget_used`) and crash.json after it, from the menu
(docs/loadable.md#loading-at-start).

Track 1 never gets an engine: on stock 1.2.1 a SET_SYNTH_ENGINE for track index 0 changes the engine the GUI
processor shows, but the audio processor's engine-change function is never called for it (tracks 2-8: every time),
so track 1 goes on playing what the start's project left there, which may be a synth that is turned off.

It installs nothing and reads no device file. Give it this start's status (--status, the device's
open-xy/logs/status-audio.json: the engine number of each module that runs) and the effect count (--factory, the
build's content/op1_factory.json). Requires python-rtmidi and, for --record, ffmpeg.

    python tools/loadable_stress.py --status status-audio.json --factory op1_factory.json --record run.raw

Stock's messages SET_SYNTH_ENGINE (0xbe: track index, engine number) and SET_FX_ENGINE (0xbf: 0 or 1 for FX I
or II, effect index) only queue an action for the OS's worker, which runs one at a time and lets a newer change of
the same kind abort a running one; nothing reports completion. So each change is followed by a ping, which proves it
reached the OS, and --settle seconds for the worker. Keys go through the OS's remote mode (stock key enum), which
wakes the UI as a key press does.
"""
import argparse
import itertools
import json
import math
import re
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from benchmark import HEAD, cobs, crc, frames, pack, unpack  # noqa: E402  (te-serial framing)

ROUTE, REPLY_ROUTE, PING, PING_REPLY = 0x21, 0x12, 5, 6
SET_SYNTH_ENGINE, SET_FX_ENGINE, LOAD_PROJECT = 0xbe, 0xbf, 0xc2
REMOTE = HEAD[:5] + b'\x70'
# The stock key enum, whole up to the last step key. The SDK names some of the same numbers
# (profiles/opxy-1.2.1/knowledge/keys.json: M1..M4 are KTrack1..4), which the test compares.
KEYS = {name: number for number, name in enumerate(
    ['KHelp', 'KTempo', 'KSynth', 'KDrum', 'KTape', 'KMixer'] + [f'KTrack{i}' for i in range(1, 5)]
    + [f'KEncClick{i}' for i in range(1, 5)] + [f'KSound{i}' for i in range(1, 9)]
    + ['KSeq', 'KMic', 'KUsb', 'KBar'] + [f'KKey{i}' for i in range(24)]
    + ['KRec', 'KPlay', 'KStop', 'KLeft', 'KRight', 'KShift'] + [f'KStep{i}' for i in range(1, 17)])}
CHORD = (48, 52, 55, 59, 62, 65, 69, 72)  # eight voices a track, on all eight tracks
ENGINE_TRACKS = (1, 2, 3, 4, 5, 6, 7)  # track indices that take a loaded engine (tracks 2-8; see the top)
RATE = 48000
REMOTE_SECONDS = 0.1  # after remote mode goes on: the device loses a key sent right behind the switch
PROJECT_SECONDS = 20.0  # for a project load: the largest stock project's engines had changed well within it
_sequence = itertools.count(int(time.monotonic() * 1000))


def pattern_keys():
    """Key chords that change every track's pattern: on the arrange page KSoundN selects track N, M1 makes a pattern
    and selects it, and M4 deletes it, which selects the one before."""
    return (['KTape,KSound1,KTrack1'] + [f'KSound{t},KTrack1' for t in range(2, 9)] +
            [f'KSound{t},KTrack4' for t in range(1, 9)])


def message(kind, payload=b''):
    body = bytes([ROUTE, next(_sequence) & 0xff, kind, len(payload), *payload])
    return HEAD + pack(cobs(body + bytes([crc(body)])) + b'\x00') + b'\xf7'


def key_events(keys):
    """'KShift+KStep2': press each in order, release in reverse; 'KDrum,KSound1': one chord after another. As
    remote-mode control changes."""
    events = []
    for chord in keys.split(','):
        names = chord.split('+')
        for name in names:
            if name not in KEYS:
                raise ValueError(f'Unknown key {name}')
        events += [bytes([0xb0, KEYS[n] + 5, 127]) for n in names]
        events += [bytes([0xb0, KEYS[n] + 5, 0]) for n in reversed(names)]
    return events


def loaded_engines(status):
    """The engine number of each module that runs this start (reason 0), in slot order."""
    return [(m, s['engine']) for m, s in sorted(status['modules'].items()) if s.get('reason') == 0 and s.get('engine')]


class Device:
    """The OP-XY's MIDI ports; every command is confirmed by a ping."""

    def __init__(self, clock=time.monotonic):
        import rtmidi
        self.out, self.inp, self.clock = rtmidi.MidiOut(), rtmidi.MidiIn(), clock
        port = re.compile(r'OP[\s_-]*XY', re.I)
        found = [[i for i, n in enumerate(x.get_ports()) if port.search(n)] for x in (self.out, self.inp)]
        if [len(x) for x in found] != [1, 1]:
            raise RuntimeError(f'Expected one OP-XY MIDI port each way: {self.out.get_ports()}, {self.inp.get_ports()}')
        self.inp.ignore_types(sysex=False, timing=True, active_sense=True)
        self.inp.open_port(found[1][0])
        self.out.open_port(found[0][0])
        self.pending = bytearray()

    def send(self, data):
        self.out.send_message(list(data))

    def ping(self, within=3.0):
        """Everything sent before has reached the OS, and it is still running."""
        self.send(message(PING))
        deadline = self.clock() + within
        while self.clock() < deadline:
            got = self.inp.get_message()
            if not got:
                time.sleep(0.002)
                continue
            data = bytes(got[0])
            if data[:len(HEAD)] != HEAD or data[-1:] != b'\xf7':
                continue
            try:
                self.pending.extend(unpack(data[len(HEAD):-1]))
            except ValueError:
                continue
            if any(f[0] == REPLY_ROUTE and f[2] == PING_REPLY for f in frames(self.pending) if not isinstance(f, str)):
                return
        raise RuntimeError(f'The OS did not answer a ping within {within:g} s')

    def close(self):
        self.out.close_port()
        self.inp.close_port()


class Routine:
    def __init__(self, device, settle, log, origin):
        self.device, self.settle, self.log = device, settle, log
        self.started = origin  # the recording's start
        self.windows = []  # (label, start s, end s, probe) of played sound, from the recording's start

    def now(self):
        return time.monotonic() - self.started

    def command(self, kind, payload):
        self.device.send(message(kind, payload))
        self.device.ping()
        time.sleep(self.settle)

    def remote(self):
        """Remote mode on, ready for a key."""
        self.device.send(REMOTE + b'\x01\xf7')
        time.sleep(REMOTE_SECONDS)

    def keys(self, chord, hold=0.08):
        self.remote()
        events = key_events(chord)
        for event in events:
            self.device.send(event)
            time.sleep(hold)
        self.device.send(REMOTE + b'\x00\xf7')
        self.device.ping()

    def play(self, label, seconds, tracks=range(8)):
        begin = self.now()
        for t in tracks:
            for note in CHORD:
                self.device.send(bytes([0x90 | t, note, 100]))
        time.sleep(seconds)
        for t in tracks:
            for note in CHORD:
                self.device.send(bytes([0x80 | t, note, 0]))
        self.device.ping()
        self.windows.append((label, begin, begin + seconds, False))
        self.log(f'{self.now():7.1f}s played {label}')

    def keyboard(self, label, seconds=0.8):
        """C4 on the selected track's keyboard (remote mode): sounds on an instrument track, not on most aux
        tracks. A probe of where the keys went; never a failure."""
        self.remote()
        begin = self.now()
        self.device.send(bytes([0xb0, KEYS['KKey7'] + 5, 127]))
        time.sleep(seconds)
        self.device.send(bytes([0xb0, KEYS['KKey7'] + 5, 0]))
        self.device.send(REMOTE + b'\x00\xf7')
        self.device.ping()
        self.windows.append((label, begin, begin + seconds, True))


def play_engines(r, engines, play, alone, label):
    """Every loaded engine on a track, seven at a time: alone as it arrives (`alone` seconds; 0: not), then the
    group at full polyphony."""
    for first in range(0, len(engines), len(ENGINE_TRACKS)):
        group = engines[first:first + len(ENGINE_TRACKS)]
        tracks = ENGINE_TRACKS[:len(group)]
        for track, (module, engine) in zip(tracks, group):
            r.command(SET_SYNTH_ENGINE, bytes([track, engine]))
            if alone:
                r.play(f'{module} alone', alone, [track])
        r.play(label + ' ' + ','.join(m for m, _ in group), play, tracks)


def run(device, engines, fx_count, settle, play, aux, back, patterns, projects, log, origin):
    r = Routine(device, settle, log, origin)
    device.ping()
    # The projects first, one after another, before any note (see the top).
    for project in projects:
        r.command(LOAD_PROJECT, project.encode('ascii'))
        time.sleep(PROJECT_SECONDS)
        device.ping()
    if projects:
        r.play('project ' + projects[-1], play)
    play_engines(r, engines, play, play / 2, 'engines')
    # Every master effect on FX I and FX II.
    for index in range(fx_count):
        r.command(SET_FX_ENGINE, bytes([0, index]))
        r.command(SET_FX_ENGINE, bytes([1, index]))
        r.play(f'fx {index}', play / 2)
    # Each aux track's page, then back to track 1; the keyboard probes where its keys went.
    r.keyboard('keyboard on track 1')
    for n in range(1, 9):
        r.keys(aux.format(n=n))
        time.sleep(settle / 2)
        r.keyboard(f'keyboard on aux {n}')
    r.keys(back)
    r.keyboard('keyboard back on track 1')
    r.play('after aux pages', play)
    # The transport running while tracks step through their patterns.
    r.keys('KPlay')
    for chord in patterns:
        r.keys(chord)
        r.play('pattern ' + chord, play / 2)
    r.keys('KStop')
    # Every engine again, after all of that.
    play_engines(r, engines, play / 2, 0, 'again')
    device.ping()
    return r.windows


BLOCK, EARLY = 0.1, 0.1  # seconds


def loudness(raw, windows):
    """Each window's loudest 0.1 s, as RMS in dBFS, from 48 kHz s16le stereo: a held chord's level, and a
    percussive patch's short note is still heard. A window starts 0.1 s early (the capture's first sample is known
    only to a packet or two). None for a window the recording does not cover whole (the capture stopped: a step
    with no evidence, not a silent one)."""
    import array
    samples = array.array('h')
    samples.frombytes(raw[:len(raw) // 4 * 4])
    block = int(BLOCK * RATE) * 2
    out = []
    for label, begin, end, *_ in windows:
        first, last = max(0, int((begin - EARLY) * RATE)) * 2, int(end * RATE) * 2
        if last > len(samples):
            out.append((label, None))
            continue
        loudest = max(sum(x * x for x in samples[at:at + block]) for at in range(first, last - block + 1, block))
        out.append((label, round(20 * math.log10(max(math.sqrt(loudest / block), 1e-9) / 32768), 1)))
    return out


def capture_origin(path, within=10.0, clock=time.monotonic, sleep=time.sleep):
    """The clock time of the recording's first sample: ffmpeg starts capturing a while after it is started (0.5 to
    2 s here), so the routine's windows count from the capture, read from the file as it starts to grow (ffmpeg
    writes each packet as it arrives, -flush_packets 1)."""
    deadline = clock() + within
    while clock() < deadline:
        size = path.stat().st_size if path.exists() else 0
        if size:
            return clock() - size / (RATE * 4)
        sleep(0.005)
    raise RuntimeError(f'No audio was captured within {within:g} s')


def verdict(levels, probes, floor):
    """The played steps that were silent, and those the recording does not cover."""
    played = [(label, db) for label, db in levels if label not in probes]
    silent = [label for label, db in played if db is not None and db < floor]
    return silent, [label for label, db in played if db is None]


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('--status', required=True, help="the device's open-xy/logs/status-audio.json from this start")
    p.add_argument('--factory', required=True, help="the build's content/op1_factory.json (its fx_types)")
    p.add_argument('--settle', type=float, default=2.5, help="seconds for the OS's worker after each change")
    p.add_argument('--play', type=float, default=2.0, help='seconds each chord sounds')
    p.add_argument('--aux', default='KDrum,KSound{n}', help="keys selecting aux track n (1-8): 'A+B' held together, "
                   "'A,B' in turn")
    p.add_argument('--back', default='KSynth,KSound1', help='keys selecting instrument track 1 again')
    p.add_argument('--pattern', action='append', default=None, help='key chord changing pattern (repeatable)')
    p.add_argument('--project', action='append', default=[],
                   help='a project to load first (LOAD_PROJECT, a name under content/projects/); give it again '
                        'to switch to another: the routine runs on the last')
    p.add_argument('--record', help='write the USB audio (48 kHz s16le stereo) here')
    p.add_argument('--audio-device', default='OP-XY', help='the avfoundation audio input')
    p.add_argument('--floor', type=float, default=-60.0, help='dBFS a played step must reach')
    p.add_argument('--report', help='write the result as JSON here')
    a = p.parse_args(argv)
    status = json.loads(Path(a.status).read_text())
    engines = loaded_engines(status)
    fx_count = len(json.loads(Path(a.factory).read_text())['fx_types'])
    patterns = a.pattern if a.pattern is not None else pattern_keys()
    started = time.monotonic()
    log = lambda line: print(line, flush=True)  # noqa: E731
    log(f'{len(engines)} loaded engines, {fx_count} effects, budget_used={status.get("budget_used")}')
    recorder, device, failure, windows = None, None, None, []
    try:
        origin = time.monotonic()
        if a.record:
            Path(a.record).unlink(missing_ok=True)
            recorder = subprocess.Popen(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-f', 'avfoundation',
                                         '-i', ':' + a.audio_device, '-ac', '2', '-ar', str(RATE),
                                         '-flush_packets', '1', '-f', 's16le', a.record], stdin=subprocess.PIPE)
            origin = capture_origin(Path(a.record))
        device = Device()
        windows = run(device, engines, fx_count, a.settle, a.play, a.aux, a.back, patterns, a.project, log, origin)
    except RuntimeError as error:
        failure = f'{time.monotonic() - started:.1f}s: {error}'
    finally:
        # Ending the recording never replaces the routine's own failure: when the OS goes, its audio device goes
        # with it and ffmpeg may not answer.
        if device:
            device.close()
        if recorder:
            try:
                recorder.communicate(b'q', timeout=10)
            except (subprocess.TimeoutExpired, OSError):
                recorder.kill()
                recorder.wait()
    levels = loudness(Path(a.record).read_bytes(), windows) if a.record and Path(a.record).exists() else []
    silent, missing = verdict(levels, {w[0] for w in windows if w[3]}, a.floor)
    result = {'ok': failure is None and not silent and not missing, 'failure': failure, 'silent': silent,
              'missing': missing, 'engines': len(engines), 'effects': fx_count,
              'seconds': round(time.monotonic() - started, 1), 'levels': levels,
              'windows': [(label, round(begin, 3), round(end, 3)) for label, begin, end, _ in windows]}
    if a.report:
        Path(a.report).write_text(json.dumps(result, indent=1) + '\n')
    log(('PASS' if result['ok'] else 'FAIL') + f": {len(windows)} steps played, {len(silent)} silent"
        + (f' ({", ".join(silent)})' if silent else '') + (f', {len(missing)} not recorded' if missing else '') + ', '
        + (failure or 'the OS answered throughout'))
    return 0 if result['ok'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
