import * as Graphics from '../sdk/browser/graphics.mjs';
import {Facts, View, homeAddress, hotCodeStep, sha256Sync, translatePlan, unplace} from './hot_code.mjs';
export const artworkForGraphics = Graphics.artworkForGraphics;
export const selectArtwork = Graphics.selectArtwork;

// Browser-only linker and container writer for a maintainer-curated kit.
// No compiler, device access, network requests, or arbitrary address input.
// Every firmware rule (edits, hooks, identity ranges, catalog offsets, table
// bytes) comes from the reviewed profile, authenticated by this digest. The
// Python SDK reads the same constant.
// The init preset's authored settings, shared with tooling.adapters.default_preset
// (write_builder inlines this same file's content for the offline export).
import DEFAULT_PRESET_TEMPLATE from '../tooling/default_preset.json' with { type: 'json' };
export const PROFILE_SHA256 = 'efc8bafab7a4a9e17b017ef27b42b2a5f4e34512b99a78ae48e2495dc82be74c';
export const FULL_MEMORY_MAP_SHA256 = 'b22be6b02a05ea1a94048205ea66ed44af05f503f9b22505628e83e89319ae44';
export function requireThat(ok, message) { if (!ok) throw new Error(message); }
const check = requireThat;
const utf8 = new TextEncoder();
const decoder = new TextDecoder('utf-8', {fatal: true});
const align = (n, a) => Math.ceil(n / a) * a;
const hex = bytes => Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('');
const unhex = s => {
  check(typeof s === 'string' && /^(?:[a-f0-9]{2})+$/.test(s), 'Invalid hex bytes');
  return Uint8Array.from(s.match(/../g), b => parseInt(b, 16));
};
// A loop, not Uint8Array.from with a map function: 25 times faster on a large kit's objects.
export const decode64 = s => { const b = atob(s), out = new Uint8Array(b.length); for (let i = 0; i < b.length; i++) out[i] = b.charCodeAt(i); return out; };
export const sha256 = async bytes => hex(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes)));
export const equal = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
function view(bytes) { return new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength); }
function join(parts) {
  const output = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0; for (const p of parts) { output.set(p, at); at += p.length; } return output;
}

// Only ET_REL objects exported by the maintainer are accepted. SHF_MERGE,
// SHF_STRINGS and COMDAT groups are removed by the exporter, identically for GNU
// and this linker.
export function readObject(bytes) {
  check(bytes.length >= 52 && bytes.length <= 2 ** 20, 'Object size outside bounds');
  const d = view(bytes), u16 = at => d.getUint16(at, true), u32 = at => d.getUint32(at, true);
  check(hex(bytes.subarray(0, 6)) === '7f454c460101' && u16(16) === 1 && u16(18) === 106,
    'Expected a Blackfin relocatable object');
  const start = u32(32), count = u16(48), namesIndex = u16(50);
  check(u16(46) === 40 && count > 0 && count < 4096 && namesIndex < count && start + count * 40 <= bytes.length,
    'Invalid object section table');
  const sections = Array.from({length: count}, (_, index) => {
    const at = start + index * 40;
    const s = {index, nameOffset: u32(at), type: u32(at + 4), flags: u32(at + 8),
      offset: u32(at + 16), size: u32(at + 20), link: u32(at + 24), info: u32(at + 28),
      alignment: u32(at + 32) || 1, stride: u32(at + 36)};
    check(s.size <= 2 ** 20 && s.alignment <= 4096 && (s.alignment & (s.alignment - 1)) === 0,
      'Invalid object section size/alignment');
    check(s.type === 8 || s.offset + s.size <= bytes.length, 'Object section exceeds file');
    s.data = s.type === 8 ? new Uint8Array() : bytes.subarray(s.offset, s.offset + s.size);
    return s;
  });
  const string = (table, at) => {
    check(at < table.length, 'Invalid object string offset');
    const end = table.indexOf(0, at); check(end >= at, 'Unterminated object string');
    return decoder.decode(table.subarray(at, end));
  };
  const groups = ['text', 'rodata', 'data', 'bss'];
  for (const s of sections) {
    s.name = string(sections[namesIndex].data, s.nameOffset);
    if (!(s.flags & 2)) continue;
    check(!(s.flags & ~7), 'Unsupported allocated section flags');
    const n = s.name;
    s.group = /^(\.rodata(?:\.|$)|\.data\.rel\.ro(?:\.|$))/.test(n) ? 'rodata'
      : /^(\.data(?:\.|$)|\.sdata(?:\.|$))/.test(n) ? 'data'
      : /^(\.bss(?:\.|$)|\.sbss(?:\.|$))/.test(n) ? 'bss'
      : /^\.text(?:\.|$)/.test(n) ? 'text' : null;
    check(groups.includes(s.group) && s.type === (s.group === 'bss' ? 8 : 1),
      'Unsupported allocated section: ' + n);
  }
  const tables = sections.filter(s => s.type === 2);
  check(tables.length === 1, 'Expected one symbol table');
  const table = tables[0];
  check(table.stride === 16 && table.size % 16 === 0 && table.link < count, 'Invalid symbol table');
  const symbols = Array.from({length: table.size / 16}, (_, i) => {
    const at = table.offset + i * 16, info = bytes[at + 12], section = u16(at + 14);
    check(section < count || section === 0xfff1, 'COMMON and extended symbol sections are unsupported');
    return {name: string(sections[table.link].data, u32(at)), value: u32(at + 4), size: u32(at + 8),
      binding: info >> 4, type: info & 15, section};
  });
  const relocations = [], touched = new Set();
  for (const s of sections) {
    check(s.type !== 9, 'REL without explicit addends is unsupported');
    if (s.type !== 4) continue;
    check(s.link === table.index && s.info < count && s.stride === 12 && s.size % 12 === 0,
      'Invalid relocation table');
    check(sections[s.info].group && sections[s.info].type !== 8, 'Relocation target is not initialized memory');
    for (let at = s.offset; at < s.offset + s.size; at += 12) {
      const info = u32(at + 4), type = info & 255, symbol = info >>> 8;
      check([6, 7, 10, 13, 18].includes(type) && symbol < symbols.length, 'Unsupported relocation');
      const offset = u32(at), size = type === 18 ? 4 : 2;
      check(offset % 2 === 0 && offset + size <= sections[s.info].size &&
        (![10, 13].includes(type) || offset >= 2), 'Relocation exceeds section');
      for (let i = [10, 13].includes(type) ? offset - 2 : offset; i < offset + size; i++) {
        const key = s.info + ':' + i;
        check(!touched.has(key), 'Overlapping relocations'); touched.add(key);
      }
      relocations.push({section: s.info, offset, type, symbol, addend: d.getInt32(at + 8, true)});
    }
  }
  return {sections, symbols, relocations};
}

// The selections the release checks link, as BigInt bit masks over kit.machines (a kit holds more machines than a
// 32-bit mask): the machines the native package links (kit.linked; all of them when they fit) and each machine
// alone. With `every` (OPXY_ALL_SELECTIONS=1, for builder and linker changes), also every combination of Open-XY's
// own machines and each other machine with all of those: that sweep doubles with each official machine.
export const selectionBit = i => 1n << BigInt(i);
export function checkedSelections(machines, linked = machines.map(m => m.id), every = false, includeEmpty = false) {
  const masks = new Set([machines.reduce((mask, m, i) => linked.includes(m.id) ? mask | selectionBit(i) : mask, 0n)]);
  if (includeEmpty) masks.add(0n);
  machines.forEach((_m, i) => masks.add(selectionBit(i)));
  if (every) {
    const core = machines.reduce((mask, m, i) => m.origin === 'official' ? mask | selectionBit(i) : mask, 0n);
    for (let mask = core; mask; mask = (mask - 1n) & core) masks.add(mask);
    machines.forEach((m, i) => { if (!(core & selectionBit(i))) masks.add(core | selectionBit(i)); });
  }
  return [...masks].sort((a, b) => (a < b ? -1 : a > b ? 1 : 0));
}

// The profile's identity rules, as tooling.machines.check_identity applies them.
export function validIdentity(rules, kind, identity) {
  const slot = kind === 'player' ? 'player' : kind === 'effect' ? 'effect' : 'engine';
  if (!identity || typeof identity !== 'object' || Object.keys(identity).sort().join() !== [slot, 'page'].sort().join()) return false;
  const n = identity[slot], page = identity.page;
  if (!Number.isInteger(n) || !Number.isInteger(page)) return false;
  if (kind === 'player') return rules.players.includes(n) && page > rules.page_none && page < rules.pages;
  // An effect is on the stock FX page, or on a relocated page when it draws its own (SDK 1.7).
  if (kind === 'effect') return rules.effects.includes(n) && (page === rules.effect_page || page > rules.page_none && page < rules.pages);
  if (!(n > 0 && n < rules.engines && n !== rules.engine_none && !rules.stock_engines.includes(n))) return false;
  // A sample engine is on a stock sample page, or on a relocated page when it draws its own screen (SDK 1.8).
  return kind === 'sample' ? n > rules.engine_none && (rules.sample_pages.includes(page) || page > rules.page_none && page < rules.pages)
    : ['synth', 'drum'].includes(kind) && page > rules.page_none && page < rules.pages;
}

// The numbers a kit machine asks for (tooling.machines.check_request): valid ones,
// or from SDK 1.5 null for each the layout gives. A sample engine still names its stock
// page (its base) and an effect the FX page.
export function validRequest(rules, kind, identity) {
  if (!identity || typeof identity !== 'object') return false;
  const slot = kind === 'player' ? 'player' : kind === 'effect' ? 'effect' : 'engine';
  if (Object.keys(identity).sort().join() !== [slot, 'page'].sort().join() || identity[slot] !== null)
    return validIdentity(rules, kind, identity);
  // An effect (SDK 1.7) or a sample engine (SDK 1.8) that draws its own page asks for a page as a synth does.
  return kind === 'effect' ? identity.page === rules.effect_page || identity.page === null
    : kind === 'sample' ? rules.sample_pages.includes(identity.page) || identity.page === null
    : ['synth', 'drum', 'player'].includes(kind) && identity.page === null;
}
// Whether a machine that needn't draw (an effect or a sample engine) is on a page of its own:
// tooling.machines.owns_page.
const ownsPage = (rules, kind, page) => kind === 'effect' ? page !== rules.effect_page
  : kind === 'sample' && !rules.sample_pages.includes(page);
// Whether numbers are what a machine asks for: the same fields, equal where it names one.
const fits = (requested, numbers) => Object.keys(requested).length === Object.keys(numbers).length &&
  Object.keys(requested).every(k => requested[k] === null || requested[k] === numbers[k]);
// Stock's own content (tooling/stock_content.py): the profile lists the names stock keeps in
// each content folder. A machine named after one would overwrite stock's file or write into
// stock's folder, and stock can then fail at boot, so the name is refused. Case is ignored,
// as tooling/device.py assumes the device's FAT storage does.
// tooling.screen.CANVAS: a whole-screen canvas's display file before its artwork.
const CANVAS_SVG = '<svg xmlns="http://www.w3.org/2000/svg" width="480" height="220" viewBox="0 0 480 220"></svg>';
// tooling.screen.kit_header: the template's header over a whole-screen drum kit's drawing,
// which its screen shows only while Shift is held: the bar's eight blocks as paths bar_0..bar_7,
// then the template's values and titles groups as they are.
export function canvasKitHeader(template) {
  const bar = /<g id="bar">([\s\S]*?)<\/g>/.exec(template);
  const blocks = bar ? [...bar[1].matchAll(/<rect\b([^>]*)\/>/g)].map((block, i) => {
    const attribute = name => new RegExp(String.raw`\s` + name + '="([^"]*)"').exec(block[1])?.[1];
    const x = Number(attribute('x') ?? 0), width = Number(attribute('width')), height = Number(attribute('height'));
    return `<path id="bar_${i}" d="M${x} 0L${x + width} 0L${x + width} ${height}L${x} ${height}Z" fill="${attribute('fill')}"/>`;
  }) : [];
  const start = template.indexOf('<g id="values">'), end = template.lastIndexOf('</svg>');
  check(blocks.length === 8 && start > 0 && end > start, 'Unexpected screen template header');
  return '<g id="bar">' + blocks.join('') + '</g>\n  ' + template.slice(start, end);
}
export const machineContentPaths = id => [`content/display/${id}.svg`, `content/presets/${id}`,
  `content/samples/${id}`, `content/aux_presets/${id}`];
export function stockContentFile(profile, path) {
  const listed = profile.stock_content;
  check(listed && typeof listed === 'object' && !Array.isArray(listed) &&
    Object.values(listed).every(names => Array.isArray(names) && names.every(n => typeof n === 'string' && n)),
    'The firmware profile lists no stock content names');
  const parts = path.split('/');
  if (parts.length < 3 || parts[0] !== 'content' || !Object.hasOwn(listed, parts[1])) return null;
  const name = listed[parts[1]].find(n => n.toLowerCase() === parts[2].toLowerCase());
  return name === undefined ? null : `content/${parts[1]}/${name}`;
}
const RENAME = 'Stock can fail at boot when its own content is replaced or mixed with another’s. ' +
  'Rename it: names stock uses in content/ are refused, in any letter case.';
// A machine as the builder names it to people: its title (SDK 1.32), else its name (else, unnamed, its ID).
export const machineTitle = m => m.title ?? m.name ?? m.id;
// A machine in a message that needs its exact ID too: its title, then the ID (once, when they are the same).
export const machineLabel = m => machineTitle(m) === m.id ? m.id : `${machineTitle(m)} (${m.id})`;
// A machine ID, whatever its kind: the rule is per ID (tooling.stock_content.check_identity).
export function checkStockId(profile, id, label = id) {
  for (const path of machineContentPaths(id)) {
    const stock = stockContentFile(profile, path);
    check(stock === null, `Machine ${label}: its ID names the OP-XY’s own ${stock}. ` + RENAME);
  }
}
// One file a package installs.
export function checkStockContent(profile, path, owner) {
  const stock = stockContentFile(profile, path);
  if (stock === null) return;
  const replaced = path.toLowerCase() === stock.toLowerCase();
  check(false, `${owner} would install ${path} ` +
    (replaced ? `over the OP-XY’s own ${stock}. ` : `into the OP-XY’s own folder ${stock}. `) + RENAME);
}
// A kit's numbers: each machine asks for valid ones, and fixed numbers (kit.fixed,
// tooling.machines.FIXED_NUMBERS) belong to their own machines and are never shared.
function checkNumbers(kit) {
  const rules = kit.profile.identities;
  check(kit.fixed && typeof kit.fixed === 'object', 'Missing fixed machine numbers');
  check(new Set(kit.machines.map(m => m.id)).size === kit.machines.length, 'Duplicate machine');
  for (const m of kit.machines) {
    check(validRequest(rules, m.kind, m.identity), 'Machine numbers overlap a stock slot or exceed capacity: ' + machineLabel(m));
    check(!Object.hasOwn(kit.fixed, m.id) || fits(m.identity, kit.fixed[m.id]),
      'Fixed machine numbers differ: ' + machineLabel(m));
  }
  // A site's reserved numbers (tooling.machines.check_reserved): valid, one list per machine, none a fixed one's.
  const reserved = kit.reserved ?? [];
  check(Array.isArray(reserved) && reserved.every(r => r && typeof r === 'object' &&
    Object.keys(r).sort().join() === 'machine,numbers' && /^[0-9a-f]{16}$/.test(r.machine) &&
    validIdentity(rules, Object.hasOwn(r.numbers ?? {}, 'player') ? 'player' : Object.hasOwn(r.numbers ?? {}, 'effect')
      ? 'effect' : 'synth', r.numbers)) && new Set(reserved.map(r => r.machine)).size === reserved.length,
    'Invalid reserved machine numbers');
  for (const m of kit.machines) {
    const own = reserved.find(r => r.machine === reservationName(m.id));
    check(own === undefined || fits(m.identity, own.numbers), 'Reserved machine numbers differ: ' + machineLabel(m));
  }
  numberLayout(rules, Object.entries(kit.fixed).map(([id, identity]) => [id, null, identity]), null, [], reserved);
}
// Machine numbers, as tooling.machines.number_layout gives them (tests/fixtures/numbers.json
// holds both). Projects store a track's engine, effect and page numbers, so a machine
// keeps its numbers in a firmware for good. Open-XY's first machines' are fixed (kit.fixed);
// a layout keeps every number it has given out, including to machines since dropped,
// and machines new to it get the numbers they ask for when free (only machines before
// SDK 1.5 ask for any), then each number still missing from the machine's own place in
// the pool (preferred), in ID order, so numbers never depend on the selection's order.
export const LAYOUT_FORMAT = 'opxy-layout/1';
// FNV-1a, 32-bit, of the text's UTF-8 bytes (tooling.machines.fnv1a).
export function fnv1a(text) {
  let value = 0x811c9dc5;
  for (const byte of new TextEncoder().encode(text)) value = Math.imul(value ^ byte, 0x01000193) >>> 0;
  return value;
}
// A pool's numbers in the order a machine new to a layout takes the first free one: from
// FNV-1a of its ID modulo the pool's size, upward and wrapping around.
export function preferred(pool, name) {
  const start = fnv1a(name) % pool.length;
  return [...pool.slice(start), ...pool.slice(0, start)];
}
export function numberPools(rules) {
  const range = (low, high) => Array.from({length: high - low}, (_, i) => low + i);
  return {engine: range(rules.engine_none + 1, rules.engines).filter(n => !rules.stock_engines.includes(n)),
    page: range(rules.page_none + 1, rules.pages), effect: [...rules.effects], player: [...(rules.players ?? [])]};
}
export function occupied(rules, identity) {
  const keys = ['engine', 'effect', 'player'].filter(slot => Object.hasOwn(identity, slot)).map(slot => slot + ' ' + identity[slot]);
  // Stock reads a send track's effect number as its engine: no engine shares it.
  if (Object.hasOwn(identity, 'effect')) keys.push('engine ' + identity.effect);
  if (!rules.sample_pages.includes(identity.page) && identity.page !== rules.effect_page) keys.push('page ' + identity.page);
  return keys;
}
const sameNumbers = (a, b) => Object.keys(a).length === Object.keys(b).length && Object.keys(a).every(k => a[k] === b[k]);
// How a site's reserved numbers (kit.reserved, tooling.machines.site_reserved) name their machine:
// the first 16 hex digits of its ID's SHA-256 (tooling.machines.reserved_name).
export const reservationName = id => sha256Sync(utf8.encode(id)).slice(0, 16);
// The fixed list with the reserved numbers held too: by the machine among `names` they name,
// else by a placeholder ('#' and the digest) left out of the layout (tooling.machines.with_reserved).
function withReserved(fixed, reserved, names) {
  const owners = new Map(names.map(name => [reservationName(name), name]));
  return [...fixed, ...reserved.map(r => [owners.get(r.machine) ?? '#' + r.machine, null, {...r.numbers}])];
}
// The reservations held with this layout (tooling.machines.held_reservations): each, unless the layout lists its
// machine (whose numbers the layout then gives) or gives one of its numbers to a machine that keeps it there. A
// layout from before a reservation may hold its numbers, and projects store them, so the reservation yields: its
// machine is numbered like any other, asking for the reserved numbers that are still free.
export function heldReservations(rules, fixed, reserved, layout) {
  const pools = numberPools(rules), fixedNames = new Set(fixed.map(([name]) => name));
  const fixedEngines = new Set(fixed.filter(([, , identity]) => Object.hasOwn(identity, 'engine')).map(([, , identity]) => identity.engine));
  const listed = new Set(), kept = new Set();
  for (const [name, identity] of Object.entries(layout ?? {})) {
    listed.add(reservationName(name));
    // Numbers numberLayout lets go are not kept: an unusable effect number (with its page), or an engine number
    // among the effect numbers that no fixed machine holds (its machine keeps its page).
    if (fixedNames.has(name) || Object.hasOwn(identity, 'effect') && !pools.effect.includes(identity.effect)) continue;
    const moved = Object.hasOwn(identity, 'engine') && pools.engine.includes(identity.engine) &&
      rules.effects.includes(identity.engine) && !fixedEngines.has(identity.engine);
    for (const key of occupied(rules, identity)) if (!moved || key.startsWith('page ')) kept.add(key);
  }
  return reserved.filter(r => !listed.has(r.machine) && !occupied(rules, r.numbers).some(key => kept.has(key)));
}
// fixed and machines are [id, kind, identity] (requested, null where a machine asks for
// none, for machines); siteNumbers the site's reserved numbers, held as fixed numbers are
// unless the layout comes first (heldReservations);
// labels names machines to people in its errors (by ID where it has none); returns the layout after.
export function numberLayout(rules, fixed, layout, machines, siteNumbers = [], labels = {}) {
  const named = name => Object.hasOwn(labels, name) ? labels[name] : name;
  const held = heldReservations(rules, fixed, siteNumbers, layout);
  // A machine whose reservation yields asks for its reserved numbers, given where still free.
  const asks = new Map(siteNumbers.filter(r => !held.includes(r)).map(r => [r.machine, r.numbers]));
  machines = machines.map(([name, kind, requested]) => [name, kind, {...requested, ...Object.fromEntries(
    Object.entries(asks.get(reservationName(name)) ?? {}).filter(([k]) => requested[k] === null || requested[k] === undefined))}]);
  fixed = withReserved(fixed, held, [...Object.keys(layout ?? {}), ...machines.map(([name]) => name)]);
  const pools = numberPools(rules), numbers = {}, holders = new Map();
  const hold = (name, identity) => {
    for (const key of occupied(rules, identity)) {
      if (!holders.has(key)) holders.set(key, name);
      const holder = holders.get(key);
      check(holder === name, holder.startsWith('#') || name.startsWith('#')
        ? `${named(name)} holds ${key}, which this site reserves for another machine`
        : `${named(name)} and ${named(holder)} both hold ${key} in this layout`);
    }
    numbers[name] = {...identity};
  };
  // An effect number is also held as an engine number (occupied).
  const keys = (slot, n) => [slot + ' ' + n, ...(slot === 'effect' ? ['engine ' + n] : [])];
  // The last page is reserved for an SDK overlay screen: in the pool, so every other
  // machine keeps its own place, never given out, and still valid in a layout that
  // already gave it (validIdentity), as earlier SDKs did (tooling.machines.number_layout).
  // Likewise an engine is never given an effect number: stock reads a send's effect number
  // as an engine number (occupied), so only the fixed machines hold engine numbers there.
  const reserved = (slot, n) => slot === 'page' && n === rules.pages - 1 || slot === 'engine' && rules.effects.includes(n);
  const free = (slot, n) => !reserved(slot, n) && !keys(slot, n).some(key => holders.has(key));
  const take = (name, identity, slot, n) => {
    identity[slot] = n;
    for (const key of keys(slot, n)) holders.set(key, name);
  };
  for (const [name, , identity] of fixed) hold(name, identity);
  const fixedEngines = new Set(fixed.filter(([, , identity]) => Object.hasOwn(identity, 'engine')).map(([, , identity]) => identity.engine));
  const moved = [], released = new Map();
  for (const [name, identity] of Object.entries(layout ?? {})) {
    if (Object.hasOwn(numbers, name))
      check(sameNumbers(numbers[name], identity), `${named(name)} has fixed numbers; the layout gives it others`);
    // An effect number later found unusable on stock is let go and numbered again.
    else if (Object.hasOwn(identity, 'effect') && !pools.effect.includes(identity.effect)) continue;
    // An engine number among the effect numbers, which earlier SDKs gave out (from the engine
    // pool alone), is let go too; a fixed machine's is never another's, and a stock engine's is
    // refused as before.
    else if (Object.hasOwn(identity, 'engine') && pools.engine.includes(identity.engine) &&
      rules.effects.includes(identity.engine) && !fixedEngines.has(identity.engine)) {
      if (!released.has(identity.engine)) released.set(identity.engine, name);
      check(released.get(identity.engine) === name, `${named(name)} and ${named(released.get(identity.engine))} both hold engine ${identity.engine} in this layout`);
      moved.push(name);
    }
    else hold(name, identity);
  }
  // Such a machine, in this build or not, keeps its page and is given an engine number from
  // its own place, in ID order, before any machine new to the layout; a project saved with
  // its old number reopens through the project's companion. The number may be held as an
  // effect's (a site's reserved effect, or one the layout gives): effects have those numbers
  // to themselves, so the machine moves all the same.
  for (const name of moved.sort((a, b) => a < b ? -1 : a > b ? 1 : 0)) {
    const n = preferred(pools.engine, name).find(n => free('engine', n));
    check(n !== undefined, `No free engine number for ${named(name)}: every one is held in this layout`);
    hold(name, {...layout[name], engine: n});
  }
  const fresh = [];
  for (const [name, kind, requested] of [...machines].sort(([a], [b]) => a < b ? -1 : a > b ? 1 : 0)) {
    const ownPage = ownsPage(rules, kind, requested.page);
    if (Object.hasOwn(numbers, name) && ownPage !== ownsPage(rules, kind, numbers[name].page)) {
      // An effect (SDK 1.7) or sample engine (SDK 1.8) that came to draw its own page, or
      // stopped: it keeps its number and is given a page, or gives its page up. Only a
      // sample engine forking the sampler draws.
      check(kind !== 'sample' || (ownPage ? numbers[name].page : requested.page) === 2,
        `${named(name)} now forks another stock sampler; the layout holds its numbers for the old one`);
      for (const [key, holder] of [...holders]) if (holder === name && key.startsWith('page ')) holders.delete(key);
      if (ownPage) fresh.push([name, kind, {...numbers[name], page: null}, ['page']]);
      else numbers[name] = {...numbers[name], page: requested.page};
    } else if (Object.hasOwn(numbers, name)) {
      check(validIdentity(rules, kind, numbers[name]), `${named(name)}: the layout gives it numbers it cannot use`);
      check(kind !== 'sample' || ownPage || numbers[name].page === requested.page,
        `${named(name)} now forks another stock sampler; the layout holds its numbers for the old one`);
    } else {
      const slot = kind === 'player' ? 'player' : kind === 'effect' ? 'effect' : 'engine';
      fresh.push([name, kind, {...requested}, ['synth', 'drum', 'player'].includes(kind) || ownPage ? [slot, 'page'] : [slot]]);
    }
  }
  // Requested numbers first, so no machine's preferred place takes one another asks for.
  for (const [name, , identity, slots] of fresh) {
    for (const slot of slots) {
      const n = identity[slot];
      identity[slot] = null;
      if (pools[slot].includes(n) && free(slot, n)) take(name, identity, slot, n);
    }
  }
  for (const [name, kind, identity, slots] of fresh) {
    for (const slot of slots) {
      if (identity[slot] !== null) continue;
      const n = preferred(pools[slot], name).find(n => free(slot, n));
      check(n !== undefined, `No free ${slot} number for ${named(name)}: every one is held in this layout`);
      take(name, identity, slot, n);
    }
    check(validIdentity(rules, kind, identity), `${named(name)}: no valid numbers`);
    hold(name, identity);
  }
  return Object.fromEntries(Object.entries(numbers).filter(([name]) => !name.startsWith('#')));
}
// A saved layout (layout.json from a build, or a saved selection): its numbers and selection.
// Saved selections from before layouts listed the selected machines' numbers as identities.
export function readLayout(kit, saved) {
  // Earlier profiles with the same identity rules number machines the same way.
  check(saved && typeof saved === 'object' &&
    [kit.profile.id, ...(kit.profile.layout_profiles ?? [])].includes(saved.profile),
    'This layout is for a different OS version.');
  const numbers = saved.format === LAYOUT_FORMAT ? saved.machines : saved.format === 'opxy-kit/1' ? saved.identities : null;
  check(numbers && typeof numbers === 'object' && !Array.isArray(numbers), 'This file is not a machine layout.');
  for (const [name, identity] of Object.entries(numbers))
    check(/^[a-z][a-z0-9_]{0,14}$/.test(name) && identity && typeof identity === 'object' &&
      [['engine', 'page'], ['effect', 'page'], ['player', 'page']].some(keys => Object.keys(identity).sort().join() === keys.sort().join()) &&
      Object.values(identity).every(Number.isInteger), 'Invalid numbers in this layout: ' + name);
  const selected = saved.selected ?? null;
  const known = new Set([...kit.machines.map(m => m.id), ...(kit.packages?.packages ?? []).map(p => p.id)]);
  check(selected === null || Array.isArray(selected) && selected.every(id => known.has(id)),
    'This layout lists a machine this site doesn’t have.');
  // A memory choice this site lacks is reported, not refused: the builder restores
  // such a layout with standard memory when its selection fits (app.mjs restore).
  // Expanded layouts name their fixed size; full memory is dynamic and carries no reserved_bytes.
  check(saved.memory === undefined ? saved.reserved_bytes === undefined
    : saved.memory === 'full' ? saved.reserved_bytes === undefined
    : saved.memory === 'expanded' && Number.isInteger(saved.reserved_bytes) && saved.reserved_bytes > 0 &&
      saved.reserved_bytes % LAYOUT_STEP === 0, 'Invalid memory in this layout.');
  const memory = saved.memory === undefined ? {}
    : saved.memory === 'full'
      ? (offersFullMemory(kit) ? {full: true} : {memoryUnavailable: 'full'})
      : (!kit.loader && offersExpandedMemory(kit.profile) && saved.reserved_bytes === kit.profile.experimental_memory.reserved_bytes
        ? {expanded: true} : {memoryUnavailable: saved.reserved_bytes});
  // An extension that was linked into the OS then, and is a file now, is selected with the files.
  const moved = loadableExtensions(kit).map(e => e.id).filter(id => Array.isArray(saved.extensions) && saved.extensions.includes(id));
  return {machines: numbers, selected: selected && [...new Set([...selected, ...moved])], ...memory};
}
// Browser convenience state is separate from a build's durable machine layout.
// A refreshed catalog can remove entries; never silently select newly added ones.
// An extension saved while it was linked into the OS stays selected once the site has it as a file.
export function readSelection(kit, saved) {
  check(saved?.format === 'opxy-selection/1' && saved.profile === kit.profile.id &&
    Array.isArray(saved.selected) && Array.isArray(saved.extensions) &&
    [...saved.selected, ...saved.extensions].every(id => typeof id === 'string'),
    'Invalid saved selection.');
  return {
    selected: [
      ...kit.machines.filter(m => saved.selected.includes(m.id)).map(m => m.id),
      ...(kit.packages?.packages ?? []).filter(p => saved.selected.includes(p.id) ||
        p.kind === 'extension' && saved.extensions.includes(p.id)).map(p => p.id),
    ],
    // Keep conflicting choices visible so they can be corrected without losing machines.
    extensions: (kit.extensions ?? []).filter(e => saved.extensions.includes(e.id)).map(e => e.id),
  };
}
// The machines of opened site bundles (each a list of ids, as its listing names them) a selection takes: those the
// saved selection holds, and, of a bundle it holds machines of, those this browser had not been offered when it was
// saved (a machine a new release of the bundle adds), so they join the rest. A bundle the selection holds none of
// takes none: an unlock leaves its machines for the person to choose. A save from before `offered` was kept had been
// offered just the machines it holds.
export function bundleSelection(saved, bundles) {
  const held = Array.isArray(saved?.selected) ? saved.selected : [];
  const offered = Array.isArray(saved?.offered) ? saved.offered : [];
  return bundles.flatMap(ids => ids.some(id => held.includes(id))
    ? ids.filter(id => held.includes(id) || !offered.includes(id)) : []);
}
// The bundle machines a saved selection records as offered: those offered before, and the opened bundles' now.
export const offeredMachines = (saved, bundles) =>
  [...new Set([...(Array.isArray(saved?.offered) ? saved.offered.filter(id => typeof id === 'string') : []),
    ...bundles.flat()])];
// The kit's machines numbered for this selection, in kit order, and the layout after.
export function assignNumbers(kit, selection, layout = null) {
  return numberLayout(kit.profile.identities, Object.entries(kit.fixed).map(([id, identity]) => [id, null, identity]),
    layout, kit.machines.filter(m => selection.includes(m.id)).map(m => [m.id, m.kind, m.identity]), kit.reserved ?? [],
    Object.fromEntries(kit.machines.map(m => [m.id, machineLabel(m)])));
}
// Whether a build can go on from these numbers, as far as they are concerned.
export function numbersFit(kit, numbers, selection = []) {
  try { assignNumbers(kit, selection, numbers); return true; } catch { return false; }
}
// The numbers to go on from, of those the OP–XY and this browser hold: `sources` {id: {engine, page}}, the first to have a
// machine counts. One that no build could keep is left out, and its machine numbered anew, so there is always something to
// build. A machine with fixed numbers has those, whatever was held for it.
export function usableNumbers(kit, ...sources) {
  const linked = new Set(kit.machines.map(m => m.id));
  let usable = {};
  for (const [id, numbers] of sources.flatMap(source => Object.entries(source ?? {}))) {
    if (Object.hasOwn(kit.fixed, id) || Object.hasOwn(usable, id)) continue;
    const next = {...usable, [id]: numbers};
    if (numbersFit(kit, next, linked.has(id) ? [id] : [])) usable = next;
  }
  return usable;
}
// Each machine's link-time numbers: its own when selected, else 0, which no
// startup, catalog or control lookup matches.
function numberSymbols(kit, selection, numbers) {
  const symbols = {};
  for (const m of kit.machines) {
    const own = selection.includes(m.id) ? numbers[m.id] : null;
    if (m.kind === 'player') Object.assign(symbols, {[m.prefix + '_player_id']: own?.player ?? 0, [m.prefix + '_page_id']: own?.page ?? 0});
    else if (m.kind === 'effect') Object.assign(symbols, {[m.prefix + '_fx_id']: own?.effect ?? 0, [m.prefix + '_fx_page_id']: own?.page ?? 0});
    else if (m.kind === 'sample' && m.identity.page === null)
      // A sample engine's own screen has the page; the engine stays on the sampler's (2).
      Object.assign(symbols, {[m.prefix + '_engine_id']: own?.engine ?? 0, [m.prefix + '_page_id']: own ? 2 : 0, [m.prefix + '_screen_page_id']: own?.page ?? 0});
    else Object.assign(symbols, {[m.prefix + '_engine_id']: own?.engine ?? 0, [m.prefix + '_page_id']: own?.page ?? 0});
  }
  return symbols;
}
// A machine's stock menu entry; an effect's carries its effect number.
function catalogEntry(m, numbers) {
  if (m.kind === 'player') return m.catalog.replace(/"id":\s*\d+/, '"id": ' + (numbers[m.id].player + 4));
  return m.kind === 'effect' ? m.catalog.replace(/"id":\s*\d+/, '"id": ' + numbers[m.id].effect) : m.catalog;
}

// Where a machine comes from (tooling.browser_kit): published in the catalog, or a
// personal kit's own folder. A catalog machine's source is its
// GitHub repository, release tag, commit and maintainer, matching tooling.catalog's patterns.
// Official catalog machines are Open-XY's own (tooling.catalog.OFFICIAL); the rest are community.
export const ORIGINS = ['official', 'catalog', 'personal'];
// Extensions come from the same places as machines (tooling.browser_kit.extension_origins).
export const EXTENSION_ORIGINS = ORIGINS;
const RELEASE = {repository: /^https:\/\/github\.com\/[A-Za-z0-9-]+\/(?!\.\.?$)[A-Za-z0-9._-]+$/,
  tag: /^[A-Za-z0-9._/-]{1,64}$/, commit: /^[0-9a-f]{40}$/, maintainer: /^[A-Za-z0-9-]{1,39}$/};
export function validSource(source) {
  return source !== null && typeof source === 'object' &&
    Object.keys(source).sort().join() === Object.keys(RELEASE).sort().join() &&
    Object.entries(RELEASE).every(([key, pattern]) => typeof source[key] === 'string' && pattern.test(source[key]));
}
const released = m => m.origin === 'catalog' || m.origin === 'official';
export const validOrigin = m => ORIGINS.includes(m.origin) && (released(m) ? validSource(m.source) : m.source === undefined);
// A first selection leaves community machines for the user to choose.
export const chosenByDefault = m => m.origin !== 'catalog';
// The machine's code at the commit the catalog pins, and its owner/repository name.
export const sourceUrl = source => source.repository + '/tree/' + source.commit;
export const sourceName = source => source.repository.slice('https://github.com/'.length);

// The catalog's words for browsing machines (tooling.catalog.KEYWORDS, which tests compare).
export const MACHINE_KEYWORDS = ['additive', 'ambient', 'analog', 'bass', 'bell', 'chord', 'delay', 'drone', 'emulation',
  'experimental', 'fm', 'granular', 'lofi', 'modulation', 'noise', 'pad', 'percussion', 'physical', 'pluck', 'reverb', 'vocal'];
const MAX_KEYWORDS = 5;
export const validKeywords = m => m.keywords === undefined || Array.isArray(m.keywords) && m.keywords.length > 0 &&
  m.keywords.length <= MAX_KEYWORDS && new Set(m.keywords).size === m.keywords.length && m.keywords.every(keyword => MACHINE_KEYWORDS.includes(keyword));
