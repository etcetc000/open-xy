// A bundle of machine files (opxy-site-bundle/4) on the real builder page: unlocked by its file, its machines are the
// site's own packages, built into the ZIP and sent over USB with their bytes from the bundle, never fetched; Forget
// unlock takes them away again. Sealed here with WebCrypto as tooling/site_bundle.py seals it
// (tests/test_site_bundle_packages.py opens Python's seals in the builder).
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Core from '../builder/core.mjs';
import * as Bundles from '../builder/site-bundle.mjs';
import {Device} from '../builder/mtp.mjs';
import {createBuilder} from '../builder/app.mjs';
import * as Visuals from '../builder/visuals.mjs';
import {fakeDevice} from './fixtures/mtp.mjs';
import {makeXymod} from './fixtures/xymod.mjs';

const utf8 = new TextEncoder();
const b64 = bytes => Buffer.from(bytes).toString('base64');
const FILE = utf8.encode('the file that unlocks it');
const indexOf = (bytes, part) => Buffer.from(bytes).indexOf(Buffer.from(part));
const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');

// The bundle: its listing (what the site kit must offer: a loader of interface 1.0 taking its files) and its payload,
// each package's index entry without what its file gives once whole (content list, CRC-32), and its bytes. With
// `generated`, the first file's `table` (bytes the generator makes from content/table.bin) is left out as
// tooling.site_bundle.leave_out_packages leaves a data symbol out: zeros, with the CRC-32s over it.
const GENERATOR = `export default async ({files, wanted}) => ({fields: {}, data: Object.fromEntries(wanted.data.map(
  ({machine, symbol}) => [machine, {[symbol]: files.get('content/table.bin')}]))});`;
// With `previews` (ID -> preview file bytes), each such machine's preview file rides along (format 5); with `listed`,
// its entry lists one the bundle does not hold (format 4), as an index with previews sealed without them would.
async function seal(packages, {generated = null, previews = {}, listed = {}} = {}) {
  const salt = new Uint8Array(32).fill(7), contentKey = new Uint8Array(32).fill(5), iv = new Uint8Array(12).fill(11);
  const fileKey = await crypto.subtle.importKey('raw', await Bundles.bundleKey({salt}, FILE), 'AES-GCM', false, ['encrypt']);
  const wrap = b64(new Uint8Array([...iv, ...new Uint8Array(await crypto.subtle.encrypt({name: 'AES-GCM', iv}, fileKey, contentKey))]));
  const listingOf = async (id, bytes) => ({file: id + '.preview.json', bytes: bytes.length, sha256: await Core.sha256(bytes)});
  const entries = await Promise.all(packages.map(async ({pkg}) => {
    const entry = Object.fromEntries(Object.entries(pkg).filter(([k]) => !['content', 'crc32'].includes(k)));
    const file = previews[pkg.id] ?? listed[pkg.id];
    return file ? {...entry, preview: await listingOf(pkg.id, file)} : entry;
  }));
  const format = Object.keys(previews).length ? Bundles.PREVIEWS_FORMAT : Bundles.PACKAGES_FORMAT;
  const listing = {format, title: 'Files', cipher: 'AES-256-GCM',
    requires: {device: 'op-xy', format: 4, ids: entries.map(e => e.id).sort(), interface: '1.0', needs: ['memory.voices'], reserved: {}},
    machines: entries.map(e => ({id: e.id, name: e.name, kind: e.kind, description: e.description})),
    unlock: {kind: 'file-sha256', label: 'your file', salt: b64(salt), wraps: [wrap], ...(generated ? {folder: 'upgrade/key.bin'} : {})}};
  const files = packages.map(({bytes}) => bytes.slice());
  const payload = {packages: files.map((bytes, i) => ({entry: entries[i], bytes: b64(bytes),
    ...(previews[entries[i].id] ? {preview: b64(previews[entries[i].id])} : {})}))};
  if (generated) {
    const bytes = files[0], view = new DataView(bytes.buffer), at = indexOf(bytes, generated), places = [];
    places.push({machine: entries[0].id, offset: at, size: generated.length, symbol: 'table'});
    for (let k = 0; k < view.getUint16(16, true); k++) {
      const row = 32 + 16 * k, start = view.getUint32(row + 4, true);
      if (String.fromCharCode(...bytes.subarray(row, row + 4)) !== 'SUMS') continue;
      for (let i = 0; i < view.getUint32(start, true); i++) {
        const tag = String.fromCharCode(...bytes.subarray(start + 4 + 8 * i, start + 8 + 8 * i));
        const [, from, size] = [...Array(view.getUint16(16, true)).keys()].map(j => [String.fromCharCode(...bytes.subarray(32 + 16 * j, 36 + 16 * j)),
          view.getUint32(36 + 16 * j, true), view.getUint32(40 + 16 * j, true)]).find(([t]) => t === tag);
        if (from <= at && at < from + size) places.push({machine: entries[0].id, offset: start + 8 + 8 * i, size: 4, checksum: tag});
      }
    }
    places.push({machine: entries[0].id, offset: 12, size: 4, checksum: 'file'});
    for (const e of places) bytes.fill(0, e.offset, e.offset + e.size);
    payload.packages[0].bytes = b64(bytes);
    payload.generated = {generator: GENERATOR, files: {'content/table.bin': await Core.sha256(generated)},
      places: places.sort((a, b) => a.offset - b.offset)};
  }
  const key = await crypto.subtle.importKey('raw', contentKey, 'AES-GCM', false, ['encrypt']);
  const sealed = new Uint8Array(await crypto.subtle.encrypt({name: 'AES-GCM', iv: new Uint8Array(12).fill(3),
    additionalData: utf8.encode(Bundles.canonicalJson(listing))}, key, utf8.encode(JSON.stringify(payload))));
  return utf8.encode(JSON.stringify({...listing, iv: b64(new Uint8Array(12).fill(3)), payload: b64(sealed)}));
}

