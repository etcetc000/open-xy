// The workbench's send: the synth played through a send effect, as on the device's one
// send. Its section holds the effect's controls and the audition's send settings.
import { createControls, editedShown, pressedShown } from '../sdk/browser/controls.mjs';
import { NoteActivity, PreviewDisplay, SvgDisplay } from '../sdk/browser/display.mjs';
import { EncoderActivity } from '../sdk/browser/encoder_activity.mjs';
import { selectArtwork } from '../sdk/browser/graphics.mjs';
import { BUS_DB_RANGE, DEFAULT_BPM, DEFAULT_BUS_DB, EFFECT_BLOCK_FRAMES, TEMPO_RANGE, dryGain, effectPageInput } from '../sdk/browser/send.mjs';
import { loadArtwork, loadEngine } from './artifacts.mjs';
import { bindKnob, knobControl } from './knobs.mjs';
import { renderScreen } from './screen.mjs';

const clamp = (value, [low, high]) => Math.min(high, Math.max(low, value));
const escape = text => String(text).replace(/[&<>"']/g, c => `&#${c.charCodeAt(0)};`);

// The served effect, or null when the server has none (started without --effect, it
// answers 204 No Content).
export async function loadSend(status) {
  const response = await fetch('/effect/manifest.json');
  if (response.status === 204) return null;
  if (!response.ok) throw new Error('Effect preview manifest is unavailable.');
  return new Send(await response.json(), status);
}

// PreviewDisplay.tick's arguments for one frame of an effect's page (page: effectPageInput),
// as the device gives it on the send's track: no notes held or released and a zero amp
// envelope, no synth Shift row (its Shift is page.shift and page.choices), and output
// levels unavailable (null).
const ZERO_AMP = Object.freeze({ attack: 0, decay: 0, sustain: 0, release: 0 });
const NO_NOTES = new NoteActivity();
export function effectTickArguments(page, elapsed, reducedMotion, encoders, audio, bpmX10 = 0) {
  return [page.input, elapsed, 0, page.track, reducedMotion, NO_NOTES, 0, page.shift, page.choices,
          ZERO_AMP, { pan: 0, level: 0 }, 0, null, encoders, null, 0, audio, null, { bpmX10 }];
}

// An effect without a page of its own: its controls and their values, plainly. The device
// shows stock's FX page for it, which the preview cannot draw.
function plainPanel(controls, values) {
  const rows = [...controls.parameters.filter(p => !p.absent).map(p => [p.label, p]),
                ...controls.shift.map(p => ['Shift + ' + p.label, p])];
  // Eight controls and a full Shift row still fit above the caption.
  const step = Math.min(20, 140 / Math.max(rows.length, 1)), size = Math.min(12, step - 1.5).toFixed(1);
  const lines = rows.map(([label, p], i) => {
    const y = (60 + i * step).toFixed(1);
    return `<text x="40" y="${y}">${escape(label)}</text><text x="440" y="${y}" text-anchor="end">${escape(controls.displayValue(p.id, values))}</text>`;
  }).join('');
  return `<svg xmlns="http://www.w3.org/2000/svg" width="480" height="220" viewBox="0 0 480 220" role="img" aria-label="${escape(controls.definition.name)} controls, not the device's FX page">
    <rect width="480" height="220" fill="#000000"/>
    <g font-family="monospace" font-size="${size}" fill="#e9eeee"><text x="40" y="32" font-size="14">${escape(controls.definition.name)}</text>${lines}</g>
    <text x="240" y="206" text-anchor="middle" font-family="monospace" font-size="10" fill="#8a9090">Not the device's FX page</text>
    </svg>`;
}

// The effect's screen (state: a Send): its page under the header naming its controls, or
// its Shift row's while Shift is held, or the plain panel when it has no page. An effect's
// row has at most four entries, which the device shows on either page.
export function effectScreen(state, view, samples = null) {
  const { controls, values, shiftHeld } = state;
  if (!state.hasPage && view !== 'waveform') return plainPanel(controls, values);
  return renderScreen(values, view, samples, state.scene?.svg() || '', controls, shiftHeld ? [0, 1, 2, 3] : state.shown,
                      state.scene?.header, shiftHeld, state.fullCanvas);
}

// What an imported patch's `effect` member does (send: the loaded Send, or null): null
// without a member; {ignored: id} when it is for another effect (id: the effect it names,
// or null) or none is loaded; otherwise the whole member, checked, for applyPatch. A
// malformed member for the loaded effect throws, naming the effect member.
export function readEffectMember(member, send) {
  if (member === undefined) return null;
  const named = typeof member?.machine === 'string' ? member.machine : null;
  if (!send || named !== null && named !== send.controls.definition.id) return { ignored: named };
  try {
    if (!member || typeof member !== 'object') throw new Error('Expected an effect patch.');
    const { parameters } = send.controls.readPatch(member);
    const { send: amount, busDb, tempo } = member;
    if (!Number.isFinite(amount) || amount < 0 || amount > 1) throw new Error('Send must be between 0 and 1.');
    if (!Number.isFinite(busDb) || busDb < BUS_DB_RANGE[0] || busDb > BUS_DB_RANGE[1]) throw new Error('Bus level is out of range.');
    if (send.transport && (!Number.isFinite(tempo) || tempo < TEMPO_RANGE[0] || tempo > TEMPO_RANGE[1])) throw new Error('Tempo is out of range.');
    return { values: parameters, amount, busDb, ...(send.transport && { tempo }) };
  } catch (error) {
    throw new Error(`Effect member: ${error.message}`);
  }
}

export class Send {
  constructor(manifest, status) {
    this.manifest = manifest;
    this.status = status;
    this.controls = createControls(manifest.definition, { kind: 'effect' });
    this.transport = Boolean(manifest.definition.resources?.transport);
    this.pages = manifest.definition.press === 'page';
    this.values = this.controls.defaults();
    // The effect page's state, as the synth's: the shown parameter at each position and
    // whether the Shift row is in front.
    this.shown = [0, 1, 2, 3];
    this.shiftHeld = false;
    this.amount = 1;
    this.busDb = DEFAULT_BUS_DB;
    this.tempo = DEFAULT_BPM;
    this.dry = 1;
    this.node = this.dryDelay = this.dryNode = this.sendNode = this.backend = null;
    // The synth's node and where both paths end, once connect has been asked for them.
    this.route = null;
    // Why the effect cannot be heard, once it has failed; the synth then plays dry.
    this.failure = null;
    // The effect's page (track 14, FX I), drawn by its own display when it declares one.
    const display = manifest.definition.resources?.display;
    this.hasPage = Boolean(display);
    this.fullCanvas = display?.fullCanvas === 1;
    this.encoderActivity = display?.encoderActivity === 1;
    this.encoders = new EncoderActivity();
    this.display = this.scene = this.artwork = this.displayBackend = null;
    this.graphicsMode = 'colorful';
    this.snapshotSerial = 0;
    this.pendingSnapshot = null;
    // The workbench's redraw of the page in front, set once it can draw.
    this.redraw = () => {};
    this.loaded = loadEngine('/effect/', manifest.wasm_sha256);
    this.loaded.catch(error => status(`Send unavailable: ${error.message}`));
    // Settles once the page is loaded or has failed (reported in the status).
    this.paged = this.loaded.then(() => this.loadPage().catch(error => status(`Effect page unavailable: ${error.message}`)), () => {});
  }

  // The effect's display over its artwork, both checked against its manifest as the synth's are.
  async loadPage() {
    if (!this.hasPage) return;
    const { graphics } = this.manifest;
    const choice = await loadArtwork('/effect/', graphics);
    const { module, digest } = await this.loaded;
    const display = new PreviewDisplay(module);
    this.scene = new SvgDisplay(selectArtwork(choice, this.graphicsMode), graphics);
    this.display = display;
    this.artwork = choice;
    this.displayBackend = { backend: 'cpp-wasm', stateBytes: display.stateBytes, frameBytes: display.frame.byteLength, wasmSha256: digest };
    this.redraw();
  }

  // Colorful or Grayscale artwork for the effect's page.
  setGraphics(mode) {
    if (!this.display) throw new Error('The effect has no page.');
    this.scene = new SvgDisplay(selectArtwork(this.artwork, mode), this.manifest.graphics);
    this.graphicsMode = mode;
  }

  // Whether a frame of the effect's page waits for the effect node's audio snapshot.
  get wantsAudio() { return Boolean(this.display?.audioWords); }

  // The effect node's audio snapshot, or null while it is not running.
  takeAudio() {
    if (!this.node || !this.backend || this.node.context.state !== 'running') return Promise.resolve(null);
    const id = ++this.snapshotSerial;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => { this.pendingSnapshot = null; reject(new Error('Effect audio snapshot timed out')); }, 1000);
      this.pendingSnapshot = { id, resolve, timer };
      this.post({ type: 'audioSnapshot', id });
    });
  }

  // One frame of the effect's page, with the input the device gives it on the send's track:
  // zero note activity and amp envelope; only its output levels are unavailable.
  tickPage(elapsed, reducedMotion, audio = null) {
    if (!this.display) return;
    const page = effectPageInput(this.controls, this.values, this.shown, this.shiftHeld);
    const encoders = this.display.encodersAt ? this.encoders.snapshot() : null;
    try {
      this.scene.apply(this.display.tick(...effectTickArguments(page, elapsed, reducedMotion, encoders, audio,
        this.transport ? Math.round(this.tempo * 10) : 0)));
      // A gesture's immediate redraw has no elapsed time; the next timed frame still sees it.
      if (elapsed > 0) this.encoders.clear();
    } catch (error) {
      this.display = this.scene = this.displayBackend = null;
      this.status(`Effect display stopped: ${error.message}`);
    }
  }

  // The effect's screen as it stands (effectScreen).
  screen(view, samples) { return effectScreen(this, view, samples); }

  words() { return this.controls.q31(this.values); }
  post(message) { this.node?.port.postMessage(message); }

  mount(container, { presets } = {}) {
    const { controls } = this;
    const $ = id => container.querySelector('#' + id);
    container.hidden = false;
    container.innerHTML = `<div class="send-top"><h2>Send <span class="send-effect"></span></h2></div><div class="controls send-controls"></div>
      <div class="send-settings">
        <label>Send <input id="send-amount" type="range" min="0" max="1" step="0.01" value="1" aria-label="Send amount"><output id="value-send-amount" for="send-amount"></output></label>
        <label>Assumed send bus level <input id="send-bus" type="number" min="${BUS_DB_RANGE[0]}" max="${BUS_DB_RANGE[1]}" step="1" value="${this.busDb}" aria-label="Assumed send bus level, dB"> dB</label>
        ${this.transport ? `<label>Tempo <input id="send-tempo" type="number" min="${TEMPO_RANGE[0]}" max="${TEMPO_RANGE[1]}" step="1" value="${this.tempo}" aria-label="Tempo, BPM"> BPM</label>` : ''}
        <button id="send-reset" type="button" class="text-button">Reset effect</button>
      </div><p class="hint send-unavailable" hidden></p>`;
    container.querySelector('.send-effect').textContent = controls.definition.name;
    const knobs = container.querySelector('.send-controls');
    // Ids are prefixed so an effect's control never shares an element with the synth's.
    const add = (p, label, position, edited) => {
      const id = `effect-${p.id}`;
      const item = knobControl(id, label);
      // The device's encoder shade for the position the control is on.
      item.dataset.controlPosition = position + 1;
      knobs.append(item);
      // A physical gesture on the control: the encoder activity of a page that reads it.
      const gesture = event => this.encoderActivity && Number.isInteger(position) && position <= 3 && this.encoders.record(position, event);
      for (const type of ['pointerdown', 'keydown']) $(id).addEventListener(type, event => { if (gesture(event)) this.redraw(); });
      $(id).addEventListener('input', event => { this.values[p.id] = Number(event.target.value); edited(); gesture(event); this.update(); });
      bindKnob($(`knob-${id}`), $(id), event => { if (gesture(event)) this.redraw(); });
    };
    for (const [i, p] of controls.parameters.entries()) {
      if (p.absent) continue;
      add(p, p.label, controls.positions[i], () => { this.shiftHeld = false; this.shown = editedShown(this.shown, controls.positions, i, this.pages); });
    }
    // The effect's Shift row: one to four entries, one per position.
    for (const [i, p] of controls.shift.entries()) add(p, 'Shift + ' + p.label, i, () => { this.shiftHeld = true; });
    // Press, when a press shows other controls: a second page or a position's alternates.
    const alternates = this.pages || controls.positions.slice(4).some(position => position !== null);
    if (controls.shift.length || alternates) {
      const encoders = document.createElement('div');
      encoders.className = 'segmented';
      encoders.setAttribute('aria-label', 'Send encoders');
      if (controls.shift.length) encoders.innerHTML += '<button id="send-shift" type="button" aria-pressed="false">Shift</button>';
      if (alternates) encoders.innerHTML += '<button id="send-press" type="button">Press</button>';
      container.querySelector('.send-top').append(encoders);
      $('send-shift')?.addEventListener('click', () => { this.shiftHeld = !this.shiftHeld; this.update(); });
      $('send-press')?.addEventListener('click', () => {
        this.shown = pressedShown(this.shown, controls.positions, 0, this.pages);
        this.update();
        this.status(`Send page ${this.shown.some(s => s >= 4) ? 2 : 1}${this.shiftHeld ? ' · Shift row' : ''}`);
      });
    }
    $('send-amount').addEventListener('input', event => { this.amount = clamp(Number(event.target.value), [0, 1]); this.update(); });
    // Typed values are clamped to what the effect node accepts before they are posted.
    const typed = (id, key, range) => $(id)?.addEventListener('change', event => {
      const value = Number(event.target.value);
      if (event.target.value !== '' && Number.isFinite(value)) this[key] = clamp(Math.round(value), range);
      this.update();
    });
    typed('send-bus', 'busDb', BUS_DB_RANGE);
    typed('send-tempo', 'tempo', TEMPO_RANGE);
    $('send-reset').addEventListener('click', () => { this.post({ type: 'reset' }); this.status('Effect reset'); });
    this.container = container;
    this.showFailure();
    // The effect's presets, in their own Send group under Presets.
    if (presets && controls.presets && Object.keys(controls.presets).length) {
      presets.hidden = false;
      presets.closest('.side-section').hidden = false;
      const list = presets.querySelector('.presets');
      for (const [name, preset] of Object.entries(controls.presets)) {
        const button = document.createElement('button');
        button.textContent = name;
        button.addEventListener('click', () => { this.values = { ...preset }; this.update(); this.status(`Send · ${name} loaded`); });
        list.append(button);
      }
      this.presetButtons = list.querySelectorAll('button');
    }
    this.update();
  }

  // Shows the section's values and sends them to the effect node.
  update() {
    const { controls, container } = this;
    if (container) {
      const $ = id => container.querySelector('#' + id);
      for (const p of [...controls.parameters.filter(p => !p.absent), ...controls.shift]) {
        const id = `effect-${p.id}`, text = controls.displayValue(p.id, this.values);
        $(id).value = this.values[p.id];
        $(id).setAttribute('aria-valuetext', text);
        $(`knob-${id}`).setAttribute('aria-valuenow', this.values[p.id]);
        $(`knob-${id}`).setAttribute('aria-valuetext', text);
        $(`value-${id}`).textContent = text;
        $(`dial-${id}`).setAttribute('transform', `rotate(${-135 + 270 * this.values[p.id]} 30 30)`);
      }
      $('send-amount').value = this.amount;
      $('value-send-amount').textContent = `${Math.round(this.amount * 100)}%`;
      $('send-bus').value = this.busDb;
      if (this.transport) $('send-tempo').value = this.tempo;
      $('send-shift')?.setAttribute('aria-pressed', String(this.shiftHeld));
      for (const button of this.presetButtons ?? []) {
        const preset = controls.presets[button.textContent];
        button.setAttribute('aria-pressed', String(controls.parameters.every(p => preset[p.id] === this.values[p.id])));
      }
    }
    this.post({ type: 'parameters', value: this.words() });
    this.post({ type: 'bus', value: this.busDb });
    if (this.transport) this.post({ type: 'tempo', value: this.tempo });
    this.mix();
    this.redraw();
  }

  // The send amount and the effect's Dry level set the two paths' gains.
  mix() {
    if (!this.node) return;
    const now = this.node.context.currentTime;
    this.sendNode.gain.setTargetAtTime(this.amount, now, 0.01);
    this.dryNode.gain.setTargetAtTime(dryGain(this.amount, this.dry), now, 0.01);
  }

  // Plays the synth through the effect into destination. An effect that cannot start, or
  // stops later, leaves the synth playing dry (fail).
  async connect(context, synth, destination) {
    this.route = { synth, destination };
    this.failure = null;
    try {
      await this.start(context);
      this.showFailure();
    } catch (error) {
      this.fail(error.message);
    }
  }

  // The effect cannot be heard: undoes its routing, plays the synth dry and says why.
  fail(reason) {
    this.disconnect();
    this.route.synth.connect(this.route.destination);
    this.failure = `Send unavailable: ${reason.replace(/\.$/, '')}; the synth plays dry`;
    this.status(this.failure);
    this.showFailure();
  }

  // synth → dry delay → dry → destination, and synth → send → effect → destination. The dry
  // delay is the effect's block latency, so the two paths line up as on the device.
  async start(context) {
    const { synth, destination } = this.route;
    const { module, digest } = await this.loaded;
    await context.audioWorklet.addModule('/harness/effect_processor.mjs');
    const node = new AudioWorkletNode(context, 'opxy-effect', { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2],
      processorOptions: { module, parameters: this.words(), busDb: this.busDb, ...(this.transport && { tempo: this.tempo }) } });
    const dryDelay = context.createDelay(1), dryNode = context.createGain(), sendNode = context.createGain();
    dryDelay.delayTime.value = EFFECT_BLOCK_FRAMES / context.sampleRate;
    dryNode.gain.value = dryGain(this.amount, this.dry);
    sendNode.gain.value = this.amount;
    Object.assign(this, { node, dryDelay, dryNode, sendNode });
    synth.connect(dryDelay).connect(dryNode).connect(destination);
    synth.connect(sendNode).connect(node).connect(destination);
    // Created after the routing, in the same task, so no message from the node is missed.
    const ready = new Promise((resolve, reject) => {
      const timeout = setTimeout(() => reject(new Error('Effect processor did not start.')), 5000);
      // Before it is ready the start fails (connect); a running effect that stops fails here.
      node.onprocessorerror = () => {
        clearTimeout(timeout);
        if (this.backend) this.fail('Effect processor stopped.');
        else reject(new Error('Effect processor failed.'));
      };
      node.port.onmessage = ({ data }) => {
        if (data.ready) { clearTimeout(timeout); this.backend = { ...data, wasmSha256: digest }; resolve(); }
        if (this.pendingSnapshot && data.audioSnapshot === this.pendingSnapshot.id) {
          const pending = this.pendingSnapshot;
          this.pendingSnapshot = null;
          clearTimeout(pending.timer);
          pending.resolve({ snapshot: data.snapshot });
        }
        if (data.dry !== undefined) { this.dry = data.dry; this.mix(); }
        if (data.error) this.status(data.error);
      };
    });
    await ready;
  }

  // Undoes start's routing, whatever of it was made, and forgets the node: nothing it
  // posts afterwards counts, and a page's pending snapshot reads nothing rather than
  // waiting out its timeout.
  disconnect() {
    const { node, dryDelay, dryNode, sendNode } = this;
    for (const to of [dryDelay, sendNode]) if (to) this.route.synth.disconnect(to);
    for (const from of [dryDelay, dryNode, sendNode, node]) from?.disconnect();
    if (node) { node.port.onmessage = null; node.onprocessorerror = null; }
    if (this.pendingSnapshot) { clearTimeout(this.pendingSnapshot.timer); this.pendingSnapshot.resolve(null); this.pendingSnapshot = null; }
    this.node = this.dryDelay = this.dryNode = this.sendNode = this.backend = null;
  }

  // Marks the section's audio settings unavailable while the effect has failed.
  showFailure() {
    if (!this.container) return;
    const note = this.container.querySelector('.send-unavailable');
    note.textContent = this.failure ?? '';
    note.hidden = !this.failure;
    for (const control of this.container.querySelectorAll('.send-settings input, .send-settings button')) control.disabled = Boolean(this.failure);
  }

  // The `effect` member of an exported patch: the effect's controls and the send settings.
  patch() {
    return { ...this.controls.makePatch(this.values), send: this.amount, busDb: this.busDb, ...(this.transport && { tempo: this.tempo }) };
  }

  // The effect's controls at their defaults, on its first page; the send settings stay.
  resetControls() {
    Object.assign(this, { values: this.controls.defaults(), shown: [0, 1, 2, 3], shiftHeld: false });
    this.update();
  }

  // Applies a member readEffectMember has checked whole.
  applyPatch({ values, amount, busDb, tempo }) {
    Object.assign(this, { values, amount, busDb, ...(this.transport && { tempo }) });
    this.update();
  }
}
