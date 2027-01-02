// Generic main-thread host for the bounded retained-asset drawing contract.
// Animation/state math lives entirely in the compiled contributor callback.
import { inputWords } from './controls.mjs';

// draw::Input: parameters[4], elapsed, track, note_serial, reduced_motion,
// shown[4 bytes], slots[8], held_notes, note_off_serial, shift, choices[4 bytes],
// model, amp (attack, decay, sustain, release), then pan, level, line, a
// kit's selected key (reserved before SDK 1.23) and pad[4 bytes]. ABI 1 ends after slots, ABI 2 after
// note_off_serial, ABI 3 after choices; ABI 4 adds a drum kit's model, ABI 5 the
// track's amp envelope, and ABI 6 a padMix kit key's pan, level and pad fields
// and the row the encoders edit; ABI 7 adds the played drum snapshot.
const INPUT_BYTES = {1: 68, 2: 76, 3: 84, 4: 88, 5: 104, 6: 112, 7: 152};
// An extended display (docs/display.md#extended-drawing) appends to its
// ABI's input what opxy_display_extension says: 1 sixteen audio words and their count,
// 2 the transport's 256 words, count, sequence, both commands, reset support and its
// reset request, 4 the encoders' availability and mask (after any audio), 8 stock's
// output and input levels: availability, output left and right, input (after the rest).
const AUDIO_EXTENSION = 1, TRANSPORT_EXTENSION = 2, ENCODER_EXTENSION = 4, LEVELS_EXTENSION = 8;
const AUDIO_BYTES = {[AUDIO_EXTENSION]: 4 * 17, [TRANSPORT_EXTENSION]: 4 * 262};
const ENVELOPE = ['attack', 'decay', 'sustain', 'release'];
const integer = (value, low, high, name) => {
  if (!Number.isInteger(value) || value < low || value > high) throw new Error(`Invalid ${name}`);
  return value;
};

// Main-thread note gates, independent of audition voices and their release tails.
// One instance per track. Multiple input sources for one pitch are combined by
// the caller before publishing noteOn/noteOff, just like stock's per-pitch map.
export class NoteActivity {
  constructor() {
    this.held = new Set();
    this.note_on_serial = 0;
    this.note_off_serial = 0;
  }
  get held_notes() { return this.held.size; }
  noteOn(note) {
    if (!Number.isInteger(note) || note < 0 || note > 127) return false;
    this.held.add(note);
    this.note_on_serial = this.note_on_serial + 1 >>> 0;
    return true;
  }
  noteOff(note) {
    if (!this.held.delete(note)) return false;
    this.note_off_serial = this.note_off_serial + 1 >>> 0;
    return true;
  }
  panic() {
    this.note_off_serial = this.note_off_serial + this.held.size >>> 0;
    this.held.clear();
  }
}

// Outlines the OP-XY draws as streaks: a line traced out and back over itself,
// which has no area, or an outline that turns straight back on itself at a point.
// `frame` is a PreviewDisplay frame with `paths` outlines of `points` points.
export function outlineFaults(frame, paths, points) {
  const faults = [];
  for (let p = 0; p < paths; ++p) {
    const at = p * (1 + 2 * points) + 1, xy = [];
    for (let i = 0; i < points; ++i) {
      const x = frame[at + 2 * i], y = frame[at + 2 * i + 1], last = xy[xy.length - 1];
      if (!last || last[0] !== x || last[1] !== y) xy.push([x, y]);
    }
    const first = xy[0], end = xy[xy.length - 1];
    if (xy.length > 1 && first[0] === end[0] && first[1] === end[1]) xy.pop();
    if (xy.length < 3) continue;  // a point or a collapsed outline draws nothing
    // Traced out and back: every edge is also walked the other way. (A signed area
    // of zero would also flag a figure eight, which encloses area.)
    const edges = new Map(), edge = (a, b) => `${a[0]},${a[1]}>${b[0]},${b[1]}`;
    for (let i = 0; i < xy.length; ++i) {
      const key = edge(xy[i], xy[(i + 1) % xy.length]);
      edges.set(key, (edges.get(key) || 0) + 1);
    }
    const retraced = [...edges].every(([key, count]) => {
      const [a, b] = key.split('>');
      return edges.get(`${b}>${a}`) === count;
    });
    if (retraced) { faults.push(`outline ${p} has no area`); continue; }
    for (let i = 0; i < xy.length; ++i) {
      const before = xy[(i + xy.length - 1) % xy.length], after = xy[(i + 1) % xy.length];
      if (before[0] === after[0] && before[1] === after[1]) { faults.push(`outline ${p} turns straight back`); break; }
    }
  }
  return faults;
}

