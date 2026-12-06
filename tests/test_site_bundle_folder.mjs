// Unlock folders (docs/catalog.md#generated-content): a dropped directory (FileSystemDirectoryEntry) or a chosen one
// (<input webkitdirectory> files), matched case-insensitively, read only where asked, listed only on the way there.
import test from 'node:test';
import assert from 'node:assert/strict';
import * as Bundles from '../builder/site-bundle.mjs';

const utf8 = new TextEncoder();
// A directory tree as FileSystemEntry objects: {name: text | subtree}. Records each directory listed and file read.
function tree(spec, log, name = 'Dropped', path = name) {
  const entries = Object.entries(spec).map(([n, v]) => typeof v === 'string'
    ? {name: n, isFile: true, isDirectory: false, file: resolve => resolve({size: v.length,
      arrayBuffer: async () => { log.read.push(path + '/' + n); return utf8.encode(v).buffer; }})}
    : tree(v, log, n, path + '/' + n));
  return {name, isFile: false, isDirectory: true, createReader() {
    let done = false;
    return {readEntries(resolve) { if (!done) log.listed.push(path); resolve(done ? [] : entries); done = true; }};
  }};
}

test('a dropped directory is searched a few levels down for the unlock file, then read only where asked', async () => {
  const log = {listed: [], read: []};
  const root = tree({'notes.txt': 'x', Copy: {UPGRADE: {'Key.BIN': 'key'}, Content: {'Art.txt': 'art', 'other.txt': 'no'},
    user: {deep: {'song.wav': 'never read'}}}}, log);
  const folder = Bundles.folderFromEntry(root);
  await folder.find('upgrade/key.bin');
  const files = await Bundles.readFolder(folder, ['upgrade/key.bin', 'content/art.txt']);
  assert.deepEqual([...files].map(([p, b]) => [p, new TextDecoder().decode(b)]), [['upgrade/key.bin', 'key'], ['content/art.txt', 'art']]);
  assert.deepEqual(log.read, ['Dropped/Copy/UPGRADE/Key.BIN', 'Dropped/Copy/Content/Art.txt']);
  assert.ok(!log.listed.includes('Dropped/Copy/user/deep'));
  await assert.rejects(Bundles.readFolder(folder, ['content/missing.txt']), /lacks content\/missing\.txt/);
});

test('an unlock file found twice, or names differing only in case, are refused', async () => {
  const log = {listed: [], read: []};
  const twice = Bundles.folderFromEntry(tree({a: {upgrade: {'key.bin': '1'}}, b: {upgrade: {'key.bin': '2'}}}, log));
  await assert.rejects(twice.find('upgrade/key.bin'), /more than once/);
  const cased = Bundles.folderFromEntry(tree({upgrade: {'key.bin': '1', 'KEY.bin': '2'}}, log));
  await assert.rejects(cased.find('upgrade/key.bin'), /differ only in case/);
  const none = Bundles.folderFromEntry(tree({upgrade: {}}, log));
  await assert.rejects(none.find('upgrade/key.bin'), /is not in this folder/);
  const listed = Bundles.folderFromFiles([{name: 'key.bin', webkitRelativePath: 'A/upgrade/key.bin'},
    {name: 'key.bin', webkitRelativePath: 'B/x/upgrade/key.bin'}]);
  await assert.rejects(listed.find('upgrade/key.bin'), /more than once/);
});

// The same tree as the file dialog gives it: every file with its path under the chosen folder.
const files = (spec, path = 'Chosen') => Object.entries(spec).flatMap(([n, v]) => typeof v === 'string'
  ? [{name: n, webkitRelativePath: path + '/' + n, size: v.length, arrayBuffer: async () => utf8.encode(v).buffer}]
  : files(v, path + '/' + n));
const both = spec => [Bundles.folderFromEntry(tree(spec, {listed: [], read: []})), Bundles.folderFromFiles(files(spec))];

test('a dropped folder and a chosen one follow one rule, with many folders beside the copy', async () => {
  const many = n => Object.fromEntries(Array.from({length: n}, (_, i) => ['f' + i, {[`g${i}`]: {'x.txt': 'x'}}]));
  // 300 folders one level down, each with one below it, and the copy among them: found, read from the copy.
  for (const folder of both({...many(300), Copy: {upgrade: {'key.bin': 'key'}}})) {
    await folder.find('upgrade/key.bin');
    assert.equal(new TextDecoder().decode((await Bundles.readFolder(folder, ['upgrade/key.bin'])).get('upgrade/key.bin')), 'key');
  }
  // Two levels down counts; three does not, and a deeper second copy is not looked for.
  for (const folder of both({a: {b: {upgrade: {'key.bin': 'key'}}}, x: {y: {z: {upgrade: {'key.bin': 'other'}}}}})) {
    await folder.find('upgrade/key.bin');
    assert.equal(new TextDecoder().decode((await Bundles.readFolder(folder, ['upgrade/key.bin'])).get('upgrade/key.bin')), 'key');
  }
  for (const folder of both({a: {b: {c: {upgrade: {'key.bin': 'key'}}}}}))
    await assert.rejects(folder.find('upgrade/key.bin'), /is not in this folder/);
  for (const folder of both({a: {upgrade: {'key.bin': '1'}}, b: {c: {upgrade: {'key.bin': '2'}}}}))
    await assert.rejects(folder.find('upgrade/key.bin'), /more than once/);
  // Past the search limit (4096 folders) both say so, whether or not a copy is there.
  for (const folder of both({...many(5000), Copy: {upgrade: {'key.bin': 'key'}}}))
    await assert.rejects(folder.find('upgrade/key.bin'), /too many folders to look for upgrade\/key\.bin in/);
});
