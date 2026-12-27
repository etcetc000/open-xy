import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Client from '../builder/xy-forever.mjs';
import {assignNumbers, numbersFit} from '../builder/core.mjs';
import {buildNumbers, createConnect, deviceChoices, errorState, getXyForever, installPlan, olderPlan, readDevice, readNumbers} from '../builder/connect.mjs';
import {siteChannel, supportsSerial} from '../builder/browser.mjs';
import {Opxy, buildZip, clientFor, crcOf, xymod} from './fixtures/fake_opxy.mjs';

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

// The screen with a client and an OP–XY that only answer what the test says; `opxy` (fake_opxy.mjs) takes their place, with
// `site` ({kit, version, zip}) for what the page builds.
function screen(t, {library = [], mods = {files: [], settings: settings('ok')}, files = {}, os = new Uint8Array(100),
  open = () => {}, granted = false, selection = [], info = {}, load, kept = {}, opxy = null, site = {}, remembered = false} = {}) {
  const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');
  const elements = new Map([...html.matchAll(/\bid="(connect-[^"]+)"/g)].map(([, id]) => [id, new Element()]));
  const previous = Object.getOwnPropertyDescriptor(globalThis, 'document');
  const document = {getElementById: id => elements.get(id), createElement: () => new Element(), activeElement: null};
  Object.defineProperty(globalThis, 'document', {value: document, configurable: true});
  t.after(() => previous ? Object.defineProperty(globalThis, 'document', previous) : delete globalThis.document);
  const port = {getInfo: () => Client.USB_FILTERS[0]};
  const serial = Object.assign(new EventTarget(), {getPorts: async () => granted ? [port] : [], requestPort: async () => port});
  const stored = new Map(Object.entries(kept));
  const storage = {getItem: key => stored.get(key) ?? null, setItem: (key, value) => stored.set(key, value), removeItem: key => stored.delete(key)};
  const f = {serial, stored, locks: [], builds: 0, opened: 0, closed: 0, nexts: 0, used: [], present: [], removing: [], loaded: [], calls: [], timers: [], selection, hasOs: false, open, mods, os};
  const connection = () => {
    const c = {connected: true, info, onAsk(listener) { f.ask = listener; },
      async close() { c.connected = false; f.closed++; },
      async readFile(path) { f.calls.push(path); if (!files[path]) throw failure('not_found'); return files[path]; }};
    return f.connection = c;
  };
  let startup = 'opxy-121';
  const client = {...Client, firmwareRefusal: () => null, libraryBases: async () => library, configGet: async () => ({base: startup}),
    // An install: the build is only its mods' IDs. `f.cut` throws in place of the firmware's write.
    parseOpenXyZip: async ids => ({osLdr: Uint8Array.of(1), content: new Map(), version: '1.0', loader: true, numbers: new Map(), mods: new Map(ids.map(id => [id, new Uint8Array(32)]))}),
    freeSpace: async () => 1e9, checkMods: async () => {}, setStartup: async (c, id) => { startup = id; },
    async addOpenXyFirmware(c, {mods}) {
      if (f.cut) { f.connection.connected = false; throw f.cut; }
      library = [...library, {id: 'user-open-xy', name: 'Open-XY', kind: 'open-xy', loader: 'yes', version: '1.0'}];
      f.mods = {files: [...mods.keys()].map(id => mod(id)), settings: settings('ok', ...mods.keys())};
      return {id: 'user-open-xy', mods: 'on'};
    },
    startFirmware: async () => { f.started = startup; },
    findOpenXy: async () => library.find(entry => entry.loader === 'yes'), installedMods: async () => f.mods, modProblems: () => new Map(),
    readStockOs: async (c, {onProgress}) => { onProgress(40); f.half = f.$('connect-reading').textContent; return f.os; },
    async connectWebSerial({choose, serial}) {
      if (choose) await serial.requestPort();
      await f.open(); f.opened++; return connection();
    }};
  f.client = client;
  if (opxy) load = async () => ({...clientFor(opxy), readStockOs: client.readStockOs});
  // As the page's own build does, it leaves every number it gave.
  const kit = site.kit ?? KIT, numbers = () => ({...kit.fixed, ...f.used.at(-1)?.numbers});
  const builder = {kit: () => kit, selection: () => f.selection, numbers, remembered: () => remembered, hasOs: () => f.hasOs, next: () => f.nexts++,
    loadable: () => f.selection, summary: () => ({version: site.version ?? '1.0', machines: f.selection.length, extensions: 0}),
    build: async () => { f.builds++; return site.zip?.(f.selection, numbers()) ?? f.selection; }, modFiles: async ids => new Map(ids.map(id => [id, site.mods[id]])), installing: on => f.locks.push(on), install: () => { f.connect.start(4); return f.connect.install(); },
    async loadOs(bytes) { f.loaded.push(bytes); return f.hasOs = bytes.length === 100; },
    present(ids) { f.present = ids; f.removing = f.removing.filter(id => ids.includes(id)); }, removing: () => f.removing,
    use({on, numbers}) { f.used.push({on, numbers}); if (on) f.selection = on; }, prepare: site.prepare};
  f.$ = id => elements.get(id);
  f.state = () => f.$('connect-screen').dataset.state;
  f.settle = async () => { for (let i = 0; i < 30; i++) await Promise.resolve(); await new Promise(setImmediate); };
  f.until = async state => { for (let i = 0; i < 200 && f.state() !== state; i++) await new Promise(resolve => setTimeout(resolve, 2)); assert.equal(f.state(), state); };
  f.later = async () => { for (const run of f.timers.splice(0)) run(); await f.settle(); };
  f.click = async label => {
    const button = f.$('connect-actions').children.find(b => b.textContent === label);
    assert.ok(button, 'Missing action: ' + label); await button.onclick(); await f.settle();
  };
  f.builder = builder;
  f.connect = createConnect(builder, {load: load ?? (async () => client), serial, visuals: {device: () => new Element()}, storage,
    later: run => f.timers.push(run), clock: () => f.now ?? Date.now()});
  return f;
}

test('someone without XY Forever can go back from Connect to the first screen', async t => {
  const f = screen(t); let left = 0; f.builder.other = () => left++;
  f.connect.start(); await f.settle();
  const other = f.$('connect-other');
  assert.deepEqual([f.state(), other.hidden, other.textContent], ['idle', false, 'I don’t have XY Forever']);
  other.onclick();
  assert.equal(left, 1);
});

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

const actions = f => f.$('connect-actions').children.map(b => b.textContent);

test('Disconnect lets the OP–XY go, keeps the choices and step, and only Connect takes it again', async t => {
  const f = screen(t, {granted: true, selection: ['moth']});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'connected');
  // A quiet link after the actions, not one of them.
  const last = f.$('connect-actions').children.at(-1);
  assert.deepEqual([last.textContent, last.className], ['Disconnect', 'text-button connect-disconnect']);
  f.selection = ['moth', 'karplus'];
  await f.click('Disconnect');
  assert.deepEqual([f.state(), f.$('connect-title').textContent, f.$('connect-detail').textContent, f.closed],
    ['disconnected', 'Disconnected.', 'Other apps can use your OP–XY now.', 1]);
  assert.deepEqual(actions(f), ['Connect']);
  assert.deepEqual(f.selection, ['moth', 'karplus']);
  // Nothing takes it again by itself: the port coming back, the in-use poll, another step and back, leaving and returning.
  f.serial.dispatchEvent(new Event('connect')); await f.later(); await f.later();
  f.connect.start(4); await f.settle(); f.connect.start(1); await f.settle();
  f.connect.stop(); f.connect.start(1); await f.settle(); await f.later();
  assert.deepEqual([f.state(), f.opened], ['disconnected', 1]);
  assert.deepEqual(f.selection, ['moth', 'karplus']);
  // Connect does.
  await f.click('Connect');
  assert.deepEqual([f.state(), f.opened], ['connected', 2]);
  // Then it looks again by itself as before.
  f.connection.connected = false; f.serial.dispatchEvent(new Event('disconnect')); await f.later();
  assert.equal(f.state(), 'lost');
  f.serial.dispatchEvent(new Event('connect')); await f.later();
  assert.equal(f.state(), 'connected');
});