export class PreviewDisplay {
  constructor(module) {
    if (!(module instanceof WebAssembly.Module) || WebAssembly.Module.imports(module).length) {
      throw new Error('Display requires a self-contained compiled module');
    }
    this.api = new WebAssembly.Instance(module).exports;
    const e = this.api;
    const abi = e.opxy_display_abi(), inputBytes = e.opxy_display_input_bytes();
    const extension = e.opxy_display_extension ? integer(e.opxy_display_extension(), 0, 15, 'display extension') : 0;
    const audio = extension & (AUDIO_EXTENSION | TRANSPORT_EXTENSION);
    if (audio === (AUDIO_EXTENSION | TRANSPORT_EXTENSION)) throw new Error('Invalid display extension');
    const audioBytes = AUDIO_BYTES[audio] ?? 0, encoderBytes = extension & ENCODER_EXTENSION ? 8 : 0;
    const levelBytes = extension & LEVELS_EXTENSION ? 16 : 0;
    if (INPUT_BYTES[abi] === undefined || inputBytes !== INPUT_BYTES[abi] + audioBytes + encoderBytes + levelBytes)
      throw new Error('Unsupported drawing ABI');
    // Word offsets of the appended audio snapshot, encoder record and levels.
    this.audioAt = INPUT_BYTES[abi] / 4;
    this.audioCapacity = audio === TRANSPORT_EXTENSION ? 256 : audio ? 16 : 0;
    this.transport = audio === TRANSPORT_EXTENSION;
    this.audioWords = audio ? integer(e.opxy_display_audio_words(), 1, this.audioCapacity, 'display audio words') : 0;
    this.encodersAt = encoderBytes ? (INPUT_BYTES[abi] + audioBytes) / 4 : 0;
    this.levelsAt = levelBytes ? (INPUT_BYTES[abi] + audioBytes + encoderBytes) / 4 : 0;
    this.outputLevels = levelBytes !== 0;
    this.noteActivity = abi >= 2;
    this.hasShift = abi >= 3;
    this.hasModel = abi >= 4;
    this.envelope = abi >= 5;
    this.hasMix = abi >= 6;
    this.hasTrigger = abi >= 7;
    this.stateBytes = integer(e.opxy_display_state_bytes(), 4, e.memory.buffer.byteLength, 'display state size');
    // A large-text player may declare 256 text slots; the frame layout is unchanged.
    // All storage ranges are checked below, and SvgDisplay checks the exact binding layout.
    const frameBytes = integer(e.opxy_display_frame_bytes(), 32,
      extension || e.opxy_display_extension ? 2816 + 512 * 32 + 256 * 36 + 32 + 64 * 4 : 4 * 516 + 512 * 28 + 256 * 36 + 32,
      'drawing frame size');
    this.memory = e.memory.buffer;
    const ranges = [
      [e.opxy_display_state(), this.stateBytes], [e.opxy_display_input(), inputBytes], [e.opxy_display_frame(), frameBytes],
    ];
    for (let i = 0; i < ranges.length; i++) {
      const [at, size] = ranges[i];
      integer(at, 4, this.memory.byteLength - size, 'display storage');
      if (at % 4 || size % 4) throw new Error('Misaligned drawing storage');
      for (let j = 0; j < i; j++) {
        if (at < ranges[j][0] + ranges[j][1] && ranges[j][0] < at + size) throw new Error('Overlapping drawing storage');
      }
    }
    this.input = new Uint32Array(this.memory, ranges[1][0], inputBytes / 4);
    this.frame = new Int32Array(this.memory, ranges[2][0], frameBytes / 4);
    // A synth's Shift row (opxy/synth_shift.hpp, SDK 1.13): held, line and eight Q31
    // words, which the module exports only when its synth declares one.
    this.shiftRow = null;
    if (e.opxy_display_shift) {
      const at = integer(e.opxy_display_shift(), 4, this.memory.byteLength - 40, 'shift row storage');
      if (at % 4 || ranges.some(([start, size]) => at < start + size && start < at + 40)) throw new Error('Invalid shift row storage');
      this.shiftRow = new Int32Array(this.memory, at, 10);
    }
    // A browser host reports physical gestures (controlInteraction): an available idle baseline until one.
    if (e.opxy_control_source) e.opxy_control_source(1);
    this.reset();
  }
  reset() { this.api.opxy_display_reset(); }

