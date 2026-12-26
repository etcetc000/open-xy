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
const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');

// The bundle: its listing (what the site kit must offer: a loader of interface 1.0 taking its files) and its payload,
// each package's index entry without its content list, and its bytes.
async function seal(packages) {
  const salt = new Uint8Array(32).fill(7), contentKey = new Uint8Array(32).fill(5), iv = new Uint8Array(12).fill(11);
  const fileKey = await crypto.subtle.importKey('raw', await Bundles.bundleKey({salt}, FILE), 'AES-GCM', false, ['encrypt']);
  const wrap = b64(new Uint8Array([...iv, ...new Uint8Array(await crypto.subtle.encrypt({name: 'AES-GCM', iv}, fileKey, contentKey))]));
  const entries = packages.map(({pkg}) => Object.fromEntries(Object.entries(pkg).filter(([k]) => k !== 'content')));
  const listing = {format: Bundles.PACKAGES_FORMAT, title: 'Files', cipher: 'AES-256-GCM',
    requires: {device: 'op-xy', format: 4, ids: entries.map(e => e.id).sort(), interface: '1.0', needs: ['memory.voices'], reserved: {}},
    machines: entries.map(e => ({id: e.id, name: e.name, kind: e.kind, description: e.description})),
    unlock: {kind: 'file-sha256', label: 'your file', salt: b64(salt), wraps: [wrap]}};
  const payload = {packages: packages.map(({bytes}, i) => ({entry: entries[i], bytes: b64(bytes)}))};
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

async function page(t, {storage = new Map(), siteFiles, bundle}) {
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
  const fetched = [], opened = [];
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
    linkKit: () => ({module: new Uint8Array(4), segments: [], sizes: {allocated: 1024, initialized: 512, bss: 512, available: 15360},
      services: new Set(['loadable']), extensions: [], numbers: {}}),
    recoverFirmware: async () => ({stock: new Uint8Array(16), selected: null, earlier: false}),
    patchFirmware: async () => new Uint8Array([9, 8, 7, 6])};
  const wizardApi = {createWizard: opts => ({clearSourceBackup() {}, setFirmwareState() {}, supportsQuickInstall: () => true,
    quickInstall() {}, previewLink: () => false, previewPage: () => null, invalidate() {}, navigate() {},
    capture() { files = opts.getFiles(); meta = opts.getBuildMeta(); }})};
  let wizard;
  const started = createBuilder({core, wizardApi: {createWizard: opts => (wizard = wizardApi.createWizard(opts))}, visuals: Visuals,
    supportsBrowser: () => true, fetchPackage: async url => {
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
  const p = {$, fetched, opened, tick, section, ofClass, storage,
    check: name => checks().find(c => c['aria-label'] === 'Include ' + name),
    locked: () => below($('machines')).filter(e => e.dataset.card && e.dataset.origin === 'locked').map(e => e.dataset.card),
    async unlock(bytes) {
      await ofClass(section('Files'), 'unlock-file')[0].onchange({target: {files: [{name: 'file', size: bytes.length,
        arrayBuffer: async () => bytes.slice().buffer}], value: ''}});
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