test('Disconnect during a read lets the read end before the port closes, then says so; a stuck close still ends', async t => {
  const f = screen(t, {granted: true});
  let release;
  const mods = f.mods;
  Object.defineProperty(f, 'mods', {configurable: true, get: () => new Promise(resolve => { release = () => resolve(mods); })});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'reading');
  assert.equal(actions(f).at(-1), 'Disconnect');
  f.$('connect-actions').children.at(-1).onclick(); await f.settle();
  // The request under way holds the port: it ends before the port is closed, and only then is it said.
  assert.deepEqual([f.state(), f.closed, actions(f)], ['disconnecting', 0, []]);
  release(); await f.settle();
  assert.deepEqual([f.state(), f.closed, f.used, f.nexts], ['disconnected', 1, [], 0]);
  // Connect at once works.
  Object.defineProperty(f, 'mods', {configurable: true, value: mods, writable: true});
  await f.click('Connect');
  assert.deepEqual([f.state(), f.opened], ['connected', 2]);
  // A read that doesn't end is waited for only so long.
  const g = screen(t, {granted: true}), gm = g.mods;
  Object.defineProperty(g, 'mods', {configurable: true, get: () => new Promise(() => {})});
  g.connect.start(); await g.settle();
  g.$('connect-actions').children.at(-1).onclick(); await g.settle();
  assert.equal(g.state(), 'disconnecting');
  await g.later(); await g.later();
  assert.deepEqual([g.state(), g.closed], ['disconnected', 1]);
  // A close that throws, or never settles: disconnected all the same.
  Object.defineProperty(g, 'mods', {configurable: true, value: gm, writable: true});
  await g.click('Connect');
  g.connection.close = () => { throw new Error('busy'); };
  await g.click('Disconnect');
  assert.equal(g.state(), 'disconnected');
  await g.click('Connect');
  g.connection.close = () => new Promise(() => {});
  g.$('connect-actions').children.at(-1).onclick(); await g.settle();
  assert.equal(g.state(), 'disconnecting');
  await g.later();
  assert.equal(g.state(), 'disconnected');
});

test('Disconnect is never offered while the OP–XY is written, and a click from before is ignored', async t => {
  // Installing, and asked to allow this computer again during a resumed install: the ask shows, then the install again.
  let hold = false, release;
  const f = screen(t, {granted: true, selection: ['moth'], site: {zip: ids => hold ? new Promise(r => { release = () => r(ids); }) : ids}});
  f.connect.start(); await f.settle(); f.connect.start(4);
  const stale = f.$('connect-actions').children.find(b => b.textContent === 'Disconnect');
  assert.ok(stale);
  f.cut = failure('disconnected');
  await f.click('Install'); await f.until('lost');
  f.cut = null; hold = true;
  f.serial.dispatchEvent(new Event('connect')); await f.later();
  assert.equal(f.state(), 'installing');
  assert.equal(actions(f).includes('Disconnect'), false);
  for (let i = 0; i < 100 && !release; i++) await new Promise(resolve => setTimeout(resolve, 2));  // at the build
  f.$('connect-reading').textContent = 'Building';
  f.ask(true);
  assert.deepEqual([f.state(), actions(f).includes('Disconnect')], ['asking', false]);
  f.ask(false);
  assert.deepEqual([f.state(), f.$('connect-progress').hidden, f.$('connect-reading').textContent, actions(f).includes('Disconnect')],
    ['installing', false, 'Building', false]);
  const closed = f.closed;
  await stale.onclick(); await f.settle();
  assert.deepEqual([f.state(), f.closed], ['installing', closed]);
  release(); await f.until('installed');
  // The screen it ends on offers it again.
  assert.equal(actions(f).at(-1), 'Disconnect');
  // Starting.
  let started;
  f.client.startFirmware = () => new Promise(resolve => { started = resolve; });
  const before = f.$('connect-actions').children.find(b => b.textContent === 'Disconnect');
  f.$('connect-actions').children[0].onclick(); await f.settle();
  assert.deepEqual([f.state(), actions(f).includes('Disconnect')], ['starting', false]);
  await before.onclick(); await f.settle();
  assert.equal(f.state(), 'starting');
  started(); await f.settle();
  // Unpacking OS 1.2.1 from the inbox, and adding it from its .tfw.
  const u = screen(t, {granted: true, library: [{id: 'opxy-121', name: 'OP-XY', kind: 'official', pending: true}], os: null});
  u.client.readStockOs = async () => null;
  let unpacked;
  u.client.startFirmware = () => new Promise(resolve => { unpacked = resolve; });
  u.connect.start(); await u.settle();
  const fromPending = u.$('connect-actions').children.find(b => b.textContent === 'Disconnect');
  u.$('connect-actions').children.find(b => b.textContent === 'Unpack OS 1.2.1').onclick(); await u.settle();
  assert.deepEqual([u.state(), actions(u).includes('Disconnect')], ['adding', false]);
  await fromPending.onclick(); await u.settle();
  assert.equal(u.state(), 'adding');
  unpacked(); await u.settle();
  const a = screen(t, {granted: true, os: null});
  a.client.firmwareTfw = () => ({id: 'opxy-121'});
  let added;
  a.client.addFirmwareTfw = () => new Promise(resolve => { added = resolve; });
  a.connect.start(); await a.settle();
  assert.equal(a.state(), 'noOs');
  const file = a.$('connect-tfw-file'); file.files = [new Blob([new Uint8Array(121)])]; file.onchange(); await a.settle();
  assert.deepEqual([a.state(), actions(a).includes('Disconnect')], ['adding', false]);
  added({id: 'opxy-121', outcome: 'queued'});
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
  const {on, found, others, notes} = deviceChoices(KIT, {openXy: {}, mods, problems: new Map(), numbers: {numbers: {}, how: 'read'}});
  assert.deepEqual(on, ['karplus', 'cape']); assert.deepEqual(notes, []);
  // Nor counted: the count is of what the page offers, and can be compared with its own.
  assert.deepEqual([found, others], [['Open-XY · 1 machine, 1 extension'], ['Not offered here: My synth']]);
  const newer = deviceChoices(KIT, {openXy: null, mods: {files: [mod('karplus'), mod('moth')], settings: settings('newer', 'moth')},
    problems: new Map(), numbers: {numbers: {}, how: 'missing'}});
  assert.deepEqual([newer.on, newer.notes], [['moth'], []]);  // a newer Open-XY's settings say what is on just as well
});

