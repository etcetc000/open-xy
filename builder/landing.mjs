import {createSnapshotService} from './machine-snapshots.mjs';
import {sampleSpotlight} from './showcase.mjs';
import {createSpotlight} from './spotlight.mjs';
import {Audition} from './audition.mjs';

const $ = id => document.getElementById(id);
const snapshots = createSnapshotService();
const urls = new Set();
const previews = new Map();
const spotlight = createSpotlight({Audition,elements:{screen:$('spotlight-screen'),controls:$('spotlight-controls'),
  keyboard:$('spotlight-keyboard'),status:$('spotlight-status'),panel:$('spotlight-player'),
  volume:$('spotlight-volume'),stop:$('spotlight-stop')}});
// Keep existing shared preview links working after the installer moves.
if (location.hash.startsWith('#preview/')) location.replace('./install.html' + location.search + location.hash);
const kind = machine => ({synth:'Synthesizer', drum:'Drum machine', sample:'Sample engine', effect:'Effect', player:'Player'})[machine.kind] ?? 'Machine';
const previewLink = machine => './install.html#preview/machines/' + encodeURIComponent(machine.id);
const node = (tag, text, className) => {
  const element = document.createElement(tag);
  if (text !== undefined) element.textContent = text;
  if (className) element.className = className;
  return element;
};
let revision = 0;
async function screen(machine, host, ticket, playable = false) {
  try {
    if (!previews.has(machine.id)) previews.set(machine.id, fetch(import.meta.env.BASE_URL + 'showcase/' + encodeURIComponent(machine.id) + '.json')
      .then(response => { if (!response.ok) throw new Error('Preview unavailable'); return response.json(); })
      .catch(error => { previews.delete(machine.id); throw error; }));
    machine = await previews.get(machine.id);
    if (ticket !== revision) return;
    const svg = machine.preview ? await snapshots.render(machine, machine.artwork)
      : '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 220">' + machine.artwork + '</svg>';
    if (ticket !== revision) return;
    // Image decoding keeps artwork inert, including static-only fallback assets.
    const url = URL.createObjectURL(new Blob([svg], {type:'image/svg+xml'}));
    urls.add(url);
    const image = node('img');
    image.src = url; image.alt = machine.name + ' machine screen';
    image.width = 480; image.height = 220;
    host.replaceChildren(image);
    if (playable) await spotlight.load(machine);
  } catch {
    if (ticket === revision) host.replaceChildren(node('p', 'Screen preview unavailable. Explore this machine in the installer.', 'screen-placeholder'));
  }
}
function show(machines) {
  const ticket = ++revision;
  spotlight.reset();
  urls.forEach(url => URL.revokeObjectURL(url)); urls.clear();
  const [featured, ...rest] = sampleSpotlight(machines);
  if (!featured) return;
  $('spotlight-name').textContent = featured.name;
  const author = featured.source?.maintainer;
  $('spotlight-author').textContent = author ? 'by ' + author : '';
  $('spotlight-author').hidden = !author;
  $('spotlight-screen').replaceChildren(node('p', 'Loading screen…', 'screen-placeholder'));
  screen(featured, $('spotlight-screen'), ticket, true);
  $('machine-grid').replaceChildren();
  for (const machine of rest) {
    const article = node('article', undefined, 'machine-card');
    const link = node('a'); link.href = previewLink(machine);
    const display = node('div', undefined, 'machine-screen');
    display.append(node('p', 'Loading screen…', 'screen-placeholder'));
    const heading = node('h3', machine.name);
    const arrow = node('span', '↗'); arrow.setAttribute('aria-hidden', 'true'); heading.append(arrow);
    link.append(display, node('span', kind(machine), 'machine-kind'), heading);
    article.append(link);
    if (machine.source?.repository?.startsWith('https://github.com/')) {
      const source = node('a', 'by ' + (machine.source.maintainer || machine.source.repository.split('/')[3]), 'machine-source');
      source.href = machine.source.repository; source.target = '_blank'; source.rel = 'noopener noreferrer'; article.append(source);
    }
    article.append(node('p', machine.description));
    $('machine-grid').append(article);
    screen(machine, display, ticket);
  }
  $('showcase-status').textContent = `Showing ${Math.min(4, machines.length)} of ${machines.length} machines with custom screens.`;
}
try {
  $('showcase-status').textContent = 'Loading the machine collection…';
  // A public projection of the configured collection; no firmware is requested.
  const response = await fetch(import.meta.env.BASE_URL + 'showcase.json', {cache:'no-store'});
  if (!response.ok) throw new Error('Collection unavailable');
  const {machines} = await response.json();
  if (!machines.length) throw new Error('No custom screens');
  show(machines);
  $('shuffle').disabled = machines.length < 2;
  $('shuffle').onclick = () => show(machines);
} catch {
  $('showcase-status').textContent = 'Machine previews are unavailable. Open the installer to explore the collection.';
}
window.addEventListener('pagehide', event => {
  if (!event.persisted) { urls.forEach(url => URL.revokeObjectURL(url)); urls.clear(); }
});
