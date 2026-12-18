import {decode64, sha256, requireThat} from './core.mjs';
import {PreviewDisplay, SvgDisplay, NoteActivity, headerSvg} from '../sdk/browser/display.mjs';
import {editedShown, shownControls} from '../sdk/browser/controls.mjs';
import {bindKnob} from '../harness/knobs.mjs';

// Pointer, focused-button and computer-keyboard inputs may hold the same note.
// Keep each source separate, returning to the previous held note on release.
export function createNoteInput(audio, activity, onChange) {
  const held = new Map();
  const newest = () => [...held.values()].at(-1);
  return {
    isDown: note => [...held.values()].includes(note),
    press(source, note) {
      if (held.has(source)) return;
      const before = newest();
      const alreadyHeld = [...held.values()].includes(note);
      held.set(source, note);
      if (!alreadyHeld) activity.noteOn(note);
      onChange();
      if (before !== note) audio.play(note);
    },
    release(source) {
      if (!held.has(source)) return;
      const before = newest(), note = held.get(source);
      held.delete(source);
      if (![...held.values()].includes(note)) activity.noteOff(note);
      const after = newest();
      if (before !== after) {
        if (after !== undefined) audio.play(after);
        else {
          audio.release(before);
          // Cancel a pending first-note start, so releasing during worklet
          // setup cannot sound a late note after the gesture has ended.
          if (!audio.playing) audio.stop();
        }
      }
      onChange();
    },
    stop() { held.clear(); activity.panic(); audio.stop(); onChange(); },
  };
}

const NS = 'http://www.w3.org/2000/svg';
const KEYBOARD = ['a','w','s','e','d','f','t','g','y','h','u','j','k'];
const NOTE_NAMES = ['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'];

