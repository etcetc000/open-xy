import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { createControls, shownControls } from '../sdk/browser/controls.mjs';
import { EffectEngine } from '../sdk/browser/effect_engine.mjs';
import { BUS_DB_RANGE, DEFAULT_BPM, DEFAULT_BUS_DB, busScale, dryGain, effectPageInput } from '../sdk/browser/send.mjs';

const effectControls = name => createControls(JSON.parse(readFileSync(
  new URL(`./fixtures/machines/${name}/definition.json`, import.meta.url), 'utf8')), { kind: 'effect' });

const LEFT = 1024, RIGHT = 2048, PARAMS = 3072, HEAP = 4096;

// A fake effect module: the effect preview's export names over a real memory, process in JS.
function fake(options = {}) {
  const memory = new WebAssembly.Memory({ initial: 1 });
  const calls = [];
  const left = new Int32Array(memory.buffer, LEFT, 64), right = new Int32Array(memory.buffer, RIGHT, 64);
  const words = new Uint32Array(memory.buffer);
  const api = {
    memory, __heap_base: { value: HEAP },
    opxy_effect_abi: () => options.abi ?? 1,
    opxy_effect_state_bytes: () => options.stateBytes ?? 64, opxy_effect_state_alignment: () => options.alignment ?? 4,
    opxy_effect_parameter_count: () => options.parameterCount ?? 8,
    opxy_effect_block_frames: () => 64, opxy_effect_sample_rate: () => options.rate ?? 44100,
    opxy_effect_dry_kind: () => options.dryKind ?? 0, opxy_effect_dry_value: () => options.dryValue ?? 0,
    opxy_effect_left: () => LEFT, opxy_effect_right: () => RIGHT, opxy_effect_parameters: () => PARAMS,
    opxy_effect_load: () => calls.push('load'),
    opxy_effect_reset: () => calls.push('reset'),
    opxy_effect_process: bpm => { calls.push(['process', bpm]); options.process?.(left, right); },
  };
  if (options.audio) {
    let sequence = 0;
    const count = options.audioWords ?? 16, capacity = count > 16 ? 256 : 16;
    Object.assign(api, {
      opxy_audio_words: () => count, opxy_audio_capacity: () => capacity,
      opxy_audio_sequence: () => sequence,
      opxy_take_audio: (track, address) => {
        ++sequence;
        for (let i = 0; i < capacity; ++i) words[address / 4 + i] = i < count ? i + sequence : 0;
        return count;
      },
    });
  }
  return { api, calls, left, right, memory };
}
const tone = n => Float32Array.from({ length: n }, (_, i) => Math.sin(i * 0.05) * 0.05);

test('compact effect state permitted by the SDK starts and processes audio', () => {
  for (const [stateBytes, alignment] of [[1, 1], [2, 2], [4, 1], [4, 4]]) {
    const f = fake({ stateBytes, alignment });
    const engine = new EffectEngine(f.api, 44100);
    engine.process(null, null, new Float32Array(64), new Float32Array(64));
    assert.equal(engine.stateBytes, stateBytes);
    assert.deepEqual(f.calls, ['load', ['process', 1200]]);
  }
});

test('wide audio snapshots retain the producer sequence for display redraws', () => {
  const engine = new EffectEngine(fake({ audio: true, audioWords: 32 }).api, 44100);
  const first = engine.takeAudio(), second = engine.takeAudio();
  assert.equal(first.sequence, 1);
  assert.equal(second.sequence, 2);
  assert.equal(first.words[0], 1);
  assert.equal(second.words[0], 2);
  assert.equal(second.count, 32);
  assert.equal(second.words.length, 256);
});

