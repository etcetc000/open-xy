"""tools/loadable_stress.py without a device: what it sends and how it reads a start and a recording."""
import array
import importlib.util
import json
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
spec = importlib.util.spec_from_file_location('loadable_stress', ROOT / 'tools/loadable_stress.py')
stress = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stress)
from benchmark import HEAD, frames, unpack  # noqa: E402


class LoadableStress(unittest.TestCase):
    def test_commands_are_te_serial_frames_on_the_command_route(self):
        wire = stress.message(stress.SET_SYNTH_ENGINE, bytes([7, 237]))
        self.assertEqual(wire[:len(HEAD)], HEAD)
        pending = bytearray(unpack(wire[len(HEAD):-1]))
        [(route, _seq, kind, payload)] = list(frames(pending))
        self.assertEqual((route, kind, payload), (0x21, 0xbe, bytes([7, 237])))

    def test_a_key_chord_presses_in_order_and_releases_in_reverse(self):
        self.assertEqual(stress.key_events('KShift+KStep2'),
                         [bytes([0xb0, 55 + 5, 127]), bytes([0xb0, 57 + 5, 127]),
                          bytes([0xb0, 57 + 5, 0]), bytes([0xb0, 55 + 5, 0])])
        self.assertEqual(stress.key_events('KDrum,KSound3'),
                         [bytes([0xb0, 3 + 5, 127]), bytes([0xb0, 3 + 5, 0]),
                          bytes([0xb0, 16 + 5, 127]), bytes([0xb0, 16 + 5, 0])])
        with self.assertRaises(ValueError):
            stress.key_events('KNope')

    def test_key_numbers_are_the_sdks(self):
        text = (ROOT / 'profiles/opxy-1.2.1/knowledge/keys.json').read_text(encoding='utf-8')
        known = {key['name']: key['value'] for key in json.loads(text)}
        names = dict(Metronome='KTempo', M1='KTrack1', M4='KTrack4', ClickDarkGray='KEncClick1',
                     ClickWhite='KEncClick4', Sample='KMic', Record='KRec', Minus='KLeft', Plus='KRight')
        self.assertEqual({name: stress.KEYS[key] for name, key in names.items()}, {name: known[name] for name in names})

    def test_only_modules_that_run_this_start_are_played(self):
        status = {'modules': {'wane': {'reason': 28, 'why': 'heap-budget', 'engine': 90},
                              'additive': {'reason': 0, 'state': 'accelerated', 'engine': 237},
                              'gem': {'reason': 0, 'state': 'loaded', 'engine': 92},
                              'gone': {'reason': 22, 'engine': 0}}}
        self.assertEqual(stress.loaded_engines(status), [('additive', 237), ('gem', 92)])

    def test_loudness_is_each_windows_loudest_tenth_of_a_second(self):
        rate = stress.RATE
        samples = array.array('h', [0] * (rate * 2) + [16384, -16384] * rate)  # 1 s silence, then 1 s at -6 dBFS
        levels = stress.loudness(samples.tobytes(), [('quiet', 0.1, 0.8), ('loud', 1.2, 1.9)])
        self.assertLess(levels[0][1], -150)
        self.assertEqual(levels[1], ('loud', -6.0))
        # A percussive patch: 50 ms of sound right at the note, then nothing. Heard, not averaged away.
        blip = array.array('h', [0] * (rate * 2) + [16384, -16384] * (rate // 20) + [0] * (rate * 2))
        [(_, level)] = stress.loudness(blip.tobytes(), [('blip', 1.0, 2.0)])
        self.assertGreater(level, -10)

    def test_a_window_the_recording_does_not_cover_is_missing_not_silent(self):
        rate = stress.RATE
        samples = array.array('h', [16384, -16384] * rate)  # 1 s at -6 dBFS: the capture stopped there
        levels = stress.loudness(samples.tobytes(), [('heard', 0.2, 0.9), ('cut', 0.5, 1.5), ('after', 2.0, 3.0)])
        self.assertEqual(levels, [('heard', -6.0), ('cut', None), ('after', None)])
        self.assertEqual(stress.verdict(levels + [('quiet', -75.0), ('probe', -90.0)], {'probe'}, -60.0),
                         (['quiet'], ['cut', 'after']))

    def test_windows_count_from_the_captures_first_sample(self):
        # ffmpeg starts capturing late: the file appears 1.2 s after the start with 0.1 s of audio already in it.
        class Capture:
            now, sizes = 100.0, iter([0, 0, 0, stress.RATE * 4 // 10])

            def exists(self):
                return True

            def stat(self):
                return type('Stat', (), {'st_size': next(self.sizes)})()

        capture = Capture()
        origin = stress.capture_origin(capture, clock=lambda: capture.now,
                                       sleep=lambda seconds: setattr(capture, 'now', capture.now + 0.4))
        self.assertAlmostEqual(origin, 101.2 - 0.1)
        with self.assertRaisesRegex(RuntimeError, 'No audio was captured'):
            capture.sizes = iter([0] * 100)
            stress.capture_origin(capture, within=2.0, clock=lambda: capture.now,
                                  sleep=lambda seconds: setattr(capture, 'now', capture.now + 0.4))

    def test_engines_go_on_tracks_2_to_8_and_each_plays_alone_first(self):
        # Stock's SET_SYNTH_ENGINE never reaches the audio processor for track index 0, so nothing is judged there.
        class Routine:
            def __init__(self):
                self.calls = []

            def command(self, kind, payload):
                self.calls.append(('set', kind, tuple(payload)))

            def play(self, label, seconds, tracks):
                self.calls.append(('play', label, seconds, tuple(tracks)))

        r = Routine()
        engines = [(f'm{n}', 100 + n) for n in range(9)]
        stress.play_engines(r, engines, 2.0, 1.0, 'engines')
        sets = [c[2] for c in r.calls if c[0] == 'set']
        self.assertEqual(sets, [(1 + n % 7, 100 + n) for n in range(9)])
        self.assertTrue(all(kind == stress.SET_SYNTH_ENGINE for what, kind, *_ in r.calls if what == 'set'))
        self.assertEqual(r.calls[:2], [('set', 0xbe, (1, 100)), ('play', 'm0 alone', 1.0, (1,))])
        groups = [c for c in r.calls if c[0] == 'play' and not c[1].endswith(' alone')]
        self.assertEqual(groups, [('play', 'engines m0,m1,m2,m3,m4,m5,m6', 2.0, (1, 2, 3, 4, 5, 6, 7)),
                                  ('play', 'engines m7,m8', 2.0, (1, 2))])
        self.assertEqual(len([c for c in r.calls if c[0] == 'play' and c[1].endswith(' alone')]), 9)
        again = Routine()
        stress.play_engines(again, engines[:2], 1.0, 0, 'again')
        self.assertEqual([c for c in again.calls if c[0] == 'play'], [('play', 'again m0,m1', 1.0, (1, 2))])

    def test_the_default_pattern_keys_change_every_tracks_pattern_and_each_first_key_waits_for_remote_mode(self):
        chords = stress.pattern_keys()
        self.assertEqual(chords[:2] + chords[8:9], ['KTape,KSound1,KTrack1', 'KSound2,KTrack1', 'KSound1,KTrack4'])
        self.assertEqual(len(chords), 16)
        did = []

        class Device:
            def send(self, data):
                did.append(bytes(data))

            def ping(self):
                pass

        with mock.patch.object(stress.time, 'sleep', did.append):
            routine = stress.Routine(Device(), 0, lambda line: None, 0)
            routine.keys('KPlay', hold=0)
            routine.keyboard('probe', 0)
        after = [did[i + 1] for i, what in enumerate(did) if what == stress.REMOTE + b'\x01\xf7']
        self.assertEqual(after, [stress.REMOTE_SECONDS] * 2)

    def test_projects_load_first_one_after_another_before_any_note(self):
        sent, slept = [], []

        class Device:
            def send(self, data):
                sent.append(bytes(data))

            def ping(self):
                sent.append(b'ping')

        with mock.patch.object(stress.time, 'sleep', slept.append):
            stress.run(Device(), [('m0', 100)], 0, 0, 0, 'KDrum', 'KSynth', [], ['heavy.xy', 'other.xy'], lambda line: None,
                       stress.time.monotonic())
        first_note = next(i for i, data in enumerate(sent) if data[:1] == b'\x90')
        commands = [list(frames(bytearray(unpack(data[len(HEAD):-1])))) for data in sent[:first_note] if data[:1] == b'\xf0']
        self.assertEqual([(kind, payload) for [(_route, _seq, kind, payload)] in commands],
                         [(stress.LOAD_PROJECT, b'heavy.xy'), (stress.LOAD_PROJECT, b'other.xy')])
        self.assertEqual(slept.count(stress.PROJECT_SECONDS), 2)


if __name__ == '__main__':
    unittest.main()
