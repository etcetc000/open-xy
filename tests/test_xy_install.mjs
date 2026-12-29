import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Client from '../builder/xy-forever.mjs';
import {readDevice} from '../builder/connect.mjs';
import {addOs, olderLabel, refuse, startOpenXy, startupAfter, unfinished, writeBuild} from '../builder/xy-install.mjs';
import {Opxy, buildZip, ldr, xymod} from './fixtures/fake_opxy.mjs';

const OPEN_XY = {id: 'user-open-xy', name: 'Open-XY', kind: 'open-xy', loader: 'yes'};
const memory = () => { const kept = new Map(); return {getItem: key => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value), removeItem: key => kept.delete(key)}; };
const NUMBERS = {moth: {engine: 140, page: 160}, karplus: {engine: 141, page: 161}};
const MODS = {moth: xymod('moth'), karplus: xymod('karplus')};
const KIT = {profile: {id: 'opxy-1.2.1', identities: JSON.parse(readFileSync(new URL('../profiles/opxy-1.2.1.json', import.meta.url), 'utf8')).identities},
  machines: [], fixed: {}, packages: {packages: Object.keys(MODS).map(id => ({id, kind: 'synth'}))}};

// Install as the page does it, with the client the site carries. Resolves with what was written.
async function install(opxy, options) { const from = opxy.writes.length; await replace(opxy, {remove: () => false, ...options}); return opxy.writes.slice(from); }
// The same, for what became of the older ones that `remove` picks.
async function replace(opxy, {storage = memory(), packaged = Object.keys(MODS), onProgress, client = Client, remove = () => true, removeMods, updates, numbers = NUMBERS, ...build} = {}) {
  const connection = opxy.connect(), bundle = await Client.parseOpenXyZip(buildZip({mods: MODS, numbers, ...build}));
  const device = await readDevice(Client, connection, KIT);
  return writeBuild(client, connection, device, bundle, {packaged, storage, onProgress, removeMods, updates, remove: device.others.filter(remove), numbers, rules: KIT.profile.identities});
}
const sentMods = writes => writes.filter(what => /^write .*\.xymod$/.test(what)).map(what => what.split('/').at(-1).slice(0, -6));
const firmwareWrites = writes => writes.filter(what => /^write .*os\.ldr$/.test(what));

test('a first install is added as Open-XY and starts from then on', async () => {
  const opxy = new Opxy(), storage = memory(), shares = [];
  await install(opxy, {storage, onProgress: share => shares.push(share)});
  assert.deepEqual([opxy.library, opxy.startup, opxy.record('user-open-xy').name], [['opxy-121', 'user-open-xy'], 'user-open-xy', 'Open-XY']);
  assert.deepEqual(opxy.mods, {karplus: true, moth: true}); assert.deepEqual(opxy.read('state.json').numbers, NUMBERS);
  assert.equal(unfinished(storage, await readDevice(Client, opxy.connect(), KIT)), null);
  assert.ok(shares.length && shares.every((share, i) => share <= 1 && share >= (shares[i - 1] ?? 0)));
});

test('stable to beta and back: one Open-XY, its numbers and what is on kept, only new files sent', async () => {
  const opxy = new Opxy(), entry = () => { const {name, version, interface: offers} = opxy.record('user-open-xy'); return [name, version, offers]; };
  await install(opxy);
  opxy.put('modules/mine.xymod', xymod('mine')); await Client.setMods(opxy.connect(), new Map([['mine', true]]));
  const numbers = {...opxy.read('state.json').numbers, mine: {engine: 200, page: 200}, gone: {effect: 201, page: 201}};
  opxy.put('state.json', {...opxy.read('state.json'), numbers});

  const moth = xymod('moth', {version: '2.0.0', needs: '1.2'}), beta = {version: '0.0.9', channel: 'beta', interface: '1.2', os: 2};
  assert.deepEqual(sentMods(await install(opxy, {...beta, mods: {...MODS, moth}, numbers: {moth: {engine: 150, page: 170}}})), ['moth']);
  assert.deepEqual(entry(), ['Open-XY', '0.0.9 beta', '1.2']); assert.deepEqual(opxy.read('state.json').numbers, numbers);
  // The beta wrote its settings in a form that the stable one doesn't read.
  opxy.put('settings.json', {...opxy.read('settings.json'), schema_version: 2, options: {speed: 2}}); const newer = opxy.read('settings.json');
  opxy.put('crash.json', {schema: 'open-xy.crash', schema_version: 1, unattributed_in_a_row: 2});

  assert.deepEqual(sentMods(await install(opxy)), ['moth']);
  assert.deepEqual(entry(), ['Open-XY', '0.0.8', '1.0']); assert.deepEqual(opxy.library, ['opxy-121', 'user-open-xy']);
  assert.deepEqual(opxy.read('state.json').numbers, numbers); assert.deepEqual(opxy.mods, {karplus: true, mine: true, moth: true});
  assert.deepEqual([opxy.read('settings.json').schema_version, opxy.read('settings.newer.json'), opxy.read('crash.json')], [1, newer, null]);
  assert.equal(opxy.startup, 'user-open-xy');
});

