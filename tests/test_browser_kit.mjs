import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {allocatedOrRefused} from '../tools/browser_link_reference.mjs';
import {KIT_KEYS, kitChoices, kitGroup, kitHeader, kitKey, kitMix, kitModel, kitSelectedKey, kitWord} from '../builder/core.mjs';
import {l2Lookup} from '../builder/core.mjs';
import {RECORD_TABLE_BYTES, RECORDS_OBJECT, recordOrder, recordsObject, MACHINE_KEYWORDS, keywordsByUse, browseMachines, machineAuthor, CPU_HIGH_PERCENT, cpuWorstCase, cpuHigh, PRESET_NAME_LIMIT, readPresets, savePreset, deletePreset, presetMatches, applyPreset, activeServices, assignNumbers, checkedSelections, chosenByDefault, claimLabel, extensionChoices, extensionSelection, sharedClaim, numberLayout, readLayout, readSelection, readObject, linkKit, moduleBytes, expandedProfile, memoryKit, offersExpandedMemory, openKit, patchFirmware, presentSelections, readLdr, recoverFirmware, imageSettings, unitSettings, RECOVERABLE_ALTERNATIVES, sourceName, sourceUrl, validOrigin, validSource, zipFiles, sha256, readMachinePack, importMachinePack, readPackFile, readSealedPack, unlockSealedPack, lockedMachines, SEALED_PACK_FORMAT, sealedPackKey, openSealedPack, rememberSealedKey, hasSealedKey, forgetSealedKey, reopenSealedPack, SEALED_KEYS_STORAGE, sealedPackId, keptSealedKey, otherSealedKeys, forgetOtherSealedKeys, combineMachinePacks, hookSymbol, presetFiles, variantBuild} from '../builder/core.mjs';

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
const FOUR_MIB = 4 * 1024 ** 2;
const profileBytes = readFileSync(new URL('../profiles/opxy-1.2.1.json',import.meta.url));
function fixture() {
  const object = {...readObject(elf()), name:'a.o',owner:'a'};
  return {version:'0.0.2',sdk:'c'.repeat(64),profile:JSON.parse(profileBytes),definitions:{},fixed:{a:{engine:34,page:82}},machines:[machine('a',34,82)],objects:[object]};
}

const SDK = 'c'.repeat(64);
async function capsuleOf(name, owner, symbol, imports = []) {
  const bytes = elf(symbol, imports);
  return {name, owner, bytes:Buffer.from(bytes).toString('base64'), sha256:await sha256(bytes)};
}
// A site kit as exported and a pack of two custom machines made with the same SDK: each defines
// its record, as every machine's generated objects do (tooling/records.py).
async function packFixture() {
  const k = fixture();
  Object.assign(k, {format:'opxy-browser-kit/1', sdk:SDK, profileSource:profileBytes.toString('base64'), notices:'SDK',
    stockCatalog:'', screenTemplate:readFileSync(new URL('../sdk/platform/opxy-1.2.1/screen.svg', import.meta.url), 'utf8')});
  k.objects = [await capsuleOf('a/voice.o', 'a', 'entry'), await capsuleOf('sdk/memory.o', null, 'share'),
    await capsuleOf('sdk/startup.o', null, 'start')];
  // What shaped the site's objects (tooling.native.shared_build): its synth uses no service.
  k.build = {services:[], defines:[], headers:[]};
  // The site's kit as exported, which the importer opens itself.
  const base = k;
  const custom = id => ({...machine(id, null, null), name:id, description:'A custom machine',
    controls:['A', 'B', 'C', 'D'], positions:[0, 1, 2, 3], pages:false,
    catalog:', {"type":"' + id + '","default_params":[0,0,0,0,0,0,0,0]}',
    artwork:'<rect id="panel" width="1" height="1"/>', asset:id + '.svg'});
  const pack = {format:'opxy-machine-pack/2', version:k.version, sdk:SDK, profileSha256:await sha256(profileBytes),
    definitions:structuredClone(k.definitions), fixed:structuredClone(k.fixed),
    // Its author's build, which shaped its machines' objects: every service, define and header they may use.
    build:{services:Object.keys(JSON.parse(profileBytes).services), defines:['-DOPXY_PLAYER_INSTRUMENT=1',
      '-DOPXY_KIT_CONTROLS=1', '-DOPXY_MODEL_EDIT=1'], headers:['control_interaction', 'sample_kernel']},
    machines:[custom('custom'), custom('another')],
    objects:[await capsuleOf('custom/voice.o', 'custom', 'custom_record'),
      await capsuleOf('another/voice.o', 'another', 'another_record')], notices:'Author license'};
  return {base, pack};
}
// The site links the objects of these services (a kit's `service` objects), each defining its
// marker and the handlers its hooks may enter (a handler two services share, in the first one's);
// a pack never carries them.
async function withServices(base, services) {
  const defined = new Set();
  for (const service of services) {
    const handlers = base.profile.patches.filter(e => e.kind === 'hook' && e.service === service)
      .flatMap(e => [e.symbol, ...Object.values(e.symbols ?? {})]).filter(s => !defined.has(s));
    const symbols = [...new Set(['svc_' + service, ...handlers])];
    symbols.forEach(s => defined.add(s));
    base.objects.push({...await capsuleOf('sdk/' + service + '.o', null, symbols), service});
  }
  base.build.services.push(...services);
}

test('machine ZIP adds several selectable machines without changing the base kit or saved numbers', async () => {
  const {base, pack} = await packFixture(), before = structuredClone(base);
  const zip = zipFiles({'machines.json':new TextEncoder().encode(JSON.stringify(pack))});
  const candidate = await importMachinePack(base, readMachinePack(zip));
  assert.deepEqual(base, before);
  assert.deepEqual(candidate.machines.map(m => m.id), ['a', 'custom', 'another']);
  assert.equal(candidate.profile, base.profile);
  assert.equal(candidate.stockCatalog, base.stockCatalog);
  assert.match(candidate.notices, /Author license/);
  const layout = {a:{engine:34, page:82}, custom:{engine:75, page:105}, removed:{engine:76, page:106}};
  const linked = linkKit(candidate, ['a', 'custom', 'another'], layout);
  assert.deepEqual(linked.numbers.custom, layout.custom);
  assert.deepEqual(linked.numbers.removed, layout.removed);
  assert.ok(linked.globals.has('custom_record') && linked.globals.has('another_record'));
  assert.ok(!linkKit(candidate, ['a']).globals.has('custom_record'));
  // Its objects follow the site's machines' and come before the SDK's, as a native build links them.
  assert.deepEqual(candidate.objects.map(o => o.name),
    ['a/voice.o', 'custom/voice.o', 'another/voice.o', 'sdk/memory.o', 'sdk/startup.o']);
});

// A sealed pack as tooling/sealed_pack.py seals one, here with WebCrypto (tests/test_sealed_pack.py
// checks that both write the same payload). `machines` replaces the listing; `edit` changes the
// written sealed.json after sealing.
const b64 = bytes => Buffer.from(bytes).toString('base64');
const sortedJson = value => JSON.stringify(value, (_key, v) => v && typeof v === 'object' && !Array.isArray(v)
  ? Object.fromEntries(Object.keys(v).sort().map(key => [key, v[key]])) : v);
async function sealPack(packZip, unlock, {title = 'Pack', label = 'your unlock file', author = '', machines, version,
  salt = new Uint8Array(32).fill(7), iv = new Uint8Array(12).fill(9), edit = s => s} = {}) {
  const pack = readMachinePack(packZip);
  const listing = machines ?? pack.machines.map(m => ({id:m.id, name:m.name, author, kind:m.kind, description:m.description}));
  const header = {format:version ?? SEALED_PACK_FORMAT, title, machines:listing, unlock:{kind:'file-sha256', label, salt:b64(salt)},
    cipher:'AES-256-GCM'};
  const subtle = crypto.subtle;
  const ikm = await subtle.importKey('raw', await subtle.digest('SHA-256', unlock), 'HKDF', false, ['deriveKey']);
  const key = await subtle.deriveKey({name:'HKDF', hash:'SHA-256', salt, info:new TextEncoder().encode(SEALED_PACK_FORMAT)},
    ikm, {name:'AES-GCM', length:256}, false, ['encrypt']);
  const payload = new Uint8Array(await subtle.encrypt({name:'AES-GCM', iv, additionalData:new TextEncoder().encode(sortedJson(header))},
    key, packZip));
  const sealed = edit({...header, iv:b64(iv), payload:b64(payload)});
  return zipFiles({'sealed.json':new TextEncoder().encode(JSON.stringify(sealed))});
}
const packZip = pack => zipFiles({'machines.json':new TextEncoder().encode(JSON.stringify(pack))});
const UNLOCK = new TextEncoder().encode('a file its user owns');

test('a sealed pack unlocks into exactly the pack it sealed, which links as the plain pack does', async () => {
  const {base, pack} = await packFixture(), plain = packZip(pack);
  const file = readPackFile(await sealPack(plain, UNLOCK));
  assert.equal(file.pack, undefined);
  assert.deepEqual(file.sealed.machines.map(m => m.id), ['custom', 'another']);
  assert.equal(readPackFile(plain).sealed, undefined);
  const unlocked = await unlockSealedPack(file.sealed, UNLOCK);
  assert.deepEqual(unlocked, readMachinePack(plain));
  const viaPlain = await importMachinePack(base, readMachinePack(plain)), viaSealed = await importMachinePack(base, unlocked);
  const layout = {a:{engine:34, page:82}, custom:{engine:75, page:105}, another:{engine:76, page:106}};
  // The same image either way.
  assert.deepEqual(linkKit(viaSealed, ['a', 'custom', 'another'], layout), linkKit(viaPlain, ['a', 'custom', 'another'], layout));
});

test('a wrong file, a changed payload or a changed listing does not unlock a sealed pack', async () => {
  const {pack} = await packFixture(), plain = packZip(pack);
  const sealed = readSealedPack(await sealPack(plain, UNLOCK));
  await assert.rejects(unlockSealedPack(sealed, new TextEncoder().encode('another file')), /^Error: This file does not unlock the pack\.$/);
  await assert.rejects(unlockSealedPack(sealed, new Uint8Array(0)), /Choose the file that unlocks this pack/);
  const flip = (text, at) => { const bytes = Buffer.from(text, 'base64'); bytes[at] ^= 1; return bytes.toString('base64'); };
  for (const edit of [s => ({...s, payload:flip(s.payload, 0)}), s => ({...s, payload:flip(s.payload, Buffer.from(s.payload, 'base64').length - 1)}),
    s => ({...s, iv:flip(s.iv, 3)}), s => ({...s, title:'Other'}), s => ({...s, unlock:{...s.unlock, label:'another file'}}),
    s => ({...s, unlock:{...s.unlock, salt:flip(s.unlock.salt, 5)}}),
    s => ({...s, machines:s.machines.map((m, i) => i ? m : {...m, name:'Renamed'})}),
    s => ({...s, machines:s.machines.map(m => ({...m, author:'Someone'}))}),
    s => ({...s, machines:[...s.machines].reverse()})]) {
    const changed = readPackFile(await sealPack(plain, UNLOCK, {edit})).sealed;
    await assert.rejects(unlockSealedPack(changed, UNLOCK), /^Error: This file does not unlock the pack\.$/, edit.toString());
  }
});

test('a sealed listing must be its machines\', and a sealed pack from another release does not import', async () => {
  const {base, pack} = await packFixture();
  const listing = pack.machines.map(m => ({id:m.id, name:m.name, author:'', kind:m.kind, description:m.description}));
  for (const machines of [listing.slice(1), listing.map((m, i) => i ? m : {...m, name:'Other'}),
    [...listing].reverse(), listing.map(m => ({...m, kind:'effect'}))]) {
    const sealed = readSealedPack(await sealPack(packZip(pack), UNLOCK, {machines}));
    await assert.rejects(unlockSealedPack(sealed, UNLOCK), /listing does not match its machines/);
  }
  // The importer's release rule, as for any machine pack.
  const earlier = readSealedPack(await sealPack(packZip({...pack, version:'0.0.1'}), UNLOCK));
  const unlocked = await unlockSealedPack(earlier, UNLOCK);
  await assert.rejects(importMachinePack(base, unlocked), /different Open-XY release or SDK revision/);
  await assert.rejects(async () => readSealedPack(await sealPack(packZip(pack), UNLOCK, {version:'opxy-sealed-pack/2'})),
    /different Open-XY release/);
});

test('sealed listings are bounded, printable and complete', async () => {
  const {pack} = await packFixture(), plain = packZip(pack);
  // Characters beyond the BMP are one each, as the exporter counts them.
  readSealedPack(await sealPack(plain, UNLOCK, {title:'\u{1F3B9}'.repeat(80)}));
  for (const edit of [s => ({...s, extra:1}), s => ({...s, cipher:'AES-128-GCM'}), s => ({...s, title:''}),
    s => ({...s, title:'a\nb'}), s => ({...s, title:'x'.repeat(81)}), s => ({...s, title:'\ud800'}),
    s => ({...s, unlock:{...s.unlock, kind:'password'}}), s => ({...s, unlock:{...s.unlock, extra:1}}),
    s => ({...s, unlock:{...s.unlock, label:''}}), s => ({...s, unlock:{...s.unlock, salt:b64(new Uint8Array(8))}}),
    s => ({...s, iv:b64(new Uint8Array(16))}), s => ({...s, iv:'not base64'}), s => ({...s, payload:b64(new Uint8Array(16))}),
    s => ({...s, machines:[]}), s => ({...s, machines:[s.machines[0], s.machines[0]]}),
    s => ({...s, machines:s.machines.map(m => ({...m, id:'Bad'}))}), s => ({...s, machines:s.machines.map(m => ({...m, kind:'aux'}))}),
    s => ({...s, machines:s.machines.map(m => ({...m, name:''}))}), s => ({...s, machines:s.machines.map(m => ({...m, extra:1}))}),
    s => ({...s, machines:s.machines.map(m => ({...m, description:'\u0007'}))})]) {
    await assert.rejects(async () => readSealedPack(await sealPack(plain, UNLOCK, {edit})),
      /Unsupported sealed machine pack|Invalid sealed machine listing/, edit.toString());
  }
});

test('locked machines are listed but not selectable until their pack is unlocked', async () => {
  const {base, pack} = await packFixture();
  const sealed = readSealedPack(await sealPack(packZip(pack), UNLOCK, {author:'Maker'}));
  const site = await openKit(base), packs = [{sealed}];
  assert.deepEqual(lockedMachines(packs, site.machines).map(({m}) => m.id), ['another', 'custom']);
  assert.deepEqual(lockedMachines(packs, site.machines, {kind:'effect'}), []);
  assert.deepEqual(lockedMachines(packs, site.machines, {favoritesOnly:true}), []);
  assert.deepEqual(lockedMachines(packs, site.machines, {query:'another'}).map(({m}) => m.id), ['another']);
  // The site's own collection holds neither: no selection, saved or linked, can include them.
  assert.throws(() => linkKit(site, ['a', 'custom']), /Choose each machine once/);
  assert.deepEqual(readSelection(site, {format:'opxy-selection/1', profile:site.profile.id, selected:['a', 'custom'],
    extensions:[]}).selected, ['a']);
  const unlocked = await importMachinePack(base, await unlockSealedPack(sealed, UNLOCK));
  assert.deepEqual(lockedMachines(packs, unlocked.machines), []);
  assert.ok(linkKit(unlocked, ['a', 'custom']).globals.has('custom_record'));
});

