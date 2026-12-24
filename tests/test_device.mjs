import test from 'node:test';
import assert from 'node:assert/strict';
import {DEVICE_KEYS, STRIP_KEYS, deviceStripsSvg} from '../builder/device.mjs';
import {DEVICE_LOWEST, deviceNote, noteName, shortcutOf} from '../builder/machine-player.mjs';

const count = (markup, pattern) => (markup.match(pattern) ?? []).length;
const strips = () => deviceStripsSvg().split('</svg>').filter(Boolean);
const viewBox = strip => strip.match(/viewBox="([^"]+)"/)[1].split(' ').map(Number);
// The cell a press hits, for each key drawn in a strip: [x, y, width, height].
const keyCells = strip => [...strip.matchAll(/class="device-key-hit" x="([\d.]+)" y="([\d.]+)" width="(\d+)" height="(\d+)"/g)].map(m => m.slice(1).map(Number));

test('the drawn keyboard has the device\'s 24 keys, F to E over two octaves, sharps as black keys', () => {
  assert.deepEqual(DEVICE_KEYS.map(key => key.semitone), [...Array(24).keys()]);
  assert.equal(DEVICE_KEYS.filter(key => key.black).length, 10);
  for (const key of DEVICE_KEYS) assert.equal(key.black, noteName(deviceNote(key.semitone, 0)).includes('♯'), String(key.semitone));
  assert.equal(noteName(deviceNote(0, 0)), 'F3');
  assert.equal(noteName(deviceNote(23, 0)), 'E5');
  // Black keys sit above and between the white keys they fall between.
  const white = DEVICE_KEYS.filter(key => !key.black);
  for (const key of DEVICE_KEYS.filter(key => key.black)) {
    const below = white.find(w => w.semitone === key.semitone - 1), above = white.find(w => w.semitone === key.semitone + 1);
    assert.equal(key.x, (below.x + above.x) / 2);
    assert.ok(key.y < below.y);
  }
});

test('the strips hold the four encoders, the whole keyboard, and its first octave, F to E', () => {
  const [encoders, keyboard, octave] = strips();
  assert.equal(strips().length, 3);
  const semitones = strip => [...strip.matchAll(/data-semitone="(\d+)"/g)].map(m => Number(m[1])).sort((a, b) => a - b);
  assert.equal(count(encoders, /data-device="encoder"/g), 4);
  assert.equal(count(encoders, /class="device-encoder-mark"/g), 4);
  assert.deepEqual(semitones(encoders), []);
  assert.deepEqual(semitones(keyboard), [...Array(24).keys()]);
  assert.equal(STRIP_KEYS, 12);
  assert.deepEqual(semitones(octave), [...Array(STRIP_KEYS).keys()]);
  // The player sets the encoders beside the keyboard at one scale, its columns
  // in the proportion of these view boxes (landing.css): the strips share a height.
  assert.deepEqual([viewBox(encoders)[2], viewBox(keyboard)[2]], [332, 572]);
  assert.equal(new Set(strips().map(strip => viewBox(strip)[3])).size, 1);
  // Every strip's view box holds its parts: each key's cell lies inside it.
  for (const strip of [keyboard, octave]) {
    const [x, y, width, height] = viewBox(strip);
    for (const [kx, ky, kw, kh] of keyCells(strip))
      assert.ok(kx >= x && ky >= y && kx + kw <= x + width && ky + kh <= y + height, `${kx},${ky}`);
  }
});

test('a press anywhere in a key\'s cell plays it, and no two cells overlap', () => {
  const cells = keyCells(strips()[1]);
  assert.equal(cells.length, 24);
  for (const [i, [x, y, w, h]] of cells.entries()) for (const [X, Y, W, H] of cells.slice(i + 1))
    assert.ok(x + w <= X || X + W <= x || y + h <= Y || Y + H <= y, `${x},${y} overlaps ${X},${Y}`);
});

test('computer keys A to K play drawn keys at every octave, and those keys\' names give them', () => {
  assert.equal(deviceNote(7, 0), 60);
  assert.equal(DEVICE_LOWEST, 53);
  const shortcuts = DEVICE_KEYS.map(key => shortcutOf(key.semitone)).filter(Boolean);
  assert.deepEqual(shortcuts, ['a','w','s','e','d','f','t','g','y','h','u','j','k']);
  assert.equal(shortcutOf(6), undefined);
  assert.equal(shortcutOf(20), undefined);
});
