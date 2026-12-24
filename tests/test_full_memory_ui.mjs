import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import * as Core from '../builder/core.mjs';
import {createBuilder} from '../builder/app.mjs';

const MODULE_BASE = 0x82400000;
const POOL_END = 0x8ffff000;
const GUARANTEE = 21 * 1024 ** 2;
const MAX_RESERVED = (POOL_END - MODULE_BASE - GUARANTEE) & ~0x3fff;

class Element {
  hidden = false; disabled = false; checked = false; value = ''; textContent = ''; className = '';
  dataset = {}; children = []; listeners = {}; attributes = {};
  style = {setProperty() {}};
  classList = {add() {}, remove() {}, toggle() {}};
  setAttribute(k, v) { this.attributes[k] = String(v); this[k] = v; }
  getAttribute(k) { return this.attributes[k]; }
  removeAttribute(k) { delete this.attributes[k]; delete this[k]; }
  append(...nodes) { this.children.push(...nodes); }
  replaceChildren(...nodes) { this.children = [...nodes]; }
  addEventListener(type, handler) { this.listeners[type] = handler; }
  showModal() { this.open = true; }
  close() { this.open = false; this.listeners.close?.(); }
  focus() {}
  get parentElement() { return new Element(); }
  cloneNode() { return new Element(); }
  querySelector() { return new Element(); }
  querySelectorAll() { return []; }
  closest() { return null; }
  reportValidity() { return true; }
}