  // The same saved words and unshifted physical position as a device press.
  // Validate the complete edit before handing any changes to the patch editor.
  pressControl(position, saved, shifted = false) {
    if (shifted) return null;
    integer(position, 0, 3, 'encoder position');
    if (!this.api.opxy_control_press || !this.api.opxy_press_words)
      throw new Error('This preview does not support saved press actions');
    if (saved.length < 8) throw new Error('Missing saved parameter words');
    const words = new Int32Array(this.memory, this.api.opxy_press_words(), 8);
    for (let i = 0; i < 8; ++i) words[i] = integer(saved[i], 0, 0x7fffffff, 'saved parameter');
    this.api.opxy_control_press(position);
    if (words.some((value, i) => value < 0 || (i >= 4 && value !== saved[i])))
      throw new Error('Invalid saved press action');
    return Array.from(words.subarray(0, 4));
  }
  // A physical gesture on control position `physical` showing parameter `parameter`
  // (opxy/control_interaction.hpp): only a trusted pointer, range or key event counts.
  controlInteraction(track, physical, parameter, value, event) {
    integer(track, 0, 7, 'interaction track');
    integer(physical, 0, 3, 'physical control');
    integer(parameter, 0, 7, 'interaction parameter');
    integer(value, 0, 0x7fffffff, 'interaction value');
    if (!physicalGesture(event) || !this.api.opxy_control_event) return false;
    this.api.opxy_control_source(1);
    return this.api.opxy_control_event(track, physical, parameter, value) === 1;
  }
  // The reset a transport display asked for in its last frame, and its target (0: none).
  audioResetTarget() { return this.transport ? this.input[this.audioAt + 261] >>> 0 : 0; }
  audioResetRequested() { return this.audioResetTarget() !== 0; }
  // input: shownControls(words, shown) from controls.mjs.
  // model: a drum kit's selected machine (0..127), 0 for other kinds; shift: 1
  // while Shift is held, with its controls' choices (0..255 each). amp: the
  // track's amp envelope, {attack, decay, sustain, release} Q31 words; null when unknown.
  // mix: a padMix kit's key, {pan: -100..100, level: -30..0 dB, pad: up to four
  // pad fields, -128..127}, and line, the row the encoders edit (0 or 1).
  // shiftRow: a synth's Shift row, {held: 0 or 1, line: 0 or 1, values: up to eight Q31
  // words}; null leaves it as last written (zeros at first).
  // encoders: an extended display's encoder activity, {available: 0 or 1, mask: 0..15};
  // null when unknown.
  // trigger: a drum kit's latest played pad, {key: 53..76, model: 0..127, controls: eight
  // Q31 words}; null clears it.
  // selectedKey: a drum kit's selected key, 0..23 (pad 53 + n), for a kit declaring SDK 1.23
  // or later (its preview's kit.selectedKey); 0 for any other machine.
  // audio: an audio display's snapshot, {count: 0 or its words, words: its capacity's words,
  // and for the wide input sequence, requested, applied, resetSupported}; null when none was taken.
  // levels: stock's levels for a display with outputLevels, {outputLeft, outputRight, input},
  // each a signed Q31 word; null reads silence with available 0.
  // readings.send is an optional signed Q31 {in, out} pair for track 14 or 15.
  // readings.bpmX10 is the project tempo in tenths of BPM, zero when unavailable.
  tick(input, elapsed, serial, track = 0, reducedMotion = false, activity = null, model = 0, shift = 0, choices = [0, 0, 0, 0],
       amp = null, mix = {pan: 0, level: 0}, line = 0, shiftRow = null, encoders = null, trigger = null, selectedKey = 0,
       audio = null, levels = null, readings = {}) {
    const {bpmX10 = 0, send = null} = readings;
    if (send !== null && (typeof send !== 'object' || (track !== 14 && track !== 15)))
      throw new Error('Invalid send levels');
    const sendIn = send === null ? 0 : integer(send.in, -0x80000000, 0x7fffffff, 'send input');
    const sendOut = send === null ? 0 : integer(send.out, -0x80000000, 0x7fffffff, 'send return');
    if (bpmX10 !== 0) integer(bpmX10, 200, 3000, 'tempo');
    if (typeof reducedMotion !== 'boolean') throw new Error('Invalid display input');
    // Validate the complete snapshot before mutating input/state.
    const [p0, p1, p2, p3, shown, ...slots] = inputWords(input);
    integer(elapsed, -0x80000000, 0x7fffffff, 'elapsed Q10 seconds');
    integer(serial, 0, 0xffffffff, 'note serial');
    integer(track, 0, 0xffffffff, 'track identity');
    const held = activity === null ? 0xffffffff : integer(activity.held_notes, 0, 128, 'held note count');
    const released = activity === null ? 0 : integer(activity.note_off_serial, 0, 0xffffffff, 'note-off serial');
    integer(model, 0, 127, 'drum model');
    integer(shift, 0, 1, 'shift');
    if (!Array.isArray(choices) || choices.length !== 4) throw new Error('Invalid shift choices');
    const packed = choices.reduce((word, c, i) => (word | integer(c, 0, 255, 'shift choice') << 8 * i) >>> 0, 0);
    const envelope = ENVELOPE.map(stage => amp === null ? 0xffffffff : integer(amp[stage], 0, 0x7fffffff, `amp ${stage}`));
    if (mix === null || typeof mix !== 'object') throw new Error('Invalid pad mix');
    const pan = integer(mix.pan ?? 0, -100, 100, 'pad pan'), level = integer(mix.level ?? 0, -30, 0, 'pad level');
    const mixed = ((pan & 255) | (level & 255) << 8 | integer(line, 0, 1, 'encoder line') << 16 |
                   integer(selectedKey, 0, 23, 'selected key') << 24) >>> 0;
    const pads = mix.pad ?? [];
    if (!Array.isArray(pads) || pads.length > 4) throw new Error('Invalid pad controls');
    const padded = pads.reduce((word, v, i) => (word | (integer(v, -128, 127, 'pad control') & 255) << 8 * i) >>> 0, 0);
    const triggerWords = [0, 0, ...Array(8).fill(0)];
    if (trigger !== null) {
      if (!trigger || !Array.isArray(trigger.controls) || trigger.controls.length !== 8) throw new Error('Invalid drum trigger');
      triggerWords[0] = integer(trigger.key, 53, 76, 'trigger key');
      triggerWords[1] = integer(trigger.model, 0, 127, 'trigger model');
      trigger.controls.forEach((value, i) => { triggerWords[2+i] = integer(value, -0x80000000, 0x7fffffff, 'trigger control'); });
    }
    let row = null;
    if (shiftRow !== null) {
      const values = shiftRow?.values ?? [];
      if (!Array.isArray(values) || values.length > 8) throw new Error('Invalid shift row');
      row = [integer(shiftRow.held ?? 0, 0, 1, 'shift row held'), integer(shiftRow.line ?? 0, 0, 1, 'shift row line'),
             ...Array.from({length: 8}, (_, i) => integer(values[i] ?? 0, 0, 0x7fffffff, 'shift row value'))];
    }
    let snapshot = null, encoder = null, meters = null;
    if (this.audioWords) {
      const words = audio?.words ?? Array(this.audioCapacity).fill(0);
      const count = audio === null ? 0 : integer(audio.count, 0, this.audioWords, 'audio snapshot count');
      if (count !== 0 && count !== this.audioWords || !Array.isArray(words) || words.length !== this.audioCapacity)
        throw new Error('Invalid audio snapshot');
      snapshot = [...words.map(word => integer(word, 0, 0xffffffff, 'audio snapshot word')), count];
      if (this.transport)
        snapshot.push(...['sequence', 'requested', 'applied'].map(key => integer(audio?.[key] ?? 0, 0, 0xffffffff, 'audio ' + key)),
                      integer(audio?.resetSupported ?? 0, 0, 1, 'audio reset support'), 0);
    }
    if (this.encodersAt) {
      const available = encoders === null ? 0 : integer(encoders.available, 0, 1, 'encoder availability');
      const mask = encoders === null ? 0 : integer(encoders.mask, 0, 15, 'encoder mask');
      if (!available && mask) throw new Error('An unavailable encoder record has no activity');
      encoder = [available, mask];
    }
    if (this.levelsAt) {
      const word = key => levels === null ? 0 : integer(levels[key] ?? 0, -0x80000000, 0x7fffffff, 'level ' + key) >>> 0;
      meters = [levels === null ? 0 : 1, word('outputLeft'), word('outputRight'), word('input')];
    }
    if (this.api.memory.buffer !== this.memory) throw new Error('Display memory changed');
    this.input.set([p0, p1, p2, p3, elapsed >>> 0, track, serial, Number(reducedMotion), shown, ...slots]);
    if (this.noteActivity) this.input.set([held, released], 17);
    if (this.hasShift) this.input.set([shift, packed], 19);
    if (this.hasModel) this.input[21] = model;
    if (this.envelope) this.input.set(envelope, 22);
    if (this.hasMix) this.input.set([mixed, padded], 26);
    if (this.hasTrigger) this.input.set(triggerWords, 28);
    if (row && this.shiftRow) this.shiftRow.set(row);
    if (snapshot) this.input.set(snapshot, this.audioAt);
    if (encoder) this.input.set(encoder, this.encodersAt);
    if (meters) this.input.set(meters, this.levelsAt);
    this.api.opxy_display_set_tempo?.(bpmX10);
    this.api.opxy_display_set_send?.(send === null ? 0 : track, sendIn, sendOut);
    this.api.opxy_display_render();
    if (this.api.opxy_display_valid() !== 1) throw new Error('Display emitted an invalid drawing frame');
    return this.frame;
  }
}

