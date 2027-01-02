import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { createControls, pressedShown } from '../sdk/browser/controls.mjs';
import { effectPageInput } from '../sdk/browser/send.mjs';
import { sha256 } from '../harness/artifacts.mjs';
import { Send, effectScreen, effectTickArguments, readEffectMember } from '../harness/send.mjs';

// The workbench's Send section (harness/send.mjs): routing, patches and the effect's screen.
const definitionOf = name => JSON.parse(readFileSync(new URL(`./fixtures/machines/${name}/definition.json`, import.meta.url), 'utf8'));
const MODULE = new Uint8Array([0, 0x61, 0x73, 0x6d, 1, 0, 0, 0]);

// A Send for probefx (no page) whose engine fetch succeeds, or fails with `wasm: false`.
async function send({ wasm = true, name = 'probefx' } = {}) {
  const manifest = { definition: definitionOf(name), wasm_sha256: await sha256(MODULE), graphics: {} };
  globalThis.fetch = async () => wasm ? { ok: true, arrayBuffer: async () => MODULE.buffer.slice(0) } : { ok: false };
  const statuses = [];
  return { section: new Send(manifest, text => statuses.push(text)), statuses };
}

// An audio graph that logs connections ("a→b") and disconnections ("a↛b", "a↛" for all).
function graph(effect = 'ready') {
  const log = [];
  const node = name => ({ name, connect(to) { log.push(`${name}→${to.name}`); return to; },
                          disconnect(to) { log.push(to ? `${name}↛${to.name}` : `${name}↛`); } });
  const gains = ['dry', 'send'];
  const context = {
    sampleRate: 44100, currentTime: 0, state: 'running',
    audioWorklet: { addModule: async () => {} },
    createGain() { return Object.assign(node(gains.shift()), { gain: { value: 1, setTargetAtTime() {} } }); },
    createDelay() { return Object.assign(node('delay'), { delayTime: { value: 0 } }); },
  };
  const nodes = [];
  globalThis.AudioWorkletNode = class {
    constructor(audioContext, name, options) {
      if (effect === 'throw') throw new Error('Effect constructor trapped.');
      Object.assign(this, node('effect'), { context: audioContext, options, port: { postMessage() {}, onmessage: null } });
      nodes.push(this);
      setTimeout(() => effect === 'ready'
        ? this.port.onmessage?.({ data: { ready: true, backend: 'cpp-wasm', blockFrames: 64, dry: 1 } })
        : this.onprocessorerror?.());
    }
  };
  return { context, synth: node('synth'), destination: node('volume'), log, nodes };
}

// Every connection the effect made is undone, the synth reaches Volume directly and the
// reason is the section's failure and status.
function playsDry(section, log, statuses, reason) {
  const made = log.filter(entry => entry.includes('→') && entry !== 'synth→volume');
  for (const entry of made) {
    const [from, to] = entry.split('→');
    assert.ok(log.includes(`${from}↛${to}`) || log.includes(`${from}↛`), `${entry} left connected`);
  }
  assert.equal(log.at(-1), 'synth→volume');
  assert.equal(section.node, null); assert.equal(section.backend, null);
  assert.equal(section.dryNode, null); assert.equal(section.sendNode, null); assert.equal(section.dryDelay, null);
  assert.equal(statuses.at(-1), `Send unavailable: ${reason.slice(0, -1)}; the synth plays dry`);
  assert.equal(section.failure, statuses.at(-1));
}

test('the synth plays through the effect, its dry path delayed by the effect block', async () => {
  const { section } = await send();
  const { context, synth, destination, log } = graph('ready');
  await section.connect(context, synth, destination);
  assert.equal(section.failure, null);
  assert.deepEqual(log, ['synth→delay', 'delay→dry', 'dry→volume', 'synth→send', 'send→effect', 'effect→volume']);
  assert.equal(section.dryDelay.delayTime.value, 64 / 44100);
  assert.equal(section.backend.backend, 'cpp-wasm');
});

for (const [why, effect, wasm, reason] of [
  ['engine does not load', 'ready', false, 'Compiled preview is unavailable.'],
  ['processor cannot be constructed', 'throw', true, 'Effect constructor trapped.'],
  ['processor fails to start', 'error', true, 'Effect processor failed.'],
]) {
  test(`the synth plays dry when the effect's ${why}`, async () => {
    const { section, statuses } = await send({ wasm });
    const { context, synth, destination, log, nodes } = graph(effect);
    await section.connect(context, synth, destination);
    playsDry(section, log, statuses, reason);
    // A late message from the abandoned node changes nothing.
    for (const late of nodes) late.port.onmessage?.({ data: { ready: true, backend: 'cpp-wasm' } });
    assert.equal(section.backend, null);
  });
}

test('the synth plays dry when a running effect stops', async () => {
  const { section, statuses } = await send();
  const { context, synth, destination, log, nodes } = graph('ready');
  await section.connect(context, synth, destination);
  const snapshot = section.takeAudio();
  nodes[0].onprocessorerror();
  playsDry(section, log, statuses, 'Effect processor stopped.');
  // The page's pending snapshot reads nothing, rather than waiting out its timeout.
  assert.equal(await snapshot, null);
});

