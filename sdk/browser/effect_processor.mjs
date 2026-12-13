import { EffectEngine } from './effect_engine.mjs';

export class EffectProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const { module, parameters, busDb, tempo } = options.processorOptions;
    this.engine = EffectEngine.fromModule(module, sampleRate);
    this.engine.setParameters(parameters);
    if (busDb !== undefined) this.engine.setBusLevel(busDb);
    if (tempo !== undefined) this.engine.setTempo(tempo);
    this.dry = this.engine.dryLevel();
    this.port.onmessage = ({ data }) => {
      try {
        if (data.type === 'parameters') this.engine.setParameters(data.value);
        if (data.type === 'bus') this.engine.setBusLevel(data.value);
        if (data.type === 'tempo') this.engine.setTempo(data.value);
        if (data.type === 'reset') this.engine.reset();
        if (data.type === 'audioSnapshot') this.port.postMessage({audioSnapshot: data.id,
          snapshot: this.engine.takeAudio()});
        const dry = this.engine.dryLevel();
        if (dry !== this.dry) { this.dry = dry; this.port.postMessage({ dry }); }
      } catch (error) { this.port.postMessage({ error: error.message }); }
    };
    this.port.postMessage({ ready: true, backend: 'cpp-wasm', sampleRate,
      blockFrames: this.engine.blockFrames, stateBytes: this.engine.stateBytes, dry: this.dry });
  }
  process(inputs, outputs) {
    const out = outputs[0];
    if (out?.length) {
      // No connection is silence; a mono input feeds both channels. Output is always stereo.
      const input = inputs[0];
      this.engine.process(input?.[0] || null, input?.[1] || null, out[0], out[1] || out[0]);
    }
    return true;
  }
}
