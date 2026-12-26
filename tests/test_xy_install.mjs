import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Client from '../builder/xy-forever.mjs';
import {addOs, entryName, olderLabel, refuse, startOpenXy, startupAfter, unfinished, writeBuild} from '../builder/xy-install.mjs';

const utf8 = text => new TextEncoder().encode(text);
const STATE = '/yaffs2/open-xy/state.json';
const OPEN_XY = {id: 'user-open-xy', name: 'Open-XY', kind: 'open-xy', loader: 'yes'}, STOCK = {id: 'opxy-121', name: 'OP-XY', kind: 'official'};
const xymod = crc => { const data = new Uint8Array(32); new DataView(data.buffer).setUint32(12, crc, true); return data; };
const bundle = (mods, os = 1) => ({osLdr: Uint8Array.of(os), content: new Map([['a.json', Uint8Array.of(2)]]),
  mods: new Map(Object.entries(mods).map(([id, crc]) => [id, xymod(crc)])), numbers: new Map([['moth', {pool: 'engine', number: 40, page: 60}]])});  // as parseOpenXyZip gives them
const memory = () => { const kept = new Map(); return {getItem: key => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value), removeItem: key => kept.delete(key)}; };

// The library, startup firmware and mod settings of an OP–XY, and the writes in order. `cut`: the write that fails.
function opxy({library = [STOCK], startup = 'opxy-121', on = [], state = 'ok', free = 1e9, held = null, cut = null} = {}) {
  const f = {calls: [], startup, on: new Set(on)};
  const write = (...call) => { if (call[0] === cut) throw new Client.XyfError('disconnected', 'gone'); f.calls.push(call.join(' ')); };
  f.device = {library, startup, openXy: library.find(entry => entry.loader === 'yes') ?? null, state: null, mods: {files: [], settings: {state, on: f.on}}};
  // Every firmware's own record, and `held` as its list of files. A name is changed by writing both.
  const LIST = utf8(`${'0'.repeat(64)}  manifest.json\n`);
  f.connection = {async readFile(path) {
    if (f.records?.[path]) return f.records[path];
    if (!/(manifest\.json|files\.sha256)$/.test(path)) throw new Client.XyfError('not_found', path);
    return path.endsWith('.sha256') ? held ?? LIST : utf8(JSON.stringify({name: '', kept: 1}));
  }, async writeFile(path, data) {
    if (path.endsWith('files.sha256')) return write('list', path.split('/').at(-2));
    if (path.endsWith('manifest.json')) return write('rename', path.split('/').at(-2), JSON.parse(new TextDecoder().decode(data)).name);
    write('file', path);
  }, async deleteFile(path) { write('delete', path); }};
  f.client = {...Client, firmwareRefusal: () => null, freeSpace: async () => free, checkMods: async () => {}, configGet: async () => ({base: f.startup}),
    async sendMods(c, mods) { write('mods', ...mods.keys()); },
    async setMods(c, changes) { write('set', ...[...changes].map(([id, value]) => id + '=' + value)); return true; },
    async setStartup(c, id) { write('startup', id); f.startup = id; },
    async addOpenXyFirmware(c, sent, target, {onStage}) {
      onStage({kind: 'mods', done: 64, total: 64});
      if (target.replace) f.startup = 'opxy-121';  // as while its content is taken out
      write('firmware', target.replace ? 'replace ' + target.replace : target.name);
      onStage({kind: 'upload', done: 2, total: 2});
      return {id: 'user-open-xy', mods: 'on'};
    }};
  f.storage = memory(); f.shares = [];
  f.write = (build, packaged = ['moth', 'karplus'], removeMods = []) => writeBuild(f.client, f.connection, f.device, build,
    {packaged, removeMods, storage: f.storage, onProgress: share => f.shares.push(share)});
  return f;
}
// The library's record of a build.
const listOf = async build => utf8((await Promise.all([['os.ldr', build.osLdr], ['content/a.json', build.content.get('a.json')],
  ['manifest.json', utf8('x')]].map(async ([path, data]) => `${Client.hex(await Client.sha256(data))}  ${path}\n`))).join(''));

