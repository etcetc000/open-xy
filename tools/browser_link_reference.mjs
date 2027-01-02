// GNU reference-link support for the private release checker.
import assert from 'node:assert/strict';
import {readFileSync, writeFileSync, mkdirSync, existsSync, readdirSync, statSync, rmSync, utimesSync} from 'node:fs';
import {resolve, join} from 'node:path';
import {createHash} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import {execFile} from 'node:child_process';
import {availableParallelism} from 'node:os';
import {extensionChoices, linkKit, moduleBytes} from '../builder/core.mjs';

// The reviewed script's one .text line, which a placed link (hot_code at 1) extends with the audio code's
// sections first, as tooling/native.py placed_script writes it.
const PUBLIC_TEXT = '  .text : { *(.text .text.*) } > MODULE\n';

export async function referenceLink(ld, script, prefix, linked, objectDir) {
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
    // the selection's records object and the on-chip loader's are the browser's own (core.mjs recordsObject,
    // l2RecordsObject), written beside.
    ...linked.objects.map(o => {
      if (!o.elf) return placed ? o.path ?? o.name : resolve(objectDir, o.path ?? o.name);
      const file = prefix + (o.name === 'sdk/l2_loader_records.o' ? '.l2-records.o'
        : o.name === 'sdk/loadable_records.o' ? '.loadable-records.o' : '.records.o');
      writeFileSync(file, o.elf);
      return file;
    })];
  // The catalog can exceed Windows' command-line limit even with short output paths.
  const response = prefix + '.args';
  writeFileSync(response, args.map(arg => '"' + arg.replaceAll('\\', '\\\\').replaceAll('"', '\\"') + '"').join('\n'));
  await run(ld, ['@' + response], placed ? {cwd: objectDir} : {});
}

// Runs a tool and resolves when it succeeds. A tool that ran and failed carries status (its exit code or null),
// signal, stdout and stderr as Buffers, as execFileSync's would, for requireCapacityRejection; one that could not
// run, or whose output overflowed, fails with execFile's own error and no status.
export function run(file, args, options = {}) {
  return new Promise((resolve, reject) => execFile(file, args, {encoding: 'buffer', windowsHide: true, maxBuffer: 64 * 1024 ** 2, ...options},
    (error, stdout, stderr) => {
      if (!error) return resolve();
      if (typeof error.code !== 'number' && !error.signal) return reject(error);
      reject(Object.assign(error, {status: typeof error.code === 'number' ? error.code : null, signal: error.signal ?? null, stdout, stderr}));
    }));
}

// How many checks the release check runs at once: OPXY_RELEASE_JOBS as given, or one per CPU the process may use, at
// most `most`. A check whose workers each hold the whole kit caps the result itself (check_browser_firmware.mjs).
export function releaseJobs(env = process.env, most = Infinity) {
  const jobs = env.OPXY_RELEASE_JOBS;
  assert.ok(jobs === undefined || /^[1-9][0-9]*$/.test(jobs), 'OPXY_RELEASE_JOBS is a whole number, at least 1');
  return jobs ? Number(jobs) : Math.min(availableParallelism(), most);
}

// Runs each task (an async function) with at most `limit` running at once, and resolves with their results in
// task order. The first failure rejects once the running tasks settle, and starts no further task.
export async function inPool(tasks, limit) {
  const results = new Array(tasks.length);
  let next = 0, failure = null;
  const worker = async () => {
    while (!failure && next < tasks.length) {
      const i = next++;
      try { results[i] = await tasks[i](); }
      catch (error) { failure ??= {error}; }
    }
  };
  await Promise.all(Array.from({length: Math.max(1, Math.min(limit, tasks.length))}, worker));
  if (failure) throw failure.error;
  return results;
}

