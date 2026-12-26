import {createSnapshotService} from './machine-snapshots.mjs';
import {CARD_COUNT, sampleCards, sampleSpotlight} from './showcase.mjs';
import {SHOWCASE_UNAVAILABLE, createScreens, loadShowcase, previewFetcher, showCards, showSpotlight} from './cards.mjs';
import {createPreviewDialog} from './preview-dialog.mjs';
import {startMachineDemo} from './machine-player.mjs';

const $ = id => document.getElementById(id);
const fetchPreview = previewFetcher(import.meta.env.BASE_URL);
const snapshots = createSnapshotService();
// The spotlight's screen is drawn apart from the cards', so shuffling them never
// clears it. Once drawn it plays a silent demo of the machine's animations,
// which takes the place of the drawn snapshot.
let demo;
const spotlightScreens = createScreens({snapshots, fetchPreview});
const screens = createScreens({snapshots, fetchPreview});
// The spotlight's and the cards' screens open that machine's player, in a dialog.
const preview = createPreviewDialog({snapshots, fetchPreview});
// Keep existing shared preview links working after the installer moves, and lead XY Forever's way back (its
// app/from.ts sends open-xy.com/#connect) to Connect.
if (location.hash.startsWith('#preview/') || location.hash === '#connect') location.replace('./install.html' + location.search + location.hash);
try {
  const machines = (await loadShowcase(import.meta.env.BASE_URL)).filter(m => m.artwork);
  if (!machines.length) throw new Error('No machine screens');
  const featured = sampleSpotlight(machines);
  showSpotlight($('spotlight'), featured, {screens:spotlightScreens, onPreview:preview.open})
    .then(shown => {
      if (!shown) return;
      demo = startMachineDemo(shown.machine, shown.screen);
      demo.ready.then(playing => { if (playing) spotlightScreens.clear(); });
    });
  const deal = () => showCards($('machine-grid'), sampleCards(machines, featured.id), {screens, onPreview:preview.open});
  deal();
  // Shuffling changes the cards only when there are more machines than the spotlight and its cards.
  $('shuffle').disabled = machines.length <= CARD_COUNT + 1;
  $('shuffle').onclick = deal;
} catch {
  // Only a failure needs saying: the cards show the collection otherwise.
  $('showcase-status').textContent = SHOWCASE_UNAVAILABLE;
  $('showcase-status').hidden = false;
}
window.addEventListener('pagehide', event => {
  preview.close();
  if (!event.persisted) { demo?.stop(); spotlightScreens.clear(); screens.clear(); }
});
