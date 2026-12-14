// Encrypted site bundles on the real builder page, over a minimal DOM: locked cards, unlock by file (chosen, or dropped
// on the section, a card or the side panel), the kept key, Forget unlock, Select all, the bundle's tag, where its
// section goes, the source toggles and folded sections, and one queue for unlocks and forgets. The bundle is sealed here with WebCrypto as
// tooling/site_bundle.py seals it (tests/test_site_bundle.py checks the two agree).
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Core from '../builder/core.mjs';
import * as Bundles from '../builder/site-bundle.mjs';
import {createBuilder} from '../builder/app.mjs';

const utf8 = new TextEncoder();
const b64 = bytes => btoa(String.fromCharCode(...bytes));
// The site kit's profile, and what a bundle requires of the site kit (tooling.site_bundle.requirements): its format,
// that profile and its startup object.
const PROFILE = '{}', STARTUP = 'a'.repeat(64);
const REQUIRES = {kit: 'opxy-browser-kit/1', profile: await Core.sha256(utf8.encode(PROFILE)), fixed: {},
  objects: {'sdk/startup.o': STARTUP}, alternatives: {}, definitions: {}, serviceFallbacks: {}, reserved: {},
  absent: {ids: [], prefixes: [], objects: [], services: [], traits: [], names: [], fallbacks: {}}, runtime: {}};
// The element last given focus.
let focused = null;

// A bundle sealed to `file` (bytes), and to each of `others` (other builds of it): its JSON bytes, a random content key
// wrapped once for each. `plain`, when given, is sealed in place of its payload.
async function seal({title, file, others = [], ids, salt = new Uint8Array(32).fill(7), requires = REQUIRES, tag, help, plain,
  generated, sealedMachine = {}}) {
  // Fixed bytes in place of random ones, so the same bundle seals to the same file (its SHA-256 is its ID).
  const contentKey = new Uint8Array(32).fill(5), wraps = [];
  for (const [n, each] of [file, ...others].entries()) {
    const iv = new Uint8Array(12).fill(11 + n);
    const fileKey = await crypto.subtle.importKey('raw', await Bundles.bundleKey({salt}, each), 'AES-GCM', false, ['encrypt']);
    wraps.push(b64(new Uint8Array([...iv, ...new Uint8Array(await crypto.subtle.encrypt({name: 'AES-GCM', iv}, fileKey, contentKey))])));
  }
  const listing = {format: Bundles.BUNDLE_FORMAT, requires, title, cipher: 'AES-256-GCM', ...(tag === undefined ? {} : {tag}),
    machines: ids.map(id => ({id, name: id.toUpperCase(), kind: 'synth', description: 'Bundle ' + id})),
    unlock: {kind: 'file-sha256', label: title + ' file', salt: b64(salt), wraps: wraps.sort(), ...(help === undefined ? {} : {help}),
      ...(generated === undefined ? {} : {folder: generated.key, ...(generated.version ? {version: generated.version} : {})})}};
  const payload = {machines: ids.map(id => ({...listing.machines.find(m => m.id === id), prefix: id, ...sealedMachine})),
    objects: ids.map(id => ({name: id + '/voice.o', owner: id, bytes: '', sha256: '0'.repeat(64)})), notices: '\n\n' + title};
  // Generated content (docs/catalog.md#generated-content): the first machine's artwork, made from a folder file.
  if (generated !== undefined) payload.generated = {generator: GENERATOR, data: [], previews: [],
    files: {'content/art.txt': await Core.sha256(utf8.encode(generated.artwork))},
    fields: [{machine: ids[0], field: 'artwork', sha256: await Bundles.fieldDigest(generated.artwork)}]};
  const iv = new Uint8Array(12).fill(3);
  const cipher = await crypto.subtle.importKey('raw', contentKey, 'AES-GCM', false, ['encrypt']);
  const sealed = new Uint8Array(await crypto.subtle.encrypt({name: 'AES-GCM', iv, additionalData: utf8.encode(Bundles.canonicalJson(listing))},
    cipher, plain ?? utf8.encode(JSON.stringify(payload))));
  return utf8.encode(JSON.stringify({...listing, iv: b64(iv), payload: b64(sealed)}));
}

class Element {
  hidden = false; disabled = false; textContent = ''; dataset = {}; children = [];
  setAttribute(key, value) { this[key] = value; }
  removeAttribute(key) { delete this[key]; }
  append(...children) { this.children.push(...children); }
  replaceChildren(...children) { this.children = children; }
  addEventListener() {}
  showModal() {} close() {} focus() { focused = this; } click() {}
  get isConnected() { return true; }
  style = {setProperty() {}};
  classes = new Set();
  classList = {add: name => this.classes.add(name), remove: name => this.classes.delete(name),
    toggle: (name, on = !this.classes.has(name)) => on ? this.classes.add(name) : this.classes.delete(name),
    contains: name => this.classes.has(name)};
  get parentElement() { return new Element(); }
  cloneNode() { return new Element(); }
  querySelector() { return new Element(); }
  querySelectorAll() { return []; }
  closest() { return new Element(); }
  reportValidity() { return true; }
}

// The test generator: the artwork is content/art.txt's text.
const GENERATOR = `export default async ({files, wanted}) => ({data: {}, fields: Object.fromEntries(wanted.fields.map(
  ({machine}) => [machine, {artwork: new TextDecoder().decode(files.get('content/art.txt'))}]))});`;
// This browser's generated-content store, in memory (Bundles.generatedStore's interface).
const memoryStore = (map = new Map()) => ({map, get: async digests => new Map(digests.filter(d => map.has(d)).map(d => [d, map.get(d)])),
  put: async content => { for (const [d, v] of content) map.set(d, v); return true; }, remove: async digests => { for (const d of digests) map.delete(d); },
  retain: async keep => { const keeping = keep(); for (const d of [...map.keys()]) if (!keeping.has(d)) map.delete(d); }});

