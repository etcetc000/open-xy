async function readPreviewManifest() {
  try {
    const response = await fetch('/preview/manifest.json');
    if (!response.ok) throw new Error('Build the C++ preview, then start the server with --preview. See the README.');
    return await response.json();
  } catch (error) {
    document.getElementById('status').textContent = error.message;
    document.getElementById('audio').disabled = true;
    throw error;
  }
}
const previewManifest = await readPreviewManifest();
const customPreview = previewManifest.kind === 'cpp-browser-custom-preview';
if (customPreview) {
  document.getElementById('preview-mode').textContent = 'Local authoring preview. This audition does not qualify a firmware build.';
}
import { createControls, editedShown, pressedShown, shownControls, VIEWS } from '../sdk/browser/controls.mjs';
const controls = createControls(previewManifest.definition);
const { definition, parameters, positions, defaults, presets, displayValue, makePatch, readPatch, validateParameters, q31 } = controls;
import { renderScreen as renderBase } from './screen.mjs';
import { bindKnob, knobControl, releaseSlidersAfterPointer, takesTyping } from './knobs.mjs';
import { createAudioActivation } from './audio-activation.mjs';
import { createOutputMute } from './audio-output.mjs';
import { PreviewDisplay, SvgDisplay, NoteActivity } from '../sdk/browser/display.mjs';
import { selectArtwork } from '../sdk/browser/graphics.mjs';
import { createGraphicsSelector } from './graphics.mjs';
import { loadArtwork, loadEngine } from './artifacts.mjs';
import { EncoderActivity } from '../sdk/browser/encoder_activity.mjs';
import { loadSend, readEffectMember } from './send.mjs';
const noteActivity = new NoteActivity();
// An extended display's encoder activity and whole-screen canvas.
const encoderActivity = new EncoderActivity();
const fullCanvas = previewManifest.definition.resources?.display?.fullCanvas === 1;
const renderScreen = (...args) => renderBase(...args, controls, shown, scene?.header, shiftHeld, fullCanvas);
const $ = id => document.getElementById(id);
// A synth's Shift row (SDK 1.13): its present entries, each under page i >> 2, position i & 3.
const shiftControls = controls.shift.map((p, i) => ({ p, i })).filter(({ p }) => !p.absent);
const controlId = id => {
  if (!customPreview) return id;
  const main = parameters.findIndex(p => p.id === id);
  return `custom-control-${main >= 0 ? main : 8 + controls.shift.findIndex(p => p.id === id)}`;
};
// Whether the preview shows the Shift row, as holding Shift does on the device: from an
// edit of one of its entries until a control of the page is edited, or while the
// Shift button is on.
let shiftHeld = false;
// Page copy comes from the machine: its definition and machine.json description.
document.querySelector('.instrument-top h1').textContent = definition.name;
document.title = definition.name + ' · Open-XY Machine Workbench';
document.querySelector('.instrument').setAttribute('aria-label', definition.name + ' instrument');
if (previewManifest.description) $('machine-description').textContent = previewManifest.description;
if (!Object.keys(presets).length) document.querySelector('#presets').closest('.side-section').hidden = true;
if (customPreview) {
  $('machine-description').textContent = 'Edit your C++ sound and display, then rebuild to hear and see the change.';
}
// The parameter each control position shows: the one last edited there.
let values = defaults(), view = VIEWS[0], octave = 3, shown = [0, 1, 2, 3];
let artworkChoice = null, graphicsMode = 'colorful';
let visualNotes = 0, display = null, scene = null, displayBackend = null;
const reducedMotion = matchMedia('(prefers-reduced-motion: reduce)');
let context, processor, gain, muteGain, analyser, samples, starting;
let audioBackend = null;
const outputMute = createOutputMute();
const parameterWords = () => q31(values);
const held = new Map(), timers = new Set();
const keys = ['a', 'w', 's', 'e', 'd', 'f', 't', 'g', 'y', 'h', 'u', 'j', 'k'];
const black = new Set([1, 3, 6, 8, 10]);
const status = text => { $('status').textContent = text; };
const send = message => processor?.port.postMessage(message);
// The send effect the server serves with --effect, played from the synth; null without one.
const effect = await loadSend(status).catch(error => { status(`Send unavailable: ${error.message}`); return null; });
effect?.mount($('send-section'), { presets: $('send-presets') });
const activation = createAudioActivation({
  isReady: () => context?.state === 'running' && Boolean(audioBackend) && !starting,
  enableAudio,
});
const phraseRequest = Symbol('phrase');
function renderMuteButton() {
  const label = outputMute.muted ? 'Unmute' : 'Mute';
  $('audio').textContent = label;
  $('audio').setAttribute('aria-label', label + ' audio');
  $('audio').dataset.muted = String(outputMute.muted);
}
function playbackStatus() {
  if (outputMute.muted) return 'Audio muted';
  return context?.state === 'running' && audioBackend
    ? `Audio on · ${context.sampleRate.toLocaleString()} Hz · 8 preview voices`
    : 'Play a key or phrase to start audio';
}