test('a first install is added as Open-XY and starts from then on', async () => {
  const f = opxy();
  await f.write(bundle({moth: 1}));
  assert.deepEqual(f.calls, ['firmware Open-XY', 'startup user-open-xy']);
  assert.equal(unfinished(f.storage, f.device), null);
  assert.ok(f.shares.every((share, i) => share <= 1 && share >= (f.shares[i - 1] ?? 0)));
});

test('a machine on a stock page is sent with its number and a page of its own', async () => {
  for (const there of [false, true]) {
    const f = opxy(there ? {library: [STOCK, OPEN_XY], startup: 'user-open-xy'} : {}), build = {...bundle({pingpong: 1}), numbers: new Map()};
    let sent = null;
    const {addOpenXyFirmware} = f.client;
    f.client.addOpenXyFirmware = (c, given, ...rest) => { sent = given.numbers; return addOpenXyFirmware(c, given, ...rest); };
    await writeBuild(f.client, f.connection, f.device, build, {packaged: ['pingpong'], storage: f.storage,
      numbers: {pingpong: {effect: 39, page: 21}, moth: {engine: 40, page: 60}}, rules: {effect_page: 21, sample_pages: [2, 7]}, pages: [60, 61]});
    assert.deepEqual([...sent], [['pingpong', {pool: 'effect', number: 39, page: 61}]]);
  }
});

test('with the same firmware only the machines are written; what the site doesn’t have stays as it is', async () => {
  const build = bundle({moth: 1});
  const f = opxy({library: [STOCK, OPEN_XY], startup: 'user-open-xy', on: ['karplus', 'mine'], held: await listOf(build)});
  await f.write(build);
  assert.deepEqual(f.calls, ['mods moth', 'file ' + STATE, 'set karplus=false moth=true']);
});

test('a mod that is removed is turned off, then its file goes, before anything is sent; its numbers stay', async () => {
  const build = bundle({moth: 1}), held = await listOf(build), file = id => `delete /yaffs2/open-xy/modules/${id}.xymod`;
  const options = {library: [STOCK, OPEN_XY], startup: 'user-open-xy', on: ['karplus', 'mine'], held};
  const f = opxy(options);
  f.device.state = utf8('{"schema":"open-xy.state","schema_version":1,"numbers":{"karplus":{"engine":41,"page":61},"moth":{"engine":40,"page":60}}}');
  await f.write(build, ['moth', 'karplus', 'dust'], ['karplus', 'dust']);
  assert.deepEqual(f.calls, ['set karplus=false', file('karplus'), file('dust'), 'mods moth', 'set moth=true']);  // state.json isn't written
  // A cable pulled before the file is gone leaves it off, and the next Install finishes. One that is gone is no error.
  const cut = opxy({...options, cut: 'delete'});
  await assert.rejects(cut.write(build, undefined, ['karplus']), {code: 'disconnected'});
  assert.deepEqual(cut.calls, ['set karplus=false']); assert.ok(unfinished(cut.storage, cut.device));
  const gone = opxy(options); gone.connection.deleteFile = async () => { throw new Client.XyfError('not_found', 'gone'); };
  await gone.write(build, undefined, ['karplus']); assert.equal(unfinished(gone.storage, gone.device), null);
  // Its room counts.
  const small = opxy({...options, free: 10}); small.device.mods.files = [{id: 'karplus', size: 100}];
  await small.write(build, undefined, ['karplus']); await assert.rejects(small.write(build), {state: 'space'});
});

