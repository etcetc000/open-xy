import {MACHINE_KEYWORDS, MACHINE_SORTS} from './core.mjs';
import {KIND_FILTERS} from './browse-controls.mjs';

// The All machines page keeps its filters in its address.

// The filters an address asks for, as core.browseMachines takes them; anything unknown is left out.
export function requestedBrowsing(search) {
  const asked = new URLSearchParams(search), kind = asked.get('kind'), sort = asked.get('sort');
  return {query:asked.get('q') ?? '', kind:Object.hasOwn(KIND_FILTERS, kind) ? kind : 'all',
    keywords:[...new Set(asked.getAll('tag'))].filter(keyword => MACHINE_KEYWORDS.includes(keyword)),
    sort:MACHINE_SORTS.includes(sort) ? sort : 'featured'};
}

// The address of a filtered list, naming only what differs from the whole list.
export function browseHref({query, kind, keywords, sort}) {
  const asked = new URLSearchParams();
  if (query.trim()) asked.set('q', query.trim());
  if (kind !== 'all') asked.set('kind', kind);
  for (const keyword of keywords) asked.append('tag', keyword);
  if (sort !== 'featured') asked.set('sort', sort);
  return './machines.html' + (String(asked) && '?' + asked);
}
