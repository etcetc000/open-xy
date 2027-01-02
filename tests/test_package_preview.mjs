import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {allMachines, browseKind, createFileLooks, graphicsForMachine, keepsColour, loadPackagePreview, lookedKit, packageMachine, pendingPreview, previewModule, previewMissing, readPackagePreview, retryPackagePreview, sha256, xymodCrc32} from '../builder/core.mjs';
import {createGraphicsConfiguration} from '../builder/graphics-configuration.mjs';
import {packagePreviews, packageScreens, showcaseFiles} from '../builder/showcase.mjs';
import {listedPackages} from '../tools/site_packages.mjs';
import {makeXymod} from './fixtures/xymod.mjs';

const utf8 = new TextEncoder();
const PREVIEW = {wasm:'AGFzbQEAAAA=', sha256:'a'.repeat(64), graphics:{nodes:[]}, defaults:[0, 1]};

// A package row with its preview file (tooling/package_preview.py), and the file's bytes.
async function listed(id, record = {}, made = {}) {
  const {pkg, bytes} = await makeXymod({id, name:id[0].toUpperCase() + id.slice(1), ...made});
  const preview = utf8.encode(JSON.stringify({schema:'open-xy.package-preview', schema_version:1, id, artwork:'<g id="art"/>',
    positions:[0, 1], pages:false, preview:PREVIEW, ...record}));
  return {pkg:{...pkg, controls:['Tone', 'Air'], icon:'M0 0L1 1',
    preview:{file:id + '.preview.json', bytes:preview.length, sha256:await sha256(preview)}}, bytes, preview};
}

const served = (files, status = undefined) => {
  const urls = [];
  const fetchBytes = async url => {
    urls.push(url);
    if (!Object.hasOwn(files, url)) throw Object.assign(new Error('missing ' + url), {status});
    return files[url];
  };
  return {urls, fetchBytes};
};

test('a synth file for an aux track is an aux controller in the lists, with and without its preview', async () => {
  const tape = await listed('gem'), synth = await listed('synth');
  const [machine, other] = [{...tape.pkg, features:['auxTrack']}, synth.pkg].map(packageMachine);
  assert.deepEqual([machine.kind, browseKind(machine), browseKind(other), other.features], ['synth', 'controller', 'synth', undefined]);
  await loadPackagePreview(machine, served({'packages/gem.preview.json':tape.preview}).fetchBytes);
  assert.equal(browseKind(machine), 'controller');
});

test('a listed machine fetches its preview once, when asked, and keeps it', async () => {
  const gem = await listed('gem');
  const kit = {machines:[], packages:{packages:[gem.pkg]}};
  const [machine] = allMachines(kit);
  // The lists have its controls and icon from the index; nothing is fetched yet.
  assert.deepEqual([machine.controls, machine.icon, machine.artwork, machine.preview], [['Tone', 'Air'], 'M0 0L1 1', undefined, undefined]);
  assert.equal(pendingPreview(machine), true);
  // The same machine every time, so what it is given stays with it.
  assert.equal(allMachines(kit)[0], machine);
  const {urls, fetchBytes} = served({'packages/gem.preview.json':gem.preview});
  const [first, second] = await Promise.all([loadPackagePreview(machine, fetchBytes), loadPackagePreview(machine, fetchBytes)]);
  assert.deepEqual([first, second, urls], [true, true, ['packages/gem.preview.json']]);
  assert.deepEqual([machine.artwork, machine.positions, machine.pages, machine.preview], ['<g id="art"/>', [0, 1], false, PREVIEW]);
  assert.equal(pendingPreview(machine), false);
  assert.equal(await loadPackagePreview(machine, fetchBytes), true);
  assert.equal(urls.length, 1);
  assert.deepEqual(allMachines(kit)[0].preview, PREVIEW);
});