test('a machine on a stock page keeps its number and gets a page of its own', async () => {
  const opxy = new Opxy(); await install(opxy, {mods: {pingpong: xymod('pingpong', {kind: 'effect'})}, numbers: {pingpong: {effect: 39, page: 21}}});
  const {effect, page} = opxy.read('state.json').numbers.pingpong; assert.equal(effect, 39); assert.ok(page > 83);
});

test('what a later version added to state.json is written back as it stands, and none of its numbers is given', async () => {
  const added = ['"later": {"a": [3]}', '"dust": {"kit": 100, "more": [{"b": 140}]}', '"felt": {"engine": 150, "page": 170, "second": 161}', '"dust": {"sha256": "77"}'], opxy = new Opxy();
  opxy.put('state.json', new TextEncoder().encode(`{"schema": "open-xy.state", "schema_version": 1, ${added[0]},\n"numbers": {${added[1]}, ${added[2]}},\n"skipped": {${added[3]}}}\n`));
  await install(opxy);  // moth asks for engine 140, karplus for page 161
  const text = new TextDecoder().decode(opxy.files.get('/yaffs2/open-xy/state.json')), {moth, karplus} = opxy.read('state.json').numbers;
  assert.ok(added.every(part => text.includes(part)), text);
  assert.deepEqual([moth, karplus.engine], [undefined, 141]); assert.ok(![100, 140, 161, 170].includes(karplus.page));
});

test('with the same firmware only the machines are written; what the site doesn’t have stays as it is', async () => {
  const opxy = new Opxy(); await install(opxy);
  opxy.put('modules/mine.xymod', xymod('mine')); await Client.setMods(opxy.connect(), new Map([['mine', true]]));
  assert.deepEqual(await install(opxy), []);
  const writes = await install(opxy, {mods: {moth: xymod('moth', {version: '1.1.0'})}});
  assert.deepEqual([sentMods(writes), firmwareWrites(writes)], [['moth'], []]);
  assert.deepEqual(opxy.mods, {karplus: false, mine: true, moth: true}); assert.ok(opxy.mod('karplus'));
});

test('a mod that is removed is turned off, then its file goes; its numbers stay, also after a cut', async () => {
  const moth = {mods: {moth: MODS.moth}, removeMods: ['karplus']}, whole = new Opxy(); await install(whole);
  whole.put('state.json', {...whole.read('state.json'), numbers: {...NUMBERS, gone: {effect: 201, page: 201}}});
  const check = (opxy, what) => assert.deepEqual([opxy.mods.karplus ?? false, opxy.mod('karplus'), opxy.mods.moth, opxy.read('state.json').numbers],
    [false, null, true, {...NUMBERS, gone: {effect: 201, page: 201}}], what);
  const first = whole.copy(), writes = await install(first, moth); check(first);
  assert.deepEqual(sentMods(writes), []); assert.deepEqual(firmwareWrites(writes), []);
  for (let cut = 1; cut <= writes.length; cut++) {
    const opxy = whole.copy(), storage = memory(); opxy.cut = cut;
    await assert.rejects(install(opxy, {...moth, storage}), {code: 'disconnected'});
    assert.ok(opxy.mod('karplus') || !opxy.mods.karplus);  // never on without its file
    await install(opxy, {...moth, storage}); check(opxy, `cut at write ${cut}`);
  }
  // Also over settings of a newer version, and one whose file is gone is no error.
  const newer = whole.copy(); newer.put('settings.json', {...newer.read('settings.json'), schema_version: 2});
  await install(newer, moth); check(newer, 'newer settings'); await install(newer, moth); check(newer, 'again');
  // It comes back with the number it had.
  await install(first, {numbers: {...NUMBERS, karplus: {engine: 150, page: 170}}}); assert.deepEqual(first.read('state.json').numbers.karplus, NUMBERS.karplus);
});

