import {MACHINE_KEYWORDS, browseKind, keywordsByUse} from './core.mjs';

// The controls that search, sort and filter a list of machines, shared by the installer's
// gallery (app.mjs) and the All machines page (machines.mjs). core.browseMachines does the
// matching and sorting from the same state: {query, kind, keywords, sort}.
export const KIND_FILTERS = {all: 'All', synth: 'Synths', drum: 'Drums', sample: 'Samplers', effect: 'Effects',
  player: 'Players', controller: 'Controllers'};
// One for each of core.MACHINE_SORTS.
export const SORT_LABELS = {featured: 'Open-XY first', name: 'Name', author: 'Author', kind: 'Kind', updated: 'Recently updated'};

// Fills `sort`, `kinds` and `keywords` and keeps them, and the `search` box, matched to
// `browsing`, which it changes in place. onChange({typing}) follows each change a visitor
// makes. Keywords take at most `lines` lines.
export function createBrowseControls({search, sort, kinds, keywords}, browsing, {onChange, lines, document = globalThis.document}) {
  const make = (tag, text, className) => {
    const element = document.createElement(tag);
    if (text !== undefined) element.textContent = text;
    if (className) element.className = className;
    return element;
  };
  const button = (text, className) => Object.assign(make('button', text, className), {type: 'button'});
  let kindButtons = [], chips = [], more = null, giving = [], expanded = false, fittedWidth = 0;

  sort.replaceChildren(...Object.entries(SORT_LABELS).map(([value, label]) => Object.assign(make('option', label), {value})));
  sort.value = browsing.sort;
  search.oninput = event => { browsing.query = event.target.value; onChange({typing: true}); };
  sort.onchange = event => { browsing.sort = event.target.value; onChange({typing: false}); };
  const changed = () => { sync(); onChange({typing: false}); };

  // Keywords stay in alphabetical order: when they pass the line limit the least used
  // (core.keywordsByUse) give way first, a keyword in use as a filter always shows, and
  // "+N more" shows the rest. Fitted again when the row's width changes, including when it
  // first appears (a hidden row has no width to measure).
  function fit() {
    if (!more) return;
    chips.forEach(chip => chip.hidden = false);
    more.hidden = true;
    fittedWidth = keywords.clientWidth;
    if (!fittedWidth || !chips.length) return;
    const gap = parseFloat(globalThis.getComputedStyle?.(keywords).rowGap) || 0;
    const limit = lines * chips[0].offsetHeight + (lines - 1) * gap + 1;
    if (keywords.offsetHeight <= limit) return;
    let hidden = 0;
    more.hidden = false;
    const label = () => {
      more.textContent = expanded ? 'Fewer' : '+' + hidden + ' more';
      more.setAttribute('aria-expanded', String(expanded));
      more.setAttribute('aria-label', expanded ? 'Show fewer keywords' : 'Show ' + hidden + ' more keywords');
    };
    label();
    if (expanded) return;
    for (const keyword of giving) {
      if (browsing.keywords.includes(keyword)) continue;
      if (keywords.offsetHeight <= limit && hidden) break;
      chips.find(chip => chip.dataset.keyword === keyword).hidden = true;
      hidden++;
      label();
    }
  }
  if (typeof ResizeObserver === 'function') new ResizeObserver(() => {
    if (keywords.clientWidth !== fittedWidth) fit();
  }).observe(keywords);

  // Matches the controls to `browsing`, after the page changes it or its fonts load.
  function sync() {
    search.value = browsing.query;
    sort.value = browsing.sort;
    for (const b of kindButtons) b.setAttribute('aria-pressed', String(b.dataset.filter === browsing.kind));
    for (const chip of chips) chip.setAttribute('aria-pressed', String(browsing.keywords.includes(chip.dataset.keyword)));
    fit();
  }

  // Offers the keywords `machines` have, with their counts, and the kinds `all` have,
  // dropping a filter that is no longer offered.
  function offer(machines, all = machines) {
    const present = new Set(all.map(browseKind));
    if (!present.has(browsing.kind)) browsing.kind = 'all';
    kindButtons = Object.entries(KIND_FILTERS).filter(([kind]) => kind === 'all' || present.has(kind)).map(([kind, label]) => {
      const choice = button(label); choice.dataset.filter = kind;
      choice.onclick = () => { browsing.kind = kind; changed(); };
      return choice;
    });
    kinds.replaceChildren(...kindButtons);
    const used = keywordsByUse(machines), counts = new Map(used.map(({keyword, count}) => [keyword, count]));
    giving = used.map(({keyword}) => keyword).filter(keyword => MACHINE_KEYWORDS.includes(keyword)).reverse();
    const offered = MACHINE_KEYWORDS.filter(keyword => counts.has(keyword));
    browsing.keywords = browsing.keywords.filter(keyword => offered.includes(keyword));
    chips = offered.map(keyword => {
      const chip = button(keyword, 'keyword-filter'), count = counts.get(keyword); chip.dataset.keyword = keyword;
      const counted = make('span', String(count), 'keyword-count'); counted.setAttribute('aria-hidden', 'true');
      chip.append(counted); chip.setAttribute('aria-label', keyword + ', ' + count + (count === 1 ? ' machine' : ' machines'));
      chip.onclick = () => {
        browsing.keywords = browsing.keywords.includes(keyword) ? browsing.keywords.filter(k => k !== keyword) : [...browsing.keywords, keyword];
        changed();
      };
      return chip;
    });
    more = button(undefined, 'keyword-more'); more.hidden = true;
    more.onclick = () => { expanded = !expanded; fit(); more.focus(); };
    keywords.hidden = !offered.length;
    keywords.replaceChildren(...chips, more);
    sync();
  }

  // Shows every machine again, in the order chosen.
  function clear() { Object.assign(browsing, {query: '', kind: 'all', keywords: []}); sync(); }
  const filtering = () => Boolean(browsing.query.trim() || browsing.kind !== 'all' || browsing.keywords.length);

  // Stands in for the list when nothing matches.
  function noMatches({message = 'No machines match.', onClear}) {
    const empty = make('p', message, 'machine-empty'), reset = button('Clear filters', 'text-button');
    reset.onclick = onClear;
    empty.append(' ', reset);
    return empty;
  }
  return {offer, sync, clear, filtering, noMatches};
}
