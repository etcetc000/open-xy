import test from 'node:test';
import assert from 'node:assert/strict';
import { bindKnob, releaseSlidersAfterPointer, takesTyping } from '../harness/knobs.mjs';

function fixture(value = 0.5, onGesture) {
  const knob = new EventTarget(), range = new EventTarget(), doc = new EventTarget();
  doc.defaultView = new EventTarget();
  knob.ownerDocument = doc;
  const classes = new Set(), captured = new Set();
  knob.classList = { add: value => classes.add(value), remove: value => classes.delete(value) };
  knob.focus = () => { knob.focused = true; };
  knob.blur = () => { knob.focused = false; };
  knob.setPointerCapture = id => captured.add(id);
  knob.hasPointerCapture = id => captured.has(id);
  knob.releasePointerCapture = id => captured.delete(id);
  Object.assign(range, { min: '0', max: '1', step: '0.001', value: String(value) });
  const edits = [];
  range.addEventListener('input', () => edits.push(Number(range.value)));
  const dispose = bindKnob(knob, range, onGesture);
  function pointer(type, clientY = 100, extra = {}) {
    knob.dispatchEvent(Object.assign(new Event(type, { cancelable: true }),
      { pointerId: 1, button: 0, clientY, shiftKey: false, ...extra }));
  }
  function key(key, shiftKey = false) {
    knob.dispatchEvent(Object.assign(new Event('keydown', { cancelable: true }), { key, shiftKey }));
  }
  return { knob, range, doc, edits, classes, pointer, key, dispose };
}

test('gesture callback receives the original event after the parameter is updated', () => {
  const seen = [];
  const f = fixture(0.5, event => seen.push({event, value:Number(f.range.value)}));
  f.pointer('pointerdown');
  f.pointer('pointermove', 80);
  f.key('End');
  assert.deepEqual(seen.map(x => [x.event.type, x.value]),
    [['pointerdown',0.5],['pointermove',0.6],['keydown',1]]);
  assert.ok(seen.every(x => x.event.isTrusted === false), 'synthetic gestures must never become trusted');
  f.range.value = '0.2';
  f.range.dispatchEvent(new Event('input'));
  assert.equal(seen.length, 3, 'automation does not emit a physical gesture');
});

test('disposing a replaced knob releases capture and removes its event handlers', () => {
  const f = fixture();
  f.pointer('pointerdown'); f.dispose();
  assert.equal(f.knob.hasPointerCapture(1),false);
  f.pointer('pointermove',0); f.key('ArrowUp'); f.pointer('pointerdown');
  assert.deepEqual(f.edits,[]);
  assert.equal(f.knob.hasPointerCapture(1),false);
});

test('relative dragging uses the existing range input without a jump and releases capture', () => {
  const f = fixture(0.25);
  f.knob.focus();
  f.pointer('pointerdown');
  assert.equal(f.knob.focused, false);
  assert.equal(f.knob.hasPointerCapture(1), true);
  assert.deepEqual(f.edits, []);
  f.pointer('pointermove', 60, { pointerId: 2 });
  assert.deepEqual(f.edits, []);
  f.pointer('pointermove', 60, { clientX: -500 });
  assert.deepEqual(f.edits, [0.45]);
  f.pointer('pointerup', 60);
  f.pointer('pointermove', 0);
  assert.deepEqual(f.edits, [0.45]);
  assert.equal(f.knob.hasPointerCapture(1), false);
  assert.equal(f.classes.has('dragging'), false);
});

test('dragging clamps both endpoints and responds immediately when direction reverses', () => {
  const f = fixture();
  f.pointer('pointerdown');
  f.pointer('pointermove', -200);
  assert.equal(Number(f.range.value), 1);
  f.pointer('pointermove', -195);
  assert.equal(Number(f.range.value), 0.975);
  f.pointer('pointermove', 300);
  assert.equal(Number(f.range.value), 0);
  f.pointer('pointermove', 298);
  assert.equal(Number(f.range.value), 0.01);
});

