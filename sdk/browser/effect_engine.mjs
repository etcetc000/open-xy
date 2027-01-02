// Host audition only. The WASM effect owns sound; this runner owns the float/Q31 conversion
// at the send bus, the fixed 64-frame block latency and the audio snapshot scratch.
import { BUS_DB_RANGE, DEFAULT_BPM, DEFAULT_BUS_DB, EFFECT_BLOCK_FRAMES, TEMPO_RANGE, busScale } from './send.mjs';

function bounded(value, low, high, name) {
  if (!Number.isInteger(value) || value < low || value > high) throw new Error(`Invalid ${name}`);
  return value;
}

const Q31_MIN = -(2 ** 31), Q31_MAX = 2 ** 31 - 1;

export class EffectEngine {
  static fromModule(module, sampleRate) {
    if (!(module instanceof WebAssembly.Module)) throw new Error('A compiled preview module is required');
    if (WebAssembly.Module.imports(module).length) throw new Error('Preview modules must be self-contained');
    return new EffectEngine(new WebAssembly.Instance(module).exports, sampleRate);
  }

  constructor(api, sampleRate) {
    this.api = api;
    if (api.opxy_effect_abi() !== 1) throw new Error('Unsupported effect ABI');
    this.sampleRate = bounded(api.opxy_effect_sample_rate(), 8000, 192000, 'effect sample rate');
    if (sampleRate !== this.sampleRate) throw new Error(`Effect requires ${this.sampleRate} Hz`);
    if (api.opxy_effect_block_frames() !== EFFECT_BLOCK_FRAMES) throw new Error(`Effects run ${EFFECT_BLOCK_FRAMES}-frame blocks`);
    this.blockFrames = EFFECT_BLOCK_FRAMES;
    const memory = api.memory.buffer;
    this.stateBytes = bounded(api.opxy_effect_state_bytes(), 1, 476, 'effect state size');
    const alignment = bounded(api.opxy_effect_state_alignment(), 1, 4, 'effect alignment');
    if (alignment & (alignment - 1)) throw new Error('Effect alignment must be a power of two');
    this.parameterCount = bounded(api.opxy_effect_parameter_count(), 1, 12, 'parameter count');
    this.dryKind = bounded(api.opxy_effect_dry_kind(), 0, 2, 'dry kind');
    this.dryValue = api.opxy_effect_dry_value() | 0;
    if (this.dryKind === 2) bounded(this.dryValue, 0, this.parameterCount - 1, 'dry control index');
    this.audioWords = bounded(api.opxy_audio_words?.() ?? 0, 0, 256, 'audio snapshot words');
    this.audioCapacity = this.audioWords ? bounded(api.opxy_audio_capacity?.() ?? 16, 16, 256, 'audio snapshot capacity') : 0;
    if (this.audioWords && (![16, 256].includes(this.audioCapacity) || this.audioWords > this.audioCapacity))
      throw new Error('Invalid audio snapshot capacity');
    const view = (address, count, name) => {
      address = Number(address);
      if (!Number.isInteger(address) || address <= 0 || address % 4 || address + count * 4 > memory.byteLength)
        throw new Error(`Invalid ${name} address`);
      return new Int32Array(memory, address, count);
    };
    this.left = view(api.opxy_effect_left(), this.blockFrames, 'left buffer');
    this.right = view(api.opxy_effect_right(), this.blockFrames, 'right buffer');
    this.parameters = view(api.opxy_effect_parameters(), 12, 'parameter');
    this.audioAddress = 0;
    if (this.audioWords) {
      const heap = bounded(Number(api.__heap_base.value), 0, memory.byteLength, 'heap base');
      this.audioAddress = Math.ceil(heap / 4) * 4;
      if (this.audioAddress + this.audioCapacity * 4 > memory.byteLength) throw new Error('Preview memory budget exceeded');
      this.audioSnapshot = new Uint32Array(memory, this.audioAddress, this.audioCapacity);
    }
    this.heldLeft = new Float32Array(this.blockFrames);
    this.heldRight = new Float32Array(this.blockFrames);
    this.cursor = 0;
    this.bpmX10 = Math.round(DEFAULT_BPM * 10);
    this.setBusLevel(DEFAULT_BUS_DB);
    api.opxy_effect_load();
  }

  setParameters(words) {
    if (!Array.isArray(words) || words.length !== this.parameterCount ||
        words.some(v => !Number.isInteger(v) || v < Q31_MIN || v > Q31_MAX)) {
      throw new Error('Expected the effect\'s parameter words');
    }
    this.parameters.set(words);
  }

  setBusLevel(db) {
    if (!Number.isFinite(db) || db < BUS_DB_RANGE[0] || db > BUS_DB_RANGE[1]) throw new Error('Invalid bus level');
    this.toQ31 = busScale(db);
    this.fromQ31 = 1 / this.toQ31;
  }

  setTempo(bpm) {
    if (!Number.isFinite(bpm) || bpm < TEMPO_RANGE[0] || bpm > TEMPO_RANGE[1]) throw new Error('Invalid tempo');
    this.bpmX10 = Math.round(bpm * 10);
  }

  // Re-initializes the effect; its buffer and the held block are not cleared by Reset.
  reset() { this.api.opxy_effect_reset(); }

  // The share of the input the effect passes through, 0..1, from its Dry control, fixed level or neither.
  dryLevel() {
    if (this.dryKind === 0) return 1;
    const word = this.dryKind === 1 ? this.dryValue : this.parameters[this.dryValue];
    return Math.min(1, Math.max(0, word / 0x7fffffff));
  }

  // The audio snapshot an effect's screen reads, taken between audio quanta, never by process.
  takeAudio() {
    if (!this.audioWords) return null;
    const count = this.api.opxy_take_audio(0, this.audioAddress);
    if (count !== this.audioWords) throw new Error('Invalid audio snapshot');
    return {count, words: Array.from(this.audioSnapshot), sequence: this.api.opxy_audio_sequence(0)};
  }

  // Input is absent (null), mono (no right) or stereo. The output trails it by one block.
  // No allocation, messages or memory growth here.
  process(inLeft, inRight, outLeft, outRight) {
    const n = outLeft.length;
    if (outRight.length !== n) throw new Error('Equal left and right output buffers are required');
    if (inLeft && inLeft.length !== n || inRight && inRight.length !== n)
      throw new Error('Input and output buffers must be equal length');
    const right = inRight || inLeft;
    const toQ31 = this.toQ31;
    for (let i = 0; i < n; ++i) {
      const c = this.cursor;
      outLeft[i] = this.heldLeft[c];
      outRight[i] = this.heldRight[c];
      this.left[c] = inLeft ? Math.min(Q31_MAX, Math.max(Q31_MIN, Math.round(inLeft[i] * toQ31))) : 0;
      this.right[c] = right ? Math.min(Q31_MAX, Math.max(Q31_MIN, Math.round(right[i] * toQ31))) : 0;
      if (++this.cursor === this.blockFrames) {
        this.cursor = 0;
        this.api.opxy_effect_process(this.bpmX10);
        for (let j = 0; j < this.blockFrames; ++j) {
          this.heldLeft[j] = this.left[j] * this.fromQ31;
          this.heldRight[j] = this.right[j] * this.fromQ31;
        }
      }
    }
  }
}