test('an effect member for another effect, or with no effect loaded, is ignored', async () => {
  const { section } = await send();
  const other = { kind: 'opxy-machine-preview', machine: 'ringmod', parameters: {}, parametersQ31: [] };
  assert.equal(readEffectMember(undefined, section), null);
  assert.deepEqual(readEffectMember(other, section), { ignored: 'ringmod' });
  assert.deepEqual(readEffectMember(other, null), { ignored: 'ringmod' });
  assert.deepEqual(readEffectMember(42, null), { ignored: null });
});

test("an effect member for the loaded effect is checked whole, and its errors name the member", async () => {
  const { section } = await send();
  const member = section.patch();
  const read = readEffectMember({ ...member, send: 0.5, busDb: -60 }, section);
  assert.deepEqual(read, { values: section.controls.defaults(), amount: 0.5, busDb: -60 });
  for (const broken of [{ ...member, send: 2 }, { ...member, busDb: -5 }, { ...member, parametersQ31: [] },
                        { ...member, parameters: { ...member.parameters, drive: 3 } }, { ...member, machine: undefined }, null]) {
    assert.throws(() => readEffectMember(broken, section), /^Error: Effect member: /);
  }
  // Applying sets the whole member at once.
  section.applyPatch(read);
  assert.equal(section.amount, 0.5); assert.equal(section.busDb, -60);
});

test("a paged effect's header shows its Shift row on page 2 as on page 1", () => {
  const definition = definitionOf('probefxpage');
  definition.press = 'page';
  for (const [i, id] of ['rate', 'depth', 'tone', 'width'].entries()) {
    definition.parameters.push({ id, label: id, default: 0, control: i, mapping: { kind: 'linear', minimum: 0, maximum: 1 }, display: 'percent' });
  }
  const controls = createControls(definition, { kind: 'effect' });
  const page2 = pressedShown([0, 1, 2, 3], controls.positions, 0, true);
  assert.deepEqual(page2, [4, 5, 6, 7]);
  const state = { hasPage: true, controls, values: controls.defaults(), scene: null, shown: page2, fullCanvas: false };
  const title = svg => svg.match(/<text x="5" y="10"[^>]*>([^<]*)</)[1];
  assert.equal(title(effectScreen({ ...state, shiftHeld: true }, 'routing')), 'mode');
  assert.equal(title(effectScreen({ ...state, shown: [0, 1, 2, 3], shiftHeld: true }, 'routing')), 'mode');
  assert.equal(title(effectScreen({ ...state, shiftHeld: false }, 'routing')), 'rate');
});

test('the effect page ticks on track 14 with zero note activity and amp envelope', () => {
  const controls = createControls(definitionOf('probefxpage'), { kind: 'effect' });
  const page = effectPageInput(controls, { ...controls.defaults(), mode: 1 }, [0, 1, 2, 3], true);
  const audio = { count: 1, words: Array(16).fill(7) };
  // A PreviewDisplay-like stub records what tick receives.
  let args = null;
  const stub = { tick(...received) { args = received; } };
  stub.tick(...effectTickArguments(page, 34, true, { available: 1, mask: 2 }, audio));
  const [input, elapsed, serial, track, reducedMotion, activity, model, shift, choices, amp, mix, line, shiftRow,
         encoders, trigger, selectedKey, snapshot, levels] = args;
  assert.equal(args.length, 19);
  assert.deepEqual(args[18], { bpmX10: 0 });
  assert.deepEqual(effectTickArguments(page, 34, true, null, audio, 1375)[18], { bpmX10: 1375 });
  assert.deepEqual(input, page.input);
  assert.equal(elapsed, 34); assert.equal(serial, 0); assert.equal(track, 14); assert.equal(reducedMotion, true);
  assert.equal(activity.held_notes, 0); assert.equal(activity.note_off_serial, 0);
  assert.equal(model, 0); assert.equal(shift, 1); assert.deepEqual(choices, [2, 0, 0, 0]);
  assert.deepEqual(amp, { attack: 0, decay: 0, sustain: 0, release: 0 });
  assert.deepEqual(mix, { pan: 0, level: 0 }); assert.equal(line, 0);
  assert.equal(shiftRow, null);
  assert.deepEqual(encoders, { available: 1, mask: 2 });
  assert.equal(trigger, null); assert.equal(selectedKey, 0);
  assert.equal(snapshot, audio);
  assert.equal(levels, null);
});

test('every frame of the effect page reads the same zero note activity', () => {
  const controls = createControls(definitionOf('probefxpage'), { kind: 'effect' });
  const page = effectPageInput(controls, controls.defaults(), [0, 1, 2, 3], false);
  const first = effectTickArguments(page, 0, false, null, null)[5], second = effectTickArguments(page, 0, false, null, null)[5];
  assert.equal(first, second);
  assert.equal(first.held_notes, 0); assert.equal(first.note_off_serial, 0);
});