test('Shift drag is ten times finer and retains small accumulated movements', () => {
  const normal = fixture(), fine = fixture();
  normal.pointer('pointerdown'); fine.pointer('pointerdown');
  normal.pointer('pointermove', 80);
  fine.pointer('pointermove', 80, { shiftKey: true });
  assert.equal(Number(normal.range.value), 0.6);
  assert.equal(Number(fine.range.value), 0.51);
  fine.pointer('pointermove', 79, { shiftKey: true });
  fine.pointer('pointermove', 78, { shiftKey: true });
  assert.equal(Number(fine.range.value), 0.511);
});

test('cancellation, capture loss and focus loss cannot leave a stale drag active', () => {
  for (const stop of ['pointercancel', 'lostpointercapture', 'blur', 'window-blur', 'hidden', 'Escape']) {
    const f = fixture();
    f.pointer('pointerdown');
    if (stop === 'window-blur') f.doc.defaultView.dispatchEvent(new Event('blur'));
    else if (stop === 'hidden') { f.doc.hidden = true; f.doc.dispatchEvent(new Event('visibilitychange')); }
    else if (stop === 'Escape') f.key('Escape');
    else f.pointer(stop);
    f.pointer('pointermove', 0);
    assert.deepEqual(f.edits, [], stop);
    assert.equal(f.knob.hasPointerCapture(1), false, stop);
    f.range.value = '0.2';
    f.pointer('pointerdown'); f.pointer('pointermove', 80);
    assert.ok(Math.abs(Number(f.range.value) - 0.3) < 1e-9, stop);
  }
});

test('keyboard adjustments share the range value and right-click does not start dragging', () => {
  const f = fixture();
  f.pointer('pointerdown', 100, { button: 2 }); f.pointer('pointermove', 0);
  assert.deepEqual(f.edits, []);
  f.key('ArrowUp'); assert.equal(Number(f.range.value), 0.51);
  f.key('ArrowLeft', true); assert.equal(Number(f.range.value), 0.509);
  f.key('PageDown'); assert.ok(Math.abs(Number(f.range.value) - 0.409) < 1e-9);
  f.key('Home'); assert.equal(Number(f.range.value), 0);
  f.key('End'); assert.equal(Number(f.range.value), 1);
  f.key('ArrowRight'); assert.equal(Number(f.range.value), 1);
});

test('a focused slider leaves the computer keyboard playing notes; text fields keep their keys', () => {
  const element = (tagName, type, extra = {}) => ({ tagName, type, isContentEditable: false, ...extra });
  for (const type of ['range', 'checkbox', 'radio', 'button', 'color']) assert.equal(takesTyping(element('INPUT', type)), false, type);
  assert.equal(takesTyping(element('BUTTON')), false);
  assert.equal(takesTyping({ tagName: 'svg' }), false);
  assert.equal(takesTyping(null), false);
  for (const type of ['text', 'number', 'search', '']) assert.equal(takesTyping(element('INPUT', type)), true, type || 'no type');
  assert.equal(takesTyping(element('SELECT')), true);
  assert.equal(takesTyping(element('TEXTAREA')), true);
  assert.equal(takesTyping(element('DIV', undefined, { isContentEditable: true })), true);
});

test('a slider let go of with the pointer gives up focus, so no focus ring follows; one reached by keyboard keeps it', () => {
  const doc = new EventTarget();
  const slider = (type = 'range') => ({ type, tagName: 'INPUT', focused: true, blur() { this.focused = false; } });
  const pointer = (name, target) => Object.defineProperty(new Event(name), 'target', { value: target });
  releaseSlidersAfterPointer(doc);
  const dragged = slider();
  doc.dispatchEvent(pointer('pointerdown', dragged));
  doc.dispatchEvent(pointer('pointerup', { tagName: 'BODY' }));
  assert.equal(dragged.focused, false, 'released outside the slider');
  const tabbed = slider();
  doc.dispatchEvent(pointer('pointerup', tabbed));
  assert.equal(tabbed.focused, true, 'no pointer press began on it');
  const box = slider('number');
  doc.dispatchEvent(pointer('pointerdown', box));
  doc.dispatchEvent(pointer('pointerup', box));
  assert.equal(box.focused, true, 'a typing field keeps focus');
});
