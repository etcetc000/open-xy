import {createSnapshotService} from './machine-snapshots.mjs';
import {SHOWCASE_UNAVAILABLE, createScreens, loadShowcase, previewFetcher, showCards} from './cards.mjs';
import {byName, pageNumbers, pageOf, requestedPage, pageAnnouncement} from './pagination.mjs';
import {createPreviewDialog} from './preview-dialog.mjs';

const $ = id => document.getElementById(id);
const fetchPreview = previewFetcher(import.meta.env.BASE_URL);
const snapshots = createSnapshotService();
const screens = createScreens({snapshots, fetchPreview});
const preview = createPreviewDialog({snapshots, fetchPreview});
let machines = [];

const pageHref = page => page === 1 ? './machines.html' : './machines.html?page=' + page;

function control(label, page, {current = false, disabled = false, className = ''} = {}) {
  const element = document.createElement(disabled || current ? 'span' : 'a');
  element.className = ('page-link ' + className).trim();
  element.textContent = label;
  if (current) { element.setAttribute('aria-current', 'page'); element.setAttribute('aria-label', `Page ${page}, current`); }
  else if (disabled) element.setAttribute('aria-disabled', 'true');
  else {
    element.href = pageHref(page);
    element.addEventListener('click', event => {
      if (event.button !== 0 || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;
      event.preventDefault();
      history.pushState(null, '', pageHref(page));
      render(page, true);
    });
  }
  return element;
}

function gap() {
  const element = document.createElement('span');
  element.className = 'page-gap'; element.textContent = '…'; element.setAttribute('aria-hidden', 'true');
  return element;
}

function render(requested, moved = false) {
  const {page, pages, start, end} = pageOf(machines.length, requested);
  $('machines-status').textContent = pageAnnouncement(page, pages);
  document.title = (pages > 1 ? `All community machines · Page ${page} · ` : 'All community machines · ') + 'open-xy';
  showCards($('machine-grid'), machines.slice(start, end), {screens, onPreview:preview.open});
  const nav = $('pagination');
  nav.hidden = pages < 2;
  nav.replaceChildren(
    control('← Previous', page - 1, {disabled:page === 1, className:'page-step'}),
    ...pageNumbers(page, pages).map(number => number === null ? gap() : control(String(number), number, {current:number === page})),
    control('Next →', page + 1, {disabled:page === pages, className:'page-step'}));
  if (moved) {
    // A page that fits the window stays put. One scrolled past its first cards (on a
    // phone, say) returns to the top, so the new page starts at its first machine.
    const header = document.querySelector('.site-header').getBoundingClientRect().bottom;
    if ($('machine-grid').getBoundingClientRect().top < header) window.scrollTo({top:0, behavior:'instant'});
    $('machines-title').focus({preventScroll:true});
  }
}

try {
  machines = (await loadShowcase(import.meta.env.BASE_URL)).sort(byName);
  render(requestedPage(location.search));
  window.addEventListener('popstate', () => render(requestedPage(location.search), true));
} catch {
  $('machines-status').textContent = SHOWCASE_UNAVAILABLE;
  $('machines-status').classList.remove('sr-only');
}
window.addEventListener('pagehide', event => {
  preview.close();
  if (!event.persisted) screens.clear();
});
