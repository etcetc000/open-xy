import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { PreviewDisplay } from '../../sdk/browser/display.mjs';

const display = new PreviewDisplay(new WebAssembly.Module(readFileSync(process.argv[2])));
const saved = Object.freeze([11, 12, 13, 14, 0, 0, 0, 0]);
assert.equal(display.pressControl(0, saved, true), null);
assert.throws(() => display.pressControl(4, saved));
assert.throws(() => display.pressControl(1, saved), /Invalid saved/);
assert.throws(() => display.pressControl(2, saved), /Invalid saved/);
assert.deepEqual(display.pressControl(3, saved), [99, 12, 13, 42]);
assert.deepEqual(display.pressControl(0, saved), [99, 12, 13, 14]);
