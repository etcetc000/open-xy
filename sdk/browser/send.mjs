// Host audition only: how a synth's float output becomes an effect's Q31 send input.
import { physicalValue, shownControls } from './controls.mjs';

export const DEFAULT_BUS_DB = -84;
export const BUS_DB_RANGE = [-108, -6];
export const DEFAULT_BPM = 120;
export const TEMPO_RANGE = [1, 9999];
// An effect's block, and so its latency in the audition, in frames.
export const EFFECT_BLOCK_FRAMES = 64;

// The forward factor: dB below Q31 full scale for one voice at its declared peak (float 0.1).
export function busScale(levelDb) {
  return 2 ** 31 * 10 ** (levelDb / 20) / 0.1;
}

// The dry signal left after a send of amount `send` (0..1) when the effect keeps `dry` of it.
export function dryGain(send, dry) {
  return 1 - send * (1 - dry);
}

// The send track an effect's page is drawn on in the preview: 14, FX I.
const EFFECT_TRACK = 14;

// What an effect's page reads on the device (docs/display.md, Effect pages): its eight
// control words with the four shown positions, the send's track, shift 1 while Shift is
// held on an effect with a shift row, and each shift control's choice (0 beyond the row).
// controls: createControls(definition, {kind: 'effect'}); shown: the parameter each
// position shows, as controls.mjs editedShown and pressedShown keep it.
export function effectPageInput(controls, values, shown, shiftHeld) {
  const words = controls.q31(values);
  const all = controls.validateParameters(values), row = controls.shift;
  const choices = [0, 1, 2, 3].map(i => row[i] ? physicalValue(row[i].mapping, all[row[i].id]) : 0);
  return { input: shownControls(words.slice(0, 8), shown), track: EFFECT_TRACK, shift: shiftHeld && row.length ? 1 : 0, choices };
}
