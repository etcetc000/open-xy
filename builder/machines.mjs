import {createSnapshotService} from './machine-snapshots.mjs';
import {SHOWCASE_UNAVAILABLE, createScreens, loadShowcase, previewFetcher, showCards} from './cards.mjs';
import {browseHref, requestedBrowsing} from './browse-address.mjs';
import {createBrowseControls} from './browse-controls.mjs';
import {browseMachines} from './core.mjs';
import {createPreviewDialog} from './preview-dialog.mjs';

const $ = id => document.getElementById(id);
const fetchPreview = previewFetcher(import.meta.env.BASE_URL);
const snapshots = createSnapshotService();
const screens = createScreens({snapshots, fetchPreview});
const preview = createPreviewDialog({snapshots, fetchPreview});
// How the list is searched, filtered and sorted. The address holds it too, so a filtered
// list can be shared and Back returns to the one before.
const browsing = requestedBrowsing(location.search);
const controls = createBrowseControls({search:$('machine-search'), sort:$('machine-sort'), kinds:$('kind-filters'),
  keywords:$('keyword-filters')}, browsing, {lines:1, onChange:({typing}) => typing ? typed() : filtered()});
// Typing waits for a pause before drawing cards; each other change is a step in the history.
const TYPING_PAUSE = 150;
let machines = [], shown = '', pause;
function typed() {
  clearTimeout(pause);
  pause = setTimeout(() => { history.replaceState(null, '', browseHref(browsing)); render(); }, TYPING_PAUSE);
}
function filtered() {
  clearTimeout(pause);
  const href = browseHref(browsing);
  // Choosing what is already chosen adds no step.
  if (new URL(href, location.href).href !== location.href) history.pushState(null, '', href);
  render();
}

function render() {
  const found = browseMachines(machines, browsing).map(({m}) => m), key = found.map(m => m.id).join();
  $('browse-result').textContent = controls.filtering() ? `${found.length} of ${machines.length} machines` : '';
  // The same cards stay as they are, screens and all.
  if (key === shown && found.length) return;
  shown = key;
  showCards($('machine-grid'), found, {screens, onPreview:preview.open, lazy:true});
  if (!found.length) $('machine-grid').append(controls.noMatches({onClear() { controls.clear(); filtered(); $('machine-search').focus(); }}));
}

try {
  machines = await loadShowcase(import.meta.env.BASE_URL);
  $('browse').hidden = false;
  controls.offer(machines);
  render();
  window.addEventListener('popstate', () => {
    clearTimeout(pause);
    Object.assign(browsing, requestedBrowsing(location.search));
    controls.offer(machines);
    render();
  });
  // The keywords that fit their line are measured again in the page's own font.
  document.fonts.ready.then(controls.sync);
} catch {
  $('machines-status').textContent = SHOWCASE_UNAVAILABLE;
  $('machines-status').classList.remove('sr-only');
}
window.addEventListener('pagehide', event => {
  preview.close();
  if (!event.persisted) screens.clear();
});
