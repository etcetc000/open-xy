// Run by tests/test_effect_preview.py: loads a real probefxpage engine.wasm into EffectEngine.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { EffectEngine } from '../sdk/browser/effect_engine.mjs';

const engine = EffectEngine.fromModule(new WebAssembly.Module(readFileSync(process.argv[2])), 44100);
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
console.log('ok');
