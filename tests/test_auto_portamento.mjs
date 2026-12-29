import assert from 'node:assert/strict';
import test from 'node:test';
import {PreviewEngine} from '../sdk/browser/engine.mjs';

const rate = 44100;
const block = 64;
const full = 0x7fffffff;
const gain = 0.1 / full;
const pitch = note => Math.round(440 * 2 ** ((note - 69) / 12) / rate * 0x100000000);
const phaseWord = phase => (phase >>> 0) >>> 2;

// A self-contained stereo WASM probe: left is the input pitch word, right is
// its accumulated phase (negated after release). Tests only observe render audio.
function leb(value, signed = false) {
  const bytes = [];
  for (;;) {
    const byte = value & 0x7f;
    value = signed ? value >> 7 : value >>> 7;
    const done = value === -1 ? (byte & 0x40) !== 0 : value === 0 && (!signed || !(byte & 0x40));
    bytes.push(byte | (done ? 0 : 0x80));
    if (done) return bytes;
  }
}
const vector = values => [...leb(values.length), ...values.flat()];
const section = (id, bytes) => [id, ...leb(bytes.length), ...bytes];
const named = (name, kind, index) => [...leb(name.length), ...new TextEncoder().encode(name), kind, ...leb(index)];
const imm = value => [0x41, ...leb(value, true)];
const get = id => [0x20, id];
const set = id => [0x21, id];
const store = offset => [0x36, 2, offset];
const load = offset => [0x28, 2, offset];

function probe(slot, kit = false, blockFrames = block, words = 16, priority) {
  const init = [...get(0), ...imm(0), ...store(0), ...get(0), ...imm(1), ...store(4)];
  const release = [...get(0), ...imm(-1), ...store(4)];
  const functions = [
    ...Object.entries({preview_abi: 1, state_bytes: 8, state_alignment: 4, parameter_count: words,
      block_frames: blockFrames, output_channels: 2, sample_rate: rate, output_peak_q31: full, voice_capacity: 2})
      .map(([name, value]) => [`opxy_${name}`, 0, imm(value)]),
    // Two eight-byte voices at addresses 16 and 24.
    ['opxy_voice_state', 1, [...get(0), ...imm(3), 0x74, ...imm(16), 0x6a]],
    ['opxy_initialize', 2, init], ['opxy_start', 2, init],
    ['opxy_release', 2, release], ['opxy_destroy', 2, release],
    ['opxy_render', 3, [0x03, 0x40, // for i (local 4) in block:
      ...get(3), ...get(4), ...imm(2), 0x74, 0x6a, ...load(0), ...set(5), // inc = pitch[i]
      ...get(1), ...get(4), ...imm(3), 0x74, 0x6a, ...set(6),             // frame = &out[2*i]
      ...get(6), ...get(5), ...store(0),                                  // frame.left = inc
      ...get(0), ...get(0), ...load(0), ...get(5), 0x6a, 0x22, 7, ...store(0), // phase += inc
      ...get(6), ...get(7), ...imm(2), 0x76, ...get(0), ...load(4), 0x6c, ...store(4), // frame.right
      ...get(4), ...imm(1), 0x6a, 0x22, 4, ...imm(blockFrames), 0x49, 0x0d, 0, 0x0b,
    ], [[4, 0x7f]]],
  ];
  if (slot !== undefined) functions.push(['opxy_auto_portamento_slot', 0, imm(slot)]);
  if (priority !== undefined) functions.push(['opxy_note_priority', 1, imm(priority)]);
  if (kit) functions.push(['opxy_drum_defaults', 1, imm(0)]);
  const i32 = 0x7f;
  return new WebAssembly.Module(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0,
    ...section(1, vector([[0x60, 0, 1, i32], [0x60, 1, i32, 1, i32], [0x60, 1, i32, 0],
      [0x60, 4, i32, i32, i32, i32, 0]])),
    ...section(3, vector(functions.map(([, type]) => type))),
    ...section(5, vector([[1, 1, 1]])),
    ...section(6, vector([[i32, 0, ...imm(64), 0x0b]])),
    ...section(7, vector([named('memory', 2, 0), named('__heap_base', 3, 0),
      ...functions.map(([name], index) => named(name, 0, index))])),
    ...section(10, vector(functions.map(([, , code, locals = []]) => {
      const body = [...vector(locals), ...code, 0x0b];
      return [...leb(body.length), ...body];
    }))),
  ]));
}

