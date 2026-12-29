// Host audition only. The WASM kernel owns sound; this runner owns eight voices,
// pitch buffers, a simple audition gate and mixing. No stock FX emulation.
function bounded(value, low, high, name) {
  if (!Number.isInteger(value) || value < low || value > high) throw new Error(`Invalid ${name}`);
  return value;
}

const GLIDE_FRAMES = 16;
const GLIDE_SNAP_SEMITONES = 0.001; // 0.1 cent

class AutoPortamento {
  constructor(slot, sampleRate) {
    this.slot = slot;
    this.sampleRate = sampleRate;
    this.a4Increment = 440 / sampleRate * 0x100000000;
    this.held = new Uint8Array(128);
    this.priority = 2;
    this.clear();
    this.amount = 0;
    this.retention = 0;
  }

  clear() {
    this.heldCount = 0;
    this.voice = null;
  }

  setAmount(amount) {
    if (amount === this.amount) return;
    this.amount = amount;
    if (amount !== 0) {
      const x = amount / 0x7fffffff;
      this.retention = Math.exp(-GLIDE_FRAMES / (this.sampleRate * 0.66 * x * x));
    }
  }

  increment(note) {
    return this.a4Increment * 2 ** ((note - 69) / 12);
  }

  remove(note) {
    for (let i = this.heldCount - 1; i >= 0; --i) {
      if (this.held[i] !== note) continue;
      this.held.copyWithin(i, i + 1, this.heldCount);
      --this.heldCount;
      return true;
    }
    return false;
  }

  winner() {
    let note = this.held[this.heldCount - 1];
    if (this.priority >= 2) return note;
    for (let i = 0; i < this.heldCount - 1; ++i) {
      note = this.priority === 0 ? Math.max(note, this.held[i]) : Math.min(note, this.held[i]);
    }
    return note;
  }

  hold(note) {
    this.remove(note);
    this.held[this.heldCount++] = note;
    if (!this.voice) return false;
    this.retarget(this.winner());
    return true;
  }

  // Only the last key-up closes the gate. An older held key becomes the
  // target on the same voice, without starting either envelope again.
  release(note) {
    if (!this.remove(note)) return false;
    if (this.heldCount) {
      this.retarget(this.winner());
      return false;
    }
    this.voice = null;
    return true;
  }

  retarget(note) {
    const voice = this.voice;
    if (voice.note === note) return;
    voice.note = note;
    voice.glide.target = this.increment(note);
  }

  start(voice, note) {
    this.voice = voice;
    voice.glide.target = this.increment(note);
    this.snap(voice, note);
  }

  snap(voice, note, frame = 0) {
    const glide = voice.glide;
    glide.note = note;
    glide.increment = glide.target;
    glide.remaining = 0;
    glide.varying = frame !== 0;
    voice.pitch.fill(Math.round(glide.increment), frame);
  }

  fillPitch(voice) {
    const {glide, note, pitch} = voice;
    if (!glide.remaining && glide.note === note && !glide.varying) return;
    if (this.amount === 0) {
      this.snap(voice, note);
      return;
    }
    // Keep the cadence across kernel blocks. note/increment are the upcoming
    // segment endpoint; remaining counts samples not yet written toward it.
    // Only a moving voice uses a power, at most once per 16 samples.
    for (let frame = 0; frame < pitch.length;) {
      if (!glide.remaining) {
        const distance = glide.note - note;
        if (Math.abs(distance) < GLIDE_SNAP_SEMITONES) {
          this.snap(voice, note, frame);
          return;
        }
        const error = distance * this.retention;
        const nextNote = Math.abs(error) < GLIDE_SNAP_SEMITONES ? note : note + error;
        const nextIncrement = nextNote === note ? glide.target : this.increment(nextNote);
        glide.step = (nextIncrement - glide.increment) / GLIDE_FRAMES;
        glide.remaining = GLIDE_FRAMES;
        glide.note = nextNote;
        glide.increment = nextIncrement;
      }
      const frames = Math.min(glide.remaining, pitch.length - frame);
      const step = glide.step;
      const first = glide.increment - glide.remaining * step;
      for (let i = 0; i < frames; ++i) pitch[frame + i] = Math.round(first + i * step);
      frame += frames;
      glide.remaining -= frames;
    }
    glide.varying = true;
  }
}