test('a kit lists sealed packs only for its own release, and a kit without them is unchanged', async () => {
  const {base} = await packFixture();
  const entry = {url:'packs/example.zip', sha256:'a'.repeat(64), release:base.version};
  assert.equal((await openKit(base)).packs, undefined);
  assert.deepEqual((await openKit({...base, packs:[entry]})).packs, [entry]);
  for (const packs of [[], [{...entry, release:'0.0.1'}], [{...entry, url:'https://example.com/packs/example.zip'}],
    [{...entry, url:'packs/../kit.json'}], [{...entry, sha256:'A'.repeat(64)}], [{...entry, extra:1}], [entry, entry],
    Array.from({length:17}, (_, i) => ({...entry, url:`packs/p${i}.zip`}))]) {
    await assert.rejects(openKit({...base, packs}), /Invalid sealed pack listing/, JSON.stringify(packs).slice(0, 80));
  }
});

// localStorage as a browser gives it, or one that refuses every access (incognito, blocked storage).
class MemoryStorage {
  items = new Map();
  getItem(key) { return this.items.has(key) ? this.items.get(key) : null; }
  setItem(key, value) { this.items.set(key, String(value)); }
  removeItem(key) { this.items.delete(key); }
}
class RefusingStorage { getItem() { throw new Error('denied'); } setItem() { throw new Error('denied'); } removeItem() { throw new Error('denied'); } }

// What a reopen opens: the machine pack, or null.
const reopenPack = async (storage, sealed) => (await reopenSealedPack(storage, sealed))?.pack ?? null;
const idOf = sealedPackId;
// Keeps a pack's key, as the builder does with the pack's ID it already holds.
const keep = async (storage, sealed, key) => rememberSealedKey(storage, sealed, key, await idOf(sealed));

test('keeping a key reads and writes storage at once: a key forgotten meanwhile is never written back', async () => {
  const {pack} = await packFixture(), storage = new MemoryStorage();
  const first = readSealedPack(await sealPack(packZip(pack), UNLOCK));
  const second = readSealedPack(await sealPack(packZip(pack), UNLOCK, {label:'another file'}));
  const [firstId, secondId] = [await idOf(first), await idOf(second)], key = await sealedPackKey(first, UNLOCK);
  rememberSealedKey(storage, first, key, firstId);
  // Nothing is awaited: it returns whether it was kept, not a promise.
  const kept = rememberSealedKey(storage, second, await sealedPackKey(second, UNLOCK), secondId);
  assert.equal(kept, true);
  forgetSealedKey(storage, firstId);
  rememberSealedKey(storage, second, await sealedPackKey(second, UNLOCK), secondId);
  assert.ok(!keptSealedKey(storage, firstId) && keptSealedKey(storage, secondId));
  assert.throws(() => rememberSealedKey(storage, first, key), /Invalid sealed pack/);
  assert.throws(() => rememberSealedKey(storage, first, key, 'not an id'), /Invalid sealed pack/);
});

test('an unlock is kept as its key and opens the pack again after a reload, also once sealed again with the same salt', async () => {
  const {base, pack} = await packFixture(), plain = packZip(pack), storage = new MemoryStorage();
  const sealed = readSealedPack(await sealPack(plain, UNLOCK));
  assert.equal(await reopenSealedPack(storage, sealed), null);
  assert.equal(hasSealedKey(storage, sealed), false);
  const key = await sealedPackKey(sealed, UNLOCK);
  assert.deepEqual(await openSealedPack(sealed, key), await unlockSealedPack(sealed, UNLOCK));
  assert.equal(await keep(storage, sealed, key), true);
  assert.ok(keptSealedKey(storage, await idOf(sealed)));
  // A reload: the same listing read again opens without the file.
  const reloaded = readSealedPack(await sealPack(plain, UNLOCK));
  assert.ok(hasSealedKey(storage, reloaded));
  assert.deepEqual(await reopenSealedPack(storage, reloaded), {pack:readMachinePack(plain), key});
  await importMachinePack(base, await reopenPack(storage, reloaded));
  // The next release's pack, sealed with the same salt and label (a new IV and contents), opens with
  // the earlier pack's key, which a reopen never keeps for it: the caller does, once it imports.
  const next = readSealedPack(await sealPack(packZip({...pack, notices:'Next release'}), UNLOCK,
    {iv:new Uint8Array(12).fill(3), title:'Pack 2'}));
  const before = storage.getItem(SEALED_KEYS_STORAGE);
  assert.equal((await reopenPack(storage, next)).notices, 'Next release');
  assert.equal(storage.getItem(SEALED_KEYS_STORAGE), before);
  assert.ok(!keptSealedKey(storage, await idOf(next)));
  // Another salt or label is another unlock.
  assert.equal(await reopenSealedPack(storage, readSealedPack(await sealPack(plain, UNLOCK, {salt:new Uint8Array(32).fill(1)}))), null);
  assert.equal(await reopenSealedPack(storage, readSealedPack(await sealPack(plain, UNLOCK, {label:'another file'}))), null);
  // Kept for the next pack too, beside the earlier pack's.
  await keep(storage, next, key);
  assert.ok(keptSealedKey(storage, await idOf(sealed)) && keptSealedKey(storage, await idOf(next)));
  // What is kept is the 32-byte key: never the file, its digest or the pack.
  const value = storage.getItem(SEALED_KEYS_STORAGE), unlock = sealed.unlock.salt + ' ' + sealed.unlock.label;
  assert.deepEqual(JSON.parse(value), {[await idOf(sealed)]:{key:Buffer.from(key).toString('base64'), unlock},
    [await idOf(next)]:{key:Buffer.from(key).toString('base64'), unlock}});
  for (const secret of [UNLOCK, new Uint8Array(await crypto.subtle.digest('SHA-256', UNLOCK)), plain]) {
    assert.ok(!value.includes(Buffer.from(secret).toString('base64')) && !value.includes(Buffer.from(secret).toString('hex')));
  }
  assert.ok(!value.includes(new TextDecoder().decode(UNLOCK)));
});

test('a kept key that no longer opens its own pack is dropped, and the pack shows locked', async () => {
  const {base, pack} = await packFixture(), storage = new MemoryStorage();
  const sealed = readSealedPack(await sealPack(packZip(pack), UNLOCK));
  // A key kept for this very pack that does not open it (damaged storage).
  await keep(storage, sealed, await sealedPackKey(sealed, new TextEncoder().encode('another file')));
  assert.equal(await reopenSealedPack(storage, sealed), null);
  assert.equal(hasSealedKey(storage, sealed), false);
  assert.equal(storage.getItem(SEALED_KEYS_STORAGE), null);
  assert.deepEqual(lockedMachines([{sealed}], (await openKit(base)).machines).map(({m}) => m.id), ['another', 'custom']);
  // A damaged entry of its own is dropped too, and leaves the other packs' keys.
  const other = readSealedPack(await sealPack(packZip(pack), UNLOCK, {salt:new Uint8Array(32).fill(1)}));
  await keep(storage, other, await sealedPackKey(other, UNLOCK));
  storage.setItem(SEALED_KEYS_STORAGE, JSON.stringify({...JSON.parse(storage.getItem(SEALED_KEYS_STORAGE)),
    [await idOf(sealed)]:{key:'not a key', unlock:sealed.unlock.salt + ' ' + sealed.unlock.label}}));
  assert.equal(await reopenSealedPack(storage, sealed), null);
  assert.ok(!keptSealedKey(storage, await idOf(sealed)) && keptSealedKey(storage, await idOf(other)));
  storage.setItem(SEALED_KEYS_STORAGE, '{not json');
  assert.equal(await reopenSealedPack(storage, other), null);
});

test('without storage an unlock is not kept, and Forget unlock removes a kept one', async () => {
  const {pack} = await packFixture();
  const sealed = readSealedPack(await sealPack(packZip(pack), UNLOCK)), key = await sealedPackKey(sealed, UNLOCK);
  const id = await idOf(sealed);
  for (const storage of [new RefusingStorage(), null]) {
    assert.equal(await keep(storage, sealed, key), false);
    assert.equal(hasSealedKey(storage, sealed), false);
    assert.equal(keptSealedKey(storage, id), false);
    assert.equal(await reopenSealedPack(storage, sealed), null);
    assert.equal(forgetSealedKey(storage, id), false);
    // The file still unlocks it, as before.
    assert.deepEqual(await unlockSealedPack(sealed, UNLOCK), readMachinePack(packZip(pack)));
  }
  const storage = new MemoryStorage(), other = readSealedPack(await sealPack(packZip(pack), UNLOCK, {label:'another file'}));
  await keep(storage, sealed, key);
  await keep(storage, other, await sealedPackKey(other, UNLOCK));
  assert.equal(forgetSealedKey(storage, id), true);
  assert.ok(!hasSealedKey(storage, sealed) && hasSealedKey(storage, other));
  assert.equal(await reopenSealedPack(storage, sealed), null);
  forgetSealedKey(storage, await idOf(other));
  assert.equal(storage.getItem(SEALED_KEYS_STORAGE), null);
});

test('each pack keeps its own key: another pack under its salt and label never takes, drops or forgets it', async () => {
  const {pack} = await packFixture(), storage = new MemoryStorage(), otherFile = new TextEncoder().encode('another file');
  const sealed = readSealedPack(await sealPack(packZip(pack), UNLOCK)), id = await idOf(sealed);
  assert.equal(await keep(storage, sealed, await sealedPackKey(sealed, UNLOCK)), true);
  const stored = storage.getItem(SEALED_KEYS_STORAGE);
  // A crafted ZIP (its title changed after sealing), and one sealed to another file, both under the same salt and label.
  const crafted = readSealedPack(await sealPack(packZip(pack), UNLOCK, {edit:s => ({...s, title:'Other'})}));
  const resealed = readSealedPack(await sealPack(packZip(pack), otherFile, {iv:new Uint8Array(12).fill(5)}));
  for (const other of [crafted, resealed]) {
    assert.notEqual(await idOf(other), id);
    assert.equal(await reopenSealedPack(storage, other), null);
    assert.equal(storage.getItem(SEALED_KEYS_STORAGE), stored);
    // It is not unlocked here, and forgetting it leaves the first pack's key.
    assert.equal(keptSealedKey(storage, await idOf(other)), false);
    forgetSealedKey(storage, await idOf(other));
    assert.equal(storage.getItem(SEALED_KEYS_STORAGE), stored);
  }
  // Unlocking the one sealed to another file keeps its key beside the first's.
  await keep(storage, resealed, await sealedPackKey(resealed, otherFile));
  assert.ok(keptSealedKey(storage, id) && keptSealedKey(storage, await idOf(resealed)));
  assert.deepEqual(await reopenPack(storage, sealed), readMachinePack(packZip(pack)));
  assert.deepEqual(await reopenPack(storage, resealed), readMachinePack(packZip(pack)));
  forgetSealedKey(storage, await idOf(resealed));
  assert.equal(storage.getItem(SEALED_KEYS_STORAGE), stored);
  // Another pack's damaged entry under the same salt and label is tried, not dropped.
  const damaged = {...JSON.parse(stored), ['f'.repeat(64)]:{key:'not a key', unlock:sealed.unlock.salt + ' ' + sealed.unlock.label}};
  storage.setItem(SEALED_KEYS_STORAGE, JSON.stringify(damaged));
  assert.equal(await reopenSealedPack(storage, resealed), null);
  assert.deepEqual(JSON.parse(storage.getItem(SEALED_KEYS_STORAGE)), damaged);
});

test('unlocks kept for packs not listed can be forgotten, keeping the listed packs\'', async () => {
  const {pack} = await packFixture(), storage = new MemoryStorage();
  const listed = readSealedPack(await sealPack(packZip(pack), UNLOCK));
  const gone = readSealedPack(await sealPack(packZip(pack), UNLOCK, {label:'an earlier file'}));
  const id = await idOf(listed);
  await keep(storage, listed, await sealedPackKey(listed, UNLOCK));
  assert.equal(otherSealedKeys(storage, [id]), 0);
  await keep(storage, gone, await sealedPackKey(gone, UNLOCK));
  assert.equal(otherSealedKeys(storage, [id]), 1);
  assert.equal(otherSealedKeys(storage, []), 2);
  assert.equal(forgetOtherSealedKeys(storage, [id]), true);
  assert.ok(hasSealedKey(storage, listed) && !hasSealedKey(storage, gone));
  assert.equal(otherSealedKeys(storage, [id]), 0);
  // A key under a listed pack's salt and label, kept for another pack, is another pack's.
  const resealed = readSealedPack(await sealPack(packZip(pack), new TextEncoder().encode('another file'), {iv:new Uint8Array(12).fill(5)}));
  assert.equal(otherSealedKeys(storage, [await idOf(resealed)]), 1);
  forgetOtherSealedKeys(storage, []);
  assert.equal(storage.getItem(SEALED_KEYS_STORAGE), null);
  for (const refusing of [new RefusingStorage(), null]) {
    assert.equal(otherSealedKeys(refusing, []), 0);
    assert.equal(forgetOtherSealedKeys(refusing, []), false);
  }
});

test('a machine\'s builder title is listed sealed, shown while locked, and must match once unlocked', async () => {
  const {base, pack} = await packFixture();
  pack.machines.find(m => m.id === 'custom').title = 'Zz Custom Title';
  const listing = pack.machines.map(m => ({id:m.id, name:m.name, author:'', kind:m.kind, description:m.description,
    ...(m.title === undefined ? {} : {title:m.title})}));
  const sealed = readSealedPack(await sealPack(packZip(pack), UNLOCK, {machines:listing}));
  assert.equal(sealed.machines[0].title, 'Zz Custom Title');
  assert.equal(sealed.machines[1].title, undefined);
  // Locked rows sort and search by it, as the unlocked machines do.
  const locked = lockedMachines([{sealed}], (await openKit(base)).machines, {sort:'name'}).map(({m}) => m.id);
  assert.deepEqual(locked, ['another', 'custom']);
  assert.deepEqual(lockedMachines([{sealed}], (await openKit(base)).machines, {query:'zz custom'}).map(({m}) => m.id), ['custom']);
  const unlocked = await importMachinePack(base, await unlockSealedPack(sealed, UNLOCK));
  assert.equal(unlocked.machines.find(m => m.id === 'custom').title, 'Zz Custom Title');
  // A listing without the title, or with another, does not match its machines.
  for (const title of [undefined, 'Other']) {
    const changed = listing.map(m => m.id === 'custom' ? {...m, title} : m);
    const other = readSealedPack(await sealPack(packZip(pack), UNLOCK, {machines:JSON.parse(JSON.stringify(changed))}));
    await assert.rejects(unlockSealedPack(other, UNLOCK), /listing does not match its machines/);
  }
  // A listed title is printable and at most 40 characters.
  for (const title of ['', 'x'.repeat(41), 'a\nb']) {
    await assert.rejects(async () => readSealedPack(await sealPack(packZip(pack), UNLOCK,
      {machines:listing.map(m => m.id === 'custom' ? {...m, title} : m)})), /Invalid sealed machine listing/);
  }
});

// A second pack from the same release, of other machines.
async function secondPack(pack, ids = ['third', 'fourth']) {
  const machines = ids.map((id, i) => ({...pack.machines[i], id, prefix:id, name:id,
    catalog:', {"type":"' + id + '","default_params":[0,0,0,0,0,0,0,0]}', asset:id + '.svg'}));
  return {...structuredClone(pack), machines, notices:'Second license',
    objects:await Promise.all(ids.map(id => capsuleOf(id + '/voice.o', id, id + '_record')))};
}

