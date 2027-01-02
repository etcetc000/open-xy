// A control's markup: its label, knob, value readout and the range input the knob edits.
// Ids: the range `id`, the knob `knob-<id>`, its pointer `dial-<id>`, the readout `value-<id>`.
export function knobControl(id, label) {
  const item = document.createElement('div');
  item.className = 'control';
  item.innerHTML = `<label for="${id}">${label}</label><svg id="knob-${id}" class="dial" viewBox="0 0 60 60" role="slider" tabindex="0" aria-label="${label} knob" aria-valuemin="0" aria-valuemax="1" aria-orientation="vertical"><title>Drag up or down to adjust. Hold Shift for fine control.</title><circle class="dial-ring" cx="30" cy="30" r="27"/><circle class="dial-cap" cx="30" cy="30" r="18"/><line id="dial-${id}" x1="30" y1="16" x2="30" y2="23"/></svg><output id="value-${id}" for="${id}"></output><input id="${id}" type="range" min="0" max="1" step="0.001" aria-label="${label}">`;
  return item;
}
// Whether a focused element takes typed letters. A slider or button doesn't, so the computer keyboard keeps playing notes.
const UNTYPED = new Set(['range', 'checkbox', 'radio', 'button', 'submit', 'reset', 'color', 'file', 'image']);
export function takesTyping(element) {
  if (!element) return false;
  if (element.isContentEditable || /^(SELECT|TEXTAREA)$/.test(element.tagName)) return true;
  return element.tagName === 'INPUT' && !UNTYPED.has(element.type);
}
// Pointer editing must not leave a keyboard focus ring on a slider: one pressed with the pointer gives up focus when
// the press ends, wherever it ends. A slider reached with Tab keeps its focus ring.
export function releaseSlidersAfterPointer(doc) {
  let pressed = null;
  doc.addEventListener('pointerdown', event => {
    const { target } = event;
    pressed = target?.tagName === 'INPUT' && target.type === 'range' ? target : null;
  }, true);
  doc.addEventListener('pointerup', () => { pressed?.blur(); pressed = null; }, true);
  doc.addEventListener('pointercancel', () => { pressed?.blur(); pressed = null; }, true);
}
// Knobs edit their existing range input, sharing its parameter and audio update path.
export function bindKnob(knob, range, onGesture = () => {}) {
  const min = Number(range.min), max = Number(range.max), step = Number(range.step);
  let drag = null;
  const listeners = [];
  const listen = (target, type, handler) => {
    target.addEventListener(type, handler);
    listeners.push(() => target.removeEventListener(type, handler));
  };
  function setValue(value, gesture) {
    const clamped = Math.min(max, Math.max(min, value));
    range.value = String(Math.min(max, Math.max(min, min + Math.round((clamped - min) / step) * step)));
    range.dispatchEvent(new Event('input', { bubbles: true }));
    onGesture(gesture);
  }
  function endDrag(event) {
    if (!drag || event?.pointerId !== undefined && event.pointerId !== drag.pointerId) return;
    const { pointerId } = drag;
    drag = null;
    knob.classList.remove('dragging');
    if (knob.hasPointerCapture(pointerId)) knob.releasePointerCapture(pointerId);
  }
  listen(knob, 'pointerdown', event => {
    if (event.button !== 0 || drag) return;
    event.preventDefault();
    // Pointer editing must not leave a keyboard focus ring behind.
    knob.blur();
    knob.setPointerCapture(event.pointerId);
    drag = { pointerId: event.pointerId, y: event.clientY, value: Number(range.value) };
    knob.classList.add('dragging');
    onGesture(event);
  });
  listen(knob, 'pointermove', event => {
    if (!drag || event.pointerId !== drag.pointerId) return;
    event.preventDefault();
    const sensitivity = (max - min) / (event.shiftKey ? 2000 : 200);
    drag.value = Math.min(max, Math.max(min, drag.value + (drag.y - event.clientY) * sensitivity));
    drag.y = event.clientY;
    setValue(drag.value, event);
  });
  for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) listen(knob, type, endDrag);
  listen(knob, 'blur', () => endDrag());
  const doc = knob.ownerDocument;
  listen(doc.defaultView, 'blur', () => endDrag());
  listen(doc, 'visibilitychange', () => { if (doc.hidden) endDrag(); });
  listen(knob, 'keydown', event => {
    const direction = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[event.key];
    let value = Number(range.value);
    if (direction) value += direction * step * (event.shiftKey ? 1 : 10);
    else if (event.key === 'PageUp') value += (max - min) / 10;
    else if (event.key === 'PageDown') value -= (max - min) / 10;
    else if (event.key === 'Home') value = min;
    else if (event.key === 'End') value = max;
    else if (event.key === 'Escape') { endDrag(); return; }
    else return;
    event.preventDefault();
    endDrag();
    setValue(value, event);
  });
  return () => { endDrag(); listeners.splice(0).forEach(remove => remove()); };
}
