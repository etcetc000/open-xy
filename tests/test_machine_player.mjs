import test from 'node:test';
import assert from 'node:assert/strict';
import {DEMO_LENGTH, DEMO_SWEEP, DEMO_SWEEPS_AT, OCTAVE_RANGE, createNoteInput, kitPads, voiceWords, demoState, keyNote, noteName, shiftOctave} from '../builder/machine-player.mjs';
import {NoteActivity} from '../sdk/browser/display.mjs';

test('a synth keeps its Shift defaults when an encoder changes', () => {
  const controls = Array(8).fill(0), shift = Array(8).fill(11);
  assert.deepEqual(voiceWords(controls, {}), controls);
  controls[3] = 42;
  assert.deepEqual(voiceWords(controls, {shift}), [...controls, ...shift]);
});

test('kit keys select models, retain edits and play through release', () => {
  const bytes = new Uint8Array(64);
  const pads = kitPads({memory:bytes, opxy_drum_defaults(key) {
    bytes.set([key - 53, key, 1, 2, 3, 4, 5, 6, 7], 8);
    return 8;
  }, opxy_drum_count:() => 0, opxy_drum_model_name:() => 0}, {models:2});
  const calls = [];
  const input = createNoteInput({play:key => calls.push([key, pads.selected.model])},
    new NoteActivity(), () => {}, {selectPad:pads.select});
  input.press('a', 53);
  assert.equal(pads.turn(0, 1), 0x7fffffff);
  input.press('b', 54);
  assert.equal(pads.selected.controls[0], 54);
  input.release('b');
  input.release('a');
  assert.deepEqual(calls, [[53,0], [54,1]]);
  assert.equal(pads.select(53).controls[0], 127);
});

// Mono notes replace whatever sounds ('on'); polyphonic ones join it ('poly').
function fixture(playing = true, polyphonic = false) {
  const calls = [], activity = new NoteActivity();
  const audio = {playing,
    play:(note, {exclusive = true} = {}) => calls.push([exclusive ? 'on' : 'poly',note]),
    release:note => calls.push(['off',note]),stop:() => calls.push(['stop'])};
  const input = createNoteInput(audio,activity,() => {},{polyphonic});
  return {input,activity,calls};
}
test('pointer and computer keys share notes without early release or duplicate triggers', () => {
  const {input,activity,calls} = fixture();
  input.press('pointer',60); input.press('keyboard',60); input.press('keyboard',60);
  assert.deepEqual(calls,[['on',60]]);
  assert.equal(activity.held_notes,1);
  input.release('pointer');
  assert.equal(input.isDown(60),true);
  assert.equal(activity.held_notes,1);
  input.release('keyboard');
  assert.equal(activity.held_notes,0);
  assert.deepEqual(calls,[['on',60],['off',60]]);
});
test('releasing the newest note returns to an older held note and panic clears all sources', () => {
  const {input,activity,calls} = fixture();
  input.press('a',60); input.press('d',64); input.release('d');
  assert.deepEqual(calls,[['on',60],['on',64],['on',60]]);
  assert.equal(activity.held_notes,1);
  input.stop(); input.release('a');
  assert.equal(input.isDown(60),false);
  assert.equal(activity.held_notes,0);
  assert.deepEqual(calls.at(-1),['stop']);
});
test('a key released during audio initialization cancels the pending start', () => {
  const {input,calls} = fixture(false);
  input.press('a',60); input.release('a');
  assert.deepEqual(calls,[['on',60],['off',60],['stop']]);
});
test('octave buttons move the 13 keys by 12 semitones, within C1 to C8', () => {
  assert.deepEqual(OCTAVE_RANGE, [-3, 3]);
  assert.equal(keyNote(0, 0), 60);
  assert.equal(keyNote(12, 0), 72);
  assert.equal(keyNote(0, -1), 48);
  assert.equal(keyNote(12, 3), 108);
  assert.equal(keyNote(0, -3), 24);
  assert.equal(shiftOctave(0, 1), 1);
  assert.equal(shiftOctave(3, 1), 3);
  assert.equal(shiftOctave(-3, -1), -3);
  assert.equal(noteName(60), 'C4');
  assert.equal(noteName(25), 'C♯1');
  assert.equal(noteName(108), 'C8');
});
test('with polyphony every held key sounds, and each note ends on its own release', () => {
  const {input,activity,calls} = fixture(true,true);
  input.press('a',60); input.press('d',64); input.press('g',67);
  assert.deepEqual(calls,[['poly',60],['poly',64],['poly',67]]);
  assert.equal(activity.held_notes,3);
  input.release('d');
  assert.deepEqual(calls.at(-1),['off',64]);
  assert.equal(input.isDown(60),true);
  assert.equal(input.isDown(64),false);
  // The same note from a key and the mouse starts once and ends with the last of them.
  input.press('pointer',60);
  assert.equal(calls.filter(([type,note]) => type === 'poly' && note === 60).length,1);
  input.release('a');
  assert.equal(input.isDown(60),true);
  input.release('pointer'); input.release('g');
  assert.deepEqual(calls.slice(-2),[['off',60],['off',67]]);
  assert.equal(activity.held_notes,0);
});
test('switching polyphony silences what was held, so no note is left hanging', () => {
  const {input,activity,calls} = fixture(true,true);
  input.press('a',60); input.press('d',64);
  input.setPolyphonic(false);
  assert.deepEqual(calls.at(-1),['stop']);
  assert.equal(activity.held_notes,0);
  input.press('a',60); input.press('d',64);
  assert.deepEqual(calls.slice(-2),[['on',60],['on',64]]);
  assert.equal(input.polyphonic,false);
});
test('a polyphonic note released during audio setup cancels the pending start', () => {
  const {input,calls} = fixture(false,true);
  input.press('a',60); input.release('a');
  assert.deepEqual(calls,[['poly',60],['off',60],['stop']]);
});

