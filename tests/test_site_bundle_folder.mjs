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