// Who maintains a machine: its catalog maintainer; a personal kit's own machines have none.
export const machineAuthor = m => m.source?.maintainer ?? '';
// The share of an audio block above which the builder labels a machine CPU-high
// (tooling.cpu_measurement.HIGH_PERCENT, which tests compare).
export const CPU_HIGH_PERCENT = 4.5;
// A catalog machine's reported CPU worst case: its worst observed block peak, or its
// average per block when its record reports no peak; null without a cpu record.
// A drum kit is judged by its worst single sound, never its whole-kit runs: its
// single-voice peak (voice_peak_percent), else its heaviest single voice's average.
// A synth with a track stage adds its stage run's worst block (or mean) once, as a
// track playing it runs one stage beside its voices (tooling.cpu_measurement.track_cost).
export function cpuWorstCase(m) {
  const usable = n => typeof n === 'number' && Number.isFinite(n) && n > 0;
  const cpu = m.cpu && typeof m.cpu === 'object' ? m.cpu : {};
  const drum = m.kind === 'drum';
  const staged = !drum && usable(cpu.stage_percent) && usable(cpu.stage_peak_percent);
  const add = (n, stage) => staged ? Math.round((n + stage) * 1e6) / 1e6 : n;
  const peak = drum ? cpu.voice_peak_percent : cpu.peak_percent;
  const stage = staged ? {stage: true} : {};
  if (usable(peak)) return {percent: add(peak, cpu.stage_peak_percent), metric: 'peak', ...stage};
  if (usable(cpu.block_percent)) return {percent: add(cpu.block_percent, cpu.stage_percent), metric: 'average', ...stage};
  return null;
}
// The CPU-high label, derived from the cpu record so it follows the catalog: the worst
// case with the words that explain it (`detail`, and `text` with the label), or null for
// a machine at or under the threshold (docs/catalog.md).
export function cpuHigh(m) {
  const worst = cpuWorstCase(m);
  if (!worst || worst.percent <= CPU_HIGH_PERCENT) return null;
  const figure = Number(worst.percent.toFixed(2)) + '% of an audio block';
  const detail = m.kind === 'drum'
    ? (worst.metric === 'peak' ? 'worst single sound peak ' + figure + ', above ' + CPU_HIGH_PERCENT + '%'
      : 'worst single sound average ' + figure + ', above ' + CPU_HIGH_PERCENT + '% (no single-sound peak recorded)')
    : worst.metric === 'peak'
    ? 'worst observed block peak ' + figure + ', above ' + CPU_HIGH_PERCENT + '%'
    : 'average ' + figure + ', above ' + CPU_HIGH_PERCENT + '% (no peak reported)';
  const stage = worst.stage ? ' (a voice with its track stage)' : '';
  return {...worst, detail: detail + stage, text: 'CPU-high: ' + detail + stage};
}
// The keywords the machines use, with how many use each, most used first, then by name: the
// order in which the builder keeps keyword filters when only some fit (builder/app.mjs).
export function keywordsByUse(machines) {
  const counts = new Map();
  for (const m of machines) for (const keyword of m.keywords ?? []) counts.set(keyword, (counts.get(keyword) ?? 0) + 1);
  return [...counts].map(([keyword, count]) => ({keyword, count}))
    .sort((a, b) => b.count - a.count || a.keyword.localeCompare(b.keyword));
}
// Both manifest spellings use synth records. The Aux service identifies their role in existing kits.
export function browseKind(m) {
  return m.kind === 'synth' && m.features?.includes('auxTrack') ? 'controller' : m.kind;
}
// Generated by python -m tooling.role_tables
const MACHINE_ROLES = {
  synth: {"kind": "synth", "presets": "instrument", "required": [], "services": ["audioTransport", "controlInteraction", "deviceIdentity", "hidePages", "romFloat", "synthShift", "trackStage"]},
  drum: {"kind": "drum", "presets": "instrument", "required": [], "services": ["ampEnvelope", "deviceIdentity", "hidePages", "kitControls", "kitTonePitch", "padMix", "playedPad", "romFloat", "trackEnvelope"]},
  sample: {"kind": "sample", "presets": "instrument", "required": [], "services": ["deviceIdentity", "romFloat"]},
  effect: {"kind": "effect", "presets": null, "required": [], "services": ["audioTransport", "deviceIdentity", "romFloat"]},
  player: {"kind": "player", "presets": null, "required": [], "services": ["controlUpdates", "deviceIdentity", "globalState", "lifecycle", "noteSource", "patternLoop", "projectState", "romFloat", "saveShift", "shiftButtons", "tonePitch", "trackInstrument"]},
  controller: {"kind": "synth", "presets": "aux", "required": ["trackControl", "auxTrack"], "services": ["auxTrack", "controlInteraction", "controlNotes", "deviceIdentity", "romFloat", "trackControl"]},
};
// End machine roles
const KIND_ORDER = Object.keys(MACHINE_ROLES);
// By the name the builder shows: a machine's title (SDK 1.32) or else its name, or its ID without either.
const byName = (a, b) => machineTitle(a).localeCompare(machineTitle(b), undefined, {sensitivity: 'base', numeric: true});
const SORTS = {
  // Open-XY's own machines first, then the rest, each group by name.
  featured: (a, b) => (b.m.origin === 'official') - (a.m.origin === 'official') || byName(a.m, b.m) || a.index - b.index,
  name: (a, b) => byName(a.m, b.m) || a.index - b.index,
  author: (a, b) => machineAuthor(a.m).localeCompare(machineAuthor(b.m), undefined, {sensitivity: 'base'}) ||
    byName(a.m, b.m) || a.index - b.index,
  kind: (a, b) => KIND_ORDER.indexOf(browseKind(a.m)) - KIND_ORDER.indexOf(browseKind(b.m)) || byName(a.m, b.m) || a.index - b.index,
  // The latest release first (machineUpdated); machines without a date after, each group by name.
  updated: (a, b) => machineUpdated(b.m).localeCompare(machineUpdated(a.m)) || byName(a.m, b.m) || a.index - b.index,
};
// The day a catalog machine's pinned release was committed (kit `updated`, tooling.catalog.commit_date), or ''.
export const machineUpdated = m => typeof m.updated === 'string' && /^\d{4}-\d{2}-\d{2}$/.test(m.updated) ? m.updated : '';

// What changed since this browser last opened the site's machines: each machine 'new' (its ID unseen) or 'updated'
// (seen at another release), for NEWS_DAYS from when this browser first saw it so; the first visit marks nothing.
// `seen` is what news() stored last (or anything else, read as nothing); returns {news: Map id -> status, seen} with
// `seen` to store. A machine's release is its pinned commit; one without (a bundle's) is new once, never updated.
// Machines no longer listed are remembered too (a bundle may be locked on a visit), the oldest dropped past NEWS_LIMIT.
export const NEWS_DAYS = 14;
export const NEWS_LIMIT = 1000;
const DAY = 24 * 60 * 60 * 1000;
export function machineNews(machines, seen, now) {
  const before = seen?.format === 'opxy-seen/1' && seen.machines && typeof seen.machines === 'object' ? seen.machines : null;
  const records = {};
  for (const [id, r] of Object.entries(before ?? {})) {
    if (MACHINE_ID.test(id) && r && typeof r === 'object' && (r.release === null || typeof r.release === 'string') &&
        Number.isFinite(r.at) && ['base', 'new', 'updated'].includes(r.status)) records[id] = r;
  }
  const news = new Map();
  for (const m of machines) {
    const release = m.source?.commit ?? null, previous = records[m.id];
    const r = !previous ? {release, at: now, status: before ? 'new' : 'base'}
      : previous.release !== release && release !== null ? {release, at: now, status: previous.status === 'new' &&
          now - previous.at < NEWS_DAYS * DAY ? 'new' : 'updated'}
      : previous;
    records[m.id] = r;
    if (r.status !== 'base' && now - r.at < NEWS_DAYS * DAY) news.set(m.id, r.status);
  }
  const kept = Object.entries(records).sort(([, a], [, b]) => b.at - a.at).slice(0, NEWS_LIMIT);
  return {news, seen: {format: 'opxy-seen/1', machines: Object.fromEntries(kept)}};
}
export const MACHINE_SORTS = Object.keys(SORTS);
// The words people use for each kind, as the builder's filters and details name them.
const KIND_WORDS = {synth: 'synth synths synthesizer', drum: 'drum drums drum kit', sample: 'sample sampler samplers sample engine',
  effect: 'effect effects fx send effect', player: 'player players note player', controller: 'controller controllers aux auxiliary cv track 12'};
// The machines to list, each with its collection index, in the chosen order. Every word of `query` must appear in the machine's name,
// ID, description, maintainer, repository (owner/name, which names a collection), kind
// or one of its keywords; every keyword in `keywords` must be its own.
export function browseMachines(machines, {query = '', kind = 'all', keywords = [], favorites = null, sort = 'featured'} = {}) {
  const words = query.toLocaleLowerCase().split(/\s+/).filter(Boolean);
  return machines.map((m, index) => ({m, index}))
    .filter(({m}) => kind === 'all' || browseKind(m) === kind)
    .filter(({m}) => !favorites || favorites.has(m.id))
    .filter(({m}) => keywords.every(keyword => m.keywords?.includes(keyword)))
    .filter(({m}) => {
      if (!words.length) return true;
      const text = [m.title ?? '', m.name, m.id, m.description, machineAuthor(m), m.source ? sourceName(m.source) : '',
        KIND_WORDS[browseKind(m)] ?? m.kind, ...(m.keywords ?? [])].join('\n').toLocaleLowerCase();
      return words.every(word => text.includes(word));
    })
    .sort(SORTS[sort] ?? SORTS.featured);
}

function processorOf(e) { return e.master_processor ?? e.master_filter; }

// Machine presets: named selections a person keeps in this browser (builder/app.mjs),
// by machine ID, so one outlives a collection that drops or adds machines. Sorted by name.
export const PRESET_NAME_LIMIT = 40;
export const PRESET_LIMIT = 50;
// A machine ID, as tooling.definitions.stock_name allows it.
const MACHINE_ID = /^[a-z][a-z0-9_]{0,14}$/;
const presetName = name => typeof name === 'string' ? name.trim().replace(/\s+/g, ' ') : '';
const sameName = (a, b) => a.localeCompare(b, undefined, {sensitivity: 'base'}) === 0;
const byPresetName = (a, b) => a.name.localeCompare(b.name, undefined, {sensitivity: 'base', numeric: true});
// What a browser stored, keeping only well-formed presets: a name, and machine IDs once each.
export function readPresets(value) {
  if (!Array.isArray(value)) return [];
  const presets = [];
  for (const p of value) {
    const name = presetName(p?.name);
    if (!name || name.length > PRESET_NAME_LIMIT || !Array.isArray(p.machines) || !p.machines.length ||
        !p.machines.every(id => typeof id === 'string' && MACHINE_ID.test(id)) ||
        new Set(p.machines).size !== p.machines.length || presets.some(q => sameName(q.name, name))) continue;
    presets.push({name, machines: [...p.machines]});
    if (presets.length === PRESET_LIMIT) break;
  }
  return presets.sort(byPresetName);
}
// The presets with `machines` saved as `name`, replacing a preset of that name (in any case).
export function savePreset(presets, name, machines) {
  const clean = presetName(name);
  check(clean, 'Name the preset.');
  check(clean.length <= PRESET_NAME_LIMIT, `Keep the preset name to ${PRESET_NAME_LIMIT} characters.`);
  check(machines.length > 0, 'Select at least one machine to save a preset.');
  const others = presets.filter(p => !sameName(p.name, clean));
  check(others.length < PRESET_LIMIT, `Keep at most ${PRESET_LIMIT} presets; delete one first.`);
  return [...others, {name: clean, machines: [...new Set(machines)]}].sort(byPresetName);
}
export const deletePreset = (presets, name) => presets.filter(p => !sameName(p.name, name));
// Whether a preset already holds exactly these machines, in any order: updating it would change nothing. `extensions`:
// the IDs of the extensions chosen with the files, which a preset saved while they were machines may hold too.
export function presetMatches(preset, machines, extensions = []) {
  const held = preset.machines.filter(id => !extensions.includes(id));
  return new Set(machines).size === held.length && held.every(id => machines.includes(id));
}
// A preset's machines this kit offers, in collection order, the extensions it loads from files that the preset names
// (saved while they were machines), and the IDs it does not offer.
export function applyPreset(kit, preset) {
  const all = allMachines(kit), files = loadableExtensions(kit);
  const offered = new Set([...all, ...files].map(m => m.id));
  return {selected: all.filter(m => preset.machines.includes(m.id)).map(m => m.id),
    extensions: files.filter(e => preset.machines.includes(e.id)).map(e => e.id),
    missing: preset.machines.filter(id => !offered.has(id))};
}

// Validate choices and retain the SDK's declared callback order.
export function extensionSelection(kit, selection = (kit.extensions ?? []).map(e => e.id)) {
  const entries = kit.extensions ?? [];
  check(Array.isArray(selection) && new Set(selection).size === selection.length &&
    selection.every(id => entries.some(e => e.id === id)), 'Choose each available extension once.');
  const selected = entries.filter(e => selection.includes(e.id));
  const shared = sharedClaim(selected);
  check(!shared, shared && `These extensions both use ${claimLabel(selected, shared)}. Choose only one.`);
  return selected.map(e => e.id); // Collection order, never checkbox order.
}

// What an extension holds exclusively: its claims, stock Drumline's second page when
// it supplies it, and each capability setting it chooses (both would write one site;
// tooling.extensions.check_collection allows one of each).
const exclusiveUses = e => [...(e.claims ?? []), ...(e.actions?.includes('checkpoint') ? ['checkpoint'] : []), ...(e.drumline_page ? ['drumline_page'] : []),
  ...(e.sample_studio ? ['sample_studio'] : []), ...Object.keys(e.settings ?? {}).map(c => 'setting:' + c)];

// A claim (an exclusive control such as Record double-tap) two extensions share, if any.
// Sample Studio and a master processor share the master bus's calls through one handler
// (MasterBus.cpp), so they are no claim of each other's.
export function sharedClaim(extensions) {
  const seen = new Set();
  for (const e of extensions) for (const claim of exclusiveUses(e)) {
    if (seen.has(claim)) return claim;
    seen.add(claim);
  }
  return null;
}

// The registry's label for a claim, as the kit carries it with each extension.
export const claimLabel = (extensions, claim) =>
  extensions.map(e => claim.startsWith('setting:') ? e.settings?.[claim.slice(8)]?.label : e.claim_labels?.[claim])
    .find(Boolean) ?? ({drumline_page: 'Drumline page 2', sample_studio: 'Sample Studio'}[claim] ??
      claim.replace(/^setting:/, '').replaceAll('_', ' '));

// Every extension choice a build can make, in collection order: each subset
// in which no two extensions share a claim. Recovery and capacity checks use this full list.
export function extensionChoices(kit) {
  const entries = kit.extensions ?? [], choices = [];
  for (let mask = 0; mask < 2 ** entries.length; mask++) {
    const chosen = entries.filter((_, i) => mask & 2 ** i);
    if (!sharedClaim(chosen)) choices.push(chosen.map(e => e.id));
  }
  return choices;
}

// Memory every machine and extension shares, below the relocated stock tables.
export const moduleBytes = profile => profile.reserved_bytes - profile.table_bytes;

// Experimental larger memory: the profile's reviewed experimental_memory grows
// the reservation to 3936 KiB (about 3.84 MiB) by taking 1888 KiB more from the stock
// application heap, which shrinks from 18 MiB to 16544 KiB (about 16.2 MiB). Only the
// module base and the immediates of the two heap edits change; the relocated tables,
// hooks and every other edit stay where the reviewed profile puts them
// (tests/test_experimental_memory.py). Less heap for the stock OS is untested under
// heavy use, so this is opt-in.
// Every layout size is a whole number of 16 KiB steps: the module base then keeps its
// offset within 16 KiB, so sections pad alike and module data maps to the same data-cache
// sets in every layout. The heap edit itself loads any byte count.
export const LAYOUT_STEP = 16 * 1024;
// The application heap a layout leaves below its module.
export const heapBytes = profile => profile.module_base - profile.heap_fill_base;
// A Blackfin+ Dreg/Preg = imm32 load as tooling.stock_tables.decode reads it, or
// null for any other bytes.
const heapLoad = hex => {
  // Lowercase only, as unhex (used when patching) requires.
  if (typeof hex !== 'string' || !/^[0-9a-f]{16}$/.test(hex)) return null;
  const d = view(unhex(hex)), opcode = d.getUint16(0, true);
  return (opcode & 0xffc0) === 0xda00 && d.getUint16(6, true) === 0
    ? {opcode, value: d.getUint16(2, true) * 65536 + d.getUint16(4, true)} : null;
};
// The size a heap edit loads, or NaN for any other instruction (never equal).
const heapImmediate = hex => heapLoad(hex)?.value ?? NaN;
// Whether an edit's replacement loads the same register as its stock instruction.
const sameLoad = (a, b) => { const load = heapLoad(a); return load !== null && load.opcode === heapLoad(b)?.opcode; };
// Whether the profile carries a reviewed larger layout consistent with its heap
// edits. Without one the builder simply does not offer the option.
export function offersExpandedMemory(profile) {
  const x = profile.experimental_memory, heaps = (profile.patches ?? []).filter(p => p.kind === 'heap');
  const end = profile.module_base + profile.reserved_bytes;
  return Boolean(x && typeof x === 'object' && Object.keys(x).sort().join() === 'heap_after,module_base,reserved_bytes' &&
    [x.reserved_bytes, profile.reserved_bytes, x.module_base - profile.heap_fill_base, heapBytes(profile)].every(n => Number.isInteger(n) && n % LAYOUT_STEP === 0) &&
    Number.isInteger(x.module_base) &&
    x.reserved_bytes > profile.reserved_bytes && x.module_base + x.reserved_bytes === end &&
    x.module_base > profile.heap_fill_base && heapImmediate(x.heap_after) === x.module_base - profile.heap_fill_base &&
    profile.heap_fill_base + profile.heap_fill_bytes === end && heaps.length === 2 &&
    // Every relative hook (a 24-bit halfword branch) still reaches the whole larger module.
    profile.patches.every(p => p.kind !== 'hook' || ![4, 6].includes(p.length) ||
      [x.module_base, end].every(t => Math.abs(t - Number(p.address)) < 2 ** 24)) &&
    heaps.every(p => heapImmediate(p.before) === profile.heap_fill_bytes && sameLoad(p.after, p.before) &&
      sameLoad(x.heap_after, p.before) && heapImmediate(p.after) === profile.module_base - profile.heap_fill_base));
}
export function expandedProfile(profile) {
  check(offersExpandedMemory(profile), 'This firmware profile cannot offer more memory');
  const x = profile.experimental_memory, heap = heapBytes({...profile, module_base: x.module_base}), kib = x.reserved_bytes / 1024;
  const name = `IN-MEMORY application heap 0x${profile.heap_fill_bytes.toString(16)} -> 0x${heap.toString(16)} (${kib} KiB module reservation, experimental)`;
  // The derived profile is the layout itself; it offers no further one.
  const {experimental_memory: _, ...rest} = profile;
  return {...rest, module_base: x.module_base, reserved_bytes: x.reserved_bytes,
    patches: profile.patches.map(p => p.kind === 'heap' ? {...p, name, after: x.heap_after} : p)};
}
// Full-memory layout (tooling/full_memory.py): moves stock SDRAM code and data to low SDRAM
// and combines main heap, samples and C library into one unified ~220 MiB pool per processor
// that starts immediately after the linked Open-XY module (64 KiB aligned).
const STOCK_RESERVATION_END = 0x8d4d0380;
const STOCK_EFFECT_RECORDS = 0x8d4cc380;
const STOCK_ENGINE_RECORDS = 0x8d4ccf50;
const STOCK_SCREEN_SLOTS = 0x8d4cff50;

export function stockTableSymbols(profile) {
  const end = profile.full_memory ? profile.full_memory.table_end : profile.module_base + profile.reserved_bytes;
  const delta = end - STOCK_RESERVATION_END;
  return {
    __stock_effect_records: STOCK_EFFECT_RECORDS + delta,
    __stock_engine_records: STOCK_ENGINE_RECORDS + delta,
    __stock_screen_slots: STOCK_SCREEN_SLOTS + delta,
  };
}

export function decodeFullMemoryOffsets(encoded) {
  const raw = decode64(encoded), out = [];
  let prev = 0, shift = 0, delta = 0;
  for (let i = 0; i < raw.length; i++) {
    const byte = raw[i];
    delta += (byte & 0x7f) * (2 ** shift);
    if (byte & 0x80) {
      shift += 7;
    } else {
      prev += delta;
      out.push(prev);
      delta = 0;
      shift = 0;
    }
  }
  check(shift === 0, 'Truncated varint in full-memory map');
  return out;
}

const parsedRanges = map => map.ranges.map(([lo, hi, nlo]) => [Number(lo), Number(hi), Number(nlo)]);
export function translateAddress(ranges, address) {
  for (const [lo, hi, nlo] of ranges) if (address >= lo && address < hi) return address - lo + nlo;
  return address;
}
export function fullMemoryPlace(profile) {
  if (!profile.full_memory) return address => address;
  const ranges = parsedRanges(profile.full_memory);
  return address => translateAddress(ranges, address);
}

function mappedOffset(blocks, address, length) {
  const hit = blocks.filter(b => b.count && b.target < address + length && address < b.target + b.count);
  check(hit.length === 1 && !hit[0].fill && hit[0].target <= address &&
    address + length <= hit[0].target + hit[0].count, 'Not a stored payload interval');
  return hit[0].offset + 16 + (address - hit[0].target);
}

export async function applyFullMemoryBase(stock, fullMap) {
  check(stock.length === fullMap.stock_bytes && await sha256(stock) === fullMap.stock_sha256,
    'Expected exact decrypted stock OP-XY 1.2.1');
  const ranges = parsedRanges(fullMap);
  const hilo = decodeFullMemoryOffsets(fullMap.hilo);
  const u32 = decodeFullMemoryOffsets(fullMap.u32);
  const fillU32 = new Set((fullMap.fill_u32 ?? []).map(Number));
  const splitLo = Number(fullMap.split.address), splitHi = Number(fullMap.split.end);
  const heapFillOld = Number(fullMap.heap_fill_old), heapFillTarget = fullMap.heap_fill_target;
  const blocks = readLdr(stock), patched = stock.slice(), dv = view(patched);
  for (const addr of hilo) {
    const off = mappedOffset(blocks, addr, 4);
    const oldVal = dv.getUint16(off, true) * 65536 + dv.getUint16(off + 2, true);
    const newVal = translateAddress(ranges, oldVal);
    check(newVal !== oldVal, 'Unmoved hilo target');
    dv.setUint16(off, Math.floor(newVal / 65536), true);
    dv.setUint16(off + 2, newVal & 0xffff, true);
  }
  for (const addr of u32) {
    const off = mappedOffset(blocks, addr, 4);
    const oldVal = dv.getUint32(off, true);
    const newVal = translateAddress(ranges, oldVal);
    check(newVal !== oldVal, 'Unmoved u32 target');
    dv.setUint32(off, newVal, true);
  }
  const parts = [];
  let splitDone = false, heapDone = false;
  const fillDone = new Set();
  for (const blk of blocks) {
    const flags = blk.code & 0xffff, isIgnore = Boolean(flags & 0x0010);
    let {target, count, argument: arg} = blk;
    const payload = blk.fill ? null : patched.subarray(blk.offset + 16, blk.offset + 16 + blk.count);
    if (blk.fill && fillU32.has(target)) {
      const newArg = translateAddress(ranges, arg);
      check(newArg !== arg, 'Unmoved fill argument');
      arg = newArg;
      fillDone.add(target);
    }
    if (blk.fill && count && target <= splitLo && target + count >= splitHi) {
      check(!splitDone, 'Duplicate split BSS block');
      splitDone = true;
      for (const [pt, pc] of [[target, splitLo - target], [splitHi, (target + count) - splitHi]]) {
        const nt = translateAddress(ranges, pt);
        check(nt !== pt, 'Split block target not moved');
        parts.push(header(flags, nt, pc, arg));
      }
      continue;
    }
    if (blk.fill && count && target === heapFillOld) {
      check(!heapDone, 'Duplicate heap fill block');
      heapDone = true;
      parts.push(header(flags, heapFillTarget, count, arg));
      continue;
    }
    if (!isIgnore && count) {
      const nt = translateAddress(ranges, target);
      if (nt !== target) {
        const matched = ranges.find(([lo, hi]) => target >= lo && target < hi);
        check(matched && target + count <= matched[1], 'LDR block straddles range');
        target = nt;
      }
    }
    parts.push(header(flags, target, count, arg));
    if (payload) parts.push(payload);
  }
  check(splitDone && heapDone && fillDone.size === fillU32.size,
    'Expected split BSS, heap fill and pointer fill blocks not found');
  const result = join(parts), first = blocks[0];
  result.set(header(first.code & 0xffff, first.target, 0, result.length - 16));
  check(result.length === fullMap.base_bytes && await sha256(result) === fullMap.base_sha256,
    'Full-memory moved base image hash mismatch');
  return result;
}

export async function revertFullMemoryBase(base, fullMap) {
  check(base.length === fullMap.base_bytes && await sha256(base) === fullMap.base_sha256,
    'Expected exact full-memory base image');
  const inverseRanges = parsedRanges(fullMap).map(([lo, hi, nlo]) => [nlo, nlo + (hi - lo), lo]);
  const hilo = decodeFullMemoryOffsets(fullMap.hilo);
  const u32 = decodeFullMemoryOffsets(fullMap.u32);
  const fillU32 = new Set((fullMap.fill_u32 ?? []).map(Number));
  const splitLo = Number(fullMap.split.address), splitHi = Number(fullMap.split.end);
  const heapFillOld = Number(fullMap.heap_fill_old), heapFillTarget = fullMap.heap_fill_target;
  const blocks = readLdr(base), parts = [];
  let splitDone = false, heapDone = false;
  const fillDone = new Set();
  for (let i = 0; i < blocks.length; i++) {
    const blk = blocks[i], flags = blk.code & 0xffff, isIgnore = Boolean(flags & 0x0010);
    let {target, count, argument: arg} = blk;
    const payload = blk.fill ? null : base.subarray(blk.offset + 16, blk.offset + 16 + blk.count);
    if (blk.fill && count && target === heapFillTarget) {
      check(!heapDone, 'Duplicate full-memory heap fill block');
      heapDone = true;
      parts.push(header(flags, heapFillOld, count, arg));
      continue;
    }
    if (!isIgnore && count) target = translateAddress(inverseRanges, target);
    if (blk.fill && count && i + 1 < blocks.length && target + count === splitLo) {
      const next = blocks[i + 1];
      if (next.fill && next.count && (next.code & 0xffff) === flags && next.argument === arg &&
          translateAddress(inverseRanges, next.target) === splitHi) {
        check(!splitDone, 'Duplicate split BSS block pair');
        splitDone = true;
        parts.push(header(flags, target, count + (splitHi - splitLo) + next.count, arg));
        i++;
        continue;
      }
    }
    if (blk.fill && fillU32.has(target)) {
      const origArg = translateAddress(inverseRanges, arg);
      check(origArg !== arg, 'Unmoved fill argument');
      arg = origArg;
      fillDone.add(target);
    }
    parts.push(header(flags, target, count, arg));
    if (payload) parts.push(payload);
  }
  check(splitDone && heapDone && fillDone.size === fillU32.size,
    'Expected split BSS, heap fill and pointer fill blocks not found');
  const restored = join(parts), first = blocks[0];
  restored.set(header(first.code & 0xffff, first.target, 0, restored.length - 16));
  const restoredBlocks = readLdr(restored), dv = view(restored);
  for (const addr of hilo) {
    const off = mappedOffset(restoredBlocks, addr, 4);
    const curVal = dv.getUint16(off, true) * 65536 + dv.getUint16(off + 2, true);
    const origVal = translateAddress(inverseRanges, curVal);
    check(origVal !== curVal, 'Unmoved hilo target');
    dv.setUint16(off, Math.floor(origVal / 65536), true);
    dv.setUint16(off + 2, origVal & 0xffff, true);
  }
  for (const addr of u32) {
    const off = mappedOffset(restoredBlocks, addr, 4);
    const curVal = dv.getUint32(off, true);
    const origVal = translateAddress(inverseRanges, curVal);
    check(origVal !== curVal, 'Unmoved u32 target');
    dv.setUint32(off, origVal, true);
  }
  check(restored.length === fullMap.stock_bytes && await sha256(restored) === fullMap.stock_sha256,
    'Recovered stock OS hash mismatch');
  return restored;
}

const encodeImm32Hex = (opcode, value) => hex(words(opcode, Math.floor(value / 65536), value & 0xffff, 0));

function translatePatch(patch, ranges, hiloSet, u32Set, splitOffset) {
  const addr = Number(patch.address), off = Number(patch.file_offset), buf = unhex(patch.before), dv = view(buf);
  for (let rel = 0; rel <= buf.length - 4; rel += 2) {
    const pos = addr + rel;
    if (hiloSet.has(pos)) {
      const nv = translateAddress(ranges, dv.getUint16(rel, true) * 65536 + dv.getUint16(rel + 2, true));
      dv.setUint16(rel, Math.floor(nv / 65536), true);
      dv.setUint16(rel + 2, nv & 0xffff, true);
    }
    if (u32Set.has(pos)) {
      const nv = translateAddress(ranges, dv.getUint32(rel, true));
      dv.setUint32(rel, nv, true);
    }
  }
  return {...patch,
    address: '0x' + translateAddress(ranges, addr).toString(16),
    file_offset: '0x' + (off + (off > splitOffset ? 16 : 0)).toString(16),
    before: hex(buf)};
}

export const offersFullMemory = kit => Boolean(kit?.fullMemory && kit?.profile?.stock_sha256 === kit.fullMemory.stock_sha256);

export function fullPoolLayout(profile, allocated, hotBytes = 0) {
  const fm = profile.full_memory;
  const end = profile.module_base + allocated + hotBytes;
  const align = fm.pool_align ?? 0x10000;
  const poolBase = Math.ceil(end / align) * align;
  if (fm.bootloader_base != null) {
    check(poolBase <= fm.bootloader_base,
      `Module end 0x${poolBase.toString(16)} reaches the stock bootloader at 0x${fm.bootloader_base.toString(16)}`);
  }
  const poolSize = fm.pool_end - poolBase;
  check(poolSize >= fm.guarantee_bytes,
    `Module leaves only ${poolSize} bytes for the unified pool (need at least ${fm.guarantee_bytes} bytes for the OS)`);
  return {poolBase, poolSize};
}

// The bytes hot_code keeps between the module and the pool (tooling/native/package.py hot_bytes).
export const hotHomeBytes = profile => new Facts(profile).home_bytes;

function applyFullPoolPatches(patches, poolBase, poolSize) {
  let baseSeen = 0, sizeSeen = 0;
  const out = patches.map(patch => {
    if (patch.pool === 'base') {
      baseSeen++;
      const load = heapLoad(patch.after);
      return {...patch, after: encodeImm32Hex(load.opcode, poolBase)};
    }
    if (patch.kind === 'heap') {
      sizeSeen++;
      const load = heapLoad(patch.before);
      return {...patch, after: encodeImm32Hex(load.opcode, poolSize)};
    }
    return patch;
  });
  check(baseSeen === 1 && sizeSeen === 2, 'Unexpected full-memory pool patches');
  return out;
}

function expandFullHeapFill(image, profile, poolBase) {
  const fm = profile.full_memory;
  if (!fm || poolBase == null) return image;
  const fillTarget = fm.heap_fill_target, needed = poolBase - fillTarget;
  if (needed <= profile.heap_fill_bytes) return image;
  const blocks = readLdr(image).filter(b => b.fill && b.target === fillTarget && b.argument === 0);
  check(blocks.length === 1, 'Expected single full-memory zero-fill block');
  const out = image.slice();
  out.set(header(blocks[0].code & 0xffff, fillTarget, needed, 0), blocks[0].offset);
  return out;
}

export function fullProfile(profile, fullMap) {
  check(fullMap && profile.stock_sha256 === fullMap.stock_sha256, 'Full-memory map does not match profile');
  const ranges = parsedRanges(fullMap);
  const hiloSet = new Set(decodeFullMemoryOffsets(fullMap.hilo));
  const u32Set = new Set(decodeFullMemoryOffsets(fullMap.u32));
  const splitOffset = Number(fullMap.split.offset);
  const defaultPoolSize = fullMap.pool_end - fullMap.module_base;
  const tableDelta = fullMap.table_end - STOCK_RESERVATION_END;
  const relocatedTables = new Set([STOCK_EFFECT_RECORDS, STOCK_ENGINE_RECORDS, STOCK_SCREEN_SLOTS]);
  const {experimental_memory: _, ...rest} = profile;
  const patches = profile.patches.map(patch => {
    const moved = translatePatch(patch, ranges, hiloSet, u32Set, splitOffset);
    if (patch.kind === 'heap') {
      const load = heapLoad(patch.before);
      moved.after = encodeImm32Hex(load.opcode, defaultPoolSize);
    } else if (patch.kind === 'table' && patch.length === 8) {
      const load = heapLoad(patch.after);
      if (load && relocatedTables.has(load.value)) moved.after = encodeImm32Hex(load.opcode, load.value + tableDelta);
    } else if (patch.kind === 'limit' && patch.service === 'l2_loader' && patch.build === true) {
      const load = heapLoad(patch.before);
      moved.after = encodeImm32Hex(load.opcode, fullMap.ring_home);
    }
    return moved;
  });
  for (const patch of fullMap.patches) patches.push(translatePatch(patch, ranges, hiloSet, u32Set, splitOffset));
  const data_symbols = profile.data_symbols ? Object.fromEntries(Object.entries(profile.data_symbols)
    .map(([k, v]) => [k, '0x' + translateAddress(ranges, Number(v)).toString(16)])) : undefined;
  const data_moves = profile.data_moves ? profile.data_moves
    .map(m => ({...m, address: '0x' + translateAddress(ranges, Number(m.address)).toString(16)})) : undefined;
  const hot_code = profile.hot_code ? {...profile.hot_code,
    method_slot: '0x' + translateAddress(ranges, Number(profile.hot_code.method_slot)).toString(16),
    jump_table: '0x' + translateAddress(ranges, Number(profile.hot_code.jump_table)).toString(16),
    stock_code: profile.hot_code.stock_code.map(([lo, hi]) => {
      const nl = translateAddress(ranges, Number(lo));
      return ['0x' + nl.toString(16), '0x' + (nl + (Number(hi) - Number(lo))).toString(16)];
    })} : undefined;
  return {...rest,
    stock_sha256: fullMap.base_sha256, stock_bytes: fullMap.base_bytes, stock_records: profile.stock_records + 1,
    module_base: fullMap.module_base, reserved_bytes: fullMap.reserved_bytes, table_bytes: 0,
    heap_fill_base: fullMap.heap_fill_target,
    full_memory: {stock_sha256: fullMap.stock_sha256, stock_bytes: fullMap.stock_bytes,
      base_sha256: fullMap.base_sha256, base_bytes: fullMap.base_bytes, ranges: fullMap.ranges,
      split_offset: splitOffset, table_end: fullMap.table_end, heap_fill_target: fullMap.heap_fill_target,
      pool_align: fullMap.pool_align, pool_end: fullMap.pool_end,
      guarantee_bytes: fullMap.guarantee_bytes, bootloader_base: fullMap.bootloader_base,
      ring_home: fullMap.ring_home},
    services: {...(profile.services ?? {}), full_memory: ['full_memory']},
    patches,
    ...(data_symbols ? {data_symbols} : {}),
    ...(data_moves ? {data_moves} : {}),
    ...(hot_code ? {hot_code} : {})};
}

// The kit linked and patched for the full-memory layout; the reviewed kit is unchanged.
export const fullMemoryKit = kit => {
  check(offersFullMemory(kit), 'This kit does not offer the full-memory layout');
  const profile = fullProfile(kit.profile, kit.fullMemory);
  const place = fullMemoryPlace(profile);
  const definitions = Object.fromEntries(Object.entries(kit.definitions ?? {}).map(([k, v]) => [k, place(v)]));
  const moved = new Map((kit.layoutObjects?.expanded ?? []).map(o => [o.name, o]));
  return {...kit, profile, definitions, experimental: true, fullMemoryMode: true,
    objects: kit.objects.map(o => moved.get(o.name) ?? o), moduleVoices: new Set([...moved.values()].map(o => o.owner))};
};