export class PreviewEngine {
  constructor(module, sampleRate, parameters) {
    if (!(module instanceof WebAssembly.Module)) throw new Error('A compiled preview module is required');
    if (WebAssembly.Module.imports(module).length) throw new Error('Preview modules must be self-contained');
    this.api = new WebAssembly.Instance(module).exports;
    const api = this.api;
    if (api.opxy_preview_abi() !== 1) throw new Error('Unsupported preview ABI');
    this.sampleRate = bounded(api.opxy_sample_rate(), 8000, 192000, 'kernel sample rate');
    if (sampleRate !== this.sampleRate) throw new Error(`Kernel requires ${this.sampleRate} Hz`);
    this.frameId = 0;
    this.frameOffset = 0;
    this.blockFrames = bounded(api.opxy_block_frames(), 1, 256, 'block length');
    // Older ABI-1 modules are mono. Stereo output is opt-in per module.
    this.outputChannels = bounded(api.opxy_output_channels?.() ?? 1, 1, 2, 'output channels');
    // A synth's audio snapshots for its screen (audioTransport): 16 words, or 256 with
    // the wide input (docs/display.md#audio-snapshots). Other modules have none.
    this.audioWords = bounded(api.opxy_audio_words?.() ?? 0, 0, 256, 'audio snapshot words');
    this.audioCapacity = this.audioWords ? bounded(api.opxy_audio_capacity?.() ?? 16, 16, 256, 'audio snapshot capacity') : 0;
    if (this.audioWords && (![16, 256].includes(this.audioCapacity) || this.audioWords > this.audioCapacity))
      throw new Error('Invalid audio snapshot capacity');
    // A display reading stock's levels (outputLevels, extension bit 8) gets this preview's own
    // output peak in their place: the largest sample since the screen last took it.
    this.levels = Boolean((api.opxy_display_extension?.() ?? 0) & 8);
    this.peakLeft = 0; this.peakRight = 0;
    this.stateBytes = bounded(api.opxy_state_bytes(), 4, api.memory.buffer.byteLength, 'voice state size');
    // Eight words, or sixteen for a synth with a Shift row (SDK 1.13): its controls, then the row.
    this.parameterCount = bounded(api.opxy_parameter_count(), 1, 16, 'parameter count');
    this.autoPortamento = null;
    if (!api.opxy_drum_defaults && api.opxy_auto_portamento_slot !== undefined) {
      // Slots 1..8 name the normal controls; 9..16 the Shift row words after them.
      // The parameter vector is contiguous, so both index the amount at slot - 1.
      const slot = bounded(api.opxy_auto_portamento_slot(), 1, Math.min(16, this.parameterCount),
                           'auto portamento slot');
      this.autoPortamento = new AutoPortamento(slot - 1, sampleRate);
    }
    const alignment = bounded(api.opxy_state_alignment(), 4, 64, 'voice alignment');
    if (alignment & (alignment - 1)) throw new Error('Voice alignment must be a power of two');
    const voiceCount = bounded(api.opxy_voice_capacity(), 1, 8, 'audition voice count');
    const peak = bounded(api.opxy_output_peak_q31(), 1, 0x7fffffff, 'kernel headroom');
    this.auditionGain = 0.1 / peak;
    const memory = api.memory.buffer;
    let next = bounded(Number(api.__heap_base.value), 0, memory.byteLength, 'heap base');
    const allocate = (bytes, align = 4) => {
      const address = Math.ceil(next / align) * align;
      next = address + bytes;
      if (next > memory.byteLength) throw new Error('Preview memory budget exceeded');
      return address;
    };
    this.parameterAddress = allocate(this.parameterCount * 4);
    this.parameters = new Int32Array(memory, this.parameterAddress, this.parameterCount);
    this.audioAddress = this.audioWords ? allocate(this.audioCapacity * 4) : 0;
    this.audioSnapshot = this.audioWords ? new Uint32Array(memory, this.audioAddress, this.audioCapacity) : null;
    this.voices = Array.from({ length: voiceCount }, (_, index) => {
      const state = bounded(api.opxy_voice_state(index), 1, Number(api.__heap_base.value) - this.stateBytes,
                            'voice address');
      if (state % alignment) throw new Error('Misaligned voice state');
      const pitchAddress = allocate(this.blockFrames * 4);
      const outputAddress = allocate(this.blockFrames * this.outputChannels * 4);
      api.opxy_initialize(state);
      const voice = { state, pitchAddress, outputAddress,
        pitch: new Uint32Array(memory, pitchAddress, this.blockFrames),
        output: new Int32Array(memory, outputAddress, this.blockFrames * this.outputChannels),
        active: false, note: 0, age: 0, velocity: 0, amplitude: 0, releasing: false,
        cursor: this.blockFrames };
      if (this.autoPortamento) {
        voice.glide = {note: 0, increment: 0, target: 0, step: 0, remaining: 0, varying: false};
      }
      return voice;
    });
    for (let i = 0; i < voiceCount; ++i) for (let j = 0; j < i; ++j) {
      if (Math.abs(this.voices[i].state - this.voices[j].state) < this.stateBytes) {
        throw new Error('Overlapping voice state');
      }
    }
    this.clock = 0;
    this.attackStep = 1 / (sampleRate * 0.005);
    this.releaseStep = 1 / (sampleRate * 0.12);
    this.setParameters(parameters);
  }