test('a new Open-XY takes the place of the one there, loses the version in its name, and what started still does', async () => {
  const f = opxy({library: [STOCK, {...OPEN_XY, name: 'Open-XY 0.0.8'}, {id: 'mine', name: 'Mine', kind: 'custom'}], startup: 'mine', on: ['karplus']});
  await f.write(bundle({moth: 1}));
  assert.deepEqual(f.calls, ['list user-open-xy', 'rename user-open-xy Open-XY', 'firmware replace user-open-xy', 'set karplus=false', 'startup mine']);
  assert.deepEqual(['Open-XY 0.0.8', 'open-xy v1.2', 'Open-XY', 'My Open-XY 2'].map(name => entryName({library: [], openXy: {id: 'a', name}})),
    ['Open-XY', 'Open-XY', 'Open-XY', 'My Open-XY 2']);
});

test('beside an older Open-XY the new one is added, under a free name, and starts', async () => {
  const older = {id: 'user-open-xy-old', name: 'open-xy', kind: 'open-xy', loader: 'no'};
  for (const startup of [older.id, 'opxy-121']) {
    const f = opxy({library: [STOCK, older], startup});
    await f.write(bundle({moth: 1}));
    assert.deepEqual(f.calls, ['firmware Open-XY 2', 'startup user-open-xy']);
  }
  // A version is dropped from the name only for one that is free; the numbered one keeps its name.
  assert.equal(entryName({library: [older], openXy: {...OPEN_XY, name: 'Open-XY 0.0.8'}}), 'Open-XY 2');
  assert.equal(entryName({library: [older, {...OPEN_XY, name: 'Open-XY 2'}], openXy: {...OPEN_XY, name: 'Open-XY 2'}}), 'Open-XY 2');
});

test('after a cable pulled partway the next install puts the startup firmware right', async () => {
  const f = opxy({library: [STOCK, OPEN_XY], startup: 'user-open-xy', cut: 'firmware'});
  await assert.rejects(f.write(bundle({moth: 1})), {code: 'disconnected'});
  assert.deepEqual(unfinished(f.storage, f.device), {startup: null}); assert.equal(f.startup, 'opxy-121');
  const again = opxy({library: [STOCK, OPEN_XY], startup: 'opxy-121'});
  again.storage = f.storage;
  await again.write(bundle({moth: 1}));
  assert.equal(again.startup, 'user-open-xy'); assert.equal(unfinished(f.storage, f.device), null);
  assert.equal(startupAfter({library: [STOCK], startup: 'opxy-121', openXy: OPEN_XY}, {startup: 'deleted since'}), null);
});

test('it is done once the OP–XY has stored what starts', async () => {
  const f = opxy(), writes = ['saved', 'writing', 'writing', 'saved'];  // the first: before the change
  f.client.configGet = async () => ({base: f.startup, write: writes.shift()});
  let pauses = 0; f.connection.pause = async () => { pauses++; assert.ok(unfinished(f.storage, f.device)); };
  await f.write(bundle({moth: 1})); assert.deepEqual([pauses, unfinished(f.storage, f.device)], [2, null]);
  f.client.configGet = async () => ({base: f.startup, write: 'failed'});
  await assert.rejects(f.write(bundle({moth: 1})), /didn’t save/); assert.ok(unfinished(f.storage, f.device));
});

test('nothing is written without room, over newer settings or into a full library', async () => {
  const small = opxy({free: 10});
  await assert.rejects(small.write(bundle({moth: 1})), {state: 'space', detail: 'This needs 1 MB and your OP–XY has 0 MB free.'});
  const newer = opxy({state: 'newer'});
  await assert.rejects(newer.write(bundle({moth: 1})), {state: 'newer'});
  const full = {library: Array(16).fill(STOCK), mods: {settings: {state: 'ok'}}};
  assert.throws(() => refuse(Client, {...full, openXy: null}), {state: 'full'});
  refuse(Client, {...full, openXy: OPEN_XY});  // it is replaced in place
  assert.deepEqual([small.calls, newer.calls, unfinished(small.storage, small.device)], [[], [], null]);
});