const optedIn = probe(8);
// Nonzero neighboring controls guard against a hard-coded slot or fallback.
const parameters = amount => Array.from({length: 16}, (_, i) => i === 7 ? Math.round(amount * full) : full);
const audition = (amount = 0.125, module = optedIn) => new PreviewEngine(module, rate, parameters(amount));
function render(engine, frames) {
  const left = new Float64Array(frames), right = new Float64Array(frames);
  engine.render(left, right);
  return [left, right];
}
const words = samples => samples.map(sample => Math.round(sample / gain));
const holds = (samples, word) => assert.ok(words(samples).every(value => value === word), `expected pitch word ${word}`);
function warm(engine, note = 69, frames = 512) {
  assert.equal(engine.noteOn(note, 1), true);
  render(engine, frames);
}

test('overlap and return use the most recently held note, without a new phase or gate', () => {
  const engine = audition();
  warm(engine);
  engine.noteOn(57, 1);
  engine.noteOn(81, 1);
  const [up, right] = render(engine, 128).map(words);
  assert.equal(up[0], pitch(69), 'legato starts at the old pitch');
  assert.ok(up[16] > up[0], 'pitch rises toward the newest note');
  assert.equal(right[0], phaseWord(513 * pitch(69)), 'overlap preserves the sounding oscillator');
  for (let i = 1; i < 16; ++i) {
    assert.ok(Math.abs(up[i] - (up[0] + (up[16] - up[0]) * i / 16)) <= 1,
      'one-pole updates are interpolated in phase increments');
  }
  engine.noteOff(69); // Removing an older held note must not make it the return target.
  engine.noteOff(81);
  const [down, phase] = render(engine, 4800).map(words);
  assert.ok(down[16] < down[0], 'a return reverses the unfinished glide');
  assert.equal(down.at(-1), pitch(57), 'return lands on the remaining held note');
  const priorPhase = up.reduce((sum, increment) => sum + increment, 512 * pitch(69));
  assert.equal(phase[0], phaseWord(priorPhase + down[0]), 'return preserves phase and keeps the gate open');
  engine.noteOn(57, 1); // Repeating a held MIDI note cannot duplicate its stack entry.
  engine.noteOff(81); // Stale key-up cannot release the current gate.
  assert.ok(render(engine, block)[1].every(value => value > 0));
  engine.noteOff(57);
  assert.ok(render(engine, block)[1].every(value => value < 0), 'the last held key closes the gate');
});

test('the amount is quadratic in time; the last fraction of a cent snaps', () => {
  for (const [amount, samples] of [[1, 29106], [0.5, 7277]]) {
    const engine = audition(amount);
    warm(engine);
    engine.noteOn(81, 1);
    const sample = words(render(engine, samples + 1)[0]).at(-1);
    const note = 69 + 12 * Math.log2(sample / pitch(69));
    // One time constant from A4 to A5: 81 - 12/e semitones.
    assert.ok(Math.abs(note - 76.58545) < 0.002, `${amount}: got MIDI pitch ${note}`);
  }
  const engine = audition(0.125);
  warm(engine);
  engine.noteOn(81, 1);
  const [left] = render(engine, 4352).map(words);
  // 0.125 gives tau = 10.3125 ms: 12 semitones falls below 0.1 cent at
  // frame 4272, the first 16-sample update after the threshold crossing.
  assert.ok(left[4256] < pitch(81));
  assert.ok(left.subarray(4272).every(value => value === pitch(81)));
});

test('the 16-sample cadence is independent of host windows and kernel block length', () => {
  const normal = audition(), shortBlocks = audition(0.125, probe(8, false, 7));
  for (const engine of [normal, shortBlocks]) {
    warm(engine, 69, 448); // A common block boundary for 64 and 7 frames.
    engine.noteOn(81, 1);
  }
  for (const frames of [1, 21, 107, 6, 199]) {
    assert.deepEqual(render(shortBlocks, frames), render(normal, frames));
  }
});

test('the smallest nonzero amount is not a bypass or a minimum fixed time', () => {
  const engine = audition(1 / full);
  warm(engine);
  engine.noteOn(81, 1);
  const [left] = render(engine, 17).map(words);
  assert.equal(left[0], pitch(69));
  assert.equal(left[16], pitch(81));
});