// The kit linked and patched for the chosen memory; the reviewed kit is unchanged.
export const memoryKit = (kit, expanded) => {
  check(typeof expanded === 'boolean', 'Expanded memory must be a boolean');
  if (!expanded) return kit;
  // A synth whose voices standard memory keeps in the stock heap keeps them in module memory here,
  // where they count like any other state: the kit carries its units so built (kit.layoutObjects,
  // tooling/voice_heap.py), linked in place of the standard ones under the same names.
  const moved = new Map((kit.layoutObjects?.expanded ?? []).map(o => [o.name, o]));
  // experimental marks the kit (not the profile, which matches the release check's) for linkKit.
  return {...kit, profile: expandedProfile(kit.profile), experimental: true,
    objects: kit.objects.map(o => moved.get(o.name) ?? o), moduleVoices: new Set([...moved.values()].map(o => o.owner))};
};
// The kit linked for the chosen machine graphics ({graphics, graphicsOverrides}, as buildAssets takes them): a machine
// set to grayscale whose grayscale design carries its own display units (grayscaleCode, kit.graphicsObjects) links
// them in place of its own under the same names, as it shows that design's artwork (selectArtwork). Every other
// machine, and every machine set to its original design, links as before: the kit itself when nothing changes.
export const graphicsKit = (kit, options = {}) => {
  const entries = kit.graphicsObjects?.grayscale ?? [];
  if (!entries.length) return kit;
  const grey = new Set(kit.machines.filter(m => m.grayscaleCode === true && graphicsForMachine(m, options) === 'grayscale')
    .map(m => m.id));
  const swapped = new Map(entries.filter(o => grey.has(o.owner)).map(o => [o.name, o]));
  if (!swapped.size) return kit;
  return {...kit, objects: kit.objects.map(o => swapped.get(o.name) ?? o)};
};
// The preview module a machine's screen runs under the artwork `graphics` shows (selectArtwork): a grayscale design
// with its own display code has its own (preview.grayscale, SDK 1.45); every other machine and look, its preview's.
export const previewModule = (machine, graphics = 'colorful') =>
  graphics === 'grayscale' && machine.grayscaleCode === true && machine.preview?.grayscale ? machine.preview.grayscale : machine.preview;
// A heap synth's units its memory layout shapes (tooling.voice_heap.PLACED_STEPS) come as a pair:
// the voice unit places its voices, the registration unit reserves stock heap for them or not. A
// layout links both or neither of a synth's, or its voices would have no storage.
const placedUnits = owner => ['voice', 'registration'].map(step => `${owner}/${step}.o`);
const pairedUnits = entries => [...new Set(entries.map(o => o?.owner))].every(owner =>
  sameValue(entries.filter(o => o?.owner === owner).map(o => o?.name).sort(), placedUnits(owner).sort()));
const screenTemplateOk = async kit => typeof kit.screenTemplate === 'string' &&
  await sha256(utf8.encode(kit.screenTemplate)) === kit.profile.screen_template_sha256;
export async function openKit(kit) {
  check(kit.format === 'opxy-browser-kit/1', 'Unsupported curated kit');
  // The release version, which every build's boot label shows (tooling.startup_label).
  check(typeof kit.version === 'string' && /^\d+\.\d+\.\d+$/.test(kit.version), 'Unsupported curated kit version');
  const profileBytes = decode64(kit.profileSource);
  check(await sha256(profileBytes) === PROFILE_SHA256 &&
    JSON.stringify(JSON.parse(decoder.decode(profileBytes))) === JSON.stringify(kit.profile),
    // A kit exported by another SDK revision carries that revision's profile; an exported
    // builder inlines its own core and kit together, so this meets only a re-served kit.
    'Firmware edit profile is not the reviewed profile: the kit comes from another SDK version or was changed. ' +
    'Export the kit again with this SDK.');
  if (kit.fullMemory !== undefined) {
    check(typeof kit.fullMemorySource === 'string', 'Invalid full-memory map source');
    const fmBytes = decode64(kit.fullMemorySource);
    check(await sha256(fmBytes) === FULL_MEMORY_MAP_SHA256 &&
      JSON.stringify(JSON.parse(decoder.decode(fmBytes))) === JSON.stringify(kit.fullMemory),
      'Full-memory relocation map is not the reviewed map');
  }
  // No more machines than the relocated engine table holds (tooling/stock_tables.py).
  check((kit.machines.length > 0 || Boolean(kit.loader)) && kit.machines.length <= kit.profile.identities.engines, 'Unsupported curated kit');
  checkNumbers(kit);
  for (const m of kit.machines) checkStockId(kit.profile, m.id, machineLabel(m));
  check(kit.machines.every(validOrigin), 'Invalid machine origin or source');
  check(kit.machines.every(validKeywords), 'Invalid machine keywords');
  for (const m of kit.machines) if (Object.hasOwn(m, 'role')) checkMachineRole(m);
  // grayscaleCode (SDK 1.45): the machine's grayscale design carries its own display units (kit.graphicsObjects).
  check(kit.machines.every(m => m.grayscaleCode === undefined || m.grayscaleCode === true && Object.hasOwn(m, 'grayscaleArtwork')),
    'Invalid grayscale design');
  for (const machine of kit.machines) if (Object.hasOwn(machine, 'grayscaleArtwork')) selectArtwork(machine, 'colorful');
  const extensions = kit.extensions ?? [];
  check(Array.isArray(extensions) && extensions.length <= CONTRACT_MAX_EXTENSIONS, 'Invalid extension collection');
  check(!kit.objects.some(o => o.name === 'sdk/extension_collection.o') || Array.isArray(kit.extensions),
    'This kit predates extension selection. Export a new kit to choose extensions.');
  check(extensions.filter(e => e?.live_input === true).length <= 1, 'Only one live input processor can be included');
  const extensionIds = new Set(), processorIds = new Set(), processorAssets = new Set();
  for (const e of extensions) {
    check(e && /^[a-z][a-z0-9_]{0,31}$/.test(e.id) && !extensionIds.has(e.id) &&
      Object.entries({name: 32, description: 140, note: 100}).every(([key, limit]) => key === 'note' && e[key] === undefined ||
        typeof e[key] === 'string' && e[key].length > 0 && e[key].length <= limit) &&
      EXTENSION_ORIGINS.includes(e.origin) && (e.motion === undefined || e.motion === true) && (e.live_input === undefined || e.live_input === true) &&
      e.claim_labels && typeof e.claim_labels === 'object' &&
      Object.keys(e.claim_labels).sort().join() === [...(e.claims ?? [])].sort().join() &&
      Object.values(e.claim_labels).every(l => typeof l === 'string' && l.length > 0 && l.length <= 40) &&
      ['claims', 'actions'].every(key => Array.isArray(e[key]) && e[key].length <= 8 &&
        new Set(e[key]).size === e[key].length && e[key].every(n => /^[a-z][a-z0-9_]{0,31}$/.test(n))) &&
      (e.drumline_page === undefined || e.drumline_page === true),
      'Invalid extension metadata');
    // A settings extension (linked: false) links no code: it only turns on its
    // capabilities, each the profile service of the same name (tooling.extensions), each one
    // the kit carries (carriedCapability).
    check((e.capabilities === undefined || Array.isArray(e.capabilities) && e.capabilities.length > 0 &&
      new Set(e.capabilities).size === e.capabilities.length &&
      e.capabilities.every(c => /^[a-z][a-z0-9_]{0,31}$/.test(c) && carriedCapability(kit, c))) &&
      (e.linked === undefined || e.linked === false && e.capabilities && !e.claims.length && !e.actions.length &&
        !processorOf(e) && !kit.objects.some(o => o.extension === e.id)), 'Invalid extension capabilities');
    // A capability setting: its range and the extension's value; the profile lists every value's bytes,
    // or, for a unit capability, the kit every value's objects.
    check(e.settings === undefined || typeof e.settings === 'object' && Object.entries(e.settings).every(([c, v]) =>
      e.capabilities?.includes(c) && [v.minimum, v.maximum, v.default, v.value].every(Number.isInteger) &&
      v.minimum <= v.value && v.value <= v.maximum && typeof v.label === 'string' && typeof v.unit === 'string' &&
      (kit.profile.patches.some(edit => edit.setting === c && Object.hasOwn(edit.choices ?? {}, String(v.value))) ||
        // A unit capability is off (0) or on (1), each value with the kit's objects.
        v.minimum === 0 && v.maximum === 1 && (['0', '1'].every(value => Object.hasOwn(kit.unitSources?.[c] ?? {}, value)) ||
          STEP_CAPABILITIES.includes(c)) ||
        // A switch (l2_loader) is off (0) or on (1); on, the kit's machine plans place it (kit.l2).
        v.minimum === 0 && v.maximum === 1 && (kit.switches ?? []).includes(c) && Boolean(kit.l2))),
      'Invalid extension settings');
    if(processorOf(e)) {
      check(!(e.master_processor && e.master_filter), 'Repeated master processor capability');
      const f=processorOf(e), stateId=f.state_id ?? e.id;
      check(typeof stateId==='string' && /^[a-z][a-z0-9_]{0,31}$/.test(stateId) && stateId!=='eq' && !processorIds.has(stateId),
        'Invalid or duplicate master processor identity');
      check(!processorAssets.has(f.asset), 'Duplicate master processor asset');
      processorIds.add(stateId);processorAssets.add(f.asset);
      check(['artwork,asset,sha256','artwork,asset,sha256,state_id'].includes(Object.keys(f).sort().join()) &&
        /^[a-z][a-z0-9_]*\.svg$/.test(f.asset) && typeof f.artwork === 'string', 'Invalid master filter asset');
      const data=decode64(f.artwork);
      check(data.length>0 && data.length<=65536 && await sha256(data)===f.sha256, 'Master filter artwork differs');
    }
    // Sample Studio (tooling.extensions): linked code and its page artwork; an extension is not
    // both it and a master processor.
    if (e.sample_studio !== undefined) {
      const st = e.sample_studio;
      check(st && typeof st === 'object' && Object.keys(st).sort().join() === 'artwork,asset,sha256' &&
        st.asset === 'sample_studio.svg' && typeof st.artwork === 'string' && e.linked !== false && !processorOf(e),
        'Invalid Sample Studio extension');
      const data = decode64(st.artwork);
      check(data.length > 0 && data.length <= 1024 ** 2 && await sha256(data) === st.sha256, 'Sample Studio artwork differs');
    }
    extensionIds.add(e.id);
  }
  check(kit.linked === undefined || (Array.isArray(kit.linked) && (kit.linked.length > 0 || Boolean(kit.loader)) &&
    new Set(kit.linked).size === kit.linked.length && kit.linked.every(id => kit.machines.some(m => m.id === id))),
    'Invalid linked machines');
  // The bundled stock menu is authenticated where it is used (buildAssets).
  check(typeof kit.stockCatalog === 'string' && kit.stockCatalog.length <= 2 * 1024 ** 2, 'Missing bundled stock menu');
  check(await screenTemplateOk(kit), 'Platform screen template differs from the supported ABI');
  const ids = new Set(kit.machines.map(m => m.id)), names = new Set();
  const objects = [];
  for (const o of kit.objects) {
    check(!names.has(o.name) && o.name !== RECORDS_OBJECT && o.name !== LOADER_RECORDS_OBJECT &&
      (o.owner === null || ids.has(o.owner)), 'Duplicate or unowned object');
    if (o.moduleUsers !== undefined || o.name.startsWith('sdk/modules/')) {
      check(o.owner === null && o.name.startsWith('sdk/modules/') && Array.isArray(o.moduleUsers) &&
        o.moduleUsers.length && new Set(o.moduleUsers).size === o.moduleUsers.length &&
        o.moduleUsers.every(id => ids.has(id)) && o.service === undefined && !o.extension && !o.runtime,
        'Invalid shared machine module');
    }
    check(o.service === undefined || (o.owner === null &&
      (Object.hasOwn(kit.profile.services ?? {}, o.service) || (o.service === 'full_memory' && Boolean(kit.fullMemory)))),
      'Undeclared service: ' + o.service);
    const inputVariant = o.requiresService ?? o.unlessService;
    if (inputVariant !== undefined) {
      const featureObject = o.extension ? 'extension_' + o.extension :
        /^(startup|screen_order|extension_runtime|extension_collection|extension_stock)$/.test(o.name.split('/').at(-1).slice(0, -2))
          ? o.name.split('/').at(-1).slice(0, -2) : null;
      const validName = o.requiresService
        ? /^sdk\/aux_(tracks|hooks)\.o$/.test(o.name) || (featureObject && o.name === 'sdk/' + featureObject + '.o')
        : /^sdk\/aux_(tracks|hooks)_plain\.o$/.test(o.name) || (featureObject && o.name === 'sdk/plain/' + featureObject + '.o');
      const absentMonitor = o.name === 'sdk/input_monitor_absent.o' &&
        o.service === 'motion_runtime' && o.unlessService === 'input_monitor';
      check(o.owner === null && (((inputVariant === 'input_overlay' ||
        (inputVariant === 'motion_runtime' && ['extension_runtime','extension_collection','extension_stock'].includes(featureObject))) &&
        validName) || absentMonitor) &&
        !(o.requiresService !== undefined && o.unlessService !== undefined), 'Invalid input overlay variant');
    }
    check(o.runtime === undefined || (o.runtime === true && o.owner === null && o.service === undefined &&
      /^sdk\/runtime\/_[A-Za-z0-9_]+\.o$/.test(o.name)), 'Invalid runtime object');
    check(o.extension === undefined || (o.owner === null && o.service === undefined && extensionIds.has(o.extension)),
      'Undeclared extension object');
    names.add(o.name);
    const bytes = decode64(o.bytes);
    check(await sha256(bytes) === o.sha256, 'Curated object hash mismatch: ' + o.name);
    objects.push({...o, ...readObject(bytes)});
  }
  // Each unit capability's objects off (0) and on (1) (tooling.browser_kit.unit_sources):
  // SDK objects of the kit, by name, each value naming the same ones.
  const unitSources = {};
  check(kit.unitSources === undefined || typeof kit.unitSources === 'object' && kit.unitSources !== null &&
    Object.keys(kit.unitSources).length > 0, 'Invalid unit sources');
  for (const [c, values] of Object.entries(kit.unitSources ?? {})) {
    const named = new Set();
    check(kit.profile.services?.[c]?.join() === c && !kit.profile.patches.some(edit => edit.service === c) &&
      values && typeof values === 'object' && Object.keys(values).sort().join() === '0,1', 'Invalid unit sources: ' + c);
    unitSources[c] = {};
    for (const [value, entries] of Object.entries(values)) {
      check(Array.isArray(entries) && entries.length > 0 && new Set(entries.map(o => o.name)).size === entries.length &&
        entries.every(o => objects.some(base => base.name === o.name && base.owner === null && base.service === undefined &&
          base.extension === undefined && !base.runtime)) &&
        (named.size === 0 || entries.length === named.size && entries.every(o => named.has(o.name))), 'Invalid unit sources: ' + c);
      entries.forEach(o => named.add(o.name));
      unitSources[c][value] = [];
      for (const o of entries) {
        const bytes = decode64(o.bytes);
        check(await sha256(bytes) === o.sha256, 'Curated object hash mismatch: ' + o.name);
        unitSources[c][value].push({name: o.name, owner: null, sha256: o.sha256, path: `unit-sources/${c}/${value}/${o.name}`,
          ...readObject(bytes)});
      }
    }
  }
  // A switch replaces only its SDK units or buffered effect adapters. The warm-start call
  // belongs to both startup variants, after linkModule selects the input overlay.
  function switchTarget(c, base) {
    if (base.extension !== undefined || base.runtime) return false;
    if (c === 'l2_loader' && base.owner === null &&
        (base.name === 'sdk/startup.o' || base.name === 'sdk/plain/startup.o')) return true;
    if (base.requiresService !== undefined || base.unlessService !== undefined) return false;
    if (base.owner === null) return base.service !== undefined || c === 'l2_data' && base.name === 'sdk/benchmark.o';
    return c === 'l2_data' && base.owner && base.name === base.owner + '/fx_object.o';
  }
  const switchUnits = {};
  check(kit.switchUnits === undefined || typeof kit.switchUnits === 'object' && kit.switchUnits !== null &&
    !Array.isArray(kit.switchUnits) && Object.keys(kit.switchUnits).length > 0, 'Invalid switch units');
  for (const [c, entries] of Object.entries(kit.switchUnits ?? {})) {
    check((kit.switches ?? []).includes(c) && Array.isArray(entries) && entries.length > 0 &&
      new Set(entries.map(o => o?.name)).size === entries.length &&
      entries.every(o => o && Object.keys(o).sort().join() === 'bytes,name,sha256' &&
        objects.some(base => base.name === o.name && switchTarget(c, base))), 'Invalid switch units: ' + c);
    switchUnits[c] = [];
    for (const o of entries) {
      const bytes = decode64(o.bytes);
      check(await sha256(bytes) === o.sha256, 'Curated object hash mismatch: ' + o.name);
      const base = objects.find(x => x.name === o.name);
      switchUnits[c].push({name: o.name, owner: base.owner, sha256: o.sha256, service: base.service, path: `switch-units/${c}/${o.name}`,
        ...readObject(bytes)});
    }
  }
  // Heap voice synths' units for the experimental larger layout (tooling.browser_kit.layout_objects):
  // each replaces the kit object of its name, which a synth with heap voices owns, its voice and
  // registration units together (pairedUnits).
  let layoutObjects;
  if (kit.layoutObjects !== undefined) {
    const entries = kit.layoutObjects?.expanded;
    check(kit.layoutObjects && typeof kit.layoutObjects === 'object' && Object.keys(kit.layoutObjects).join() === 'expanded' &&
      Array.isArray(entries) && entries.length > 0 && new Set(entries.map(o => o?.name)).size === entries.length &&
      entries.every(o => o && Object.keys(o).sort().join() === 'bytes,name,owner,sha256' &&
        objects.some(base => base.name === o.name && base.owner === o.owner && base.service === undefined &&
          base.extension === undefined && !base.runtime) &&
        kit.machines.some(m => m.id === o.owner && m.kind === 'synth' && m.heapVoices)) && pairedUnits(entries),
      'Invalid layout objects');
    layoutObjects = {expanded: []};
    for (const o of entries) {
      const bytes = decode64(o.bytes);
      check(await sha256(bytes) === o.sha256, 'Curated object hash mismatch: ' + o.name);
      layoutObjects.expanded.push({name: o.name, owner: o.owner, sha256: o.sha256, path: `layouts/expanded/${o.name}`,
        ...readObject(bytes)});
    }
  }
  // A grayscale design's own display units (tooling.browser_kit.graphics_objects, SDK 1.45): each replaces the kit
  // object of its name, which a machine declaring such a design owns, for that machine set to grayscale (graphicsKit).
  // None is a unit the larger memory layout replaces too.
  let graphicsObjects;
  if (kit.graphicsObjects !== undefined) {
    const entries = kit.graphicsObjects?.grayscale;
    const moved = new Set((layoutObjects?.expanded ?? []).map(o => o.name));
    check(kit.graphicsObjects && typeof kit.graphicsObjects === 'object' && Object.keys(kit.graphicsObjects).join() === 'grayscale' &&
      Array.isArray(entries) && entries.length > 0 && new Set(entries.map(o => o?.name)).size === entries.length &&
      entries.every(o => o && Object.keys(o).sort().join() === 'bytes,name,owner,sha256' && !moved.has(o.name) &&
        objects.some(base => base.name === o.name && base.owner === o.owner && base.service === undefined &&
          base.extension === undefined && !base.runtime) &&
        kit.machines.some(m => m.id === o.owner && m.grayscaleCode === true)), 'Invalid graphics objects');
    graphicsObjects = {grayscale: []};
    for (const o of entries) {
      const bytes = decode64(o.bytes);
      check(await sha256(bytes) === o.sha256, 'Curated object hash mismatch: ' + o.name);
      graphicsObjects.grayscale.push({name: o.name, owner: o.owner, sha256: o.sha256, path: `graphics/grayscale/${o.name}`,
        ...readObject(bytes)});
    }
  }
  for (const id of extensionIds) {
    const owned = objects.filter(o => o.extension === id);
    if (extensions.find(e => e.id === id).linked === false) {
      check(owned.length === 0, 'A settings extension links no code: ' + id);
      continue;
    }
    const primary = owned.filter(o => o.unlessService === undefined);
    const alternatives = owned.filter(o => o.unlessService !== undefined);
    const hasAccessor = o => o.symbols.some(s => s.section && s.binding === 1 &&
      s.name === 'sdk_extension_' + id + '_entry');
    check(primary.length === 1 && hasAccessor(primary[0]) && alternatives.length <= 1 &&
      (primary[0].requiresService ? alternatives.length === 1 && hasAccessor(alternatives[0]) :
        alternatives.length === 0), 'Missing extension accessor: ' + id);
  }
  if (kit.loader !== undefined) {
    const loader = kit.loader;
    check(loader && typeof loader === 'object' && !Array.isArray(loader) &&
      typeof loader.interface === 'string' && /^\d+\.\d+$/.test(loader.interface) &&
      Array.isArray(loader.abi) && loader.abi.length === 2 && loader.abi.every(Number.isInteger) &&
      loader.abi.join('.') === loader.interface &&
      Number.isInteger(loader.format) && loader.format === 4 &&
      loader.device === 'op-xy' && loader.os === '1.2.1' &&
      Number.isInteger(loader.slots) && loader.slots > 0 && loader.slots <= CONTRACT_MAX_HELD + CONTRACT_MAX_EXTENSIONS &&
      Number.isInteger(loader.rowBytes) && loader.rowBytes > 0 &&
      Number.isInteger(loader.companionBytes) && loader.companionBytes > 0 &&
      loader.asset === 'xymod.svg' && typeof loader.genericPage === 'string' &&
      typeof loader.genericPageSha256 === 'string' && /^[0-9a-f]{64}$/.test(loader.genericPageSha256) &&
      await sha256(utf8.encode(loader.genericPage)) === loader.genericPageSha256 &&
      Array.isArray(loader.capabilities) && loader.capabilities.every(c => typeof c === 'string' && c.length > 0) &&
      Array.isArray(loader.exports) && loader.exports.length > 0 &&
      loader.exports.every(e => e && typeof e.name === 'string' && typeof e.symbol === 'string' &&
        (e.service === undefined || Object.hasOwn(kit.profile.services ?? {}, e.service))),
      'Invalid startup loader metadata');
    check(objects.some(o => o.name === 'sdk/loadable.o' && o.owner === null && o.service === 'loadable'),
      'Startup loader kit is missing sdk/loadable.o');
  }
  if (kit.packages !== undefined) {
    check(kit.loader !== undefined, 'Loadable package catalog requires a loader-base kit');
    const index = kit.packages;
    check(index && typeof index === 'object' && !Array.isArray(index) &&
      index.schema === 'open-xy.catalog-packages' && index.schema_version === 1 &&
      index.device === kit.loader.device &&
      Array.isArray(index.packages), 'Invalid loadable package index');
    const packageIds = new Set();
    for (const pkg of index.packages) {
      check(pkg && typeof pkg === 'object' && typeof pkg.id === 'string' && CONTRACT_ID.test(pkg.id) &&
        !packageIds.has(pkg.id) && !ids.has(pkg.id) && !(kit.extensions ?? []).some(e => e.id === pkg.id) &&
        LOADABLE_KINDS.includes(pkg.kind) && pkg.file === pkg.id + '.xymod' &&
        Number.isInteger(pkg.bytes) && pkg.bytes > 0 &&
        typeof pkg.sha256 === 'string' && /^[0-9a-f]{64}$/.test(pkg.sha256) &&
        typeof pkg.crc32 === 'string' && /^[0-9a-f]{8}$/.test(pkg.crc32) &&
        Number.isInteger(pkg.format) && typeof pkg.interface === 'string' && /^\d+\.\d+$/.test(pkg.interface) &&
        Array.isArray(pkg.needs) && pkg.needs.every(n => typeof n === 'string' && n.length > 0) &&
        validKeywords(pkg) && (pkg.origin === undefined || pkg.source !== undefined && ['official', 'catalog'].includes(pkg.origin)) &&
        (pkg.source === undefined || (pkg.source && typeof pkg.source === 'object' &&
          validSource({repository: pkg.source.repository, tag: pkg.source.tag, commit: pkg.source.commit, maintainer: pkg.source.maintainer}) &&
          (pkg.source.path === undefined || (typeof pkg.source.path === 'string' && pkg.source.path.length > 0 && !pkg.source.path.includes('..'))))) &&
        // What the lists show without its preview file (tooling/package_preview.py list_fields).
        (pkg.controls === undefined || Array.isArray(pkg.controls) && pkg.controls.every(c => typeof c === 'string')) &&
        (pkg.icon === undefined || typeof pkg.icon === 'string') &&
        (pkg.features === undefined || pkg.kind === 'synth' && Array.isArray(pkg.features) && pkg.features.length === 1 && pkg.features[0] === 'auxTrack'),
        'Invalid loadable package entry: ' + (pkg?.id ?? 'unknown'));
      checkStockId(kit.profile, pkg.id, pkg.name ?? pkg.id);
      packageIds.add(pkg.id);
    }
  }
  return {...kit, objects, ...(kit.unitSources ? {unitSources} : {}), ...(kit.switchUnits ? {switchUnits} : {}),
    ...(layoutObjects ? {layoutObjects} : {}), ...(graphicsObjects ? {graphicsObjects} : {})};
}

// Whether a kit carries a capability an extension declares (docs/builder.md#capabilities): one
// whose edits are fixed bytes, at least one of them not stock's when it has no hooks (image edits,
// load_governor's and pitch_constants' included, and fast_memory's data moves); one whose hooks enter its own service's SDK
// objects, which the kit holds (block_trims, output_slack); or one with no edit that chooses its
// SDK units' sources (fast_helpers: kit.unitSources). A capability that changes every machine's
// generated code (idle) has none of its objects in a kit, whose export refuses it: never carried.
// The capabilities whose work is a step after the link (tooling/extensions.py step_capabilities): 0 off or 1 on.
const STEP_CAPABILITIES = ['hot_code'];
function carriedCapability(kit, c) {
  if (kit.profile.services?.[c]?.join() !== c) return false;
  const edits = kit.profile.patches.filter(edit => edit.service === c);
  // A step capability (hot_code) has no edits: the builder runs its step (builder/hot_code.mjs).
  if (!edits.length) return Object.hasOwn(kit.unitSources ?? {}, c) || STEP_CAPABILITIES.includes(c) && kit.profile[c] !== undefined;
  if (!edits.every(edit => ['limit', 'hook', 'move'].includes(edit.kind))) return false;
  return edits.some(edit => edit.kind === 'hook') ? kit.objects.some(o => o.service === c)
    : edits.some(edit => !edit.choices && edit.before !== edit.after);
}

// The value of each unit capability (fast_helpers) a build links (linkKit): 1 when a selected extension
// carries it (chosenSettings), 0 (off, the plain sources every build without it links) otherwise.

export function unitSettings(kit, extensionIds = [], settings = {}) {
  const chosen = chosenSettings(kit, {extensions: extensionIds}, settings), carried = carriedUnits(kit, extensionIds), values = {};
  for (const c of Object.keys(kit.unitSources ?? {})) {
    values[c] = carried.includes(c) ? chosen[c] ?? 0 : 0;
    check(Object.hasOwn(kit.unitSources[c], String(values[c])), 'Setting outside its range: ' + c);
  }
  return values;
}
// The unit capabilities the selected extensions carry.
const carriedUnits = (kit, extensionIds) => Object.keys(kit.unitSources ?? {}).filter(c =>
  (kit.extensions ?? []).some(e => extensionIds.includes(e.id) && (e.capabilities ?? []).includes(c)));

// Profile services a selection needs: each names the machine kinds that use it,
// and 'extension' for any selected extension. tooling.firmware.active_services
// applies the same rule.
export function activeServices(profile, machines) {
  const active = new Set(Object.entries(profile.services ?? {})
    .filter(([, users]) => machines.some(m => users.includes(m.kind) || (m.features ?? []).some(f => users.includes(f))))
    .map(([name]) => name));
  if (profile.full_memory) active.add('full_memory');
  return active;
}

// The generated buffer list names each effect by a weak ID. GNU ld supplies zero for omitted effects.
const optionalEffect = (o, s) => o.name === 'sdk/l2_loader.o' && s.binding === 2 && !s.section &&
  /^[A-Za-z_][A-Za-z0-9_]*_fx_id$/.test(s.name);

// Arithmetic members and SDK tables are both lazy. Resolve the selected machines'
// imports before allocating sections, so an unreferenced table costs zero bytes.
export function selectRuntime(objects, candidates, definitions = {}) {
  const defined = new Set(Object.keys(definitions)), undefinedNames = new Set();
  const names = o => {
    const exports = new Set(), imports = new Set();
    for (const s of o.symbols) {
      if (!s.binding || !s.name || s.type === 4) continue;
      if (optionalEffect(o, s)) continue;
      check(s.binding === 1, 'Weak object symbols are unsupported');
      (s.section ? exports : imports).add(s.name);
    }
    return {exports, imports};
  };
  for (const o of objects) {
    const s = names(o);
    for (const n of s.exports) defined.add(n);
    for (const n of s.imports) undefinedNames.add(n);
  }
  const entries = candidates.map(o => ({o, ...names(o)})).sort((a, b) => a.o.name < b.o.name ? -1 : 1);
  const chosen = new Set();
  for (const {o, exports} of entries) {
    if (o.name.startsWith('sdk/runtime/_opxy_'))
      check(![...exports].some(n => defined.has(n)), 'Object replaces SDK table: ' + o.name);
  }
  while (true) {
    const pending = new Set([...undefinedNames].filter(n => !defined.has(n)));
    const additions = entries.filter(e => !chosen.has(e.o) && [...e.exports].some(n => pending.has(n)));
    if (!additions.length) break;
    for (const e of additions) {
      check(![...e.exports].some(n => defined.has(n)), 'Runtime member replaces an existing definition: ' + e.o.name);
      chosen.add(e.o);
      for (const n of e.exports) defined.add(n);
      for (const n of e.imports) undefinedNames.add(n);
    }
  }
  return entries.filter(e => chosen.has(e.o)).map(e => e.o);
}

// Machine records (sdk/platform/opxy-1.2.1/runtime/MachineRecord.hpp, tooling/records.py). Each
// machine's own objects define its record; a selection's one object of its own lists the
// selected machines' records by kind, then ID, and reserves the space startup builds the
// shared tables in, RECORD_TABLE_BYTES per machine and once more (MachineRecord.hpp
// kRecordTableBytes). No other object depends on which machines a selection holds.
export const RECORD_TABLE_BYTES = 208;
export const RECORDS_OBJECT = 'sdk/machine_records.o';
export const LOADER_RECORDS_OBJECT = 'sdk/loadable_records.o';
// The loaded synths' shared voice pool, in kit.l2 by this ID (tooling/l2_loader.py POOL).
const LOADED_POOL = {id: 'loaded-pool', name: 'Loaded synths', kind: 'pool'};
const RECORDS_SYMBOLS = new Set(['sdk_machine_records', 'sdk_machine_record_count', 'sdk_machine_record_space',
  'sdk_machine_record_space_bytes']);
