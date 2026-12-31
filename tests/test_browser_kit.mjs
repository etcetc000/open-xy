import test from 'node:test';
import {createGraphicsConfiguration} from '../builder/graphics-configuration.mjs';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {machineEntries} from './catalog_entries.mjs';
import {allocatedOrRefused} from '../tools/browser_link_reference.mjs';
import {KIT_KEYS, kitChoices, kitGroup, kitHeader, kitKey, kitMix, kitModel, kitSelectedKey, kitWord} from '../builder/core.mjs';
import {l2Lookup, recoveryLooks, recoverySteps, RECOVERABLE_LOOK_OWNERS} from '../builder/core.mjs';
import {allMachines, loadableExtensions, partitionSelection, RECORD_TABLE_BYTES, RECORDS_OBJECT, recordOrder, recordsObject, MACHINE_KEYWORDS, keywordsByUse, browseMachines, machineNews, NEWS_LIMIT, machineAuthor, CPU_HIGH_PERCENT, cpuWorstCase, cpuHigh, PRESET_NAME_LIMIT, readPresets, savePreset, deletePreset, presetMatches, applyPreset, activeServices, assignNumbers, checkedSelections, chosenByDefault, claimLabel, extensionChoices, extensionSelection, sharedClaim, numberLayout, readLayout, readSelection, bundleSelection, reservationName, offeredMachines, readObject, linkKit, BOOT_IMAGE_LIMIT, bootImageBytes, moduleBytes, expandedProfile, memoryKit, LAYOUT_STEP, offersExpandedMemory, openKit, patchFirmware, presentSelections, readLdr, recoverFirmware, imageSettings, unitSettings, RECOVERABLE_ALTERNATIVES, sourceName, sourceUrl, validOrigin, validSource, zipFiles, sha256, hookSymbol, machineTitle, machineLabel, audioSections, graphicsKit} from '../builder/core.mjs';
import {LOADER_RECORDS_OBJECT, loaderRecordsObject, checkLoadableSelection, validateLoadableSelection, planLoadableBuild, buildAssets} from '../builder/core.mjs';
import {makeXymod} from './fixtures/xymod.mjs';

// Tiny authored ELF fixture, independent of firmware and toolchains: one global per name in
// `symbol` (a name or a list), all at the start of the same four code bytes, then one undefined
// global per name in `imports`.
function elf(symbol = 'entry', imports = []) {
  const defined = [symbol].flat().length, list = [...[symbol].flat(), ...imports];
  const symtab = 56, strtab = symtab + 16 * (list.length + 1);
  const strings = Buffer.from('\0' + list.join('\0') + '\0'), names = Buffer.from('\0.text\0.symtab\0.strtab\0.shstrtab\0');
  // The names' last byte may share the null section header's first, which is 0 too.
  const at = strtab + 1 + strings.length, table = Math.max(128, (at + names.length - 1 + 3) & ~3);
  const bytes = new Uint8Array(table + 5 * 40), d = new DataView(bytes.buffer);
  const w16 = (at, n) => d.setUint16(at, n, true), w32 = (at, n) => d.setUint32(at, n, true);
  bytes.set([127,69,76,70,1,1,1]); w16(16,1); w16(18,106); w32(20,1); w32(32,table);
  w16(40,52); w16(46,40); w16(48,5); w16(50,4);
  bytes.set([0,96,16,0],52); // R0=0; RTS.
  let name = 1;
  list.forEach((s, i) => {
    const entry = symtab + 16 * (i + 1);
    if (i < defined) { w32(entry, name); w32(entry + 8, 4); bytes[entry + 12] = 0x12; w16(entry + 14, 1); }
    else { w32(entry, name); bytes[entry + 12] = 0x10; }
    name += Buffer.byteLength(s) + 1;
  });
  bytes.set(strings,strtab); bytes.set(names,at);
  const section = (i, fields) => fields.forEach((v,j) => w32(table + i * 40 + j * 4,v));
  section(1,[1,1,6,0,52,4,0,0,4,0]);
  section(2,[7,2,0,0,symtab,16 * (list.length + 1),3,1,4,16]);
  section(3,[15,3,0,0,strtab,strings.length,0,0,1,0]);
  section(4,[23,3,0,0,at,names.length,0,0,1,0]);
  return bytes;
}
function machine(id, engine, page, origin='personal') { return {id, prefix:id, kind:'synth', identity:{engine,page}, origin}; }
// The experimental larger reservation: 3936 KiB, about 3.84 MiB (profile experimental_memory).
const EXPANDED_BYTES = 3936 * 1024, FOUR_MIB = 4 * 1024 ** 2;
const profileBytes = readFileSync(new URL('../profiles/opxy-1.2.1.json',import.meta.url));
function fixture() {
  const object = {...readObject(elf()), name:'a.o',owner:'a'};
  return {version:'0.0.2',profile:JSON.parse(profileBytes),definitions:{},fixed:{a:{engine:34,page:82}},machines:[machine('a',34,82)],objects:[object]};
}

test('the boot limit counts file bytes, including headers, independently of shared RAM', () => {
  const standard = fixture(), expanded = fixture(), full = fixture();
  expanded.profile = expandedProfile(expanded.profile);
  full.profile.full_memory = {ranges: [], table_end: full.profile.module_base + full.profile.reserved_bytes};
  for (const kit of [standard, expanded, full]) {
    const p = kit.profile;
    const linked = linkKit(kit, ['a']);
    assert.equal(BOOT_IMAGE_LIMIT, 8 * 1024 * 1024);
    p.stock_bytes = BOOT_IMAGE_LIMIT - linked.module.length - 16;
    assert.equal(bootImageBytes(p, linkKit(kit, ['a'])), BOOT_IMAGE_LIMIT);
    p.stock_bytes++;
    assert.throws(() => linkKit(kit, ['a']), /exceeds the 8 MiB boot limit.*8388609/);
    const withFill = {...p, data_moves: [{service: 'test', bytes: 42 * 1024 ** 2}]};
    assert.equal(bootImageBytes(withFill, {...linked, services: new Set(['test'])}), BOOT_IMAGE_LIMIT + 1 + 16);
  }
});

test('shared modules link once for any user and disappear with the last user', () => {
  const kit = fixture();
  kit.machines.push(machine('b',35,83), machine('c',36,84));
  kit.fixed.b = {engine:35,page:83};
  kit.fixed.c = {engine:36,page:84};
  kit.objects.push({...readObject(elf('other')), name:'c.o', owner:'c'});
  kit.objects.push({...readObject(elf('pulse')), name:'sdk/modules/pulse_12345678_0.o',
    owner:null, moduleUsers:['a','b']});
  for (const selected of [['a'], ['b'], ['a','b'], ['c']]) {
    const linked = linkKit(kit, selected);
    assert.equal(linked.globals.has('pulse'), !selected.includes('c'));
    const shared = linked.segments.filter(s => s.owner === null);
    assert.equal(shared.reduce((n,s) => n+s.size, 0), selected.includes('c') ? 0 : 4);
  }
});

