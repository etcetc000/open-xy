import {browseKind} from './core.mjs';

// A card's description, at most this many characters. The installer keeps the
// full text; the cap keeps every showcase file within the host's asset limit.
export const DESCRIPTION_LIMIT = 400;
export function cardDescription(text) {
  if (typeof text !== 'string' || text.length <= DESCRIPTION_LIMIT) return text;
  const cut = text.slice(0, DESCRIPTION_LIMIT - 1);
  const space = cut.lastIndexOf(' ');
  return (space > DESCRIPTION_LIMIT / 2 ? cut.slice(0, space) : cut).trimEnd() + '…';
}

// Only browser preview fields reach the landing page, never firmware objects,
// stock content, or machine installation data from the collection.
export function showcaseFromCollection(collection) {
  return {
    machines:(collection.machines ?? []).filter(machine => machine.artwork).map(machine => ({
      id:machine.id, name:machine.name, description:cardDescription(machine.description), kind:browseKind(machine),
      ...(machine.fullCanvas === 1 ? {fullCanvas:1} : {}),
      artwork:machine.artwork, controls:machine.controls, positions:machine.positions, pages:machine.pages, preview:machine.preview,
      source:machine.source,
    })),
  };
}

// A machine the browser can play: a synth or drum with a preview module.
export const isPlayable = machine => Boolean(machine.preview && ['synth','drum'].includes(browseKind(machine)));

export function showcaseFiles(collection) {
  // showcase.json lists every machine without its heavy browser module, with what the
  // All machines page searches, filters and sorts by; a page fetches showcase/<id>.json
  // only for the machines it shows. Every allowed URL is derived from a valid machine ID.
  const valid = machine => /^[a-z][a-z0-9_]{0,31}$/.test(machine.id);
  const listed = (collection.machines ?? []).filter(valid);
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