const pressActions = [];
function addControl(param, position, label, edited, slot = null) {
  const id = controlId(param.id);
  const item = knobControl(id, label);
  item.dataset.controlPosition = position + 1;
  if (slot !== null && previewManifest.definition.press === 'action') {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = `Press ${param.label}`;
    button.disabled = true;
    button.addEventListener('click', event => {
      if (!display || shiftHeld || event.shiftKey) return;
      try {
        const next = display.pressControl(position, parameterWords(), shiftHeld);
        parameters.forEach((p, i) => { values[p.id] = next[i] / 0x7fffffff; });
        update();
      } catch (error) { status(error.message); }
    });
    item.append(button);
    pressActions.push(button);
  }
  $('controls').append(item);
  // A physical gesture on the control: the display's encoder activity and last control touched.
  const gesture = event => {
    if (slot !== null) display?.controlInteraction(0, position, slot, parameterWords()[slot], event);
    return encoderActivity.record(position, event);
  };
  for (const type of ['pointerdown', 'keydown']) $(id).addEventListener(type, event => { if (gesture(event)) draw(); });
  $(id).addEventListener('input', event => {
    values[param.id] = Number(event.target.value);
    edited();
    gesture(event);
    update();
  });
  bindKnob($(`knob-${id}`), $(id), event => { if (gesture(event)) draw(); });
}
for (const [i, param] of parameters.entries()) {
  addControl(param, positions[i], param.label, () => {
    shiftHeld = false;
    shown = editedShown(shown, positions, i, previewManifest.definition.press === 'page');
  }, i);
}
// The Shift row's entries: an edit shows the row on its page, as Shift and that page's encoder do.
for (const { p, i } of shiftControls) {
  addControl(p, i & 3, 'Shift + ' + p.label, () => {
    shiftHeld = true;
    const next = [0, 1, 2, 3];
    if (i >= 4) positions.forEach((position, slot) => { if (position !== null && slot >= 4) next[position] = slot; });
    shown = next;
  });
}
// Shift and an encoder press, for a synth with a Shift row: Shift holds the row in the
// header, and a press switches pages with Shift held or not, as on the device, so
// the row shown follows the page.
if (shiftControls.length) {
  const encoders = document.createElement('div');
  encoders.className = 'segmented';
  encoders.setAttribute('aria-label', 'Encoders');
  encoders.innerHTML = '<button id="shift-hold" aria-pressed="false">Shift</button><button id="encoder-press">Press</button>';
  document.querySelector('.screen-toolbar').insertBefore(encoders, document.querySelector('.zoom-label'));
  $('shift-hold').addEventListener('click', () => { shiftHeld = !shiftHeld; update(); });
  if (pressActions.length) $('encoder-press').hidden = true;
  $('encoder-press').addEventListener('click', () => {
    shown = pressedShown(shown, positions, 0, previewManifest.definition.press === 'page');
    update();
    status(`Page ${shown.some(s => s >= 4) ? 2 : 1}${shiftHeld ? ' · Shift row' : ''}`);
  });
}
// A drum kit's model, chosen on the device with Shift.
let model = 0;
const models = previewManifest.definition?.resources?.modelCount ?? 0;
if (models) {
  const item = document.createElement('div');
  item.className = 'control';
  item.innerHTML = `<label for="drum-model">Shift / Model</label><output id="value-drum-model">1</output><input id="drum-model" type="range" min="0" max="${models - 1}" step="1" value="0" aria-label="Model">`;
  $('controls').append(item);
  $('drum-model').addEventListener('input', event => { model = Number(event.target.value); update(); });
}
for (const [name, preset] of Object.entries(presets)) {
  const button = document.createElement('button');
  button.textContent = name;
  button.addEventListener('click', () => { values = { ...preset }; update(); status(`${name} loaded`); });
  $('presets').append(button);
}
// An audio display's snapshot and a levels display's levels come from the audio worklet
// between quanta; frames wait for them, so their elapsed time accumulates meanwhile.
let snapshotSerial = 0, pendingSnapshot = null, pendingDraw = false, pendingElapsed = 0;
function takeAudio() {
  if (!processor || !audioBackend || context?.state !== 'running') return Promise.resolve(null);
  const id = ++snapshotSerial;
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => { pendingSnapshot = null; reject(new Error('Audio snapshot timed out')); }, 1000);
    pendingSnapshot = { id, resolve, timer };
    send({ type: 'audioSnapshot', id, track: 0, reset: display?.audioResetRequested() ?? false,
           resetTarget: display?.audioResetTarget() || 1 });
  });
}
// The screen in front, one at a time as on the device: the synth's page, or with a send
// the effect's page on its track. Only the page in front is drawn and takes snapshots.
let page = 'synth';
function draw(elapsed = 0) {
  pendingElapsed = Math.min(8192, pendingElapsed + elapsed);
  if (pendingDraw) return;
  const front = page;
  const apply = taken => {
    // A frame requested for the page that was in front draws nothing once the other is.
    if (page !== front) return;
    const dt = pendingElapsed;
    pendingElapsed = 0;
    if (front === 'send') {
      effect.tickPage(dt, reducedMotion.matches, taken?.snapshot ?? null);
      $('screen').innerHTML = effect.screen(view, samples);
      return;
    }
    if (display) {
      const words = parameterWords();
      const input = shownControls(words.slice(0, 8), shown);
      // A synth's Shift row: held while the preview shows it, on the page the encoders are on.
      const row = shiftControls.length ? { held: shiftHeld ? 1 : 0, line: shown.some(s => s >= 4) ? 1 : 0, values: words.slice(8) } : null;
      try {
        scene.apply(display.tick(input, dt, visualNotes, 0, reducedMotion.matches, noteActivity, model, 0, [0, 0, 0, 0],
                                 null, { pan: 0, level: 0 }, 0, row, encoderActivity.snapshot(), null, 0,
                                 taken?.snapshot ?? null, taken?.levels ?? null));
        // A gesture's immediate redraw has no elapsed time; the next timed frame still sees it.
        if (dt > 0) encoderActivity.clear();
      }
      catch (error) { display = scene = displayBackend = null; status(`Display stopped: ${error.message}`); }
    }
    $('screen').innerHTML = renderScreen(values, view, samples, scene?.svg() || '');
  };
  if (front === 'send' ? effect.wantsAudio : display?.audioWords || display?.outputLevels) {
    pendingDraw = true;
    (front === 'send' ? effect.takeAudio() : takeAudio()).then(apply).catch(error => status(error.message))
      .finally(() => { pendingDraw = false; if (page !== front) draw(); });
  } else apply(null);
}
// The effect's own redraws matter only while its page is in front.
if (effect) effect.redraw = () => { if (page === 'send') draw(); };
async function loadPreview() {
  const manifest = previewManifest;
  const [{ module, digest }, choice] = await Promise.all([loadEngine('/preview/', manifest.wasm_sha256), loadArtwork('/preview/', manifest.graphics)]);
  const readyDisplay = new PreviewDisplay(module);
  const readyScene = new SvgDisplay(selectArtwork(choice, graphicsMode), manifest.graphics);
  artworkChoice = choice;
  if (page === 'synth') $('graphics').disabled = false;
  display = readyDisplay;
  for (const button of pressActions) button.disabled = shiftHeld;
  scene = readyScene;
  displayBackend = { backend: 'cpp-wasm', stateBytes: display.stateBytes, frameBytes: readyDisplay.frame.byteLength, wasmSha256: digest };
  draw();
  return { manifest, digest, module };
}
const graphicsStatus = (next, choice) =>
  next === 'colorful' ? 'Original artwork' : choice.grayscaleArtwork ? 'Grayscale · developer artwork' : 'Grayscale · automatic conversion';
