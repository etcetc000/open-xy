import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Client from '../builder/xy-forever.mjs';
import {assignNumbers, numbersFit, parseState} from '../builder/core.mjs';
import {buildNumbers, createConnect, deviceChoices, errorState, getXyForever, installPlan, olderPlan, readDevice} from '../builder/connect.mjs';
import {supportsSerial} from '../builder/browser.mjs';

const {XyfError} = Client;
const failure = code => new XyfError(code, code);
const named = name => new DOMException(name, name);
const NUMBERS = {karplus: {engine: 40, page: 60}};
const json = value => new TextEncoder().encode(JSON.stringify(value));
const mod = (id, more = {}) => ({id, name: id, kind: 'synth', version: '1.0', problem: null, ...more});
const settings = (state, ...on) => ({state, on: new Set(on)});
const pkg = (id, kind = 'synth') => ({id, kind, name: id});
const {identities: IDENTITIES} = JSON.parse(readFileSync(new URL('../profiles/opxy-1.2.1.json', import.meta.url), 'utf8'));
const KIT = {profile: {id: 'opxy-1.2.1', stock_bytes: 100, identities: IDENTITIES}, machines: [], fixed: {}, packages: {packages: [pkg('karplus'), pkg('moth'), pkg('cape', 'extension')]}};

class Element extends EventTarget {
  children = []; files = []; value = ''; dataset = {}; style = {}; hidden = false; textContent = '';
  replaceChildren(...children) { this.children = children; }
  contains(other) { return this.children.includes(other); }
  setAttribute(name, value) { this[name] = value; }
  removeAttribute(name) { delete this[name]; }
  focus() { document.activeElement = this; }
}

// The screen with a client and an OP–XY that only answer what the test says.
function screen(t, {library = [], mods = {files: [], settings: settings('ok')}, files = {}, os = new Uint8Array(100),
  open = () => {}, granted = false, selection = [], info = {}, load, kit = KIT, kept = {}, remembered = false, installed = true} = {}) {
  const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');
  const elements = new Map([...html.matchAll(/\bid="(connect-[^"]+)"/g)].map(([, id]) => [id, new Element()]));
  const previous = Object.getOwnPropertyDescriptor(globalThis, 'document');
  const document = {getElementById: id => elements.get(id), createElement: () => new Element(), activeElement: null};
  Object.defineProperty(globalThis, 'document', {value: document, configurable: true});
  t.after(() => previous ? Object.defineProperty(globalThis, 'document', previous) : delete globalThis.document);
  const port = {getInfo: () => Client.USB_FILTERS[0]};
  const serial = Object.assign(new EventTarget(), {getPorts: async () => granted ? [port] : [], requestPort: async () => port});
  const stored = new Map(Object.entries({...(installed ? {'open-xy-installed': '["installed here"]'} : {}), ...kept}));
  const storage = {getItem: key => stored.get(key) ?? null, setItem: (key, value) => stored.set(key, value), removeItem: key => stored.delete(key)};
  const f = {serial, stored, deleted: [], locks: [], builds: 0, opened: 0, closed: 0, nexts: 0, used: [], present: [], removing: [], loaded: [], calls: [], timers: [], selection, hasOs: false, open, mods, os};
  const connection = () => {
    const c = {connected: true, info, onAsk(listener) { f.ask = listener; },
      async close() { c.connected = false; f.closed++; },
      async readFile(path) {
        f.calls.push(path);
        // An Open-XY's record, as one this browser installed (unknownOpenXy), unless the test says otherwise.
        if (!files[path] && installed && path.endsWith('/manifest.json')) return json({sha256: 'installed here'});
        if (!files[path]) throw failure('not_found'); return files[path];
      },
      async writeFile(path, data) { files[path] = data; }, async deleteFile(path) { f.calls.push('delete ' + path); delete files[path]; }, async listDir() { throw failure('not_found'); }};
    return f.connection = c;
  };
  let startup = 'opxy-121';
  const client = {...Client, firmwareRefusal: () => null, libraryBases: async () => library, configGet: async () => ({base: startup, write: 'saved', packs: {on: null, deleted: f.deleted}}),
    async savePackChanges(c, changes) { if (f.unmarked) throw f.unmarked; f.deleted = changes.map(({pack}) => pack.id); },
    // An install: the build is only its mods' IDs. `f.cut` throws in place of the firmware's write.
    parseOpenXyZip: async ids => ({osLdr: Uint8Array.of(1), content: new Map(), mods: new Map(ids.map(id => [id, new Uint8Array(32)])), numbers: new Map()}),
    freeSpace: async () => 1e9, checkMods: async () => {}, setStartup: async (c, id) => { startup = id; },
    async addOpenXyFirmware(c, {mods, numbers}) {
      if (f.cut) { f.connection.connected = false; throw f.cut; }
      if (numbers.size) files['/yaffs2/open-xy/state.json'] = json({schema: 'open-xy.state', schema_version: 1,
        numbers: Object.fromEntries([...numbers].map(([id, {pool, number, page}]) => [id, {[pool]: number, page}]))});
      library = [...library.filter(entry => entry.id !== 'user-open-xy'), {id: 'user-open-xy', name: 'Open-XY', kind: 'open-xy', loader: 'yes'}];
      f.mods = {files: [...mods.keys()].map(id => mod(id)), settings: settings('ok', ...mods.keys())};
      return {id: 'user-open-xy', mods: 'on'};
    },
    startFirmware: async () => { f.started = startup; },
    installedMods: async () => f.mods, modProblems: () => new Map(),
    readStockOs: async (c, {onProgress}) => { onProgress(40); f.half = f.$('connect-reading').textContent; return f.os; },
    async connectWebSerial({choose, serial}) {
      if (choose) await serial.requestPort();
      await f.open(); f.opened++; return connection();
    }};
  f.client = client;
  // As the page's own build does, it leaves every number it gave.
  const builder = {kit: () => kit, selection: () => f.selection, numbers: () => ({...kit.fixed, ...f.used.at(-1)?.numbers}), remembered: () => remembered, hasOs: () => f.hasOs, next: () => f.nexts++,
    loadable: () => f.selection, summary: () => ({version: '1.0', machines: f.selection.length, extensions: 0}),
    build: async () => { f.builds++; return f.selection; }, installing: on => f.locks.push(on), install: () => { f.connect.start(4); return f.connect.install(); },
    async loadOs(bytes) { f.loaded.push(bytes); return f.hasOs = bytes.length === 100; },
    present(ids) { f.present = ids; f.removing = f.removing.filter(id => ids.includes(id)); }, removing: () => f.removing,
    use({on, numbers}) { f.used.push({on, numbers}); if (on) f.selection = on; }};
  f.$ = id => elements.get(id);
  f.state = () => f.$('connect-screen').dataset.state;
  f.settle = async () => { for (let i = 0; i < 30; i++) await Promise.resolve(); await new Promise(setImmediate); };
  f.until = async state => { for (let i = 0; i < 200 && f.state() !== state; i++) await new Promise(resolve => setTimeout(resolve, 2)); assert.equal(f.state(), state); };
  f.later = async () => { for (const run of f.timers.splice(0)) run(); await f.settle(); };
  f.click = async label => {
    const button = f.$('connect-actions').children.find(b => b.textContent === label);
    assert.ok(button, 'Missing action: ' + label); await button.onclick(); await f.settle();
  };
  f.connect = createConnect(builder, {load: load ?? (async () => client), serial, visuals: {device: () => new Element()}, storage,
    later: run => f.timers.push(run), clock: () => f.now ?? Date.now()});
  return f;
}

test('Connect reads the OP–XY, fills the builder and goes on', async t => {
  const f = screen(t, {files: {'/yaffs2/open-xy/state.json': json({schema: 'open-xy.state', schema_version: 1, numbers: NUMBERS})},
    mods: {files: [mod('karplus'), mod('moth')], settings: settings('ok', 'karplus')}});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'idle'); assert.equal(f.opened, 0);  // no port allowed yet: the browser asks for a click
  await f.click('Connect');
  assert.equal(f.state(), 'connected'); assert.equal(f.nexts, 1); assert.match(f.half, /OS 1\.2\.1 · 0\.0 of 0\.0 MB/);
  assert.deepEqual(f.used, [{on: ['karplus'], numbers: NUMBERS}]); assert.equal(f.loaded.length, 1);
  assert.equal(f.$('connect-state').textContent, 'OP–XY connected');
  f.connect.stop();
  assert.equal(f.closed, 1); assert.equal(f.$('connect-state').hidden, true);
  f.connect.start(1, true); await f.settle();
  assert.notEqual(f.state(), 'idle');  // straight from XY Forever: nothing to switch on
});