// `memory` stands in for the core's memory functions and link (the memory bar's tests): {profile, core}.
async function bundlePage(t, {bundles = [], stored = {}, session = {}, gates = {}, fits = () => true, probeTitle, others = [], store,
  memory} = {}) {
  const html = readFileSync(new URL('../builder/index.html', import.meta.url), 'utf8');
  const elements = new Map([...html.matchAll(/\bid="([^"]+)"/g)].map(([, id]) => [id, new Element()]));
  const $ = id => { assert.ok(elements.has(id), id); return elements.get(id); };
  const steps = [1, 2, 3, 4].map(step => Object.assign(new Element(), {dataset: {step: String(step)}}));
  const pages = steps.map(el => Object.assign(new Element(), {dataset: {page: el.dataset.step}}));
  const storage = new Map(Object.entries(stored)), sessionStore = new Map(Object.entries(session)), held = {};
  const gate = name => gates[name] ? new Promise(resolve => { gates[name] = false; held[name] = resolve; }) : null;
  const files = new Map();
  for (const b of bundles) {
    b.bytes = await seal(b);
    b.sha256 = await Core.sha256(b.bytes);
    if (!b.missing) files.set(b.url, b);
  }
  const listeners = new Map();
  let hash = '';
  const globals = {
    document: {getElementById: $, addEventListener() {}, createElement: tag => Object.assign(new Element(), {tagName: tag.toUpperCase()}),
      baseURI: 'https://site.test/',
      querySelectorAll: selector => ({'[data-page]': pages, '.steps button': steps, '[data-step]': steps}[selector] ?? []),
      querySelector: selector => {
        const step = /data-step="(\d)"/.exec(selector);
        if (step) return steps[Number(step[1]) - 1];
        const page = /data-page="(\d)"/.exec(selector);
        return page ? pages[Number(page[1]) - 1] : new Element();
      }},
    window: {addEventListener(name, callback) { listeners.set(name, callback); }},
    location: {pathname: '/', search: '', get hash() { return hash; }, set hash(value) {
      if (value === hash) return;
      hash = value;
      queueMicrotask(() => listeners.get('hashchange')?.());
    }},
    history: {replaceState(_state, _title, url) { hash = new URL(url, 'https://site.test').hash; }},
    localStorage: {getItem: key => storage.get(key) ?? null, setItem: (key, value) => storage.set(key, String(value)),
      removeItem: key => storage.delete(key)},
    sessionStorage: {getItem: key => sessionStore.get(key) ?? null, setItem: (key, value) => sessionStore.set(key, String(value)),
      removeItem: key => sessionStore.delete(key)},
    matchMedia: () => ({matches: true}), requestAnimationFrame: () => 1, cancelAnimationFrame() {},
    fetch: async url => {
      await gate('fetch');
      const b = files.get(String(url));
      return b ? {ok: true, arrayBuffer: async () => b.bytes.slice().buffer} : {ok: false};
    },
  };
  for (const [key, value] of Object.entries(globals)) {
    const previous = Object.getOwnPropertyDescriptor(globalThis, key);
    Object.defineProperty(globalThis, key, {value, configurable: true});
    t.after(() => previous ? Object.defineProperty(globalThis, key, previous) : delete globalThis[key]);
  }
  const text = '{"engine_types":[{"type":"stock"}\n],"fx_types":[],"seq_types":[]}';
  const catalog = utf8.encode(text);
  const site = {format: 'opxy-browser-kit/1', version: '0.0.8', profileSource: btoa(PROFILE), notices: 'Site',
    machines: [{id: 'probe', prefix: 'probe', kind: 'synth', name: 'Probe', description: '', origin: 'personal',
      ...(probeTitle === undefined ? {} : {title: probeTitle})}, ...others],
    objects: [{name: 'probe/voice.o', owner: 'probe'}, {name: 'sdk/startup.o', owner: null, sha256: STARTUP}],
    bundles: bundles.map(b => ({url: b.url, sha256: b.sha256, ...(b.listedTag === undefined ? {} : {tag: b.listedTag})})),
    profile: {experimental_memory: {}, ...memory?.profile}};
  const machine = m => ({controls: [], identity: {}, origin: 'personal', ...m});
  const opened = [];
  const fakeCore = {...Core,
    openKit: async data => { await gate('open'); opened.push(data); return {...data, objects: [], extensions: [], machines: data.machines.map(machine)}; },
    chosenByDefault: () => false, decode64: value => value ? Core.decode64(value) : catalog,
    moduleBytes: () => 2048, offersExpandedMemory: () => false,
    // A selection that does not fit fails as linkKit fails one (error.capacity).
    linkKit: (memory, selection) => {
      if (fits(selection)) return {segments: [], numbers: {}, sizes: {allocated: 0, available: 2048, initialized: 0, working: 0}};
      throw Object.assign(new Error('The selected machines need more memory than is available'), {capacity: true});
    },
    recoverFirmware: async () => ({stock: Uint8Array.of(1)}),
    ...memory?.core,
  };
  const wizard = {invalidate() {}, navigate() {}, previewLink: () => false, clearSourceBackup() {}, setFirmwareState() {},
    supportsQuickInstall: () => false};
  const started = createBuilder({core: fakeCore, wizardApi: {createWizard: () => wizard},
    visuals: {reveal() {}, icon: () => new Element(), bundle: () => new Element(), graphicsExamples: () => ({elements: [], setGraphics() {}})},
    supportsBrowser: () => true, generatedStore: store});
  // Until the condition holds (WebCrypto runs off the event loop, so by time, not turns), or a bounded few turns.
  const tick = async (until = null) => {
    const end = Date.now() + 10000;
    for (let i = 0; until ? !until() && Date.now() < end : i < 400; i++) await new Promise(r => setImmediate(r));
  };
  await tick(() => $('risk-form').onsubmit);
  $('risk-acknowledgement').checked = true;
  $('risk-form').onsubmit({preventDefault() {}});
  const builder = await started;
  await builder.loadCollection(site);
  const file = bytes => ({name: 'file', size: bytes.length, arrayBuffer: async () => bytes.slice().buffer});
  // The page's elements below one, depth first, and those of a class.
  const below = (element, out = []) => {
    for (const child of element.children) if (child instanceof Element) { out.push(child); below(child, out); }
    return out;
  };
  const ofClass = (element, name) => below(element).filter(e => String(e.className ?? '').split(' ').includes(name));
  const cards = () => below($('machines')).filter(e => e.dataset.card);
  const section = title => ofClass($('machines'), 'machine-section')
    .find(s => ofClass(s, 'section-title')[0].textContent === title);
  const sections = () => ofClass($('machines'), 'machine-section').map(s => ofClass(s, 'section-title')[0].textContent);
  const drop = (target, bytes) => target.ondrop({preventDefault() {}, stopPropagation() {}, dataTransfer: {files: [file(bytes)]}});
  const page = {$, storage, sessionStore, held, gates, tick, opened, builder, site, cards, section, sections, ofClass, steps, file, drop,
    locked: () => cards().filter(c => c.dataset.origin === 'locked').map(c => ofClass(c, 'card-name')[0].textContent),
    listed: () => cards().filter(c => c.dataset.origin !== 'locked').map(c => c.dataset.card),
    card: id => cards().find(c => c.dataset.card === id),
    tags: id => ofClass(page.card(id), 'card-origin').map(tag => tag.textContent),
    kept: () => Object.keys(JSON.parse(storage.get('opxy-site-bundle-keys') ?? '{}')),
    unlock: (title, bytes) => ofClass(section(title), 'unlock-file')[0].onchange({target: {files: [file(bytes)], value: ''}}),
    forget: title => ofClass(section(title), 'section-forget')[0].onclick(),
    result: () => $('bundle-result').textContent,
    lastKit: () => opened.at(-1)};
  return page;
}

const A = () => ({title: 'Bundle A', url: 'bundles/a.json', file: utf8.encode('file A'), ids: ['wisp', 'glint']});
const B = () => ({title: 'Bundle B', url: 'bundles/b.json', file: utf8.encode('file B'), ids: ['moss'], salt: new Uint8Array(32).fill(9)});

test('locked cards show in the side panel but cannot be selected; Select all takes a whole unlocked section', async t => {
  // Only one machine fits: Select all still selects both, and the memory warning says they do not fit.
  const page = await bundlePage(t, {bundles: [A()], fits: selection => selection.length <= 1});
  await page.tick(() => page.locked().length);
  const wisp = () => page.card('wisp');
  assert.deepEqual(page.ofClass(wisp(), 'card-check'), []);
  page.ofClass(wisp(), 'card-open')[0].onclick();
  assert.equal(page.$('inspect-select').hidden, true);
  assert.equal(page.$('detail-name').textContent, 'WISP');
  // One banner for the section, not one per card, saying which file unlocks it.
  assert.equal(page.ofClass(page.section('Bundle A'), 'unlock-banner').length, 1);
  assert.match(page.ofClass(page.ofClass(page.section('Bundle A'), 'unlock-banner')[0], 'unlock-what')[0].textContent,
    /^Drop Bundle A file here/);
  await page.unlock('Bundle A', A().file);
  assert.deepEqual(page.locked(), []);
  assert.deepEqual(page.ofClass(page.section('Bundle A'), 'unlock-banner'), []);
  const choose = () => page.ofClass(page.section('Bundle A'), 'section-select')[0];
  assert.equal(choose().textContent, 'Select all 2');
  // On the machines page; a search that shows one of the bundle's machines, then none: Select all still takes the
  // whole bundle, and the section, with Forget unlock, stays.
  page.steps[1].onclick();
  await page.tick(); // The browser navigates through hashchange when no OS is loaded.
  const search = query => page.$('machine-search').oninput({target: {value: query}});
  search('wisp');
  assert.equal(page.ofClass(page.section('Bundle A'), 'section-count')[0].textContent, '1 of 2 machines shown');
  search('nothing like it');
  assert.equal(page.ofClass(page.section('Bundle A'), 'section-count')[0].textContent, '0 of 2 machines shown');
  assert.equal(page.ofClass(page.section('Bundle A'), 'section-forget').length, 1);
  assert.equal(choose().textContent, 'Select all 2');
  choose().onclick();
  search('');
  assert.deepEqual(['wisp', 'glint'].map(id => page.ofClass(page.card(id), 'card-check')[0].checked), [true, true]);
  assert.equal(page.$('selection-count').textContent, '2 selected');
  // Said beside the memory bar, not again at the top of the page; announced once, as the selection stops fitting.
  assert.match(page.$('selection-warning').textContent, /need more memory/);
  assert.equal(page.$('status').textContent, '');
  const announced = page.$('selection-announcement').textContent;
  assert.match(announced, /does not fit/);
  page.$('selection-announcement').textContent = 'heard';
  page.ofClass(page.card('probe'), 'card-check')[0].checked = true;
  page.ofClass(page.card('probe'), 'card-check')[0].onchange();
  assert.equal(page.$('selection-count').textContent, '3 selected');
  assert.equal(page.$('selection-announcement').textContent, 'heard');
  page.ofClass(page.card('probe'), 'card-check')[0].checked = false;
  page.ofClass(page.card('probe'), 'card-check')[0].onchange();
  assert.equal(choose().textContent, 'Deselect all');
  choose().onclick();
  assert.equal(page.$('selection-count').textContent, '0 selected');
  assert.equal(page.$('selection-warning').textContent, '');
  assert.equal(page.$('selection-announcement').textContent, '');
  // An unlocked machine: shown in the panel, whose button selects it.
  page.ofClass(page.card('glint'), 'card-open')[0].onclick();
  assert.equal(page.$('inspect-select').hidden, false);
  assert.equal(page.$('inspect-select').textContent, 'Add to selection');
  page.$('inspect-select').onclick();
  assert.equal(page.ofClass(page.card('glint'), 'card-check')[0].checked, true);
  assert.equal(page.$('inspect-select').textContent, 'Remove from selection');
});

test('on a narrow screen a card opens the panel as a dialog, and closing it returns focus to the card', async t => {
  // This page's matchMedia matches every query, as a narrow screen does.
  const page = await bundlePage(t, {bundles: [A()]});
  await page.tick(() => page.locked().length);
  const drawer = page.$('machine-inspector');
  for (const [id, part] of [['probe', 'card-open'], ['probe', 'card-info'], ['wisp', 'card-open']]) {
    const opener = page.ofClass(page.card(id), part)[0];
    opener.onclick();
    assert.equal(drawer.dataset.open, 'true', id + ' ' + part);
    assert.equal(drawer.role, 'dialog');
    assert.equal(drawer['aria-modal'], 'true');
    assert.equal(drawer['aria-labelledby'], 'detail-name');
    assert.equal(focused, page.$('inspector-close'));
    page.$('inspector-close').onclick();
    assert.equal(drawer.dataset.open, 'false');
    assert.equal(drawer.role, undefined);
    assert.equal(drawer['aria-modal'], undefined);
    assert.equal(focused, opener);
  }
});

test('the page names a machine to people by its title: its Favorite button and the memory map', async t => {
  const page = await bundlePage(t, {probeTitle: 'Probe Pad'});
  assert.equal(page.ofClass(page.card('probe'), 'card-favorite')[0]['aria-label'], 'Favorite Probe Pad');
  page.steps[1].onclick();
  const check = page.ofClass(page.card('probe'), 'card-check')[0];
  check.checked = true; check.onchange();
  assert.match(page.$('memory-map')['aria-label'], /^Probe Pad: /);
  assert.ok(page.$('memory-legend').children.some(legend => legend.textContent.startsWith('Probe Pad ')));
});

test("a bundle's machines carry its tag: the site's for it, else its listing's, else its title", async t => {
  const page = await bundlePage(t, {bundles: [{...A(), tag: 'Listed'}, {...B(), tag: 'Own', listedTag: 'Site'},
    {title: 'Bundle C', url: 'bundles/c.json', file: utf8.encode('file C'), ids: ['fern'], salt: new Uint8Array(32).fill(5)}]});
  await page.tick(() => page.locked().length === 4);
  assert.deepEqual(['wisp', 'moss', 'fern'].map(page.tags), [['Listed'], ['Site'], ['Bundle C']]);
  // The source filters name each bundle by its tag too.
  assert.deepEqual(page.$('source-filters').children.map(chip => chip.textContent),
    ['Listed', 'Site', 'Bundle C', 'Yours']);
  // Unlocked, still tagged.
  await page.unlock('Bundle A', A().file);
  assert.deepEqual(page.tags('wisp'), ['Listed']);
});

test('a listed bundle shows locked; its own file unlocks it into the site kit and the key is kept', async t => {
  const page = await bundlePage(t, {bundles: [A()]});
  await page.tick(() => page.locked().length);
  assert.deepEqual(page.locked(), ['WISP', 'GLINT']);
  await page.unlock('Bundle A', utf8.encode('another file'));
  assert.equal(page.result(), 'This file does not unlock these machines.');
  assert.deepEqual(page.locked(), ['WISP', 'GLINT']);
  assert.deepEqual(page.kept(), []);
  await page.unlock('Bundle A', A().file);
  assert.deepEqual(page.locked(), []);
  assert.match(page.result(), /^2 machines unlocked\. .*This browser keeps the unlock/);
  // The splice: the bundle's machines after the site's, their objects before the SDK's.
  assert.deepEqual(page.lastKit().machines.map(m => m.id), ['probe', 'wisp', 'glint']);
  assert.deepEqual(page.lastKit().objects.map(o => o.name), ['probe/voice.o', 'wisp/voice.o', 'glint/voice.o', 'sdk/startup.o']);
  assert.equal(page.lastKit().notices, 'Site\n\nBundle A');
  assert.equal(page.kept().length, 1);
  await page.forget('Bundle A');
  assert.deepEqual(page.locked(), ['WISP', 'GLINT']);
  assert.deepEqual(page.kept(), []);
  assert.equal(page.lastKit().machines.length, 1);
});

test('a kept key reopens its bundle on load; one that no longer opens it is dropped', async t => {
  const first = await bundlePage(t, {bundles: [A()]});
  await first.tick(() => first.locked().length);
  await first.unlock('Bundle A', A().file);
  const stored = Object.fromEntries(first.storage);
  const again = await bundlePage(t, {bundles: [A()], stored});
  await again.tick(() => again.lastKit()?.machines.length === 3);
  assert.deepEqual(again.locked(), []);
  // The same salt with another file's key (as a bundle resealed to another file): dropped, locked.
  const other = await bundlePage(t, {bundles: [{...A(), file: utf8.encode('changed')}], stored});
  await other.tick(() => other.locked().length);
  assert.deepEqual(other.locked(), ['WISP', 'GLINT']);
  assert.deepEqual(other.kept(), []);
  assert.equal(other.result(), "This browser's kept unlock no longer opens Bundle A. Drop Bundle A file again.");
});

test('a machine a new release of a bundle adds joins its saved selection when the kept key reopens it', async t => {
  // The earlier release listed wisp alone: unlocked, and its section selected, as the page saves it.
  const first = await bundlePage(t, {bundles: [{...A(), ids: ['wisp']}]});
  await first.tick(() => first.locked().length);
  await first.unlock('Bundle A', A().file);
  first.ofClass(first.section('Bundle A'), 'section-select')[0].onclick();
  const stored = Object.fromEntries(first.storage), checked = (page, id) => page.ofClass(page.card(id), 'card-check')[0].checked;
  assert.deepEqual(JSON.parse(stored['open-xy-selection']).offered, ['wisp']);
  // This release adds glint; so does a selection saved before offered was kept.
  const legacy = JSON.parse(stored['open-xy-selection']); delete legacy.offered;
  for (const selection of [stored['open-xy-selection'], JSON.stringify(legacy)]) {
    const again = await bundlePage(t, {bundles: [A()], stored: {...stored, 'open-xy-selection': selection}});
    await again.tick(() => again.lastKit()?.machines.length === 3);
    assert.deepEqual(['wisp', 'glint'].map(id => checked(again, id)), [true, true]);
  }
  // A fresh browser's unlock selects none of them.
  const fresh = await bundlePage(t, {bundles: [A()]});
  await fresh.tick(() => fresh.locked().length);
  await fresh.unlock('Bundle A', A().file);
  assert.deepEqual(['wisp', 'glint'].map(id => checked(fresh, id)), [false, false]);
});

test('a kept key stays when its bundle opens but cannot be read, or cannot be fetched, and the page says why', async t => {
  const first = await bundlePage(t, {bundles: [A()]});
  await first.tick(() => first.locked().length);
  await first.unlock('Bundle A', A().file);
  const stored = Object.fromEntries(first.storage), kept = first.kept();
  assert.equal(kept.length, 1);
  // The right key, a payload that is not JSON, then one this builder cannot read.
  for (const [plain, reason] of [[utf8.encode('not json'), /JSON/], [utf8.encode('{"machines":[]}'), /Unsupported site bundle/]]) {
    const page = await bundlePage(t, {bundles: [{...A(), plain}], stored});
    await page.tick(() => page.result());
    assert.deepEqual(page.locked(), ['WISP', 'GLINT']);
    assert.deepEqual(page.kept(), kept);
    assert.match(page.result(), /^Bundle A could not be opened with this browser's kept unlock, which is kept: /);
    assert.match(page.result(), reason);
  }
  // The bundle file is not there: listed as left out, the key kept.
  const page = await bundlePage(t, {bundles: [{...A(), missing: true}], stored});
  await page.tick(() => !page.$('site-bundles').hidden);
  assert.deepEqual(page.kept(), kept);
  assert.match(page.$('site-bundles').children[0].textContent, /could not be loaded and is left out: not found/);
});

test('unlocks and forgets run one at a time: Forget A while B is unlocking leaves A locked and B unlocked', async t => {
  const page = await bundlePage(t, {bundles: [A(), B()]});
  await page.tick(() => page.locked().length === 3);
  await page.unlock('Bundle A', A().file);
  page.gates.open = true;
  const unlocking = page.unlock('Bundle B', B().file);
  await page.tick(() => page.held.open);
  const forgetting = page.forget('Bundle A');
  // A's key goes at once, before the queued forget runs; B's is kept once its unlock is done.
  assert.deepEqual(page.kept(), []);
  page.held.open();
  await Promise.all([unlocking, forgetting]);
  assert.deepEqual(page.locked(), ['WISP', 'GLINT']);
  assert.deepEqual(page.lastKit().machines.map(m => m.id), ['probe', 'moss']);
  assert.equal(page.kept().length, 1);
});

test('an unlock or forget still waiting when another collection loads leaves that collection alone', async t => {
  for (const action of ['unlock', 'forget']) {
    const page = await bundlePage(t, {bundles: [A()]});
    await page.tick(() => page.locked().length);
    if (action === 'forget') await page.unlock('Bundle A', A().file);
    page.$('bundle-result').textContent = '';
    page.gates.open = true;
    const pending = action === 'unlock' ? page.unlock('Bundle A', A().file) : page.forget('Bundle A');
    await page.tick(() => page.held.open);
    // Another collection, without bundles, loads while the splice is opened.
    await page.builder.loadCollection({...page.site, bundles: [],
      machines: [{...page.site.machines[0], id: 'other', prefix: 'other', name: 'Other'}],
      objects: [{name: 'other/voice.o', owner: 'other'}, {name: 'sdk/startup.o', owner: null}]});
    const firmware = page.$('firmware-result').textContent;
    page.held.open();
    await pending;
    assert.deepEqual(page.listed(), ['other'], action);
    assert.deepEqual(page.locked(), [], action);
    assert.equal(page.result(), '', action);
    assert.equal(page.$('firmware-result').textContent, firmware, action);
  }
});

test('a bundle whose site parts this release changed stays out', async t => {
  for (const requires of [{...REQUIRES, objects: {'sdk/startup.o': 'b'.repeat(64)}}, {...REQUIRES, profile: 'b'.repeat(64)},
    {...REQUIRES, objects: {...REQUIRES.objects, 'sdk/gone.o': STARTUP}},
    {...REQUIRES, absent: {...REQUIRES.absent, objects: ['sdk/startup.o']}}]) {
    const page = await bundlePage(t, {bundles: [{...A(), requires}]});
    await page.tick(() => !page.$('site-bundles').hidden);
    assert.deepEqual(page.locked(), []);
    assert.match(page.$('site-bundles').children[0].textContent, /made for another release of this site/);
  }
});

// The site's own and community machines, as a released collection lists them.
const released = {repository: 'https://github.com/someone/machines', tag: 'v1.0.0', commit: '0'.repeat(40), maintainer: 'someone'};
const OTHERS = [
  {id: 'own', prefix: 'own', kind: 'synth', name: 'Own', description: '', origin: 'official', source: released},
  {id: 'shared', prefix: 'shared', kind: 'synth', name: 'Shared', description: '', origin: 'catalog', source: released,
    cpu: {peak_percent: 9}}];

test("a site's bundles are listed after its own machines and before the community's", async t => {
  const page = await bundlePage(t, {bundles: [A(), B()], others: OTHERS});
  await page.tick(() => page.locked().length === 3);
  assert.deepEqual(page.sections(), ['Core', 'Bundle A', 'Bundle B', 'Community', 'Yours']);
  assert.deepEqual(page.$('source-filters').children.map(chip => chip.textContent),
    ['Core', 'Bundle A', 'Bundle B', 'Community', 'Yours']);
  // Unlocked, in the same place.
  await page.unlock('Bundle B', B().file);
  assert.deepEqual(page.sections(), ['Core', 'Bundle A', 'Bundle B', 'Community', 'Yours']);
});

test("a released machine's card links to its exact source, beside its face; sealed, locked and own ones do not", async t => {
  // A bundle's machines link nowhere, even one that names a release.
  const page = await bundlePage(t, {bundles: [{...A(), sealedMachine: {origin: 'official', source: released}}, B()], others: OTHERS});
  await page.tick(() => page.locked().length === 3);
  await page.unlock('Bundle A', A().file);
  await page.tick(() => page.locked().length === 1);
  const link = id => page.ofClass(page.card(id), 'card-source');
  const room = id => page.ofClass(page.card(id), 'card-source-room');
  for (const id of ['own', 'shared']) {
    const [source] = link(id);
    assert.equal(source.tagName, 'A', id);
    assert.equal(source.href, 'https://github.com/someone/machines/tree/' + '0'.repeat(40));
    assert.equal(source.target, '_blank');
    assert.equal(source.rel, 'noopener noreferrer');
    assert.equal(source['aria-label'], 'Source of ' + id[0].toUpperCase() + id.slice(1) + ' (opens in a new tab)');
    // A sibling of the face's button, never inside it, right after it in the card; the face keeps room for it at the
    // end of its tags, hidden from assistive technology.
    const card = page.card(id), face = page.ofClass(card, 'card-open')[0];
    assert.deepEqual(page.ofClass(face, 'card-source'), []);
    assert.equal(card.children.indexOf(source), card.children.indexOf(face) + 1);
    assert.equal(room(id).length, 1);
    assert.equal(room(id)[0]['aria-hidden'], 'true');
    assert.equal(page.ofClass(face, 'card-tags')[0].children.at(-1), room(id)[0]);
    assert.equal(room(id)[0].textContent, source.textContent);
    // The page gives it no handler of its own: following it leaves the selection and the side panel as they were.
    // (This minimal DOM does not bubble clicks; that it is outside the face is what keeps it from the face's.)
    const check = page.ofClass(card, 'card-check')[0], shown = page.$('detail-name').textContent;
    assert.equal(source.onclick, undefined);
    source.click();
    assert.equal(check.checked, false);
    assert.equal(face['aria-pressed'], 'false');
    assert.equal(page.$('detail-name').textContent, shown);
  }
  // A CPU-high machine's badge is still its badge, with its spoken warning, before the room.
  const badge = page.ofClass(page.card('shared'), 'card-cpu-high')[0];
  assert.equal(badge.children[0], 'CPU-high');
  assert.equal(page.ofClass(badge, 'sr-only').length, 1);
  // An unlocked bundle's machine (wisp), a locked one (moss) and your own (probe).
  for (const id of ['wisp', 'glint', 'moss', 'probe']) assert.deepEqual([link(id), room(id)], [[], []], id);
});

test('source chips toggle each on its own, sections fold, and the session keeps both', async t => {
  const page = await bundlePage(t, {bundles: [A()], others: OTHERS});
  await page.tick(() => page.locked().length);
  const chip = source => page.$('source-filters').children.find(c => c.dataset.source === source);
  const bundled = page.section('Bundle A').dataset.source;
  chip('core').onclick();
  assert.deepEqual(page.sections(), ['Core']);
  chip(bundled).onclick();
  assert.deepEqual(page.sections(), ['Core', 'Bundle A']);
  assert.deepEqual(['core', 'community'].map(s => chip(s)['aria-pressed']), ['true', 'false']);
  chip('core').onclick();
  assert.deepEqual(page.sections(), ['Bundle A']);
  chip('community').onclick();
  assert.deepEqual(page.sections(), ['Bundle A', 'Community']);
  // Folded: the heading and count stay, its cards and banner go; the heading's button says so.
  const fold = title => page.ofClass(page.section(title), 'section-fold')[0];
  fold('Community').onclick();
  assert.equal(fold('Community')['aria-expanded'], 'false');
  assert.deepEqual(page.ofClass(page.section('Community'), 'machine-card'), []);
  assert.equal(page.ofClass(page.section('Community'), 'section-count')[0].textContent, '1 machine');
  fold('Bundle A').onclick();
  assert.deepEqual(page.ofClass(page.section('Bundle A'), 'unlock-banner'), []);
  // A folded locked section still takes its file.
  await page.drop(page.section('Bundle A'), A().file);
  assert.deepEqual(page.locked(), []);
  assert.deepEqual(page.ofClass(page.section('Bundle A'), 'machine-card'), []);
  // A new page in the same session: the same sources shown, the same sections folded.
  const again = await bundlePage(t, {bundles: [A()], others: OTHERS, session: Object.fromEntries(page.sessionStore)});
  await again.tick(() => again.locked().length);
  assert.deepEqual(again.sections(), ['Bundle A', 'Community']);
  assert.equal(again.ofClass(again.section('Community'), 'section-fold')[0]['aria-expanded'], 'false');
  // Clear filters shows every source again; folded sections stay folded.
  again.$('machine-search').oninput({target: {value: 'nothing like it'}});
  page.ofClass(again.$('machines'), 'machine-empty')[0].children.at(-1).onclick();
  assert.deepEqual(again.sections(), ['Core', 'Bundle A', 'Community', 'Yours']);
  assert.equal(again.ofClass(again.section('Community'), 'section-fold')[0]['aria-expanded'], 'false');
});

test('a locked card and the side panel take the unlock file too, chosen or dropped, and say which file it is', async t => {
  const page = await bundlePage(t, {bundles: [A(), B()]});
  await page.tick(() => page.locked().length === 3);
  // A locked card takes the dropped file itself, with no target of its own; its hover hint names the file.
  assert.deepEqual(page.ofClass(page.card('wisp'), 'unlock-zone'), []);
  assert.equal(page.card('wisp').dataset.hint, 'Drop Bundle A file here to unlock');
  assert.equal(page.card('wisp').title, 'Drop Bundle A file here to unlock Bundle A');
  // Dragged over, it is marked, and the mark goes when the file leaves.
  page.card('wisp').ondragover({preventDefault() {}, stopPropagation() {}});
  assert.equal(page.card('wisp').dataset.drag, 'true');
  page.card('wisp').ondragleave({relatedTarget: null});
  assert.equal(page.card('wisp').dataset.drag, 'false');
  // The side panel offers no unlock while it shows a machine that needs none (the site's, shown first).
  const panel = () => page.ofClass(page.$('inspector-unlock'), 'unlock-panel');
  assert.equal(page.$('inspector-unlock').hidden, true);
  assert.deepEqual(panel(), []);
  // Showing a locked machine offers that machine's bundle only, named by its tag.
  page.ofClass(page.card('moss'), 'card-open')[0].onclick();
  assert.equal(panel().length, 1);
  assert.equal(page.ofClass(panel()[0], 'unlock-text')[0].children[0].textContent, 'Unlock Bundle B');
  assert.match(page.ofClass(panel()[0], 'unlock-what')[0].textContent, /^Drop Bundle B file here/);
  assert.match(page.$('detail-source').textContent, /Drop Bundle B file below/);
  // The wrong file, dropped on a card: said beside the panel's target as well, and still locked.
  await page.drop(page.card('moss'), utf8.encode('another file'));
  assert.equal(page.result(), 'This file does not unlock these machines.');
  assert.equal(page.ofClass(panel()[0], 'unlock-status')[0].textContent, 'This file does not unlock these machines.');
  assert.deepEqual(page.locked(), ['WISP', 'GLINT', 'MOSS']);
  // The right one, chosen in the panel: the whole bundle unlocks. Its machines, and the site's, offer no unlock.
  await page.ofClass(panel()[0], 'unlock-file')[0].onchange({target: {files: [page.file(B().file)], value: ''}});
  assert.deepEqual(page.locked(), ['WISP', 'GLINT']);
  for (const id of ['moss', 'probe']) {
    page.ofClass(page.card(id), 'card-open')[0].onclick();
    assert.equal(page.$('inspector-unlock').hidden, true, id);
    assert.deepEqual(panel(), [], id);
  }
  // Unlock targets appear only in a locked bundle's section and on its locked cards.
  for (const title of ['Yours', 'Bundle B'])
    assert.deepEqual(page.ofClass(page.section(title), 'unlock-zone'), [], title);
  assert.equal(page.ofClass(page.section('Bundle A'), 'unlock-zone').length, 1);
  assert.deepEqual(page.cards().filter(c => c.dataset.hint).map(c => c.dataset.card), ['wisp', 'glint']);
  page.ofClass(page.card('glint'), 'card-open')[0].onclick();
  assert.equal(panel().length, 1);
  assert.equal(page.ofClass(panel()[0], 'unlock-text')[0].children[0].textContent, 'Unlock Bundle A');
  // Dropped on a card, A unlocks whole, and the panel's target goes.
  await page.drop(page.card('glint'), A().file);
  assert.deepEqual(page.locked(), []);
  assert.equal(page.$('inspector-unlock').hidden, true);
  assert.deepEqual(panel(), []);
});

test('a locked bundle with help shows its steps, open under its heading and folded beside the side panel target', async t => {
  const help = ['Sign in at https://example.com/account. Then https://example.com/files).',
    'Download your license file from your account page.', '<b>Not</b> markup: <a href="http://x.test">x</a> & http://example.com'];
  const page = await bundlePage(t, {bundles: [{...A(), help}, B()]});
  await page.tick(() => page.locked().length === 3);
  const helpOf = element => page.ofClass(element, 'unlock-help');
  // Beside A's banner, once; none for B, whose listing has no help.
  const [banner] = helpOf(page.section('Bundle A'));
  assert.equal(helpOf(page.section('Bundle A')).length, 1);
  assert.deepEqual(helpOf(page.section('Bundle B')), []);
  const shown = (details, open) => {
    assert.equal(details.tagName, 'DETAILS');
    assert.equal(details.open, open);
    const [summary, list] = details.children;
    assert.equal(summary.tagName, 'SUMMARY');
    assert.equal(summary.textContent, 'How do I get this?');
    assert.equal(list.tagName, 'OL');
    return list.children.map(item => {
      assert.equal(item.tagName, 'LI');
      return item.children.map(part => {
        if (typeof part === 'string') return part;
        assert.equal(part.innerHTML, undefined);
        assert.equal(part.tagName, 'A');
        assert.deepEqual([part.target, part.rel], ['_blank', 'noopener noreferrer']);
        assert.equal(part.href, part.textContent);
        return {link: part.href};
      });
    });
  };
  const steps = [
    ['Sign in at ', {link: 'https://example.com/account'}, '. Then ', {link: 'https://example.com/files'}, ').'],
    ['Download your license file from your account page.'],
    // Markup and anything but https:// stay text.
    ['<b>Not</b> markup: <a href="http://x.test">x</a> & http://example.com']];
  assert.deepEqual(shown(banner, true), steps);
  // In the side panel, under its unlock target, for A's machine; not for B's.
  page.ofClass(page.card('wisp'), 'card-open')[0].onclick();
  const panel = page.$('inspector-unlock').children;
  assert.deepEqual(panel.map(e => e.className), ['unlock-zone unlock-panel', 'unlock-help']);
  assert.deepEqual(shown(panel[1], undefined), steps);
  page.ofClass(page.card('moss'), 'card-open')[0].onclick();
  assert.deepEqual(helpOf(page.$('inspector-unlock')), []);
  // Unlocked, its help goes with its banner.
  await page.unlock('Bundle A', A().file);
  assert.deepEqual(helpOf(page.section('Bundle A')), []);
});

test('help steps split into text and https links only', () => {
  assert.deepEqual(Bundles.helpParts('No links here.'), [{text: 'No links here.'}]);
  assert.deepEqual(Bundles.helpParts('https://example.com/a?b=c#d'), [{text: 'https://example.com/a?b=c#d', url: 'https://example.com/a?b=c#d'}]);
  assert.deepEqual(Bundles.helpParts('See (https://example.com/x/).'),
    [{text: 'See ('}, {text: 'https://example.com/x/', url: 'https://example.com/x/'}, {text: ').'}]);
  for (const step of ['javascript:alert(1)', 'http://example.com', 'https:// spaced', 'HTTPS://EXAMPLE.COM', 'ftp://example.com'])
    assert.deepEqual(Bundles.helpParts(step), [{text: step}], step);
  assert.equal(Bundles.validHelp(['ok']), true);
  for (const help of [[], [''], ['x'.repeat(301)], Array(9).fill('x'), [7], 'text', null, ['a' + String.fromCharCode(10) + 'b']])
    assert.equal(Bundles.validHelp(help), false, JSON.stringify(help));
});

test('a bundle with generated content unlocks from a folder, keeps what it made, and forgets it', async t => {
  const G = () => ({title: 'Bundle G', url: 'bundles/g.json', file: utf8.encode('the device key'), ids: ['wisp'],
    generated: {key: 'upgrade/key.bin', artwork: '<g id="wisp_panel" />'}});
  const store = memoryStore();
  const page = await bundlePage(t, {bundles: [G()], store});
  await page.tick(() => page.locked().length);
  const input = page.ofClass(page.section('Bundle G'), 'unlock-file')[0];
  assert.equal(input.webkitdirectory, true);
  const read = [];
  const entry = (path, text) => ({name: path.split('/').at(-1), webkitRelativePath: path, size: text.length,
    arrayBuffer: async () => { read.push(path); return utf8.encode(text).buffer; }});
  // The chosen folder: the unlock file and the artwork's source in other cases, and files never read.
  const folder = [entry('Copy/UPGRADE/Key.bin', 'the device key'), entry('Copy/Content/Art.txt', '<g id="wisp_panel" />'),
    entry('Copy/user/song.wav', 'never read')];
  await input.onchange({target: {files: folder, value: ''}});
  await page.tick(() => !page.locked().length);
  assert.deepEqual(page.locked(), []);
  assert.deepEqual(read.sort(), ['Copy/Content/Art.txt', 'Copy/UPGRADE/Key.bin']);
  assert.equal(page.lastKit().machines.find(m => m.id === 'wisp').artwork, '<g id="wisp_panel" />');
  assert.equal(store.map.size, 1);
  // Reloaded: the kept key and what was made open it without the folder.
  const again = await bundlePage(t, {bundles: [G()], store, stored: Object.fromEntries(page.storage)});
  await again.tick(() => again.lastKit()?.machines.some(m => m.id === 'wisp'));
  assert.equal(again.lastKit().machines.find(m => m.id === 'wisp').artwork, '<g id="wisp_panel" />');
  // Without what was made, the kept key alone leaves it locked and says to choose the folder again.
  const lost = await bundlePage(t, {bundles: [G()], store: memoryStore(), stored: Object.fromEntries(page.storage)});
  await lost.tick(() => lost.result());
  assert.match(lost.result(), /no longer has what was made for Bundle G/);
  assert.deepEqual(lost.locked(), ['WISP']);
  // The unlock file alone, dropped, opens the bundle but does not make the content.
  await lost.drop(lost.ofClass(lost.section('Bundle G'), 'unlock-banner')[0], utf8.encode('the device key'));
  await lost.tick(() => /Choose the folder/.test(lost.result()));
  assert.match(lost.result(), /Choose the folder that holds upgrade\/key\.bin/);
  // Forget unlock removes the key and what was made.
  again.forget('Bundle G');
  await again.tick(() => !store.map.size);
  assert.equal(store.map.size, 0);
});

test('a bundle sealed to two builds unlocks from either, and names the version of one it does not accept', async t => {
  const G = () => ({title: 'Bundle G', url: 'bundles/g.json', file: utf8.encode('the device key'),
    others: [utf8.encode('another build of the key')], ids: ['wisp'],
    generated: {key: 'upgrade/key.bin', version: 'upgrade/key.version', artwork: '<g id="wisp_panel" />'}});
  const folder = (key, version) => [['Copy/upgrade/key.bin', key], ['Copy/content/art.txt', '<g id="wisp_panel" />'],
    ...(version === undefined ? [] : [['Copy/upgrade/key.version', version]])].map(([path, text]) =>
    ({name: path.split('/').at(-1), webkitRelativePath: path, size: text.length, arrayBuffer: async () => utf8.encode(text).buffer}));
  const choose = (page, files) => page.ofClass(page.section('Bundle G'), 'unlock-file')[0].onchange({target: {files, value: ''}});
  for (const key of ['the device key', 'another build of the key']) {
    const page = await bundlePage(t, {bundles: [G()], store: memoryStore()});
    await page.tick(() => page.locked().length);
    await choose(page, folder(key));
    await page.tick(() => !page.locked().length);
    assert.equal(page.lastKit().machines.find(m => m.id === 'wisp').artwork, '<g id="wisp_panel" />');
  }
  const page = await bundlePage(t, {bundles: [G()], store: memoryStore()});
  await page.tick(() => page.locked().length);
  await choose(page, folder('a third build', '9.9.9+0@abc\n'));
  await page.tick(() => /support yet/.test(page.result()));
  const need = 'These machines accept Bundle G file. If the device runs another version, update it, copy the folder ' +
    'over again and choose it here; if not, please report it.';
  assert.equal(page.result(), 'The key.bin in this folder is not one these machines support yet (version 9.9.9+0@abc). ' +
    need);
  await choose(page, folder('a third build'));
  await page.tick(() => /support yet\. /.test(page.result()));
  assert.equal(page.result(), 'The key.bin in this folder is not one these machines support yet. ' + need);
  assert.deepEqual(page.locked(), ['WISP']);
  // A single file that unlocks nothing is still only the wrong file.
  await page.drop(page.ofClass(page.section('Bundle G'), 'unlock-banner')[0], utf8.encode('a third build'));
  await page.tick(() => page.result() === 'This file does not unlock these machines.');
});

test('Forget unlock removes only made parts no other kept unlock uses, opened this visit or not', async t => {
  // G and H, sealed with different salts, make the same artwork: one part, used by both.
  const art = '<g id="shared_panel" />';
  const G = () => ({title: 'Bundle G', url: 'bundles/g.json', file: utf8.encode('the device key'), ids: ['wisp'],
    generated: {key: 'upgrade/key.bin', artwork: art}});
  const H = () => ({title: 'Bundle H', url: 'bundles/h.json', file: utf8.encode('the device key'), ids: ['glint'],
    salt: new Uint8Array(32).fill(9), generated: {key: 'upgrade/key.bin', artwork: art}});
  const folder = () => [['Copy/upgrade/key.bin', 'the device key'], ['Copy/content/art.txt', art]].map(([path, text]) =>
    ({name: path.split('/').at(-1), webkitRelativePath: path, size: text.length, arrayBuffer: async () => utf8.encode(text).buffer}));
  const choose = (page, title) => page.ofClass(page.section(title), 'unlock-file')[0].onchange({target: {files: folder(), value: ''}});
  const store = memoryStore();
  const page = await bundlePage(t, {bundles: [G(), H()], store});
  await page.tick(() => page.locked().length === 2);
  await choose(page, 'Bundle G');
  await page.tick(() => page.locked().length === 1);
  await choose(page, 'Bundle H');
  await page.tick(() => !page.locked().length);
  assert.equal(store.map.size, 1);
  // Next visit H is not opened (not listed this time): forgetting G keeps the part H's kept unlock uses.
  const next = await bundlePage(t, {bundles: [G()], store, stored: Object.fromEntries(page.storage)});
  await next.tick(() => next.lastKit()?.machines.some(m => m.id === 'wisp'));
  await next.forget('Bundle G');
  assert.equal(store.map.size, 1);
  const later = await bundlePage(t, {bundles: [H()], store, stored: Object.fromEntries(next.storage)});
  await later.tick(() => later.lastKit()?.machines.some(m => m.id === 'glint'));
  assert.equal(later.lastKit().machines.find(m => m.id === 'glint').artwork, art);
  // Forgetting H too leaves nothing.
  await later.forget('Bundle H');
  assert.equal(store.map.size, 0);
});

test('Forget unlock while another unlock is keeping the same part leaves the part', async t => {
  const art = '<g id="shared_panel" />';
  const G = () => ({title: 'Bundle G', url: 'bundles/g.json', file: utf8.encode('the device key'), ids: ['wisp'],
    generated: {key: 'upgrade/key.bin', artwork: art}});
  const H = () => ({title: 'Bundle H', url: 'bundles/h.json', file: utf8.encode('the device key'), ids: ['glint'],
    salt: new Uint8Array(32).fill(9), generated: {key: 'upgrade/key.bin', artwork: art}});
  const folder = () => [['Copy/upgrade/key.bin', 'the device key'], ['Copy/content/art.txt', art]].map(([path, text]) =>
    ({name: path.split('/').at(-1), webkitRelativePath: path, size: text.length, arrayBuffer: async () => utf8.encode(text).buffer}));
  const choose = (page, title) => page.ofClass(page.section(title), 'unlock-file')[0].onchange({target: {files: folder(), value: ''}});
  const store = memoryStore();
  const page = await bundlePage(t, {bundles: [G(), H()], store});
  await page.tick(() => page.locked().length === 2);
  await choose(page, 'Bundle G');
  await page.tick(() => page.locked().length === 1);
  // H's parts are kept but its key not yet (held at opening the kit) when G is forgotten.
  page.gates.open = true;
  choose(page, 'Bundle H');
  await page.tick(() => page.held.open);
  const forgetting = page.forget('Bundle G');
  page.held.open();
  await forgetting;
  await page.tick(() => page.kept().length === 1 && page.locked().length === 1);
  assert.deepEqual(page.locked(), ['WISP']);
  assert.equal(store.map.size, 1);
});

// Two generated-content bundles making one artwork each; the folder that makes `art`.
const genBundle = (title, id, {salt = new Uint8Array(32).fill(7), art = '<g id="shared_panel" />'} = {}) => ({title,
  url: `bundles/${id}.json`, file: utf8.encode('the device key'), ids: [id], salt, generated: {key: 'upgrade/key.bin', artwork: art}});
const artFolder = (art = '<g id="shared_panel" />') => [['Copy/upgrade/key.bin', 'the device key'], ['Copy/content/art.txt', art]]
  .map(([path, text]) => ({name: path.split('/').at(-1), webkitRelativePath: path, size: text.length, arrayBuffer: async () => utf8.encode(text).buffer}));
const chooseFolder = (page, title, art) => page.ofClass(page.section(title), 'unlock-file')[0].onchange({target: {files: artFolder(art), value: ''}});
const partLists = page => JSON.parse(page.storage.get('opxy-site-bundle-parts') ?? '{}');

test('an unlock whose part list cannot be stored works until reload and is not kept', async t => {
  const store = memoryStore();
  const page = await bundlePage(t, {bundles: [genBundle('Bundle G', 'wisp')], store});
  await page.tick(() => page.locked().length);
  const set = page.storage.set.bind(page.storage);
  page.storage.set = (key, value) => { if (key === 'opxy-site-bundle-parts') throw new Error('QuotaExceededError'); return set(key, value); };
  await chooseFolder(page, 'Bundle G');
  await page.tick(() => !page.locked().length);
  assert.deepEqual(page.kept(), []);
  assert.match(page.result(), /could not keep the unlock, so it lasts until this page is reloaded: then choose the folder again/);
});

test('bundles sharing a salt keep their own part lists', async t => {
  const store = memoryStore();
  const page = await bundlePage(t, {bundles: [genBundle('Bundle G', 'wisp', {art: '<g id="one" />'}),
    genBundle('Bundle H', 'glint', {art: '<g id="two" />'})], store});
  await page.tick(() => page.locked().length === 2);
  await chooseFolder(page, 'Bundle G', '<g id="one" />');
  await page.tick(() => page.locked().length === 1);
  await chooseFolder(page, 'Bundle H', '<g id="two" />');
  await page.tick(() => !page.locked().length);
  const lists = Object.values(partLists(page));
  assert.equal(lists.length, 2);
  assert.deepEqual(new Set(lists.flatMap(e => e.parts)), new Set(store.map.keys()));
  assert.equal(store.map.size, 2);
});

test('Forget unlock during the same bundle’s unlock wins: no key, list or part is left', async t => {
  const store = memoryStore();
  const page = await bundlePage(t, {bundles: [genBundle('Bundle G', 'wisp')], store});
  await page.tick(() => page.locked().length);
  // The folder input as first shown: its choice can arrive after the bundle is unlocked and showing Forget.
  const input = page.ofClass(page.section('Bundle G'), 'unlock-file')[0];
  await chooseFolder(page, 'Bundle G');
  await page.tick(() => !page.locked().length);
  // Unlocked again (its key kept again at the end), and forgotten meanwhile.
  page.gates.open = true;
  input.onchange({target: {files: artFolder(), value: ''}});
  await page.tick(() => page.held.open);
  const forgetting = page.forget('Bundle G');
  page.held.open();
  await forgetting;
  await page.tick(() => page.locked().length);
  assert.deepEqual(page.kept(), []);
  assert.deepEqual(partLists(page), {});
  assert.equal(store.map.size, 0);
  assert.deepEqual(page.locked(), ['WISP']);
});

test('a visit drops part lists whose key is gone, once old, and parts no list names', async t => {
  const store = memoryStore(new Map([['a'.repeat(64), 'old'], ['b'.repeat(64), 'recent'], ['c'.repeat(64), 'unlisted']]));
  const lists = {['1'.repeat(64)]: {salt: 'gone', parts: ['a'.repeat(64)], time: 0},
    ['2'.repeat(64)]: {salt: 'pending', parts: ['b'.repeat(64)], time: Date.now()}};
  const page = await bundlePage(t, {bundles: [genBundle('Bundle G', 'wisp')], store,
    stored: {'opxy-site-bundle-parts': JSON.stringify(lists)}});
  await page.tick(() => page.locked().length);
  await page.tick(() => store.map.size === 1);
  assert.deepEqual([...store.map.keys()], ['b'.repeat(64)]);
  assert.deepEqual(Object.keys(partLists(page)), ['2'.repeat(64)]);
});

test('parts another tab keeps while this visit is pruning stay: the lists are read as the parts are dropped', async t => {
  const store = memoryStore(new Map([['a'.repeat(64), 'unlisted']]));
  const opening = Promise.withResolvers(), retain = store.retain;
  let pruned = false;
  // The store opens slowly; meanwhile another tab writes its list, then its part.
  store.retain = async keep => { await opening.promise; await retain(keep); pruned = true; };
  const page = await bundlePage(t, {bundles: [genBundle('Bundle G', 'wisp')], store});
  await page.tick(() => page.locked().length);
  page.storage.set('opxy-site-bundle-parts', JSON.stringify({['3'.repeat(64)]: {salt: 'other', parts: ['b'.repeat(64)], time: Date.now()}}));
  store.map.set('b'.repeat(64), 'other tab');
  opening.resolve();
  await page.tick(() => pruned);
  assert.deepEqual([...store.map.keys()], ['b'.repeat(64)]);
});

// The memory bar's link, in KiB: each selected machine's own share, then shared code, against the profile's module
// memory; a selection that does not fit fails with its sizes, as core.linkKit's capacity error carries them.
const KIB = 1024;
function memoryLink(own, shared) {
  const profile = {reserved_bytes: 2112 * KIB, table_bytes: 64 * KIB, experimental_memory: {}};
  return {profile, own, core: {
    moduleBytes: p => p.reserved_bytes - p.table_bytes, offersExpandedMemory: () => true,
    memoryKit: (kit, expanded) => expanded ? {...kit, profile: {...kit.profile, reserved_bytes: 4096 * KIB}} : kit,
    linkKit: (memory, selection) => {
      const segments = [...selection.map(id => ({owner: id, size: own[id] * KIB})), {owner: null, size: shared.kib * KIB}];
      const allocated = segments.reduce((n, s) => n + s.size, 0), limit = memory.profile.reserved_bytes - memory.profile.table_bytes - (shared.reserved ?? 0) * KIB;
      if (allocated > limit) throw Object.assign(new Error(`These machines need more than the ${limit / KIB} KiB available`),
        {capacity: true, segments, sizes: {allocated, limit, over: allocated - limit}});
      return {segments, numbers: {}, sizes: {allocated, limit, available: limit - allocated, initialized: allocated, bss: 0}};
    }}};
}
const machinesOf = ids => ids.map(id => ({id, prefix: id, kind: 'synth', name: id[0].toUpperCase() + id.slice(1), description: '',
  origin: 'personal'}));

async function memoryPage(t, own, shared) {
  const memory = memoryLink(own, shared);
  const page = await bundlePage(t, {others: machinesOf(Object.keys(own).filter(id => id !== 'probe')), memory});
  page.steps[1].onclick();
  await page.tick();
  // Standard memory, as a saved selection keeps it; the larger one is offered.
  page.$('expanded-memory').checked = false; page.$('expanded-memory').onchange();
  const choose = (id, on = true) => { const check = page.ofClass(page.card(id), 'card-check')[0]; check.checked = on; check.onchange(); };
  const fixes = () => page.ofClass(page.$('capacity-fixes'), 'capacity-fix').map(b => b.textContent);
  const fix = text => page.ofClass(page.$('capacity-fixes'), 'capacity-fix').find(b => b.textContent.startsWith(text)).onclick();
  const note = () => page.ofClass(page.$('capacity-fixes'), 'capacity-fixes-note').map(p => p.textContent);
  const map = () => page.$('memory-map').children.map(c => [c.className, c.style.width, c.style.left ?? null, c.title]);
  return {...page, choose, fixes, fix, note, map};
}

test('a selection that fits draws the memory bar as before: each machine, Shared, Available and System', async t => {
  const page = await memoryPage(t, {probe: 900, alpha: 600}, {kib: 100});
  page.choose('probe'); page.choose('alpha');
  assert.equal(page.$('room-value').textContent, '1600.0 KiB of 2048.0 KiB used');
  // Widths of the whole reserved memory, 2112 KiB, as before.
  const width = kib => kib / 2112 * 100 + '%';
  assert.deepEqual(page.map(), [['memory-segment', width(900), null, 'Probe: 900.0 KiB'], ['memory-segment', width(600), null, 'Alpha: 600.0 KiB'],
    ['memory-segment', width(100), null, 'Shared: 100.0 KiB'], ['memory-segment', width(448), null, 'Available: 448.0 KiB'],
    ['memory-segment', width(64), null, 'System: 64.0 KiB']]);
  assert.equal(page.$('memory-map')['aria-label'],
    'Probe: 900.0 KiB, Alpha: 600.0 KiB, Shared: 100.0 KiB, Available: 448.0 KiB, System: 64.0 KiB');
  assert.equal(page.$('capacity-fixes').hidden, true);
  assert.deepEqual(page.$('capacity-fixes').children, []);
  assert.equal(page.$('selection-capacity').dataset.over, 'false');
  assert.equal(page.$('selection-warning').textContent, '');
});

test('the bar counts reserved extension space as System even when the module alone fits', async t => {
  const page = await memoryPage(t, {probe: 1900, alpha: 74}, {kib: 0, reserved: 76});
  page.choose('probe');
  page.choose('alpha', false);
  assert.equal(page.$('room-value').textContent, '1900.0 KiB of 1972.0 KiB used');
  assert.equal(page.map().at(-1)[3], 'System: 140.0 KiB');
  page.choose('alpha');
  assert.match(page.$('room-value').textContent, /1974.0 KiB of 1972.0 KiB .*2.0 KiB over/);
  assert.match(page.$('capacity-foot').textContent, /^1972.0 KiB for machines/);
  assert.equal(page.$('selection-capacity').dataset.over, 'true');
});

test('a selection over the limit keeps the bar, scaled to its total, with the limit marked and the overflow hatched', async t => {
  // 1000 + 600 + 300 + 20 + 160 shared = 2080 KiB, 32 KiB over 2048.
  const page = await memoryPage(t, {probe: 1000, alpha: 600, beta: 300, gamma: 20}, {kib: 160});
  for (const id of ['probe', 'alpha', 'beta', 'gamma']) page.choose(id);
  assert.equal(page.$('room-value').textContent, '2080.0 KiB of 2048.0 KiB · 32.0 KiB over (102%)');
  assert.equal(page.$('selection-capacity').dataset.over, 'true');
  // Scaled to what it needs plus System (2144 KiB): no Available; the limit at 2048 KiB, the 32 KiB past it hatched.
  const width = kib => kib / 2144 * 100 + '%';
  assert.deepEqual(page.map(), [['memory-segment', width(1000), null, 'Probe: 1000.0 KiB'],
    ['memory-segment', width(600), null, 'Alpha: 600.0 KiB'], ['memory-segment', width(300), null, 'Beta: 300.0 KiB'],
    ['memory-segment', width(20), null, 'Gamma: 20.0 KiB'], ['memory-segment', width(160), null, 'Shared: 160.0 KiB'],
    ['memory-segment', width(64), null, 'System: 64.0 KiB'], ['memory-overflow', width(32), width(2048), 'Over by 32.0 KiB'],
    ['memory-limit', undefined, width(2048), undefined]]);
  assert.equal(page.$('memory-legend').children.at(-1).textContent, 'Over by 32.0 KiB');
  assert.equal(page.$('memory-map')['aria-label'], 'Probe: 1000.0 KiB, Alpha: 600.0 KiB, Beta: 300.0 KiB, Gamma: 20.0 KiB, ' +
    'Shared: 160.0 KiB, System: 64.0 KiB; over by 32.0 KiB past the 2048.0 KiB limit');
  // Said beside the bar, not at the top; announced once. The expanded-memory button below stands in for the
  // "Turn on …" hint, so the warning does not repeat it.
  assert.equal(page.$('selection-warning').textContent, 'These machines need more than the 2048 KiB available.');
  assert.equal(page.$('extension-memory').textContent, 'These machines need more than the 2048 KiB available.');
  assert.equal(page.$('status').textContent, '');
  assert.match(page.$('selection-announcement').textContent, /does not fit/);
  // Machines that close the gap alone, largest first, at most three (Gamma frees too little), then the larger memory.
  assert.equal(page.$('capacity-fixes').hidden, false);
  assert.deepEqual(page.fixes(), ['Remove Probe (−1000.0 KiB)', 'Remove Alpha (−600.0 KiB)', 'Remove Beta (−300.0 KiB)',
    'Use expanded memory (4 MiB, experimental)']);
  assert.deepEqual(page.note(), []);
  // A button acts: Beta goes, the selection fits, and the bar is the fitting one again.
  page.fix('Remove Beta');
  assert.equal(page.$('selection-count').textContent, '3 selected');
  assert.equal(page.ofClass(page.card('beta'), 'card-check')[0].checked, false);
  assert.equal(page.$('room-value').textContent, '1780.0 KiB of 2048.0 KiB used');
  assert.equal(page.$('capacity-fixes').hidden, true);
  assert.equal(page.$('selection-warning').textContent, '');
  assert.equal(page.$('selection-announcement').textContent, 'Removed Beta. The selection fits now.');
  // Focus goes to the memory heading, not the bar (whose focus opens its breakdown).
  assert.equal(focused, page.$('room-value'));
});

test('when no single machine closes the gap, the bar says a combination is needed and offers the larger memory', async t => {
  // 100 + 150 + 70 + 1900 shared = 2220 KiB, 172 KiB over: no machine alone frees that much.
  const shared = {kib: 1900};
  const page = await memoryPage(t, {probe: 100, beta: 150, gamma: 70}, shared);
  for (const id of ['probe', 'beta', 'gamma']) page.choose(id);
  assert.equal(page.$('room-value').textContent, '2220.0 KiB of 2048.0 KiB · 172.0 KiB over (108%)');
  assert.deepEqual(page.fixes(), ['Use expanded memory (4 MiB, experimental)']);
  assert.deepEqual(page.note(), ['No single machine frees enough: remove two or more.']);
  // The larger memory's button turns it on, and the selection fits it.
  page.fix('Use expanded memory');
  assert.equal(page.$('expanded-memory').checked, true);
  assert.equal(page.$('room-value').textContent, '2220.0 KiB of 4032.0 KiB used');
  assert.equal(page.$('capacity-fixes').hidden, true);
  assert.equal(page.$('selection-announcement').textContent, 'Turned on 4 MiB experimental memory. The selection fits now.');
  // With it on, nothing to turn on; a selection over the larger memory too offers machines alone.
  shared.kib = 3900;
  page.choose('gamma', false);
  assert.equal(page.$('room-value').textContent, '4150.0 KiB of 4032.0 KiB · 118.0 KiB over (103%)');
  assert.deepEqual(page.fixes(), ['Remove Beta (−150.0 KiB)']);
  assert.deepEqual(page.note(), []);
});

test('a machine is offered only when the selection without it links: its own size is not enough alone', async t => {
  // Removing Alpha frees its 400 KiB, but here leaves 300 KiB more shared code: the link is tried, and it is not offered.
  const shared = {kib: 1700};
  const memory = memoryLink({probe: 100, alpha: 400}, shared), link = memory.core.linkKit;
  memory.core.linkKit = (kit, selection) => link(kit, selection.includes('alpha') ? selection : [...selection, 'extra']);
  memory.own.extra = 700;
  const page = await bundlePage(t, {others: machinesOf(['alpha']), memory});
  page.steps[1].onclick();
  await page.tick();
  page.$('expanded-memory').checked = false; page.$('expanded-memory').onchange();
  for (const id of ['probe', 'alpha']) { const check = page.ofClass(page.card(id), 'card-check')[0]; check.checked = true; check.onchange(); }
  assert.equal(page.$('room-value').textContent, '2200.0 KiB of 2048.0 KiB · 152.0 KiB over (107%)');
  assert.deepEqual(page.ofClass(page.$('capacity-fixes'), 'capacity-fix').map(b => b.textContent), ['Use expanded memory (4 MiB, experimental)']);
  assert.deepEqual(page.ofClass(page.$('capacity-fixes'), 'capacity-fixes-note').map(p => p.textContent),
    ['No single machine frees enough: remove two or more.']);
});

test('a machine smaller than the gap is offered when its removal frees shared code only it needs, by what it frees', async t => {
  // Alpha's own 50 KiB is less than the 202 KiB over, but only Alpha needs a 200 KiB service: without it, 2000 KiB.
  const memory = memoryLink({probe: 100, alpha: 50}, {kib: 1900}), link = memory.core.linkKit;
  memory.core.linkKit = (kit, selection) => link(kit, selection.includes('alpha') ? [...selection, 'service'] : selection);
  memory.own.service = 200;
  const page = await bundlePage(t, {others: machinesOf(['alpha']), memory});
  page.steps[1].onclick();
  await page.tick();
  page.$('expanded-memory').checked = false; page.$('expanded-memory').onchange();
  for (const id of ['probe', 'alpha']) { const check = page.ofClass(page.card(id), 'card-check')[0]; check.checked = true; check.onchange(); }
  assert.equal(page.$('room-value').textContent, '2250.0 KiB of 2048.0 KiB · 202.0 KiB over (110%)');
  assert.deepEqual(page.ofClass(page.$('capacity-fixes'), 'capacity-fix').map(b => b.textContent),
    ['Remove Alpha (−250.0 KiB)', 'Use expanded memory (4 MiB, experimental)']);
});

test('a selection only just over says so in bytes and never reads as 100%', async t => {
  // 1000 + 1000 + 48 KiB and 100 bytes of shared code: 100 bytes over.
  const page = await memoryPage(t, {probe: 1000, alpha: 1000}, {kib: 48 + 100 / 1024});
  page.choose('probe'); page.choose('alpha');
  assert.equal(page.$('room-value').textContent, '2048.1 KiB of 2048.0 KiB · 100 bytes over (101%)');
  assert.match(page.$('memory-map')['aria-label'], /; over by 100 bytes past the 2048\.0 KiB limit$/);
});