const RECORD_KINDS = ['synth', 'drum', 'sample', 'effect', 'player'];
export const recordOrder = machines => [...machines].sort((a, b) =>
  RECORD_KINDS.indexOf(a.kind) - RECORD_KINDS.indexOf(b.kind) || (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
// An ELF string table as the GNU assembler writes it (BFD's elf_strtab finalize): names in
// order, except that a name ending another is not written but points into it. Sorted by
// their reversed text, each name is merged into the next one it ends. `at` is each name's offset.
function stringTable(names) {
  const reversed = s => [...s].reverse().join('');
  const sorted = [...new Set(names)].sort((x, y) => {
    const a = reversed(x), b = reversed(y);
    for (let i = 0; i < Math.min(a.length, b.length); i++) if (a[i] !== b[i]) return a.charCodeAt(i) - b.charCodeAt(i);
    return a.length - b.length;
  });
  const parent = new Map();
  let kept = sorted.at(-1);
  for (let i = sorted.length - 2; i >= 0; i--) {
    const name = sorted[i];
    if (kept.endsWith(name)) parent.set(name, kept); else kept = name;
  }
  const offsets = new Map();
  let size = 1;
  for (const name of names) if (!parent.has(name) && !offsets.has(name)) { offsets.set(name, size); size += name.length + 1; }
  for (const [name, into] of parent) offsets.set(name, offsets.get(into) + into.length - name.length);
  const strings = new Uint8Array(size);
  for (const name of names) if (!parent.has(name)) strings.set(utf8.encode(name), offsets.get(name));
  return {strings, at:names.map(name => offsets.get(name))};
}
// The records object for these machines, byte for byte as the pinned assembler writes
// tooling/records.py's assembly of them (tests/test_machine_records.py compares the two).
export function recordsObject(machines, {allowEmpty = false} = {}) {
  const ordered = recordOrder(machines), count = ordered.length, space = (count + 1) * RECORD_TABLE_BYTES;
  check((allowEmpty ? count >= 0 : count > 0) && count <= 256 && ordered.every(m => MACHINE_ID.test(m.prefix)) &&
    new Set(ordered.map(m => m.prefix)).size === count, 'Invalid machine records');
  const names = ['sdk_machine_record_count', 'sdk_machine_record_space_bytes', 'sdk_machine_records',
    ...ordered.map(m => m.prefix + '_record'), 'sdk_machine_record_space'];
  const {strings, at} = stringTable(names);
  const rodata = 8 + 4 * count, symbols = 5 + names.length;
  const symtab = align(52 + rodata, 4), strtab = symtab + 16 * symbols;
  if (count === 0) {
    const sectionNames = utf8.encode('\0.symtab\0.strtab\0.shstrtab\0.text\0.data\0.bss\0.rodata\0');
    const shstrtab = strtab + strings.length, headers = align(shstrtab + sectionNames.length, 4);
    const bytes = new Uint8Array(headers + 8 * 40), d = view(bytes);
    const w16 = (o, n) => d.setUint16(o, n, true), w32 = (o, n) => d.setUint32(o, n, true);
    bytes.set([0x7f, 0x45, 0x4c, 0x46, 1, 1, 1]);
    w16(16, 1); w16(18, 106); w32(20, 1); w32(32, headers); w16(40, 52); w16(46, 40); w16(48, 8); w16(50, 7);
    w32(52, 0); w32(56, space);
    const symbol = (i, name, value, info, section) => {
      w32(symtab + 16 * i, name); w32(symtab + 16 * i + 4, value); bytes[symtab + 16 * i + 12] = info; w16(symtab + 16 * i + 14, section);
    };
    for (let s = 1; s <= 4; s++) symbol(s, 0, 0, 3, s);
    symbol(5, at[0], 0, 0x10, 4); symbol(6, at[1], 4, 0x10, 4); symbol(7, at[2], 8, 0x10, 4);
    symbol(8, at[3], 0, 0x10, 3);
    bytes.set(strings, strtab); bytes.set(sectionNames, shstrtab);
    const section = (i, words) => words.forEach((v, j) => w32(headers + 40 * i + 4 * j, v));
    section(1, [0x1b, 1, 6, 0, 52, 0, 0, 0, 4, 0]);
    section(2, [0x21, 1, 3, 0, 52, 0, 0, 0, 4, 0]);
    section(3, [0x27, 8, 3, 0, 52, space, 0, 0, 4, 0]);
    section(4, [0x2c, 1, 2, 0, 52, rodata, 0, 0, 4, 0]);
    section(5, [0x01, 2, 0, 0, symtab, 16 * symbols, 6, 5, 4, 16]);
    section(6, [0x09, 3, 0, 0, strtab, strings.length, 0, 0, 1, 0]);
    section(7, [0x11, 3, 0, 0, shstrtab, sectionNames.length, 0, 0, 1, 0]);
    return bytes;
  }
  const sectionNames = utf8.encode('\0.symtab\0.strtab\0.shstrtab\0.text\0.data\0.bss\0.rela.rodata\0');
  const rela = align(strtab + strings.length, 4);
  const shstrtab = rela + 12 * count, headers = align(shstrtab + sectionNames.length, 4);
  const bytes = new Uint8Array(headers + 9 * 40), d = view(bytes);
  const w16 = (o, n) => d.setUint16(o, n, true), w32 = (o, n) => d.setUint32(o, n, true);
  bytes.set([0x7f, 0x45, 0x4c, 0x46, 1, 1, 1]);
  w16(16, 1); w16(18, 106); w32(20, 1); w32(32, headers); w16(40, 52); w16(46, 40); w16(48, 9); w16(50, 8);
  w32(52, count); w32(56, space);
  const symbol = (i, name, value, info, section) => {
    w32(symtab + 16 * i, name); w32(symtab + 16 * i + 4, value); bytes[symtab + 16 * i + 12] = info; w16(symtab + 16 * i + 14, section);
  };
  for (let s = 1; s <= 4; s++) symbol(s, 0, 0, 3, s);  // the section symbols
  symbol(5, at[0], 0, 0x10, 4); symbol(6, at[1], 4, 0x10, 4); symbol(7, at[2], 8, 0x10, 4);
  for (let i = 0; i < count; i++) {
    symbol(8 + i, at[3 + i], 0, 0x10, 0);
    w32(rela + 12 * i, 8 + 4 * i); w32(rela + 12 * i + 4, (8 + i) << 8 | 18);
  }
  symbol(symbols - 1, at[names.length - 1], 0, 0x10, 3);
  bytes.set(strings, strtab); bytes.set(sectionNames, shstrtab);
  const section = (i, words) => words.forEach((v, j) => w32(headers + 40 * i + 4 * j, v));
  section(1, [0x1b, 1, 6, 0, 52, 0, 0, 0, 4, 0]);
  section(2, [0x21, 1, 3, 0, 52, 0, 0, 0, 4, 0]);
  section(3, [0x27, 8, 3, 0, 52, space, 0, 0, 4, 0]);
  section(4, [0x31, 1, 2, 0, 52, rodata, 0, 0, 4, 0]);
  section(5, [0x2c, 4, 0x40, 0, rela, 12 * count, 6, 4, 4, 12]);
  section(6, [0x01, 2, 0, 0, symtab, 16 * symbols, 7, 5, 4, 16]);
  section(7, [0x09, 3, 0, 0, strtab, strings.length, 0, 0, 1, 0]);
  section(8, [0x11, 3, 0, 0, shstrtab, sectionNames.length, 0, 0, 1, 0]);
  return bytes;
}

// The numbers identities occupy, as each pool's bitmask (8 u32 words) for the startup loader, on top of `pools`
// (tooling/loadable/loader_source.py hold).
const LOADER_POOLS = ['engine', 'effect', 'player', 'page'];
function loaderBitmasks(rules, identities, pools = {}) {
  const held = Object.fromEntries(LOADER_POOLS.map(pool => [pool, new Set(pools[pool])]));
  for (const identity of identities) {
    for (const entry of occupied(rules, identity)) {
      const [slot, n] = entry.split(' ');
      held[slot].add(Number(n));
      if (slot === 'engine') held.effect.add(Number(n));  // stock reads an effect's number as its engine
    }
  }
  const bits = set => Array.from({length: 8}, (_, w) => {
    let word = 0;
    for (const n of set) if (Math.floor(n / 32) === w) word = (word | (1 << (n % 32))) >>> 0;
    return word;
  });
  return Object.fromEntries(LOADER_POOLS.map(pool => [pool, bits(held[pool])]));
}

// Base-specific startup loader records object, byte for byte as the pinned assembler writes
// tooling/loadable/loader_source.py records_assembly (L2 flag, each pool's occupied numbers (base_numbers) and the site's
// reserved ones (reserved_numbers), the built-in machines' searched-table rows and their bytes, export bindings, and
// offered capability strings). The fixed numbers are in the loader itself.
export function loaderRecordsObject(kit, builtInMachines, numbers, services, selectedExtensions = []) {
  const loader = kit.loader;
  check(loader && typeof loader === 'object', 'Missing startup loader metadata');
  const l2 = services.has('l2_loader') ? 1 : 0;
  const rules = kit.profile.identities;
  const taken = loaderBitmasks(rules, builtInMachines.map(m => numbers[m.id]).filter(Boolean), {engine: rules.effects, page: [rules.pages - 1]});
  const reserved = loaderBitmasks(rules, (kit.reserved ?? []).map(r => r.numbers));
  const rows = builtInMachines.length + 1;  // the runtime adds a row per slot on its heap
  const space = rows * loader.rowBytes + loader.companionBytes;
  const builtInGuiBytes = builtInMachines.reduce((n, m) => n + (m.guiPageBytes ?? 0), 0) +
    selectedExtensions.reduce((n, e) => n + (e.guiPageBytes ?? 0), 0);
  // An export whose service the base leaves out: kit_absent when its 0 means none, else kit_missing, which the loader
  // refuses a file for importing (tooling/loadable/loader_source.py absent_symbol).
  const exportSymbols = loader.exports.map(e => e.service && !services.has(e.service) ? (e.absent ?? 'kit_absent') : e.symbol);
  const uniqueExports = [];
  for (const sym of exportSymbols) if (!uniqueExports.includes(sym)) uniqueExports.push(sym);
  const capabilities = [...offeredLoadableCapabilities(kit, {services})];
  const encodedCaps = capabilities.map(c => utf8.encode(c + '\0'));
  const exportsAt = 0x114, capsAt = exportsAt + 4 * exportSymbols.length;
  const capStringsAt = capsAt + 4 * capabilities.length;
  const capOffsets = [];
  let cursor = capStringsAt;
  for (const buf of encodedCaps) { capOffsets.push(cursor); cursor += buf.length; }
  const rodata = align(cursor, 4);
  const names = [
    'sdk_loader_l2', 'sdk_loader_taken', 'sdk_loader_reserved',
    'sdk_loader_table_rows', 'sdk_loader_table_space_bytes', 'sdk_loader_capability_count',
    'sdk_loader_built_in_gui_bytes',
    'sdk_loader_exports', ...uniqueExports, 'sdk_loader_capabilities',
  ];
  const {strings, at} = stringTable(names);
  const sectionNames = utf8.encode('\0.symtab\0.strtab\0.shstrtab\0.text\0.data\0.bss\0.rela.rodata\0');
  const symbols = 5 + names.length, relaCount = exportSymbols.length + capabilities.length;
  const symtab = align(52 + rodata, 4), strtab = symtab + 16 * symbols;
  const rela = align(strtab + strings.length, 4);
  const shstrtab = rela + 12 * relaCount, headers = align(shstrtab + sectionNames.length, 4);
  const bytes = new Uint8Array(headers + 9 * 40), d = view(bytes);
  const w16 = (o, n) => d.setUint16(o, n, true), w32 = (o, n) => d.setUint32(o, n, true);
  bytes.set([0x7f, 0x45, 0x4c, 0x46, 1, 1, 1]);
  w16(16, 1); w16(18, 106); w32(20, 1); w32(32, headers); w16(40, 52); w16(46, 40); w16(48, 9); w16(50, 8);
  // .rodata payload
  w32(52 + 0x00, l2);
  [taken, reserved].flatMap(held => LOADER_POOLS.flatMap(pool => held[pool])).forEach((word, i) => w32(52 + 0x04 + 4 * i, word));
  w32(52 + 0x104, rows);
  w32(52 + 0x108, space);
  w32(52 + 0x10c, capabilities.length);
  w32(52 + 0x110, builtInGuiBytes);
  capOffsets.forEach((off, i) => w32(52 + capsAt + 4 * i, off));
  encodedCaps.forEach((buf, i) => bytes.set(buf, 52 + capOffsets[i]));
  // .symtab
  const symbol = (i, name, value, info, section) => {
    w32(symtab + 16 * i, name); w32(symtab + 16 * i + 4, value); bytes[symtab + 16 * i + 12] = info; w16(symtab + 16 * i + 14, section);
  };
  for (let s = 1; s <= 4; s++) symbol(s, 0, 0, 3, s);
  const fixedOffsets = [0x00, 0x04, 0x84, 0x104, 0x108, 0x10c, 0x110, exportsAt];
  fixedOffsets.forEach((off, i) => symbol(5 + i, at[i], off, 0x10, 4));
  const exportSymBase = 5 + fixedOffsets.length;
  uniqueExports.forEach((_sym, i) => symbol(exportSymBase + i, at[fixedOffsets.length + i], 0, 0x10, 0));
  const capsSym = exportSymBase + uniqueExports.length;
  symbol(capsSym, at[fixedOffsets.length + uniqueExports.length], capsAt, 0x10, 4);
  // .rela.rodata
  let r = 0;
  for (let i = 0; i < exportSymbols.length; i++, r++) {
    const symIdx = exportSymBase + uniqueExports.indexOf(exportSymbols[i]);
    w32(rela + 12 * r, exportsAt + 4 * i);
    w32(rela + 12 * r + 4, (symIdx << 8) | 18);
    w32(rela + 12 * r + 8, 0);
  }
  for (let i = 0; i < capabilities.length; i++, r++) {
    w32(rela + 12 * r, capsAt + 4 * i);
    w32(rela + 12 * r + 4, (4 << 8) | 18);
    w32(rela + 12 * r + 8, capOffsets[i]);
  }
  bytes.set(strings, strtab); bytes.set(sectionNames, shstrtab);
  const section = (i, words) => words.forEach((v, j) => w32(headers + 40 * i + 4 * j, v));
  section(1, [0x1b, 1, 6, 0, 52, 0, 0, 0, 4, 0]);
  section(2, [0x21, 1, 3, 0, 52, 0, 0, 0, 4, 0]);
  section(3, [0x27, 8, 3, 0, 52, 0, 0, 0, 4, 0]);
  section(4, [0x31, 1, 2, 0, 52, rodata, 0, 0, 4, 0]);
  section(5, [0x2c, 4, 0x40, 0, rela, 12 * relaCount, 6, 4, 4, 12]);
  section(6, [0x01, 2, 0, 0, symtab, 16 * symbols, 7, 5, 4, 16]);
  section(7, [0x09, 3, 0, 0, strtab, strings.length, 0, 0, 1, 0]);
  section(8, [0x11, 3, 0, 0, shstrtab, sectionNames.length, 0, 0, 1, 0]);
  return {elf: bytes, meta: {l2: Boolean(l2), taken, reserved, rows, space, capabilities, exports: exportSymbols}};
}

// The data symbols SDK code names stock data through (tooling/native.py data_symbols): every link
// defines them, at stock's address, or where the data moves (data_moves) put it with their service.
export function dataSymbols(profile, services) {
  const moves = (profile.data_moves ?? []).filter(m => services.has(m.service));
  return Object.fromEntries(Object.entries(profile.data_symbols ?? {}).map(([name, hex]) => {
    const address = Number(hex), m = moves.find(m => address >= Number(m.address) && address < Number(m.address) + m.bytes);
    return [name, m ? address - Number(m.address) + Number(m.to) : address];
  }));
}
// Match tooling.native.services.stock_imports. Check each input before combining its imports.
const stockAdapters = new Set(['voice.o', 'display.o', 'screen.o', 'registration.o', 'control.o',
  'fx_object.o', 'sample_voice.o', 'player_object.o']);
const stockSymbol = /^stock_[0-9a-f]{8}$/;
// tooling/l1_decode.py SDRAM and ON_CHIP.
const stockMemory = [[0x84000000, 0x90000000], [0x08010000, 0x08040000], [0x11800000, 0x11808000],
  [0x11900000, 0x11908000], [0x11a00000, 0x11a10000], [0x11b00000, 0x11b02000]];
export function stockImports(object, extensions = []) {
  const imports = [];
  for (const symbol of object.symbols) {
    if (!symbol.binding || symbol.section || !stockSymbol.test(symbol.name)) continue;
    const platform = object.owner === null && object.name.startsWith('sdk/') &&
      object.extension === undefined && !object.runtime && !object.moduleUsers;
    const [owner, file, extra] = object.name.split('/');
    const adapter = owner === object.owner && extra === undefined && stockAdapters.has(file);
    // generate_processor_panel puts the SDK display adapter inside the declared processor's object.
    const panel = object.extension !== undefined && object.owner === null &&
      object.name === 'sdk/extension_' + object.extension + '.o' &&
      extensions.some(e => e.id === object.extension && processorOf(e));
    check(platform || adapter || panel, object.name + ': stock symbols are private to platform code and generated adapters');
    const address = parseInt(symbol.name.slice(6), 16);
    check(stockMemory.some(([low, high]) => address >= low && address < high),
      object.name + ': ' + symbol.name + " outside stock's memory");
    imports.push(symbol.name);
  }
  return imports;
}

// The stock symbols among `names` (a link's imports; tooling/native/services.py stock_symbols):
// stock_<eight hex digits>, defined at that stock address, or where `place` puts it.
export const stockSymbols = (names, place = address => address) => Object.fromEntries([...new Set(names)].sort()
  .flatMap(name => stockSymbol.test(name) ? [[name, place(parseInt(name.slice(6), 16))]] : []));
// The loader zero-fill records a build's data moves add after its module (tooling.data_moves.build_fills).
const dataFills = (profile, services) => (profile.data_moves ?? []).filter(m => services.has(m.service));

// Extensions are linked only when named: omitting them builds none. `settings` are capability
// settings chosen over the extensions' own; here only the unit capabilities' (unitSettings) count.
// The l2_loader capability (docs/cpu-capabilities.md#l2_loader) in the builder: the same blobs and records as
// tooling/l2_loader.py finalize and records_data, from the kit's machine plans and table verdicts (kit.l2, made by
// the export from its native link) and this link. tests/test_browser_kit_export_cpu.py builds both and compares.
// With l2_wide (docs/cpu-capabilities.md#l2_wide) the loader has a second range, L2 above stock's 256 KB (wideStart,
// wideEnd): a blob may then take all of it, and tables up to tableLimit are copied (l2_loader.py BLOB_LIMIT,
// l2_hot.TABLE_LIMIT; tableCap without it). tests/test_l2_loader.py pins each to its Python value.
export const L2 = {arenaStart: 0x08025000, arenaEnd: 0x08034c00, align: 32, mergeGap: 64, veneerBytes: 10,
  veneer: [0xe14a, null, 0xe10a, null, 0x0052], calls: [9, 10, 13, 14], short: [1, 3, 4, 8, 19],
  records: 'sdk/l2_loader_records.o', table: 'sdk_l2_table', wideStart: 0x08040000, wideEnd: 0x08080000,
  tableCap: 16384, tableLimit: 49152};
const ceilTo = (n, a) => Math.ceil(n / a) * a;
const tupleCompare = (a, b) => {
  for (let i = 0; i < Math.max(a.length, b.length); i++) {
    const x = a[i], y = b[i];
    if (x === y) continue;
    if (x === undefined) return -1;
    if (y === undefined) return 1;
    return x < y ? -1 : 1;
  }
  return 0;
};
function l2Layout(segments) {
  const merged = [];
  for (const [address, size] of segments) {
    if (merged.length && address - merged.at(-1)[1] <= L2.mergeGap) merged.at(-1)[1] = Math.max(merged.at(-1)[1], address + size);
    else merged.push([address, address + size]);
  }
  const runs = []; let offset = 0;
  for (const [start, end] of merged) {
    offset = ceilTo(offset, L2.align) + start % L2.align;
    runs.push([start, end, offset]);
    offset += end - start;
  }
  return [runs, offset];
}
const l2BlobOffset = (runs, address) => {
  for (const [start, end, offset] of runs) if (start <= address && address < end) return offset + address - start;
  return null;
};
const l2Pcrel24 = (half0, displacement) => {
  const span = (displacement >> 1) & 0xffffff;
  return [(half0 & 0xff00) | span >>> 16, span & 0xffff];
};
function l2PlaceTables(tables, candidates, offset, capacity) {
  const lay = order => {
    let at = offset; const out = [], left = new Set();
    for (const k of order) {
      const [start, size] = tables[k];
      const here = ceilTo(at, L2.align) + start % L2.align;
      if (capacity !== null && ceilTo(here + size, L2.align) > capacity) { left.add(k); continue; }
      out.push([k, here]); at = here + size;
    }
    return [out, left];
  };
  const [placed, left] = lay([...candidates]);
  if (!left.size) return [placed, left];
  return lay([...candidates].sort((a, b) => tupleCompare([tables[a][1], a], [tables[b][1], b])));
}
// One link as finalize reads it (tooling/l2_loader.py Link).
// What an import no object defines resolves to: an unselected extension's accessor only in shared objects; a
// service's entry point, while the selection does not use the service, in any object (linkObjects).
const aliasOf = (aliases, o, name) =>
  o.owner === null && o.extension === undefined || aliases.services?.has(name) ? aliases.get(name) : undefined;
function l2Link(kit, objects, placements, module, globals, aliases) {
  const base = kit.profile.module_base, byName = new Map(objects.map(o => [o.name, o]));
  const sectionOf = (obj, name) => {
    const o = byName.get(obj), found = o ? o.sections.filter(s => s.name === name) : [];
    return found.length === 1 ? found[0] : null;
  };
  const value = (o, sym) => {
    if (sym.section === 0xfff1) return sym.value;
    const at = placements.get(o.name + ':' + sym.section);
    return at === undefined ? null : at + sym.value;
  };
  return {
    section(obj, name) {
      const s = sectionOf(obj, name), at = s && placements.get(obj + ':' + s.index);
      return s && s.size && at !== undefined ? [at, s.size] : null;
    },
    placed() {
      const out = [];
      for (const o of objects) for (const s of o.sections)
        if (s.group && s.size && placements.has(o.name + ':' + s.index)) out.push([o.name, s.name, placements.get(o.name + ':' + s.index), s.size]);
      return out;
    },
    relocations(obj, name) {
      const s = sectionOf(obj, name);
      if (!s) return null;
      const o = byName.get(obj);
      return o.relocations.filter(r => r.section === s.index).map(r => {
        const sym = o.symbols[r.symbol];
        const S = sym.section ? value(o, sym) : globals.get(sym.name) ?? (optionalEffect(o, sym) ? 0 : aliasOf(aliases, o, sym.name));
        return [r.offset, r.type, S === null || S === undefined ? null : S + r.addend];
      });
    },
    half: address => { check(address >= base && address + 2 <= base + module.length, 'No linked bytes'); return view(module).getUint16(address - base, true); },
    word: address => { check(address >= base && address + 4 <= base + module.length, 'No linked bytes'); return view(module).getUint32(address - base, true); },
    symbol: name => globals.has(name) ? globals.get(name) : null,
    // The object's name and content hash, as a verdict's key names it (tooling/l2_loader.py Link.identity): a name may
    // stand for several builds of it (memoryKit's larger layout units), and one's verdicts never stand for another's.
    identity: obj => { const o = byName.get(obj); return typeof o?.sha256 === 'string' ? `${obj}@${o.sha256}` : null; },
  };
}
// A table pair's verdict key (tooling/l2_loader.py _site_key); null, so no verdict, for an object without an identity.
const l2Key = (link, obj, name, offset) => { const id = link.identity(obj); return id === null ? null : `${id}|${name}|${offset}`; };
// tableCap: the largest table copied (tooling/l2_loader.py TABLE_CAP; larger ones stay in DDR).
export function l2Finalize(plan, proven, link, capacity, tableCap = L2.tableCap) {
  const segments = [];
  for (const [obj, name] of plan.code) {
    const at = link.section(obj, name);
    if (!at) return [null, `${obj} ${name}: not in the link`];
    segments.push([at[0], at[1], obj, name]);
  }
  segments.sort(tupleCompare);
  const [runs, codeBytes] = l2Layout(segments);
  const covered = new Map(segments.map(s => [s.join('\u0000'), s]));
  for (const [obj, name, address, size] of link.placed()) {
    if (!runs.some(([start, end]) => start < address + size && address < end)) continue;
    if (!runs.some(([start, end]) => start <= address && address + size <= end)) return [null, `${obj} ${name}: straddles a segment edge`];
    const s = [address, size, obj, name];
    covered.set(s.join('\u0000'), s);
  }
  const tables = plan.tables.map(([obj, name, value, size, label]) => {
    const at = link.section(obj, name);
    return at ? [at[0] + value, size, obj, label] : null;
  });
  // Over the cap, or at an odd address or of an odd size (the loader copies halfwords): kept in DDR.
  const over = new Set(tables.flatMap((t, k) => t && (t[1] > tableCap || t[0] % 2 || t[1] % 2) ? [k] : []));
  const tableOf = target => { const k = tables.findIndex(t => t && target !== null && t[0] <= target && target < t[0] + t[1]); return k < 0 ? null : k; };
  const own = new Set(plan.code.map(([o, n]) => o + '\u0000' + n));
  const refs = tables.map(() => []), kept = new Set(), patches = [], veneers = new Set();
  for (const [address, size, obj, name] of [...covered.values()].sort(tupleCompare)) {
    const relocs = link.relocations(obj, name);
    if (!relocs) return [null, `${obj} ${name}: copied with the blob but not one known section`];
    for (const [off, kind, target] of relocs) {
      if (target === null) return [null, `${obj}: a relocation in ${name} names nothing linked`];
      const site = address + off, k = tableOf(target);
      if (k !== null) {
        if (over.has(k)) kept.add(k);
        else if (own.has(obj + '\u0000' + name) && (kind === 6 || kind === 7) &&
            link.half(site) === (kind === 7 ? Math.floor(target / 65536) : target & 0xffff)) refs[k].push([site, kind === 7, target, l2Key(link, obj, name, off)]);
        else kept.add(k);
        continue;
      }
      if (L2.short.includes(kind)) {
        if (!(address <= target && target < address + size)) return [null, `${obj}: a short relative branch leaves its section`];
        continue;
      }
      if (!L2.calls.includes(kind)) continue;
      const instruction = site - 2, h0 = link.half(instruction), h1 = link.half(instruction + 2);
      check((h0 & 0xfe00) === 0xe200, `${obj}: no CALL/JUMP.L`);
      let span = (h0 & 0xff) << 16 | h1;
      if (span & 0x800000) span -= 0x1000000;
      check(instruction + 2 * span === target, `${obj}: relocation and linked bytes disagree`);
      const here = l2BlobOffset(runs, instruction), there = l2BlobOffset(runs, target);
      if (there === null) { veneers.add(target); patches.push([here, h0, ['veneer', target]]); }
      else if (there - here !== target - instruction) patches.push([here, h0, there - here]);
    }
  }
  const veneerStart = ceilTo(codeBytes, 4);
  const veneerAt = new Map([...veneers].sort((a, b) => a - b).map((t, n) => [t, veneerStart + L2.veneerBytes * n]));
  for (let k = 0; k < tables.length; k++) {
    if (kept.has(k) || !refs[k].length) continue;
    for (const [, , , key] of [...refs[k]].sort(tupleCompare)) {
      const why = key !== null && Object.hasOwn(proven, key) ? proven[key] : 'no verdict for it';
      if (why) { kept.add(k); break; }
    }
  }
  const live = tables.map(t => t ?? [0, 0, '', '']);
  const [placed] = l2PlaceTables(live, tables.map((t, k) => k).filter(k => tables[k] && !kept.has(k) && refs[k].length),
    veneerStart + L2.veneerBytes * veneers.size, capacity);
  const end = Math.max(veneerStart + L2.veneerBytes * veneers.size, ...placed.map(([k, at]) => at + tables[k][1]));
  const copied = [], addresses = [];
  for (const [k, offset] of placed) {
    const [start, size] = tables[k];
    copied.push([start, size, offset]);
    for (const [site, high, target] of refs[k]) addresses.push([l2BlobOffset(runs, site), high ? 1 : 0, offset + target - start]);
    // A word of the table naming the copied code (a switch's case) names the copy; any other keeps naming DDR.
    const [tobj, tname] = plan.tables[k], at = link.section(tobj, tname);
    for (const [off, kind, target] of link.relocations(tobj, tname) ?? []) {
      const word = at[0] + off, there = target === null ? null : l2BlobOffset(runs, target);
      if (kind === 18 && start <= word && word < start + size && there !== null && link.word(word) === target)
        addresses.push([offset + word - start, 0, there], [offset + word - start + 2, 1, there]);
    }
  }
  const halves = [];
  for (const [here, h0, what] of patches) {
    const displacement = Array.isArray(what) ? veneerAt.get(what[1]) - here : what;
    const [a, b] = l2Pcrel24(h0, displacement);
    halves.push([here, a], [here + 2, b]);
  }
  for (const [target, at] of veneerAt) L2.veneer.forEach((h, n) =>
    halves.push([at + 2 * n, h !== null ? h : n === 1 ? Math.floor(target / 65536) : target & 0xffff]));
  const total = ceilTo(end, L2.align);
  check(new Set([...halves.map(h => h[0]), ...addresses.map(a => a[0])]).size === halves.length + addresses.length, 'Overlapping patches');
  const [vobj, vname, vvalue, vtable] = plan.vtable, vat = link.section(vobj, vname);
  if (!vat) return [null, `${vtable}: its section is not in the link`];
  const entries = [];
  for (const slot of plan.slots) {
    const word = vat[0] + vvalue + slot, original = link.word(word), offset = l2BlobOffset(runs, original);
    if (offset === null) return [null, `${vtable}+${slot} names a function outside the blob`];
    entries.push([word, original, offset]);
  }
  const number = link.symbol(plan.number);
  if (number === null) return [null, plan.number + ' is not in the linked module'];
  if (total > capacity) return [null, `${total} bytes: larger than the arena (${capacity})`];
  return [{owner: plan.owner, number, cls: plan.cls, bytes: total,
    segments: [...runs.map(([s, e, off]) => [s, e - s, off]), ...copied],
    entries, patches: halves.sort(tupleCompare), addresses: addresses.sort(tupleCompare)}, null];
}
// The loader's ranges (tooling/l2_loader.py arena): the moved log ring's, and with l2_wide the page above stock's L2.
const l2Ranges = wide => [[L2.arenaStart, L2.arenaEnd], ...(wide ? [[L2.wideStart, L2.wideEnd]] : [])];
export function l2RecordsData(blobs, at, wide = false) {
  const ranges = l2Ranges(wide);
  const size = 4 + 8 * ranges.length + 4 * blobs.length + blobs.reduce((n, b) => n + 44 + 12 * b.segments.length +
    12 * b.entries.length + 8 * b.patches.length + 12 * b.addresses.length, 0);
  const out = new Uint8Array(size), d = view(out);
  let p = 0;
  const u32 = v => { d.setUint32(p, v >>> 0, true); p += 4; };
  u32(blobs.length);
  for (const [start, end] of ranges) { u32(start); u32(end - start); }
  let offset = p + 4 * blobs.length;
  const bodies = blobs.map(b => {
    const here = offset;
    offset += 44 + 12 * b.segments.length + 12 * b.entries.length + 8 * b.patches.length + 12 * b.addresses.length;
    return here;
  });
  for (const o of bodies) u32(at + o);
  blobs.forEach((b, i) => {
    const seg = bodies[i] + 44, ent = seg + 12 * b.segments.length, pat = ent + 12 * b.entries.length,
      adr = pat + 8 * b.patches.length;
    for (const v of [b.number, b.cls, b.bytes, b.segments.length, at + seg, b.entries.length, at + ent,
      b.patches.length, at + pat, b.addresses.length, at + adr]) u32(v);
    for (const [s, n, off] of b.segments) { u32(s); u32(n); u32(off); }
    for (const [w, o, off] of b.entries) { u32(w); u32(o); u32(off); }
    for (const [off, v] of b.patches) { u32(off); u32(v); }
    for (const [off, high, target] of b.addresses) { u32(off); u32(high); u32(target); }
  });
  check(p === size, 'Records size');
  return out;
}
// A machine's entries in a kit's on-chip loader data (kit.l2), by own key only: a machine ID such as `constructor`
// must not find an Object.prototype member. plan: its plan; listed: the export named a reason it has none.
export function l2Lookup(l2, id) {
  const own = table => table !== null && typeof table === 'object' && Object.hasOwn(table, id) ? table[id] : undefined;
  return {plan: own(l2.plans), listed: own(l2.left) !== undefined, reason: own(l2.left)};
}
// The records object a link with the capability places last (tooling/native.py links it last too). `elf` is the same
// object as a relocatable file, for the GNU ld reference link (tools/browser_link_reference.mjs): its one section,
// .data.l2_loader, holds the records and the global sdk_l2_table names their start.
function l2RecordsElf(data) {
  const sectionNames = utf8.encode(' .symtab .strtab .shstrtab .data.l2_loader ');
  const strings = utf8.encode(' ' + L2.table + ' ');
  const symtab = align(52 + data.length, 4), strtab = symtab + 16 * 3, shstrtab = strtab + strings.length;
  const headers = align(shstrtab + sectionNames.length, 4);
  const bytes = new Uint8Array(headers + 5 * 40), d = view(bytes);
  const w16 = (o, n) => d.setUint16(o, n, true), w32 = (o, n) => d.setUint32(o, n, true);
  bytes.set([0x7f, 0x45, 0x4c, 0x46, 1, 1, 1]);
  w16(16, 1); w16(18, 106); w32(20, 1); w32(32, headers); w16(40, 52); w16(46, 40); w16(48, 5); w16(50, 4);
  bytes.set(data, 52);
  // Symbols: the null one, the section's, and the table (global object, its whole size).
  w32(symtab + 16 + 0, 0); bytes[symtab + 16 + 12] = 3; w16(symtab + 16 + 14, 1);
  w32(symtab + 32, 1); w32(symtab + 32 + 8, data.length); bytes[symtab + 32 + 12] = 0x11; w16(symtab + 32 + 14, 1);
  bytes.set(strings, strtab); bytes.set(sectionNames, shstrtab);
  const section = (i, words) => words.forEach((v, j) => w32(headers + 40 * i + 4 * j, v));
  section(1, [0x1b, 1, 3, 0, 52, data.length, 0, 0, 4, 0]);
  section(2, [0x01, 2, 0, 0, symtab, 48, 3, 2, 4, 16]);
  section(3, [0x09, 3, 0, 0, strtab, strings.length, 0, 0, 1, 0]);
  section(4, [0x11, 3, 0, 0, shstrtab, sectionNames.length, 0, 0, 1, 0]);
  return bytes;
}
function l2RecordsObject(data) {
  return {name: L2.records, owner: null, elf: l2RecordsElf(data), sections: [{index: 0, name: '', size: 0, alignment: 1, data: new Uint8Array()},
    {index: 1, name: '.data.l2_loader', group: 'data', type: 1, flags: 3, size: data.length, alignment: 4, data}],
  symbols: [{name: '', value: 0, size: 0, binding: 0, type: 0, section: 0},
    {name: L2.table, value: 0, size: data.length, binding: 1, type: 1, section: 1}], relocations: []};
}

// Whether a build runs the hot_code step and places its audio code (tooling/native.py hot_code_on): a selected
// extension declares the capability and the kit carries its plan (chosenSettings).
function hotCodeOn(services, values) { return services.has('hot_code') && values.hot_code === 1; }

// The machine's method table symbol and the offsets of its audio slots (tooling/native.py audio_slots).
function audioSlots(m) {
  const [table, slot] = {effect: ['_' + m.prefix + '_fx_vtable', 0x10], player: ['_' + m.prefix + '_player_vtable', 0x14],
    drum: ['_' + m.prefix + '_vtable', 12]}[m.kind] ?? ['_' + m.prefix + '_vtable', 8];
  return [table, m.kind === 'player' ? [0x14, 0x18, 0x1c, 0x28, 0x34] : [slot]];
}

// The .text sections holding the code each block's audio runs for `machines` (tooling/native.py audio_sections):
// each section a machine's audio slot names, and each section a direct call or jump (a pcrel24 relocation) of a
// reached section names, through the objects' own symbols, and each function a machine lists as hot (a
// .text.hotlist. section, tooling/native.py hot_functions; its calls are not followed). Calls through pointers are not
// followed.
export function audioSections(objects, machines) {
  const defined = new Map();
  for (const o of objects) for (const s of o.symbols)
    if (s.binding === 1 && s.section && s.section < 0xff00 && s.name) defined.set(s.name, [o, s.section, s.value]);
  const target = (o, index) => {
    const s = o.symbols[index];
    if (s.section && s.section < 0xff00) return [o, s.section];
    const found = defined.get(s.name);
    return found ? [found[0], found[1]] : null;
  };
  const work = [];
  for (const m of machines) {
    const [table, slots] = audioSlots(m);
    check(defined.has(table), 'No method table for ' + machineLabel(m));
    const [o, section, value] = defined.get(table);
    for (const offset of slots) {
      const slot = o.relocations.filter(r => r.section === section && r.offset === value + offset && r.type === 18);
      check(slot.length === 1, machineLabel(m) + ': an audio slot is not a relocated word');
      work.push(target(o, slot[0].symbol));
    }
  }
  const reached = new Set();
  while (work.length) {
    const at = work.pop();
    if (!at) continue;
    const [o, index] = at, s = o.sections[index];
    if (reached.has(s) || s.group !== 'text') continue;
    reached.add(s);
    for (const r of o.relocations) if (r.section === index && (r.type === 10 || r.type === 13)) work.push(target(o, r.symbol));
  }
  for (const o of objects) for (const s of o.sections) if (s.group === 'text' && s.name.startsWith('.text.hotlist.')) reached.add(s);
  for (const o of objects) for (const s of o.sections) if (reached.has(s))
    check(o.sections.filter(x => x.name === s.name).length === 1, o.name + ': two sections named ' + s.name);
  return new Set([...reached].filter(s => s.size));
}

const LOG_RING_HOME = 0x8d4bc354;
const ringHomeOf = profile => profile.full_memory?.ring_home ?? LOG_RING_HOME;
function tailClaims(kit, services) {
  const claims = Object.entries(kit.tailClaims ?? {}).filter(([s]) => services.has(s)).flatMap(([, r]) => r);
  const ringHome = ringHomeOf(kit.profile);
  // Kits without an exported plan can still move the log ring (only when placed above module_base).
  if (services.has('l2_loader') && !kit.tailClaims?.l2_loader && ringHome >= kit.profile.module_base)
    claims.push([ringHome, ringHome + 64 * 1024]);
  return claims.filter(([lo]) => lo >= kit.profile.module_base).sort((a, b) => a[0] - b[0] || a[1] - b[1]);
}

// The bootloader reads at most 8 MiB of os.ldr. A fill record takes one header,
// regardless of how much RAM it clears. The module stores only its initialized bytes.
export const BOOT_IMAGE_LIMIT = 8 * 1024 * 1024;

function checkBootSize(bytes) {
  check(bytes <= BOOT_IMAGE_LIMIT,
    `os.ldr exceeds the 8 MiB boot limit (${bytes} bytes total). Remove machines or extensions.`);
}

export function bootImageBytes(profile, linked) {
  return profile.stock_bytes + linked.module.length + 16 * (1 + dataFills(profile, linked.services).length);
}

export function linkKit(kit, selection, layout = null, extensionIds = [], settings = {}) {
  const linked = linkModule(kit, selection, layout, extensionIds, settings, true);
  checkBootSize(bootImageBytes(kit.profile, linked));
  return linked;
}

// The GNU parity checks compare the module before hot_code, then test the step's refusals separately.
export function linkModule(kit, selection, layout = null, extensionIds = [], settings = {}, reserveTail = false) {
  const extensions = new Set(extensionSelection(kit, extensionIds));
  const hasLoader = Boolean(kit.loader);
  check(Array.isArray(selection) && (hasLoader || selection.length > 0) && new Set(selection).size === selection.length &&
    selection.every(id => kit.machines.some(m => m.id === id)), 'Choose each machine once.');
  const numbers = assignNumbers(kit, selection, layout);
  const definitions = {...kit.definitions, ...stockTableSymbols(kit.profile), ...numberSymbols(kit, selection, numbers)};
  // A switch (l2_loader) is on when a selected extension declares it (chosenSettings; recovery may rebuild it off).
  const switched = chosenSettings(kit, {extensions: [...extensions]}, settings);
  // hot_code never builds without its step (tooling/native.py configuration): a kit whose extension declares it
  // carries the plan its export used, or the selection is refused rather than built without hot code (only
  // recovery, rebuilding an OS made when hot_code had a setting, passes its value).
  check(settings.hot_code !== undefined || !(kit.extensions ?? []).some(e => extensions.has(e.id) && (e.capabilities ?? []).includes('hot_code')) ||
    kit.profile.hot_code === undefined || Boolean(kit.hotCode),
    'This kit has no hot-code plan for an extension that declares hot_code. Export it again with this SDK.');
  for (const c of kit.switches ?? []) check(switched[c] === undefined || [0, 1].includes(switched[c]), 'Setting outside its range: ' + c);
  const selected = new Set(selection);
  // Heap voices (SDK 1.19) hold stock heap from boot; with a layout that shrinks that heap
  // further their headroom is unknown. That layout keeps them in module memory when the kit
  // carries the synth's units so built (memoryKit), as kits exported with heap synths do; a
  // synth without them is refused (tooling/voice_heap.py).
  const heapSynths = kit.machines.filter(m => selected.has(m.id) && m.heapVoices && !kit.moduleVoices?.has(m.id));
  if (kit.experimental === true && heapSynths.length) {
    const error = new Error(`${heapSynths.map(machineTitle).join(', ')} keep their voices in the stock heap, which ` +
      'the experimental memory makes smaller: build with standard memory.');
    error.heapVoices = true;
    throw error;
  }
  const checkpoint = kit.extensions?.some(e => extensions.has(e.id) && e.actions?.includes('checkpoint'));
  const control = hasLoader || kit.machines.some(m => selected.has(m.id) &&
    (m.features ?? []).some(f => f === 'trackControl' || f === 'hidePages'));
  const services = activeServices(kit.profile, [...kit.machines.filter(m => selected.has(m.id)),
    ...(hasLoader ? LOADER_BASE_USERS.map(kind => ({kind})) : []),
    ...(kit.extensions?.some(e => extensions.has(e.id) && e.linked !== false) ? [{kind: 'extension'}] : []),
    ...(kit.extensions?.some(e => extensions.has(e.id) && e.motion) ? [{kind: 'motion'}] : []),
    ...(kit.extensions?.some(e => extensions.has(e.id) && e.actions.includes('monitor_input')) ? [{kind: 'inputMonitor'}] : []),
    ...(checkpoint ? [{kind: 'checkpoint'}] : []),
    ...(checkpoint && control ? [{kind: 'checkpointControl'}] : []),
    ...(kit.extensions?.some(e => extensions.has(e.id) && processorOf(e)) ? [{kind: 'master_filter'}] : []),
    ...(kit.extensions?.some(e => extensions.has(e.id) && e.live_input) ? [{kind: 'live_input'}] : []),
    ...(kit.extensions?.some(e => extensions.has(e.id) && e.drumline_page) ? [{kind: 'drumline_page'}] : []),
    ...(kit.extensions?.some(e => extensions.has(e.id) && e.sample_studio) ? [{kind: 'sampleStudio'}] : []),
    ...(kit.extensions ?? []).filter(e => extensions.has(e.id)).flatMap(e => (e.capabilities ?? [])
      .filter(c => !(kit.switches ?? []).includes(c) || switched[c] === 1).map(kind => ({kind})))]);
  if (kit.extensions?.some(e => extensions.has(e.id) && e.claims?.includes('mix_recorder'))) {
    check(offeredLoadableCapabilities(kit, {services}).has('recorder.stereo'),
      'Album requires a recorder-capable loader with output slack. Enable CPU.');
  }
  // Sample Studio reads keys through the samples service (tooling.native.service_users).
  if (services.has('sample_studio') && !services.has('samples')) {
    const error = new Error('Sample Studio needs a sample engine or Drumline page 2 in the build.');
    error.needsSamples = true;  // a selection refused by design (tools/check_browser_kit.mjs expects it)
    throw error;
  }
  Object.assign(definitions, dataSymbols(kit.profile, services));
  // Where the module region starts, as the linker script defines it (the loader picks its heap budget by it).
  definitions.__extensions_reserved_start = kit.profile.module_base;
  // l2_wide (docs/cpu-capabilities.md#l2_wide) only widens the on-chip loader's range: on without it, its edits would
  // change stock's page tables for nothing (tooling/native.py check_l2_services refuses that build too).
  const data = services.has('l2_data');
  check(!data || services.has('l2_wide') && kit.switchUnits?.l2_data, 'L2 effect buffers need the wide loader and its data units.');
  const wide = services.has('l2_wide');
  check(!wide || services.has('l2_loader'), 'On-chip L2 above 256 KB needs On-chip L2: an extension that declares l2_wide declares l2_loader too.');
  check(!wide || kit.switchUnits?.l2_wide, 'This kit has no on-chip loader unit for L2 above 256 KB. Export it again with this SDK.');
  // A unit capability's chosen value links its objects in place of the native build's, under the
  // same names and in the same place (tooling.native UNIT_SOURCES); so does a switch's at 1 (kit.switchUnits).
  const units = unitSettings(kit, [...extensions], settings);
  const unitPairs = Object.entries(units).flatMap(([c, value]) => kit.unitSources[c][String(value)].map(o => [o.name, o]));
  const switchPairs = Object.entries(kit.switchUnits ?? {}).filter(([c]) => services.has(c) && !(data && c === 'l2_wide'))
    .flatMap(([, entries]) => entries.filter(o => o.name !== 'sdk/multi_lfo_audio.o' ||
      services.has('fast_memory')).map(o => [o.name, o]));
  const replaced = new Map([...unitPairs, ...switchPairs]);
  check(replaced.size === unitPairs.length + switchPairs.length, 'Two capabilities choose one unit');
  const objects = kit.objects.filter(o => !o.runtime && (!o.moduleUsers || o.moduleUsers.some(id => selected.has(id))) &&
    (o.extension === undefined || extensions.has(o.extension)) &&
    (!o.requiresService || services.has(o.requiresService)) && (!o.unlessService || !services.has(o.unlessService)) &&
    (o.owner === null ? !o.service || services.has(o.service) : selected.has(o.owner))).map(o => replaced.get(o.name) ?? o);
  // The selection's own object, its machines' records, after the kit's (tooling/native.py links it in
  // the same place): the SDK's machine tables and startup read it, so every SDK kit links it.
  const selectedMachines = kit.machines.filter(m => selected.has(m.id));
  if (objects.some(o => o.symbols.some(s => s.binding && !s.section && RECORDS_SYMBOLS.has(s.name)))) {
    const records = recordsObject(selectedMachines, {allowEmpty: hasLoader});
    objects.push({name:RECORDS_OBJECT, owner:null, elf:records, ...readObject(records)});
  }
  let loaderMeta = null;
  if (hasLoader && services.has('loadable')) {
    const selectedExtensionObjects = (kit.extensions ?? []).filter(e => extensions.has(e.id));
    const {elf: loaderRecords, meta} = loaderRecordsObject(kit, selectedMachines, numbers, services, selectedExtensionObjects);
    loaderMeta = meta;
    objects.push({name:LOADER_RECORDS_OBJECT, owner:null, elf:loaderRecords, ...readObject(loaderRecords)});
  }
  objects.push(...selectRuntime(objects, kit.objects.filter(o => o.runtime), definitions));
  Object.assign(definitions, stockSymbols(objects.flatMap(o => stockImports(o, kit.extensions)), fullMemoryPlace(kit.profile)));
  // hot_code at 1: the code each block's audio runs first, as sdk.py build's placed link puts it.
  const base = kit.profile.module_base;
  const hotEnabled = hotCodeOn(services, switched);
  let limit = moduleBytes(kit.profile);
  if (reserveTail) {
    const claims = tailClaims(kit, services);
    if (hotEnabled) {
      const facts = new Facts(kit.profile);
      limit = homeAddress(base + limit, base, facts.home_bytes, claims) - base;
    }
    for (const [start] of claims) limit = Math.min(limit, start - base);
  }
  const hot = hotEnabled
    ? audioSections(objects, kit.machines.filter(m => selected.has(m.id))) : null;
  // A placed link's script names the audio code's objects, and GNU ld reads the script before the command line:
  // those objects come first in every later input order (every group's, not only .text), the rest after them in
  // their own order (tooling/native.py placed_script; tools/browser_link_reference.mjs).
  if (hot) {
    const named = o => o.sections.some(s => hot.has(s));
    objects.splice(0, objects.length, ...objects.filter(named), ...objects.filter(o => !named(o)));
  }
  const place = (all, budget = limit) => placeObjects(kit, all, definitions, extensions, services, limit, selected, hot, budget);
  const done = linked => ({...linked, services, extensions: [...extensions], numbers, definitions,
    ...(loaderMeta ? {loader: {interface: kit.loader.interface, ...loaderMeta}} : {}),
    ...(Object.keys(units).length ? {units} : {}),
    ...(hot ? {codePlacement: {sections: hot.size, order: linked.objects.flatMap(o => o.sections.filter(s => hot.has(s))
      .map(s => [o.path ?? o.name, s.name]))}} : {})});
  if (!services.has('l2_loader')) return done(place(objects));
  // The on-chip loader (tooling/native.py l2_loader_step): a link with an empty records table, each selected
  // machine's blob from its plan and this link, then the same link with the records last.
  check(kit.l2 && typeof kit.l2 === 'object', 'This kit predates the on-chip loader. Export it again with this SDK.');
  // Include the final records in the overflow reported to the meter whenever the preliminary module fits.
  const first = place([...objects, l2RecordsObject(l2RecordsData([], 0, wide))], moduleBytes(kit.profile));
  const at = first.globals.get(L2.table), link = l2Link(kit, first.objects, first.placements, first.module, first.globals, first.aliases);
  const blobs = [], left = [];
  // A startup loader's shared voice pool comes after the machines, as tooling/l2_loader.py served lists it.
  for (const m of [...kit.machines.filter(m => selected.has(m.id)), ...(kit.loader ? [LOADED_POOL] : [])]) {
    const {plan, listed, reason: why} = l2Lookup(kit.l2, m.id);
    if (!plan) {
      // Every machine of a kind the loader serves has a plan or a reason in the kit's export (kit.l2).
      check(listed || !['synth', 'drum', 'sample', 'effect', 'pool'].includes(m.kind), 'Invalid kit on-chip L2 plans: ' + machineLabel(m));
      if (why) left.push({owner: m.id, reason: why});
      continue;
    }
    const [record, reason] = wide ? l2Finalize(plan, kit.l2.verdicts ?? {}, link, L2.wideEnd - L2.wideStart, L2.tableLimit)
      : l2Finalize(plan, kit.l2.verdicts ?? {}, link, L2.arenaEnd - L2.arenaStart);
    if (record) blobs.push(record); else left.push({owner: m.id, reason});
  }
  check(new Set(blobs.map(b => b.cls + ':' + b.number)).size === blobs.length, 'Two blobs for one machine number');
  const second = place([...objects, l2RecordsObject(l2RecordsData(blobs, at, wide))]);
  // Full memory keeps the ring below the module, where it limits nothing (tooling/l2_loader.py ring_limit).
  const ringRoom = ringHomeOf(kit.profile) - kit.profile.module_base;
  check(second.globals.get(L2.table) === at && (ringRoom < 0 || second.sizes.allocated <= ringRoom),
    "These machines need more than the module memory left beside the on-chip loader's moved log ring (64 KiB)");
  return {...done(second), l2: {blobs, left, records: at}};
}

// The most a package's preview file may hold (tooling/package_preview.py MOST_BYTES).
export const PACKAGE_PREVIEW_MOST = 4 * 1024 * 1024;
// A package row's preview file listing (tooling/package_preview.py row_fields), or null for none or one not well formed:
// a machine without a preview shows its icon, whatever its row says. `bundled`: an unlocked bundle holds the file
// (builder/site-bundle.mjs splicePackages), which the site does not serve.
function previewListing(pkg, stem = pkg.id) {
  const p = pkg.preview;
  return p && typeof p === 'object' && p.file === stem + '.preview.json' && Number.isInteger(p.bytes) && p.bytes > 0 &&
    p.bytes <= PACKAGE_PREVIEW_MOST && typeof p.sha256 === 'string' && /^[0-9a-f]{64}$/.test(p.sha256)
    ? {file: p.file, bytes: p.bytes, sha256: p.sha256, ...(p.bundled === true ? {bundled: true} : {})} : null;
}

// A package row's listing of its grayscale design's own file (tooling/native/loaded.py grayscale_record): the design's
// display code and artwork, installed in place of the row's file in grayscale. Null for none or one not well formed: the
// machine then stays in colour (keepsColour).
function grayscaleListing(pkg) {
  const g = pkg.grayscale, hash = (v, length) => typeof v === 'string' && v.length === length && /^[0-9a-f]+$/.test(v);
  if (!g || typeof g !== 'object' || g.file !== pkg.id + '.grayscale.xymod' || !Number.isInteger(g.bytes) || g.bytes <= 0 ||
    g.bytes > XYMD_FILE_LIMIT || !hash(g.sha256, 64) || !hash(g.crc32, 8) || !isPlainObject(g.memory)) return null;
  const listing = previewListing({id: pkg.id, preview: g.preview}, pkg.id + '.grayscale');
  return {id: pkg.id, file: g.file, bytes: g.bytes, sha256: g.sha256, crc32: g.crc32, memory: g.memory,
    ...(listing ? {previewFile: listing} : {})};
}

// The fields a package's preview file (`bytes`) gives its machine (packageMachine): its artwork, controls' layout and
// browser preview, as a kit gives a machine it links in. Throws when the bytes are not those its row lists, or not
// its preview.
export async function readPackagePreview(machine, bytes) {
  const listing = machine?.previewFile;
  check(listing && bytes instanceof Uint8Array && bytes.length === listing.bytes, `${machine?.id}: preview file size mismatch`);
  check(await sha256(bytes) === listing.sha256, `${machine.id}: preview file SHA-256 mismatch`);
  const record = JSON.parse(decoder.decode(bytes));
  check(record && typeof record === 'object' && record.schema === 'open-xy.package-preview' && record.schema_version === 1 &&
    record.id === machine.id && typeof record.artwork === 'string' && record.artwork.length > 0 &&
    (record.positions === undefined || record.positions === null || Array.isArray(record.positions)) &&
    (record.fullCanvas === undefined || record.fullCanvas === 1) &&
    (record.grayscaleArtwork === undefined || typeof record.grayscaleArtwork === 'string') &&
    (record.grayscaleCode === undefined || record.grayscaleCode === true), `${machine.id}: not its preview file`);
  const preview = record.preview;
  check(preview === undefined || preview && typeof preview === 'object' && typeof preview.wasm === 'string' &&
    typeof preview.sha256 === 'string' && /^[0-9a-f]{64}$/.test(preview.sha256) &&
    preview.graphics && typeof preview.graphics === 'object' && Array.isArray(preview.defaults) &&
    preview.defaults.every(Number.isInteger), `${machine.id}: invalid browser preview`);
  return {artwork: record.artwork, positions: record.positions, pages: record.pages === true,
    ...(record.fullCanvas === 1 ? {fullCanvas: 1} : {}), ...(record.grayscaleArtwork ? {grayscaleArtwork: record.grayscaleArtwork} : {}),
    ...(record.grayscaleCode ? {grayscaleCode: true} : {}),
    ...(preview ? {preview} : {})};
}

// Fetches a listed machine's preview file once (`fetchBytes(url, row)` resolves to its bytes, `row` the machine or its
// grayscaleFile) and gives the machine what it
// holds (readPackagePreview). Resolves to whether the machine now has it: a machine whose file is missing or fails its
// checks keeps its icon, and is fetched again only when asked to (retryPackagePreview).
// A preview that failed for good (missingPreviews): the site answered that it has none (a 4xx status, `status` on the
// error fetchBytes throws), or the file it sent isn't the one listed (size, hash, ID, contents). Anything else (offline,
// a timeout, a 5xx status) may pass next time.
const packagePreviews = new WeakMap(), failedPreviews = new WeakSet(), missingPreviews = new WeakSet();
// 403 too may pass (a CDN's challenge answers it), as may a timeout (408) or too many requests (429).
const definitely = status => Number.isInteger(status) && status >= 400 && status < 500 && ![403, 408, 429].includes(status);
export function loadPackagePreview(machine, fetchBytes) {
  if (!machine?.previewFile || failedPreviews.has(machine)) return Promise.resolve(Boolean(machine?.artwork));
  let load = packagePreviews.get(machine);
  if (!load) {
    load = (async () => {
      let bytes;
      // Its grayscale design's own file has a preview file too: the design's artwork and module, as a linked machine's kit
      // entry holds them (grayscaleArtwork, preview.grayscale).
      const grey = machine.grayscaleFile?.previewFile ? machine.grayscaleFile : null;
      let greyBytes = null;
      try {
        [bytes, greyBytes] = await Promise.all([fetchBytes('packages/' + machine.previewFile.file, machine),
          grey && fetchBytes('packages/' + grey.previewFile.file, grey)]);
      } catch (error) { if (definitely(error?.status)) missingPreviews.add(machine); throw error; }
      try {
        const shown = await readPackagePreview(machine, bytes);
        const design = grey && await readPackagePreview(grey, greyBytes);
        Object.assign(machine, shown, design ? {grayscaleArtwork: design.artwork, grayscaleCode: true,
          ...(shown.preview && design.preview ? {preview: {...shown.preview,
            grayscale: {wasm: design.preview.wasm, sha256: design.preview.sha256}}} : {})} : {});
      }
      catch (error) { missingPreviews.add(machine); throw error; }
      return true;
    })().catch(() => { packagePreviews.delete(machine); failedPreviews.add(machine); return false; });
    packagePreviews.set(machine, load);
  }
  return load;
}
// A machine whose preview file failed is fetched again by its next loadPackagePreview (the side panel asks for it), but
// for one that failed for good (previewMissing).
export const retryPackagePreview = machine => { if (machine && !machine.artwork && !missingPreviews.has(machine)) failedPreviews.delete(machine); };
// Whether a machine's preview file failed for good: it has no screen here, and its file installs as published.
export const previewMissing = machine => Boolean(machine && !machine.artwork && missingPreviews.has(machine));
// Whether a machine has a preview file it has not fetched yet (one that failed counts as none until retried).
export const pendingPreview = machine => Boolean(machine?.previewFile && !machine.artwork && !failedPreviews.has(machine));

// Convert a kit.packages catalog entry into the shape used by gallery, browsing, and selection helpers.
export function packageMachine(pkg) {
  const listing = previewListing(pkg), grey = grayscaleListing(pkg);
  return {
    id: pkg.id,
    name: pkg.title ?? pkg.name ?? pkg.id,
    kind: pkg.kind,
    ...(pkg.features ? {features: [...pkg.features]} : {}),  // an aux track machine's role (browseKind)
    description: pkg.description ?? '',
    ...(pkg.how_to ? {how_to: pkg.how_to} : {}),
    origin: pkg.source ? pkg.origin ?? 'catalog' : 'personal',
    ...(pkg.source ? {source: pkg.source} : {}),
    ...Object.fromEntries(['updated', 'cpu', 'keywords'].filter(key => pkg[key] !== undefined).map(key => [key, pkg[key]])),
    controls: Array.isArray(pkg.controls) ? [...pkg.controls] : [],
    ...(typeof pkg.icon === 'string' && pkg.icon ? {icon: pkg.icon} : {}),
    ...(listing ? {previewFile: listing} : {}),
    ...(grey ? {grayscaleFile: grey} : {}),
    identity: {},
    loadable: true,
    file: pkg.file,
    bytes: pkg.bytes,
    sha256: pkg.sha256,
    crc32: pkg.crc32,
    format: pkg.format,
    interface: pkg.interface,
    imports: pkg.imports,
    version: pkg.version ?? '',
    sdk: pkg.sdk ?? '',
    own_page: pkg.own_page,
    has_gui_part: pkg.has_gui_part,
    has_l2: pkg.has_l2,
    needs: pkg.needs ?? [],
    ...(pkg.kind === 'extension' && pkg.needs?.includes('recorder.stereo') ?
      {claims: ['mix_recorder'], claim_labels: {mix_recorder: 'MIX + Record'}} : {}),
    memory: pkg.memory ?? {},
    content: pkg.content ?? [],
    licence: pkg.licence ?? '',
  };
}

// The kinds of mod the loader loads (tooling/loadable/xymod.py KINDS).
export const LOADABLE_KINDS = ['synth', 'drum', 'sample', 'effect', 'player', 'extension'];
// What every loader base links services for, whichever machines it names (tooling/native/units.py LOADER_BASE_USERS).
export const LOADER_BASE_USERS = ['loadable', 'trackControl', 'auxTrack', 'controlNotes', 'synthShift',
  'audioTransport', 'trackStage',
  'drum', 'padMix', 'playedPad', 'kitControls', 'ampEnvelope', 'trackEnvelope', 'kitTonePitch',
  'sample',
  'player', 'trackInstrument', 'lifecycle', 'projectState', 'noteSource', 'patternLoop', 'shiftButtons', 'tonePitch',
  'motion', 'inputMonitor', 'live_input', 'master_filter', 'drumline_page', 'sampleStudio', 'romFloat', 'controlInteraction',
  'deviceIdentity', 'tape', 'multi_lfo'];

// Every selectable machine in a kit: compiled-in machines followed by loadable packages. Packaged extensions are none
// (loadableExtensions).
// Each row's machine is made once, so what it is given later (its preview, loadPackagePreview) stays with it.
const packagedMachines = new WeakMap();
const listedMachine = pkg => {
  let machine = packagedMachines.get(pkg);
  if (!machine) packagedMachines.set(pkg, machine = packageMachine(pkg));
  return machine;
};
export function allMachines(kit) {
  if (!kit) return [];
  return [...(kit.machines ?? []), ...(kit.packages?.packages ?? []).filter(p => p.kind !== 'extension').map(listedMachine)];
}
// The extensions the loader loads from files, by name; kit.extensions are the ones linked into the OS. A selection
// keeps their IDs with the machines' (partitionSelection).
export const loadableExtensions = kit =>
  (kit?.packages?.packages ?? []).filter(p => p.kind === 'extension').map(listedMachine).sort(byName);

// Split a combined UI selection into compiled-in machine IDs and loadable package IDs, extensions' included.
export function partitionSelection(kit, ids = []) {
  const builtInSet = new Set((kit?.machines ?? []).map(m => m.id));
  const loadableSet = new Set((kit?.packages?.packages ?? []).map(p => p.id));
  const builtIn = [], loadable = [];
  for (const id of ids) {
    if (builtInSet.has(id)) builtIn.push(id);
    else if (loadableSet.has(id)) loadable.push(id);
  }
  return {builtIn, loadable};
}

// Capabilities offered by a linked loader base (the manifest's `needs` name them).
export function offeredLoadableCapabilities(kit, linked) {
  if (!kit?.loader || !linked?.services?.has('loadable')) return new Set();
  const offered = new Set(kit.loader.capabilities);
  if (!['output_slack', 'aux', 'multi_lfo'].every(service => linked.services.has(service))) {
    offered.delete('recorder.stereo');
  }
  return offered;
}

// Unmet capability needs of a loadable package against a linked loader base.
export function unmetLoadableNeeds(kit, linked, pkg) {
  const needs = pkg?.needs ?? [];
  if (!needs.length) return [];
  const offered = offeredLoadableCapabilities(kit, linked);
  return needs.filter(need => !offered.has(need));
}

// The most a loaded player's save may write, and its extra state: what every loader base serves (tooling/loadable/eligible.py
// PLAYER_ROOM_MOST, LoadManifest.hpp kPlayerRoomMost). A package's `player` past them is refused, as the device refuses it.
export const PLAYER_ROOM_MOST = 4096, PLAYER_EXTRA_MOST = 4096;
// The field of a package's `player` past what a base serves, or null (tooling/loadable/reference_loader.py player_room_refused).
export function playerRoomRefused(pkg) {
  if (!pkg || !Object.hasOwn(pkg, 'player')) return null;
  const player = pkg.player !== null && typeof pkg.player === 'object' && !Array.isArray(pkg.player) ? pkg.player : {};
  // As the device reads them, plain digits: -0 is refused (a written 1e3 reads as 1000 here and cannot be told apart).
  const within = (n, low, high) => Number.isInteger(n) && !Object.is(n, -0) && n >= low && n <= high;
  if (!within(player.project_bytes, 1, PLAYER_ROOM_MOST)) return 'player.project_bytes';
  if (!within(player.extra_bytes, 0, PLAYER_EXTRA_MOST)) return 'player.extra_bytes';
  return null;
}

// Why a base of interface `base` can't load a package built for interface `stated`, or null when it can (LoadManifest.hpp
// checkManifest): the major version must be the same and the minor not above the base's.
export function interfaceRefusal(base, stated) {
  const [major, minor] = base.split('.').map(Number), [asked, least] = stated.split('.').map(Number);
  if (asked !== major) return `made for another Open-XY (interface ${stated}, and this base has ${base}).`;
  return least > minor ? `needs a newer Open-XY (interface ${stated}, and this base has ${base}).` : null;
}

// Synchronous validation of loadable package catalog metadata, interface version, and base capabilities.
export function checkLoadableSelection(kit, linked, synthIds = []) {
  check(Array.isArray(synthIds) && new Set(synthIds).size === synthIds.length, 'Choose each loadable machine once.');
  if (!synthIds.length) {
    return {interface: kit.loader?.interface ?? null, format: kit.loader?.format ?? null, packages: []};
  }
  check(kit.loader && linked.services?.has('loadable'), 'This firmware base does not include the startup loader.');
  check(kit.packages && Array.isArray(kit.packages.packages), 'This kit has no loadable package catalog.');
  const byId = new Map(kit.packages.packages.map(p => [p.id, p]));
  const offered = offeredLoadableCapabilities(kit, linked);
  const ordered = [...synthIds].sort((a, b) => (a < b ? -1 : a > b ? 1 : 0));
  let recorder = kit.extensions?.some(e => linked.extensions?.includes(e.id) && e.claims?.includes('mix_recorder'));
  const resolved = [];
  for (const id of ordered) {
    const pkg = byId.get(id);
    check(pkg !== undefined, `${id}: loadable package is missing from this kit.`);
    check(LOADABLE_KINDS.includes(pkg.kind), `${id}: the loader does not load ${pkg.kind} machines yet.`);
    check(pkg.format === kit.loader.format, `${id}: package format ${pkg.format} is not supported (expected ${kit.loader.format}).`);
    check(!pkg.imports || pkg.imports['open-xy'] === pkg.interface, `${id}: package interface ${pkg.interface} is not the one it imports.`);
    const refusal = interfaceRefusal(kit.loader.interface, pkg.interface);
    check(!refusal, `${id}: ${refusal}`);
    for (const need of pkg.needs ?? []) {
      if (need === 'recorder.stereo') {
        check(!recorder, 'Choose only one extension for MIX + Record.');
        recorder = true;
        check(kit.loader.capabilities.includes(need), `${id}: update the loader for recorder.stereo.`);
        check(linked.services.has('output_slack'), `${id}: enable CPU for recorder.stereo.`);
      }
      check(offered.has(need), `${id}: requires ${need}, which this base does not offer.`);
    }
    const room = playerRoomRefused(pkg);
    check(room === null, `${id}: requires ${room}, which this base does not offer.`);
    resolved.push(pkg);
  }
  return {interface: kit.loader.interface, format: kit.loader.format, packages: resolved};
}

// A loadable package's bytes the device counts against its heap budgets, as its manifest declares them: the
// audio memory against the audio processor's (tooling/loadable/budgets.py counted_bytes), and its page against the GUI
// processor's (counted_gui_bytes: `page` is its descriptor and its artwork as the OS keeps it).
export const packageAudioBytes = pkg => {
  const a = pkg?.memory?.audio ?? {};
  return (a.code ?? 0) + (a.data ?? 0) + (a.working ?? 0);
};
export const packageGuiBytes = pkg => {
  const g = pkg?.memory?.gui ?? {};
  return (g.code ?? 0) + (g.data ?? 0) + (g.working ?? 0) + (g.page ?? 0);
};

// Validate a selection of loadable packages against a linked loader base (and optional
// artifact bytes keyed by filename). Rejects missing packages/artifacts, interface versions the
// base can't load (interfaceRefusal), wrong format, digest/size/CRC mismatches, corrupt headers
// or CONT sections, or unmet base needs before installation. Selected loadable machines
// never enter linkKit.
export async function validateLoadableSelection(kit, linked, synthIds = [], artifacts = null) {
  const checked = checkLoadableSelection(kit, linked, synthIds);
  if (!checked.packages.length || artifacts === null) return {...checked, xymods: []};
  const offered = offeredLoadableCapabilities(kit, linked);
  const xymods = [];
  for (const pkg of checked.packages) {
    const data = artifacts instanceof Map ? artifacts.get(pkg.file) : artifacts[pkg.file];
    check(data instanceof Uint8Array, `${pkg.id}: missing package artifact ${pkg.file}.`);
    check(data.length === pkg.bytes, `${pkg.id}: package artifact ${pkg.file} size mismatch (${data.length} != ${pkg.bytes}).`);
    check(await sha256(data) === pkg.sha256, `${pkg.id}: package artifact ${pkg.file} SHA-256 mismatch.`);
    const parsed = await readXymod(data, {
      expectedId: pkg.id,
      expectedBytes: pkg.bytes,
      expectedSha256: pkg.sha256,
      expectedCrc32: pkg.crc32,
      baseInterface: kit.loader.interface,
      offeredCapabilities: offered,
    });
    xymods.push(parsed);
  }
  return {...checked, xymods};
}

// Link the base (built-in non-synth machines, optional compiled-in local synths, extensions, and
// startup loader) and validate the selected loadable packages separately so loadable machines
// contribute zero objects to os.ldr.
export async function planLoadableBuild(kit, {selection = [], loadable = [], layout = null, extensions = [],
  settings = {}, artifacts = null} = {}) {
  const linked = linkKit(kit, selection, layout, extensions, settings);
  const plan = await validateLoadableSelection(kit, linked, loadable, artifacts);
  return {linked, ...plan};
}

// One link of these objects (linkKit): their placement, symbols, module bytes and sizes.
function placeObjects(kit, objects, definitions, extensions, services, limit, selected, hot, budget) {
  const globals = new Map(Object.entries(definitions)), placements = new Map(), segments = [];
  let cursor = kit.profile.module_base, initializedEnd;
  for (const group of ['text', 'rodata', 'data', 'bss']) {
    let all = objects.flatMap(o => o.sections.filter(s => s.group === group).map(s => ({o, s})));
    if (group === 'text' && hot) all = [...all.filter(x => hot.has(x.s)), ...all.filter(x => !hot.has(x.s))];
    cursor = align(cursor, Math.max(group === 'text' ? 1 : 4, ...all.map(({s}) => s.alignment)));
    for (const {o, s} of all) {
      cursor = align(cursor, s.alignment);
      placements.set(o.name + ':' + s.index, cursor);
      if (s.size) segments.push({owner: o.owner, name: s.name, group, address: cursor, size: s.size});
      cursor += s.size;
    }
    if (group === 'data') initializedEnd = cursor;
  }
  const allocated = cursor - kit.profile.module_base;
  // The temporary link can use more space, but every refusal reports the final machine limit.
  if (allocated > budget) {
    // One pool for every machine's code, data and state: say who uses it.
    const used = new Map();
    for (const x of objects) for (const y of x.sections) if (y.group) used.set(x.owner ?? 'sdk', (used.get(x.owner ?? 'sdk') || 0) + y.size);
    // Each machine by its title; the SDK's own code as shared code.
    const named = owner => owner === 'sdk' ? 'shared code'
      : (m => m ? machineTitle(m) : owner)(kit.machines.find(m => m.id === owner));
    const shares = [...used].sort((a, b) => b[1] - a[1]).map(([owner, size]) => `${named(owner)} ${(size / 1024).toFixed(1)} KiB`);
    // Voices the experimental memory keeps in module memory rather than the stock heap are among them.
    const moved = kit.machines.filter(m => selected.has(m.id) && kit.moduleVoices?.has(m.id));
    const voices = moved.length ? `, voices included: with the experimental memory, ${moved.map(machineTitle).join(', ')} ` +
      `${moved.length === 1 ? 'keeps its' : 'keep their'} voices here rather than in the stock heap` : '';
    const error = new Error(`These machines need more than the ${Number((limit / 1024).toFixed(2))} KiB available: ${shares.join(', ')}${voices}`);
    error.capacity = true;  // callers can tell a selection that does not fit from other link errors
    // The whole selection is placed, past the limit too, so the builder can say how far over it is.
    error.sizes = {allocated, limit, over: allocated - limit};
    throw error;
  }
  const initialized = initializedEnd - kit.profile.module_base;
  const bssStart = Math.min(cursor, ...segments.filter(s => s.group === 'bss').map(s => s.address));
  check(initialized > 0, 'Empty module');
  const definedValue = (o, s) => {
    if (s.section === 0xfff1) return s.value;
    const base = placements.get(o.name + ':' + s.section);
    check(base !== undefined && s.value + s.size <= o.sections[s.section].size, 'Symbol outside allocated section: ' + s.name);
    return base + s.value;
  };
  for (const o of objects) for (const s of o.symbols) {
    if (!s.section || !s.binding || !s.name || s.type === 4) continue;
    check(s.binding === 1, 'Weak/global binding is unsupported');
    check(!globals.has(s.name), 'Duplicate global symbol: ' + s.name);
    globals.set(s.name, definedValue(o, s));
  }
  // Shared objects never name a machine's symbols (the records object names the selected
  // ones'): only an unselected extension's accessors and a service's entry points fall back.
  const aliases = new Map();
  for (const e of kit.extensions ?? []) if (!extensions.has(e.id) && e.linked !== false) {
    const symbol = 'sdk_extension_' + e.id + '_entry';
    check(!globals.has(symbol) && globals.has('kit_absent'), 'Invalid absent-extension accessor');
    aliases.set(symbol, globals.get('kit_absent'));
  }
  // Any object may import a service's entry points (shared ones, and a machine's own: a drum kit reading its voice's
  // tone offset), which resolve to their fallbacks while the selection does not use the service, as the native
  // link's --defsym aliases do (tooling/native.py). aliases.services names them.
  aliases.services = new Set();
  for (const [service, fallbacks] of Object.entries(kit.serviceFallbacks ?? {})) if (!services.has(service)) {
    for (const [symbol, fallback] of Object.entries(fallbacks)) {
      check(!globals.has(symbol) && globals.has(fallback), 'Invalid service fallback');
      aliases.set(symbol, globals.get(fallback));
      aliases.services.add(symbol);
    }
  }
  // The address of every function symbol of the link (STT_FUNC, local ones too), as the module ELF's symbol table
  // gives them to tooling/hot_code.py (elf_functions): the hot_code step decodes module code from them.
  const functions = new Set(objects.flatMap(o => o.symbols.filter(s => s.type === 2 && s.section).map(s => definedValue(o, s))));
  const module = new Uint8Array(initialized), out = view(module);
  for (const o of objects) {
    for (const s of o.sections) if (s.group && s.type !== 8 && s.size) {
      module.set(s.data, placements.get(o.name + ':' + s.index) - kit.profile.module_base);
    }
    for (const r of o.relocations) {
      const sym = o.symbols[r.symbol], address = placements.get(o.name + ':' + r.section) + r.offset;
      const S = sym.section ? definedValue(o, sym) : globals.get(sym.name) ?? (optionalEffect(o, sym) ? 0 : aliasOf(aliases, o, sym.name));
      check(S !== undefined, 'Unresolved import: ' + sym.name);
      const value = S + r.addend, offset = address - kit.profile.module_base;
      check(Number.isSafeInteger(value) && value >= 0 && value <= 0xffffffff, 'Symbol arithmetic overflow');
      if (r.type === 18) out.setUint32(offset, value, true);
      else if (r.type === 6) out.setUint16(offset, value & 0xffff, true);
      else if (r.type === 7) out.setUint16(offset, Math.floor(value / 65536), true);
      else {
        const opcode = out.getUint16(offset - 2, true), delta = value - (address - 2);
        check((opcode & 0xff00) === (r.type === 10 ? 0xe300 : 0xe200) &&
          delta % 2 === 0 && delta >= -(2 ** 24) && delta < 2 ** 24, 'Invalid or out-of-range relative branch');
        const encoded = delta / 2 & 0xffffff;
        out.setUint16(offset - 2, (opcode & 0xff00) | encoded >>> 16, true);
        out.setUint16(offset, encoded & 0xffff, true);
      }
    }
  }
  return {module, globals, aliases, functions, objects, segments, placements,
    sizes: {initialized, bss: cursor - bssStart, allocated, available: limit - allocated, limit}};
}

export function readLdr(bytes) {
  check(bytes.length > 0 && bytes.length <= 16 * 1024 ** 2, 'LDR size outside bounds');
  const d = view(bytes), blocks = []; let at = 0;
  while (at < bytes.length) {
    check(blocks.length < 10000 && at + 16 <= bytes.length, 'Invalid loader record');
    const code = d.getUint32(at, true), target = d.getUint32(at + 4, true), count = d.getUint32(at + 8, true);
    check(code >>> 24 === 0xad && bytes.subarray(at, at + 16).reduce((a, b) => a ^ b, 0) === 0,
      'Invalid loader signature/checksum');
    const fill = Boolean(code & 256), stored = fill ? 0 : count;
    check(target + count <= 2 ** 32 && at + 16 + stored <= bytes.length, 'Loader range overflow');
    blocks.push({offset: at, code, target, count, fill, argument: d.getUint32(at + 12, true)});
    at += 16 + stored;
    if (code & 0x8000) { check(at === bytes.length, 'Trailing bytes after FINAL'); return blocks; }
  }
  throw new Error('Missing FINAL record');
}
export function header(flags, target, count, argument) {
  const bytes = new Uint8Array(16), d = view(bytes);
  [0xad000000 | flags, target, count, argument].forEach((v, i) => d.setUint32(i * 4, v, true));
  bytes[2] = bytes.reduce((a, b) => a ^ b, 0); return bytes;
}
const words = (...values) => {
  const bytes = new Uint8Array(values.length * 2);
  values.forEach((word, i) => view(bytes).setUint16(i * 2, word, true)); return bytes;
};
// The module symbol a hook enters: when several services need one stock site, the
// edit's `symbols` maps each to the handler a selection with it enters, the first
// one the selection uses winning; otherwise its `symbol` (tooling.firmware.hook_symbol).
// Whether an edit's `symbols` map is absent or valid (tooling.pipeline.check_patch_boundaries):
// naming declared services with a handler each. A service hook's holds its own symbol and is
// together used by exactly the users of the record's service; a hook every build applies (no
// service) names handlers that replace its own symbol, which is none of them. `services` is the
// profile's.
export function validSharedHook(edit, services) {
  const shared = edit.symbols;
  if (shared === undefined) return true;
  if (edit.kind !== 'hook' || typeof shared !== 'object' || shared === null ||
      Array.isArray(shared) || !Object.keys(shared).length ||
      !Object.entries(shared).every(([service, symbol]) => Object.hasOwn(services, service) &&
        typeof symbol === 'string' && symbol)) return false;
  if (edit.service === undefined)
    return edit.profiling === undefined && !Object.values(shared).includes(edit.symbol);
  if (!Object.values(shared).includes(edit.symbol) || !Object.hasOwn(services, edit.service)) return false;
  const users = new Set(Object.keys(shared).flatMap(s => services[s]));
  const own = new Set(services[edit.service]);
  return users.size === own.size && [...users].every(u => own.has(u));
}

export function hookSymbol(edit, services) {
  const shared = Object.entries(edit.symbols ?? {}).find(([service]) => services.has(service));
  return shared ? shared[1] : edit.symbol;
}

// Replacement bytes of a profile edit whose destination is a module symbol
// (tooling.firmware.hook_instruction and tooling.startup_label.jump).
export function redirect(edit, destination) {
  check(Number.isInteger(destination) && destination >= 0 && destination <= 0xffffffff && destination % 2 === 0,
    'Invalid redirect destination');
  if (edit.kind === 'startup') {
    check(edit.length === 10, 'Startup label must occupy ten bytes');
    return words(0xdc00, destination >>> 16, destination & 0xffff, 0, 0);
  }
  check(edit.kind === 'hook' && typeof edit.call === 'boolean', 'Not a hook');
  if (edit.length === 8 || edit.length === 12) {
    check(edit.call || edit.length === 8, 'Invalid absolute hook policy');
    const after = new Uint8Array(edit.length);
    after.set(words(edit.call ? 0xde00 : 0xdc00, destination >>> 16, destination & 0xffff, 0));
    return after;
  }
  const delta = destination - Number(edit.address);
  check([4, 6].includes(edit.length) && delta % 2 === 0 && delta >= -(2 ** 24) && delta < 2 ** 24, 'Hook branch out of range');
  const value = delta / 2 & 0xffffff, after = new Uint8Array(edit.length);
  after.set(words((edit.call ? 0xe300 : 0xe200) | value >>> 16, value & 0xffff));
  return after;
}
// A build capability the kit carries with a value: a unit capability (fast_helpers: kit.unitSources), a switch
// (l2_loader: kit.switches) or a step capability (hot_code, with the kit's plan). None has a setting: a selected
// extension that declares one turns it on (1), as sdk.py build does (tooling/extensions.py active_capabilities).
const switchedOn = (kit, c) => Object.hasOwn(kit.unitSources ?? {}, c) || (kit.switches ?? []).includes(c) ||
  STEP_CAPABILITIES.includes(c) && Boolean(kit.hotCode);
// Capability values a build writes: each build capability a selected extension declares at 1 (switchedOn), each
// capability setting at the extension's own value. `settings` override them; the builder passes none: only
// recovery does, to rebuild an OS made before these capabilities lost their settings (recoverFirmware).
function chosenSettings(kit, linked, settings) {
  const chosen = {};
  for (const e of (kit.extensions ?? []).filter(e => (linked.extensions ?? []).includes(e.id))) {
    for (const c of e.capabilities ?? []) if (switchedOn(kit, c)) chosen[c] = 1;
    for (const [c, v] of Object.entries(e.settings ?? {})) chosen[c] ??= v.value;
  }
  return {...chosen, ...settings};
}

export async function patchFirmware(kit, linked, stock, {profiling = true, settings = {}} = {}) {
  check(typeof profiling === 'boolean', 'Profiling must be a boolean');
  const values = chosenSettings(kit, linked, settings);
  // The module was linked with the same unit capability values (linkKit, unitSettings).
  check(JSON.stringify(unitSettings(kit, linked.extensions ?? [], settings)) === JSON.stringify(linked.units ?? {}),
    'The module was linked for other capability settings');
  const baseP = kit.profile;
  const hotEnabled = hotCodeOn(linked.services, values);
  let p = baseP, poolBase = null;
  if (baseP.full_memory) {
    const hotBytes = hotEnabled ? hotHomeBytes(baseP) : 0;
    const layout = fullPoolLayout(baseP, linked.sizes.allocated, hotBytes);
    poolBase = layout.poolBase;
    p = {...baseP,
      full_memory: {...baseP.full_memory, pool_base: poolBase, pool_size: layout.poolSize},
      patches: applyFullPoolPatches(baseP.patches, poolBase, layout.poolSize)};
  }
  if (p.full_memory && kit.fullMemory && stock.length === p.full_memory.stock_bytes &&
      await sha256(stock) === p.full_memory.stock_sha256) {
    stock = await applyFullMemoryBase(stock, kit.fullMemory);
  }
  check(stock.length === p.stock_bytes && await sha256(stock) === p.stock_sha256,
    'Only OP–XY OS 1.2.1 is supported. Choose the OS file, os.ldr, copied from your OP–XY, not a .tfw update file.');
  const blocks = readLdr(stock), first = blocks[0], final = blocks.at(-1);
  check(blocks.length === p.stock_records && first.count === 0 && (first.code & 0xffff) === 0x5004 &&
    final.count === 0 && (final.code & 0xffff) === 0x8004, 'Unexpected stock loader layout');
  const low = p.module_base, high = poolBase ?? low + p.reserved_bytes;
  const overlaps = blocks.filter(b => b.target < high && low < b.target + b.count);
  check(overlaps.length === 1 && overlaps[0].fill && overlaps[0].argument === 0 &&
    overlaps[0].target === p.heap_fill_base && overlaps[0].count === p.heap_fill_bytes &&
    overlaps[0].target <= low && (p.full_memory || overlaps[0].target + overlaps[0].count >= high),
    'Reservation is not covered by the unchanged stock zero-fill');
  check(linked.module.length > 0 && linked.sizes.allocated <= moduleBytes(p), 'Module exceeds its profile');
  const patched = stock.slice(), touched = new Set(), applied = [];
  for (const edit of p.patches) {
    const site = Number(edit.address), offset = Number(edit.file_offset), before = unhex(edit.before);
    const covering = blocks.filter(b => b.target < site + before.length && site < b.target + b.count);
    check(covering.length === 1 && !covering[0].fill && covering[0].target <= site &&
      site + before.length <= covering[0].target + covering[0].count &&
      covering[0].offset + 16 + site - covering[0].target === offset &&
      equal(stock.subarray(offset, offset + before.length), before), 'Patch preimage/mapping mismatch');
    let after;
    // A service's hooks, text edits (the MTP allowlist), limit edits (long samples) and data moves apply only with it.
    check(edit.service === undefined || (['hook', 'text', 'limit', 'move'].includes(edit.kind) && Object.hasOwn(p.services ?? {}, edit.service)),
      'Undeclared service: ' + edit.service);
    check(edit.profiling === undefined || (edit.profiling === false && edit.kind === 'hook'),
      'Invalid profiling hook');
    check(validSharedHook(edit, p.services ?? {}), 'Invalid shared hook');
    if ((edit.service && !linked.services.has(edit.service)) || (edit.profiling === false && profiling)) {
      after = before;  // inactive hooks leave the corresponding stock code unchanged
    } else if (['hook', 'startup'].includes(edit.kind)) {
      const destination = linked.globals.get(edit.kind === 'hook' ? hookSymbol(edit, linked.services) : edit.symbol);
      check(destination >= low && destination < low + linked.module.length, 'Hook destination outside module');
      after = redirect(edit, destination);
    } else {
      check(['heap', 'table', 'limit', 'text', 'move'].includes(edit.kind), 'Unknown edit kind');
      // A setting edit writes the reviewed bytes of its chosen value (tooling.extensions.capabilities).
      check(!edit.choices || values[edit.setting] === undefined || Object.hasOwn(edit.choices, String(values[edit.setting])),
        'Setting outside its range: ' + edit.setting);
      after = unhex(edit.choices && values[edit.setting] !== undefined ? edit.choices[String(values[edit.setting])] : edit.after);
    }
    check(before.length === edit.length && after.length === edit.length, 'Patch length mismatch');
    for (let i = 0; i < edit.length; i++) {
      check(!touched.has(offset + i), 'Overlapping patch intervals'); touched.add(offset + i);
    }
    patched.set(after, offset);
    applied.push({...edit, before: hex(before), after: hex(after)});
  }
  const at = final.offset;
  // Each data move zero-fills its new range after the module, with its service (tooling/firmware.py assemble).
  const fills = join(dataFills(p, linked.services).map(m => header(0x104, Number(m.to), m.bytes, 0)));
  const candidate = join([patched.subarray(0, at), header(4, low, linked.module.length, 0), linked.module, fills,
    patched.subarray(at)]);
  candidate.set(header(0x5004, first.target, 0, candidate.length - 16));
  const result = readLdr(candidate);
  check(result.length === blocks.length + 1 + fills.length / 16 && equal(candidate.subarray(-16), stock.subarray(-16)),
    'Loader entry changed');
  const restored = join([candidate.subarray(0, at), candidate.subarray(at + 16 + linked.module.length + fills.length)]);
  restored.set(stock.subarray(0, 16));
  for (const edit of p.patches) restored.set(unhex(edit.before), Number(edit.file_offset));
  check(equal(restored, stock), 'Unauthorized change outside reviewed OS edits');
  const sizedCandidate = expandFullHeapFill(candidate, p, poolBase);
  checkBootSize(sizedCandidate.length);
  if (!hotEnabled) return sizedCandidate;
  // hot_code at 1: the step sdk.py build runs on the assembled image (builder/hot_code.mjs), with the plan the
  // kit's collection supplied.
  check(kit.hotCode, 'This builder has no hot-code plan, so it cannot build hot code.');
  const hotProfile = poolBase != null ? {...p, reserved_bytes: poolBase - low, table_bytes: 0} : p;
  const symbols = new Map([...linked.globals, ['__extensions_module_end', low + linked.sizes.allocated],
    ['__extensions_reserved_end', poolBase ?? low + moduleBytes(p)]]);
  // What other active capabilities keep in the free tail at run time (tooling/native.py TAIL_CLAIMS).
  const claims = tailClaims(kit, linked.services);
  // The plan names stock's own addresses and bytes: the full-memory layout checks it against that stock, then moves it.
  const plan = p.full_memory ? translatePlan(kit.hotCode, fullMemoryPlace(p), {
    original: new View(await revertFullMemoryBase(stock, kit.fullMemory), readLdr), base: new View(stock, readLdr),
    sha: sha256Sync}) : kit.hotCode;
  // The optional step can add one record or leave the image unchanged.
  const image = hotCodeStep(sizedCandidate, stock, plan, hotProfile, applied, symbols, sha256Sync, {readLdr, header}, claims,
    linked.functions).image;
  checkBootSize(image.length);
  return image;
}

// Recover stock OS 1.2.1 from the stock file or from any open-xy OS made from
// it, including an earlier release's, whose module may sit elsewhere. The stock
// image is rebuilt by undoing every reviewed edit and accepted only by its
// SHA-256; the uploaded module is never executed or reused for a build. An exact
// output of this curated collection also restores its machine selection.
export const RECOVERABLE_MACHINES = 10;
// Recovery tries every extension choice only for small collections; larger ones
// try the extensions whose code the module holds.
const RECOVERABLE_EXTENSIONS = 4;

// The objects' largest code section and which of its bytes the link leaves as
// they are (outside relocated fields), or null when it is too small to tell.
function largestCode(objects) {
  let best = null;
  for (const o of objects) for (const s of o.sections)
    if (s.group === 'text' && (!best || s.size > best.s.size)) best = {o, s};
  if (!best || best.s.size < 16) return null;
  const {o, s} = best, fixed = new Uint8Array(s.size).fill(1);
  for (const r of o.relocations) if (r.section === s.index) {
    fixed.fill(0, [10, 13].includes(r.type) ? r.offset - 2 : r.offset, r.offset + (r.type === 18 ? 4 : 2));
  }
  return fixed.includes(1) ? {s, fixed} : null;
}
// Whether an uploaded module appears to hold the given objects' code: their
// largest code section, byte for byte outside its relocated fields. Only a
// guess; recoverFirmware accepts it only by rebuilding it exactly.
function holdsCode(objects, payload) {
  const code = largestCode(objects);
  if (!code) return false;
  const {s, fixed} = code, anchor = fixed.indexOf(1);
  for (let at = 0; at + s.size <= payload.length; at += 2) {
    if (payload[at + anchor] !== s.data[anchor]) continue;
    let i = anchor;
    while (i < s.size && (!fixed[i] || payload[at + i] === s.data[i])) i++;
    if (i === s.size) return true;
  }
  return false;
}
// A machine's code as each look links it: its own objects, and with a grayscale design's own units in place of
// theirs (graphicsKit), whose largest code section may be one of those units.
const machineLooks = (kit, id) => {
  const own = kit.objects.filter(o => o.owner === id);
  const units = new Map((kit.graphicsObjects?.grayscale ?? []).filter(o => o.owner === id).map(o => [o.name, o]));
  return units.size ? [own, own.map(o => units.get(o.name) ?? o)] : [own];
};
const presentMachines = (kit, payload) =>
  kit.machines.filter(m => machineLooks(kit, m.id).some(objects => holdsCode(objects, payload))).map(m => m.id);
// The looks recovery tries for a selection (graphicsKit options), for the machines in it whose grayscale design has
// its own units. Each such machine's look is read from the module where its units' code tells (lookCandidates): only
// that look is tried. The others, where both looks' code may be there, are mixed: none set to grayscale first, then
// all, then each mix, for up to RECOVERABLE_LOOK_OWNERS of them (2^n links); beyond, or without `mix` (the
// exhaustive search of every selection, where mixes would multiply its links), none and all only (unmixed).
export const RECOVERABLE_LOOK_OWNERS = 4;
const designOwners = (kit, selected) =>
  [...new Set((kit.graphicsObjects?.grayscale ?? []).map(o => o.owner))].filter(id => selected.includes(id));
// Which looks of machine `id` the module may hold: its design's own units, and the units they replace, each looked
// for in the module (holdsCode); both when both or neither are found.
// Each answer once per module and kit: the exhaustive search asks again for every selection holding the machine.
const lookCache = new WeakMap();
function lookCandidates(kit, id, payload) {
  const byKit = lookCache.get(payload) ?? lookCache.set(payload, new WeakMap()).get(payload);
  const known = byKit.get(kit) ?? byKit.set(kit, new Map()).get(kit);
  if (!known.has(id)) known.set(id, lookCandidatesOf(kit, id, payload));
  return known.get(id);
}
function lookCandidatesOf(kit, id, payload) {
  const units = (kit.graphicsObjects?.grayscale ?? []).filter(o => o.owner === id), names = new Set(units.map(o => o.name));
  const colour = holdsCode(kit.objects.filter(o => names.has(o.name)), payload), grey = holdsCode(units, payload);
  return colour === grey ? ['colorful', 'grayscale'] : [colour ? 'colorful' : 'grayscale'];
}
export function recoveryLooks(kit, selected, payload = null, mix = true) {
  const owners = designOwners(kit, selected);
  if (!owners.length) return {looks: [{}], unmixed: false};
  const candidates = new Map(owners.map(id => [id, payload ? lookCandidates(kit, id, payload) : ['colorful', 'grayscale']]));
  const fixed = owners.filter(id => candidates.get(id).length === 1), open = owners.filter(id => !fixed.includes(id));
  const options = grey => ({graphics: 'colorful', graphicsOverrides: Object.fromEntries(owners.map(id =>
    [id, fixed.includes(id) ? candidates.get(id)[0] : grey.includes(id) ? 'grayscale' : 'colorful']))});
  const looks = [options([])];
  if (open.length) looks.push(options(open));
  const unmixed = open.length > (mix ? RECOVERABLE_LOOK_OWNERS : 1);
  if (open.length > 1 && !unmixed)
    for (let mask = 1; mask < 2 ** open.length - 1; mask++) looks.push(options(open.filter((_, i) => mask & 2 ** i)));
  return {looks, unmixed};
}
// Machines built from the same source can share code, so one of them in a module
// makes another look present when its largest code section lies within the
// first's code. The selections to try for the machines that look present: all of
// them, then without one lookalike, then without two, and so on, up to
// RECOVERABLE_ALTERNATIVES selections in all.
export const RECOVERABLE_ALTERNATIVES = 64;
export function presentSelections(kit, present) {
  // In either look (machineLooks): a machine's code in one look may lie within another's in either.
  const texts = id => machineLooks(kit, id).map(objects => join(objects.flatMap(o => o.sections.filter(s => s.group === 'text').map(s => s.data))));
  const lookalikes = present.filter(id => present.some(other => other !== id &&
    machineLooks(kit, id).some(objects => texts(other).some(text => holdsCode(objects, text)))));
  const selections = [present];
  // Each set of `count` lookalikes from index `from` on, joined to `dropped`.
  const drop = (count, from, dropped) => {
    if (selections.length >= RECOVERABLE_ALTERNATIVES) return;
    if (!count) {
      const selection = present.filter(id => !dropped.includes(id));
      if (selection.length) selections.push(selection);
      return;
    }
    for (let i = from; i <= lookalikes.length - count; i++) drop(count - 1, i + 1, [...dropped, lookalikes[i]]);
  };
  for (let count = 1; count <= lookalikes.length; count++) drop(count, 0, []);
  return selections;
}
// A settings extension looks present when its capabilities are on in the image and one of them has
// an edit that shows it (an extension of edit-less capabilities alone is tried, never guessed).
const presentExtensions = (kit, payload, input) => (kit.extensions ?? [])
  // A switch (l2_loader) may be off at the extension's setting 0: its edits then hold stock's bytes.
  .filter(e => e.linked === false ? e.capabilities.every(c => (kit.switches ?? []).includes(c) ||
      capabilityApplied(kit.profile, c, input)) &&
      e.capabilities.some(c => kit.profile.patches.some(edit => edit.service === c))
    : holdsCode(kit.objects.filter(o => o.extension === e.id), payload)).map(e => e.id);
// Whether an image has a capability on, as tooling.settings reads it. Its fixed edits (those
// without choices) hold their reviewed bytes and each setting edit one of its choices; a setting's
// bytes may equal stock's, so only the fixed edits say on or off. A hook's bytes depend on the
// module, so it only has to differ from stock's (a profiling-only hook may keep them). A capability
// with no edit (fast_helpers) cannot be read from an image: it may be on. Only a guess for hooks;
// recoverFirmware accepts a build only by rebuilding it exactly.
const siteBytes = (input, edit) => input.subarray(Number(edit.file_offset), Number(edit.file_offset) + edit.length);
const capabilityApplied = (p, service, input) => {
  const edits = p.patches.filter(edit => edit.service === service);
  // Only an edit without choices says on or off; a capability with edits has one.
  return (!edits.length || edits.some(edit => !edit.choices)) && edits.every(edit =>
    edit.choices ? Object.values(edit.choices).some(b => equal(siteBytes(input, edit), unhex(b)))
      : edit.kind === 'hook' ? edit.profiling === false || !equal(siteBytes(input, edit), unhex(edit.before))
      : equal(siteBytes(input, edit), unhex(edit.after)));
};
// The setting values an image holds: each applied capability's chosen value, read from
// its reviewed bytes, including a value whose bytes equal stock's.
export function imageSettings(kit, input) {
  const found = {};
  // A switch is on exactly when its edits are (its hooks differ from stock's). Off is said too (0): a selected
  // extension that declares it turns it on unless told otherwise (chosenSettings), and an OS made when it had a
  // setting may hold it off.
  for (const c of kit.switches ?? []) found[c] = capabilityApplied(kit.profile, c, input) ? 1 : 0;
  for (const edit of kit.profile.patches.filter(e => e.choices && e.setting)) {
    if (!capabilityApplied(kit.profile, edit.service, input)) continue;
    const value = Object.entries(edit.choices).find(([, b]) => equal(siteBytes(input, edit), unhex(b)))?.[0];
    if (value !== undefined) found[edit.setting] = Number(value);
  }
  return found;
}
const UPDATE = 'Update your OP–XY to OS 1.2.1 with teenage engineering’s updater, then copy its OS file (os.ldr) again; a .tfw update file will not work.';
const UNSUPPORTED = 'Only OP–XY OS 1.2.1 is supported. This file is not OS 1.2.1 or an open-xy OS made from it. ' + UPDATE;
// A step capability's value a build of these extensions holds (hot_code: on when declared, with the kit's plan), which
// no image site shows; recoverFirmware reports it beside the image's settings.
export function stepSettings(kit, extensionIds, settings = {}) {
  const carries = kit.hotCode && (kit.extensions ?? []).some(e => extensionIds.includes(e.id) && (e.capabilities ?? []).includes('hot_code'));
  return carries ? {hot_code: chosenSettings(kit, {extensions: extensionIds}, settings).hot_code ?? 0} : {};
}

// A placement record proves the step ran. Without one, try the legacy off setting first.
// hotCodeStep can leave a move out for safety after the linker has already reordered the audio code.
// These are candidates only. Recovery must reproduce the entire original image.
export function recoverySteps(kit, extensions, stepped) {
  if (stepSettings(kit, extensions).hot_code === undefined) return stepped ? [] : [{}];
  return stepped ? [{hot_code: 1}] : [{hot_code: 0}, {hot_code: 1}];
}

export async function recoverFirmware(kit, input, layout = null) {
  // Whether a selection tried had more design machines than recoveryLooks mixes (only all and none tried).
  let unmixed = false;
  const p = kit.profile;
  if (input.length === p.stock_bytes && await sha256(input) === p.stock_sha256) {
    readLdr(input);
    return {stock: input.slice(), selected: null};
  }
  // An OS built with hot_code at 1: the step undone with the kit's plan (builder/hot_code.mjs unplace) gives the image
  // it started from, which holds stock and the selection as any other build; the rebuild is compared with the OS.
  const original = input;
  let stepped = false;
  if (p.hot_code !== undefined) {
    const last = readLdr(input).at(-2), slot = p.hot_code.slot.map(Number);
    if (last && !last.fill && last.count === slot[1] - slot[0] + 8 * p.hot_code.near_targets.length && last.target !== p.module_base) {
      check(kit.hotCode, 'This open-xy OS was built with hot code, which this builder does not offer: choose the stock ' +
        'OS file (os.ldr) instead.');
      // The step's facts at the layout the image loads its module at (the experimental larger memory's base and
      // reservation differ, and full memory moves stock too): unplace finds the module's loads of the moved render
      // inside that reservation.
      const layouts = [p, ...(offersExpandedMemory(p) ? [expandedProfile(p)] : []),
        ...(offersFullMemory(kit) ? [fullProfile(p, kit.fullMemory)] : [])];
      const at = layouts.find(q => readLdr(input).some(b => !b.fill && b.target === q.module_base)) ?? p;
      input = unplace(input, at.full_memory ? translatePlan(kit.hotCode, fullMemoryPlace(at)) : kit.hotCode, at, {readLdr, header});
      stepped = true;
    }
  }
  // Data-move zero fills follow the module: none, or every one of this profile's (patchFirmware).
  const blocks = readLdr(input);
  const fullP = offersFullMemory(kit) ? fullProfile(p, kit.fullMemory) : null;
  const activeP = fullP && (blocks.length === fullP.stock_records + 1 ||
    ((fullP.data_moves ?? []).length && blocks.length === fullP.stock_records + 1 + fullP.data_moves.length)) ? fullP : p;
  const moves = (activeP.data_moves ?? []).length && blocks.length === activeP.stock_records + 1 +
    activeP.data_moves.length ? activeP.data_moves.length : 0;
  const first = blocks[0], module = blocks.at(-2 - moves), final = blocks.at(-1);
  check(blocks.length === activeP.stock_records + 1 + moves && first.count === 0 &&
    blocks.slice(-1 - moves, -1).every((b, i) => b.fill && b.argument === 0 && b.target === Number(activeP.data_moves[i].to) &&
      b.count === activeP.data_moves[i].bytes && b.offset === module.offset + 16 + module.count + 16 * i) &&
    (first.code & 0xffff) === 0x5004 && first.argument === input.length - 16 &&
    final.count === 0 && (final.code & 0xffff) === 0x8004 &&
    module.offset === activeP.stock_bytes - 16 && (module.code & 0xffff) === 4 &&
    module.argument === 0 && module.count > 0 && input.length === activeP.stock_bytes + 16 * (1 + moves) + module.count,
    UNSUPPORTED);
  const stock = join([input.subarray(0, module.offset), input.subarray(final.offset)]);
  stock.set(header(0x5004, first.target, 0, stock.length - 16));
  // If a large full-memory build grew the stock zero-fill record in place, restore its stock count before hashing.
  if (activeP === fullP) {
    const fillTarget = activeP.full_memory.heap_fill_target;
    for (const blk of readLdr(stock)) {
      if (blk.fill && blk.target === fillTarget && blk.argument === 0 && blk.count > activeP.heap_fill_bytes) {
        stock.set(header(blk.code & 0xffff, fillTarget, activeP.heap_fill_bytes, 0), blk.offset);
        break;
      }
    }
  }
  // Every released profile's edits are among these (tests/test_profile_parity.py).
  for (const edit of activeP.patches) stock.set(unhex(edit.before), Number(edit.file_offset));
  check(await sha256(stock) === activeP.stock_sha256,
    'Only OP–XY OS 1.2.1 is supported. This open-xy OS was not made from OS 1.2.1. ' + UPDATE);
  const originalStock = activeP === fullP ? await revertFullMemoryBase(stock, kit.fullMemory) : stock;
  const payload = input.subarray(module.offset + 16, module.offset + 16 + module.count);  // not the fills after it
  // Each memory layout loads its module at its own base; the experimental larger
  // one is reported even when its selection cannot be rebuilt.
  // Its heap edits must write that layout's heap size, as patchFirmware does.
  const fullPoolMatches = k => {
    const fm = k.profile.full_memory;
    const baseEdit = k.profile.patches.find(e => e.pool === 'base');
    const heapEdits = k.profile.patches.filter(e => e.kind === 'heap');
    if (!baseEdit || heapEdits.length !== 2) return false;
    const baseLoad = heapLoad(hex(input.subarray(Number(baseEdit.file_offset), Number(baseEdit.file_offset) + baseEdit.length)));
    if (!baseLoad || baseLoad.value < module.target + module.count || baseLoad.value % fm.pool_align !== 0) return false;
    const expectedSize = fm.pool_end - baseLoad.value;
    return expectedSize >= fm.guarantee_bytes && heapEdits.every(e => {
      const h = heapLoad(hex(input.subarray(Number(e.file_offset), Number(e.file_offset) + e.length)));
      return h && h.value === expectedSize;
    });
  };
  const candidates = activeP === fullP ? [fullMemoryKit(kit)] :
    [kit, ...(offersExpandedMemory(p) ? [memoryKit(kit, true)] : [])];
  const built = candidates
    .find(k => k.profile.module_base === module.target && (k.fullMemoryMode ? fullPoolMatches(k)
      : k.profile.patches.every(e => e.kind !== 'heap' ||
        equal(input.subarray(Number(e.file_offset), Number(e.file_offset) + e.length), unhex(e.after)))));
  // The memory layout this OS used, when its module base and heap edits match one.
  const memory = built ? {memory: built.fullMemoryMode ? 'full' : built === kit ? 'standard' : 'expanded'} : {};
  if (built && module.count <= moduleBytes(built.profile)) {
    // Reconstruct a selection's entire image; never trust the uploaded module
    // or infer ownership from its label. SDK builds retain timing; site builds
    // omit the per-voice bookkeeping. Accept only a complete reconstruction of
    // one mode, never mixed hooks.
    const settings = imageSettings(built, input);
    // No image site shows a unit capability's value (fast_helpers): each of its values is tried,
    // and the one that rebuilds the image is reported with the image's settings.
    let found = null, look = null;
    const rebuilds = async (selected, extensions, mix = true) => {
      // Machine graphics (graphicsKit): where selected machines' grayscale designs carry their own display units, each
      // mix of those machines in their designs and in grayscale (recoveryLooks).
      const {looks, unmixed: some} = recoveryLooks(built, selected, payload, mix);
      // Said only for the machines found in the module: the search of every selection tries none and all for any.
      if (mix) unmixed ||= some;
      for (const options of looks) {
        if (await rebuildsAs(graphicsKit(built, options), selected, extensions)) {
          look = options.graphicsOverrides ? Object.fromEntries((built.graphicsObjects?.grayscale ?? [])
            .filter(o => selected.includes(o.owner)).map(o => [o.owner, options.graphicsOverrides[o.owner] ?? 'colorful'])) : null;
          return true;
        }
      }
      return false;
    };
    const rebuildsAs = async (built, selected, extensions) => {
      const steps = recoverySteps(built, extensions, stepped);
      const choices = carriedUnits(built, extensions).reduce((all, c) => all.flatMap(chosen =>
        Object.keys(built.unitSources[c]).map(value => ({...chosen, [c]: Number(value)}))), [{}]);
      for (const step of steps) for (const units of choices) {
        // A selection that does not fit is not this build, so the exhaustive search
        // below goes on; any other link or patch error is a real defect and reported.
        // The link takes the image's switch settings too (l2_loader at 1 links its units and records).
        const chosen = {...settings, ...units, ...step};
        let linked;
        try { linked = linkKit(built, selected, layout, extensions, chosen); }
        catch (error) { if (error.capacity === true) continue; throw error; }
        if (!equal(linked.module, payload)) continue;
        for (const profiling of [true, false]) {
          if (equal(await patchFirmware(built, linked, stock, {profiling, settings: chosen}), original)) {
            found = chosen;
            return true;
          }
        }
      }
      return false;
    };
    const withSettings = () => Object.keys(found).length ? {settings: found} : {};
    // Where selected machines' grayscale designs have their own units, the look each was built in (graphics:
    // {machine: 'colorful' or 'grayscale'}), so the next build gives the same OS.
    const withGraphics = () => look ? {graphics: look} : {};
    // First the machines and extensions whose code the module holds, one link at
    // any kit size. Then every extension choice for a small collection, or the
    // present ones and none for a larger one, so links never grow exponentially.
    // The machines' code as the layout links it (memoryKit: a heap synth's units differ in the larger layout).
    const present = presentMachines(built, payload), held = presentExtensions(built, payload, input);
    const guess = sharedClaim((kit.extensions ?? []).filter(e => held.includes(e.id))) ? [] : held;
    const choices = (kit.extensions ?? []).length <= RECOVERABLE_EXTENSIONS ? extensionChoices(kit)
      : guess.length ? [guess, []] : [[]];
    // The guess first, then the other extension choices, each once.
    const tries = [guess, ...choices.filter(choice => choice.join() !== guess.join())];
    for (const selected of present.length ? presentSelections(built, present) : (built.loader ? [[]] : [])) {
      for (const extensions of tries) {
        try {
          if (await rebuilds(selected, extensions)) return {stock: originalStock, selected, extensions, ...memory, ...withSettings(), ...withGraphics()};
        } catch {}  // a guess that cannot link is not this kit's build
      }
      // Yield between candidates, as the exhaustive search below does.
      await new Promise(resolve => setTimeout(resolve, 0));
    }
    // Small kits also try every selection: at most 1,023 deterministic links per
    // extension choice, each under a millisecond. Yield between candidates so file
    // changes and navigation remain responsive; the caller discards stale results.
    if (kit.machines.length <= RECOVERABLE_MACHINES) {
      for (let mask = built.loader ? 0 : 1; mask < 2 ** kit.machines.length; mask++) {
        const selected = kit.machines.filter((_, i) => mask & 2 ** i).map(m => m.id);
        for (const extensions of choices) {
          if (await rebuilds(selected, extensions, false)) return {stock: originalStock, selected, extensions, ...memory, ...withSettings(), ...withGraphics()};
        }
        await new Promise(resolve => setTimeout(resolve, 0));
      }
    }
  }
  // Another open-xy OS: an earlier release, other machines or another build.
  // Its stock OS is verified above; its machines and extensions are chosen again. Where a selection tried had more
  // grayscale design machines than are mixed (recoveryLooks), it may be this kit's with their looks mixed: said so
  // (looksUnmatched), as the builder cannot tell.
  return {stock: originalStock, selected: null, earlier: true, ...memory, ...(unmixed ? {looksUnmatched: true} : {})};
}

// The sealed record and the package must agree with the machine's declared role.
function checkMachineRole(machine) {
  check(machine.features === undefined || Array.isArray(machine.features), 'Invalid machine features');
  const services = new Set(machine.features);
  const policy = KIND_ORDER.includes(machine.role) && MACHINE_ROLES[machine.role];
  check(policy && policy.kind === machine.kind &&
    policy.required.every(key => services.has(key)) &&
    [...services].every(key => policy.services.includes(key)) &&
    (policy.presets === 'aux') === (machine.catalog === '') &&
    (policy.presets === 'aux' || !Object.hasOwn(machine, 'auxPresets')) &&
    (policy.presets === 'instrument' ||
      (!Object.hasOwn(machine, 'presets') && !Object.keys(machine.presetDefaults ?? {}).length)),
    'Machine role conflicts with its declared services or presets');
  return policy;
}

function presetKind(machine) {
  if (Object.hasOwn(machine, 'role')) return checkMachineRole(machine).presets;
  // SDK 1 uses an empty catalog entry for an Aux synth.
  if (machine.catalog === '') return 'aux';
  check(!machine.features?.includes('auxTrack') && KIND_ORDER.includes(machine.kind), 'Invalid preset instrument');
  return MACHINE_ROLES[machine.kind].presets;
}

function instrumentPresetPath(machine) {
  check(/^[a-z][a-z0-9_]{0,14}$/.test(machine.id), 'Invalid preset instrument');
  return `content/presets/${machine.id}/default.json`;
}

export function presetPath(machine) {
  return presetKind(machine) === 'instrument' ? instrumentPresetPath(machine) : null;
}

// A synthesis kit's 24 sample-free pad records (SDK 1.21), as tooling.machines checks them.
function drumPresetRegions(regions) {
  return Array.isArray(regions) && regions.length === 24 && regions.every((region,index) =>
    region && typeof region === 'object' && !Array.isArray(region) && region.model === 'fm slap' &&
    Object.keys(region).every(key => ['model','params','playmode','hikey'].includes(key)) &&
    Array.isArray(region.params) && region.params.length === 4 &&
    region.params.every(n => Number.isInteger(n) && n >= 0 && n <= 32767) &&
    ['gate','oneshot','mute1','loop','mute2','mute3'].includes(Object.hasOwn(region,'playmode') ? region.playmode : 'oneshot') &&
    (!Object.hasOwn(region,'hikey') || region.hikey === 53+index));
}

// The machine's init preset, then its own presets (tooling.machines.read_presets):
// each a version 4 preset of this machine, pointing at no samples: a kit empties the
// regions of those loading a sample engine's own samples, which the builder doesn't
// install (tooling.browser_kit.kit_presets). Its own default replaces the generated init preset.
// The most presets a machine ships (tooling.machines.PRESET_COUNT): stock's preset browser
// lists a folder of any length, so this only bounds a kit's size.
const MACHINE_PRESETS = 64;
export function presetFiles(machine) {
  // An aux machine's presets: the files the kit generated (tooling.adapters.aux_preset_files).
  const kind = presetKind(machine);
  if (kind === 'aux') {
    const files = {};
    check(/^[a-z][a-z0-9_]{0,14}$/.test(machine.id), 'Invalid aux preset owner');
    for (const [path, text] of Object.entries(machine.auxPresets ?? {})) {
      // The machine's own presets, and the init of a stock role it can replace (tooling.adapters.AUX_ROLES).
      const preset = JSON.parse(text), type = preset?.type;
      const folder = type === machine.id ? machine.id : type === 'cv' ? type : null;
      check(preset?.platform === 'OP-XY' && preset.version === 1 && folder !== null &&
        (preset.params === undefined || Array.isArray(preset.params) && preset.params.length === 8 &&
          preset.params.every(n => Number.isInteger(n) && n >= 0 && n <= 32767)) &&
        new RegExp(`^content/aux_presets/${folder}/[a-z0-9][a-z0-9 _-]{0,14}\\.json$`).test(path),
        'Invalid aux preset: ' + path);
      files[path] = preset;
    }
    return files;
  }
  if (kind !== 'instrument') return {};
  const path = instrumentPresetPath(machine);
  const presets = machine.presets ?? {};
  const files = Object.hasOwn(presets, 'default') ? {} : {[path]: defaultPreset(machine)};
  check(presets && typeof presets === 'object' && !Array.isArray(presets) && Object.keys(presets).length <= MACHINE_PRESETS,
    'Invalid machine presets');
  for (const [name, preset] of Object.entries(presets)) {
    const params = preset?.engine?.params;
    check(/^[a-z0-9][a-z0-9_-]{0,23}$/.test(name) && preset && typeof preset === 'object' &&
      preset.version === 4 && preset.platform === 'OP-XY' && preset.type === machine.id &&
      Array.isArray(preset.regions) && (preset.regions.length === 0 ||
        // Not on a padMix kit, whose records would carry each key's level and pad word (gain, random).
        machine.kind === 'drum' && !(machine.features ?? []).includes('padMix') && drumPresetRegions(preset.regions) ||
        // A synth's Shift row (SDK 1.13) rides in sample-less regions, as Drumline's keys do.
        machine.shiftRow === true && preset.regions.length <= 24 &&
        preset.regions.every(r => r && typeof r === 'object' && !Array.isArray(r) && !r.sample)) &&
      Array.isArray(params) && params.length === 8 &&
      params.every(n => Number.isInteger(n) && n >= 0 && n <= 32767), 'Invalid machine preset: ' + name);
    files[`content/presets/${machine.id}/${name}.json`] = preset;
  }
  return files;
}

function defaultPreset(machine) {
  const entry = JSON.parse(machine.catalog.trim().replace(/^,/, ''));
  check(/^[a-z][a-z0-9_]{0,14}$/.test(entry.type) && Array.isArray(entry.default_params) &&
    entry.default_params.length === 8 && entry.default_params.every(n => Number.isInteger(n) && n >= 0 && n <= 32767),
    'Invalid preset engine or defaults');
  const defaults = checkPresetDefaults(machine.presetDefaults);
  const amp = defaults.amp ?? {};
  const template = structuredClone(DEFAULT_PRESET_TEMPLATE);
  return {
    ...template,
    engine: {...template.engine, params: [...entry.default_params],
      ...(defaults.volume === undefined ? {} : {volume: defaults.volume})},
    envelope: {...template.envelope, amp: {...template.envelope.amp, ...amp}},
    type: entry.type,
  };
}
// A machine's init preset defaults (machine.json presetDefaults, tooling.machines): a volume and
// amp envelope values, each 0..32767.
function checkPresetDefaults(value) {
  const defaults = value ?? {};
  check(defaults && typeof defaults === 'object' && !Array.isArray(defaults) &&
    Object.keys(defaults).every(key => key === 'amp' || key === 'volume'), 'Invalid preset defaults');
  check(defaults.volume === undefined || (Number.isInteger(defaults.volume) && defaults.volume >= 0 && defaults.volume <= 32767),
    'Invalid preset volume default');
  const amp = defaults.amp ?? {};
  check(amp && typeof amp === 'object' && !Array.isArray(amp) &&
    Object.entries(amp).every(([key, value]) => ['attack', 'decay', 'release', 'sustain'].includes(key) &&
      Number.isInteger(value) && value >= 0 && value <= 32767), 'Invalid preset amp defaults');
  return defaults;
}

// Every top-level key tooling/browser_kit.py export writes (and the stale sdk/build of older kits): the dev server
// (vite.config.mjs) serves only kits made of these, and tests/browser_kit_export_support.py checks each export
// against it.
export const KIT_JSON_KEYS = Object.freeze(['format', 'version', 'profile', 'profileSource', 'definitions', 'fixed', 'linked',
  'machines', 'extensions', 'objects', 'notices', 'stockCatalog', 'screenTemplate', 'serviceFallbacks', 'unitSources',
  'sdk', 'build', 'reserved', 'bundles', 'hotCode', 'tailClaims', 'switches', 'l2', 'switchUnits', 'layoutObjects',
  'graphicsObjects', 'fullMemory', 'fullMemorySource', 'loader', 'packages']);

// A drum kit's preview (the kit's `preview.kit`): its 24 keys, canonical 53..76, each
// with its own model and eight controls, which the device stores as 0..127 and plays
// as Q31 words, 127 as full scale (drum_voice.cpp.in). The preview module reports a
// key's defaults and each model's name and labels, as the device's adapter reads them.
export const KIT_KEYS = Array.from({length:24}, (_, i) => 53 + i);
export const kitWord = value => value === 127 ? 0x7fffffff : value << 24;
function kitText(api, address) {
  if (!address) return '';
  const memory = new Uint8Array(api.memory.buffer);
  requireThat(Number.isInteger(address) && address > 0 && address < memory.length, 'Invalid kit text');
  const end = memory.indexOf(0, address);
  requireThat(end >= 0 && end - address <= 64, 'Unterminated kit text');
  return new TextDecoder().decode(memory.subarray(address, end));
}
// A key as the kit sets it up: its model, its controls, no choke group, centred at 0 dB.
export function kitKey(api, kit, key) {
  requireThat(KIT_KEYS.includes(key), 'Invalid kit key');
  const at = api.opxy_drum_defaults(key) >>> 0, memory = new Uint8Array(api.memory.buffer);
  requireThat(at > 0 && at + 9 <= memory.length, 'Invalid kit key defaults');
  const model = memory[at] < kit.models ? memory[at] : 0;
  return {key, model, controls:Array.from(memory.subarray(at + 1, at + 9), value => Math.min(value, 127)), choke:0};
}
// A model's name and each slot's label; a slot is used when below the model's count and named.
export function kitModel(api, kit, model) {
  requireThat(Number.isInteger(model) && model >= 0 && model < kit.models, 'Invalid kit model');
  const count = Math.min(8, api.opxy_drum_count(model) >>> 0);
  const labels = Array.from({length:8}, (_, slot) => slot < count ? kitText(api, api.opxy_drum_label(model, slot) >>> 0) : '');
  return {name:kitText(api, api.opxy_drum_model_name(model) >>> 0), labels, used:labels.map(label => label !== '')};
}
// The model's group and the model's place in it, or the model without groups, then the choke group.
export function kitGroup(kit, model) {
  let group = 0, first = 0;
  while (group + 1 < (kit.groups?.length ?? 0) && model >= first + kit.groups[group].count) first += kit.groups[group++].count;
  return {group, place:model - first, label:kit.groups?.[group]?.label ?? ''};
}
// A key the kit has not set up: with padVolume, 0 dB (dB + 30) on the third encoder, in the
// choke group's place with groups; with padRandom, none on the fourth (SDK 1.23).
export function kitChoices(kit, model, choke = 0) {
  const {group, place} = kitGroup(kit, model);
  const choices = kit.groups?.length ? [group, place, choke, 0] : [model, choke, 0, 0];
  if (kit.padVolume) choices[2] = 30;
  if (kit.padRandom) choices[3] = 0;
  return choices;
}
// A kit's selected key as its screen is told it (SDK 1.23): 0..23, or 0 for an older kit.
export const kitSelectedKey = (kit, key) => kit.selectedKey ? key - KIT_KEYS[0] : 0;
// The display's pan, level and pad fields for a key the kit has not set up: centred, 0 dB, neutral.
export const kitMix = kit => kit.padMix ? {pan:0, level:0, pad:[0, 0, 0, 0]} : {pan:0, level:0};
// The stock header of a kit's page: each shown slot's label and its 0..127 value, blank when unused.
export const kitHeader = (names, controls, shown) =>
  [shown.map(slot => names.labels[slot]), shown.map(slot => names.used[slot] ? String(controls[slot]) : '')];

export function graphicsForMachine(machine, {graphics = 'colorful', graphicsOverrides = {}} = {}) {
  const mode = machine.artwork && Object.hasOwn(graphicsOverrides, machine.id) ? graphicsOverrides[machine.id] : graphics;
  check(['colorful', 'grayscale'].includes(mode), 'Invalid machine graphics setting');
  // A machine in its own file is installed in its look too (createFileLooks), but for one that keepsColour.
  return hasScreen(machine) && !keepsColour(machine) ? mode : 'colorful';
}
// Whether a machine in its own file stays in colour: its grayscale design has its own display code, which its file can't
// swap, and its row lists no file of that design (grayscaleFile).
export const keepsColour = machine => Boolean(machine.loadable && machine.grayscaleCode === true && !machine.grayscaleFile);
// Whether a machine has its own screen: its artwork, or a preview file that holds it (loadPackagePreview), even before
// it is fetched.
export const hasScreen = machine => Boolean(machine.artwork || machine.previewFile);

export async function buildAssets(kit, selection, catalog, numbers, options = {}, extensionIds = [], extra = {}) {
  // Older extension-aware callers pass their selection as the fifth argument.
  if (Array.isArray(options)) { extensionIds = options; options = {}; }
  const {graphics = 'colorful', graphicsOverrides = {}} = options;
  const loadablePackages = extra?.loadablePackages ?? [];
  check(['colorful', 'grayscale'].includes(graphics), 'Invalid machine graphics setting');
  check(graphicsOverrides && typeof graphicsOverrides === 'object' && !Array.isArray(graphicsOverrides), 'Invalid machine graphics overrides');
  for (const [id, mode] of Object.entries(graphicsOverrides))
    check(kit.machines.some(machine => machine.id === id && machine.artwork) && ['colorful', 'grayscale'].includes(mode),
      'Invalid graphics override: ' + id);
  check(await sha256(catalog) === kit.profile.stock_catalog_sha256, 'The site’s machine data is damaged. Reload this page.');
  const machines = kit.machines.filter(m => selection.includes(m.id));
  // Each machine's entry ends its stock list; the offsets are bound to the
  // authenticated stock catalog (tooling.native.extend_catalog).
  // Aux machines have no entry: they are chosen on their aux track, never in tracks 1-8's list.
  const listed = machines.filter(m => m.catalog !== '');
  const groups = {
    engine_types: [
      ...listed.filter(m => ['synth', 'drum', 'sample'].includes(m.kind)).map(m => catalogEntry(m, numbers)),
    ],
    fx_types: listed.filter(m => m.kind === 'effect').map(m => catalogEntry(m, numbers)),
    seq_types: listed.filter(m => m.kind === 'player').map(m => catalogEntry(m, numbers)),
  };
  const inserts = Object.entries(kit.profile.stock_catalog_inserts).sort((a, b) => b[1] - a[1]);
  check(inserts.map(([key]) => key).sort().join() === Object.keys(groups).sort().join(), 'Unexpected catalog insertion points');
  let extended = catalog;
  for (const [key, at] of inserts)
    extended = join([extended.subarray(0, at), utf8.encode(groups[key].join('')), extended.subarray(at)]);
  const text = decoder.decode(extended);
  const base = JSON.parse(decoder.decode(catalog)), expected = {...base};
  for (const [key, group] of Object.entries(groups))
    expected[key] = [...base[key], ...group.map(entry => JSON.parse(entry.trim().replace(/^,/, '')))];
  check(JSON.stringify(JSON.parse(text)) === JSON.stringify(expected), 'Unexpected catalog modification');
  const files = {'content/op1_factory.json': extended};
  const owners = {};  // every file a machine or extension adds, by who adds it
  for(const id of extensionSelection(kit,extensionIds)) {
    const studio=kit.extensions.find(e => e.id===id).sample_studio;
    if(studio) {
      const path='content/display/'+studio.asset, data=decode64(studio.artwork);
      check(await sha256(data)===studio.sha256, 'Sample Studio artwork differs');
      check(files[path]===undefined, 'Display asset collision: '+studio.asset);
      files[path]=data;
      owners[path]='Extension '+id;
    }
    const filter=processorOf(kit.extensions.find(e => e.id===id));
    if(!filter)continue;
    const data=decode64(filter.artwork);
    check(data.length<=65536 && await sha256(data)===filter.sha256, 'Master filter artwork differs');
    files['content/display/'+filter.asset]=data;
    owners['content/display/'+filter.asset]='Extension '+id;
  }
  for (const machine of machines)
    for (const [path, preset] of Object.entries(presetFiles(machine))) {
      files[path] = utf8.encode(JSON.stringify(preset, null, 2) + '\n');
      owners[path] ??= 'Machine ' + machineLabel(machine);
    }
  if (machines.some(m => m.artwork)) {
    check(await screenTemplateOk(kit), 'Platform screen template differs from the supported ABI');
    const baseSvg = kit.screenTemplate;
    check(baseSvg.split('</svg>').length === 2, 'Unexpected stock artwork boundary');
    for (const m of machines.filter(m => m.artwork)) {
      check(/^[a-z][a-z0-9_]*\.svg$/.test(m.asset), 'Invalid artwork filename');
      check(files['content/display/' + m.asset] === undefined, 'Display asset collision: ' + m.asset);
      try {
        const fragment = selectArtwork(m, graphicsForMachine(m, {graphics, graphicsOverrides}));
        // A whole-screen canvas (fullCanvas) leaves the stock header out, and a drum kit's
        // carries it over its drawing for its Shift page (tooling.screen.compose).
        check(m.fullCanvas === undefined || m.fullCanvas === 0 || m.fullCanvas === 1, 'Invalid full canvas flag');
        const header = m.fullCanvas === 1 && m.kind === 'drum' ? canvasKitHeader(baseSvg) : '';
        const artwork = (m.fullCanvas === 1 ? CANVAS_SVG : baseSvg).replace('</svg>', fragment + header + '</svg>');
        files['content/display/' + m.asset] = utf8.encode(artwork);
      } catch (error) {
        throw new Error('Could not prepare ' + machineLabel(m) + ' graphics: ' + error.message + '. Keep this machine’s original design or use corrected artwork.');
      }
      owners['content/display/' + m.asset] = 'Machine ' + machineLabel(m);
    }
  }
  // A loaded synth's artwork, presets and engine entry stay in its .xymod: the base serves them from there
  // (LoadPackage.hpp), its generic page's artwork included, so nothing of it is written below content/.
  check(!kit.loader || files['content/display/' + kit.loader.asset] === undefined, 'Display asset collision: ' + kit.loader?.asset);
  // The device lists at most 64 aux presets, every aux machine's and the roles' inits together, the loaded
  // synths' too (tooling.adapters.AUX_PRESETS).
  const auxPaths = [...new Set([...Object.keys(files), ...loadablePackages.flatMap(pkg => Object.keys(pkg.content ?? {})
    .map(path => 'content/' + path))])].filter(path => path.startsWith('content/aux_presets/'));
  check(auxPaths.length <= 64, `The chosen aux machines have ${auxPaths.length} presets together; the OP-XY lists 64. Choose fewer.`);
  const auxFolders = new Set(auxPaths.map(path => path.split('/')[2])).size;
  check(auxFolders <= 16, `The chosen aux machines have ${auxFolders} preset folders together; the OP-XY lists 16. Choose fewer.`);
  // Stock's own content is never replaced; the menu file is stock's, extended.
  for (const [path, owner] of Object.entries(owners)) checkStockContent(kit.profile, path, owner);
  return files;
}

const canonical = value => JSON.stringify(value, (_key, v) => v && typeof v === 'object' && !Array.isArray(v)
  ? Object.fromEntries(Object.keys(v).sort().map(key => [key, v[key]])) : v);
const sameValue = (a, b) => canonical(a) === canonical(b);
const CRC_TABLE = Uint32Array.from({length:256}, (_, n) => {
  for (let i = 0; i < 8; i++) n = n >>> 1 ^ (n & 1 ? 0xedb88320 : 0);
  return n;
});
function crc32(bytes) {
  let c = 0xffffffff;
  for (const b of bytes) c = CRC_TABLE[(c ^ b) & 0xff] ^ c >>> 8;
  return (c ^ 0xffffffff) >>> 0;
}

// Stored ZIP: no dependencies or compression worker, deterministic metadata.
export function zipFiles(files) {
  const locals = [], central = []; let offset = 0;
  for (const [name, bytes] of Object.entries(files)) {
    check(/^[a-zA-Z0-9_./-]+$/.test(name) && !name.includes('..') && !name.startsWith('/'), 'Invalid bundle path');
    const path = utf8.encode(name), crc = crc32(bytes), local = new Uint8Array(30 + path.length), d = view(local);
    d.setUint32(0, 0x04034b50, true); d.setUint16(4, 20, true); d.setUint16(12, 33, true);
    d.setUint32(14, crc, true); d.setUint32(18, bytes.length, true); d.setUint32(22, bytes.length, true);
    d.setUint16(26, path.length, true); local.set(path, 30);
    const entry = new Uint8Array(46 + path.length), e = view(entry);
    e.setUint32(0, 0x02014b50, true); e.setUint16(4, 20, true); e.setUint16(6, 20, true); e.setUint16(14, 33, true);
    e.setUint32(16, crc, true); e.setUint32(20, bytes.length, true); e.setUint32(24, bytes.length, true);
    e.setUint16(28, path.length, true); e.setUint32(42, offset, true); entry.set(path, 46);
    locals.push(local, bytes); central.push(entry); offset += local.length + bytes.length;
  }
  const directory = join(central), end = new Uint8Array(22), e = view(end);
  e.setUint32(0, 0x06054b50, true); e.setUint16(8, central.length, true); e.setUint16(10, central.length, true);
  e.setUint32(12, directory.length, true); e.setUint32(16, offset, true);
  return join([...locals, directory, end]);
}

// Strict UTF-8 JSON parser enforcing distinct object keys, finite numbers, and optional depth/token
// bounds matching tooling/contract.py and LoadJson.hpp. `fields`, a Map, receives each object's fields as they stand:
// [name, text, the value's text].
function isPlainObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function parseStrictJson(bytes, {maxDepth = Infinity, maxTokens = Infinity, fields = null} = {}) {
  const text = decoder.decode(bytes);
  let pos = 0, tokens = 0;
  const ws = () => { while (pos < text.length && (text[pos] === ' ' || text[pos] === '\t' || text[pos] === '\n' || text[pos] === '\r')) pos++; };
  const bump = () => { if (++tokens > maxTokens) throw new Error('JSON exceeds token limit'); };
  const readString = () => {
    const start = pos;
    if (text[pos] !== '"') throw new Error('Expected JSON string');
    pos++;
    while (pos < text.length) {
      const ch = text.charCodeAt(pos);
      if (ch < 0x20) throw new Error('Unescaped control character in JSON string');
      if (ch === 0x22) { pos++; return JSON.parse(text.slice(start, pos)); }
      if (ch === 0x5c) {
        pos++;
        if (pos >= text.length) throw new Error('Unterminated escape in JSON string');
        const esc = text[pos++];
        if (esc === 'u') {
          if (!/^[0-9a-fA-F]{4}$/.test(text.slice(pos, pos + 4))) throw new Error('Invalid unicode escape');
          pos += 4;
        } else if (!'"\\/bfnrt'.includes(esc)) throw new Error('Invalid JSON escape');
      } else pos++;
    }
    throw new Error('Unterminated JSON string');
  };
  const readValue = depth => {
    if (depth > maxDepth) throw new Error('JSON exceeds depth limit');
    ws();
    if (pos >= text.length) throw new Error('Unexpected end of JSON');
    const ch = text[pos];
    if (ch === '{') {
      bump(); pos++; ws();
      const obj = {}, seen = new Set(), own = [];
      fields?.set(obj, own);
      if (text[pos] === '}') { pos++; return obj; }
      while (true) {
        ws();
        const start = pos, key = readString();
        bump();
        if (seen.has(key)) throw new Error('Duplicate JSON key: ' + key);
        seen.add(key);
        ws();
        if (text[pos] !== ':') throw new Error('Expected : in JSON object');
        pos++; ws();
        const from = pos, val = readValue(depth + 1);
        own.push([key, text.slice(start, pos), text.slice(from, pos)]);
        Object.defineProperty(obj, key, {value: val, enumerable: true, configurable: true, writable: true});
        ws();
        if (text[pos] === '}') { pos++; return obj; }
        if (text[pos] !== ',') throw new Error('Expected , or } in JSON object');
        pos++;
      }
    }
    if (ch === '[') {
      bump(); pos++; ws();
      const arr = [];
      if (text[pos] === ']') { pos++; return arr; }
      while (true) {
        arr.push(readValue(depth + 1));
        ws();
        if (text[pos] === ']') { pos++; return arr; }
        if (text[pos] !== ',') throw new Error('Expected , or ] in JSON array');
        pos++;
      }
    }
    if (ch === '"') { bump(); return readString(); }
    if (text.startsWith('true', pos)) { bump(); pos += 4; return true; }
    if (text.startsWith('false', pos)) { bump(); pos += 5; return false; }
    if (text.startsWith('null', pos)) { bump(); pos += 4; return null; }
    const match = /^-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?/.exec(text.slice(pos));
    if (!match) throw new Error('Invalid JSON token');
    const num = Number(match[0]);
    if (!Number.isFinite(num)) throw new Error('Non-finite JSON number');
    bump(); pos += match[0].length;
    return num;
  };
  const value = readValue(0);
  ws();
  if (pos !== text.length) throw new Error('Trailing characters after JSON value');
  return value;
}

// Contract constants (tooling/contract.py, LoadContract.hpp).
const CONTRACT_SETTINGS_SCHEMA = 'open-xy.settings';
const CONTRACT_STATE_SCHEMA = 'open-xy.state';
const CONTRACT_MAX_HELD = 256;
const CONTRACT_MAX_EXTENSIONS = 16;
const CONTRACT_MAX_SKIPPED = 32;
const CONTRACT_VERSION = 1;
const CONTRACT_JSON_BYTES = 32768;
const CONTRACT_TOKENS = 2048;
const CONTRACT_DEPTH = 16;
const CONTRACT_MAX_ENABLED = 256;
const CONTRACT_ID = /^[a-z][a-z0-9_]{0,18}$/;  // tooling/contract.py ID
const byAscii = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
// A contract file's JSON, within the limits it is read with on the OP–XY; throws when it isn't.
export function readContractJson(bytes) {
  check(bytes.length <= CONTRACT_JSON_BYTES, 'The file exceeds the contract limits');
  return parseStrictJson(bytes, {maxDepth: CONTRACT_DEPTH, maxTokens: CONTRACT_TOKENS});
}

// Parse open-xy/settings.json bytes under the exact contract rules (tooling/contract.py settings).
export function parseSettings(bytes) {
  if (bytes === null || bytes === undefined) return {enabled: [], options: {}, value: null, how: 'missing'};
  if (!(bytes instanceof Uint8Array) || bytes.length > CONTRACT_JSON_BYTES) return {enabled: [], options: {}, value: null, how: 'invalid'};
  let value;
  try { value = parseStrictJson(bytes, {maxDepth: CONTRACT_DEPTH, maxTokens: CONTRACT_TOKENS}); }
  catch { return {enabled: [], options: {}, value: null, how: 'invalid'}; }
  if (!isPlainObject(value) || value.schema !== CONTRACT_SETTINGS_SCHEMA || !Number.isInteger(value.schema_version))
    return {enabled: [], options: {}, value: null, how: 'invalid'};
  if (value.schema_version > CONTRACT_VERSION) return {enabled: [], options: {}, value, how: 'too-new'};
  if (value.schema_version < CONTRACT_VERSION) return {enabled: [], options: {}, value: null, how: 'invalid'};
  const modules = value.modules === undefined ? {} : value.modules;
  const options = value.options === undefined ? {} : value.options;
  if (!isPlainObject(modules) || !isPlainObject(options)) return {enabled: [], options: {}, value: null, how: 'invalid'};
  const enabled = Object.entries(modules)
    .filter(([id, entry]) => CONTRACT_ID.test(id) && isPlainObject(entry) && entry.enabled === true)
    .map(([id]) => id)
    .sort(byAscii);
  if (enabled.length > CONTRACT_MAX_ENABLED) return {enabled: [], options: {}, value: null, how: 'invalid'};
  return {enabled, options, value, how: 'ok'};
}

// A mod's numbers in state.json: one from its kind's pool, and a page unless none was free (tooling/contract.py Numbers). Engines and
// effects are one space, as stock's are; players' numbers and pages are each their own.
const heldPool = n => ['engine', 'effect', 'player'].filter(p => Object.hasOwn(n, p)).join();
const heldNumbers = n => isPlainObject(n) && [n[heldPool(n)], ...(Object.hasOwn(n, 'page') ? [n.page] : [])].every(k => Number.isInteger(k) && k >= 1 && k <= 255);
const heldSlots = n => [`${heldPool(n) === 'player' ? 'player' : 'engine'} ${n[heldPool(n)]}`, ...(n.page ? [`page ${n.page}`] : [])];

// Of each part of state.json: its fields' values as they stand in the file, whether an entry with these is whole, and
// the most entries.
const wholeNumber = text => /^\d{1,3}$/.test(text) && text >= 1 && text <= 255;
const STATE_PARTS = {
  numbers: {values: {engine: wholeNumber, effect: wholeNumber, player: wholeNumber, page: wholeNumber}, whole: heldNumbers, most: CONTRACT_MAX_HELD},
  skipped: {values: {crc32: (_t, v) => typeof v === 'string' && /^[0-9a-f]{8}$/.test(v), reason: (_t, v) => typeof v === 'string' && /^[a-z0-9-]{1,23}$/.test(v)},
    whole: s => Object.keys(s).length === 2, most: CONTRACT_MAX_SKIPPED}};
const numbersIn = text => (text.replace(/"(?:[^"\\]|\\.)*"/g, '""').match(/-?\d[\d.eE+-]*/g) ?? []).filter(wholeNumber).map(Number);

// open-xy/state.json bytes, as tooling/contract.py read_state reads them: the numbers held and packages skipped, and
// what this version doesn't know (`kept`), for seedState to write back as it stands: whole entries by part, fields by
// part and ID, and the file's own. `ids` and `taken` are the mods those entries are of and every number from 1 to 255 in them.
export function parseState(bytes) {
  const no = how => ({numbers: {}, skipped: {}, how, kept: {ids: new Set(), taken: new Set(), entries: {numbers: [], skipped: []}, fields: {numbers: {}, skipped: {}}, top: []}});
  if (bytes === null || bytes === undefined) return no('missing');
  if (!(bytes instanceof Uint8Array) || bytes.length > CONTRACT_JSON_BYTES) return no('invalid');
  let value;
  const fields = new Map();
  try { value = parseStrictJson(bytes, {maxDepth: CONTRACT_DEPTH, maxTokens: CONTRACT_TOKENS, fields}); }
  catch { return no('invalid'); }
  if (!isPlainObject(value) || value.schema !== CONTRACT_STATE_SCHEMA || !Number.isInteger(value.schema_version) ||
    value.schema_version < CONTRACT_VERSION) return no('invalid');
  const newer = value.schema_version > CONTRACT_VERSION, result = no(newer ? 'too-new' : 'ok'), {kept} = result, slots = new Set();
  for (const [name, text] of fields.get(value))
    if (!['schema', 'schema_version', 'numbers', 'skipped'].includes(name)) kept.top.push(text);
  for (const [part, {values, whole, most}] of Object.entries(STATE_PARTS)) {
    const entries = value[part] === undefined ? [] : fields.get(value[part]);
    let good = entries !== undefined, count = 0;
    for (const [id, text, own] of entries ?? []) {
      const known = {}, more = [];
      let allowed = true;
      for (const [name, field, raw] of fields.get(value[part][id]) ?? []) {
        if (!Object.hasOwn(values, name)) { more.push(field); continue; }
        known[name] = value[part][id][name];
        allowed &&= values[name](raw, known[name]);
      }
      const reads = allowed && CONTRACT_ID.test(id) && whole(known);
      const fits = reads && count < most && !(part === 'numbers' && heldSlots(known).some(s => slots.has(s)));
      good &&= allowed && reads === fits;
      if (fits) {
        result[part][id] = known; kept.fields[part][id] = more; count++;
        if (part === 'numbers') heldSlots(known).forEach(s => slots.add(s));
      } else {
        kept.entries[part].push(text);
        if (part === 'numbers' && CONTRACT_ID.test(id)) kept.ids.add(id);
      }
      if (part === 'numbers') for (const n of numbersIn(fits ? more.join() : own)) kept.taken.add(n);
    }
    if (!newer && (!good || kept.ids.size > CONTRACT_MAX_HELD)) return no('invalid');
  }
  return result;
}

// state.json bytes with `numbers` {id: {engine, page}} (or effect, or player) held as well (tooling/contract.py seed), or null when the
// device's file stays as it is: unreadable, too new, or with nothing to add. An ID the device holds keeps its
// numbers, and a number it holds for another ID, or may hold in what this version doesn't know, isn't given. A page of
// null, or one it doesn't give, becomes a free one of `pages` (ownPages), or none when none is free: projects find a machine by its number.
export function seedState(existingBytesOrNull, numbers, pages = []) {
  const {numbers: held, skipped, how, kept} = parseState(existingBytesOrNull);
  if (how === 'invalid' || how === 'too-new') return null;
  const taken = new Set([...Object.values(held).flatMap(heldSlots), ...[...kept.taken].flatMap(n => [`engine ${n}`, `player ${n}`, `page ${n}`])]);
  const all = {...held};
  let added = 0;
  for (const [id, asked] of Object.entries(numbers).sort(([a, m], [b, n]) => (m.page === null) - (n.page === null) || byAscii(a, b))) {
    const page = asked.page !== null && !taken.has('page ' + asked.page) ? asked.page
      : pages.length ? preferred(pages, id).find(p => !taken.has('page ' + p)) ?? null : null;
    const given = {...asked, page}, slots = heldSlots(given);
    if (Object.hasOwn(held, id) || kept.ids.has(id) || slots.some(s => taken.has(s)) || Object.keys(all).length >= CONTRACT_MAX_HELD) continue;
    all[id] = page === null ? {[heldPool(asked)]: asked[heldPool(asked)]} : given; slots.forEach(s => taken.add(s)); added++;
  }
  if (!added) return null;
  const section = (part, entries, text) => {
    const rows = [...Object.entries(entries).sort(([a], [b]) => byAscii(a, b)).map(([id, x]) =>
      `"${id}": {${[text(x), ...(kept.fields[part][id] ?? [])].join(', ')}}`), ...kept.entries[part]];
    return `"${part}": {\n${rows.map(row => '  ' + row).join(',\n')}${rows.length ? '\n' : ''}}`;
  };
  const result = utf8.encode(['{"schema": "open-xy.state", "schema_version": 1',
    section('numbers', all, n => `"${heldPool(n)}": ${n[heldPool(n)]}${n.page ? `, "page": ${n.page}` : ''}`),
    section('skipped', skipped, x => `"crc32": "${x.crc32}", "reason": "${x.reason}"`), ...kept.top].join(',\n') + '}\n');
  check(parseState(result).how === 'ok', 'The seeded numbers exceed the contract limits');
  return result;
}

// The numbers this build's layout holds for the packages it installs: their projects open them by these. One on a
// stock page (`rules`: the profile's identities) has no page of its own there: null, for seedState to give it one.
export const packagedNumbers = (numbers, ids, rules = null) => Object.fromEntries(ids.flatMap(id => {
  const n = Object.hasOwn(numbers ?? {}, id) ? numbers[id] : null;
  const stockPage = rules !== null && !Object.hasOwn(n ?? {}, 'player') && (n?.page === rules.effect_page || rules.sample_pages.includes(n?.page));
  return heldNumbers(n) ? [[id, {[heldPool(n)]: n[heldPool(n)], page: stockPage ? null : n.page ?? null}]] : [];
}));
// The pages a machine may be given on the OP–XY (tooling/contract.py own_pages): none a fixed machine's, one this site
// reserves, or the last.
export function ownPages(kit) {
  const rules = kit.profile.identities;
  const kept = new Set([rules.pages - 1, ...Object.values(kit.fixed ?? {}).map(n => n.page), ...(kit.reserved ?? []).map(r => r.numbers.page)]);
  return numberPools(rules).page.filter(page => !kept.has(page));
}

// Merge selected synth IDs into open-xy/settings.json bytes (matching tooling/contract.py merge_settings).
// Preserves options, unknown top-level keys, and unknown per-module keys. Never overwrites a newer
// schema_version (> 1, returning null). Unreadable or missing input starts fresh with every other mod off.
// The IDs in `packaged` (this site's own) that are not selected are turned off; any other mod on the
// device came from elsewhere and keeps its setting.
export function mergeSettings(existingBytesOrNull, selectedSynthIds = [], {packaged = []} = {}) {
  check(Array.isArray(selectedSynthIds), 'Selected synth IDs must be an array');
  const selected = [...new Set(selectedSynthIds)].sort(byAscii);
  for (const id of selected) check(typeof id === 'string' && CONTRACT_ID.test(id), 'Invalid module ID: ' + id);
  const parsed = parseSettings(existingBytesOrNull);
  if (parsed.how === 'too-new') return null;
  const fresh = {schema: CONTRACT_SETTINGS_SCHEMA, schema_version: CONTRACT_VERSION, modules: {}, options: {}};
  const value = parsed.how === 'ok' ? {...parsed.value, modules: {...(parsed.value.modules ?? {})},
    options: {...(parsed.value.options ?? {})}} : fresh;
  const isOn = id => isPlainObject(value.modules[id]) && value.modules[id].enabled === true;
  const off = packaged.filter(id => !selected.includes(id) && Object.hasOwn(value.modules, id) && isOn(id));
  if (parsed.how === 'ok' && !off.length && selected.every(isOn)) return existingBytesOrNull;
  for (const [ids, enabled] of [[off, false], [selected, true]])
    for (const id of ids) value.modules[id] = {...(isPlainObject(value.modules[id]) ? value.modules[id] : {}), enabled};
  const result = utf8.encode(JSON.stringify(value, null, 1) + '\n');
  check(parseSettings(result).how === 'ok', 'The merged settings exceed the contract limits');
  return result;
}

// Format-4 .xymod package reader and CONT extractor (tooling/loadable/).
const XYMD_MAGIC = 'XYMD';
const XYMD_STANDARD = 4;
const XYMD_HEADER_BYTES = 32;
const XYMD_SECTION_BYTES = 16;
const XYMD_FILE_LIMIT = 4 * 1024 * 1024;
const XYMD_MANIFEST_LIMIT = 16384;
const XYMD_ALIGN = 16;
const XYMD_MAX_SECTIONS = 32;
const XYMD_CRITICAL = 1 << 16;
// Each manifest `kind`'s code in the head's last word (tooling/loadable/xymod.py KINDS), and what a synth held whole
// has set there.
const XYMD_KIND_CODES = {synth: 0, drum: 1, sample: 2, effect: 3, player: 4, extension: 5}, XYMD_WHOLE = 16;
// A synth is in parts of its own, or whole (MACH) as every other kind is.
const inParts = (kind, sections) => kind === 'synth' && sections.MACH === undefined;
const XYMD_KNOWN_MAJORS = {DESC: 1, REQS: 1, AUDP: 1, GUIP: 1, MACH: 1, SUMS: 1, L2PL: 1, CONT: 1, SRCD: 1};

function crc32WithZeroWord(bytes, zeroAt) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) {
    const b = i >= zeroAt && i < zeroAt + 4 ? 0 : bytes[i];
    c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >>> 8);
  }
  return (c ^ 0xffffffff) >>> 0;
}

