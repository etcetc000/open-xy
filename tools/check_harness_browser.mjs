// Optional real-browser check. Attach only to a dedicated local test Chrome.
// Chrome: --headless=new --remote-debugging-port=9226 --user-data-dir=<private test profile>
// Start tools/serve_harness.py first. No npm dependencies (Node 22+).
import assert from 'node:assert/strict';
import { mkdirSync, writeFileSync, readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { resolve } from 'node:path';
import { createControls } from '../sdk/browser/controls.mjs';

function port(name, fallback) {
  const value = Number(process.env[name] || fallback);
  assert.ok(Number.isInteger(value) && value > 0 && value <= 65535, `Invalid ${name}`);
  return value;
}
const endpoint = `http://127.0.0.1:${port('OPXY_CHROME_PORT', 9226)}`;
const preview = `http://127.0.0.1:${port('OPXY_PREVIEW_PORT', 8917)}`;
const manifest = await (await fetch(preview + '/preview/manifest.json')).json();
// Expectations come from the served definition; nothing here names a machine.
const engineId = manifest.engine;
const controls = createControls(structuredClone(manifest.definition));
const custom = manifest.kind === 'cpp-browser-custom-preview';
const controlId = (id, i) => custom ? `custom-control-${i}` : id;
const first = controls.parameters[0];
const firstId = controlId(first.id, 0);
// A send effect, when the server was started with --effect (without, it answers 204): its
// controls, from its served definition, and its Dry control, from its machine.json.
const effectResponse = await fetch(preview + '/effect/manifest.json');
const effectManifest = effectResponse.status === 200 ? await effectResponse.json() : null;
const effectControls = effectManifest && createControls(structuredClone(effectManifest.definition), { kind: 'effect' });
const dryControl = effectManifest && JSON.parse(readFileSync(resolve(effectManifest.root, 'machine.json'), 'utf8')).dryParameter;
const shown = id => evaluate(`document.getElementById(${JSON.stringify('value-' + id)}).textContent`);
const target = await (await fetch(`${endpoint}/json/new?about:blank`, { method: 'PUT' })).json();
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
let sequence = 0;
const pending = new Map(), errors = [];
socket.onmessage = ({ data }) => {
  const message = JSON.parse(data);
  if (message.id) {
    const waiter = pending.get(message.id);
    pending.delete(message.id);
    clearTimeout(waiter.timer);
    if (message.error) waiter.reject(new Error(JSON.stringify(message.error))); else waiter.resolve(message.result);
  } else if (message.method === 'Fetch.requestPaused') {
    // A broken effect: its engine never arrives.
    command('Fetch.failRequest', { requestId: message.params.requestId, errorReason: 'Failed' }).catch(() => {});
  } else if (message.method === 'Runtime.exceptionThrown' || message.method === 'Log.entryAdded' && message.params.entry.level === 'error') errors.push(message);
};
function command(method, params = {}) {
  return new Promise((resolve, reject) => {
    const id = ++sequence;
    const timer = setTimeout(() => { pending.delete(id); reject(new Error(`Timeout: ${method}`)); }, 10000);
    pending.set(id, { resolve, reject, timer }); socket.send(JSON.stringify({ id, method, params }));
  });
}
async function evaluate(expression) {
  const result = await command('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
  if (result.exceptionDetails) throw new Error(JSON.stringify(result.exceptionDetails));
  return result.result.value;
}
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
// The loudest level the workbench's analyser shows over a run of polls, 50 ms apart.
async function loudestRms(polls) {
  let loudest = 0;
  for (let attempt = 0; attempt < polls; attempt++) {
    await delay(50);
    loudest = Math.max(loudest, await evaluate('machineLab.getStatus().rms'));
  }
  return loudest;
}
async function click(id) {
  const point = await evaluate(`(() => { const r = document.getElementById(${JSON.stringify(id)}).getBoundingClientRect(); return {x:r.x+r.width/2,y:r.y+r.height/2}; })()`);
  await command('Input.dispatchMouseEvent', { type: 'mousePressed', ...point, button: 'left', clickCount: 1 });
  await command('Input.dispatchMouseEvent', { type: 'mouseReleased', ...point, button: 'left', clickCount: 1 });
}
// Screenshots and SVG exports can be directed outside the checkout.
const screenshots = process.env.OPXY_REVIEW_DIR ? resolve(process.env.OPXY_REVIEW_DIR)
  : fileURLToPath(new URL(`../local/harness-review-${Date.now()}/`, import.meta.url));
mkdirSync(screenshots, { recursive: true });
try {
  await command('Runtime.enable'); await command('Log.enable'); await command('Page.enable');
  await command('Emulation.setDeviceMetricsOverride', { width: 1440, height: 1180, deviceScaleFactor: 1, mobile: false });
  await command('Page.navigate', { url: preview + '/' });
  for (let attempt = 0; attempt < 50; attempt++) {
    if (await evaluate('Boolean(window.machineLab?.getStatus().displayBackend)')) break;
    await delay(100);
  }
  assert.ok(await evaluate('Boolean(window.machineLab?.getStatus().displayBackend)'), JSON.stringify(errors));
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'off');
  assert.equal(await evaluate('document.getElementById("audio").textContent'), 'Mute');
  await click('audio');
  assert.equal(await evaluate('machineLab.getStatus().muted'), true);
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'off');
  await click('audio');
  assert.equal(await evaluate('machineLab.getStatus().muted'), false);
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'off');
  for (const [i, p] of controls.parameters.entries()) {
    assert.equal(await shown(controlId(p.id, i)), controls.displayValue(p.id, controls.defaults()));
  }
  assert.equal(await evaluate('document.getElementById("send-section").hidden'), !effectManifest);
  if (effectManifest) {
    // The Send section shows each of the effect's controls and its Shift row at their defaults.
    for (const p of [...effectControls.parameters.filter(p => !p.absent), ...effectControls.shift]) {
      assert.equal(await shown(`effect-${p.id}`), effectControls.displayValue(p.id, effectControls.defaults()));
    }
    assert.equal(await evaluate('document.getElementById("send-bus").value'), '-84');
    assert.equal(await evaluate('document.getElementById("send-amount").value'), '1');
    assert.equal(await evaluate('Boolean(document.getElementById("send-tempo"))'), Boolean(effectManifest.definition.resources?.transport));
    console.log('PASS: send section shows the effect controls, bus level -84 dB and send 1');
    // Synth / Send: Send draws the effect's own page, or a plain panel when it has none.
    const screen = () => evaluate('document.getElementById("screen").innerHTML');
    const ownPage = Boolean(effectManifest.definition.resources?.display);
    assert.equal(await evaluate('document.getElementById("screen-pages").hidden'), false);
    if (ownPage) {
      for (let attempt = 0; attempt < 50; attempt++) {
        if (await evaluate('Boolean(machineLab.getStatus().effectDisplayBackend)')) break;
        await delay(100);
      }
      assert.equal(await evaluate('machineLab.getStatus().effectDisplayBackend?.wasmSha256'), effectManifest.wasm_sha256);
    }
    const synthScreen = await screen();
    await click('page-send'); await delay(100);
    assert.equal(await evaluate('document.getElementById("page-send").getAttribute("aria-pressed")'), 'true');
    const sendScreen = await screen();
    assert.notEqual(sendScreen, synthScreen);
    assert.ok(await evaluate(`document.querySelector("#screen svg").getAttribute("aria-label").startsWith(${JSON.stringify(effectManifest.definition.name)})`));
    if (ownPage) {
      assert.ok(!sendScreen.includes('Build and load'), 'The effect page must draw');
      assert.equal(await evaluate('document.getElementById("graphics").disabled'), false);
      await evaluate('(() => { const g = document.getElementById("graphics"); g.value = "grayscale"; g.dispatchEvent(new Event("change")); })()');
      await delay(100);
      assert.match(await evaluate('document.getElementById("status").textContent'), /^Grayscale/);
      console.log('PASS: Send draws the effect page and Grayscale switches its artwork');
    } else {
      const text = await evaluate('document.querySelector("#screen svg").textContent');
      for (const p of effectControls.parameters.filter(p => !p.absent)) assert.ok(text.includes(p.label), `Plain panel lacks ${p.label}`);
      assert.ok(text.includes("Not the device's FX page"));
      assert.equal(await evaluate('document.getElementById("graphics").disabled'), true);
      console.log('PASS: Send lists the controls of an effect without a page');
    }
    // Export screen SVG exports the page in front.
    await command('Browser.setDownloadBehavior', { behavior: 'allow', downloadPath: screenshots });
    const effectSvg = `${screenshots}/${effectManifest.definition.id}.screen.svg`;
    await click('svg');
    for (let attempt = 0; attempt < 40 && !existsSync(effectSvg); attempt++) await delay(100);
    const exported = readFileSync(effectSvg, 'utf8');
    assert.match(exported, /width="480" height="220"/);
    assert.ok(exported.includes(`aria-label="${effectManifest.definition.name}`), 'Export must be the Send page');
    await click('page-synth'); await delay(100);
    assert.equal(await evaluate('document.getElementById("graphics").value'), 'colorful', 'Graphics follows the page in front');
    assert.notEqual(exported, await screen());
    assert.ok(await evaluate(`document.querySelector("#screen svg").getAttribute("aria-label").startsWith(${JSON.stringify(manifest.definition.name)})`));
    console.log('PASS: Export screen SVG of the Send page differs from the Synth page');
  } else assert.equal(await evaluate('document.getElementById("screen-pages").hidden'), true);
  if (manifest.definition.resources?.display?.encoderActivity === 1) {
    await evaluate(`(async () => {
      const {PreviewDisplay} = await import('/sdk/browser/display.mjs');
      window.encoderChecks = [];
      window.originalEncoderTick = PreviewDisplay.prototype.tick;
      PreviewDisplay.prototype.tick = function(...args) {
        window.encoderChecks.push({...args[13], elapsed:args[1]});
        return window.originalEncoderTick.apply(this,args);
      };
    })()`);
    await delay(80);
    await evaluate('window.encoderChecks=[]; machineLab.setParameters(machineLab.getPatch().parameters)');
    await delay(40);
    assert.ok(await evaluate('encoderChecks.length>0 && encoderChecks.every(x=>x?.available===1 && x.mask===0)'), 'Automation must not create encoder activity');
    const position = controls.positions[0];
    await evaluate(`window.encoderChecks=[];document.getElementById(${JSON.stringify(firstId)}).focus()`);
    await command('Input.dispatchKeyEvent',{type:'keyDown',key:'End',code:'End'});
    await command('Input.dispatchKeyEvent',{type:'keyUp',key:'End',code:'End'});
    await delay(40);
    await evaluate('window.encoderChecks=[]');
    await command('Emulation.setEmulatedMedia',{features:[{name:'prefers-reduced-motion',value:'reduce'}]});
    await command('Input.dispatchKeyEvent',{type:'keyDown',key:'ArrowRight',code:'ArrowRight'});
    await command('Input.dispatchKeyEvent',{type:'keyUp',key:'ArrowRight',code:'ArrowRight'});
    await delay(40);
    assert.ok(await evaluate(`encoderChecks.some(x=>x?.available===1 && x.elapsed>0 && (x.mask & ${1<<position}))`), 'Trusted turn at limit must remain active');
    await evaluate(`(async()=>{ const {PreviewDisplay}=await import('/sdk/browser/display.mjs');
      PreviewDisplay.prototype.tick=window.originalEncoderTick;
      delete window.originalEncoderTick; delete window.encoderChecks;
      document.activeElement.blur(); document.getElementById("reset").click(); })()`);
    await command('Emulation.setEmulatedMedia',{features:[{name:'prefers-reduced-motion',value:'no-preference'}]});
    console.log('PASS: trusted encoder event at limit reaches timed frame with reduced motion; automation excluded');
  }
  // The first keyboard gesture must initialize audio and preserve its held note.
  await command('Input.dispatchKeyEvent', { type: 'keyDown', key: 'a', code: 'KeyA' });
  for (let attempt = 0; attempt < 50; attempt++) {
    if (await evaluate('machineLab.getStatus().audio === "running" && machineLab.getStatus().heldNotes === 1')) break;
    await delay(100);
  }
  await delay(150);
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'running');
  assert.equal(await evaluate('document.getElementById("audio").textContent'), 'Mute');
  const sounding = await evaluate('machineLab.getStatus()');
  assert.equal(sounding.sampleRate, 44100);
  assert.equal(sounding.audioBackend.backend, 'cpp-wasm');
  assert.equal(sounding.audioBackend.blockFrames, 64);
  assert.equal(sounding.displayBackend.backend, 'cpp-wasm');
  assert.ok(sounding.displayBackend.frameBytes > 0);
  assert.equal(sounding.displayBackend.wasmSha256, sounding.audioBackend.wasmSha256);
  assert.equal(sounding.audioBackend.wasmSha256,
    (await (await fetch(preview + '/preview/manifest.json')).json()).wasm_sha256);
  assert.equal(sounding.heldNotes, 1); assert.ok(sounding.rms > 0.001);
  assert.equal(sounding.visualNotes, 1);
  assert.deepEqual(sounding.noteActivity, {held_notes:1,note_off_serial:0});
  if (effectManifest) {
    assert.equal(sounding.effectBackend?.backend, 'cpp-wasm');
    assert.equal(sounding.effectBackend.blockFrames, 64);
    assert.equal(sounding.effectBackend.wasmSha256, effectManifest.wasm_sha256);
  }
  await command('Input.dispatchKeyEvent', { type: 'keyUp', key: 'a', code: 'KeyA' }); await delay(300);
  assert.equal(await evaluate('machineLab.getStatus().heldNotes'), 0);
  assert.ok(await evaluate('machineLab.getStatus().rms < 0.000001'));
  assert.deepEqual(await evaluate('machineLab.getStatus().noteActivity'), {held_notes:0,note_off_serial:1});
  // Gate snapshots reach C++ immediately, including while motion is reduced.
  await command('Emulation.setEmulatedMedia', {features:[{name:'prefers-reduced-motion',value:'reduce'}]});
  await evaluate('machineLab.noteOn(60); machineLab.noteOn(64); machineLab.noteOff(60)');
  assert.deepEqual(await evaluate('machineLab.getStatus().noteActivity'), {held_notes:1,note_off_serial:2});
  await evaluate('machineLab.noteOff(60)');
  assert.deepEqual(await evaluate('machineLab.getStatus().noteActivity'), {held_notes:1,note_off_serial:2});
  await evaluate('machineLab.panic()');
  assert.deepEqual(await evaluate('machineLab.getStatus().noteActivity'), {held_notes:0,note_off_serial:3});
  await command('Emulation.setEmulatedMedia', {features:[]});
  for (const value of [1, 0.3, 0.301]) {
    await evaluate(`(() => { const el = document.getElementById(${JSON.stringify(firstId)}); el.value = ${value}; el.dispatchEvent(new Event('input')); })()`);
    assert.equal(await evaluate(`machineLab.getPatch().parameters[${JSON.stringify(first.id)}]`), value);
    assert.equal(await shown(firstId), controls.displayValue(first.id, { ...controls.defaults(), [first.id]: value }));
  }
  assert.ok(await evaluate(`(() => { const p = machineLab.getPatch(); p.parameters[${JSON.stringify(first.id)}] = 2; try { machineLab.loadPatch(p); return false; } catch { return true; } })()`));
  await evaluate(`(() => { const p = machineLab.getPatch(); machineLab.loadPatch(p); })()`);
  await command('Browser.setDownloadBehavior', { behavior: 'allow', downloadPath: screenshots });
  await click('export'); await click('svg');
  for (let attempt = 0; attempt < 40; attempt++) {
    if (existsSync(`${screenshots}/${engineId}.patch.json`) && existsSync(`${screenshots}/${engineId}.screen.svg`)) break;
    await delay(100);
  }
  const savedPatch = JSON.parse(readFileSync(`${screenshots}/${engineId}.patch.json`, 'utf8'));
  assert.deepEqual(savedPatch, await evaluate('machineLab.getPatch()'));
  assert.match(readFileSync(`${screenshots}/${engineId}.screen.svg`, 'utf8'), /width="480" height="220"/);
  await click('reset');
  const dom = await command('DOM.getDocument');
  const fileInput = await command('DOM.querySelector', { nodeId: dom.root.nodeId, selector: '#file' });
  await command('DOM.setFileInputFiles', { nodeId: fileInput.nodeId, files: [`${screenshots}/${engineId}.patch.json`] });
  await delay(150);
  assert.deepEqual(await evaluate('machineLab.getPatch()'), savedPatch);
  writeFileSync(`${screenshots}/invalid.patch.json`, '{"kind":"wrong"}');
  await command('DOM.setFileInputFiles', { nodeId: fileInput.nodeId, files: [`${screenshots}/invalid.patch.json`] });
  await delay(150);
  assert.match(await evaluate('document.getElementById("status").textContent'), /Import rejected/);
  assert.deepEqual(await evaluate('machineLab.getPatch()'), savedPatch);
  if (effectManifest) {
    // A phrase played through the send effect reaches the analyser.
    assert.ok(await evaluate('machineLab.getPatch().effect?.machine'), 'Patches must carry the effect member');
    await click('reset'); await click('phrase');
    const loudest = await loudestRms(30);
    assert.ok(loudest > 0.001, `Phrase through the send is silent (rms ${loudest})`);
    await click('panic'); await delay(300);
    console.log(`PASS: phrase through the send effect is audible (rms ${loudest.toFixed(4)})`);
    if (dryControl) {
      // Dry 0 and Send 1 leave the dry path at zero gain: what is heard is the effect's output.
      await evaluate(`(() => { const el = document.getElementById(${JSON.stringify('effect-' + dryControl)}); el.value = 0; el.dispatchEvent(new Event('input')); })()`);
      assert.equal(await evaluate(`machineLab.getPatch().effect.parameters[${JSON.stringify(dryControl)}]`), 0);
      assert.equal(await evaluate('machineLab.getPatch().effect.send'), 1);
      await delay(100);
      await click('phrase');
      const wet = await loudestRms(30);
      assert.ok(wet > 0.001, `The effect's output is silent with Dry 0 (rms ${wet})`);
      await click('panic'); await delay(300);
      console.log(`PASS: with Dry 0 the phrase is heard through the effect alone (rms ${wet.toFixed(4)})`);
    } else console.log('SKIP: wet-path proof needs an effect with a Dry control (dryParameter)');
    // A patch's member for another effect is ignored; the synth part still loads.
    await evaluate('(() => { const p = machineLab.getPatch(); p.effect.machine = "another-effect"; machineLab.loadPatch(p); })()');
    assert.match(await evaluate('document.getElementById("status").textContent'), /effect settings for another-effect were ignored/);
    // A malformed member for the loaded effect rejects the import, naming the member.
    assert.match(await evaluate('(() => { const p = machineLab.getPatch(); p.effect.send = 2; try { machineLab.loadPatch(p); return ""; } catch (e) { return e.message; } })()'), /^Effect member: /);
    await click('reset');
  }
  await click('reset'); await click('phrase'); await delay(100);
  assert.equal(await evaluate('document.getElementById("phrase").textContent'), 'Stop phrase');
  await click('panic'); await delay(300);
  assert.equal(await evaluate('machineLab.getStatus().heldNotes'), 0);
  assert.ok(await evaluate('machineLab.getStatus().rms < 0.000001'));
  await evaluate('machineLab.noteOn(60)');
  await evaluate('window.dispatchEvent(new Event("blur"))');
  assert.equal(await evaluate('machineLab.getStatus().heldNotes'), 0);
  await click('waveform');
  // Telemetry-backed draws complete after the bounded worklet snapshot RPC.
  for (let attempt=0; attempt<20; ++attempt) {
    if (await evaluate('Boolean(document.querySelector("#screen polyline"))')) break;
    await delay(50);
  }
  assert.ok(await evaluate('Boolean(document.querySelector("#screen polyline"))'));
  await click('routing');
  const preset = Object.values(controls.presets).at(-1) ?? controls.defaults();
  await evaluate(`machineLab.setParameters(${JSON.stringify(preset)}); machineLab.noteOn(60)`);
  await delay(240);
  const desktop = await command('Page.captureScreenshot', { format: 'png', captureBeyondViewport: true });
  writeFileSync(`${screenshots}/desktop.png`, Buffer.from(desktop.data, 'base64'));
  await command('Emulation.setDeviceMetricsOverride', { width: 390, height: 844, deviceScaleFactor: 1, mobile: true });
  await delay(150);
  assert.ok(await evaluate('document.documentElement.scrollWidth <= innerWidth'));
  const mobile = await command('Page.captureScreenshot', { format: 'png', captureBeyondViewport: true });
  writeFileSync(`${screenshots}/mobile.png`, Buffer.from(mobile.data, 'base64'));
  await evaluate('machineLab.noteOff(60); machineLab.panic()');
  await click('audio'); await delay(100);
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'running');
  assert.equal(await evaluate('machineLab.getStatus().muted'), true);
  assert.equal(await evaluate('machineLab.getStatus().rms'), 0);
  assert.equal(await evaluate('document.getElementById("audio").textContent'), 'Unmute');
  // A fresh page must also start the phrase with a single click.
  await command('Page.navigate', { url: preview + '/' });
  for (let attempt = 0; attempt < 50; attempt++) {
    if (await evaluate('Boolean(window.machineLab?.getStatus().displayBackend) && machineLab.getStatus().audio === "off"')) break;
    await delay(100);
  }
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'off');
  await click('audio'); // Explicit mute must survive automatic startup.
  assert.equal(await evaluate('machineLab.getStatus().muted'), true);
  await click('phrase');
  for (let attempt = 0; attempt < 50; attempt++) {
    if (await evaluate('machineLab.getStatus().audio === "running" && document.getElementById("phrase").textContent === "Stop phrase"')) break;
    await delay(100);
  }
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'running');
  assert.equal(await evaluate('document.getElementById("phrase").textContent'), 'Stop phrase');
  assert.equal(await evaluate('machineLab.getStatus().muted'), true);
  assert.equal(await evaluate('machineLab.getStatus().rms'), 0);
  assert.equal(await evaluate('document.getElementById("audio").textContent'), 'Unmute');
  await click('panic');
  assert.equal(await evaluate('machineLab.getStatus().heldNotes'), 0);
  await click('audio');
  assert.equal(await evaluate('machineLab.getStatus().muted'), false);
  assert.equal(await evaluate('machineLab.getStatus().audio'), 'running');
  // Missing favicon is harmless; all script, worklet and runtime errors fail.
  const relevant = errors.filter(e => !JSON.stringify(e).includes('favicon.ico'));
  assert.deepEqual(relevant, []);
  if (effectManifest) {
    // An effect that cannot start (its engine fails to load) leaves the synth playing dry.
    errors.length = 0;
    await command('Fetch.enable', { patterns: [{ urlPattern: '*/effect/engine.wasm' }] });
    await command('Page.navigate', { url: preview + '/' });
    for (let attempt = 0; attempt < 50; attempt++) {
      if (await evaluate('Boolean(window.machineLab?.getStatus().displayBackend)')) break;
      await delay(100);
    }
    await click('phrase');
    const dry = await loudestRms(50);
    const failed = await evaluate('machineLab.getStatus()');
    assert.equal(failed.audio, 'running');
    assert.equal(failed.audioBackend?.backend, 'cpp-wasm');
    assert.equal(failed.effectBackend, null);
    assert.ok(dry > 0.001, `The synth is silent when the effect fails (rms ${dry})`);
    assert.match(await evaluate('document.getElementById("status").textContent'), /^Send unavailable: .*; the synth plays dry$/);
    assert.equal(await evaluate('document.querySelector("#send-section .send-unavailable").hidden'), false);
    assert.equal(await evaluate('document.getElementById("send-amount").disabled'), true);
    await click('panic');
    await command('Fetch.disable');
    // Only the refused engine request may be reported.
    const unexpected = errors.filter(e => !JSON.stringify(e).includes('favicon.ico') && !JSON.stringify(e).includes('/effect/engine.wasm'));
    assert.deepEqual(unexpected, []);
    console.log(`PASS: an effect that cannot start leaves the synth playing dry (rms ${dry.toFixed(4)})`);
  }
  console.log(JSON.stringify({ result: 'PASS', checks: ['AudioWorklet starts on gesture', 'keyboard makes audio and releases', 'control display', 'control mapping', 'patch/SVG download', 'patch import and rejection', 'phrase/panic', 'blur release', 'screen view', 'mobile overflow', 'mute', 'browser errors'], sounding, screenshots }, null, 2));
} finally {
  socket.close();
  await fetch(`${endpoint}/json/close/${target.id}`);
}