test('Start boots Open-XY once when another firmware is set to start', async () => {
  const calls = [], connection = {connected: true, link: {waitClosed: async () => true},
    async call(name, {mode, id}) { calls.push([name, mode, id].join(' ')); connection.connected = false; }};
  const client = {...Client, startFirmware: async () => calls.push('startup')};
  await startOpenXy(client, connection, {openXy: OPEN_XY, startup: 'user-open-xy'});
  await startOpenXy(client, connection, {openXy: OPEN_XY, startup: 'opxy-121'});
  assert.deepEqual(calls, ['startup', 'menu.converge 2 user-open-xy']);
});

test('only the official 1.2.1 .tfw is added', async () => {
  const outcome = {outcome: 'queued', ready: true, queued: false, reason: ''}, client = {...Client, firmwareTfw: ([version]) => ({id: 'opxy-' + version}),
    addFirmwareTfw: async () => ({id: 'opxy-121', outcome: outcome.outcome}), importQueuedFirmware: async () => outcome};
  await assert.rejects(addOs(client, {}, [125], () => {}), /isn’t the official 1\.2\.1/);
  assert.equal(await addOs(client, {}, [121], () => {}), true);
  Object.assign(outcome, {ready: false, queued: true});
  assert.equal(await addOs(client, {}, [121], () => {}), false);  // unpacked at the next start
  Object.assign(outcome, {queued: false, reason: 'It is damaged.'});
  await assert.rejects(addOs(client, {}, [121], () => {}), /It is damaged/);
});

// An older Open-XY that Install replaces, over an OP–XY whose files are kept: {path: bytes}.
const OLDER = {id: 'previous', name: 'Open-XY', version: '0.0.8', kind: 'open-xy', loader: '', label: 'Open-XY 0.0.8', image: 'a',
  layout: {machines: {moth: {engine: 40, page: 60}, gone: {engine: 42, page: 62}}}};
const LIST = '/yaffs2/xy-forever/firmware/previous/files.sha256', RECORD = '/yaffs2/xy-forever/firmware/previous/manifest.json';
const RULES = JSON.parse(readFileSync(new URL('../profiles/opxy-1.2.1.json', import.meta.url), 'utf8')).identities;
function withOlder({more = {}, workspace = {state: 'active', entry: 'previous'}, remove = [OLDER]} = {}) {
  const f = opxy({library: [STOCK, OLDER], startup: 'previous'}), json = value => utf8(JSON.stringify(value));
  Object.assign(f.device, {others: [OLDER], marked: []});
  f.deleted = []; f.cut = null;
  f.files = {'/yaffs2/build.json': json({format: 'opxy-kit-build/1', files: {'os.ldr': 'a'}}), '/yaffs2/layout.json': json({format: 'opxy-layout/1', ...OLDER.layout}),
    '/yaffs2/xy-forever/workspace-state.json': json(workspace), '/fat32/projects/workspace.xy': utf8('song'), '/fat32/projects/workspace.oxy': utf8('more'), ...more};
  f.files[RECORD] = utf8('{"name":"Open-XY","sha256":"a"}\n'); f.files[LIST] = utf8(`${'1'.repeat(64)}  content/x\n${'0'.repeat(64)}  manifest.json\n${'2'.repeat(64)}  os.ldr\n`);
  const step = (name, ...rest) => { if (f.cut === name) throw new Client.XyfError('disconnected', 'gone'); f.calls.push([name, ...rest].join(' ')); };
  const missing = path => new Client.XyfError('not_found', path);
  Object.assign(f.connection, {
    async readFile(path) { if (!f.files[path]) throw missing(path); return f.files[path]; },
    async writeFile(path, data) { step(path === LIST ? 'list' : path === RECORD ? 'rename' : 'write', path); f.files[path] = data; }, async deleteFile(path) { step('delete', path); delete f.files[path]; },
    async listDir(folder) {
      const names = Object.keys(f.files).filter(path => path.startsWith(folder + '/')).map(path => path.slice(folder.length + 1)).filter(name => !name.includes('/'));
      if (!names.length && !f.made?.includes(folder)) throw missing(folder);
      return names.map(name => ({name, size: f.files[folder + '/' + name].length}));
    },
    async makeDir(path) { (f.made ??= []).push(path); }, async fileSha256(path) { return Client.sha256(f.files[path]); },
    async copyFile(from, to) { step('copy', to); f.files[to] = f.files[from]; }});
  const {addOpenXyFirmware, setStartup} = f.client;
  Object.assign(f.client, {configGet: async () => ({base: f.startup, write: 'saved', packs: {deleted: f.deleted}}),
    addOpenXyFirmware: (...args) => { step('add'); return addOpenXyFirmware(...args); }, setStartup: (...args) => { step('start'); return setStartup(...args); },
    async savePackChanges(c, changes) { step('mark'); f.deleted = changes.map(({pack}) => pack.id); }});
  f.install = () => writeBuild(f.client, f.connection, f.device, bundle({moth: 1}), {packaged: ['moth'], storage: f.storage, version: '0.1.0',
    remove, numbers: OLDER.layout.machines, rules: RULES});
  f.saved = () => Object.keys(f.files).filter(path => path.startsWith('/fat32/projects/user/')).map(path => path.slice(21));
  return f;
}
const SAVED = 'From Open-XY 0.0.8';

