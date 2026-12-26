import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Client from '../builder/xy-forever.mjs';
import {assignNumbers, numbersFit} from '../builder/core.mjs';
import {buildNumbers, createConnect, deviceChoices, errorState, getXyForever, installPlan, readDevice, readNumbers} from '../builder/connect.mjs';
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
  open = () => {}, granted = false, selection = [], info = {}, load, kept = {}, opxy = null, site = {}} = {}) {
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
  const f = {serial, stored, locks: [], builds: 0, opened: 0, closed: 0, nexts: 0, used: [], loaded: [], calls: [], timers: [], selection, hasOs: false, open, mods, os};
  const connection = () => {
    const c = {connected: true, info, onAsk(listener) { f.ask = listener; },
      async close() { c.connected = false; f.closed++; },
      async readFile(path) { f.calls.push(path); if (!files[path]) throw failure('not_found'); return files[path]; }};
    return f.connection = c;
  };
  let startup = 'opxy-121';
  const client = {...Client, firmwareRefusal: () => null, libraryBases: async () => library, configGet: async () => ({base: startup}),
    // An install: the build is only its mods' IDs. `f.cut` throws in place of the firmware's write.
    parseOpenXyZip: async ids => ({osLdr: Uint8Array.of(1), content: new Map(), version: '1.0', loader: true, mods: new Map(ids.map(id => [id, new Uint8Array(32)]))}),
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
  const builder = {kit: () => site.kit ?? KIT, selection: () => f.selection, numbers: () => ({}), hasOs: () => f.hasOs, next: () => f.nexts++,
    loadable: () => f.selection, summary: () => ({version: site.version ?? '1.0', machines: f.selection.length, extensions: 0}),
    build: async () => { f.builds++; return site.zip?.(f.selection) ?? f.selection; }, installing: on => f.locks.push(on), install: () => { f.connect.start(4); return f.connect.install(); },
    async loadOs(bytes) { f.loaded.push(bytes); return f.hasOs = bytes.length === 100; },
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

// What an OP–XY holds, as readDevice gives it.
const holds = numbers => ({numbers: {numbers}});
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

// What the page offers and builds: `mods` are its files.
const siteOf = (version, mods, more = {}) => ({version, kit: {...KIT, loader: {interface: '1.0'},
  packages: {packages: Object.entries(mods).map(([id, data]) => ({...pkg(id), crc32: crcOf(data)}))}},
  zip: ids => buildZip({version: version.replace(' beta', ''), channel: /beta/.test(version) ? 'beta' : 'stable', mods: Object.fromEntries(ids.map(id => [id, mods[id]])), ...more})});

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

test('a mod from elsewhere is named when this site’s Open-XY offers less than it was made for', () => {
  for (const [offers, named] of [['1.0', ['1.1', '1.2', '2.0']], ['1.1', ['1.2', '2.0']], ['1.2', ['2.0']]]) {
    const files = ['1.0', '1.1', '1.2', '2.0'].map(needs => mod('for-' + needs, {needs})), mods = {files, settings: settings('ok', ...files.map(({id}) => id))};
    assert.deepEqual(installPlan(Client, {...KIT, loader: {interface: offers}}, {library: [], openXy: {}, others: [], mods}, [], '0.0.9').notes,
      ['Won’t load on Open-XY 0.0.9: ' + named.map(needs => 'for-' + needs).join(', ')]);
  }
});

test('what an install changes is named', () => {
  const mods = {files: [], settings: settings('ok', 'karplus', 'mine')};
  assert.deepEqual(installPlan(Client, KIT, {library: [], openXy: {loader: 'yes'}, others: [], mods}, ['moth'], '1.0').notes, ['Adds moth', 'Turns off karplus']);
  assert.deepEqual(installPlan(Client, KIT, {library: [], openXy: null, others: [], mods}, ['moth'], '1.0').notes, []);
  const detail = (version, there) => installPlan(Client, KIT, {library: [], openXy: {version: there, loader: 'yes'}, others: [], mods}, [], version).detail;
  assert.equal(detail('0.0.9', '0.0.8'), 'Open-XY 0.0.9 replaces Open-XY 0.0.8. Your projects and settings stay.');
  for (const there of ['0.0.9', '']) assert.equal(detail('0.0.9', there), 'This updates the Open-XY on your OP–XY. Your projects and settings stay.');
  assert.match(getXyForever('beta.open-xy.com'), /from=open-xy-beta$/); assert.match(getXyForever('open-xy.com'), /from=open-xy$/);
  assert.deepEqual(['beta.open-xy.com', 'open-xy.com', ''].map(siteChannel), ['beta', 'stable', 'stable']);
});

test('what an install undoes is named: the Open-XY taken to update, its delete mark, and mods kept off after crashes', async () => {
  const opxy = new Opxy(), plan = async chosen => installPlan(Client, KIT, await readDevice(Client, opxy.connect()), chosen, '1.0').notes;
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

test('only an Open-XY that loads mods from files is replaced; any other stays in the menu', async () => {
  const older = ['a', 'no'], unknown = ['b', undefined], first = ['c', 'yes'], second = ['d', 'yes'];
  for (const [library, startup, replaced, line, detail = replaced ? /^This updates/ : /^The new Open-XY starts/] of [
    [[older], 'a', null, 'Your older Open-XY (A) stays in the menu.'],
    [[older], Client.STOCK_ID, null, 'Your older Open-XY (A) stays in the menu.'],
    [[[...older, 'Open-XY']], 'a', null, 'Your older Open-XY stays in the menu.', /^The new Open-XY 2 starts/],
    [[unknown, ['dev', 'yes', 'DEV', 'dev']], 'b', null, 'Your other Open-XY (B) stays in the menu.'],
    [[older, first], 'a', 'c', 'Your older Open-XY (A) stays in the menu.'],
    [[older, unknown, first, second], 'd', 'd', 'Your other Open-XY (A, B) stays in the menu.'],
    [[first, second], Client.STOCK_ID, 'c', undefined],
  ]) {
    const opxy = new Opxy();
    for (const [id, loader, name = id.toUpperCase(), source] of library) opxy.firmware(id, {name, kind: 'open-xy', source, loader});
    opxy.startup = startup;
    const device = await readDevice(Client, opxy.connect()), plan = installPlan(Client, {...KIT, loader: {interface: '1.0'}}, device, [], '1.0');
    assert.equal(device.openXy?.id ?? null, replaced); assert.equal(plan.notes[0], line);
    assert.match(plan.detail, detail);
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
    const detail = () => f.$('connect-detail').textContent; assert.match(detail(), /^To change it later/); assert.equal(/official OS/.test(detail()), back);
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
  assert.deepEqual(f.$('connect-actions').children.map(item => item.textContent), ['Open XY Forever', 'Try again']);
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
