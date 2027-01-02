import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Core from '../builder/core.mjs';
import {Device} from '../builder/mtp.mjs';
import {createWizard} from '../builder/wizard.mjs';
import {createBuilder} from '../builder/app.mjs';
import * as Visuals from '../builder/visuals.mjs';
import * as Client from '../builder/xy-forever.mjs';
import {installPlan} from '../builder/connect.mjs';
import {fakeDevice} from './fixtures/mtp.mjs';
import {makeXymod, openXyPacked} from './fixtures/xymod.mjs';

const utf8 = new TextEncoder();
const dec = new TextDecoder('utf-8', {fatal: true});

test('readXymod parses format-4 packages, extracts CONT, derives catalog entry, and rejects corruption', async () => {
  const {bytes, pkg} = await makeXymod({id: 'additive', name: 'Additive', defaultParams: [1, 2, 3, 4, 5, 6, 7, 8]});
  const parsed = await Core.readXymod(bytes, {
    expectedId: 'additive', expectedBytes: pkg.bytes, expectedSha256: pkg.sha256,
    expectedCrc32: pkg.crc32, baseInterface: '1.0',
    offeredCapabilities: new Set(['memory.voices']),
  });
  assert.equal(parsed.id, 'additive');
  assert.equal(parsed.name, 'Additive');
  assert.equal(parsed.isAux, false);
  assert.deepEqual(Object.keys(parsed.content).sort(), [
    'display/additive.svg', 'presets/additive/default.json', 'presets/additive/warm.json',
  ]);
  assert.equal(dec.decode(parsed.content['display/additive.svg']), '<svg id="additive"/>\n');
  assert.deepEqual(JSON.parse(parsed.catalogEntry.trim().replace(/^,/, '')), {
    type: 'Additive', default_params: [1, 2, 3, 4, 5, 6, 7, 8],
  });

  // A whole synth's file has one part in place of a synth's own, and is listed alike.
  const whole = await makeXymod({id: 'troupe', name: 'Troupe', whole: true, defaultParams: [1, 2, 3, 4, 5, 6, 7, 8]});
  const parsedWhole = await Core.readXymod(whole.bytes);
  assert.deepEqual([parsedWhole.isAux, parsedWhole.display, parsedWhole.control], [false, null, null]);
  assert.deepEqual(JSON.parse(parsedWhole.catalogEntry.trim().replace(/^,/, '')), {
    type: 'Troupe', default_params: [1, 2, 3, 4, 5, 6, 7, 8],
  });
  const bare = await makeXymod({id: 'troupe', whole: true, content: {'display/troupe.svg': utf8.encode('<svg/>')},
    manifestOverrides: {default_params: [8, 7, 6, 5, 4, 3, 2, 1]}});
  assert.match((await Core.readXymod(bare.bytes)).catalogEntry, /\[8, 7, 6, 5, 4, 3, 2, 1\]/);

  // Aux-track synth produces no op1_factory.json entry and allows long aux preset names.
  const aux = await makeXymod({
    id: 'conductor', name: 'Conductor', control: {auxMask: 1 << 11},
    content: {
      'display/conductor.svg': utf8.encode('<svg id="conductor"/>\n'),
      'aux_presets/cv/init.json': utf8.encode('{"platform":"OP-XY","type":"cv","version":1}\n'),
      'aux_presets/conductor/ambient chord progression.json': utf8.encode('{"params":[0,0,0,0,0,0,0,0],"platform":"OP-XY","type":"conductor","version":1}\n'),
    },
  });
  const parsedAux = await Core.readXymod(aux.bytes);
  assert.equal(parsedAux.isAux, true);
  assert.equal(parsedAux.catalogEntry, '');
  assert.ok(parsedAux.content['aux_presets/conductor/ambient chord progression.json']);

  // Corrupt CRC / flipped byte -> rejected.
  const flipped = bytes.slice();
  flipped[flipped.length - 1] ^= 0xff;
  await assert.rejects(Core.readXymod(flipped), /CRC-32 mismatch/);

  // Wrong SHA-256 -> rejected.
  await assert.rejects(Core.readXymod(bytes, {expectedSha256: '0'.repeat(64)}), /SHA-256 mismatch/);

  // Wrong format != 4 -> rejected.
  const badFmt = await makeXymod({id: 'additive', format: 3});
  await assert.rejects(Core.readXymod(badFmt.bytes), /Unsupported \.xymod format 3/);

  // Another major or a newer minor than the base's -> rejected; the same major with an older minor loads.
  const older = await makeXymod({id: 'additive', iface: '1.2'});
  assert.equal((await Core.readXymod(older.bytes, {baseInterface: '1.10'})).id, 'additive');
  await assert.rejects(Core.readXymod(older.bytes, {baseInterface: '1.1'}),
    /^Error: additive: needs a newer Open-XY \(interface 1\.2, and this base has 1\.1\)\.$/);
  await assert.rejects(Core.readXymod(older.bytes, {baseInterface: '2.0'}),
    /^Error: additive: made for another Open-XY \(interface 1\.2, and this base has 2\.0\)\.$/);

  // Corrupt section SUMS -> rejected.
  const badSums = await makeXymod({id: 'additive', corruptSums: true});
  await assert.rejects(Core.readXymod(badSums.bytes), /section AUDP CRC mismatch/);

  // A head naming another kind than the manifest -> rejected, as the loader does.
  const badKind = await makeXymod({id: 'additive', kindCode: 3});
  await assert.rejects(Core.readXymod(badKind.bytes), /head names another kind/);
  const notWhole = await makeXymod({id: 'additive', whole: true, kindCode: 0}), notParts = await makeXymod({id: 'additive', kindCode: 16});
  for (const {bytes} of [notWhole, notParts]) await assert.rejects(Core.readXymod(bytes), /head names another kind/);

  // Unmet base capability -> rejected.
  const needsShift = await makeXymod({id: 'nexus', needs: ['content.artwork', 'memory.voices']});
  await assert.rejects(Core.readXymod(needsShift.bytes, {offeredCapabilities: new Set(['memory.voices'])}), /requires content\.artwork/);

  // Missing DESC artwork asset in CONT -> rejected.
  const missingArt = await makeXymod({
    id: 'noart', content: {'presets/noart/default.json': utf8.encode('{"type":"noart","engine":{"params":[0,0,0,0,0,0,0,0]}}\n')},
  });
  await assert.rejects(Core.readXymod(missingArt.bytes), /CONT is missing DESC artwork asset/);

  // Unsafe CONT path -> rejected.
  const badPath = await makeXymod({
    id: 'badpath', display: null, content: {'presets/other/default.json': utf8.encode('{}\n')},
  });
  await assert.rejects(Core.readXymod(badPath.bytes), /unexpected CONT path/);
});

test('readXymod takes the samples of an engine under its own ID only', async () => {
  const withSample = async path => {
    const {bytes, pkg} = await makeXymod({id: 'grit', content: {'display/grit.svg': utf8.encode('<svg/>'), [path]: new Uint8Array(8)}});
    return Core.readXymod(bytes, pkg, '1.0');
  };
  assert.ok((await withSample('samples/grit/one.wav')).content['samples/grit/one.wav']);
  await assert.rejects(withSample('samples/other/one.wav'), /unexpected CONT path/);
});

