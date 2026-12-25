import test from 'node:test';
import assert from 'node:assert/strict';
import {createScreens, machineCard, previewFetcher, showCards, showSpotlight, sourceLink} from '../builder/cards.mjs';

class Element {
  constructor(tagName) { this.tagName = tagName; this.children = []; this.attributes = {}; this.textContent = ''; }
  append(...children) { this.children.push(...children); }
  replaceChildren(...children) { this.children = children; }
  setAttribute(name, value) { this.attributes[name] = value; }
}
const document = {createElement:tag => new Element(tag)};
const text = element => element.textContent + element.children.map(text).join('');
const find = (element, test) => test(element) ? element : element.children.map(child => find(child, test)).find(Boolean);
const deferred = () => { let resolve, reject; const promise = new Promise((a, b) => { resolve = a; reject = b; }); return {promise, resolve, reject}; };

const machine = {id:'fm2op', name:'2op FM', kind:'synth', description:'Two operators.',
  source:{repository:'https://github.com/example/fm2op', maintainer:'example'}};

test('a card shows its kind, name, author and description, and its screen opens the preview', () => {
  const opened = [];
  const {article, screen} = machineCard(machine, {document, onPreview:shown => opened.push(shown)});
  const button = find(article, e => e.tagName === 'button');
  const kind = find(article, e => e.className === 'machine-kind'), heading = find(article, e => e.tagName === 'h3');
  assert.equal(button.tagName, 'button');
  assert.equal(button.type, 'button');
  assert.equal(button.attributes['aria-label'], 'Play 2op FM');
  assert.equal(find(button, e => e === screen), screen);
  assert.equal(screen.className, 'machine-screen');
  assert.equal(text(screen), 'Loading screen…');
  button.onclick();
  assert.deepEqual(opened, [machine]);
  // The name and kind are plain text: no card part leads to the builder.
  assert.equal(kind.tagName, 'span');
  assert.equal(kind.textContent, 'Synthesizer');
  assert.equal(heading.tagName, 'h3');
  assert.equal(text(heading), '2op FM');
  assert.equal(find(article, e => e.tagName === 'a' && e.className !== 'machine-source'), undefined);
  const source = find(article, e => e.className === 'machine-source');
  assert.equal(source.href, 'https://github.com/example/fm2op');
  assert.equal(source.textContent, 'by example');
  assert.equal(find(article, e => e.tagName === 'p' && e !== screen.children[0]).textContent, 'Two operators.');
  const local = machineCard({...machine, kind:'effect', source:{repository:'file:///private'}}, {document, onPreview() {}}).article;
  // Without a public repository the author line stays, empty, so every card is the same height.
  const empty = find(local, e => e.className === 'machine-source');
  assert.equal(empty.tagName, 'span');
  assert.equal(empty.textContent, '');
  assert.equal(empty.href, undefined);
  assert.equal(find(local, e => e.className === 'machine-kind').textContent, 'Effect');
});

test('stock screens need no preview file and Aux controllers have their own label', () => {
  const grid = new Element('div');
  showCards(grid, [{...machine, artwork:false, playable:false}], {document, screens:{clear() {}, render:assert.fail}});
  assert.equal(find(grid, e => e.tagName === 'button'), undefined);
  assert.match(text(grid), /Stock screen/);
  const {article} = machineCard({...machine, kind:'controller', playable:false}, {document});
  assert.match(text(article), /Aux controller/);
});

test('a machine the browser cannot play is a screen preview, not a Play button', () => {
  const {article} = machineCard({...machine, kind:'effect', playable:false}, {document, onPreview() {}});
  assert.equal(find(article, e => e.tagName === 'button').attributes['aria-label'], 'Preview the screen of 2op FM');
  assert.equal(find(article, e => e.className === 'machine-kind').textContent, 'Effect · Screen preview');
  const playable = machineCard({...machine, playable:true}, {document, onPreview() {}}).article;
  assert.equal(find(playable, e => e.tagName === 'button').attributes['aria-label'], 'Play 2op FM');
  assert.equal(find(playable, e => e.className === 'machine-kind').textContent, 'Synthesizer');
});