test('an OP–XY this site was allowed before is found without a click', async t => {
  const f = screen(t, {granted: true});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'connected'); assert.equal(f.nexts, 1);
  assert.equal(f.used[0].on, null);  // nothing of Open-XY on it: this browser's choice stays
});

test('a pulled cable: the screen says so, and coming back keeps what was changed meanwhile', async t => {
  const f = screen(t, {granted: true, mods: {files: [mod('karplus')], settings: settings('ok', 'karplus')}});
  f.connect.start(); await f.settle();
  const back = async () => { f.serial.dispatchEvent(new Event('connect')); await f.later(); };
  const pull = async () => { f.connection.connected = false; f.serial.dispatchEvent(new Event('disconnect')); await f.later(); };
  await pull(); assert.equal(f.state(), 'lost'); assert.equal(f.$('connect-state').textContent, 'OP–XY not connected');
  f.mods = {files: [mod('karplus'), mod('moth')], settings: settings('ok', 'moth')};
  await back(); assert.equal(f.state(), 'connected');
  assert.deepEqual(f.selection, ['moth']);
  f.selection = ['moth', 'karplus'];
  await pull(); await back();
  assert.deepEqual(f.selection, ['moth', 'karplus']); assert.equal(f.used.at(-1).on, null);
  assert.equal(f.loaded.length, 1); assert.equal(f.nexts, 1);  // the OS is read once, and the page moves on by itself once
});

test('unplugged partway, the read stops there', async t => {
  const f = screen(t, {granted: true});
  Object.defineProperty(f, 'os', {get() { throw failure('disconnected'); }});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'lost'); assert.deepEqual(f.used, []); assert.equal(f.closed, 1);
});

test('in use elsewhere: it looks again until the port is free', async t => {
  const f = screen(t, {granted: true, open: () => { throw failure('in_use'); }});
  f.connect.start(); await f.settle(); assert.equal(f.state(), 'inUse');
  await f.later(); assert.equal(f.state(), 'inUse');
  f.open = () => {}; await f.later(); assert.equal(f.state(), 'connected');
});

test('what can go wrong each has its own screen', async t => {
  for (const [state, options] of Object.entries({
    notChosen: {open() { throw named('NotFoundError'); }}, noAnswer: {open() { throw failure('timeout'); }},
    declined: {open() { throw failure('declined'); }}, serialOff: {open() { throw failure('serial_off'); }},
    outdated: {info: {outdated: true}}, noOs: {os: null}, failed: {open() { throw new Error('Something else'); }},
  })) await t.test(state, async t => {
    const f = screen(t, options);
    f.connect.start(); await f.settle(); await f.click('Connect');
    assert.equal(f.state(), state); assert.equal(f.nexts, 0); assert.equal(f.loaded.length, 0);
    if (state === 'failed') assert.equal(f.$('connect-detail').textContent, 'Something else');
  });
  assert.equal(errorState(Client, failure('disconnected'), true), 'lost');
});

