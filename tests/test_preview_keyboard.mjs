import test from 'node:test';
import assert from 'node:assert/strict';
import {createPreviewKeyOwners} from '../builder/app.mjs';

test('overlapping typed notes release only after both inputs let go, in either order', () => {
  for (const order of [['typed:KeyA', 'typed:KeyK'], ['typed:KeyK', 'typed:KeyA']]) {
    const events = [];
    const owners = createPreviewKeyOwners(() => events.push('on'), () => events.push('off'));
    owners.press('typed:KeyA'); // C4 before shifting down an octave.
    owners.press('typed:KeyK'); // The same C4 after shifting down.
    owners.press('typed:KeyK'); // A repeated press does not acquire another hold.
    owners.release(order[0]);
    assert.deepEqual(events, ['on']);
    owners.release(order[1]);
    owners.release(order[1]);
    assert.deepEqual(events, ['on', 'off']);
  }
});

test('pointer release and button blur cannot release a typed note', () => {
  const events = [];
  const owners = createPreviewKeyOwners(() => events.push('on'), () => events.push('off'));
  owners.press('typed:KeyA');
  owners.press('pointer:1');
  owners.press('button:Enter');
  owners.release('pointer:1');
  owners.releaseWhere(source => !source.startsWith('typed:'));
  assert.deepEqual(events, ['on']);
  owners.release('typed:KeyA');
  assert.deepEqual(events, ['on', 'off']);
});

test('panic forgets owners so stale releases do nothing and the note can restart', () => {
  const events = [];
  const owners = createPreviewKeyOwners(() => events.push('on'), () => events.push('off'));
  owners.press('typed:KeyA');
  owners.press('pointer:1');
  owners.clear();
  owners.release('pointer:1');
  owners.release('typed:KeyA');
  assert.deepEqual(events, ['on']);
  owners.press('typed:KeyA');
  owners.release('typed:KeyA');
  assert.deepEqual(events, ['on', 'on', 'off']);
});
