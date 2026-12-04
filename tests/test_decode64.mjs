// core.decode64, which kit loading runs over every object, against the platform's decoders: the same bytes as atob and
// Buffer for every valid input, and atob's own error for every invalid one.
import test from 'node:test';
import assert from 'node:assert/strict';
import {decode64} from '../builder/core.mjs';

// What atob gives, as bytes, or the error it throws.
const platform = text => {
  try { return Uint8Array.from(atob(text), c => c.charCodeAt(0)); }
  catch (error) { return error; }
};
const ours = text => {
  try { return decode64(text); }
  catch (error) { return error; }
};

test('decode64 decodes as atob and Buffer do: padding, no padding, whitespace and every byte', () => {
  const valid = ['', 'AA==', 'AAA=', 'AAAA', 'AA', 'AAA', 'QUJD', 'QUI=', 'QQ==', 'QQ', 'QUI', ' QUJD ', 'QU\nJD', 'QU\tJ\rD',
    '/+/+', '////', '+++A', Buffer.from(Uint8Array.from({length: 256}, (_, i) => i)).toString('base64')];
  for (const text of valid) {
    const expected = platform(text);
    assert.ok(expected instanceof Uint8Array, text);
    const decoded = ours(text);
    assert.ok(decoded instanceof Uint8Array, text);
    assert.deepEqual(decoded, expected, text);
    // Buffer agrees on canonical base64 (it skips what atob refuses, so it is compared on valid input only).
    assert.deepEqual(decoded, new Uint8Array(Buffer.from(text, 'base64')), text);
  }
});

test('decode64 refuses what atob refuses, with the same error', () => {
  const invalid = ['A', 'AAAAA', 'A===', '=AAA', 'AA=A', 'AAA==', 'QUJD=', '!!!!', 'QU*D', 'QUJ-', 'QUJ_', 'é', '漢字',
    'QUJ\u{1F600}', '\u0000AAA', 'AAAA====='];
  for (const text of invalid) {
    const expected = platform(text);
    assert.ok(expected instanceof Error, text);
    const error = ours(text);
    assert.ok(error instanceof Error, text);
    assert.equal(error.name, expected.name, text);
    assert.equal(error.message, expected.message, text);
  }
});

test('decode64 decodes a large buffer exactly', () => {
  const bytes = new Uint8Array(24 * 1024 * 1024 + 2);
  for (let at = 0; at < bytes.length; at += 65536) crypto.getRandomValues(bytes.subarray(at, Math.min(bytes.length, at + 65536)));
  const decoded = decode64(Buffer.from(bytes).toString('base64'));
  assert.equal(decoded.length, bytes.length);
  assert.ok(Buffer.from(decoded).equals(Buffer.from(bytes)));
});
