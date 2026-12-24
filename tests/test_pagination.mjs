import test from 'node:test';
import assert from 'node:assert/strict';
import {PAGE_SIZE, byName, pageNumbers, pageOf, requestedPage, pageAnnouncement} from '../builder/pagination.mjs';

test('the page comes from the address, and anything but a positive whole number is page 1', () => {
  assert.equal(PAGE_SIZE, 6);
  assert.equal(requestedPage('?page=3'), 3);
  for (const search of ['', '?page=', '?page=0', '?page=-1', '?page=abc', '?page=2.5', '?page=1e1', '?other=4'])
    assert.equal(requestedPage(search), 1, search);
});

test('pages hold six machines, three across and two down, and an out-of-range page shows the first', () => {
  assert.deepEqual(pageOf(103, 2), {page:2, pages:18, start:6, end:12});
  assert.deepEqual(pageOf(6, 1), {page:1, pages:1, start:0, end:6});
  assert.deepEqual(pageOf(103, 18), {page:18, pages:18, start:102, end:103});
  assert.equal(pageOf(13, 9).page, 1);
  assert.deepEqual(pageOf(0, 1), {page:1, pages:1, start:0, end:0});
});

test('page numbers show the first, the last and the current page with its neighbours, gaps as null', () => {
  assert.deepEqual(pageNumbers(1, 1), [1]);
  assert.deepEqual(pageNumbers(3, 7), [1, 2, 3, 4, 5, 6, 7]);
  assert.deepEqual(pageNumbers(1, 18), [1, 2, 3, 4, 5, null, 18]);
  assert.deepEqual(pageNumbers(5, 18), [1, null, 4, 5, 6, null, 18]);
  assert.deepEqual(pageNumbers(4, 18), [1, 2, 3, 4, 5, null, 18]);
  assert.deepEqual(pageNumbers(15, 18), [1, null, 14, 15, 16, 17, 18]);
  assert.deepEqual(pageNumbers(18, 18), [1, null, 14, 15, 16, 17, 18]);
  // Never longer than seven entries, so the row keeps one line.
  for (let page = 1; page <= 40; page++) assert.ok(pageNumbers(page, 40).length <= 7);
});

test('machines sort by name regardless of case, numbers in order, by id without a name', () => {
  const sorted = [{name:'beta'}, {name:'Alpha'}, {id:'gamma'}].sort(byName);
  assert.deepEqual(sorted.map(m => m.name ?? m.id), ['Alpha', 'beta', 'gamma']);
  const numbered = [{name:'Op 16'}, {name:'Op 8'}, {name:'Op 24'}].sort(byName);
  assert.deepEqual(numbered.map(m => m.name), ['Op 8', 'Op 16', 'Op 24']);
});

test('a page change is announced by its number, and a single page says nothing', () => {
  assert.equal(pageAnnouncement(2, 18), 'Page 2 of 18');
  assert.equal(pageAnnouncement(1, 1), '');
});
