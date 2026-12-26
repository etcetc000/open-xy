import test from 'node:test';
import assert from 'node:assert/strict';
import * as Core from '../builder/core.mjs';
import * as Client from '../builder/xy-forever.mjs';
import {installPlan} from '../builder/connect.mjs';
import {makeXymod, openXyPacked} from './fixtures/xymod.mjs';

const utf8 = new TextEncoder(), text = new TextDecoder();
const ART = '<g id="lamp"><rect id="lamp_node_0" width="10" height="10" fill="#ff0000"/><rect width="4" height="4" fill="#0000ff"/></g>';

// A machine file as Open-XY packs one, its display holding ART, and its machine with its preview's artwork.
async function file(id = 'lamp', artwork = ART, more = {}) {
  const display = utf8.encode(`<svg xmlns="http://www.w3.org/2000/svg"><rect id="header" fill="#123456"/>${artwork}</svg>`);
  const {pkg, bytes: raw} = await makeXymod({id, content: {[`display/${id}.svg`]: display}});
  const bytes = openXyPacked(raw);
  const listed = {...pkg, bytes: bytes.length, sha256: await Core.sha256(bytes), crc32: Core.xymodCrc32(bytes)};
  return {bytes, pkg: listed, machine: Object.assign(Core.packageMachine(listed), {artwork, ...more})};
}
const displayOf = async bytes => text.decode(Object.entries((await Core.readXymod(bytes)).content).find(([path]) => path.startsWith('display/'))[1]);