// Graphics acts on the page in front.
const graphicsSelect = createGraphicsSelector(next => {
  if (page === 'send') {
    if (!effect.display) return;
    try { effect.setGraphics(next); draw(); status(graphicsStatus(next, effect.artwork)); }
    catch (error) { graphicsSelect.value = effect.graphicsMode; status('Graphics unchanged: ' + error.message); }
    return;
  }
  if (!artworkChoice || !display) return;
  try {
    const replacement = new SvgDisplay(selectArtwork(artworkChoice, next), previewManifest.graphics);
    scene = replacement; graphicsMode = next; draw();
    status(graphicsStatus(next, artworkChoice));
  } catch (error) { graphicsSelect.value = graphicsMode; status('Graphics unchanged: ' + error.message); }
});
// The Synth / Send selector, only with a send. Encoder activity gathered while a page was
// hidden is not current when it returns.
function showPage(next) {
  page = next;
  encoderActivity.clear();
  effect?.encoders.clear();
  for (const name of ['synth', 'send']) $(`page-${name}`).setAttribute('aria-pressed', String(name === page));
  graphicsSelect.value = page === 'send' ? effect.graphicsMode : graphicsMode;
  graphicsSelect.disabled = page === 'send' ? !effect.display : !artworkChoice;
  draw();
}
if (effect) {
  $('screen-pages').hidden = false;
  for (const name of ['synth', 'send']) $(`page-${name}`).addEventListener('click', () => showPage(name));
  effect.paged.then(() => { if (page === 'send') showPage('send'); });
}

