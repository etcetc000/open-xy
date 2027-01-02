import {browseKind, decode64, kitChoices, kitHeader, kitKey, kitMix, kitModel, kitWord, previewModule, requireThat, sha256} from './core.mjs';
import * as Retained from '../sdk/browser/display.mjs';
import {HARDWARE, shownControls} from '../sdk/browser/controls.mjs';

// Cache only frozen frames/SVGs: the temporary WASM instance is released after
// one default-state render, and comparison changes never tick machine code.
export function createSnapshotService({compile = bytes => WebAssembly.compile(bytes),
  PreviewDisplay = Retained.PreviewDisplay, SvgDisplay = Retained.SvgDisplay, headerSvg = Retained.headerSvg} = {}) {
  const machineSnapshots = new WeakMap();
  function render(machine, artwork) {
    // A grayscale design with its own display code (previewModule) renders its own frame under its artwork.
    const module = previewModule(machine, machine.grayscaleCode === true && artwork === machine.grayscaleArtwork ? 'grayscale' : 'colorful');
    const byModule = machineSnapshots.get(machine) ?? new Map();
    machineSnapshots.set(machine, byModule);
    let cached = byModule.get(module);
    if (!cached) {
      const frame = (async () => {
        const wasm = decode64(module.wasm);
        requireThat(await sha256(wasm) === module.sha256, 'Preview module hash mismatch');
        const display = new PreviewDisplay(await compile(wasm));
        const shown = [0, 1, 2, 3], kit = machine.preview.kit;
        if (kit) {
          // A drum kit: its first key as the kit sets it up, the key a new track selects.
          const key = kitKey(display.api, kit, 53), names = kitModel(display.api, kit, key.model);
          const parameters = key.controls.map(kitWord);
          const frame = display.tick(shownControls(parameters, shown), 0, 0, 0, true,
            {held_notes:0, note_off_serial:0}, key.model, 0, kitChoices(kit, key.model), null, kitMix(kit), 0).slice();
          const [titles, values] = kitHeader(names, key.controls, shown);
          return {frame, titles, values};
        }
        const parameters = Object.assign(Array(8).fill(0), machine.preview.defaults);
        // A synth's Shift row (SDK 1.13) at its defaults, not held.
        const row = machine.preview.shift ? [0, 0, [0, 0, 0, 0], null, {pan:0, level:0}, 0,
          {held:0, line:0, values:machine.preview.shift}] : [];
        const track = browseKind(machine) === 'controller' ? HARDWARE.tracks.ExternalCv : HARDWARE.tracks.Track1;
        const frame = display.tick(shownControls(parameters, shown), 0, 0, track, true,
          {held_notes:0, note_off_serial:0}, ...row).slice();
        // A player's absent slot (empty name) keeps an empty value, as on the device.
        return {frame, titles:machine.controls.slice(0, 4).map(title => title.toLowerCase()),
          values:shown.map(slot => machine.preview.player && machine.controls[slot] === '' ? ''
            : String(Math.round(parameters[slot] / 0x7fffffff * 100)))};
      })();
      cached = {frame, artwork:new Map()}; byModule.set(module, cached);
    }
    if (!cached.artwork.has(artwork)) {
      cached.artwork.set(artwork, cached.frame.then(({frame, titles, values}) => {
        const renderer = new SvgDisplay(artwork, machine.preview.graphics);
        renderer.apply(frame);
        // The machine's header text, or the stock header's value. A whole-screen canvas shows none
        // (a whole-screen kit's only while Shift is held), nor a paged player, which draws its own;
        // a player's absent slot shows no caption.
        const none = machine.fullCanvas === 1 || machine.preview.player && machine.pages;
        const header = none ? '' : headerSvg(titles, values.map((value, slot) =>
          machine.preview.player && machine.controls[slot] === '' ? '' : renderer.header[slot] || value));
        return '<svg xmlns="http://www.w3.org/2000/svg" width="480" height="220" viewBox="0 0 480 220">' +
          '<rect width="480" height="220" fill="#000000"/>' + header + renderer.svg() + '</svg>';
      }));
    }
    return cached.artwork.get(artwork);
  }
  // A card's screen: the default page its preview module draws, or, for a machine without one (a player or effect
  // that draws nothing of its own), its artwork as it is in the screen `template`, as the landing page shows it.
  const screen = (machine, artwork, template) => machine.preview ? render(machine, artwork)
    : Promise.resolve(template.replace('</svg>', artwork + '</svg>'));
  return {render, screen};
}
