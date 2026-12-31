// The machine card the landing page and the All machines page share: its screen,
// which opens the machine's preview, then its kind, name, author and description.
const KINDS = {synth:'Synthesizer', drum:'Drum machine', sample:'Sample engine', effect:'Effect', player:'Player', controller:'Aux controller'};

export const node = (document, tag, text, className) => {
  const element = document.createElement(tag);
  if (text !== undefined) element.textContent = text;
  if (className) element.className = className;
  return element;
};

// A machine's screen as a button that opens its preview, showing a placeholder
// until createScreens draws it. A machine the browser can't play (showcase.json's
// playable: false: effects, sample engines, note players) opens a preview of the
// screen alone.
export function screenButton(machine, {onPreview, document = globalThis.document}) {
  const screen = node(document, 'div', undefined, 'machine-screen');
  screen.append(node(document, 'p', 'Loading screen…', 'screen-placeholder'));
  const play = node(document, 'button', undefined, 'machine-screen-button');
  play.type = 'button'; play.setAttribute('aria-label', (machine.playable === false ? 'Preview the screen of ' : 'Play ') + machine.name);
  play.onclick = () => onPreview(machine);
  play.append(screen);
  return {play, screen};
}

// A card: its screen button, then its kind (marked when only its screen can be
// previewed), name, author and description.
export function machineCard(machine, {onPreview, document = globalThis.document}) {
  const screenOnly = machine.artwork !== false && machine.playable === false;
  const article = node(document, 'article', undefined, 'machine-card');
  const {play, screen} = machine.artwork === false
    ? {play:node(document, 'div', 'Stock screen', 'machine-screen screen-placeholder')}
    : screenButton(machine, {onPreview, document});
  const kind = KINDS[machine.kind] ?? 'Machine';
  article.append(play, node(document, 'span', screenOnly ? kind + ' · Screen preview' : kind, 'machine-kind'), node(document, 'h3', machine.name));
  const source = sourceLink(machine, 'machine-source', document);
  if (source) article.append(source);
  else article.append(node(document, 'span', '', 'machine-source')); // keeps every card the same height
  article.append(node(document, 'p', machine.description));
  return {article, screen};
}

// Replaces a grid's cards with these machines', drawing each screen as its preview arrives:
// at once, or with `lazy`, for a long grid, as the card nears the view.
export function showCards(grid, machines, {screens, onPreview, lazy = false, document = globalThis.document}) {
  screens.clear();
  grid.replaceChildren(...machines.map(machine => {
    const {article, screen} = machineCard(machine, {onPreview, document});
    if (screen) screens[lazy ? 'renderNear' : 'render'](machine, screen);
    return article;
  }));
}

// "by <author>", linking to the machine's public repository in a new tab: the
// maintainer, or the repository's owner. Without a repository on GitHub it is
// undefined, or with `plain` the maintainer's name as text. A card, the
// spotlight and the machine preview (machine-player.mjs) credit authors this way.
export function sourceLink(machine, className, document, {plain = false} = {}) {
  const {repository, maintainer} = machine.source ?? {};
  if (!repository?.startsWith('https://github.com/')) return plain && maintainer ? node(document, 'span', 'by ' + maintainer, className) : undefined;
  const link = node(document, 'a', 'by ' + (maintainer || repository.split('/')[3]), className);
  link.href = repository; link.target = '_blank'; link.rel = 'noopener noreferrer';
  return link;
}

// The landing page's spotlight: one machine's screen, larger, as a button that
// opens its preview like a card's, with its name and author below; the author
// links to the machine's repository, as on a card. Resolves to
// the full machine and its screen once the screen is drawn, or null.
export async function showSpotlight(root, machine, {screens, onPreview, document = globalThis.document}) {
  const {play, screen} = screenButton(machine, {onPreview, document});
  const caption = node(document, 'p', undefined, 'spotlight-caption');
  caption.append(node(document, 'span', machine.name, 'spotlight-name'));
  const author = sourceLink(machine, 'spotlight-author', document, {plain:true});
  if (author) caption.append(author);
  root.replaceChildren(play, caption);
  const full = await screens.render(machine, screen);
  return full ? {machine:full, screen} : null;
}

export async function fetchJson(url) {
  const response = await fetch(url);
  if (!response.ok) throw new Error('Unavailable: ' + url);
  return response.json();
}

// The public list of machines (showcase.json): what a card says, never firmware.
export async function loadShowcase(base) {
  const {machines} = await fetchJson(base + 'showcase.json');
  if (!machines.length) throw new Error('No machines');
  return machines;
}
export const SHOWCASE_UNAVAILABLE = 'Machine previews are unavailable. Open the installer to explore the collection.';

// Fetches a machine's public preview (showcase/<id>.json) once while it is among the
// `keep` most recently used; a failed request is forgotten so a later attempt can retry it.
export function previewFetcher(base, keep = 24) {
  const previews = new Map();
  return id => {
    let preview = previews.get(id);
    if (preview) previews.delete(id);
    else preview = fetchJson(base + 'showcase/' + encodeURIComponent(id) + '.json')
      .catch(error => { if (previews.get(id) === preview) previews.delete(id); throw error; });
    // A Map keeps insertion order, so its first key is the least recently used.
    previews.set(id, preview);
    if (previews.size > keep) previews.delete(previews.keys().next().value);
    return preview;
  };
}

// Draws card screens from each machine's public preview. render() returns the full
// machine, or null when it failed or clear() ran before it finished. renderNear()
// waits until the screen is within a window's height of the view.
export function createScreens({snapshots, fetchPreview, document = globalThis.document}) {
  const urls = new Set();
  let generation = 0;
  async function render(machine, host) {
    const drawn = generation, current = () => drawn === generation;
    try {
      const full = await fetchPreview(machine.id);
      if (!current()) return null;
      const svg = full.preview ? await snapshots.render(full, full.artwork)
        : '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 220">' + full.artwork + '</svg>';
      if (!current()) return null;
      // Image decoding keeps artwork inert, including static-only fallback assets.
      const url = URL.createObjectURL(new Blob([svg], {type:'image/svg+xml'}));
      urls.add(url);
      const image = node(document, 'img');
      image.src = url; image.alt = full.name + ' machine screen';
      image.width = 480; image.height = 220;
      host.replaceChildren(image);
      return full;
    } catch {
      if (current()) host.replaceChildren(node(document, 'p', 'Screen preview unavailable. Explore this machine in the installer.', 'screen-placeholder'));
      return null;
    }
  }
  const waiting = new Map();
  let observer;
  function renderNear(machine, host) {
    observer ??= new IntersectionObserver(entries => {
      for (const {target, isIntersecting} of entries) {
        if (!isIntersecting || !waiting.has(target)) continue;
        observer.unobserve(target);
        render(waiting.get(target), target);
        waiting.delete(target);
      }
    }, {rootMargin:'100% 0px'});
    waiting.set(host, machine);
    observer.observe(host);
  }
  // Forgets the screens drawn so far: their images are released, and one still loading or waiting is dropped.
  const clear = () => { generation++; observer?.disconnect(); waiting.clear(); urls.forEach(url => URL.revokeObjectURL(url)); urls.clear(); };
  return {render, renderNear, clear};
}
