import {allMachines, browseKind, readPackagePreview, readXymod} from './core.mjs';

// A card's description, at most this many characters. The installer keeps the
// full text; the cap keeps every showcase file within the host's asset limit.
export const DESCRIPTION_LIMIT = 400;
export function cardDescription(text) {
  if (typeof text !== 'string' || text.length <= DESCRIPTION_LIMIT) return text;
  const cut = text.slice(0, DESCRIPTION_LIMIT - 1);
  const space = cut.lastIndexOf(' ');
  return (space > DESCRIPTION_LIMIT / 2 ? cut.slice(0, space) : cut).trimEnd() + '…';
}

// A collection's loadable machines are listed beside its built-in machines, with their preview files (packagePreviews),
// or else the screens their packages carry (packageScreens).
const showcaseMachines = (collection, screens, previews = {}) => allMachines(collection).map(machine =>
  !machine.loadable ? machine : previews[machine.id] ? {...machine, ...previews[machine.id]}
    : screens[machine.id] ? {...machine, artwork:screens[machine.id]} : machine);

// Only browser preview fields reach the landing page, never firmware objects,
// stock content, or machine installation data from the collection.
export function showcaseFromCollection(collection, screens = {}, previews = {}) {
  return {
    machines:showcaseMachines(collection, screens, previews).filter(machine => machine.artwork).map(machine => ({
      id:machine.id, name:machine.name, description:cardDescription(machine.description), kind:browseKind(machine),
      ...(machine.fullCanvas === 1 ? {fullCanvas:1} : {}),
      artwork:machine.artwork, controls:machine.controls, positions:machine.positions, pages:machine.pages, preview:machine.preview,
      source:machine.source,
    })),
  };
}

// A machine the browser can play: a synth or drum with a preview module.
export const isPlayable = machine => Boolean(machine.preview && ['synth','drum'].includes(browseKind(machine)));

// The screen each loadable machine's package holds, by ID, from the published package files. A package has no
// browser preview module, so its machine shows this screen alone.
export async function packageScreens(files) {
  const screens = {};
  // Not a grayscale design's own file (tooling/loadable/xymod.py GRAYSCALE): the page shows the machine's original look.
  for (const {fileName, source} of files.filter(file => file.fileName.endsWith('.xymod') && !file.fileName.endsWith('.grayscale.xymod'))) {
    const {id, content} = await readXymod(new Uint8Array(source), {expectedId:fileName.slice('packages/'.length, -'.xymod'.length)});
    const screen = Object.entries(content).find(([path]) => path.startsWith('display/'))?.[1];  // the machine's own
    if (screen) screens[id] = new TextDecoder().decode(screen);
  }
  return screens;
}

// What each loadable machine's preview file gives it, by ID, from the published files (tools/site_packages.mjs listedPackages):
// its artwork and browser preview, so the landing page plays it as a machine linked into the kit. One whose file is
// missing or fails its checks has none.
export async function packagePreviews(collection, files) {
  const sources = new Map(files.map(file => [file.fileName, file.source]));
  const previews = {};
  for (const machine of allMachines(collection).filter(m => m.loadable && m.previewFile)) {
    const source = sources.get('packages/' + machine.previewFile.file);
    if (!source) continue;
    try { previews[machine.id] = await readPackagePreview(machine, new Uint8Array(source)); } catch { /* its screen alone */ }
  }
  return previews;
}

export function showcaseFiles(collection, screens = {}, previews = {}) {
  // showcase.json lists every machine without its heavy browser module, with what the
  // All machines page searches, filters and sorts by; a page fetches showcase/<id>.json
  // only for the machines it shows. Every allowed URL is derived from a valid machine ID.
  const valid = machine => /^[a-z][a-z0-9_]{0,31}$/.test(machine.id);
  const listed = showcaseMachines(collection, screens, previews).filter(valid);
  const entry = (machine, shown) => ({id:machine.id, name:machine.name, description:cardDescription(machine.description),
    kind:browseKind(machine), source:machine.source, origin:machine.origin, updated:machine.updated, keywords:machine.keywords, ...shown});
  return new Map([
    ['showcase.json', JSON.stringify({machines:[
      ...listed.filter(m => m.artwork).map(m => entry(m, {artwork:true, playable:isPlayable(m)})),
      ...listed.filter(m => !m.artwork).map(m => entry(m, {artwork:false, playable:false}))]})],
    ...showcaseFromCollection({machines:listed}).machines.map(machine => ['showcase/' + machine.id + '.json', JSON.stringify(machine)]),
  ]);
}

// The machines the landing page's hero may feature, by catalog ID: it picks one
// at random on each visit. Edit this list to change them.
export const FEATURED = ['ether', 'ohmonk', 'nightdrive', 'reaction', 'barcode', 'gem', 'nexus', 'twist'];

// The spotlight's machine: one of the featured IDs in the collection the browser
// can play; without one, any playable machine; without that, any machine;
// undefined for no machines.
export function sampleSpotlight(machines, random = Math.random, featured = FEATURED) {
  const playable = machines.filter(machine => machine.playable);
  const chosen = playable.filter(machine => featured.includes(machine.id));
  return sampleMachines(chosen.length ? chosen : playable.length ? playable : machines, 1, random)[0];
}

// The cards under the spotlight: a fresh sample of the other machines on every shuffle.
export const CARD_COUNT = 3;
export function sampleCards(machines, featuredId, random = Math.random) {
  return sampleMachines(machines.filter(machine => machine.id !== featuredId), CARD_COUNT, random);
}

export function sampleMachines(machines, count, random = Math.random) {
  const sample = machines.filter(machine => machine.artwork).slice();
  for (let i = sample.length - 1; i > 0; i--) {
    const j = Math.floor(random() * (i + 1));
    [sample[i], sample[j]] = [sample[j], sample[i]];
  }
  return sample.slice(0, count);
}