test('a file in grayscale holds its artwork as a linked machine has it, and nothing else of it changes', async () => {
  const {bytes, machine} = await file();
  const grey = await Core.lookedXymod(bytes, machine, 'grayscale');
  assert.ok(grey && !Core.equal(grey, bytes));
  const before = await Core.readXymod(bytes), after = await Core.readXymod(grey, {expectedId: 'lamp'});
  // Its display: the stock header as it was, its artwork as selectArtwork makes it.
  const shown = await displayOf(grey);
  assert.equal(shown, (await displayOf(bytes)).replace(ART, Core.selectArtwork(machine, 'grayscale')));
  assert.match(shown, /<rect id="header" fill="#123456"\/>/);
  assert.doesNotMatch(shown.slice(shown.indexOf('<g')), /#ff0000|#0000ff/);
  // The manifest states the new content and file size; the rest as published.
  const {content, memory, ...rest} = after.manifest, {content: was, memory: had, ...published} = before.manifest;
  assert.deepEqual(rest, published);
  assert.deepEqual(content.map(c => c.path), was.map(c => c.path));
  assert.equal(content.find(c => c.path.startsWith('display/')).bytes, utf8.encode(shown).length);
  assert.deepEqual(Object.values(memory).map(m => m.load_overhead), [grey.length + 32768, grey.length + 32768]);
  assert.equal(memory.gui.page, had.gui.page);
  // The same file every time, so what counts as installed never changes back and forth.
  assert.ok(Core.equal(await Core.lookedXymod(bytes, machine, 'grayscale'), grey));
  assert.equal(after.crc32, Core.xymodCrc32(grey));
});

test('a file stays as published in its own look, without its preview, with artwork already gray, or with its design\'s own code', async () => {
  const {bytes, machine} = await file();
  assert.equal(await Core.lookedXymod(bytes, machine, 'colorful'), null);
  assert.equal(await Core.lookedXymod(bytes, {...machine, artwork: undefined}, 'grayscale'), null);
  assert.equal(await Core.lookedXymod(bytes, {...machine, grayscaleCode: true}, 'grayscale'), null);
  const gray = await file('dim', '<g><rect fill="#808080"/></g>');
  assert.equal(await Core.lookedXymod(gray.bytes, gray.machine, 'grayscale'), null);
  // A developer's grayscale design (no code of its own) is used as it is.
  const design = '<g id="lamp"><rect id="lamp_node_0" width="10" height="10" fill="#444444"/><rect width="4" height="4" fill="#999999"/></g>';
  const designed = await Core.lookedXymod(bytes, {...machine, grayscaleArtwork: design}, 'grayscale');
  assert.ok((await displayOf(designed)).includes(design));
});

test("a file that can't be rewritten exactly is refused, so it installs as published", async () => {
  const {bytes, machine} = await file();
  // Not packed as Open-XY packs one: the test fixture's own layout (SUMS last).
  const {bytes: raw, pkg} = await makeXymod({id: 'lamp', content: {'display/lamp.svg': utf8.encode(`<svg>${ART}</svg>`)}});
  await assert.rejects(Core.lookedXymod(raw, {...Core.packageMachine(pkg), artwork: ART}, 'grayscale'), /not packed as Open-XY packs/);
  // A display that doesn't hold its artwork exactly once.
  await assert.rejects(Core.lookedXymod(bytes, {...machine, artwork: '<g id="other"/>'}, 'grayscale'), /doesn't hold its artwork once/);
  const twice = await file('twice', ART + ART);
  await assert.rejects(Core.lookedXymod(twice.bytes, {...twice.machine, artwork: ART}, 'grayscale'), /doesn't hold its artwork once/);
  // A developer's design larger than a page's room on the device.
  const big = '<g id="lamp"><rect id="lamp_node_0" width="10" height="10" fill="#444444"/>' + '<rect fill="#555555"/>'.repeat(2000) + '</g>';
  await assert.rejects(Core.lookedXymod(bytes, {...machine, grayscaleArtwork: big}, 'grayscale'), /more than a page has/);
  // Artwork the conversion refuses.
  const odd = await file('odd', '<g><rect fill="url(#x)"/></g>');
  await assert.rejects(Core.lookedXymod(odd.bytes, odd.machine, 'grayscale'), /Unsupported SVG paint/);
});

test('Connect counts a file sent in the chosen look as up to date, and the published one as needing an update', async () => {
  const {bytes, pkg, machine} = await file();
  const grey = await Core.lookedXymod(bytes, machine, 'grayscale');
  const kit = {profile: {id: 'opxy-1.2.1', stock_bytes: 100, identities: {}}, machines: [], fixed: {}, packages: {packages: [pkg]}};
  const looked = new Map([['lamp', {from: pkg.sha256, bytes: grey, sha256: await Core.sha256(grey), crc32: Core.xymodCrc32(grey)}]]);
  const inGrey = Core.lookedKit(kit, looked);
  assert.equal(Core.lookedKit(kit, looked), inGrey);  // the same kit while nothing changes
  assert.equal(Core.lookedKit(kit, new Map()), kit);
  assert.deepEqual(inGrey.packages.packages[0], {...pkg, bytes: grey.length, sha256: looked.get('lamp').sha256, crc32: Core.xymodCrc32(grey)});
  // Both files are ones this browser sent (`known`), so a change is an update.
  const notes = (kit, crc32) => installPlan(Client, kit, {library: [], openXy: {loader: 'yes'}, known: [pkg.crc32, Core.xymodCrc32(grey)],
    mods: {files: [{id: 'lamp', name: 'Lamp', crc32}], settings: {state: 'ok', on: new Set(['lamp'])}}}, ['lamp'], '1.0').notes;
  // Grayscale chosen: the gray file is up to date, the published one is updated.
  assert.deepEqual(notes(inGrey, Core.xymodCrc32(grey)), []);
  assert.deepEqual(notes(inGrey, pkg.crc32), ['Updates lamp']);
  // Back to the original look: the gray file is the one updated.
  assert.deepEqual(notes(kit, Core.xymodCrc32(grey)), ['Updates lamp']);
  assert.deepEqual(notes(kit, pkg.crc32), []);
  // A newer published file: its row is its own again.
  const newer = {...kit, packages: {packages: [{...pkg, sha256: 'f'.repeat(64)}]}};
  assert.equal(Core.lookedKit(newer, looked).packages.packages[0].sha256, 'f'.repeat(64));
});