  setParameters(values) {
    if (!Array.isArray(values) || values.length !== this.parameterCount ||
        values.some(v => !Number.isInteger(v) || v < 0 || v > 0x7fffffff)) {
      throw new Error('Expected the defined nonnegative Q31 parameter words');
    }
    this.parameters.set(values);
    const auto = this.autoPortamento;
    // The amount is the slot's parameter word: a normal control, or its Shift row word.
    if (auto) {
      auto.setAmount(this.parameters[auto.slot]);
      if (this.api.opxy_note_priority) auto.priority = this.api.opxy_note_priority(this.parameterAddress);
    }
    // A partially consumed kernel block finishes before new controls apply.
    // At 44.1 kHz the bound is 63 samples (1.43 ms); never restart voice phase.
  }

  // The audio snapshot a synth's screen reads, taken between audio quanta by the
  // worklet's message handler, never by render. reset asks the producer to restart
  // its accumulation (audioReset); target says which part, for mixed snapshots.
  takeAudio(track = 0, reset = false, target = 1) {
    if (typeof reset !== 'boolean') throw new Error('Invalid audio reset request');
    bounded(track, 0, 7, 'audio track');
    if (reset) bounded(target, 1, 0xffffffff, 'audio reset target');
    if (!this.audioWords) return null;
    if (reset) this.api.opxy_audio_reset?.(track, target);
    const count = this.api.opxy_take_audio(track, this.audioAddress);
    if (count !== this.audioWords) throw new Error('Invalid audio snapshot');
    const snapshot = {count, words: Array.from(this.audioSnapshot)};
    if (!this.api.opxy_audio_sequence) return snapshot;
    return {...snapshot, sequence: this.api.opxy_audio_sequence(track), requested: this.api.opxy_audio_requested(track),
            applied: this.api.opxy_audio_applied(track), resetSupported: this.api.opxy_audio_reset_supported()};
  }