const lines = (f, id) => f.$(id).children.map(li => li.textContent);

test('step 4 says it is preparing machine files, and how far, while they are fetched; then what Install will do', async t => {
  let finish, asked = null;
  const prepare = (held, chosen, onProgress) => {
    asked = [held, chosen];
    onProgress(0, 3); onProgress(1, 3);
    return new Promise(resolve => { finish = () => { onProgress(3, 3); resolve(); }; });
  };
  const f = screen(t, {granted: true, selection: ['moth'], site: {prepare},
    mods: {files: [{id: 'karplus', name: 'Karplus', crc32: '12345678'}], settings: settings('ok')}});
  f.connect.start(); await f.settle(); f.connect.start(4);
  assert.equal(f.state(), 'preparing');
  assert.deepEqual(asked, [new Map([['karplus', '12345678']]), f.selection]);
  assert.equal(f.$('connect-progress').hidden, false);
  assert.equal(f.$('connect-reading').textContent, 'Preparing machine files · 1 of 3');
  finish(); await f.settle();
  assert.equal(f.state(), 'ready');
});

// A builder whose files take until `finish()` (or fail with `fail(error)`) to be prepared.
const slowPrepare = () => {
  const p = {};
  p.prepare = (held, chosen, onProgress) => { onProgress(0, 1); return new Promise((resolve, reject) => { p.finish = resolve; p.fail = reject; }); };
  return p;
};

test('step 4 shows Ready after preparing only while it is still step 4 and the OP–XY still connected', async t => {
  // Read straight into step 4, then left for step 1 while the files are prepared: no Ready, no Install, on step 1.
  const left = slowPrepare(), f = screen(t, {granted: true, selection: ['moth'], site: left});
  f.connect.start(4); await f.settle();
  assert.equal(f.state(), 'preparing');
  f.connect.start(1); left.finish(); await f.settle();
  assert.notEqual(f.state(), 'ready');
  assert.equal(f.$('connect-actions').children.some(b => b.textContent === 'Install'), false);
  // A cable pulled while they are prepared: it stays lost.
  const pulled = slowPrepare(), g = screen(t, {granted: true, selection: ['moth'], site: pulled});
  g.connect.start(4); await g.settle();
  assert.equal(g.state(), 'preparing');
  g.connection.connected = false; g.serial.dispatchEvent(new Event('disconnect')); await g.later();
  assert.equal(g.state(), 'lost');
  pulled.finish(); await g.settle();
  assert.equal(g.state(), 'lost');
  // Preparing that fails says so rather than stay up.
  const failing = slowPrepare(), h = screen(t, {granted: true, selection: ['moth'], site: failing});
  h.connect.start(); await h.settle(); h.connect.start(4);
  assert.equal(h.state(), 'preparing');
  failing.fail(new Error('Lamp: no file')); await h.settle();
  assert.deepEqual([h.state(), h.$('connect-title').textContent, h.$('connect-detail').textContent],
    ['notPrepared', 'Machine files couldn’t be prepared.', 'Lamp: no file']);
  // Trying again prepares them again, and goes on to Ready.
  h.$('connect-actions').children.find(b => b.textContent === 'Try again').onclick(); await h.settle();
  assert.equal(h.state(), 'preparing');
  failing.finish(); await h.settle();
  assert.equal(h.state(), 'ready');
});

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

test('after an install Open-XY starts by itself, unless something else is wanted first or another step is open', async t => {
  const install = async () => {
    const f = screen(t, {granted: true, selection: ['moth']});
    f.connect.start(); await f.settle(); f.connect.start(4); await f.click('Install'); await f.until('installed');
    assert.match(f.$('connect-detail').textContent, /^Open-XY starts by itself\. To change it later/); assert.equal(f.started, undefined);
    return f;
  };
  const itself = await install(), counted = [];
  for (let i = 0; i < 5; i++) { counted.push(itself.$('connect-reading').textContent); assert.equal(itself.$('connect-progress').hidden, false); assert.equal(itself.started, undefined); await itself.later(); }
  assert.deepEqual(counted, [5, 4, 3, 2, 1].map(left => 'Starting in ' + left));
  assert.deepEqual([itself.state(), itself.started, lines(itself, 'connect-found')], ['started', 'user-open-xy', ['Open-XY 1.0', '1 machine']]);
  const changed = await install(); await changed.click('Change something else'); for (let i = 0; i < 6; i++) await changed.later();
  assert.equal(changed.$('connect-progress').hidden, true);
  assert.equal(changed.started, undefined);
  for (const go of [f => f.connect.start(1), f => f.connect.leave()]) {
    const elsewhere = await install(); go(elsewhere); for (let i = 0; i < 6; i++) await elsewhere.later();
    assert.equal(elsewhere.started, undefined);
  }
  // Started by hand first: not a second time.
  const byHand = await install(); await byHand.click('Start Open-XY'); byHand.started = 'once'; for (let i = 0; i < 6; i++) await byHand.later();
  assert.equal(byHand.started, 'once');
});

