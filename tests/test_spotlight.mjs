import test from 'node:test';
import assert from 'node:assert/strict';
import {createNoteInput} from '../builder/spotlight.mjs';
import {NoteActivity} from '../sdk/browser/display.mjs';

function fixture(playing = true) {
  const calls = [], activity = new NoteActivity();
  const audio = {playing,play:note => calls.push(['on',note]),release:note => calls.push(['off',note]),stop:() => calls.push(['stop'])};
  const input = createNoteInput(audio,activity,() => {});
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
