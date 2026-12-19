import {createMachinePlayer} from './machine-player.mjs';
import {Audition} from './audition.mjs';

// The machine preview the landing page and the All machines page open from a
// machine's screen (the spotlight's or a card's): the machine player, in a modal dialog.
export function createPreviewDialog({snapshots, fetchPreview, document = globalThis.document}) {
  const dialog = document.createElement('dialog');
  dialog.className = 'machine-preview';
  dialog.setAttribute('aria-labelledby', 'preview-name');
  const root = document.createElement('div');
  dialog.append(root);
  document.body.append(dialog);
  // The player is built when a preview first opens: most visits never open one.
  let player;
  function open(machine) {
    player ??= createMachinePlayer({root, label:'Machine preview', headingId:'preview-name',
      onClose:() => dialog.close(), Audition, snapshots, fetchPreview, document});
    player.show(machine);
    if (!dialog.open) dialog.showModal();
  }
  // Closing stops the sound and frees the player, however the dialog was closed.
  dialog.addEventListener('close', () => player?.reset());
  // A click on the backdrop lands on the dialog itself.
  dialog.addEventListener('click', event => { if (event.target === dialog) dialog.close(); });
  const close = () => { if (dialog.open) dialog.close(); };
  return {open, close};
}
