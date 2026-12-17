// Firmware-free checks of a send effect's workbench module (tooling/preview.py compile_effect_preview):
// the exports tooling expects and no others, no imports, the fixed memory allowance, the parameter
// and block contract, and buffers that lie in memory without overlapping. Usage: wasm exports-json.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const MEMORY = 2 * 1024 * 1024;
const module = await WebAssembly.compile(readFileSync(process.argv[2]));
assert.deepEqual(WebAssembly.Module.imports(module), [], 'An effect module imports nothing');
const exported = WebAssembly.Module.exports(module).map(e => e.name).filter(name => name !== 'memory').sort();
assert.deepEqual(exported, JSON.parse(process.argv[3]), 'Exports are exactly the effect contract');
const instance = new WebAssembly.Instance(module);
const api = instance.exports;
assert.equal(api.memory.buffer.byteLength, MEMORY, 'Fixed preview memory allowance');
assert.throws(() => api.memory.grow(1), RangeError);
assert.equal(api.opxy_effect_abi(), 1);
assert.ok(api.opxy_effect_state_bytes() <= 476, 'State fits the stock FX slot');
assert.ok(api.opxy_effect_state_alignment() <= 4, 'State alignment of the FX object header');
const count = api.opxy_effect_parameter_count();
assert.ok(count === 8 || count === 12, 'Eight parameter words, or twelve with a Shift row');
assert.equal(api.opxy_effect_block_frames(), 64);
assert.equal(api.opxy_effect_sample_rate(), 44100);
const words = api.opxy_effect_buffer_words();
assert.ok(words * 4 <= 524288, 'Buffer within the largest declarable bufferBytes');
assert.ok(api.opxy_effect_dry_kind() <= 2);
// Block and parameter storage: aligned, inside memory, disjoint, and below the heap (static storage).
const heap = api.__heap_base instanceof WebAssembly.Global ? api.__heap_base.value : api.__heap_base;
const regions = [['left', api.opxy_effect_left(), 64 * 4], ['right', api.opxy_effect_right(), 64 * 4],
                 ['parameters', api.opxy_effect_parameters(), count * 4]];
for (const [name, at, bytes] of regions) {
  assert.ok(at % 4 === 0 && at > 0 && at + bytes <= heap && heap <= MEMORY, `${name} lies in static memory`);
}
regions.sort((a, b) => a[1] - b[1]);
for (let i = 1; i < regions.length; ++i)
  assert.ok(regions[i - 1][1] + regions[i - 1][2] <= regions[i][1], `${regions[i - 1][0]} and ${regions[i][0]} do not overlap`);
// The buffer is internal to the module: static storage that, with the regions, fits below the heap.
assert.ok(words * 4 + regions.reduce((sum, r) => sum + r[2], 0) <= heap, 'Buffer and blocks fit in static memory');
// One load, block and reset over silence, as the workbench starts it.
api.opxy_effect_load();
api.opxy_effect_process(0);
api.opxy_effect_reset();
const left = new Int32Array(api.memory.buffer, api.opxy_effect_left(), 64);
assert.ok(left.every(Number.isInteger));
console.log('PASS: effect preview module: exports, no imports, fixed memory and non-overlapping buffers.');