test('an older Open-XY goes last: the new one starts, the numbers and the open project are kept', async () => {
  const f = withOlder();
  assert.deepEqual(await f.install(), {removed: true, projects: [SAVED], kept: []});
  assert.deepEqual(f.calls, ['list ' + LIST, 'rename ' + RECORD, 'add', 'firmware Open-XY', 'start', 'startup user-open-xy', 'write ' + STATE,
    `copy /fat32/projects/user/${SAVED}.oxy`, `copy /fat32/projects/user/${SAVED}.xy`, 'mark', 'delete /yaffs2/layout.json', 'delete /yaffs2/build.json']);
  assert.deepEqual(Object.keys(JSON.parse(new TextDecoder().decode(f.files[STATE])).numbers), ['gone', 'moth']);
  // Its record says so, and its list of files has that record's hash: nothing else in them changes.
  assert.deepEqual(JSON.parse(new TextDecoder().decode(f.files[RECORD])), {name: 'Old Open-XY', sha256: 'a'});
  assert.equal(new TextDecoder().decode(f.files[LIST]), `${'1'.repeat(64)}  content/x\n${Client.hex(await Client.sha256(f.files[RECORD]))}  manifest.json\n${'2'.repeat(64)}  os.ldr\n`);
  assert.equal(entryName({library: [OLDER], openXy: {...OPEN_XY, name: 'Open-XY 2'}}, '0.1.0'), 'Open-XY 2');
  assert.equal(entryName({library: [OLDER], openXy: null}, '0.0.8'), 'Open-XY 2');  // the same version: XY Forever wants another name
});

test('a cable pulled at any point leaves one that starts, and installing again finishes', async () => {
  for (const cut of ['list', 'rename', 'add', 'start', 'write', 'copy', 'mark', 'delete']) {
    const f = withOlder(); f.cut = cut;
    await assert.rejects(f.install(), {code: 'disconnected'});
    assert.equal(f.startup, ['list', 'rename', 'add', 'start'].includes(cut) ? 'previous' : 'user-open-xy', cut);
    assert.deepEqual(f.deleted, cut === 'delete' ? ['previous'] : [], cut);
    assert.ok(f.files['/yaffs2/layout.json'], cut); assert.ok(f.storage.getItem('open-xy-unfinished-install'), cut);
    f.cut = null; await f.install();
    assert.deepEqual([f.startup, f.deleted, f.saved().sort()], ['user-open-xy', ['previous'], [SAVED + '.oxy', SAVED + '.xy']], cut);
    assert.equal(f.files['/yaffs2/layout.json'] ?? f.files['/yaffs2/build.json'], undefined, cut);
  }
});

