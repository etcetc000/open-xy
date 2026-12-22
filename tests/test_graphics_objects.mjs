// A grayscale design with its own display headers (SDK 1.45, docs/display.md): the builder links the design's own
// units (kit.graphicsObjects) for a machine set to grayscale, always with the design's artwork; a machine declaring a
// grayscale design is never converted automatically; a kit or a choice without such a design links as before.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {artworkForGraphics, graphicsForMachine, graphicsKit, linkKit, openKit, previewModule, sha256} from '../builder/core.mjs';
import {createSnapshotService} from '../builder/machine-snapshots.mjs';
import {spliceBundle, fillGenerated, fieldDigest} from '../builder/site-bundle.mjs';
import {selectArtwork} from '../sdk/browser/graphics.mjs';

// Tiny authored ELF fixture (as tests/test_browser_kit.mjs elf): one global per name in `symbol`, at the start of
// four code bytes, `code` (R0=0; RTS by default).
function elf(symbol = 'entry', code = [0, 96, 16, 0]) {
  const list = [symbol];
  const symtab = 56, strtab = symtab + 16 * (list.length + 1);
  const strings = Buffer.from('\0' + list.join('\0') + '\0'), names = Buffer.from('\0.text\0.symtab\0.strtab\0.shstrtab\0');
  const at = strtab + 1 + strings.length, table = Math.max(128, (at + names.length - 1 + 3) & ~3);
  const bytes = new Uint8Array(table + 5 * 40), d = new DataView(bytes.buffer);
  const w16 = (at, n) => d.setUint16(at, n, true), w32 = (at, n) => d.setUint32(at, n, true);
  bytes.set([127,69,76,70,1,1,1]); w16(16,1); w16(18,106); w32(20,1); w32(32,table);
  w16(40,52); w16(46,40); w16(48,5); w16(50,4);
  bytes.set(code, 52);
  w32(symtab + 16, 1); w32(symtab + 16 + 8, 4); bytes[symtab + 16 + 12] = 0x12; w16(symtab + 16 + 14, 1);
  bytes.set(strings, strtab); bytes.set(names, at);
  const section = (i, words) => words.forEach((v, j) => w32(table + i * 40 + j * 4, v));
  section(1,[1,1,6,0,52,4,0,0,4,0]);
  section(2,[7,2,0,0,symtab,16 * (list.length + 1),3,1,4,16]);
  section(3,[15,3,0,0,strtab,strings.length,0,0,1,0]);
  section(4,[23,3,0,0,at,names.length,0,0,1,0]);
  return bytes;
}
async function capsule(name, owner, symbol, code) {
  const bytes = elf(symbol, code);
  return {name, owner, bytes:Buffer.from(bytes).toString('base64'), sha256:await sha256(bytes)};
}
const profileBytes = readFileSync(new URL('../profiles/opxy-1.2.1.json', import.meta.url));
const GREY_CODE = [0, 0, 16, 0];  // NOP; RTS: the design's own display unit differs from the machine's

// Colour artwork with a bound node, a text slot and a palette donor, and a hand-made grey design of it.
const artwork = `<g id="a_panel"><path id="a_node_0" d="M0 0 L8 0 L8 8 Z" fill="none" stroke="#ff0000" stroke-width="1"/>` +
  `<text id="a_text_0" font-family="OP-XY" font-size="12" fill="#00ff00">a</text>` +
  `<circle id="a_palette_0" cx="640" cy="0" r="1" fill="#0000ff" stroke="#ff00ff" stroke-width="1"/></g>`;
const grey = artwork.replace('#ff0000', '#999999').replace('#00ff00', '#cccccc').replace('#0000ff', '#333333')
  .replace('#ff00ff', '#777777');
// The design's own code moves its node: allowed only with grayscaleCode.
const moved = grey.replace('<path id="a_node_0"', '<path id="a_node_0" transform="matrix(1 0 0 1 4 4)"');

const machine = (id, engine, page, extra = {}) => ({id, prefix:id, kind:'synth', identity:{engine, page}, origin:'personal',
  ...extra});
// A site kit: machine `a` with its own grayscale design carrying display units, machine `b` with colour artwork only.
async function site({graphics = true} = {}) {
  const kit = {format:'opxy-browser-kit/1', version:'0.0.2', profile:JSON.parse(profileBytes),
    profileSource:profileBytes.toString('base64'), definitions:{}, fixed:{a:{engine:34, page:82}, b:{engine:35, page:83}},
    machines:[machine('a', 34, 82, {artwork, asset:'a.svg', grayscaleArtwork:moved, grayscaleCode:true}),
      machine('b', 35, 83, {artwork:artwork.replaceAll('a_', 'b_'), asset:'b.svg'})],
    notices:'SDK', stockCatalog:'',
    screenTemplate:readFileSync(new URL('../sdk/platform/opxy-1.2.1/display/screen.svg', import.meta.url), 'utf8'),
    objects:[await capsule('a/voice.o', 'a', 'a_entry'), await capsule('a/display.o', 'a', 'a_display'),
      await capsule('b/display.o', 'b', 'b_display'), await capsule('sdk/memory.o', null, 'share'),
      await capsule('sdk/startup.o', null, 'start')]};
  if (graphics) kit.graphicsObjects = {grayscale:[await capsule('a/display.o', 'a', 'a_display', GREY_CODE)]};
  return kit;
}
const names = linked => linked.objects.map(o => o.path ?? o.name);