test('mergeSettings handles fresh, existing, options preservation, deselection, invalid, and too-new contracts', () => {
  // Fresh device (null).
  const fresh = Core.mergeSettings(null, ['gem', 'additive']);
  assert.deepEqual(JSON.parse(dec.decode(fresh)), {
    schema: 'open-xy.settings', schema_version: 1,
    modules: {additive: {enabled: true}, gem: {enabled: true}},
    options: {},
  });

  // Existing device: preserves options, unknown top-level & per-module keys, toggles deselected off.
  const existing = utf8.encode(JSON.stringify({
    schema: 'open-xy.settings', schema_version: 1,
    extra_top: 'keep-me',
    modules: {
      additive: {enabled: true, note: 'fav'},
      old_synth: {enabled: true, slot_hint: 7},
    },
    options: {safe_mode: false, custom: 42},
  }, null, 1) + '\n');
  const swapped = Core.mergeSettings(existing, ['gem'], {packaged: ['additive', 'gem', 'never_installed']});
  const doc = JSON.parse(dec.decode(swapped));
  assert.equal(doc.extra_top, 'keep-me');
  assert.deepEqual(doc.options, {safe_mode: false, custom: 42});
  assert.deepEqual(doc.modules, {
    additive: {enabled: false, note: 'fav'},
    old_synth: {enabled: true, slot_hint: 7},  // not this site's: another tool installed it
    gem: {enabled: true},
  });

  // Already matching selection keeps exact original bytes untouched.
  assert.equal(Core.mergeSettings(swapped, ['gem'], {packaged: ['additive', 'gem']}), swapped);

  // With none of the site's own to turn off it is tooling/contract.py:merge_settings.
  const added = Core.mergeSettings(existing, ['gem']);
  assert.deepEqual(Core.parseSettings(added).enabled, ['additive', 'gem', 'old_synth']);

  // Newer contract version (> 1) returns null (never overwrite!).
  const tooNew = utf8.encode(JSON.stringify({schema: 'open-xy.settings', schema_version: 2, modules: {}, options: {}}));
  assert.equal(Core.mergeSettings(tooNew, ['additive']), null);
  assert.equal(Core.parseSettings(tooNew).how, 'too-new');

  // Corrupt, duplicate-key, or oversized input starts fresh cleanly.
  assert.equal(Core.parseSettings(utf8.encode('{"schema":"open-xy.settings","schema_version":1,"a":1,"a":2}')).how, 'invalid');
  assert.equal(Core.parseSettings(new Uint8Array(32769)).how, 'invalid');
  const recovered = Core.mergeSettings(utf8.encode('not json'), ['additive']);
  assert.deepEqual(Core.parseSettings(recovered).enabled, ['additive']);
});

test('transferBuild full install writes content, .xymod, os.ldr, and open-xy/settings.json strictly last', async () => {
  const additive = await makeXymod({id: 'additive', name: 'Additive'});
  const gem = await makeXymod({id: 'gem', name: 'Gem'});
  const stockOs = Uint8Array.from({length: 64}, (_, i) => i + 1);
  const newOs = Uint8Array.from({length: 64}, (_, i) => 200 - i);
  const stateJson = utf8.encode('{"schema":"open-xy.state","schema_version":1,"numbers":{},"skipped":{}}\n');
  const audioLog = utf8.encode('boot ok\n');
  const userKeep = utf8.encode('keep my project');

  const {device, state} = fakeDevice({
    files: {
      'os.ldr': stockOs,
      'user/keep.txt': userKeep,
      'open-xy/state.json': stateJson,
      'open-xy/logs/audio.log': audioLog,
    },
  });
  const mtp = new Device(device);
  await mtp.open();
  const buildFiles = {
    'os.ldr': newOs,
    'content/op1_factory.json': utf8.encode('{"engine_types":[{"type":"Additive"},{"type":"Gem"}]}\n'),
    'content/display/xymod.svg': utf8.encode('<svg id="xymod"/>\n'),
    'content/display/additive.svg': additive.bytes.subarray(0, 16),
    'content/presets/additive/default.json': utf8.encode('{"type":"Additive"}\n'),
    'open-xy/modules/additive.xymod': additive.bytes,
    'open-xy/modules/gem.xymod': gem.bytes,
    'open-xy/settings.json': utf8.encode('{"ignored":true}'), // must be recomputed live & written last
  };
  const notes = [];
  const res = await Core.transferBuild(mtp, {
    files: buildFiles, loadableIds: ['additive', 'gem'], hasLoader: true,
  }, {onNote: text => notes.push(text)});
  await mtp.close();

  assert.equal(res.baseUnchanged, false);
  assert.equal(res.settingsWritten, true);
  assert.equal(res.written.at(-1), 'open-xy/settings.json');
  assert.ok(res.written.indexOf('content/display/xymod.svg') < res.written.indexOf('open-xy/modules/additive.xymod'));
  assert.ok(res.written.indexOf('open-xy/modules/gem.xymod') < res.written.indexOf('os.ldr'));
  assert.ok(res.written.indexOf('os.ldr') < res.written.indexOf('open-xy/settings.json'));

  assert.deepEqual(state.read('os.ldr'), newOs);
  assert.deepEqual(state.read('open-xy/modules/additive.xymod'), additive.bytes);
  assert.deepEqual(state.read('open-xy/modules/gem.xymod'), gem.bytes);
  assert.deepEqual(Core.parseSettings(state.read('open-xy/settings.json')).enabled, ['additive', 'gem']);
  // Device runtime state, logs, and user files are untouched.
  assert.deepEqual(state.read('open-xy/state.json'), stateJson);
  assert.deepEqual(state.read('open-xy/logs/audio.log'), audioLog);
  assert.deepEqual(state.read('user/keep.txt'), userKeep);
});

test('transferBuild base-unchanged synth swap skips os.ldr and preserves options, state.json, and logs', async () => {
  const additive = await makeXymod({id: 'additive', name: 'Additive'});
  const gem = await makeXymod({id: 'gem', name: 'Gem'});
  const baseOs = Uint8Array.from({length: 128}, (_, i) => (i * 19) & 0xff);
  const xymodSvg = utf8.encode('<svg id="xymod"/>\n');
  const existingSettings = utf8.encode(JSON.stringify({
    schema: 'open-xy.settings', schema_version: 1,
    modules: {additive: {enabled: true}},
    options: {user_pref: 'keep'},
  }, null, 1) + '\n');
  const stateJson = utf8.encode('{"schema":"open-xy.state","schema_version":1,"numbers":{"additive":{"engine":40,"page":90}},"skipped":{}}\n');

  const {device, state} = fakeDevice({
    files: {
      'os.ldr': baseOs,
      'content/display/xymod.svg': xymodSvg,
      'content/op1_factory.json': utf8.encode('{"engine_types":[{"type":"Additive"}]}\n'),
      'open-xy/modules/additive.xymod': additive.bytes,
      'open-xy/settings.json': existingSettings,
      'open-xy/state.json': stateJson,
    },
  });
  const mtp = new Device(device);
  await mtp.open();
  const res = await Core.transferBuild(mtp, {
    files: {
      'os.ldr': baseOs,
      'content/display/xymod.svg': xymodSvg,
      'content/op1_factory.json': utf8.encode('{"engine_types":[{"type":"Gem"}]}\n'),
      'content/display/gem.svg': utf8.encode('<svg id="gem"/>\n'),
      'content/presets/gem/default.json': utf8.encode('{"type":"Gem"}\n'),
      'open-xy/modules/gem.xymod': gem.bytes,
    },
    loadableIds: ['gem'], packagedIds: ['additive', 'gem'],
    hasLoader: true,
  });
  await mtp.close();

  assert.equal(res.baseUnchanged, true);
  assert.ok(!res.written.includes('os.ldr'), 'os.ldr must not be written when base is unchanged');
  assert.ok(!state.deleted.includes('os.ldr'), 'os.ldr must not be deleted when base is unchanged');
  assert.ok(res.unchanged.includes('content/display/xymod.svg'));
  assert.equal(res.written.at(-1), 'open-xy/settings.json');
  assert.deepEqual(state.read('open-xy/modules/gem.xymod'), gem.bytes);
  const merged = JSON.parse(dec.decode(state.read('open-xy/settings.json')));
  assert.deepEqual(merged.options, {user_pref: 'keep'});
  assert.equal(merged.modules.additive.enabled, false);
  assert.equal(merged.modules.gem.enabled, true);
  assert.deepEqual(state.read('open-xy/state.json'), stateJson);
});

