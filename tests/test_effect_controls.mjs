import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { createControls } from '../sdk/browser/controls.mjs';

const load = name => JSON.parse(readFileSync(new URL(`./fixtures/machines/${name}/definition.json`, import.meta.url), 'utf8'));

test('an effect without a shift row has eight words', () => {
  const controls = createControls(load('probefx'), { kind: 'effect' });
  const words = controls.q31(controls.defaults());
  assert.equal(words.length, 8);
  assert.deepEqual(controls.shift, []);
  assert.deepEqual(words.slice(4), [0, 0, 0, 0]);
});

test('an effect shift choice becomes the shift_row midpoint word', () => {
  const controls = createControls(load('probefxpage'), { kind: 'effect' });
  assert.deepEqual(controls.shift.map(p => p.id), ['mode']);
  assert.ok('mode' in controls.defaults());
  const words = controls.q31({ ...controls.defaults(), mode: 0.5 });
  assert.equal(words.length, 12);
  assert.equal(words[8], 1 * 715827882 + 357913941);
  assert.equal(words[8], 1073741823);
  assert.deepEqual(words.slice(9), [0, 0, 0]);
});

test('every effect shift label maps to its bucket midpoint', () => {
  const controls = createControls(load('probefxpage'), { kind: 'effect' });
  const words = [0, 0.5, 1].map(mode => controls.q31({ ...controls.defaults(), mode })[8]);
  assert.deepEqual(words, [357913941, 1073741823, 1789569705]);
});

test('an effect patch round-trips its shift choice', () => {
  const controls = createControls(load('probefxpage'), { kind: 'effect' });
  const patch = controls.makePatch({ ...controls.defaults(), mode: 1 });
  assert.equal(patch.parametersQ31.length, 12);
  // The screen view belongs to the synth's patch.
  assert.equal('view' in patch, false);
  assert.deepEqual(controls.readPatch(patch), patch);
});

test('synth definitions are unchanged', () => {
  const plain = createControls(load('probesynth'));
  assert.equal(plain.q31(plain.defaults()).length, 8);
  assert.deepEqual(plain.shift, []);
  const shifted = createControls(load('probeshift'));
  const words = shifted.q31(shifted.defaults());
  assert.equal(words.length, 16);
  assert.equal(words[0], Math.round(load('probeshift').parameters[0].default * 0x7fffffff));
});

test('a synth patch with an effect member reads as the synth patch', () => {
  const synth = createControls(load('probesynth'));
  const effect = createControls(load('probefxpage'), { kind: 'effect' });
  const patch = synth.makePatch(synth.defaults());
  const combined = { ...patch, effect: { ...effect.makePatch(effect.defaults()), send: 1, busDb: -84, tempo: 120 } };
  assert.deepEqual(synth.readPatch(combined), patch);
});
