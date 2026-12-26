// Expert mode is for installing without XY Forever: never on the first page or with #connect, whatever this browser
// kept from before. Over a minimal page, up to the screen it opens at.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createBuilder} from '../builder/app.mjs';

class Element {
  hidden = false; dataset = {}; children = []; style = {}; lastChild = {};
  classList = {add() {}, remove() {}, toggle() {}};
  get lastElementChild() { return new Element(); }
  setAttribute() {} removeAttribute() {} append() {} replaceChildren() {} addEventListener() {} focus() {} close() {}
  querySelector() { return new Element(); }
  querySelectorAll() { return []; }
  reportValidity() { return true; }
}

// The page past the notice, with Expert mode on from before. `serial`: a browser that can connect.
async function open(t, {serial = true, hash = ''} = {}) {
  const html = readFileSync(new URL('../builder/install.html', import.meta.url), 'utf8');
  const elements = new Map([...html.matchAll(/\bid="([^"]+)"/g)].map(([, id]) => [id, new Element()]));
  const pages = [1, 2, 3, 4, 5, 6, 7].map(page => Object.assign(new Element(), {dataset: {page: String(page)}}));
  const kept = new Map([['open-xy-expert', 'true']]);
  let changed, builder, stops = 0;
  const location = {pathname: '/', search: '', hash};
  const goTo = (_state, _title, url) => { location.hash = new URL(url, 'https://site.test').hash; };
  const globals = {
    document: {getElementById: id => elements.get(id) ?? null, addEventListener() {}, createElement: () => new Element(), referrer: '',
      querySelectorAll: selector => selector === '[data-page]' ? pages : [],
      querySelector: selector => pages[/data-page="(\d)"/.exec(selector)?.[1] - 1] ?? new Element()},
    window: {addEventListener(name, call) { if (name === 'hashchange') changed = call; }, removeEventListener() {}}, location,
    history: {replaceState: goTo, pushState: goTo},
    localStorage: {getItem: key => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value)},
    sessionStorage: {getItem: () => null, setItem() {}},
  };
  for (const [key, value] of Object.entries(globals)) {
    const previous = Object.getOwnPropertyDescriptor(globalThis, key);
    Object.defineProperty(globalThis, key, {value, configurable: true});
    t.after(() => previous ? Object.defineProperty(globalThis, key, previous) : delete globalThis[key]);
  }
  const wizard = {invalidate() {}, navigate() {}, previewLink: () => false, supportsQuickInstall: () => true, setFirmwareState() {}, clearSourceBackup() {}};
  // Only as far as the notice: there is no kit to load after it.
  createBuilder({wizardApi: {createWizard: () => wizard}, supportsBrowser: () => true,
    visuals: {reveal() {}, icon: () => new Element(), graphicsExamples: () => ({elements: [], setGraphics() {}})},
    connect: given => { builder = given; return {supported: serial, before: false, getXyForever: 'https://xy-forever.test/', start() {}, stop() { stops++; }, leave() {}}; }}).catch(() => {});
  const $ = id => elements.get(id);
  while (!$('risk-form').onsubmit) await new Promise(setImmediate);
  $('risk-acknowledgement').checked = true; $('risk-form').onsubmit({preventDefault() {}});
  return {$, kept, location, builder: () => builder, stops: () => stops, page: () => Number(pages.find(page => !page.hidden).dataset.page), offered: () => !$('expert-mode').hidden,
    go(next) { location.hash = next; changed(); }};
}

test('with XY Forever there is no Expert mode; installing without it opens there, as kept', async t => {
  const f = await open(t);
  assert.deepEqual([f.page(), f.offered()], [7, false]);
  f.go('#connect'); assert.deepEqual([f.page(), f.offered()], [6, false]);
  f.go('#preview/machines'); assert.deepEqual([f.page(), f.offered()], [2, false]);
  f.go('#preview/expert'); assert.deepEqual([f.page(), f.offered(), f.location.hash], [6, false, '#connect']);
  f.go(''); assert.deepEqual([f.page(), f.offered()], [7, false]);
  f.go('#preview/expert'); assert.deepEqual([f.page(), f.offered(), f.location.hash], [7, false, '']);
  assert.equal(f.kept.get('open-xy-expert'), 'true');
  f.$('ways-without').onclick(); assert.deepEqual([f.page(), f.offered()], [5, true]);
  f.go('#connect'); assert.deepEqual([f.page(), f.offered()], [6, false]);
});

test('a browser that can’t connect keeps Expert mode', async t => {
  const f = await open(t, {serial: false});
  assert.deepEqual([f.page(), f.offered()], [5, true]);
  f.go('#preview/expert'); assert.deepEqual([f.page(), f.offered()], [5, true]);
});

test('while Open-XY is written, Back or another address leaves the port open', async t => {
  const f = await open(t);
  f.go('#connect'); f.builder().installing(true);
  f.go(''); assert.deepEqual([f.location.hash, f.stops(), f.page()], ['#connect', 0, 6]);
  assert.match(f.$('status').textContent, /Wait until Open-XY is installed/);
  f.builder().installing(false);
  f.go(''); assert.deepEqual([f.location.hash, f.stops()], ['', 1]);
});