test('grayscale on and a machine with its own design: its design\'s units and artwork, nothing automatic', async () => {
  const kit = await openKit(await site());
  const on = {graphics:'grayscale'};
  const greyKit = graphicsKit(kit, on);
  assert.deepEqual(names(linkKit(greyKit, ['a'])), ['a/voice.o', 'graphics/grayscale/a/display.o', 'sdk/memory.o', 'sdk/startup.o']);
  assert.notDeepEqual(linkKit(greyKit, ['a']).module, linkKit(kit, ['a']).module);
  assert.equal(selectArtwork(kit.machines[0], graphicsForMachine(kit.machines[0], on)), moved);
  // Even an original that is already grey shows the design, as its code is linked.
  const greyOriginal = {...kit.machines[0], artwork:grey};
  assert.equal(selectArtwork(greyOriginal, 'grayscale'), moved);
});

test('grayscale on and a machine without its own design: its own units, automatic conversion as before', async () => {
  const kit = await openKit(await site());
  const b = kit.machines[1];
  assert.deepEqual(names(linkKit(graphicsKit(kit, {graphics:'grayscale'}), ['b'])), names(linkKit(kit, ['b'])));
  assert.equal(graphicsKit(kit, {graphics:'grayscale'}).objects.find(o => o.name === 'b/display.o'),
    kit.objects.find(o => o.name === 'b/display.o'));
  assert.equal(selectArtwork(b, 'grayscale'), artworkForGraphics(b.artwork, 'grayscale'));
  assert.notEqual(selectArtwork(b, 'grayscale'), b.artwork);
});

test('grayscale off, or the machine set to its original design: the kit itself, colour artwork', async () => {
  const kit = await openKit(await site());
  assert.equal(graphicsKit(kit, {}), kit);
  assert.equal(graphicsKit(kit, {graphics:'colorful'}), kit);
  assert.equal(graphicsKit(kit, {graphics:'grayscale', graphicsOverrides:{a:'colorful'}}), kit);
  assert.equal(selectArtwork(kit.machines[0], 'colorful'), artwork);
  // Set to grayscale alone while the rest keep their designs.
  assert.deepEqual(names(linkKit(graphicsKit(kit, {graphics:'colorful', graphicsOverrides:{a:'grayscale'}}), ['a', 'b'])),
    ['a/voice.o', 'graphics/grayscale/a/display.o', 'b/display.o', 'sdk/memory.o', 'sdk/startup.o']);
});

test('a machine declaring a grayscale design is never converted automatically, in any combination', async () => {
  const kit = await openKit(await site());
  const plain = {...kit.machines[0], grayscaleArtwork:grey, grayscaleCode:undefined};
  for (const m of [kit.machines[0], plain])
    for (const options of [{}, {graphics:'colorful'}, {graphics:'grayscale'}, {graphics:'grayscale', graphicsOverrides:{a:'colorful'}},
      {graphics:'colorful', graphicsOverrides:{a:'grayscale'}}]) {
      const shown = selectArtwork(m, graphicsForMachine(m, options));
      assert.ok(shown === m.artwork || shown === m.grayscaleArtwork, JSON.stringify(options));
      assert.notEqual(shown, artworkForGraphics(m.artwork, 'grayscale'), JSON.stringify(options));
    }
});

test('a kit without grayscale designs\' units links byte for byte as before, whatever the graphics', async () => {
  const kit = await openKit(await site({graphics:false}));
  for (const options of [{}, {graphics:'grayscale'}, {graphics:'colorful', graphicsOverrides:{a:'grayscale'}}]) {
    assert.equal(graphicsKit(kit, options), kit);
    assert.deepEqual(linkKit(graphicsKit(kit, options), ['a', 'b']).module, linkKit(kit, ['a', 'b']).module);
  }
});