async function capsuleOf(name, owner, symbol, imports = []) {
  const bytes = elf(symbol, imports);
  return {name, owner, bytes:Buffer.from(bytes).toString('base64'), sha256:await sha256(bytes)};
}
// A site kit as exported: its machine defines its record, as every machine's generated objects do
// (tooling/records.py).
async function siteFixture() {
  const k = fixture();
  Object.assign(k, {format:'opxy-browser-kit/1', profileSource:profileBytes.toString('base64'), notices:'SDK',
    stockCatalog:'', screenTemplate:readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg', import.meta.url), 'utf8')});
  k.objects = [await capsuleOf('a/voice.o', 'a', 'entry'), await capsuleOf('sdk/memory.o', null, 'share'),
    await capsuleOf('sdk/startup.o', null, 'start')];
  return k;
}

test('a machine title names it in the builder: searched and sorted by it', () => {
  const machines = [{id:'zed', name:'zed', kind:'player', description:'', title:'Alpha Player'},
    {id:'bee', name:'bee', kind:'player', description:''}];
  assert.deepEqual(browseMachines(machines, {query:'alpha player'}).map(({m}) => m.id), ['zed']);
  assert.deepEqual(browseMachines(machines, {query:'zed'}).map(({m}) => m.id), ['zed']);
  assert.deepEqual(browseMachines(machines, {sort:'name'}).map(({m}) => m.id), ['zed', 'bee']);
});

// An authored loader with two diagnostic hooks and one ordinary hook. No stock
// instructions or firmware bytes are needed to exercise full reconstruction.
// One 32-byte code section per object, its last word a return: distinct code for each seed.
function elfCode(symbol, code) {
  const n = code.length, symtab = 52 + n + ((4 - n % 4) % 4), strtab = symtab + 32;
  const strings = Buffer.from('\0' + symbol + '\0'), names = Buffer.from('\0.text\0.symtab\0.strtab\0.shstrtab\0');
  const at = strtab + strings.length, table = (at + names.length + 3) & ~3;
  const bytes = new Uint8Array(table + 5 * 40), d = new DataView(bytes.buffer);
  const w16 = (o, v) => d.setUint16(o, v, true), w32 = (o, v) => d.setUint32(o, v, true);
  bytes.set([127, 69, 76, 70, 1, 1, 1]); w16(16, 1); w16(18, 106); w32(20, 1); w32(32, table);
  w16(40, 52); w16(46, 40); w16(48, 5); w16(50, 4);
  bytes.set(code, 52);
  w32(symtab + 16, 1); w32(symtab + 24, n); bytes[symtab + 28] = 0x12; w16(symtab + 30, 1);
  bytes.set(strings, strtab); bytes.set(names, at);
  const section = (i, f) => f.forEach((v, j) => w32(table + i * 40 + j * 4, v));
  section(1, [1, 1, 6, 0, 52, n, 0, 0, 4, 0]); section(2, [7, 2, 0, 0, symtab, 32, 3, 1, 4, 16]);
  section(3, [15, 3, 0, 0, strtab, strings.length, 0, 0, 1, 0]); section(4, [23, 3, 0, 0, at, names.length, 0, 0, 1, 0]);
  return bytes;
}
const seededCode = seed => Array.from({length: 32}, (_, i) => i >= 30 ? [16, 0][i - 30] : (seed * 37 + i * 11 + 1) & 0xff);

async function profilingFixture(extra = 0) {
  const kit = fixture(), stock = new Uint8Array(96 + extra), d = new DataView(stock.buffer);
  const record = (at, flags, address, size, argument = 0) => {
    [0xad000000 | flags, address, size, argument].forEach((v, i) => d.setUint32(at + i * 4, v, true));
    stock[at + 2] = stock.subarray(at, at + 16).reduce((a, b) => a ^ b, 0);
  };
  record(0, 0x5004, 0x1000, 0, stock.length - 16);
  record(16, 4, 0x1000, 32 + extra);
  stock.set(Array.from({length:32 + extra}, (_, i) => i + 1), 32);
  record(64 + extra, 0x104, 0x2000, 256);
  record(80 + extra, 0x8004, 0, 0);
  Object.assign(kit.profile, {stock_bytes:stock.length, stock_sha256:await sha256(stock), stock_records:4,
    module_base:0x2000, reserved_bytes:256, table_bytes:0, heap_fill_base:0x2000, heap_fill_bytes:256,
    patches:[0, 8, 16].map((offset, i) => ({kind:'hook', call:true, symbol:'entry', length:8,
      address:0x1000 + offset, file_offset:32 + offset,
      before:Buffer.from(stock.subarray(32 + offset, 40 + offset)).toString('hex'),
      ...(i < 2 ? {profiling:false} : {})}))});
  return {kit, stock, linked:linkKit(kit, ['a'])};
}

test('profiling defaults on; disabling it changes only the reviewed diagnostic hooks', async () => {
  const {kit, linked, stock} = await profilingFixture(), original = stock.slice();
  const on = await patchFirmware(kit, linked, stock);
  assert.deepEqual(on, await patchFirmware(kit, linked, stock, {profiling:true}));
  const off = await patchFirmware(kit, linked, stock, {profiling:false});
  assert.deepEqual(stock, original);
  for (const edit of kit.profile.patches) {
    const at = edit.file_offset;
    if (edit.profiling === false) {
      assert.deepEqual(on.subarray(at, at + 8), stock.subarray(at, at + 8));
      assert.notDeepEqual(off.subarray(at, at + 8), on.subarray(at, at + 8));
    } else {
      assert.deepEqual(off.subarray(at, at + 8), on.subarray(at, at + 8));
      assert.notDeepEqual(on.subarray(at, at + 8), stock.subarray(at, at + 8));
    }
  }
  const restored = off.slice(); restored.set(on.subarray(32, 48), 32);
  assert.deepEqual(restored, on);
  for (const image of [on, off]) assert.deepEqual(await recoverFirmware(kit, image), {stock, selected:['a'], extensions:[], memory:'standard'});
});

test('a settings extension links no code, applies only its capability edits and is recovered from them', async () => {
  const {kit, stock} = await profilingFixture();
  const before = Buffer.from(stock.subarray(56, 64)).toString('hex');
  kit.profile.services = {...kit.profile.services, long_samples:['long_samples']};
  kit.profile.patches.push({kind:'limit', service:'long_samples', address:0x1018, file_offset:56, length:8,
    before, after:'01da0f00ffff0000'});
  kit.extensions = [{id:'longer', claims:[], actions:[], capabilities:['long_samples'], linked:false}];
  const on = linkKit(kit, ['a'], null, ['longer']), off = linkKit(kit, ['a'], null, []);
  assert.deepEqual([...on.services], ['long_samples']);  // no extension runtime
  assert.deepEqual(on.module, off.module);
  const longer = await patchFirmware(kit, on, stock), plain = await patchFirmware(kit, off, stock);
  assert.equal(Buffer.from(longer.subarray(56, 64)).toString('hex'), '01da0f00ffff0000');
  assert.equal(Buffer.from(plain.subarray(56, 64)).toString('hex'), before);
  longer.subarray(56, 64).forEach((v, i) => { if (v !== plain[56 + i]) plain[56 + i] = v; });
  assert.deepEqual(plain, longer);  // the capability's edit is the only difference
  assert.deepEqual(await recoverFirmware(kit, longer), {stock, selected:['a'], extensions:['longer'], memory:'standard'});
  assert.deepEqual(await recoverFirmware(kit, await patchFirmware(kit, off, stock)), {stock, selected:['a'], extensions:[], memory:'standard'});
});

test('a data-move capability places the data symbols, adds its fills and is recovered from them', async () => {
  // As fast_memory (tooling/data_moves.py): move edits at stock sites, a zero fill per block after the
  // module, and the data symbols at the moved place, all only with the capability's service.
  const {kit, stock} = await profilingFixture();
  const before = Buffer.from(stock.subarray(56, 64)).toString('hex');
  kit.profile.services = {...kit.profile.services, fast:['fast']};
  kit.profile.patches.push({kind:'move', service:'fast', move:'block', address:0x1018, file_offset:56, length:8,
    before, after:'09da004008300000'});
  kit.profile.data_moves = [{name:'block', address:'0x3000', to:'0x4000', bytes:16, service:'fast'}];
  kit.profile.data_symbols = {block_word:'0x3008', elsewhere:'0x5000'};
  kit.extensions = [{id:'faster', claims:[], actions:[], capabilities:['fast'], linked:false}];
  const on = linkKit(kit, ['a'], null, ['faster']), off = linkKit(kit, ['a'], null, []);
  assert.deepEqual([on.definitions.block_word, on.definitions.elsewhere], [0x4008, 0x5000]);
  assert.deepEqual([off.definitions.block_word, off.definitions.elsewhere], [0x3008, 0x5000]);
  const moved = await patchFirmware(kit, on, stock), plain = await patchFirmware(kit, off, stock);
  const records = readLdr(moved);
  assert.equal(records.length, readLdr(stock).length + 2);  // the module and one fill
  assert.deepEqual([records.at(-2).fill, records.at(-2).target, records.at(-2).count, records.at(-2).argument],
    [true, 0x4000, 16, 0]);
  assert.equal(readLdr(plain).length, readLdr(stock).length + 1);
  assert.equal(Buffer.from(moved.subarray(56, 64)).toString('hex'), '09da004008300000');
  assert.deepEqual(await recoverFirmware(kit, moved), {stock, selected:['a'], extensions:['faster'], memory:'standard'});
  assert.deepEqual(await recoverFirmware(kit, plain), {stock, selected:['a'], extensions:[], memory:'standard'});
  // Fills that are not this profile's are not an open-xy OS made from it.
  const altered = moved.slice(), at = records.at(-2).offset;
  new DataView(altered.buffer).setUint32(at + 4, 0x4010, true);
  altered[at + 2] = 0; altered[at + 2] = altered.subarray(at, at + 16).reduce((a, b) => a ^ b, 0);
  await assert.rejects(recoverFirmware(kit, altered), /Only OP–XY OS 1.2.1 is supported/);
});

// A helper object as a unit capability's sources make them (tooling.native UNIT_SOURCES): the fixture
// ELF defining `helpr` with its four code bytes.
function helper(code) { const bytes = elf(); bytes.set(Buffer.from('helpr'), 89); bytes.set(code, 52); return bytes; }
const capsule = (name, bytes, extra = {}) => ({name, owner:null, ...extra, bytes:Buffer.from(bytes).toString('base64')});

test('a kit carries a capability only with what the browser needs for it', async () => {
  const k = fixture();
  Object.assign(k, {format:'opxy-browser-kit/1', profileSource:profileBytes.toString('base64'), notices:'SDK',
    stockCatalog:'', screenTemplate:readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg', import.meta.url), 'utf8')});
  const objects = [capsule('a.o', elf(), {owner:'a'})];
  for (const o of objects) o.sha256 = await sha256(Buffer.from(o.bytes, 'base64'));
  k.objects = objects;
  const meta = {name:'Settings', description:'Turns on a capability.', origin:'official', claim_labels:{}, claims:[], actions:[], linked:false};
  const opens = async (capability, overrides = {}) => {
    Object.assign(k, {objects, unitSources:undefined}, overrides);
    k.extensions = [{...meta, id:'faster', capabilities:[capability]}];
    return openKit(k);
  };
  // Image edits: long_samples, and load_governor's and pitch_constants' fixed bytes,
  // which the profile marks as the build's: the browser writes them.
  for (const capability of ['long_samples', 'load_governor', 'pitch_constants']) await opens(capability);
  // Hooks into SDK code: only with that service's own objects in the kit, which the export compiles
  // (block_trims, output_slack). idle changes every machine's generated code, so a kit never holds
  // its objects (the export refuses it: tooling.browser_kit.refuse_adapter_capabilities);
  // master_filter is no registry capability, so no kit object implements it as one.
  for (const capability of ['block_trims', 'output_slack', 'idle', 'master_filter'])
    await assert.rejects(opens(capability), /Invalid extension capabilities/, capability);
  const hooks = capsule('sdk/track_hooks.o', helper([0, 96, 16, 0]), {service:'block_trims'});
  hooks.sha256 = await sha256(Buffer.from(hooks.bytes, 'base64'));
  await opens('block_trims', {objects:[...objects, hooks]});
  await assert.rejects(opens('output_slack', {objects:[...objects, hooks]}), /Invalid extension capabilities/);
  // fast_helpers has no edit: only with its units' objects for each value (kit.unitSources).
  await assert.rejects(opens('fast_helpers'), /Invalid extension capabilities/);
  const plain = capsule('sdk/divide.o', helper([0, 96, 16, 0])), fast = capsule('sdk/divide.o', helper([1, 96, 16, 0]));
  for (const o of [plain, fast]) o.sha256 = await sha256(Buffer.from(o.bytes, 'base64'));
  const withDivide = [...objects, plain];
  const units = {fast_helpers:{'0':[{name:plain.name, bytes:plain.bytes, sha256:plain.sha256}],
    '1':[{name:fast.name, bytes:fast.bytes, sha256:fast.sha256}]}};
  const opened = await opens('fast_helpers', {objects:withDivide, unitSources:units});
  assert.equal(opened.unitSources.fast_helpers['1'][0].path, 'unit-sources/fast_helpers/1/sdk/divide.o');
  // Its setting: each value of its range has the kit's objects.
  const setting = {label:'Fast helpers', unit:'0 off, 1 on', minimum:0, maximum:1, default:0, value:0};
  k.extensions = [{...meta, id:'faster', capabilities:['fast_helpers'], settings:{fast_helpers:setting}}];
  await openKit({...k, objects:withDivide, unitSources:units});
  await assert.rejects(openKit({...k, objects:withDivide, unitSources:units,
    extensions:[{...k.extensions[0], settings:{fast_helpers:{...setting, maximum:2}}}]}), /Invalid extension settings/);
  for (const [why, unitSources, kitObjects] of [
    ['a value missing', {fast_helpers:{'0':units.fast_helpers['0']}}, withDivide],
    ['an object the kit lacks', units, objects],
    ['a capability with edits', {...units, long_samples:units.fast_helpers}, withDivide],
    ['another digest', {fast_helpers:{...units.fast_helpers, '1':[{...units.fast_helpers['1'][0], sha256:plain.sha256}]}}, withDivide],
    ['values naming other objects', {fast_helpers:{...units.fast_helpers, '1':[{...units.fast_helpers['1'][0], name:'a.o'}]}}, withDivide]])
    await assert.rejects(opens('fast_helpers', {objects:kitObjects, unitSources}), /unit sources|hash mismatch/, why);
});

test('a unit capability links its chosen value\'s objects in place of the build\'s, and is recovered with it', async () => {
  const {kit, stock} = await profilingFixture();
  const plain = helper([0, 96, 16, 0]), fast = helper([1, 96, 16, 0]);
  kit.objects.push({...readObject(plain), name:'sdk/divide.o', owner:null});
  kit.profile.services = {...kit.profile.services, fast_helpers:['fast_helpers']};
  const variant = (value, bytes) => [{...readObject(bytes), name:'sdk/divide.o', owner:null, path:`unit-sources/fast_helpers/${value}/sdk/divide.o`}];
  kit.unitSources = {fast_helpers:{'0':variant(0, plain), '1':variant(1, fast)}};
  // No setting: the extension that declares it turns it on (core.mjs chosenSettings), as the cpu extension does.
  kit.extensions = [{id:'faster', claims:[], actions:[], capabilities:['fast_helpers'], linked:false}];
  const without = linkKit(kit, ['a']), on = linkKit(kit, ['a'], null, ['faster']);
  // Only recovery of an OS made when it had a setting links it off beside the extension.
  const off = linkKit(kit, ['a'], null, ['faster'], {fast_helpers:0});
  // Without the extension a chosen value is ignored: every build without it links the plain sources.
  assert.deepEqual(linkKit(kit, ['a'], null, [], {fast_helpers:1}).module, without.module);
  assert.deepEqual(off.module, without.module);
  assert.deepEqual([without.units, on.units, off.units], [{fast_helpers:0}, {fast_helpers:1}, {fast_helpers:0}]);
  assert.deepEqual(unitSettings(kit, ['faster']), {fast_helpers:1});
  assert.deepEqual(unitSettings(kit, []), {fast_helpers:0});
  // The same names in the same place: only the helper's bytes differ.
  assert.deepEqual(on.objects.map(o => o.name), without.objects.map(o => o.name));
  assert.equal(on.objects[1].path, 'unit-sources/fast_helpers/1/sdk/divide.o');
  assert.deepEqual([...on.module].map((b, i) => b === without.module[i] ? 0 : i).filter(Boolean), [4]);
  assert.deepEqual(on.globals, without.globals);
  // An old kit's row with a setting at 0 (an earlier cpu extension) is on too: the setting is not read.
  const setting = {label:'Fast helpers', unit:'0 off, 1 on', minimum:0, maximum:1, default:0, value:0};
  assert.deepEqual(linkKit({...kit, extensions:[{...kit.extensions[0], settings:{fast_helpers:setting}}]}, ['a'], null,
    ['faster']).module, on.module);
  assert.throws(() => linkKit(kit, ['a'], null, ['faster'], {fast_helpers:2}), /outside its range/);
  // The OS is patched for the values the module was linked with.
  await assert.rejects(patchFirmware(kit, off, stock), /linked for other capability settings/);
  const image = await patchFirmware(kit, on, stock);
  // No image site shows the value: recovery tries each and reports the one that rebuilds it.
  assert.deepEqual(imageSettings(kit, image), {});
  assert.deepEqual(await recoverFirmware(kit, image), {stock, selected:['a'], extensions:['faster'], memory:'standard', settings:{fast_helpers:1}});
  // Off, the image is the one without the extension, which recovery tries first.
  assert.deepEqual(await recoverFirmware(kit, await patchFirmware(kit, off, stock, {settings:{fast_helpers:0}})),
    {stock, selected:['a'], extensions:[], memory:'standard'});
});

test('a capability setting writes the reviewed bytes of its value and is recovered with it', async () => {
  // As release_floor: a setting edit whose minimum is stock's bytes, and a fixed edit
  // (stage 0 -> 5) that marks the capability on.
  const {kit, stock} = await profilingFixture(8);
  const before = Buffer.from(stock.subarray(56, 64)).toString('hex'), stage = Buffer.from(stock.subarray(64, 66)).toString('hex');
  const choices = {'-40':'01da470114ae0000', '-48':'01da8200a6730000', '-66':before};
  kit.profile.services = {...kit.profile.services, release_floor:['release_floor']};
  kit.profile.patches.push({kind:'limit', service:'release_floor', setting:'release_floor', address:0x1018, file_offset:56,
    length:8, before, after:choices['-48'], choices},
  {kind:'limit', service:'release_floor', address:0x1020, file_offset:64, length:2, before:stage, after:'2860'});
  const setting = {label:'Idle threshold', unit:'dB', minimum:-66, maximum:-20, default:-48};
  kit.extensions = [{id:'idle', claims:[], actions:[], capabilities:['release_floor'], linked:false,
    settings:{release_floor:{...setting, value:-40}}}];
  const on = linkKit(kit, ['a'], null, ['idle']), off = linkKit(kit, ['a'], null, []);
  const site = image => Buffer.from(image.subarray(56, 64)).toString('hex');
  // The extension's own value, then a chosen one; without the extension, stock.
  assert.equal(site(await patchFirmware(kit, on, stock)), choices['-40']);
  const chosen = await patchFirmware(kit, on, stock, {settings:{release_floor:-66}});
  assert.equal(site(chosen), before);
  assert.equal(site(await patchFirmware(kit, off, stock)), before);
  await assert.rejects(patchFirmware(kit, on, stock, {settings:{release_floor:-30}}), /outside its range/);
  const built = await patchFirmware(kit, on, stock);
  assert.deepEqual(imageSettings(kit, built), {release_floor:-40});
  assert.deepEqual(await recoverFirmware(kit, built),
    {stock, selected:['a'], extensions:['idle'], memory:'standard', settings:{release_floor:-40}});
  // The minimum's bytes equal stock's, but the fixed edit says the capability is on.
  assert.deepEqual(imageSettings(kit, chosen), {release_floor:-66});
  assert.deepEqual(await recoverFirmware(kit, chosen),
    {stock, selected:['a'], extensions:['idle'], memory:'standard', settings:{release_floor:-66}});
  const plain = await patchFirmware(kit, off, stock);
  assert.deepEqual(imageSettings(kit, plain), {});
  assert.deepEqual(await recoverFirmware(kit, plain), {stock, selected:['a'], extensions:[], memory:'standard'});
});

test('two extensions may not choose the same capability setting', () => {
  const setting = {label:'Idle threshold', unit:'dB', minimum:-66, maximum:-20, default:-48};
  const idle = id => ({id, claims:[], actions:[], capabilities:['release_floor'], linked:false,
    settings:{release_floor:{...setting, value:-40}}});
  const kit = {extensions:[idle('quiet'), idle('quieter'), {id:'longer', claims:[], actions:[], capabilities:['long_samples'], linked:false}]};
  assert.equal(sharedClaim(kit.extensions), 'setting:release_floor');
  assert.throws(() => extensionSelection(kit, ['quiet', 'quieter']), /both use Idle threshold/);
  assert.deepEqual(extensionSelection(kit, ['quiet', 'longer']), ['quiet', 'longer']);
  // An extension that declares the capability without a value carries the default in its
  // metadata (tooling.extensions.metadata) and counts too, as check_collection has it.
  const plain = {id:'plainfloor', claims:[], actions:[], capabilities:['release_floor'], linked:false,
    settings:{release_floor:{...setting, value:setting.default}}};
  const mixed = {extensions:[idle('quiet'), plain]};
  assert.equal(sharedClaim(mixed.extensions), 'setting:release_floor');
  assert.throws(() => extensionSelection(mixed, ['quiet', 'plainfloor']), /both use Idle threshold/);
});

test('only an exact build restores its selection; others recover verified stock or are rejected', async () => {
  const {kit, linked, stock} = await profilingFixture();
  const on = await patchFirmware(kit, linked, stock), off = await patchFirmware(kit, linked, stock, {profiling:false});
  const earlier = {stock, selected:null, earlier:true, memory:'standard'};
  // Mixed modes, altered edits or altered linked code: stock is rebuilt from the
  // reviewed edits and verified by hash; the uploaded module is never used.
  const mixed = off.slice(); mixed.set(on.subarray(32, 40), 32);
  assert.deepEqual(await recoverFirmware(kit, mixed), earlier);
  for (const image of [on, off]) {
    for (const at of [32, 48, readLdr(image).at(-2).offset + 16]) {
      const damaged = image.slice(); damaged[at] ^= 1;
      assert.deepEqual(await recoverFirmware(kit, damaged), earlier);
    }
    // A change outside every reviewed edit is not OS 1.2.1.
    const foreign = image.slice(); foreign[60] ^= 1;
    await assert.rejects(recoverFirmware(kit, foreign), /not made from OS 1\.2\.1/);
  }
});

test('machines whose code lies within another present machine are tried without', () => {
  const text = (owner, bytes) => ({owner, relocations:[], sections:[{group:'text', index:1, size:bytes.length, data:Uint8Array.from(bytes)}]});
  const shared = Array.from({length:32}, (_, i) => i * 7 + 1);
  const kit = {objects:[text('big', shared), text('inside', shared.slice(8, 24)), text('other', shared.map(b => b ^ 0x55))]};
  // Only the machine whose largest code lies within another's is a lookalike.
  assert.deepEqual(presentSelections(kit, ['big', 'inside', 'other']), [['big', 'inside', 'other'], ['big', 'other']]);
  assert.deepEqual(presentSelections(kit, ['big', 'other']), [['big', 'other']]);
  // Identical code: each could be the one built, or both; the selection never empties.
  const twins = {objects:[text('a', shared), text('b', shared)]};
  assert.deepEqual(presentSelections(twins, ['a', 'b']), [['a', 'b'], ['b'], ['a']]);
  // Many lookalikes: fewest dropped first, up to the limit.
  const many = Array.from({length:9}, (_, i) => 'm' + i), tried = presentSelections({objects:many.map(id => text(id, shared))}, many);
  assert.equal(tried.length, RECOVERABLE_ALTERNATIVES);
  assert.deepEqual(tried.slice(0, 3), [many, many.slice(1), [many[0], ...many.slice(2)]]);
  assert.ok(tried.every((selection, i) => i === 0 || selection.length <= tried[i - 1].length));
});

test('an earlier release whose module loads elsewhere recovers stock OS 1.2.1', async () => {
  const {kit, linked, stock} = await profilingFixture();
  const image = await patchFirmware(kit, linked, stock, {profiling:false});
  // Move the module record's load address, as a release with smaller tables did.
  const at = readLdr(image).at(-2).offset, d = new DataView(image.buffer, image.byteOffset);
  d.setUint32(at + 4, kit.profile.module_base + 0x180000, true);
  image[at + 2] = 0; image[at + 2] = image.subarray(at, at + 16).reduce((a, b) => a ^ b, 0);
  assert.deepEqual(await recoverFirmware(kit, image), {stock, selected:null, earlier:true});
  // A kit too large to search every selection still recovers stock.
  kit.machines = [...kit.machines, ...Array.from({length:10}, (_, i) => machine('m' + i, 35 + i, 83 + i))];
  const exact = await patchFirmware(kit, linked, stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(kit, exact), {stock, selected:null, earlier:true, memory:'standard'});
});

test('the experimental 3.84 MiB layout moves only the module base and the heap immediates', () => {
  const profile = JSON.parse(profileBytes), expanded = expandedProfile(profile);
  assert.equal(offersExpandedMemory(profile), true);
  assert.equal(expanded.reserved_bytes, EXPANDED_BYTES);
  assert.equal(expanded.module_base, 0x8d0f8380);  // the same end as the reviewed reservation
  assert.equal(expanded.module_base + expanded.reserved_bytes, profile.module_base + profile.reserved_bytes);
  // The same offset within 16 KiB as the standard base (LAYOUT_STEP).
  assert.equal(expanded.module_base % LAYOUT_STEP, profile.module_base % LAYOUT_STEP);
  assert.equal(moduleBytes(expanded), 3920 * 1024);
  for (const [i, edit] of expanded.patches.entries()) {
    const reviewed = profile.patches[i];
    if (edit.kind !== 'heap') { assert.equal(edit, reviewed); continue; }
    // 20 MiB -> 16544 KiB: the heap ends where the larger module begins.
    assert.deepEqual({...edit, name:undefined, after:undefined}, {...reviewed, name:undefined, after:undefined});
    assert.equal(edit.after, '01da020100800000');
    assert.equal(edit.name, 'IN-MEMORY application heap 0x1400000 -> 0x1028000 (3936 KiB module reservation, experimental)');
    assert.equal(profile.heap_fill_base + 16544 * 1024, expanded.module_base);
  }
  assert.deepEqual(profile, JSON.parse(profileBytes));  // the reviewed profile is untouched
  assert.equal(Object.hasOwn(expanded, 'experimental_memory'), false);  // the layout offers no further one
  assert.equal(offersExpandedMemory(expanded), false);
  const kit = fixture();
  assert.equal(memoryKit(kit, false), kit);
  assert.equal(memoryKit(kit, true).profile.module_base, expanded.module_base);
  for (const value of [1, 'true', null, undefined]) assert.throws(() => memoryKit(kit, value), /must be a boolean/);
  // Edits that do not describe the reviewed heap cannot be widened.
  for (const change of [p => { p.patches = p.patches.filter(e => e.kind !== 'heap'); },
    p => { p.patches.find(e => e.kind === 'heap').after = '01da300100000000'; },
    p => { p.patches.find(e => e.kind === 'heap').before = 'e1a0400100000000'; },
    p => { p.heap_fill_bytes += 4; }, p => { p.reserved_bytes = FOUR_MIB; },
    p => { p.experimental_memory.module_base += 2; }, p => { p.experimental_memory.heap_after = '01dae00100000000'; },
    p => { p.experimental_memory.extra = 1; }, p => { delete p.experimental_memory; },
    // The larger heap must be loaded into the same register as the stock edit.
    p => { p.experimental_memory.heap_after = '02da000100000000'; },
    // A relative hook that cannot reach the lower module base.
    p => { p.experimental_memory.module_base -= 0x1000000; p.experimental_memory.reserved_bytes += 0x1000000;
      p.heap_fill_base -= 0x1000000; p.heap_fill_bytes += 0x1000000;
      p.patches.filter(e => e.kind === 'heap').forEach(e => Object.assign(e, {before:'01da400200000000', after:'01da200200000000'})); },
    // Lowercase hex only, as patching decodes it.
    p => { p.experimental_memory.heap_after = '01DA000100000000'; },
    // Sizes are whole 16 KiB steps (LAYOUT_STEP).
    p => { p.experimental_memory.module_base += 0x2000; p.experimental_memory.reserved_bytes -= 0x2000;
      p.experimental_memory.heap_after = '01da020100a00000'; },  // 16544 KiB + 8 KiB, consistent otherwise
    // A reservation larger than the heap fill would leave no heap at all.
    p => Object.assign(p.experimental_memory, {module_base:p.heap_fill_base - 0x10000,
      reserved_bytes:p.module_base + p.reserved_bytes - p.heap_fill_base + 0x10000})]) {
    const altered = JSON.parse(profileBytes); change(altered);
    assert.throws(() => expandedProfile(altered), /cannot offer more memory|Unexpected heap edit/);
  }
});

// An authored loader whose heap fill holds the reservation, with the two heap
// edits and one hook, so a larger-memory build is patched and recovered end to end.
async function heapFixture() {
  const kit = fixture(), stock = new Uint8Array(112), d = new DataView(stock.buffer);
  const record = (at, flags, address, size, argument = 0) => {
    [0xad000000 | flags, address, size, argument].forEach((v, i) => d.setUint32(at + i * 4, v, true));
    stock[at + 2] = stock.subarray(at, at + 16).reduce((a, b) => a ^ b, 0);
  };
  const heap = 0x800000, base = 0x100000, reserved = 2 * 1024 ** 2;
  record(0, 0x5004, 0x1000, 0, stock.length - 16);
  record(16, 4, 0x1000, 48);
  stock.set(Array.from({length:8}, (_, i) => i + 1), 32);
  const load = value => Buffer.from('01da' + Buffer.from(Uint16Array.of(value >>> 16, value & 0xffff).buffer).toString('hex') + '0000', 'hex');
  stock.set(load(heap), 48); stock.set(load(heap), 64);
  record(80, 0x104, base, heap);
  record(96, 0x8004, 0, 0);
  Object.assign(kit.profile, {stock_bytes:stock.length, stock_sha256:await sha256(stock), stock_records:4,
    module_base:base + heap - reserved, reserved_bytes:reserved, table_bytes:0, heap_fill_base:base, heap_fill_bytes:heap,
    experimental_memory:{module_base:base + heap - EXPANDED_BYTES, reserved_bytes:EXPANDED_BYTES, heap_after:load(heap - EXPANDED_BYTES).toString('hex')},
    patches:[{kind:'hook', call:true, symbol:'entry', length:8, address:0x1000, file_offset:32,
      before:Buffer.from(stock.subarray(32, 40)).toString('hex')},
      ...[16, 32].map(offset => ({kind:'heap', name:'heap', length:8, address:0x1000 + offset, file_offset:32 + offset,
        before:load(heap).toString('hex'), after:load(heap - reserved).toString('hex')}))]});
  return {kit, stock, load};
}

test('a larger-memory build loads its module lower, shrinks the heap and restores its selection', async () => {
  const {kit, stock, load} = await heapFixture();
  const standard = await patchFirmware(kit, linkKit(kit, ['a']), stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(kit, standard), {stock, selected:['a'], extensions:[], memory:'standard'});
  const expanded = memoryKit(kit, true), linked = linkKit(expanded, ['a']);
  assert.equal(linked.sizes.available, EXPANDED_BYTES - linked.sizes.allocated);
  const image = await patchFirmware(expanded, linked, stock, {profiling:false});
  const module = readLdr(image).at(-2);
  assert.equal(module.target, kit.profile.module_base + kit.profile.reserved_bytes - EXPANDED_BYTES);
  const heap = module.target - kit.profile.heap_fill_base;
  for (const at of [48, 64]) assert.deepEqual(Buffer.from(image.subarray(at, at + 8)), load(heap));
  assert.notDeepEqual(image, standard);
  assert.deepEqual(await recoverFirmware(kit, image), {stock, selected:['a'], extensions:[], memory:'expanded'});
  // A module linked for one layout never passes as the other.
  const moved = image.slice(), at = module.offset, view = new DataView(moved.buffer);
  view.setUint32(at + 4, kit.profile.module_base, true);
  moved[at + 2] = 0; moved[at + 2] = moved.subarray(at, at + 16).reduce((a, b) => a ^ b, 0);
  assert.deepEqual(await recoverFirmware(kit, moved), {stock, selected:null, earlier:true});
  // A larger-memory build this kit cannot rebuild still reports its memory choice.
  const other = image.slice(); other[module.offset + 16] ^= 1;
  assert.deepEqual(await recoverFirmware(kit, other), {stock, selected:null, earlier:true, memory:'expanded'});
  // A module at the larger base whose heap edits still write the standard size is no larger-memory build.
  const standardHeap = other.slice();
  for (const at of [48, 64]) standardHeap.set(load(kit.profile.module_base - kit.profile.heap_fill_base), at);
  assert.deepEqual(await recoverFirmware(kit, standardHeap), {stock, selected:null, earlier:true});
  // An image from an earlier experimental size, the first one's 4 MiB or the 3888 KiB (3.8 MiB) after it, recovers
  // stock OS 1.2.1 only: neither its module base nor its heap edits match a layout this kit offers, so its machines are
  // chosen again and the memory choice is left alone.
  for (const size of [FOUR_MIB, 3888 * 1024]) {
    const first = structuredClone(kit.profile), firstHeap = first.heap_fill_bytes - size;
    first.experimental_memory = {module_base:first.heap_fill_base + firstHeap, reserved_bytes:size, heap_after:load(firstHeap).toString('hex')};
    const firstKit = memoryKit({...kit, profile:first}, true);
    const old = await patchFirmware(firstKit, linkKit(firstKit, ['a']), stock, {profiling:false});
    assert.equal(readLdr(old).at(-2).target, first.heap_fill_base + firstHeap);
    assert.deepEqual(await recoverFirmware(kit, old), {stock, selected:null, earlier:true});
  }
  // A module linked for the larger layout never patches into the standard layout.
  await assert.rejects(patchFirmware(kit, linked, stock), /Hook destination outside module/);
  // State that fits only the larger layout is refused by the standard one.
  const large = {...kit, objects:[...kit.objects, {...readObject(elf()), name:'b.o', owner:'a', symbols:[],
    relocations:[], sections:[{index:1, name:'.bss', group:'bss', type:8, alignment:4, size:3 * 1024 ** 2, data:new Uint8Array()}]}]};
  assert.throws(() => linkKit(large, ['a']), e => e.capacity === true && /need more than the 2048 KiB available/.test(e.message));
  const big = linkKit(memoryKit(large, true), ['a']);
  assert.ok(big.sizes.allocated > kit.profile.reserved_bytes);
  // The refusal carries the whole selection's sizes, placed past the limit as the larger layout places them: what it
  // needs, the limit and how far over.
  const refused = (() => { try { linkKit(large, ['a']); } catch (error) { return error; } })();
  assert.deepEqual(refused.sizes, {allocated:big.sizes.allocated, limit:moduleBytes(kit.profile),
    over:big.sizes.allocated - moduleBytes(kit.profile)});
  await assert.rejects(patchFirmware(kit, big, stock), /Module exceeds its profile/);
  assert.equal(readLdr(await patchFirmware(memoryKit(large, true), big, stock)).at(-2).target, module.target);
  // Recovery's search skips selections that cannot fit, here 'b' tried before 'a'.
  const order = {...large, machines:[machine('b', 35, 83), ...kit.machines],
    objects:large.objects.map(o => o.name === 'b.o' ? {...o, owner:'b'} : o)};
  const small = await patchFirmware(order, linkKit(order, ['a']), stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(order, small), {stock, selected:['a'], extensions:[], memory:'standard'});
  // Layouts record the choice; readLayout reports whether this site offers it.
  const size = EXPANDED_BYTES, layoutOf = extra => ({format:'opxy-layout/1', profile:kit.profile.id, machines:{}, ...extra});
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:size})), {machines:{}, selected:null, expanded:true});
  // A layout from another experimental size is not taken for this one.
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:2 * 1024 ** 2})), {machines:{}, selected:null, memoryUnavailable:2 * 1024 ** 2});
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:6 * 1024 ** 2})), {machines:{}, selected:null, memoryUnavailable:6 * 1024 ** 2});
  // One from the first experimental size, 4 MiB, is reported as unavailable too.
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:FOUR_MIB})), {machines:{}, selected:null, memoryUnavailable:FOUR_MIB});
  // And one from the 3888 KiB (3.8 MiB) size that followed it.
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:3888 * 1024})), {machines:{}, selected:null, memoryUnavailable:3888 * 1024});
  for (const bad of [{memory:'expanded'}, {reserved_bytes:size}, {memory:'expanded', reserved_bytes:'4'},
    {memory:'expanded', reserved_bytes:5}, {memory:'expanded', reserved_bytes:0}, {memory:'expanded', reserved_bytes:size + 4},
    {memory:'expanded', reserved_bytes:size + 0x2000}])
    assert.throws(() => readLayout(kit, layoutOf(bad)), /Invalid memory/);
  assert.deepEqual(readLayout(kit, {format:'opxy-layout/1', profile:kit.profile.id, machines:{}}), {machines:{}, selected:null});
  assert.throws(() => readLayout(kit, {format:'opxy-layout/1', profile:kit.profile.id, machines:{}, memory:'large'}), /Invalid memory/);
  // A site without the option keeps the layout's numbers and reports the choice it left out.
  const plain = fixture(); delete plain.profile.experimental_memory;
  assert.deepEqual(readLayout(plain, {format:'opxy-layout/1', profile:plain.profile.id, machines:{a:{engine:34,page:82}}, memory:'expanded', reserved_bytes:FOUR_MIB}),
    {machines:{a:{engine:34,page:82}}, selected:null, memoryUnavailable:FOUR_MIB});
  assert.throws(() => memoryKit(plain, true), /cannot offer more memory/);
  // Full-memory layouts are dynamic (no fixed reserved_bytes): matched when offered, unavailable otherwise.
  const fullKitStub = {...kit, fullMemory:{stock_sha256:kit.profile.stock_sha256}};
  assert.deepEqual(readLayout(fullKitStub, layoutOf({memory:'full'})),
    {machines:{}, selected:null, full:true});
  assert.deepEqual(readLayout(kit, layoutOf({memory:'full'})),
    {machines:{}, selected:null, memoryUnavailable:'full'});
  assert.throws(() => readLayout(fullKitStub, layoutOf({memory:'full', reserved_bytes:FOUR_MIB})), /Invalid memory/);
});

