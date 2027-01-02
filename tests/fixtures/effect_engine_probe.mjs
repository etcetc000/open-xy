// Run by tests/test_effect_preview.py: loads a real probefxpage engine.wasm into EffectEngine.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { EffectEngine } from '../../sdk/browser/effect_engine.mjs';
import { PreviewDisplay } from '../../sdk/browser/display.mjs';
import { shownControls } from '../../sdk/browser/controls.mjs';
import { effectTickArguments } from '../../harness/send.mjs';

const module = new WebAssembly.Module(readFileSync(process.argv[2]));
const engine = EffectEngine.fromModule(module, 44100);
engine.setParameters(new Array(engine.parameterCount).fill(0));
const total = 512, input = Float32Array.from({ length: total }, (_, i) => 0.05 * Math.sin(i * 0.07));
const left = new Float32Array(total), right = new Float32Array(total);
for (let at = 0; at < total; at += 100) {
  const end = Math.min(total, at + 100);
  engine.process(input.subarray(at, end), input.subarray(at, end), left.subarray(at, end), right.subarray(at, end));
}
for (let i = 0; i < total; ++i) {
  const want = i < 64 ? 0 : input[i - 64];
  assert.ok(Math.abs(left[i] - want) < 1e-6 && Math.abs(right[i] - want) < 1e-6, `frame ${i}: ${left[i]} vs ${want}`);
}
if (process.argv[3] === 'readings') {
  const display = new PreviewDisplay(module);
  const input = shownControls(Array(8).fill(0), [0, 1, 2, 3]);
  function read(track, bpmX10, send) {
    const args = effectTickArguments({input, track, shift: 0, choices: [0, 0, 0, 0]}, 34, false, null, null, bpmX10);
    args.at(-1).send = send;
    return display.tick(...args)[0];
  }
  assert.equal(read(14, 1220, {in: 8, out: -5}), 1233);
  assert.equal(read(15, 1080, {in: -6, out: 1}), 1073);
  assert.equal(read(15, 1080, {in: 0, out: 0}), 1080);
  assert.equal(read(14, 1080, null), 1079);
}
if (process.argv[3] === 'wide') {
  const display = new PreviewDisplay(module);
  const page = { input: shownControls(Array(8).fill(0), [0, 1, 2, 3]), track: 14, shift: 0, choices: [0, 0, 0, 0] };
  assert.equal(display.audioWords, 32);
  for (const sequence of [1, 2]) {
    const snapshot = engine.takeAudio();
    assert.equal(snapshot.sequence, sequence);
    const frame = display.tick(...effectTickArguments(page, 34, false, null, snapshot));
    assert.equal(frame[0], sequence, 'The effect display receives a new path key for each snapshot');
  }
}
console.log('ok');