test('the room of a mod that is removed counts', async () => {
  const opxy = new Opxy(); await install(opxy, {mods: {karplus: MODS.karplus}});
  let least = 0; for (;; least += 16) { opxy.space = least; const probe = opxy.copy(); try { await install(probe, {mods: {moth: MODS.moth}}); break; } catch (error) { assert.equal(error.state, 'space'); } }
  opxy.space = least - MODS.karplus.length;
  await assert.rejects(install(opxy.copy(), {mods: {moth: MODS.moth}}), {state: 'space'});
  await install(opxy, {mods: {moth: MODS.moth}, removeMods: ['karplus']}); assert.ok(opxy.mod('moth'));
});

test('an off mod’s new file: sent once, still off, also after a cut and a newer version', async () => {
  const old = xymod('karplus', {version: '0.9.0'}), updates = new Map([['karplus', MODS.karplus]]), moth = {mods: {moth: MODS.moth}, os: 2, version: '0.0.9'};
  const start = new Opxy(); await install(start, {mods: {...MODS, karplus: old}}); await Client.setMods(start.connect(), new Map([['karplus', false]]));
  const check = (opxy, what) => assert.deepEqual([opxy.mods, opxy.mod('karplus'), opxy.record('user-open-xy').version], [{karplus: false, moth: true}, MODS.karplus, '0.0.9'], what);
  const whole = start.copy(), writes = await install(whole, {...moth, updates}); check(whole); assert.deepEqual(sentMods(writes), ['karplus']);
  for (let cut = 1; cut <= writes.length; cut++) {
    const opxy = start.copy(), storage = memory(); opxy.cut = cut;
    await assert.rejects(install(opxy, {...moth, updates, storage}), {code: 'disconnected'}); assert.equal(opxy.mods.karplus, false);
    await install(opxy, {...moth, updates, storage}); check(opxy, `cut at write ${cut}`);
  }
  // Ticked later: on, and not sent again.
  assert.deepEqual(sentMods(await install(whole, {...moth, mods: MODS})), []); assert.deepEqual(whole.mods, {karplus: true, moth: true});
});

test('a mod’s new file is sent after XY Forever’s add, which may still refuse', async () => {
  const old = xymod('karplus', {version: '0.9.0'}), opxy = new Opxy(); await install(opxy, {mods: {...MODS, karplus: old}});
  const client = {...Client, addOpenXyFirmware: async () => { throw new Error('Refused.'); }};
  await assert.rejects(install(opxy, {mods: {moth: MODS.moth}, os: 2, updates: new Map([['karplus', MODS.karplus]]), client}), /Refused/);
  assert.deepEqual(opxy.mod('karplus'), old);
});

test('what a crash or a delete mark left is cleared with the firmware, and so is a beta that became stable', async () => {
  for (const [name, leave, gone] of [
    ['skipped', opxy => opxy.put('state.json', {...opxy.read('state.json'), skipped: {moth: {crc32: '00000001', reason: 'crash'}}}), opxy => !Object.keys(opxy.read('state.json').skipped).length],
    ['held', opxy => opxy.put('logs/starting.json', {schema: 'open-xy.starting', schema_version: 1, attempts: 2}), opxy => !opxy.read('logs/starting.json')],
    ['marked', opxy => { opxy.packs = 'deleted=user-open-xy\n'; }, opxy => !opxy.packs.includes('user-open-xy')],
  ]) {
    const opxy = new Opxy(); await install(opxy); leave(opxy);
    assert.equal(firmwareWrites(await install(opxy)).length, 1, name); assert.ok(gone(opxy), name);
    assert.deepEqual(opxy.read('state.json').numbers, NUMBERS); assert.deepEqual(await install(opxy), []);
  }
  // Nothing clears what a later version keeps there, so it is no reason to send the firmware.
  const later = new Opxy(); await install(later); later.put('state.json', {...later.read('state.json'), skipped: {moth: {until: 3}}});
  assert.deepEqual(await install(later), []);
  const opxy = new Opxy(); await install(opxy, {channel: 'beta'}); await install(opxy);
  assert.equal(opxy.record('user-open-xy').version, '0.0.8');
});

test('another firmware that starts still does after an update', async () => {
  const opxy = new Opxy(); await install(opxy);
  opxy.firmware('mine', {name: 'Mine', kind: 'custom'}); opxy.startup = 'mine';
  await install(opxy, {os: 2}); assert.equal(opxy.startup, 'mine');
});

test('beside an older Open-XY the new one is added, under a free name, and starts', async () => {
  for (const older of [true, false]) {
    const opxy = new Opxy(); opxy.firmware('user-old', {name: 'open-xy', kind: 'open-xy', loader: 'no'}); if (older) opxy.startup = 'user-old';
    await install(opxy);
    assert.deepEqual([opxy.library.length, opxy.record(opxy.startup).name], [3, 'Open-XY 2']);
  }
});