test('transferBuild keeps settings.json untouched on partial write failure and recovers cleanly on retry', async () => {
  const additive = await makeXymod({id: 'additive', name: 'Additive'});
  const gem = await makeXymod({id: 'gem', name: 'Gem'});
  const baseOs = Uint8Array.from({length: 64}, (_, i) => i ^ 0x5a);
  const initialSettings = utf8.encode(JSON.stringify({
    schema: 'open-xy.settings', schema_version: 1,
    modules: {additive: {enabled: true}},
    options: {keep: 1},
  }, null, 1) + '\n');

  let failGemOnce = true;
  const {device, state} = fakeDevice({
    files: {
      'os.ldr': baseOs,
      'open-xy/modules/additive.xymod': additive.bytes,
      'open-xy/settings.json': initialSettings,
    },
    refuse: (code, {pending}) => {
      if (code === 0x100d && pending?.name === 'gem.xymod' && failGemOnce) {
        failGemOnce = false;
        return 0x2002;
      }
      return null;
    },
  });
  const build = {
    files: {
      'os.ldr': baseOs,
      'content/display/gem.svg': utf8.encode('<svg id="gem"/>\n'),
      'open-xy/modules/additive.xymod': additive.bytes,
      'open-xy/modules/gem.xymod': gem.bytes,
    },
    loadableIds: ['additive', 'gem'],
    hasLoader: true,
  };

  // First attempt fails mid-transfer on gem.xymod: settings.json MUST NOT be modified!
  const first = new Device(device);
  await first.open();
  await assert.rejects(Core.transferBuild(first, build), /couldn’t save open-xy\/modules\/gem\.xymod/);
  await first.close();
  assert.deepEqual(state.read('open-xy/settings.json'), initialSettings);
  assert.equal(state.read('open-xy/modules/gem.xymod'), undefined);

  // Retry succeeds cleanly, skipping already-verified files and updating settings.json last.
  const second = new Device(device);
  await second.open();
  const res = await Core.transferBuild(second, build);
  await second.close();
  assert.equal(res.baseUnchanged, true);
  assert.ok(res.unchanged.includes('content/display/gem.svg'));
  assert.ok(res.unchanged.includes('open-xy/modules/additive.xymod'));
  assert.deepEqual(res.written, ['open-xy/modules/gem.xymod', 'open-xy/settings.json']);
  assert.deepEqual(state.read('open-xy/modules/gem.xymod'), gem.bytes);
  assert.deepEqual(Core.parseSettings(state.read('open-xy/settings.json')).enabled, ['additive', 'gem']);
  assert.deepEqual(Core.parseSettings(state.read('open-xy/settings.json')).options, {keep: 1});
});

test('wizard shows the write-os steps, with a skip, when the drive already holds this os.ldr', async t => {
  class Element {
    children = []; dataset = {}; style = {}; hidden = false; textContent = '';
    classList = {add() {}, remove() {}};
    append(...c) { this.children.push(...c); }
    replaceChildren(...c) { this.children = c; }
    setAttribute(k, v) { this[k] = v; }
    removeAttribute(k) { delete this[k]; }
    addEventListener() {}
    focus() {}
  }
  const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');
  const elements = new Map([...html.matchAll(/<[^>]*\bid="([^"]+)"[^>]*>/g)].map(([tag, id]) =>
    [id, Object.assign(new Element(), {hidden: /\bhidden\b/.test(tag)})]));
  const $ = id => elements.get(id);

  const baseOs = Uint8Array.from({length: 64}, (_, i) => i + 3);
  const gem = await makeXymod({id: 'gem', name: 'Gem'});
  let fake = fakeDevice({
    files: {
      'os.ldr': baseOs,
      'open-xy/settings.json': utf8.encode('{"schema":"open-xy.settings","schema_version":1,"modules":{"additive":{"enabled":true}},"options":{}}\n'),
    },
  });
  const globals = {
    document: {getElementById: $, createElement: () => new Element(), createElementNS: () => new Element(), querySelector: () => new Element()},
    window: {addEventListener() {}}, matchMedia: () => ({matches: true}), isSecureContext: true,
    navigator: {requestMIDIAccess() { throw new Error('Unexpected MIDI'); }, usb: {requestDevice: async () => fake.device}},
  };
  for (const [k, v] of Object.entries(globals)) {
    const prev = Object.getOwnPropertyDescriptor(globalThis, k);
    Object.defineProperty(globalThis, k, {value: v, configurable: true});
    t.after(() => prev ? Object.defineProperty(globalThis, k, prev) : delete globalThis[k]);
  }

  const builtFiles = {
    'os.ldr': baseOs,
    'content/display/gem.svg': utf8.encode('<svg id="gem"/>\n'),
    'open-xy/modules/gem.xymod': gem.bytes,
  };
  const wizard = createWizard({
    getKit: () => ({profile: {stock_bytes: 64, stock_sha256: ''}, machines: []}),
    getSelected: () => ['gem'],
    hasDownload: () => true,
    getFiles: () => builtFiles,
    getBuildMeta: () => ({loadableIds: ['gem'], packagedIds: ['additive', 'gem'], hasLoader: true}),
  });
  const click = label => {
    const b = $('flow-actions').children.find(x => x.id === label || x.textContent === label);
    assert.ok(b, `Missing action: ${label}`);
    return b.onclick();
  };

  // The drive's os.ldr is this one, but whether the OP-XY runs it is the person's to say: writing it comes next.
  $('source-mac').onclick();
  wizard.navigate(4);
  $('route-mac').onclick({preventDefault() {}});
  click('Connected and at te-boot');
  click('menu-yes');
  click('Dev menu is open');
  click('I see "mtp mode active"');
  click('field-kit-closed');
  await click('mtp-send');
  assert.equal($('flow-install-reminder').hidden, false);
  assert.match($('flow-detail').textContent, /Write the OS next, unless you have already written this one/);
  assert.doesNotMatch($('flow-detail').textContent, /not saved/);
  assert.equal($('flow-actions').children[0].textContent, 'Files sent · Continue');
  click('Files sent · Continue');
  assert.equal($('device-flow').dataset.stage, 'restart-com');
  $('flow-back').onclick();
  await click('mtp-send');
  click('skip-write');
  assert.equal($('device-flow').dataset.stage, 'exit-transfer');
  click('I’m back at the dev menu · Restart');
  assert.equal($('device-flow').dataset.stage, 'restart');
  assert.ok(!fake.state.deleted.includes('os.ldr'));
  assert.deepEqual(Core.parseSettings(fake.state.read('open-xy/settings.json')).enabled, ['gem']);

  // Expert quick mode gives the same steps, and says when a newer Open-XY's settings kept the choice from being saved.
  fake = fakeDevice({files: {'os.ldr': baseOs, 'open-xy/settings.json': utf8.encode('{"schema":"open-xy.settings","schema_version":2}\n')}});
  await wizard.quickInstall(async () => true);
  assert.match($('flow-title').textContent, /Files verified/);
  assert.match($('flow-detail').textContent, /write OS \(track 5\).*if you have written it since/);
  assert.match($('flow-detail').textContent, /synth choices were not saved: a newer Open-XY/);
});

test('transferBuild seeds state.json with the layout\'s numbers and keeps what the device holds', async () => {
  const gem = await makeXymod({id: 'gem', name: 'Gem'}), os = Uint8Array.from({length: 64}, (_, i) => i);
  const send = async (files, numbers, loadableIds = ['gem', 'additive', 'fx']) => {
    const fake = fakeDevice({files}), device = new Device(fake.device);
    await device.open();
    const res = await Core.transferBuild(device, {files: {'os.ldr': os, 'open-xy/modules/gem.xymod': gem.bytes},
      loadableIds, packagedIds: ['gem', 'additive'], numbers, numberRules: {effect_page: 21, sample_pages: [3, 4]}, numberPages: [92, 93, 94], hasLoader: true});
    await device.close();
    return {res, read: fake.state.read};
  };
  const numbers = {gem: {engine: 40, page: 90}, additive: {engine: 41, page: 91}, fx: {effect: 25, page: 92}, sift: {engine: 50, page: 99}};
  const fresh = await send({}, numbers);
  assert.deepEqual(Core.parseState(fresh.read('open-xy/state.json')).numbers,
    {gem: {engine: 40, page: 90}, additive: {engine: 41, page: 91}, fx: {effect: 25, page: 92}});  // not sift: not installed
  assert.deepEqual(fresh.res.written.slice(-2), ['open-xy/state.json', 'open-xy/settings.json']);
  // On stock's FX page: its number stays, and it is given a page of its own.
  const {fx} = Core.parseState((await send({}, {fx: {effect: 25, page: 21}})).read('open-xy/state.json')).numbers;
  assert.equal(fx.effect, 25); assert.ok([92, 93, 94].includes(fx.page));
  const held = utf8.encode('{"schema":"open-xy.state","schema_version":1,"numbers":{"gem":{"engine":70,"page":71},"mine":{"engine":41,"page":72}},' +
    '"skipped":{"mine":{"crc32":"0123abcd","reason":"crashed"}}}');
  const kept = await send({'open-xy/state.json': held}, {gem: numbers.gem, additive: numbers.additive});  // gem has its own; additive's number is taken
  assert.deepEqual(kept.read('open-xy/state.json'), held);
  const added = await send({'open-xy/state.json': held}, {additive: {engine: 42, page: 91}});
  const state = Core.parseState(added.read('open-xy/state.json'));
  assert.deepEqual(state.numbers, {additive: {engine: 42, page: 91}, gem: {engine: 70, page: 71}, mine: {engine: 41, page: 72}});
  assert.deepEqual(state.skipped, {mine: {crc32: '0123abcd', reason: 'crashed'}});
  assert.equal(added.read('open-xy/state.previous.json'), undefined);  // the new file is verified: its copy is gone
  for (const files of [{'open-xy/state.json': utf8.encode('broken')}, {'open-xy/state.damaged.json': utf8.encode('broken')}])
    assert.deepEqual((await send(files, numbers)).read('open-xy/state.json'), files['open-xy/state.json']);
});