function readCString(bytes, offset, maxLen) {
  let end = offset;
  while (end < offset + maxLen && bytes[end] !== 0) end++;
  return decoder.decode(bytes.subarray(offset, end));
}

// Decode a format-4 CONT section into {relativePath: Uint8Array}.
export function decodeCont(bytes) {
  check(bytes instanceof Uint8Array && bytes.length >= 4, 'Invalid CONT section');
  const d = view(bytes), count = d.getUint32(0, true);
  check(count <= 256, 'CONT section lists too many files');
  const files = {};
  let at = 4;
  for (let i = 0; i < count; i++) {
    check(at + 2 <= bytes.length, 'Truncated CONT path header');
    const pathLen = d.getUint16(at, true);
    check(pathLen > 0 && at + 2 + pathLen <= bytes.length, 'Truncated CONT path');
    const path = decoder.decode(bytes.subarray(at + 2, at + 2 + pathLen));
    check(!path.startsWith('/') && !path.endsWith('/') && !path.includes('..') && !path.includes('\\') &&
      !path.includes('\0') && !path.includes('//'), 'Unsafe CONT path: ' + path);
    check(files[path] === undefined, 'Duplicate CONT path: ' + path);
    at += 2 + pathLen;
    at = (at + 3) & ~3;
    check(at + 4 <= bytes.length, 'Truncated CONT file length');
    const size = d.getUint32(at, true);
    at += 4;
    check(at + size <= bytes.length, 'Truncated CONT file body: ' + path);
    files[path] = bytes.slice(at, at + size);
    at += size;
    at = (at + 3) & ~3;
    check(at <= bytes.length, 'Truncated CONT padding');
  }
  check(at === bytes.length, 'Trailing bytes in CONT section');
  return files;
}