test("a listed machine takes the look chosen for all, even before its preview is fetched, and one of its own after", async () => {
  const gem = await listed('gem'), {pkg} = await makeXymod({id:'plain', name:'Plain'});
  const machine = packageMachine(gem.pkg), plain = packageMachine(pkg);
  const looks = createGraphicsConfiguration();
  // Grayscale for all stays on with only file machines selected (the Extensions page's switch), and recolours them.
  assert.equal(looks.setAll([machine, plain], 'grayscale'), true);
  assert.deepEqual(looks.summary([machine, plain]), {enabled:true, customized:0});
  assert.deepEqual([looks.modeFor(machine), looks.modeFor(plain)], ['grayscale', 'colorful']);
  // Its own look needs its screen: none before its preview is fetched.
  assert.equal(looks.setMachine(machine, 'colorful'), false);
  await loadPackagePreview(machine, served({'packages/gem.preview.json':gem.preview}).fetchBytes);
  assert.equal(looks.modeFor(machine), 'grayscale');
  assert.equal(looks.setMachine(machine, 'colorful'), true);
  assert.deepEqual([looks.modeFor(machine), looks.summary([machine])], ['colorful', {enabled:false, customized:1}]);
  assert.equal(graphicsForMachine(machine, {graphics:'grayscale', graphicsOverrides:{gem:'colorful'}}), 'colorful');
  // A grayscale design with its own display code stays in colour in a file: its code can't be swapped.
  const coded = await listed('coded', {grayscaleCode:true});
  const file = packageMachine(coded.pkg);
  await loadPackagePreview(file, served({'packages/coded.preview.json':coded.preview}).fetchBytes);
  assert.equal(file.grayscaleCode, true);
  assert.equal(looks.modeFor(file), 'colorful');
  assert.equal(looks.setMachine(file, 'grayscale'), false);
  assert.deepEqual(looks.summary([file]), {enabled:false, customized:0});
});

// A machine whose grayscale design has its own display code, with that design's own file and preview file.
async function designed(id = 'coded') {
  const own = await listed(id, {grayscaleCode:true}), grey = await listed(id, {artwork:'<g id="grey"/>', preview:{...PREVIEW, sha256:'b'.repeat(64)}},
    {defaultParams:[8, 7, 6, 5, 4, 3, 2, 1]});
  const listing = {file:id + '.grayscale.xymod', bytes:grey.bytes.length, sha256:grey.pkg.sha256, crc32:grey.pkg.crc32, memory:{gui:{code:9}},
    preview:{...grey.pkg.preview, file:id + '.grayscale.preview.json'}};
  return {own, grey, pkg:{...own.pkg, grayscale:listing},
    files:{[`packages/${id}.preview.json`]:own.preview, [`packages/${id}.grayscale.preview.json`]:grey.preview}};
}

test("a design with its own display code and its own file is shown and chosen in grayscale", async () => {
  const {pkg, files} = await designed(), machine = packageMachine(pkg);
  assert.equal(machine.grayscaleFile.file, 'coded.grayscale.xymod');
  const rows = [], {fetchBytes} = served(files);
  assert.equal(await loadPackagePreview(machine, (url, row) => { rows.push([url, row.sha256]); return fetchBytes(url); }), true);
  assert.deepEqual(rows, [['packages/coded.preview.json', pkg.sha256], ['packages/coded.grayscale.preview.json', pkg.grayscale.sha256]]);
  // As a linked machine's kit entry holds its design: its artwork, and its module beside the original's.
  assert.deepEqual([machine.artwork, machine.grayscaleArtwork, machine.grayscaleCode], ['<g id="art"/>', '<g id="grey"/>', true]);
  assert.equal(previewModule(machine, 'grayscale').sha256, 'b'.repeat(64));
  assert.equal(previewModule(machine, 'colorful').sha256, 'a'.repeat(64));
  const looks = createGraphicsConfiguration();
  assert.equal(keepsColour(machine), false);
  assert.equal(looks.setAll([machine], 'grayscale'), true);
  assert.equal(looks.modeFor(machine), 'grayscale');
  assert.deepEqual([looks.setMachine(machine, 'colorful'), looks.modeFor(machine)], [true, 'colorful']);
  // Its design's preview missing leaves it its icon, as its own missing does.
  const half = packageMachine(pkg);
  assert.equal(await loadPackagePreview(half, served({'packages/coded.preview.json':files['packages/coded.preview.json']}).fetchBytes), false);
  // A listing not well formed is none: the machine stays in colour.
  for (const bad of [{file:'other.grayscale.xymod'}, {sha256:'x'}, {crc32:undefined}, {memory:undefined}, {bytes:0}])
    assert.equal(packageMachine({...pkg, grayscale:{...pkg.grayscale, ...bad}}).grayscaleFile, undefined);
});

