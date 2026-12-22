// A site bundle only adds: a selection of site machines alone links the same module before and after an unlock
// (builder/site-bundle.mjs spliceBundle), and one with a bundle machine links that machine's SDK unit.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {linkKit, moduleBytes, openKit, sha256} from '../builder/core.mjs';
import {spliceBundle} from '../builder/site-bundle.mjs';

// Tiny authored ELF fixture (as tests/test_browser_kit.mjs elf): one global per name in `symbol`, all at the start
// of the same four code bytes, then one undefined global per name in `imports`.
function elf(symbol = 'entry', imports = []) {
  const defined = [symbol].flat().length, list = [...[symbol].flat(), ...imports];
  const symtab = 56, strtab = symtab + 16 * (list.length + 1);
  const strings = Buffer.from('\0' + list.join('\0') + '\0'), names = Buffer.from('\0.text\0.symtab\0.strtab\0.shstrtab\0');
  const at = strtab + 1 + strings.length, table = Math.max(128, (at + names.length - 1 + 3) & ~3);
  const bytes = new Uint8Array(table + 5 * 40), d = new DataView(bytes.buffer);
  const w16 = (at, n) => d.setUint16(at, n, true), w32 = (at, n) => d.setUint32(at, n, true);
  bytes.set([127,69,76,70,1,1,1]); w16(16,1); w16(18,106); w32(20,1); w32(32,table);
  w16(40,52); w16(46,40); w16(48,5); w16(50,4);
  bytes.set([0,96,16,0],52);
  let name = 1;
  list.forEach((s, i) => {
    const entry = symtab + 16 * (i + 1);
    if (i < defined) { w32(entry, name); w32(entry + 8, 4); bytes[entry + 12] = 0x12; w16(entry + 14, 1); }
    else { w32(entry, name); bytes[entry + 12] = 0x10; }
    name += Buffer.byteLength(s) + 1;
  });
  bytes.set(strings,strtab); bytes.set(names,at);
  const section = (i, words) => words.forEach((v,j) => w32(table + i * 40 + j * 4,v));
  section(1,[1,1,6,0,52,4,0,0,4,0]);
  section(2,[7,2,0,0,symtab,16 * (list.length + 1),3,1,4,16]);
  section(3,[15,3,0,0,strtab,strings.length,0,0,1,0]);
  section(4,[23,3,0,0,at,names.length,0,0,1,0]);
  return bytes;
}
async function capsule(name, owner, symbol, extra = {}) {
  const bytes = elf(symbol);
  return {name, owner, ...extra, bytes:Buffer.from(bytes).toString('base64'), sha256:await sha256(bytes)};
}
const profileBytes = readFileSync(new URL('../profiles/opxy-1.2.1.json', import.meta.url));
const machine = (id, engine, page, extra = {}) => ({id, prefix:id, kind:'synth', identity:{engine, page}, origin:'personal', ...extra});

async function site() {
  return {format:'opxy-browser-kit/1', version:'0.0.2', profile:JSON.parse(profileBytes),
    profileSource:profileBytes.toString('base64'), definitions:{}, fixed:{a:{engine:34, page:82}, w:{engine:35, page:83}},
    machines:[machine('a', 34, 82)], notices:'SDK', stockCatalog:'',
    screenTemplate:readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg', import.meta.url), 'utf8'),
    objects:[await capsule('a/voice.o', 'a', 'entry'), await capsule('sdk/memory.o', null, 'share'),
      await capsule('sdk/startup.o', null, 'start')]};
}
// What a bundle adds: a machine whose feature alone turns a service on, that service's unit, an arithmetic runtime
// member nothing of the site calls.
async function payload() {
  return {machines:[machine('w', 35, 83, {features:['trackInstrument']})], objects:[await capsule('w/voice.o', 'w', 'w_entry')],
    notices:'', shared:[{at:0, object:await capsule('sdk/track_instrument.o', null, 'sdk_track_instrument',
      {service:'track_instrument'})}, {at:2, object:await capsule('sdk/runtime/_muldf3.o', null, '__muldf3', {runtime:true})}]};
}

test('a selection of site machines alone links byte for byte the same module after an unlock', async () => {
  const before = await openKit(await site());
  const after = await openKit(spliceBundle(await site(), await payload()));
  assert.deepEqual(after.objects.map(o => o.name), ['a/voice.o', 'w/voice.o', 'sdk/track_instrument.o', 'sdk/memory.o',
    'sdk/runtime/_muldf3.o', 'sdk/startup.o']);
  const a = linkKit(before, ['a']), b = linkKit(after, ['a']);
  assert.deepEqual(b.objects.map(o => o.name), a.objects.map(o => o.name));
  assert.deepEqual(moduleBytes(b), moduleBytes(a));
  // With the bundle machine selected, its service's unit links too.
  assert.ok(linkKit(after, ['a', 'w']).objects.some(o => o.name === 'sdk/track_instrument.o'));
});

test('a bundle made against one site release links into a later one that changed only parts it does not use', async () => {
  // Another site machine, and an SDK unit for a service no bundle machine turns on, before the SDK's other objects.
  const later = await site();
  later.fixed.v = {engine:36, page:84};
  later.machines.push(machine('v', 36, 84));
  later.objects.splice(1, 0, await capsule('v/voice.o', 'v', 'v_entry'),
    await capsule('sdk/drums.o', null, 'sdk_drums', {service:'drums'}));
  const before = await openKit(later), after = await openKit(spliceBundle(later, await payload()));
  // The bundle's SDK units keep their places counted from the first SDK object.
  assert.deepEqual(after.objects.map(o => o.name), ['a/voice.o', 'v/voice.o', 'w/voice.o', 'sdk/track_instrument.o',
    'sdk/drums.o', 'sdk/runtime/_muldf3.o', 'sdk/memory.o', 'sdk/startup.o']);
  assert.deepEqual(moduleBytes(linkKit(after, ['a', 'v'])), moduleBytes(linkKit(before, ['a', 'v'])));
  const linked = linkKit(after, ['a', 'v', 'w']).objects.map(o => o.name);
  assert.ok(linked.includes('w/voice.o') && linked.includes('sdk/track_instrument.o'));
});

// The shared table of bundles both splices refuse, each with its message (tests/test_site_bundle.py runs it against
// tooling/site_bundle.py splice).
test('the splice refuses every case of the shared table with its message', () => {
  const table = JSON.parse(readFileSync(new URL('./fixtures/site_bundle_splices.json', import.meta.url), 'utf8'));
  const made = value => {
    if (Array.isArray(value)) return value.map(made);
    if (value === null || typeof value !== 'object') return value;
    const out = Object.fromEntries(Object.entries(value).filter(([k]) => k !== 'elf').map(([k, v]) => [k, made(v)]));
    if (value.elf) out.bytes = Buffer.from(elf(value.elf.defined, value.elf.imports)).toString('base64');
    return out;
  };
  const edited = edits => {
    const kits = structuredClone({site: table.site, payload: table.payload});
    for (const [op, path, value] of edits) {
      const parent = path.slice(0, -1).reduce((at, key) => at[key], kits);
      if (op === 'delete') Array.isArray(parent) ? parent.splice(path.at(-1), 1) : delete parent[path.at(-1)];
      else parent[path.at(-1)] = value;
    }
    return [made(kits.site), made(kits.payload)];
  };
  assert.deepEqual(spliceBundle(...edited([])).machines.map(m => m.id), ['pluck', 'wisp', 'glint']);
  for (const {name, message, edits} of table.refused)
    assert.throws(() => spliceBundle(...edited(edits)), error => error.message === message, name);
});