test('a settings.json lost while being replaced is read back from its copy', async () => {
  const settings = utf8.encode('{"schema":"open-xy.settings","schema_version":1,"modules":{"mine":{"enabled":true}},"options":{"keep":1}}');
  const files = {'os.ldr': Uint8Array.from({length: 64}, (_, i) => i)};
  let cut = true;
  const fake = fakeDevice({files: {...files, 'open-xy/settings.json': settings},
    refuse: (code, {pending}) => code === 0x100d && pending?.name === 'settings.json' && cut ? 0x2002 : null});
  const build = {files, loadableIds: ['gem'], packagedIds: ['gem'], hasLoader: true};
  const first = new Device(fake.device);
  await first.open();
  await assert.rejects(Core.transferBuild(first, build), /settings\.json/);
  await first.close();
  assert.equal(fake.state.read('open-xy/settings.json'), undefined);
  cut = false;
  const second = new Device(fake.device);
  await second.open();
  await Core.transferBuild(second, build);
  await second.close();
  const now = Core.parseSettings(fake.state.read('open-xy/settings.json'));
  assert.deepEqual([now.enabled, now.options], [['gem', 'mine'], {keep: 1}]);
});

test('a copy left by an interrupted send restores a missing or cut-off file, never over a damaged state set aside', async () => {
  const files = {'os.ldr': Uint8Array.from({length: 64}, (_, i) => i)};
  const send = async (device, numbers = {gem: {engine: 40, page: 90}}) => {
    const fake = fakeDevice({files: {...files, ...device}}), open = new Device(fake.device);
    await open.open();
    await Core.transferBuild(open, {files, loadableIds: ['gem'], packagedIds: ['gem'], hasLoader: true, numbers});
    await open.close();
    return path => fake.state.read(path);
  };
  const settings = utf8.encode('{"schema":"open-xy.settings","schema_version":1,"modules":{"mine":{"enabled":true}},"options":{"keep":1}}');
  const state = utf8.encode('{"schema":"open-xy.state","schema_version":1,"numbers":{"mine":{"engine":40,"page":72}},"skipped":{}}');
  for (const cut of [{}, {'open-xy/settings.json': settings.slice(0, 40), 'open-xy/state.json': state.slice(0, 40)}]) {
    for (const numbers of [{gem: {engine: 40, page: 90}}, {}]) {  // with and without a number to add
      const read = await send({...cut, 'open-xy/settings.previous.json': settings, 'open-xy/state.previous.json': state}, numbers);
      const now = Core.parseSettings(read('open-xy/settings.json'));
      assert.deepEqual([now.enabled, now.options], [['gem', 'mine'], {keep: 1}]);
      assert.deepEqual(Core.parseState(read('open-xy/state.json')).numbers, {mine: {engine: 40, page: 72}});
      assert.equal(read('open-xy/settings.previous.json'), undefined);
      assert.equal(read('open-xy/state.previous.json'), undefined);
    }
  }
  const damaged = utf8.encode('{"numbers":{"other":{"engine":40,');
  const read = await send({'open-xy/state.damaged.json': damaged, 'open-xy/state.previous.json': state});
  assert.equal(read('open-xy/state.json'), undefined);
  assert.deepEqual(read('open-xy/state.damaged.json'), damaged);
});

test('a package counts its audio memory and its page as its manifest declares them', () => {
  const pkg = {id: 'alpha', memory: {audio: {code: 400, data: 100, working: 100, load_overhead: 9},
    gui: {code: 7, data: 0, working: 0, page: 3}}};
  assert.equal(Core.packageAudioBytes(pkg), 600);  // code + data + working: what both roles count
  assert.equal(Core.packageGuiBytes(pkg), 10);  // and its page, on the GUI processor
});