// A gesture the browser hosts count as a physical control event: trusted, and a
// range input, a pointer press or drag, or a control-navigation key.
const NAVIGATION = ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End', 'PageUp', 'PageDown'];
export function physicalGesture(event) {
  return Boolean(event?.isTrusted) && (['input', 'pointerdown', 'pointermove'].includes(event.type) ||
    event.type === 'keydown' && NAVIGATION.includes(event.key));
}

const SVG = 'http://www.w3.org/2000/svg';
const decimal = word => String(Math.round(word / 1024 * 1000) / 1000);
// floor(value / 1024), as the C++ floor_q10, for products inside int32.
const floorQ10 = value => Math.floor(value / 1024);
const decoder = new TextDecoder();
// Elements and attributes of the authored subset the preview copies; never
// styles, links, event handlers or unknown XML.
const elements = new Set(['g', 'rect', 'circle', 'ellipse', 'line', 'polyline', 'polygon', 'path', 'text']);
const attributes = new Set(['id', 'd', 'x', 'y', 'width', 'height', 'cx', 'cy', 'r', 'rx', 'ry', 'x1', 'y1', 'x2', 'y2',
  'points', 'fill', 'stroke', 'fill-opacity', 'stroke-opacity', 'stroke-width', 'stroke-linejoin', 'stroke-linecap', 'stroke-miterlimit', 'transform',
  'font-family', 'font-size', 'text-anchor']);

// The device's own font isn't in the browser, which would draw its text in serif.
const fallbackFonts = ', Helvetica Neue, Helvetica, Arial, sans-serif';