let preview;
function update() {
  for (const button of pressActions) button.disabled = !display || shiftHeld;
  for (const p of [...parameters, ...shiftControls.map(({ p }) => p)]) {
    const id = controlId(p.id);
    $(id).value = values[p.id];
    $(id).setAttribute('aria-valuetext', displayValue(p.id, values));
    $(`knob-${id}`).setAttribute('aria-valuenow', values[p.id]);
    $(`knob-${id}`).setAttribute('aria-valuetext', displayValue(p.id, values));
    $(`value-${id}`).textContent = displayValue(p.id, values);
    $(`dial-${id}`).setAttribute('transform', `rotate(${-135 + 270 * values[p.id]} 30 30)`);
  }
  for (const button of $('presets').children) {
    button.setAttribute('aria-pressed', String(parameters.every(p => presets[button.textContent][p.id] === values[p.id])));
  }
  for (const mode of VIEWS) $(mode).setAttribute('aria-pressed', String(mode === view));
  if (shiftControls.length) $('shift-hold').setAttribute('aria-pressed', String(shiftHeld));
  send({ type: 'parameters', value: parameterWords() });
  if (models) { $('value-drum-model').textContent = String(model + 1); send({ type: 'model', value: model }); }
  draw();
}
async function enableAudio() {
  if (starting) return starting;
  starting = (async () => {
    status('Starting audio…');
    try {
      if (!context) {
        // Create/resume on the input gesture, before awaiting compilation or the worklet.
        context = new AudioContext({ latencyHint: 'interactive', sampleRate: previewManifest.sample_rate });
        if (context.sampleRate !== previewManifest.sample_rate) throw new Error('Browser cannot provide the kernel sample rate.');
        const [{ manifest, digest, module }] = await Promise.all([preview, context.resume()]);
        await context.audioWorklet.addModule('/harness/processor.mjs');
        processor = new AudioWorkletNode(context, 'opxy-engine', { numberOfInputs: 0, numberOfOutputs: 1,
          outputChannelCount: [new WebAssembly.Instance(module).exports.opxy_output_channels?.() ?? 1],
          processorOptions: { module, parameters: parameterWords() } });
        const ready = new Promise((resolve, reject) => {
          const timeout = setTimeout(() => reject(new Error('Audio processor did not start.')), 5000);
          processor.onprocessorerror = () => {
            clearTimeout(timeout); reject(new Error('Audio processor failed.'));
            audioBackend = null; panic(); status('Audio processor stopped. Reload to retry.');
            // A screen's pending snapshot reads nothing now, rather than waiting out its timeout.
            if (pendingSnapshot) { clearTimeout(pendingSnapshot.timer); pendingSnapshot.resolve(null); pendingSnapshot = null; }
          };
          processor.port.onmessage = ({ data }) => {
            if (data.ready) {
              clearTimeout(timeout); audioBackend = { ...data, wasmSha256: digest }; resolve();
            }
            if (pendingSnapshot && data.audioSnapshot === pendingSnapshot.id) {
              const pending = pendingSnapshot;
              pendingSnapshot = null;
              clearTimeout(pending.timer);
              pending.resolve({ snapshot: data.snapshot, levels: data.levels });
            }
            if (data.error) status(data.error);
          };
        });
        // Settled later with the effect's start; a failure meanwhile is not unhandled.
        ready.catch(() => {});
        gain = context.createGain(); gain.gain.value = Number($('monitor').value);
        muteGain = context.createGain();
        outputMute.attach(muteGain.gain, context);
        analyser = context.createAnalyser(); analyser.fftSize = 1024;
        samples = new Float32Array(analyser.fftSize);
        // An effect that cannot start leaves the synth playing dry, with the reason shown.
        if (effect) await effect.connect(context, processor, gain);
        else processor.connect(gain);
        gain.connect(analyser).connect(muteGain).connect(context.destination);
        const activeContext = context;
        context.onstatechange = () => {
          if (context !== activeContext) return;
          if (context.state !== 'running') panic();
        };
        send({ type: 'parameters', value: parameterWords() });
        if (models) send({ type: 'model', value: model });
        await Promise.all([context.resume(), ready]);
      }
      await context.resume();
      status(effect?.failure ?? playbackStatus());
      return true;
    } catch (error) {
      if (context) await context.close().catch(() => {});
      // The effect's node went with the context.
      effect?.disconnect();
      outputMute.detach();
      context = processor = gain = muteGain = analyser = samples = null;
      audioBackend = null;
      status(`Audio unavailable: ${error.message}`);
      return false;
    }
  })();
  try { return await starting; } finally { starting = null; }
}
function paintKeys() {
  for (let i = 0; i < keys.length; i++) {
    const active = [...held.values()].includes((octave + 1) * 12 + i);
    $(`key-${i}`).classList.toggle('active', active);
    $(`key-${i}`).setAttribute('aria-pressed', String(active));
  }
}
function noteOn(source, note, velocity = 0.8) {
  if (!Number.isInteger(note) || note < 0 || note > 127 || !Number.isFinite(velocity) || velocity <= 0 || velocity > 1) return false;
  if (context?.state !== 'running' || !audioBackend) { status('Play a key or phrase to start audio.'); return false; }
  if (held.has(source)) return false;
  const existing = [...held.values()].includes(note);
  held.set(source, note);
  if (!existing) {
    send({ type: 'on', note, velocity });
    noteActivity.noteOn(note);
    visualNotes = (visualNotes + 1) >>> 0;
    draw();
  }
  paintKeys();
  return true;
}
function playKey(source, note) {
  return activation.run(source, () => noteOn(source, note));
}
function noteOff(source) {
  activation.cancel(source);
  const note = held.get(source);
  held.delete(source);
  if (note !== undefined && ![...held.values()].includes(note)) {
    send({ type: 'off', note });
    noteActivity.noteOff(note);
    draw();
  }
  paintKeys();
}
function panic() {
  activation.cancelAll();
  for (const timer of timers) clearTimeout(timer);
  timers.clear(); held.clear(); send({ type: 'panic' });
  noteActivity.panic(); draw();
  paintKeys(); $('phrase').textContent = 'Play phrase';
}
for (const [i, key] of keys.entries()) {
  const button = document.createElement('button');
  button.id = `key-${i}`; button.className = `key ${black.has(i) ? 'black' : 'white'}`;
  button.textContent = key.toUpperCase();
  button.setAttribute('aria-label', `Play semitone ${i}, keyboard ${key.toUpperCase()}`);
  button.addEventListener('pointerdown', event => {
    event.preventDefault(); button.blur(); button.setPointerCapture(event.pointerId);
    playKey(`pointer-${event.pointerId}`, (octave + 1) * 12 + i);
  });
  for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) button.addEventListener(type, event => noteOff(`pointer-${event.pointerId}`));
  button.addEventListener('keydown', event => {
    if ([' ', 'Enter'].includes(event.key)) { event.preventDefault(); if (!event.repeat) playKey(`button-${i}`, (octave + 1) * 12 + i); }
  });
  button.addEventListener('keyup', event => { if ([' ', 'Enter'].includes(event.key)) noteOff(`button-${i}`); });
  button.addEventListener('blur', () => noteOff(`button-${i}`));
  $('keyboard').append(button);
}
window.addEventListener('keydown', event => {
  if (event.key === 'Escape') { panic(); return; }
  if (event.ctrlKey || event.metaKey || event.altKey || event.repeat || takesTyping(event.target)) return;
  const i = keys.indexOf(event.key.toLowerCase());
  if (i >= 0) { event.preventDefault(); playKey(`key-${event.code}`, (octave + 1) * 12 + i); }
});
window.addEventListener('keyup', event => noteOff(`key-${event.code}`));
releaseSlidersAfterPointer(document);
window.addEventListener('blur', panic);
document.addEventListener('visibilitychange', () => { if (document.hidden) panic(); });
$('audio').addEventListener('click', () => {
  outputMute.toggle();
  renderMuteButton();
  status(playbackStatus());
});
$('panic').addEventListener('click', () => { panic(); status('All notes stopped'); });
$('monitor').addEventListener('input', () => gain?.gain.setTargetAtTime(Number($('monitor').value), context.currentTime, 0.01));
for (const mode of VIEWS) $(mode).addEventListener('click', () => { view = mode; update(); });
$('zoom').addEventListener('change', () => $('frame').classList.toggle('native', $('zoom').value === 'native'));
for (const [id, direction] of [['octave-down', -1], ['octave-up', 1]]) $(id).addEventListener('click', () => {
  panic(); octave = Math.max(1, Math.min(7, octave + direction)); $('octave-label').textContent = `C${octave}–C${octave + 1}`;
});
function later(callback, ms) {
  const timer = setTimeout(() => { timers.delete(timer); callback(); }, ms); timers.add(timer);
}
$('phrase').addEventListener('click', () => {
  if (timers.size || activation.isPending(phraseRequest)) { panic(); return; }
  $('phrase').textContent = 'Stop phrase';
  activation.run(phraseRequest, () => {
    panic(); $('phrase').textContent = 'Stop phrase';
    [0, 7, 12, 3, 10, 7, 2, 0].forEach((offset, i) => {
      later(() => noteOn(`phrase-${i}`, (octave + 1) * 12 + offset), i * 280);
      later(() => noteOff(`phrase-${i}`), i * 280 + 220);
    });
    later(() => { $('phrase').textContent = 'Play phrase'; }, 2240);
  }).then(started => {
    if (!started && !timers.size && !activation.isPending(phraseRequest)) $('phrase').textContent = 'Play phrase';
  });
});
function download(name, body, type) {
  const url = URL.createObjectURL(new Blob([body], { type }));
  const anchor = document.createElement('a'); anchor.href = url; anchor.download = name; anchor.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}
