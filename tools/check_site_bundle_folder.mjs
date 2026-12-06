// Unlock a site bundle with generated content from a folder on disk, as the builder does (builder/site-bundle.mjs):
// find the listed unlock file in it, open the payload, read and check the files it names, run its generator, check
// and put back every part, splice it into the site kit and open the result as any kit.
//
//   node tools/check_site_bundle_folder.mjs <site kit.json> <bundle.json> <folder> [--out <spliced kit.json>]
//
// Prints what was made and exits 0, or the builder's refusal and exits 1. --out writes the spliced site kit (before
// openKit) for linking selections with it.
import {readFileSync, readdirSync, statSync, writeFileSync} from 'node:fs';
import {join} from 'node:path';
import * as Core from '../builder/core.mjs';
import * as Bundles from '../builder/site-bundle.mjs';

const args = process.argv.slice(2);
const out = args.includes('--out') ? args.splice(args.indexOf('--out'), 2)[1] : null;
const [kitPath, bundlePath, root] = args;
if (!root) { console.error('usage: check_site_bundle_folder.mjs <site kit.json> <bundle.json> <folder> [--out <kit.json>]'); process.exit(2); }

// A folder on disk with the browser folder's interface (find, then file), names matched without regard to case.
function diskFolder(top) {
  const child = (dir, name) => {
    const found = readdirSync(dir).filter(n => n.toLowerCase() === name.toLowerCase());
    if (found.length > 1) throw new Error(`${dir} holds ${name} twice, in names that differ only in case.`);
    return found.length ? join(dir, found[0]) : null;
  };
  const resolve = (dir, path) => {
    let at = dir;
    for (const part of path.split('/')) {
      if (!statSync(at).isDirectory()) return null;
      at = child(at, part);
      if (!at) return null;
    }
    return statSync(at).isFile() ? at : null;
  };
  let base = null;
  return {
    async find(key) {
      // The builder's rule: the folder itself or one at most two levels below holds the key, and only one does.
      let level = [top];
      const hits = [];
      for (let depth = 0; depth <= 2 && level.length; depth++) {
        hits.push(...level.filter(dir => resolve(dir, key)));
        if (depth < 2) level = level.flatMap(dir => readdirSync(dir).map(n => join(dir, n)).filter(p => statSync(p).isDirectory()));
      }
      if (hits.length > 1) throw new Error(`This folder holds ${key} more than once.`);
      if (!hits.length) throw new Error(`${key} is not in this folder.`);
      base = hits[0];
    },
    async file(path) {
      const at = resolve(base, path);
      if (!at) return null;
      const bytes = readFileSync(at);
      return {size: bytes.length, arrayBuffer: async () => bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.length)};
    },
  };
}

try {
  const site = JSON.parse(readFileSync(kitPath, 'utf8'));
  const bundle = await Bundles.readBundle(site, new Uint8Array(readFileSync(bundlePath)));
  const at = bundle.listing.unlock.folder;
  if (at === undefined) throw new Error('This bundle has no generated content: it unlocks with one file.');
  const folder = diskFolder(root);
  await folder.find(at);
  const key = await Bundles.bundleKey(bundle, (await Bundles.readFolder(folder, [at])).get(at));
  const payload = await Bundles.openBundle(bundle, key);
  const g = payload.generated;
  const started = Date.now();
  const content = await Bundles.makeGenerated(payload, await Bundles.readFolder(folder, Object.keys(g.files)));
  const filled = await Bundles.fillGenerated(payload, content);
  const spliced = Bundles.spliceBundle(site, filled);
  await Core.openKit(structuredClone(spliced));
  if (out) writeFileSync(out, JSON.stringify(spliced));
  const machines = new Set([...g.data, ...g.previews, ...g.fields].map(e => e.machine));
  console.log(`made ${g.data.length} data symbols, ${g.previews.length} preview places and ${g.fields.length} fields ` +
    `for ${machines.size} machines from ${Object.keys(g.files).length} files in ${Date.now() - started} ms: all match the sealed SHA-256`);
} catch (error) {
  console.log('REFUSED: ' + (error.message || String(error)));
  process.exitCode = 1;
}
