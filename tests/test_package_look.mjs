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
  const big = '<g id="lamp"><rect id="lamp_node_0" width="10" height="10" fill="#444444"/>' + '<rect fill="#555555"/>'.repeat(3000) + '</g>';
  await assert.rejects(Core.lookedXymod(bytes, {...machine, grayscaleArtwork: big}, 'grayscale'), /more than a page has/);
  // One with more texts than the published page: the device checks its kernel heap for each one (parseSvg).
  const texts = '<g id="lamp"><rect id="lamp_node_0" width="10" height="10" fill="#444444"/><text font-family="Inter" font-size="8" fill="#999999">A</text></g>';
  await assert.rejects(Core.lookedXymod(bytes, {...machine, grayscaleArtwork: texts}, 'grayscale'), /more texts than its published page/);
  const labelled = await file('label', '<g id="label"><text font-family="Inter" font-size="8" fill="#ff0000">A</text></g>');
  assert.ok(await Core.lookedXymod(labelled.bytes, {...labelled.machine, grayscaleArtwork: '<g id="label"><text font-family="Inter" font-size="8" fill="#777777">B</text></g>'}, 'grayscale'));
  // Artwork the conversion refuses.
  const odd = await file('odd', '<g><rect fill="url(#x)"/></g>');
  await assert.rejects(Core.lookedXymod(odd.bytes, odd.machine, 'grayscale'), /Unsupported SVG paint/);
});

test('Connect counts a file sent in the chosen look as up to date, and the published one as needing an update', async () => {
  const {bytes, pkg, machine} = await file();
  const grey = await Core.lookedXymod(bytes, machine, 'grayscale');
  const kit = {profile: {id: 'opxy-1.2.1', stock_bytes: 100, identities: {}}, machines: [], fixed: {}, packages: {packages: [pkg]}};
  const greyFile = {bytes: grey, sha256: await Core.sha256(grey), crc32: Core.xymodCrc32(grey)};
  const looked = new Map([['lamp', {from: pkg.sha256, file: greyFile, crcs: [greyFile.crc32]}]]);
  const inGrey = Core.lookedKit(kit, looked);
  assert.equal(Core.lookedKit(kit, looked), inGrey);  // the same kit while nothing changes
  assert.equal(Core.lookedKit(kit, new Map()), kit);
  assert.deepEqual(inGrey.packages.packages[0], {...pkg, bytes: grey.length, sha256: greyFile.sha256, crc32: greyFile.crc32, looks: [pkg.crc32, greyFile.crc32]});
  // In colour, with the gray file worked out: the published row, and both files as looks of this release.
  const inColour = Core.lookedKit(kit, new Map([['lamp', {from: pkg.sha256, file: null, crcs: [greyFile.crc32]}]]));
  assert.deepEqual(inColour.packages.packages[0], {...pkg, looks: [pkg.crc32, greyFile.crc32]});
  // Both files are ones this browser sent (`known`), so a change is an update.
  const notes = (kit, crc32, chosen = ['lamp']) => installPlan(Client, kit, {library: [], openXy: {loader: 'yes'}, known: [pkg.crc32, Core.xymodCrc32(grey), 'abad1dea'],
    mods: {files: [{id: 'lamp', name: 'Lamp', crc32}], settings: {state: 'ok', on: new Set(chosen)}}}, chosen, '1.0').notes;
  // Grayscale chosen: the gray file is up to date, the published one is updated.
  assert.deepEqual(notes(inGrey, Core.xymodCrc32(grey)), []);
  assert.deepEqual(notes(inGrey, pkg.crc32), ['Updates lamp']);
  // Back to the original look: the gray file is the one updated.
  assert.deepEqual(notes(kit, Core.xymodCrc32(grey)), ['Updates lamp']);
  assert.deepEqual(notes(kit, pkg.crc32), []);
  assert.deepEqual(notes(inColour, Core.xymodCrc32(grey)), ['Updates lamp']);
  // Not chosen (and off): a look difference alone isn't an update, in either direction; another release is.
  for (const shown of [inGrey, inColour]) {
    assert.deepEqual(notes(shown, pkg.crc32, []), []);
    assert.deepEqual(notes(shown, Core.xymodCrc32(grey), []), []);
    assert.deepEqual(notes(shown, 'abad1dea', []), ['Updates lamp']);
  }
  // Without the gray file worked out, only the published one is known to be this release.
  assert.deepEqual(notes(kit, 'abad1dea', []), ['Updates lamp']);
  // A newer published file: its row is its own again.
  const newer = {...kit, packages: {packages: [{...pkg, sha256: 'f'.repeat(64)}]}};
  assert.equal(Core.lookedKit(newer, looked).packages.packages[0].sha256, 'f'.repeat(64));
});

