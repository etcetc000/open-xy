import test from 'node:test';
import assert from 'node:assert/strict';
import * as Client from '../builder/xy-forever.mjs';
import {readDevice} from '../builder/connect.mjs';
import {addOs, refuse, startOpenXy, startupAfter, unfinished, writeBuild} from '../builder/xy-install.mjs';
import {Opxy, buildZip, ldr, xymod} from './fixtures/fake_opxy.mjs';

const OPEN_XY = {id: 'user-open-xy', name: 'Open-XY', kind: 'open-xy', loader: 'yes'};
const memory = () => { const kept = new Map(); return {getItem: key => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value), removeItem: key => kept.delete(key)}; };
const NUMBERS = {moth: {engine: 140, page: 160}, karplus: {engine: 141, page: 161}};
const MODS = {moth: xymod('moth'), karplus: xymod('karplus')};

// Install as the page does it, with the client the site carries. Resolves with what was written.
async function install(opxy, {storage = memory(), packaged = Object.keys(MODS), onProgress, client = Client, ...build} = {}) {
  const connection = opxy.connect(), from = opxy.writes.length;
  const bundle = await Client.parseOpenXyZip(buildZip({mods: MODS, numbers: NUMBERS, ...build}));
  await writeBuild(client, connection, await readDevice(Client, connection), bundle, {packaged, storage, onProgress});
  return opxy.writes.slice(from);
}
const sentMods = writes => writes.filter(what => /^write .*\.xymod$/.test(what)).map(what => what.split('/').at(-1).slice(0, -6));
const firmwareWrites = writes => writes.filter(what => /^write .*os\.ldr$/.test(what));

test('a first install is added as Open-XY and starts from then on', async () => {
  const opxy = new Opxy(), storage = memory(), shares = [];
  await install(opxy, {storage, onProgress: share => shares.push(share)});
  assert.deepEqual([opxy.library, opxy.startup, opxy.record('user-open-xy').name], [['opxy-121', 'user-open-xy'], 'user-open-xy', 'Open-XY']);
  assert.deepEqual(opxy.mods, {karplus: true, moth: true}); assert.deepEqual(opxy.read('state.json').numbers, NUMBERS);
  assert.equal(unfinished(storage, await readDevice(Client, opxy.connect())), null);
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
  const gaps = [];
  for (const [name, from] of [['first', new Opxy()], ['back to stable', start], ['another one starts', mine]]) {
    const whole = from.copy(), count = (await install(whole)).length; assert.ok(count > 10);
    const end = opxy => [...opxy.files].filter(([path]) => !path.endsWith('/')).map(([path, data]) => [path, Client.hex(data)]).sort(([a], [b]) => a < b ? -1 : 1);
    for (let cut = 1; cut <= count; cut++) {
      const opxy = from.copy(), storage = memory(); opxy.cut = cut;
      await assert.rejects(install(opxy, {storage}), {code: 'disconnected'}); assert.ok(unfinished(storage, await readDevice(Client, opxy.connect())));
      // What is set to start is there, but between the two renames of XY Forever's swap, which leave no entry for a moment.
      const swapped = /^move \S+\/firmware\/(\S+) \S+-old$/.exec(opxy.writes.at(-1))?.[1] === opxy.startup;
      if (swapped) gaps.push(name);
      else assert.ok(opxy.files.has(`${Client.LIBRARY_ROOT}/${opxy.startup}/os.ldr`), `${name}, cut at write ${cut}: ${opxy.writes.at(-1)}`);
      for (const [id, own] of Object.entries(from.read('state.json')?.numbers ?? {})) assert.deepEqual(opxy.read('state.json').numbers[id], own);
      await install(opxy, {storage});
      assert.deepEqual(end(opxy), end(whole), `${name}, cut at write ${cut}`);
      assert.deepEqual([opxy.startup, unfinished(storage, await readDevice(Client, opxy.connect()))], [whole.startup, null]);
    }
  }
  assert.deepEqual(gaps, ['back to stable']);
  assert.equal(mine.startup, 'mine');
  assert.equal(startupAfter({library: [], startup: 'opxy-121', openXy: OPEN_XY}, {startup: 'deleted since'}), null);
});

test('cut between the two renames of XY Forever’s swap, the Open-XY comes back under its name, or the one that gives its ID', async () => {
  for (const [id, name, back] of [['user-mine', 'Mine', ['user-mine', 'Mine']], ['user-open-xy', 'Mine', ['user-open-xy', 'Open-XY']],
    ['user-open-xy-2', 'Mine', ['user-mine', 'Mine']]]) {
    const from = new Opxy(); from.firmware(id, {name, version: '0.0.7', kind: 'open-xy', loader: 'yes'}); from.startup = id;
    const writes = await install(from.copy()), opxy = from.copy(), storage = memory();
    opxy.cut = writes.findIndex(what => what.endsWith('-old')) + 2;
    await assert.rejects(install(opxy, {storage}), {code: 'disconnected'}); assert.ok(!opxy.library.includes(id));
    await install(opxy, {storage});
    const now = opxy.library.filter(one => one !== 'opxy-121');
    assert.deepEqual([now, opxy.record(now[0]).name, opxy.startup], [[back[0]], back[1], back[0]], id);
  }
});

test('it is done once the OP–XY has stored what starts', async () => {
  const opxy = new Opxy(), storage = memory(), writes = ['saved', 'writing', 'writing', 'saved'];  // the first: before the change
  let pauses = 0;
  const client = {...Client, configGet: async () => ({base: opxy.startup, write: writes.shift()})}, connect = opxy.connect.bind(opxy);
  opxy.connect = () => Object.assign(connect(), {async pause() { pauses++; assert.ok(unfinished(storage, await readDevice(Client, opxy.connect()))); }});
  await install(opxy, {client, storage}); assert.deepEqual([pauses, unfinished(storage, await readDevice(Client, opxy.connect()))], [2, null]);
  client.configGet = async () => ({base: opxy.startup, write: 'failed'});
  await assert.rejects(install(opxy, {client, storage}), /didn’t save/); assert.ok(unfinished(storage, await readDevice(Client, opxy.connect())));
});

test('nothing is written without room or into a full library', async () => {
  const opxy = new Opxy(), storage = memory(); opxy.space = 10;
  await assert.rejects(install(opxy, {storage}), {state: 'space', detail: 'This needs 1 MB and your OP–XY has 0 MB free.'});
  assert.deepEqual([opxy.writes, unfinished(storage, await readDevice(Client, opxy.connect()))], [[], null]);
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
  const kept = storage.getItem('open-xy-unfinished-install'), now = Date.now(), device = await readDevice(Client, opxy.connect());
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