test('identity effect returns its input delayed by exactly 64 frames for quanta of 128, 100 and 37', () => {
  for (const quantum of [128, 100, 37]) {
    const engine = new EffectEngine(fake().api, 44100);
    const total = 1000, input = tone(total), output = new Float32Array(total), outR = new Float32Array(total);
    for (let at = 0; at < total; at += quantum) {
      const end = Math.min(total, at + quantum);
      engine.process(input.subarray(at, end), input.subarray(at, end), output.subarray(at, end), outR.subarray(at, end));
    }
    for (let i = 0; i < total; ++i) {
      const want = i < 64 ? 0 : input[i - 64];
      assert.ok(Math.abs(output[i] - want) < 1e-6, `quantum ${quantum} frame ${i}`);
      assert.equal(outR[i], output[i]);
    }
  }
});

test('absent input is silence and mono feeds both channels', () => {
  const f = fake();
  const engine = new EffectEngine(f.api, 44100);
  const a = new Float32Array(128), b = new Float32Array(128);
  engine.process(null, null, a, b);
  assert.ok(a.every(v => v === 0) && b.every(v => v === 0));
  const input = tone(128);
  engine.process(input, null, a, b);
  engine.process(input, null, a, b);
  assert.deepEqual(Array.from(a), Array.from(b));
  assert.ok(a.some(v => v !== 0));
});

test('float to Q31 uses the bus scale and clamps at the Q31 limits', () => {
  let seen;
  const f = fake({ process: left => { seen = Int32Array.from(left); } });
  const engine = new EffectEngine(f.api, 44100);
  const out = new Float32Array(64), outR = new Float32Array(64);
  engine.process(new Float32Array(64).fill(0.1), new Float32Array(64).fill(-0.1), out, outR);
  assert.equal(seen[0], Math.round(2 ** 31 * 10 ** (DEFAULT_BUS_DB / 20)));
  assert.equal(f.right[0], -seen[0]);
  engine.setBusLevel(-6);
  engine.process(new Float32Array(64).fill(1), new Float32Array(64).fill(-1), out, outR);
  assert.equal(seen[0], 2 ** 31 - 1);
  assert.equal(f.right[0], -(2 ** 31));
  // The return is the exact inverse scale.
  engine.process(new Float32Array(64), new Float32Array(64), out, outR);
  assert.ok(Math.abs(out[0] - (2 ** 31 - 1) * 0.1 / (2 ** 31 * 10 ** (-6 / 20))) < 1e-6);
  assert.equal(busScale(-6), 2 ** 31 * 10 ** (-6 / 20) / 0.1);
  assert.throws(() => engine.setBusLevel(-5), /bus level/);
  assert.throws(() => engine.setBusLevel(-109), /bus level/);
  assert.deepEqual(BUS_DB_RANGE, [-108, -6]);
});

test('dryGain is 1 - s(1 - d)', () => {
  assert.equal(dryGain(1, 0), 0); assert.equal(dryGain(0.5, 0.5), 0.75); assert.equal(dryGain(0, 0), 1);
});

test('dryLevel follows a Dry control, a fixed level, or unity', () => {
  assert.equal(new EffectEngine(fake().api, 44100).dryLevel(), 1);
  const fixed = new EffectEngine(fake({ dryKind: 1, dryValue: 0x3fffffff }).api, 44100);
  assert.ok(Math.abs(fixed.dryLevel() - 0.5) < 1e-6);
  const control = new EffectEngine(fake({ dryKind: 2, dryValue: 3 }).api, 44100);
  control.setParameters([0, 0, 0, 0x7fffffff, 0, 0, 0, 0]);
  assert.equal(control.dryLevel(), 1);
  control.setParameters([0, 0, 0, 0, 0, 0, 0, 0]);
  assert.equal(control.dryLevel(), 0);
});

test('reset calls opxy_effect_reset and not opxy_effect_load', () => {
  const f = fake();
  const engine = new EffectEngine(f.api, 44100);
  assert.deepEqual(f.calls, ['load']);
  engine.reset();
  assert.deepEqual(f.calls, ['load', 'reset']);
});