// FileLooks over one file, its machine with a preview file not fetched yet: `fetchPreview` and `fetchFile` stand for
// the network, each a function the test changes.
async function looks({mode = 'grayscale', ...more} = {}) {
  const {bytes, pkg, machine} = await file();
  const artwork = machine.artwork, m = Object.assign(machine, {artwork: undefined, previewFile: {file: 'lamp.preview.json'}}, more);
  const state = {mode, previews: 0, files: 0, settled: [],
    fetchPreview: async () => { m.artwork = artwork; return true; },
    fetchFile: async () => bytes};
  const fileLooks = Core.createFileLooks({machineFor: row => row.id === pkg.id ? m : undefined, modeFor: () => state.mode,
    loadPreview: () => { state.previews++; return state.fetchPreview(); }, publishedBytes: () => { state.files++; return state.fetchFile(); },
    settled: (row, look, outcome) => state.settled.push([look, outcome.refused])});
  return {bytes, pkg, m, state, fileLooks, grey: await Core.lookedXymod(bytes, {...m, artwork}, 'grayscale')};
}

test('a look that could not be worked out for want of a fetch is worked out again the next time', async () => {
  // The preview fails once (loadPackagePreview answers false); the next lookup fetches it again and recolours the file.
  const offline = await looks();
  offline.state.fetchPreview = async () => false;
  const first = await offline.fileLooks.look(offline.pkg);
  assert.deepEqual([first.file, first.sure, first.refused], [null, false, false]);
  assert.equal(offline.fileLooks.known(offline.pkg), false);
  assert.equal(offline.fileLooks.current([offline.pkg]).size, 0);  // the kit row stays the published file meanwhile
  offline.state.fetchPreview = async () => { offline.m.artwork = ART; return true; };
  const again = await offline.fileLooks.look(offline.pkg);
  assert.deepEqual([again.sure, Core.equal(again.file.bytes, offline.grey)], [true, true]);
  assert.equal(offline.state.previews, 2);
  assert.deepEqual(offline.fileLooks.current([offline.pkg]).get('lamp'), {from: offline.pkg.sha256, file: again.file, crcs: [again.file.crc32]});
  // The package download fails once: the same.
  const unreachable = await looks();
  unreachable.state.fetchFile = async () => { throw new Error('offline'); };
  assert.deepEqual(await unreachable.fileLooks.look(unreachable.pkg), {file: null, sure: false, refused: false, error: 'offline'});
  unreachable.state.fetchFile = async () => unreachable.bytes;
  assert.ok(Core.equal((await unreachable.fileLooks.look(unreachable.pkg)).file.bytes, unreachable.grey));
  assert.equal(unreachable.state.files, 2);
  // Once worked out, it is kept: nothing is fetched again.
  await unreachable.fileLooks.look(unreachable.pkg);
  assert.deepEqual([unreachable.state.files, unreachable.fileLooks.known(unreachable.pkg)], [2, true]);
});