test('heap voices without units built for the larger layout link with standard memory only', async () => {
  const {kit} = await heapFixture();
  const heavy = {...kit, machines:kit.machines.map(m => m.id === 'a' ? {...m, heapVoices:147567} : m)};
  assert.ok(linkKit(heavy, ['a']).sizes.allocated > 0);
  assert.throws(() => linkKit(memoryKit(heavy, true), ['a']),
    e => e.heapVoices === true && e.capacity === undefined && /stock heap.*standard memory/.test(e.message));
  // Without heap voices the experimental memory links as before.
  assert.ok(linkKit(memoryKit(kit, true), ['a']).sizes.allocated > 0);
  assert.equal(memoryKit(kit, true).experimental, true);
  assert.equal(kit.experimental, undefined);
});

// A heap synth's unit as the larger layout builds it (tooling.native.layout_objects): its voices are
// module state, here `pool` bytes of BSS beside the fixture's code.
function moduleVoices(pool) {
  const own = readObject(elf());
  return {...own, name:'a.o', owner:'a', path:'layouts/expanded/a.o', sections:[...own.sections,
    {index:own.sections.length, name:'.bss', group:'bss', type:8, alignment:4, size:pool, data:new Uint8Array()}]};
}

test('the larger layout keeps heap voices in module memory, counted there', async () => {
  const {kit, stock} = await heapFixture();
  const pool = 147564, heavy = {...kit, machines:kit.machines.map(m => ({...m, name:'Heavy', title:'Heavy Pad', heapVoices:pool + 3})),
    layoutObjects:{expanded:[moduleVoices(pool)]}};
  // Standard memory links the kit's own units, as a kit without the layout's would.
  const {layoutObjects: _, ...without} = heavy;
  const standard = linkKit(heavy, ['a']);
  assert.deepEqual(standard.module, linkKit(without, ['a']).module);
  assert.deepEqual(standard.sizes, linkKit(without, ['a']).sizes);
  assert.deepEqual(await patchFirmware(heavy, standard, stock, {profiling:false}), await patchFirmware(without, linkKit(without, ['a']), stock, {profiling:false}));
  assert.equal(standard.objects[0].path, undefined);
  // The larger layout links the module-memory units in their place, and counts the voices.
  const expanded = memoryKit(heavy, true), linked = linkKit(expanded, ['a']);
  assert.deepEqual(linked.objects.map(o => o.name), standard.objects.map(o => o.name));
  assert.equal(linked.objects[0].path, 'layouts/expanded/a.o');
  assert.equal(linked.sizes.bss, pool);
  assert.equal(linked.sizes.allocated, standard.sizes.allocated + pool);
  assert.equal(linked.sizes.available, EXPANDED_BYTES - standard.sizes.allocated - pool);
  // The reviewed kit is unchanged, and the image is recovered with its memory.
  assert.equal(heavy.objects[0].path, undefined);
  const image = await patchFirmware(expanded, linked, stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(heavy, image), {stock, selected:['a'], extensions:[], memory:'expanded'});
  // Voices that do not fit the larger module memory either are refused, and the message says why, naming the machine
  // by its title.
  const huge = {...heavy, layoutObjects:{expanded:[moduleVoices(EXPANDED_BYTES)]}};
  assert.throws(() => linkKit(memoryKit(huge, true), ['a']), e => e.capacity === true && e.heapVoices === undefined &&
    /need more than the 3936 KiB available: Heavy Pad 3936\.0 KiB, voices included: with the experimental memory, Heavy Pad keeps its voices here rather than in the stock heap$/.test(e.message));
  // A synth with heap voices and no units built for the layout is still refused.
  assert.throws(() => linkKit(memoryKit(without, true), ['a']), e => e.heapVoices === true);
});

test('a larger-memory image of a kit too large to search is recovered from its heap synth\'s module-memory code', async () => {
  // More machines than recovery searches exhaustively: the selection is guessed from the code the
  // module holds, which for the heap synth is its larger-layout units' code, not the standard units'.
  const {kit, stock} = await heapFixture();
  const code = (seed, extra = []) => ({name:'a/voice.o', owner:'a', symbols:[], relocations:[], sections:[
    {index:1, name:'.text', group:'text', type:1, alignment:4, size:32, data:Uint8Array.from({length:32}, (_, i) => i * 7 + seed)}, ...extra]});
  const moved = {...code(3, [{index:2, name:'.bss', group:'bss', type:8, alignment:4, size:4096, data:new Uint8Array()}]),
    path:'layouts/expanded/a/voice.o'};
  const large = {...kit, objects:[...kit.objects, code(1)], layoutObjects:{expanded:[moved]},
    machines:[...kit.machines.map(m => ({...m, name:'Heavy', heapVoices:4099})),
      ...Array.from({length:10}, (_, i) => machine('m' + i, 35 + i, 83 + i))]};
  const expanded = memoryKit(large, true), linked = linkKit(expanded, ['a']);
  const image = await patchFirmware(expanded, linked, stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(large, image), {stock, selected:['a'], extensions:[], memory:'expanded'});
  const standard = await patchFirmware(large, linkKit(large, ['a']), stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(large, standard), {stock, selected:['a'], extensions:[], memory:'standard'});
});

test('a kit\'s layout objects replace a heap synth\'s own units, by name', async () => {
  const base = await siteFixture();
  base.machines[0].heapVoices = 147567;
  base.objects.splice(1, 0, await capsuleOf('a/registration.o', 'a', 'a_registered'));
  const own = await capsuleOf('a/voice.o', 'a', 'entry'), registration = await capsuleOf('a/registration.o', 'a', 'a_registered');
  const opened = await openKit({...base, layoutObjects:{expanded:[own, registration]}});
  assert.deepEqual(opened.layoutObjects.expanded.map(o => [o.name, o.owner, o.path]), [['a/voice.o', 'a', 'layouts/expanded/a/voice.o'],
    ['a/registration.o', 'a', 'layouts/expanded/a/registration.o']]);
  assert.equal((await openKit(base)).layoutObjects, undefined);
  for (const [why, layoutObjects, machines] of [
    ['no objects', {expanded:[]}], ['another layout', {standard:[own, registration]}],
    ['another key', {expanded:[{...own, service:'x'}, registration]}],
    ['an object the kit lacks', {expanded:[{...own, name:'a/other.o'}, registration]}],
    ['another owner', {expanded:[{...own, owner:null}, registration]}], ['twice', {expanded:[own, own, registration]}],
    ['the voice unit alone', {expanded:[own]}], ['the registration unit alone', {expanded:[registration]}],
    ['a synth without heap voices', {expanded:[own, registration]}, base.machines.map(m => ({...m, heapVoices:undefined}))],
    ['another digest', {expanded:[{...own, sha256:'0'.repeat(64)}, registration]}]])
    await assert.rejects(openKit({...base, layoutObjects, ...(machines ? {machines} : {})}), /Invalid layout objects|hash mismatch/, why);
});

test('profiling option and profile hook condition must be exact booleans', async () => {
  const {kit, linked, stock} = await profilingFixture();
  for (const profiling of [0, 1, 'false', 'true', null, [], {}])
    await assert.rejects(patchFirmware(kit, linked, stock, {profiling}), /Profiling must be a boolean/);
  for (const profiling of [true, 0, 'false', null]) {
    kit.profile.patches[0].profiling = profiling;
    await assert.rejects(patchFirmware(kit, linked, stock), /Invalid profiling hook/);
  }
  kit.profile.patches[0].profiling = false;
  kit.profile.patches[0].kind = 'table';
  await assert.rejects(patchFirmware(kit, linked, stock), /Invalid profiling hook/);
});

test('inactive profiling hooks retain stock mapping and overlap guards', async () => {
  const {kit, linked, stock} = await profilingFixture();
  kit.profile.patches[0].file_offset++;
  await assert.rejects(patchFirmware(kit, linked, stock), /Patch preimage\/mapping mismatch/);
  kit.profile.patches[0].file_offset--;
  kit.profile.patches.push({...kit.profile.patches[0]});
  await assert.rejects(patchFirmware(kit, linked, stock), /Overlapping patch intervals/);
});
test('ELF parsing reads symbols and little-endian instructions', () => {
  const o = readObject(elf()); assert.equal(o.symbols[1].name,'entry'); assert.equal(o.symbols[1].size,4);
  assert.deepEqual([...o.sections[1].data],[0,96,16,0]);
});
test('runtime objects enter only selections that import their arithmetic helpers', () => {
  const kit = fixture(), baseline = linkKit(kit, ['a']);
  kit.machines.push(machine('b', 35, 85));
  const consumer = {...readObject(elf()), name:'b.o', owner:'b'};
  consumer.symbols[1].name = 'b_entry';
  consumer.symbols.push({name:'___muldi3', binding:1, section:0, type:2, value:0, size:0});
  const helper = {...readObject(elf()), name:'sdk/runtime/_muldi3.o', owner:null, runtime:true};
  helper.symbols[1].name = '___muldi3';
  kit.objects.push(consumer, helper);
  const integers = linkKit(kit, ['a']), arithmetic = linkKit(kit, ['b']);
  assert.deepEqual(integers.module, baseline.module);
  assert.deepEqual(integers.objects.map(o => o.name), ['a.o']);
  assert.deepEqual(arithmetic.objects.map(o => o.name), ['b.o', 'sdk/runtime/_muldi3.o']);
  assert(arithmetic.globals.has('___muldi3'));
});
test('truncated sections, wrong architectures, merge flags, constructors and COMMON fail closed', () => {
  assert.throws(()=>readObject(elf().slice(0,200)),/section table/);
  for (const [offset, type, value] of [[18,16,3],[128+40+8,32,0x36],[128+40+16,32,9999],[86,16,0xfff2]]) {
    const b=elf(), d=new DataView(b.buffer); d[type===16?'setUint16':'setUint32'](offset,value,true);
    assert.throws(()=>readObject(b));
  }
  const b=elf(); b.set(Buffer.from('.ctor'),97); assert.throws(()=>readObject(b),/Unsupported allocated section/);
});
test('exact deterministic section placement and immutable input capsules', () => {
  const k=fixture(), linked=linkKit(k,['a']);
  assert.equal(linked.globals.get('entry'),k.profile.module_base);
  assert.deepEqual(linked.sizes,{initialized:4,bss:0,allocated:4,available:moduleBytes(k.profile)-4,limit:moduleBytes(k.profile)});
  assert.deepEqual(linkKit(k,['a']).module,linked.module);
});

test('extensions omit code/state and resolve only shared registry imports to an absent accessor', () => {
  const k = fixture();
  k.extensions = [{id:'capture', claims:['record_double_tap'], actions:['edit_notes']}];
  k.definitions.kit_absent = k.profile.module_base;
  const extension = {...readObject(elf()), name:'extension.o', owner:null, extension:'capture'};
  extension.symbols[1].name = 'sdk_extension_capture_entry';
  extension.sections.push({index:5, name:'.bss', group:'bss', type:8, size:128, alignment:4});
  const registry = k.objects[0]; registry.owner = null;
  registry.symbols.push({name:'sdk_extension_capture_entry', section:0, value:0, size:0, binding:1, type:0});
  registry.relocations.push({section:1, offset:0, type:18, symbol:2, addend:0});
  k.objects.push(extension);
  const on = linkKit(k, ['a'], null, ['capture']), off = linkKit(k, ['a'], null, []);
  assert.deepEqual(linkKit(k, ['a']).module, off.module);  // omitted means none
  assert.equal(on.sizes.bss, 128); assert.equal(off.sizes.bss, 0);
  assert.equal(off.objects.length, 1); assert.equal(on.objects.length, 2);
  assert.notDeepEqual(on.module, off.module);
  assert.equal(off.aliases.get('sdk_extension_capture_entry'), k.definitions.kit_absent);
  assert.deepEqual(linkKit(k, ['a'], null, ['capture']).module, on.module);
  registry.owner = 'a';
  assert.throws(() => linkKit(k, ['a'], null, []), /Unresolved import/);
});

test('master processors are independently selectable and omitted accessors resolve safely', () => {
  const k=fixture();k.definitions.kit_absent=k.profile.module_base;
  k.extensions=['first','second'].map(id=>({id,claims:[],actions:[],master_processor:{state_id:id}}));
  assert.deepEqual(extensionSelection(k,['second','first']),['first','second']);
  const registry=k.objects[0];registry.owner=null;
  for(const id of ['first','second']) {
    const object={...readObject(elf()),name:id+'.o',owner:null,extension:id};
    object.symbols[1].name='sdk_extension_'+id+'_entry';
    object.sections.push({index:5,name:'.bss',group:'bss',type:8,size:128,alignment:4});
    k.objects.push(object);
    registry.symbols.push({name:'sdk_extension_'+id+'_entry',section:0,value:0,size:0,binding:1,type:0});
  }
  const both=linkKit(k,['a'],null,['second','first']),one=linkKit(k,['a'],null,['second']),none=linkKit(k,['a'],null,[]);
  assert.equal(both.sizes.bss,256);assert.equal(one.sizes.bss,128);assert.equal(none.sizes.bss,0);
  assert.equal(one.aliases.get('sdk_extension_first_entry'),k.definitions.kit_absent);
  assert.equal(one.aliases.has('sdk_extension_second_entry'),false);
});