export function createSpotlight({elements, Audition, document = globalThis.document}) {
  const {screen, controls, keyboard, status, panel, volume, stop} = elements;
  const win = document.defaultView;
  const node = (tag, text, className) => {
    const element = document.createElement(tag);
    if (text !== undefined) element.textContent = text;
    if (className) element.className = className;
    return element;
  };
  let revision = 0, dispose = () => {};
  const reset = () => {
    revision++;
    dispose(); dispose = () => {};
    panel.hidden = true;
    controls.replaceChildren(); keyboard.replaceChildren();
    status.textContent = '';
  };
  async function load(machine) {
    reset();
    if (!machine.preview || !['synth','drum'].includes(machine.kind)) {
      status.textContent = 'A playable browser preview is not available for this machine.';
      return;
    }
    const ticket = revision;
    try {
      const bytes = decode64(machine.preview.wasm);
      requireThat(await sha256(bytes) === machine.preview.sha256, 'Preview module hash mismatch');
      const module = await WebAssembly.compile(bytes);
      if (ticket !== revision) return;
      const display = new PreviewDisplay(module);
      const renderer = new SvgDisplay(machine.artwork, machine.preview.graphics);
      const canvas = document.createElementNS(NS, 'svg'), header = document.createElementNS(NS, 'g');
      canvas.setAttribute('viewBox','0 0 480 220');
      canvas.setAttribute('role','img'); canvas.setAttribute('aria-label',machine.name + ' live machine screen');
      canvas.append(header, renderer.root);
      const parameters = Object.assign(Array(8).fill(0), machine.preview.defaults);
      let shown = [0,1,2,3], handle, previous;
      const reduced = win.matchMedia('(prefers-reduced-motion: reduce)');
      const activity = new NoteActivity(), keyButtons = new Map(), removers = [];
      const frame = (elapsed = 0) => {
        renderer.apply(display.tick(shownControls(parameters,shown),elapsed,activity.note_on_serial,0,reduced.matches,activity));
        header.innerHTML = headerSvg(shown.map(slot => (machine.controls[slot] ?? '').toLowerCase()),
          shown.map((slot,i) => renderer.header[i] || String(Math.round(parameters[slot] / 0x7fffffff * 100))));
      };
      const audio = new Audition(module,parameters,(_playing,error) => {
        if (ticket !== revision) return;
        status.textContent = error ? 'Audio unavailable: ' + error : '';
      });
      const input = createNoteInput(audio,activity,() => {
        for (const [note,key] of keyButtons) key.dataset.down = String(input.isDown(note));
        frame();
      });
      const listen = (target,type,handler) => {
        target.addEventListener(type,handler);
        removers.push(() => target.removeEventListener(type,handler));
      };
      // Register cleanup before mounting any controls, including failure paths.
      dispose = () => {
        win.cancelAnimationFrame(handle);
        removers.splice(0).forEach(remove => remove());
        audio.destroy(); activity.panic();
      };
      for (const [index,name] of machine.controls.entries()) {
        const item = node('div',undefined,'spotlight-control');
        const label = node('span',name), output = node('output');
        const range = node('input',undefined,'knob-range');
        range.type = 'range'; range.min = '0'; range.max = '1'; range.step = '.001';
        range.value = String(parameters[index] / 0x7fffffff); range.tabIndex = -1;
        range.setAttribute('aria-hidden','true');
        const knob = document.createElementNS(NS,'svg');
        knob.classList.add('spotlight-dial'); knob.setAttribute('viewBox','0 0 60 60');
        knob.setAttribute('role','slider'); knob.setAttribute('tabindex','0');
        knob.setAttribute('aria-label',name + ' knob'); knob.setAttribute('aria-valuemin','0'); knob.setAttribute('aria-valuemax','100');
        knob.setAttribute('aria-orientation','vertical');
        knob.innerHTML = '<title>Drag up or down to adjust. Hold Shift for fine control.</title><circle class="dial-ring" cx="30" cy="30" r="27"/><circle class="dial-cap" cx="30" cy="30" r="18"/><line x1="30" y1="16" x2="30" y2="23"/>';
        const update = (edited = false) => {
          const value = Number(range.value), percent = Math.round(value * 100);
          parameters[index] = Math.round(value * 0x7fffffff);
          if (edited) shown = editedShown(shown,machine.positions ?? machine.controls.map((_,i) => i % 4),index,machine.pages ?? false);
          knob.setAttribute('aria-valuenow',String(percent)); knob.setAttribute('aria-valuetext',percent + '%');
          knob.querySelector('line').setAttribute('transform',`rotate(${-135 + 270 * value} 30 30)`);
          output.textContent = percent + '%';
          audio.setParameters(parameters); frame();
        };
        listen(range,'input',() => update(true));
        removers.push(bindKnob(knob,range));
        update();
        item.append(label,knob,output,range); controls.append(item);
      }
      for (let offset = 0; offset < KEYBOARD.length; offset++) {
        const note = 60 + offset, shortcut = KEYBOARD[offset];
        const black = [1,3,6,8,10].includes(note % 12);
        const key = node('button',shortcut.toUpperCase(),'spotlight-key' + (black ? ' black' : ' white'));
        key.type = 'button'; key.dataset.down = 'false';
        key.setAttribute('aria-label',NOTE_NAMES[note % 12] + (Math.floor(note / 12) - 1) + ' (' + shortcut.toUpperCase() + ')');
        keyButtons.set(note,key);
        listen(key,'pointerdown',event => {
          if (event.button !== 0) return;
          event.preventDefault();
          if (document.activeElement?.classList.contains('spotlight-key')) document.activeElement.blur();
          key.setPointerCapture(event.pointerId);
          input.press('pointer-' + event.pointerId,note);
        });
        for (const type of ['pointerup','pointercancel','lostpointercapture']) listen(key,type,event => input.release('pointer-' + event.pointerId));
        listen(key,'keydown',event => {
          if (event.key === ' ' || event.key === 'Enter') { event.preventDefault(); if (!event.repeat) input.press('button-' + note,note); }
        });
        listen(key,'keyup',event => { if (event.key === ' ' || event.key === 'Enter') input.release('button-' + note); });
        listen(key,'blur',() => input.release('button-' + note));
        keyboard.append(key);
      }
      listen(win,'keydown',event => {
        if (event.key === 'Escape') { input.stop(); return; }
        if (event.ctrlKey || event.altKey || event.metaKey || event.target?.closest?.('input,textarea,select,[contenteditable]:not([contenteditable="false"])')) return;
        const offset = KEYBOARD.indexOf(event.key.toLowerCase());
        if (offset < 0 || event.repeat) return;
        event.preventDefault(); input.press('key-' + KEYBOARD[offset],60 + offset);
      });
      listen(win,'keyup',event => input.release('key-' + event.key.toLowerCase()));
      listen(win,'blur',() => input.stop());
      listen(document,'visibilitychange',() => { if (document.hidden) input.stop(); });
      listen(win,'pagehide',() => input.stop());
      listen(stop,'click',() => input.stop());
      listen(volume,'input',() => audio.setVolume(Number(volume.value) / 100));
      audio.setVolume(Number(volume.value) / 100);
      screen.replaceChildren(canvas); panel.hidden = false;
      status.textContent = '';
      frame();
      const animate = time => {
        if (ticket !== revision) return;
        const elapsed = previous === undefined ? 0 : time - previous;
        if (!document.hidden && elapsed >= 32) { frame(Math.min(100,Math.round(elapsed * 1024 / 1000))); previous = time; }
        previous ??= time;
        handle = win.requestAnimationFrame(animate);
      };
      const motionChanged = () => {
        win.cancelAnimationFrame(handle); previous = undefined;
        if (!reduced.matches) handle = win.requestAnimationFrame(animate);
        else frame();
      };
      listen(reduced,'change',motionChanged);
      motionChanged();
    } catch (error) {
      if (ticket !== revision) return;
      reset();
      status.textContent = 'Playable preview unavailable: ' + error.message;
    }
  }
  return {load,reset,destroy:reset};
}
