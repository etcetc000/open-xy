// Private release check: the checked selections link identically with GNU ld.
import {readFileSync, writeFileSync, mkdirSync} from 'node:fs';
import {resolve, dirname} from 'node:path';
import {execFileSync} from 'node:child_process';
import assert from 'node:assert/strict';
import {referenceLink, capacityInputs, requireCapacityRejection, allocatedOrRefused} from './browser_link_reference.mjs';
import {openKit, linkKit, readLayout, sha256, checkedSelections, extensionChoices, selectionBit, memoryKit, offersExpandedMemory, moduleBytes} from '../builder/core.mjs';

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
// A unit capability's other values (kit.unitSources: fast_helpers 1 where the extension's own is 0)
// link other objects in place of the native build's. Each is checked with its extension alone and
// with the largest extension choice that holds it, for every checked machine selection.
const unitChecks = [];
for (const e of kit.extensions ?? []) for (const c of Object.keys(kit.unitSources ?? {})) {
  if (!(e.capabilities ?? []).includes(c)) continue;
  const largest = extensionChoices(kit).filter(choice => choice.includes(e.id)).sort((a, b) => b.length - a.length)[0];
  for (const value of Object.keys(kit.unitSources[c]).map(Number)) if (value !== (e.settings?.[c]?.value ?? 0))
    for (const extensions of [[e.id], largest]) if (!unitChecks.some(u => u.extensions.join() === extensions.join() && u.settings[c] === value))
      unitChecks.push({extensions, settings: {[c]: value}});
}
// hot_code at 1 places the audio code first (core.mjs audioSections): checked the same way, against GNU ld
// with sdk.py build's placed script (browser_link_reference.mjs).
for (const e of kit.extensions ?? []) if ((e.capabilities ?? []).includes('hot_code') && (e.settings?.hot_code?.value ?? 0) !== 1) {
  const largest = extensionChoices(kit).filter(choice => choice.includes(e.id)).sort((a, b) => b.length - a.length)[0];
  for (const extensions of [[e.id], largest]) if (!unitChecks.some(u => u.extensions.join() === extensions.join() && u.settings.hot_code === 1))
    unitChecks.push({extensions, settings: {hot_code: 1}});
}
// Links one selection in the browser and with GNU ld and requires identical modules.
async function parity(memory, mask, selected, extensions, numbering, name, settings = {}) {
  const prefix = resolve(destination, name);
  let linked;
  try { linked = linkKit(memory.kit, selected, numbering, extensions, settings); }
  catch (error) {
    // Heap voices with experimental memory and no units built for it (kit.layoutObjects: kits exported
    // with heap synths carry them, but a collection with a synth from an earlier pack may not):
    // refused before any link, by design.
    if (error.heapVoices === true && memory.suffix) { console.log('Heap voices refused with experimental memory:', selected.join(' + ')); return; }
    // Sample Studio without a sample engine or Drumline page 2: refused before any link, by design.
    if (error.needsSamples === true) { console.log('Sample Studio refused without a sample engine:', selected.join(' + ')); return; }
    // Only a standard-memory overflow is an expected negative case. The same
    // selection must still link in the reviewed larger layout and match GNU there.
    if (error.capacity !== true || memory.suffix || layouts.length !== 2) throw error;
    // The standard objects, laid out in the larger region so that they link: the 4 MiB layout's
    // own units for a heap synth (memoryKit) keep its voices in module memory, which the standard
    // build keeps in the stock heap, so GNU must reject what the standard build links.
    const expanded = linkKit({...kit, profile: layouts[1].kit.profile}, selected, numbering, extensions, settings);
    const inputs = capacityInputs(expanded, layouts[1].kit.profile, kit.profile);
    const excess = expanded.sizes.allocated - moduleBytes(kit.profile);
    let rejection;
    try { referenceLink(ld, memory.script, prefix, inputs, objectDir); }
    catch (failure) { rejection = failure; }
    assert.ok(rejection, 'GNU accepted a selection the browser rejected');
    requireCapacityRejection(rejection, excess);
    rejections.push({name, selected, extensions, layout:numbering, excess, ...(Object.keys(settings).length ? {settings} : {})});
    console.log('GNU capacity rejection:', selected.join(' + '), 'extensions:', extensions.join(','), excess, 'bytes over');
    return;
  }
  referenceLink(ld, memory.script, prefix, linked, objectDir);
  execFileSync(objcopy, ['-O', 'binary', prefix + '.elf', prefix + '.bin'], {stdio: 'pipe', windowsHide: true});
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
  writeFileSync(prefix + '.json', JSON.stringify(result)); memory.results.push(result);
  console.log('GNU link parity' + (memory.suffix && ' (experimental memory)') + ':', selected.join(' + '),
    'extensions:', extensions.join(',') || 'none', ...(Object.keys(settings).length ? ['settings:', JSON.stringify(settings)] : []),
    linked.sizes.allocated, 'bytes');
}
for (const mask of checkedSelections(kit.machines, kit.linked)) {
  const selected = kit.machines.filter((_, i) => mask & selectionBit(i)).map(m => m.id);
  // A mask runs to 78 digits: a short digest names the selection stably and keeps paths short.
  const digest = (await sha256(new TextEncoder().encode(mask.toString()))).slice(0, 16);
  for (const [choice, extensions] of extensionChoices(kit).entries())
  for (const numbering of mask === linkedMask ? [null, native] : [null])
  for (const memory of layouts) await parity(memory, mask, selected, extensions, numbering,
    `${digest}-${choice}` + (numbering ? '-native' : '') + memory.suffix);
  for (const [i, {extensions, settings}] of unitChecks.entries())
  for (const memory of layouts) await parity(memory, mask, selected, extensions, null, `${digest}-unit${i}` + memory.suffix, settings);
}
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
    await parity(layouts[1], mask, all, beyond.c, null, 'collection-expanded');
  }
}
for (const memory of layouts) writeFileSync(resolve(destination, memory.file), JSON.stringify(memory.results, null, 2));
writeFileSync(resolve(destination, 'capacity-rejections.json'), JSON.stringify(rejections, null, 2));
