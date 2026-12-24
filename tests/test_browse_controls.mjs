// The search, sort, kind and keyword controls the installer and the All machines page share.
import test from 'node:test';
import assert from 'node:assert/strict';
import {MACHINE_SORTS} from '../builder/core.mjs';
import {KIND_FILTERS, SORT_LABELS, createBrowseControls} from '../builder/browse-controls.mjs';

// Each chip is 20 tall and `perLine` visible ones fit a line.
class Element {
  constructor(tagName, perLine) { Object.assign(this, {tagName, perLine, children:[], attributes:{}, dataset:{}, hidden:false, textContent:'', value:''}); }
  append(...children) { this.children.push(...children); }
  replaceChildren(...children) { this.children = children; }
  setAttribute(name, value) { this.attributes[name] = value; }
  focus() { this.focused = true; }
  get clientWidth() { return this.perLine ? 100 : 0; }
  get offsetHeight() { return this.perLine ? Math.ceil(this.children.filter(c => !c.hidden).length / this.perLine) * 20 : 20; }
}
const document = {createElement:tag => new Element(tag)};
const shown = row => row.children.filter(c => !c.hidden).map(c => c.dataset.keyword ?? c.textContent);
const pressed = row => row.children.filter(c => c.attributes['aria-pressed'] === 'true').map(c => c.dataset.keyword ?? c.dataset.filter);

function mount({perLine = 100, lines = 1, browsing = {}} = {}) {
  const parts = {search:new Element('input'), sort:new Element('select'), kinds:new Element('span'), keywords:new Element('div', perLine)};
  const state = {query:'', kind:'all', keywords:[], sort:'featured', ...browsing}, changes = [];
  const controls = createBrowseControls(parts, state, {document, lines, onChange:change => changes.push(change)});
  return {...parts, state, changes, controls};
}
const machines = [
  {id:'a', kind:'synth', keywords:['bass', 'fm']}, {id:'b', kind:'synth', keywords:['bass', 'pad']},
  {id:'c', kind:'effect', keywords:['delay', 'bass']}, {id:'d', kind:'synth', features:['auxTrack']},
];

test('every sort and kind has a label', () => {
  assert.deepEqual(Object.keys(SORT_LABELS), MACHINE_SORTS);
  assert.deepEqual(Object.keys(KIND_FILTERS), ['all', 'synth', 'drum', 'sample', 'effect', 'player', 'controller']);
  const {sort} = mount();
  assert.deepEqual(sort.children.map(o => [o.value, o.textContent]), Object.entries(SORT_LABELS));
  assert.equal(sort.value, 'featured');
});

test('only the kinds and keywords some machine has are offered, keywords with their counts', () => {
  const {controls, kinds, keywords} = mount();
  controls.offer(machines);
  assert.deepEqual(kinds.children.map(b => b.textContent), ['All', 'Synths', 'Effects', 'Controllers']);
  assert.deepEqual(shown(keywords), ['bass', 'delay', 'fm', 'pad']);
  assert.equal(keywords.hidden, false);
  assert.equal(keywords.children[0].children[0].textContent, '3');
  assert.equal(keywords.children[0].attributes['aria-label'], 'bass, 3 machines');
  assert.equal(keywords.children[2].attributes['aria-label'], 'fm, 1 machine');
  controls.offer([{id:'plain', kind:'drum'}]);
  assert.equal(keywords.hidden, true);
  // Kinds may come from more machines than the keywords do (the installer's locked ones).
  controls.offer([{id:'plain', kind:'drum'}], machines);
  assert.deepEqual(kinds.children.map(b => b.dataset.filter), ['all', 'synth', 'effect', 'controller']);
});

test('a filter the machines cannot meet is dropped when they are offered', () => {
  const {controls, state} = mount({browsing:{kind:'player', keywords:['vocal', 'fm']}});
  controls.offer(machines);
  assert.equal(state.kind, 'all');
  assert.deepEqual(state.keywords, ['fm']);
});

test('each control changes its part of the state and says whether it was typed', () => {
  const {controls, state, changes, search, sort, kinds, keywords} = mount();
  controls.offer(machines);
  search.oninput({target:{value:'moog'}});
  sort.onchange({target:{value:'updated'}});
  kinds.children[1].onclick();
  keywords.children[0].onclick(); keywords.children[3].onclick();
  assert.deepEqual(state, {query:'moog', kind:'synth', keywords:['bass', 'pad'], sort:'updated'});
  assert.deepEqual(pressed(kinds), ['synth']);
  assert.deepEqual(pressed(keywords), ['bass', 'pad']);
  assert.deepEqual(changes.map(c => c.typing), [true, false, false, false, false]);
  keywords.children[0].onclick();
  assert.deepEqual(state.keywords, ['pad']);
  assert.equal(controls.filtering(), true);
  controls.clear();
  // Clearing keeps the order the visitor chose.
  assert.deepEqual(state, {query:'', kind:'all', keywords:[], sort:'updated'});
  assert.equal(controls.filtering(), false);
  assert.equal(search.value, '');
  assert.deepEqual(pressed(kinds), ['all']);
  assert.deepEqual(pressed(keywords), []);
});

test('blank searches and sorting alone are not filtering', () => {
  assert.equal(mount({browsing:{query:'  ', sort:'name'}}).controls.filtering(), false);
});

test('keywords past the line limit give way least used first, but never one in use', () => {
  const {controls, keywords} = mount({perLine:3, browsing:{keywords:['pad']}});
  controls.offer(machines);
  assert.deepEqual(shown(keywords), ['bass', 'pad', '+2 more']);
  const more = keywords.children.at(-1);
  assert.equal(more.attributes['aria-expanded'], 'false');
  more.onclick();
  assert.deepEqual(shown(keywords), ['bass', 'delay', 'fm', 'pad', 'Fewer']);
  assert.equal(more.focused, true);
  more.onclick();
  assert.deepEqual(shown(keywords), ['bass', 'pad', '+2 more']);
});

test('an empty result offers to clear the filters', () => {
  const {controls} = mount();
  let cleared = 0;
  const empty = controls.noMatches({onClear:() => cleared++});
  assert.equal(empty.textContent, 'No machines match.');
  empty.children.at(-1).onclick();
  assert.equal(cleared, 1);
  assert.equal(controls.noMatches({message:'No favorites yet.'}).textContent, 'No favorites yet.');
});
