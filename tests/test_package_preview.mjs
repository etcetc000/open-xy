import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {allMachines, graphicsForMachine, loadPackagePreview, packageMachine, pendingPreview, previewMissing, readPackagePreview, retryPackagePreview, sha256} from '../builder/core.mjs';
import {createGraphicsConfiguration} from '../builder/graphics-configuration.mjs';
import {packagePreviews, showcaseFiles} from '../builder/showcase.mjs';
import {listedPackages} from '../tools/site_packages.mjs';
import {makeXymod} from './fixtures/xymod.mjs';

const utf8 = new TextEncoder();
const PREVIEW = {wasm:'AGFzbQEAAAA=', sha256:'a'.repeat(64), graphics:{nodes:[]}, defaults:[0, 1]};

// A package row with its preview file (tooling/package_preview.py), and the file's bytes.
async function listed(id, record = {}) {
  const {pkg, bytes} = await makeXymod({id, name:id[0].toUpperCase() + id.slice(1)});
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