class Element {
  hidden = false; disabled = false; textContent = ''; dataset = {}; children = []; value = ''; checked = false; open = false;
  style = {setProperty() {}};
  classes = new Set();
  classList = {add: n => this.classes.add(n), remove: n => this.classes.delete(n),
    toggle: (n, on = !this.classes.has(n)) => on ? this.classes.add(n) : this.classes.delete(n), contains: n => this.classes.has(n)};
  setAttribute(k, v) { this[k] = v; }
  removeAttribute(k) { delete this[k]; }
  append(...c) { this.children.push(...c); }
  replaceChildren(...c) { this.children = c; }
  addEventListener() {}
  showModal() {} close() {} focus() {} click() {}
  get isConnected() { return true; }
  get parentElement() { return new Element(); }
  cloneNode() { return new Element(); }
  querySelector() { return new Element(); }
  querySelectorAll() { return []; }
  closest() { return new Element(); }
  reportValidity() { return true; }
}

async function page(t, {storage = new Map(), siteFiles, bundle, store = null}) {
  const elements = new Map([...html.matchAll(/\bid="([^"]+)"[^>]*>/g)].map(([, id]) => [id, new Element()]));
  elements.set('kit-data', new Element());
  const $ = id => { assert.ok(elements.has(id), id); return elements.get(id); };
  const steps = [1, 2, 3, 4].map(s => Object.assign(new Element(), {dataset: {step: String(s)}}));
  const pages = [1, 2, 3, 4, 5].map(p => Object.assign(new Element(), {dataset: {page: String(p)}}));
  const stockCatalog = utf8.encode('{"engine_types":[{"type":"prism"}],"fx_types":[{"type":"delay"}],"seq_types":[{"type":"arpeggio"}]}');
  const genericSvg = '<svg xmlns="http://www.w3.org/2000/svg"><text id="xymod_name">-</text></svg>\n';
  const kit = {
    format: 'opxy-browser-kit/1', version: '0.0.9',
    profile: {id: 'opxy-1.2.1', reserved_bytes: 16384, table_bytes: 0, stock_bytes: 16, stock_sha256: '0'.repeat(64),
      stock_catalog_sha256: await Core.sha256(stockCatalog), stock_catalog_inserts: {engine_types: 33, fx_types: 63, seq_types: 97},
      stock_content: {display: ['mixer.svg'], presets: ['prism']}, services: {loadable: ['loadable']},
      identities: {engines: 128, effects: [25], pages: 128, page_none: 81, engine_none: 33, stock_engines: [], players: [8]}},
    fixed: {}, notices: 'Test', stockCatalog: btoa(new TextDecoder().decode(stockCatalog)), screenTemplate: '<svg></svg>',
    machines: [], objects: [], extensions: [], bundles: [{url: 'bundles/files.json', sha256: await Core.sha256(bundle)}],
    loader: {interface: '1.0', abi: [1, 0], format: 4, device: 'op-xy', os: '1.2.1', slots: 144, rowBytes: 172, companionBytes: 16,
      asset: 'xymod.svg', genericPage: genericSvg, genericPageSha256: await Core.sha256(utf8.encode(genericSvg)),
      capabilities: ['memory.voices'], exports: []},
    packages: {schema: 'open-xy.catalog-packages', schema_version: 1, device: 'op-xy', format: 4, interface: '1.0',
      imports: {'open-xy': '1.0'}, packages: Object.values(siteFiles).map(f => f.pkg)},
  };
  $('kit-data').textContent = JSON.stringify(kit);
  const fetched = [], opened = [], previewed = [];
  const globals = {
    document: {getElementById: $, addEventListener() {}, createElement: tag => Object.assign(new Element(), {tagName: tag.toUpperCase()}),
      createElementNS: () => new Element(), baseURI: 'https://site.test/',
      querySelectorAll: s => ({'[data-page]': pages, '.steps button': steps, '[data-step]': steps}[s] ?? []),
      querySelector: s => {
        const st = /data-step="(\d)"/.exec(s); if (st) return steps[Number(st[1]) - 1];
        const pg = /data-page="(\d)"/.exec(s); return pg ? pages[Number(pg[1]) - 1] : new Element();
      }},
    window: {addEventListener() {}},
    localStorage: {getItem: key => storage.get(key) ?? null, setItem: (key, value) => storage.set(key, String(value)), removeItem: key => storage.delete(key)},
    sessionStorage: {getItem: () => null, setItem() {}, removeItem() {}},
    location: {pathname: '/', search: '', hash: ''}, history: {replaceState() {}}, matchMedia: () => ({matches: true}),
    isSecureContext: true, navigator: {requestMIDIAccess() {}, usb: {requestDevice() {}}},
    URL: {createObjectURL: () => 'blob:test', revokeObjectURL() {}}, CSS: {escape: text => text}, Blob,
    fetch: async url => { fetched.push(String(url)); return String(url) === 'bundles/files.json'
      ? {ok: true, arrayBuffer: async () => bundle.slice().buffer} : {ok: false, status: 404}; },
  };
  for (const [k, v] of Object.entries(globals)) {
    const prev = Object.getOwnPropertyDescriptor(globalThis, k);
    Object.defineProperty(globalThis, k, {value: v, configurable: true});
    t.after(() => prev ? Object.defineProperty(globalThis, k, prev) : delete globalThis[k]);
  }
  let files = null, meta = null;
  const core = {...Core, openKit: async k => { opened.push(k); return k; },
    // Each preview a machine in its own file asks for, and whether it got it.
    loadPackagePreview: async (m, fetchBytes) => { const got = await Core.loadPackagePreview(m, fetchBytes); previewed.push([m.id, got, m.artwork]); return got; },
    linkKit: () => ({module: new Uint8Array(4), segments: [], sizes: {allocated: 1024, initialized: 512, bss: 512, available: 15360},
      services: new Set(['loadable']), extensions: [], numbers: {}}),
    recoverFirmware: async () => ({stock: new Uint8Array(16), selected: null, earlier: false}),
    patchFirmware: async () => new Uint8Array([9, 8, 7, 6])};
  const wizardApi = {createWizard: opts => ({clearSourceBackup() {}, setFirmwareState() {}, supportsQuickInstall: () => true,
    quickInstall() {}, previewLink: () => false, previewPage: () => null, invalidate() {}, navigate() {},
    capture() { files = opts.getFiles(); meta = opts.getBuildMeta(); }})};
  let wizard;
  const started = createBuilder({core, wizardApi: {createWizard: opts => (wizard = wizardApi.createWizard(opts))}, visuals: Visuals,
    supportsBrowser: () => true, generatedStore: store, fetchPackage: async url => {
      fetched.push(url);
      const f = siteFiles[url];
      return f ? {ok: true, status: 200, arrayBuffer: async () => f.bytes.slice().buffer} : {ok: false, status: 404};
    }});
  $('risk-acknowledgement').checked = true;
  $('risk-acknowledgement').onchange();
  $('risk-form').onsubmit({preventDefault() {}});
  await started;
  const tick = async until => { const end = Date.now() + 10000; while (!until() && Date.now() < end) await new Promise(r => setTimeout(r, 5)); };
  const below = (el, out = []) => { for (const c of el.children) if (c instanceof Element) { out.push(c); below(c, out); } return out; };
  const ofClass = (el, name) => below(el).filter(e => String(e.className ?? '').split(' ').includes(name));
  const section = title => ofClass($('machines'), 'machine-section').find(s => ofClass(s, 'section-title')[0]?.textContent === title);
  const checks = () => below($('machines')).filter(e => e.tagName === 'INPUT' && e.type === 'checkbox');
  const p = {$, fetched, opened, previewed, tick, section, ofClass, storage,
    check: name => checks().find(c => c['aria-label'] === 'Include ' + name),
    locked: () => below($('machines')).filter(e => e.dataset.card && e.dataset.origin === 'locked').map(e => e.dataset.card),
    async unlock(bytes) {
      await ofClass(section('Files'), 'unlock-file')[0].onchange({target: {files: [{name: 'file', size: bytes.length,
        arrayBuffer: async () => bytes.slice().buffer}], value: ''}});
    },
    // A folder, as an <input webkitdirectory> gives it: path -> bytes.
    async unlockFolder(entries) {
      await ofClass(section('Files'), 'unlock-file')[0].onchange({target: {value: '', files: Object.entries(entries).map(([path, bytes]) =>
        ({name: path.split('/').at(-1), webkitRelativePath: path, size: bytes.length, arrayBuffer: async () => bytes.slice().buffer}))}});
    },
    forget: () => ofClass(section('Files'), 'section-forget')[0].onclick(),
    async build() { await $('build').onclick(); wizard.capture(); return {files, meta}; },
  };
  await $('firmware').onchange({target: {files: [{name: 'os.ldr', size: 16, arrayBuffer: async () => new ArrayBuffer(16)}]}});
  return p;
}

test('an unlocked bundle of files builds and sends its machines from memory, and Forget unlock takes them away', async t => {
  const site = await makeXymod({id: 'additive', name: 'Additive'});
  const wisp = await makeXymod({id: 'wisp', name: 'Wisp'}), glint = await makeXymod({id: 'glint', name: 'Glint'});
  const bundle = await seal([glint, wisp]);
  const storage = new Map();
  const p = await page(t, {storage, siteFiles: {'packages/additive.xymod': site}, bundle});
  await p.tick(() => p.locked().length === 2);
  assert.deepEqual(p.locked().sort(), ['glint', 'wisp']);
  assert.equal(p.check('Wisp'), undefined);

  await p.unlock(FILE);
  await p.tick(() => p.check('Wisp'));
  assert.deepEqual(p.locked(), []);
  // The site's own packages, as the kit lists them: the site's first, then the bundle's, each with its file's content.
  const spliced = p.opened.at(-1).packages.packages;
  assert.deepEqual(spliced.map(pkg => pkg.id), ['additive', 'glint', 'wisp']);
  assert.deepEqual(spliced[2], wisp.pkg);

  for (const name of ['Additive', 'Wisp']) { p.check(name).checked = true; p.check(name).onchange(); }
  const before = p.fetched.length;
  const {files, meta} = await p.build();
  assert.equal(p.$('status').textContent, '');
  // The site's file is downloaded; the bundle's comes from memory.
  assert.deepEqual(p.fetched.slice(before), ['packages/additive.xymod']);
  assert.ok(!p.fetched.some(url => url.includes('wisp') || url.includes('glint')));
  assert.deepEqual(files['open-xy/modules/wisp.xymod'], wisp.bytes);
  assert.deepEqual(files['open-xy/modules/additive.xymod'], site.bytes);
  assert.deepEqual(Core.parseSettings(files['open-xy/settings.json']).enabled, ['additive', 'wisp']);
  assert.deepEqual([meta.loadableIds, meta.packagedIds], [['additive', 'wisp'], ['additive', 'glint', 'wisp']]);

  // Sent over USB as any site package: written, and on in the device's settings.
  const {device, state} = fakeDevice({files: {'os.ldr': new Uint8Array(16)}});
  const mtp = new Device(device);
  await mtp.open();
  await Core.transferBuild(mtp, {files, ...meta});
  await mtp.close();
  assert.deepEqual(state.read('open-xy/modules/wisp.xymod'), wisp.bytes);
  assert.deepEqual(Core.parseSettings(state.read('open-xy/settings.json')).enabled, ['additive', 'wisp']);

  // Kept, it opens again on the next visit, still without a download.
  assert.equal(Object.keys(JSON.parse(storage.get('opxy-site-bundle-keys'))).length, 1);
  const again = await page(t, {storage, siteFiles: {'packages/additive.xymod': site}, bundle});
  await again.tick(() => again.check('Wisp'));
  again.check('Wisp').checked = true; again.check('Wisp').onchange();
  const rebuilt = await again.build();
  assert.deepEqual(rebuilt.files['open-xy/modules/wisp.xymod'], wisp.bytes);
  assert.ok(!again.fetched.some(url => url.includes('wisp')));

  // Locked again: the machines leave the kit and the selection, and a build has none of their files.
  await again.forget();
  await again.tick(() => again.locked().length === 2);
  assert.deepEqual(again.opened.at(-1).packages.packages.map(pkg => pkg.id), ['additive']);
  assert.equal(again.check('Wisp'), undefined);
  again.check('Additive').checked = true; again.check('Additive').onchange();
  const after = await again.build();
  assert.deepEqual(Object.keys(after.files).filter(path => path.startsWith('open-xy/modules/')), ['open-xy/modules/additive.xymod']);
  assert.deepEqual(after.meta.packagedIds, ['additive']);
});

// This browser's generated-content store, in memory (Bundles.generatedStore's interface).
const memoryStore = (map = new Map()) => ({map, get: async digests => new Map(digests.filter(d => map.has(d)).map(d => [d, map.get(d)])),
  put: async content => { for (const [d, v] of content) map.set(d, v); return true; }, remove: async digests => { for (const d of digests) map.delete(d); },
  retain: async keep => { const keeping = keep(); for (const d of [...map.keys()]) if (!keeping.has(d)) map.delete(d); }});

test('a bundle of files with generated content is made from a folder, built without a fetch, kept, and forgotten', async t => {
  const site = await makeXymod({id: 'additive', name: 'Additive'}), wisp = await makeXymod({id: 'wisp', name: 'Wisp'});
  // The left-out part: its warm preset's file, as the generator makes it from the folder.
  const warm = (([at, end]) => wisp.bytes.slice(at, end))((() => {
    const text = Buffer.from(wisp.bytes).toString('latin1'), at = text.indexOf('{', text.indexOf('presets/wisp/warm.json'));
    return [at, text.indexOf('}\n', at) + 2];
  })());
  assert.ok(warm.length >= 16);
  const bundle = await seal([wisp], {generated: warm}), store = memoryStore(), storage = new Map();
  const p = await page(t, {storage, siteFiles: {'packages/additive.xymod': site}, bundle, store});
  await p.tick(() => p.locked().length === 1);
  await p.unlockFolder({'Copy/upgrade/key.bin': FILE, 'Copy/content/table.bin': warm});
  await p.tick(() => p.check('Wisp'));
  // Made and put back byte for byte, CRC-32s recomputed: the file is the one the site would publish.
  assert.deepEqual(p.opened.at(-1).packages.packages.at(-1), wisp.pkg);
  assert.equal(store.map.size, 1);
  assert.deepEqual([...store.map.values()][0], wisp.bytes);
  p.check('Wisp').checked = true; p.check('Wisp').onchange();
  const {files} = await p.build();
  assert.deepEqual(files['open-xy/modules/wisp.xymod'], wisp.bytes);
  assert.ok(!p.fetched.some(url => url.includes('wisp')));
  // Reloaded, the kept key and the kept file open it without the folder.
  const again = await page(t, {storage, siteFiles: {'packages/additive.xymod': site}, bundle, store});
  await again.tick(() => again.check('Wisp'));
  assert.ok(again.check('Wisp'));
  // Forget unlock removes the kept file too.
  await again.forget();
  await again.tick(() => !store.map.size);
  assert.equal(store.map.size, 0);
  assert.deepEqual(again.locked(), ['wisp']);
  // Nothing asked the site for anything of the machine: not its file, not a preview, before or after Forget unlock.
  for (const page of [p, again]) assert.ok(!page.fetched.some(url => url.includes('wisp')), page.fetched.join());
});

// A machine's preview file as tooling/package_preview.py writes it, with artwork and no module.
const previewFile = (id, artwork) => utf8.encode(JSON.stringify({schema: 'open-xy.package-preview', schema_version: 1, id, artwork,
  positions: null, pages: false}));

test("a bundle machine's preview comes from the bundle, never the site, and one the bundle lacks is not asked for", async t => {
  const site = await makeXymod({id: 'additive', name: 'Additive'}), wisp = await makeXymod({id: 'wisp', name: 'Wisp'});
  const art = '<g id="wisp_panel"><path d="M0,0 L1,1" fill="#FFFFFF" /></g>';
  const p = await page(t, {siteFiles: {'packages/additive.xymod': site}, bundle: await seal([wisp], {previews: {wisp: previewFile('wisp', art)}})});
  await p.tick(() => p.locked().length === 1);
  await p.unlock(FILE);
  await p.tick(() => p.check('Wisp'));
  assert.deepEqual(p.opened.at(-1).packages.packages.at(-1).preview,
    {file: 'wisp.preview.json', bytes: previewFile('wisp', art).length, sha256: await Core.sha256(previewFile('wisp', art)), bundled: true});
  p.check('Wisp').checked = true; p.check('Wisp').onchange();
  try { await p.$('preview-selected').onclick(); } catch {}  // the dialog itself needs a real page
  await p.tick(() => p.previewed.length);
  assert.deepEqual(p.previewed, [['wisp', true, art]]);
  // Forgotten, the machine leaves, and nothing of it is asked of the site, even by a preview still on its way.
  await p.forget();
  await p.tick(() => p.locked().length === 1);
  try { await p.$('preview-selected').onclick(); } catch {}
  assert.ok(!p.fetched.some(url => url.includes('wisp')), p.fetched.join());

  // A format-4 bundle whose entry lists a preview it does not hold: the listing is dropped, and nothing is asked for.
  const q = await page(t, {siteFiles: {'packages/additive.xymod': site}, bundle: await seal([wisp], {listed: {wisp: previewFile('wisp', art)}})});
  await q.tick(() => q.locked().length === 1);
  await q.unlock(FILE);
  await q.tick(() => q.check('Wisp'));
  assert.equal(q.opened.at(-1).packages.packages.at(-1).preview, undefined);
  q.check('Wisp').checked = true; q.check('Wisp').onchange();
  try { await q.$('preview-selected').onclick(); } catch {}
  assert.deepEqual(q.previewed, []);
  assert.ok(!q.fetched.some(url => url.includes('preview')));
});