// A patch holds the synth's controls; with a send, its `effect` member holds the effect's.
const fullPatch = () => ({ ...makePatch(values, view), ...(effect && { effect: effect.patch() }) });
// Checks a whole patch, then applies it: the synth's controls, and its effect member when it
// is for the loaded effect. A member for another effect, or with none loaded, is ignored.
// Returns what was ignored, as a status, or null.
function loadFullPatch(patch) {
  const synth = readPatch(patch);
  const member = readEffectMember(patch.effect, effect);
  panic(); values = synth.parameters; view = synth.view;
  const ignored = member && 'ignored' in member;
  if (member && !ignored) effect.applyPatch(member);
  update();
  return ignored ? `Patch imported; the effect settings${member.ignored ? ` for ${member.ignored}` : ''} were ignored` : null;
}
$('export').addEventListener('click', () => download(`${definition.id}.patch.json`, JSON.stringify(fullPatch(), null, 2) + '\n', 'application/json'));
// Export screen SVG exports the page in front.
$('svg').addEventListener('click', () => page === 'send'
  ? download(`${effect.controls.definition.id}.screen.svg`, effect.screen(view, samples), 'image/svg+xml')
  : download(`${definition.id}.screen.svg`, renderScreen(values, view, samples, scene?.svg() || ''), 'image/svg+xml'));
