import test from 'node:test';
import assert from 'node:assert/strict';
import {CARD_COUNT, DESCRIPTION_LIMIT, FEATURED, cardDescription, isPlayable, sampleCards, sampleMachines, sampleSpotlight, packageScreens, showcaseFromCollection, showcaseFiles} from '../builder/showcase.mjs';
import {makeXymod} from './fixtures/xymod.mjs';

test('the public showcase contains custom screens and excludes installation data', () => {
  const preview = {wasm:'public-browser-module', sha256:'hash', defaults:[], graphics:{}};
  const result = showcaseFromCollection({stockCatalog:'private', objects:[{bytes:'private'}], machines:[
    {id:'custom', name:'Custom', kind:'synth', description:'A machine', artwork:'<g/>', controls:[], positions:[], pages:false, preview,
      source:{repository:'https://github.com/example/machine'}, asset:'private', identity:{engine:34}},
    {id:'stock',name:'Stock'},
  ]});
  assert.deepEqual(result, {machines:[{id:'custom', name:'Custom', kind:'synth', description:'A machine',
    artwork:'<g/>', controls:[], positions:[], pages:false, preview, source:{repository:'https://github.com/example/machine'}}]});
  assert.doesNotMatch(JSON.stringify(result), /private/);
  const files = showcaseFiles(result);
  assert.doesNotMatch(files.get('showcase.json'), /public-browser-module|<g/);
  assert.equal(JSON.parse(files.get('showcase/custom.json')).preview.wasm, preview.wasm);
  assert.equal(JSON.parse(files.get('showcase.json')).machines[0].playable,true);
  // Only a synth or drum with a preview module plays in the browser.
  assert.equal(isPlayable({kind:'drum',preview}),true);
  assert.equal(isPlayable({kind:'effect',preview}),false);
  assert.equal(isPlayable({kind:'synth'}),false);
  assert.equal(showcaseFiles({machines:[{id:'../secret',artwork:'<g/>'}]}).size, 1);
});

test('the index keeps stock screens and the public role without exposing kit internals', () => {
  const files = showcaseFiles({machines:[
    {id:'cv', kind:'synth', features:['auxTrack'], artwork:'<g/>', preview:{}},
    {id:'fx', kind:'effect', asset:'private'},
    {id:'canvas', kind:'synth', artwork:'<g/>', fullCanvas:1},
  ]});
  const {machines} = JSON.parse(files.get('showcase.json'));
  assert.equal(machines.length, 3);
  assert.equal(machines.find(m => m.id === 'cv').playable, false);
  assert.equal(JSON.parse(files.get('showcase/cv.json')).kind, 'controller');
  assert.equal(JSON.parse(files.get('showcase/canvas.json')).fullCanvas, 1);
  assert.equal(machines.find(m => m.id === 'fx').artwork, false);
  assert.equal(files.has('showcase/fx.json'), false);
  assert.doesNotMatch(files.get('showcase.json'), /private/);
});

test('the index carries what the filters read, and a preview file does not', () => {
  const files = showcaseFiles({machines:[
    {id:'own', name:'Own', kind:'synth', artwork:'<g/>', origin:'official', updated:'2026-10-25', keywords:['fm']},
    {id:'plain', name:'Plain', kind:'effect'},
  ]});
  const [own, plain] = JSON.parse(files.get('showcase.json')).machines;
  assert.deepEqual([own.origin, own.updated, own.keywords], ['official', '2026-10-25', ['fm']]);
  assert.deepEqual(Object.keys(plain).filter(key => ['origin', 'updated', 'keywords'].includes(key)), []);
  assert.doesNotMatch(files.get('showcase/own.json'), /keywords|updated|origin/);
});