test('with no copy of 1.2.1, the OS comes out of an Open-XY in its library', async t => {
  const f = screen(t, {granted: true, os: null, library: [{id: 'user-open-xy', kind: 'open-xy', source: null}],
    files: {'/yaffs2/xy-forever/firmware/user-open-xy/os.ldr': new Uint8Array(100)}});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'connected'); assert.equal(f.loaded.length, 1);
});

test('damaged settings stop on the screen and keep this browser’s choice', async t => {
  const f = screen(t, {granted: true, selection: ['moth'], mods: {files: [mod('karplus')], settings: settings('damaged')},
    files: {'/yaffs2/open-xy/state.json': json('?')}});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'connected'); assert.equal(f.nexts, 0); assert.deepEqual(f.selection, ['moth']);
  assert.deepEqual(f.$('connect-notes').children.map(li => li.textContent.split(',')[0].split('.')[0]),
    ['Its settings are damaged', 'Its machine numbers are damaged']);
  await f.click('Choose machines →'); assert.equal(f.nexts, 1);
});

test('a browser without Web Serial gets no Connect', t => {
  const f = screen(t);
  const connect = createConnect({}, {serial: null, visuals: {device: () => new Element()}});
  assert.equal(connect.supported, false); connect.start();
  assert.equal(f.state(), 'unsupported'); assert.equal(f.$('connect-actions').children.length, 0);
  const desktop = {userAgent: 'Chrome', platform: 'MacIntel', maxTouchPoints: 0, serial: {requestPort() {}}};
  assert.equal(supportsSerial(desktop), true); assert.equal(supportsSerial({...desktop, serial: undefined}), false);
  assert.equal(supportsSerial({...desktop, maxTouchPoints: 5}), false);
});

// What an OP–XY holds, as readDevice gives it, and an older Open-XY's numbers beside it.
const holds = (numbers, older = null) => ({numbers: {numbers}, others: older ? [{layout: {machines: older}}] : []});
const FIXED = {fm2op: {engine: 34, page: 82}, macroosc: {engine: 26, page: 83}, ringmod: {effect: 1, page: 21}, timestretch: {engine: 35, page: 7}};

test('the OP–XY’s numbers win; this browser’s stay where free', () => {
  assert.deepEqual(buildNumbers(KIT, holds({karplus: {engine: 140, page: 160}}), {karplus: {engine: 141, page: 161}, moth: {engine: 140, page: 162},
    dust: {engine: 142, page: 163}, echo: {effect: 40, page: 160}, hall: {effect: 41, page: 21}, delay: {effect: 42, page: 21}, scales: {player: 14, page: 164}}),
  {karplus: {engine: 140, page: 160}, dust: {engine: 142, page: 163}, hall: {effect: 41, page: 21}, delay: {effect: 42, page: 21}, scales: {player: 14, page: 164}});
});

test('whatever numbers an OP–XY holds, there is something to build', () => {
  const kit = {...KIT, fixed: FIXED, machines: [{id: 'padlock', kind: 'sample', name: 'Padlock', identity: {engine: null, page: 7}}]};
  // As an earlier first start gave them, with a mod on a fixed machine's number, one on another's page and one on a stock page.
  const numbers = buildNumbers(kit, holds({fm2op: {engine: 203, page: 239}, macroosc: {engine: 241, page: 181}, ringmod: {effect: 56, page: 171},
    timestretch: {engine: 205, page: 151}, pingpong: {effect: 39, page: 254}, thief: {effect: 34, page: 100}, squat: {engine: 100, page: 82}, padlock: {engine: 70, page: 2}}));
  assert.deepEqual(numbers, {pingpong: {effect: 39, page: 254}});
  const all = assignNumbers(kit, ['padlock'], numbers);
  assert.deepEqual(Object.fromEntries(Object.keys(FIXED).map(id => [id, all[id]])), FIXED); assert.equal(all.padlock.page, 7);
  assert.equal(numbersFit(kit, {fm2op: {engine: 203, page: 239}}), false);
});

test('mods this site doesn’t have are named, not chosen', () => {
  const mods = {files: [mod('karplus'), mod('mine', {name: 'My synth'}), mod('cape', {kind: 'extension'})], settings: settings('ok', 'karplus', 'mine', 'cape')};
  const {on, found, notes} = deviceChoices(KIT, {openXy: {}, mods, problems: new Map(), numbers: {numbers: {}, how: 'read'}});
  assert.deepEqual(on, ['karplus', 'cape']); assert.deepEqual(notes, []);
  assert.deepEqual(found, ['Open-XY · 2 machines, 1 extension', 'Not offered here: My synth']);
  const newer = {files: [mod('karplus')], settings: settings('newer')};
  assert.equal(deviceChoices(KIT, {openXy: null, mods: newer, problems: new Map(), numbers: {numbers: {}, how: 'missing'}}).on, null);
});

const lines = (f, id) => f.$(id).children.map(li => li.textContent);

