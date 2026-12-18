// The machine card the landing page and the All machines page share: its screen,
// which opens the machine's preview, then its kind, name, author and description.
const KINDS = {synth:'Synthesizer', drum:'Drum machine', sample:'Sample engine', effect:'Effect', player:'Player'};

export const node = (document, tag, text, className) => {
  const element = document.createElement(tag);
  if (text !== undefined) element.textContent = text;
  if (className) element.className = className;
  return element;
};

// A card whose screen shows a placeholder until createScreens draws it.
export function machineCard(machine, {onPreview, document = globalThis.document}) {
  const article = node(document, 'article', undefined, 'machine-card');
  const screen = node(document, 'div', undefined, 'machine-screen');
  screen.append(node(document, 'p', 'Loading screen…', 'screen-placeholder'));
  const play = node(document, 'button', undefined, 'machine-screen-button');
  play.type = 'button'; play.setAttribute('aria-label', 'Play ' + machine.name);
  play.onclick = () => onPreview(machine);
  play.append(screen);
  article.append(play, node(document, 'span', KINDS[machine.kind] ?? 'Machine', 'machine-kind'), node(document, 'h3', machine.name));
  if (machine.source?.repository?.startsWith('https://github.com/')) {
    const source = node(document, 'a', 'by ' + (machine.source.maintainer || machine.source.repository.split('/')[3]), 'machine-source');
    source.href = machine.source.repository; source.target = '_blank'; source.rel = 'noopener noreferrer';
    article.append(source);
  } else article.append(node(document, 'span', '', 'machine-source')); // keeps every card the same height
  article.append(node(document, 'p', machine.description));
  return {article, screen};
}

// Replaces a grid's cards with these machines', drawing each screen as its preview arrives.
export function showCards(grid, machines, {screens, onPreview, document = globalThis.document}) {
  screens.clear();
  grid.replaceChildren(...machines.map(machine => {
    const {article, screen} = machineCard(machine, {onPreview, document});
    screens.render(machine, screen);
    return article;
  }));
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
// machine, or null when it failed or clear() ran before it finished.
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
  // Forgets the screens drawn so far: their images are released, and one still loading is dropped.
  const clear = () => { generation++; urls.forEach(url => URL.revokeObjectURL(url)); urls.clear(); };
  return {render, clear};
}
