import {createHash} from 'node:crypto';
import {spawnSync} from 'node:child_process';
import {mkdirSync, mkdtempSync, rmSync, existsSync, readFileSync, readdirSync, realpathSync} from 'node:fs';
import {basename, dirname, posix, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import {gzipSync} from 'node:zlib';
import {defineConfig, loadEnv, normalizePath} from 'vite';
import {KIT_JSON_KEYS, openKit} from './builder/core.mjs';

const root = dirname(fileURLToPath(import.meta.url));
// A new public build for each release. Never package a previous or internal reference.
function emitReference(plugin) {
  const local = resolve(root, 'local');
  mkdirSync(local, {recursive:true});
  const out = mkdtempSync(resolve(local, 'api-'));
  try {
    const result = spawnSync(process.env.PYTHON || (process.platform === 'win32' ? 'python' : 'python3'),
      ['sdk.py', 'docs', '--strict', '--out', out],
      {cwd:root, stdio:'inherit', windowsHide:true, timeout:620000});
    if (result.error) throw result.error;
    if (result.status !== 0) throw new Error('Public C++ reference failed. Check DOXYGEN and documentation warnings.');
    const html = resolve(out, 'html');
    if (!existsSync(resolve(html, 'index.html'))) throw new Error('Missing reference index.');
    function emit(directory, prefix) {
      for (const entry of readdirSync(directory, {withFileTypes:true})) {
        const path = resolve(directory, entry.name);
        const fileName = prefix + '/' + entry.name;
        if (entry.isDirectory()) emit(path, fileName);
        else if (entry.isFile()) plugin.emitFile({type:'asset', fileName, source:readFileSync(path)});
        else throw new Error('Unexpected reference entry ' + entry.name);
      }
    }
    emit(html, 'docs/api');
  } finally {
    if (dirname(out) === local && basename(out).startsWith('api-')) rmSync(out, {recursive:true, force:true});
  }
}

const browserRoot = resolve(root, 'builder');
const renderers = ['controls.mjs', 'display.mjs', 'encoder_activity.mjs', 'engine.mjs', 'processor.mjs', 'graphics.mjs'].map(name => resolve(root, 'sdk/browser', name));
// Data core.mjs shares with the tooling: the init preset template (tooling.adapters.default_preset).
const sharedData = [resolve(root, 'tooling/default_preset.json')];
// Published unbundled at /sdk/<kit version>/ with the kit, so other sites can load the builder that matches it.
const kitModules = ['builder/core.mjs', 'builder/hot_code.mjs', 'sdk/browser/graphics.mjs', 'tooling/default_preset.json'];
const crossOrigin = '  Access-Control-Allow-Origin: https://xy-forever.trappar.com';
const browserFiles = ['index.html', 'entry.mjs', 'style.css', 'app.mjs', 'graphics-configuration.mjs', 'machine-snapshots.mjs', 'graphics-dialog.mjs', 'core.mjs', 'browser.mjs', 'wizard.mjs', 'ferret.mjs', 'mtp.mjs', 'visuals.mjs', 'audition.mjs', 'site-bundle.mjs', 'hot_code.mjs'];
// Vite's /@fs/ URLs: C:/x becomes /@fs/C:/x and /x becomes /@fs/x.
const fsUrl = path => posix.join('/@fs/', normalizePath(path));
const fsFile = url => { const path = url.slice(5); return /^[A-Za-z]:\//.test(path) ? path : '/' + path; };
// Every key the kit export writes (builder/core.mjs KIT_JSON_KEYS, checked against each export by the export tests).
const kitKeys = new Set(KIT_JSON_KEYS);

// Check both the supplied path and its physical destination, including a new
// directory below an existing symlink/junction. Worktrees have a .git file.
export function outsideCheckout(path, label) {
  const absolute = resolve(path);
  let existing = absolute;
  const suffix = [];
  while (!existsSync(existing)) {
    suffix.unshift(basename(existing));
    const parent = dirname(existing);
    if (parent === existing) throw new Error(`Cannot resolve ${label}: ${path}`);
    existing = parent;
  }
  const physical = resolve(realpathSync(existing), ...suffix);
  for (const candidate of [absolute, physical]) {
    for (let directory = candidate; ; directory = dirname(directory)) {
      if (existsSync(resolve(directory, '.git'))) {
        throw new Error(`${label} must be outside every Git checkout (including ignored directories): ${path}`);
      }
      if (dirname(directory) === directory) break;
    }
  }
  return physical;
}

export async function readCollection(path) {
  outsideCheckout(path, 'Machine collection');
  const text = readFileSync(path, 'utf8');
  const serialized = path.endsWith('.html')
    ? text.match(/<script id="kit-data" type="application\/json">([\s\S]*?)<\/script>/)?.[1] : text;
  if (!serialized) throw new Error('Choose a completed builder HTML or kit.json export.');
  const kit = JSON.parse(serialized);
  if (Object.keys(kit).some(key => !kitKeys.has(key))) throw new Error('Unexpected collection fields; refusing to serve unrelated data.');
  await openKit(kit);
  return JSON.stringify(kit);
}

// The encrypted site bundles a kit lists (kit.bundles, tooling/site_bundle.py release_bundles), read from
// OPEN_XY_BUNDLES and published beside the site at their url (bundles/<name>.json) exactly as listed. A kit that
// lists none needs no folder and publishes nothing more.
export function listedBundles(kit, folder) {
  const bundles = kit ? JSON.parse(kit).bundles ?? [] : [];
  if (!bundles.length) return [];
  if (!folder) throw new Error('This kit lists site bundles: set OPEN_XY_BUNDLES to the folder holding them.');
  return bundles.map(({url, sha256}) => {
    const source = readFileSync(resolve(folder, basename(url)));
    if (createHash('sha256').update(source).digest('hex') !== sha256) throw new Error(`${url} differs from the kit's listing.`);
    return {fileName:url, source};
  });
}

// Verified standalone loadable synth packages listed in kit.packages (tooling/browser_kit.py --packages),
// read from OPEN_XY_PACKAGES (or packages/ beside OPEN_XY_KIT) and published at packages/<file>.
export function listedPackages(kit, folder, kitPath = null) {
  const index = kit ? JSON.parse(kit).packages ?? null : null;
  if (!index?.packages?.length) return [];
  const sourceDir = folder ? resolve(root, folder) : kitPath ? resolve(dirname(kitPath), 'packages') : null;
  if (!sourceDir || !existsSync(sourceDir))
    throw new Error('This kit lists loadable packages: set OPEN_XY_PACKAGES to the folder holding them.');
  const files = [{fileName: 'packages/index.json', source: readFileSync(resolve(sourceDir, 'index.json'))}];
  for (const pkg of index.packages) {
    const source = readFileSync(resolve(sourceDir, basename(pkg.file)));
    if (source.length !== pkg.bytes || createHash('sha256').update(source).digest('hex') !== pkg.sha256)
      throw new Error(`packages/${pkg.file} differs from the kit's listing.`);
    files.push({fileName: `packages/${basename(pkg.file)}`, source});
  }
  return files;
}

export default defineConfig(async ({command, mode}) => {
  const env = loadEnv(mode, root, 'OPEN_XY_');
  const configured = process.env.OPEN_XY_KIT ?? env.OPEN_XY_KIT;
  const output = process.env.OPEN_XY_OUT_DIR ?? env.OPEN_XY_OUT_DIR;
  const bundleFolder = process.env.OPEN_XY_BUNDLES ?? env.OPEN_XY_BUNDLES;
  const packageFolder = process.env.OPEN_XY_PACKAGES ?? env.OPEN_XY_PACKAGES;
  const kitPath = configured ? resolve(root, configured) : null;
  if (mode === 'release' && !kitPath) throw new Error('OPEN_XY_KIT must identify a verified collection for a release build.');
  let kit = kitPath ? await readCollection(kitPath) : null;
  let releaseOutput;
  const clientDir = resolve(root, 'node_modules/vite/dist/client');
  const allowedFs = [...renderers, ...sharedData, resolve(clientDir, 'env.mjs')];
  const paths = new Set(['/', '/index.html', '/kit.json', '/@vite/client', '/@vite/env',
    ...browserFiles.map(name => '/' + name),
    ...allowedFs.map(fsUrl)]);
  return {
    root: browserRoot,
    publicDir: false,
    base: './',
    server: {
      host:'127.0.0.1', port:8918, strictPort:true,
      allowedHosts:['localhost'], cors:false,
      fs:{strict:true, allow:[browserRoot, ...renderers, ...sharedData, clientDir]},
    },
    preview: {host:'127.0.0.1', port:8919, strictPort:true},
    build: {outDir:resolve(root, output || 'dist/open-xy'), emptyOutDir:!kit, target:'es2022', sourcemap:false},
    plugins: [{
      name:'open-xy-browser-only',
      configResolved(config) {
        if (kit && config.command === 'build') {
          // Use the final merged configuration so --outDir and API overrides
          // cannot bypass the storage boundary.
          releaseOutput = resolve(config.root, config.build.outDir);
          outsideCheckout(releaseOutput, 'Collection-containing site output');
          if (config.build.emptyOutDir) throw new Error('Collection builds must not empty an existing output directory.');
        }
      },
      buildStart() {
        if (kit && command === 'build') {
          const directory = outsideCheckout(releaseOutput, 'Collection-containing site output');
          if (existsSync(directory) && readdirSync(directory).length) {
            throw new Error('Choose a fresh, empty output directory for a collection-containing site.');
          }
        }
      },
      transformIndexHtml: {
        order:'pre',
        handler(html) {
          const connect = command === 'serve' ? "'self' ws://127.0.0.1:8918 ws://localhost:8918" : "'self'";
          return html.replace(/<meta http-equiv="Content-Security-Policy"[^>]*>/,
            `<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'self' blob: 'wasm-unsafe-eval'; style-src 'self' 'unsafe-inline'; img-src data: blob:; connect-src ${connect}; base-uri 'none'; form-action 'none'">`)
            .replace('<!-- kit -->','<script id="kit-data" type="application/json"></script>')
            .replace('<!-- app -->','<script type="module" src="/entry.mjs"></script>');
        },
      },
      configureServer(server) {
        // Vite serves an exact browser-source allowlist, never the repository,
        // configured artifact, firmware inputs, .env files, or arbitrary @fs paths.
        server.middlewares.use((req,res,next) => {
          let path;
          try { path = decodeURIComponent(new URL(req.url, 'http://127.0.0.1').pathname); }
          catch { res.writeHead(400); res.end(); return; }
          if (!['GET','HEAD'].includes(req.method)) { res.writeHead(405); res.end(); return; }
          let bundle = null;
          // A listed site bundle, read from OPEN_XY_BUNDLES as a release build publishes it.
          if (path.startsWith('/bundles/') && kit) {
            try { bundle = listedBundles(kit, bundleFolder).find(b => '/' + b.fileName === path); }
            catch (error) { server.config.logger.error(error.message); }
          }
          if (bundle) {
            res.setHeader('Cache-Control','no-store'); res.setHeader('X-Content-Type-Options','nosniff');
            res.setHeader('Content-Type','application/json'); res.end(req.method === 'HEAD' ? undefined : bundle.source); return;
          }
          if (path.startsWith('/packages/') && kit) {
            let pkg = null;
            try { pkg = listedPackages(kit, packageFolder, kitPath).find(p => '/' + p.fileName === path); }
            catch (error) { server.config.logger.error(error.message); }
            if (pkg) {
              res.setHeader('Cache-Control','no-store'); res.setHeader('X-Content-Type-Options','nosniff');
              res.setHeader('Content-Type', path.endsWith('.json') ? 'application/json' : 'application/octet-stream');
              res.end(req.method === 'HEAD' ? undefined : pkg.source); return;
            }
          }
          if (!paths.has(path)) { res.writeHead(404); res.end(); return; }
          // Reject junctions/symlinks for authored files as well.
          const file = browserFiles.includes(path.slice(1)) ? resolve(browserRoot,path.slice(1))
            : path.startsWith('/@fs/') ? fsFile(path) : null;
          try {
            if (file && normalizePath(realpathSync(file)) !== normalizePath(file)) { res.writeHead(404); res.end(); return; }
          } catch { res.writeHead(404); res.end(); return; }
          res.setHeader('Cache-Control','no-store'); res.setHeader('X-Content-Type-Options','nosniff');
          if (path === '/kit.json') {
            if (!kit) { res.writeHead(404); res.end(); return; }
            res.setHeader('Content-Type','application/json'); res.end(req.method === 'HEAD' ? undefined : kit); return;
          }
          next();
        });
        if (kitPath) {
          server.watcher.add(kitPath);
          server.watcher.on('change', async path => {
            if (resolve(path) !== kitPath) return;
            try { kit = await readCollection(kitPath); }
            catch (error) { kit = null; server.config.logger.error(error.message); }
            server.ws.send({type:'full-reload'});
          });
        } else server.config.logger.info('UI-only mode: set OPEN_XY_KIT in .env.local to use a verified machine collection.');
      },
      generateBundle() {
        if (mode === 'release' || mode === 'reference') emitReference(this);
        this.emitFile({type:'asset', fileName:'_headers', source:[
          '/*',
          '  X-Content-Type-Options: nosniff',
          '  Referrer-Policy: no-referrer',
          '  X-Frame-Options: DENY',
          '  Permissions-Policy: midi=(self), usb=(self)',
          '/',
          '  Cache-Control: no-cache',
          '/kit.json.gz',
          '  Cache-Control: no-cache',
          crossOrigin,
          '/sdk/*',
          crossOrigin,
          '/assets/*',
          '  Cache-Control: public, max-age=31536000, immutable',
          '',
        ].join('\n')});
        // Compress the complete verified collection to stay within the host's per-asset limit.
        // entry.mjs decodes the gzip file explicitly; no Content-Encoding override is needed.
        if (!kit) return;
        this.emitFile({type:'asset',fileName:'kit.json.gz',source:gzipSync(kit)});
        for (const bundle of listedBundles(kit, bundleFolder)) this.emitFile({type:'asset', ...bundle});
        for (const pkg of listedPackages(kit, packageFolder, kitPath)) this.emitFile({type:'asset', ...pkg});
        const {version} = JSON.parse(kit);
        for (const file of kitModules) this.emitFile({type:'asset',fileName:`sdk/${version}/${file}`,source:readFileSync(resolve(root, file))});
      },
    }],
  };
});