test('step 4 installs, says what is there now, and starts it', async t => {
  const f = screen(t, {granted: true, selection: ['moth']});
  f.connect.start(); await f.settle(); f.connect.start(4);
  assert.equal(f.state(), 'ready'); assert.deepEqual(lines(f, 'connect-found'), ['Open-XY 1.0 · 1 machine']); assert.equal(f.builds, 0);
  await f.click('Install'); await f.until('installed');
  assert.deepEqual(lines(f, 'connect-found'), ['Open-XY 1.0', '1 machine', 'Starts when you switch your OP–XY on']);
  assert.deepEqual(f.locks, [true, false]); assert.equal(f.stored.has('open-xy-unfinished-install'), false);
  await f.click('Start Open-XY');
  assert.equal(f.state(), 'started'); assert.equal(f.started, 'user-open-xy');
});

test('a cable pulled while installing: back again it goes on by itself, unless another step is open by then', async t => {
  for (const left of [false, true]) await t.test(left ? 'left' : 'stayed', async t => {
    const f = screen(t, {granted: true, selection: ['moth']});
    f.connect.start(); await f.settle(); f.connect.start(4);
    f.cut = failure('disconnected');
    await f.click('Install'); await f.until('lost'); assert.deepEqual(f.locks, [true, false]);
    f.cut = null; if (left) f.connect.leave();
    f.serial.dispatchEvent(new Event('connect')); await f.later();
    await f.until(left ? 'ready' : 'installed'); assert.equal(f.builds, left ? 1 : 2);
  });
});

test('after a reload an unfinished install is offered, for this browser’s choice', async t => {
  const f = screen(t, {granted: true, selection: ['moth'], kept: {'open-xy-unfinished-install': JSON.stringify({startup: null, device: '', entry: null, at: Date.now()})},
    mods: {files: [mod('karplus')], settings: settings('ok')}});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'unfinished'); assert.equal(f.nexts, 0); assert.deepEqual(f.selection, ['moth']);
  await f.click('Finish installing'); await f.until('installed');
});

test('the page knows what is on the OP–XY, on or off; what it marks for removal goes with Install', async t => {
  const file = '/yaffs2/open-xy/modules/karplus.xymod', files = {[file]: new Uint8Array(32)};
  const f = screen(t, {granted: true, selection: ['moth'], files, mods: {files: [mod('karplus', {size: 32}), mod('cape', {size: 32})], settings: settings('ok', 'cape')}});
  f.connect.start(); await f.settle();
  assert.deepEqual([f.present, f.selection], [['karplus', 'cape'], ['cape']]);
  f.removing = ['karplus']; f.connect.start(4);
  assert.deepEqual(lines(f, 'connect-notes'), ['Removes karplus']);
  await f.click('Install'); await f.until('installed');
  assert.deepEqual([f.calls.includes('delete ' + file), f.present, f.removing], [true, ['cape'], []]);
  f.connect.stop(); assert.deepEqual(f.present, []);  // without an OP–XY the page says nothing of it
});

test('newer settings stop the install before the build', async t => {
  const f = screen(t, {granted: true, selection: ['moth'], mods: {files: [], settings: settings('newer')}});
  f.connect.start(); await f.settle(); f.connect.start(4); await f.click('Install'); await f.until('newer');
  assert.equal(f.builds, 0);
});

test('what an install changes is named', () => {
  const mods = {files: [mod('karplus'), mod('mine')], settings: settings('ok', 'karplus', 'mine')};
  const notes = (mods, chosen, removed) => installPlan(KIT, {openXy: {}, mods}, chosen, [], null, removed).notes;
  assert.deepEqual(notes(mods, ['moth']), ['Adds moth', 'Turns off karplus']);
  assert.deepEqual(notes(mods, ['moth'], ['karplus']), ['Adds moth', 'Removes karplus']);
  assert.deepEqual(notes({...mods, settings: settings('ok')}, ['karplus']), ['Turns on karplus']);
  assert.deepEqual(notes({...mods, settings: settings('ok')}, []), []);
  assert.deepEqual(notes({files: [], settings: settings('ok', 'karplus')}, ['karplus']), ['Adds karplus']);  // on, but its file is gone
  assert.deepEqual(installPlan(KIT, {library: [], openXy: null, mods}, ['moth']).notes, []);
  assert.deepEqual(installPlan(KIT, {library: [], openXy: null, mods}, ['moth'], [], null, ['karplus']).notes, ['Removes karplus']);
  assert.match(getXyForever('beta.open-xy.com'), /from=open-xy-beta$/); assert.match(getXyForever('open-xy.com'), /from=open-xy$/);
});

// An Open-XY 0.0.8 as XY Forever's first start keeps it, and the files its build left in the top folder.
const PREVIOUS = {id: 'previous', name: 'Open-XY', version: '0.0.8', kind: 'open-xy', source: '', loader: ''}, IMAGE = 'a'.repeat(64);
// XY Forever's own copy of OS 1.2.1, which its uninstall restores: an older Open-XY of its own is replaced.
const STOCK_ENTRY = {id: 'opxy-121', name: 'OP-XY', version: '1.2.1', kind: 'official'};
const older = ({selected = ['karplus', 'moth'], image = IMAGE, extensions = ['cape'], format = 'opxy-layout/1'} = {}) => ({
  '/yaffs2/xy-forever/firmware/previous/manifest.json': json({sha256: IMAGE}),
  '/yaffs2/build.json': json({format: 'opxy-kit-build/1', files: {'os.ldr': image, 'content/presets/karplus/default.json': 'b', 'content/display/cape.svg': 'c'}}),
  '/yaffs2/layout.json': json({format, profile: 'opxy-1.2.1', selected, extensions,
    machines: {karplus: {engine: 40, page: 60}, moth: {engine: 41, page: 61}, gone: {engine: 42, page: 62}, mine: {engine: 43, page: 63}}})});
const boxes = f => f.$('connect-keep').children.map(({children: [box, text]}) => [text.textContent, box.checked]);
const LEFT = ['/yaffs2/layout.json', '/yaffs2/build.json'];

