import {createSpotlight} from './spotlight.mjs';
import {Audition} from './audition.mjs';

// The machine preview the landing page and the All machines page open from a
// card's screen: the landing page's spotlight player, in a modal dialog.
const MARKUP = `<div class="hero-instrument">
  <div class="instrument-top"><span>Machine preview</span><button class="preview-close" data-part="close" type="button" aria-label="Close preview">×</button></div>
  <div class="instrument-caption"><h2 id="preview-name" data-part="name"></h2><span class="spotlight-author" data-part="author" hidden></span></div>
  <p class="spotlight-status" data-part="status" role="status"></p>
  <div class="spotlight-console">
    <div class="machine-screen hero-screen" data-part="screen"></div>
    <div class="spotlight-controls" data-part="controls" role="group" aria-label="Machine knobs"></div>
    <div class="spotlight-player" data-part="player" hidden></div>
  </div>
</div>`;

export function createPreviewDialog({snapshots, fetchPreview, document = globalThis.document}) {
  const dialog = document.createElement('dialog');
  dialog.className = 'machine-preview';
  dialog.setAttribute('aria-labelledby', 'preview-name');
  dialog.innerHTML = MARKUP;
  document.body.append(dialog);
  const player = createSpotlight({root:dialog.firstElementChild, Audition, snapshots, fetchPreview, document});
  function open(machine) {
    player.show(machine);
    if (!dialog.open) dialog.showModal();
  }
  // Closing stops the sound and frees the player, however the dialog was closed.
  dialog.addEventListener('close', () => player.reset());
  dialog.querySelector('[data-part="close"]').addEventListener('click', () => dialog.close());
  // A click on the backdrop lands on the dialog itself.
  dialog.addEventListener('click', event => { if (event.target === dialog) dialog.close(); });
  const close = () => { if (dialog.open) dialog.close(); };
  return {open, close};
}
