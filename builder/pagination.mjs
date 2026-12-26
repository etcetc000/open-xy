// The All machines page: six cards a page (three across, two down), the page number in the address.
export const PAGE_SIZE = 6;

// The page `?page=N` asks for: a positive whole number, otherwise the first.
export function requestedPage(search) {
  const value = new URLSearchParams(search).get('page');
  return value && /^[1-9]\d*$/.test(value) ? Number(value) : 1;
}

// Which machines a requested page shows: `start` to `end` (exclusive). A page past the last shows the first.
export function pageOf(count, page) {
  const pages = Math.max(1, Math.ceil(count / PAGE_SIZE));
  const shown = page <= pages ? page : 1;
  return {page:shown, pages, start:(shown - 1) * PAGE_SIZE, end:Math.min(count, shown * PAGE_SIZE)};
}

// The numbered page links: at most seven, so the row stays on one line. The first
// and last page always show, with the current page and its neighbours; null marks a gap.
export function pageNumbers(page, pages) {
  const range = (from, to) => Array.from({length:to - from + 1}, (_, i) => from + i);
  if (pages <= 7) return range(1, pages);
  if (page <= 4) return [...range(1, 5), null, pages];
  if (page >= pages - 3) return [1, null, ...range(pages - 4, pages)];
  return [1, null, page - 1, page, page + 1, null, pages];
}

const label = machine => String(machine.name ?? machine.id ?? '');
export const byName = (a, b) => label(a).localeCompare(label(b), undefined, {sensitivity:'base', numeric:true});

// Read out to screen readers when the page changes; nothing shows on screen.
export const pageAnnouncement = (page, pages) => pages > 1 ? `Page ${page} of ${pages}` : '';