test('a refusal of these bytes with this artwork is kept and said; the published look needs nothing fetched', async () => {
  const refusing = await looks();
  refusing.state.fetchPreview = async () => { refusing.m.artwork = '<g id="other"/>'; return true; };
  const refused = await refusing.fileLooks.look(refusing.pkg);
  assert.deepEqual([refused.file, refused.sure, refused.refused], [null, true, true]);
  assert.match(refused.error, /doesn't hold its artwork once/);
  await refusing.fileLooks.look(refusing.pkg);
  assert.deepEqual([refusing.state.files, refusing.fileLooks.refused(refusing.pkg), refusing.state.settled], [1, true, [['grayscale', true]]]);
  // In colour it isn't refused: the published file is that look.
  refusing.state.mode = 'colorful';
  assert.equal(refusing.fileLooks.refused(refusing.pkg), false);
  // Colour, a design with its own code, a machine without a screen, or a package without a machine: nothing fetched.
  for (const [mode, more] of [['colorful', {}], ['grayscale', {loadable: true, grayscaleCode: true}], ['grayscale', {previewFile: undefined}]]) {
    const plain = await looks({mode, ...more});
    assert.deepEqual(await plain.fileLooks.look(plain.pkg), {file: null, sure: true, refused: false});
    assert.deepEqual([plain.state.previews, plain.state.files, plain.fileLooks.known(plain.pkg)], [0, 0, true]);
  }
  const plain = await looks();
  assert.deepEqual(await plain.fileLooks.look({...plain.pkg, id: 'extension'}), {file: null, sure: true, refused: false});
});

test('lookups of one file in different looks, finishing in any order, each stand for their own look', async () => {
  const {pkg, state, fileLooks, bytes, grey} = await looks();
  let release;
  state.fetchFile = () => new Promise(resolve => { release = () => resolve(bytes); });
  const inGrey = fileLooks.look(pkg, 'grayscale');
  state.mode = 'colorful';
  assert.deepEqual(await fileLooks.look(pkg), {file: null, sure: true, refused: false});  // the later lookup, done first
  await new Promise(resolve => setTimeout(resolve, 0));
  release();
  await inGrey;
  // In colour the kit row is the published file, with the gray file's CRC-32 as another look of this release.
  const inColour = fileLooks.current([pkg]).get('lamp');
  assert.deepEqual([inColour.file, inColour.crcs], [null, [Core.xymodCrc32(grey)]]);
  state.mode = 'grayscale';
  assert.ok(Core.equal(fileLooks.current([pkg]).get('lamp').file.bytes, grey));
  // A newer published file isn't stood for by its older one's looks.
  assert.equal(fileLooks.current([{...pkg, sha256: 'f'.repeat(64)}]).size, 0);
});

test('inTurns runs a few at a time, in order of start, and counts each one done', async () => {
  let running = 0, most = 0;
  const done = [];
  const results = await Core.inTurns([5, 1, 4, 2, 3, 0], 3, async (ms, i) => {
    most = Math.max(most, ++running);
    await new Promise(resolve => setTimeout(resolve, ms));
    running--;
    return i * 10;
  }, (count, total) => done.push([count, total]));
  assert.deepEqual(results, [0, 10, 20, 30, 40, 50]);
  assert.equal(most, 3);
  assert.deepEqual(done.map(([count]) => count), [1, 2, 3, 4, 5, 6]);
  assert.ok(done.every(([, total]) => total === 6));
  assert.deepEqual(await Core.inTurns([], 3, async () => 1), []);
});

test('a preview the site has none of, or not the one listed, keeps its machine in colour; a network failure stops', async () => {
  const {bytes, pkg} = await file();
  const preview = utf8.encode(JSON.stringify({schema: 'open-xy.package-preview', schema_version: 1, id: 'lamp', artwork: ART, positions: [0], pages: false}));
  const listing = {file: 'lamp.preview.json', bytes: preview.length, sha256: await Core.sha256(preview)};
  const status = code => Object.assign(new Error(`HTTP ${code}`), {status: code});
  // Each answer the site may give, and whether it is final.
  for (const [answer, final] of [[() => { throw status(404); }, true], [() => { throw status(410); }, true],
    [async () => utf8.encode('{}'), true], [async () => preview.slice(1), true],
    [() => { throw new TypeError('Failed to fetch'); }, false], [() => { throw status(503); }, false], [() => { throw status(408); }, false],
    [() => { throw status(403); }, false], [() => { throw status(429); }, false]]) {
    const m = Object.assign(Core.packageMachine(pkg), {artwork: undefined, previewFile: listing});
    let files = 0, fetchFile = async () => bytes;
    const fileLooks = Core.createFileLooks({machineFor: () => m, modeFor: () => 'grayscale',
      loadPreview: m => Core.loadPackagePreview(m, async () => answer()), publishedBytes: () => { files++; return fetchFile(); }});
    const outcome = await fileLooks.look(pkg);
    assert.equal(Core.previewMissing(m), final);
    if (final) {
      // In colour for good: installed as published, said so (refused), and not asked again.
      assert.deepEqual([outcome.file, outcome.sure, outcome.refused, fileLooks.refused(pkg)], [null, true, true, true]);
      Core.retryPackagePreview(m);
      assert.equal(Core.pendingPreview(m), false);
      // Its file is still fetched and checked: a wrong or missing one stops what needs it.
      const strict = Core.createFileLooks({machineFor: () => m, modeFor: () => 'grayscale', loadPreview: async () => false,
        publishedBytes: async () => { throw new Error('lamp: missing package artifact'); }});
      assert.deepEqual(await strict.look(pkg), {file: null, sure: false, refused: false, error: 'lamp: missing package artifact'});
    } else {
      // Tried again next time: the stop stays until it is fetched.
      assert.deepEqual([outcome.sure, fileLooks.refused(pkg)], [false, false]);
      Core.retryPackagePreview(m);
      assert.equal(Core.pendingPreview(m), true);
    }
    assert.equal(files, final ? 1 : 0);
  }
});
