import test from 'node:test';
import assert from 'node:assert/strict';
import {OCTAVE_RANGE, createNoteInput, keyNote, noteName, ownsKeyboard, shiftOctave} from '../builder/spotlight.mjs';
import {NoteActivity} from '../sdk/browser/display.mjs';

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
test('computer keys play only the player in front: an open preview dialog takes them from the page', () => {
  const page = {}, inDialog = {};
  const dialog = {contains:element => element === inDialog};
  const closed = {querySelector:() => null}, open = {querySelector:selector => selector === 'dialog[open]' ? dialog : null};
  assert.equal(ownsKeyboard(page,closed),true);
  assert.equal(ownsKeyboard(page,open),false);
  assert.equal(ownsKeyboard(inDialog,open),true);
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