test('builder UI displays kit.packages, flags unmet needs, fetches .xymod on demand, and rejects corrupt downloads', async t => {
  class Element {
    hidden = false; disabled = false; textContent = ''; dataset = {}; children = []; value = ''; checked = false; open = false;
    style = {setProperty() {}};
    classes = new Set();
    classList = {add: n => this.classes.add(n), remove: n => this.classes.delete(n),
      toggle: (n, on = !this.classes.has(n)) => on ? this.classes.add(n) : this.classes.delete(n)};
    setAttribute(k, v) { this[k] = v; }
    removeAttribute(k) { delete this[k]; }
    append(...c) { this.children.push(...c); }
    replaceChildren(...c) { this.children = c; }
    addEventListener() {}
    showModal() {} close() {} focus() {} click() {}
    get isConnected() { return true; }
    get parentElement() { return new Element(); }
    cloneNode() { return new Element(); }
    querySelector(sel) {
      if (!this._q) this._q = new Map();
      if (!this._q.has(sel)) this._q.set(sel, new Element());
      return this._q.get(sel);
    }
    querySelectorAll() { return []; }
    closest() { return new Element(); }
    reportValidity() { return true; }
  }
  const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');
  const elements = new Map([...html.matchAll(/\bid="([^"]+)"[^>]*>/g)].map(([, id]) => [id, new Element()]));
  elements.set('kit-data', new Element());
  const $ = id => { assert.ok(elements.has(id), id); return elements.get(id); };
  const steps = [1, 2, 3, 4].map(s => Object.assign(new Element(), {dataset: {step: String(s)}}));
  const pages = [1, 2, 3, 4, 5].map(p => Object.assign(new Element(), {dataset: {page: String(p)}}));

  // Additive is packed as Open-XY packs a file, with its preview file, so it can be installed in grayscale.
  const additiveArt = '<g id="additive_art"><rect width="9" height="9" fill="#ff0000"/></g>';
  const additiveParams = [11, 22, 33, 44, 55, 66, 77, 88];
  const additiveRaw = await makeXymod({id: 'additive', name: 'Additive', content: {
    'display/additive.svg': utf8.encode(`<svg xmlns="http://www.w3.org/2000/svg">${additiveArt}</svg>`),
    'presets/additive/default.json': utf8.encode(JSON.stringify({type: 'Additive', version: 4, engine: {params: additiveParams}}, null, 2) + '\n'),
  }});
  const additiveBytes = openXyPacked(additiveRaw.bytes);
  const additivePreview = utf8.encode(JSON.stringify({schema: 'open-xy.package-preview', schema_version: 1, id: 'additive',
    artwork: additiveArt, positions: [0, 1, 2, 3], pages: false}));
  const additive = {bytes: additiveBytes, preview: additivePreview, pkg: {...additiveRaw.pkg, bytes: additiveBytes.length,
    sha256: await Core.sha256(additiveBytes), crc32: Core.xymodCrc32(additiveBytes), controls: ['A', 'B', 'C', 'D'],
    preview: {file: 'additive.preview.json', bytes: additivePreview.length, sha256: await Core.sha256(additivePreview)}}};
  const nexus = await makeXymod({id: 'nexus', name: 'Nexus', needs: ['content.someday']});
  // Dim and Dusk list a preview file the site doesn't have (published with a warning, tools/site_packages.mjs).
  const unpreviewed = async (id, name) => {
    const raw = await makeXymod({id, name, content: {[`display/${id}.svg`]: utf8.encode(`<svg xmlns="http://www.w3.org/2000/svg">${additiveArt}</svg>`)}});
    const bytes = openXyPacked(raw.bytes);
    return {bytes, pkg: {...raw.pkg, bytes: bytes.length, sha256: await Core.sha256(bytes), crc32: Core.xymodCrc32(bytes),
      controls: ['A', 'B', 'C', 'D'], preview: {file: `${id}.preview.json`, bytes: 10, sha256: '0'.repeat(64)},
      source: {repository: 'https://github.com/example/machines', tag: 'v1', commit: 'b'.repeat(40), maintainer: 'someone'}}};
  };
  const dim = await unpreviewed('dim', 'Dim'), dusk = await unpreviewed('dusk', 'Dusk');
  // Any package will do: the page reads its kind from the index alone.
  const capture = await makeXymod({id: 'capture', name: 'capture'});
  const capturePkg = {...capture.pkg, kind: 'extension', title: 'Retrospective capture', description: 'Keeps what you played.',
    source: {repository: 'https://github.com/example/extensions', tag: 'v1', commit: 'a'.repeat(40), maintainer: 'someone'}};
  const stockCatalog = utf8.encode('{"engine_types":[{"type":"prism"}],"fx_types":[{"type":"delay"}],"seq_types":[{"type":"arpeggio"}]}');
  const genericSvg = '<svg xmlns="http://www.w3.org/2000/svg"><text id="xymod_name">-</text></svg>\n';
  const kitData = {
    format: 'opxy-browser-kit/1', version: '0.0.8',
    profile: {id: 'opxy-1.2.1', reserved_bytes: 16384, table_bytes: 0, stock_bytes: 16, stock_sha256: '0'.repeat(64),
      stock_catalog_sha256: await Core.sha256(stockCatalog),
      stock_catalog_inserts: {engine_types: 33, fx_types: 63, seq_types: 97},
      stock_content: {display: ['mixer.svg'], presets: ['prism']},
      services: {loadable: ['loadable'], audio_tick: ['loadable']},
      identities: {engines: 128, effects: [25], pages: 128, page_none: 81, engine_none: 33, stock_engines: [], players: [8]}},
    fixed: {}, notices: 'Test',
    stockCatalog: btoa(dec.decode(stockCatalog)),
    screenTemplate: '<svg></svg>',
    machines: [{id: 'probefx', prefix: 'probefx', name: 'FX', kind: 'effect', description: 'Built-in FX',
      origin: 'personal', controls: ['Mix'], positions: [0], pages: false, identity: {effect: 25, page: 120},
      catalog: ',{"type":"fx","id":25,"default_params":[0,0,0,0,0,0,0,0]}'}],
    objects: [],
    extensions: [],
    loader: {
      interface: '1.0', abi: [1, 0], format: 4, device: 'op-xy', os: '1.2.1',
      slots: 144, rowBytes: 172, companionBytes: 16, asset: 'xymod.svg',
      genericPage: genericSvg, genericPageSha256: await Core.sha256(utf8.encode(genericSvg)),
      capabilities: ['memory.voices'], exports: [],
    },
    packages: {
      schema: 'open-xy.catalog-packages', schema_version: 1, device: 'op-xy', format: 4, interface: '1.0',
      imports: {'open-xy': '1.0'},
      packages: [additive.pkg, capturePkg, nexus.pkg, dim.pkg, dusk.pkg],
    },
  };
  $('kit-data').textContent = JSON.stringify(kitData);

  const globals = {
    document: {
      getElementById: $, addEventListener() {}, createElement: tag => Object.assign(new Element(), {tagName: tag.toUpperCase()}),
      createElementNS: () => new Element(),
      querySelectorAll: s => ({'[data-page]': pages, '.steps button': steps, '[data-step]': steps}[s] ?? []),
      querySelector: s => {
        const st = /data-step="(\d)"/.exec(s); if (st) return steps[Number(st[1]) - 1];
        const pg = /data-page="(\d)"/.exec(s); return pg ? pages[Number(pg[1]) - 1] : new Element();
      },
    },
    window: {addEventListener() {}},
    // A preset saved while capture was a machine.
    localStorage: {getItem: key => key === 'open-xy-machine-presets' ? JSON.stringify([{name: 'Old', machines: ['probefx', 'additive', 'capture']}]) : null,
      setItem() {}, removeItem() {}},
    location: {pathname: '/', search: '', hash: ''},
    history: {replaceState() {}},
    matchMedia: () => ({matches: true}),
    isSecureContext: true,
    navigator: {requestMIDIAccess() {}, usb: {requestDevice() {}}},
    URL: {createObjectURL: () => 'blob:test', revokeObjectURL() {}},
    CSS: {escape: text => text},
    Blob,
  };
  for (const [k, v] of Object.entries(globals)) {
    const prev = Object.getOwnPropertyDescriptor(globalThis, k);
    Object.defineProperty(globalThis, k, {value: v, configurable: true});
    t.after(() => prev ? Object.defineProperty(globalThis, k, prev) : delete globalThis[k]);
  }

  let fetchedUrls = [], serveCorrupt = false, lastWizardFiles = null, lastWizardMeta = null;
  const stubCore = {
    ...Core,
    openKit: async k => k,
    linkKit: (_k, sel) => ({
      module: new Uint8Array(4), segments: [], sizes: {allocated: 1024, initialized: 512, bss: 512, available: 15360},
      services: new Set(['loadable', 'audio_tick']), extensions: [], numbers: sel.includes('probefx') ? {probefx: {effect: 25, page: 120}} : {},
    }),
    recoverFirmware: async () => ({stock: new Uint8Array(16), selected: null, earlier: false}),
    patchFirmware: async () => new Uint8Array([9, 8, 7, 6]),
  };
  const stubWizard = {
    createWizard: opts => ({
      clearSourceBackup() {}, setFirmwareState() {}, supportsQuickInstall: () => true,
      quickInstall() {}, previewLink: () => false, previewPage: () => null, invalidate() {}, navigate() {},
      capture() { lastWizardFiles = opts.getFiles(); lastWizardMeta = opts.getBuildMeta(); },
    }),
  };
  let wizardInst;
  const wrapWizard = {createWizard: opts => (wizardInst = stubWizard.createWizard(opts))};

  let page;  // what Connect mode gets of the page (connect.mjs); without it here nothing is said of an OP–XY
  const builderPromise = createBuilder({
    core: stubCore, wizardApi: wrapWizard, visuals: Visuals, supportsBrowser: () => true,
    connect: builder => { page = builder; return {supported: false, stop() {}, start() {}, leave() {}}; },
    fetchPackage: async url => {
      fetchedUrls.push(url);
      if (url === 'packages/additive.preview.json') return {ok: true, status: 200, arrayBuffer: async () => additive.preview.slice().buffer};
      const pkg = {'packages/additive.xymod': additive, 'packages/capture.xymod': capture, 'packages/dim.xymod': dim, 'packages/dusk.xymod': dusk}[url];
      if (pkg) {
        const body = serveCorrupt ? new Uint8Array(pkg.bytes.length) : pkg.bytes;
        return {ok: true, status: 200, arrayBuffer: async () => body.buffer.slice(body.byteOffset, body.byteOffset + body.byteLength)};
      }
      return {ok: false, status: 404};
    },
  });
  $('risk-acknowledgement').checked = true;
  $('risk-acknowledgement').onchange();
  $('risk-form').onsubmit({preventDefault() {}});
  await builderPromise;

  // All 3 machines (1 built-in + 2 loadable packages) rendered in the gallery, and not the packaged extension.
  const findChecks = el => [
    ...(el.tagName === 'INPUT' && el.type === 'checkbox' ? [el] : []),
    ...(el.children ?? []).flatMap(findChecks),
  ];
  const checkboxes = findChecks($('machines'));
  const byLabel = name => checkboxes.find(c => c['aria-label'] === 'Include ' + name);
  assert.ok(byLabel('FX') && byLabel('Additive') && byLabel('Nexus'));

  // Load OS file.
  await $('firmware').onchange({target: {files: [{name: 'os.ldr', size: 16, arrayBuffer: async () => new ArrayBuffer(16)}]}});

  // Nexus requires content.someday -> surfaced cleanly and blocks Build!
  assert.equal($('build').disabled, true);
  assert.match($('selection-warning').textContent, /requires content\.someday/);

  // Deselect Nexus -> FX + Additive is buildable!
  byLabel('Nexus').checked = false;
  byLabel('Nexus').onchange();
  assert.equal($('build').disabled, false);

  // Corrupt package download is rejected before producing a build.
  serveCorrupt = true;
  await $('build').onclick();
  assert.match($('status').textContent, /SHA-256 mismatch/);
  wizardInst.capture();
  assert.equal(lastWizardFiles, null);

  // So does the file of a mod that is on the OP–XY and not chosen; it is fetched once.
  await assert.rejects(page.modFiles(['capture']), /SHA-256 mismatch/);
  serveCorrupt = false;
  fetchedUrls = [];
  for (let i = 0; i < 2; i++) assert.deepEqual([...await page.modFiles(['capture', 'mine'])], [['capture', capture.bytes]]);
  assert.deepEqual(fetchedUrls, ['packages/capture.xymod']); fetchedUrls = [];

  // Valid download fetches packages/additive.xymod on demand and caches it; its content stays in it: nothing of it
  // below content/, and stock's catalog unchanged (the base serves them from the .xymod).
  await $('build').onclick();
  assert.deepEqual(fetchedUrls, ['packages/additive.xymod']);
  wizardInst.capture();
  assert.equal($('status').textContent, '');
  assert.ok(lastWizardFiles['os.ldr']);
  const {channel, interface: offers} = JSON.parse(dec.decode(lastWizardFiles['build.json']));
  assert.deepEqual([channel, offers], ['stable', kitData.loader.interface]);
  assert.deepEqual(Object.keys(lastWizardFiles).filter(path => path.startsWith('content/')), ['content/op1_factory.json']);
  assert.deepEqual(lastWizardFiles['open-xy/modules/additive.xymod'], additive.bytes);
  assert.deepEqual(lastWizardMeta, {loadableIds: ['additive'], hasLoader: true, numberRules: kitData.profile.identities, numberPages: Core.ownPages(kitData), packagedIds: ['additive', 'capture', 'nexus', 'dim', 'dusk'],
    numbers: {probefx: {effect: 25, page: 120}}});
  const factory = JSON.parse(dec.decode(lastWizardFiles['content/op1_factory.json']));
  assert.deepEqual(factory.engine_types, [{type: 'prism'}]);
  assert.deepEqual(factory.fx_types, [{type: 'delay'}, {type: 'fx', id: 25, default_params: [0, 0, 0, 0, 0, 0, 0, 0]}]);

  // The packaged extension is on the Extensions page alone, off until chosen, with its author, size and source.
  const texts = el => typeof el === 'string' ? [el] : [el.textContent, ...el.children.flatMap(texts)].filter(Boolean);
  const extension = () => findChecks($('extensions'))[0];
  assert.ok(!byLabel('Retrospective capture'));
  assert.equal(findChecks($('extensions')).length, 1);
  assert.equal(extension()['aria-label'], 'Include Retrospective capture');
  assert.equal(extension().checked, false);
  assert.deepEqual(texts($('extensions')).filter(text => /someone|KiB|Community/.test(text)),
    ['someone', (capture.pkg.bytes / 1024).toFixed(1) + ' KiB', 'Community']);
  assert.equal($('extension-name').textContent, 'Retrospective capture');
  assert.equal($('extension-tag').hidden, false);
  assert.ok(texts($('extension-source')).includes('@someone'));

  // Chosen, it counts as an extension; a preset of the machines leaves it on.
  extension().checked = true; extension().onchange();
  assert.deepEqual([$('selection-count').textContent, $('extension-count').textContent], ['2 selected', '1 selected']);
  assert.deepEqual(texts($('build-selection')).slice(0, 4), ['Machines', 'FX, Additive', 'Extensions', 'Retrospective capture']);
  $('preset-name').value = 'Both'; $('preset-form').onsubmit({preventDefault() {}});
  assert.equal($('preset-message').textContent, 'Saved “Both”: 2 machines.');
  $('presets-list').children[0].children[0].onclick();
  assert.equal(extension().checked, true);

  // Without a machine it builds alone, and the way to its page stays open.
  for (const name of ['FX', 'Additive']) {
    const check = findChecks($('machines')).find(c => c['aria-label'] === 'Include ' + name);
    check.checked = false; check.onchange();
  }
  assert.deepEqual([$('selection-count').textContent, $('choose-extensions').disabled, $('build').disabled], ['0 selected', false, false]);
  await $('build').onclick();
  wizardInst.capture();
  assert.deepEqual(lastWizardMeta.loadableIds, ['capture']);
  assert.deepEqual(lastWizardFiles['open-xy/modules/capture.xymod'], capture.bytes);
  const layout = JSON.parse(dec.decode(lastWizardFiles['layout.json']));
  assert.deepEqual([layout.selected, layout.extensions], [['capture'], []]);
  extension().checked = false; extension().onchange();
  assert.deepEqual([$('build').disabled, $('build-reason').textContent, $('choose-extensions').disabled], [true, 'Choose at least one machine.', false]);

  // What is on a connected OP–XY says so, on or off; ticking turns it on or off, Remove has the next Install delete it.
  const tags = () => ['machines', 'extensions'].map(id => texts($(id)).filter(text => /^(Installed|Will be)/.test(text)));
  const click = name => { const check = findChecks($('machines')).find(c => c['aria-label'] === 'Include ' + name); check.checked = !check.checked; check.onchange(); };
  const buttons = () => ['inspect-select', 'inspect-remove'].map(id => $(id).hidden ? null : $(id).textContent);
  const findFace = (el, id) => el.className === 'card-open' && el.dataset.id === id ? el : (el.children ?? []).map(c => findFace(c, id)).find(Boolean);
  await findFace($('machines'), 'additive').onclick();
  assert.deepEqual([tags(), buttons()], [[[], []], ['Add to selection', null]]);
  page.present(['additive', 'capture', 'mine']);
  assert.deepEqual([tags(), buttons()], [[['Installed, off'], ['Installed, off']], ['Turn on', 'Remove']]);
  assert.equal($('build').disabled, false);  // turning the last one off is a change to install
  click('Additive');
  assert.deepEqual([tags()[0], buttons()], [['Installed'], ['Turn off', 'Remove']]);
  $('inspect-remove').onclick();
  assert.deepEqual([tags()[0], buttons(), page.removing(), page.loadable()], [['Will be removed'], [null, 'Don’t remove'], ['additive'], []]);
  $('inspect-remove').onclick();  // on again, as before
  assert.deepEqual([tags()[0], page.removing(), page.loadable()], [['Installed'], [], ['additive']]);
  $('inspect-remove').onclick(); click('Additive');  // ticking keeps it
  assert.deepEqual([tags()[0], page.removing()], [['Installed'], []]);
  $('extension-remove').onclick();
  assert.deepEqual([tags()[1], page.removing(), $('extension-remove').textContent], [['Will be removed'], ['capture'], 'Don’t remove']);
  $('extension-remove').onclick();
  assert.deepEqual([tags()[1], extension().checked], [['Installed, off'], false]);
  $('extension-remove').onclick(); page.present(['additive']);  // gone from the OP–XY
  assert.deepEqual([tags(), page.removing(), $('extension-remove').hidden], [[['Installed'], []], [], true]);
  page.present([]);
  assert.deepEqual([tags(), buttons()], [[[], []], ['Remove from selection', null]]);

  // A preset saved while capture was a machine chooses its file again, says so, and then matches the selection.
  const old = () => $('presets-list').children.find(item => item.children[0].children[0].textContent === 'Old');
  old().children[0].onclick();
  assert.equal(extension().checked, true);
  assert.match($('status').textContent, /“Old”: 2 machines selected, with Retrospective capture\./);
  $('preset-name').value = 'Again'; $('preset-form').onsubmit({preventDefault() {}});
  assert.deepEqual([old().children[0].children[1].textContent, old().children[1].disabled], ['2 machines · 1 extension', true]);

  // So does a layout without machines that names it among its extensions.
  extension().checked = false; extension().onchange();
  const numbersOnly = utf8.encode(JSON.stringify({format: 'opxy-layout/1', profile: kitData.profile.id, extensions: ['capture'], machines: {}}));
  await $('restore').onchange({target: {value: 'layout.json', files: [{name: 'layout.json', size: numbersOnly.length,
    arrayBuffer: async () => numbersOnly.buffer.slice(numbersOnly.byteOffset, numbersOnly.byteOffset + numbersOnly.byteLength)}]}});
  assert.match($('status').textContent, /^Layout loaded/);
  assert.equal(extension().checked, true);

  // Grayscale for all installs Additive's file in grayscale: its artwork recoloured, the rest as published. Connect
  // counts that file as installed, and the published one as old; back in colour the published bytes are installed.
  const published = additive.bytes;
  const grey = await Core.lookedXymod(published, {...Core.packageMachine(additive.pkg), artwork: additiveArt}, 'grayscale');
  assert.ok(grey);
  if (!byLabel('Additive').checked) click('Additive');
  assert.ok(page.loadable().includes('additive'));
  const none = new Map();
  assert.equal(page.prepare(none, page.loadable()), null);  // in colour there is nothing to work out
  assert.deepEqual((await page.modFiles(['additive'])).get('additive'), published);
  $('grayscale-graphics').checked = true; $('grayscale-graphics').onchange();
  assert.equal($('grayscale-graphics').checked, true);
  const progress = [];
  await page.prepare(none, page.loadable(), (done, total) => progress.push([done, total]));
  assert.deepEqual(progress, [[0, 1], [1, 1]]);  // Connect says how far it is
  assert.equal(page.prepare(none, page.loadable()), null);  // worked out once
  const row = () => page.kit().packages.packages.find(p => p.id === 'additive');
  assert.deepEqual([row().crc32, row().sha256], [Core.xymodCrc32(grey), await Core.sha256(grey)]);
  assert.deepEqual((await page.modFiles(['additive'])).get('additive'), grey);
  await $('build').onclick(); wizardInst.capture();
  assert.deepEqual(lastWizardFiles['open-xy/modules/additive.xymod'], grey);
  const hashes = JSON.parse(dec.decode(lastWizardFiles['build.json'])).files;
  assert.equal(hashes['open-xy/modules/additive.xymod'], await Core.sha256(grey));
  $('grayscale-graphics').checked = false; $('grayscale-graphics').onchange();
  assert.deepEqual([row().crc32, row().sha256], [additive.pkg.crc32, additive.pkg.sha256]);
  await $('build').onclick(); wizardInst.capture();
  assert.deepEqual(lastWizardFiles['open-xy/modules/additive.xymod'], published);
  // It doesn't say the file keeps its colours: it is recoloured.
  $('grayscale-graphics').checked = true; $('grayscale-graphics').onchange();
  assert.ok(texts($('build-selection')).includes('Grayscale'));
  assert.doesNotMatch($('graphics-note').textContent, /colour/);
  $('grayscale-graphics').checked = false; $('grayscale-graphics').onchange();

  // A look difference alone updates only a chosen machine; one not chosen only for a newer release, and a copy in either
  // look of this one is up to date for it.
  const greyCrc = Core.xymodCrc32(grey), oldCrc = '0badf00d';
  const updates = (crc32, chosen = page.loadable()) => installPlan(Client, page.kit(), {library: [], openXy: {loader: 'yes'},
    known: [additive.pkg.crc32, greyCrc, oldCrc], mods: {files: [{id: 'additive', name: 'Additive', crc32}], settings: {state: 'ok', on: new Set()}}},
  chosen, '1.0').notes.filter(note => note.startsWith('Updates'));
  const holding = crc32 => new Map([['additive', crc32]]);
  // Grayscale ticked and only a machine without a screen chosen (capture): the colour file on the OP–XY stays, unfetched.
  // (Grayscale is ticked while Additive is selected: with only capture, there is no screen to tick it for.)
  $('grayscale-graphics').checked = true; $('grayscale-graphics').onchange();
  click('Additive');
  assert.deepEqual([extension().checked, page.loadable()], [true, ['capture']]);
  fetchedUrls = [];
  assert.equal(page.prepare(holding(additive.pkg.crc32), page.loadable()), null);
  assert.deepEqual([updates(additive.pkg.crc32), updates(greyCrc), updates(oldCrc)], [[], [], ['Updates Additive']]);
  assert.deepEqual((await page.modFiles(['additive'])).get('additive'), grey);  // a newer release goes in the look chosen
  // A next visit defaulting to colour, with the gray file on the OP–XY: up to date while Additive isn't chosen; chosen,
  // it is updated to colour.
  click('Additive'); $('grayscale-graphics').checked = false; $('grayscale-graphics').onchange(); click('Additive');
  assert.equal(page.loadable().includes('additive'), false);
  await page.prepare(holding(greyCrc), page.loadable());
  assert.deepEqual(page.kit().packages.packages.find(p => p.id === 'additive').looks, [additive.pkg.crc32, greyCrc]);
  assert.deepEqual([updates(greyCrc), updates(additive.pkg.crc32), updates(oldCrc)], [[], [], ['Updates Additive']]);
  click('Additive');
  assert.deepEqual([updates(greyCrc), updates(additive.pkg.crc32)], [['Updates Additive'], []]);

  // A preview the site doesn't have keeps its machine in colour for good: the build installs its published file and
  // goes on, and the note, summary and download page say it isn't grayscale.
  click('Dim'); $('grayscale-graphics').checked = true; $('grayscale-graphics').onchange(); click('Additive');
  assert.deepEqual(page.loadable().sort(), ['capture', 'dim']);
  // Its side panel finds the preview missing first: the note says so at once.
  assert.doesNotMatch($('graphics-note').textContent, /Dim/);
  await findFace($('machines'), 'dim').onclick();
  await new Promise(resolve => setTimeout(resolve, 0));
  assert.match($('graphics-note').textContent, /Dim stay in colour/);
  // Two found together while building (Dusk's not seen before) redraw the machine list once.
  click('Dusk');
  let redraws = 0;
  const machinesList = $('machines'), draw = machinesList.replaceChildren;
  machinesList.replaceChildren = function (...c) { redraws++; return draw.apply(this, c); };
  // Hold the redraw timer until both file checks settle. Real digest timings
  // can put the two results in different timer turns on a busy host.
  t.mock.timers.enable({apis: ['setTimeout']});
  try {
    await $('build').onclick(); wizardInst.capture();
    assert.equal(redraws, 0);
    t.mock.timers.tick(0);
  } finally {
    t.mock.timers.reset();
    machinesList.replaceChildren = draw;
  }
  assert.equal(redraws, 1);
  assert.match($('graphics-note').textContent, /Dim, Dusk stay in colour/);
  assert.deepEqual(lastWizardFiles['open-xy/modules/dusk.xymod'], dusk.bytes);
  assert.deepEqual(lastWizardFiles['open-xy/modules/dim.xymod'], dim.bytes);
  assert.match($('graphics-note').textContent, /Dim, Dusk stay in colour: their files can’t be recoloured here, so they install as published\./);
  assert.ok(texts($('build-selection')).includes('Original designs'));
  assert.doesNotMatch($('download-summary').textContent, /Grayscale/);
  assert.equal(page.prepare(new Map(), page.loadable()), null);  // nothing left to fetch for it
});

test('loader bases hide experimental expanded memory and fall back to standard on saved layouts or OS; compiled-in bases keep it', async t => {
  const realProfile = JSON.parse(readFileSync(new URL('../profiles/opxy-1.2.1.json', import.meta.url), 'utf8'));
  assert.equal(Core.offersExpandedMemory(realProfile), true);
  const expandedReserved = realProfile.experimental_memory.reserved_bytes;
  const stockCatalog = utf8.encode('{"engine_types":[{"type":"prism"}],"fx_types":[{"type":"delay"}],"seq_types":[{"type":"arpeggio"}]}');
  const profile = {
    ...realProfile,
    stock_bytes: 16, stock_sha256: '0'.repeat(64),
    stock_catalog_sha256: await Core.sha256(stockCatalog),
    stock_catalog_inserts: {engine_types: 33, fx_types: 63, seq_types: 97},
  };
  const fxMachine = {
    id: 'probefx', prefix: 'probefx', name: 'FX', kind: 'effect', description: 'Built-in FX',
    origin: 'personal', controls: ['Mix'], positions: [0], pages: false, identity: {effect: 25, page: 120},
    catalog: ',{"type":"fx","id":25,"default_params":[0,0,0,0,0,0,0,0]}',
  };
  const baseKit = {
    format: 'opxy-browser-kit/1', version: '0.0.8', profile, fixed: {}, notices: 'Test',
    stockCatalog: btoa(dec.decode(stockCatalog)), screenTemplate: '<svg></svg>',
    machines: [fxMachine], objects: [], extensions: [],
  };
  const loaderKit = {
    ...baseKit,
    loader: {
      interface: '1.0', abi: [1, 0], format: 4, device: 'op-xy', os: '1.2.1',
      slots: 144, rowBytes: 172, companionBytes: 16, asset: 'xymod.svg',
      genericPage: '<svg/>', genericPageSha256: await Core.sha256(utf8.encode('<svg/>')),
      capabilities: ['memory.voices'], exports: [],
    },
    packages: {
      schema: 'open-xy.catalog-packages', schema_version: 1, device: 'op-xy', format: 4, interface: '1.0',
      imports: {'open-xy': '1.0'}, packages: [],
    },
  };

  // Core.readLayout: compiled-in kit accepts expanded memory; loader kit treats it as unavailable.
  const expandedLayout = {
    format: 'opxy-layout/1', profile: profile.id, selected: ['probefx'], extensions: [],
    memory: 'expanded', reserved_bytes: expandedReserved, machines: {probefx: {effect: 25, page: 120}},
  };
  assert.equal(Core.readLayout(baseKit, expandedLayout).expanded, true);
  assert.equal(Core.readLayout(loaderKit, expandedLayout).expanded, undefined);
  assert.equal(Core.readLayout(loaderKit, expandedLayout).memoryUnavailable, expandedReserved);

  async function mountBuilder(kitValue, savedSelection = null) {
    class Element {
      constructor() {
        this.children = []; this.dataset = {}; this.style = {setProperty() {}}; this.hidden = false; this.disabled = false;
        this.checked = false; this.value = ''; this.textContent = ''; this._classes = new Set();
        this.classList = {
          toggle: (c, v) => v ? this._classes.add(c) : this._classes.delete(c),
          add: c => this._classes.add(c), remove: c => this._classes.delete(c),
          contains: c => this._classes.has(c),
        };
      }
      setAttribute(k, v) { this[k] = v; }
      getAttribute(k) { return this[k] ?? null; }
      removeAttribute(k) { delete this[k]; }
      append(...c) { this.children.push(...c); }
      replaceChildren(...c) { this.children = c; }
      addEventListener() {}
      showModal() {} close() {} focus() {} click() {}
      get isConnected() { return true; }
      get parentElement() { return new Element(); }
      cloneNode() { return new Element(); }
      querySelector(sel) {
        if (!this._q) this._q = new Map();
        if (!this._q.has(sel)) this._q.set(sel, new Element());
        return this._q.get(sel);
      }
      querySelectorAll() { return []; }
      closest() { return new Element(); }
      reportValidity() { return true; }
    }
    const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');
    const elements = new Map([...html.matchAll(/\bid="([^"]+)"[^>]*>/g)].map(([, id]) => [id, new Element()]));
    elements.set('kit-data', new Element());
    const $ = id => { assert.ok(elements.has(id), id); return elements.get(id); };
    const steps = [1, 2, 3, 4].map(s => Object.assign(new Element(), {dataset: {step: String(s)}}));
    const pages = [1, 2, 3, 4, 5].map(p => Object.assign(new Element(), {dataset: {page: String(p)}}));
    $('kit-data').textContent = JSON.stringify(kitValue);
    const store = new Map();
    if (savedSelection) store.set('open-xy-selection', JSON.stringify(savedSelection));
    const globals = {
      document: {
        getElementById: $, addEventListener() {}, createElement: tag => Object.assign(new Element(), {tagName: tag.toUpperCase()}),
        createElementNS: () => new Element(),
        querySelectorAll: s => ({'[data-page]': pages, '.steps button': steps, '[data-step]': steps}[s] ?? []),
        querySelector: s => {
          const st = /data-step="(\d)"/.exec(s); if (st) return steps[Number(st[1]) - 1];
          const pg = /data-page="(\d)"/.exec(s); return pg ? pages[Number(pg[1]) - 1] : new Element();
        },
      },
      window: {addEventListener() {}},
      localStorage: {getItem: k => store.get(k) ?? null, setItem: (k, v) => store.set(k, String(v))},
      location: {pathname: '/', search: '', hash: ''},
      history: {replaceState() {}},
      matchMedia: () => ({matches: true}),
      isSecureContext: true,
      navigator: {requestMIDIAccess() {}, usb: {requestDevice() {}}},
      URL: {createObjectURL: () => 'blob:test', revokeObjectURL() {}},
      Blob,
    };
    const prevs = Object.entries(globals).map(([k, v]) => {
      const prev = Object.getOwnPropertyDescriptor(globalThis, k);
      Object.defineProperty(globalThis, k, {value: v, configurable: true});
      return [k, prev];
    });
    const restoreGlobals = () => {
      for (const [k, prev] of prevs) prev ? Object.defineProperty(globalThis, k, prev) : delete globalThis[k];
    };
    t.after(restoreGlobals);
    const stubCore = {
      ...Core,
      openKit: async k => k,
      linkKit: (_k, sel) => ({
        module: new Uint8Array(4), segments: [], sizes: {allocated: 1024, initialized: 512, bss: 512, available: 15360},
        services: new Set(kitValue.loader ? ['loadable', 'audio_tick'] : []), extensions: [],
        numbers: sel.includes('probefx') ? {probefx: {effect: 25, page: 120}} : {},
      }),
      recoverFirmware: async () => ({stock: new Uint8Array(16), selected: ['probefx'], extensions: [], memory: 'expanded', earlier: false}),
      patchFirmware: async () => new Uint8Array([9, 8, 7, 6]),
    };
    const stubWizard = {
      createWizard: () => ({
        clearSourceBackup() {}, setFirmwareState() {}, supportsQuickInstall: () => true,
        quickInstall() {}, previewLink: () => false, previewPage: () => null, invalidate() {}, navigate() {},
      }),
    };
    const ready = createBuilder({core: stubCore, wizardApi: stubWizard, visuals: Visuals, supportsBrowser: () => true});
    $('risk-acknowledgement').checked = true;
    $('risk-acknowledgement').onchange();
    $('risk-form').onsubmit({preventDefault() {}});
    await ready;
    return {$, restoreGlobals};
  }

  // 1. Loader base: expanded memory hidden/disabled even when localStorage had expandedMemory: true.
  {
    const {$, restoreGlobals} = await mountBuilder(loaderKit, {
      format: 'opxy-selection/1', profile: profile.id, selected: ['probefx'], extensions: [], expandedMemory: true,
    });
    assert.equal($('expanded-memory-option').hidden, true);
    assert.equal($('expanded-memory').disabled, true);
    assert.equal($('expanded-memory').checked, false);

    // Loading an expanded-memory open-xy OS keeps standard memory and explains why.
    await $('firmware').onchange({target: {files: [{name: 'os.ldr', size: 16, arrayBuffer: async () => new ArrayBuffer(16)}]}});
    assert.equal($('expanded-memory').checked, false);
    assert.equal($('expanded-memory').disabled, true);
    assert.match($('firmware-result').textContent, /experimental expanded memory.*standard memory/i);

    // Restoring an expanded-memory layout.json falls back to standard memory with a visible note.
    const layoutBytes = utf8.encode(JSON.stringify(expandedLayout));
    await $('restore').onchange({target: {
      value: 'layout.json',
      files: [{name: 'layout.json', size: layoutBytes.length, arrayBuffer: async () => layoutBytes.buffer.slice(layoutBytes.byteOffset, layoutBytes.byteOffset + layoutBytes.byteLength)}],
    }});
    assert.equal($('expanded-memory').checked, false);
    assert.match($('status').textContent, /experimental memory.*standard memory/i);
    restoreGlobals();
  }

  // With full memory offered, a loader base starts with it, also where expanded memory was saved, and keeps a saved
  // choice of standard memory.
  const fullKit = {...loaderKit, fullMemory: {
    ...JSON.parse(readFileSync(new URL('../profiles/opxy-1.2.1-full-memory.json', import.meta.url), 'utf8')),
    stock_sha256: profile.stock_sha256}};
  const saved = {format: 'opxy-selection/1', profile: profile.id, selected: ['probefx'], extensions: []};
  for (const [selection, full] of [[null, true], [{...saved, expandedMemory: true}, true],
    [{...saved, memoryMode: 'standard'}, false], [{...saved, memoryMode: 'full'}, true]]) {
    const {$, restoreGlobals} = await mountBuilder(fullKit, selection);
    assert.equal($('expanded-memory-option').hidden, true);
    assert.equal($('full-memory-option').hidden, false);
    assert.equal($('full-memory').checked, full);
    restoreGlobals();
  }

  // 2. Compiled-in base (no loader): still offers expanded memory, visible and on by default.
  {
    const {$, restoreGlobals} = await mountBuilder(baseKit, null);
    assert.equal($('expanded-memory-option').hidden, false);
    assert.equal($('expanded-memory').disabled, false);
    assert.equal($('expanded-memory').checked, true);
    restoreGlobals();
  }
});

test('a stereo recorder needs a compatible loader, CPU and exclusive MIX controls', () => {
  const pkg = {id: 'album', name: 'Album', kind: 'extension', format: 4, interface: '1.11', needs: ['recorder.stereo']};
  const kit = {loader: {capabilities: ['recorder.stereo'], format: 4, interface: '1.11'}, packages: {packages: [pkg]}};
  const linked = {services: new Set(['loadable', 'multi_lfo', 'aux', 'output_slack'])};
  const select = () => Core.checkLoadableSelection(kit, linked, ['album']);
  assert.deepEqual(select().packages, [pkg]);
  assert.deepEqual(Core.loadableExtensions(kit)[0].claims, ['mix_recorder']);
  kit.loader.interface = '1.10';
  assert.throws(select, /newer Open-XY/);
  kit.loader.interface = '1.11';
  kit.extensions = [{id: 'other', claims: ['mix_recorder']}];
  linked.extensions = ['other'];
  assert.throws(select, /only one/);
  linked.extensions = [];
  linked.services.delete('output_slack');
  assert.throws(select, /enable CPU/);
  kit.loader.capabilities = [];
  assert.throws(select, /update the loader/);
});
