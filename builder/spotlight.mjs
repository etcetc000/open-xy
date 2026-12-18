import {decode64, sha256, requireThat} from './core.mjs';
import {PreviewDisplay, SvgDisplay, NoteActivity, headerSvg} from '../sdk/browser/display.mjs';
import {editedShown, shownControls} from '../sdk/browser/controls.mjs';
import {bindKnob, takesTyping} from '../harness/knobs.mjs';
import {createScreens, node} from './cards.mjs';
import {isPlayable} from './showcase.mjs';

// Pointer, focused-button and computer-keyboard inputs may hold the same note.
// Mono (polyphonic false): one note sounds, the newest held; releasing it returns
// to the previous held note. Polyphonic: every held note sounds, each ending on
// its own release, up to the machine's voices (the engine steals the oldest).
export function createNoteInput(audio, activity, onChange, {polyphonic = false} = {}) {
  const held = new Map();
  const newest = () => [...held.values()].at(-1);
  const holding = note => [...held.values()].includes(note);
  const input = {
    polyphonic,
    isDown: holding,
    press(source, note) {
      if (held.has(source)) return;
      const before = newest(), alreadyHeld = holding(note);
      held.set(source, note);
      if (!alreadyHeld) activity.noteOn(note);
      onChange();
      if (input.polyphonic) { if (!alreadyHeld) audio.play(note, {exclusive:false}); }
      else if (before !== note) audio.play(note);
    },
    release(source) {
      if (!held.has(source)) return;
      const before = newest(), note = held.get(source);
      held.delete(source);
      const ended = !holding(note);
      if (ended) activity.noteOff(note);
      if (input.polyphonic) {
        if (ended) audio.release(note);
      } else {
        const after = newest();
        if (before !== after) {
          if (after !== undefined) audio.play(after);
          else audio.release(before);
        }
      }
      // Cancel a pending first-note start, so releasing during worklet setup
      // cannot sound a late note after the gesture has ended.
      if (!held.size && !audio.playing) audio.stop();
      onChange();
    },
    stop() { held.clear(); activity.panic(); audio.stop(); onChange(); },
    // Switching modes ends every held note first, so none is left sounding.
    setPolyphonic(value) { input.stop(); input.polyphonic = value; },
  };
  return input;
}

// With a modal dialog open, only a player inside it takes computer keys and
// animates, so the page's spotlight stays quiet behind a machine preview.
export function ownsKeyboard(panel, document) {
  const open = document.querySelector('dialog[open]');
  return !open || open.contains(panel);
}

const NS = 'http://www.w3.org/2000/svg';
const KEYBOARD = ['a','w','s','e','d','f','t','g','y','h','u','j','k'];
const NOTE_NAMES = ['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'];
// The 13 keys span C4–C5; octave buttons move them by up to three octaves either way.
export const OCTAVE_RANGE = [-3, 3];
export const keyNote = (offset, octave) => 60 + 12 * octave + offset;
export const shiftOctave = (octave, step) => Math.min(OCTAVE_RANGE[1], Math.max(OCTAVE_RANGE[0], octave + step));
export const noteName = note => NOTE_NAMES[note % 12] + (Math.floor(note / 12) - 1);

// A verified, compiled preview module, kept with its preview so that showing a
// machine again does not compile it again.
const modules = new WeakMap();
function compiled(preview) {
  if (!modules.has(preview)) {
    const module = (async () => {
      const bytes = decode64(preview.wasm);
      requireThat(await sha256(bytes) === preview.sha256, 'Preview module hash mismatch');
      return WebAssembly.compile(bytes);
    })();
    module.catch(() => modules.delete(preview));
    modules.set(preview, module);
  }
  return modules.get(preview);
}

// The player's fixed controls, built once so the volume, octave readout and
// polyphony choice carry over from one machine to the next.
const PLAYER = `<div class="spotlight-toolbar">
  <label>Volume <input data-part="volume" type="range" min="0" max="100" value="50"></label>
  <div class="octave-shift" role="group" aria-label="Octave">
    <button data-part="octave-down" type="button" title="Octave down (Z)" aria-keyshortcuts="Z">Oct −</button>
    <output data-part="octave" aria-live="polite"></output>
    <button data-part="octave-up" type="button" title="Octave up (X)" aria-keyshortcuts="X">Oct +</button>
  </div>
  <div class="sound-actions">
    <button class="polyphony" data-part="polyphony" type="button" aria-pressed="true" title="Play several notes at once">Polyphony</button>
    <button data-part="stop" type="button">Stop sound</button>
  </div>
</div>
<div class="spotlight-keyboard" data-part="keyboard" role="group" aria-label="Play this machine"></div>`;

