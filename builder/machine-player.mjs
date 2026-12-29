import {decode64, sha256, requireThat, kitChoices, kitHeader, kitKey, kitMix, kitModel, kitSelectedKey, kitWord} from './core.mjs';
import {PreviewDisplay, SvgDisplay, NoteActivity, headerSvg} from '../sdk/browser/display.mjs';
import {pressedShown, shownControls} from '../sdk/browser/controls.mjs';
import {bindKnob, takesTyping} from '../harness/knobs.mjs';
import {createScreens, node, sourceLink} from './cards.mjs';
import {isPlayable} from './showcase.mjs';
import {DEVICE_ENCODERS, STRIP_KEYS, deviceStripsSvg} from './device.mjs';

// Pointer, focused-button and computer-keyboard inputs may hold the same note.
// Mono (polyphonic false): one note sounds, the newest held; releasing it returns
// to the previous held note. Polyphonic: every held note sounds, each ending on
// its own release, up to the machine's voices (the engine steals the oldest).
export function createNoteInput(audio, activity, onChange, {polyphonic = false, selectPad, legato = false} = {}) {
  const held = new Map();
  const newest = () => [...held.values()].at(-1);
  const holding = note => [...held.values()].includes(note);
  const input = {
    polyphonic, legato,
    isDown: holding,
    press(source, note) {
      if (held.has(source)) return;
      const before = newest(), alreadyHeld = holding(note);
      held.set(source, note);
      if (!alreadyHeld) { activity.noteOn(note); selectPad?.(note); }
      onChange();
      if (selectPad) { if (!alreadyHeld) audio.play(note); }
      else if (input.legato) { if (!alreadyHeld) audio.play(note); }
      else if (input.polyphonic) { if (!alreadyHeld) audio.play(note, {exclusive:false}); }
      else if (before !== note) audio.play(note);
    },
    release(source) {
      if (!held.has(source)) return;
      const before = newest(), note = held.get(source);
      held.delete(source);
      const ended = !holding(note);
      if (ended) activity.noteOff(note);
      // A kit plays one hit to completion. A release never retriggers the previous pad.
      if (selectPad) { onChange(); return; }
      if (input.legato) {
        if (ended) audio.release(note);
      } else if (input.polyphonic) {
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

const NS = 'http://www.w3.org/2000/svg';
const KEYBOARD = ['a','w','s','e','d','f','t','g','y','h','u','j','k'];
const NOTE_NAMES = ['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'];
// The drawn keyboard runs F to E over two octaves, F3–E5 at octave 0; the octave
// buttons move every key by up to three octaves either way.
export const DEVICE_LOWEST = 53;
export const OCTAVE_RANGE = [-3, 3];
export const deviceNote = (semitone, octave) => DEVICE_LOWEST + 12 * octave + semitone;
// The 13 computer keys play C4–C5 at octave 0: A plays the drawn keyboard's eighth key.
const FIRST_SHORTCUT = 60 - DEVICE_LOWEST;
export const keyNote = (offset, octave) => deviceNote(FIRST_SHORTCUT + offset, octave);
export const shortcutOf = semitone => KEYBOARD[semitone - FIRST_SHORTCUT];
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

const FULL = 0x7fffffff;
// Screens redraw about 30 times a second; the machine's clock counts 1/1024 s.
const FRAME_MS = 32;
const ticks = ms => Math.min(100, Math.round(ms * 1024 / 1000));

// A synth with Shift controls requires their eight default words on every audio update.
export const voiceWords = (parameters, preview) => [...parameters, ...(preview.shift ?? [])];

// Each kit key owns a model and eight controls. Keep edits when another key is selected.
export function kitPads(api, kit) {
  const keys = new Map();
  let pad, names;
  return {
    select(key) {
      if (!keys.has(key)) keys.set(key, kitKey(api, kit, key));
      pad = keys.get(key);
      names = kitModel(api, kit, pad.model);
      return pad;
    },
    turn(slot, fraction) {
      pad.controls[slot] = Math.round(fraction * 127);
      return kitWord(pad.controls[slot]);
    },
    get selected() { return pad; },
    get labels() { return names.labels; },
    header:shown => kitHeader(names, pad.controls, shown),
  };
}

// Each frame updates the machine drawing and the control readout.
function liveScreen(machine, module, document) {
  const display = new PreviewDisplay(module);
  const renderer = new SvgDisplay(machine.artwork, machine.preview.graphics);
  const canvas = document.createElementNS(NS, 'svg'), header = document.createElementNS(NS, 'g');
  canvas.setAttribute('viewBox', '0 0 480 220');
  canvas.append(header, renderer.root);
  const controls = machine.controls ?? [];
  const {kit, shift} = machine.preview;
  const pads = kit && kitPads(display.api, kit);
  let headerText, warned = false;
  function draw(parameters, shown, elapsed, activity, reducedMotion = false, taken = null) {
    // A frame the machine draws wrong (the SDK rejects it) is skipped: the screen
    // holds its last frame and carries on, and the console says so once.
    const line = shown.some(slot => slot >= 4) ? 1 : 0;
    const pad = pads?.selected;
    const args = pad ? [pad.model, 0, kitChoices(kit, pad.model, pad.choke), null, kitMix(kit), line,
      null, null, null, kitSelectedKey(kit, pad.key)] : [0, 0, [0,0,0,0], null, {pan:0, level:0}, 0,
      shift ? {held:0, line, values:shift} : null, null, null, 0];
    try { renderer.apply(display.tick(shownControls(parameters, shown), elapsed, activity.note_on_serial, 0,
      reducedMotion, activity, ...args, taken?.snapshot ?? null, taken?.levels ?? null)); }
    catch (error) {
      if (!warned) console.warn(machine.name + ' drew a frame that was skipped.', error);
      warned = true;
    }
    const [titles, defaults] = pads ? pads.header(shown)
      : [shown.map(slot => (controls[slot] ?? '').toLowerCase()), shown.map(slot => String(Math.round(parameters[slot] / FULL * 100)))];
    const values = defaults.map((value, i) => renderer.header[i] || value);
    // The header is rebuilt only when a title or value changed, not on every frame.
    const text = machine.fullCanvas === 1 ? '' : headerSvg(titles, values);
    if (text !== headerText) header.innerHTML = headerText = text;
    return {titles, values};
  }
  return {canvas, draw, display, pads};
}

// The landing page's demo: a looped, silent performance that shows off a
// machine's animations. A melody, then chords, then an arpeggio while each of
// the first four controls sweeps up, down and back in turn, then a rest for the
// notes to fade. Times are in seconds; each phase starts where the last ends.
const MELODY = {notes:[60,63,67,70,72,70,67,63], step:.5, held:.4};
const CHORDS = {notes:[[60,63,67],[56,60,63],[58,62,65],[55,59,62]], step:1, held:.85};
const ARPEGGIO = {notes:[48,55,60,63], step:.375, held:.3};
const SWEEPS = 4, REST = 2;
export const DEMO_SWEEP = 1.5;
const CHORDS_AT = MELODY.notes.length * MELODY.step;
export const DEMO_SWEEPS_AT = CHORDS_AT + CHORDS.notes.length * CHORDS.step;
const REST_AT = DEMO_SWEEPS_AT + SWEEPS * DEMO_SWEEP;
export const DEMO_LENGTH = REST_AT + REST;
// The notes of the step `u` seconds into a phase, while that step is held: the
// gap before the next step retriggers the machine's note animation.
const stepNotes = ({notes, step, held}, u) => u % step < held ? [notes[Math.floor(u / step) % notes.length]].flat() : [];
const ease = u => u * u * (3 - 2 * u);
const between = (from, to, u) => from + (to - from) * ease(Math.min(1, Math.max(0, u)));
// A control's sweep from its default value: up near the top, down near the
// bottom, then back, over one turn (u from 0 to 1).
const sweep = (start, u) => u < 1 / 3 ? between(start, .95, 3 * u) : u < 2 / 3 ? between(.95, .05, 3 * u - 1) : between(.05, start, 3 * u - 2);
// The notes held and the control values at `time`, from the machine's default
// values; `controls` is how many controls it has, of which up to four sweep.
export function demoState(time, defaults = [], controls = SWEEPS) {
  const t = (time % DEMO_LENGTH + DEMO_LENGTH) % DEMO_LENGTH;
  const parameters = Object.assign(Array(8).fill(0), defaults);
  if (t < CHORDS_AT) return {notes:stepNotes(MELODY, t), parameters};
  if (t < DEMO_SWEEPS_AT) return {notes:stepNotes(CHORDS, t - CHORDS_AT), parameters};
  if (t >= REST_AT) return {notes:[], parameters};
  const u = t - DEMO_SWEEPS_AT, knob = Math.floor(u / DEMO_SWEEP);
  if (knob < Math.min(SWEEPS, controls)) parameters[knob] = Math.round(sweep(parameters[knob] / FULL, u / DEMO_SWEEP - knob) * FULL);
  return {notes:stepNotes(ARPEGGIO, u), parameters};
}

// Plays demoState on a machine's screen in `host`, in place of its snapshot:
// silent, with nothing to press, so the page's visitor only watches. Its clock
// runs only while it is watched (the screen in view, the page shown and no
// dialog open), so it resumes where it paused, and not at all for a visitor who
// asks for reduced motion. `ready` tells whether it started; stop() ends it.
export function startMachineDemo(machine, host, {document = globalThis.document} = {}) {
  const win = document.defaultView;
  let handle, stopped = false, observer;
  const stop = () => { stopped = true; win.cancelAnimationFrame(handle); observer?.disconnect(); };
  const ready = (async () => {
    if (!isPlayable(machine) || machine.preview.kit || win.matchMedia('(prefers-reduced-motion: reduce)').matches) return false;
    const module = await compiled(machine.preview);
    if (stopped) return false;
    const {canvas, draw} = liveScreen(machine, module, document);
    canvas.setAttribute('aria-hidden', 'true');
    const shown = [0,1,2,3], activity = new NoteActivity();
    let clock = 0, previous;
    const play = elapsed => {
      clock += elapsed;
      const {notes, parameters} = demoState(clock / 1000, machine.preview.defaults, machine.controls?.length);
      for (const note of [...activity.held]) if (!notes.includes(note)) activity.noteOff(note);
      for (const note of notes) activity.held.has(note) || activity.noteOn(note);
      draw(parameters, shown, ticks(elapsed), activity);
    };
    play(0);
    host.replaceChildren(canvas);
    const animate = time => {
      const elapsed = time - (previous ?? time);
      if (previous === undefined || elapsed >= FRAME_MS) {
        // A long gap (a hidden tab) counts as one step, not as time watched.
        if (previous !== undefined && !document.hidden && !document.querySelector('dialog[open]')) play(Math.min(elapsed, 100));
        previous = time;
      }
      handle = win.requestAnimationFrame(animate);
    };
    // Out of view, no frames are requested at all.
    const run = on => {
      win.cancelAnimationFrame(handle); previous = undefined;
      if (on && !stopped) handle = win.requestAnimationFrame(animate);
    };
    if (win.IntersectionObserver) {
      observer = new win.IntersectionObserver(entries => run(entries.at(-1).isIntersecting));
      observer.observe(host);
    } else run(true);
    return true;
  })().catch(() => false);
  return {stop, ready};
}

// The player's markup: the machine's name and
// author, a status line, the machine's screen, then the playable parts of the
// OP–XY as drawn strips (device.mjs): the encoders, the whole keyboard, and its
// first octave, which a narrow player shows instead of the keyboard
// (landing.css). The toolbar is built once with the rest, so the volume, octave
// readout and polyphony choice carry over from one machine to the next. The
// parts are found by their data-part.
const playerMarkup = () => `<div class="player-caption"><h2 data-part="name"></h2><span class="player-author" data-part="author" hidden></span><span class="player-readout" data-part="readout" aria-hidden="true"></span></div>
<p class="player-status" data-part="status" role="status"></p>
<div class="player-device" data-part="device"><div class="machine-screen player-screen" data-part="screen"></div>${deviceStripsSvg()}</div>
<div class="player-note" data-part="note" hidden><p data-part="description"></p><a href="./install.html">Go to OS builder</a></div>
<p class="player-hint" data-part="hint" hidden><span class="hint-pointer">Click the keys or type A to K. Drag a knob to turn it; click it for its other control.</span><span class="hint-touch">Tap the keys. Drag a knob to turn it; tap it for its other control.</span></p>
<div class="player-toolbar" data-part="toolbar" hidden>
  <label>Volume <input data-part="volume" type="range" min="0" max="100" value="50"></label>
  <div class="octave-shift" role="group" aria-label="Octave">
    <button data-part="octave-down" type="button" title="Octave down (Z)" aria-keyshortcuts="Z">Oct −</button>
    <output data-part="octave" aria-live="polite"><span class="range-full" data-part="range-full"></span><span class="range-narrow" data-part="range-narrow"></span></output>
    <button data-part="octave-up" type="button" title="Octave up (X)" aria-keyshortcuts="X">Oct +</button>
  </div>
  <div class="sound-actions">
    <button class="polyphony" data-part="polyphony" type="button" aria-pressed="true" title="Play several notes at once">Polyphony</button>
    <button data-part="stop" type="button">Stop sound</button>
  </div>
</div>`;

// The machine player in `root`, which the machine preview dialog holds.
// `headingId` lets the dialog be named by the machine's heading; `onClose` adds
// a close button that calls it, in the player's top right corner (landing.css).
// It comes first in the player, so the dialog focuses it when it opens. show(machine) draws the
// machine's screen, then makes it playable where the browser can play it: the
// drawn encoders turn its controls, as on the device, and the drawn keys play
// notes. Audition is passed in because its worklet sources load through Vite,
// which the Node tests of this module do not have.
export function createMachinePlayer({root, headingId, onClose, Audition, snapshots, fetchPreview, document = globalThis.document}) {
  const win = document.defaultView;
  root.classList.add('machine-player');
  root.innerHTML = playerMarkup();
  const part = name => root.querySelector(`[data-part="${name}"]`);
  const screen = part('screen'), status = part('status'), toolbar = part('toolbar'), device = part('device'), hint = part('hint'), note = part('note'), readout = part('readout');
  for (const strip of device.querySelectorAll('svg')) { strip.setAttribute('role', 'group'); strip.setAttribute('aria-label', 'Machine controls'); }
  const encoders = [0,1,2,3].map(i => device.querySelector(`[data-device="encoder"][data-index="${i}"]`));
  const marks = encoders.map(encoder => encoder.querySelector('line'));
  // A key of the first octave is drawn twice, in the whole keyboard and in the
  // narrow player's octave; only one shows, and both play the same way.
  const keys = [...device.querySelectorAll('[data-device="key"]')].map(element => ({element, semitone:Number(element.dataset.semitone)}));
  if (headingId) part('name').id = headingId;
  if (onClose) {
    const close = node(document, 'button', '×', 'preview-close');
    close.type = 'button'; close.setAttribute('aria-label', 'Close preview');
    close.addEventListener('click', onClose);
    root.prepend(close);
  }
  const volume = part('volume'), stop = part('stop'), polyphony = part('polyphony');
  const octaveDown = part('octave-down'), octaveUp = part('octave-up');
  // The keys' range: the whole keyboard's, and the narrow player's one octave; the stylesheet shows the one in use.
  const rangeFull = part('range-full'), rangeNarrow = part('range-narrow');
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
    toolbar.hidden = true; hint.hidden = true; note.hidden = true;
    readout.replaceChildren();
    root.classList.remove('screen-only');
    status.textContent = '';
  };
  // Stops the sound and frees the player and its screen.
  const reset = () => { unload(); screens.clear(); };
  function show(machine) {
    reset();
    part('name').textContent = machine.name;
    // The author links to the machine's repository, as on its card (cards.mjs).
    const author = sourceLink(machine, 'player-author', document, {plain:true}) ?? node(document, 'span', '', 'player-author');
    author.dataset.part = 'author'; author.hidden = !author.textContent;
    part('author').replaceWith(author);
    screen.replaceChildren(node(document, 'p', 'Loading screen…', 'screen-placeholder'));
    // A reset or another machine meanwhile leaves this render null.
    screens.render(machine, screen).then(full => full && load(full));
  }
  async function load(machine) {
    unload();
    // A machine the browser can't play shows its screen alone, without encoders
    // and keys that would do nothing, and says where to hear it.
    if (!isPlayable(machine)) {
      root.classList.add('screen-only');
      part('description').textContent = machine.description ?? '';
      part('description').hidden = !machine.description;
      status.textContent = machine.name + ' can’t be played in the browser. Choose it in the OS builder to hear it on your OP–XY.';
      note.hidden = false;
      return;
    }
    const ticket = revision;
    try {
      const module = await compiled(machine.preview);
      if (ticket !== revision) return;
      const {canvas, draw, display, pads} = liveScreen(machine, module, document);
      canvas.setAttribute('role','img'); canvas.setAttribute('aria-label',machine.name + ' live machine screen');
      const parameters = pads ? pads.select(DEVICE_LOWEST).controls.map(kitWord)
        : Object.assign(Array(8).fill(0), machine.preview.defaults);
      const words = () => voiceWords(parameters, machine.preview);
      const autoSlot = pads ? undefined : display.api.opxy_auto_portamento_slot?.();
      const legato = Number.isInteger(autoSlot) && autoSlot >= 1 &&
        autoSlot <= parameters.length + (machine.preview.shift?.length ?? 0);
      // Each encoder turns the control its position shows; a press moves it to
      // another (pressedShown), as on the device.
      const positions = machine.positions ?? machine.controls.map((_,i) => i % 4), pages = machine.pages ?? false;
      let shown = [0,1,2,3], handle, previous;
      const reduced = win.matchMedia('(prefers-reduced-motion: reduce)');
      const activity = new NoteActivity(), removers = [];
      let octave = 0, header = {titles:[], values:[]};
      // The encoder last touched, whose control the readout repeats beside the
      // machine's name: the screen's own header is small, more so on a phone.
      let active, readoutText = '';
      const paintReadout = () => {
        const text = active === undefined ? '' : header.titles[active] + '\n' + header.values[active];
        if (text === readoutText) return;
        readoutText = text;
        readout.replaceChildren(...(active === undefined ? [] :
          [node(document,'span',header.titles[active],'readout-name'),node(document,'span',header.values[active],'readout-value')]));
      };
      // Keep one worklet request in flight. A closed dialog discards late replies.
      let waiting = false, pending = 0;
      function paint(taken) {
        if (ticket !== revision) return;
        header = draw(parameters, shown, pending, activity, reduced.matches, taken);
        pending = 0;
        paintReadout();
      }
      function frame(elapsed = 0) {
        pending = Math.min(8192, pending + elapsed);
        if (waiting || ticket !== revision) return;
        if (!display.audioWords && !display.outputLevels) return paint(null);
        waiting = true;
        audio.takeAudio(display.audioResetRequested(), display.audioResetTarget() || 1).then(paint)
          .catch(error => { if (ticket === revision) status.textContent = error.message; })
          .finally(() => { waiting = false; });
      }
      const touch = position => { if (active !== position) { active = position; paintReadout(); } };
      const paintKeys = () => {
        for (const {element,semitone} of keys) element.dataset.down = String(input.isDown(deviceNote(semitone,octave)));
      };
      const audio = new Audition(module,words(),(_playing,error) => {
        if (ticket !== revision) return;
        status.textContent = error ? 'Audio unavailable: ' + error : '';
      }, {legato});
      polyphony.hidden = Boolean(pads || legato);
      const input = createNoteInput(audio,activity,() => { paintKeys(); frame(); },
        {polyphonic:!polyphony.hidden && polyphony.getAttribute('aria-pressed') === 'true', legato, selectPad:pads && (key => {
          const pad = pads.select(key);
          parameters.splice(0, 8, ...pad.controls.map(kitWord));
          audio.setModel(pad.model);
          audio.setParameters(words());
          shown.forEach((_, position) => paintEncoder(position));
        })});
      if (pads) audio.setModel(pads.selected.model);
      const listen = (target,type,handler) => {
        target.addEventListener(type,handler);
        removers.push(() => target.removeEventListener(type,handler));
      };
      // Makes a drawn part playable; unloading returns it to a plain drawing.
      const arm = (element,attributes) => {
        for (const [name,value] of Object.entries(attributes)) element.setAttribute(name,value);
        removers.push(() => Object.keys(attributes).forEach(name => element.removeAttribute(name)));
      };
      const add = (parent,child) => { parent.append(child); removers.push(() => child.remove()); return child; };
      // Register cleanup before arming any controls, including failure paths.
      dispose = () => {
        win.cancelAnimationFrame(handle);
        removers.splice(0).forEach(remove => remove());
        audio.destroy(); activity.panic();
      };
      const ranges = [];
      const paintEncoder = position => {
        const range = ranges[position];
        if (!range) return;
        const slot = shown[position], value = parameters[slot] / FULL, percent = Math.round(value * 100);
        const {x,y} = DEVICE_ENCODERS[position], encoder = encoders[position];
        range.value = String(value);
        encoder.setAttribute('aria-label',((pads?.labels ?? machine.controls)[slot] ?? '') + ' (encoder ' + (position + 1) + ')');
        encoder.setAttribute('aria-valuenow',String(percent)); encoder.setAttribute('aria-valuetext',percent + '%');
        marks[position].setAttribute('transform',`rotate(${-135 + 270 * value} ${x} ${y})`);
      };
      const press = position => {
        shown = pressedShown(shown,positions,position,pages);
        shown.forEach((_,p) => paintEncoder(p)); frame();
      };
      encoders.forEach((encoder,position) => {
        if (!positions.includes(position)) return;
        // Another control to press to: the other page, or an alternate on this position.
        const alternates = pages || positions.filter(p => p === position).length > 1;
        const range = add(device,node(document,'input',undefined,'knob-range'));
        range.type = 'range'; range.min = '0'; range.max = '1'; range.step = '.001';
        range.tabIndex = -1; range.setAttribute('aria-hidden','true');
        ranges[position] = range;
        listen(range,'input',() => {
          active = position;
          parameters[shown[position]] = pads ? pads.turn(shown[position], Number(range.value)) : Math.round(Number(range.value) * FULL);
          paintEncoder(position); audio.setParameters(words()); frame();
        });
        arm(encoder,{'data-live':'',role:'slider',tabindex:'0','aria-valuemin':'0','aria-valuemax':'100','aria-orientation':'vertical'});
        // paintEncoder's label, value and mark go with it.
        removers.push(() => {
          for (const name of ['aria-label','aria-valuenow','aria-valuetext']) encoder.removeAttribute(name);
          marks[position].removeAttribute('transform');
        });
        const tip = add(encoder,document.createElementNS(NS,'title'));
        tip.textContent = 'Drag up or down to adjust. Hold Shift for fine control.' + (alternates ? ' Click, or press Enter, for its other control.' : '');
        removers.push(bindKnob(encoder,range));
        // A click that barely moves is a press, not a turn.
        let start;
        for (const type of ['pointerenter','focus']) listen(encoder,type,() => touch(position));
        listen(encoder,'pointerdown',event => { start = event.clientY; touch(position); });
        listen(encoder,'pointerup',event => {
          if (alternates && event.button === 0 && start !== undefined && Math.abs(event.clientY - start) < 3) press(position);
          start = undefined;
        });
        listen(encoder,'keydown',event => {
          if (!alternates || (event.key !== 'Enter' && event.key !== ' ')) return;
          event.preventDefault(); press(position);
        });
        paintEncoder(position);
      });
      const labelKeys = () => {
        for (const {element,semitone} of keys) {
          const shortcut = shortcutOf(semitone);
          element.setAttribute('aria-label',noteName(deviceNote(semitone,octave)) + (shortcut ? ' (' + shortcut.toUpperCase() + ')' : ''));
        }
        rangeFull.textContent = noteName(deviceNote(0,octave)) + '–' + noteName(deviceNote(23,octave));
        rangeNarrow.textContent = noteName(deviceNote(0,octave)) + '–' + noteName(deviceNote(STRIP_KEYS - 1,octave));
        octaveDown.disabled = Boolean(pads) || octave === OCTAVE_RANGE[0];
        octaveUp.disabled = Boolean(pads) || octave === OCTAVE_RANGE[1];
      };
      // Held notes keep sounding until released; new presses use the new octave.
      const shift = step => {
        if (pads) return;
        const focused = document.activeElement;
        octave = shiftOctave(octave,step); labelKeys(); frame();
        // A button that turns itself off at the end of the range hands focus to the other one.
        if (focused?.disabled) (focused === octaveUp ? octaveDown : octaveUp).focus();
        paintKeys();
      };
      for (const {element:key,semitone} of keys) {
        arm(key,{'data-live':'',role:'button',tabindex:'0','data-down':'false'});
        removers.push(() => key.removeAttribute('aria-label'));
        const pitch = () => deviceNote(semitone,octave);
        listen(key,'pointerdown',event => {
          if (event.button !== 0) return;
          event.preventDefault();
          if (document.activeElement?.dataset?.device === 'key') document.activeElement.blur();
          key.setPointerCapture(event.pointerId);
          input.press('pointer-' + event.pointerId,pitch());
        });
        for (const type of ['pointerup','pointercancel','lostpointercapture']) listen(key,type,event => input.release('pointer-' + event.pointerId));
        listen(key,'keydown',event => {
          if (event.key === ' ' || event.key === 'Enter') { event.preventDefault(); if (!event.repeat) input.press('button-' + semitone,pitch()); }
        });
        listen(key,'keyup',event => { if (event.key === ' ' || event.key === 'Enter') input.release('button-' + semitone); });
        listen(key,'blur',() => input.release('button-' + semitone));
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
        if (event.repeat) return;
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
      audio.setParameters(words());
      screen.replaceChildren(canvas); toolbar.hidden = false; hint.hidden = false;
      frame();
      const animate = time => {
        if (ticket !== revision) return;
        const elapsed = previous === undefined ? 0 : time - previous;
        if (!document.hidden && elapsed >= FRAME_MS) { frame(ticks(elapsed)); previous = time; }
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
