// GNU reference-link support for the private release checker.
import assert from 'node:assert/strict';
import {readFileSync, writeFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {execFileSync} from 'node:child_process';
import {linkKit, moduleBytes} from '../builder/core.mjs';

// The reviewed script's one .text line, which a placed link (hot_code at 1) extends with the audio code's
// sections first, as tooling/native.py placed_script writes it.
const PUBLIC_TEXT = '  .text : { *(.text .text.*) } > MODULE\n';

export function referenceLink(ld, script, prefix, linked, objectDir) {
  // A placed link names its sections by object path, as sdk.py build's does: GNU ld runs in the object
  // folder with relative object names.
  const placed = linked.codePlacement;
  if (placed) {
    const text = readFileSync(script, 'utf8');
    assert.equal(text.split(PUBLIC_TEXT).length, 2, 'Unreviewed linker sections');
    writeFileSync(prefix + '.ld', text.replace(PUBLIC_TEXT, '  .text : { ' +
      placed.order.map(([o, s]) => `${o}(${s}) `).join('') + '*(.text .text.*) } > MODULE\n'));
    script = prefix + '.ld';
  }
  const definitions = [...Object.entries(linked.definitions), ...linked.aliases.entries()]
    .map(([key, value]) => `--defsym=${key}=0x${value.toString(16)}`);
  const args = ['-T', script, '-e', 'extensions_synth_exit', '-Map=' + prefix + '.map', '-o', prefix + '.elf', ...definitions,
    // A unit capability's other value links its own objects (core.mjs linkKit), kept apart by path;
    // the selection's records object is the browser's own (core.mjs recordsObject), written beside.
    ...linked.objects.map(o => {
      if (!o.elf) return placed ? o.path ?? o.name : resolve(objectDir, o.path ?? o.name);
      writeFileSync(prefix + '.records.o', o.elf);
      return prefix + '.records.o';
    })];
  // The catalog can exceed Windows' command-line limit even with short output paths.
  const response = prefix + '.args';
  writeFileSync(response, args.map(arg => '"' + arg.replaceAll('\\', '\\\\').replaceAll('"', '\\"') + '"').join('\n'));
  execFileSync(ld, ['@' + response], {stdio:'pipe', windowsHide:true, ...(placed ? {cwd: objectDir} : {})});
}

export function capacityInputs(linked, expanded, standard) {
  assert.ok(linked.sizes.allocated > moduleBytes(standard), 'Expanded selection must exceed standard memory');
  // Only module-local fallback addresses move; stock addresses remain unchanged.
  const delta = standard.module_base - expanded.module_base;
  return {...linked, aliases:new Map([...linked.aliases].map(([name, value]) => [name,
    value >= expanded.module_base && value < expanded.module_base + linked.sizes.allocated ? value + delta : value]))};
}

export function requireCapacityRejection(error, excess) {
  assert.equal(error.status, 1, 'GNU must reject the oversized selection');
  assert.ok(!error.signal && !error.stdout?.length, 'Unexpected GNU termination or output');
  const lines = String(error.stderr ?? '').trim().split(/\r?\n/);
  const overflow = /: region [`']MODULE' overflowed by (\d+) bytes$/;
  const bounds = /: Module overlaps the relocated tables$/;
  const section = /: .* section [`'][^']+' will not fit in region [`']MODULE'$/;
  assert.ok(lines.length && lines.every(line => overflow.test(line) || bounds.test(line) || section.test(line)),
    'GNU failed for a reason other than module capacity: ' + lines.join('\n'));
  assert.ok(lines.some(line => bounds.test(line)), 'GNU must enforce the relocated-table boundary');
  const sizes = lines.map(line => line.match(overflow)).filter(Boolean);
  assert.equal(sizes.length, 1, 'Missing or ambiguous GNU overflow size');
  assert.equal(Number(sizes[0][1]), excess, 'Browser and GNU disagree on the overflow size');
}

// The allocated bytes of `ids` linked with `extensions`, or null when the builder refuses the
// selection by design: it does not fit (capacity), heap voices with experimental memory, or a
// Sample Studio extension without a sample engine or Drumline page 2. Any other error is a defect.
export function allocatedOrRefused(kit, ids, extensions) {
  try { return linkKit(kit, ids, null, extensions).sizes.allocated; }
  catch (error) { if (error.capacity === true || error.heapVoices === true || error.needsSamples === true) return null; throw error; }
}