test('an older Open-XY from this site: its machines are chosen, and Install replaces it', async t => {
  const files = older(), f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files});
  f.connect.start(); await f.settle();
  assert.deepEqual(f.selection, ['karplus', 'moth', 'cape']);
  assert.deepEqual(f.used[0].numbers.gone, {engine: 42, page: 62});
  f.selection = ['moth']; f.connect.start(4);
  assert.deepEqual(lines(f, 'connect-notes'), ['Replaces your old Open-XY. Your projects stay. The project open in it is saved to your project list.']);
  assert.match(f.$('connect-detail').textContent, /^Open-XY starts/); assert.deepEqual(boxes(f), [['Keep the old one too', false]]);
  await f.click('Install'); await f.until('installed');
  assert.deepEqual(f.deleted, ['previous']); assert.equal(f.$('connect-keep').hidden, true);
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY is removed at the next start.']);
  // Every number it gave out is held, then its two files go.
  assert.deepEqual(Object.keys(JSON.parse(new TextDecoder().decode(files['/yaffs2/open-xy/state.json'])).numbers), ['gone', 'karplus', 'mine', 'moth']);
  assert.deepEqual(LEFT.filter(path => files[path]), []);
  f.connect.start(4); assert.equal(f.$('connect-keep').hidden, true);  // marked: nothing left to decide
});

test('every machine of an Open-XY 0.0.8 keeps its number when it is replaced', async t => {
  const layout = JSON.parse(readFileSync(new URL('./fixtures/layout_0_0_8.json', import.meta.url), 'utf8')), files = older();
  files['/yaffs2/layout.json'] = json({...layout, extensions: []});
  files['/yaffs2/build.json'] = json({format: 'opxy-kit-build/1', files: {'os.ldr': IMAGE}});
  const kit = {...KIT, fixed: FIXED, packages: {packages: layout.selected.map(id => pkg(id))}};
  const f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files, kit});
  f.connect.start(); await f.settle(); f.connect.start(4); await f.click('Install'); await f.until('installed');
  const kept = parseState(files['/yaffs2/open-xy/state.json']).numbers, number = ({page, ...own}) => own;
  assert.deepEqual(Object.fromEntries(Object.entries(kept).map(([id, n]) => [id, number(n)])),
    Object.fromEntries(Object.entries(layout.machines).map(([id, n]) => [id, number(n)])));
  for (const [id, {page}] of Object.entries(layout.machines)) if (![2, 7, 21].includes(page)) assert.equal(kept[id].page, page, id);
  assert.deepEqual(LEFT.filter(path => files[path]), []);
});

test('the project open in an older Open-XY: where it goes is said before and after', async t => {
  const f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files: older()});
  f.connect.start(); await f.settle(); f.connect.start(4);
  assert.match(lines(f, 'connect-notes')[0], / The project open in it is saved to your project list\.$/);
  Object.assign(f.connection, {fileSha256: async () => new Uint8Array(32), copyFile: async () => {},
    listDir: async path => { if (path === '/fat32/xy-forever/workspaces/previous') return [{name: 'workspace.xy', size: 4}];
      if (path === '/fat32/projects/user') return []; throw failure('not_found'); }});
  await f.click('Install'); await f.until('installed');
  assert.equal(lines(f, 'connect-found').at(-1), 'Your open project is in your project list as “From Open-XY 0.0.8”');
});

test('one left beside a newer Open-XY by an earlier install goes with the next', async t => {
  const f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS, {id: 'user-open-xy', name: 'Open-XY 2', kind: 'open-xy', loader: 'yes'}], startup: 'user-open-xy', files: older()});
  f.connect.start(); await f.settle(); f.connect.start(4);
  assert.equal(lines(f, 'connect-notes')[0], 'Removes your old Open-XY. Your projects stay. The project open in it is saved to your project list.');
  await f.click('Install'); await f.until('installed'); assert.deepEqual(f.deleted, ['previous']);
});

test('kept on request, also the next time; nothing of it is touched', async t => {
  const files = older(), f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files});
  f.connect.start(); await f.settle(); f.connect.start(4);
  const [box] = f.$('connect-keep').children[0].children; box.checked = true; box.onchange();
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY stays in the menu.']);
  await f.click('Install'); await f.until('installed');
  assert.deepEqual(f.deleted, []); assert.deepEqual(LEFT.filter(path => files[path]), LEFT); assert.deepEqual(lines(f, 'connect-notes'), []);
  f.connect.start(4); assert.deepEqual(boxes(f), [['Keep the old one too', true]]);
});

test('one that may be someone’s own stays unless they say otherwise', async t => {
  for (const [name, files, unticked] of [
    ['machines this site lacks', older({selected: ['karplus', 'mine']}), true],
    ['another build’s files', older({image: 'c'.repeat(64)}), true],
    ['a layout that doesn’t fit the build', older({selected: ['moth']})],
    ['no layout', {}],
  ]) await t.test(name, async t => {
    const f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files});
    f.connect.start(); await f.settle(); f.connect.start(4);
    assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY stays in the menu.']); assert.deepEqual(boxes(f), [['Keep the old one too', true]]);
    if (unticked) {
      const [box] = f.$('connect-keep').children[0].children; box.checked = false; box.onchange();
      assert.deepEqual(lines(f, 'connect-notes'), ['Replaces your old Open-XY. Some projects may sound different. The project open in it is saved to your project list.']);
      return;
    }
    await f.click('Install'); await f.until('installed'); assert.deepEqual(f.deleted, []);
  });
});

