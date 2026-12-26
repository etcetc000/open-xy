// Line drawings of the OP–XY's playable parts, for the machine player
// (machine-player.mjs): the four encoders and the keyboard, each a strip cut
// from the device's top panel. The panel is a grid of 40-unit cells, 17 across
// and 6 down, with the encoders at the right of its top two rows and the
// keyboard along its bottom two. Their colours are in landing.css.
const U = 40, X0 = 12, Y0 = 12;
const cellX = column => X0 + column * U, cellY = row => Y0 + row * U;
const centre = (column, row) => [cellX(column) + U / 2, cellY(row) + U / 2];

// The four encoders, left to right.
export const DEVICE_ENCODERS = [0, 1, 2, 3].map(i => ({x:cellX(8 + 2 * i) + U, y:cellY(0) + U}));
// The keyboard: white keys along the bottom row from column 3, black keys
// above, on the lines between them. It spans F to E, two octaves of seven
// columns each. `column` is a white key's cell, or the line a black key sits on.
export const DEVICE_KEYS = [
  ...[0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23].map((semitone, i) => ({semitone, black:false, column:3 + i, x:centre(3 + i, 5)[0], y:centre(0, 5)[1]})),
  ...[1, 3, 5, 8, 10, 13, 15, 17, 20, 22].map((semitone, i) => {
    const column = [4, 5, 6, 8, 9, 11, 12, 13, 15, 16][i];
    return {semitone, black:true, column, x:cellX(column), y:centre(0, 4)[1]};
  }),
].sort((a, b) => a.semitone - b.semitone);

const round = value => Math.round(value * 100) / 100;
const panel = (column, row, columns = 1, rows = 1) =>
  `<rect class="device-panel" x="${cellX(column) + 1}" y="${cellY(row) + 1}" width="${columns * U - 2}" height="${rows * U - 2}" rx="4"/>`;
// The panels under the black keys: groups of three and two, as on the device.
const BLACK_PANELS = [[3, 4], [7, 3], [10, 4], [14, 3]];

function encoder({x, y}, i) {
  return panel(8 + 2 * i, 0, 2, 2) +
    `<g class="device-encoder" data-device="encoder" data-index="${i}"><circle cx="${x}" cy="${y}" r="26"/><circle cx="${x}" cy="${y}" r="13"/>` +
    // The mark on the ring, pointing up; the player turns it to the control's value.
    `<line class="device-encoder-mark" x1="${x}" y1="${y - 23}" x2="${x}" y2="${y - 16}"/></g>`;
}

// A key, its cell's panel under a white key, and the whole cell as what a press hits.
function key({semitone, black, column, x, y}) {
  const hit = black ? `x="${x - U / 2}" y="${cellY(4)}"` : `x="${cellX(column)}" y="${cellY(5)}"`;
  return (black ? '' : panel(column, 5)) +
    `<g class="device-key${black ? ' black' : ''}" data-device="key" data-semitone="${semitone}">` +
    `<rect class="device-key-hit" ${hit} width="${U}" height="${U}"/><circle cx="${round(x)}" cy="${round(y)}" r="13"/></g>`;
}

const svg = (className, [x, y, width, height], parts) =>
  `<svg class="device ${className}" viewBox="${x} ${y} ${width} ${height}" xmlns="http://www.w3.org/2000/svg">${parts.join('')}</svg>`;

// The strips' markup, each an <svg> sized by its viewBox, with a margin and an
// outline of its own: the four encoders, the whole keyboard, and the keyboard's
// first octave, F to E (its first seven columns), for a narrow player. The
// parts the player makes playable carry a data-device attribute.
export const STRIP_KEYS = 12;
const MARGIN = 6;
function strip(className, column, row, columns, rows, parts) {
  const box = [cellX(column) - MARGIN, cellY(row) - MARGIN, columns * U + 2 * MARGIN, rows * U + 2 * MARGIN];
  const outline = `<rect class="device-body" x="${box[0] + .75}" y="${box[1] + .75}" width="${box[2] - 1.5}" height="${box[3] - 1.5}" rx="5"/>`;
  return svg(className, box, [outline, ...parts]);
}
export function deviceStripsSvg() {
  const keys = (className, columns) => strip(className, 3, 4, columns, 2, [
    ...BLACK_PANELS.filter(([column]) => column < 3 + columns).map(([column, width]) => panel(column, 4, width, 1)),
    ...DEVICE_KEYS.filter(k => k.column < 3 + columns).map(key)]);
  return strip('device-encoders', 8, 0, 8, 2, DEVICE_ENCODERS.map(encoder)) +
    keys('device-keyboard', 14) + keys('device-octave', 7);
}