test('the demo plays a melody, chords, then an arpeggio while each control sweeps, and rests', () => {
  const FULL = 0x7fffffff, half = Math.round(FULL / 2), defaults = [half, half, half, half, 7];
  const at = time => demoState(time, defaults, 4);
  assert.deepEqual(at(0).notes, [60]);
  assert.deepEqual(at(.45).notes, []);  // a gap between melody notes retriggers each one
  assert.deepEqual(at(4.2).notes, [60, 63, 67]);
  assert.deepEqual(at(5.2).notes, [56, 60, 63]);
  assert.equal(at(8.1).notes.length, 1);
  assert.deepEqual(at(15).notes, []);
  // Outside the sweeps every control keeps its default value.
  assert.deepEqual([DEMO_SWEEPS_AT, DEMO_SWEEP, DEMO_LENGTH], [8, 1.5, 16]);
  for (const time of [0, 5, 15]) assert.deepEqual(at(time).parameters, [...defaults, 0, 0, 0]);
  // Each of the first four controls in turn rises near the top, falls near the bottom and returns.
  for (let knob = 0; knob < 4; knob++) {
    const start = DEMO_SWEEPS_AT + DEMO_SWEEP * knob;
    assert.ok(at(start + .5).parameters[knob] > .9 * FULL);
    assert.ok(at(start + 1).parameters[knob] < .1 * FULL);
    assert.ok(Math.abs(at(start + 1.49).parameters[knob] - half) < .01 * FULL);
    assert.deepEqual(at(start + .5).parameters.filter((_, slot) => slot !== knob), [half, half, half, 7, 0, 0, 0]);
  }
  // A machine with two controls sweeps only those; the loop repeats.
  assert.deepEqual(demoState(DEMO_SWEEPS_AT + 2.5 * DEMO_SWEEP, defaults, 2).parameters, [...defaults, 0, 0, 0]);
  assert.deepEqual(demoState(DEMO_LENGTH + 4.2, defaults).notes, at(4.2).notes);
});