test("in grayscale the page installs that design's own file, checked, whatever its previews", async () => {
  const {own, grey, pkg} = await designed(), machine = packageMachine(pkg);
  const state = {bytes:grey.bytes, asked:[], mode:'grayscale'};
  const make = () => createFileLooks({machineFor:() => machine, modeFor:() => state.mode, loadPreview:() => assert.fail('no preview is needed'),
    // As the page's: a file unlike its listing throws (app.mjs publishedBytes).
    publishedBytes:async row => { state.asked.push([row.id, row.file, row.sha256]); if (!state.bytes) throw new Error('offline');
      if (await sha256(state.bytes) !== row.sha256) throw new Error('SHA-256 mismatch'); return state.bytes; }});
  state.bytes = null;
  const looks = make();
  assert.deepEqual(await looks.look(pkg), {file:null, sure:false, refused:false, error:'offline'});
  state.bytes = grey.bytes;
  const {file, sure} = await looks.look(pkg);
  assert.equal(sure, true);
  assert.deepEqual([file.sha256, file.crc32, file.memory], [pkg.grayscale.sha256, pkg.grayscale.crc32, {gui:{code:9}}]);
  assert.deepEqual(state.asked.at(-1), ['coded', 'coded.grayscale.xymod', pkg.grayscale.sha256]);
  // The kit's row names that file and its memory; Connect knows either look as this release.
  const row = lookedKit({packages:{packages:[pkg]}}, looks.current([pkg])).packages.packages[0];
  assert.deepEqual([row.sha256, row.memory, row.looks], [pkg.grayscale.sha256, {gui:{code:9}}, [pkg.crc32, pkg.grayscale.crc32]]);
  state.mode = 'colorful';
  assert.deepEqual(await looks.look(pkg), {file:null, sure:true, refused:false});
  assert.deepEqual(make().current([pkg]).get('coded').crcs, [pkg.grayscale.crc32]);
  // A file unlike its listing stops the install, as a wrong machine file does: never colour in its place.
  state.mode = 'grayscale'; state.bytes = (await listed('other')).bytes;
  const wrong = make();
  assert.deepEqual(await wrong.look(pkg), {file:null, sure:false, refused:false, error:'SHA-256 mismatch'});
  assert.equal(wrong.refused(pkg), false);
  // One listed so, but another machine's, is refused: the machine installs in colour and the page says so.
  const listing = {bytes:state.bytes.length, sha256:await sha256(state.bytes), crc32:xymodCrc32(state.bytes)};
  Object.assign(machine.grayscaleFile, listing);
  const other = make(), outcome = await other.look(pkg);
  assert.deepEqual([outcome.file, outcome.refused, other.refused(pkg)], [null, true, true]);
  assert.ok(own.bytes.length);
});