$('import').addEventListener('click', () => $('file').click());
$('file').addEventListener('change', async () => {
  const file = $('file').files[0];
  if (!file) return;
  try {
    if (file.size > 16384) throw new Error('Patch exceeds 16 KB.');
    status(loadFullPatch(JSON.parse(await file.text())) ?? 'Patch imported');
  } catch (error) { status(`Import rejected: ${error.message}`); }
  finally { $('file').value = ''; }
});
$('reset').addEventListener('click', () => { panic(); values = defaults(); shown = [0, 1, 2, 3]; shiftHeld = false; effect?.resetControls(); update(); status('Controls reset'); });
// Stable local automation surface: uses the same validation and note lifecycle as UI.
window.machineLab = Object.freeze({
  getPatch: fullPatch,
  loadPatch: patch => { const ignored = loadFullPatch(patch); if (ignored) status(ignored); },
  setParameters: next => { values = validateParameters(next); update(); },
  noteOn: (note, velocity = 0.8) => noteOn(`api-${note}`, note, velocity),
  noteOff: note => noteOff(`api-${note}`), panic,
  getStatus: () => ({ audio: context?.state || 'off', muted: outputMute.muted, heldNotes: held.size, sampleRate: context?.sampleRate || null,
    audioBackend, displayBackend, effectBackend: effect?.backend ?? null, effectDisplayBackend: effect?.displayBackend ?? null,
    visualNotes, noteActivity: { held_notes: display?.input[17] ?? null, note_off_serial: display?.input[18] ?? null },
    rms: !outputMute.muted && samples ? Math.sqrt(samples.reduce((sum, x) => sum + x * x, 0) / samples.length) : 0 }),
});
update();
preview = loadPreview();
preview.catch(error => status(`Preview unavailable: ${error.message}`));
reducedMotion.addEventListener('change', () => draw());
let lastFrame = 0;
function animate(time) {
  if (!document.hidden && time - lastFrame > 32) {
    const elapsed = Math.min(8192, Math.max(0, Math.round((time - lastFrame) * 1.024)));
    lastFrame = time;
    if (analyser && context?.state === 'running') analyser.getFloatTimeDomainData(samples);
    else samples?.fill(0);
    if (view === 'waveform' || !reducedMotion.matches) draw(elapsed);
  }
  requestAnimationFrame(animate);
}
requestAnimationFrame(animate);
