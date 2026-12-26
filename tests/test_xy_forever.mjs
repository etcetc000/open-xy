import test from 'node:test';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync} from 'node:fs';

// The client the site carries (docs/builder.md, XY Forever client). A new file is a new hash here, and a new version or,
// for one built from source, commit.
const VERSION = '0.4.0', COMMIT = 'e547b179', SHA256 = '7552483200f88aa475d0173c5daa842fc3b4f2b5f7f7ac3153cfdce194282578';
const read = name => readFileSync(new URL('../builder/' + name, import.meta.url));

test('the XY Forever client is the version and file named here, with its licence', () => {
  const source = read('xy-forever.mjs'), text = source.toString('utf8');
  assert.equal(createHash('sha256').update(source).digest('hex'), SHA256);
  assert.equal(/^\/\/ trappar\/xy-forever (\S+), .*not on npm yet.*\n/.exec(text)?.[1], COMMIT);
  assert.equal(/^\/\*!\nxy-forever (\S+), /m.exec(text)?.[1], VERSION);
  assert.ok(text.includes(read('xy-forever.LICENSE').toString('utf8').trim()));
});

test('it loads by itself and offers what the page reads with', async () => {
  const client = await import('../builder/xy-forever.mjs');
  for (const name of ['connectWebSerial', 'configGet', 'fileReason', 'findOpenXy', 'installedMods', 'isXyfError',
    'libraryBases', 'modProblems', 'readStockOs']) assert.equal(typeof client[name], 'function', name);
  assert.doesNotMatch(read('xy-forever.mjs').toString('utf8'), /^\s*import\b|\bimport\(/m);
});
