// Private release check: the checked selections link identically with GNU ld.
import {readFileSync, writeFileSync, mkdirSync} from 'node:fs';
import {resolve, dirname} from 'node:path';
import assert from 'node:assert/strict';
import {referenceLink, capacityInputs, requireCapacityRejection, allocatedOrRefused, settingChecks, checkedChoices, inPool, releaseJobs, run} from './browser_link_reference.mjs';
import {openKit, linkKit, readLayout, sha256, checkedSelections, extensionChoices, selectionBit, memoryKit, graphicsKit, offersExpandedMemory, moduleBytes} from '../builder/core.mjs';

const [kitFile, objectDir, ld, objcopy, packageLayout] = process.argv.slice(2);
const kit = await openKit(JSON.parse(readFileSync(kitFile, 'utf8')));
// Every selection is numbered as a new build is, without a layout. The selection of the
// machines the native package links is also numbered with the package's layout, as loading
// that layout.json in the builder would, so it reproduces the package exactly.
const native = readLayout(kit, JSON.parse(readFileSync(packageLayout, 'utf8'))).machines;
const linkedMask = kit.machines.reduce((mask, m, i) => kit.linked.includes(m.id) ? mask | selectionBit(i) : mask, 0n);
const destination = resolve(dirname(kitFile), 'reference'); mkdirSync(destination);
const layout = resolve('linker/opxy-1.2.1.ld');
// The experimental larger memory links the same objects at its lower base: its
// script is the reviewed one with only the module region moved and grown.
const memoryLine = p => `MEMORY { MODULE (rwx) : ORIGIN = 0x${p.module_base.toString(16)}, LENGTH = 0x${(p.reserved_bytes - p.table_bytes).toString(16)} }`;
const layouts = [{suffix: '', kit, script: layout, results: [], file: 'selections.json'}];
const rejections = [];
if (offersExpandedMemory(kit.profile)) {
  const reviewed = readFileSync(layout, 'utf8'), expanded = memoryKit(kit, true);
  assert.equal(reviewed.split(memoryLine(kit.profile)).length, 2, 'Linker module region differs from the profile');
  const script = resolve(destination, 'opxy-1.2.1-experimental-memory.ld');
  writeFileSync(script, reviewed.replace(memoryLine(kit.profile), memoryLine(expanded.profile)));
  layouts.push({suffix: '-expanded', kit: expanded, script, results: [], file: 'selections-expanded.json'});
}
// The capability settings checked beyond each extension choice's own (browser_link_reference.mjs settingChecks).
const unitChecks = settingChecks(kit);
// Links one selection in the browser and with GNU ld and requires identical modules. Resolves with what to record:
// {memory, result} for a module GNU reproduced, {rejection} for a capacity rejection both agree on, or null for a
// selection the builder refuses by design.
async function parity(memory, mask, selected, extensions, numbering, name, settings = {}) {
  const prefix = resolve(destination, name);
  let linked;
  try { linked = linkKit(memory.kit, selected, numbering, extensions, settings); }
  catch (error) {
    // Heap voices with experimental memory and no units built for it (kit.layoutObjects, which kits
    // exported with heap synths carry): refused before any link, by design.
    if (error.heapVoices === true && memory.suffix) { console.log('Heap voices refused with experimental memory:', selected.join(' + ')); return null; }
    // Sample Studio without a sample engine or Drumline page 2: refused before any link, by design.
    if (error.needsSamples === true) { console.log('Sample Studio refused without a sample engine:', selected.join(' + ')); return null; }
    // Only a standard-memory overflow is an expected negative case. The same
    // selection must still link in the reviewed larger layout and match GNU there.
    if (error.capacity !== true || memory.suffix || layouts.length !== 2) throw error;
    // The standard objects, laid out in the larger region so that they link: the larger layout's
    // own units for a heap synth (memoryKit) keep its voices in module memory, which the standard
    // build keeps in the stock heap, so GNU must reject what the standard build links.
    const expanded = linkKit({...kit, profile: layouts[1].kit.profile}, selected, numbering, extensions, settings);
    const inputs = capacityInputs(expanded, layouts[1].kit.profile, kit.profile);
    const excess = expanded.sizes.allocated - moduleBytes(kit.profile);
    let rejection;
    try { await referenceLink(ld, memory.script, prefix, inputs, objectDir); }
    catch (failure) { if (!('status' in failure)) throw failure; rejection = failure; }  // ld could not run
    assert.ok(rejection, 'GNU accepted a selection the browser rejected');
    requireCapacityRejection(rejection, excess);
    console.log('GNU capacity rejection:', selected.join(' + '), 'extensions:', extensions.join(','), excess, 'bytes over');
    return {rejection: {name, selected, extensions, layout:numbering, excess, ...(Object.keys(settings).length ? {settings} : {})}};
  }
  await referenceLink(ld, memory.script, prefix, linked, objectDir);
  await run(objcopy, ['-O', 'binary', prefix + '.elf', prefix + '.bin']);
  const actual = readFileSync(prefix + '.bin');
  // Compared as bytes: assert.deepEqual's diff of two differing modules (hundreds of KiB of elements) runs for
  // minutes and exhausts memory instead of failing. The first differing offset says where to look.
  const browser = Buffer.from(linked.module);
  if (!browser.equals(actual)) {
    let at = 0;
    while (at < Math.min(browser.length, actual.length) && browser[at] === actual[at]) at++;
    assert.fail('GNU linker mismatch: ' + selected.join(', ') +
      (Object.keys(settings).length ? ' settings ' + JSON.stringify(settings) : '') +
      `: ${browser.length} bytes in the browser, ${actual.length} from GNU, first difference at module offset 0x${at.toString(16)}`);
  }
  // Export exact symbol addresses for independent Python LDR assembly too.
  const result = {name, mask: mask.toString(), selected, extensions, layout: numbering, sizes: linked.sizes, globals: Object.fromEntries(linked.globals),
    module_sha256: await sha256(linked.module), ...(Object.keys(settings).length ? {settings} : {})};
  writeFileSync(prefix + '.json', JSON.stringify(result));
  console.log('GNU link parity' + (memory.suffix && ' (experimental memory)') + ':', selected.join(' + '),
    'extensions:', extensions.join(',') || 'none', ...(Object.keys(settings).length ? ['settings:', JSON.stringify(settings)] : []),
    linked.sizes.allocated, 'bytes');
  return {memory, result};
}
// Records what a check resolved with, in the order the checks were listed.
const record = done => {
  if (done?.result) done.memory.results.push(done.result);
  if (done?.rejection) rejections.push(done.rejection);
};
// Each check links in the browser and runs GNU ld, objcopy and the comparison; GNU's links run side by side
// (OPXY_RELEASE_JOBS, by default one per CPU up to 16). The extension choices each selection is linked with: checkedChoices.
const checks = [];
for (const mask of checkedSelections(kit.machines, kit.linked, process.env.OPXY_ALL_SELECTIONS === '1')) {
  const selected = kit.machines.filter((_, i) => mask & selectionBit(i)).map(m => m.id);
  // A mask runs to 78 digits: a short digest names the selection stably and keeps paths short.
  const digest = (await sha256(new TextEncoder().encode(mask.toString()))).slice(0, 16);
  // Each check is named by its choice's index in extensionChoices(kit).
  const {all, checked} = checkedChoices(kit, mask === linkedMask);
  for (const choice of checked)
  for (const numbering of mask === linkedMask ? [null, native] : [null])
    checks.push(async () => {
      const done = [];
      for (const memory of layouts)
        done.push(await parity(memory, mask, selected, all[choice], numbering, `${digest}-${choice}` + (numbering ? '-native' : '') + memory.suffix));
      return done;
    });
  for (const [i, {extensions, settings}] of unitChecks.entries())
    checks.push(async () => {
      const done = [];
      for (const memory of layouts) done.push(await parity(memory, mask, selected, extensions, null, `${digest}-unit${i}` + memory.suffix, settings));
      return done;
    });
}
// Each running check holds its linked module and an ld process, so the default stops at 16.
const jobs = releaseJobs(process.env, 16);
console.log(`GNU link parity: ${checks.length} checks, ${jobs} at once`);
for (const done of await inPool(checks, jobs)) done.forEach(record);
// Also check the whole collection, with the largest valid
// extension choice, is checked at it whenever it needs more than standard memory
// and fits the larger.
if (layouts.length > 1) {
  const all = kit.machines.map(m => m.id);
  // The whole collection's allocated bytes with an extension choice, or null when the builder
  // refuses it by design; any other link error is a real defect and fails the check.
  const link = (k, extensions) => allocatedOrRefused(k, all, extensions);
  // One link per choice, at the larger memory: it needs more than standard memory when
  // its allocation exceeds the standard module region.
  const tried = extensionChoices(kit).map(c => ({c, larger: link(layouts[1].kit, c)}));
  // The choice with the most code that needs more than standard memory and fits the larger.
  const beyond = tried.filter(t => typeof t.larger === 'number' && t.larger > moduleBytes(kit.profile))
    .sort((x, y) => y.larger - x.larger)[0];
  if (!beyond) console.log('Experimental memory: no extension choice with the whole collection needs more than standard memory',
    'and fits the larger - no module beyond standard memory is checked.');
  else {
    const mask = kit.machines.reduce((m, _, i) => m | selectionBit(i), 0n);
    record(await parity(layouts[1], mask, all, beyond.c, null, 'collection-expanded'));
  }
}
// Grayscale designs with their own display units (graphicsKit): the package's selection with every machine set to
// grayscale, and each such machine alone, link as GNU ld links the same objects.
if (kit.graphicsObjects) {
  const grey = {suffix: '-grayscale', kit: graphicsKit(kit, {graphics: 'grayscale'}), script: layout, results: [],
    file: 'selections-grayscale.json'};
  const owners = [...new Set(kit.graphicsObjects.grayscale.map(o => o.owner))];
  for (const selected of [kit.linked, ...owners.map(id => [id])]) {
    const mask = kit.machines.reduce((m, x, i) => selected.includes(x.id) ? m | selectionBit(i) : m, 0n);
    const digest = (await sha256(new TextEncoder().encode(mask.toString()))).slice(0, 16);
    record(await parity(grey, mask, selected, [], null, `${digest}-grayscale`));
  }
  layouts.push(grey);
}
for (const memory of layouts) writeFileSync(resolve(destination, memory.file), JSON.stringify(memory.results, null, 2));
writeFileSync(resolve(destination, 'capacity-rejections.json'), JSON.stringify(rejections, null, 2));