test('a version in the name goes with the next update; a name of one’s own stays', async () => {
  for (const [name, then] of [['Open-XY 0.0.7', 'Open-XY'], ['Open-XY 0.0.9 beta', 'Open-XY'], ['Mine', 'Mine']]) {
    const opxy = new Opxy(); await install(opxy); opxy.firmware('user-open-xy', {name, version: '0.0.7', kind: 'open-xy', loader: 'yes'});
    await install(opxy); assert.deepEqual([opxy.library.length, opxy.record('user-open-xy').name], [2, then]);
  }
});

test('a cable pulled at any write: the next install ends as one that was never cut', async () => {
  const start = new Opxy(); await install(start, {version: '0.0.9', channel: 'beta', os: 2, mods: {...MODS, moth: xymod('moth', {version: '2.0.0'})}});
  start.put('settings.json', {...start.read('settings.json'), schema_version: 2});
  start.put('state.json', {...start.read('state.json'), skipped: {moth: {crc32: '00000001', reason: 'crash'}}});
  const mine = start.copy(); mine.firmware('mine', {name: 'Mine', kind: 'custom'}); mine.startup = 'mine';
  for (const [name, from] of [['first', new Opxy()], ['back to stable', start], ['another one starts', mine]]) {
    const whole = from.copy(), count = (await install(whole)).length; assert.ok(count > 10);
    const end = opxy => [...opxy.files].filter(([path]) => !path.endsWith('/')).map(([path, data]) => [path, Client.hex(data)]).sort(([a], [b]) => a < b ? -1 : 1);
    for (let cut = 1; cut <= count; cut++) {
      const opxy = from.copy(), storage = memory(); opxy.cut = cut;
      await assert.rejects(install(opxy, {storage}), {code: 'disconnected'}); assert.ok(unfinished(storage, await readDevice(Client, opxy.connect(), KIT)));
      // What is set to start is there: between the two renames of XY Forever's swap it was not, and that read put it back.
      assert.ok(opxy.files.has(`${Client.LIBRARY_ROOT}/${opxy.startup}/os.ldr`), `${name}, cut at write ${cut}: ${opxy.writes.at(-1)}`);
      for (const [id, own] of Object.entries(from.read('state.json')?.numbers ?? {})) assert.deepEqual(opxy.read('state.json').numbers[id], own);
      await install(opxy, {storage});
      assert.deepEqual(end(opxy), end(whole), `${name}, cut at write ${cut}`);
      assert.deepEqual([opxy.startup, unfinished(storage, await readDevice(Client, opxy.connect(), KIT))], [whole.startup, null]);
    }
  }
  assert.equal(mine.startup, 'mine');
  assert.equal(startupAfter({library: [], startup: 'opxy-121', openXy: OPEN_XY}, {startup: 'deleted since'}), null);
});

// Cuts an install between the two renames of XY Forever's swap. `lost`: as a client up to 4d3ff9ab then left it, which erased both.
async function cutSwap(from, storage, lost) {
  const writes = await install(from.copy()), opxy = from.copy(), at = writes.findIndex(what => /^move .*\.old$/.test(what)); assert.ok(at >= 0);
  opxy.cut = at + 2;
  await assert.rejects(install(opxy, {storage}), {code: 'disconnected'});
  const [, id] = /\/firmware\/(\S+) /.exec(writes[at]); assert.ok(!opxy.library.includes(id));
  for (const path of [...opxy.files.keys()]) if (lost && /\/firmware\/[^/]+\.(old|new)(\/|$)/.test(path)) opxy.files.delete(path);
  return opxy;
}

test('cut between the two renames of XY Forever’s swap, reading the OP–XY brings the Open-XY back whole, with its ID and name', async () => {
  for (const [id, name] of [['user-open-xy', 'Open-XY'], ['user-open-xy', 'Mine'], ['user-open-xy-2', 'Mine']]) {
    const from = new Opxy(); from.firmware(id, {name, version: '0.0.7', kind: 'open-xy', loader: 'yes'}); from.startup = id;
    const storage = memory(), opxy = await cutSwap(from, storage);
    const device = await readDevice(Client, opxy.connect(), KIT);
    assert.deepEqual([device.openXy?.id, opxy.library.filter(one => one !== 'opxy-121'), opxy.record(id).name], [id, [id], name]);
    assert.ok(opxy.files.has(`${Client.LIBRARY_ROOT}/${id}/os.ldr`)); assert.ok(unfinished(storage, device));
    await install(opxy, {storage});
    assert.deepEqual([opxy.library.filter(one => one !== 'opxy-121'), opxy.record(id).name, opxy.startup], [[id], name, id]);
  }
});

