import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {PreviewEngine} from '../sdk/browser/engine.mjs';

const mode=process.argv[3];
const enabled=Number(mode!=='legacy'), strike=mode==='v2';
const engine=new PreviewEngine(new WebAssembly.Module(readFileSync(process.argv[2])),44100,Array(8).fill(0));
const state=v=>new Uint32Array(engine.api.memory.buffer,v.state,4);
assert.equal(typeof engine.api.opxy_note,mode==='v2'||mode==='v1' ? 'function' : 'undefined',
             'A synth preview exports the strike hook; older export sets may omit it');
engine.noteOff(60); // No active gate.
engine.noteOn(60,0.25);
const v=engine.voices.find(v=>v.active);
const mixed=new Float32Array(512);
engine.render(mixed);
assert.equal(v.output[0],strike ? 32 << 16 : 1000,'start receives the rounded strike before rendering');
assert.equal(mixed[511],Math.fround(v.output[0]*engine.auditionGain*0.25),
             strike ? 'gain uses the unrounded velocity once' : 'gain is unchanged for a module without the hook');
engine.noteOff(60); engine.noteOff(60);
assert.equal(state(v)[2],enabled,'one callback per gate closure');
assert.equal(v.releasing,true);
assert.equal(v.active,true,'release retains the audition tail');
engine.noteOn(60,0.001);
assert.equal(new Uint8Array(engine.api.memory.buffer,v.state,4)[3],Number(strike),'soft retrigger gets velocity one');
assert.equal(state(v)[1],2,'same-note retrigger calls start');
assert.equal(state(v)[2],enabled,'retrigger does not synthesize release');
engine.noteOff(60);
assert.equal(state(v)[2],2*enabled);
engine.render(new Float32Array(8192));
assert.equal(v.active,false);
assert.equal(state(v)[3],1,'tail completion destroys');
engine.noteOn(60,1);
engine.render(new Float32Array(engine.blockFrames));
assert.equal(v.output[0],strike ? 127 << 16 : 1000,'full velocity reaches the kernel');
for(let note=61;note<=68;++note) engine.noteOn(note);
assert.equal(v.note,68,'oldest audition voice is stolen');
assert.equal(state(v)[2],0,'steal initializes the new owner without release');
engine.render(new Float32Array(engine.blockFrames));
assert.equal(v.output[0],strike ? 102 << 16 : 1000,'replacement receives its own default strike');
engine.noteOff(60);
assert.equal(state(v)[2],0,'stale note-off cannot release the replacement');
engine.noteOff(68); assert.equal(state(v)[2],enabled);
engine.panic(); assert.equal(state(v)[3],1);
assert.ok(engine.voices.every(v=>!v.active));
// Each voice keeps its own strike until its start consumes it.
engine.noteOn(60,0.25);
engine.noteOn(62,0.5);
engine.render(new Float32Array(engine.blockFrames));
assert.equal(engine.voices[0].output[0],strike ? 32 << 16 : 1000,'first voice keeps its own strike');
assert.equal(engine.voices[1].output[0],strike ? 64 << 16 : 1000,'second voice keeps its own strike');
engine.panic();
assert.ok(engine.voices.every(v=>!v.active));
if (strike) {
  // Raw ABI calls: each primer belongs to one voice and one start, even without initialize.
  const api=engine.api, other=engine.voices[1];
  const start=voice=>{
    api.opxy_start(voice.state);
    api.opxy_render(voice.state,voice.outputAddress,engine.parameterAddress,voice.pitchAddress);
    return voice.output[0];
  };
  api.opxy_initialize(v.state);
  api.opxy_initialize(other.state);
  assert.equal(start(v),127 << 16,'older runner starts at full velocity');
  api.opxy_note(v.state,0);
  api.opxy_note(other.state,200);
  assert.equal(start(v),1 << 16,'minimum raw strike');
  assert.equal(start(other),127 << 16,'maximum raw strike');
  assert.equal(start(v),127 << 16,'unprimed retrigger cannot inherit an earlier strike');
  api.opxy_note(v.state,31);
  api.opxy_note(v.state,73);
  assert.equal(start(v),73 << 16,'only the latest strike reaches the hook');
  api.opxy_note(v.state,20);
  api.opxy_destroy(v.state);
  api.opxy_initialize(v.state);
  assert.equal(start(v),127 << 16,'a fresh voice cannot inherit a pending strike');
}
console.log(`PASS ${mode}: strike, gain, release, tail, retrigger, steal and stale note-off`);