test('a preview file that is missing, altered or not its own leaves the machine its icon', async () => {
  const gem = await listed('gem'), other = await listed('other');
  // Unreachable (no answer, as offline) may pass next time; the others are final: the site has none, or sent another.
  const cases = {
    unreachable:{},
    missing:{status:404},
    altered:{'packages/gem.preview.json':gem.preview.map((b, i) => i === 20 ? b ^ 1 : b)},
    shorter:{'packages/gem.preview.json':gem.preview.slice(1)},
    another:{'packages/gem.preview.json':other.preview},
  };
  for (const [why, {status, ...files}] of Object.entries(cases)) {
    const machine = packageMachine(gem.pkg), final = why !== 'unreachable';
    const {urls, fetchBytes} = served(files, status);
    assert.equal(await loadPackagePreview(machine, fetchBytes), false, why);
    assert.deepEqual([machine.artwork, machine.preview, pendingPreview(machine)], [undefined, undefined, false], why);
    // Not fetched again (a card keeps its icon) until the side panel asks for it.
    assert.equal(await loadPackagePreview(machine, fetchBytes), false, why);
    assert.equal(urls.length, 1, why);
    assert.equal(previewMissing(machine), final, why);
    retryPackagePreview(machine);
    assert.equal(pendingPreview(machine), !final, why);
    assert.equal(await loadPackagePreview(machine, fetchBytes), false, why);
    assert.equal(urls.length, final ? 1 : 2, why);
  }
  // A retry that finds the file gives the machine its preview.
  const machine = packageMachine(gem.pkg), files = {};
  const {urls, fetchBytes} = served(files);
  assert.equal(await loadPackagePreview(machine, fetchBytes), false);
  files['packages/gem.preview.json'] = gem.preview;
  retryPackagePreview(machine);
  assert.deepEqual([await loadPackagePreview(machine, fetchBytes), machine.artwork, urls.length], [true, '<g id="art"/>', 2]);
  // Another machine's file, under its listing's size and hash, is refused by what it says.
  const forged = {...gem.pkg, preview:{...gem.pkg.preview, bytes:other.preview.length, sha256:await sha256(other.preview)}};
  await assert.rejects(readPackagePreview(packageMachine(forged), other.preview), /not its preview file/);
  // A preview module not well formed is refused too.
  const bad = await listed('bad', {preview:{wasm:'x', sha256:'nope'}});
  await assert.rejects(readPackagePreview(packageMachine(bad.pkg), bad.preview), /invalid browser preview/);
});

test('an index without previews opens as before', async () => {
  const {pkg} = await makeXymod({id:'plain', name:'Plain'});
  const machine = packageMachine(pkg);
  assert.deepEqual([machine.controls, machine.icon, machine.previewFile, pendingPreview(machine)], [[], undefined, undefined, false]);
  const {urls, fetchBytes} = served({});
  assert.equal(await loadPackagePreview(machine, fetchBytes), false);
  assert.deepEqual(urls, []);
  // A listing not well formed is no preview, never a refused kit.
  for (const preview of [{file:'other.preview.json', bytes:10, sha256:'a'.repeat(64)}, {file:'plain.preview.json', bytes:0, sha256:'a'.repeat(64)},
    {file:'plain.preview.json', bytes:10, sha256:'A'}, 'plain.preview.json'])
    assert.equal(packageMachine({...pkg, preview}).previewFile, undefined);
});

test("the landing page plays a listed machine from its preview file, and shows the package's screen without one", async () => {
  const gem = await listed('gem'), plain = await makeXymod({id:'plain', name:'Plain'});
  const collection = {machines:[], packages:{packages:[gem.pkg, plain.pkg]}};
  const files = [{fileName:'packages/gem.xymod', source:gem.bytes}, {fileName:'packages/gem.preview.json', source:gem.preview}];
  const previews = await packagePreviews(collection, files);
  assert.deepEqual(Object.keys(previews), ['gem']);
  const showcase = showcaseFiles(collection, {plain:'<svg id="plain"/>'}, previews);
  const listing = JSON.parse(showcase.get('showcase.json')).machines;
  assert.deepEqual(listing.map(m => [m.id, m.artwork, m.playable]), [['gem', true, true], ['plain', true, false]]);
  const full = JSON.parse(showcase.get('showcase/gem.json'));
  assert.deepEqual([full.artwork, full.controls, full.positions, full.preview], ['<g id="art"/>', ['Tone', 'Air'], [0, 1], PREVIEW]);
  // A preview file unlike its listing is left out: the machine has its package's screen, if any.
  const altered = [{fileName:'packages/gem.preview.json', source:gem.preview.slice(1)}];
  assert.deepEqual(await packagePreviews(collection, altered), {});
});