test('extension selections preserve collection order, empty choices and exclusive gestures', () => {
  const k = {extensions:[{id:'observer', claims:[]}, {id:'capture', claims:['record_double_tap']}, {id:'replace', claims:['record_double_tap']}]};
  assert.deepEqual(extensionSelection(k, []), []);
  assert.deepEqual(extensionSelection(k, ['capture','observer']), ['observer','capture']);
  assert.throws(() => extensionSelection(k, ['capture','replace']), /record double tap/);
  assert.deepEqual(extensionChoices(k), [[], ['observer'], ['capture'], ['observer','capture'], ['replace'], ['observer','replace']]);
  for (const selection of [['missing'], ['capture','capture'], null, 'capture'])
    assert.throws(() => extensionSelection(k, selection), /available extension/);
  assert.deepEqual(extensionSelection({}), []);
});

test('only one extension can own the Four LFOs bank', () => {
  const kit = {extensions:[
    {id:'original', claims:[], capabilities:['multi_lfo'], linked:false},
    {id:'alternate', claims:[], capabilities:['multi_lfo']},
    {id:'other', claims:[]},
  ]};
  assert.equal(sharedClaim(kit.extensions), 'multi_lfo');
  assert.throws(() => extensionSelection(kit, ['original','alternate']), /both use Four LFOs/);
  assert.deepEqual(extensionSelection(kit, ['alternate','other']), ['alternate','other']);
});

test('one selected extension owns stock Drumline\'s second page, as a claim', () => {
  // tooling.extensions.metadata marks a drumline_page extension; check_collection allows one per build.
  const k = {extensions:[{id:'filters', claims:[], drumline_page:true}, {id:'observer', claims:[]},
    {id:'grit', claims:['record_double_tap'], claim_labels:{record_double_tap:'Record double-tap'}, drumline_page:true}]};
  assert.equal(sharedClaim([k.extensions[0], k.extensions[1]]), null);
  assert.equal(sharedClaim([k.extensions[0], k.extensions[2]]), 'drumline_page');
  assert.equal(claimLabel(k.extensions, 'drumline_page'), 'Drumline page 2');
  assert.equal(claimLabel(k.extensions, 'record_double_tap'), 'Record double-tap');
  assert.deepEqual(extensionSelection(k, ['observer','filters']), ['filters','observer']);
  assert.throws(() => extensionSelection(k, ['grit','filters']), /both use Drumline page 2\. Choose only one\./);
  assert.deepEqual(extensionChoices(k), [[], ['filters'], ['observer'], ['filters','observer'], ['grit'], ['observer','grit']]);
});

// The mixer (service mixer) is shared by the per-key sends (drum_sends) and Sample Studio's player
// (sample_studio): its object calls both users' entry points, and a selection with one user links the
// other's to kit_absent, as tooling.native.service_fallbacks lists them.
function mixerKit() {
  const k = fixture();
  k.definitions.kit_absent = k.profile.module_base;
  const sdk = (name, service, exports, imports = []) => {
    const o = {...readObject(elf()), name, owner:null, service};
    o.symbols = o.symbols.filter(s => s.name !== 'entry');
    for (const n of exports) o.symbols.push({name:n, section:1, value:0, size:0, binding:1, type:2});
    for (const n of imports) {
      o.symbols.push({name:n, section:0, value:0, size:0, binding:1, type:0});
      o.relocations.push({section:1, offset:0, type:18, symbol:o.symbols.length - 1, addend:0});
    }
    return o;
  };
  const sends = ['sdk_drum_send_begin', 'sdk_drum_send_voice', 'sdk_drum_send_gain', 'sdk_drum_send_own_mix',
    'sdk_drum_send_kept'];
  const studio = ['sdk_studio_mixer_begin', 'sdk_studio_voice', 'sdk_studio_gain', 'sdk_studio_level'];
  k.objects.push(sdk('sdk/mixer.o', 'mixer', ['sdk_mixer_voice'], [...sends, ...studio]),
    sdk('sdk/drum_send.o', 'drum_sends', sends), sdk('sdk/sample_studio_audio.o', 'sample_studio', studio));
  k.serviceFallbacks = {drum_sends:Object.fromEntries(sends.map(n => [n, 'kit_absent'])),
    sample_studio:Object.fromEntries(studio.map(n => [n, 'kit_absent']))};
  k.extensions = [{id:'pages', claims:[], actions:[], drumline_page:true},
    {id:'studio', claims:[], actions:[], sample_studio:{asset:'sample_studio.svg', artwork:'', sha256:''}}];
  return {k, sends, studio};
}
const linkedNames = linked => linked.objects.map(o => o.name);
test('the kit check counts Sample Studio without a sample engine as refused, not as a defect', () => {
  // tools/check_browser_kit.mjs sizes the whole collection with every extension choice.
  const {k} = mixerKit();
  assert.equal(allocatedOrRefused(k, ['a'], ['studio']), null);
  assert.equal(typeof allocatedOrRefused(k, ['a'], []), 'number');
  assert.throws(() => allocatedOrRefused(k, ['a'], ['missing']));
  k.machines[0].kind = 'sample';
  assert.equal(typeof allocatedOrRefused(k, ['a'], ['studio']), 'number');
});
test('the mixer links with only the per-key sends: Sample Studio\'s player resolves to kit_absent', () => {
  const {k, sends, studio} = mixerKit();
  k.machines[0].features = ['padMix'];
  const padMix = linkKit(k, ['a']);
  assert.ok(padMix.services.has('mixer') && padMix.services.has('drum_sends') && !padMix.services.has('sample_studio'));
  assert.deepEqual(linkedNames(padMix), ['a.o', 'sdk/mixer.o', 'sdk/drum_send.o']);
  for (const n of studio) assert.equal(padMix.aliases.get(n), k.definitions.kit_absent);
  for (const n of sends) assert.equal(padMix.aliases.has(n), false);
  delete k.machines[0].features;
  const pages = linkKit(k, ['a'], null, ['pages']);   // a drumline_page extension and no padMix kit
  assert.ok(pages.services.has('mixer') && pages.services.has('drum_sends') && !pages.services.has('sample_studio'));
  assert.deepEqual(linkedNames(pages), ['a.o', 'sdk/mixer.o', 'sdk/drum_send.o']);
  for (const n of studio) assert.equal(pages.aliases.get(n), k.definitions.kit_absent);
  // Without the fallbacks the player's entry points stay unresolved.
  delete k.serviceFallbacks.sample_studio;
  assert.throws(() => linkKit(k, ['a'], null, ['pages']), /Unresolved import/);
});
test('the mixer links with only Sample Studio: the sends resolve to kit_absent, and it needs a sample engine', () => {
  const {k, sends, studio} = mixerKit();
  assert.throws(() => linkKit(k, ['a'], null, ['studio']),
    e => /Sample Studio needs a sample engine or Drumline page 2/.test(e.message) && e.needsSamples === true);
  k.machines[0].kind = 'sample';
  const alone = linkKit(k, ['a'], null, ['studio']);
  for (const service of ['sample_studio', 'master_bus', 'mixer', 'samples']) assert.ok(alone.services.has(service), service);
  assert.equal(alone.services.has('drum_sends'), false);
  assert.deepEqual(linkedNames(alone), ['a.o', 'sdk/mixer.o', 'sdk/sample_studio_audio.o']);
  for (const n of sends) assert.equal(alone.aliases.get(n), k.definitions.kit_absent);
  for (const n of studio) assert.equal(alone.aliases.has(n), false);
  // Neither user: the mixer isn't linked at all.
  assert.deepEqual(linkedNames(linkKit(k, ['a'])), ['a.o']);
  // The device identity beside the studio: their B3 parameters are apart (138..145, 146..160).
  k.machines[0].features = ['deviceIdentity'];
  assert.ok(linkKit(k, ['a'], null, ['studio']).services.has('device_identity'));
});
// Sample Studio beside a master processor (a collection with both): the master bus's shared handler
// (sdk/master_bus.o, service master_bus) enters each side's entries, and a selection with one of them
// links the other's to kit_absent, as tooling.native.service_fallbacks lists them with master_shared.
test('the master bus links one shared handler for the studio and a master processor, or either alone', () => {
  const {k} = mixerKit();
  k.machines[0].kind = 'sample';
  const sdk = (name, service, exports, imports = []) => {
    const o = {...readObject(elf()), name, owner:null, service};
    o.symbols = o.symbols.filter(s => s.name !== 'entry');
    for (const n of exports) o.symbols.push({name:n, section:1, value:0, size:0, binding:1, type:2});
    for (const n of imports) {
      o.symbols.push({name:n, section:0, value:0, size:0, binding:1, type:0});
      o.relocations.push({section:1, offset:0, type:18, symbol:o.symbols.length - 1, addend:0});
    }
    return o;
  };
  const processor = ['sdk_processor_process', 'sdk_processor_receive'], player = ['sdk_studio_master', 'sdk_studio_receive'];
  k.objects = k.objects.filter(o => o.name !== 'sdk/sample_studio_audio.o');
  k.objects.push(sdk('sdk/master_filter_stock.o', 'master_filter', processor),
    sdk('sdk/sample_studio_audio.o', 'sample_studio', [...player, 'sdk_studio_mixer_begin', 'sdk_studio_voice', 'sdk_studio_gain', 'sdk_studio_level']),
    sdk('sdk/master_bus.o', 'master_bus', ['sdk_master_process', 'sdk_master_receive'], [...processor, ...player]));
  k.serviceFallbacks.master_filter = Object.fromEntries(processor.map(n => [n, 'kit_absent']));
  Object.assign(k.serviceFallbacks.sample_studio, Object.fromEntries(player.map(n => [n, 'kit_absent'])));
  k.extensions.push({id:'filter', claims:[], actions:[], master_processor:{state_id:'filter'}});
  const sites = ['0x8d511b80', '0x8d5b145e'].map(a => k.profile.patches.find(p => p.address === a));
  const both = linkKit(k, ['a'], null, ['studio', 'filter']);
  for (const service of ['sample_studio', 'master_filter', 'master_bus', 'parameter_receive']) assert.ok(both.services.has(service), service);
  assert.ok(linkedNames(both).includes('sdk/master_bus.o'));
  for (const n of [...processor, ...player]) assert.equal(both.aliases.has(n), false, n);
  assert.deepEqual(sites.map(p => hookSymbol(p, both.services)), ['sdk_master_process', 'sdk_master_receive']);
  assert.equal(both.globals.get('sdk_master_process'), both.globals.get('sdk_master_receive'));   // master_bus.o's
  const studio = linkKit(k, ['a'], null, ['studio']);
  assert.ok(linkedNames(studio).includes('sdk/master_bus.o') && !linkedNames(studio).includes('sdk/master_filter_stock.o'));
  for (const n of processor) assert.equal(studio.aliases.get(n), k.definitions.kit_absent, n);
  const filter = linkKit(k, ['a'], null, ['filter']);
  assert.ok(linkedNames(filter).includes('sdk/master_bus.o') && !linkedNames(filter).includes('sdk/sample_studio_audio.o'));
  for (const n of player) assert.equal(filter.aliases.get(n), k.definitions.kit_absent, n);
  // With the device identity too, its receiver runs first and hands the shared handler the rest.
  k.machines[0].features = ['deviceIdentity'];
  const all = linkKit(k, ['a'], null, ['studio', 'filter']);
  assert.ok(all.services.has('device_identity'));
  assert.equal(hookSymbol(sites[1], all.services), 'sdk_identity_receive');
});
test('one selected extension owns Sample Studio, beside a master processor if chosen', () => {
  const studio = {asset:'sample_studio.svg', artwork:'', sha256:''};
  const k = {extensions:[{id:'studio', claims:[], sample_studio:studio}, {id:'other', claims:[], sample_studio:studio},
    {id:'filter', claims:[], master_processor:{state_id:'filter'}}, {id:'observer', claims:[]}]};
  assert.equal(sharedClaim([k.extensions[0], k.extensions[3]]), null);
  assert.equal(sharedClaim([k.extensions[0], k.extensions[1]]), 'sample_studio');
  assert.equal(sharedClaim([k.extensions[0], k.extensions[2]]), null);   // one handler runs both (MasterBus.cpp)
  assert.equal(claimLabel(k.extensions, 'sample_studio'), 'Sample Studio');
  assert.throws(() => extensionSelection(k, ['studio','other']), /both use Sample Studio\. Choose only one\./);
  assert.deepEqual(extensionSelection(k, ['filter','studio']), ['studio','filter']);
  assert.deepEqual(extensionSelection(k, ['observer','studio']), ['studio','observer']);
  for (const choice of extensionChoices(k)) {
    assert.ok(choice.filter(id => id === 'studio' || id === 'other').length <= 1, choice.join());
  }
  assert.ok(extensionChoices(k).some(choice => choice.includes('filter') && choice.includes('studio')));
});

test('shared objects name no machine: an unselected machine\'s symbols stay unresolved', () => {
  const k=fixture(), o=k.objects[0];
  k.definitions.fallback=k.profile.module_base;
  k.machines.push({id:'missing',prefix:'probe',kind:'sample',identity:{engine:46,page:7}});
  o.symbols.push({name:'probe_ready',section:0,value:0,size:0,binding:1,type:0});
  o.relocations.push({section:1,offset:0,type:18,symbol:2,addend:0});
  for (const owner of [null, 'a']) { o.owner=owner; assert.throws(()=>linkKit(k,['a']),/Unresolved import: probe_ready/); }
});
test('the SDK\'s machine tables link the selection\'s records, by kind then ID', () => {
  const k=fixture(), o=k.objects[0];
  k.machines.push({...machine('c',35,83),kind:'effect',identity:{effect:21,page:21}}, machine('b',36,84));
  for (const id of ['b','c']) k.objects.push({...readObject(elf(id+'_record')),name:id+'.o',owner:id});
  o.symbols[1].name='a_record';
  const linked=linkKit(k,['c','a']);
  assert.equal(linked.objects.some(x=>x.name===RECORDS_OBJECT),false);  // nothing reads them
  o.symbols.push({name:'sdk_machine_records',section:0,value:0,size:0,binding:1,type:0});
  o.relocations.push({section:1,offset:0,type:18,symbol:2,addend:0});
  const records=linkKit(k,['c','a']), names=records.objects.map(x=>x.name);
  assert.deepEqual(names,['a.o','c.o',RECORDS_OBJECT]);
  const object=records.objects.at(-1);
  assert.deepEqual(object.elf,recordsObject(k.machines.filter(m=>['a','c'].includes(m.id))));
  assert.deepEqual(recordOrder(k.machines).map(m=>m.id),['a','b','c']);
  // Its count, its space and the records, which the selection's own objects define.
  const at=records.globals.get('sdk_machine_records'), base=k.profile.module_base;
  const word=address=>new DataView(records.module.buffer,records.module.byteOffset).getUint32(address-base,true);
  assert.deepEqual([word(at-8),word(at-4),word(at),word(at+4)],
    [2,3*RECORD_TABLE_BYTES,records.globals.get('a_record'),records.globals.get('c_record')]);
  assert.equal(records.sizes.bss,3*RECORD_TABLE_BYTES);
});
test('SDK objects of a profile service link only when a selected machine uses it', () => {
  const k=fixture();
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth'}])],[]);
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth'},{kind:'effect'}])],['effect_slot']);
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth'},{kind:'sample'}])],['samples', 'octaves']);
  // The service object redefines `entry`, so linking it would be a duplicate global.
  k.objects.push({...k.objects[0],name:'service.o',owner:null,service:'samples'});
  const linked=linkKit(k,['a']);
  assert.deepEqual(linked.objects.map(o=>o.name),['a.o']); assert.equal(linked.services.size,0);
  k.machines.push({...machine('b',46,7),kind:'sample'});
  assert.throws(()=>linkKit(k,['a','b']),/Duplicate global symbol: entry/);
});
test('checkpoint storage and control support follow the selected extension and machines', () => {
  const k = fixture();
  k.definitions.kit_absent = k.profile.module_base;
  k.extensions = [{id:'checkpoint', claims:['metronome_checkpoint'], actions:['checkpoint']}];
  const omitted = linkKit(k, ['a']);
  assert.equal(omitted.services.has('checkpoint'), false);
  const enabled = linkKit(k, ['a'], null, ['checkpoint']);
  assert.equal(enabled.services.has('checkpoint'), true);
  assert.equal(enabled.services.has('checkpoint_control'), false);
  k.machines[0].features = ['trackControl'];
  assert.equal(linkKit(k, ['a'], null, ['checkpoint']).services.has('checkpoint_control'), true);
  assert.equal(linkKit(k, ['a']).services.has('checkpoint_control'), false);
});
test('track control and hidden pages use the control service, whose entry points fall back while unused', () => {
  const k=fixture(), o=k.objects[0];
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth',features:['trackControl']}])],['control_or_lfo','control']);
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth',features:['hidePages']}])],['control_or_lfo','control']);
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth'}])],[]);
  // Shared startup calls the control service's saved data, which only a control build links.
  k.definitions.fallback=k.profile.module_base;
  o.owner=null;
  o.symbols.push({name:'sdk_control_kept_write',section:0,value:0,size:0,binding:1,type:0});
  o.relocations.push({section:1,offset:0,type:18,symbol:o.symbols.length-1,addend:0});
  assert.throws(()=>linkKit(k,['a']),/Unresolved import/);
  k.serviceFallbacks={control:{sdk_control_kept_write:'fallback'}};
  assert.doesNotThrow(()=>linkKit(k,['a']));
  k.machines[0].features=['trackControl'];
  assert.throws(()=>linkKit(k,['a']),/Unresolved import/);
  k.serviceFallbacks={control:{sdk_control_kept_write:'undefined_fallback'}}; delete k.machines[0].features;
  assert.throws(()=>linkKit(k,['a']),/Invalid service fallback/);
});
test("a machine's own import of a service entry point falls back while the selection does not use the service", () => {
  // A drum kit reading its voice's tone offset with no tone-pitch player selected (tone_voices -> kit_absent),
  // as the native link's --defsym aliases resolve it.
  const k=fixture(), o=k.objects[0];
  k.definitions.kit_absent=k.profile.module_base;
  o.symbols.push({name:'sdk_tone_voice_offset',section:0,value:0,size:0,binding:1,type:0});
  o.relocations.push({section:1,offset:0,type:18,symbol:o.symbols.length-1,addend:0});
  assert.throws(()=>linkKit(k,['a']),/Unresolved import: sdk_tone_voice_offset/);
  k.serviceFallbacks={tone_voices:{sdk_tone_voice_offset:'kit_absent'}};
  assert.doesNotThrow(()=>linkKit(k,['a']));
});
test('empty, unknown, repeated selections, duplicate globals and memory exhaustion are rejected', () => {
  const k=fixture(); for(const s of [[],['missing'],['a','a']]) assert.throws(()=>linkKit(k,s),/Choose each machine once/);
  k.definitions.entry=42; assert.throws(()=>linkKit(k,['a']),/Duplicate global/); delete k.definitions.entry;
  k.objects[0].sections[1].size=k.profile.reserved_bytes; assert.throws(()=>linkKit(k,['a']),/need more than the/);
});
test('code, data and state share one module limit that names each machine', () => {
  const k=fixture(), tables=k.profile.table_bytes;
  k.profile.table_bytes=k.profile.reserved_bytes-3; assert.throws(()=>linkKit(k,['a']),/KiB available: a /);
  k.profile.table_bytes=tables;
  k.objects[0].sections.push({index:5,name:'.bss',group:'bss',type:8,size:moduleBytes(k.profile),alignment:4});
  assert.throws(()=>linkKit(k,['a']),/need more than the/);
});
// tests/test_profile_parity.py checks validIdentity against the Python rules.
test('machine numbering cases shared with tooling.machines', () => {
  const cases=JSON.parse(readFileSync(new URL('./fixtures/numbers.json',import.meta.url))), rules=JSON.parse(profileBytes).identities;
  const fixed=new Set(cases.fixed.map(([id])=>id));
  for (const c of cases.cases) {
    const run=()=>numberLayout(rules,cases.fixed,c.layout??null,c.machines,c.reserved??[]);
    if (c.error) { assert.throws(run,new RegExp(c.error),c.name); continue; }
    assert.deepEqual(Object.fromEntries(Object.entries(run()).filter(([id])=>!fixed.has(id))),c.numbers,c.name);
  }
});
// A layout saved before the site reserved a number keeps it: the person's projects name that machine by it.
test('a layout from before a reservation keeps its numbers, and the reserved machine is numbered around them', () => {
  const k=fixture(), effect=id=>({id, prefix:id, kind:'effect', identity:{effect:null,page:null}, origin:'catalog'});
  k.machines.push(effect('lint'), effect('glint'));
  k.reserved=[{machine:reservationName('glint'), numbers:{effect:55,page:225}}];
  const layout=readLayout(k, {format:'opxy-layout/1', profile:k.profile.id, machines:{lint:{effect:55,page:234}}}).machines;
  assert.deepEqual(assignNumbers(k,['a','lint'],layout).lint,{effect:55,page:234});
  const both=assignNumbers(k,['a','lint','glint'],layout);
  assert.deepEqual(both.lint,{effect:55,page:234});
  assert.notEqual(both.glint.effect,55);
  assert.equal(both.glint.page,225);
  // The next build, from the layout after, gives both the same numbers again.
  assert.deepEqual(assignNumbers(k,['a','lint','glint'],both),both);
  // Without that layout the reservation holds as before.
  assert.deepEqual(assignNumbers(k,['a','lint','glint']).glint,{effect:55,page:225});
  assert.notEqual(assignNumbers(k,['a','lint']).lint.effect,55);
});
test('numbers follow the layout, not the selection order, and unselected machines link as 0', () => {
  const k=fixture(); k.machines.push(machine('b',34,82,'personal'),machine('c',34,82,'personal'));
  assert.deepEqual(assignNumbers(k,['c','b','a']),assignNumbers(k,['a','b','c']));
  // c's own places in the pools (FNV-1a of its ID), as it asks for a's fixed numbers.
  assert.deepEqual(assignNumbers(k,['a','c']).c,{engine:246,page:204});
  // Once b has numbers, they stay held when b is dropped; c keeps its own, which b's do not collide with.
  const numbers=assignNumbers(k,['a','b']);
  assert.deepEqual(numbers.b,{engine:215,page:221});
  assert.deepEqual(assignNumbers(k,['a','c'],numbers),{...numbers,c:{engine:246,page:204}});
  const linked=linkKit(k,['a','c'],numbers);
  assert.deepEqual([linked.definitions.a_engine_id,linked.definitions.b_engine_id,linked.definitions.c_engine_id,
    linked.definitions.c_page_id],[34,0,246,204]);
  assert.deepEqual(linked.numbers.b,{engine:215,page:221});
});
test("a sample engine drawing its own screen links its page apart from the sampler's", () => {
  const k=fixture(); k.machines.push({id:'g',prefix:'g',kind:'sample',identity:{engine:null,page:null},origin:'personal'});
  const numbers=assignNumbers(k,['a','g']);
  assert.ok(numbers.g.page>81 && numbers.g.page<256);
  const linked=linkKit(k,['a','g'],numbers).definitions;
  assert.deepEqual([linked.g_engine_id,linked.g_page_id,linked.g_screen_page_id],[numbers.g.engine,2,numbers.g.page]);
  const absent=linkKit(k,['a'],numbers).definitions;
  assert.deepEqual([absent.g_engine_id,absent.g_page_id,absent.g_screen_page_id],[0,0,0]);
});
test('saved layouts restore numbers and selections, including older saved selections', () => {
  const k=fixture(), id=k.profile.id;
  assert.deepEqual(readLayout(k,{format:'opxy-layout/1',profile:id,selected:['a'],machines:{a:{engine:34,page:82},gone:{engine:40,page:90}}}),
    {selected:['a'],machines:{a:{engine:34,page:82},gone:{engine:40,page:90}}});
  assert.deepEqual(readLayout(k,{format:'opxy-kit/1',profile:id,selected:['a'],identities:{a:{page:82,engine:34}}}).machines,{a:{page:82,engine:34}});
  assert.throws(()=>readLayout(k,{format:'opxy-layout/1',profile:'wrong',machines:{}}),/different OS version/);
  assert.deepEqual(readLayout(k,{format:'opxy-layout/1',profile:k.profile.layout_profiles[0],machines:{}}).machines,{});
  assert.throws(()=>readLayout(k,{format:'opxy-layout/1',profile:id,selected:['missing'],machines:{}}),/doesn’t have/);
  assert.throws(()=>readLayout(k,{format:'opxy-layout/1',profile:id,machines:{a:{engine:'34',page:82}}}),/Invalid numbers/);
  assert.throws(()=>linkKit(k,['a'],{a:{engine:40,page:90}}),/a has fixed numbers/);
});
test('undefined imports never silently become zero', () => {
  const k=fixture(), o=k.objects[0];
  o.symbols.push({name:'unknown',section:0,value:0,size:0,binding:1,type:0});
  o.relocations.push({section:1,offset:0,type:18,symbol:2,addend:0});
  assert.throws(()=>linkKit(k,['a']),/Unresolved import/);
});
test('full-width pointer and high/low immediate relocation', () => {
  for(const [type, offset, expected] of [[18,0,[0x78,0x56,0x34,0x12]],[6,0,[0x78,0x56,16,0]],[7,0,[0x34,0x12,16,0]]]) {
    const k=fixture(), o=k.objects[0]; k.definitions.target=0x12345678;
    o.symbols.push({name:'target',section:0,value:0,size:0,binding:1,type:0});
    o.relocations.push({section:1,offset,type,symbol:2,addend:0});
    assert.deepEqual([...linkKit(k,['a']).module],expected);
  }
});
test('call relocation uses the instruction start and rejects odd or out-of-range destinations', () => {
  const k=fixture(), o=k.objects[0]; o.sections[1].data=new Uint8Array([0,0xe3,0,0]);
  o.symbols.push({name:'target',section:0,value:0,size:0,binding:1,type:0});
  o.relocations.push({section:1,offset:2,type:10,symbol:2,addend:0});
  k.definitions.target=k.profile.module_base+10;
  assert.deepEqual([...linkKit(k,['a']).module],[0,0xe3,5,0]);
  k.definitions.target++; assert.throws(()=>linkKit(k,['a']),/relative branch/);
  k.definitions.target=1; assert.throws(()=>linkKit(k,['a']),/relative branch/);
});
async function roleKit() {
  const k = fixture();
  k.format = 'opxy-browser-kit/1';
  k.profileSource = profileBytes.toString('base64');
  k.objects = [{name:'a.o', owner:'a', bytes:Buffer.from(elf()).toString('base64'), sha256:await sha256(elf())}];
  k.stockCatalog = '';
  k.screenTemplate = readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg', import.meta.url), 'utf8');
  return k;
}

