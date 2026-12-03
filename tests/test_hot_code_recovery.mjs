import test from 'node:test';
import assert from 'node:assert/strict';
import {matchesUnplacedModule} from '../builder/hot_code.mjs';

const base = 0x1000, entry = 0x2100, home = 0x3000;
const profile = {module_base: base, hot_code: {method_entry: '0x2100', slot: ['0x2000', '0x2200']}};
const words = values => new Uint8Array(values.flatMap(x => [x & 255, x >>> 8]));
const candidate = words([0xd800, 0, entry, 0, 0x0010, 0, 0, 0]);
const payload = words([0xd800, 0, home + 0x100, 0, 0x0010, 0, 0, 0]);
const matches = (a, b, starts = new Set([base])) => matchesUnplacedModule(a, b, starts, profile, home);

test('relocated renderer operands compare without changing either module', () => {
  const before = payload.slice(), original = candidate.slice();
  assert.ok(matches(candidate, candidate));
  assert.ok(matches(candidate, payload));
  assert.deepEqual(payload, before);
  assert.deepEqual(candidate, original);
});

test('the filter rejects unrelated changes and loads outside decoded functions', () => {
  assert.equal(matches(candidate, payload, new Set()), false);
  assert.equal(matches(candidate, payload.subarray(0, 8)), false);
  for (let at = 0; at < payload.length; ++at) {
    const damaged = payload.slice(); damaged[at] ^= 1;
    assert.equal(matches(candidate, damaged), false, 'changed byte ' + at);
  }
  const dataCandidate = words([0x0010, 0xd800, 0, entry, 0]);
  const dataPayload = words([0x0010, 0xd800, 0, home + 0x100, 0]);
  assert.equal(matches(dataCandidate, dataPayload), false, 'instruction-looking data after return');
});