test('two sealed packs unlock together, and both open again after a reload', async () => {
  const {base, pack} = await packFixture(), storage = new MemoryStorage(), other = await secondPack(pack);
  const first = readSealedPack(await sealPack(packZip(pack), UNLOCK, {title:'First'}));
  const secondFile = new TextEncoder().encode('another file its user owns');
  const second = readSealedPack(await sealPack(packZip(other), secondFile, {title:'Second', label:'another file',
    salt:new Uint8Array(32).fill(2)}));
  // Unlocking the second keeps the first: the collection holds both packs' machines.
  const a = await unlockSealedPack(first, UNLOCK), b = await unlockSealedPack(second, secondFile);
  const both = await importMachinePack(base, combineMachinePacks([a, b]));
  assert.deepEqual(both.machines.map(m => m.id), ['a', 'custom', 'another', 'third', 'fourth']);
  assert.deepEqual(both.objects.map(o => o.name),
    ['a/voice.o', 'custom/voice.o', 'another/voice.o', 'third/voice.o', 'fourth/voice.o', 'sdk/memory.o', 'sdk/startup.o']);
  assert.match(both.notices, /Author license\n\nSecond license$/);
  const layout = {a:{engine:34, page:82}};
  assert.ok(linkKit(both, ['a', 'custom', 'third'], layout).globals.has('third_record'));
  // What a pack carries for its machines besides (on-chip loader plans by machine ID and object name) is joined, not dropped.
  const planned = combineMachinePacks([{...a, l2:{plans:{custom:{at:1}}, left:{}, verdicts:{'custom/voice.o|.text|0':'proven'},
    objects:{'sdk/memory.o':'1'}}}, {...b, l2:{plans:{third:{at:2}}, left:{fourth:'too large'}, verdicts:{}, objects:{'sdk/memory.o':'1'}}}]);
  assert.deepEqual(planned.l2, {plans:{custom:{at:1}, third:{at:2}}, left:{fourth:'too large'},
    verdicts:{'custom/voice.o|.text|0':'proven'}, objects:{'sdk/memory.o':'1'}});
  assert.deepEqual(combineMachinePacks([a, {...b, layoutObjects:['x']}]).layoutObjects, ['x']);
  assert.equal(combineMachinePacks([a, b]).l2, undefined);
  // One pack alone is that pack, unchanged.
  assert.equal(combineMachinePacks([a]), a);
  assert.deepEqual(await importMachinePack(base, combineMachinePacks([a])), await importMachinePack(base, a));
  // After a reload each kept key opens its own pack.
  await keep(storage, first, await sealedPackKey(first, UNLOCK));
  await keep(storage, second, await sealedPackKey(second, secondFile));
  const reopened = [await reopenPack(storage, first), await reopenPack(storage, second)];
  assert.deepEqual(reopened, [a, b]);
  assert.deepEqual(await importMachinePack(base, combineMachinePacks(reopened)), both);
  // Packs from different releases, or naming the same machine, do not combine.
  assert.throws(() => combineMachinePacks([a, {...b, version:'0.0.1'}]), /different Open-XY releases/);
  await assert.rejects(importMachinePack(base, combineMachinePacks([a, a])), /Duplicate machine identity|Invalid machine objects/);
});

test('a machine title names it in the builder: imported, searched and sorted by it', async () => {
  const {base, pack} = await packFixture();
  pack.machines.find(m => m.id === 'custom').title = 'Custom Title';
  const candidate = await importMachinePack(base, pack);
  assert.equal(candidate.machines.find(m => m.id === 'custom').title, 'Custom Title');
  const machines = [{id:'zed', name:'zed', kind:'player', description:'', title:'Alpha Player'},
    {id:'bee', name:'bee', kind:'player', description:''}];
  assert.deepEqual(browseMachines(machines, {query:'alpha player'}).map(({m}) => m.id), ['zed']);
  assert.deepEqual(browseMachines(machines, {query:'zed'}).map(({m}) => m.id), ['zed']);
  assert.deepEqual(browseMachines(machines, {sort:'name'}).map(({m}) => m.id), ['zed', 'bee']);
});

test('machine packs reject catalog replacement, runtime changes and malformed imported machines atomically', async () => {
  const {base, pack} = await packFixture(), before = structuredClone(base);
  const changes = [
    p => { p.version = '99.0.0'; }, p => { p.profileSha256 = '0'.repeat(64); }, p => { p.sdk = 'd'.repeat(64); },
    p => { delete p.sdk; }, p => { p.format = 'opxy-machine-pack/1'; },
    p => { p.definitions.changed = 123; }, p => { p.fixed.changed = {engine:40, page:90}; },
    p => { p.extensions = []; }, p => { p.stockCatalog = 'injected'; },
    p => { p.machines[0].id = 'a'; p.machines[0].catalog = ', {"type":"a","default_params":[0,0,0,0,0,0,0,0]}'; },
    p => { p.machines[0].prefix = 'a'; }, p => { p.machines[1] = structuredClone(p.machines[0]); },
    p => { p.machines[0].origin = 'official'; }, p => { p.machines[0].source = {repository:'https://evil.test'}; },
    p => { p.machines[0].asset = '../outside.svg'; }, p => { p.machines[0].artwork = '<script>bad()</script>'; },
    p => { p.machines[0].icon = '\"/><image href="https://evil.test"/>'; },
    p => { p.machines[0].catalog = ', {"type":"a","default_params":[]}'; },
    p => { p.machines[0].absent = {custom_ready:'kit_absent'}; },
    p => { p.machines[0].title = ''; }, p => { p.machines[0].title = 'x'.repeat(41); }, p => { p.machines[0].title = 7; },
    p => { p.machines = []; p.objects = []; },
    p => { p.objects[0].bytes = p.objects[1].bytes; },
    p => { p.objects[0].sha256 = '0'.repeat(64); }, p => { p.objects[1].owner = 'custom'; },
    p => { p.objects[0].name = 'sdk/injected.o'; }, p => { p.objects[0].owner = null; },
    p => { p.objects.splice(1, 1); }, p => { p.objects.push(p.objects[0]); },
    p => { p.objects[0].service = 'samples'; }, p => { p.objects[0].runtime = true; },
    p => { p.objects[0].extra = true; },
  ];
  for (const change of changes) {
    const changed = structuredClone(pack); change(changed);
    await assert.rejects(importMachinePack(base, changed), undefined, change.toString());
    assert.deepEqual(base, before);
  }
});

test('a pack imports into any catalog of its release and SDK, matched by ID', async () => {
  // The site's catalog gained a machine, lost one or lists them in another order since the pack's
  // author exported it: only the pack's own machines and objects enter.
  for (const change of [async k => {
    k.machines.push(machine('b', 35, 83));
    k.objects.splice(1, 0, await capsuleOf('b/voice.o', 'b', 'other'));
  }, async k => {
    k.machines.unshift(machine('b', 35, 83));
    k.objects.unshift(await capsuleOf('b/voice.o', 'b', 'other'));
  }]) {
    const {base, pack} = await packFixture();
    await change(base);
    const candidate = await importMachinePack(base, pack);
    assert.deepEqual(candidate.machines.map(m => m.id), [...base.machines.map(m => m.id), 'custom', 'another']);
    assert.ok(linkKit(candidate, ['custom', 'b']).globals.has('custom_record'));
  }
  // A pack made with another SDK revision is refused.
  const {base, pack} = await packFixture();
  base.sdk = 'd'.repeat(64);
  await assert.rejects(importMachinePack(base, pack), /different Open-XY release or SDK revision/);
  delete base.sdk;
  await assert.rejects(importMachinePack(base, pack), /different Open-XY release or SDK revision/);
});

test('a pack keeps the site kit unit sources and adds no SDK objects', async () => {
  const {base, pack} = await packFixture();
  // The site's unit capability objects, as exported: the importer opens the kit as it was sent.
  const unit = Buffer.from(base.objects[1].bytes, 'base64'); unit[52] ^= 1;
  base.unitSources = {fast_helpers:{0:[{name:'sdk/memory.o', bytes:base.objects[1].bytes, sha256:base.objects[1].sha256}],
    1:[{name:'sdk/memory.o', bytes:unit.toString('base64'), sha256:await sha256(unit)}]}};
  const candidate = await importMachinePack(base, pack);
  assert.equal(candidate.unitSources.fast_helpers['1'][0].path, 'unit-sources/fast_helpers/1/sdk/memory.o');
  // No SDK object, runtime member included, comes from a pack.
  const {base:site, pack:extra} = await packFixture();
  extra.objects.push({...await capsuleOf('sdk/runtime/_mulsi3.o', null, 'mulsi'), runtime:true});
  await assert.rejects(importMachinePack(site, extra), /unowned machine objects/);
});