test('zero bypasses at the next unrendered block, preserving partial output', () => {
  const zero = audition(0), uninterrupted = audition(0);
  for (const engine of [zero, uninterrupted]) warm(engine, 69, 523);
  zero.noteOn(81, 1);
  for (const frames of [17, 36]) assert.deepEqual(render(zero, frames), render(uninterrupted, frames));
  const [zeroLeft, zeroRight] = render(zero, block);
  holds(zeroLeft, pitch(81));
  assert.equal(words(zeroRight)[0], phaseWord(576 * pitch(69) + pitch(81)), 'instant retune does not retrigger');

  const moving = audition(), reference = audition();
  for (const engine of [moving, reference]) {
    warm(engine);
    engine.noteOn(81, 1);
    render(engine, 19);
  }
  moving.setParameters(parameters(0));
  assert.deepEqual(render(moving, 45), render(reference, 45));
  holds(render(moving, block + 7)[0], pitch(81));
  assert.ok(words(render(reference, 1)[0])[0] < pitch(81), 'the unchanged amount continues gliding');
});

test('a detached attack starts on pitch even while a gliding release tail is audible', () => {
  const next = audition(), tailOnly = audition();
  for (const engine of [next, tailOnly]) {
    warm(engine);
    engine.noteOn(81, 1);
    render(engine, 128);
    engine.noteOff(69);
    engine.noteOff(81);
    render(engine, 37);
  }
  next.noteOn(60, 1);
  const [combined, phase] = render(next, 65);
  const [tail, tailPhase] = render(tailOnly, 65);
  assert.ok(tailPhase.some(value => value < 0), 'the prior release still sounds');
  const firstSampleGain = gain / (rate * 0.005);
  assert.equal(Math.round((combined[0] - tail[0]) / firstSampleGain), pitch(60));
  assert.equal(Math.round((phase[0] - tailPhase[0]) / firstSampleGain), phaseWord(pitch(60)), 'a fresh gate starts a new oscillator');
});

test('panic clears the partial block and held-note history', () => {
  const engine = audition();
  warm(engine);
  engine.noteOn(81, 1);
  render(engine, 23);
  engine.panic();
  assert.ok(render(engine, 71).every(channel => channel.every(value => value === 0)));
  warm(engine, 60);
  holds(render(engine, block)[0], pitch(60));
  engine.noteOff(60);
  assert.ok(render(engine, 6000)[0].slice(-64).every(value => value === 0), 'no old held note is restored');
});

test('priority follows held keys without restarting the gated voice', () => {
  for (const priority of [0, 1, 2, 3, 4]) {
    const engine = audition(0, probe(8, false, block, 16, priority));
    warm(engine, 72);
    engine.noteOn(60);
    engine.noteOn(67);
    const order = priority === 0 ? [72, 67, 60] : priority === 1 ? [60, 67, 72] : [67, 60, 72];
    for (const note of order) {
      holds(render(engine, block)[0], pitch(note));
      engine.noteOff(note);
    }
    assert.ok(render(engine, 6000)[0].slice(-64).every(value => value === 0));
  }
});

test('every slot reads its own parameter word, including Shift slots 9..16', () => {
  const reference = audition(0.125);
  warm(reference);
  reference.noteOn(81, 1);
  const expected = render(reference, 256);
  for (let slot = 1; slot <= 16; ++slot) {
    // Neighbors are full scale, so a wrong amount index changes the glide.
    const values = Array.from({length: 16}, (_, i) => i === slot - 1 ? Math.round(0.125 * full) : full);
    const engine = new PreviewEngine(probe(slot), rate, values);
    warm(engine);
    engine.noteOn(81, 1);
    assert.deepEqual(render(engine, 256), expected, `slot ${slot}`);
  }
});

test('pre-existing synths and drum kits still use independent audition voices', () => {
  for (const module of [probe(), probe(8, true)]) {
    const engine = audition(1, module);
    warm(engine);
    warm(engine, 81);
    holds(render(engine, 17)[0], pitch(69) + pitch(81));
    engine.noteOff(81);
    render(engine, 6000);
    holds(render(engine, 17)[0], pitch(69));
  }
  for (const slot of [0, -1, 17]) assert.throws(() => audition(1, probe(slot)), /Invalid auto portamento slot/);
  // A Shift slot needs the module's sixteen-word layout: eight controls, then its row.
  assert.throws(() => new PreviewEngine(probe(9, false, block, 8), rate, Array(8).fill(0)),
                /Invalid auto portamento slot/);
});