test('a kit\'s graphics objects replace units of a machine whose design carries them', async () => {
  const base = await site();
  const own = base.graphicsObjects.grayscale[0];
  const opened = await openKit(base);
  assert.deepEqual(opened.graphicsObjects.grayscale.map(o => [o.name, o.owner, o.path]),
    [['a/display.o', 'a', 'graphics/grayscale/a/display.o']]);
  assert.equal((await openKit(await site({graphics:false}))).graphicsObjects, undefined);
  const noCode = base.machines.map(m => m.grayscaleCode ? {...m, grayscaleArtwork:grey, grayscaleCode:undefined} : m);
  for (const [why, graphicsObjects, machines] of [
    ['no objects', {grayscale:[]}], ['another look', {colorful:[own]}], ['another key', {grayscale:[{...own, service:'x'}]}],
    ['an object the kit lacks', {grayscale:[{...own, name:'a/other.o'}]}], ['another owner', {grayscale:[{...own, owner:'b'}]}],
    ['twice', {grayscale:[own, own]}], ['a machine without its own design', {grayscale:[own]}, noCode],
    ['another digest', {grayscale:[{...own, sha256:'0'.repeat(64)}]}]])
    await assert.rejects(openKit({...base, graphicsObjects, ...(machines ? {machines} : {})}),
      /Invalid graphics objects|hash mismatch/, why);
  // grayscaleCode names a machine that carries grayscale artwork.
  await assert.rejects(openKit({...base, machines:base.machines.map(m => ({...m, grayscaleCode:true}))}), /Invalid grayscale design/);
  // Without grayscaleCode, a design must keep its bindings' origins.
  await assert.rejects(openKit({...base, graphicsObjects:undefined,
    machines:base.machines.map(m => ({...m, grayscaleCode:undefined}))}), /origin or fill behavior/);
});

test('a site bundle carries its machines\' grayscale design units and generated grayscale artwork', async () => {
  const kit = await site({graphics:false});
  const w = machine('w', 36, 84, {artwork:artwork.replaceAll('a_', 'w_'), asset:'w.svg', grayscaleCode:true});
  const designed = moved.replaceAll('a_', 'w_');
  const payload = {machines:[w], objects:[await capsule('w/display.o', 'w', 'w_display')], notices:'',
    graphicsObjects:[await capsule('w/display.o', 'w', 'w_display', GREY_CODE)]};
  kit.fixed.w = {engine:36, page:84};
  const digest = await fieldDigest(designed);
  const filled = await fillGenerated({...payload, generated:{generator:'x', files:{'a.bin':'0'.repeat(64)}, data:[], previews:[],
    fields:[{machine:'w', field:'grayscaleArtwork', sha256:digest}]}}, new Map([[digest, JSON.stringify(designed)]]));
  assert.equal(filled.machines[0].grayscaleArtwork, designed);
  const opened = await openKit(spliceBundle(kit, filled));
  assert.deepEqual(opened.graphicsObjects.grayscale.map(o => o.name), ['w/display.o']);
  assert.deepEqual(names(linkKit(graphicsKit(opened, {graphics:'grayscale'}), ['w'])),
    ['graphics/grayscale/w/display.o', 'sdk/memory.o', 'sdk/startup.o']);
  // A site machine's selection links as before the unlock.
  assert.deepEqual(linkKit(graphicsKit(opened, {graphics:'grayscale'}), ['a']).module,
    linkKit(await openKit(await site({graphics:false})), ['a']).module);
  assert.throws(() => spliceBundle(kit, {...payload, graphicsObjects:[{...payload.graphicsObjects[0], owner:'a', name:'a/display.o'}]}),
    /Unsupported site bundle objects/);
});

test('a design with its own display code previews with its own module under its artwork', async () => {
  const own = {wasm:'b3du', sha256:'1'.repeat(64)}, grey = {wasm:'Z3JleQ==', sha256:'2'.repeat(64)};
  const designed = {id:'a', artwork, grayscaleArtwork:moved, grayscaleCode:true, preview:{...own, grayscale:grey}};
  assert.equal(previewModule(designed, 'grayscale'), designed.preview.grayscale);
  assert.equal(previewModule(designed, 'colorful'), designed.preview);
  // Without its own code, or without a module of its own, the machine's preview runs for either look.
  assert.equal(previewModule({...designed, grayscaleCode:undefined}, 'grayscale').wasm, own.wasm);
  assert.equal(previewModule({...designed, preview:own}, 'grayscale'), own);
  // The screen snapshots compile the module that goes with the artwork shown.
  const compiled = [];
  const snapshots = createSnapshotService({compile:async bytes => { compiled.push(Buffer.from(bytes).toString()); return {}; },
    PreviewDisplay:class { tick() { return []; } }, SvgDisplay:class { constructor() { this.root = {outerHTML:''}; } apply() {} },
    headerSvg:() => ''});
  const real = {...designed, controls:['a', 'b', 'c', 'd'], preview:{wasm:Buffer.from('own').toString('base64'),
    sha256:await sha256(Buffer.from('own')), defaults:[], grayscale:{wasm:Buffer.from('grey').toString('base64'),
      sha256:await sha256(Buffer.from('grey'))}}};
  await snapshots.render(real, real.grayscaleArtwork).catch(() => {});
  await snapshots.render(real, real.artwork).catch(() => {});
  assert.deepEqual(compiled.sort(), ['grey', 'own']);
});
