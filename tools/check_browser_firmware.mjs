// Private input check. Emits only into the maintainer's ignored output directory.
import {existsSync, readFileSync, writeFileSync, mkdirSync} from 'node:fs';
import {resolve} from 'node:path';
import assert from 'node:assert/strict';
import {Worker, isMainThread, parentPort, workerData} from 'node:worker_threads';
import {releaseJobs} from './browser_link_reference.mjs';
import {openKit, graphicsKit, linkModule as linkKit, patchFirmware, recoverFirmware, readLdr, buildAssets, zipFiles, checkedSelections, imageSettings, memoryKit, moduleBytes, offersExpandedMemory, sha256, stepSettings, RECOVERABLE_MACHINES} from '../builder/core.mjs';
// The settings recovery reports for a build: the image's own, and each unit capability's value
// (fast_helpers) when a selected extension carries it, which no image site shows.
// A step capability's (hot_code, with the kit's plan) too: recovery undoes the step and reports its value.
const recoveredSettings = (linked, firmware, chosen = {}) => {
  const carried = Object.entries(linked.units ?? {}).filter(([c]) => (kit.extensions ?? [])
    .some(e => linked.extensions.includes(e.id) && (e.capabilities ?? []).includes(c)));
  const held = {...imageSettings(kit, firmware), ...Object.fromEntries(carried), ...stepSettings(kit, linked.extensions, chosen)};
  return Object.keys(held).length ? {settings: held} : {};
};
const [directory, stockFile, content] = process.argv.slice(2);
const kit = await openKit(JSON.parse(readFileSync(resolve(directory, 'kit.json'))));
const stock = new Uint8Array(readFileSync(stockFile));
const catalog = new Uint8Array(readFileSync(resolve(content, 'op1_factory.json')));
const selections = JSON.parse(readFileSync(resolve(directory, 'reference/selections.json')));
const expandedFile = resolve(directory, 'reference/selections-expanded.json');
const expandedSelections = existsSync(expandedFile) ? JSON.parse(readFileSync(expandedFile)) : [];
// The checks of each selection run side by side in worker threads (OPXY_RELEASE_JOBS or one per CPU, at most 8),
// each taking every jobs-th selection of each layout; the main thread runs the checks of the whole kit and gathers the refusals.
const shard = isMainThread ? null : workerData;
// Each worker opens the whole kit, so there are at most 8, to bound memory.
const jobs = shard ? 1 : Math.max(1, Math.min(releaseJobs(process.env, 8), 8, Math.max(selections.length, expandedSelections.length)));
const share = list => shard ? list.filter((_, i) => i % shard.count === shard.index) : jobs > 1 ? [] : list;
const threads = [];
// Each settles with {refusals} or {error}, so a worker that fails while the main thread is still checking is reported
// below rather than as an unhandled rejection.
const workers = Array.from({length: jobs > 1 ? jobs : 0}, (_, index) => new Promise((done, fail) => {
  const worker = new Worker(new URL(import.meta.url), {argv: process.argv.slice(2), workerData: {index, count: jobs}});
  threads.push(worker);
  let refusals = null;
  worker.on('message', message => { refusals = message; });
  worker.on('error', fail);
  worker.on('exit', code => refusals && code === 0 ? done(refusals) : fail(new Error(`Firmware check worker ${index} stopped (${code})`)));
}).then(refusals => ({refusals}), error => ({error})));
// The first worker to fail stops the others at once; the main thread reports it once its own checks end.
const failed = new Promise((_, fail) => workers.forEach(worker => worker.then(settled => settled.error && fail(settled.error))));
failed.catch(() => threads.forEach(worker => worker.terminate()));
if (!shard) assert.deepEqual(await recoverFirmware(kit, stock), {stock, selected:null});
const rejected = JSON.parse(readFileSync(resolve(directory, 'reference/capacity-rejections.json')));
if (!shard && rejected.length) {
  assert.ok(offersExpandedMemory(kit.profile), 'Capacity rejections require a checked larger layout');
  const expanded = JSON.parse(readFileSync(resolve(directory, 'reference/selections-expanded.json')));
  for (const result of rejected) {
    assert.throws(() => linkKit(kit, result.selected, result.layout, result.extensions, result.settings), error => error.capacity === true);
    assert.ok(!selections.some(r => r.name === result.name), 'Rejected selection produced standard firmware');
    const larger = expanded.filter(r => r.name === result.name + '-expanded');
    assert.equal(larger.length, 1, 'Capacity rejection lacks expanded GNU parity');
    for (const key of ['selected', 'extensions', 'layout', 'settings']) assert.deepEqual(larger[0][key], result[key]);
    assert.equal(larger[0].sizes.allocated - moduleBytes(kit.profile), result.excess);
  }
}
// A selection numbered with a layout (the native package's own) is recovered with it.
// hot_code at 1 refuses a selection whose code it cannot move safely (a reference into a region it moves, an entry
// window or the Drumline home): the step throws, as sdk.py build's does. Such a selection is listed, never written;
// the Python check requires its own step to refuse each one too (check_browser_firmware.py).
const hotRefusals = [];
const hotRefused = async (name, run) => {
  try { return await run(); }
  catch (error) {
    if (!/^hot_code: /.test(error.message)) throw error;
    hotRefusals.push({name, reason: error.message});
    console.log('hot_code refused:', name, error.message);
    return null;
  }
};
// A selection with grayscale designs' own units comes back with the look each of those machines was built in
// (recoverFirmware's graphics): these are built in the machines' own designs, and each such selection again with
// those machines set to grayscale.
const designOwners = selected => [...new Set((kit.graphicsObjects?.grayscale ?? []).map(o => o.owner))].filter(id => selected.includes(id));
const lookOf = (selected, look = 'colorful') => designOwners(selected).length
  ? {graphics: Object.fromEntries(designOwners(selected).map(id => [id, look]))} : {};