test('full memory is the default when available, uses a dynamic pool and a fixed boot limit, mutually exclusive with expanded, persists, builds, recovers and restores layouts', async t => {
  const html = readFileSync(new URL('../builder/index.html', import.meta.url), 'utf8');
  assert.ok(html.includes('id="full-memory-option"'));
  assert.ok(html.includes('id="full-memory"'));
  const elements = new Map([...html.matchAll(/\bid="([^"]+)"/g)].map(([, id]) => [id, new Element()]));
  elements.set('kit-data', new Element());
  const $ = id => { assert.ok(elements.has(id), id); return elements.get(id); };
  const steps = [1, 2, 3, 4].map(step => Object.assign(new Element(), {dataset: {step: String(step)}}));
  const pages = steps.map(el => Object.assign(new Element(), {dataset: {page: el.dataset.step}}));
  const titles = ['input-title', 'machines-title', 'extensions-title', 'download-title'];
  const savedBrowserState = new Map();
  const location = {hash: '#preview/settings', origin: 'http://localhost', pathname: '/', search: ''};

  const baseKit = {
    version: '2.0.0',
    notices: 'notices',
    profile: {
      id: 'opxy-1.2.1',
      stock_sha256: '0'.repeat(64),
      reserved_bytes: 2 * 1024 ** 2,
      table_bytes: 16 * 1024,
      experimental_memory: {reserved_bytes: 3936 * 1024},
    },
    fullMemory: {
      stock_sha256: '0'.repeat(64),
      module_base: MODULE_BASE,
      pool_align: 0x10000,
      pool_end: POOL_END,
      guarantee_bytes: GUARANTEE,
      reserved_bytes: MAX_RESERVED,
    },
    stockCatalog: '',
    machines: [{id: 'probe', name: 'probe', kind: 'synth', title: 'Probe'}],
    extensions: [],
  };

  const globals = {
    document: {
      getElementById: $,
      createElement: () => new Element(),
      addEventListener() {},
      querySelectorAll: selector => ({'[data-page]': pages, '.steps button': steps, '[data-step]': steps,
        'input[name="graphics"]': []}[selector] ?? []),
      querySelector: selector => {
        const step = /data-step="(\d)"/.exec(selector);
        if (step) return steps[Number(step[1]) - 1];
        if (selector === '.memory-bar') return new Element();
        const page = /data-page="(\d)"/.exec(selector);
        assert.ok(page, selector);
        return selector.endsWith(' h1') ? $(titles[Number(page[1]) - 1]) : pages[Number(page[1]) - 1];
      },
    },
    window: {addEventListener() {}},
    location,
    history: {replaceState() { location.hash = ''; }},
    localStorage: {
      getItem: key => savedBrowserState.get(key) ?? null,
      setItem: (key, value) => savedBrowserState.set(key, value),
    },
    sessionStorage: {getItem: () => null, setItem() {}},
    matchMedia: () => ({matches: true}),
    requestAnimationFrame: () => 1,
    cancelAnimationFrame() {},
  };
  for (const [key, value] of Object.entries(globals)) {
    const previous = Object.getOwnPropertyDescriptor(globalThis, key);
    Object.defineProperty(globalThis, key, {value, configurable: true});
    t.after(() => previous ? Object.defineProperty(globalThis, key, previous) : delete globalThis[key]);
  }

  let wizardOptions, linkError = null, recoverResult = null;
  const linkedKits = [], patchedKits = [];
  const fakeCore = {
    ...Core,
    openKit: async data => ({
      ...data,
      objects: [],
      extensions: data.extensions ?? [],
      machines: data.machines.map(m => ({controls: [], identity: {}, ...m})),
    }),
    chosenByDefault: () => true,
    decode64: () => new Uint8Array(),
    moduleBytes: profile => profile.reserved_bytes - (profile.table_bytes ?? 0),
    offersExpandedMemory: profile => profile.experimental_memory !== undefined,
    offersFullMemory: kit => Boolean(kit?.fullMemory),
    memoryKit: (kit, expanded) => expanded
      ? {...kit, profile: {...kit.profile, reserved_bytes: kit.profile.experimental_memory.reserved_bytes}}
      : kit,
    fullMemoryKit: kit => ({
      ...kit,
      profile: {
        ...kit.profile,
        stock_bytes: 2373352,
        module_base: kit.fullMemory.module_base,
        reserved_bytes: kit.fullMemory.reserved_bytes,
        table_bytes: 0,
        full_memory: {
          pool_align: kit.fullMemory.pool_align,
          pool_end: kit.fullMemory.pool_end,
          guarantee_bytes: kit.fullMemory.guarantee_bytes,
        },
      },
    }),
    graphicsKit: kit => kit,
    buildAssets: async () => ({}),
    zipFiles: () => new Uint8Array([1, 2, 3]),
    sha256: async () => 'a'.repeat(64),
    recoverFirmware: async () => recoverResult ?? ({stock: Uint8Array.of(1)}),
    linkKit: kit => {
      linkedKits.push(kit);
      if (linkError && !(linkError.fullOnly && kit.profile.full_memory)) throw linkError;
      const limit = kit.profile.reserved_bytes - (kit.profile.table_bytes ?? 0);
      return {
        segments: [{owner: 'probe', group: 'text', size: 128 * 1024}, {owner: 'probe', group: 'bss', size: 128 * 1024}],
        module: new Uint8Array(128 * 1024),
        services: new Set(),
        numbers: {probe: {engine: 34, page: 82}},
        extensions: [],
        sizes: {allocated: 256 * 1024, available: limit - 256 * 1024, initialized: 128 * 1024, bss: 128 * 1024, limit},
      };
    },
    patchFirmware: async kit => {
      patchedKits.push(kit);
      return Uint8Array.of(1, 2, 3);
    },
  };
  const wizard = {
    invalidate() {}, navigate() {}, previewLink: () => false,
    clearSourceBackup() {}, setFirmwareState() {}, supportsQuickInstall: () => false,
  };
  const builder = await createBuilder({
    core: fakeCore,
    wizardApi: {createWizard: options => { wizardOptions = options; return wizard; }},
    visuals: {
      reveal() {}, icon: () => new Element(), bundle: () => new Element(),
      graphicsExamples: () => ({elements: [], setGraphics() {}}),
    },
    supportsBrowser: () => true,
  });

  await builder.loadCollection(baseKit);
  // Acknowledge + load stock OS so builds can run.
  $('risk-acknowledgement').checked = true;
  $('risk-form').onsubmit({preventDefault() {}});
  assert.equal(await wizardOptions.onFirmware({name: 'os.ldr', size: 1, arrayBuffer: async () => new Uint8Array([1]).buffer}), true);

  const expandedInput = $('expanded-memory');
  const fullInput = $('full-memory');
  assert.equal($('full-memory-option').hidden, false);
  // One warning covers both options; the note describes full memory alone. Both are tied to their checkboxes.
  assert.equal($('full-memory-note').hidden, false);
  assert.equal($('memory-warning').hidden, false);
  assert.match(html, /id="expanded-memory" type="checkbox" aria-describedby="memory-warning"/);
  assert.match(html, /id="full-memory" type="checkbox" aria-describedby="full-memory-note memory-warning"/);
  assert.equal(fullInput.disabled, false);
  // A fresh selection uses shared RAM. The boot budget excludes the stock OS.
  assert.equal($('full-memory-size').textContent, '220 MiB');
  assert.match($('full-memory-note').textContent, /OS uses 2[.]26 MiB of the 8 MiB boot file/);
  assert.match($('full-memory-note').textContent, /5[.]74 MiB for machine code, graphics, extensions and loader data/);
  assert.match($('full-memory-note').textContent, /Sampler and Multisampler share up to 198[.]75 MiB.*21 MiB OS reserve/);
  assert.ok($('capacity-details').children.some(e => e.textContent === '5.61 MiB'));
  assert.equal(fullInput.checked, true);
  assert.equal(expandedInput.checked, false);
  assert.ok(linkedKits.at(-1).profile.full_memory);
  assert.equal($('room-value').textContent, 'os.ldr 2.39 MiB / 8 MiB');
  assert.equal($('memory-map').children[0].style.width, '1.5625%'); // 128 KiB of code / 8 MiB
  assert.match($('memory-map').getAttribute('aria-label'), /Stock OS/);
  assert.equal($('capacity-details').children.at(-1).textContent, '198.75 MiB');
  assert.match($('capacity-foot').textContent, /^219\.75 MiB of RAM left for samples and the OS \(21 MiB kept for the OS\)/);
  assert.deepEqual($('build-selection').children.slice(-4, -2).map(e => e.textContent), ['Memory', 'Shared RAM, 220 MiB (experimental)']);

  // A boot limit failure blocks all build buttons even if machine RAM fits.
  linkError = new Error('os.ldr exceeds the 8 MiB boot limit.');
  for (const input of [expandedInput, fullInput]) {
    input.checked = true; input.onchange();
    assert.match($('selection-warning').textContent, /8 MiB boot limit/);
    assert.doesNotMatch($('full-memory-note').textContent, /198[.]75 MiB/);
    for (const id of ['build', 'expert-build', 'expert-run']) assert.equal($(id).disabled, true);
  }
  linkError = null;
  fullInput.onchange();
  assert.equal($('build').disabled, false);

  await $('build').onclick();
  assert.ok(patchedKits.at(-1).profile.full_memory);
  const files = wizardOptions.getFiles();
  const buildJson = JSON.parse(new TextDecoder().decode(files['build.json']));
  const fullLayout = JSON.parse(new TextDecoder().decode(files['layout.json']));
  assert.equal(buildJson.memory, 'full');
  assert.equal(buildJson.pool_base, MODULE_BASE + 256 * 1024);
  assert.equal(buildJson.pool_bytes, POOL_END - (MODULE_BASE + 256 * 1024));
  assert.equal(fullLayout.memory, 'full');
  assert.equal(fullLayout.reserved_bytes, undefined);
  assert.match($('download-summary').textContent, /Shared RAM, 220 MiB \(experimental\)$/);

  // Persists across collection reloads.
  await builder.loadCollection(baseKit);
  assert.equal(fullInput.checked, true);
  assert.equal(expandedInput.checked, false);

  // Turning on expanded memory unchecks full memory.
  expandedInput.checked = true; expandedInput.onchange();
  assert.equal(expandedInput.checked, true);
  assert.equal(fullInput.checked, false);

  // Over-limit hint on expanded points to Full Memory when only Full Memory fits.
  linkError = Object.assign(new Error('Over limit'), {capacity: true, fullOnly: true});
  expandedInput.onchange();
  linkError = null;
  assert.match($('extension-memory').textContent, /Turn on “Use shared RAM \(220 MiB\)” \(experimental\) to make room\./);

  // Recovering a full-memory OS selects full memory and announces it.
  recoverResult = {stock: Uint8Array.of(1), selected: ['probe'], extensions: [], memory: 'full'};
  await $('firmware').onchange({target: {files: [{name: 'os.ldr', size: 1, arrayBuffer: async () => new Uint8Array([1]).buffer}]}});
  assert.equal(fullInput.checked, true);
  assert.equal(expandedInput.checked, false);
  assert.match($('firmware-result').textContent, /uses shared RAM \(220 MiB, experimental\), now turned on/);

  // Restoring a standard layout turns full memory off; restoring fullLayout turns it back on.
  const restoreLayout = async value => $('restore').onchange({target: {files: [{
    size: 1, arrayBuffer: async () => new TextEncoder().encode(JSON.stringify(value)).buffer,
  }]}});
  await restoreLayout({...fullLayout, memory: undefined});
  assert.equal(fullInput.checked, false);
  assert.equal(expandedInput.checked, false);
  assert.match($('status').textContent, /It uses standard memory, so shared RAM is turned off\./);

  await restoreLayout(fullLayout);
  assert.equal(fullInput.checked, true);
  assert.equal(expandedInput.checked, false);
  assert.match($('status').textContent, /It uses shared RAM \(220 MiB, experimental\), now turned on\./);

  // Both current and older saved selections override the new default.
  const selectionKey = 'open-xy-selection';
  const saved = JSON.parse(savedBrowserState.get(selectionKey));
  for (const [mode, expanded] of [['standard', false], ['expanded', true], [undefined, false], [undefined, true]]) {
    savedBrowserState.set(selectionKey, JSON.stringify({...saved, memoryMode: mode, expandedMemory: expanded}));
    await builder.loadCollection(baseKit);
    assert.equal(expandedInput.checked, expanded);
    assert.equal(fullInput.checked, false);
    assert.doesNotMatch($('full-memory-note').textContent, /198[.]75 MiB/);
  }
  savedBrowserState.clear();
  // A collection without fullMemory hides the option and keeps standard/expanded working.
  const withoutFull = {...baseKit}; delete withoutFull.fullMemory;
  await builder.loadCollection(withoutFull);
  assert.equal($('full-memory-option').hidden, true);
  assert.equal($('full-memory-note').hidden, true);
  assert.equal(fullInput.disabled, true);
  assert.equal(expandedInput.checked, true);
  assert.equal(fullInput.checked, false);

  // A standard-only kit must restore both selections and numbers without reading either optional profile.
  const standard = {...withoutFull, profile: {...withoutFull.profile}};
  delete standard.profile.experimental_memory;
  await builder.loadCollection(standard);
  assert.equal(expandedInput.disabled, true);
  for (const selected of [fullLayout.selected, undefined]) {
    await restoreLayout({...fullLayout, memory: undefined, selected});
    assert.match($('status').textContent, /^Layout loaded/);
    assert.equal(expandedInput.checked, false);
    assert.equal(fullInput.checked, false);
  }
});