test('v2 roles must agree with the sealed implementation and Aux services', async () => {
  const k = await roleKit();
  const m = k.machines[0];
  Object.assign(m, {role:'controller', features:['trackControl','auxTrack'], catalog:''});
  await openKit(k);
  for (const change of [{role:'synth'}, {features:['trackControl']}, {role:'player'},
    {role:'synth', features:['controlNotes']},
    ...['trackStage', 'audioTransport', 'hidePages'].map(key => ({features:[...m.features, key]})),
    {presetDefaults:{volume:1000}}, {presets:{}}, {catalog:'instrument'},
    {role:'synth', features:[], catalog:'instrument', auxPresets:{}}]) {
    await assert.rejects(openKit({...k, machines:[{...m,...change},...k.machines.slice(1)]}), /role conflicts/);
  }
  delete m.role;
  await openKit(k);
});

test('each v2 role accepts only its own machine services', async () => {
  const k = await roleKit();
  k.fixed = {};
  const allowed = {
    synth: ['hidePages', 'synthShift', 'trackStage', 'audioTransport'],
    drum: ['hidePages', 'padMix', 'playedPad', 'kitControls', 'ampEnvelope', 'trackEnvelope', 'kitTonePitch'],
    sample: [],
    effect: ['audioTransport'],
    player: ['trackInstrument', 'controlUpdates', 'lifecycle', 'saveShift', 'shiftButtons',
      'projectState', 'patternLoop', 'globalState', 'noteSource', 'tonePitch'],
    controller: ['trackControl', 'auxTrack', 'controlNotes'],
  };
  const common = ['deviceIdentity', 'romFloat'];
  const names = new Set([...Object.values(allowed).flat(), ...common, 'edit_notes', 'unknown']);
  for (const [role, services] of Object.entries(allowed)) {
    const kind = role === 'controller' ? 'synth' : role;
    const slot = ['player', 'effect'].includes(kind) ? kind : 'engine';
    const identity = {[slot]:null, page:null};
    const base = role === 'controller' ? ['trackControl', 'auxTrack'] : [];
    for (const key of names) {
      const features = [...new Set([...base, key])];
      const entry = {...k.machines[0], kind, role, features, identity, catalog:role === 'controller' ? '' : 'listed'};
      const load = openKit({...k, machines:[entry]});
      if (services.includes(key) || common.includes(key)) await load;
      else await assert.rejects(load, /role conflicts/, role + ' accepted ' + key);
    }
  }
});