  // A drum kit's previewed model; synth previews ignore it.
  setModel(model) {
    if (!Number.isInteger(model) || model < 0 || model > 127) throw new Error('Invalid drum model');
    if (this.api.opxy_preview_model) this.api.opxy_preview_model(model);
  }
  noteOn(note, velocity = 0.8) {
    if (!Number.isInteger(note) || note < 0 || note > 127 ||
        !Number.isFinite(velocity) || velocity <= 0 || velocity > 1) return false;
    const auto = this.autoPortamento;
    if (auto?.hold(note)) return true;
    let voice = this.voices.find(v => v.active && v.note === note) || this.voices.find(v => !v.active);
    if (!voice) voice = this.voices.reduce((a, b) => a.age < b.age ? a : b);
    if (!voice.active || voice.note !== note) {
      this.api.opxy_destroy(voice.state);
      this.api.opxy_initialize(voice.state);
    }
    this.api.opxy_start(voice.state);
    if (auto) auto.start(voice, note);
    else voice.pitch.fill(Math.round(440 * 2 ** ((note - 69) / 12) / this.sampleRate * 0x100000000));
    voice.active = true; voice.note = note; voice.age = ++this.clock;
    voice.velocity = velocity; voice.amplitude = 0; voice.releasing = false;
    voice.cursor = this.blockFrames;
    return true;
  }
  noteOff(note) {
    const auto = this.autoPortamento;
    if (auto && !auto.release(note)) return;
    for (const voice of this.voices) if (voice.active && voice.note === note && !voice.releasing) {
      // ABI-1 modules made before the opt-in release extension omit this export.
      this.api.opxy_release?.(voice.state);
      voice.releasing = true;
    }
  }
  panic() {
    this.autoPortamento?.clear();
    for (const voice of this.voices) {
      if (voice.active) this.api.opxy_destroy(voice.state);
      voice.active = false;
    }
  }

  render(output, right) {
    if (this.outputChannels === 2 && (!right || right.length !== output.length)) {
      throw new Error('Stereo preview requires equal left and right output buffers');
    }
    // No typed-array creation, memory growth or messages here. Each voice
    // retains its partial block across arbitrary host quanta; an AUTO glide
    // updates its pitch once per 16-sample segment.
    for (let i = 0; i < output.length; ++i) {
      // A block belongs to the track. All voices share its ID, even across partial renders.
      if (this.api.opxy_audio_frame && this.frameOffset === 0) this.api.opxy_audio_frame(this.frameId);
      if (++this.frameOffset === this.blockFrames) {
        this.frameId = (this.frameId + 1) >>> 0;
        this.frameOffset = 0;
      }
      let sample = 0, sampleRight = 0;
      for (let j = 0; j < this.voices.length; ++j) {
        const voice = this.voices[j];
        if (!voice.active) continue;
        voice.amplitude = voice.releasing ? Math.max(0, voice.amplitude - this.releaseStep)
                                          : Math.min(1, voice.amplitude + this.attackStep);
        if (voice.releasing && voice.amplitude === 0) {
          this.api.opxy_destroy(voice.state);
          voice.active = false; continue;
        }
        if (voice.cursor === this.blockFrames) {
          this.autoPortamento?.fillPitch(voice);
          this.api.opxy_render(voice.state, voice.outputAddress, this.parameterAddress, voice.pitchAddress);
          voice.cursor = 0;
        }
        // Compiled headroom determines audition normalization, peak 0.1/voice.
        const at = voice.cursor++ * this.outputChannels;
        sample += voice.output[at] * this.auditionGain * voice.amplitude * voice.velocity;
        if (this.outputChannels === 2) {
          sampleRight += voice.output[at + 1] * this.auditionGain * voice.amplitude * voice.velocity;
        }
      }
      output[i] = sample;
      if (right) right[i] = this.outputChannels === 2 ? sampleRight : sample;
      if (this.levels) {
        this.peakLeft = Math.max(this.peakLeft, Math.abs(sample));
        this.peakRight = Math.max(this.peakRight, Math.abs(this.outputChannels === 2 ? sampleRight : sample));
      }
    }
  }

  // The output levels a display with outputLevels reads in a preview, as Q31 words, taken
  // between audio quanta like takeAudio; null for other modules. The preview has no input.
  takeLevels() {
    if (!this.levels) return null;
    const q31 = peak => Math.round(Math.min(1, peak) * 0x7fffffff);
    const levels = {outputLeft: q31(this.peakLeft), outputRight: q31(this.peakRight), input: 0};
    this.peakLeft = this.peakRight = 0;
    return levels;
  }
}
