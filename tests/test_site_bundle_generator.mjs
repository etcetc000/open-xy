// A bundle's generator at unlock (docs/catalog.md#generated-content): what it makes is kept part by part, and one that
// does not answer in time is stopped and releases the unlock.
import test from 'node:test';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import * as Bundles from '../builder/site-bundle.mjs';

const hex = bytes => createHash('sha256').update(bytes).digest('hex');
const FILE = new Uint8Array([1, 2, 3, 4]);
const payload = generator => ({generated: {generator, files: {'a.bin': hex(FILE)}, previews: [], fields: [],
  data: [{list: 'objects', object: 'm/v.o', machine: 'm', symbol: 's', offset: 0, size: 4, sha256: hex(FILE)}]}});

test('each made part is kept as a copy of its own bytes, not the buffer it came from', async () => {
  // The generator hands back a 4-byte view into a 1 MiB buffer.
  const made = await Bundles.makeGenerated(payload(`export default async ({files}) => {
    const big = new Uint8Array(1 << 20); big.set(files.get('a.bin'));
    return {data: {m: {s: big.subarray(0, 4)}}, fields: {}};
  };`), new Map([['a.bin', FILE]]));
  const part = made.get(hex(FILE));
  assert.deepEqual([...part], [...FILE]);
  assert.equal(part.buffer.byteLength, 4);
});

test('a generator that never answers is stopped and nothing is unlocked', async () => {
  await assert.rejects(Bundles.makeGenerated(payload('export default () => new Promise(() => {});'),
    new Map([['a.bin', FILE]]), {timeout: 50}), /did not finish in 1 s\. Nothing was unlocked/);
  // In a page it runs in a module worker, which is terminated when time runs out.
  const workers = [];
  class Worker {
    constructor(url, options) { this.url = url; this.options = options; workers.push(this); }
    postMessage(input) { this.input = input; }
    terminate() { this.terminated = true; }
  }
  await assert.rejects(Bundles.makeGenerated(payload('export default () => { for (;;) {} };'),
    new Map([['a.bin', FILE]]), {timeout: 50, worker: Worker}), /did not finish/);
  assert.equal(workers.length, 1);
  assert.equal(workers[0].options.type, 'module');
  assert.ok(workers[0].terminated);
  assert.deepEqual([...workers[0].input.files.keys()], ['a.bin']);
});

test('a result the page cannot read fails at once', async () => {
  class Worker {
    constructor() { this.terminated = false; }
    postMessage() { setTimeout(() => this.onmessageerror({}), 0); }
    terminate() { this.terminated = true; }
  }
  const started = Date.now();
  await assert.rejects(Bundles.makeGenerated(payload('export default () => ({});'), new Map([['a.bin', FILE]]),
    {timeout: 60000, worker: Worker}), /generator failed: its result could not be read/);
  assert.ok(Date.now() - started < 5000);
});