test('curated profile and object authentication reject modified input', async () => {
  const k=fixture(); k.format='opxy-browser-kit/1'; k.profileSource=profileBytes.toString('base64');
  k.objects=[{name:'a.o',owner:'a',bytes:Buffer.from(elf()).toString('base64'),sha256:await sha256(elf())}];
  k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg',import.meta.url),'utf8');
  await openKit(k);
  const template=k.screenTemplate;
  for(const changed of [template.replace('id="values"','id="wrong"'),null,'']) {
    k.screenTemplate=changed;
    await assert.rejects(openKit(k),/screen template/);
  }
  k.screenTemplate=template;
  delete k.stockCatalog;
  await assert.rejects(openKit(k),/Missing bundled stock menu/);
  k.stockCatalog='';
  for (const version of [undefined, '1.0', 'v0.0.2']) {
    k.version=version; await assert.rejects(openKit(k),/kit version/);
  }
  k.version='0.0.2';
  k.objects[0].sha256='0'.repeat(64); await assert.rejects(openKit(k),/hash mismatch/);
  k.profile.patches[0].after='0000000000000000'; await assert.rejects(openKit(k),/reviewed profile/);
});
test('a Sample Studio extension carries its artwork, checked by its hash, and is never a master processor', async () => {
  const k=fixture(); k.format='opxy-browser-kit/1'; k.profileSource=profileBytes.toString('base64');
  k.objects=[{name:'a.o',owner:'a',bytes:Buffer.from(elf()).toString('base64'),sha256:await sha256(elf())}];
  k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg',import.meta.url),'utf8');
  const artwork=Buffer.from('<svg xmlns="http://www.w3.org/2000/svg"/>');
  const studio={asset:'sample_studio.svg', artwork:artwork.toString('base64'), sha256:await sha256(artwork)};
  k.extensions=[{id:'studio', name:'Sample Studio', description:'An editor.', origin:'personal', claims:[], actions:[],
    claim_labels:{}, sample_studio:studio}];
  // Its metadata passes; the kit's next check is the extension's object, which this fixture leaves out.
  await assert.rejects(openKit(k), /Missing extension accessor: studio/);
  for (const changed of [{...studio, sha256:'0'.repeat(64)}, {...studio, asset:'other.svg'}, {...studio, extra:1}, true]) {
    k.extensions[0].sample_studio=changed;
    await assert.rejects(openKit(k), /Sample Studio/);
  }
  k.extensions[0].sample_studio=studio;
  k.extensions[0].linked=false;
  await assert.rejects(openKit(k), /Invalid extension/);
});
test('SDK 1.5 machines ask for no numbers and the selection gives them', async () => {
  const k=fixture(); k.format='opxy-browser-kit/1'; k.profileSource=profileBytes.toString('base64');
  k.objects=[{name:'a.o',owner:'a',bytes:Buffer.from(elf()).toString('base64'),sha256:await sha256(elf())}];
  k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg',import.meta.url),'utf8');
  // a has fixed numbers yet asks for none; a sample engine names only its base's page.
  k.machines=[{...machine('a',null,null)},{...machine('b',null,null)},
    {id:'d',prefix:'d',kind:'sample',identity:{engine:null,page:7},origin:'personal'},
    {id:'e',prefix:'e',kind:'effect',identity:{effect:null,page:21},origin:'personal'}];
  await openKit(k);
  assert.deepEqual(assignNumbers(k,['a','b','d','e']),
    {a:{engine:34,page:82},b:{engine:215,page:221},d:{engine:179,page:7},e:{effect:47,page:21}});
  assert.deepEqual(assignNumbers(k,['b'],{b:{engine:80,page:100}}).b,{engine:80,page:100});
  for (const identity of [{engine:null,page:82},{engine:null,page:null,base:'sampler'}]) {
    k.machines[1].identity=identity; await assert.rejects(openKit(k),/Machine numbers/);
  }
  k.machines[1].identity={engine:null,page:null}; k.machines[2].identity={engine:null,page:21};
  await assert.rejects(openKit(k),/Machine numbers/);
  k.machines[2].identity={engine:null,page:7}; k.machines[0].identity={engine:34,page:83};
  await assert.rejects(openKit(k),/Fixed machine numbers differ/);
});
test('a machine says where it comes from: a catalog release or a personal folder', async () => {
  const source = {repository:'https://github.com/someone/opxy-probe', tag:'v1.0.0', commit:'a'.repeat(40), maintainer:'someone'};
  assert.ok(validSource(source));
  assert.equal(sourceUrl(source), 'https://github.com/someone/opxy-probe/tree/' + 'a'.repeat(40));
  assert.equal(sourceName(source), 'someone/opxy-probe');
  for (const change of [{repository:'javascript:alert(1)'}, {repository:'https://example.com/a/b'},
                        {repository:'https://github.com/someone/..'}, {repository:'https://github.com/someone/.'},
                        {repository:['https://github.com/a/b']}, {commit:'abc'}, {tag:'v 1'}, {maintainer:'not a user'},
                        {extra:1}])
    assert.ok(!validSource({...source, ...change}), JSON.stringify(change));
  assert.ok(!validSource(null) && !validSource(undefined) && !validSource('https://github.com/a/b'));
  assert.ok(validOrigin({origin:'catalog', source}) && validOrigin({origin:'personal'}));
  // The SDK bundles no machines, so no machine comes from it.
  for (const m of [{origin:'catalog'}, {origin:'official'}, {origin:'bundled'}, {origin:'bundled', source}, {origin:'personal', source}, {},
                   {origin:'community'}])
    assert.ok(!validOrigin(m), JSON.stringify(m));
  assert.ok(validOrigin({origin:'official', source}));
  // Community machines start unselected; Open-XY's own and the user's start selected.
  assert.deepEqual(['official', 'catalog', 'personal'].map(origin => chosenByDefault({origin})), [true, false, true]);
  const k=fixture(); k.format='opxy-browser-kit/1'; k.profileSource=profileBytes.toString('base64');
  k.objects=[]; k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg',import.meta.url),'utf8');
  Object.assign(k.machines[0], {origin:'catalog', source}); k.fixed={}; await openKit(k);
  // A machine with fixed numbers (kit.fixed), from wherever it comes, uses exactly those.
  k.fixed={a:{engine:34,page:82}}; await openKit(k);
  k.fixed={a:{engine:35,page:83}}; await assert.rejects(openKit(k), /Fixed machine numbers differ: a/); k.fixed={};
  k.machines[0].source = {...source, repository:'https://evil.example/a/b'};
  await assert.rejects(openKit(k), /Invalid machine origin/);
  k.machines[0].source = source;
  // Catalog keywords are words from one list, at most five, each once.
  for (const keywords of [['fm', 'bell'], undefined]) { k.machines[0].keywords = keywords; await openKit(k); }
  for (const keywords of [[], ['fm', 'fm'], ['FM'], ['<b>'], 'fm', ['fm', 'bell', 'pad', 'bass', 'lofi', 'noise']]) {
    k.machines[0].keywords = keywords;
    await assert.rejects(openKit(k), /Invalid machine keywords/, JSON.stringify(keywords));
  }
});
test('a kit with a machine named after stock content is refused when it opens', async () => {
  const k=fixture(); k.format='opxy-browser-kit/1'; k.profileSource=profileBytes.toString('base64');
  k.objects=[]; k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg',import.meta.url),'utf8');
  k.fixed={}; await openKit(k);
  // A kit exported before the profile listed stock's names carries that older profile.
  const older = JSON.parse(profileBytes); delete older.stock_content;
  const olderSource = Buffer.from(JSON.stringify(older, null, 2) + '\n').toString('base64');
  await assert.rejects(openKit({...k, profile:older, profileSource:olderSource}),
    /not the reviewed profile: .*Export the kit again with this SDK/);
  for (const [id, stock] of [['monitor', 'content/display/monitor.svg'], ['pad', 'content/presets/pad'], ['snare', 'content/samples/snare']]) {
    k.machines[0] = machine(id, 34, 82);
    await assert.rejects(openKit(k), new RegExp(`Machine ${id}: its ID names the OP-XY’s own ${stock}\\. `), id);
  }
});
test('Aux controllers have their own filter without changing instrument records', () => {
  const machines = [
    {id:'pad', name:'Pad', kind:'synth', features:['hidePages']},
    {id:'mod', name:'Mod', kind:'synth', features:['trackControl', 'auxTrack']},
  ];
  const ids = options => browseMachines(machines, options).map(({m}) => m.id);
  assert.deepEqual(ids({kind:'controller'}), ['mod']);
  assert.deepEqual(ids({kind:'synth'}), ['pad']);
  assert.deepEqual(ids({query:'aux controller cv'}), ['mod']);
  assert.deepEqual(ids({query:'synth'}), ['pad']);
  assert.deepEqual(ids({sort:'kind'}), ['pad', 'mod']);
  assert.equal(machines[1].kind, 'synth');
});
test('machines are found by name, author, kind, description and keyword, in a chosen order', () => {
  const by = (maintainer, name = 'x') => ({repository:'https://github.com/' + maintainer + '/' + name, tag:'v1', commit:'a'.repeat(40), maintainer});
  const machines = [
    {id:'zeta', name:'Zeta', kind:'synth', origin:'catalog', description:'Bright pads.', source:by('bob', 'OP-XY-Hexagon'), keywords:['pad', 'fm']},
    {id:'alpha', name:'alpha', kind:'effect', origin:'catalog', description:'A tape delay.', source:by('Carol'), keywords:['delay']},
    {id:'core', name:'Mid', kind:'synth', origin:'official', description:'Plucked strings.', source:by('etc'), keywords:['pluck']},
    {id:'mine', name:'Beta 10', kind:'drum', origin:'personal', description:'Kicks.'},
    {id:'beta2', name:'Beta 2', kind:'synth', origin:'catalog', description:'Granular clouds.', source:by('bob')},
  ];
  const ids = options => browseMachines(machines, options).map(({m}) => m.id);
  // Open-XY's own first, then the rest, each by name; each row keeps its collection index (its colour).
  assert.deepEqual(ids(), ['core', 'alpha', 'beta2', 'mine', 'zeta']);
  assert.deepEqual(browseMachines(machines).map(({index}) => index), [2, 1, 4, 3, 0]);
  assert.deepEqual(ids({sort:'name'}), ['alpha', 'beta2', 'mine', 'core', 'zeta']);
  // By maintainer, ignoring case; a personal machine has none and comes first.
  assert.deepEqual(ids({sort:'author'}), ['mine', 'beta2', 'zeta', 'alpha', 'core']);
  assert.deepEqual(ids({sort:'kind'}), ['beta2', 'core', 'zeta', 'mine', 'alpha']);
  assert.deepEqual(ids({sort:'unknown'}), ids());
  // Newest release first; a machine without a release date (or a malformed one) after, by name.
  const dated = machines.map(m => ({...m, updated: {zeta:'2026-01-02', alpha:'2026-11-30', core:'2026-05-05', beta2:'May 5'}[m.id]}));
  assert.deepEqual(browseMachines(dated, {sort:'updated'}).map(({m}) => m.id), ['alpha', 'core', 'zeta', 'beta2', 'mine']);
  assert.deepEqual(ids({query:'BOB'}), ['beta2', 'zeta']);
  assert.deepEqual(ids({query:'  tape   delay '}), ['alpha']);
  assert.deepEqual(ids({query:'pad bob'}), ['zeta']);
  assert.deepEqual(ids({query:'drum'}), ['mine']);
  // A collection by its repository's name, and kinds by the words the builder shows for them.
  assert.deepEqual(ids({query:'hexagon'}), ['zeta']);
  assert.deepEqual(ids({query:'drums'}), ['mine']);
  assert.deepEqual(ids({query:'fx'}), ['alpha']);
  assert.deepEqual(ids({query:'synthesizer'}), ['core', 'beta2', 'zeta']);
  assert.deepEqual(ids({query:'nothing'}), []);
  assert.deepEqual(ids({kind:'synth'}), ['core', 'beta2', 'zeta']);
  assert.deepEqual(ids({keywords:['pad']}), ['zeta']);
  assert.deepEqual(ids({keywords:['pad', 'delay']}), []);
  assert.deepEqual(ids({favorites:new Set(['alpha', 'mine', 'gone'])}), ['alpha', 'mine']);
  assert.deepEqual(ids({kind:'synth', query:'b', sort:'name'}), ['beta2', 'zeta']);
  assert.equal(machineAuthor(machines[3]), '');
  assert.equal(machineAuthor(machines[1]), 'Carol');
  assert.ok(MACHINE_KEYWORDS.length && MACHINE_KEYWORDS.every(keyword => /^[a-z]+$/.test(keyword)));
  // Most used first, then by name: the order keyword filters are kept when only some fit.
  assert.deepEqual(keywordsByUse([...machines, {id:'pads', keywords:['pad', 'bass']}]),
    [{keyword:'pad', count:2}, {keyword:'bass', count:1}, {keyword:'delay', count:1}, {keyword:'fm', count:1}, {keyword:'pluck', count:1}]);
  assert.deepEqual(keywordsByUse([{id:'none'}]), []);
  // A machine without a name sorts by its ID, and numbers sort in order.
  const unnamed = [{id:'gamma', kind:'synth'}, {id:'x', name:'Op 16', kind:'synth'}, {id:'y', name:'op 8', kind:'synth'}];
  for (const sort of ['featured', 'name', 'author', 'kind', 'updated'])
    assert.deepEqual(browseMachines(unnamed, {sort}).map(({m}) => m.id), ['gamma', 'y', 'x'], sort);
});
test('the CPU-high label follows the reported peak, or the average when no peak is reported', () => {
  assert.equal(CPU_HIGH_PERCENT, 4.5);
  // The peak decides when there is one, even under a heavier average.
  assert.deepEqual(cpuWorstCase({cpu:{block_percent:4.8, peak_percent:4.4}}), {percent:4.4, metric:'peak'});
  assert.equal(cpuHigh({cpu:{block_percent:4.8, peak_percent:4.4}}), null);
  const peak = cpuHigh({cpu:{block_percent:3.69, peak_percent:6.314183}});
  assert.equal(peak.metric, 'peak');
  assert.equal(peak.detail, 'worst observed block peak 6.31% of an audio block, above 4.5%');
  assert.equal(peak.text, 'CPU-high: ' + peak.detail);
  // Without a peak, the average, and the text says so.
  const average = cpuHigh({cpu:{block_percent:8.54963}});
  assert.equal(average.metric, 'average');
  assert.equal(average.text, 'CPU-high: average 8.55% of an audio block, above 4.5% (no peak reported)');
  // A drum kit, by its worst single sound: its peak includes whole-kit runs and is ignored,
  // so a heavy kit of light sounds is not labelled; its single-voice peak decides, or
  // without one its heaviest voice's average.
  const kit = {kind:'drum', cpu:{block_percent:2.7, peak_percent:48.163577, kit_percent:23.7, ceiling_percent:41.9}};
  assert.deepEqual(cpuWorstCase(kit), {percent:2.7, metric:'average'});
  assert.equal(cpuHigh(kit), null);
  assert.equal(cpuHigh({...kit, cpu:{...kit.cpu, voice_peak_percent:4.2}}), null);
  const sound = cpuHigh({...kit, cpu:{...kit.cpu, voice_peak_percent:7.25}});
  assert.equal(sound.metric, 'peak');
  assert.equal(sound.text, 'CPU-high: worst single sound peak 7.25% of an audio block, above 4.5%');
  // A synth's record has no single-voice peak field; a stray one is not read.
  assert.equal(cpuHigh({kind:'synth', cpu:{block_percent:2, peak_percent:3, voice_peak_percent:9}}), null);
  for (const cpu of [{block_percent:5, peak_percent:48}, {block_percent:5}])
    assert.equal(cpuHigh({kind:'drum', cpu}).text,
      'CPU-high: worst single sound average 5% of an audio block, above 4.5% (no single-sound peak recorded)');
  // A synth with a track stage: one voice and its track's stage (tooling.cpu_measurement.track_cost).
  const staged = {kind:'synth', cpu:{block_percent:2, peak_percent:2.5, stage_percent:1, stage_peak_percent:2.1}};
  assert.deepEqual(cpuWorstCase(staged), {percent:4.6, metric:'peak', stage:true});
  assert.equal(cpuHigh(staged).text, 'CPU-high: worst observed block peak 4.6% of an audio block, above 4.5% (a voice with its track stage)');
  assert.equal(cpuHigh({kind:'synth', cpu:{...staged.cpu, stage_peak_percent:2}}), null);
  assert.deepEqual(cpuWorstCase({kind:'synth', cpu:{block_percent:2, stage_percent:2.6, stage_peak_percent:3}}),
    {percent:4.6, metric:'average', stage:true});
  // Only a synth's record carries them; a kit's stray fields are not read.
  assert.deepEqual(cpuWorstCase({kind:'drum', cpu:{block_percent:2, stage_percent:3, stage_peak_percent:4}}),
    {percent:2, metric:'average'});
  // Strictly above the threshold; no record, or no usable figure, is no label.
  assert.equal(cpuHigh({cpu:{block_percent:4.5}}), null);
  assert.equal(cpuHigh({cpu:{block_percent:3, peak_percent:4.5}}), null);
  for (const m of [{}, {cpu:null}, {cpu:'5'}, {cpu:{block_percent:'9'}}, {cpu:{block_percent:NaN}}]) assert.equal(cpuHigh(m), null, JSON.stringify(m));
  assert.deepEqual(cpuWorstCase({cpu:{block_percent:5, peak_percent:'x'}}), {percent:5, metric:'average'});
  // Derived from every catalog entry's record, so it changes only when a report does.
  const catalog = machineEntries();
  for (const entry of catalog.filter(e => e.cpu)) {
    // A kit's worst single sound: its single-voice peak, else its heaviest voice's average;
    // anything else, its peak or else its average.
    const worst = entry.kind === 'drum' ? entry.cpu.voice_peak_percent ?? entry.cpu.block_percent
      : entry.cpu.peak_percent ?? entry.cpu.block_percent;
    assert.equal(Boolean(cpuHigh(entry)), worst > CPU_HIGH_PERCENT, entry.id);
  }
});
test('machine presets save, replace, delete and choose named selections by ID', () => {
  let presets = savePreset([], '  Night   set ', ['moth', 'fm2op']);
  assert.deepEqual(presets, [{name:'Night set', machines:['moth', 'fm2op']}]);
  presets = savePreset(presets, 'ambient 2', ['bloom']);
  presets = savePreset(presets, 'Ambient 10', ['wane']);
  // By name, numbers by value; saving a name again in any case replaces it in place.
  assert.deepEqual(presets.map(p => p.name), ['ambient 2', 'Ambient 10', 'Night set']);
  presets = savePreset(presets, 'NIGHT SET', ['karplus', 'karplus']);
  assert.deepEqual(presets.map(p => [p.name, p.machines]), [['ambient 2', ['bloom']], ['Ambient 10', ['wane']], ['NIGHT SET', ['karplus']]]);
  for (const [name, machines, message] of [['', ['moth'], /Name the preset/], ['   ', ['moth'], /Name the preset/],
    ['x'.repeat(PRESET_NAME_LIMIT + 1), ['moth'], /40 characters/], ['empty', [], /at least one machine/]])
    assert.throws(() => savePreset(presets, name, machines), message, name);
  let many = [];
  for (let i = 0; i < 50; i++) many = savePreset(many, 'p' + i, ['moth']);
  assert.throws(() => savePreset(many, 'one more', ['moth']), /at most 50/);
  savePreset(many, 'P7', ['bloom']);  // replacing one is still allowed
  assert.deepEqual(deletePreset(presets, 'night set').map(p => p.name), ['ambient 2', 'Ambient 10']);
  // Update saves the selection under the preset's own name; a matching selection, in any order, changes nothing.
  const night = {name:'Night', machines:['moth', 'fm2op']};
  assert.ok(presetMatches(night, ['fm2op', 'moth']) && presetMatches(night, ['moth', 'fm2op', 'moth']));
  for (const machines of [['moth'], ['moth', 'fm2op', 'bloom'], ['moth', 'bloom'], []])
    assert.ok(!presetMatches(night, machines), machines.join());
  assert.deepEqual(savePreset([night], night.name, ['bloom']), [{name:'Night', machines:['bloom']}]);
  // Reading what a browser kept drops what is malformed, repeated or too long.
  assert.deepEqual(readPresets(null), []);
  assert.deepEqual(readPresets('[]'), []);
  assert.deepEqual(readPresets([{name:'b', machines:['moth']}, {name:'B', machines:['bloom']}, {name:'a', machines:['moth']},
    {name:'', machines:['moth']}, {name:'c', machines:[]}, {name:'d', machines:['Moth']}, {name:'e', machines:['moth', 'moth']},
    {name:'f', machines:'moth'}, {name:'x'.repeat(41), machines:['moth']}, {name:3, machines:['moth']}, null, 'g',
    {name:'h', machines:[['moth']]}, {name:'i', machines:['a'.repeat(16)]}]),
    [{name:'a', machines:['moth']}, {name:'b', machines:['moth']}]);
  assert.equal(readPresets(Array.from({length:60}, (_, i) => ({name:'p' + i, machines:['moth']}))).length, 50);
  // Choosing one selects the machines this kit has, in collection order, and names the rest.
  const kit = {machines:[{id:'fm2op'}, {id:'karplus'}, {id:'moth'}]};
  assert.deepEqual(applyPreset(kit, {name:'n', machines:['moth', 'gone', 'fm2op']}), {selected:['fm2op', 'moth'], extensions:[], missing:['gone']});
  assert.deepEqual(applyPreset(kit, {name:'n', machines:['gone']}), {selected:[], extensions:[], missing:['gone']});
});
test('malformed loader records and unsafe ZIP paths are rejected', () => {
  for(const bytes of [new Uint8Array(),new Uint8Array(16),elf()]) assert.throws(()=>readLdr(bytes));
  for(const path of ['../os.ldr','/os.ldr','x/../../y','x\\y']) assert.throws(()=>zipFiles({[path]:new Uint8Array(4)}),/bundle path/);
  const zip=zipFiles({'layout.json':Buffer.from('{}')}); assert.equal(new DataView(zip.buffer).getUint32(0,true),0x04034b50);
});

test('firmware recovery rejects malformed and foreign loader layouts without private inputs', async () => {
  const kit = fixture();
  for (const bytes of [new Uint8Array(), new Uint8Array(16), elf()])
    await assert.rejects(recoverFirmware(kit, bytes));
  // Authored valid FINAL record, not a stock or Open-XY container.
  const final = new Uint8Array(16);
  new DataView(final.buffer).setUint32(0, 0xad008004, true);
  final[2] = final.reduce((a,b) => a ^ b, 0);
  await assert.rejects(recoverFirmware(kit, final), /Only OP–XY OS 1\.2\.1 is supported/);
  kit.machines = Array.from({length:11},(_,i) => machine('m'+i,34+i,82+i));
  await assert.rejects(recoverFirmware(kit, final), /Only OP–XY OS 1\.2\.1 is supported/);
});

test('the release checks the linked machines and each machine alone; every subset only when asked', () => {
  const machines = [machine('a',34,82,'official'), machine('b',35,82,'official'), machine('c',36,82), machine('d',37,82)];
  // Everything fits: the native package links all four.
  assert.deepEqual(checkedSelections(machines), [1n, 2n, 4n, 8n, 15n]);
  // Not all at once: the native package links the official machines.
  assert.deepEqual(checkedSelections(machines, ['a', 'b']), [1n, 2n, 3n, 4n, 8n]);
  // The full sweep adds the official machines' subsets and each other machine beside them.
  assert.deepEqual(checkedSelections(machines, undefined, true), [1n, 2n, 3n, 4n, 7n, 8n, 11n, 15n]);
  assert.deepEqual(checkedSelections(machines, ['a', 'b'], true), [1n, 2n, 3n, 4n, 7n, 8n, 11n]);
  // More machines than a 32-bit mask holds, with official ones past bit 31.
  const many = Array.from({length: 40}, (_, i) => machine('m' + i, 34, 82, i === 33 || i === 39 ? 'official' : undefined));
  const core = (1n << 33n) | (1n << 39n);
  assert.equal(checkedSelections(many, ['m33', 'm39']).length, 40 + 1);
  const selections = checkedSelections(many, ['m33', 'm39'], true);
  assert.ok(selections.includes(core) && selections.includes(1n << 33n) && selections.includes(1n << 39n));
  assert.equal(selections.length, 40 + 1 + 38);
  assert.ok(selections.filter(mask => (mask & core) !== mask && mask !== core && (mask & (mask - 1n))).every(mask => (mask & core) === core));
});


test('players have stable separate types and share the relocated page pool', () => {
  const profile = JSON.parse(readFileSync(new URL('../profiles/opxy-1.2.1.json', import.meta.url), 'utf8'));
  const rules = profile.identities;
  const machines = [['probeplayer', 'player', {player: null, page: null}], ['second', 'player', {player: null, page: null}]];
  const layout = numberLayout(rules, [], null, machines);
  assert.notEqual(layout.probeplayer.player, layout.second.player);
  assert.notEqual(layout.probeplayer.page, layout.second.page);
  assert.deepEqual(numberLayout(rules, [], layout, machines.slice().reverse()), layout);
  assert.deepEqual([...activeServices(profile, [{kind: 'player'}])].sort(), ['octaves', 'players']);
  assert.throws(() => numberLayout(rules, [], {probeplayer: {player: 4, page: 84}}, machines), /cannot use/);
});


test('saved selections retain empty choices and available entries after catalog changes', () => {
  const kit = {profile:{id:'test'}, machines:[{id:'a'}, {id:'b'}, {id:'new'}],
    extensions:[{id:'observer',claims:[]}, {id:'capture',claims:['record_double_tap']}]};
  const saved = {format:'opxy-selection/1',profile:'test',selected:['b','missing','a','a'],extensions:['missing','capture']};
  assert.deepEqual(readSelection(kit,saved), {selected:['a','b'],extensions:['capture']});
  assert.deepEqual(readSelection(kit,{...saved,selected:[],extensions:[]}), {selected:[],extensions:[]});
  for (const invalid of [null, {...saved,profile:'other'}, {...saved,selected:'a'}, {...saved,extensions:[null]}])
    assert.throws(() => readSelection(kit,invalid), /Invalid saved selection/);
});

test('LFO ownership survives the package index and conflicts before install', () => {
  const pkg = id => ({id, name:id, kind:'extension', format:4, interface:'1.9', capabilities:['multi_lfo']});
  const kit = {loader:{interface:'1.9', format:4}, extensions:[{id:'linked', capabilities:['multi_lfo']}],
    packages:{packages:[pkg('first'), pkg('second')]}};
  const linked = {services:new Set(['loadable']), extensions:[]};
  assert.equal(sharedClaim(loadableExtensions(kit)), 'multi_lfo');
  for (const id of ['first', 'second'])
    assert.deepEqual(checkLoadableSelection(kit, linked, [id]).packages.map(p => p.id), [id]);
  assert.throws(() => checkLoadableSelection(kit, linked, ['first', 'second']), /Four LFOs/);
  assert.throws(() => checkLoadableSelection(kit, {...linked, extensions:['linked']}, ['first']), /Four LFOs/);
});

test('packaged extensions are listed apart from the machines and chosen with the files', () => {
  const pkg = (id, kind, title) => ({id, kind, name:id, ...(title ? {title} : {})});
  const kit = {profile:{id:'test'}, machines:[{id:'fx'}], extensions:[{id:'cpu'}],
    packages:{packages:[pkg('capture', 'extension', 'Retrospective capture'), pkg('gem', 'synth'), pkg('tune', 'extension', 'Auto Tune')]}};
  assert.deepEqual(allMachines(kit).map(m => m.id), ['fx', 'gem']);
  assert.deepEqual(loadableExtensions(kit).map(e => [e.id, e.name]), [['tune', 'Auto Tune'], ['capture', 'Retrospective capture']]);
  assert.deepEqual([loadableExtensions(null), loadableExtensions({machines:[]})], [[], []]);
  assert.deepEqual(partitionSelection(kit, ['fx', 'capture', 'gem']), {builtIn:['fx'], loadable:['capture', 'gem']});
  // A preset saved while an extension was a machine chooses its file, and matches the selection with it chosen.
  assert.deepEqual(applyPreset(kit, {name:'n', machines:['gem', 'capture', 'gone']}), {selected:['gem'], extensions:['capture'], missing:['gone']});
  const old = {name:'n', machines:['gem', 'capture']};
  assert.ok(presetMatches(old, ['gem'], ['capture']) && presetMatches({name:'m', machines:['gem']}, ['gem'], ['capture']));
  assert.ok(!presetMatches(old, ['gem']) && !presetMatches(old, ['gem'], ['tune']));
  // Saved while capture was linked into the OS, a selection and a layout choose its file.
  const saved = {format:'opxy-selection/1', profile:'test', selected:['fx', 'tune'], extensions:['cpu', 'capture']};
  assert.deepEqual(readSelection(kit, saved), {selected:['fx', 'capture', 'tune'], extensions:['cpu']});
  const layout = {format:'opxy-layout/1', profile:'test', selected:['fx'], extensions:['capture'], machines:{}};
  assert.deepEqual(readLayout(kit, layout).selected, ['fx', 'capture']);
  assert.equal(readLayout(kit, {...layout, selected:undefined}).selected, null);
});

test('a packaged machine keeps what the catalog says of it: Core or community, tags, CPU and date', () => {
  const source = {repository:'https://github.com/a/b', tag:'v1', commit:'a'.repeat(40), maintainer:'a'};
  const facts = {updated:'2026-03-04', cpu:{peak_percent:9.5}, keywords:['bass']};
  const pkg = (id, more) => ({id, kind:'synth', name:id, ...more});
  const kit = {machines:[], packages:{packages:[pkg('own', {source, origin:'official', ...facts}), pkg('theirs', {source, origin:'catalog'}),
    pkg('older', {source}), pkg('mine', {})]}};
  const [own, ...rest] = allMachines(kit);
  assert.deepEqual([own.origin, ...rest.map(m => m.origin)], ['official', 'catalog', 'catalog', 'personal']);
  assert.deepEqual({updated:own.updated, cpu:own.cpu, keywords:own.keywords}, facts);
  // A first visit has the site's own machines selected, as when they were linked in.
  assert.deepEqual(allMachines(kit).filter(chosenByDefault).map(m => m.id), ['own', 'mine']);
});