// A machine player in `root`, the landing page's spotlight or a preview dialog:
// its name, screen, knobs, toolbar and keyboard, found by their data-part.
// show(machine) draws the machine's screen, then makes it playable where the
// browser can play it. Audition is passed in because its worklet sources load
// through Vite, which the Node tests of this module do not have.
export function createSpotlight({root, Audition, snapshots, fetchPreview, document = globalThis.document}) {
  const win = document.defaultView;
  const part = name => root.querySelector(`[data-part="${name}"]`);
  const screen = part('screen'), controls = part('controls'), status = part('status'), panel = part('player');
  panel.innerHTML = PLAYER;
  const keyboard = part('keyboard'), volume = part('volume'), stop = part('stop'), polyphony = part('polyphony');
  const octaveDown = part('octave-down'), octaveUp = part('octave-up'), octaveLabel = part('octave');
  const screens = createScreens({snapshots, fetchPreview, document});
  // Notes are played on the computer keyboard, which would otherwise light the
  // focus ring of the last control clicked. Rings show once Tab or an arrow key
  // moves focus or turns a knob, and hide again on the next click.
  document.addEventListener('keydown', event => {
    if (event.key === 'Tab' || event.key?.startsWith('Arrow')) root.classList.add('keyboard-focus');
  });
  document.addEventListener('pointerdown', () => root.classList.remove('keyboard-focus'));
  let revision = 0, dispose = () => {};
  const unload = () => {
    revision++;
    dispose(); dispose = () => {};
    panel.hidden = true;
    controls.replaceChildren(); keyboard.replaceChildren();
    status.textContent = '';
  };
  // Stops the sound and frees the player and its screen.
  const reset = () => { unload(); screens.clear(); };
  function show(machine) {
    reset();
    part('name').textContent = machine.name;
    const author = machine.source?.maintainer;
    part('author').textContent = author ? 'by ' + author : '';
    part('author').hidden = !author;
    screen.replaceChildren(node(document, 'p', 'Loading screen…', 'screen-placeholder'));
    // A reset or another machine meanwhile leaves this render null.
    screens.render(machine, screen).then(full => full && load(full));
  }
  async function load(machine) {
    unload();
    if (!isPlayable(machine)) {
      status.textContent = 'A playable browser preview is not available for this machine.';
      return;
    }
    const ticket = revision;
    try {
      const module = await compiled(machine.preview);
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
      let octave = 0, headerText;
      const frame = (elapsed = 0) => {
        renderer.apply(display.tick(shownControls(parameters,shown),elapsed,activity.note_on_serial,0,reduced.matches,activity));
        const text = headerSvg(shown.map(slot => (machine.controls[slot] ?? '').toLowerCase()),
          shown.map((slot,i) => renderer.header[i] || String(Math.round(parameters[slot] / 0x7fffffff * 100))));
        // The header is rebuilt only when a title or value changed, not on every frame.
        if (text !== headerText) header.innerHTML = headerText = text;
      };
      const paintKeys = () => {
        for (const [offset,key] of keyButtons) key.dataset.down = String(input.isDown(keyNote(offset,octave)));
      };
      const audio = new Audition(module,parameters,(_playing,error) => {
        if (ticket !== revision) return;
        status.textContent = error ? 'Audio unavailable: ' + error : '';
      });
      const input = createNoteInput(audio,activity,() => { paintKeys(); frame(); },
        {polyphonic:polyphony.getAttribute('aria-pressed') === 'true'});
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
        const item = node(document,'div',undefined,'spotlight-control');
        const label = node(document,'span',name), output = node(document,'output');
        const range = node(document,'input',undefined,'knob-range');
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
          // Setting up the knobs draws nothing: the first frame follows once all are in place.
          if (edited) { audio.setParameters(parameters); frame(); }
        };
        listen(range,'input',() => update(true));
        removers.push(bindKnob(knob,range));
        update();
        item.append(label,knob,output,range); controls.append(item);
      }
      const labelKeys = () => {
        for (const [offset,key] of keyButtons) key.setAttribute('aria-label',noteName(keyNote(offset,octave)) + ' (' + KEYBOARD[offset].toUpperCase() + ')');
        octaveLabel.textContent = noteName(keyNote(0,octave)) + '–' + noteName(keyNote(KEYBOARD.length - 1,octave));
        octaveDown.disabled = octave === OCTAVE_RANGE[0];
        octaveUp.disabled = octave === OCTAVE_RANGE[1];
      };
      // Held notes keep sounding until released; new presses use the new octave.
      const shift = step => {
        const focused = document.activeElement;
        octave = shiftOctave(octave,step); labelKeys(); frame();
        // A button that turns itself off at the end of the range hands focus to the other one.
        if (focused?.disabled) (focused === octaveUp ? octaveDown : octaveUp).focus();
        paintKeys();
      };
      for (let offset = 0; offset < KEYBOARD.length; offset++) {
        const shortcut = KEYBOARD[offset];
        const black = [1,3,6,8,10].includes(offset % 12);
        const key = node(document,'button',shortcut.toUpperCase(),'spotlight-key' + (black ? ' black' : ' white'));
        key.type = 'button'; key.dataset.down = 'false';
        keyButtons.set(offset,key);
        listen(key,'pointerdown',event => {
          if (event.button !== 0) return;
          event.preventDefault();
          if (document.activeElement?.classList.contains('spotlight-key')) document.activeElement.blur();
          key.setPointerCapture(event.pointerId);
          input.press('pointer-' + event.pointerId,keyNote(offset,octave));
        });
        for (const type of ['pointerup','pointercancel','lostpointercapture']) listen(key,type,event => input.release('pointer-' + event.pointerId));
        listen(key,'keydown',event => {
          if (event.key === ' ' || event.key === 'Enter') { event.preventDefault(); if (!event.repeat) input.press('button-' + offset,keyNote(offset,octave)); }
        });
        listen(key,'keyup',event => { if (event.key === ' ' || event.key === 'Enter') input.release('button-' + offset); });
        listen(key,'blur',() => input.release('button-' + offset));
        keyboard.append(key);
      }
      labelKeys();
      listen(octaveDown,'click',() => shift(-1));
      listen(octaveUp,'click',() => shift(1));
      listen(polyphony,'click',() => {
        const on = polyphony.getAttribute('aria-pressed') !== 'true';
        polyphony.setAttribute('aria-pressed',String(on));
        input.setPolyphonic(on);
      });
      listen(win,'keydown',event => {
        if (event.key === 'Escape') { input.stop(); return; }
        if (event.ctrlKey || event.altKey || event.metaKey || takesTyping(event.target)) return;
        if (event.repeat || !ownsKeyboard(panel,document)) return;
        const step = {z:-1,x:1}[event.key.toLowerCase()];
        if (step) { event.preventDefault(); shift(step); return; }
        const offset = KEYBOARD.indexOf(event.key.toLowerCase());
        if (offset < 0) return;
        event.preventDefault(); input.press('key-' + KEYBOARD[offset],keyNote(offset,octave));
      });
      listen(win,'keyup',event => input.release('key-' + event.key.toLowerCase()));
      listen(win,'blur',() => input.stop());
      listen(document,'visibilitychange',() => { if (document.hidden) input.stop(); });
      listen(win,'pagehide',() => input.stop());
      listen(stop,'click',() => input.stop());
      listen(volume,'input',() => audio.setVolume(Number(volume.value) / 100));
      audio.setVolume(Number(volume.value) / 100);
      audio.setParameters(parameters);
      screen.replaceChildren(canvas); panel.hidden = false;
      frame();
      const animate = time => {
        if (ticket !== revision) return;
        const elapsed = previous === undefined ? 0 : time - previous;
        if (!document.hidden && ownsKeyboard(panel,document) && elapsed >= 32) { frame(Math.min(100,Math.round(elapsed * 1024 / 1000))); previous = time; }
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
      unload();
      status.textContent = 'Playable preview unavailable: ' + error.message;
    }
  }
  return {show,reset};
}