test('several old ones are told apart, on every line, box and once installed', async t => {
  const second = {...PREVIOUS, id: 'second', version: '0.0.7'}, mine = {...PREVIOUS, id: 'mine', name: 'Mine'}, stock = {id: 'opxy-125', name: 'OP-XY', version: '1.2.5', kind: 'official'};
  const f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS, second, mine, stock], files: older()});
  f.connect.start(); await f.settle(); f.connect.start(4);
  assert.deepEqual(lines(f, 'connect-notes'), ['Replaces your old Open-XY 0.0.8. Your projects stay. The project open in it is saved to your project list.', 'Your old Open-XY 0.0.7 stays in the menu.', 'Your old Open-XY “Mine 0.0.8” stays in the menu.']);
  assert.deepEqual(boxes(f), [['Keep the old Open-XY 0.0.8 too', false], ['Keep the old Open-XY 0.0.7 too', true], ['Keep the old Open-XY “Mine 0.0.8” too', true]]);
  await f.click('Install'); await f.until('installed');
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY 0.0.8 is removed at the next start.']);
  f.deleted = ['previous', stock.id]; assert.deepEqual((await readDevice(f.client, f.connection, KIT)).leaving, ['Your old Open-XY 0.0.8', 'OP-XY 1.2.5']);
});

test('a choice made in this browser before stays; the OP–XY’s own mods come first', async t => {
  const f = screen(t, {granted: true, remembered: true, selection: ['cape'], library: [STOCK_ENTRY, PREVIOUS], files: older()});
  f.connect.start(); await f.settle(); assert.deepEqual(f.selection, ['cape']);
  const g = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files: older(), mods: {files: [mod('moth')], settings: settings('ok', 'moth')}});
  g.connect.start(); await g.settle(); assert.deepEqual(g.selection, ['moth']);
});

test('a cable pulled before the old one is marked: back again, the rest is done', async t => {
  const f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files: older()});
  f.connect.start(); await f.settle(); f.connect.start(4);
  f.unmarked = failure('disconnected');
  const install = f.click('Install'); await f.until('lost'); await install; assert.deepEqual(f.deleted, []);
  assert.equal(f.stored.has('open-xy-unfinished-install'), true);
  f.unmarked = null; f.connection.connected = false; f.serial.dispatchEvent(new Event('connect')); await f.later(); await f.until('installed');
  assert.deepEqual(f.deleted, ['previous']); assert.equal(f.stored.has('open-xy-unfinished-install'), false);
});

test('an old one the OP–XY won’t let go of is said, with Open-XY installed', async t => {
  const f = screen(t, {granted: true, library: [STOCK_ENTRY, PREVIOUS], files: older()});
  f.connect.start(); await f.settle(); f.connect.start(4); f.unmarked = failure('refused');
  await f.click('Install'); await f.until('installed');
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY couldn’t be removed. Install again to retry.']);
});

test('Install writes over the Open-XY that loads mods from files; older ones and those marked for deletion are told apart', async () => {
  const entry = (id, loader, more = {}) => ({id, name: id.toUpperCase(), kind: 'open-xy', source: '', loader, ...more});
  const old = entry('a', 'no'), unknown = entry('b', ''), first = entry('c', 'yes'), second = entry('d', 'yes');
  const mods = {files: [], settings: settings('ok')}, slot = entry('dev', 'yes', {source: 'dev'});
  for (const [library, startup, replaced, others, deleted = []] of [
    [[old], 'a', null, ['A']], [[old], 'opxy-121', null, ['A']], [[unknown, slot], 'b', null, ['B']],
    [[old, first], 'a', 'c', ['A']], [[old, unknown, first, second], 'd', 'd', ['A', 'B']], [[first, second], 'opxy-121', 'c', []],
    [[old, unknown, first, second], 'c', 'd', ['B'], ['a', 'c']],
  ]) {
    const client = {...Client, firmwareRefusal: () => null, libraryBases: async () => library, configGet: async () => ({base: startup, packs: {deleted}}), installedMods: async () => mods, modProblems: () => new Map()};
    const device = await readDevice(client, {readFile: async () => { throw failure('not_found'); }}, KIT), plan = installPlan(KIT, device, [], olderPlan(device));
    assert.equal(device.openXy?.id ?? null, replaced); assert.deepEqual(device.others.map(({label}) => label), others);
    assert.deepEqual(plan.notes, others.map(name => `Your old Open-XY “${name}” stays in the menu.`));
    assert.match(plan.detail, replaced ? /^This updates/ : /^Open-XY starts/);
  }
});

test('OS 1.2.1 from its .tfw: unpacked on the way to a start, then the page goes on by itself', async t => {
  const f = screen(t, {granted: true, os: null});
  f.client.firmwareTfw = data => ({id: data.length === 121 ? 'opxy-121' : 'opxy-125'});
  f.client.addFirmwareTfw = async () => ({id: 'opxy-121', outcome: 'queued'});
  f.client.importQueuedFirmware = async () => ({ready: false, queued: true, reason: ''});
  const drop = async size => { const file = f.$('connect-tfw-file'); file.files = [new Blob([new Uint8Array(size)])]; await file.onchange(); };
  f.connect.start(); await f.settle(); assert.equal(f.state(), 'noOs'); assert.equal(f.$('connect-tfw').hidden, false);
  await drop(125); assert.equal(f.state(), 'noOs'); assert.match(f.$('connect-detail').textContent, /isn’t the official/); assert.equal(f.started, undefined);
  await drop(121); assert.equal(f.state(), 'restart'); assert.equal(f.started, 'opxy-121');
  assert.deepEqual(f.locks.slice(-2), [true, false]);  // the address stays while the .tfw is sent
  f.os = new Uint8Array(100);
  f.serial.dispatchEvent(new Event('connect')); await f.later();
  assert.equal(f.state(), 'connected');
});