test('an opened bundle takes the machines a saved selection holds and those it adds since', () => {
  // A bundle whose release adds 'added' to the three a browser saved its selection with.
  const bundle = ['added', 'first', 'second', 'third'], other = ['elsewhere'];
  const saved = {format:'opxy-selection/1', profile:'test', selected:['core', 'first', 'second', 'third'], extensions:[]};
  // A save from before offered was kept: a bundle it holds machines of takes the rest, one it holds none of nothing.
  assert.deepEqual(bundleSelection(saved, [bundle, other]), bundle);
  assert.deepEqual(bundleSelection({...saved, selected:['core']}, [bundle]), []);
  // With offered kept: a machine new since joins, one offered and left unselected stays so.
  const offered = offeredMachines(null, [bundle.slice(1)]);
  assert.deepEqual(bundleSelection({...saved, offered}, [bundle]), bundle);
  assert.deepEqual(bundleSelection({...saved, selected:['first'], offered}, [bundle]), ['added', 'first']);
  assert.deepEqual(bundleSelection({...saved, selected:['core'], offered}, [bundle]), []);
  // No save, as in a fresh browser: an unlock selects none of a bundle's machines.
  assert.deepEqual(bundleSelection(null, [bundle, other]), []);
  // Offered carries what was offered before, whatever is unlocked now.
  assert.deepEqual(offeredMachines({offered:['gone', 3]}, [['first']]), ['gone', 'first']);
});

test('new extension conflicts preserve saved machines and remain visible until resolved', () => {
  const kit = {profile:{id:'test'}, machines:[{id:'kept'}], extensions:[
    {id:'first',claims:['record_double_tap']}, {id:'second',claims:['record_double_tap']},
    {id:'third',claims:['record_double_tap']}]};
  const saved = {format:'opxy-selection/1',profile:'test',selected:['kept'],extensions:['third','second','first']};
  const restored = readSelection(kit,saved);
  assert.deepEqual(restored, {selected:['kept'],extensions:['first','second','third']});
  assert.throws(() => extensionSelection(kit,restored.extensions), /record double tap/);
  assert.deepEqual(readSelection(kit,{...saved,...restored}),restored);
  assert.deepEqual(extensionSelection(kit,['first']),['first']);
});

test("a kit's keys, models and header read as the device's adapter reads them", () => {
  assert.deepEqual([KIT_KEYS[0], KIT_KEYS.at(-1), KIT_KEYS.length], [53, 76, 24]);
  // Stored 0..127, played as Q31: 127 is full scale.
  assert.deepEqual([0, 1, 64, 126, 127].map(kitWord), [0, 0x1000000, 0x40000000, 0x7e000000, 0x7fffffff]);
  const kit = {models:33, padMix:true, groups:[{label:'TRX', count:13}, {label:'EFM', count:8}, {label:'P-I', count:9}, {label:'GND', count:3}]};
  assert.deepEqual([0, 12, 13, 20, 21, 32].map(model => kitChoices(kit, model, 2)),
    [[0, 0, 2, 0], [0, 12, 2, 0], [1, 0, 2, 0], [1, 7, 2, 0], [2, 0, 2, 0], [3, 2, 2, 0]]);
  assert.deepEqual(kitGroup(kit, 30), {group:3, place:0, label:'GND'});
  assert.deepEqual(kitChoices({models:12}, 7), [7, 0, 0, 0]);
  // The drum-kit controls (SDK 1.23): a key not set up reads 0 dB (30) and no random; with
  // groups the volume takes the choke group's place.
  assert.deepEqual(kitChoices({models:12, padVolume:true, padRandom:true}, 7, 2), [7, 2, 30, 0]);
  assert.deepEqual(kitChoices({models:5, padVolume:true, groups:[{label:'A', count:2}, {label:'B', count:3}]}, 3, 1),
    [1, 1, 30, 0]);
  assert.deepEqual([kitSelectedKey({models:2, selectedKey:true}, 76), kitSelectedKey({models:2}, 76)], [23, 0]);
  assert.equal(kitGroup({models:12}, 7).label, '');
  assert.deepEqual(kitMix(kit), {pan:0, level:0, pad:[0, 0, 0, 0]});
  assert.deepEqual(kitMix({models:12}), {pan:0, level:0});
  const memory = {buffer:new ArrayBuffer(256)}, bytes = new Uint8Array(memory.buffer);
  bytes.set(new TextEncoder().encode('BD\0PTCH\0'), 100);
  const api = {memory, opxy_drum_defaults:key => { bytes.set([key - 53, 200, 127, 0, 1, 2, 3, 4, 5], 8); return 8; },
    opxy_drum_model_name:() => 100, opxy_drum_label:(model, slot) => slot === 0 ? 103 : slot === 1 ? 0 : 102, opxy_drum_count:() => 9};
  assert.deepEqual(kitKey(api, kit, 55), {key:55, model:2, controls:[127, 127, 0, 1, 2, 3, 4, 5], choke:0});
  // A model beyond the kit reads as its first.
  assert.equal(kitKey(api, kit, 76).model, 23);
  assert.equal(kitKey(api, {models:20}, 76).model, 0);
  assert.throws(() => kitKey(api, kit, 52), /Invalid kit key/);
  // Eight slots at most; a null or empty label is an unused slot.
  const names = kitModel(api, kit, 0);
  assert.deepEqual(names, {name:'BD', labels:['PTCH', '', '', '', '', '', '', ''], used:[true, false, false, false, false, false, false, false]});
  assert.throws(() => kitModel(api, kit, 33), /Invalid kit model/);
  assert.deepEqual(kitHeader(names, [9, 8, 7, 6, 5, 4, 3, 2], [0, 1, 6, 3]), [['PTCH', '', '', ''], ['9', '', '', '']]);
  // Unterminated or out-of-range text fails closed.
  bytes.fill(65, 200);
  assert.throws(() => kitModel({...api, opxy_drum_model_name:() => 200}, kit, 0), /Unterminated kit text/);
  assert.throws(() => kitModel({...api, opxy_drum_model_name:() => 4096}, kit, 0), /Invalid kit text/);
});

test("the on-chip loader's kit data is read by own key, so a machine ID like constructor finds nothing inherited", () => {
  const l2 = JSON.parse('{"plans":{"a":{"owner":"a"}},"left":{"b":"no audio entry found"},"verdicts":{}}');
  for (const id of ['constructor', 'toString', '__proto__', 'hasOwnProperty'])
    assert.deepEqual(l2Lookup(l2, id), {plan: undefined, listed: false, reason: undefined}, id);
  assert.deepEqual(l2Lookup(l2, 'a'), {plan: {owner: 'a'}, listed: false, reason: undefined});
  assert.deepEqual(l2Lookup(l2, 'b'), {plan: undefined, listed: true, reason: 'no audio entry found'});
  const own = JSON.parse('{"plans":{"constructor":{"owner":"constructor"}},"left":{},"verdicts":{}}');
  assert.deepEqual(l2Lookup(own, 'constructor').plan, {owner: 'constructor'});
});

function audioFixture() {
  // The SDK's cold code comes first in the kit's order; machine a's render (its vtable's audio slot) after it.
  // hot_code at 1 puts a's render first (audioSections), in both of the loader's links, and the loader's blob for a
  // names the render where that placed link put it (tooling/native.py l2_loader_step with the placed script).
  const k = fixture();
  const cold = {...readObject(elf('sdk_cold')), name: 'sdk/cold.o', owner: null};
  cold.sections[1] = {...cold.sections[1], data: new Uint8Array(64), size: 64};
  // a's own cold function comes before its render in its object, as a section of its own.
  const text = (index, name, size) => ({index, name, group: 'text', type: 1, flags: 6, alignment: 4, size,
    data: Uint8Array.from({length: size}, (_, i) => [0, 96, 16, 0][i % 4])});
  const data = (index, name, size) => ({index, name, group: 'data', type: 1, flags: 3, alignment: 4, size, data: new Uint8Array(size)});
  const render = {name: 'a/voice.o', owner: 'a', sections: [{index: 0, name: '', size: 0}, text(1, '.text.a_cold', 32),
    text(2, '.text.a_render', 4), data(3, '.data', 12), data(4, '.data.number', 4)],
  symbols: [{name: '', value: 0, size: 0, binding: 0, type: 0, section: 0},
    {name: 'a_render', value: 0, size: 4, binding: 1, type: 2, section: 2},
    {name: '_a_vtable', value: 0, size: 12, binding: 1, type: 1, section: 3},
    {name: 'a_number', value: 0, size: 4, binding: 1, type: 1, section: 4},
    {name: 'a_cold', value: 0, size: 32, binding: 1, type: 2, section: 1}],
  relocations: [{section: 3, offset: 8, type: 18, symbol: 1, addend: 0}]};
  k.objects = [cold, render];
  return k;
}

test('recovery considers a hot link even when the placement step left out the move', () => {
  const kit = audioFixture();
  kit.extensions = [{id: 'cpu', claims: [], actions: [], linked: false, capabilities: ['hot_code']}];
  kit.hotCode = {};
  assert.deepEqual(recoverySteps(kit, ['cpu'], false), [{hot_code: 0}, {hot_code: 1}]);
  assert.deepEqual(recoverySteps(kit, ['cpu'], true), [{hot_code: 1}]);
  assert.deepEqual(recoverySteps(kit, [], false), [{}]);
  assert.deepEqual(recoverySteps(kit, [], true), []);
  delete kit.hotCode;
  assert.deepEqual(recoverySteps(kit, ['cpu'], false), [{}]);
});

test('with hot code and on-chip L2 both on, the audio code is placed first and the loader finalizes from that link', () => {
  const k = audioFixture();
  k.extensions = [{id: 'cpu', claims: [], actions: [], linked: false, capabilities: ['hot_code', 'l2_loader'],
    settings: {hot_code: {value: 0}, l2_loader: {value: 0}}}];
  k.switches = ['l2_loader'];
  k.l2 = {left: {}, verdicts: {}, plans: {a: {cls: 0, code: [['a/voice.o', '.text.a_render']], number: 'a_number',
    owner: 'a', slots: [8], tables: [], vtable: ['a/voice.o', '.data', 0, '_a_vtable']}}};
  const link = (hot, l2) => linkKit(k, ['a'], null, ['cpu'], {hot_code: hot, l2_loader: l2});
  const base = k.profile.module_base;
  const off = link(0, 0), placed = link(1, 0), loader = link(0, 1), both = link(1, 1);
  assert.equal(off.globals.get('a_render'), base + 96);
  assert.equal(loader.globals.get('a_render'), base + 96);
  assert.equal(placed.globals.get('a_render'), base);
  assert.equal(both.globals.get('a_render'), base);
  assert.deepEqual(both.codePlacement.order, [['a/voice.o', '.text.a_render']]);
  assert.equal(loader.codePlacement, undefined);
  // The blob copies the render from where each link put it, and the vtable word it repoints names that address.
  for (const [linked, at] of [[loader, base + 96], [both, base]]) {
    assert.equal(linked.l2.blobs.length, 1);
    assert.deepEqual(linked.l2.blobs[0].segments[0].slice(0, 2), [at, 4]);
    assert.equal(linked.l2.blobs[0].entries[0][1], at);
  }
  // Code and data stand where the placed link alone put them; only the records follow.
  assert.deepEqual(both.module.slice(0, 100), placed.module.slice(0, 100));
});

test('machine capacity includes the moved log ring and aligned Drumline copy before generation', () => {
  const k = audioFixture();
  k.extensions = [{id: 'cpu', claims: [], actions: [], linked: false, capabilities: ['hot_code', 'l2_loader']}];
  k.hotCode = {regions: []};
  k.switches = ['l2_loader'];
  k.l2 = {left: {a: 'no plan'}};
  k.tailClaims = {l2_loader: [[0x8d4bc354, 0x8d4cc354]]};
  const link = (kit, settings) => linkKit(kit, ['a'], null, ['cpu'], settings);
  const state = {index: 1, name: '.bss', group: 'bss', type: 8, alignment: 4, size: 0, data: new Uint8Array()};
  k.objects.push({name: 'state.o', owner: 'a', symbols: [], relocations: [], sections: [state]});
  const limit = 0x8d4b9340 - k.profile.module_base;
  state.size = limit - link(k).sizes.allocated;
  assert.equal(link(k).sizes.available, 0);
  for (const over of [1, 1928, moduleBytes(k.profile) - limit + 1]) {
    state.size += over;
    assert.throws(() => link(k), error => error.capacity && error.sizes.limit === limit &&
      error.sizes.over === over);
    state.size -= over;
  }
  state.size += 1928;
  assert.ok(link(k, {hot_code: 0}).sizes.available > 0);
  assert.ok(link(k, {l2_loader: 0}).sizes.available > 0);
  assert.equal(linkKit(k, ['a']).sizes.limit, moduleBytes(k.profile));
  const expanded = memoryKit(k, true);
  assert.equal(link(expanded).sizes.limit, 0x8d4b9340 - expanded.profile.module_base);
});

test("l2_wide at 1 links the kit's wide loader unit in place of its own and records the second range; at 0 nothing changes", () => {
  // The kit's loader unit (service l2_loader) and the one a native build with l2_wide compiles (kit.switchUnits,
  // tooling/browser_kit.py export), told apart by the symbol each defines.
  const k = fixture();
  const render = {name: 'a/voice.o', owner: 'a', sections: [{index: 0, name: '', size: 0},
    {index: 1, name: '.text.a_render', group: 'text', type: 1, flags: 6, alignment: 4, size: 4, data: new Uint8Array([0, 0, 0, 0])},
    {index: 2, name: '.data', group: 'data', type: 1, flags: 3, alignment: 4, size: 12, data: new Uint8Array(12)},
    {index: 3, name: '.data.number', group: 'data', type: 1, flags: 3, alignment: 4, size: 4, data: new Uint8Array(4)}],
  symbols: [{name: '', value: 0, size: 0, binding: 0, type: 0, section: 0},
    {name: 'a_render', value: 0, size: 4, binding: 1, type: 2, section: 1},
    {name: '_a_vtable', value: 0, size: 12, binding: 1, type: 1, section: 2},
    {name: 'a_number', value: 0, size: 4, binding: 1, type: 1, section: 3}],
  relocations: [{section: 2, offset: 8, type: 18, symbol: 1, addend: 0}]};
  const unit = symbol => ({...readObject(elf(symbol)), name: 'sdk/l2_loader.o', owner: null, service: 'l2_loader'});
  k.objects = [render, unit('loader_own')];
  k.extensions = [{id: 'cpu', claims: [], actions: [], linked: false, capabilities: ['l2_loader', 'l2_wide'],
    settings: {l2_loader: {value: 0}, l2_wide: {value: 0}}}];
  k.switches = ['l2_loader', 'l2_wide'];
  k.l2 = {left: {}, verdicts: {}, plans: {a: {cls: 0, code: [['a/voice.o', '.text.a_render']], number: 'a_number',
    owner: 'a', slots: [8], tables: [], vtable: ['a/voice.o', '.data', 0, '_a_vtable']}}};
  const without = {...k};
  k.switchUnits = {l2_wide: [unit('loader_wide')]};
  const link = (kit, loader, wide) => linkKit(kit, ['a'], null, ['cpu'], {l2_loader: loader, l2_wide: wide});
  const words = linked => {
    const at = linked.l2.records - k.profile.module_base, d = new DataView(linked.module.buffer, linked.module.byteOffset);
    return Array.from({length: 5}, (_, n) => d.getUint32(at + 4 * n, true));
  };
  // At 0 the kit's own unit and one range, exactly as a kit without the wide unit links.
  for (const loader of [0, 1]) {
    const off = link(k, loader, 0);
    assert.deepEqual(off.module, link(without, loader, 0).module);
    assert.ok(!off.globals.has('loader_wide') && off.globals.has('loader_own') === Boolean(loader));
    assert.ok(!off.services.has('l2_wide'));
  }
  assert.deepEqual(words(link(k, 1, 0)).slice(0, 3), [1, 0x08025000, 0x08034c00 - 0x08025000]);
  // At 1 the wide unit, the records' second range and the page-table edits' service.
  const wide = link(k, 1, 1);
  assert.ok(wide.globals.has('loader_wide') && !wide.globals.has('loader_own') && wide.services.has('l2_wide'));
  assert.deepEqual(words(wide), [1, 0x08025000, 0x08034c00 - 0x08025000, 0x08040000, 0x40000]);
  assert.equal(wide.l2.blobs.length, 1);
  // The records object as a relocatable file for the GNU ld reference link: the same section bytes and table symbol.
  const records = wide.objects.at(-1), elfRecords = readObject(records.elf);
  assert.equal(records.name, 'sdk/l2_loader_records.o');
  assert.deepEqual(elfRecords.sections.filter(x => x.group).map(x => [x.name, x.group, x.flags, x.alignment, [...x.data]]),
    records.sections.filter(x => x.group).map(x => [x.name, x.group, x.flags, x.alignment, [...x.data]]));
  assert.deepEqual(elfRecords.symbols.filter(x => x.binding === 1).map(x => [x.name, x.value, x.size, x.type, x.section]),
    [['sdk_l2_table', 0, records.sections[1].size, 1, 1]]);
  assert.deepEqual(elfRecords.relocations, []);
  // Without the loader it would edit stock's page tables for nothing; a kit without the wide unit cannot build it.
  assert.throws(() => link(k, 0, 1), /needs On-chip L2/);
  assert.throws(() => link(without, 1, 1), /Export it again/);
});

test('a machine is named to people by its title, else its name, and by both title and ID where the ID matters', async () => {
  assert.equal(machineTitle({id:'pad', name:'pad1', title:'Pad One'}), 'Pad One');
  assert.equal(machineTitle({id:'pad', name:'pad1'}), 'pad1');
  assert.equal(machineTitle({id:'pad'}), 'pad');
  assert.equal(machineLabel({id:'pad', name:'pad1', title:'Pad One'}), 'Pad One (pad)');
  assert.equal(machineLabel({id:'pad', name:'pad'}), 'pad');
  // An error that needs the exact ID names the machine by both.
  const k=fixture(); k.format='opxy-browser-kit/1'; k.profileSource=profileBytes.toString('base64');
  k.objects=[]; k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg',import.meta.url),'utf8');
  k.machines[0].title = 'Alpha Synth'; k.fixed={a:{engine:35,page:83}};
  await assert.rejects(openKit(k), /^Error: Fixed machine numbers differ: Alpha Synth \(a\)$/);
  // So does a layout conflict; a machine without a title, or one not in the kit, keeps its ID alone.
  const n=fixture(); n.machines.push({...machine('b',null,null,'personal'),title:'Bee Pad'},machine('c',null,null,'personal'));
  assert.throws(() => assignNumbers(n,['b','c'],{b:{engine:80,page:100},c:{engine:80,page:101}}),
    /^Error: c and Bee Pad \(b\) both hold engine 80 in this layout$/);
  // So do a missing method table and an audio slot that is not a relocated word.
  const pad={id:'pad',prefix:'pad',kind:'synth',title:'Pad One'};
  assert.throws(() => audioSections([], [pad]), /^Error: No method table for Pad One \(pad\)$/);
  const table={symbols:[{name:'_pad_vtable',binding:1,section:1,value:0}],relocations:[]};
  assert.throws(() => audioSections([table], [pad]), /^Error: Pad One \(pad\): an audio slot is not a relocated word$/);
});

