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
      id:machine.id, name:machine.name, description:cardDescription(machine.description), kind:machine.kind,
      artwork:machine.artwork, controls:machine.controls, positions:machine.positions, pages:machine.pages, preview:machine.preview,
      source:machine.source,
    })),
  };
}

export function showcaseFiles(collection) {
  const {machines} = showcaseFromCollection(collection);
  // Fetch heavy browser modules only for the random sample, rather than the
  // entire catalog. Every allowed URL is derived from a valid machine ID.
  const eligible = machines.filter(machine => /^[a-z][a-z0-9_]{0,31}$/.test(machine.id));
  return new Map([
    ['showcase.json', JSON.stringify({machines:eligible.map(({id,name,description,kind,source,preview}) =>
      ({id,name,description,kind,source,artwork:true,playable:Boolean(preview && ['synth','drum'].includes(kind))}))})],
    ...eligible.map(machine => ['showcase/' + machine.id + '.json', JSON.stringify(machine)]),
  ]);
}

export function sampleSpotlight(machines, random = Math.random) {
  const playable = machines.filter(machine => machine.playable && machine.artwork);
  const [featured] = sampleMachines(playable.length ? playable : machines,1,random);
  return featured ? [featured,...sampleMachines(machines.filter(machine => machine.id !== featured.id),3,random)] : [];
}

export function sampleMachines(machines, count = 4, random = Math.random) {
  const sample = machines.filter(machine => machine.artwork).slice();
  for (let i = sample.length - 1; i > 0; i--) {
    const j = Math.floor(random() * (i + 1));
    [sample[i], sample[j]] = [sample[j], sample[i]];
  }
  return sample.slice(0, count);
}