test('XY Forever’s way back to open-xy.com/#connect opens Connect in the installer', () => {
  const line = readFileSync(new URL('../builder/landing.mjs', import.meta.url), 'utf8').split('\n').find(text => text.includes('location.replace('));
  for (const [hash, to] of [['#connect', './install.html#connect'], ['#preview/moth', './install.html#preview/moth'], ['', null], ['#connected', null]]) {
    let went = null;
    new Function('location', line)({hash, search: '', replace: url => { went = url; }});
    assert.equal(went, to, hash);
  }
});

test('an Open-XY this browser didn’t install is written over only when the person says so', async t => {
  const theirs = {id: 'user-open-xy', name: 'Mine', kind: 'open-xy', loader: 'yes'};
  const files = {}, f = screen(t, {granted: true, selection: ['moth'], library: [theirs], files, installed: false});
  f.connect.start(); await f.settle(); f.connect.start(4);
  await f.click('Install'); await f.until('replace');
  assert.match(f.$('connect-detail').textContent, /writes over “Mine”/); assert.equal(f.locks.at(-1), false);
  await f.click('Replace it'); await f.until('installed');
  // Installed from here, it is updated without asking.
  files['/yaffs2/xy-forever/firmware/user-open-xy/manifest.json'] = json({sha256: Client.hex(await Client.sha256(Uint8Array.of(1)))});
  f.connect.start(4); await f.click('Install'); await f.until('installed');
});

test('one this browser installed is recognised by its image', async t => {
  const image = Client.hex(await Client.sha256(Uint8Array.of(9)));
  const f = screen(t, {granted: true, selection: ['moth'], library: [{id: 'user-open-xy', name: 'Open-XY', kind: 'open-xy', loader: 'yes'}],
    files: {'/yaffs2/xy-forever/firmware/user-open-xy/manifest.json': json({sha256: image})}, kept: {'open-xy-installed': JSON.stringify([image])}});
  f.connect.start(); await f.settle(); f.connect.start(4);
  await f.click('Install'); await f.until('installed');
});

test('OS 1.2.1 waiting in the inbox is unpacked only on a click: that starts the OP–XY', async t => {
  const f = screen(t, {granted: true, library: [{id: 'opxy-121', name: 'OP-XY', kind: 'official', pending: true}], os: null});
  f.client.readStockOs = async () => null;
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'pending'); assert.equal(f.started, undefined);
  await f.click('Unpack OS 1.2.1');
  assert.equal(f.state(), 'restart'); assert.equal(f.started, 'opxy-121');
});

test('after a pulled cable the install goes on by itself only shortly after, and on the same OP–XY', async t => {
  for (const [late, other] of [[true, false], [false, true]]) await t.test(late ? 'late' : 'other', async t => {
    const f = screen(t, {granted: true, selection: ['moth']});
    f.connect.start(); await f.settle(); f.connect.start(4);
    f.cut = failure('disconnected');
    await f.click('Install'); await f.until('lost');
    f.cut = null;
    if (late) f.now = Date.now() + 5 * 60_000;
    if (other) f.client.libraryBases = async () => [{id: 'mine', name: 'Mine', kind: 'custom'}];
    f.serial.dispatchEvent(new Event('connect')); await f.later();
    assert.notEqual(f.state(), 'installed'); assert.equal(f.builds, 1);
    if (other) { assert.equal(f.state(), 'unfinished'); assert.match(f.$('connect-detail').textContent, /another OP–XY/); }
  });
});

test('every screen that stops an install has a way on, and the end says how to go back to the official OS', async t => {
  const f = screen(t, {granted: true, selection: ['moth'], mods: {files: [], settings: settings('newer')}});
  f.connect.start(); await f.settle(); f.connect.start(4); await f.click('Install'); await f.until('newer');
  const actions = f.$('connect-actions').children.map(item => item.textContent);
  assert.deepEqual(actions, ['Reload', 'Open XY Forever']);
  const done = screen(t, {granted: true, selection: ['moth']});
  done.connect.start(); await done.settle(); done.connect.start(4); await done.click('Install'); await done.until('installed');
  assert.match(done.$('connect-detail').textContent, /official OS.*knob 2.*OP-XY 1\.2\.1/);
  const broken = screen(t, {granted: true, load: async () => { throw new Error('offline'); }});
  broken.connect.start(); await broken.settle();
  assert.equal(broken.state(), 'failed'); assert.ok(broken.$('connect-actions').children.some(item => item.textContent === 'Reload'));
});

test('a file of the same ID that isn’t this site’s is named before Install writes over it', () => {
  const kit = {...KIT, packages: {packages: [{...pkg('moth'), crc32: '0000000a'}, {...pkg('karplus'), crc32: '0000000b'}]}};
  const mods = {files: [mod('moth', {crc32: '000000ff'}), mod('karplus', {crc32: '0000000b'})], settings: settings('ok', 'moth', 'karplus')};
  assert.deepEqual(installPlan(kit, {openXy: {}, others: [], mods}, ['moth', 'karplus']).notes, ['Writes over the file on your OP–XY of moth']);
  // One this browser sent is no one else's: an update says nothing.
  assert.deepEqual(installPlan(kit, {openXy: {}, others: [], mods, known: ['000000ff']}, ['moth', 'karplus']).notes, []);
});