test('a thumbnail that resolves after its screens were cleared is left out', async () => {
  const pending = deferred();
  const screens = createScreens({document, snapshots:{render:async () => '<svg/>'}, fetchPreview:() => pending.promise});
  const {screen} = machineCard(machine, {document, onPreview() {}});
  const late = screens.render(machine, screen);
  screens.clear();
  pending.resolve({...machine, artwork:'<g/>', preview:{}});
  assert.equal(await late, null);
  assert.equal(text(screen), 'Loading screen…');
  const shown = await screens.render(machine, screen);
  assert.equal(shown.artwork, '<g/>');
  assert.equal(screen.children[0].tagName, 'img');
  assert.equal(screen.children[0].alt, '2op FM machine screen');
  screens.clear();
});

test('a grid shows one card per machine and draws each screen, dropping the cards before', async () => {
  const cleared = [], rendered = [];
  const screens = {clear:() => cleared.push(rendered.length), render:(shown, screen) => rendered.push([shown.id, screen.className])};
  const grid = new Element('div');
  grid.append(new Element('article'));
  showCards(grid, [machine, {...machine, id:'other', name:'Other'}], {document, screens, onPreview() {}});
  assert.deepEqual(grid.children.map(card => text(find(card, e => e.tagName === 'h3'))), ['2op FM', 'Other']);
  assert.deepEqual(rendered, [['fm2op', 'machine-screen'], ['other', 'machine-screen']]);
  // The screens before are forgotten first, so a late one cannot land in a new card.
  assert.deepEqual(cleared, [0]);
});

test('a long grid draws each screen once, as it nears the view, and forgets those still waiting', async t => {
  const observers = [];
  t.mock.method(globalThis.URL, 'createObjectURL', () => 'blob:screen');
  globalThis.IntersectionObserver = class {
    constructor(notify) { this.notify = notify; this.watched = new Set(); observers.push(this); }
    observe(host) { this.watched.add(host); }
    unobserve(host) { this.watched.delete(host); }
    disconnect() { this.watched.clear(); }
  };
  t.after(() => delete globalThis.IntersectionObserver);
  const fetched = [];
  const screens = createScreens({document, snapshots:{render:async () => '<svg/>'},
    fetchPreview:async id => { fetched.push(id); return {...machine, id, artwork:'<g/>'}; }});
  const grid = new Element('div'), machines = ['a', 'b', 'c'].map(id => ({...machine, id}));
  showCards(grid, machines, {document, screens, onPreview() {}, lazy:true});
  const [observer] = observers, [first, second] = observer.watched;
  assert.equal(observer.watched.size, 3);
  assert.deepEqual(fetched, []);
  observer.notify([{target:first, isIntersecting:true}, {target:second, isIntersecting:false}]);
  assert.deepEqual(fetched, ['a']);
  assert.equal(observer.watched.size, 2);
  showCards(grid, machines.slice(2), {document, screens, onPreview() {}, lazy:true});
  // Late news of a card that is gone draws nothing.
  observer.notify([{target:second, isIntersecting:true}]);
  assert.deepEqual(fetched, ['a']);
  assert.equal(observers.reduce((sum, o) => sum + o.watched.size, 0), 1);
});