for (const {name, selected, extensions, layout, settings: chosen = {}} of share(selections)) {
  const linked = linkKit(kit, selected, layout, extensions, chosen), target = resolve(directory, 'reference', name);
  const firmware = await hotRefused(name, () => patchFirmware(kit, linked, stock, {settings: chosen}));
  if (firmware === null) { assert.equal(chosen.hot_code, 1, 'Only hot_code at 1 refuses a linked selection'); continue; }
  const recovered = await recoverFirmware(kit, firmware, layout);
  // Capability settings an image holds come back with its selection.
  const settings = recoveredSettings(linked, firmware, chosen);
  assert.deepEqual(recovered, {stock, selected, extensions, memory: 'standard', ...settings, ...lookOf(selected)});
  assert.deepEqual(await patchFirmware(kit, linkKit(kit, recovered.selected, layout, recovered.extensions, recovered.settings),
    recovered.stock, {settings: recovered.settings}), firmware);
  const profilingOff = await patchFirmware(kit, linked, stock, {profiling: false, settings: chosen});
  assert.notDeepEqual(profilingOff, firmware);
  assert.deepEqual(await recoverFirmware(kit, profilingOff, layout), {stock, selected, extensions, memory: 'standard', ...settings, ...lookOf(selected)});
  assert.deepEqual(await patchFirmware(kit, linkKit(kit, selected, layout, extensions, chosen), stock, {profiling: false, settings: chosen}), profilingOff);
  writeFileSync(target + '.profiling-off.ldr', profilingOff);
  if (designOwners(selected).length) {
    const grey = graphicsKit(kit, {graphics: 'grayscale'});
    const greyFirmware = await hotRefused(name + '-grayscale', () => patchFirmware(grey, linkKit(grey, selected, layout, extensions, chosen), stock, {settings: chosen}));
    if (greyFirmware !== null) {
      assert.notDeepEqual(greyFirmware, firmware, 'A grayscale design\'s units changed no byte: ' + name);
      const again = await recoverFirmware(kit, greyFirmware, layout);
      assert.deepEqual(again, {stock, selected, extensions, memory: 'standard', ...recoveredSettings(linked, greyFirmware, chosen), ...lookOf(selected, 'grayscale')});
      writeFileSync(target + '-grayscale.ldr', greyFirmware);
    }
  }
  const timingHooks = kit.profile.patches.filter(edit => edit.profiling === false);
  assert.ok(timingHooks.length > 1);
  const mixed = profilingOff.slice(), firstHook = timingHooks[0];
  const offset = Number(firstHook.file_offset);
  mixed.set(firmware.subarray(offset, offset + firstHook.length), offset);
  // Not an exact build: stock is still recovered and verified, but no selection.
  const earlier = {stock, selected:null, earlier:true, memory: 'standard'};
  assert.deepEqual(await recoverFirmware(kit, mixed, layout), earlier);
  const damagedLabel = firmware.slice();
  damagedLabel[Number(kit.profile.patches.at(-1).file_offset)] ^= 1;
  assert.deepEqual(await recoverFirmware(kit, damagedLabel, layout), earlier);
  writeFileSync(target + '.ldr', firmware);
  const files = await buildAssets(kit, selected, catalog, linked.numbers, linked.extensions);
  for (const [path, bytes] of Object.entries(files)) {
    const name = resolve(target, path); mkdirSync(resolve(name, '..'), {recursive: true}); writeFileSync(name, bytes);
  }
  writeFileSync(target + '.zip', zipFiles({'os.ldr': firmware, ...files}));
  const changed = stock.slice(); changed[50] ^= 1;
  await assert.rejects(patchFirmware(kit, linked, changed, {settings: chosen}), /Only OP–XY OS 1.2.1 is supported/);
  await assert.rejects(patchFirmware(kit, linked, firmware, {settings: chosen}), /Only OP–XY OS 1.2.1 is supported/);
  // Corruption outside the reviewed edits is not OS 1.2.1. Inside a hook or the
  // module, reversing the edits still recovers verified stock, without a selection.
  const outside = firmware.slice(); outside[50] ^= 1;
  await assert.rejects(recoverFirmware(kit, outside, layout), /not made from OS 1.2.1/);
  // The module's record by its address (a hot_code step adds its own record after it).
  const moduleRecord = readLdr(firmware).find(b => !b.fill && b.target === kit.profile.module_base);
  for (const offset of [Number(kit.profile.patches[2].file_offset), moduleRecord.offset + 16]) {
    const damaged = firmware.slice(); damaged[offset] ^= 1;
    assert.deepEqual(await recoverFirmware(kit, damaged, layout), earlier);
  }
}
// Experimental larger memory: each GNU-checked selection patches the real stock OS,
// writes the smaller heap and is recovered exactly, with the option turned on.
assert.equal(existsSync(expandedFile), offersExpandedMemory(kit.profile));
if (offersExpandedMemory(kit.profile)) {
  const expanded = memoryKit(kit, true);
  for (const {name, selected, extensions, layout, module_sha256, settings: chosen = {}} of share(expandedSelections)) {
    const linked = linkKit(expanded, selected, layout, extensions, chosen);
    assert.equal(await sha256(linked.module), module_sha256);
    for (const profiling of [true, false]) {
      const firmware = await hotRefused(name, () => patchFirmware(expanded, linked, stock, {profiling, settings: chosen}));
      if (firmware === null) { assert.equal(chosen.hot_code, 1, 'Only hot_code at 1 refuses a linked selection'); break; }
      // The module's record, found by its address (a hot_code step adds its own record after it).
      assert.ok(readLdr(firmware).some(b => !b.fill && b.target === expanded.profile.module_base));
      for (const edit of expanded.profile.patches.filter(e => e.kind === 'heap'))
        assert.equal(Buffer.from(firmware.subarray(Number(edit.file_offset), Number(edit.file_offset) + edit.length)).toString('hex'), edit.after);
      // A collection too large to search exhaustively may recover only its stock OS;
      // its memory is always known. A small one is always recovered exactly.
      const recovered = await recoverFirmware(kit, firmware, layout);
      const settings = recoveredSettings(linked, firmware, chosen);
      assert.deepEqual(recovered, name === 'collection-expanded' && kit.machines.length > RECOVERABLE_MACHINES && recovered.earlier
        ? {stock, selected: null, earlier: true, memory: 'expanded'} : {stock, selected, extensions, memory: 'expanded', ...settings, ...lookOf(selected)});
      await assert.rejects(patchFirmware(kit, linked, stock, {profiling, settings: chosen}), /outside module|exceeds its profile/);
      writeFileSync(resolve(directory, 'reference', name) + (profiling ? '.ldr' : '.profiling-off.ldr'), firmware);
    }
  }
}
if (shard) parentPort.postMessage(hotRefusals);
else {
  // Once one fails the others are stopped, so every worker settles; the first failure is the one reported.
  const settled = await Promise.all(workers);
  if (settled.some(s => s.error)) throw await failed.catch(error => error);
  for (const {refusals} of settled) hotRefusals.push(...refusals);
  hotRefusals.sort((a, b) => a.name < b.name ? -1 : a.name > b.name ? 1 : 0);
  // Relinking does not depend on checkbox order or mutate the object capsules.
  const all = kit.linked ?? kit.machines.map(m => m.id);
  assert.deepEqual(linkKit(kit, all).module, linkKit(kit, [...all].reverse()).module);
  console.log('Browser container/assets checks: checked selections recovered in both profiling modes; altered builds recover only verified stock; foreign changes rejected.');
  writeFileSync(resolve(directory, 'reference/hot-code-refusals.json'), JSON.stringify(hotRefusals, null, 2));
}