const escape = text => String(text).replace(/[&<>"']/g, c => `&#${c.charCodeAt(0)};`);
// The device page's four-control header, as the SDK screen template draws it
// (sdk/platform/opxy-1.2.1/display/screen.svg): a stepped grey bar 20 px tall with each
// position's title above its value, light text on the dark half and dark text
// on the light half. Browser fonts stand in for the device's.
export function headerSvg(titles, values) {
  const steps = ['#000000', '#323232', '#4B4B4B', '#646464', '#7D7D7D', '#969696', '#AFAFAF', '#CDCDCD'];
  const bar = steps.map((fill, i) => `<rect x="${i * 60}" width="60" height="20" fill="${fill}"/>`).join('');
  const text = [0, 1, 2, 3].map(i => {
    const ink = i < 2 ? '#CBCBCB' : '#000000', x = 120 * i;
    return `<text x="${x + 5}" y="10" fill="${ink}" font-size="10">${escape(titles[i] ?? '')}</text>` +
      `<text x="${x + 65}" y="17.44" fill="${ink}" font-size="20">${escape(values[i] ?? '')}</text>`;
  }).join('');
  return `<g data-opxy-header="" font-family="sans-serif">${bar}${text}</g>`;
}

// A glyph outline (docs/machines/glyph-atlas.md): absolute M, L, C and Z only, at
// most 16 commands, as tooling.native.glyph_commands accepts.
function glyphCommands(data) {
  const token = /[MLCZ]|[-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)/g;
  if (data.replace(token, '').replace(/[\s,]/g, '')) throw new Error('Unsupported glyph outline');
  const tokens = data.match(token) || [], records = [];
  let i = 0, closed = true;
  while (i < tokens.length) {
    const verb = tokens[i++], count = {M: 2, L: 2, C: 6, Z: 0}[verb];
    if (count === undefined || closed && verb !== 'M' || i + count > tokens.length) throw new Error('Invalid glyph contour');
    const values = tokens.slice(i, i + count).map(Number);
    i += count;
    if (values.some(v => !Number.isFinite(v) || Math.abs(v) > 8192)) throw new Error('Invalid glyph coordinate');
    records.push([verb, values]);
    closed = verb === 'Z';
    if (records.length > 16) throw new Error('A glyph outline has at most 16 commands');
  }
  if (!records.length) throw new Error('Empty glyph outline');
  return records;
}
// An extended display's options, as preview.drawing_bindings gives them, checked as
// tooling.definitions.validate_extended checks the declaration.
function extendedOptions(bindings, paths, points, nodes, palette) {
  const o = {};
  for (const [key, high] of [['affine', 1], ['fullCanvas', 1], ['rgba', 1], ['cubic', 1], ['quadratic', 1], ['countedPaths', 1],
                             ['openPaths', 0xffffffff], ['segmentPaths', 0xffffffff], ['commands', 128], ['glyphs', 64],
                             ['glyphDefinitions', 16], ['glyphStart', 255]])
    o[key] = integer(bindings[key] ?? 0, 0, high, 'display ' + key);
  const pairs = o.quadratic ? 2 * o.commands : points;
  if (paths > 32 || (o.quadratic ? points !== 0 || !paths || !o.affine || o.commands < 2 || o.cubic || o.openPaths ||
                     o.segmentPaths || o.countedPaths : o.commands || (paths ? points < 2 || points > 256 : points !== 0)) ||
      (o.countedPaths ? !o.affine || !paths || o.cubic || paths * (8 + 8 * points) > 2816 : paths * pairs > 256) ||
      o.openPaths >= 2 ** paths || o.segmentPaths >= 2 ** paths || (o.openPaths & o.segmentPaths) ||
      (o.cubic && (!paths || points !== 4 || o.openPaths || o.segmentPaths)) ||
      (o.rgba && (!o.affine || palette)) || (!o.affine && !palette) ||
      (o.glyphs ? !o.affine || !o.glyphDefinitions || o.glyphStart < paths || o.glyphStart + 2 * o.glyphs > nodes
                : o.glyphDefinitions || o.glyphStart))
    throw new Error('Unsupported retained asset bindings');
  return o;
}
const EXTENDED = ['affine', 'fullCanvas', 'rgba', 'cubic', 'openPaths', 'segmentPaths', 'quadratic', 'commands',
                  'countedPaths', 'glyphs', 'glyphDefinitions', 'glyphStart'];

// The whole artwork in authored order, with the frame's nodes, text slots and
// palette entries bound by ID, as on the device.
export class SvgDisplay {
  constructor(asset, bindings) {
    // tooling.svg_safety.ARTWORK_LIMIT, which bounds a paged player's artwork with its page header.
    if (typeof asset !== 'string' || asset.length > 131072 || /<!DOCTYPE|<!ENTITY/i.test(asset)) {
      throw new Error('Invalid drawing asset');
    }
    const { nodes, texts, palette, paths, points, glyphSources = [] } = bindings;
    // Extended: an extended key, or more paths or points than a plain display holds.
    this.extended = EXTENDED.some(key => key in bindings) || paths > 4 || points > 64;
    if (!Array.isArray(nodes) || !Array.isArray(texts) || !Array.isArray(palette) ||
        !Number.isInteger(paths) || paths < 0 || paths > (this.extended ? 32 : 4) || paths > nodes.length ||
        !Number.isInteger(points) || (this.extended ? false : paths ? points < 2 || points > 64 : points !== 0) ||
        ('largeTexts' in bindings && bindings.largeTexts !== 1) ||
        nodes.length < 1 || nodes.length > 512 || texts.length > (bindings.largeTexts === 1 ? 256 : 32) ||
        palette.length < (this.extended ? 0 : 1) ||
        palette.length > 16) {
      throw new Error('Unsupported retained asset bindings');
    }
    const o = this.extended ? extendedOptions(bindings, paths, points, nodes.length, palette.length) : {};
    this.affine = o.affine === 1; this.fullCanvas = o.fullCanvas === 1; this.rgba = o.rgba === 1;
    this.cubic = o.cubic === 1; this.quadratic = o.quadratic === 1; this.counted = o.countedPaths === 1;
    this.openPaths = o.openPaths ?? 0; this.segmentPaths = o.segmentPaths ?? 0; this.commands = o.commands ?? 0;
    this.glyphCount = o.glyphs ?? 0; this.glyphDefinitions = o.glyphDefinitions ?? 0; this.glyphStart = o.glyphStart ?? 0;
    if (!Array.isArray(glyphSources) || glyphSources.length !== 2 * this.glyphDefinitions)
      throw new Error('Invalid glyph outline bindings');
    this.points = points;
    // Frame words: paths (key, points), nodes (7 words), texts (3 words and 24
    // bytes), then the header's four 8-byte strings. An empty path or text
    // array still holds one unused element, as in draw.hpp.
    // Extended frames: a quadratic path's key, count and 5-word commands; a counted
    // path's key and count before its points; 8-word affine nodes; the glyph selectors last.
    this.stride = this.quadratic ? 2 + 5 * this.commands : (this.counted ? 2 : 1) + 2 * points;
    this.nodeWords = this.affine ? 8 : 7;
    this.nodesAt = Math.max(paths, 1) * this.stride;
    this.textsAt = this.nodesAt + this.nodeWords * nodes.length;
    this.headerAt = this.textsAt + 9 * Math.max(texts.length, 1);
    this.glyphsAt = this.headerAt + 8;
    this.frameWords = this.glyphsAt + this.glyphCount;
    const ids = [...nodes, ...texts, ...palette, ...glyphSources];
    if (new Set(ids).size !== ids.length || ids.some(id => !/^[a-zA-Z_][a-zA-Z0-9_]*$/.test(id))) {
      throw new Error('Invalid retained asset identities');
    }
    const parsed = new DOMParser().parseFromString(`<svg xmlns="${SVG}">${asset}</svg>`, 'image/svg+xml');
    if (parsed.querySelector('parsererror')) throw new Error('Malformed drawing asset');
    this.root = document.createElementNS(SVG, 'g');
    this.root.setAttribute('data-opxy-display', 'cpp');
    const copies = new Map();
    const copy = (source, parent) => {
      for (const child of source.children) {
        if (!elements.has(child.localName)) continue;
        const node = document.createElementNS(SVG, child.localName);
        for (const attribute of child.attributes) {
          // Attribute values are decoded by the XML parser. Never let uploaded
          // artwork load an external paint server, including entity-encoded URLs
          // and CSS escapes (a backslash), which presentation attributes decode.
          if (attributes.has(attribute.name) && !/url\s*\(|\\/i.test(attribute.value))
            node.setAttribute(attribute.name, attribute.name === 'font-family' ? attribute.value + fallbackFonts : attribute.value);
        }
        if (child.localName === 'text') node.textContent = child.textContent;
        else copy(child, node);
        if (child.id) {
          if (copies.has(child.id)) throw new Error('Duplicate drawing asset ID');
          copies.set(child.id, node);
        }
        parent.append(node);
      }
    };
    copy(parsed.documentElement, this.root);
    const leaf = (id, types) => {
      const element = copies.get(id);
      if (!element || !types.includes(element.localName)) throw new Error(`Missing drawing leaf ${id}`);
      return element;
    };
    // A palette entry lends its fill, stroke and stroke width, as on the device.
    this.palette = palette.map(id => {
      const element = leaf(id, ['path', 'circle']);
      const fill = element.getAttribute('fill'), stroke = element.getAttribute('stroke');
      if (![fill, stroke].every(value => /^#[0-9a-fA-F]{6}$/.test(value))) throw new Error('Unsupported drawing paint');
      const width = Number(element.getAttribute('stroke-width'));
      if (!(width > 0 && width <= 16)) throw new Error('Unsupported stroke width');
      return { fill, stroke, width };
    });
    this.nodes = nodes.map(id => leaf(id, ['path', 'circle']));
    if (this.extended) this.extendedNodes(glyphSources, leaf);
    // The device renderer only changes a fill the artwork already has.
    this.fillable = this.nodes.map(node => (node.getAttribute('fill') || 'none') !== 'none');
    this.strokeable = this.nodes.map(node => (node.getAttribute('stroke') || 'none') !== 'none');
    this.paths = this.nodes.slice(0, paths);
    if (this.paths.some(node => node.localName !== 'path')) throw new Error('Mutable asset must be a path');
    this.texts = texts.map(id => leaf(id, ['text']));
    this.keys = this.paths.map(() => 0);
    // What each node and text slot last applied, so unchanged ones cost nothing.
    this.applied = this.nodes.map(() => '');
    this.shown = this.texts.map(() => '');
    // The header's text for each control position; '' keeps the stock value.
    this.header = ['', '', '', ''];
  }
  // Glyph outlines, glyph instance scaffolds and direct-colour paint, checked as
  // tooling.native checks the artwork; each node's authored visibility, for conceal.
  extendedNodes(glyphSources, leaf) {
    this.authoredVisibility = this.nodes.map(node => node.getAttribute('visibility'));
    this.concealed = this.nodes.map(() => false);
    this.glyphOutlines = glyphSources.map((id, i) => {
      const source = leaf(id, ['path']);
      if (source.getAttribute('transform')) throw new Error('A glyph outline is untransformed');
      const records = glyphCommands(source.getAttribute('d') || '');
      // The stock parser merges repeated points: the first outline needs two distinct ones.
      const points = new Set(records.filter(([, v]) => v.length).map(([, v]) => v.slice(-2).map(x => Math.trunc(x * 1024)).join(',')));
      if (!(i % 2) && (records.length < 2 || points.size < 2)) throw new Error("A glyph's first outline draws something");
      // Q10 once, truncated as the device's parser stores the source.
      return records.length === 1 ? '' : records.map(([verb, values]) =>
        verb + values.map(v => String(Math.trunc(v * 1024) / 1024)).join(' ')).join(' ');
    });
    for (let i = this.glyphStart; i < this.glyphStart + 2 * this.glyphCount; ++i) {
      const node = this.nodes[i];
      if (node.localName !== 'path' || node.getAttribute('fill') !== 'none') throw new Error('A glyph instance is a path with fill="none"');
      const records = glyphCommands(node.getAttribute('d') || '');
      if (records.length !== 16 || records.some(([verb], k) => verb !== (k ? 'L' : 'M')) ||
          new Set(records.map(([, values]) => values.map(x => Math.trunc(x * 1024)).join(','))).size !== 16) throw new Error('Invalid glyph instance');
    }
    this.glyphApplied = Array(this.glyphCount).fill(-1);
    if (this.rgba) for (const node of this.nodes) {
      if (node.getAttribute('opacity') !== null) throw new Error('RGBA nodes use fill-opacity and stroke-opacity');
      for (const paint of ['fill', 'stroke']) {
        const color = node.getAttribute(paint) || 'none', alpha = Number(node.getAttribute(`${paint}-opacity`) ?? 1);
        if (color !== 'none' && (!/^#[0-9a-fA-F]{6}$/.test(color) || !(alpha > 0 && alpha <= 1)))
          throw new Error('RGBA nodes take #RRGGBB or none, starting visible');
      }
    }
  }
  text(frame, word, bytes) {
    const view = new Uint8Array(frame.buffer, frame.byteOffset + word * 4, bytes);
    const end = view.indexOf(0);
    if (end < 0) throw new Error('Unterminated display text');
    return decoder.decode(view.subarray(0, end));
  }
  apply(frame) {
    if (!(frame instanceof Int32Array) || frame.length !== this.frameWords) throw new Error('Invalid drawing frame buffer');
    if (this.extended) return this.applyExtended(frame);
    // Callers use PreviewDisplay, which runs the same native frame validator.
    const stride = 1 + 2 * this.points;
    for (let path = 0; path < this.paths.length; path++) {
      const offset = path * stride, key = frame[offset];
      if (this.keys[path] === key) continue;
      const segments = [];
      for (let i = 0; i < this.points; i++) {
        segments.push(`${i ? 'L' : 'M'}${decimal(frame[offset + 1 + i * 2])} ${decimal(frame[offset + 2 + i * 2])}`);
      }
      this.paths[path].setAttribute('d', segments.join(' ') + ' Z');
      this.keys[path] = key;
    }
    for (let i = 0; i < this.nodes.length; i++) {
      const offset = this.nodesAt + i * 7;
      const words = frame.subarray(offset, offset + 7), key = words.join();
      if (this.applied[i] === key) continue;
      this.applied[i] = key;
      const [x, y, scale, cos, sin, shade, paint] = words;
      const node = this.nodes[i], a = floorQ10(scale * cos), b = floorQ10(scale * sin);
      node.setAttribute('transform',
        `matrix(${decimal(a)} ${decimal(b)} ${decimal(-b)} ${decimal(a)} ${decimal(x)} ${decimal(y)})`);
      if (paint) {
        const entry = this.palette[shade];
        node.setAttribute('stroke', entry.stroke);
        node.setAttribute('stroke-width', String(entry.width));
        if (paint === 2 && this.fillable[i]) node.setAttribute('fill', entry.fill);
      }
    }
    for (let i = 0; i < this.texts.length; i++) {
      const offset = this.textsAt + i * 9, [x, y, scale] = frame.subarray(offset, offset + 3);
      const content = this.text(frame, offset + 3, 24), key = `${x},${y},${scale},${content}`;
      if (this.shown[i] === key) continue;
      this.shown[i] = key;
      const node = this.texts[i];
      node.setAttribute('transform', `matrix(${decimal(scale)} 0 0 ${decimal(scale)} ${decimal(x)} ${decimal(y)})`);
      node.textContent = content;
    }
    this.header = [0, 1, 2, 3].map(i => this.text(frame, this.headerAt + 2 * i, 8));
  }
  // An extended frame, as ExtendedDrawing.hpp applies it on the device.
  applyExtended(frame) {
    const q10 = word => String(word / 1024);
    if (this.counted) {
      let active = 0;
      for (let i = 0; i < this.paths.length; ++i) active += integer(frame[i * this.stride + 1], 2, this.points, 'active path points');
      if (active > 256) throw new Error('Counted paths draw at most 256 points in all');
    }
    // Every selector is checked before any glyph changes.
    for (let i = 0; i < this.glyphCount; ++i) integer(frame[this.glyphsAt + i], 0, this.glyphDefinitions - 1, 'glyph selector');
    for (let i = 0; i < this.glyphCount; ++i) {
      const selected = frame[this.glyphsAt + i];
      if (this.glyphApplied[i] === selected) continue;
      for (let part = 0; part < 2; ++part)
        this.nodes[this.glyphStart + 2 * i + part].setAttribute('d', this.glyphOutlines[2 * selected + part]);
      this.glyphApplied[i] = selected;
    }
    for (let path = 0; path < this.paths.length; path++) {
      const offset = path * this.stride, key = frame[offset];
      if (this.keys[path] === key) continue;
      const count = this.counted ? frame[offset + 1] : this.points, first = offset + (this.counted ? 2 : 1);
      const pair = i => `${q10(frame[first + 2 * i])} ${q10(frame[first + 2 * i + 1])}`;
      let outline;
      if (this.quadratic) {
        const pieces = [], commands = integer(frame[offset + 1], 2, this.commands, 'quadratic command count');
        for (let i = 0; i < commands; ++i) {
          const at = offset + 2 + 5 * i, verb = frame[at], end = `${q10(frame[at + 3])} ${q10(frame[at + 4])}`;
          if (i === 0 ? verb !== 1 : verb !== 2 && verb !== 3) throw new Error('Invalid quadratic path command');
          pieces.push(verb === 3 ? `Q${q10(frame[at + 1])} ${q10(frame[at + 2])} ${end}` : `${verb === 1 ? 'M' : 'L'}${end}`);
        }
        outline = pieces.join(' ');
      } else if (this.cubic) outline = `M${pair(0)} C${pair(1)} ${pair(2)} ${pair(3)}`;
      else if ((this.segmentPaths >>> path) & 1) outline = Array.from({length: count - 1}, (_, i) => `M${pair(i)} L${pair(i + 1)}`).join(' ');
      else outline = Array.from({length: count}, (_, i) => `${i ? 'L' : 'M'}${pair(i)}`).join(' ') +
        ((this.openPaths >>> path) & 1 ? '' : ' Z');
      this.paths[path].setAttribute('d', outline);
      this.keys[path] = key;
    }
    for (let i = 0; i < this.nodes.length; i++) {
      const offset = this.nodesAt + i * this.nodeWords;
      const words = frame.subarray(offset, offset + this.nodeWords), key = words.join();
      if (this.applied[i] === key) continue;
      this.applied[i] = key;
      let a, b, c, d, x, y, shade, paint;
      if (this.affine) [a, b, c, d, x, y, shade, paint] = words;
      else {
        let scale, cos, sin;
        [x, y, scale, cos, sin, shade, paint] = words;
        a = floorQ10(scale * cos); b = floorQ10(scale * sin); c = -b; d = a;
      }
      const node = this.nodes[i];
      if (paint === 6) {  // hidden (draw::conceal)
        this.concealed[i] = true;
        node.setAttribute('visibility', 'hidden');
        continue;
      }
      if (this.concealed[i]) {
        if (this.authoredVisibility[i] === null) node.removeAttribute('visibility');
        else node.setAttribute('visibility', this.authoredVisibility[i]);
        this.concealed[i] = false;
      }
      // The device transforms geometry and strokes it at its authored width.
      if (this.affine) node.setAttribute('vector-effect', 'non-scaling-stroke');
      const number = this.affine ? q10 : decimal;
      node.setAttribute('transform', `matrix(${number(a)} ${number(b)} ${number(c)} ${number(d)} ${number(x)} ${number(y)})`);
      if (this.rgba && paint >= 3) {
        const packed = shade >>> 0, alpha = String((packed >>> 24) / 255);
        const color = '#' + [packed & 255, (packed >>> 8) & 255, (packed >>> 16) & 255]
          .map(value => value.toString(16).padStart(2, '0')).join('');
        if (paint !== 5 && this.strokeable[i]) { node.setAttribute('stroke', color); node.setAttribute('stroke-opacity', alpha); }
        if (paint !== 3 && this.fillable[i]) { node.setAttribute('fill', color); node.setAttribute('fill-opacity', alpha); }
      } else if (paint) {
        const entry = this.palette[shade];
        node.setAttribute('stroke', entry.stroke);
        node.setAttribute('stroke-width', String(entry.width));
        if (paint === 2 && this.fillable[i]) node.setAttribute('fill', entry.fill);
      }
    }
    for (let i = 0; i < this.texts.length; i++) {
      const offset = this.textsAt + i * 9, [x, y, scale] = frame.subarray(offset, offset + 3);
      const content = this.text(frame, offset + 3, 24), key = `${x},${y},${scale},${content}`;
      if (this.shown[i] === key) continue;
      this.shown[i] = key;
      const node = this.texts[i];
      node.setAttribute('transform', `matrix(${decimal(scale)} 0 0 ${decimal(scale)} ${decimal(x)} ${decimal(y)})`);
      node.textContent = content;
    }
    this.header = [0, 1, 2, 3].map(i => this.text(frame, this.headerAt + 2 * i, 8));
  }
  svg() {
    const artwork = new XMLSerializer().serializeToString(this.root);
    if (!this.affine) return artwork;
    // Affine artwork draws in its own 480 x 220 image, so non-scaling strokes keep their
    // width under node matrices while the screen still scales the whole image.
    const image = `<svg xmlns="${SVG}" width="480" height="220" viewBox="0 0 480 220">${artwork}</svg>`;
    return `<image data-opxy-display="cpp" width="480" height="220" href="data:image/svg+xml,${encodeURIComponent(image)}"/>`;
  }
}
