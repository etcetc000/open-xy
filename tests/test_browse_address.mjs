import test from 'node:test';
import assert from 'node:assert/strict';
import {browseHref, requestedBrowsing} from '../builder/browse-address.mjs';

test('the address holds the filters, leaving out what is at its default', () => {
  const none = {query:'', kind:'all', keywords:[], sort:'featured'};
  assert.equal(browseHref(none), './machines.html');
  const all = {query:'moog & co', kind:'synth', keywords:['bass', 'fm'], sort:'updated'};
  const href = browseHref(all);
  assert.equal(href, './machines.html?q=moog+%26+co&kind=synth&tag=bass&tag=fm&sort=updated');
  assert.deepEqual(requestedBrowsing(href.slice(href.indexOf('?'))), all);
  assert.deepEqual(requestedBrowsing(''), none);
  assert.equal(browseHref({...none, query:'  '}), './machines.html');
});

test('filters the page does not know are left out of an address', () => {
  assert.deepEqual(requestedBrowsing('?kind=toaster&tag=nope&tag=fm&tag=fm&sort=constructor&page=3'),
    {query:'', kind:'all', keywords:['fm'], sort:'featured'});
});