function validContPathFor(id, path, displayAsset) {
  if (path.startsWith('display/')) {
    if (!/^display\/[a-z][a-z0-9_]*\.svg$/.test(path)) return false;
    return !displayAsset || path === 'display/' + displayAsset;
  }
  if (path.startsWith('presets/')) {
    const match = /^presets\/([a-z][a-z0-9_]{0,14})\/[a-z0-9][a-z0-9_-]{0,23}\.json$/.exec(path);
    return Boolean(match && match[1] === id);
  }
  if (path.startsWith('aux_presets/')) {
    const match = /^aux_presets\/([a-z][a-z0-9_]{0,14})\/[a-z0-9][a-z0-9 _-]{0,63}\.json$/.exec(path);
    return Boolean(match && (match[1] === id || match[1] === 'cv'));
  }
  if (path.startsWith('samples/')) {
    const match = /^samples\/([a-z][a-z0-9_]{0,14})\/[a-z0-9][a-z0-9_-]{0,23}\.wav$/.exec(path);
    return Boolean(match && match[1] === id);
  }
  return false;
}

// A synth's display artwork names and its track control record, from its DESC section.
function describedSynth(id, desc) {
  const dv = view(desc);
  check(desc.length >= 32, `${id}: truncated DESC section`);
  const recordFlag = dv.getUint32(0, true), paramCount = dv.getUint32(16, true);
  const descHead = dv.getUint32(20, true), paramStride = dv.getUint32(24, true), choices = dv.getUint32(28, true);
  check(recordFlag <= 1 && paramCount <= 8 && descHead >= 32 && descHead % 4 === 0 && descHead <= 256 &&
    paramStride >= 20 && paramStride % 4 === 0 && paramStride <= 256 && choices <= 4096 &&
    descHead + paramStride * paramCount + 16 * choices <= desc.length, `${id}: invalid DESC section`);
  let display = null, control = null;
  if (descHead >= 40) {
    const dispAt = dv.getUint32(32, true), dispSize = dv.getUint32(36, true);
    if (dispSize > 0) {
      check(dispAt % 4 === 0 && dispAt >= descHead && dispSize >= 96 && dispAt + dispSize <= desc.length,
        `${id}: invalid DESC display record`);
      const stem = readCString(desc, dispAt + 32, 32), asset = readCString(desc, dispAt + 64, 32);
      check(/^[a-z][a-z0-9_]{0,30}$/.test(stem) && asset.length > 0 && asset.length <= 31,
        `${id}: invalid DESC display names`);
      display = {stem, asset};
    }
  }
  if (descHead >= 48) {
    const ctrlAt = dv.getUint32(40, true), ctrlSize = dv.getUint32(44, true);
    if (ctrlAt > 0 && ctrlSize > 0) {
      check(ctrlAt % 4 === 0 && ctrlAt >= descHead && ctrlSize >= 52 && ctrlAt + ctrlSize <= desc.length,
        `${id}: invalid DESC control record`);
      const defaults = Array.from({length: 8}, (_, i) => dv.getInt32(ctrlAt + 12 + 4 * i, true) >> 16);
      control = {savedBytes: dv.getUint32(ctrlAt, true), auxMask: dv.getUint32(ctrlAt + 4, true),
        flags: dv.getUint32(ctrlAt + 8, true), defaults};
    }
  }
  return {display, control};
}