test('"Open-XY" is free for the new one, whatever is there of an earlier run', async () => {
  const names = async (library, {gone = ['previous'], openXy = null, damaged = false} = {}) => {
    const f = opxy({library: [STOCK, ...library], startup: 'previous'});
    f.device.openXy = openXy; f.device.marked = gone;
    if (damaged) f.connection.readFile = async () => utf8('');
    await f.write(bundle({moth: 1}));
    return f.calls.filter(call => /^(rename|firmware)/.test(call));
  };
  const old = {...OLDER, name: 'Old Open-XY'}, second = {...OPEN_XY, name: 'Open-XY 2'};
  assert.deepEqual(await names([old]), ['firmware Open-XY']);
  assert.deepEqual(await names([OLDER, {...OPEN_XY, id: 'x', name: 'old open-xy'}]), ['rename previous Old Open-XY 2', 'firmware Open-XY']);
  assert.deepEqual(await names([OLDER, second], {openXy: second}), ['rename previous Old Open-XY', 'rename user-open-xy Open-XY', 'firmware replace user-open-xy']);
  assert.deepEqual(await names([OLDER, second], {openXy: second, gone: []}), ['firmware replace user-open-xy']);
  assert.deepEqual(await names([OLDER], {damaged: true}), ['firmware Open-XY 2']);  // a name is no reason to stop
  assert.deepEqual(['Old Open-XY', 'Old Open-XY 2', 'Old Open-XY mine'].map(name => olderLabel(Client, {...OLDER, name})),
    ['Open-XY 0.0.8', 'Open-XY 0.0.8', 'Old Open-XY mine 0.0.8']);
});

test('its workspace is saved only when it would be lost, beside a project of that name', async () => {
  const parked = {'/fat32/xy-forever/workspaces/previous/workspace.xy': utf8('parked')}, user = '/fat32/projects/user/';
  for (const [options, projects] of [
    [{workspace: {state: 'active', entry: 'opxy-121'}}, []],
    [{workspace: {state: 'active', entry: 'opxy-121'}, more: parked}, [SAVED]],
    [{more: {[user + SAVED + '.xy']: utf8('else')}}, [SAVED + ' 2']],
    [{more: {[user + SAVED + '.xy']: utf8('song')}}, [SAVED]],
  ]) assert.deepEqual((await withOlder(options).install()).projects, projects);
});

test('a copy cut short is finished under its own name, and both the open and the parked project are named', async () => {
  const f = withOlder({more: {'/fat32/xy-forever/workspaces/previous/workspace.xy': utf8('parked')}});
  const {copyFile} = f.connection;
  let once = true;
  f.connection.copyFile = async (from, to, options) => {
    if (once && to.endsWith('.xy')) { once = false; throw new Client.XyfError('disconnected', 'gone'); }
    return copyFile(from, to, options);
  };
  await assert.rejects(f.install(), {code: 'disconnected'});
  assert.deepEqual(f.saved(), [SAVED + '.oxy']);
  assert.deepEqual((await f.install()).projects, [SAVED, SAVED + ' 2']);
  assert.deepEqual(f.saved().sort(), [SAVED + ' 2.xy', SAVED + '.oxy', SAVED + '.xy']);
});

test('layout.json and build.json stay while they belong to one that stays, or hold a number that isn’t kept', async () => {
  const kept = withOlder({remove: []}); await kept.install();
  assert.ok(kept.files['/yaffs2/build.json'] && kept.files['/yaffs2/layout.json']); assert.deepEqual(kept.deleted, []);
  const other = {format: 'opxy-layout/1', machines: {theirs: {engine: 50, page: 70}}};
  const f = withOlder({more: {'/yaffs2/layout.json': utf8(JSON.stringify(other))}}); await f.install();
  assert.ok(f.files['/yaffs2/build.json'] && f.files['/yaffs2/layout.json']); assert.deepEqual(f.deleted, ['previous']);
  const foreign = withOlder({more: {'/yaffs2/build.json': utf8('{"format":"mine"}')}}); await foreign.install();
  assert.ok(foreign.files['/yaffs2/build.json'] && foreign.files['/yaffs2/layout.json']);
});