// Plan the expensive GNU and firmware checks once for each kit. Keep the original choice indexes
// in the file names so a case has the same name in both runs.
export function extensionChecks(kit, extended = false) {
  const all = extensionChoices(kit);
  const linked = [], individual = [], samples = [];
  for (const [i, extensions] of all.entries()) {
    const maximal = !all.some(other => other.length > extensions.length && extensions.every(id => other.includes(id)));
    const check = {name: String(i), extensions};
    if (extended || extensions.length <= 1 || maximal) linked.push(check, {...check, native: true});
    if (!extensions.length || maximal || (extended && extensions.length === 1)) individual.push(check);
    // Sample Studio alone needs a sample engine. The native set can supply samples through
    // Drumline instead, so keep the standalone check with each sample engine too.
    else if (extensions.length === 1 && kit.extensions.some(e => e.id === extensions[0] && e.sample_studio))
      samples.push(check);
  }
  for (const [i, variant] of settingChecks(kit).entries()) {
    const check = {name: 'unit' + i, ...variant};
    linked.push(check);
    if (extended) individual.push(check);
  }
  return {linked, individual, sample: [...individual, ...samples]};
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

// The capability values the release check links beyond each extension choice's own, as {extensions, settings}.
// A selected extension turns on every build capability it declares (core.mjs chosenSettings): a unit capability
// (kit.unitSources: fast_helpers) links its value-1 objects, and hot_code, with the kit's plan, places the audio
// code first (core.mjs audioSections) and runs the step. Only recovery links them off beside the extension, to
// rebuild an OS made when they had settings (fast_helpers 0, hot_code 0): those links are checked too, each with
// its extension alone and with the largest extension choice that holds it. A kit without a plan builds without
// the step in every choice, so it has no hot_code check.
export function settingChecks(kit) {
  const checks = [];
  const largest = id => extensionChoices(kit).filter(choice => choice.includes(id)).sort((a, b) => b.length - a.length)[0];
  const add = (extensions, capability, value) => {
    if (!checks.some(u => u.extensions.join() === extensions.join() && u.settings[capability] === value))
      checks.push({extensions, settings: {[capability]: value}});
  };
  for (const e of kit.extensions ?? []) for (const c of Object.keys(kit.unitSources ?? {})) {
    if (!(e.capabilities ?? []).includes(c)) continue;
    for (const value of Object.keys(kit.unitSources[c]).map(Number)) if (value !== 1)
      for (const extensions of [[e.id], largest(e.id)]) add(extensions, c, value);
  }
  if (kit.hotCode) for (const e of kit.extensions ?? [])
    if ((e.capabilities ?? []).includes('hot_code'))
      for (const extensions of [[e.id], largest(e.id)]) add(extensions, 'hot_code', 0);
  return checks;
}

// Kept GNU link proofs (OPXY_LINK_CHECK_CACHE, a folder): a selection whose browser module and every input GNU ld
// would read (ld and objcopy by contents, the script, each object by contents, the definitions and aliases, a placed
// link's order) were proven identical before is not linked with GNU again; the browser still links it. Null without
// the variable. Proofs unused for MAX_AGE go, then the oldest past MAX_PROOFS, when the folder is opened.
const PROOF_FORMAT = 1, MAX_AGE = 30 * 24 * 3600 * 1000, MAX_PROOFS = 200000;
export function linkProofs(env = process.env) {
  const folder = env.OPXY_LINK_CHECK_CACHE;
  if (!folder) return null;
  mkdirSync(folder, {recursive: true});
  const now = Date.now(), all = [];
  // Another check may trim at once: a file gone between listing and reading it is passed over.
  for (const shard of readdirSync(folder)) {
    const dir = join(folder, shard);
    try {
      if (!statSync(dir).isDirectory()) continue;
      for (const name of readdirSync(dir)) {
        const file = join(dir, name);
        try {
          const used = statSync(file).mtimeMs;
          if (now - used > MAX_AGE) rmSync(file, {force: true}); else all.push([used, file]);
        } catch { /* removed meanwhile */ }
      }
    } catch { /* removed meanwhile */ }
  }
  all.sort((a, b) => b[0] - a[0]).slice(MAX_PROOFS).forEach(([, file]) => rmSync(file, {force: true}));
  const digests = new Map();
  const fileDigest = path => {
    if (!digests.has(path)) digests.set(path, createHash('sha256').update(readFileSync(path)).digest('hex'));
    return digests.get(path);
  };
  const place = key => join(folder, key.slice(0, 2), key);
  return {
    // The proof's name for one selection's link (as referenceLink would run it) and the browser's module.
    key(ld, objcopy, script, linked, objectDir) {
      // The code that runs GNU ld and objcopy and compares (this module and the check) by contents too.
      const facts = {format: PROOF_FORMAT, checker: [fileURLToPath(import.meta.url), process.argv[1]].map(fileDigest),
        ld: fileDigest(ld), objcopy: fileDigest(objcopy), script: fileDigest(script),
        placed: linked.codePlacement ? linked.codePlacement.order : null,
        definitions: Object.entries(linked.definitions).map(([k, v]) => [k, v.toString(16)]),
        aliases: [...linked.aliases.entries()].map(([k, v]) => [k, v.toString(16)]),
        objects: linked.objects.map(o => [o.path ?? o.name, o.elf ? createHash('sha256').update(o.elf).digest('hex')
          : fileDigest(resolve(objectDir, o.path ?? o.name))]),
        module: createHash('sha256').update(linked.module).digest('hex')};
      return createHash('sha256').update(JSON.stringify(facts)).digest('hex');
    },
    has(key) {
      if (!existsSync(place(key))) return false;
      try { utimesSync(place(key), new Date(), new Date()); } catch { /* removed meanwhile: still proven */ }
      return true;
    },
    keep(key) { mkdirSync(join(folder, key.slice(0, 2)), {recursive: true}); writeFileSync(place(key), ''); },
  };
}