test('the spotlight is a thumbnail: its screen opens the preview, with the name and author below', async () => {
  const opened = [], rendered = [];
  const screens = {render:async (shown, screen) => { rendered.push([shown.id, screen.className]); return {...shown, preview:{}}; }};
  const root = new Element('div');
  root.append(new Element('div'));
  const drawn = await showSpotlight(root, machine, {document, screens, onPreview:shown => opened.push(shown)});
  const [button, caption] = root.children;
  assert.equal(root.children.length, 2);
  assert.equal(button.tagName, 'button');
  assert.equal(button.attributes['aria-label'], 'Play 2op FM');
  assert.equal(button.children[0].className, 'machine-screen');
  assert.deepEqual(rendered, [['fm2op', 'machine-screen']]);
  // Once drawn, it resolves to the full machine and its screen, for the demo to play on.
  assert.deepEqual(drawn.machine.preview, {});
  assert.equal(drawn.screen, button.children[0]);
  button.onclick();
  assert.deepEqual(opened, [machine]);
  assert.equal(find(caption, e => e.className === 'spotlight-name').textContent, '2op FM');
  // The author credit opens the machine's repository in a new tab.
  const author = find(caption, e => e.className === 'spotlight-author');
  assert.equal(author.tagName, 'a');
  assert.equal(author.textContent, 'by example');
  assert.equal(author.href, 'https://github.com/example/fm2op');
  assert.equal(author.target, '_blank');
  assert.equal(author.rel, 'noopener noreferrer');
  const later = async (source, render = async () => null) => {
    const root = new Element('div');
    // A screen that could not be drawn resolves to null.
    assert.equal(await showSpotlight(root, {...machine, source}, {document, screens:{render}, onPreview() {}}), null);
    return find(root, e => e.className === 'spotlight-author');
  };
  // A repository without a maintainer is credited to its owner.
  assert.equal((await later({repository:'https://github.com/owner/repo'})).textContent, 'by owner');
  // Without a public repository the maintainer is plain text; without either there is no credit.
  const plain = await later({repository:'file:///private', maintainer:'example'});
  assert.equal(plain.tagName, 'span');
  assert.equal(plain.href, undefined);
  assert.equal(await later({}), undefined);
});

test('a preview that cannot load says so on its screen', async () => {
  const screens = createScreens({document, snapshots:{render:async () => '<svg/>'},
    fetchPreview:() => Promise.reject(new Error('404'))});
  const {screen} = machineCard(machine, {document, onPreview() {}});
  assert.equal(await screens.render(machine, screen), null);
  assert.match(text(screen), /Screen preview unavailable/);
});

test('previews beyond the most recently used are fetched again when they come back', async t => {
  const requested = [];
  t.mock.method(globalThis, 'fetch', async url => { requested.push(url.slice(-6)); return {ok:true, json:async () => ({})}; });
  const fetchPreview = previewFetcher('/', 2);
  for (const id of ['a', 'b', 'a', 'c', 'a', 'b']) await fetchPreview(id);
  // 'a' stays in use and is fetched once; 'b' gave way to 'c' and is fetched again.
  assert.deepEqual(requested, ['a.json', 'b.json', 'c.json', 'b.json']);
});

test('a page fetches each machine preview once, and retries one that failed', async t => {
  const requested = [];
  let fail = true;
  t.mock.method(globalThis, 'fetch', async url => {
    requested.push(url);
    if (fail) { fail = false; return {ok:false}; }
    return {ok:true, json:async () => ({id:'a b'})};
  });
  const fetchPreview = previewFetcher('/base/');
  await assert.rejects(fetchPreview('a b'));
  const [first, second] = await Promise.all([fetchPreview('a b'), fetchPreview('a b')]);
  assert.equal(first, second);
  assert.deepEqual(requested, ['/base/showcase/a%20b.json', '/base/showcase/a%20b.json']);
});

test('the machine preview credits the author as a link to the repository, or as text without one', () => {
  const link = sourceLink(machine, 'player-author', document, {plain:true});
  assert.equal(link.tagName, 'a');
  assert.equal(link.className, 'player-author');
  assert.equal(link.textContent, 'by example');
  assert.equal(link.href, 'https://github.com/example/fm2op');
  assert.equal(link.target, '_blank');
  assert.equal(link.rel, 'noopener noreferrer');
  // A repository off GitHub is not linked: the maintainer is named as text.
  const plain = sourceLink({...machine, source:{repository:'https://example.com/fm2op', maintainer:'example'}}, 'player-author', document, {plain:true});
  assert.equal(plain.tagName, 'span');
  assert.equal(plain.textContent, 'by example');
  assert.equal(sourceLink({...machine, source:undefined}, 'player-author', document, {plain:true}), undefined);
});