test('the site publishes each listed preview file and leaves out one missing or altered', async () => {
  const gem = await listed('gem'), lost = await listed('lost'), plain = await makeXymod({id:'plain', name:'Plain'});
  const folder = mkdtempSync(join(tmpdir(), 'opxy-previews-'));
  try {
    const index = {packages:[gem.pkg, lost.pkg, plain.pkg]};
    writeFileSync(join(folder, 'index.json'), JSON.stringify(index));
    for (const {pkg, bytes} of [gem, lost, plain]) writeFileSync(join(folder, pkg.file), bytes);
    writeFileSync(join(folder, 'gem.preview.json'), gem.preview);
    const warnings = [];
    const files = listedPackages(JSON.stringify({packages:index}), folder, null, message => warnings.push(message));
    assert.deepEqual(files.map(f => f.fileName), ['packages/index.json', 'packages/gem.xymod', 'packages/gem.preview.json',
      'packages/lost.xymod', 'packages/plain.xymod']);
    assert.deepEqual(warnings, ['packages/lost.preview.json is missing; lost shows no preview.']);
    // A grayscale design's own file and preview file are published beside them, and a changed one stops the build.
    const {pkg, own, grey} = await designed('coded'), both = JSON.stringify({packages:{packages:[pkg]}});
    for (const [name, bytes] of [[pkg.file, own.bytes], [pkg.preview.file, own.preview], [pkg.grayscale.file, grey.bytes],
      [pkg.grayscale.preview.file, grey.preview]]) writeFileSync(join(folder, name), bytes);
    assert.deepEqual(listedPackages(both, folder).map(f => f.fileName), ['packages/index.json', 'packages/coded.xymod',
      'packages/coded.preview.json', 'packages/coded.grayscale.xymod', 'packages/coded.grayscale.preview.json']);
    // The site build reads its machines' screens from those files: the original's, one for each machine.
    const screens = await packageScreens(listedPackages(both, folder));
    assert.deepEqual(Object.keys(screens), ['coded']);
    writeFileSync(join(folder, pkg.grayscale.file), own.bytes.slice(1));
    assert.throws(() => listedPackages(both, folder), /coded\.grayscale\.xymod differs/);
    writeFileSync(join(folder, 'gem.preview.json'), gem.preview.slice(1));
    warnings.length = 0;
    assert.ok(!listedPackages(JSON.stringify({packages:index}), folder, null, message => warnings.push(message))
      .some(f => f.fileName === 'packages/gem.preview.json'));
    assert.match(warnings[0], /gem\.preview\.json is unlike the kit's listing/);
  } finally { rmSync(folder, {recursive:true, force:true}); }
});

test("a player that draws nothing of its own shows its artwork on its card; one that draws runs its module", async () => {
  const {createSnapshotService} = await import('../builder/machine-snapshots.mjs');
  // Chords-like: a player with a panel and no preview module.
  const chords = await listed('chords', {preview:undefined, positions:[0, 1, 2, 3]});
  const machine = packageMachine({...chords.pkg, kind:'player'});
  assert.equal(await loadPackagePreview(machine, served({'packages/chords.preview.json':chords.preview}).fetchBytes), true);
  assert.deepEqual([machine.artwork, machine.preview], ['<g id="art"/>', undefined]);
  const rendered = [];
  const snapshots = createSnapshotService({compile:async () => { rendered.push('compiled'); return {}; }});
  assert.equal(await snapshots.screen(machine, machine.artwork, '<svg id="screen"></svg>'), '<svg id="screen"><g id="art"/></svg>');
  assert.deepEqual(rendered, []);
  // A drawing player's file carries its module (preview.player), which its card runs.
  const drawn = await listed('arp', {preview:{...PREVIEW, player:true}});
  const player = packageMachine({...drawn.pkg, kind:'player'});
  await loadPackagePreview(player, served({'packages/arp.preview.json':drawn.preview}).fetchBytes);
  assert.equal(player.preview.player, true);
  await assert.rejects(snapshots.screen(player, player.artwork, '<svg></svg>'), /Preview module hash mismatch/);
});