test('loadable synths are listed beside the built-in machines, with the screen from their package', async () => {
  const gem = await makeXymod({id:'gem', name:'Gem'}), plain = await makeXymod({id:'plain', name:'Plain'});
  const screens = await packageScreens([{fileName:'packages/index.json', source:new Uint8Array(2)},
    {fileName:'packages/gem.xymod', source:gem.bytes}]);
  assert.deepEqual(screens, {gem:'<svg id="gem"/>\n'});
  const source = {repository:'https://github.com/example/gem', maintainer:'someone'};
  const files = showcaseFiles({machines:[{id:'fx', name:'FX', kind:'effect', artwork:'<g/>'}],
    packages:{packages:[{...gem.pkg, source}, plain.pkg, {...plain.pkg, id:'capture', kind:'extension'}]}}, {...screens, capture:'<svg/>'});
  const {machines} = JSON.parse(files.get('showcase.json'));
  assert.deepEqual(machines.map(m => m.id), ['fx','gem','plain']);  // no extension: they are not machines
  assert.deepEqual(machines[1], {id:'gem', name:'Gem', description:'Synth Gem', kind:'synth', source, origin:'catalog', artwork:true, playable:false});
  assert.equal(machines[2].artwork, false);
  const {artwork, sha256, file} = JSON.parse(files.get('showcase/gem.json'));
  assert.deepEqual([artwork, sha256, file], [screens.gem, undefined, undefined]);
  // Any other kind's package has no display record, only its screen.
  const kit = await makeXymod({id:'kit', display:null, content:{'display/kit.svg':new TextEncoder().encode('<svg/>')}});
  assert.deepEqual(await packageScreens([{fileName:'packages/kit.xymod', source:kit.bytes}]), {kit:'<svg/>'});
  await assert.rejects(packageScreens([{fileName:'packages/other.xymod', source:gem.bytes}]), /mismatch/);
});

test('a long description is shortened at a word for its card, so showcase files stay small', () => {
  assert.equal(cardDescription('A machine'),'A machine');
  assert.equal(cardDescription(undefined),undefined);
  const long = 'catalog text '.repeat(100);
  const short = cardDescription(long);
  assert.ok(short.length <= DESCRIPTION_LIMIT);
  assert.match(short,/^catalog text .*\b(catalog|text)…$/);
  assert.equal(cardDescription('x'.repeat(DESCRIPTION_LIMIT * 2)).length,DESCRIPTION_LIMIT);
  const files = showcaseFiles({machines:[{id:'long',artwork:'<g/>',description:long}]});
  for (const source of files.values()) assert.ok(source.length < 2 * DESCRIPTION_LIMIT);
});

test('the spotlight picks a playable machine when there is one, and any machine otherwise', () => {
  const machines = [{id:'static',artwork:true},{id:'live',artwork:true,playable:true},{id:'other',artwork:true}];
  for (const random of [() => 0, () => .999]) assert.equal(sampleSpotlight(machines,random,[]).id,'live');
  assert.equal(sampleSpotlight([{id:'static',artwork:true}],Math.random,[]).id,'static');
  assert.equal(sampleSpotlight([],Math.random,[]),undefined);
});

test('the spotlight picks among the featured machines the browser can play', () => {
  const machines = [{id:'a',artwork:true,playable:true},{id:'b',artwork:true,playable:true},
    {id:'c',artwork:true,playable:true},{id:'still',artwork:true}];
  const featured = ['b','c','still','gone'];
  const picked = new Set([0,.3,.6,.999].map(n => sampleSpotlight(machines,() => n,featured).id));
  assert.deepEqual([...picked].sort(),['b','c']);
  // With none of the featured machines playable here, any playable machine stands in.
  assert.ok(['a','b','c'].includes(sampleSpotlight(machines,Math.random,['still','gone']).id));
  // By default the hero features the machines of FEATURED.
  assert.equal(sampleSpotlight([...machines,{id:FEATURED[0],artwork:true,playable:true}]).id,FEATURED[0]);
});

test('samples contain distinct graphic machines, change with randomness, and leave input intact', () => {
  const machines = Array.from({length:8}, (_, id) => ({id,artwork:'<g/>'}));
  machines.push({id:'stock'});
  const first = sampleMachines(machines, 4, () => 0);
  const last = sampleMachines(machines, 4, () => .999);
  assert.equal(new Set(first.map(m => m.id)).size, 4);
  assert.notDeepEqual(first, last);
  assert.ok(first.every(m => m.artwork));
  assert.deepEqual(machines.map(m => m.id), [0,1,2,3,4,5,6,7,'stock']);
  assert.equal(sampleMachines(machines, 20).length, 8);
  assert.deepEqual(sampleMachines([], 4), []);
});

test('shuffled cards never repeat the spotlight machine', () => {
  const machines = Array.from({length:8}, (_, i) => ({id:'m' + i, artwork:true}));
  for (const random of [() => 0, () => .5, () => .999]) {
    const cards = sampleCards(machines, 'm3', random);
    assert.equal(cards.length, CARD_COUNT);
    assert.equal(new Set(cards.map(m => m.id)).size, CARD_COUNT);
    assert.ok(cards.every(m => m.id !== 'm3'));
  }
  assert.deepEqual(sampleCards([{id:'only',artwork:true}], 'only'), []);
});
