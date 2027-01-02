import assert from 'node:assert/strict';
import {SvgDisplay} from '../sdk/browser/display.mjs';

// Just enough of a document for SvgDisplay to copy a node and a text slot into.
class Node {
  constructor(localName, attributes = {}, children = []) {
    this.localName = localName; this.children = children; this.textContent = '';
    this.attributes = Object.entries(attributes).map(([name, value]) => ({name, value}));
  }
  get id() { return this.getAttribute('id'); }
  getAttribute(name) { return this.attributes.find(a => a.name === name)?.value ?? null; }
  setAttribute(name, value) { this.attributes = this.attributes.filter(a => a.name !== name).concat({name, value}); }
  append(child) { this.children.push(child); }
  querySelector() { return null; }
}
const ink = {fill:'#ffffff', stroke:'#ffffff', 'stroke-width':'1'};
const root = new Node('svg', {}, [new Node('path', {id:'probe_node_0', d:'M0 0 L1 1', ...ink}), new Node('path', {id:'probe_ink', ...ink}),
  new Node('text', {id:'probe_text_0', 'font-family':'UniversNextPro-Light', 'font-size':'10px'})]);
globalThis.DOMParser = class { parseFromString() { return {documentElement:root, querySelector:() => null}; } };
globalThis.document = {createElementNS:(_, name) => new Node(name)};

const display = new SvgDisplay('', {nodes:['probe_node_0'], texts:['probe_text_0'], palette:['probe_ink'], paths:0, points:0});
assert.equal(display.texts[0].getAttribute('font-family'), 'UniversNextPro-Light, Helvetica Neue, Helvetica, Arial, sans-serif');
assert.equal(display.texts[0].getAttribute('font-size'), '10px');
assert.equal(display.nodes[0].getAttribute('font-family'), null);
console.log('PASS: preview text falls back to sans-serif, after the artwork\'s own font.');