test('a pack machine needs its record and may not define what SDK objects use', async () => {
  const {base, pack} = await packFixture();
  // The site's startup imports `share`, which its memory object defines.
  const startup = elf('share'); startup[84] = 0x10; startup[86] = 0;
  base.objects[2] = {name:'sdk/startup.o', owner:null, bytes:Buffer.from(startup).toString('base64'), sha256:await sha256(startup)};
  pack.objects.push(await capsuleOf('custom/share.o', 'custom', 'share'));
  await assert.rejects(importMachinePack(base, pack), /custom defines share, which the SDK's objects use/);
  const {base:site, pack:bare} = await packFixture();
  bare.objects[0] = await capsuleOf('custom/voice.o', 'custom', 'other');
  await assert.rejects(importMachinePack(site, bare), /custom has no machine record/);
  // A symbol a site machine defines too: a native build of both would refuse it.
  const {base:other, pack:clash} = await packFixture();
  clash.objects.push(await capsuleOf('custom/helper.o', 'custom', 'entry'));
  await assert.rejects(importMachinePack(other, clash), /custom defines entry, which a also defines/);
  const {base:third, pack:twice} = await packFixture();
  twice.objects.push(await capsuleOf('another/helper.o', 'another', 'custom_record'));
  await assert.rejects(importMachinePack(third, twice), /defines custom_record, which (custom|another) also defines/);
});

test('packs extend site kits with aux machines and whatever extensions they offer', async () => {
  const {base, pack} = await packFixture();
  // An aux machine has no menu entry; the pack and the site list the same machine.
  base.machines[0].catalog = '';
  await importMachinePack(base, pack);
  // Whether cpu is the SDK's own depends on the exporting checkout (browser_kit.sdk_extension).
  const extension = {id:'cpu', name:'CPU', description:'Settings', origin:'official', claims:[], actions:[],
    claim_labels:{}, capabilities:['boot_log_fix'], linked:false};
  base.extensions = [extension];
  assert.deepEqual((await importMachinePack(base, pack)).extensions.map(e => e.id), ['cpu']);
});

test('packs refuse menus without an effect number and IDs longer than layouts hold', async () => {
  const cases = [
    [p => { p.machines[0].kind = 'effect'; p.machines[0].identity = {effect:null, page:21}; }, /menu/],
    [p => { p.machines[0].catalog = ', {"type":"custom","id":3,"default_params":[0,0,0,0,0,0,0,0]}'; }, /menu/],
    // An effect number stock does not offer would stay in the menu (catalogEntry replaces digits only).
    ...[-5, 99, 1e21].map(id => [p => {
      Object.assign(p.machines[0], {kind:'effect', identity:{effect:null, page:21}, controls:['A'], positions:[0],
        catalog:`, {"type":"custom","id":${id},"default_params":[0,0,0,0,0,0,0,0]}`});
    }, /menu/]),
    [p => { for (const key of ['id', 'prefix']) p.machines[0][key] = 'custommachinelong'; }, /metadata/],
    // Not an object, or not JSON: the same refusal, not a parser error.
    ...[', null', ', [1]', ', "custom"', ', {"type":'].map(catalog => [p => { p.machines[0].catalog = catalog; }, /Invalid machine menu/]),
  ];
  for (const [change, error] of cases) {
    const {base, pack} = await packFixture(); change(pack);
    await assert.rejects(importMachinePack(base, pack), error, change.toString());
  }
});

test('an imported menu entry is rebuilt from its checked values in the exporter layout', async () => {
  const {base, pack} = await packFixture(), m = pack.machines[0];
  Object.assign(m, {kind:'effect', identity:{effect:null, page:21}, controls:['A'], positions:[0],
    // A repeated key: JSON keeps the last, and so does the rebuilt entry.
    catalog:', {"type":"custom","id":21,"default_params":[1,2,3,4,5,6,7,8],"id":23}'});
  const candidate = await importMachinePack(base, pack);
  const indent = '\n            ';
  assert.equal(candidate.machines[1].catalog, ',\n        {' + indent + '"type": "custom",' + indent + '"id": 23,' +
    indent + '"default_params": [1, 2, 3, 4, 5, 6, 7, 8]\n        }');
  assert.equal(candidate.machines[2].catalog, ',\n        {' + indent + '"type": "another",' + indent +
    '"default_params": [0, 0, 0, 0, 0, 0, 0, 0]\n        }\n');
});

test('packs take authored descriptions and artwork comments as the SDK does, and check grayscale artwork', async () => {
  const {base, pack} = await packFixture(), m = pack.machines[0];
  // 160 characters as machine.json counts them (code points), and a comment the exporter keeps.
  Object.assign(m, {description:'\u{1F3B9}'.repeat(160), artwork:'<!-- one = first --><rect id="panel" width="1" height="1"/>'});
  await importMachinePack(base, pack);
  m.description += '.';
  await assert.rejects(importMachinePack(base, pack), /metadata/);
  m.description = 'A custom machine';
  m.grayscaleArtwork = '<script>bad()</script>';
  await assert.rejects(importMachinePack(base, pack), /artwork/);
  delete m.grayscaleArtwork;
  // Markup hidden from a comment strip, a prefixed or unknown element, and names stock or the SDK use.
  for (const artwork of ['<text><![CDATA[<!--]]></text><script>bad()</script><text><![CDATA[-->]]></text>',
    '<?x <!--?><script>bad()</script><?x -->?>', '<svg:script xmlns:svg="http://www.w3.org/2000/svg">bad()</svg:script>',
    '<animate attributeName="x"/>', '<a><rect/></a>', '<rect style="fill:red"/>', '<!-- open <rect/>',
    '<!DOCTYPE svg><rect/>', '<rect fill="&#117;rl(#x)"/>', '<rect onclick="x()"/>', '<rect xlink:href="#x"/>',
    '<rect fill="&#x110000;"/>', '<rect fill="&#99999999;"/>']) {
    m.artwork = artwork;
    await assert.rejects(importMachinePack(base, pack), /artwork/, artwork);
  }
  // What the SDK's authored SVG may hold: a font-style, a backslash or url( in text, CDATA text,
  // and a comment holding markup.
  for (const artwork of ['<text font-style="italic" x="1">A\\B url(x)</text>', '<text><![CDATA[a < b]]></text>',
    '<!-- <!DOCTYPE x> <script> --><g><rect width="1" height="1"/></g>']) {
    m.artwork = artwork;
    await importMachinePack(base, pack);
  }
  // `zz` holds fixed numbers, as Open-XY's own machines do on every site, though this site lacks it.
  for (const id of ['reverb', 'sdk', 'kit_custom', 'zz']) {
    const {base, pack} = await packFixture();
    base.fixed.zz = pack.fixed.zz = {engine:40, page:90};
    Object.assign(pack.machines[0], {id, prefix:id, asset:id + '.svg',
      catalog:`, {"type":"${id}","default_params":[0,0,0,0,0,0,0,0]}`});
    await assert.rejects(importMachinePack(base, pack), /metadata/, id);
  }
});

test('packs refuse unknown kinds and malformed services or heap voices', async () => {
  for (const [change, error] of [[m => { m.kind = 'master'; }, /metadata/], [m => { m.kind = 'constructor'; }, /metadata/],
    [m => { m.heapVoices = -1; }, /heap voices/], [m => { m.heapVoices = 1.5; }, /heap voices/],
    [m => { m.shiftRow = 'yes'; }, /Shift row/],
    [m => { m.unknown = true; }, /metadata/], [m => { m.keywords = ['bass']; }, /metadata/],
    [m => { m.auxPresets = {'../../x.json':'{}'}; }, /aux machine/], [m => { m.fullCanvas = 'x'; }, /full canvas/],
    [m => { m.preview = {wasm:'', sha256:'0'.repeat(64), defaults:[0, 0, 0, 0], kit:{models:1e9}}; }, /preview/],
    [m => { m.preview = {wasm:'', sha256:'0'.repeat(64), defaults:[0, 0, 0, 0], shift:Array(8).fill(0)}; }, /preview/],
    // Only the features an imported kind declares: never a capability or another kind's.
    ...['Bad', 'control', 'load_governor', 'release_floor', 'extension', 'drum', 'padMix', 'auxTrack', 'kitControls']
      .map(f => [m => { m.features = [f]; }, /features/]),
    [m => { m.features = 'hidePages'; }, /features/],
    [m => { m.kind = 'sample'; m.identity = {engine:null, page:7}; m.features = ['synthShift']; }, /features/]]) {
    const {base, pack} = await packFixture(); change(pack.machines[0]);
    await assert.rejects(importMachinePack(base, pack), error, change.toString());
  }
  const {base, pack} = await packFixture();
  Object.assign(pack.machines[0], {features:['hidePages', 'synthShift'], shiftRow:true, heapVoices:4096});
  // Each service these features switch on with hooks must be the site's.
  await assert.rejects(importMachinePack(base, pack), /needs the control service/);
  await withServices(base, ['control', 'drums', 'drum_locks', 'synth_shift']);
  await importMachinePack(base, pack);
  pack.machines[0].shiftRow = undefined;
  await assert.rejects(importMachinePack(base, pack), /Shift row/);
});

test('a pack carries its heap synth\'s 4 MiB units, which the site links in module memory', async () => {
  const {base, pack} = await packFixture();
  pack.machines[0].heapVoices = 147567;
  // The synth's voice and registration units, both shaped by the layout.
  const registration = await capsuleOf('custom/registration.o', 'custom', 'custom_registered');
  pack.objects.push(registration);
  const moved = await capsuleOf('custom/voice.o', 'custom', ['custom_record', 'custom_moved']);
  const reserved = await capsuleOf('custom/registration.o', 'custom', ['custom_registered', 'custom_unreserved']);
  pack.layoutObjects = {expanded:[moved, reserved]};
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(candidate.layoutObjects.expanded.map(o => [o.name, o.owner, o.path]),
    [['custom/voice.o', 'custom', 'layouts/expanded/custom/voice.o'],
      ['custom/registration.o', 'custom', 'layouts/expanded/custom/registration.o']]);
  // Standard memory links the pack's own unit; the 4 MiB layout its unit for that layout.
  const standard = linkKit(candidate, ['custom']);
  assert.ok(!standard.globals.has('custom_moved') && !standard.globals.has('custom_unreserved'));
  const expanded = linkKit(memoryKit(candidate, true), ['custom', 'another']);
  assert.ok(expanded.globals.has('custom_moved') && expanded.globals.has('custom_unreserved'));
  assert.equal(expanded.objects.find(o => o.name === 'custom/voice.o').path, 'layouts/expanded/custom/voice.o');
  assert.equal(expanded.objects.find(o => o.name === 'custom/registration.o').path, 'layouts/expanded/custom/registration.o');
  // A site that carries units of its own keeps them beside the pack's.
  const site = (await packFixture()).base;
  site.machines[0].heapVoices = 4096;
  site.objects.splice(1, 0, await capsuleOf('a/registration.o', 'a', 'a_registered'));
  site.layoutObjects = {expanded:[await capsuleOf('a/voice.o', 'a', 'entry'), await capsuleOf('a/registration.o', 'a', 'a_registered')]};
  const both = await importMachinePack(site, pack);
  assert.deepEqual(both.layoutObjects.expanded.map(o => o.owner), ['a', 'a', 'custom', 'custom']);
  // Without them (an earlier pack), the heap synth is refused with that layout only.
  delete pack.layoutObjects;
  const earlier = await importMachinePack(base, pack);
  assert.ok(linkKit(earlier, ['custom']).module.length > 0);
  assert.throws(() => linkKit(memoryKit(earlier, true), ['custom']), e => e.heapVoices === true);
  // Malformed: another layout, units of no pack machine or object, another shape, a synth without
  // heap voices, or one unit of the pair alone: a registration that reserves no heap beside the
  // standard voice unit, which keeps its voices there, would leave the synth with no voices.
  for (const [why, layoutObjects, heapVoices = 147567] of [
    ['empty', {expanded:[]}], ['another layout', {standard:[moved, reserved]}],
    ['the site\'s machine', {expanded:[{...moved, owner:'a', name:'a/voice.o'}, reserved]}],
    ['an object the pack lacks', {expanded:[{...moved, name:'custom/other.o'}, reserved]}],
    ['another key', {expanded:[{...moved, service:'x'}, reserved]}],
    ['no heap voices', {expanded:[moved, reserved]}, 0],
    ['the voice unit alone', {expanded:[moved]}], ['the registration unit alone', {expanded:[reserved]}],
    ['a unit twice', {expanded:[moved, reserved, moved]}]]) {
    const {base, pack} = await packFixture();
    pack.objects.push(registration);
    if (heapVoices) pack.machines[0].heapVoices = heapVoices;
    pack.layoutObjects = layoutObjects;
    await assert.rejects(importMachinePack(base, pack), /Invalid machine objects|Invalid layout objects/, why);
  }
});

test('packs accept the SDK control counts, absent synth slots and source filenames', async () => {
  for (const kind of ['effect', 'sample']) for (const count of [1, 2, 3]) {
    const {base, pack} = await packFixture(), m = pack.machines[0];
    if (kind === 'sample') await withServices(base, ['samples', 'octaves']);
    Object.assign(m, {kind, identity:kind === 'effect' ? {effect:null, page:21} : {engine:null, page:7},
      controls:m.controls.slice(0, count), positions:m.positions.slice(0, count),
      // An effect's menu entry carries the number its author's collection gave it.
      ...(kind === 'effect' ? {catalog:', {"type":"custom","id":21,"default_params":[0,0,0,0,0,0,0,0]}'} : {})});
    await importMachinePack(base, pack);
    m.positions[0] = null;
    await assert.rejects(importMachinePack(base, pack), /controls/);
  }
  const {base, pack} = await packFixture();
  pack.machines[0].positions[1] = null; pack.machines[0].controls[1] = '';
  for (const name of ['Wave.o', 'wave.v2.o', 'wave..v3.o']) {
    pack.objects[0].name = 'custom/' + name;
    await importMachinePack(base, pack);
  }
  for (const name of ['../Wave.o', 'lib/../../Wave.o', '/Wave.o', 'C:/Wave.o']) {
    pack.objects[0].name = name;
    await assert.rejects(importMachinePack(base, pack), /unowned machine objects/);
  }
  pack.objects[0].name = 'custom/../Wave.o';
  await assert.rejects(importMachinePack(base, pack), /unowned machine objects/);
});

test('a pack machine the site already has is refused, whatever its metadata', async () => {
  const {base, pack} = await packFixture();
  base.machines.push({...pack.machines[0], origin:'catalog'});
  await assert.rejects(importMachinePack(base, pack), /custom is already one of this site's machines/);
});

// A pack's drum kit, note player and aux machine, as tooling.browser_kit.machine_entry writes them.
const AUX_INIT = JSON.stringify({platform:'OP-XY', type:'cv', version:1}, null, 2) + '\n';
const auxPreset = (id, value = 0) => JSON.stringify({params:Array(8).fill(value), platform:'OP-XY', type:id, version:1}, null, 2) + '\n';
const kitPreset = id => ({version:4, platform:'OP-XY', type:id, regions:[], engine:{params:Array(8).fill(0)}});
function asKind(m, kind) {
  const id = m.id, menu = params => `, {"type":"${id}",${params}"default_params":[0,0,0,0,0,0,0,0]}`;
  if (kind === 'drum') Object.assign(m, {kind, controls:Array.from({length:8}, (_, i) => 'K' + i),
    positions:[0, 1, 2, 3, 0, 1, 2, 3], catalog:menu(''), presets:Object.fromEntries(Array.from({length:20},
      (_, i) => ['p' + i, kitPreset(id)])),
    preview:{wasm:'', sha256:'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', graphics:{},
      defaults:Array(8).fill(0), kit:{models:3, padMix:false, selectedKey:true, groups:[{label:'A', count:1}, {label:'B-2', count:2}]}}});
  if (kind === 'player') Object.assign(m, {kind, identity:{player:null, page:null}, positions:[0, 1, null, 3],
    catalog:menu('"id":10,')});
  if (kind === 'aux') Object.assign(m, {features:['trackControl', 'auxTrack'], catalog:'',
    auxPresets:{'content/aux_presets/cv/init.json':AUX_INIT, [`content/aux_presets/${id}/warm.json`]:auxPreset(id, 7)}});
  return m;
}
// Every kind a native build makes, with the services each uses linked by the site.
async function kindsFixture() {
  const {base, pack} = await packFixture();
  await withServices(base, ['samples', 'drums', 'octaves', 'players', 'control', 'aux', 'aux_menu']);
  pack.machines.push({...pack.machines[0], id:'third', prefix:'third', asset:'third.svg'});
  pack.objects.push(await capsuleOf('third/voice.o', 'third', 'third_record'));
  asKind(pack.machines[0], 'drum'); asKind(pack.machines[1], 'player'); asKind(pack.machines[2], 'aux');
  for (const m of pack.machines) m.catalog = m.catalog.replace('"custom"', `"${m.id}"`);
  return {base, pack};
}

test('a pack carries every kind a native build makes, as the site builds them', async () => {
  const {base, pack} = await kindsFixture();
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(candidate.machines.map(m => [m.id, m.kind]), [['a', 'synth'], ['custom', 'drum'], ['another', 'player'],
    ['third', 'synth']]);
  const indent = '\n            ';
  // A player's menu entry carries its number, as an effect's does; an aux machine has none.
  assert.equal(candidate.machines[2].catalog, ',\n        {' + indent + '"type": "another",' + indent + '"id": 10,' +
    indent + '"default_params": [0, 0, 0, 0, 0, 0, 0, 0]\n        }');
  assert.equal(candidate.machines[3].catalog, '');
  const linked = linkKit(candidate, ['a', 'custom', 'another', 'third']);
  for (const id of ['custom', 'another', 'third']) assert.ok(linked.globals.has(id + '_record'));
  // A kit's presets beyond 16 install with it (presetFiles), and an aux machine's are the aux track's.
  assert.equal(Object.keys(presetFiles(candidate.machines[1])).length, 21);
  assert.deepEqual(Object.keys(presetFiles(candidate.machines[3])).sort(),
    ['content/aux_presets/cv/init.json', 'content/aux_presets/third/warm.json']);
});

test('a pack machine needs every service, define and header unit it uses to be the site\'s already', async () => {
  for (const [service, kind] of [['drums', 0], ['players', 1], ['aux', 2], ['control', 2], ['octaves', 0]]) {
    const {base, pack} = await kindsFixture();
    base.build.services = base.build.services.filter(s => s !== service);
    const id = pack.machines[kind].id;
    await assert.rejects(importMachinePack(base, pack), new RegExp(`${id} needs the ${service} service`), service);
  }
  // A player reading its track instrument needs that service, as any feature's.
  const {base:players, pack:instrument} = await kindsFixture();
  instrument.machines[1].features = ['trackInstrument'];
  await assert.rejects(importMachinePack(players, instrument), /another needs the track_instrument service/);
  const define = '-DOPXY_MODEL_EDIT=1';
  for (const change of [
    (b, p) => { p.machines[0].build = {defines:[define], headers:[]}; },
    (b, p) => { p.machines[0].build = {defines:[define], headers:[]}; b.build.defines.push('-DOPXY_KIT_CONTROLS=1'); },
    (b, p) => { p.machines[2].build = {defines:[], headers:['control_interaction']}; b.build.headers.push('sample_kernel'); },
  ]) {
    const {base, pack} = await kindsFixture(); change(base, pack);
    await assert.rejects(importMachinePack(base, pack), /needs SDK objects built (with|for)/, change.toString());
  }
  // The same, once the site has them: its SDK objects then are a native build's with the pack.
  const {base, pack} = await kindsFixture();
  pack.machines[0].build = {defines:[define], headers:[]};
  pack.machines[1].features = ['trackInstrument'];
  pack.machines[2].build = {defines:[], headers:['control_interaction']};
  base.build.defines.push(define); base.build.headers.push('control_interaction');
  await withServices(base, ['track_instrument']);
  await importMachinePack(base, pack);
});

// A hook several services share enters one handler per service (hookSymbol): a site with a
// track stage and no drum sends links only the stage's, under the track stage's objects.
test('a pack machine with a track stage imports where the site links the handler its hooks enter', async () => {
  const {base, pack} = await packFixture();
  pack.machines[0].features = ['trackStage'];
  const call = base.profile.patches.find(e => e.kind === 'hook' && e.service === 'track_call');
  // The site's stage objects (tooling.native.UNIT_SERVICES): the stage's handlers, none tagged track_call.
  for (const symbol of new Set([call.symbols.track_stage, ...base.profile.patches
    .filter(e => e.kind === 'hook' && e.service === 'track_stage').map(e => e.symbol)]))
    base.objects.push({...await capsuleOf('sdk/stage_' + symbol + '.o', null, symbol), service:'track_stage'});
  base.build.services.push('track_stage', 'track_call');
  assert.ok(!base.objects.some(o => o.service === 'track_call'));
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(candidate.machines.map(m => m.id), ['a', 'custom', 'another']);
  // Without the handler the call hook enters, the same site refuses it, whatever else it links.
  const without = structuredClone(base);
  without.objects = without.objects.filter(o => o.name !== 'sdk/stage_' + call.symbols.track_stage + '.o');
  without.objects.push({...await capsuleOf('sdk/sends.o', null, call.symbols.mixer), service:'mixer'});
  await assert.rejects(importMachinePack(without, pack), /custom needs the track_call service, which this site does not link/);
});

// Its build record naming a service is not enough: every hook the service switches on must find
// its handler among the site's objects, as a native build links them.
test('a pack machine is refused where the site records a hooked service but lacks its handlers', async () => {
  for (const [service, id] of [['telemetry', 'third'], ['device_identity', 'custom'], ['drums', 'custom'], ['players', 'another']]) {
    const {base, pack} = await kindsFixture();
    pack.machines[2].features = ['trackControl', 'auxTrack', 'audioTransport'];
    pack.machines[0].features = ['deviceIdentity'];
    await withServices(base, ['telemetry', 'audio_tick', 'device_identity', 'parameter_receive']);
    const handlers = new Set(base.profile.patches.filter(e => e.kind === 'hook' && e.service === service)
      .flatMap(e => [e.symbol, ...Object.values(e.symbols ?? {})]));
    assert.ok(handlers.size > 0, service);
    const at = base.objects.findIndex(o => o.name === 'sdk/' + service + '.o');
    base.objects[at] = {...await capsuleOf('sdk/' + service + '.o', null, 'svc_' + service), service};
    assert.ok(base.build.services.includes(service), service);
    await assert.rejects(importMachinePack(base, pack), new RegExp(`${id} needs the ${service} service, which this site does not link`), service);
  }
});

// A synth or effect showing its own audio (audioTransport), a machine of any kind reading the
// device identity (deviceIdentity) and a note player drawing its own page, as machine_entry
// writes them: each imports where the site links what it uses, and names the service otherwise.
test('pack machines with audio snapshots, the device identity or a drawn player page import as the site builds them', async () => {
  const {base, pack} = await kindsFixture();
  const {auxPresets, ...synth} = pack.machines[2];
  const effect = {...synth, id:'fourth', prefix:'fourth', asset:'fourth.svg', kind:'effect',
    identity:{effect:null, page:21}, controls:['A'], positions:[0], features:['audioTransport', 'deviceIdentity'],
    catalog:', {"type":"fourth","id":21,"default_params":[0,0,0,0,0,0,0,0]}'};
  pack.machines.push(effect);
  pack.objects.push(await capsuleOf('fourth/voice.o', 'fourth', 'fourth_record'));
  pack.machines[2].features = ['trackControl', 'auxTrack', 'audioTransport'];
  pack.machines[0].features = ['deviceIdentity'];
  Object.assign(pack.machines[1], {features:['deviceIdentity'], artwork:'<rect id="panel" width="1" height="1"/>',
    preview:{wasm:'', sha256:'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855', graphics:{},
      defaults:Array(4).fill(0), player:true}});
  await assert.rejects(importMachinePack(base, pack), /needs the (telemetry|device_identity|parameter_receive) service/);
  for (const [service, id] of [['telemetry', 'third'], ['audio_tick', 'third'], ['device_identity', 'custom'], ['parameter_receive', 'custom']]) {
    const {base:site} = await kindsFixture();
    await withServices(site, ['telemetry', 'audio_tick', 'device_identity', 'parameter_receive'].filter(s => s !== service));
    await assert.rejects(importMachinePack(site, pack), new RegExp(`needs the ${service} service`), service);
  }
  await withServices(base, ['telemetry', 'audio_tick', 'device_identity', 'parameter_receive']);
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(candidate.machines.map(m => m.id), ['a', 'custom', 'another', 'third', 'fourth']);
  // A player's preview is a drawn page's, with its artwork; only a player's is marked one.
  for (const change of [p => { delete p.machines[1].preview.player; }, p => { delete p.machines[1].artwork; },
    p => { p.machines[0].preview.player = true; }, p => { p.machines[1].features = ['audioTransport']; },
    p => { p.machines[0].features = ['audioTransport']; }]) {
    const changed = structuredClone(pack); change(changed);
    await assert.rejects(importMachinePack(base, changed), /preview|features/, change.toString());
  }
});

test('a pack machine needs its services, defines and headers in its author build record', async () => {
  for (const change of [p => { p.build.services = p.build.services.filter(s => s !== 'drums'); },
    p => { p.machines[1].build = {defines:['-DOPXY_PLAYER_INSTRUMENT=1'], headers:[]}; p.build.defines = []; },
    p => { p.machines[2].build = {defines:[], headers:['control_interaction']}; p.build.headers = []; }]) {
    const {base, pack} = await kindsFixture(); change(pack);
    await assert.rejects(importMachinePack(base, pack), /Invalid machine build/, change.toString());
  }
});

test('packs and sites without a valid build record are refused', async () => {
  for (const [change, error] of [
    [(b, p) => { delete p.build; }, /earlier Open-XY release/],
    [(b, p) => { p.build.extra = []; }, /Unsupported machine pack/],
    [(b, p) => { p.build.services = 'drums'; }, /Unsupported machine pack/],
    // A record of each kind's own unit defines: machines' own units take their own alone now.
    [(b, p) => { p.build.unitDefines = {}; }, /Unsupported machine pack/],
    [(b, p) => { p.build.defines = [1]; }, /Unsupported machine pack/],
    [(b, p) => { delete b.build; }, /Export its kit again/],
    [(b, p) => { b.build = null; }, /Invalid kit build|Export its kit again/],
    [(b, p) => { p.machines[0].build = {defines:[], headers:[]}; }, /Invalid machine build/],
    [(b, p) => { p.machines[0].build = {defines:['x']}; }, /Invalid machine build/],
  ]) {
    const {base, pack} = await kindsFixture(); change(base, pack);
    await assert.rejects(importMachinePack(base, pack), error, change.toString());
  }
});

// Every machine compiles its own units one section per function exactly when its build offers hot_code
// (tooling.native.hot_code_offered: the build record's defines hold OPXY_HOT_CODE), whether or not it lists hot
// functions: a pack's machines import only into a site built the same way, named by the first of them.
const HOT = '-DOPXY_HOT_CODE=1';
test('pack machines import only into a site that offers hot code exactly when their pack collection did', async () => {
  for (const [site, author] of [[true, false], [false, true]]) for (const listed of [false, true]) {
    const {base, pack} = await kindsFixture();
    if (site) base.build.defines.push(HOT);
    if (author) pack.build.defines.push(HOT);
    if (listed) pack.machines[0].hotFunctions = true;
    await assert.rejects(importMachinePack(base, pack), new RegExp(`${pack.machines[0].id} comes from a pack exported ` +
      `from a collection that ${author ? 'offers' : 'does not offer'} hot code, which this site ` +
      `${site ? 'offers' : 'does not'}`), `site ${site}, listed ${listed}`);
  }
  for (const hot of [false, true]) for (const listed of [false, true]) {
    const {base, pack} = await kindsFixture();
    if (hot) { base.build.defines.push(HOT); pack.build.defines.push(HOT); }
    if (listed) pack.machines[0].hotFunctions = true;
    await importMachinePack(base, pack);
  }
  const {base, pack} = await kindsFixture();
  pack.machines[0].hotFunctions = 1;
  await assert.rejects(importMachinePack(base, pack), /Invalid machine hot functions/);
});

test('a sealed pack imports only into a site that offers hot code exactly when its pack collection did', async () => {
  for (const [site, author] of [[true, false], [false, true]]) {
    const {base, pack} = await packFixture(), other = await secondPack(pack);
    if (site) base.build.defines.push(HOT);
    if (author) pack.build.defines.push(HOT);
    const sealed = readSealedPack(await sealPack(packZip(pack), UNLOCK));
    const unlocked = await unlockSealedPack(sealed, UNLOCK);
    const refused = new RegExp(`^Error: custom comes from a pack exported from a collection that ` +
      `${author ? 'offers' : 'does not offer'} hot code, which this site ${site ? 'offers' : 'does not'}`);
    await assert.rejects(importMachinePack(base, unlocked), refused);
    // Alone it is left to importMachinePack's own checks; joined with a pack built as the site is, it is refused by name.
    assert.equal(combineMachinePacks([unlocked], base), unlocked);
    const matching = {...other, build:{...other.build, defines:other.build.defines.filter(d => d !== HOT).concat(site ? [HOT] : [])}};
    assert.throws(() => combineMachinePacks([matching, unlocked], base), refused);
    // Joined without the site, packs built differently are refused rather than hidden in one build.
    assert.throws(() => combineMachinePacks([matching, unlocked]), /differ in hot code/);
    await importMachinePack(base, combineMachinePacks([matching], base));
  }
  // A pack from another release that also differs in hot code gets the release's message first, as on its own
  // (plain or sealed) and joined.
  {
    const {base, pack} = await packFixture(), other = await secondPack(pack);
    const earlier = {...pack, version:'0.0.1', build:{...pack.build, defines:[...pack.build.defines, HOT]}};
    const release = /^Error: This pack targets a different Open-XY release or SDK revision/;
    await assert.rejects(importMachinePack(base, combineMachinePacks([earlier], base)), release);
    const sealedEarlier = await unlockSealedPack(readSealedPack(await sealPack(packZip(earlier), UNLOCK)), UNLOCK);
    await assert.rejects(importMachinePack(base, combineMachinePacks([sealedEarlier], base)), release);
    const otherEarlier = {...other, version:'0.0.1', build:earlier.build};
    assert.throws(() => combineMachinePacks([earlier, otherEarlier], base), release);
    // Joined, a first machine that is no machine ID is never named.
    const unnamed = {...other, machines:[{...other.machines[0], id:undefined}, other.machines[1]],
      build:{...other.build, defines:[...other.build.defines, HOT]}};
    assert.throws(() => combineMachinePacks([pack, unnamed], base), /^Error: Invalid custom machines$/);
  }
  // Built as the site is, it imports.
  const {base, pack} = await packFixture();
  base.build.defines.push(HOT); pack.build.defines.push(HOT);
  const unlocked = await unlockSealedPack(readSealedPack(await sealPack(packZip(pack), UNLOCK)), UNLOCK);
  await importMachinePack(base, combineMachinePacks([unlocked], base));
});

test('pack drum kits, players and aux machines are checked as their kinds are built', async () => {
  for (const [change, error] of [
    // A kit has eight controls on positions; a player's menu number is a stock player type's.
    [p => { p.machines[0].controls.pop(); p.machines[0].positions.pop(); }, /controls/],
    [p => { p.machines[0].positions[2] = null; }, /controls/],
    [p => { p.machines[1].catalog = p.machines[1].catalog.replace('"id":10', '"id":4'); }, /menu/],
    [p => { p.machines[1].catalog = p.machines[1].catalog.replace('"id":10,', ''); }, /menu/],
    [p => { p.machines[0].catalog = p.machines[0].catalog.replace('{', '{"id":3,'); }, /menu/],
    // Presets are an instrument's; an aux machine's are its aux track's.
    [p => { p.machines[1].presets = {a:kitPreset('another')}; }, /presets/],
    [p => { p.machines[1].presetDefaults = {volume:-1}; }, /preset volume/],
    [p => { p.machines[2].presetDefaults = {amp:{gate:1}}; }, /preset amp/],
    [p => { p.machines[2].presets = {a:kitPreset('third')}; }, /aux machine/],
    [p => { p.machines[2].catalog = ', {"type":"third","default_params":[0,0,0,0,0,0,0,0]}'; }, /aux machine/],
    [p => { p.machines[1].auxPresets = p.machines[2].auxPresets; }, /aux machine/],
    [p => { delete p.machines[2].auxPresets; }, /aux machine/],
    [p => { delete p.machines[2].auxPresets['content/aux_presets/cv/init.json']; }, /aux machine/],
    [p => { p.machines[2].auxPresets['content/aux_presets/third/x.json'] = auxPreset('custom'); }, /aux machine/],
    [p => { p.machines[2].auxPresets['content/aux_presets/third/x.json'] = auxPreset('third', 32768); }, /aux machine/],
    [p => { p.machines[2].auxPresets['content/aux_presets/third/x.json'] = '{"params":[],"x":"<script>"}'; }, /aux machine/],
    [p => { p.machines[2].auxPresets['content/aux_presets/cv/x.json'] = AUX_INIT; }, /aux machine/],
    // An aux preset's file stays in its machine's folder, under a preset name (packAuxPresets).
    ...['content/aux_presets/third/../a/p0.json', 'content/aux_presets/third/../../../x.json',
      'content/aux_presets/third/sub/x.json'].map(path =>
      [p => { p.machines[2].auxPresets[path] = auxPreset('third'); }, /aux machine/]),
    [p => { p.machines[2].auxPresets['content/aux_presets/third/x.json'] = auxPreset('third') + ' '.repeat(2048); }, /aux machine/],
    [p => { p.machines[2].features = ['auxTrack']; }, /features/],
    // An aux machine named as the stock role it takes over (tooling.adapters.check_track_controls).
    [p => { const m = p.machines[2]; Object.assign(m, {id:'cv', prefix:'cv', asset:'cv.svg', auxPresets:{
      'content/aux_presets/cv/init.json':AUX_INIT}}); p.objects[2] = {...p.objects[2], owner:'cv', name:'cv/voice.o'}; }, /aux machine/],
    // Only its kind's defines, the kit controls' exactly with that feature, and the shared headers.
    [p => { p.machines[2].build = {defines:['-DOPXY_PLAYER_INSTRUMENT=1'], headers:[]}; }, /machine build/],
    // A player's track instrument is a feature: its define is its own units' alone.
    [p => { p.machines[1].build = {defines:['-DOPXY_PLAYER_INSTRUMENT=1'], headers:[]}; }, /machine build/],
    [p => { p.machines[0].features = ['trackInstrument']; }, /features/],
    [p => { p.machines[0].build = {defines:['-DOPXY_KIT_CONTROLS=1'], headers:[]}; }, /machine build/],
    [p => { p.machines[0].build = {defines:['-DOPXY_MODEL_EDIT=1', '-DOPXY_MODEL_EDIT=1'], headers:[]}; }, /machine build/],
    [p => { p.machines[1].build = {defines:[], headers:['other']}; }, /machine build/],
    // A kit's features are a kit's, and its preview tells its models as its features do.
    [p => { p.machines[0].features = ['trackStage']; }, /features/],
    [p => { p.machines[1].features = ['hidePages']; }, /features/],
    [p => { p.machines[0].features = ['ampEnvelope']; }, /features/],
    [p => { p.machines[0].preview.kit.padMix = true; }, /preview/],
    [p => { p.machines[0].preview.kit.models = 65; }, /preview/],
    [p => { p.machines[0].preview.kit.padVolume = true; }, /preview/],
    [p => { p.machines[0].preview.kit.groups[0].label = '<b>'; }, /preview/],
    [p => { p.machines[0].preview.kit.groups[0].count = 2; }, /preview/],
    [p => { delete p.machines[0].preview.kit; }, /preview/],
    [p => { p.machines[1].preview = p.machines[0].preview; }, /preview/],
    [p => { p.machines[0].presets = Object.fromEntries(Array.from({length:65}, (_, i) => ['p' + i, kitPreset('custom')])); }, /presets/],
  ]) {
    const {base, pack} = await kindsFixture(); change(pack);
    await assert.rejects(importMachinePack(base, pack), error, change.toString());
  }
  // A kit with the drum-kit controls, an aux machine without presets of its own and 64 presets.
  const {base, pack} = await kindsFixture();
  await withServices(base, ['kit_controls', 'amp_envelope']);
  base.build.defines.push('-DOPXY_KIT_CONTROLS=1');
  Object.assign(pack.machines[0], {features:['kitControls', 'ampEnvelope'], build:{defines:['-DOPXY_KIT_CONTROLS=1'], headers:[]},
    presets:Object.fromEntries(Array.from({length:64}, (_, i) => ['p' + i, kitPreset('custom')]))});
  pack.machines[0].preview.kit.padVolume = true;
  delete pack.machines[2].auxPresets['content/aux_presets/third/warm.json'];
  await importMachinePack(base, pack);
});

test('a pack may not hold more players than stock numbers alongside the site machines', async () => {
  const {base, pack} = await kindsFixture();
  for (let i = 0; i < 26; i++) base.machines.push({...machine('q' + i, null, null), kind:'player', identity:{player:null, page:null},
    catalog:`, {"type":"q${i}","id":10,"default_params":[0,0,0,0,0,0,0,0]}`});
  await assert.rejects(importMachinePack(base, pack), /cannot all be numbered/);
  base.machines.pop();
  await importMachinePack(base, pack);
});

// A site kit's variants (tooling.browser_kit.kit_variants): its objects as a native build of its
// collection with pack machines adding a define, a header-tied unit or a service compiles them.
const KIT = '-DOPXY_KIT_CONTROLS=1', ME = '-DOPXY_MODEL_EDIT=1', CI = 'control_interaction';
async function variantOf(name, owner, symbol, builds, extra = {}) {
  return {...await capsuleOf(name, owner, symbol), builds, ...extra};
}
// The kinds fixture's site with a player of its own, the fallback the kit controls' entry points
// resolve to, and variants: its memory unit for each define set, its startup reshaped by the last
// control touched, the track instrument's, the kit controls' and the played pad's units, an
// arithmetic runtime member and the kit controls' fallbacks. Its player's own object has none.
async function variantFixture() {
  const {base, pack} = await kindsFixture();
  base.machines.push({...machine('sitep', null, null), kind:'player', identity:{player:null, page:null},
    catalog:', {"type":"sitep","id":10,"default_params":[0,0,0,0,0,0,0,0]}'});
  base.objects.splice(1, 0, await capsuleOf('sitep/player_object.o', 'sitep', 'sitep_entry'));
  base.objects.push(await capsuleOf('sdk/absent.o', null, 'kit_absent'));
  base.build.services.sort();
  base.variants = {
    build:{services:['kit_controls', 'played_pad', 'track_instrument'], defines:[KIT, ME], headers:[CI]},
    order:['sdk/memory.o', 'sdk/startup.o', 'sdk/samples.o', 'sdk/drums.o', 'sdk/kit_controls.o', 'sdk/played_pad.o',
      'sdk/octaves.o', 'sdk/players.o', 'sdk/track_instrument.o', 'sdk/control.o', 'sdk/aux.o', 'sdk/aux_menu.o', 'sdk/absent.o'],
    shapes:{[CI]:['sdk/startup.o']},
    serviceFallbacks:{kit_controls:{kit_controls:{sdk_drum_kit_unpack:'kit_absent'}}},
    objects:[
      await variantOf('sdk/memory.o', null, 'share_me', [{defines:[ME]}]),
      await variantOf('sdk/memory.o', null, 'share_kit', [{defines:[KIT]}, {defines:[KIT, ME]}]),
      await variantOf('sdk/startup.o', null, 'start_ci', [{defines:[], headers:[CI]}, {defines:[ME], headers:[CI]}]),
      await variantOf('sdk/track_instrument.o', null, 'svc_track_instrument', [{defines:[]}, {defines:[ME]},
        {defines:[KIT]}, {defines:[KIT, ME]}], {service:'track_instrument'}),
      await variantOf('sdk/kit_controls.o', null, 'svc_kit_controls', [{defines:[KIT]}, {defines:[KIT, ME]}],
        {service:'kit_controls'}),
      await variantOf('sdk/played_pad.o', null, 'svc_played_pad', [{defines:[]}, {defines:[ME]}, {defines:[KIT]},
        {defines:[KIT, ME]}], {service:'played_pad'}),
      {...await capsuleOf('sdk/runtime/_divsi3.o', null, '___divsi3'), runtime:true},
    ]};
  return {base, pack};
}
const kitControls = m => {
  Object.assign(m, {features:['kitControls'], build:{defines:[KIT], headers:[]}});
  m.preview.kit.padVolume = true;
};
const symbolsOf = (kit, name) => kit.objects.find(o => o.name === name).symbols.filter(s => s.section && s.binding === 1)
  .map(s => s.name);

test('variantBuild and tooling.machine_pack.variant_build agree on the shared cases', () => {
  const {cases} = JSON.parse(readFileSync(new URL('./fixtures/kit_variants.json', import.meta.url), 'utf8'));
  assert.ok(cases.length >= 10);
  for (const c of cases) assert.deepEqual(variantBuild(c.site, c.carried, c.machines), c.expected, c.name);
});

test("a pack machine needing what the site's variants carry swaps them in for every selection", async () => {
  const {base, pack} = await variantFixture(), before = structuredClone(base);
  kitControls(pack.machines[0]);
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(base, before);
  // The kit controls' define and service: their unit in link order, the memory unit built with the
  // define, the startup and the site's player as they were, the runtime member and the fallbacks.
  assert.deepEqual(candidate.build, {...base.build, services:[...base.build.services, 'kit_controls'].sort(), defines:[KIT]});
  assert.deepEqual(candidate.objects.map(o => o.name), ['a/voice.o', 'sitep/player_object.o', 'custom/voice.o',
    'another/voice.o', 'third/voice.o', 'sdk/memory.o', 'sdk/startup.o', 'sdk/samples.o', 'sdk/drums.o',
    'sdk/kit_controls.o', 'sdk/octaves.o', 'sdk/players.o', 'sdk/control.o', 'sdk/aux.o', 'sdk/aux_menu.o', 'sdk/absent.o',
    'sdk/runtime/_divsi3.o']);
  assert.deepEqual(symbolsOf(candidate, 'sdk/memory.o'), ['share_kit']);
  assert.deepEqual(symbolsOf(candidate, 'sdk/startup.o'), ['start']);
  assert.deepEqual(symbolsOf(candidate, 'sitep/player_object.o'), ['sitep_entry']);
  assert.deepEqual(candidate.serviceFallbacks, base.variants.serviceFallbacks.kit_controls);
  assert.equal(candidate.variants, undefined);
  // Every selection links them, the pack's kit or not; only a selection with that kit links its service.
  assert.ok(linkKit(candidate, ['a', 'custom']).globals.has('svc_kit_controls'));
  const alone = linkKit(candidate, ['a']);
  assert.ok(alone.globals.has('share_kit') && !alone.globals.has('svc_kit_controls'));
  assert.equal(alone.aliases.get('sdk_drum_kit_unpack'), alone.globals.get('kit_absent'));
  // A kit missing a service's unit for the build it would need is refused rather than linked without it.
  const {base:short, pack:again} = await variantFixture();
  kitControls(again.machines[0]);
  short.variants.objects[4].builds = [{defines:[KIT, ME]}];
  await assert.rejects(importMachinePack(short, again), /Invalid kit variants/);
});

test("a pack player declaring its track instrument links the carried unit alone, and a header its reshaped units", async () => {
  const {base, pack} = await variantFixture();
  pack.machines[1].features = ['trackInstrument'];
  pack.machines[2].build = {defines:[], headers:[CI]};
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(candidate.build, {...base.build, services:[...base.build.services, 'track_instrument'].sort(), headers:[CI]});
  // A kit missing a reshaped unit for the build it would need is refused rather than linked with the site's.
  {
    const {base:short, pack:again} = await variantFixture();
    again.machines[2].build = {defines:[], headers:[CI]};
    short.variants.objects[2].builds = [{defines:[ME], headers:[CI]}];
    await assert.rejects(importMachinePack(short, again), /Invalid kit variants/);
  }
  // The site's own player and SDK objects stay as they are; the track instrument's unit is added in link order.
  assert.deepEqual(symbolsOf(candidate, 'sitep/player_object.o'), ['sitep_entry']);
  assert.deepEqual(symbolsOf(candidate, 'sdk/memory.o'), ['share']);
  assert.deepEqual(symbolsOf(candidate, 'sdk/startup.o'), ['start_ci']);
  assert.deepEqual(candidate.objects.map(o => o.name).filter(name => name.startsWith('sdk/')), ['sdk/memory.o',
    'sdk/startup.o', 'sdk/samples.o', 'sdk/drums.o', 'sdk/octaves.o', 'sdk/players.o', 'sdk/track_instrument.o',
    'sdk/control.o', 'sdk/aux.o', 'sdk/aux_menu.o', 'sdk/absent.o', 'sdk/runtime/_divsi3.o']);
  assert.ok(!candidate.objects.some(o => o.name === 'sdk/played_pad.o' || o.name === 'sdk/kit_controls.o'));
  assert.equal(candidate.serviceFallbacks, undefined);
  // Only a selection with that player links its service; every selection links the reshaped startup.
  assert.ok(linkKit(candidate, ['a', 'another']).globals.has('svc_track_instrument'));
  const own = linkKit(candidate, ['a', 'sitep']);
  assert.ok(!own.globals.has('svc_track_instrument') && own.globals.has('start_ci') && !own.globals.has('start'));
  // With the kit controls too: the header's reshaped startup has no variant for that build, so the
  // kit is refused rather than linked with the site's startup; with one, it is swapped in.
  kitControls(pack.machines[0]);
  await assert.rejects(importMachinePack(base, pack), /Invalid kit variants/);
  base.variants.objects[2].builds.push({defines:[KIT], headers:[CI]});
  const both = await importMachinePack(base, pack);
  assert.deepEqual(both.build.defines, [KIT]);
  assert.deepEqual(symbolsOf(both, 'sdk/memory.o'), ['share_kit']);
  assert.deepEqual(symbolsOf(both, 'sdk/startup.o'), ['start_ci']);
  assert.deepEqual(symbolsOf(both, 'sitep/player_object.o'), ['sitep_entry']);
  assert.ok(linkKit(both, ['custom', 'another']).globals.has('svc_track_instrument'));
});

test('a pack the site has everything for, or not enough, links its kit as it is', async () => {
  // Adding nothing: the site's objects, whatever variants it carries, with the runtime members they
  // carry, which a link takes only for an object that needs one.
  const {base, pack} = await variantFixture();
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(candidate.build, base.build);
  assert.deepEqual(candidate.objects.map(o => [o.name, o.sha256]).filter(([name]) => !name.match(/^(custom|another|third)\//)),
    [...base.objects.map(o => [o.name, o.sha256]), ['sdk/runtime/_divsi3.o', base.variants.objects[6].sha256]]);
  assert.equal(candidate.serviceFallbacks, undefined);
  // The site's own selections link as they did before the import: no runtime member is taken.
  const before = await openKit({...base, variants:undefined});
  for (const selection of [['a'], ['sitep'], ['a', 'sitep']]) {
    const linked = linkKit(candidate, selection);
    assert.deepEqual(linked.module, linkKit(before, selection).module);
    assert.ok(!linked.globals.has('___divsi3'));
  }
  // A site without a pack: its variants change none of its images.
  const site = await openKit(base), plain = await openKit({...base, variants:undefined});
  for (const selection of [['a'], ['sitep'], ['a', 'sitep']])
    assert.deepEqual(linkKit(site, selection).module, linkKit(plain, selection).module);
  // What the variants do not carry is refused as before.
  for (const [change, error] of [
    [p => { Object.assign(p.machines[0], {features:['kitControls', 'ampEnvelope'], build:{defines:[KIT], headers:[]}});
      p.machines[0].preview.kit.padVolume = true; }, /custom needs the amp_envelope service, which this site does not link/],
    [p => { p.machines[2].build = {defines:[], headers:['sample_kernel']}; }, /third needs SDK objects built for opxy\/sample_kernel.hpp/],
  ]) {
    const {base, pack} = await variantFixture(); change(pack);
    await assert.rejects(importMachinePack(base, pack), error, change.toString());
  }
  // A site whose variants leave the track instrument out refuses a player declaring it.
  const {base:without, pack:player} = await variantFixture();
  without.variants.build.services = without.variants.build.services.filter(s => s !== 'track_instrument');
  without.variants.objects.splice(3, 1);
  without.variants.order = without.variants.order.filter(name => name !== 'sdk/track_instrument.o');
  await importMachinePack(without, player);
  player.machines[1].features = ['trackInstrument'];
  await assert.rejects(importMachinePack(without, player), /another needs the track_instrument service, which this site does not link/);
});

test("a site kit exported before carried services brought others' fallbacks opens and imports as before", async () => {
  // Its variants kept each carried service's own fallbacks flat.
  const {base, pack} = await variantFixture(), {base:old} = await variantFixture();
  old.variants.serviceFallbacks = {kit_controls:{sdk_drum_kit_unpack:'kit_absent'}};
  const before = structuredClone(old);
  await openKit(old);
  kitControls(pack.machines[0]);
  const candidate = await importMachinePack(old, pack);
  assert.deepEqual(old, before);
  assert.deepEqual(candidate, await importMachinePack(base, pack));
  assert.deepEqual(candidate.serviceFallbacks, {kit_controls:{sdk_drum_kit_unpack:'kit_absent'}});
});

test('a kit with malformed variants is refused', async () => {
  for (const change of [
    v => { v.extra = 1; }, v => { delete v.shapes; }, v => { v.build.services.push('drums'); },
    v => { v.build.services.push('unknown'); }, v => { v.build.defines.push('-DOTHER=1'); },
    v => { v.build.headers.push('other'); }, v => { v.order.reverse(); }, v => { v.order.pop(); },
    v => { v.shapes.other = ['sdk/startup.o']; }, v => { v.shapes[CI] = ['sdk/elsewhere.o']; },
    v => { v.serviceFallbacks.drums = {x:'kit_absent'}; }, v => { v.serviceFallbacks.kit_controls.x = 1; },
    v => { v.serviceFallbacks.kit_controls.kit_controls.x = 1; }, v => { v.serviceFallbacks.kit_controls.unknown = {x:'kit_absent'}; },
    v => { v.serviceFallbacks.kit_controls = {sdk_drum_kit_unpack:''}; },
    v => { v.serviceFallbacks.kit_controls = {sdk_drum_kit_unpack:'kit_absent', x:{}}; },
    v => { v.objects[0].sha256 = '0'.repeat(64); }, v => { v.objects[0].bytes = v.objects[1].bytes; },
    v => { v.objects[0].builds = []; }, v => { v.objects[0].builds[0].defines = ['-DOTHER=1']; },
    v => { v.objects[0].builds[0].extra = 1; }, v => { v.objects[0].owner = 'a'; },
    v => { v.objects[0].service = 'samples'; }, v => { v.objects[1].builds.push({defines:[ME]}); },
    v => { v.objects[2].builds[0].headers = ['sample_kernel']; }, v => { v.objects[0].builds[0].headers = [CI]; },
    v => { v.objects[3].owner = 'a'; }, v => { v.objects[3].builds[0].defines = [KIT]; },
    v => { v.objects[3].name = 'sitep/other.o'; }, v => { v.objects[4].service = 'drums'; },
    // A machine's own object: machines' own units are the same in every build.
    v => { v.objects.push({...v.objects[3], name:'sitep/player_object.o', owner:'sitep', service:undefined, builds:[{defines:[ME]}]}); },
    v => { delete v.objects[3].service; },
    v => { v.objects[4].name = 'sdk/unlisted.o'; }, v => { delete v.objects[5].service; },
    v => { v.objects[6].name = 'sdk/runtime/_divsi3.o/../x.o'; }, v => { v.objects[6].builds = [{defines:[]}]; },
    v => { v.objects[0].name = 'sdk/runtime/_x.o'; },
    // A site object's variant built as the site's own: it would replace it in every build.
    v => { v.objects[0].builds = [{defines:[]}]; },
    v => { v.build.services.push('control'); }, v => { v.build.headers.push('sample_kernel'); },
    v => { v.objects.splice(5, 1); },
  ]) {
    const {base, pack} = await variantFixture(); change(base.variants);
    await assert.rejects(openKit(base), /Invalid kit variants|hash mismatch/, change.toString());
    await assert.rejects(importMachinePack(base, pack), /Invalid kit variants|hash mismatch/, change.toString());
  }
  // Variants need the site's build record.
  const {base} = await variantFixture();
  delete base.build;
  await assert.rejects(openKit(base), /Invalid kit variants/);
});

// A site that links none of the services a machine of any kind may switch on by a feature alone,
// whose variants carry them (tooling.native.VARIANT_SERVICES: null): the audio snapshots', the
// track stage's and the device identity's units, each defining its marker and the handlers its
// services' hooks enter, the two services with hooks only (the track call, the global parameter
// receiver), the fallbacks the track stage and the device identity bring, and a soft-float runtime
// member no site object needs.
const FEATURE_SERVICES = ['audio_tick', 'device_identity', 'parameter_receive', 'telemetry', 'track_call', 'track_stage'];
async function featureFixture() {
  const {base, pack} = await packFixture();
  base.objects.push(await capsuleOf('sdk/absent.o', null, 'kit_absent'));
  const handlers = service => [...new Set(base.profile.patches.filter(e => e.kind === 'hook')
    .flatMap(e => [...(e.service === service && !e.symbols ? [e.symbol] : []), ...(e.symbols?.[service] ? [e.symbols[service]] : [])]))];
  const unit = async service => ({...await variantOf('sdk/' + service + '.o', null, ['svc_' + service, ...handlers(service)],
    [{defines:[]}]), service});
  base.variants = {
    build:{services:[...FEATURE_SERVICES], defines:[], headers:[]},
    order:['sdk/memory.o', 'sdk/startup.o', 'sdk/telemetry.o', 'sdk/track_stage.o', 'sdk/device_identity.o', 'sdk/absent.o'],
    shapes:{},
    serviceFallbacks:{track_stage:{mixer:{sdk_mixer_begin:'kit_absent'}}, device_identity:{master_bus:{sdk_master_receive:'kit_absent'}}},
    objects:[await unit('telemetry'), await unit('track_stage'), await unit('device_identity'),
      {...await capsuleOf('sdk/runtime/_div_sf.o', null, '___divsf3'), runtime:true}]};
  return {base, pack};
}

test("a pack machine's audio snapshots, track stage, device identity and float maths link what the site's variants carry", async () => {
  const {base, pack} = await featureFixture();
  pack.machines[0].features = ['audioTransport'];
  pack.machines[1].features = ['trackStage', 'deviceIdentity'];
  // The second machine divides floats: the runtime member no site object needs.
  pack.objects[1] = await capsuleOf('another/voice.o', 'another', 'another_record', ['___divsf3']);
  const candidate = await importMachinePack(base, pack);
  assert.deepEqual(candidate.build, {services:FEATURE_SERVICES, defines:[], headers:[]});
  assert.deepEqual(candidate.objects.map(o => o.name), ['a/voice.o', 'custom/voice.o', 'another/voice.o', 'sdk/memory.o',
    'sdk/startup.o', 'sdk/telemetry.o', 'sdk/track_stage.o', 'sdk/device_identity.o', 'sdk/absent.o', 'sdk/runtime/_div_sf.o']);
  assert.deepEqual(candidate.serviceFallbacks, {mixer:{sdk_mixer_begin:'kit_absent'}, master_bus:{sdk_master_receive:'kit_absent'}});
  // Each service's units and the runtime member link only with the machine that needs them.
  const site = linkKit(candidate, ['a']);
  assert.ok(!['svc_telemetry', 'svc_track_stage', 'svc_device_identity', '___divsf3'].some(s => site.globals.has(s)));
  assert.deepEqual(site.module, linkKit(await openKit({...base, variants:undefined}), ['a']).module);
  const snapshots = linkKit(candidate, ['a', 'custom']);
  assert.ok(snapshots.globals.has('svc_telemetry') && !snapshots.globals.has('svc_track_stage') && !snapshots.globals.has('___divsf3'));
  const stage = linkKit(candidate, ['another']);
  assert.ok(stage.globals.has('svc_track_stage') && stage.globals.has('svc_device_identity') && stage.globals.has('___divsf3'));
  assert.ok(!stage.globals.has('svc_telemetry'));
  // The track call's hook enters the track stage's handler, the parameter receiver's the identity's.
  for (const service of ['track_call', 'parameter_receive']) {
    const edit = base.profile.patches.find(e => e.service === service && e.kind === 'hook');
    assert.ok(stage.globals.has(hookSymbol(edit, stage.services)), service);
  }
  // Without the mixer or a master bus, their entry points fall back.
  assert.equal(stage.aliases.get('sdk_mixer_begin'), stage.globals.get('kit_absent'));
  assert.equal(stage.aliases.get('sdk_master_receive'), stage.globals.get('kit_absent'));
});

test('a site whose variants leave a feature service out refuses a pack machine needing it', async () => {
  const partners = {telemetry:'audio_tick', track_stage:'track_call', device_identity:'parameter_receive'};
  for (const [service, feature] of [['telemetry', 'audioTransport'], ['track_stage', 'trackStage'],
    ['device_identity', 'deviceIdentity']]) {
    const {base, pack} = await featureFixture();
    const v = base.variants;
    v.build.services = v.build.services.filter(s => s !== service && s !== partners[service]);
    v.objects = v.objects.filter(o => o.service !== service);
    v.order = v.order.filter(name => name !== 'sdk/' + service + '.o');
    delete v.serviceFallbacks[service];
    await importMachinePack(base, pack);
    pack.machines[0].features = [feature];
    // As a kit exported before its variants carried the service: exporting the site's kit again helps.
    await assert.rejects(importMachinePack(base, pack),
      /custom needs the \w+ service, which this site does not link.*export the site's kit again\.$/, service);
  }
  // A service with hooks only is never carried without the one whose handlers they enter.
  const {base} = await featureFixture();
  base.variants.build.services = base.variants.build.services.filter(s => s !== 'track_stage');
  base.variants.objects = base.variants.objects.filter(o => o.service !== 'track_stage');
  base.variants.order = base.variants.order.filter(name => name !== 'sdk/track_stage.o');
  delete base.variants.serviceFallbacks.track_stage;
  await assert.rejects(openKit(base), /Invalid kit variants/);
});

test('pack artwork and its grayscale variant may each hold up to 128 KiB, as in any build', async () => {
  const art = size => '<g id="panel"><!--' + 'x'.repeat(size - 25) + '--></g>';
  assert.equal(art(131072).length, 131072);
  const {base, pack} = await packFixture();
  pack.machines[0].artwork = art(131072);
  await importMachinePack(base, pack);
  pack.machines[0].artwork = art(131073);
  await assert.rejects(importMachinePack(base, pack), /Invalid machine artwork/);
  pack.machines[0].artwork = art(131072);
  pack.machines[0].grayscaleArtwork = art(131073);
  await assert.rejects(importMachinePack(base, pack), /Invalid machine artwork/);
  pack.machines[0].grayscaleArtwork = art(131072);
  await importMachinePack(base, pack);
});

test("a pack import never renumbers the site's machines, nor gives a pack engine an effect number", async () => {
  const {base, pack} = await packFixture();
  base.machines.push({...machine('drone', null, null), catalog:''});
  // c115's own engine place is the one drone is given when its old effect number is let go,
  // and c115 comes first by ID.
  pack.machines[1] = {...pack.machines[1], id:'c115', prefix:'c115', name:'c115', asset:'c115.svg',
    catalog:', {"type":"c115","default_params":[0,0,0,0,0,0,0,0]}'};
  pack.objects[1] = await capsuleOf('c115/voice.o', 'c115', 'c115_record');
  const candidate = await importMachinePack(base, pack);
  const rules = base.profile.identities, site = base.machines.map(m => m.id), all = candidate.machines.map(m => m.id);
  const own = numbers => Object.fromEntries(site.map(id => [id, numbers[id]]));
  // The layout of a firmware an earlier SDK built: drone at an engine number among the effect numbers.
  const earlier = {a:{engine:34, page:82}, drone:{engine:40, page:120}};
  const siteOnly = assignNumbers(base, site, earlier), withPack = assignNumbers(candidate, all, earlier);
  assert.equal(siteOnly.drone.page, 120);
  assert.equal(siteOnly.drone.engine, ownEngine(rules, 'c115'));
  assert.deepEqual(own(withPack), own(siteOnly));
  // Once a build gives them, the site's numbers stay whatever the pack adds.
  assert.deepEqual(own(assignNumbers(candidate, all, siteOnly)), own(siteOnly));
  for (const id of all) if (id !== 'a') assert.ok(!rules.effects.includes(withPack[id].engine), id);
});
// The engine number an ID's own place gives a machine alone beside the fixture's fixed a (34).
const ownEngine = (rules, id) => numberLayout(rules, [['a', null, {engine:34, page:82}]], null,
  [[id, 'synth', {engine:null, page:null}]])[id].engine;

test('a pack may not take the aux track over more machines than its chooser lists', async () => {
  const {base, pack} = await kindsFixture();
  for (let i = 0; i < 31; i++) base.machines.push({...machine('s' + i, null, null), catalog:'',
    features:['trackControl', 'auxTrack']});
  await assert.rejects(importMachinePack(base, pack), /32 machines would take over the aux track/);
  base.machines.pop();
  await importMachinePack(base, pack);
  // Nor more aux presets than the device lists, over the site's machines and the pack's together.
  const {base:site, pack:more} = await kindsFixture();
  site.machines[0] = {...site.machines[0], features:['trackControl', 'auxTrack'], catalog:'', auxPresets:Object.fromEntries(
    Array.from({length:63}, (_, i) => [`content/aux_presets/a/p${i}.json`, auxPreset('a')]))};
  await assert.rejects(importMachinePack(site, more), /aux machines would have 65 presets/);
  // Nor more heap voices than the stock heap a collection may hold.
  const {base:heapSite, pack:heapPack} = await kindsFixture();
  heapSite.machines[0].heapVoices = 1024 * 1024 - 4095;
  heapPack.machines[2].heapVoices = 4096;
  await assert.rejects(importMachinePack(heapSite, heapPack), /heap voices would hold 1048577 bytes/);
  heapPack.machines[2].heapVoices = 4095;
  await importMachinePack(heapSite, heapPack);
});

test('machine ZIP reader rejects corruption, archive ambiguities and source/firmware archives', () => {
  const encode = value => new TextEncoder().encode(value);
  const good = zipFiles({'machines.json':encode('{"format":"test"}')});
  assert.equal(readMachinePack(good).format, 'test');
  for (let length = 0; length < good.length; length++) assert.throws(() => readMachinePack(good.slice(0, length)));
  for (const at of [6, 8, 14, 18, 22, 26, 28, 30, 44, good.length - 22, good.length - 14, good.length - 2]) {
    const corrupt = good.slice(); corrupt[at] ^= 1;
    assert.throws(() => readMachinePack(corrupt), undefined, 'offset ' + at);
  }
  for (const files of [{'machine.json':encode('{}')}, {'os.ldr':encode('not firmware')},
    {'machines.json':encode('{}'), 'extra.txt':encode('x')},
    {'machines.json':encode('{"__proto__":{"x":true}}')}]) assert.throws(() => readMachinePack(zipFiles(files)));
  assert.throws(() => readMachinePack(new Uint8Array([...good, 0])));
});

// An authored loader with two diagnostic hooks and one ordinary hook. No stock
// instructions or firmware bytes are needed to exercise full reconstruction.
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

// A helper object as a unit capability's sources make them (tooling.native UNIT_SOURCES): the fixture
// ELF defining `helpr` with its four code bytes.
function helper(code) { const bytes = elf(); bytes.set(Buffer.from('helpr'), 89); bytes.set(code, 52); return bytes; }
const capsule = (name, bytes, extra = {}) => ({name, owner:null, ...extra, bytes:Buffer.from(bytes).toString('base64')});

test('a kit carries a capability only with what the browser needs for it', async () => {
  const k = fixture();
  Object.assign(k, {format:'opxy-browser-kit/1', profileSource:profileBytes.toString('base64'), notices:'SDK',
    stockCatalog:'', screenTemplate:readFileSync(new URL('../sdk/platform/opxy-1.2.1/screen.svg', import.meta.url), 'utf8')});
  const objects = [capsule('a.o', elf(), {owner:'a'})];
  for (const o of objects) o.sha256 = await sha256(Buffer.from(o.bytes, 'base64'));
  k.objects = objects;
  const meta = {name:'Settings', description:'Turns on a capability.', origin:'official', claim_labels:{}, claims:[], actions:[], linked:false};
  const opens = async (capability, overrides = {}) => {
    Object.assign(k, {objects, unitSources:undefined}, overrides);
    k.extensions = [{...meta, id:'faster', capabilities:[capability]}];
    return openKit(k);
  };
  // Image edits: long_samples, boot_log_fix, and load_governor's and pitch_constants' fixed bytes,
  // which the profile marks as the build's: the browser writes them.
  for (const capability of ['long_samples', 'boot_log_fix', 'load_governor', 'pitch_constants']) await opens(capability);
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
  const setting = {label:'Fast helpers', unit:'0 off, 1 on', minimum:0, maximum:1, default:0};
  kit.extensions = [{id:'faster', claims:[], actions:[], capabilities:['fast_helpers'], linked:false, settings:{fast_helpers:{...setting, value:0}}}];
  const without = linkKit(kit, ['a']), own = linkKit(kit, ['a'], null, ['faster']);
  const on = linkKit(kit, ['a'], null, ['faster'], {fast_helpers:1});
  // Without the extension a chosen value is ignored: every build without it links the plain sources.
  assert.deepEqual(linkKit(kit, ['a'], null, [], {fast_helpers:1}).module, without.module);
  assert.deepEqual(own.module, without.module);
  assert.deepEqual([without.units, own.units, on.units], [{fast_helpers:0}, {fast_helpers:0}, {fast_helpers:1}]);
  assert.deepEqual(unitSettings(kit, ['faster'], {fast_helpers:1}), {fast_helpers:1});
  // The same names in the same place: only the helper's bytes differ.
  assert.deepEqual(on.objects.map(o => o.name), without.objects.map(o => o.name));
  assert.equal(on.objects[1].path, 'unit-sources/fast_helpers/1/sdk/divide.o');
  assert.deepEqual([...on.module].map((b, i) => b === without.module[i] ? 0 : i).filter(Boolean), [4]);
  assert.deepEqual(on.globals, without.globals);
  // The extension's own value is the default; a value outside the kit's is refused.
  kit.extensions[0].settings.fast_helpers.value = 1;
  assert.deepEqual(linkKit(kit, ['a'], null, ['faster']).module, on.module);
  assert.throws(() => linkKit(kit, ['a'], null, ['faster'], {fast_helpers:2}), /outside its range/);
  kit.extensions[0].settings.fast_helpers.value = 0;
  // The OS is patched for the values the module was linked with.
  await assert.rejects(patchFirmware(kit, on, stock), /linked for other capability settings/);
  const image = await patchFirmware(kit, on, stock, {settings:{fast_helpers:1}});
  // No image site shows the value: recovery tries each and reports the one that rebuilds it.
  assert.deepEqual(imageSettings(kit, image), {});
  assert.deepEqual(await recoverFirmware(kit, image), {stock, selected:['a'], extensions:['faster'], memory:'standard', settings:{fast_helpers:1}});
  // At 0 the image is the one without the extension, which recovery tries first.
  assert.deepEqual(await recoverFirmware(kit, await patchFirmware(kit, own, stock)), {stock, selected:['a'], extensions:[], memory:'standard'});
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

test('the experimental 4 MiB layout moves only the module base and the heap immediates', () => {
  const profile = JSON.parse(profileBytes), expanded = expandedProfile(profile);
  assert.equal(offersExpandedMemory(profile), true);
  assert.equal(expanded.reserved_bytes, FOUR_MIB);
  assert.equal(expanded.module_base, 0x8d0d0380);  // the same end as the reviewed reservation
  assert.equal(expanded.module_base + expanded.reserved_bytes, profile.module_base + profile.reserved_bytes);
  assert.equal(moduleBytes(expanded), 4080 * 1024);
  for (const [i, edit] of expanded.patches.entries()) {
    const reviewed = profile.patches[i];
    if (edit.kind !== 'heap') { assert.equal(edit, reviewed); continue; }
    // 20 MiB -> 16 MiB: the heap ends where the larger module begins.
    assert.deepEqual({...edit, name:undefined, after:undefined}, {...reviewed, name:undefined, after:undefined});
    assert.equal(edit.after, '01da000100000000');
    assert.equal(edit.name, 'IN-MEMORY application heap 0x1400000 -> 0x1000000 (4 MiB module reservation, experimental)');
    assert.equal(profile.heap_fill_base + 16 * 1024 ** 2, expanded.module_base);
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
    // Sizes are whole MiB, as the builder names them.
    p => { p.experimental_memory.module_base += 0x4000; p.experimental_memory.reserved_bytes -= 0x4000;
      p.experimental_memory.heap_after = '01da000100400000'; },  // 16 MiB + 16 KiB, consistent otherwise
    // A reservation larger than the heap fill would leave no heap at all.
    p => Object.assign(p.experimental_memory, {module_base:p.heap_fill_base - 0x10000,
      reserved_bytes:p.module_base + p.reserved_bytes - p.heap_fill_base + 0x10000})]) {
    const altered = JSON.parse(profileBytes); change(altered);
    assert.throws(() => expandedProfile(altered), /cannot offer more memory|Unexpected heap edit/);
  }
});

// An authored loader whose heap fill holds the reservation, with the two heap
// edits and one hook, so a 4 MiB build is patched and recovered end to end.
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
    experimental_memory:{module_base:base + heap - FOUR_MIB, reserved_bytes:FOUR_MIB, heap_after:load(heap - FOUR_MIB).toString('hex')},
    patches:[{kind:'hook', call:true, symbol:'entry', length:8, address:0x1000, file_offset:32,
      before:Buffer.from(stock.subarray(32, 40)).toString('hex')},
      ...[16, 32].map(offset => ({kind:'heap', name:'heap', length:8, address:0x1000 + offset, file_offset:32 + offset,
        before:load(heap).toString('hex'), after:load(heap - reserved).toString('hex')}))]});
  return {kit, stock, load};
}

test('a 4 MiB build loads its module lower, shrinks the heap and restores its selection', async () => {
  const {kit, stock, load} = await heapFixture();
  const standard = await patchFirmware(kit, linkKit(kit, ['a']), stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(kit, standard), {stock, selected:['a'], extensions:[], memory:'standard'});
  const expanded = memoryKit(kit, true), linked = linkKit(expanded, ['a']);
  assert.equal(linked.sizes.available, FOUR_MIB - linked.sizes.allocated);
  const image = await patchFirmware(expanded, linked, stock, {profiling:false});
  const module = readLdr(image).at(-2);
  assert.equal(module.target, kit.profile.module_base + kit.profile.reserved_bytes - FOUR_MIB);
  const heap = module.target - kit.profile.heap_fill_base;
  for (const at of [48, 64]) assert.deepEqual(Buffer.from(image.subarray(at, at + 8)), load(heap));
  assert.notDeepEqual(image, standard);
  assert.deepEqual(await recoverFirmware(kit, image), {stock, selected:['a'], extensions:[], memory:'expanded'});
  // A module linked for one layout never passes as the other.
  const moved = image.slice(), at = module.offset, view = new DataView(moved.buffer);
  view.setUint32(at + 4, kit.profile.module_base, true);
  moved[at + 2] = 0; moved[at + 2] = moved.subarray(at, at + 16).reduce((a, b) => a ^ b, 0);
  assert.deepEqual(await recoverFirmware(kit, moved), {stock, selected:null, earlier:true});
  // A 4 MiB build this kit cannot rebuild still reports its memory choice.
  const other = image.slice(); other[module.offset + 16] ^= 1;
  assert.deepEqual(await recoverFirmware(kit, other), {stock, selected:null, earlier:true, memory:'expanded'});
  // A module at the 4 MiB base whose heap edits still write the standard size is no 4 MiB build.
  const standardHeap = other.slice();
  for (const at of [48, 64]) standardHeap.set(load(kit.profile.module_base - kit.profile.heap_fill_base), at);
  assert.deepEqual(await recoverFirmware(kit, standardHeap), {stock, selected:null, earlier:true});
  // A module linked for 4 MiB never patches into the standard layout.
  await assert.rejects(patchFirmware(kit, linked, stock), /Hook destination outside module/);
  // State that fits only the 4 MiB layout is refused by the standard one.
  const large = {...kit, objects:[...kit.objects, {...readObject(elf()), name:'b.o', owner:'a', symbols:[],
    relocations:[], sections:[{index:1, name:'.bss', group:'bss', type:8, alignment:4, size:3 * 1024 ** 2, data:new Uint8Array()}]}]};
  assert.throws(() => linkKit(large, ['a']), e => e.capacity === true && /need more than the 2048 KiB available/.test(e.message));
  const big = linkKit(memoryKit(large, true), ['a']);
  assert.ok(big.sizes.allocated > kit.profile.reserved_bytes);
  await assert.rejects(patchFirmware(kit, big, stock), /Module exceeds its profile/);
  assert.equal(readLdr(await patchFirmware(memoryKit(large, true), big, stock)).at(-2).target, module.target);
  // Recovery's search skips selections that cannot fit, here 'b' tried before 'a'.
  const order = {...large, machines:[machine('b', 35, 83), ...kit.machines],
    objects:large.objects.map(o => o.name === 'b.o' ? {...o, owner:'b'} : o)};
  const small = await patchFirmware(order, linkKit(order, ['a']), stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(order, small), {stock, selected:['a'], extensions:[], memory:'standard'});
  // Layouts record the choice; readLayout reports whether this site offers it.
  const size = FOUR_MIB, layoutOf = extra => ({format:'opxy-layout/1', profile:kit.profile.id, machines:{}, ...extra});
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:size})), {machines:{}, selected:null, expanded:true});
  // A layout from another experimental size is not taken for this one.
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:2 * 1024 ** 2})), {machines:{}, selected:null, memoryUnavailable:2 * 1024 ** 2});
  assert.deepEqual(readLayout(kit, layoutOf({memory:'expanded', reserved_bytes:6 * 1024 ** 2})), {machines:{}, selected:null, memoryUnavailable:6 * 1024 ** 2});
  for (const bad of [{memory:'expanded'}, {reserved_bytes:size}, {memory:'expanded', reserved_bytes:'4'},
    {memory:'expanded', reserved_bytes:5}, {memory:'expanded', reserved_bytes:0}, {memory:'expanded', reserved_bytes:size + 4}])
    assert.throws(() => readLayout(kit, layoutOf(bad)), /Invalid memory/);
  assert.deepEqual(readLayout(kit, {format:'opxy-layout/1', profile:kit.profile.id, machines:{}}), {machines:{}, selected:null});
  assert.throws(() => readLayout(kit, {format:'opxy-layout/1', profile:kit.profile.id, machines:{}, memory:'large'}), /Invalid memory/);
  // A site without the option keeps the layout's numbers and reports the choice it left out.
  const plain = fixture(); delete plain.profile.experimental_memory;
  assert.deepEqual(readLayout(plain, {format:'opxy-layout/1', profile:plain.profile.id, machines:{a:{engine:34,page:82}}, memory:'expanded', reserved_bytes:FOUR_MIB}),
    {machines:{a:{engine:34,page:82}}, selected:null, memoryUnavailable:FOUR_MIB});
  assert.throws(() => memoryKit(plain, true), /cannot offer more memory/);
});