test('cards say New or Updated for two weeks after a release this browser had not seen', () => {
  const release = c => ({repository:'https://github.com/a/b', tag:'v1', commit:c.repeat(40), maintainer:'a'});
  const day = 24 * 60 * 60 * 1000;
  const machines = [{id:'synth', source:release('1')}, {id:'pack'}];
  // The first visit marks nothing; nor does anything stored that isn't this format.
  for (const stored of [null, {}, {format:'other', machines:{}}, 'x']) assert.deepEqual([...machineNews(machines, stored, 0).news], []);
  let {seen} = machineNews(machines, null, 0);
  // Unchanged: nothing.
  assert.deepEqual([...machineNews(machines, seen, day).news], []);
  // A new release of a listed machine, and a machine never seen.
  const later = [{id:'synth', source:release('2')}, {id:'pack'}, {id:'fresh'}];
  ({seen} = machineNews(later, seen, 10 * day));
  assert.deepEqual([...machineNews(later, seen, 11 * day).news], [['synth', 'updated'], ['fresh', 'new']]);
  // Two weeks after it was first seen so, a tag goes.
  assert.deepEqual([...machineNews(later, seen, 24 * day - 1).news].length, 2);
  assert.deepEqual([...machineNews(later, seen, 24 * day).news], []);
  // A machine updated while still new stays New; one without a release (a bundle's) is never Updated.
  ({seen} = machineNews([{id:'fresh', source:release('3')}, {id:'pack'}], seen, 12 * day));
  assert.deepEqual([...machineNews([{id:'fresh', source:release('3')}, {id:'pack'}], seen, 13 * day).news], [['fresh', 'new']]);
  // A machine missing from a visit (a locked bundle's) is remembered, so it isn't New when it is back.
  ({seen} = machineNews([{id:'synth', source:release('2')}], seen, 30 * day));
  assert.deepEqual([...machineNews(later, seen, 31 * day).news], []);
  // Malformed records are dropped and the memory is bounded, the oldest going first.
  const crowd = Array.from({length: NEWS_LIMIT + 5}, (_, i) => ({id: 'm' + i}));
  const kept = machineNews(crowd, {format:'opxy-seen/1', machines:{bad:{at:'x'}, 'Not an id':{release:null, at:0, status:'new'}}}, 0).seen;
  assert.equal(Object.keys(kept.machines).length, NEWS_LIMIT);
  assert.ok(!('bad' in kept.machines) && !('Not an id' in kept.machines));
});

test('recovery rebuilds an OS with or without a grayscale design\'s own units and says which look it was built in', async () => {
  const {kit, stock} = await profilingFixture();
  const code = elf(); code.set([0, 0, 16, 0], 52);  // the design's own unit: other code under the same name
  kit.machines[0] = {...kit.machines[0], artwork:'<g/>', grayscaleArtwork:'<g/>', grayscaleCode:true};
  kit.graphicsObjects = {grayscale:[{...readObject(code), name:'a.o', owner:'a', path:'graphics/grayscale/a.o'}]};
  const grey = graphicsKit(kit, {graphics:'grayscale'});
  assert.notDeepEqual(linkKit(grey, ['a']).module, linkKit(kit, ['a']).module);
  for (const [built, graphics] of [[kit, 'colorful'], [grey, 'grayscale']]) {
    const image = await patchFirmware(built, linkKit(built, ['a']), stock, {profiling:false});
    const recovered = await recoverFirmware(kit, image);
    assert.deepEqual(recovered, {stock, selected:['a'], extensions:[], memory:'standard', graphics:{a:graphics}});
    // The builder's choices follow, whatever they were, so the next build is this OS.
    for (const before of ['colorful', 'grayscale']) {
      const configuration = createGraphicsConfiguration();
      configuration.setAll(kit.machines, before);
      configuration.recovered(kit.machines, recovered.graphics);
      assert.equal(configuration.modeFor(kit.machines[0]), graphics);
      assert.deepEqual(linkKit(graphicsKit(kit, configuration.settings(kit.machines)), ['a']).module, linkKit(built, ['a']).module);
    }
  }
  // A kit with no design units in the selection says nothing of its look.
  const plain = {...kit, graphicsObjects:undefined};
  const image = await patchFirmware(plain, linkKit(plain, ['a']), stock, {profiling:false});
  assert.equal('graphics' in await recoverFirmware(plain, image), false);
});

test('recovery finds each mix of looks, and sets only the design machines\' choices', async () => {
  // Two machines whose designs carry their own units, and one without a design. With code recovery can find in the
  // module, each design machine's look is read from it, whatever the mix; with code too small to find, only the
  // search of every selection is left, which tries all-colour and all-grey only.
  for (const findable of [true, false]) {
    const {kit, stock} = await profilingFixture(256);
    const unit = (symbol, seed) => {
      if (findable) return readObject(elfCode(symbol, seededCode(seed)));
      const code = elf(symbol); code.set([0, 0, seed, 0], 52); return readObject(code);
    };
    kit.machines = [{...kit.machines[0], artwork:'<g/>', grayscaleArtwork:'<g/>', grayscaleCode:true},
      {...machine('b', 35, 83), artwork:'<g/>', grayscaleArtwork:'<g/>', grayscaleCode:true}, {...machine('c', 36, 84), artwork:'<g/>'}];
    kit.fixed = {a:{engine:34, page:82}, b:{engine:35, page:83}, c:{engine:36, page:84}};
    kit.objects = [{...unit('entry', 7), name:'a.o', owner:'a'}, {...unit('bentry', 8), name:'b.o', owner:'b'},
      {...unit('centry', 9), name:'c.o', owner:'c'}];
    kit.graphicsObjects = {grayscale:[{...unit('entry', 16), name:'a.o', owner:'a', path:'graphics/grayscale/a.o'},
      {...unit('bentry', 24), name:'b.o', owner:'b', path:'graphics/grayscale/b.o'}]};
    const selected = ['a', 'b', 'c'];
    for (const looks of [{a:'colorful', b:'colorful'}, {a:'grayscale', b:'grayscale'}, {a:'grayscale', b:'colorful'}, {a:'colorful', b:'grayscale'}]) {
      const built = graphicsKit(kit, {graphics:'colorful', graphicsOverrides:looks});
      const image = await patchFirmware(built, linkKit(built, selected), stock, {profiling:false});
      const recovered = await recoverFirmware(kit, image);
      if (!findable && looks.a !== looks.b) {
        assert.deepEqual([recovered.selected, recovered.earlier, 'looksUnmatched' in recovered], [null, true, false]);
        continue;
      }
      assert.deepEqual([recovered.selected, recovered.graphics], [selected, looks], JSON.stringify({findable, looks}));
      // Only the design machines follow; the switch for all and the other machine's choice stay.
      const configuration = createGraphicsConfiguration();
      configuration.setAll(kit.machines, 'grayscale');
      configuration.setMachine(kit.machines[2], 'colorful');
      configuration.recovered(kit.machines, recovered.graphics);
      assert.deepEqual(kit.machines.map(m => configuration.modeFor(m)), [looks.a, looks.b, 'colorful']);
      assert.equal(configuration.settings(kit.machines).graphics, 'grayscale');
      assert.deepEqual(linkKit(graphicsKit(kit, configuration.settings(kit.machines)), selected).module, linkKit(built, selected).module);
    }
  }
});

test('recovery finds a grey OS in a kit too large to search whose design replaces the largest code', async () => {
  // More than RECOVERABLE_MACHINES machines: only machines whose code the module holds are tried, which must
  // include the code of a design's own units (here the unit holding its machine's largest code).
  const {kit, stock} = await profilingFixture(256);
  const ids = Array.from({length: 12}, (_, i) => 'm' + i);
  kit.machines = ids.map((id, i) => machine(id, 34 + i, 82 + i));
  kit.machines[0] = {...kit.machines[0], artwork:'<g/>', grayscaleArtwork:'<g/>', grayscaleCode:true};
  kit.fixed = Object.fromEntries(kit.machines.map((m, i) => [m.id, {engine:34 + i, page:82 + i}]));
  kit.objects = ids.map((id, i) => ({...readObject(elfCode(i ? 'sym' + i : 'entry', seededCode(i + 1))), name:id + '.o', owner:id}));
  kit.graphicsObjects = {grayscale:[{...readObject(elfCode('entry', seededCode(99))), name:'m0.o', owner:'m0', path:'graphics/grayscale/m0.o'}]};
  for (const graphics of ['colorful', 'grayscale']) {
    const built = graphicsKit(kit, {graphics});
    const image = await patchFirmware(built, linkKit(built, ['m0']), stock, {profiling:false});
    const recovered = await recoverFirmware(kit, image);
    assert.deepEqual([recovered.selected, recovered.graphics], [['m0'], {m0:graphics}]);
  }
});

test('recovery reads each design machine\'s look from the module, and mixes only those it cannot tell', () => {
  const unit = (symbol, seed) => readObject(elfCode(symbol, seededCode(seed)));
  const ids = ['a', 'b', 'c', 'd', 'e'];
  const kit = {machines: ids.map((id, i) => ({...machine(id, 34 + i, 82 + i), grayscaleCode: true})),
    objects: ids.map((id, i) => ({...unit('s' + id, 8 + i), name: id + '.o', owner: id})),
    graphicsObjects: {grayscale: ids.map((id, i) => ({...unit('s' + id, 40 + i), name: id + '.o', owner: id}))}};
  const mixes = n => recoveryLooks(kit, ids.slice(0, n));
  // Without a module to read, every mix up to RECOVERABLE_LOOK_OWNERS machines, none first and all second.
  assert.equal(RECOVERABLE_LOOK_OWNERS, 4);
  for (const n of [1, 2, 4]) assert.deepEqual([mixes(n).looks.length, mixes(n).unmixed], [2 ** n, false]);
  assert.deepEqual(mixes(2).looks.slice(0, 2).map(o => o.graphicsOverrides), [{a: 'colorful', b: 'colorful'}, {a: 'grayscale', b: 'grayscale'}]);
  // Beyond, none and all only, and said so (recoverFirmware's looksUnmatched).
  assert.deepEqual([mixes(5).looks.length, mixes(5).unmixed], [2, true]);
  // A module holding a's grey code and b's own: one look, read from it; c stays open.
  const text = o => o.sections.find(s => s.group === 'text').data;
  const payload = new Uint8Array([...text(kit.graphicsObjects.grayscale[0]), ...text(kit.objects[1]), 0, 0]);
  const read = recoveryLooks(kit, ['a', 'b', 'c'], payload);
  assert.deepEqual(read.looks.map(o => o.graphicsOverrides), [{a: 'grayscale', b: 'colorful', c: 'colorful'}, {a: 'grayscale', b: 'colorful', c: 'grayscale'}]);
});

test('recovery says a mix of more than four design machines\' looks could not be matched', async () => {
  // Five machines, each found in the module by a large unit both looks share, and with a small design unit whose
  // code says nothing of its look: more open looks than are mixed.
  const {kit, stock} = await profilingFixture(512);
  const ids = ['a', 'b', 'c', 'd', 'e'];
  const small = (symbol, last) => { const code = elf(symbol); code.set([0, 0, last, 0], 52); return readObject(code); };
  kit.machines = ids.map((id, i) => ({...machine(id, 34 + i, 82 + i), artwork:'<g/>', grayscaleArtwork:'<g/>', grayscaleCode:true}));
  kit.fixed = Object.fromEntries(ids.map((id, i) => [id, {engine:34 + i, page:82 + i}]));
  kit.objects = ids.flatMap((id, i) => [{...readObject(elfCode(i ? 'big' + id : 'entry', seededCode(i + 1))), name:id + '/big.o', owner:id},
    {...small('small' + id, 8 + i), name:id + '/small.o', owner:id}]);
  kit.graphicsObjects = {grayscale: ids.map((id, i) => ({...small('small' + id, 40 + i), name:id + '/small.o', owner:id,
    path:'graphics/grayscale/' + id + '/small.o'}))};
  const uniform = graphicsKit(kit, {graphics:'grayscale'});
  const image = look => patchFirmware(look, linkKit(look, ids), stock, {profiling:false});
  assert.deepEqual((await recoverFirmware(kit, await image(uniform))).graphics, Object.fromEntries(ids.map(id => [id, 'grayscale'])));
  const mixed = graphicsKit(kit, {graphics:'colorful', graphicsOverrides:{a:'grayscale'}});
  const recovered = await recoverFirmware(kit, await image(mixed));
  assert.deepEqual([recovered.selected, recovered.earlier, recovered.looksUnmatched], [null, true, true]);
});

test('loader base links empty and built-in selections, installs nothing below content/ for the loader, and validates loadable synth plans', async () => {
  const {kit, stock} = await profilingFixture();
  const room = 16384;
  new DataView(stock.buffer).setUint32(64 + 8, room, true);
  stock[64 + 2] = 0; stock[64 + 2] = stock.subarray(64, 80).reduce((a, b) => a ^ b, 0);
  kit.profile.stock_sha256 = await sha256(stock);
  kit.profile.reserved_bytes = room;
  kit.profile.heap_fill_bytes = room;
  const genericSvg = '<svg xmlns="http://www.w3.org/2000/svg"><text id="xymod_name">-</text></svg>\n';
  const genericHash = await sha256(new TextEncoder().encode(genericSvg));
  const catalog = new TextEncoder().encode('{"engine_types":[],"fx_types":[],"seq_types":[]}');
  kit.profile.stock_catalog_sha256 = await sha256(catalog);
  kit.profile.stock_catalog_inserts = {engine_types: 17, fx_types: 31, seq_types: 46};
  kit.profile.services = {
    ...kit.profile.services,
    loadable: ['loadable'],
    audio_tick: ['loadable', 'l2_loader'],
    control: ['trackControl'],
    aux: ['auxTrack'],
    aux_menu: ['auxTrack'],
    drums: ['drum', 'synthShift'],
    drum_locks: ['synthShift'],
    step_pass: ['synthShift'],
    synth_shift: ['synthShift'],
    players: ['player'],
  };
  kit.machines = [
    {id:'probefx', prefix:'probefx', name:'FX', kind:'effect', catalog:',{"type":"fx","id":25,"default_params":[0,0,0,0,0,0,0,0]}', identity:{effect:25, page:120}, origin:'personal'},
    {id:'customsynth', prefix:'customsynth', name:'Custom', kind:'synth', catalog:',{"type":"custom","default_params":[0,0,0,0,0,0,0,0]}', identity:{engine:90, page:121}, origin:'personal'},
  ];
  kit.objects = [
    {...readObject(elf(['probefx_record', 'probefx_entry'])), name:'probefx/fx.o', owner:'probefx'},
    {...readObject(elf(['customsynth_record', 'customsynth_entry'])), name:'customsynth/voice.o', owner:'customsynth'},
    {...readObject(elf(['entry', 'kit_absent', '_memset', '_opxy_synth_shift'], ['sdk_machine_record_count'])), name:'sdk/startup.o', owner:null},
    {...readObject(elf(['_sdk_control_display'])), name:'sdk/track_control.o', owner:null, service:'control'},
    {...readObject(elf(['sdk_loader_event', 'sdk_muldi3'], ['sdk_loader_l2', 'sdk_loader_exports', 'sdk_loader_capabilities'])),
      name:'sdk/loadable.o', owner:null, service:'loadable'},
  ];
  kit.loader = {
    interface: '1.0', abi: [1, 0], format: 4, device: 'op-xy', os: '1.2.1',
    slots: 144, rowBytes: 172, companionBytes: 16, asset: 'xymod.svg',
    genericPage: genericSvg, genericPageSha256: genericHash,
    capabilities: ['memory.voices', 'memory.shared'],
    exports: [
      {name: '_memset', symbol: '_memset'},
      {name: '_sdk_control_display', symbol: '_sdk_control_display', service: 'control'},
      {name: '_opxy_synth_shift', symbol: '_opxy_synth_shift'},
    ],
  };
  const pkgA = await makeXymod({id:'additive', name:'Additive'});
  const pkgB = await makeXymod({id:'gem', name:'Gem'});
  const pkgNew = await makeXymod({id:'newabi', name:'New', iface:'1.1'});
  const pkgConductor = await makeXymod({id:'conductor', name:'Conductor'});
  const pkgNexus = await makeXymod({id:'nexus', name:'Nexus'});
  const pkgSomeday = await makeXymod({id:'someday', name:'Someday', needs:['content.someday']});
  kit.packages = {
    schema: 'open-xy.catalog-packages', schema_version: 1, device: 'op-xy', format: 4, interface: '1.0',
    imports: {'open-xy': '1.0'},
    packages: [pkgA.pkg, pkgB.pkg, pkgNew.pkg, pkgConductor.pkg, pkgNexus.pkg, pkgSomeday.pkg],
  };
  // Empty loader base (0 built-ins) links loadable + catalog synth services, installs only stock's catalog below
  // content/ (the generic page's artwork is the base's own), and recovers.
  const empty = linkKit(kit, []);
  for (const s of ['loadable', 'audio_tick', 'control', 'aux', 'aux_menu', 'drums', 'drum_locks', 'step_pass', 'synth_shift']) {
    assert.ok(empty.services.has(s), `missing loader-base service ${s}`);
  }
  assert.ok(empty.objects.some(o => o.name === LOADER_RECORDS_OBJECT));
  assert.deepEqual(empty.loader.exports, ['_memset', '_sdk_control_display', '_opxy_synth_shift']);
  const emptyAssets = await buildAssets(kit, [], catalog, empty.numbers);
  assert.deepEqual(Object.keys(emptyAssets), ['content/op1_factory.json']);
  assert.deepEqual(emptyAssets['content/op1_factory.json'], catalog);
  const emptyOs = await patchFirmware(kit, empty, stock);
  assert.deepEqual((await recoverFirmware(kit, emptyOs)).selected, []);

  // Loadable synth selections (including aux/control and Shift-row synths) contribute zero objects to os.ldr.
  const artifacts = {'additive.xymod': pkgA.bytes, 'gem.xymod': pkgB.bytes, 'conductor.xymod': pkgConductor.bytes, 'nexus.xymod': pkgNexus.bytes};
  const plan0 = await planLoadableBuild(kit, {selection:['probefx'], loadable:[], artifacts});
  const planA = await planLoadableBuild(kit, {selection:['probefx'], loadable:['additive', 'conductor', 'nexus'], artifacts});
  const planB = await planLoadableBuild(kit, {selection:['probefx'], loadable:['gem'], artifacts});
  assert.deepEqual(plan0.linked.module, planA.linked.module);
  assert.deepEqual(plan0.linked.module, planB.linked.module);
  assert.deepEqual(await patchFirmware(kit, plan0.linked, stock), await patchFirmware(kit, planA.linked, stock));
  assert.deepEqual(await patchFirmware(kit, plan0.linked, stock), await patchFirmware(kit, planB.linked, stock));
  assert.deepEqual(planA.packages.map(p => p.id), ['additive', 'conductor', 'nexus']);
  assert.deepEqual(planB.packages.map(p => p.id), ['gem']);

  // Existing compiled-in path still links local/custom synths not in kit.packages.
  const custom = linkKit(kit, ['probefx', 'customsynth']);
  assert.ok(custom.globals.has('customsynth_entry'));

  // Missing package, missing artifact, an interface above the base's, and unmet needs are rejected.
  await assert.rejects(validateLoadableSelection(kit, plan0.linked, ['missing']), /missing from this kit/);
  await assert.rejects(validateLoadableSelection(kit, plan0.linked, ['additive'], {}), /missing package artifact additive\.xymod/);
  await assert.rejects(validateLoadableSelection(kit, plan0.linked, ['additive'], {'additive.xymod': new Uint8Array(pkgA.bytes.length)}),
    /SHA-256 mismatch/);
  await assert.rejects(validateLoadableSelection(kit, plan0.linked, ['newabi']), /^Error: newabi: needs a newer Open-XY/);
  await assert.rejects(validateLoadableSelection(kit, plan0.linked, ['someday']), /requires content\.someday/);
});
