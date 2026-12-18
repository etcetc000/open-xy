import {createSnapshotService} from './machine-snapshots.mjs';
import {CARD_COUNT, sampleCards, sampleSpotlight} from './showcase.mjs';
import {createSpotlight} from './spotlight.mjs';
import {Audition} from './audition.mjs';
import {SHOWCASE_UNAVAILABLE, createScreens, loadShowcase, previewFetcher, showCards} from './cards.mjs';
import {createPreviewDialog} from './preview-dialog.mjs';

const $ = id => document.getElementById(id);
const fetchPreview = previewFetcher(import.meta.env.BASE_URL);
const snapshots = createSnapshotService();
// The spotlight draws its own screen, so shuffling the cards never touches it.
const spotlight = createSpotlight({root:$('spotlight'), Audition, snapshots, fetchPreview});
const screens = createScreens({snapshots, fetchPreview});
// A card's screen opens that machine in the same player, in a dialog.
const preview = createPreviewDialog({snapshots, fetchPreview});
// Keep existing shared preview links working after the installer moves.
if (location.hash.startsWith('#preview/')) location.replace('./install.html' + location.search + location.hash);
try {
  const machines = await loadShowcase(import.meta.env.BASE_URL);
  const featured = sampleSpotlight(machines);
  spotlight.show(featured);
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
  if (!event.persisted) { spotlight.reset(); screens.clear(); }
});