test('an Open-XY that an earlier client lost in a cut swap comes back under its name, or the one that gives its ID', async () => {
  for (const [id, name, back] of [['user-mine', 'Mine', ['user-mine', 'Mine']], ['user-open-xy', 'Mine', ['user-open-xy', 'Open-XY']],
    ['user-open-xy-2', 'Mine', ['user-mine', 'Mine']]]) {
    const from = new Opxy(); from.firmware(id, {name, version: '0.0.7', kind: 'open-xy', loader: 'yes'}); from.startup = id;
    const storage = memory(), opxy = await cutSwap(from, storage, true);
    await install(opxy, {storage});
    const now = opxy.library.filter(one => one !== 'opxy-121');
    assert.deepEqual([now, opxy.record(now[0]).name, opxy.startup], [[back[0]], back[1], back[0]], id);
  }
});

test('it is done once the OP–XY has stored what starts', async () => {
  const opxy = new Opxy(), storage = memory(), writes = ['saved', 'writing', 'writing', 'saved'];  // the first: before the change
  let pauses = 0;
  const client = {...Client, configGet: async () => ({base: opxy.startup, write: writes.shift()})}, connect = opxy.connect.bind(opxy);
  opxy.connect = () => Object.assign(connect(), {async pause() { pauses++; assert.ok(unfinished(storage, await readDevice(Client, opxy.connect(), KIT))); }});
  await install(opxy, {client, storage}); assert.deepEqual([pauses, unfinished(storage, await readDevice(Client, opxy.connect(), KIT))], [2, null]);
  client.configGet = async () => ({base: opxy.startup, write: 'failed'});
  await assert.rejects(install(opxy, {client, storage}), /didn’t save/); assert.ok(unfinished(storage, await readDevice(Client, opxy.connect(), KIT)));
});