test('an unfinished install’s choice holds for the OP–XY and Open-XY it was for, for a day', async () => {
  const f = opxy({library: [STOCK, OPEN_XY], startup: 'user-open-xy', cut: 'firmware'});
  await assert.rejects(f.write(bundle({moth: 1})), {code: 'disconnected'});
  const kept = f.storage.getItem('open-xy-unfinished-install'), now = Date.now();
  assert.deepEqual(unfinished(f.storage, f.device, now), {startup: null});
  for (const other of [{...f.device, library: [STOCK, OPEN_XY, {id: 'mine', name: 'Mine', kind: 'custom'}]},
    {...f.device, openXy: {...OPEN_XY, id: 'user-open-xy-2'}}, f.device]) {
    f.storage.setItem('open-xy-unfinished-install', kept);
    const late = other === f.device;
    assert.equal(unfinished(f.storage, other, late ? now + 25 * 3600_000 : now), null);
    // Another OP–XY leaves it for when that one is back; only its age drops it.
    assert.equal(f.storage.getItem('open-xy-unfinished-install'), late ? null : kept);
  }
});

test('a build XY Forever would refuse is refused before anything is written', async () => {
  const f = opxy();
  f.client.firmwareRefusal = () => 'its first block is damaged.';
  await assert.rejects(f.write(bundle({moth: 1})), /isn’t an OP–XY firmware/);
  assert.deepEqual([f.calls, unfinished(f.storage, f.device)], [[], null]);
});

test('Start gives up when the OP–XY neither boots nor works on it', async () => {
  for (const report of [async () => ({state: 'running'}), async () => { throw new Client.XyfError('busy', 'busy'); }]) {
    let pauses = 0;
    const connection = {connected: true, link: {waitClosed: async () => true}, async call() {}, async pause() { pauses++; }};
    await assert.rejects(startOpenXy({...Client, sequenceReport: report}, connection, {openXy: OPEN_XY, startup: 'opxy-121'}), /didn’t start in time/);
    assert.ok(pauses > 10 && pauses <= 2401, String(pauses));
  }
});

test('a refusal comes before a mod marked Remove is deleted', async () => {
  const f = opxy({library: [STOCK, OPEN_XY], startup: 'user-open-xy', on: ['karplus']});
  f.client.firmwareRefusal = () => 'its first block is damaged.';
  await assert.rejects(f.write(bundle({moth: 1}), undefined, ['karplus']), /isn’t an OP–XY firmware/);
  assert.deepEqual(f.calls, []);
});

test('what XY Forever’s own add would refuse is said before anything is written', async () => {
  const head = state => utf8(`{"schema":"xy-forever.content-state","schema_version":1,"state":"${state}","entry":"user-open-xy","files":[\n]}\n`);
  const cases = [
    [{library: [STOCK, OPEN_XY]}, {'/yaffs2/xy-forever/content-state.json': head('switching')}, {state: 'repair'}],
    [{library: [OPEN_XY]}, {'/yaffs2/xy-forever/content-state.json': head('installed')}, {state: 'official'}],
    [{}, {'/yaffs2/xy-forever/firmware/opxy-121/content.sha256': utf8(`${'0'.repeat(64)}  a.json\n`)}, /content\/a\.json would replace a file of the official OS/],
  ];
  for (const [options, records, refused] of cases) {
    const f = opxy({startup: 'user-open-xy', ...options, on: ['karplus']});
    f.records = records;
    await assert.rejects(f.write(bundle({moth: 1}), undefined, []), refused);
    assert.deepEqual(f.calls, []);
  }
});

test('an old one whose open project can’t be copied stays, and says why', async () => {
  const f = withOlder();
  f.connection.copyFile = async () => { throw new Client.XyfError('storage', 'full'); };
  const result = await f.install();
  assert.deepEqual([result.projects, result.kept.map(({id}) => id), typeof result.kept[0].why, result.removed], [[], ['previous'], 'string', true]);
  assert.deepEqual(f.deleted, []);  // not marked: its project stays with it
  assert.ok(f.files['/yaffs2/layout.json'] && f.files['/yaffs2/build.json']);  // still of a firmware that stays
});