test('heap voices without units built for the 4 MiB layout link with standard memory only', async () => {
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

// A heap synth's unit as the 4 MiB layout builds it (tooling.native.layout_objects): its voices are
// module state, here `pool` bytes of BSS beside the fixture's code.
function moduleVoices(pool) {
  const own = readObject(elf());
  return {...own, name:'a.o', owner:'a', path:'layouts/expanded/a.o', sections:[...own.sections,
    {index:own.sections.length, name:'.bss', group:'bss', type:8, alignment:4, size:pool, data:new Uint8Array()}]};
}

test('the 4 MiB layout keeps heap voices in module memory, counted there', async () => {
  const {kit, stock} = await heapFixture();
  const pool = 147564, heavy = {...kit, machines:kit.machines.map(m => ({...m, name:'Heavy', heapVoices:pool + 3})),
    layoutObjects:{expanded:[moduleVoices(pool)]}};
  // Standard memory links the kit's own units, as a kit without the layout's would.
  const {layoutObjects: _, ...without} = heavy;
  const standard = linkKit(heavy, ['a']);
  assert.deepEqual(standard.module, linkKit(without, ['a']).module);
  assert.deepEqual(standard.sizes, linkKit(without, ['a']).sizes);
  assert.deepEqual(await patchFirmware(heavy, standard, stock, {profiling:false}), await patchFirmware(without, linkKit(without, ['a']), stock, {profiling:false}));
  assert.equal(standard.objects[0].path, undefined);
  // The 4 MiB layout links the module-memory units in their place, and counts the voices.
  const expanded = memoryKit(heavy, true), linked = linkKit(expanded, ['a']);
  assert.deepEqual(linked.objects.map(o => o.name), standard.objects.map(o => o.name));
  assert.equal(linked.objects[0].path, 'layouts/expanded/a.o');
  assert.equal(linked.sizes.bss, pool);
  assert.equal(linked.sizes.allocated, standard.sizes.allocated + pool);
  assert.equal(linked.sizes.available, FOUR_MIB - standard.sizes.allocated - pool);
  // The reviewed kit is unchanged, and the image is recovered with its memory.
  assert.equal(heavy.objects[0].path, undefined);
  const image = await patchFirmware(expanded, linked, stock, {profiling:false});
  assert.deepEqual(await recoverFirmware(heavy, image), {stock, selected:['a'], extensions:[], memory:'expanded'});
  // Voices that do not fit the larger module memory either are refused, and the message says why.
  const huge = {...heavy, layoutObjects:{expanded:[moduleVoices(FOUR_MIB)]}};
  assert.throws(() => linkKit(memoryKit(huge, true), ['a']), e => e.capacity === true && e.heapVoices === undefined &&
    /need more than the 4096 KiB available: a 4096\.0 KiB, voices included: with the experimental memory, Heavy keeps its voices here rather than in the stock heap$/.test(e.message));
  // A synth with heap voices and no units built for the layout (a machine pack's) is still refused.
  assert.throws(() => linkKit(memoryKit(without, true), ['a']), e => e.heapVoices === true);
});

test('a 4 MiB image of a kit too large to search is recovered from its heap synth\'s module-memory code', async () => {
  // More machines than recovery searches exhaustively: the selection is guessed from the code the
  // module holds, which for the heap synth is its 4 MiB units' code, not the standard units'.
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
  const {base} = await packFixture();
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
  assert.deepEqual(linked.sizes,{initialized:4,bss:0,allocated:4,available:moduleBytes(k.profile)-4});
  assert.deepEqual(linkKit(k,['a']).module,linked.module);
});

test('extensions omit code/state and resolve only shared registry imports to an absent accessor', () => {
  const k = fixture();
  k.extensions = [{id:'capture', claims:['record_double_tap'], actions:['edit_notes']}];
  k.definitions.kit_absent = k.profile.module_base;
  const extension = {...readObject(elf()), name:'extension.o', owner:null, extension:'capture'};
  extension.symbols[1].name = 'sdk_extension_capture_hooks';
  extension.sections.push({index:5, name:'.bss', group:'bss', type:8, size:128, alignment:4});
  const registry = k.objects[0]; registry.owner = null;
  registry.symbols.push({name:'sdk_extension_capture_hooks', section:0, value:0, size:0, binding:1, type:0});
  registry.relocations.push({section:1, offset:0, type:18, symbol:2, addend:0});
  k.objects.push(extension);
  const on = linkKit(k, ['a'], null, ['capture']), off = linkKit(k, ['a'], null, []);
  assert.deepEqual(linkKit(k, ['a']).module, off.module);  // omitted means none
  assert.equal(on.sizes.bss, 128); assert.equal(off.sizes.bss, 0);
  assert.equal(off.objects.length, 1); assert.equal(on.objects.length, 2);
  assert.notDeepEqual(on.module, off.module);
  assert.equal(off.aliases.get('sdk_extension_capture_hooks'), k.definitions.kit_absent);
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
    object.symbols[1].name='sdk_extension_'+id+'_hooks';
    for(const suffix of ['processor','panel'])object.symbols.push({...object.symbols[1],name:'sdk_extension_'+id+'_'+suffix});
    object.sections.push({index:5,name:'.bss',group:'bss',type:8,size:128,alignment:4});
    k.objects.push(object);
    for(const suffix of ['hooks','processor','panel'])registry.symbols.push({name:'sdk_extension_'+id+'_'+suffix,section:0,value:0,size:0,binding:1,type:0});
  }
  const both=linkKit(k,['a'],null,['second','first']),one=linkKit(k,['a'],null,['second']),none=linkKit(k,['a'],null,[]);
  assert.equal(both.sizes.bss,256);assert.equal(one.sizes.bss,128);assert.equal(none.sizes.bss,0);
  for(const suffix of ['hooks','processor','panel']) {
    assert.equal(one.aliases.get('sdk_extension_first_'+suffix),k.definitions.kit_absent);
    assert.equal(one.aliases.has('sdk_extension_second_'+suffix),false);
  }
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
  const sends = ['sdk_drum_send_begin', 'sdk_drum_send_voice', 'sdk_drum_send_gain', 'sdk_drum_send_own_mix'];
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
  assert.equal(sharedClaim([k.extensions[0], k.extensions[2]]), null);   // one handler runs both (master_bus.cpp)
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
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth'},{kind:'effect'}])],[]);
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
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth',features:['trackControl']}])],['control']);
  assert.deepEqual([...activeServices(k.profile,[{kind:'synth',features:['hidePages']}])],['control']);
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
    const run=()=>numberLayout(rules,cases.fixed,c.layout??null,c.machines);
    if (c.error) { assert.throws(run,new RegExp(c.error),c.name); continue; }
    assert.deepEqual(Object.fromEntries(Object.entries(run()).filter(([id])=>!fixed.has(id))),c.numbers,c.name);
  }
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
test('curated profile and object authentication reject modified input', async () => {
  const k=fixture(); k.format='opxy-browser-kit/1'; k.profileSource=profileBytes.toString('base64');
  k.objects=[{name:'a.o',owner:'a',bytes:Buffer.from(elf()).toString('base64'),sha256:await sha256(elf())}];
  k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/screen.svg',import.meta.url),'utf8');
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
  k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/screen.svg',import.meta.url),'utf8');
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
  k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/screen.svg',import.meta.url),'utf8');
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
  k.objects=[]; k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/screen.svg',import.meta.url),'utf8');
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
  k.objects=[]; k.stockCatalog=''; k.screenTemplate=readFileSync(new URL('../sdk/platform/opxy-1.2.1/screen.svg',import.meta.url),'utf8');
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
  const catalog = JSON.parse(readFileSync(new URL('../catalog/machines.json', import.meta.url), 'utf8')).machines;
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
  assert.deepEqual(applyPreset(kit, {name:'n', machines:['moth', 'gone', 'fm2op']}), {selected:['fm2op', 'moth'], missing:['gone']});
  assert.deepEqual(applyPreset(kit, {name:'n', machines:['gone']}), {selected:[], missing:['gone']});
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

test('the release checks the linked machines, each other machine beside the official ones, and their subsets', () => {
  const machines = [machine('a',34,82,'official'), machine('b',35,82,'official'), machine('c',36,82), machine('d',37,82)];
  // Everything fits: the native package links all four.
  assert.deepEqual(checkedSelections(machines), [1n, 2n, 3n, 7n, 11n, 15n]);
  // Not all at once: the native package links the official machines.
  assert.deepEqual(checkedSelections(machines, ['a', 'b']), [1n, 2n, 3n, 7n, 11n]);
  // More machines than a 32-bit mask holds, with official ones past bit 31.
  const many = Array.from({length: 40}, (_, i) => machine('m' + i, 34, 82, i === 33 || i === 39 ? 'official' : undefined));
  const core = (1n << 33n) | (1n << 39n);
  const selections = checkedSelections(many, ['m33', 'm39']);
  assert.deepEqual(selections.slice(0, 3), [1n << 33n, 1n << 39n, core]);
  assert.equal(selections.length, 3 + 38);
  assert.ok(selections.slice(3).every(mask => (mask & core) === core));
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

test('with hot code and on-chip L2 both on, the audio code is placed first and the loader finalizes from that link', () => {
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