test('nothing is written without room or into a full library', async () => {
  const opxy = new Opxy(), storage = memory(); opxy.space = 10;
  await assert.rejects(install(opxy, {storage}), {state: 'space', detail: 'This needs 1 MB and your OP–XY has 0 MB free.'});
  assert.deepEqual([opxy.writes, unfinished(storage, await readDevice(Client, opxy.connect(), KIT))], [[], null]);
  const library = Array(16).fill({id: 'opxy-121'});
  assert.throws(() => refuse(Client, {library, openXy: null}), {state: 'full'});
  refuse(Client, {library, openXy: OPEN_XY});  // it is replaced in place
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

test('an unfinished install’s choice holds for the OP–XY and Open-XY it was for, for a day', async () => {
  const opxy = new Opxy(), storage = memory(); await install(opxy, {storage}); opxy.cut = 3;
  await assert.rejects(install(opxy, {storage, os: 2}), {code: 'disconnected'});
  const kept = storage.getItem('open-xy-unfinished-install'), now = Date.now(), device = await readDevice(Client, opxy.connect(), KIT);
  assert.deepEqual(unfinished(storage, device, now), {startup: null});
  for (const other of [{...device, library: [...device.library, {id: 'mine', name: 'Mine', kind: 'custom'}]},
    {...device, openXy: {...OPEN_XY, id: 'user-open-xy-2'}}, device]) {
    storage.setItem('open-xy-unfinished-install', kept);
    const late = other === device;
    assert.equal(unfinished(storage, other, late ? now + 25 * 3600_000 : now), null);
    // Another OP–XY leaves it for when that one is back; only its age drops it.
    assert.equal(storage.getItem('open-xy-unfinished-install'), late ? null : kept);
  }
});

test('a build XY Forever would refuse is refused before anything is written', async () => {
  const opxy = new Opxy(), storage = memory();
  await assert.rejects(install(opxy, {storage, client: {...Client, firmwareRefusal: () => 'its first block is damaged.'}}), /isn’t an OP–XY firmware/);
  assert.deepEqual([opxy.writes, storage.getItem('open-xy-unfinished-install')], [[], null]);
});

test('Start gives up when the OP–XY neither boots nor works on it', async () => {
  for (const report of [async () => ({state: 'running'}), async () => { throw new Client.XyfError('busy', 'busy'); }]) {
    let pauses = 0;
    const connection = {connected: true, link: {waitClosed: async () => true}, async call() {}, async pause() { pauses++; }};
    await assert.rejects(startOpenXy({...Client, sequenceReport: report}, connection, {openXy: OPEN_XY, startup: 'opxy-121'}), /didn’t start in time/);
    assert.ok(pauses > 10 && pauses <= 2401, String(pauses));
  }
});

test('what XY Forever’s own add would refuse is said before anything is written', async () => {
  const root = '/yaffs2/xy-forever/', record = root + 'content-state.json', official = root + 'firmware/opxy-121/';
  const has = (opxy, path, text) => opxy.files.set(path, new TextEncoder().encode(text)), read = (opxy, path) => new TextDecoder().decode(opxy.files.get(path));
  const cut = opxy => { opxy.content('user-open-xy'); has(opxy, record, read(opxy, record).replace('"installed"', '"switching"')); };
  const noOfficial = opxy => { for (const path of [...opxy.files.keys()]) if (path.startsWith(official)) opxy.files.delete(path); };
  for (const [leave, refused] of [
    [opxy => has(opxy, record, 'damaged\n'), {state: 'repair'}],
    [opxy => { opxy.content('user-open-xy'); noOfficial(opxy); }, {state: 'official'}],
    [opxy => { cut(opxy); noOfficial(opxy); }, {state: 'official'}],
    [opxy => has(opxy, official + 'content.sha256', `${'0'.repeat(64)}  a.json\n`), /content\/a\.json would replace a file of the official OS/],
  ]) {
    const opxy = new Opxy(), storage = memory(); await install(opxy, {storage}); leave(opxy);
    const from = opxy.writes.length;
    await assert.rejects(install(opxy, {storage, os: 2, content: {'a.json': new Uint8Array(4)}}), refused);
    assert.equal(opxy.writes.length, from); assert.equal(storage.getItem('open-xy-unfinished-install'), null);
  }
  // A cut content switch, with OS 1.2.1 to switch to meanwhile, the client's add finishes.
  for (const leave of [cut, opxy => { cut(opxy); opxy.files.set(record + '.old', opxy.files.get(record)); opxy.files.delete(record); }]) {
    const opxy = new Opxy(); await install(opxy); leave(opxy);
    await install(opxy, {os: 2});
    assert.deepEqual([opxy.startup, read(opxy, record).includes('"state":"installed","entry":"user-open-xy"'), Client.hex(opxy.files.get(`${Client.LIBRARY_ROOT}/user-open-xy/os.ldr`))], ['user-open-xy', true, Client.hex(ldr(2))]);
  }
});

test('one an earlier client lost in a cut swap that comes back under another ID: the project open in it is saved among the others', async () => {
  const from = new Opxy(); from.firmware('user-open-xy-2', {name: 'Mine', version: '0.0.7', kind: 'open-xy', loader: 'yes'}); from.startup = 'user-open-xy-2';
  for (const [path, data] of Object.entries({'/yaffs2/xy-forever/workspace-state.json': json({state: 'active', entry: 'user-open-xy-2'}),
    '/fat32/projects/workspace.xy': json('song')})) from.files.set(path, data);
  const storage = memory(), opxy = await cutSwap(from, storage, true);
  assert.deepEqual((await replace(opxy, {storage, remove: () => false})).projects, ['From Mine 0.0.7']);  // the version it was, not the new one's
  assert.deepEqual([opxy.library, saved(opxy)], [['opxy-121', 'user-mine'], ['From Mine 0.0.7.xy']]);
});

// An OP–XY with an older Open-XY, what its build left, and a project open in it.
const LAYOUT = '/yaffs2/layout.json', BUILD = '/yaffs2/build.json', PROJECTS = '/fat32/projects/user/', SAVED = 'From Open-XY 0.0.8';
const OLD_NUMBERS = {moth: {engine: 40, page: 60}, gone: {engine: 42, page: 62}}, json = value => new TextEncoder().encode(JSON.stringify(value));
function withOlder({more = {}, workspace = {state: 'active', entry: 'previous'}} = {}) {
  const opxy = new Opxy(); opxy.firmware('previous', {name: 'Open-XY', version: '0.0.8', kind: 'open-xy'}); opxy.startup = 'previous';
  for (const [path, data] of Object.entries({[BUILD]: json({format: 'opxy-kit-build/1', files: {'os.ldr': opxy.record('previous').sha256}}),
    [LAYOUT]: json({format: 'opxy-layout/1', profile: 'opxy-1.2.1', selected: ['moth'], machines: OLD_NUMBERS}),
    '/yaffs2/xy-forever/workspace-state.json': json(workspace), '/fat32/projects/workspace.xy': json('song'), '/fat32/projects/workspace.oxy': json('more'), ...more})) opxy.files.set(path, data);
  return opxy;
}
const old = {numbers: OLD_NUMBERS, mods: {moth: MODS.moth}, version: '0.1.0'};
const saved = opxy => opxy.under(PROJECTS.slice(0, -1)).map(({name}) => name).sort();
const marked = opxy => opxy.packs.includes('deleted=previous');

test('an older Open-XY goes last: the new one starts, the numbers and the open project are kept', async () => {
  const opxy = withOlder(), before = opxy.record('previous');
  assert.deepEqual(await replace(opxy, old), {removed: true, projects: [SAVED], kept: []});
  const order = ['startup user-open-xy', `write ${PROJECTS}${SAVED}.oxy`, `write ${PROJECTS}${SAVED}.xy`, 'config', `delete ${LAYOUT}`, `delete ${BUILD}`];
  assert.deepEqual(opxy.writes.slice(-order.length - 1).filter(what => order.includes(what)), order);
  assert.deepEqual(opxy.read('state.json').numbers, OLD_NUMBERS); assert.ok(marked(opxy));
  // Its record says so, and its list of files has that record's hash: nothing else in them changes.
  assert.deepEqual([opxy.record('user-open-xy').name, opxy.record('previous')], ['Open-XY', {...before, name: 'Old Open-XY'}]);
  const [list, record] = ['files.sha256', 'manifest.json'].map(name => opxy.files.get(`${Client.LIBRARY_ROOT}/previous/${name}`));
  assert.ok(new TextDecoder().decode(list).includes(Client.hex(await Client.sha256(record)) + '  manifest.json\n'));
});

test('a cable pulled at any write leaves one that starts, and installing again finishes', async () => {
  const whole = withOlder(); await replace(whole, old);
  for (let cut = 1; cut <= whole.writes.length; cut++) {
    const opxy = withOlder(), storage = memory(); opxy.cut = cut;
    await assert.rejects(replace(opxy, {...old, storage}), {code: 'disconnected'});
    assert.ok(opxy.files.has(`${Client.LIBRARY_ROOT}/${opxy.startup}/os.ldr`)); assert.equal(marked(opxy) && opxy.startup === 'previous', false);
    await replace(opxy, {...old, storage});
    assert.deepEqual([opxy.startup, marked(opxy), saved(opxy), opxy.files.has(LAYOUT), opxy.files.has(BUILD), opxy.read('state.json').numbers],
      ['user-open-xy', true, [SAVED + '.oxy', SAVED + '.xy'], false, false, OLD_NUMBERS], `cut at write ${cut}`);
  }
});

test('"Open-XY" is free for the new one, whatever is there of an earlier run', async () => {
  const names = async ({name = 'Open-XY', other = null, kept = false, damaged = false, loader = null} = {}) => {
    const opxy = withOlder(); opxy.firmware('previous', {name, version: '0.0.8', kind: 'open-xy'});
    if (other) opxy.firmware('x', other);
    if (loader) opxy.firmware('user-open-xy', {name: loader, version: '0.0.7', kind: 'open-xy', loader: 'yes'});
    if (damaged) opxy.files.set(`${Client.LIBRARY_ROOT}/previous/files.sha256`, json(''));
    await replace(opxy, {...old, version: '0.0.8', remove: () => !kept});
    return ['previous', 'user-open-xy', 'user-open-xy-2'].filter(id => opxy.library.includes(id)).map(id => opxy.record(id).name);
  };
  assert.deepEqual(await names({name: 'Old Open-XY'}), ['Old Open-XY', 'Open-XY']);
  assert.deepEqual(await names({other: {name: 'old open-xy', kind: 'custom'}}), ['Old Open-XY 2', 'Open-XY']);
  // Beside one that stays, or can't be renamed.
  assert.deepEqual(await names({kept: true}), ['Open-XY', 'Open-XY 2']);
  assert.deepEqual(await names({damaged: true}), ['Open-XY', 'Open-XY 2']);
  // One that is updated and has a version in its name gets "Open-XY" too.
  assert.deepEqual(await names({loader: 'Open-XY 0.0.7'}), ['Old Open-XY', 'Open-XY']);
  assert.deepEqual(await names({loader: 'Open-XY 0.0.7', kept: true}), ['Open-XY', 'Open-XY 2']);
  assert.deepEqual(await names({loader: 'Mine'}), ['Open-XY', 'Mine']);
  assert.deepEqual(['Old Open-XY', 'Old Open-XY 2', 'Old Open-XY mine'].map(name => olderLabel(Client, {name, version: '0.0.8', kind: 'open-xy'})),
    ['Open-XY 0.0.8', 'Open-XY 0.0.8', 'Old Open-XY mine 0.0.8']);
});

test('the saved project is named after the version, not after the number XY Forever gave its name', async () => {
  for (const [name, project] of [['Open-XY 2', SAVED], ['Old Open-XY 2', SAVED], ['Mine 2', 'From Mine 2 0.0.8']]) {
    const opxy = withOlder(); opxy.firmware('previous', {name, version: '0.0.8', kind: 'open-xy'});
    opxy.files.set(BUILD, json({format: 'opxy-kit-build/1', files: {'os.ldr': opxy.record('previous').sha256}}));
    assert.deepEqual((await replace(opxy, old)).projects, [project]);
  }
});

test('its workspace is saved only when it would be lost, beside a project of that name', async () => {
  const parked = {'/fat32/xy-forever/workspaces/previous/workspace.xy': json('parked')};
  for (const [options, projects] of [
    [{workspace: {state: 'active', entry: 'opxy-121'}}, []],
    [{workspace: {state: 'active', entry: 'opxy-121'}, more: parked}, [SAVED]],
    [{more: {[PROJECTS + SAVED + '.xy']: json('else')}}, [SAVED + ' 2']],
    [{more: {[PROJECTS + SAVED + '.xy']: json('song')}}, [SAVED]],
    [{more: {'/fat32/projects/workspace.openxy': json('newer'), [PROJECTS + SAVED + '.xy']: json('song')}}, [SAVED + ' 2', SAVED]],
  ]) assert.deepEqual((await replace(withOlder(options), old)).projects, projects);
});

test('a workspace that is a project file is saved as one, and so is the older one beside it', async () => {
  const opxy = withOlder({more: {'/fat32/projects/workspace.openxy': json('newer')}}); await replace(opxy, old);
  assert.deepEqual(saved(opxy), [SAVED + ' 2.oxy', SAVED + ' 2.xy', SAVED + '.openxy']);
});

test('a copy cut short is finished under its own name, and both the open and the parked project are named', async () => {
  const parked = {more: {'/fat32/xy-forever/workspaces/previous/workspace.xy': json('parked')}}, whole = withOlder(parked); await replace(whole, old);
  const opxy = withOlder(parked); opxy.cut = whole.writes.indexOf(`write ${PROJECTS}${SAVED}.xy`) + 1;
  await assert.rejects(replace(opxy, old), {code: 'disconnected'}); assert.deepEqual(saved(opxy), [SAVED + '.oxy']);
  assert.deepEqual((await replace(opxy, old)).projects, [SAVED, SAVED + ' 2']);
  assert.deepEqual(saved(opxy), [SAVED + ' 2.xy', SAVED + '.oxy', SAVED + '.xy']);
});

test('layout.json and build.json stay while they belong to one that stays, or hold a number that isn’t kept', async () => {
  const left = opxy => [BUILD, LAYOUT].every(path => opxy.files.has(path));
  const kept = withOlder(); await replace(kept, {...old, remove: () => false}); assert.ok(left(kept)); assert.equal(marked(kept), false);
  const other = withOlder({more: {[LAYOUT]: json({format: 'opxy-layout/1', machines: {theirs: {engine: 50, page: 70}}})}});
  await replace(other, old); assert.ok(left(other)); assert.ok(marked(other));
  const foreign = withOlder({more: {[BUILD]: json({format: 'mine'})}}); await replace(foreign, old); assert.ok(left(foreign));
});

test('an OP–XY that can’t save what starts: nothing is written, the older one keeps its name', async () => {
  const opxy = withOlder(), client = {...Client, configGet: async c => ({...await Client.configGet(c), write: 'failed'})};
  opxy.firmware('user-open-xy', {name: 'Open-XY 0.0.7', version: '0.0.7', kind: 'open-xy', loader: 'yes'});
  await assert.rejects(replace(opxy, {...old, version: '0.0.8', client}), /didn’t save/);
  assert.deepEqual([opxy.writes, opxy.record('previous').name], [[], 'Open-XY']);
});

test('an old one whose open project can’t be copied stays, and says why', async () => {
  const opxy = withOlder(); opxy.refuse = {[`write ${PROJECTS}${SAVED}.oxy`]: 'storage'};
  const {projects, kept, removed} = await replace(opxy, old);
  assert.deepEqual([projects, kept.map(({id}) => id), typeof kept[0].why, removed], [[], ['previous'], 'string', true]);
  assert.equal(marked(opxy), false);  // its project stays with it
  assert.ok(opxy.files.has(LAYOUT) && opxy.files.has(BUILD));  // still of a firmware that stays
});

test('a refusal comes before a mod marked Remove is deleted', async () => {
  const opxy = new Opxy(); await install(opxy); const from = opxy.writes.length;
  await assert.rejects(install(opxy, {os: 2, mods: {moth: MODS.moth}, removeMods: ['karplus'], client: {...Client, firmwareRefusal: () => 'its first block is damaged.'}}), /isn’t an OP–XY firmware/);
  assert.equal(opxy.writes.length, from); assert.ok(opxy.mod('karplus'));
});