// Parse and verify a format-4 .xymod package, extracting its manifest, a synth's DESC metadata, CONT files,
// and a synth's stock op1_factory.json catalog entry (empty string for the others and aux-track synths).
// A machine file in another look (docs/loadable.md#looks): its CONT display artwork recoloured, the file packed again as
// tooling/loadable/container.py packs one (with_content), so the device sees a file Python could have written.

// Python's json.dumps(value, separators=(', ', ': ')) with ensure_ascii, as container.pack writes a manifest. Throws on
// what Python would write otherwise (a fraction or a big number), so such a file stays as it is.
function pythonJson(value) {
  if (value === null) return 'null';
  if (value === true || value === false) return String(value);
  if (typeof value === 'number') {
    check(Number.isSafeInteger(value) && !Object.is(value, -0), 'A manifest number Python writes otherwise');
    return String(value);
  }
  if (typeof value === 'string') {
    let out = '"';
    for (let i = 0; i < value.length; i++) {
      const c = value.charCodeAt(i), ch = value[i];
      out += ch === '"' ? '\\"' : ch === '\\' ? '\\\\' : ch === '\n' ? '\\n' : ch === '\r' ? '\\r' : ch === '\t' ? '\\t'
        : ch === '\b' ? '\\b' : ch === '\f' ? '\\f' : c >= 0x20 && c <= 0x7e ? ch : '\\u' + c.toString(16).padStart(4, '0');
    }
    return out + '"';
  }
  if (Array.isArray(value)) return '[' + value.map(pythonJson).join(', ') + ']';
  check(isPlainObject(value), 'A manifest value Python writes otherwise');
  return '{' + Object.entries(value).map(([k, v]) => pythonJson(k) + ': ' + pythonJson(v)).join(', ') + '}';
}

