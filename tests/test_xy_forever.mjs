import test from 'node:test';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync} from 'node:fs';

// The client the site carries (docs/builder.md, XY Forever client). A new file is a new version and hash here.
const VERSION = '0.4.0', SHA256 = '4896909854cdb3a873efcef524e0b3a54cb39ee844daa4e9809e17d22bf377fb';
const read = name => readFileSync(new URL('../builder/' + name, import.meta.url));

test('the XY Forever client is the version and file named here, with its licence', () => {
  const source = read('xy-forever.mjs'), text = source.toString('utf8');
  assert.equal(createHash('sha256').update(source).digest('hex'), SHA256);
  assert.equal(/^\/\*!\nxy-forever (\S+), /.exec(text)?.[1], VERSION);
  assert.ok(text.includes(read('xy-forever.LICENSE').toString('utf8').trim()));
});

test('it loads by itself and offers what the page reads with', async () => {
  const client = await import('../builder/xy-forever.mjs');
  for (const name of ['connectWebSerial', 'configGet', 'fileReason', 'installedMods', 'isXyfError', 'libraryBases',
    'modProblems', 'readStockOs']) assert.equal(typeof client[name], 'function', name);
  assert.doesNotMatch(read('xy-forever.mjs').toString('utf8'), /^\s*import\b|\bimport\(/m);
});