test('tempo is passed to every process call, as bpm_x10', () => {
  const f = fake();
  const engine = new EffectEngine(f.api, 44100);
  const out = new Float32Array(128);
  engine.process(null, null, out, new Float32Array(128));
  engine.setTempo(93.46);
  engine.process(null, null, out, new Float32Array(128));
  assert.deepEqual(f.calls.filter(c => c[0] === 'process').map(c => c[1]), [DEFAULT_BPM * 10, DEFAULT_BPM * 10, 935, 935]);
  assert.throws(() => engine.setTempo(0), /tempo/);
  assert.throws(() => engine.setTempo(10000), /tempo/);
  assert.throws(() => engine.setTempo(NaN), /tempo/);
});

test('a parameter vector of the wrong length or with bad words is refused', () => {
  const f = fake();
  const engine = new EffectEngine(f.api, 44100);
  assert.throws(() => engine.setParameters([0, 0, 0]), /parameter/);
  assert.throws(() => engine.setParameters(new Array(12).fill(0)), /parameter/);
  assert.throws(() => engine.setParameters(new Array(8).fill(0.5)), /parameter/);
  assert.throws(() => engine.setParameters(new Array(8).fill(2 ** 31)), /parameter/);
  engine.setParameters([-(2 ** 31), 1, 2, 3, 4, 5, 6, 2 ** 31 - 1]);
  assert.equal(new Int32Array(f.memory.buffer, PARAMS, 8)[0], -(2 ** 31));
});

test('construction refuses a wrong ABI, sample rate or out-of-memory buffer', () => {
  assert.throws(() => new EffectEngine(fake({ abi: 2 }).api, 44100), /ABI/);
  assert.throws(() => new EffectEngine(fake().api, 48000), /44100/);
  const f = fake();
  f.api.opxy_effect_left = () => 65536;
  assert.throws(() => new EffectEngine(f.api, 44100), /left buffer/);
});

test('construction refuses a block length other than 64', () => {
  const f = fake();
  f.api.opxy_effect_block_frames = () => 128;
  assert.throws(() => new EffectEngine(f.api, 44100), /64-frame/);
});

test('takeAudio reads the snapshot from scratch after the heap, or is null without audio', () => {
  assert.equal(new EffectEngine(fake().api, 44100).takeAudio(), null);
  const f = fake({ audio: true });
  const engine = new EffectEngine(f.api, 44100);
  const snapshot = engine.takeAudio();
  assert.equal(snapshot.count, 16);
  assert.deepEqual(snapshot.words, Array.from({ length: 16 }, (_, i) => i + 1));
  assert.equal(engine.audioAddress, HEAP);
});

test('effect page input is track 14 with shift and choices', () => {
  const controls = effectControls('probefxpage');
  const values = { ...controls.defaults(), mode: 0.5 };
  const page = effectPageInput(controls, values, [0, 1, 2, 3], true);
  assert.equal(page.track, 14); assert.equal(page.shift, 1); assert.deepEqual(page.choices, [1, 0, 0, 0]);
  assert.deepEqual(page.input, shownControls(controls.q31(values).slice(0, 8), [0, 1, 2, 3]));
  assert.equal(effectPageInput(controls, values, [0, 1, 2, 3], false).shift, 0);
  // Every label of the row is its choice, whether or not Shift is held.
  assert.deepEqual([0, 0.5, 1].map(mode => effectPageInput(controls, { ...values, mode }, [0, 1, 2, 3], false).choices[0]), [0, 1, 2]);
  assert.deepEqual(effectPageInput(controls, values, [0, 1, 2, 2], false).input.parameters,
    [0, 1, 2, 2].map(slot => controls.q31(values)[slot]));
});

test('an effect without a shift row reports shift 0 and no choices', () => {
  const controls = effectControls('probefx');
  const page = effectPageInput(controls, controls.defaults(), [0, 1, 2, 3], true);
  assert.equal(page.track, 14); assert.equal(page.shift, 0); assert.deepEqual(page.choices, [0, 0, 0, 0]);
  assert.deepEqual(page.input.slots, controls.q31(controls.defaults()));
});