// A package's parts as container.unpack reads them: its head's fields, its manifest and its sections in order, SUMS
// (which packing derives) left out. Throws unless SUMS comes first, as container.pack writes it.
function xymodParts(bytes) {
  const d = view(bytes), count = d.getUint16(16, true), sections = [];
  for (let k = 0; k < count; k++) {
    const at = XYMD_HEADER_BYTES + k * XYMD_SECTION_BYTES;
    const tag = String.fromCharCode(...bytes.subarray(at, at + 4)), offset = d.getUint32(at + 4, true), length = d.getUint32(at + 8, true);
    check(offset + length <= bytes.length, 'Corrupt .xymod package: a section outside the file');
    sections.push({tag, data: bytes.slice(offset, offset + length), word: d.getUint32(at + 12, true)});
  }
  check(sections[0]?.tag === 'SUMS', 'A package not packed as Open-XY packs one');
  const manifestAt = d.getUint32(20, true), manifestBytes = d.getUint32(24, true);
  return {standard: d.getUint16(4, true), flags: d.getUint16(18, true), kindWord: d.getUint32(28, true), sumsWord: sections[0].word,
    manifest: parseStrictJson(bytes.subarray(manifestAt, manifestAt + manifestBytes)), sections: sections.slice(1)};
}

// container.pack: head, section table, the manifest, SUMS over the other sections, the sections on 16-byte boundaries,
// then the size and CRC-32 in the head.
function packXymod({standard, flags, kindWord, sumsWord, manifest, sections}) {
  const sums = new Uint8Array(4 + 8 * sections.length), sv = view(sums);
  sv.setUint32(0, sections.length, true);
  sections.forEach(({tag, data}, i) => { sums.set(utf8.encode(tag), 4 + 8 * i); sv.setUint32(8 + 8 * i, crc32(data), true); });
  const all = [{tag: 'SUMS', data: sums, word: sumsWord}, ...sections];
  const text = utf8.encode(pythonJson(manifest));
  check(text.length <= XYMD_MANIFEST_LIMIT, 'The manifest is over 16 KiB');
  const align = n => Math.ceil(n / XYMD_ALIGN) * XYMD_ALIGN;
  const manifestAt = align(XYMD_HEADER_BYTES + XYMD_SECTION_BYTES * all.length);
  let at = align(manifestAt + text.length);
  const placed = all.map(section => { const offset = at; at += align(section.data.length); return {...section, offset}; });
  const out = new Uint8Array(at), d = view(out);
  out.set(utf8.encode(XYMD_MAGIC), 0);
  d.setUint16(4, standard, true); d.setUint16(6, XYMD_HEADER_BYTES, true); d.setUint32(8, out.length, true);
  d.setUint16(16, all.length, true); d.setUint16(18, flags, true); d.setUint32(20, manifestAt, true);
  d.setUint32(24, text.length, true); d.setUint32(28, kindWord, true);
  placed.forEach(({tag, data, word, offset}, k) => {
    const row = XYMD_HEADER_BYTES + k * XYMD_SECTION_BYTES;
    out.set(utf8.encode(tag), row); d.setUint32(row + 4, offset, true); d.setUint32(row + 8, data.length, true);
    d.setUint32(row + 12, word, true); out.set(data, offset);
  });
  out.set(text, manifestAt);
  d.setUint32(12, crc32(out), true);
  return out;
}

// container.encode_cont: the files by path, each path and body on 4-byte boundaries.
function encodeCont(files) {
  const entries = Object.entries(files).sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0));
  const pad = n => (4 - n % 4) % 4;
  const size = entries.reduce((n, [path, body]) => { const p = utf8.encode(path).length; return n + 2 + p + pad(2 + p) + 4 + body.length + pad(body.length); }, 4);
  const out = new Uint8Array(size), d = view(out);
  d.setUint32(0, entries.length, true);
  let at = 4;
  for (const [path, body] of entries) {
    const p = utf8.encode(path);
    d.setUint16(at, p.length, true); out.set(p, at + 2); at += 2 + p.length + pad(2 + p.length);
    d.setUint32(at, body.length, true); out.set(body, at + 4); at += 4 + body.length + pad(body.length);
  }
  return out;
}

// packing.with_content for content whose paths stay the same: CONT replaced by `files`, the manifest's content list
// with their sizes, and the load overhead it states (the file's size and 32 KiB) settled as with_content settles it.
// The page the GUI processor counts doesn't change: a machine's artwork never counts there (budgets.counted_gui_bytes).
function withContent(parts, files) {
  check(parts.manifest.kind !== 'extension', 'An extension keeps its artwork');
  const sections = parts.sections.map(s => s.tag === 'CONT' ? {...s, data: encodeCont(files)} : s);
  let manifest = {...parts.manifest, content: Object.keys(files).sort().map(path => ({path, bytes: files[path].length}))};
  let data = packXymod({...parts, manifest, sections});
  for (let pass = 0; pass < 3; pass++) {
    const memory = isPlainObject(manifest.memory) ? manifest.memory : {};
    if (Object.keys(memory).length) {
      check(isPlainObject(memory.gui), 'A manifest without its GUI memory');
      manifest = {...manifest, memory: Object.fromEntries(Object.entries(memory).map(([role, m]) => [role, {...m, load_overhead: data.length + 16 * 2048}]))};
    }
    data = packXymod({...parts, manifest, sections});
  }
  return data;
}

// The package `bytes` (as published, already checked against its listing) of `machine` (packageMachine, its preview file
// loaded) in the look `graphics`: its display artwork as a linked machine's in that look (selectArtwork), or null where
// the file stays as published: the original look, a machine without its preview file, artwork that look leaves as it
// is, or a grayscale design with its own display code, whose code a file cannot swap (it stays in colour). Throws when
// the file can't be rewritten exactly, so the caller installs it as published: never half-changed.
// What stock keeps of a page's artwork on the GUI processor (tooling/loadable/budgets.py artwork_bytes, LoadFile.hpp
// svgBytes), and the most a page may take (ARTWORK_ROOM).
const ARTWORK_ROOM = 640 << 10;
// The texts stock gives a kernel mutex each, as LoadFile.hpp svgBytes counts them: elements whose name starts with "text".
const svgTexts = svg => (svg.match(/<text/g) ?? []).length;
function artworkBytes(svg) {
  let elements = 0, attributes = 0, commands = 0, path = null;
  const count = text => (text.match(/[MmLlHhVvCcSsQqTtAaZz]/g) ?? []).length;
  for (const token of svg.matchAll(/="|"|<(?=[A-Za-z])/g)) {
    if (path !== null) {
      if (token[0] !== '<') { commands += count(svg.slice(path, token.index + token[0].length - 1)); path = null; }
    } else if (token[0] === '<') elements++;
    else if (token[0] === '="') {
      attributes++;
      if (token.index >= 2 && svg[token.index - 1] === 'd' && ' \t\r\n'.includes(svg[token.index - 2])) path = token.index + 2;
    }
  }
  if (path !== null) commands += count(svg.slice(path));
  return 4096 + 256 * elements + 16 * attributes + 32 * commands;
}

// A package's CRC-32, as its head holds it and the OP–XY lists it (hex).
export const xymodCrc32 = bytes => view(bytes).getUint32(12, true).toString(16).padStart(8, '0');

// The kit with each package row naming the file this page installs (`looked`: {id: {from: the published SHA-256, file:
// {bytes, sha256, crc32} in its look or null for the published one, crcs: the CRC-32s of the release's files in its other
// looks}}, FileLooks.current), so Connect counts a file sent in the chosen look as up to date and the published one, or
// one in another look, as needing an update. `looks` lists every look's CRC-32 of the release known here: for a machine
// not chosen, any of them is up to date (connect.mjs outdated). A row whose published file changed keeps its own.
const lookedKits = new WeakMap();
export function lookedKit(kit, looked) {
  if (!kit?.packages || !looked.size) return kit;
  const key = JSON.stringify([...looked].map(([id, {from, file, crcs}]) => [id, from, file?.sha256 ?? null, crcs]));
  const kept = lookedKits.get(kit);
  if (kept?.key === key) return kept.kit;
  const packages = kit.packages.packages.map(pkg => {
    const entry = looked.get(pkg.id);
    if (!entry || entry.from !== pkg.sha256) return pkg;
    const {file, crcs = []} = entry;
    return {...pkg, ...(file ? {bytes: file.bytes.length, sha256: file.sha256, crc32: file.crc32,
      ...(file.memory ? {memory: file.memory} : {})} : {}),
      looks: [...new Set([pkg.crc32, ...crcs, ...(file ? [file.crc32] : [])])]};
  });
  const result = {...kit, packages: {...kit.packages, packages}};
  lookedKits.set(kit, {key, kit: result});
  return result;
}

// Run `work` on each item, `most` at a time, in order of start; `done(count, total)` after each.
export async function inTurns(items, most, work, done = () => {}) {
  const results = new Array(items.length);
  let next = 0, finished = 0;
  const worker = async () => {
    while (next < items.length) {
      const i = next++;
      results[i] = await work(items[i], i);
      done(++finished, items.length);
    }
  };
  await Promise.all(Array.from({length: Math.min(most, items.length)}, worker));
  return results;
}

// The machine files this page installs, each in a look (lookedXymod). `machineFor(pkg)` is its machine, `modeFor(machine)`
// its look now, `loadPreview(machine)` fetches its preview (loadPackagePreview), `publishedBytes(pkg)` its published file,
// checked. In grayscale a machine whose design has its own display code is that design's own file (grayscaleFile), as
// published. `look(pkg, look)` gives {file: {bytes, sha256, crc32} or null for the published file, sure, refused, error}.
// Only what will be the same next time is kept: the file in that look, a look that is the published file, or a refusal
// of these bytes with this artwork. A preview or file that couldn't be fetched is fetched again by the next look, `sure`
// false meanwhile: the published file is not that look. Outcomes are kept by published file and look, so lookups in
// different looks finishing in any order never stand for each other.
export function createFileLooks({machineFor, modeFor, loadPreview, publishedBytes, settled: onSettled = () => {}}) {
  const kept = new Map(), running = new Map();
  const keyOf = (pkg, look) => `${pkg.sha256}:${look}`;
  // A package without a machine here (an extension) is installed as published.
  const modeOf = pkg => { const m = machineFor(pkg); return m ? modeFor(m) : 'colorful'; };
  // Whether the look of this machine is the published file whatever its artwork: nothing to fetch.
  const published = (m, look) => look === 'colorful' || !m || !hasScreen(m) || keepsColour(m);
  async function look(pkg, look = modeOf(pkg)) {
    const m = machineFor(pkg);
    if (published(m, look)) return {file: null, sure: true, refused: false};
    const key = keyOf(pkg, look);
    if (kept.has(key)) return kept.get(key);
    if (!running.has(key)) {
      running.set(key, (async () => {
        if (m.grayscaleFile) {
          let bytes;
          try { bytes = await publishedBytes(m.grayscaleFile); }
          catch (error) { return {file: null, sure: false, refused: false, error: error?.message || String(error)}; }
          let outcome;
          try {
            const {sha256: hash, crc32: crc, memory} = m.grayscaleFile;
            await readXymod(bytes, {expectedId: m.id, expectedBytes: m.grayscaleFile.bytes, expectedSha256: hash, expectedCrc32: crc});
            outcome = {file: {bytes, sha256: hash, crc32: crc, memory}, sure: true, refused: false};
          } catch (error) { outcome = {file: null, sure: true, refused: true, error: error?.message || String(error)}; }
          kept.set(key, outcome);
          onSettled(pkg, look, outcome);
          return outcome;
        }
        if (!m.artwork) { retryPackagePreview(m); await loadPreview(m); }
        if (!m.artwork && !previewMissing(m)) return {file: null, sure: false, refused: false, error: 'its screen could not be fetched'};
        let bytes;
        // Its file is fetched and checked even so: a wrong or missing file stops what needs it.
        try { bytes = await publishedBytes(pkg); }
        catch (error) { return {file: null, sure: false, refused: false, error: error?.message || String(error)}; }
        let outcome;
        if (previewMissing(m)) outcome = {file: null, sure: true, refused: true, error: 'its preview file is missing or not the one listed'};
        else try {
          const changed = await lookedXymod(bytes, m, look);
          outcome = {file: changed && {bytes: changed, sha256: await sha256(changed), crc32: xymodCrc32(changed)}, sure: true, refused: false};
        } catch (error) { outcome = {file: null, sure: true, refused: true, error: error?.message || String(error)}; }
        kept.set(key, outcome);
        onSettled(pkg, look, outcome);
        return outcome;
      })().finally(() => running.delete(key)));
    }
    return running.get(key);
  }
  return {
    look,
    // Whether look(pkg, look) would answer without fetching anything.
    known: (pkg, look = modeOf(pkg)) => published(machineFor(pkg), look) || kept.has(keyOf(pkg, look)),
    // Whether this machine's file is known to install as published though its look is another (a refusal).
    refused: (pkg, look = modeOf(pkg)) => !published(machineFor(pkg), look) &&
      (previewMissing(machineFor(pkg)) && !machineFor(pkg).grayscaleFile || kept.get(keyOf(pkg, look))?.refused === true),
    // For lookedKit: each of these packages' file in its look now, and every other look's known here.
    current(packages) {
      const looked = new Map();
      for (const pkg of packages) {
        const m = machineFor(pkg);
        if (!m) continue;
        const mode = modeFor(m), mine = published(m, mode) ? null : kept.get(keyOf(pkg, mode))?.file ?? null;
        const crcs = ['grayscale'].map(other => m.grayscaleFile?.crc32 ?? kept.get(keyOf(pkg, other))?.file?.crc32).filter(Boolean);
        if (mine || crcs.length) looked.set(pkg.id, {from: pkg.sha256, file: mine, crcs});
      }
      return looked;
    },
  };
}

export async function lookedXymod(bytes, machine, graphics) {
  if (graphics !== 'grayscale' || typeof machine?.artwork !== 'string' || machine.grayscaleCode === true) return null;
  const parts = xymodParts(bytes);
  const cont = parts.sections.find(s => s.tag === 'CONT');
  check(cont, `${machine.id}: no content to recolour`);
  const files = decodeCont(cont.data);
  // The file as Python packed it, byte for byte: whatever this repacking leaves out, the file has none of.
  check(equal(withContent(parts, files), bytes), `${machine.id}: not packed as Open-XY packs a file`);
  const displays = Object.keys(files).filter(path => path.startsWith('display/'));
  check(displays.length === 1, `${machine.id}: not one display file`);
  const text = decoder.decode(files[displays[0]]), at = text.indexOf(machine.artwork);
  check(machine.artwork.length && at > 0 && at === text.lastIndexOf(machine.artwork), `${machine.id}: its display file doesn't hold its artwork once`);
  const look = selectArtwork(machine, 'grayscale');
  if (look === machine.artwork) return null;
  const shown = text.slice(0, at) + look + text.slice(at + machine.artwork.length);
  // The page's room on the device: the automatic conversion keeps every element and attribute; a developer's design must fit,
  // and hold no more texts than the published page, whose kernel heap the device checks for each text (LoadPackage.hpp
  // parseSvg): past either, the device would show the generic page instead.
  check(artworkBytes(shown) <= ARTWORK_ROOM, `${machine.id}: its grayscale design would take more than a page has on the device`);
  check(svgTexts(shown) <= svgTexts(text), `${machine.id}: its grayscale design has more texts than its published page`);
  const changed = withContent(parts, {...files, [displays[0]]: utf8.encode(shown)});
  // What a base reads of it: everything but its content and the sizes that follow from it, as published.
  await readXymod(changed, {expectedId: machine.id});
  const again = xymodParts(changed);
  check(again.sections.length === parts.sections.length && again.sections.every((s, i) => s.tag === parts.sections[i].tag &&
    s.word === parts.sections[i].word && (s.tag === 'CONT' || equal(s.data, parts.sections[i].data))), `${machine.id}: recolouring changed more than its artwork`);
  return changed;
}

export async function readXymod(bytes, {expectedId = null, expectedBytes = null, expectedSha256 = null,
  expectedCrc32 = null, baseInterface = null, offeredCapabilities = null} = {}) {
  check(bytes instanceof Uint8Array && bytes.length >= XYMD_HEADER_BYTES, 'Corrupt .xymod package: truncated header');
  check(bytes.length <= XYMD_FILE_LIMIT && bytes.length % 4 === 0, 'Corrupt .xymod package: invalid file size');
  if (expectedBytes !== null) check(bytes.length === expectedBytes, `Package size mismatch (${bytes.length} != ${expectedBytes})`);
  if (expectedSha256 !== null) check(await sha256(bytes) === expectedSha256, 'Package SHA-256 mismatch');
  const d = view(bytes);
  const magic = String.fromCharCode(bytes[0], bytes[1], bytes[2], bytes[3]);
  check(magic === XYMD_MAGIC, 'Corrupt .xymod package: invalid magic');
  const standard = d.getUint16(4, true), headBytes = d.getUint16(6, true);
  const fileSize = d.getUint32(8, true), crc = d.getUint32(12, true);
  const sectionCount = d.getUint16(16, true), flags = d.getUint16(18, true);
  const manifestAt = d.getUint32(20, true), manifestBytes = d.getUint32(24, true), kindCode = d.getUint32(28, true);
  check(headBytes === XYMD_HEADER_BYTES, 'Corrupt .xymod package: unexpected header size');
  check(standard === XYMD_STANDARD, `Unsupported .xymod format ${standard} (expected ${XYMD_STANDARD})`);
  check(fileSize === bytes.length, `Corrupt .xymod package: header length mismatch (${fileSize} != ${bytes.length})`);
  const computedCrc = crc32WithZeroWord(bytes, 12);
  check(computedCrc === crc, 'Corrupt .xymod package: CRC-32 mismatch');
  const crcHex = crc.toString(16).padStart(8, '0');
  if (expectedCrc32 !== null) check(crcHex === expectedCrc32, `Package CRC-32 mismatch (${crcHex} != ${expectedCrc32})`);
  const tableEnd = XYMD_HEADER_BYTES + XYMD_SECTION_BYTES * sectionCount;
  check(sectionCount <= XYMD_MAX_SECTIONS && tableEnd <= fileSize, 'Corrupt .xymod package: invalid section table');
  check(manifestBytes <= XYMD_MANIFEST_LIMIT && manifestAt % XYMD_ALIGN === 0 && manifestAt >= tableEnd &&
    manifestAt + manifestBytes <= fileSize, 'Corrupt .xymod package: invalid manifest bounds');
  const manifest = parseStrictJson(bytes.subarray(manifestAt, manifestAt + manifestBytes));
  check(isPlainObject(manifest) && manifest.schema === 'open-xy.module' && manifest.schema_version === 1,
    'Unsupported .xymod manifest schema or version');
  check(typeof manifest.id === 'string' && CONTRACT_ID.test(manifest.id), 'Invalid .xymod module ID');
  if (expectedId !== null) check(manifest.id === expectedId, `Module ID mismatch (${manifest.id} != ${expectedId})`);
  check(LOADABLE_KINDS.includes(manifest.kind), `${manifest.id}: unsupported module kind ${manifest.kind}`);
  check(manifest.device === 'op-xy', `${manifest.id}: module is not for op-xy`);
  // The version as its text has it, as the device reads it (LoadManifest.hpp): an escaped digit is no version there.
  const manifestText = new TextDecoder().decode(bytes.subarray(manifestAt, manifestAt + manifestBytes));
  check(isPlainObject(manifest.imports) && Object.keys(manifest.imports).length === 1 &&
    typeof manifest.imports['open-xy'] === 'string' && /^\d{1,3}\.\d{1,3}$/.test(manifest.imports['open-xy']) &&
    /"open-xy"\s*:\s*"\d{1,3}\.\d{1,3}"/.test(manifestText),
    `${manifest.id}: invalid module imports`);
  if (baseInterface !== null) {
    const refusal = interfaceRefusal(baseInterface, manifest.imports['open-xy']);
    check(!refusal, `${manifest.id}: ${refusal}`);
  }
  // Only a file that depends on one OS states `os`; read after the interface, as the device does.
  check(manifest.os === undefined || (Array.isArray(manifest.os) && manifest.os.includes('1.2.1')), `${manifest.id}: module is not for OS 1.2.1`);
  const needs = manifest.needs === undefined ? [] : manifest.needs;
  check(Array.isArray(needs) && needs.length <= 32 && needs.every(n => typeof n === 'string' && n.length > 0),
    `${manifest.id}: invalid module needs`);
  if (offeredCapabilities !== null) {
    for (const need of needs) {
      check(offeredCapabilities.has(need), `${manifest.id}: requires ${need}, which this base does not offer.`);
    }
  }
  check(typeof manifest.name === 'string' && manifest.name.length >= 1 && manifest.name.length <= 15 &&
    [...manifest.name].every(c => { const code = c.charCodeAt(0); return code >= 32 && code < 127 && c !== '"' && c !== '\\'; }),
    `${manifest.id}: invalid module display name`);
  const sections = {}, spans = [[manifestAt, manifestAt + manifestBytes]];
  for (let k = 0; k < sectionCount; k++) {
    const row = XYMD_HEADER_BYTES + k * XYMD_SECTION_BYTES;
    const tag = String.fromCharCode(bytes[row], bytes[row + 1], bytes[row + 2], bytes[row + 3]);
    const offset = d.getUint32(row + 4, true), length = d.getUint32(row + 8, true), word = d.getUint32(row + 12, true);
    check(offset % XYMD_ALIGN === 0 && offset >= tableEnd && offset <= fileSize && length <= fileSize - offset &&
      sections[tag] === undefined, `Corrupt .xymod package: bad section ${tag}`);
    check(!spans.some(([s, e]) => offset < e && s < offset + length), `Corrupt .xymod package: overlapping section ${tag}`);
    spans.push([offset, offset + length]);
    const major = (word >>> 8) & 0xff, critical = Boolean(word & XYMD_CRITICAL);
    if (XYMD_KNOWN_MAJORS[tag] === undefined || major > XYMD_KNOWN_MAJORS[tag]) {
      check(!critical, `${manifest.id}: unknown required section ${tag}`);
      continue;
    }
    sections[tag] = bytes.subarray(offset, offset + length);
  }
  for (const tag of inParts(manifest.kind, sections) ? ['DESC', 'REQS', 'AUDP'] : ['MACH']) check(sections[tag] !== undefined, `${manifest.id}: missing required section ${tag}`);
  const whole = manifest.kind === 'synth' && !inParts(manifest.kind, sections);
  check((XYMD_KIND_CODES[manifest.kind] | (whole ? XYMD_WHOLE : 0)) === kindCode, `${manifest.id}: the package's head names another kind`);
  if (sections.SUMS !== undefined) {
    const sums = sections.SUMS, sv = view(sums);
    check(sums.length >= 4, `${manifest.id}: truncated SUMS section`);
    const count = sv.getUint32(0, true);
    check(count <= XYMD_MAX_SECTIONS && 4 + 8 * count <= sums.length, `${manifest.id}: bad SUMS section`);
    for (let k = 0; k < count; k++) {
      const at = 4 + 8 * k;
      const tag = String.fromCharCode(sums[at], sums[at + 1], sums[at + 2], sums[at + 3]);
      const expected = sv.getUint32(at + 4, true);
      if (sections[tag] !== undefined) check(crc32(sections[tag]) === expected, `${manifest.id}: section ${tag} CRC mismatch`);
    }
  }
  const {display, control} = inParts(manifest.kind, sections) ? describedSynth(manifest.id, sections.DESC) :
    {display: null, control: null};
  const content = sections.CONT ? decodeCont(sections.CONT) : {};
  for (const path of Object.keys(content)) {
    check(validContPathFor(manifest.id, path, display?.asset ?? null), `${manifest.id}: unexpected CONT path ${path}`);
  }
  if (display !== null) {
    const assetPath = 'display/' + display.asset;
    check(content[assetPath] instanceof Uint8Array && content[assetPath].length > 0,
      `${manifest.id}: CONT is missing DESC artwork asset ${assetPath}`);
  }
  if (manifest.content !== undefined) {
    const expectedContent = Object.entries(content).sort(([a], [b]) => byAscii(a, b)).map(([path, data]) => ({path, bytes: data.length}));
    check(JSON.stringify(manifest.content) === JSON.stringify(expectedContent),
      `${manifest.id}: manifest content list does not match CONT`);
  }
  const isAux = Boolean(control?.auxMask) || (Object.keys(content).some(p => p.startsWith('aux_presets/')) &&
    !content[`presets/${manifest.id}/default.json`]);
  let catalogEntryText = '';
  if (manifest.kind === 'synth' && !isAux) {
    let defaultParams = control?.defaults ?? manifest.default_params ?? [16384, 16384, 16384, 16384, 16384, 16384, 16384, 16384];
    const defaultPresetBytes = content[`presets/${manifest.id}/default.json`];
    if (defaultPresetBytes) {
      const preset = JSON.parse(decoder.decode(defaultPresetBytes));
      const params = preset?.engine?.params;
      if (Array.isArray(params) && params.length === 8 && params.every(n => Number.isInteger(n) && n >= 0 && n <= 32767)) {
        defaultParams = params;
      }
    }
    catalogEntryText = `,\n        {\n            "type": ${JSON.stringify(manifest.name)},\n` +
      `            "default_params": [${defaultParams.join(', ')}]\n        }\n`;
  }
  return {id: manifest.id, name: manifest.name, manifest, standard, flags, crc32: crcHex, bytes: bytes.length,
    display, control, isAux, content, catalogEntry: catalogEntryText, data: bytes};
}

// MTP transfer ordering: content first, then .xymod packages, then metadata, then os.ldr,
// and open-xy/settings.json strictly LAST (never written until every module and content file is verified).
const transferOrder = path => path === 'open-xy/settings.json' ? 4 : path === 'os.ldr' ? 3 :
  path.startsWith('content/') ? 0 : path.startsWith('open-xy/modules/') ? 1 : 2;

// Where a contract file's contents are kept while it is replaced.
const previousOf = path => path.replace(/\.json$/, '.previous.json');

// Transfer a build onto an open MTP device with base-unchanged detection, per-file readback verification,
// skip-unchanged optimization, and open-xy/settings.json merged and written strictly last. `packagedIds` are the
// machines this site packages (mergeSettings) and `numbers` its layout's (by `numberRules`), seeded into open-xy/state.json.
// baseUnchanged says the device's os.ldr is this one, not that the OS it runs is: only the person knows that.
export async function transferBuild(device, {files, loadableIds = null, packagedIds = [], numbers = {}, numberRules = null, numberPages = [], hasLoader = false}, {
  isCurrent = () => true, onNote = () => {}, onFileStart = () => {}, onProgress = () => {},
} = {}) {
  const entries = Object.entries(files ?? {}).filter(([path]) => path !== 'open-xy/settings.json');
  check(entries.length > 0, 'This build is no longer available. Build it again, then send it.');
  let baseUnchanged = false, osCheckedMismatch = false;
  if (hasLoader && files['os.ldr'] instanceof Uint8Array && typeof device.stat === 'function') {
    const existingOs = await device.stat('os.ldr');
    if (!isCurrent()) return null;
    if (existingOs && !existingOs.folder && existingOs.size === files['os.ldr'].length) {
      onNote('Checking existing os.ldr on your OP–XY…', 'info');
      const currentOs = await device.readOptional('os.ldr', {maxBytes: Math.max(1, files['os.ldr'].length)});
      if (!isCurrent()) return null;
      if (currentOs && await sha256(currentOs) === await sha256(files['os.ldr'])) {
        baseUnchanged = true;
        onNote('The same os.ldr is already on your OP–XY — not copied again.', 'done');
      } else {
        osCheckedMismatch = true;
      }
    }
  }
  const planned = entries
    .filter(([path]) => !(baseUnchanged && path === 'os.ldr'))
    .sort(([a], [b]) => transferOrder(a) - transferOrder(b) || a.localeCompare(b));
  const totalBytes = planned.reduce((sum, [, bytes]) => sum + bytes.length, 0);
  const written = [], unchanged = [];
  let doneBefore = 0;
  for (const [index, [path, bytes]] of planned.entries()) {
    if (!isCurrent()) return null;
    onFileStart({path, index, count: planned.length, doneBefore, totalBytes, fileSize: bytes.length});
    let skip = false;
    if (typeof device.stat === 'function' && !(osCheckedMismatch && path === 'os.ldr')) {
      const existing = await device.stat(path);
      if (!isCurrent()) return null;
      if (existing && !existing.folder && existing.size === bytes.length) {
        const current = await device.readOptional(path, {maxBytes: Math.max(1, bytes.length)});
        if (!isCurrent()) return null;
        if (current && await sha256(current) === await sha256(bytes)) {
          skip = true;
          unchanged.push(path);
          doneBefore += bytes.length;
          onProgress(path, bytes.length, doneBefore, totalBytes);
          onNote(`Unchanged ${path} · verified`, 'done');
        }
      }
    }
    if (skip) continue;
    let replaced = false;
    await device.send(path, bytes, {
      replace: async () => true,
      onStep: (kind, at) => { if (!isCurrent()) return; if (kind === 'folder') onNote('Created ' + at + '/', 'info'); else replaced = true; },
      onProgress: part => {
        if (!isCurrent()) return;
        const fileDone = Math.round(part * bytes.length);
        onProgress(path, fileDone, doneBefore + fileDone, totalBytes);
      },
    });
    if (!isCurrent()) return null;
    onNote('Verifying ' + path + '…', 'info');
    const readback = await device.read(path, {maxBytes: Math.max(1, bytes.length)});
    if (!isCurrent()) return null;
    if (await sha256(readback) !== await sha256(bytes)) throw new Error('Readback mismatch: ' + path + '. Do not flash this copy.');
    if (!isCurrent()) return null;
    doneBefore += bytes.length;
    written.push(path);
    onNote(`${replaced ? 'Replaced' : 'Added'} ${path} · ${bytes.length} bytes · verified`, 'done');
  }
  let settingsWritten = false, settingsKept = null;
  if (loadableIds !== null || hasLoader) {
    // One of the contract's files on the device, or null.
    const readContract = async path => {
      if (typeof device.stat !== 'function') return device.readOptional(path, {maxBytes: CONTRACT_JSON_BYTES + 1});
      const st = await device.stat(path);
      if (!st || !isCurrent()) return null;
      check(!st.folder, `Your OP–XY already has a folder named ${path}.`);
      return st.size > CONTRACT_JSON_BYTES ? new Uint8Array(CONTRACT_JSON_BYTES + 1) : device.read(path, {maxBytes: Math.max(1, st.size)});
    };
    let doneExtra = 0;
    const put = async (path, bytes) => {
      let replaced = false;
      const finalTotal = totalBytes + doneExtra + bytes.length, before = doneBefore + doneExtra;
      onFileStart({path, index: planned.length, count: planned.length + 1, doneBefore: before, totalBytes: finalTotal, fileSize: bytes.length});
      await device.send(path, bytes, {
        replace: async () => true,
        onStep: (kind, at) => { if (!isCurrent()) return; if (kind === 'folder') onNote('Created ' + at + '/', 'info'); else replaced = true; },
        onProgress: part => {
          if (!isCurrent()) return;
          const fileDone = Math.round(part * bytes.length);
          onProgress(path, fileDone, before + fileDone, finalTotal);
        },
      });
      if (!isCurrent()) return false;
      onNote('Verifying ' + path + '…', 'info');
      const readback = await device.read(path, {maxBytes: Math.max(1, bytes.length)});
      if (!isCurrent()) return false;
      if (await sha256(readback) !== await sha256(bytes)) throw new Error('Readback mismatch: ' + path + '. Do not flash this copy.');
      if (!isCurrent()) return false;
      doneExtra += bytes.length;
      onNote(`${replaced ? 'Replaced' : 'Added'} ${path} · ${bytes.length} bytes · verified`, 'done');
      return true;
    };
    // MTP has no rename: a replacement deletes the file first. Its contents are kept beside it until the new file is
    // verified, so a copy here is what an interrupted send left: the next send reads it for a file missing or cut short.
    const replace = async (path, before, after) => {
      if (before && !equal(before, await readContract(previousOf(path)) ?? new Uint8Array()) &&
        (!isCurrent() || !await put(previousOf(path), before))) return false;
      return isCurrent() && put(path, after);
    };
    // A file and what to go on from: itself, or its copy (`restored`) when it is missing or unreadable.
    const usable = parsed => parsed.how === 'ok' || parsed.how === 'too-new';
    const current = async (path, parse) => {
      const stored = await readContract(path);
      if (usable(parse(stored))) return {stored, before: stored, restored: false};
      const copy = await readContract(previousOf(path));
      return usable(parse(copy)) ? {stored, before: copy, restored: true} : {stored, before: stored, restored: false};
    };
    // The file is whole on the device: its copy goes. One that stays is only read if the file is lost again.
    const settle = async path => { if (isCurrent() && typeof device.remove === 'function') await device.remove(previousOf(path)).catch(() => {}); };
    if (!isCurrent()) return null;
    const statePath = 'open-xy/state.json', seeds = packagedNumbers(numbers, loadableIds ?? [], numberRules);
    const state = await current(statePath, parseState);
    // A damaged state set aside holds off new numbers, and its copy, until it is repaired (docs/loadable-standard.md).
    const waiting = state.stored === null && await readContract('open-xy/state.damaged.json') !== null;
    if (!isCurrent()) return null;
    if (!waiting) {
      const seeded = (Object.keys(seeds).length ? seedState(state.before, seeds, numberPages) : null) ?? (state.restored ? state.before : null);
      if (seeded) {
        if (!await replace(statePath, state.before, seeded)) return null;
        written.push(statePath);
      }
      if (seeded || usable(parseState(state.stored))) await settle(statePath);
    }
    const settingsPath = 'open-xy/settings.json', {stored, before: existingSettings, restored} = await current(settingsPath, parseSettings);
    if (!isCurrent()) return null;
    const merged = mergeSettings(existingSettings, loadableIds ?? [], {packaged: packagedIds});
    if (merged === null) {
      if (restored && !await put(settingsPath, existingSettings)) return null;
      await settle(settingsPath);
      settingsKept = 'too-new';
      onNote('Kept the device’s open-xy/settings.json: a newer Open-XY wrote it, so your synth choices were not saved.', 'error');
    } else if (stored && equal(merged, stored)) {
      settingsKept = 'unchanged';
      await settle(settingsPath);
      unchanged.push(settingsPath);
      onNote('Unchanged open-xy/settings.json · verified', 'done');
    } else {
      if (!await replace(settingsPath, usable(parseSettings(existingSettings)) ? existingSettings : null, merged)) return null;
      await settle(settingsPath);
      settingsWritten = true;
      written.push(settingsPath);
    }
  }
  return {baseUnchanged, written, unchanged, settingsWritten, settingsKept, totalBytes};
}
