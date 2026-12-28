// The site's machine files, read and checked for the site build and its dev server (vite.config.mjs). Kept apart from
// the Vite configuration so it runs, and is tested, without Vite. Never served to browsers.
import {createHash} from 'node:crypto';
import {existsSync, readFileSync} from 'node:fs';
import {basename, dirname, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');

// Verified standalone loadable synth packages listed in kit.packages (tooling/browser_kit.py --packages),
// read from OPEN_XY_PACKAGES (or packages/ beside OPEN_XY_KIT) and published at packages/<file>, each with the
// preview file its row lists (tooling/package_preview.py). A preview file missing or unlike its listing is left out,
// with a warning: the builder shows that machine's icon.
export function listedPackages(kit, folder, kitPath = null, warn = message => console.warn(message)) {
  const index = kit ? JSON.parse(kit).packages ?? null : null;
  if (!index?.packages?.length) return [];
  const sourceDir = folder ? resolve(root, folder) : kitPath ? resolve(dirname(kitPath), 'packages') : null;
  if (!sourceDir || !existsSync(sourceDir))
    throw new Error('This kit lists loadable packages: set OPEN_XY_PACKAGES to the folder holding them.');
  const files = [{fileName: 'packages/index.json', source: readFileSync(resolve(sourceDir, 'index.json'))}];
  // Each machine's own file, then its grayscale design's own (tooling/native/loaded.py grayscale_record), where listed.
  for (const pkg of index.packages.flatMap(row => [row, ...(row.grayscale ? [{id: row.id, ...row.grayscale}] : [])])) {
    const source = readFileSync(resolve(sourceDir, basename(pkg.file)));
    if (source.length !== pkg.bytes || createHash('sha256').update(source).digest('hex') !== pkg.sha256)
      throw new Error(`packages/${pkg.file} differs from the kit's listing.`);
    files.push({fileName: `packages/${basename(pkg.file)}`, source});
    const preview = pkg.preview?.file;
    if (typeof preview !== 'string') continue;
    const path = resolve(sourceDir, basename(preview));
    const data = existsSync(path) ? readFileSync(path) : null;
    if (data && data.length === pkg.preview.bytes && createHash('sha256').update(data).digest('hex') === pkg.preview.sha256)
      files.push({fileName: `packages/${basename(preview)}`, source: data});
    else warn(`packages/${preview} is ${data ? "unlike the kit's listing" : 'missing'}; ${pkg.id} shows no preview.`);
  }
  return files;
}