// An OP–XY that ran Open-XY 0.0.8 before XY Forever: what its library and top folder hold (XY Forever 0.7.1: the install
// page moves the root os.ldr to previous-os.ldr, the first start makes entry `previous` of it, kind open-xy and named
// "Open-XY 0.0.8" from its boot label, else kind unverified, "Previous OS"; build.json and layout.json stay where the
// site's install left them). Through XY Forever's own Firmware page there are neither: its manifest holds the image's
// SHA-256 alone.
async function upgraded({entry = {}, build = true, layout = {}, state = null, image = 'a'.repeat(64)} = {}) {
  const previous = {id: 'previous', name: 'Open-XY', version: '0.0.8', kind: 'open-xy', loader: '', ...entry};
  const files = {['/yaffs2/xy-forever/firmware/previous/manifest.json']: json({sha256: image}),
    ...(build ? {'/yaffs2/build.json': json({format: 'opxy-kit-build/1', files: {'os.ldr': build === true ? image : build}})} : {}),
    ...(layout ? {'/yaffs2/layout.json': json({format: 'opxy-layout/1', profile: 'opxy-1.2.1', selected: ['karplus', 'moth'], extensions: [],
      machines: {karplus: {engine: 50, page: 70}, moth: {engine: 51, page: 71}}, ...layout})} : {}),
    ...(state ? {'/yaffs2/open-xy/state.json': json({schema: 'open-xy.state', schema_version: 1, numbers: state})} : {})};
  const client = {...Client, libraryBases: async () => [{id: 'opxy-121', name: 'OP-XY', kind: 'official'}, previous],
    configGet: async () => ({base: 'previous', packs: {deleted: []}}), installedMods: async () => ({files: [], settings: settings('ok')}), modProblems: () => new Map()};
  const device = await readDevice(client, {readFile: async path => { if (!files[path]) throw failure('not_found'); return files[path]; }}, KIT);
  return {device, numbers: buildNumbers(KIT, device, {}), notes: deviceChoices(KIT, device).notes, older: device.others[0]};
}

test('0.0.8 installed by its own guide and adopted by XY Forever keeps every machine’s numbers', async () => {
  const {numbers, notes, older} = await upgraded();
  assert.deepEqual(numbers, {karplus: {engine: 50, page: 70}, moth: {engine: 51, page: 71}}); assert.deepEqual(notes, []);
  assert.deepEqual(older.own, []);  // all this site's: replaced unless kept
  // XY Forever couldn't read its version ("Previous OS"): the same, once build.json names its image.
  const unverified = await upgraded({entry: {name: 'Previous OS', version: '', kind: 'unverified'}});
  assert.deepEqual([unverified.older?.label, unverified.numbers], ['Previous OS', numbers]);
  assert.deepEqual((await upgraded({entry: {kind: 'unverified'}, build: 'b'.repeat(64)})).device.others, []);  // another OS
});

test('numbers are kept machine by machine: one that can’t be is named, the rest stay', async () => {
  const {numbers, notes, older} = await upgraded({layout: {selected: ['karplus', 'moth', 'clash'],
    machines: {karplus: {engine: 50, page: 70}, moth: {engine: 51, page: 71}, clash: {engine: 50, page: 72}}}});
  assert.deepEqual(numbers, {karplus: {engine: 50, page: 70}, moth: {engine: 51, page: 71}});
  assert.deepEqual(older.layout.lost, ['clash']);
  assert.match(notes.join(), /numbers for clash can’t be kept/);
});

test('a layout.json of another build is used last and said; with none the page says the numbers are unknown', async () => {
  const other = await upgraded({build: 'b'.repeat(64)});
  assert.equal(other.older.layout, null);
  assert.deepEqual(other.device.loose, {karplus: {engine: 50, page: 70}, moth: {engine: 51, page: 71}});
  assert.deepEqual(buildNumbers(KIT, other.device, {karplus: {engine: 60, page: 80}}), {karplus: {engine: 60, page: 80}, moth: {engine: 51, page: 71}});
  assert.match(other.notes.join(), /layout\.json an earlier Open-XY left/);
  const site = await upgraded({build: false, layout: null});  // 0.0.8 through XY Forever's Firmware page
  assert.deepEqual([site.device.loose, site.numbers], [null, {}]);
  assert.match(site.notes.join(), /numbers aren’t on your OP–XY.*Keep the old one/);
});

test('numbers on the OP–XY win over the old Open-XY’s, and where they differ the page says so', async () => {
  const {numbers, notes} = await upgraded({state: {karplus: {engine: 52, page: 73}}});
  assert.deepEqual(numbers, {karplus: {engine: 52, page: 73}, moth: {engine: 51, page: 71}});
  assert.match(notes.join(), /other numbers for karplus than your old Open-XY used/);
});

test('an XY Forever without delete marks for any firmware (before protocol 1.49) is told to update', async t => {
  const f = screen(t, {granted: true, info: {proto: '1.48'}});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'outdated');
  const ok = screen(t, {granted: true, info: {proto: '1.49'}});
  ok.connect.start(); await ok.settle();
  assert.equal(ok.state(), 'connected');
});

test('XY Forever’s previous OS stays by default while it is what its uninstall would restore', async () => {
  const previous = {id: 'previous', label: 'Open-XY 0.0.8', image: 'a', own: []};
  const plan = library => olderPlan({others: [previous], library})[0];
  assert.deepEqual([plan([{id: 'opxy-121', kind: 'official'}]).stays, plan([]).stays, plan([{id: 'opxy-121', pending: true}]).stays], [false, true, true]);
  assert.match(installPlan(KIT, {library: [], openXy: null, mods: {files: [], settings: settings('ok')}}, [], [plan([])]).notes.join(), /uninstalling XY Forever would need it/);
  assert.equal(olderPlan({others: [{...previous, id: 'user-open-xy-0-0-8'}], library: []})[0].stays, false);  // added through its Firmware page
});