test('before an install the page says to keep the cable connected', async t => {
  const f = screen(t, {granted: true}); f.connect.start(4); await f.settle();
  assert.deepEqual([f.state(), f.$('connect-care').hidden], ['ready', false]);
  f.connect.start(1); await f.settle(); assert.deepEqual([f.state(), f.$('connect-care').hidden], ['connected', true]);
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

// What the page offers and builds: `mods` are its files.
const siteOf = (version, mods, more = {}) => ({version, mods, kit: {...KIT, loader: {interface: '1.0'},
  packages: {packages: Object.entries(mods).map(([id, data]) => ({...pkg(id), crc32: crcOf(data)}))}},
  zip: (ids, numbers) => buildZip({numbers, version: version.replace(' beta', ''), channel: /beta/.test(version) ? 'beta' : 'stable', mods: Object.fromEntries(ids.map(id => [id, mods[id]])), ...more})});

test('from a beta back to stable: said before, then done, though its settings are newer', async t => {
  const opxy = new Opxy(), beta = {moth: xymod('moth', {version: '2.0.0'}), karplus: xymod('karplus')};
  const first = screen(t, {granted: true, selection: ['moth', 'karplus'], opxy, site: siteOf('0.0.9 beta', beta, {os: 2})});
  first.connect.start(); await first.settle(); first.connect.start(4); assert.match(first.$('connect-detail').textContent, /^Open-XY starts when/);
  await first.click('Install'); await first.until('installed'); first.connect.stop();
  opxy.put('settings.json', {...opxy.read('settings.json'), schema_version: 2});
  opxy.put('modules/mine.xymod', xymod('mine', {name: 'My synth', needs: '1.1'}));
  const {modules} = opxy.read('settings.json'); opxy.put('settings.json', {...opxy.read('settings.json'), modules: {...modules, mine: {enabled: true}}});

  const back = screen(t, {granted: true, kept: Object.fromEntries(first.stored), opxy, site: siteOf('0.0.8', {...beta, moth: xymod('moth')})});
  back.connect.start(); await back.settle(); assert.equal(back.state(), 'connected'); assert.deepEqual(back.selection, ['moth', 'karplus']);
  back.connect.start(4);
  assert.equal(back.$('connect-detail').textContent, 'Open-XY 0.0.8 replaces Open-XY 0.0.9 beta. Your projects and what’s on stay. Other mod settings start over.');
  assert.deepEqual(lines(back, 'connect-notes'), ['Won’t load on Open-XY 0.0.8: My synth', 'Updates moth']);
  await back.click('Install'); await back.until('installed');
  assert.deepEqual(opxy.mods, {karplus: true, mine: true, moth: true}); assert.equal(opxy.record('user-open-xy').version, '0.0.8');
});

test('the page knows what is on the OP–XY, on or off; what it marks for removal goes with Install', async t => {
  const opxy = new Opxy(), file = id => opxy.files.has(`/yaffs2/open-xy/modules/${id}.xymod`);
  for (const id of ['karplus', 'cape']) opxy.put(`modules/${id}.xymod`, SITE.mods[id]);
  await Client.setMods(opxy.connect(), new Map([['cape', true]]));
  const f = await ready(t, opxy);
  assert.deepEqual([f.present.sort(), f.selection], [['cape', 'karplus'], ['cape']]);
  f.removing = ['karplus']; f.connect.start(4); assert.deepEqual(lines(f, 'connect-notes'), ['Removes karplus']);
  await installed(f);
  assert.deepEqual([file('karplus'), f.present, f.removing], [false, ['cape'], []]);
  f.connect.stop(); assert.deepEqual(f.present, []);  // without an OP–XY the page says nothing of it
});

test('a mod that is off gets this site’s new file and stays off, unless it is ticked', async t => {
  for (const ticked of [false, true]) await t.test(ticked ? 'ticked' : 'left off', async t => {
    const opxy = new Opxy(), old = xymod('karplus', {version: '0.9.0'});
    await installed(await ready(t, opxy, {selection: ['moth']}));
    opxy.put('modules/karplus.xymod', old); await Client.setMods(opxy.connect(), new Map([['karplus', false]]));
    const f = await ready(t, opxy, {kept: {'open-xy-installed-files': JSON.stringify([crcOf(old)])}}), from = opxy.writes.length; assert.deepEqual(f.selection, ['moth']);
    if (ticked) { f.selection = ['moth', 'karplus']; f.connect.start(4); }
    assert.deepEqual(lines(f, 'connect-notes'), ['Updates karplus', ...(ticked ? ['Turns on karplus'] : [])]);
    await installed(f);
    assert.deepEqual(opxy.mod('karplus'), SITE.mods.karplus); assert.deepEqual(opxy.mods, {karplus: ticked, moth: true});
    assert.deepEqual(opxy.writes.slice(from).filter(what => /^write .*(xymod|os\.ldr)/.test(what)).map(what => what.match(/([\w.]+?)\.(xymod|ldr)/)[1]), ['karplus']);
    f.connect.start(4); assert.deepEqual(lines(f, 'connect-notes'), []);
  });
});

test('a mod from elsewhere is named when this site’s Open-XY offers less than it was made for', () => {
  for (const [offers, named] of [['1.0', ['1.1', '1.2', '2.0']], ['1.1', ['1.2', '2.0']], ['1.2', ['2.0']]]) {
    const files = ['1.0', '1.1', '1.2', '2.0'].map(needs => mod('for-' + needs, {needs})), mods = {files, settings: settings('ok', ...files.map(({id}) => id))};
    assert.deepEqual(installPlan(Client, {...KIT, loader: {interface: offers}}, {library: [], openXy: {}, others: [], mods}, [], '0.0.9').notes,
      ['Won’t load on Open-XY 0.0.9: ' + named.map(needs => 'for-' + needs).join(', ')]);
  }
});

test('what an install changes is named', () => {
  const mods = {files: [mod('karplus'), mod('mine')], settings: settings('ok', 'karplus', 'mine')}, off = {...mods, settings: settings('ok')};
  const notes = (mods, chosen, removed, openXy = {loader: 'yes'}) => installPlan(Client, KIT, {library: [], openXy, mods}, chosen, '1.0', [], removed).notes;
  assert.deepEqual(notes(mods, ['moth']), ['Adds moth', 'Turns off karplus']);
  assert.deepEqual(notes(mods, ['moth'], ['karplus']), ['Adds moth', 'Removes karplus']);
  assert.deepEqual(notes(off, ['karplus']), ['Turns on karplus']); assert.deepEqual(notes(off, []), []);
  assert.deepEqual(notes({files: [], settings: settings('ok', 'karplus')}, ['karplus']), ['Adds karplus']);  // on, but its file is gone
  assert.deepEqual(notes(mods, ['moth'], [], null), []); assert.deepEqual(notes(mods, ['moth'], ['karplus'], null), ['Removes karplus']);
  const detail = (version, there) => installPlan(Client, KIT, {library: [], openXy: {version: there, loader: 'yes'}, mods}, [], version).detail;
  assert.equal(detail('0.0.9', '0.0.8'), 'Open-XY 0.0.9 replaces Open-XY 0.0.8. Your projects and settings stay.');
  for (const there of ['0.0.9', '']) assert.equal(detail('0.0.9', there), 'This updates the Open-XY on your OP–XY. Your projects and settings stay.');
  assert.match(getXyForever('beta.open-xy.com'), /from=open-xy-beta$/); assert.match(getXyForever('open-xy.com'), /from=open-xy$/);
  assert.deepEqual(['beta.open-xy.com', 'open-xy.com', ''].map(siteChannel), ['beta', 'stable', 'stable']);
});

test('what an install undoes is named: the Open-XY taken to update, its delete mark, and mods kept off after crashes', async () => {
  const opxy = new Opxy(), plan = async chosen => installPlan(Client, KIT, await readDevice(Client, opxy.connect(), KIT), chosen, '1.0').notes;
  opxy.firmware('previous', {name: 'Previous OS', version: '0.0.8', kind: 'open-xy'}); opxy.put('logs/status-audio.json', {});
  opxy.put('modules/moth.xymod', xymod('moth')); opxy.put('modules/mine.xymod', xymod('mine'));
  opxy.put('settings.json', {schema: 'open-xy.settings', schema_version: 1, modules: {moth: {enabled: true}, mine: {enabled: true}}, options: {}});
  assert.deepEqual((await plan(['moth'])).slice(-1), ['Updates “Previous OS 0.0.8”, the OS XY Forever kept from before it, in place: Open-XY has run from it.']);
  opxy.packs = 'deleted=previous\n';
  opxy.put('state.json', {schema: 'open-xy.state', schema_version: 1, numbers: {}, skipped: Object.fromEntries(['moth', 'mine', 'karplus'].map(id => [id, {crc32: '00000001', reason: 'crash'}]))});
  opxy.put('crash.json', {schema: 'open-xy.crash', schema_version: 1, unattributed_in_a_row: 2});
  assert.deepEqual((await plan(['moth'])).slice(-3), ['“Previous OS 0.0.8” is marked for deletion: this keeps it.',
    'Your OP–XY turned every mod off after crashes: they load again.', 'Load again, though they crashed your OP–XY: moth, mine']);
});

// An Open-XY 0.0.8 as XY Forever's first start keeps it, and the files its build left in the top folder.
const LEFT = ['/yaffs2/layout.json', '/yaffs2/build.json'];
function withOlder({selected = ['karplus', 'moth'], image, extensions = ['cape'], format = 'opxy-layout/1', layout = {}, left = true, more = []} = {}) {
  const opxy = new Opxy();
  for (const [i, [id, record]] of [['previous', {}], ...more].entries()) opxy.firmware(id, {name: 'Open-XY', version: '0.0.8', kind: 'open-xy', ...record}, Uint8Array.of(i));
  if (left) {
    opxy.files.set(LEFT[1], json({format: 'opxy-kit-build/1', files: {'os.ldr': image ?? opxy.record('previous').sha256, 'content/presets/karplus/default.json': 'b', 'content/display/cape.svg': 'c'}}));
    opxy.files.set(LEFT[0], json({format, profile: 'opxy-1.2.1', selected, extensions,
      machines: {karplus: {engine: 40, page: 60}, moth: {engine: 41, page: 61}, gone: {engine: 42, page: 62}, mine: {engine: 43, page: 63}}, ...layout}));
  }
  return opxy;
}
const boxes = f => f.$('connect-keep').children.map(({children: [box, text]}) => [text.textContent, box.checked]);
const left = opxy => LEFT.filter(path => opxy.files.has(path));
const SITE = siteOf('1.0', Object.fromEntries(['karplus', 'moth', 'cape'].map(id => [id, xymod(id, {kind: id === 'cape' ? 'extension' : 'synth'})])));
const SAVED = ' The project open in it is saved to your project list.';
// The page at step 4 with this OP–XY.
async function ready(t, opxy, options = {}) {
  const f = screen(t, {granted: true, opxy, site: SITE, ...options});
  f.connect.start(); await f.settle(); f.connect.start(4); return f;
}
const installed = async f => { await f.click('Install'); await f.until('installed'); };

test('an older Open-XY from this site: its machines are chosen, and Install replaces it', async t => {
  const opxy = withOlder(), f = await ready(t, opxy);
  assert.deepEqual(f.selection, ['karplus', 'moth', 'cape']);
  assert.deepEqual(f.used[0].numbers.gone, {engine: 42, page: 62});
  f.selection = ['moth']; f.connect.start(4);
  assert.deepEqual(lines(f, 'connect-notes'), ['Replaces your old Open-XY. Your projects stay.' + SAVED]);
  assert.match(f.$('connect-detail').textContent, /^Open-XY starts/); assert.deepEqual(boxes(f), [['Keep the old one too', false]]);
  await installed(f);
  assert.equal(opxy.packs, 'deleted=previous\n'); assert.equal(f.$('connect-keep').hidden, true);
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY is removed at the next start.']);
  // Every number it gave out is held, then its two files go.
  assert.deepEqual(Object.keys(opxy.read('state.json').numbers), ['gone', 'karplus', 'mine', 'moth']); assert.deepEqual(left(opxy), []);
  f.connect.start(4); assert.equal(f.$('connect-keep').hidden, true);  // marked: nothing left to decide
});

test('every machine of an Open-XY 0.0.8 keeps its number when it is replaced', async t => {
  const layout = JSON.parse(readFileSync(new URL('./fixtures/layout_0_0_8.json', import.meta.url), 'utf8')), opxy = withOlder({layout: {...layout, extensions: []}});
  opxy.files.set(LEFT[1], json({format: 'opxy-kit-build/1', files: {'os.ldr': opxy.record('previous').sha256}}));
  const site = siteOf('1.0', Object.fromEntries(layout.selected.map(id => [id, xymod(id)]))); site.kit.fixed = FIXED;
  await installed(await ready(t, opxy, {site}));
  const kept = opxy.read('state.json').numbers, number = ({page, ...own}) => own;
  assert.deepEqual(Object.fromEntries(Object.entries(kept).map(([id, n]) => [id, number(n)])),
    Object.fromEntries(Object.entries(layout.machines).map(([id, n]) => [id, number(n)])));
  for (const [id, {page}] of Object.entries(layout.machines)) if (![2, 7, 21].includes(page)) assert.equal(kept[id].page, page, id);
  assert.deepEqual(left(opxy), []);
});

test('the project open in an older Open-XY: where it goes is said before and after', async t => {
  const opxy = withOlder(); opxy.files.set('/fat32/xy-forever/workspaces/previous/workspace.xy', json('song'));
  const f = await ready(t, opxy); assert.ok(lines(f, 'connect-notes')[0].endsWith(SAVED));
  await installed(f);
  assert.equal(lines(f, 'connect-found').at(-1), 'Your open project is in your project list as “From Open-XY 0.0.8”');
});

test('one left beside a newer Open-XY by an earlier install goes with the next', async t => {
  const opxy = withOlder({more: [['user-open-xy', {name: 'Open-XY 2', version: '1.0', loader: 'yes'}]]}); opxy.startup = 'user-open-xy';
  const f = await ready(t, opxy, {kept: {'open-xy-installed': JSON.stringify([opxy.record('user-open-xy').sha256])}}); assert.equal(lines(f, 'connect-notes')[0], 'Removes your old Open-XY. Your projects stay.' + SAVED);
  await installed(f); assert.equal(opxy.packs, 'deleted=previous\n');
});

test('kept on request, also the next time; nothing of it is touched', async t => {
  const opxy = withOlder(), f = await ready(t, opxy), before = opxy.files.get(Client.LIBRARY_ROOT + '/previous/manifest.json');
  const [box] = f.$('connect-keep').children[0].children; box.checked = true; box.onchange();
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY stays in the menu.']); assert.match(f.$('connect-detail').textContent, /^Open-XY 2 starts/);
  await installed(f);
  assert.equal(opxy.packs, ''); assert.deepEqual(left(opxy), LEFT); assert.deepEqual(lines(f, 'connect-notes'), []);
  assert.equal(opxy.files.get(Client.LIBRARY_ROOT + '/previous/manifest.json'), before);
  f.connect.start(4); assert.deepEqual(boxes(f), [['Keep the old one too', true]]);
});

test('one that may be someone’s own stays unless they say otherwise', async t => {
  for (const [name, options, unticked] of [
    ['machines this site lacks', {selected: ['karplus', 'mine']}, true],
    ['another build’s files', {image: 'c'.repeat(64)}, true],
    ['a layout that doesn’t fit the build', {selected: ['moth']}],
    ['no layout', {left: false}],
  ]) await t.test(name, async t => {
    const opxy = withOlder(options), f = await ready(t, opxy);
    assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY stays in the menu.']); assert.deepEqual(boxes(f), [['Keep the old one too', true]]);
    if (unticked) {
      const [box] = f.$('connect-keep').children[0].children; box.checked = false; box.onchange();
      assert.deepEqual(lines(f, 'connect-notes'), ['Replaces your old Open-XY. Some projects may sound different.' + SAVED]);
      return;
    }
    await installed(f); assert.equal(opxy.packs, '');
  });
});

test('several old ones are told apart, on every line, box and once installed', async t => {
  const opxy = withOlder({more: [['second', {version: '0.0.7'}], ['third', {name: 'Mine'}], ['opxy-125', {name: 'OP-XY', version: '1.2.5', kind: 'official'}]]});
  const f = await ready(t, opxy);
  assert.deepEqual(lines(f, 'connect-notes'), ['Replaces your old Open-XY 0.0.8. Your projects stay.' + SAVED, 'Your old Open-XY 0.0.7 stays in the menu.', 'Your old Open-XY “Mine 0.0.8” stays in the menu.']);
  assert.deepEqual(boxes(f), [['Keep the old Open-XY 0.0.8 too', false], ['Keep the old Open-XY 0.0.7 too', true], ['Keep the old Open-XY “Mine 0.0.8” too', true]]);
  await installed(f);
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY 0.0.8 is removed at the next start.']);
  opxy.packs = 'deleted=previous,opxy-125\n';
  assert.deepEqual((await readDevice(Client, opxy.connect(), KIT)).leaving.sort(), ['OP-XY 1.2.5', 'Your old Open-XY 0.0.8']);
});

test('a choice made in this browser before stays; the OP–XY’s own mods come first', async t => {
  assert.deepEqual((await ready(t, withOlder(), {remembered: true, selection: ['cape']})).selection, ['cape']);
  const opxy = withOlder(); opxy.put('modules/moth.xymod', xymod('moth')); await Client.setMods(opxy.connect(), new Map([['moth', true]]));
  assert.deepEqual((await ready(t, opxy)).selection, ['moth']);
});

test('a cable pulled before the old one is marked: back again, the rest is done', async t => {
  const opxy = withOlder(), f = await ready(t, opxy);
  opxy.refuse = {config: 'disconnected'};
  await f.click('Install'); await f.until('lost'); assert.equal(opxy.packs, ''); assert.equal(f.stored.has('open-xy-unfinished-install'), true);
  opxy.refuse = {}; f.serial.dispatchEvent(new Event('connect')); await f.later(); await f.until('installed');
  assert.equal(opxy.packs, 'deleted=previous\n'); assert.equal(f.stored.has('open-xy-unfinished-install'), false);
});

test('an old one the OP–XY won’t let go of is said, with Open-XY installed', async t => {
  const opxy = withOlder(), f = await ready(t, opxy); opxy.refuse = {config: 'refused'};
  await installed(f); assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY couldn’t be removed. Install again to retry.']); assert.doesNotMatch(f.$('connect-detail').textContent, /starts by itself/);
});

test('Install writes over the Open-XY that loads mods from files; older ones and those marked for deletion are told apart', async () => {
  const old = ['a', 'no'], unknown = ['b', undefined], first = ['c', 'yes'], second = ['d', 'yes'], stock = Client.STOCK_ID;
  for (const [library, startup, replaced, others, marked = []] of [
    [[old], 'a', null, ['A']], [[old], stock, null, ['A']], [[unknown, ['dev', 'yes', 'dev']], 'b', null, ['B']],
    [[old, first], 'a', 'c', ['A']], [[old, unknown, first, second], 'd', 'd', ['A', 'B']], [[first, second], stock, 'c', []],
    [[old, unknown, first, second], 'c', 'c', ['B'], ['a', 'c']],
  ]) {
    const opxy = new Opxy(); opxy.startup = startup; if (marked.length) opxy.packs = `deleted=${marked.join(',')}\n`;
    for (const [id, loader, source] of library) opxy.firmware(id, {name: id.toUpperCase(), kind: 'open-xy', source, loader});
    const device = await readDevice(Client, opxy.connect(), KIT), plan = installPlan(Client, SITE.kit, device, [], '1.0', olderPlan(device));
    assert.equal(device.openXy?.id ?? null, replaced); assert.deepEqual(device.others.map(({label}) => label), others);
    assert.deepEqual(plan.notes, [...others.map(name => `Your old Open-XY “${name}” stays in the menu.`),
      ...marked.includes(replaced) ? [`“${replaced.toUpperCase()}” is marked for deletion: this keeps it.`] : []]);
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

test('only what the OP–XY has ready is ticked', async t => {
  const f = screen(t, {granted: true, mods: {files: [mod('karplus'), mod('mine')], settings: settings('ok', 'karplus', 'mine')}});
  f.connect.start(); await f.settle();
  assert.deepEqual(f.$('connect-found').children.map(li => [li.textContent, li.className]),
    [['1 machine', ''], ['OS 1.2.1', ''], ['Not offered here: mine', 'unticked']]);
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
  const files = {}, f = screen(t, {granted: true, selection: ['moth'], library: [theirs], files});
  f.connect.start(); await f.settle(); f.connect.start(4);
  await f.click('Install'); await f.until('replace');
  assert.match(f.$('connect-detail').textContent, /writes over “Mine”/); assert.equal(f.locks.at(-1), false);
  await f.click('Replace it'); await f.until('installed');
  // Installed from here, it is updated without asking.
  files['/yaffs2/xy-forever/firmware/user-open-xy/manifest.json'] = json({sha256: Client.hex(await Client.sha256(Uint8Array.of(1)))});
  f.connect.start(4); await f.click('Install'); await f.until('installed');
});

test('Replace it is asked once: Finish installing goes on with that answer, for that Open-XY only', async t => {
  const theirs = () => { const opxy = new Opxy(); opxy.firmware('user-open-xy', {name: 'Mine', version: '0.9', kind: 'open-xy', loader: 'yes'}, Uint8Array.of(9)); return opxy; };
  const site = siteOf('1.0', {moth: xymod('moth')}), page = (opxy, kept = {}) => screen(t, {granted: true, selection: ['moth'], opxy, site, kept});
  const answered = async opxy => {
    const f = page(opxy); f.connect.start(); await f.settle(); f.connect.start(4); await f.click('Install'); await f.until('replace');
    return f;
  };
  const whole = theirs(), all = await answered(whole); await all.click('Replace it'); await all.until('installed'); all.connect.stop();
  for (let cut = 1; cut <= whole.writes.length; cut++) for (const other of [false, true]) {
    const opxy = theirs(), f = await answered(opxy); opxy.cut = cut;
    await f.click('Replace it'); await f.until('lost'); f.connect.stop();
    // Meanwhile another build took its place.
    if (other) opxy.firmware('user-open-xy', {name: 'Mine', version: '0.9', kind: 'open-xy', loader: 'yes'}, Uint8Array.of(8));
    const again = page(opxy, Object.fromEntries(f.stored)); again.connect.start(); await again.settle(); assert.equal(again.state(), 'unfinished');
    await again.click('Finish installing'); await again.until(other ? 'replace' : 'installed'); again.connect.stop();
  }
});

test('the end says what starts, and the way back to OP-XY 1.2.1 unless that starts already', async t => {
  for (const [startup, line, back] of [['opxy-121', 'OP-XY 1.2.1 starts when you switch your OP–XY on', false], ['mine', 'Mine starts when you switch your OP–XY on', true],
    ['user-open-xy', 'Starts when you switch your OP–XY on', true]]) {
    const opxy = new Opxy(); opxy.firmware('mine', {name: 'Mine', version: '2', kind: 'custom'});
    opxy.firmware('user-open-xy', {name: 'Open-XY', version: '1.0', kind: 'open-xy', loader: 'yes'}); opxy.startup = startup;
    const f = screen(t, {granted: true, selection: ['moth'], opxy, site: siteOf('1.0', {moth: xymod('moth')}), kept: {'open-xy-installed': JSON.stringify([opxy.record('user-open-xy').sha256])}});
    f.connect.start(); await f.settle(); f.connect.start(4); await f.click('Install'); await f.until('installed');
    assert.deepEqual(lines(f, 'connect-found'), ['Open-XY 1.0', '1 machine', line]);
    const detail = () => f.$('connect-detail').textContent; assert.match(detail(), /To change it later/); assert.equal(/official OS/.test(detail()), back);
    assert.equal(/^Open-XY starts by itself/.test(detail()), startup === 'user-open-xy');
    f.connect.stop();
  }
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
  const opxy = new Opxy(); opxy.firmware('user-open-xy', {name: 'Open-XY', version: '1.0', kind: 'open-xy', loader: 'yes'}); opxy.content('user-open-xy');
  opxy.files.delete(Client.LIBRARY_ROOT + '/opxy-121/os.ldr'); opxy.files.delete(Client.LIBRARY_ROOT + '/opxy-121/manifest.json');
  const f = screen(t, {granted: true, selection: ['moth'], opxy, site: siteOf('1.0', {moth: xymod('moth')})});
  f.connect.start(); await f.settle(); f.connect.start(4); await f.click('Install'); await f.until('replace'); await f.click('Replace it'); await f.until('official');
  assert.deepEqual(f.$('connect-actions').children.map(item => item.textContent), ['Open XY Forever', 'Try again', 'Disconnect']);  // nothing is written: the port can be let go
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
  const plan = known => installPlan(Client, kit, {library: [], openXy: {version: '1.0', loader: 'yes'}, others: [], mods, known}, ['moth', 'karplus'], '1.0');
  assert.deepEqual(plan().notes, ['Replaces files already on your OP–XY: moth']);
  // One this browser sent is no one else's: it is only updated.
  assert.deepEqual(plan(['000000ff']).notes, ['Updates moth']);
  // Off or not, and without an Open-XY there.
  const off = {files: mods.files, settings: settings('ok')};
  assert.deepEqual(installPlan(Client, kit, {library: [], openXy: null, others: [], mods: off}, [], '1.0').notes, ['Replaces files already on your OP–XY: moth']);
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
  const client = {...Client, libraryBases: async () => [{id: 'opxy-121', name: 'OP-XY', kind: 'official'}, previous], findOpenXy: async () => undefined,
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
  assert.deepEqual(notes, ['In projects made with your old Open-XY, clash may open as another machine.']);
});

// A project names a machine by its engine, effect or player number, not by its page.
test('an older one’s number is lost only to another machine that has it; one whose page is taken gets a free page', async () => {
  const {numbers, notes, device} = await upgraded({state: {theirs: {engine: 50, page: 90}, others: {engine: 91, page: 71}}});
  assert.deepEqual(Object.keys(numbers).sort(), ['moth', 'others', 'theirs']); assert.equal(numbers.moth.engine, 51); assert.notEqual(numbers.moth.page, 71);
  assert.deepEqual(notes, ['In projects made with your old Open-XY, karplus may open as another machine.']);
  // A later version's entry may hold it too.
  const later = await upgraded({state: {dust: {kit: 51}}});
  assert.deepEqual([later.numbers, later.notes], [{karplus: {engine: 50, page: 70}}, ['In projects made with your old Open-XY, moth may open as another machine.']]);
  // Kept on request, with every number held that can be: it has been said.
  assert.deepEqual(deviceChoices(KIT, {...device, kept: true, numbers: {numbers}}).notes, []);
});

test('what an older one’s numbers are lost to is said until an install has taken over the rest', async t => {
  const opxy = withOlder(); opxy.put('state.json', {schema: 'open-xy.state', schema_version: 1, numbers: {theirs: {engine: 42, page: 90}, others: {engine: 91, page: 61}}});
  const f = await ready(t, opxy); f.connect.start(1);
  assert.deepEqual(lines(f, 'connect-notes'), ['In projects made with your old Open-XY, gone may open as another machine.']);
  f.connect.start(4); await installed(f); f.connect.stop();
  const {gone, moth, mine, theirs} = opxy.read('state.json').numbers; assert.deepEqual([gone, moth.engine, mine, theirs.engine], [undefined, 41, {engine: 43, page: 63}, 42]);
  // Its layout.json stays for the one that isn't held, and is no news.
  opxy.files.delete(Client.LIBRARY_ROOT + '/previous/os.ldr'); opxy.files.delete(Client.LIBRARY_ROOT + '/previous/manifest.json'); opxy.files.delete(Client.LIBRARY_ROOT + '/previous/files.sha256'); opxy.packs = '';
  assert.equal(left(opxy).length, 2);
  const again = screen(t, {granted: true, opxy, site: SITE}); again.connect.start(); await again.settle();
  assert.deepEqual([again.state(), lines(again, 'connect-notes')], ['connected', []]);
});

test('the numbers of a layout.json with no firmware are named, and written with the next install', async t => {
  const opxy = withOlder(); for (const file of ['os.ldr', 'manifest.json', 'files.sha256']) opxy.files.delete(`${Client.LIBRARY_ROOT}/previous/${file}`);
  opxy.put('state.json', {schema: 'open-xy.state', schema_version: 1, numbers: {karplus: {engine: 40, page: 60}, theirs: {engine: 42, page: 90}}});
  const f = screen(t, {granted: true, opxy, site: SITE, selection: ['moth'], remembered: true}); f.connect.start(); await f.settle();
  assert.deepEqual(lines(f, 'connect-notes'), ['The machine numbers of moth, mine come from a layout.json that an earlier Open-XY left on your OP–XY.',
    'In projects made with an earlier Open-XY, gone may open as another machine.']);
  f.connect.start(4); await installed(f); assert.deepEqual(Object.keys(opxy.read('state.json').numbers).sort(), ['karplus', 'mine', 'moth', 'theirs']);
});

test('with another firmware set to start, the old one goes when the OP–XY is next switched on', async t => {
  const opxy = withOlder({more: [['user-open-xy', {name: 'Open-XY 2', version: '1.0', loader: 'yes'}]]});
  const f = await ready(t, opxy, {kept: {'open-xy-installed': JSON.stringify([opxy.record('user-open-xy').sha256])}}); await installed(f);
  assert.equal(opxy.startup, Client.STOCK_ID);
  assert.deepEqual(lines(f, 'connect-notes'), ['Your old Open-XY is removed the next time you switch your OP–XY on.']);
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
  assert.deepEqual(notes, ['In projects made with your old Open-XY, karplus may open as another machine.']);
});

test('an XY Forever without delete marks for any firmware (before protocol 1.49) is told to update', async t => {
  const f = screen(t, {granted: true, info: {proto: '1.48'}});
  f.connect.start(); await f.settle();
  assert.equal(f.state(), 'outdated');
  const ok = screen(t, {granted: true, info: {proto: '1.49'}});
  ok.connect.start(); await ok.settle();
  assert.equal(ok.state(), 'connected');
});

test('with XY Forever’s own client: before 1.49 nothing is read or written; from 1.49 the older one is marked', async t => {
  const old = withOlder(); old.proto = '1.48';
  const f = screen(t, {granted: true, opxy: old, site: SITE}); f.connect.start(); await f.settle();
  assert.deepEqual([f.state(), old.writes, f.used], ['outdated', [], []]);
  const opxy = withOlder(); opxy.proto = '1.49';
  await installed(await ready(t, opxy)); assert.equal(opxy.packs, 'deleted=previous\n');
});

test('XY Forever’s previous OS stays by default while it is what its uninstall would restore', async () => {
  const previous = {id: 'previous', label: 'Open-XY 0.0.8', image: 'a', own: []};
  const plan = library => olderPlan({others: [previous], library})[0];
  assert.deepEqual([plan([{id: 'opxy-121', kind: 'official'}]).stays, plan([]).stays, plan([{id: 'opxy-121', pending: true}]).stays], [false, true, true]);
  assert.match(installPlan(Client, KIT, {library: [], openXy: null, mods: {files: [], settings: settings('ok')}}, [], '1.0', [plan([])]).notes.join(), /uninstalling XY Forever would need it/);
  assert.equal(olderPlan({others: [{...previous, id: 'user-open-xy-0-0-8'}], library: []})[0].stays, false);  // added through its Firmware page
});

// What a later version may add to state.json (docs/loadable-standard.md): XY Forever's client works with the rest.
const LATER = `{"schema": "open-xy.state", "schema_version": 1, "later": {"a": [3]},
"numbers": {"karplus": {"engine": 40, "page": 60, "second": 92}, "moth": {"kit": 100, "more": [{"b": 101}, "7"]}, "Its Name": 5},
"skipped": {"moth": {"sha256": "77"}}}`;
test('what a later version adds to state.json is no damage, and none of its numbers is another machine’s', async t => {
  const bytes = text => new TextEncoder().encode(text), {numbers, how, kept} = readNumbers(bytes(LATER));
  assert.deepEqual([numbers, how, [...kept.ids], [...kept.taken]], [NUMBERS, 'ok', ['moth', 'Its Name'], [92, 100, 101, 5]]);
  const f = screen(t, {granted: true, files: {'/yaffs2/open-xy/state.json': bytes(LATER)}, mods: {files: [mod('karplus')], settings: settings('ok', 'karplus')}});
  f.connect.start(); await f.settle();
  assert.deepEqual([f.used[0].numbers, f.$('connect-notes').children.map(line => line.textContent)], [NUMBERS, []]);
  // This browser's numbers for others: not where the OP–XY may hold them already.
  const remembered = {moth: {engine: 60, page: 90}, dust: {engine: 100, page: 91}, felt: {effect: 38, page: 92}, comet: {engine: 61, page: 93}};
  assert.deepEqual(buildNumbers(KIT, {numbers: readNumbers(bytes(LATER))}, remembered), {...NUMBERS, felt: remembered.felt, comet: remembered.comet});
  // Damage stays damage.
  for (const [what, from, to] of [['a value a field can’t have', '"engine": 40', '"engine": 300'], ['one in an entry of another form', '"kit": 100', '"page": 256'],
    ['a number held twice', '"kit": 100', '"engine": 40, "page": 61'], ['a name given twice', '"Its Name"', '"karplus"'], ['a skip’s', '"sha256": "77"', '"crc32": 77'], ['no object', '"later": {', '{']])
    assert.equal(readNumbers(bytes(LATER.replace(from, to))).how, 'invalid', what);
  const newer = readNumbers(bytes(LATER.replace('"schema_version": 1', '"schema_version": 2').replace('"kit": 100', '"page": 1000')));
  assert.deepEqual([newer.how, newer.numbers], ['too-new', NUMBERS]);
  assert.equal(readNumbers(null).how, 'missing');
});
