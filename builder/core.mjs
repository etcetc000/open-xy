import * as Graphics from '../sdk/browser/graphics.mjs';
import {hotCodeStep, sha256Sync, unplace} from './hot_code.mjs';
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
export const PROFILE_SHA256 = '41d38f8f92e567276e09c1bed3ee70998b24b830afe3201c302c6f5443fc09f6';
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
export const decode64 = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));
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

// The selections the release checks link, as BigInt bit masks over kit.machines (a
// kit holds more machines than a 32-bit mask): every combination of Open-XY's own
// machines, each other machine with all of those, and the machines the native package
// links (kit.linked; all of them when they fit).
export const selectionBit = i => 1n << BigInt(i);
export function checkedSelections(machines, linked = machines.map(m => m.id)) {
  const core = machines.reduce((mask, m, i) => m.origin === 'official' ? mask | selectionBit(i) : mask, 0n);
  const masks = new Set([machines.reduce((mask, m, i) => linked.includes(m.id) ? mask | selectionBit(i) : mask, 0n)]);
  for (let mask = core; mask; mask = (mask - 1n) & core) masks.add(mask);
  machines.forEach((m, i) => { if (!(core & selectionBit(i))) masks.add(core | selectionBit(i)); });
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
// A machine ID, whatever its kind: the rule is per ID (tooling.stock_content.check_identity).
export function checkStockId(profile, id) {
  for (const path of machineContentPaths(id)) {
    const stock = stockContentFile(profile, path);
    check(stock === null, `Machine ${id}: its ID names the OP-XY’s own ${stock}. ` + RENAME);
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
    check(validRequest(rules, m.kind, m.identity), 'Machine numbers overlap a stock slot or exceed capacity: ' + m.id);
    check(!Object.hasOwn(kit.fixed, m.id) || fits(m.identity, kit.fixed[m.id]),
      'Fixed machine numbers differ: ' + m.id);
  }
  numberLayout(rules, Object.entries(kit.fixed).map(([id, identity]) => [id, null, identity]), null, []);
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
// fixed and machines are [id, kind, identity] (requested, null where a machine asks for
// none, for machines); returns the layout after.
export function numberLayout(rules, fixed, layout, machines) {
  const pools = numberPools(rules), numbers = {}, holders = new Map();
  const hold = (name, identity) => {
    for (const key of occupied(rules, identity)) {
      if (!holders.has(key)) holders.set(key, name);
      check(holders.get(key) === name, `${name} and ${holders.get(key)} both hold ${key} in this layout`);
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
      check(sameNumbers(numbers[name], identity), `${name} has fixed numbers; the layout gives it others`);
    // An effect number later found unusable on stock is let go and numbered again.
    else if (Object.hasOwn(identity, 'effect') && !pools.effect.includes(identity.effect)) continue;
    // An engine number among the effect numbers, which earlier SDKs gave out (from the engine
    // pool alone), is let go too; a fixed machine's is never another's, and a stock engine's is
    // refused as before.
    else if (Object.hasOwn(identity, 'engine') && pools.engine.includes(identity.engine) &&
      rules.effects.includes(identity.engine) && !fixedEngines.has(identity.engine)) {
      if (!released.has(identity.engine)) released.set(identity.engine, name);
      check(released.get(identity.engine) === name, `${name} and ${released.get(identity.engine)} both hold engine ${identity.engine} in this layout`);
      moved.push(name);
    }
    else hold(name, identity);
  }
  // Such a machine, in this build or not, keeps its page and is given an engine number from
  // its own place, in ID order, before any machine new to the layout; a project saved with
  // its old number reopens through the project's companion.
  for (const [n, name] of released)
    check(!holders.has('engine ' + n), `${name} and ${holders.get('engine ' + n)} both hold engine ${n} in this layout`);
  for (const name of moved.sort((a, b) => a < b ? -1 : a > b ? 1 : 0)) {
    const n = preferred(pools.engine, name).find(n => free('engine', n));
    check(n !== undefined, `No free engine number for ${name}: every one is held in this layout`);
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
        `${name} now forks another stock sampler; the layout holds its numbers for the old one`);
      for (const [key, holder] of [...holders]) if (holder === name && key.startsWith('page ')) holders.delete(key);
      if (ownPage) fresh.push([name, kind, {...numbers[name], page: null}, ['page']]);
      else numbers[name] = {...numbers[name], page: requested.page};
    } else if (Object.hasOwn(numbers, name)) {
      check(validIdentity(rules, kind, numbers[name]), `${name}: the layout gives it numbers it cannot use`);
      check(kind !== 'sample' || ownPage || numbers[name].page === requested.page,
        `${name} now forks another stock sampler; the layout holds its numbers for the old one`);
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
      check(n !== undefined, `No free ${slot} number for ${name}: every one is held in this layout`);
      take(name, identity, slot, n);
    }
    check(validIdentity(rules, kind, identity), `${name}: no valid numbers`);
    hold(name, identity);
  }
  return numbers;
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
  check(selected === null || Array.isArray(selected) && selected.every(id => kit.machines.some(m => m.id === id)),
    'This layout lists a machine this site doesn’t have.');
  // A memory choice this site lacks is reported, not refused: the builder restores
  // such a layout with standard memory when its selection fits (app.mjs restore).
  // The layout names its experimental size, so one from another size is not taken for this one.
  check(saved.memory === undefined ? saved.reserved_bytes === undefined
    : saved.memory === 'expanded' && Number.isInteger(saved.reserved_bytes) && saved.reserved_bytes > 0 &&
      saved.reserved_bytes % 1024 ** 2 === 0, 'Invalid memory in this layout.');
  const offered = offersExpandedMemory(kit.profile) && saved.reserved_bytes === kit.profile.experimental_memory.reserved_bytes;
  // memoryUnavailable names the size the layout asked for.
  const memory = saved.memory === undefined ? {} : offered ? {expanded: true} : {memoryUnavailable: saved.reserved_bytes};
  return {machines: numbers, selected, ...memory};
}
// Browser convenience state is separate from a build's durable machine layout.
// A refreshed catalog can remove entries; never silently select newly added ones.
export function readSelection(kit, saved) {
  check(saved?.format === 'opxy-selection/1' && saved.profile === kit.profile.id &&
    Array.isArray(saved.selected) && Array.isArray(saved.extensions) &&
    [...saved.selected, ...saved.extensions].every(id => typeof id === 'string'),
    'Invalid saved selection.');
  return {
    selected: kit.machines.filter(m => saved.selected.includes(m.id)).map(m => m.id),
    // Keep conflicting choices visible so they can be corrected without losing machines.
    extensions: (kit.extensions ?? []).filter(e => saved.extensions.includes(e.id)).map(e => e.id),
  };
}
// The kit's machines numbered for this selection, in kit order, and the layout after.
export function assignNumbers(kit, selection, layout = null) {
  return numberLayout(kit.profile.identities, Object.entries(kit.fixed).map(([id, identity]) => [id, null, identity]),
    layout, kit.machines.filter(m => selection.includes(m.id)).map(m => [m.id, m.kind, m.identity]));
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
const KIND_ORDER = ['synth', 'drum', 'sample', 'effect', 'player'];
// By the name the builder shows: a machine's title (SDK 1.32) or else its name.
const byName = (a, b) => (a.title ?? a.name).localeCompare(b.title ?? b.name, undefined, {sensitivity: 'base', numeric: true});
const SORTS = {
  // Open-XY's own machines first, then the rest, each group by name.
  featured: (a, b) => (b.m.origin === 'official') - (a.m.origin === 'official') || byName(a.m, b.m) || a.index - b.index,
  name: (a, b) => byName(a.m, b.m) || a.index - b.index,
  author: (a, b) => machineAuthor(a.m).localeCompare(machineAuthor(b.m), undefined, {sensitivity: 'base'}) ||
    byName(a.m, b.m) || a.index - b.index,
  kind: (a, b) => KIND_ORDER.indexOf(a.m.kind) - KIND_ORDER.indexOf(b.m.kind) || byName(a.m, b.m) || a.index - b.index,
};
export const MACHINE_SORTS = Object.keys(SORTS);
// The words people use for each kind, as the builder's filters and details name them.
const KIND_WORDS = {synth: 'synth synths synthesizer', drum: 'drum drums drum kit', sample: 'sample sampler samplers sample engine',
  effect: 'effect effects fx send effect', player: 'player players note player'};
// The machines to list, each with its collection index (which keeps its memory-map
// colour), in the chosen order. Every word of `query` must appear in the machine's name,
// ID, description, maintainer, repository (owner/name, which names a collection), kind
// or one of its keywords; every keyword in `keywords` must be its own.
export function browseMachines(machines, {query = '', kind = 'all', keywords = [], favorites = null, sort = 'featured'} = {}) {
  const words = query.toLocaleLowerCase().split(/\s+/).filter(Boolean);
  return machines.map((m, index) => ({m, index}))
    .filter(({m}) => kind === 'all' || m.kind === kind)
    .filter(({m}) => !favorites || favorites.has(m.id))
    .filter(({m}) => keywords.every(keyword => m.keywords?.includes(keyword)))
    .filter(({m}) => {
      if (!words.length) return true;
      const text = [m.title ?? '', m.name, m.id, m.description, machineAuthor(m), m.source ? sourceName(m.source) : '',
        KIND_WORDS[m.kind] ?? m.kind, ...(m.keywords ?? [])].join('\n').toLocaleLowerCase();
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
// Whether a preset already holds exactly these machines, in any order: updating it would change nothing.
export const presetMatches = (preset, machines) =>
  new Set(machines).size === preset.machines.length && preset.machines.every(id => machines.includes(id));
// A preset's machines this kit offers, in collection order, and the IDs it does not offer.
export function applyPreset(kit, preset) {
  const offered = new Set(kit.machines.map(m => m.id));
  return {selected: kit.machines.filter(m => preset.machines.includes(m.id)).map(m => m.id),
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
// (master_bus.cpp), so they are no claim of each other's.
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
// in which no two extensions share a claim. Recovery and release checks try each.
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
// the reservation to 4 MiB by taking 2 MiB more from the stock application heap,
// which shrinks from 18 MiB to 16 MiB. Only the module base and the immediates of
// the two heap edits change; the relocated tables, hooks and every other edit stay
// where the reviewed profile puts them (tests/test_experimental_memory.py).
// Less heap for the stock OS is untested under heavy use, so this is opt-in.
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
    // Every size is whole MiB, as the builder names them.
    [x.reserved_bytes, profile.reserved_bytes, x.module_base - profile.heap_fill_base, heapBytes(profile)].every(n => Number.isInteger(n) && n % 1024 ** 2 === 0) &&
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
  const x = profile.experimental_memory, heap = heapBytes({...profile, module_base: x.module_base}), mib = x.reserved_bytes / 1024 ** 2;
  const name = `IN-MEMORY application heap 0x${profile.heap_fill_bytes.toString(16)} -> 0x${heap.toString(16)} (${mib} MiB module reservation, experimental)`;
  // The derived profile is the layout itself; it offers no further one.
  const {experimental_memory: _, ...rest} = profile;
  return {...rest, module_base: x.module_base, reserved_bytes: x.reserved_bytes,
    patches: profile.patches.map(p => p.kind === 'heap' ? {...p, name, after: x.heap_after} : p)};
}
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
  // The SDK revision's own sources (tooling/native.py sdk_digest), which a machine pack must share.
  check(typeof kit.sdk === 'string' && /^[a-f0-9]{64}$/.test(kit.sdk), 'Unsupported curated kit: export it again with this release');
  const profileBytes = decode64(kit.profileSource);
  check(await sha256(profileBytes) === PROFILE_SHA256 &&
    JSON.stringify(JSON.parse(decoder.decode(profileBytes))) === JSON.stringify(kit.profile),
    // A kit exported by another SDK revision carries that revision's profile; an exported
    // builder inlines its own core and kit together, so this meets only a re-served kit.
    'Firmware edit profile is not the reviewed profile: the kit comes from another SDK version or was changed. ' +
    'Export the kit again with this SDK.');
  // No more machines than the relocated engine table holds (tooling/stock_tables.py).
  check(kit.machines.length > 0 && kit.machines.length <= kit.profile.identities.engines, 'Unsupported curated kit');
  checkNumbers(kit);
  for (const m of kit.machines) checkStockId(kit.profile, m.id);
  check(kit.machines.every(validOrigin), 'Invalid machine origin or source');
  check(kit.machines.every(validKeywords), 'Invalid machine keywords');
  for (const machine of kit.machines) if (Object.hasOwn(machine, 'grayscaleArtwork')) selectArtwork(machine, 'colorful');
  const extensions = kit.extensions ?? [];
  check(Array.isArray(extensions) && extensions.length <= 16, 'Invalid extension collection');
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
  // What shaped its objects (tooling.native.shared_build), which a machine pack's must fit.
  check(kit.build === undefined || validBuild(kit.build), 'Invalid kit build');
  // Its objects as pack machines may need them built (tooling.browser_kit.kit_variants).
  await checkVariants(kit);
  check(kit.linked === undefined || (Array.isArray(kit.linked) && kit.linked.length > 0 &&
    new Set(kit.linked).size === kit.linked.length && kit.linked.every(id => kit.machines.some(m => m.id === id))),
    'Invalid linked machines');
  // The sealed packs its catalog lists for this release (tooling.catalog.release_packs), fetched
  // beside the site; a kit that lists none has no key.
  check(kit.packs === undefined || Array.isArray(kit.packs) && kit.packs.length > 0 && kit.packs.length <= 16 &&
    kit.packs.every(p => p && Object.keys(p).sort().join() === 'release,sha256,url' && LISTED_PACK_URL.test(p.url) &&
      /^[a-f0-9]{64}$/.test(p.sha256) && p.release === kit.version) &&
    new Set(kit.packs.map(p => p.url)).size === kit.packs.length, 'Invalid sealed pack listing');
  // The bundled stock menu is authenticated where it is used (buildAssets).
  check(typeof kit.stockCatalog === 'string' && kit.stockCatalog.length <= 2 * 1024 ** 2, 'Missing bundled stock menu');
  check(await screenTemplateOk(kit), 'Platform screen template differs from the supported ABI');
  const ids = new Set(kit.machines.map(m => m.id)), names = new Set();
  const objects = [];
  for (const o of kit.objects) {
    check(!names.has(o.name) && o.name !== RECORDS_OBJECT && (o.owner === null || ids.has(o.owner)), 'Duplicate or unowned object');
    check(o.service === undefined || (o.owner === null && Object.hasOwn(kit.profile.services ?? {}, o.service)),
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
      /^sdk\/runtime\/_[A-Za-z0-9_]+\.o$/.test(o.name)), 'Invalid arithmetic runtime object');
    check(o.extension === undefined || (o.owner === null && o.service === undefined && extensionIds.has(o.extension)),
      'Undeclared extension object');
    names.add(o.name);
    const bytes = decode64(o.bytes);
    check(await sha256(bytes) === o.sha256, 'Curated object hash mismatch: ' + o.name);
    objects.push({...o, ...readObject(bytes)});
  }
  // Each unit capability's objects for every value of its setting (tooling.browser_kit.unit_sources):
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
        unitSources[c][value].push({name: o.name, owner: null, path: `unit-sources/${c}/${value}/${o.name}`, ...readObject(bytes)});
      }
    }
  }
  // Heap voice synths' units for the experimental 4 MiB layout (tooling.browser_kit.layout_objects):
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
      layoutObjects.expanded.push({name: o.name, owner: o.owner, path: `layouts/expanded/${o.name}`, ...readObject(bytes)});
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
      s.name === 'sdk_extension_' + id + '_hooks');
    check(primary.length === 1 && hasAccessor(primary[0]) && alternatives.length <= 1 &&
      (primary[0].requiresService ? alternatives.length === 1 && hasAccessor(alternatives[0]) :
        alternatives.length === 0), 'Missing extension accessor: ' + id);
    const extension = extensions.find(e => e.id === id);
    if (extension.motion) {
      check(primary[0].symbols.some(s => s.section && s.binding === 1 &&
        s.name === 'sdk_extension_' + id + '_motion'), 'Missing motion accessor: ' + id);
    }
    if (extension.live_input) {
      check(['reset', 'process', 'controls', 'prepare'].every(callback => primary[0].symbols.some(s => s.section && s.binding === 1 &&
        s.name === 'sdk_live_input_' + callback)), 'Missing live input accessors: ' + id);
    }
    if (processorOf(extension)) {
      const has = suffix => primary[0].symbols.some(s => s.section && s.binding===1 && s.name==='sdk_extension_'+id+'_'+suffix);
      check((has('processor') && has('panel')) || has('filter'), 'Missing master processor accessors: '+id);
    }
  }
  return {...kit, objects, ...(kit.unitSources ? {unitSources} : {}), ...(layoutObjects ? {layoutObjects} : {})};
}

// Whether a kit carries a capability an extension declares (docs/builder.md#capabilities): one
// whose edits are fixed bytes, at least one of them not stock's when it has no hooks (image edits,
// load_governor's and pitch_constants' included); one whose hooks enter its own service's SDK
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
  if (!edits.every(edit => ['limit', 'hook'].includes(edit.kind))) return false;
  return edits.some(edit => edit.kind === 'hook') ? kit.objects.some(o => o.service === c)
    : edits.some(edit => !edit.choices && edit.before !== edit.after);
}

// The value of each unit capability (fast_helpers) a build links (linkKit): the chosen one, else
// the selected extension's own, when a selected extension carries it; 0 (off, the plain sources
// every build without it links) otherwise.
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
  return new Set(Object.entries(profile.services ?? {})
    .filter(([, users]) => machines.some(m => users.includes(m.kind) || (m.features ?? []).some(f => users.includes(f))))
    .map(([name]) => name));
}

// Same lazy arithmetic-member closure as tooling.runtime.select. Keeping this
// separate from ordinary SDK objects preserves integer-only selections exactly.
export function selectRuntime(objects, candidates, definitions = {}) {
  const defined = new Set(Object.keys(definitions)), undefinedNames = new Set();
  const names = o => {
    const exports = new Set(), imports = new Set();
    for (const s of o.symbols) {
      if (!s.binding || !s.name || s.type === 4) continue;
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

// Machine records (sdk/platform/opxy-1.2.1/machine_record.hpp, tooling/records.py). Each
// machine's own objects define its record; a selection's one object of its own lists the
// selected machines' records by kind, then ID, and reserves the space startup builds the
// shared tables in, RECORD_TABLE_BYTES per machine and once more (machine_record.hpp
// kRecordTableBytes). No other object depends on which machines a selection holds.
export const RECORD_TABLE_BYTES = 208;
export const RECORDS_OBJECT = 'sdk/machine_records.o';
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
export function recordsObject(machines) {
  const ordered = recordOrder(machines), count = ordered.length, space = (count + 1) * RECORD_TABLE_BYTES;
  check(count > 0 && count <= 256 && ordered.every(m => MACHINE_ID.test(m.prefix)) &&
    new Set(ordered.map(m => m.prefix)).size === count, 'Invalid machine records');
  const names = ['sdk_machine_record_count', 'sdk_machine_record_space_bytes', 'sdk_machine_records',
    ...ordered.map(m => m.prefix + '_record'), 'sdk_machine_record_space'];
  const {strings, at} = stringTable(names);
  const sectionNames = utf8.encode('\0.symtab\0.strtab\0.shstrtab\0.text\0.data\0.bss\0.rela.rodata\0');
  const rodata = 8 + 4 * count, symbols = 5 + names.length;
  const symtab = align(52 + rodata, 4), strtab = symtab + 16 * symbols, rela = align(strtab + strings.length, 4);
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

// The data symbols SDK code names stock data through (tooling/native.py data_symbols): every link
// defines them, at stock's address, or where the data moves (data_moves) put it with their service.
export function dataSymbols(profile, services) {
  const moves = (profile.data_moves ?? []).filter(m => services.has(m.service));
  return Object.fromEntries(Object.entries(profile.data_symbols ?? {}).map(([name, hex]) => {
    const address = Number(hex), m = moves.find(m => address >= Number(m.address) && address < Number(m.address) + m.bytes);
    return [name, m ? address - Number(m.address) + Number(m.to) : address];
  }));
}

// Extensions are linked only when named: omitting them builds none. `settings` are capability
// settings chosen over the extensions' own; here only the unit capabilities' (unitSettings) count.
// The l2_loader capability (docs/cpu-capabilities.md#l2_loader) in the builder: the same blobs and records as
// tooling/l2_loader.py finalize and records_data, from the kit's machine plans and table verdicts (kit.l2, made by
// the export from its native link) and this link. tests/test_browser_kit_export.py builds both and compares.
const L2 = {arenaStart: 0x08025000, arenaEnd: 0x08034c00, align: 32, mergeGap: 64, veneerBytes: 10,
  veneer: [0xe14a, null, 0xe10a, null, 0x0052], calls: [9, 10, 13, 14], short: [1, 3, 4, 8, 19],
  records: 'sdk/l2_loader_records.o', table: 'sdk_l2_table'};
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
        const S = sym.section ? value(o, sym) : globals.get(sym.name) ??
          (o.owner === null && o.extension === undefined ? aliases.get(sym.name) : undefined);
        return [r.offset, r.type, S === null || S === undefined ? null : S + r.addend];
      });
    },
    half: address => { check(address >= base && address + 2 <= base + module.length, 'No linked bytes'); return view(module).getUint16(address - base, true); },
    word: address => { check(address >= base && address + 4 <= base + module.length, 'No linked bytes'); return view(module).getUint32(address - base, true); },
    symbol: name => globals.has(name) ? globals.get(name) : null,
  };
}
const l2Key = (obj, name, offset) => `${obj}|${name}|${offset}`;
// tableCap: the largest table copied (tooling/l2_loader.py TABLE_CAP; larger ones stay in DDR).
export function l2Finalize(plan, proven, link, capacity, tableCap = 16384) {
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
  const over = new Set(tables.flatMap((t, k) => t && t[1] > tableCap ? [k] : []));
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
            link.half(site) === (kind === 7 ? Math.floor(target / 65536) : target & 0xffff)) refs[k].push([site, kind === 7, target, l2Key(obj, name, off)]);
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
      const why = Object.hasOwn(proven, key) ? proven[key] : 'no verdict for it';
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
export function l2RecordsData(blobs, at) {
  const size = 4 + 8 + 4 * blobs.length + blobs.reduce((n, b) => n + 44 + 8 * b.segments.length +
    12 * b.entries.length + 4 * b.patches.length + 8 * b.addresses.length, 0);
  const out = new Uint8Array(size), d = view(out);
  let p = 0;
  const u32 = v => { d.setUint32(p, v >>> 0, true); p += 4; }, u16 = v => { d.setUint16(p, v, true); p += 2; };
  u32(blobs.length); u32(L2.arenaStart); u32(L2.arenaEnd - L2.arenaStart);
  let offset = p + 4 * blobs.length;
  const bodies = blobs.map(b => {
    const here = offset;
    offset += 44 + 8 * b.segments.length + 12 * b.entries.length + 4 * b.patches.length + 8 * b.addresses.length;
    return here;
  });
  for (const o of bodies) u32(at + o);
  blobs.forEach((b, i) => {
    const seg = bodies[i] + 44, ent = seg + 8 * b.segments.length, pat = ent + 12 * b.entries.length,
      adr = pat + 4 * b.patches.length;
    for (const v of [b.number, b.cls, b.bytes, b.segments.length, at + seg, b.entries.length, at + ent,
      b.patches.length, at + pat, b.addresses.length, at + adr]) u32(v);
    for (const [s, n, off] of b.segments) { u32(s); u16(n); u16(off); }
    for (const [w, o, off] of b.entries) { u32(w); u32(o); u32(off); }
    for (const [off, v] of b.patches) { u16(off); u16(v); }
    for (const [off, high, target] of b.addresses) { u16(off); u16(high); u32(target); }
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
// The records object a link with the capability places last (tooling/native.py links it last too).
function l2RecordsObject(data) {
  return {name: L2.records, owner: null, sections: [{index: 0, name: '', size: 0, alignment: 1, data: new Uint8Array()},
    {index: 1, name: '.data.l2_loader', group: 'data', type: 1, flags: 3, size: data.length, alignment: 4, data}],
  symbols: [{name: '', value: 0, size: 0, binding: 0, type: 0, section: 0},
    {name: L2.table, value: 0, size: data.length, binding: 1, type: 1, section: 1}], relocations: []};
}

// Whether a build runs the hot_code step and places its audio code (tooling/native.py hot_code_on): an
// extension selects the capability with its setting at 1.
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
    check(defined.has(table), 'No method table for ' + m.id);
    const [o, section, value] = defined.get(table);
    for (const offset of slots) {
      const slot = o.relocations.filter(r => r.section === section && r.offset === value + offset && r.type === 18);
      check(slot.length === 1, m.id + ': an audio slot is not a relocated word');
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

export function linkKit(kit, selection, layout = null, extensionIds = [], settings = {}) {
  const extensions = new Set(extensionSelection(kit, extensionIds));
  check(Array.isArray(selection) && selection.length > 0 && new Set(selection).size === selection.length &&
    selection.every(id => kit.machines.some(m => m.id === id)), 'Choose each machine once.');
  const numbers = assignNumbers(kit, selection, layout);
  const definitions = {...kit.definitions, ...numberSymbols(kit, selection, numbers)};
  // A switch (l2_loader) is on only at its setting 1 (tooling/extensions.py active_capabilities).
  const switched = chosenSettings(kit, {extensions: [...extensions]}, settings);
  for (const c of kit.switches ?? []) check(switched[c] === undefined || [0, 1].includes(switched[c]), 'Setting outside its range: ' + c);
  // l2_wide (the on-chip loader's range above stock's 256 KB of L2) is sdk.py build's only for now: a kit carries no
  // unit for it (docs/cpu-capabilities.md#l2_wide).
  check(switched.l2_wide !== 1, 'On-chip L2 above 256 KB is not in the builder yet: build with sdk.py, or set it to 0.');
  const selected = new Set(selection), limit = moduleBytes(kit.profile);
  // Heap voices (SDK 1.19) hold stock heap from boot; with a layout that shrinks that heap
  // further their headroom is unknown. That layout keeps them in module memory when the kit
  // carries the synth's units so built (memoryKit), as kits and machine packs exported with heap
  // synths do; a synth without them (one from an earlier pack) is refused (tooling/voice_heap.py).
  const heapSynths = kit.machines.filter(m => selected.has(m.id) && m.heapVoices && !kit.moduleVoices?.has(m.id));
  if (kit.experimental === true && heapSynths.length) {
    const error = new Error(`${heapSynths.map(m => m.title ?? m.name).join(', ')} keep their voices in the stock heap, which ` +
      'the experimental memory makes smaller: build with standard memory.');
    error.heapVoices = true;
    throw error;
  }
  const checkpoint = kit.extensions?.some(e => extensions.has(e.id) && e.actions?.includes('checkpoint'));
  const control = kit.machines.some(m => selected.has(m.id) &&
    (m.features ?? []).some(f => f === 'trackControl' || f === 'hidePages'));
  const services = activeServices(kit.profile, [...kit.machines.filter(m => selected.has(m.id)),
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
  // Sample Studio reads keys through the samples service (tooling.native.service_users).
  if (services.has('sample_studio') && !services.has('samples')) {
    const error = new Error('Sample Studio needs a sample engine or Drumline page 2 in the build.');
    error.needsSamples = true;  // a selection refused by design (tools/check_browser_kit.mjs expects it)
    throw error;
  }
  Object.assign(definitions, dataSymbols(kit.profile, services));
  // A unit capability's chosen value links its objects in place of the native build's, under the
  // same names and in the same place (tooling.native UNIT_SOURCES).
  const units = unitSettings(kit, [...extensions], settings);
  const replaced = new Map(Object.entries(units).flatMap(([c, value]) => kit.unitSources[c][String(value)].map(o => [o.name, o])));
  const objects = kit.objects.filter(o => !o.runtime && (o.extension === undefined || extensions.has(o.extension)) &&
    (!o.requiresService || services.has(o.requiresService)) && (!o.unlessService || !services.has(o.unlessService)) &&
    (o.owner === null ? !o.service || services.has(o.service) : selected.has(o.owner))).map(o => replaced.get(o.name) ?? o);
  // The selection's own object, its machines' records, after the kit's (tooling/native.py links it in
  // the same place): the SDK's machine tables and startup read it, so every SDK kit links it.
  if (objects.some(o => o.symbols.some(s => s.binding && !s.section && RECORDS_SYMBOLS.has(s.name)))) {
    const records = recordsObject(kit.machines.filter(m => selected.has(m.id)));
    objects.push({name:RECORDS_OBJECT, owner:null, elf:records, ...readObject(records)});
  }
  objects.push(...selectRuntime(objects, kit.objects.filter(o => o.runtime), definitions));
  // hot_code at 1: the code each block's audio runs first, as sdk.py build's placed link puts it.
  const hot = hotCodeOn(services, chosenSettings(kit, {extensions: [...extensions]}, settings))
    ? audioSections(objects, kit.machines.filter(m => selected.has(m.id))) : null;
  // A placed link's script names the audio code's objects, and GNU ld reads the script before the command line:
  // those objects come first in every later input order (every group's, not only .text), the rest after them in
  // their own order (tooling/native.py placed_script; tools/browser_link_reference.mjs).
  if (hot) {
    const named = o => o.sections.some(s => hot.has(s));
    objects.splice(0, objects.length, ...objects.filter(named), ...objects.filter(o => !named(o)));
  }
  const place = all => placeObjects(kit, all, definitions, extensions, services, limit, selected, hot);
  const done = linked => ({...linked, services, extensions: [...extensions], numbers, definitions,
    ...(Object.keys(units).length ? {units} : {}),
    ...(hot ? {codePlacement: {sections: hot.size, order: linked.objects.flatMap(o => o.sections.filter(s => hot.has(s))
      .map(s => [o.path ?? o.name, s.name]))}} : {})});
  if (!services.has('l2_loader')) return done(place(objects));
  // The on-chip loader (tooling/native.py l2_loader_step): a link with an empty records table, each selected
  // machine's blob from its plan and this link, then the same link with the records last.
  check(kit.l2 && typeof kit.l2 === 'object', 'This kit predates the on-chip loader. Export it again with this SDK.');
  const first = place([...objects, l2RecordsObject(l2RecordsData([], 0))]);
  const at = first.globals.get(L2.table), link = l2Link(kit, first.objects, first.placements, first.module, first.globals, first.aliases);
  const blobs = [], left = [];
  for (const m of kit.machines.filter(m => selected.has(m.id))) {
    const {plan, listed, reason: why} = l2Lookup(kit.l2, m.id);
    if (!plan) {
      // A machine the kit's export planned has a plan or a reason; one imported from a machine pack has neither,
      // and sdk.py build would serve it: refused, so the builder never makes an image sdk.py build would not.
      check(listed || !['synth', 'drum', 'sample', 'effect'].includes(m.kind),
        `On-chip L2 cannot place ${m.name ?? m.id}, added from a machine pack: turn On-chip L2 off, or build with sdk.py.`);
      if (why) left.push({owner: m.id, reason: why});
      continue;
    }
    const [record, reason] = l2Finalize(plan, kit.l2.verdicts ?? {}, link, L2.arenaEnd - L2.arenaStart);
    if (record) blobs.push(record); else left.push({owner: m.id, reason});
  }
  check(new Set(blobs.map(b => b.cls + ':' + b.number)).size === blobs.length, 'Two blobs for one machine number');
  const second = place([...objects, l2RecordsObject(l2RecordsData(blobs, at))]);
  check(second.globals.get(L2.table) === at && second.sizes.allocated <= 0x8d4bc354 - kit.profile.module_base,
    "These machines need more than the module memory left beside the on-chip loader's moved log ring (64 KiB)");
  return {...done(second), l2: {blobs, left, records: at}};
}

// One link of these objects (linkKit): their placement, symbols, module bytes and sizes.
function placeObjects(kit, objects, definitions, extensions, services, limit, selected, hot) {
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
      if (cursor > kit.profile.module_base + limit) {
        // One pool for every machine's code, data and state: say who uses it.
        const used = new Map();
        for (const x of objects) for (const y of x.sections) if (y.group) used.set(x.owner ?? 'sdk', (used.get(x.owner ?? 'sdk') || 0) + y.size);
        const shares = [...used].sort((a, b) => b[1] - a[1]).map(([owner, size]) => `${owner} ${(size / 1024).toFixed(1)} KiB`);
        // Voices the experimental memory keeps in module memory rather than the stock heap are among them.
        const moved = kit.machines.filter(m => selected.has(m.id) && kit.moduleVoices?.has(m.id));
        const voices = moved.length ? `, voices included: with the experimental memory, ${moved.map(m => m.name).join(', ')} ` +
          `${moved.length === 1 ? 'keeps its' : 'keep their'} voices here rather than in the stock heap` : '';
        const error = new Error(`These machines need more than the ${limit / 1024} KiB available: ${shares.join(', ')}${voices}`);
        error.capacity = true;  // callers can tell a selection that does not fit from other link errors
        throw error;
      }
    }
    if (group === 'data') initializedEnd = cursor;
  }
  const allocated = cursor - kit.profile.module_base, initialized = initializedEnd - kit.profile.module_base;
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
    for(const suffix of ['hooks', ...(e.motion ? ['motion'] : []), ...(processorOf(e) ? ['processor','panel','filter'].filter(suffix =>
      kit.objects.some(o => o.extension===e.id && o.symbols.some(s => s.section && s.binding===1 && s.name==='sdk_extension_'+e.id+'_'+suffix))) : [])]) {
      const symbol = 'sdk_extension_' + e.id + '_' + suffix;
      check(!globals.has(symbol) && globals.has('kit_absent'), 'Invalid absent-extension accessor');
      aliases.set(symbol, globals.get('kit_absent'));
    }
  }
  // Shared objects may import a service's entry points, which resolve to their
  // fallbacks while the selection does not use the service.
  for (const [service, fallbacks] of Object.entries(kit.serviceFallbacks ?? {})) if (!services.has(service)) {
    for (const [symbol, fallback] of Object.entries(fallbacks)) {
      check(!globals.has(symbol) && globals.has(fallback), 'Invalid service fallback');
      aliases.set(symbol, globals.get(fallback));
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
      const S = sym.section ? definedValue(o, sym) : globals.get(sym.name) ??
        (o.owner === null && o.extension === undefined ? aliases.get(sym.name) : undefined);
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
    sizes: {initialized, bss: cursor - bssStart, allocated, available: limit - allocated}};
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
// Capability settings a build writes: chosen values, else each selected extension's own.
function chosenSettings(kit, linked, settings) {
  const chosen = {};
  for (const e of (kit.extensions ?? []).filter(e => (linked.extensions ?? []).includes(e.id)))
    for (const [c, v] of Object.entries(e.settings ?? {})) chosen[c] ??= v.value;
  return {...chosen, ...settings};
}
export async function patchFirmware(kit, linked, stock, {profiling = true, settings = {}} = {}) {
  check(typeof profiling === 'boolean', 'Profiling must be a boolean');
  const values = chosenSettings(kit, linked, settings);
  // The module was linked with the same unit capability values (linkKit, unitSettings).
  check(JSON.stringify(unitSettings(kit, linked.extensions ?? [], settings)) === JSON.stringify(linked.units ?? {}),
    'The module was linked for other capability settings');
  const p = kit.profile;
  check(stock.length === p.stock_bytes && await sha256(stock) === p.stock_sha256,
    'Only OP–XY OS 1.2.1 is supported. Choose the OS file, os.ldr, copied from your OP–XY, not a .tfw update file.');
  const blocks = readLdr(stock), first = blocks[0], final = blocks.at(-1);
  check(blocks.length === p.stock_records && first.count === 0 && (first.code & 0xffff) === 0x5004 &&
    final.count === 0 && (final.code & 0xffff) === 0x8004, 'Unexpected stock loader layout');
  const low = p.module_base, high = low + p.reserved_bytes;
  const overlaps = blocks.filter(b => b.target < high && low < b.target + b.count);
  check(overlaps.length === 1 && overlaps[0].fill && overlaps[0].argument === 0 &&
    overlaps[0].target === p.heap_fill_base && overlaps[0].count === p.heap_fill_bytes &&
    overlaps[0].target <= low && overlaps[0].target + overlaps[0].count >= high,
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
    // A service's hooks, text edits (the MTP allowlist) and limit edits (long samples) apply only with it.
    check(edit.service === undefined || (['hook', 'text', 'limit'].includes(edit.kind) && Object.hasOwn(p.services ?? {}, edit.service)),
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
      check(['heap', 'table', 'limit', 'text'].includes(edit.kind), 'Unknown edit kind');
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
  const candidate = join([patched.subarray(0, at), header(4, low, linked.module.length, 0), linked.module, patched.subarray(at)]);
  candidate.set(header(0x5004, first.target, 0, candidate.length - 16));
  const result = readLdr(candidate);
  check(result.length === blocks.length + 1 && equal(candidate.subarray(-16), stock.subarray(-16)), 'Loader entry changed');
  const restored = join([candidate.subarray(0, at), candidate.subarray(at + 16 + linked.module.length)]);
  restored.set(stock.subarray(0, 16));
  for (const edit of p.patches) restored.set(unhex(edit.before), Number(edit.file_offset));
  check(equal(restored, stock), 'Unauthorized change outside reviewed OS edits');
  if (!hotCodeOn(linked.services, values)) return candidate;
  // hot_code at 1: the step sdk.py build runs on the assembled image (builder/hot_code.mjs), with the plan the
  // kit's collection supplied.
  check(kit.hotCode, 'This builder has no hot-code plan, so it cannot build hot_code at 1: choose 0.');
  const symbols = new Map([...linked.globals, ['__extensions_module_end', low + linked.sizes.allocated],
    ['__extensions_reserved_end', low + moduleBytes(p)]]);
  // What other active capabilities keep in the free tail at run time (tooling/native.py TAIL_CLAIMS).
  const claims = Object.entries(kit.tailClaims ?? {}).filter(([s]) => linked.services.has(s)).flatMap(([, r]) => r)
    .sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  return hotCodeStep(candidate, stock, kit.hotCode, p, applied, symbols, sha256Sync, {readLdr, header}, claims,
    linked.functions).image;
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
const presentMachines = (kit, payload) =>
  kit.machines.filter(m => holdsCode(kit.objects.filter(o => o.owner === m.id), payload)).map(m => m.id);
// Machines built from the same source can share code, so one of them in a module
// makes another look present when its largest code section lies within the
// first's code. The selections to try for the machines that look present: all of
// them, then without one lookalike, then without two, and so on, up to
// RECOVERABLE_ALTERNATIVES selections in all.
export const RECOVERABLE_ALTERNATIVES = 64;
export function presentSelections(kit, present) {
  const code = id => kit.objects.filter(o => o.owner === id);
  const text = id => join(code(id).flatMap(o => o.sections.filter(s => s.group === 'text').map(s => s.data)));
  const lookalikes = present.filter(id => present.some(other => other !== id && holdsCode(code(id), text(other))));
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
  // A switch is on exactly when its edits are (its hooks differ from stock's).
  for (const c of kit.switches ?? []) if (capabilityApplied(kit.profile, c, input)) found[c] = 1;
  for (const edit of kit.profile.patches.filter(e => e.choices && e.setting)) {
    if (!capabilityApplied(kit.profile, edit.service, input)) continue;
    const value = Object.entries(edit.choices).find(([, b]) => equal(siteBytes(input, edit), unhex(b)))?.[0];
    if (value !== undefined) found[edit.setting] = Number(value);
  }
  return found;
}
const UPDATE = 'Update your OP–XY to OS 1.2.1 with teenage engineering’s updater, then copy its OS file (os.ldr) again; a .tfw update file will not work.';
const UNSUPPORTED = 'Only OP–XY OS 1.2.1 is supported. This file is not OS 1.2.1 or an open-xy OS made from it. ' + UPDATE;
// A step capability's value a build of these extensions holds (hot_code: its setting, with the kit's plan), which
// no image site shows; recoverFirmware reports it beside the image's settings.
export function stepSettings(kit, extensionIds, settings = {}) {
  const carries = kit.hotCode && (kit.extensions ?? []).some(e => extensionIds.includes(e.id) && (e.capabilities ?? []).includes('hot_code'));
  return carries ? {hot_code: chosenSettings(kit, {extensions: extensionIds}, settings).hot_code ?? 0} : {};
}

export async function recoverFirmware(kit, input, layout = null) {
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
      input = unplace(input, kit.hotCode, p, {readLdr, header});
      stepped = true;
    }
  }
  const blocks = readLdr(input), first = blocks[0], module = blocks.at(-2), final = blocks.at(-1);
  check(blocks.length === p.stock_records + 1 && first.count === 0 &&
    (first.code & 0xffff) === 0x5004 && first.argument === input.length - 16 &&
    final.count === 0 && (final.code & 0xffff) === 0x8004 &&
    module.offset === p.stock_bytes - 16 && (module.code & 0xffff) === 4 &&
    module.argument === 0 && module.count > 0 && input.length === p.stock_bytes + 16 + module.count, UNSUPPORTED);
  const stock = join([input.subarray(0, module.offset), input.subarray(final.offset)]);
  stock.set(header(0x5004, first.target, 0, stock.length - 16));
  // Every released profile's edits are among these (tests/test_profile_parity.py).
  for (const edit of p.patches) stock.set(unhex(edit.before), Number(edit.file_offset));
  check(await sha256(stock) === p.stock_sha256,
    'Only OP–XY OS 1.2.1 is supported. This open-xy OS was not made from OS 1.2.1. ' + UPDATE);
  const payload = input.subarray(module.offset + 16, final.offset);
  // Each memory layout loads its module at its own base; the experimental larger
  // one is reported even when its selection cannot be rebuilt.
  // Its heap edits must write that layout's heap size, as patchFirmware does.
  const built = [kit, ...(offersExpandedMemory(p) ? [memoryKit(kit, true)] : [])]
    .find(k => k.profile.module_base === module.target && k.profile.patches.every(e => e.kind !== 'heap' ||
      equal(input.subarray(Number(e.file_offset), Number(e.file_offset) + e.length), unhex(e.after))));
  // The memory layout this OS used, when its module base and heap edits match one.
  const memory = built ? {memory: built === kit ? 'standard' : 'expanded'} : {};
  if (built && module.count <= moduleBytes(built.profile)) {
    // Reconstruct a selection's entire image; never trust the uploaded module
    // or infer ownership from its label. SDK builds retain timing; site builds
    // omit the per-voice bookkeeping. Accept only a complete reconstruction of
    // one mode, never mixed hooks.
    const settings = imageSettings(kit, input);
    // No image site shows a unit capability's value (fast_helpers): each of its values is tried,
    // and the one that rebuilds the image is reported with the image's settings.
    let found = null;
    const rebuilds = async (selected, extensions) => {
      // Nor a step capability's: hot_code is 1 when the step was undone above, else 0, wherever the kit offers it.
      const steps = stepSettings(built, extensions).hot_code === undefined ? {} : {hot_code: stepped ? 1 : 0};
      if (stepped && steps.hot_code === undefined) return false;
      for (const units of carriedUnits(built, extensions).reduce((all, c) => all.flatMap(chosen =>
        Object.keys(built.unitSources[c]).map(value => ({...chosen, [c]: Number(value)}))), [{}])) {
        // A selection that does not fit is not this build, so the exhaustive search
        // below goes on; any other link or patch error is a real defect and reported.
        // The link takes the image's switch settings too (l2_loader at 1 links its units and records).
        const chosen = {...settings, ...units, ...steps};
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
    // First the machines and extensions whose code the module holds, one link at
    // any kit size. Then every extension choice for a small collection, or the
    // present ones and none for a larger one, so links never grow exponentially.
    // The machines' code as the layout links it (memoryKit: a heap synth's units differ at 4 MiB).
    const present = presentMachines(built, payload), held = presentExtensions(kit, payload, input);
    const guess = sharedClaim((kit.extensions ?? []).filter(e => held.includes(e.id))) ? [] : held;
    const choices = (kit.extensions ?? []).length <= RECOVERABLE_EXTENSIONS ? extensionChoices(kit)
      : guess.length ? [guess, []] : [[]];
    // The guess first, then the other extension choices, each once.
    const tries = [guess, ...choices.filter(choice => choice.join() !== guess.join())];
    for (const selected of present.length ? presentSelections(built, present) : []) {
      for (const extensions of tries) {
        try {
          if (await rebuilds(selected, extensions)) return {stock, selected, extensions, ...memory, ...withSettings()};
        } catch {}  // a guess that cannot link is not this kit's build
      }
      // Yield between candidates, as the exhaustive search below does.
      await new Promise(resolve => setTimeout(resolve, 0));
    }
    // Small kits also try every selection: at most 1,023 deterministic links per
    // extension choice, each under a millisecond. Yield between candidates so file
    // changes and navigation remain responsive; the caller discards stale results.
    if (kit.machines.length <= RECOVERABLE_MACHINES) {
      for (let mask = 1; mask < 2 ** kit.machines.length; mask++) {
        const selected = kit.machines.filter((_, i) => mask & 2 ** i).map(m => m.id);
        for (const extensions of choices) {
          if (await rebuilds(selected, extensions)) return {stock, selected, extensions, ...memory, ...withSettings()};
        }
        await new Promise(resolve => setTimeout(resolve, 0));
      }
    }
  }
  // Another open-xy OS: an earlier release, other machines or another build.
  // Its stock OS is verified above; its machines and extensions are chosen again.
  return {stock, selected: null, earlier: true, ...memory};
}

export function presetPath(machine) {
  // An aux machine (no catalog entry) is never an instrument, so it has no instrument presets.
  if (machine.kind === 'effect' || machine.kind === 'player' || machine.catalog === '') return null;
  check(['synth', 'drum', 'sample'].includes(machine.kind) && /^[a-z][a-z0-9_]{0,14}$/.test(machine.id),
    'Invalid preset instrument');
  return `content/presets/${machine.id}/default.json`;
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
// lists a folder of any length, so this only bounds a kit's and a pack's size.
const MACHINE_PRESETS = 64;
export function presetFiles(machine) {
  // An aux machine's presets: the files the kit generated (tooling.adapters.aux_preset_files).
  if (machine.catalog === '') {
    const files = {};
    for (const [path, text] of Object.entries(machine.auxPresets ?? {})) {
      // The machine's own presets, and the init of a stock role it can replace (tooling.adapters.AUX_ROLES).
      const type = JSON.parse(text).type, folder = type === machine.id ? machine.id : ['cv'].includes(type) ? type : null;
      check(folder !== null && new RegExp(`^content/aux_presets/${folder}/[a-z0-9][a-z0-9 _-]{0,14}\\.json$`).test(path),
        'Invalid aux preset: ' + path);
      files[path] = JSON.parse(text);
    }
    return files;
  }
  const path = presetPath(machine);
  if (!path) return {};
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
  return machine.artwork ? mode : 'colorful';
}

export async function buildAssets(kit, selection, catalog, numbers, options = {}, extensionIds = []) {
  // Older extension-aware callers pass their selection as the fifth argument.
  if (Array.isArray(options)) { extensionIds = options; options = {}; }
  const {graphics = 'colorful', graphicsOverrides = {}} = options;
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
  const groups = {engine_types: listed.filter(m => ['synth', 'drum', 'sample'].includes(m.kind)),
    fx_types: listed.filter(m => m.kind === 'effect'), seq_types: listed.filter(m => m.kind === 'player')};
  const inserts = Object.entries(kit.profile.stock_catalog_inserts).sort((a, b) => b[1] - a[1]);
  check(inserts.map(([key]) => key).sort().join() === Object.keys(groups).sort().join(), 'Unexpected catalog insertion points');
  let extended = catalog;
  for (const [key, at] of inserts)
    extended = join([extended.subarray(0, at), utf8.encode(groups[key].map(m => catalogEntry(m, numbers)).join('')), extended.subarray(at)]);
  const text = decoder.decode(extended);
  const base = JSON.parse(decoder.decode(catalog)), expected = {...base};
  for (const [key, group] of Object.entries(groups))
    expected[key] = [...base[key], ...group.map(m => JSON.parse(catalogEntry(m, numbers).trim().replace(/^,/, '')))];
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
      owners[path] ??= 'Machine ' + machine.id;
    }
  // The device lists at most 64 aux presets, every aux machine's and the roles' inits together
  // (tooling.adapters.AUX_PRESETS).
  const auxPaths = Object.keys(files).filter(path => path.startsWith('content/aux_presets/'));
  check(auxPaths.length <= 64, `The chosen aux machines have ${auxPaths.length} presets together; the OP-XY lists 64. Choose fewer.`);
  const auxFolders = new Set(auxPaths.map(path => path.split('/')[2])).size;
  check(auxFolders <= 16, `The chosen aux machines have ${auxFolders} preset folders together; the OP-XY lists 16. Choose fewer.`);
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
        throw new Error('Could not prepare ' + m.id + ' graphics: ' + error.message + '. Keep this machine’s original design or use corrected artwork.');
      }
      owners['content/display/' + m.asset] = 'Machine ' + m.id;
    }
  }
  // Stock's own content is never replaced; the menu file is stock's, extended.
  for (const [path, owner] of Object.entries(owners)) checkStockContent(kit.profile, path, owner);
  return files;
}

export const MACHINE_PACK_LIMIT = 64 * 1024 ** 2;
export const MACHINE_PACK_FORMAT = 'opxy-machine-pack/2';
const packFile = 'machines.json';
const canonical = value => JSON.stringify(value, (_key, v) => v && typeof v === 'object' && !Array.isArray(v)
  ? Object.fromEntries(Object.keys(v).sort().map(key => [key, v[key]])) : v);
const sameValue = (a, b) => canonical(a) === canonical(b);
const objectRecord = o => Object.fromEntries(['name', 'owner', 'bytes', 'sha256', 'service', 'extension', 'runtime']
  .filter(key => o[key] !== undefined).map(key => [key, o[key]]));
const CRC_TABLE = Uint32Array.from({length:256}, (_, n) => {
  for (let i = 0; i < 8; i++) n = n >>> 1 ^ (n & 1 ? 0xedb88320 : 0);
  return n;
});
function crc32(bytes) {
  let c = 0xffffffff;
  for (const b of bytes) c = CRC_TABLE[(c ^ b) & 0xff] ^ c >>> 8;
  return (c ^ 0xffffffff) >>> 0;
}

// SDK packs contain exactly one stored JSON entry. Reject compressed, encrypted,
// multi-disk, ZIP64, duplicate/traversal entries and trailing data before parsing.
export function readMachinePack(bytes) { return readStoredJson(bytes, packFile); }
function readStoredJson(bytes, packFile) {
  check(bytes instanceof Uint8Array && bytes.length >= 124 && bytes.length <= MACHINE_PACK_LIMIT,
    'Choose an SDK machine ZIP: this file is empty, too small or larger than 64 MiB.');
  const d = view(bytes), u16 = at => d.getUint16(at, true), u32 = at => d.getUint32(at, true);
  const end = bytes.length - 22;
  check(u32(end) === 0x06054b50 && u16(end + 4) === 0 && u16(end + 6) === 0 &&
    u16(end + 8) === 1 && u16(end + 10) === 1 && u16(end + 20) === 0,
    'Expected an SDK machine pack with one manifest. Source and firmware ZIPs cannot be imported.');
  const central = u32(end + 16), directoryBytes = 46 + packFile.length;
  check(central >= 30 + packFile.length && central + directoryBytes === end && u32(end + 12) === directoryBytes,
    'Invalid machine ZIP directory');
  check(u32(central) === 0x02014b50 && u16(central + 8) === 0 && u16(central + 10) === 0 &&
    u16(central + 28) === packFile.length && u16(central + 30) === 0 && u16(central + 32) === 0 &&
    u16(central + 34) === 0 && u32(central + 42) === 0 &&
    decoder.decode(bytes.subarray(central + 46, end)) === packFile, 'Invalid machine ZIP entry');
  const start = 30 + packFile.length, size = u32(central + 24), crc = u32(central + 16);
  check(u32(0) === 0x04034b50 && u16(6) === 0 && u16(8) === 0 && u16(26) === packFile.length &&
    u16(28) === 0 && u32(14) === crc && u32(18) === size && u32(22) === size &&
    u32(central + 20) === size && start + size === central &&
    decoder.decode(bytes.subarray(30, start)) === packFile, 'Invalid machine ZIP header');
  const data = bytes.subarray(start, central);
  check(crc32(data) === crc, 'Machine ZIP is damaged');
  return JSON.parse(new TextDecoder('utf-8', {fatal:true}).decode(data), (key, value) => {
    check(!['__proto__', 'prototype', 'constructor'].includes(key), 'Invalid machine manifest key');
    return value;
  });
}

// Sealed machine packs (tooling/sealed_pack.py): one stored sealed.json entry holding a public
// listing and a machine pack's machines.zip bytes encrypted with AES-256-GCM. The key is
// HKDF-SHA-256 of the unlock file's SHA-256, with the listing's salt and the format as info; the
// listing is the cipher's additional data, so a changed listing fails as a wrong file does. The
// unlock file is read here and never leaves the browser. An ownership check, not DRM: whoever
// holds the unlock file can unlock, and the unlocked machines are in this browser's memory.
export const SEALED_PACK_FORMAT = 'opxy-sealed-pack/1';
const sealedFile = 'sealed.json';
// A listed pack's file, published beside the site (tooling.catalog.PACK_URL).
const LISTED_PACK_URL = /^packs\/[A-Za-z0-9][A-Za-z0-9._-]{0,99}\.zip$/;
const SEALED_KEYS = ['cipher', 'format', 'iv', 'machines', 'payload', 'title', 'unlock'];
// A listed machine's builder title (SDK 1.32), where it has one, is listed too.
const LISTED_KEYS = ['author', 'description', 'id', 'kind', 'name'], LISTED_TITLE = [...LISTED_KEYS, 'title'].sort();
// Listing text as tooling.sealed_pack.text allows it, in code points: printable, with no lone
// surrogate, so both sides' canonical JSON agree.
const listingText = (s, limit, empty = false) => typeof s === 'string' && (empty || s.length > 0) &&
  [...s].length <= limit && !/[\u0000-\u001f\u007f\ud800-\udfff]/u.test(s);
const base64Bytes = (s, fewest, most) => {
  if (typeof s !== 'string' || !/^(?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{2}==|[A-Za-z0-9+/]{3}=)?$/.test(s)) return null;
  const bytes = decode64(s);
  return bytes.length >= fewest && bytes.length <= most ? bytes : null;
};

// A machine ZIP as the importer reads it: a sealed pack ({sealed}) or a machine pack ({pack}).
export function readPackFile(bytes) {
  check(bytes instanceof Uint8Array && bytes.length >= 22, 'Choose an SDK machine ZIP: this file is empty, too small or larger than 64 MiB.');
  const end = bytes.length - 22, d = view(bytes);
  const central = d.getUint32(end, true) === 0x06054b50 ? d.getUint32(end + 16, true) : -1;
  const sealed = central >= 0 && central + 46 + sealedFile.length <= end && d.getUint16(central + 28, true) === sealedFile.length &&
    decoder.decode(bytes.subarray(central + 46, central + 46 + sealedFile.length)) === sealedFile;
  return sealed ? {sealed:readSealedPack(bytes)} : {pack:readMachinePack(bytes)};
}

export function readSealedPack(bytes) {
  const sealed = readStoredJson(bytes, sealedFile);
  check(sealed && typeof sealed === 'object' && !Array.isArray(sealed) && sealed.format === SEALED_PACK_FORMAT,
    'This sealed pack comes from a different Open-XY release. Ask its author for one exported with this release.');
  check(Object.keys(sealed).sort().join() === SEALED_KEYS.join() && sealed.cipher === 'AES-256-GCM' &&
    listingText(sealed.title, 80) && sealed.unlock && typeof sealed.unlock === 'object' &&
    Object.keys(sealed.unlock).sort().join() === 'kind,label,salt' && sealed.unlock.kind === 'file-sha256' &&
    listingText(sealed.unlock.label, 160) && base64Bytes(sealed.unlock.salt, 16, 64) &&
    base64Bytes(sealed.iv, 12, 12) && base64Bytes(sealed.payload, 17, MACHINE_PACK_LIMIT), 'Unsupported sealed machine pack');
  check(Array.isArray(sealed.machines) && sealed.machines.length > 0 && sealed.machines.length <= 64 &&
    sealed.machines.every(m => m && typeof m === 'object' && [LISTED_KEYS.join(), LISTED_TITLE.join()].includes(Object.keys(m).sort().join()) &&
      (m.title === undefined || listingText(m.title, 40)) && MACHINE_ID.test(m.id) && Object.hasOwn(PACK_CONTROLS, m.kind) && listingText(m.name, 80) &&
      listingText(m.author, 80, true) && listingText(m.description, 160, true)) &&
    new Set(sealed.machines.map(m => m.id)).size === sealed.machines.length, 'Invalid sealed machine listing');
  return sealed;
}

// The machines of sealed packs ({sealed}, as readPackFile reads them) the collection does not
// hold yet, as the machine list shows them, filtered as it is (browseMachines): locked, so never
// selectable. Once a pack is unlocked and imported, its machines are the collection's own.
export function lockedMachines(packs, machines, browsing = {}) {
  if (browsing.favoritesOnly) return [];
  const own = new Set(machines.map(m => m.id));
  return packs.flatMap(pack => browseMachines(pack.sealed.machines.filter(m => !own.has(m.id)),
    {...browsing, favorites:null}).map(({m}) => ({pack, m})));
}

// What the cipher authenticates: the listing's canonical JSON (tooling.sealed_pack.additional_data).
const sealedHeader = sealed => utf8.encode(canonical({format:sealed.format, title:sealed.title, machines:sealed.machines,
  unlock:sealed.unlock, cipher:sealed.cipher}));

// The pack key a file makes for a sealed pack: HKDF-SHA-256 of the file's SHA-256, with the
// listing's salt. Only these 32 bytes are ever kept (rememberSealedKey), never the file.
export async function sealedPackKey(sealed, file) {
  check(file instanceof Uint8Array && file.length > 0 && file.length <= MACHINE_PACK_LIMIT,
    'Choose the file that unlocks this pack: it is empty or larger than 64 MiB.');
  const subtle = globalThis.crypto.subtle;
  const ikm = await subtle.importKey('raw', await subtle.digest('SHA-256', file), 'HKDF', false, ['deriveBits']);
  return new Uint8Array(await subtle.deriveBits({name:'HKDF', hash:'SHA-256', salt:decode64(sealed.unlock.salt),
    info:utf8.encode(SEALED_PACK_FORMAT)}, ikm, 256));
}

// The machine pack a sealed pack holds, opened with its key, read as an imported machine ZIP is
// (readMachinePack), for importMachinePack. A wrong key, or changed bytes anywhere in the pack,
// fails the cipher's tag.
export async function openSealedPack(sealed, key) {
  check(key instanceof Uint8Array && key.length === 32, 'This file does not unlock the pack.');
  const subtle = globalThis.crypto.subtle;
  const aes = await subtle.importKey('raw', key, {name:'AES-GCM'}, false, ['decrypt']);
  let plain;
  try {
    plain = new Uint8Array(await subtle.decrypt({name:'AES-GCM', iv:decode64(sealed.iv), additionalData:sealedHeader(sealed),
      tagLength:128}, aes, decode64(sealed.payload)));
  } catch {
    throw new Error('This file does not unlock the pack.');
  }
  const pack = readMachinePack(plain);
  // The listing its author's exporter wrote from these machines.
  check(Array.isArray(pack.machines) && pack.machines.length === sealed.machines.length &&
    pack.machines.every((m, i) => ['id', 'name', 'kind', 'description', 'title'].every(key => m?.[key] === sealed.machines[i][key])),
    'This sealed pack’s listing does not match its machines.');
  return pack;
}

export async function unlockSealedPack(sealed, file) {
  return openSealedPack(sealed, await sealedPackKey(sealed, file));
}

// Unlocks kept in this browser: each unlocked pack's 32-byte key (never the unlock file or the
// unlocked pack), by the pack it was kept from (sealedPackId), with that pack's salt and label.
// A pack opens with its own key, or else with a key kept from another pack under the same salt
// and label, so a pack its author seals again with the same salt, label and file (for a new
// release) opens without the file; the caller then keeps the key for it too, once it imports.
// Only a pack's own key is ever dropped, when it fails that pack (damaged storage). `storage` is
// localStorage or null; any storage failure (an incognito window, blocked storage) only means
// the file is asked for again.
export const SEALED_KEYS_STORAGE = 'open-xy-sealed-pack-keys';
const sealedKeyId = sealed => sealed.unlock.salt + ' ' + sealed.unlock.label;
// One sealed pack, whole: its listing, IV and payload.
export const sealedPackId = async sealed => sha256(utf8.encode(canonical(sealed)));
function storedKeys(storage) {
  try {
    const keys = JSON.parse(storage?.getItem(SEALED_KEYS_STORAGE) ?? '{}');
    return keys && typeof keys === 'object' && !Array.isArray(keys) ? keys : {};
  } catch { return {}; }
}
function storeKeys(storage, keys) {
  try {
    if (!storage) return false;
    if (Object.keys(keys).length) storage.setItem(SEALED_KEYS_STORAGE, JSON.stringify(keys));
    else storage.removeItem(SEALED_KEYS_STORAGE);
    return true;
  } catch { return false; }
}
const validKept = (id, kept) => /^[a-f0-9]{64}$/.test(id) && kept && typeof kept === 'object' &&
  typeof kept.key === 'string' && /^[A-Za-z0-9+/]{43}=$/.test(kept.key) && typeof kept.unlock === 'string';
// Keeps this pack's key (`pack` its sealedPackId), beside the keys of every other pack. It reads
// and writes storage at once, with nothing awaited between, so it never writes back a key that
// was forgotten meanwhile.
export function rememberSealedKey(storage, sealed, key, pack) {
  check(/^[a-f0-9]{64}$/.test(pack), 'Invalid sealed pack');
  return storeKeys(storage, {...storedKeys(storage),
    [pack]:{key:btoa(String.fromCharCode(...key)), unlock:sealedKeyId(sealed)}});
}
// Whether any kept key may open this pack: its own, or one under its salt and label.
export function hasSealedKey(storage, sealed) {
  return Object.values(storedKeys(storage)).some(kept => kept?.unlock === sealedKeyId(sealed));
}
// Whether this browser keeps the key of this very pack (its sealedPackId).
export function keptSealedKey(storage, pack) {
  return Object.hasOwn(storedKeys(storage), pack);
}
// Forgets this pack's key (its sealedPackId) only: other packs' keys stay.
export function forgetSealedKey(storage, pack) {
  const keys = storedKeys(storage);
  delete keys[pack];
  return storeKeys(storage, keys);
}
// The unlocks this browser keeps for packs other than these (their sealedPackIds): packs the site
// no longer lists, or ZIPs imported on an earlier visit. Forgetting them keeps these packs' keys.
export function otherSealedKeys(storage, packs) {
  return Object.keys(storedKeys(storage)).filter(id => !packs.includes(id)).length;
}
export function forgetOtherSealedKeys(storage, packs) {
  return storeKeys(storage, Object.fromEntries(Object.entries(storedKeys(storage)).filter(([id]) => packs.includes(id))));
}
// {pack, key}: the machine pack a kept key opens and that key, or null (`id` the pack's
// sealedPackId, computed when not given). It never keeps a key: the caller keeps it for this pack
// (rememberSealedKey) once the pack imports. This pack's own key, failing it, is forgotten
// (forgetSealedKey reads and writes storage at once), so the pack shows locked; others' keys are
// only tried.
export async function reopenSealedPack(storage, sealed, id = null) {
  id ??= await sealedPackId(sealed);
  const keys = storedKeys(storage), unlock = sealedKeyId(sealed);
  const candidates = [[id, keys[id]], ...Object.entries(keys).filter(([other, kept]) => other !== id && kept?.unlock === unlock)]
    .filter(([, kept]) => kept !== undefined);
  for (const [candidate, kept] of candidates) {
    try {
      check(validKept(candidate, kept) && kept.unlock === unlock, 'This file does not unlock the pack.');
      const key = decode64(kept.key);
      return {pack:await openSealedPack(sealed, key), key};
    } catch {
      if (candidate === id) forgetSealedKey(storage, id);
    }
  }
  return null;
}

// Machine packs imported together, as one (importMachinePack): each must come from the same
// release and SDK revision, and their machines, objects and builds are joined in this order. One
// pack is returned as it is, for importMachinePack's own checks. Joined, the packs' builds would
// hide a pack built otherwise than the site: with `base`, the site's kit as exported, the packs'
// format, release, SDK revision, definitions and fixed numbers are checked against the site's first
// (with importMachinePack's messages), then the site's build record, then each pack's hot code
// (checkHotCode). The profile hash, the site's variants and the machine-count limit are checked
// later, by importMachinePack on the joined pack. Without `base`, packs built differently are
// refused together.
export function combineMachinePacks(packs, base = null) {
  check(Array.isArray(packs) && packs.length > 0, 'Invalid machine packs');
  if (packs.length === 1) return packs[0];
  const [first] = packs, same = ['format', 'version', 'sdk', 'profileSha256', 'definitions', 'fixed'];
  check(packs.every(p => p && typeof p === 'object' && same.every(key => sameValue(p[key], first[key])) &&
    validBuild(p.build) && Array.isArray(p.machines) && Array.isArray(p.objects) && typeof p.notices === 'string'),
    'These machine packs target different Open-XY releases or SDK revisions. Ask their authors for matching packs.');
  if (base) {
    check(first.format === MACHINE_PACK_FORMAT, 'This pack comes from a different Open-XY release. Ask its author for one ' +
      'exported with this release.');
    check(first.version === base.version && typeof base.sdk === 'string' && first.sdk === base.sdk &&
      sameValue(first.definitions, base.definitions) && sameValue(first.fixed, base.fixed),
      'This pack targets a different Open-XY release or SDK revision. Ask its author for a matching pack.');
    check(validBuild(base.build), 'This site predates machine packs of every kind. Export its kit again.');
    for (const p of packs) {
      check(p.machines.length > 0 && typeof p.machines[0]?.id === 'string' && MACHINE_ID.test(p.machines[0].id),
        'Invalid custom machines');
      checkHotCode(base, p.build, p.machines[0].id);
    }
  }
  check(packs.every(p => p.build.defines.includes(HOT_CODE_DEFINE) === first.build.defines.includes(HOT_CODE_DEFINE)),
    'These machine packs were exported from collections that differ in hot code. Ask their authors for matching packs.');
  const union = key => [...new Set(packs.flatMap(p => p.build[key]))];
  // Anything else a pack carries for its machines (such as on-chip loader plans, pack.l2, by machine ID
  // and object name) is joined, never dropped: lists are concatenated, and maps merged one level down.
  // importMachinePack checks the joined pack as it checks one.
  const joined = new Set([...same, 'build', 'machines', 'objects', 'notices']), extra = {};
  const map = v => Boolean(v) && typeof v === 'object' && !Array.isArray(v);
  const join = values => values.every(Array.isArray) ? values.flat() : values.every(map)
    ? Object.fromEntries([...new Set(values.flatMap(Object.keys))].map(key => {
      const parts = values.filter(v => Object.hasOwn(v, key)).map(v => v[key]);
      return [key, parts.every(map) ? Object.assign({}, ...parts) : parts.every(Array.isArray) ? parts.flat() : parts.at(-1)];
    })) : values.at(-1);
  for (const key of new Set(packs.flatMap(p => Object.keys(p)))) if (!joined.has(key))
    extra[key] = join(packs.filter(p => Object.hasOwn(p, key)).map(p => p[key]));
  return {...Object.fromEntries(same.map(key => [key, first[key]])),
    build:{services:union('services'), defines:union('defines'), headers:union('headers')},
    machines:packs.flatMap(p => p.machines), objects:packs.flatMap(p => p.objects),
    notices:packs.map(p => p.notices).join('\n\n'), ...extra};
}

// The keys tooling.browser_kit.machine_entry writes for a custom machine of any kind;
// anything else (a catalog source, keywords) is refused.
// Names a machine may not take (tooling.definitions.STOCK_TYPES and RESERVED_PREFIXES).
const STOCK_TYPES = ['sampler', 'drum', 'drumline', 'organ', 'epiano', 'prism', 'hardsync', 'dissolve', 'axis',
  'wavetable', 'simple', 'midi', 'multisampler', 'delay', 'reverb', 'chorus', 'phaser', 'dist', 'lofi', 'arpeggio',
  'hold', 'maestro'];
const RESERVED_PREFIXES = ['extensions', 'sdk', 'kit', 'stock', 'local'];
// Imported artwork as tooling.svg_safety accepts the SDK's authored SVG, read token by token:
// comments, CDATA and text are inert; every tag is one of its drawing elements, with no event,
// style or link attribute and no url() paint in a value (as the XML parser decodes it). A
// processing instruction, declaration or anything unparsed ends the scan and is refused.
const ARTWORK_ELEMENTS = new Set(['svg', 'g', 'rect', 'circle', 'ellipse', 'line', 'polyline', 'polygon', 'path', 'text']);
// A reference beyond Unicode is not XML: it is refused.
const codePoint = n => n <= 0x10ffff ? String.fromCodePoint(n) : '\\';
const xmlValue = value => value.replace(/&#x([0-9a-f]+);/gi, (_, n) => codePoint(parseInt(n, 16)))
  .replace(/&#(\d+);/g, (_, n) => codePoint(Number(n)))
  .replace(/&(lt|gt|quot|apos|amp);/g, (_, n) => ({lt:'<', gt:'>', quot:'"', apos:"'", amp:'&'})[n]);
// A machine's artwork and grayscale variant, as every path bounds them (tooling.svg_safety.ARTWORK_LIMIT).
const ARTWORK_LIMIT = 128 * 1024;
function safeArtwork(text) {
  if (typeof text !== 'string' || text.length > ARTWORK_LIMIT) return false;
  const tokens = /<!--[\s\S]*?-->|<!\[CDATA\[[\s\S]*?\]\]>|<(\/?)([A-Za-z][\w:.-]*)((?:\s+[^\s=/>]+\s*=\s*(?:"[^"]*"|'[^']*'))*)\s*\/?>|[^<]+/y;
  const attributes = /\s+([^\s=/>]+)\s*=\s*("[^"]*"|'[^']*')/g;
  let at = 0, token;
  while (at < text.length) {
    tokens.lastIndex = at;
    if (!(token = tokens.exec(text))) return false;
    at = tokens.lastIndex;
    if (token[2] === undefined) continue;
    if (!ARTWORK_ELEMENTS.has(token[2])) return false;
    for (const [, name, quoted] of token[3].matchAll(attributes)) {
      const value = xmlValue(quoted.slice(1, -1));
      if (/^on/i.test(name) || name.toLowerCase() === 'style' || /href/i.test(name) || /url\s*\(|\\/i.test(value))
        return false;
    }
  }
  return true;
}
const PACK_MACHINE_KEYS = new Set(['id', 'name', 'kind', 'prefix', 'description', 'identity', 'controls', 'positions',
  'pages', 'catalog', 'origin', 'features', 'build', 'presetDefaults', 'presets', 'auxPresets', 'icon', 'artwork',
  'grayscaleArtwork', 'asset', 'fullCanvas', 'preview', 'shiftRow', 'heapVoices', 'hotFunctions', 'title']);
// Each kind's fewest controls (tooling.definitions.CONTROLS; at most 8) and whether a slot may
// be absent, at no position (a synth's or a note player's).
const PACK_CONTROLS = {synth:[4, true], drum:[8, false], sample:[1, false], effect:[1, false], player:[4, true]};
// The defines a machine may add to its build's SDK units, by kind (tooling.native.machine_build:
// sdk_unit_defines), and the header-tied units any machine's own C++ may include (SHARED_HEADERS).
const PACK_DEFINES = {drum:['-DOPXY_KIT_CONTROLS=1', '-DOPXY_MODEL_EDIT=1']};
const PACK_HEADERS = ['control_interaction', 'sample_kernel'];
// The stock roles an aux machine may take over, by their preset folders (tooling.adapters.AUX_ROLES):
// only track 12's, so the importer counts aux takeovers and presets over every aux machine.
const AUX_ROLES = ['cv'];
// The features each kind may declare (tooling.native.service_users less its kind): never a
// capability, an extension's or another kind's.
const PACK_FEATURES = {synth:['trackControl', 'auxTrack', 'hidePages', 'synthShift', 'trackStage', 'audioTransport',
  'deviceIdentity'], drum:['hidePages', 'padMix', 'playedPad', 'kitControls', 'ampEnvelope', 'deviceIdentity'],
  sample:['deviceIdentity'], effect:['audioTransport', 'deviceIdentity'], player:['trackInstrument', 'deviceIdentity']};
// A drum kit's preview (tooling.browser_kit.kit_preview): its models (2..64, tooling.definitions)
// and their groups, as the builder's audition and snapshots read them.
function packKitPreview(kit, features) {
  const flag = key => kit[key] === undefined || kit[key] === true;
  return Boolean(kit) && typeof kit === 'object' && !Array.isArray(kit) &&
    Object.keys(kit).every(key => ['models', 'padMix', 'padVolume', 'padRandom', 'selectedKey', 'groups'].includes(key)) &&
    Number.isInteger(kit.models) && kit.models >= 2 && kit.models <= 64 &&
    kit.padMix === features.includes('padMix') && ['padVolume', 'padRandom', 'selectedKey'].every(flag) &&
    (!(kit.padVolume || kit.padRandom) || features.includes('kitControls')) &&
    (kit.groups === undefined || Array.isArray(kit.groups) && kit.groups.length >= 2 && kit.groups.length <= 16 &&
      kit.groups.every(g => g && typeof g === 'object' && Object.keys(g).sort().join() === 'count,label' &&
        typeof g.label === 'string' && /^[A-Za-z0-9][A-Za-z0-9 -]{0,7}$/.test(g.label) &&
        Number.isInteger(g.count) && g.count >= 1) &&
      kit.groups.reduce((n, g) => n + g.count, 0) === kit.models);
}
// An aux machine's presets (tooling.adapters.aux_preset_files): its own, each with its eight
// controls, and the init of the stock role it takes over (AUX_ROLES: cv), without controls.
function packAuxPresets(m) {
  const files = m.auxPresets;
  if (!(files && typeof files === 'object' && !Array.isArray(files) && Object.keys(files).length <= 64)) return false;
  return Object.hasOwn(files, 'content/aux_presets/cv/init.json') && Object.entries(files).every(([path, text]) => {
    if (typeof text !== 'string' || text.length >= 2048) return false;  // aux_tracks.cpp kPresetBytes
    let preset = null;
    try { preset = JSON.parse(text); } catch { return false; }
    if (!(preset && typeof preset === 'object' && !Array.isArray(preset))) return false;
    const role = preset.type === 'cv';
    return Object.keys(preset).sort().join() === (role ? 'platform,type,version' : 'params,platform,type,version') &&
      preset.platform === 'OP-XY' && preset.version === 1 && (role ? path === 'content/aux_presets/cv/init.json' :
        preset.type === m.id && path.startsWith(`content/aux_presets/${m.id}/`) &&
        /^[a-z0-9][a-z0-9 _-]{0,14}\.json$/.test(path.slice(`content/aux_presets/${m.id}/`.length)) &&
        Array.isArray(preset.params) && preset.params.length === 8 &&
        preset.params.every(n => Number.isInteger(n) && n >= 0 && n <= 32767));
  });
}
function checkPackMachine(m, fixed = {}) {
  check(m && typeof m === 'object' && Object.keys(m).every(key => PACK_MACHINE_KEYS.has(key)),
    'Invalid custom machine metadata');
  // An ID as layouts and presets hold it (MACHINE_ID), which is also its symbol prefix
  // (tooling.machines), and a description as machine.json holds it.
  check(m && typeof m.id === 'string' && MACHINE_ID.test(m.id) && !Object.hasOwn(Object.prototype, m.id) &&
    // Fixed numbers belong to Open-XY's own machines, even one this site does not carry.
    !Object.hasOwn(fixed, m.id) &&
    !STOCK_TYPES.includes(m.id) && !RESERVED_PREFIXES.some(p => m.id === p || m.id.startsWith(p + '_')) &&
    m.prefix === m.id && typeof m.kind === 'string' && Object.hasOwn(PACK_CONTROLS, m.kind) &&
    m.origin === 'personal' && m.source === undefined && m.cpu === undefined &&
    typeof m.name === 'string' && m.name.length > 0 && m.name.length <= 80 &&
    (m.title === undefined || typeof m.title === 'string' && m.title.length > 0 && [...m.title].length <= 40) &&
    typeof m.description === 'string' && [...m.description].length <= 160,
    'Invalid custom machine metadata');
  const [fewest, absent] = PACK_CONTROLS[m.kind];
  check(Array.isArray(m.controls) && m.controls.length >= fewest && m.controls.length <= 8 &&
    m.controls.every(c => typeof c === 'string' && c.length <= 80) &&
    Array.isArray(m.positions) && m.positions.length === m.controls.length &&
    m.positions.every(p => absent && p === null || Number.isInteger(p) && p >= 0 && p <= 3) &&
    typeof m.pages === 'boolean',
    'Invalid custom machine controls');
  check(m.icon === undefined || typeof m.icon === 'string' && m.icon.length <= 4096 &&
    /^[MmZzLlHhVvCcSsQqTtAa0-9eE+.,\s-]*$/.test(m.icon), 'Invalid machine icon');
  // The services it uses beyond its kind's (activeServices): only the features its kind
  // declares (tooling.native.service_users), an aux track only with track control and an amp
  // envelope only with the kit controls it is one of.
  check(m.features === undefined || Array.isArray(m.features) && m.features.length > 0 &&
    new Set(m.features).size === m.features.length && m.features.every(f => PACK_FEATURES[m.kind].includes(f)) &&
    (!m.features.includes('auxTrack') || m.features.includes('trackControl')) &&
    (!m.features.includes('ampEnvelope') || m.features.includes('kitControls')),
    'Invalid machine features');
  const features = m.features ?? [];
  // An aux machine (tooling.adapters.catalog_entry) has no menu entry: it is chosen on its aux
  // track, and its presets are that track's (packAuxPresets), never an instrument's.
  const aux = features.includes('auxTrack');
  check(aux ? m.catalog === '' && m.presets === undefined && !AUX_ROLES.includes(m.id) && packAuxPresets(m) :
    m.auxPresets === undefined, 'Invalid aux machine');
  check(typeof m.catalog === 'string' && m.catalog.length < 4096 && (aux || m.catalog.trim().startsWith(',')),
    'Invalid machine menu');
  if (!aux) {
    let entry = null;
    try { entry = JSON.parse(m.catalog.trim().slice(1)); } catch { /* refused below */ }
    check(entry && typeof entry === 'object' && !Array.isArray(entry) &&
      entry.type === m.id && Array.isArray(entry.default_params) && entry.default_params.length === 8 &&
      entry.default_params.every(n => Number.isInteger(n) && n >= 0 && n <= 32767) &&
      Object.keys(entry).every(key => ['type', 'id', 'default_params'].includes(key)) &&
      // An effect's or a player's entry carries its number (catalogEntry); an instrument's has none.
      (['effect', 'player'].includes(m.kind) ? Number.isInteger(entry.id) : !Object.hasOwn(entry, 'id')),
      'Invalid machine menu');
  }
  // Presets are an instrument's (presetPath): an effect or a note player has none.
  check(m.presets === undefined || ['synth', 'drum', 'sample'].includes(m.kind), 'Invalid machine presets');
  presetFiles(m);
  // Checked whatever its kind, though only an instrument's init preset reads it.
  checkPresetDefaults(m.presetDefaults);
  check(m.artwork === undefined || safeArtwork(m.artwork) && m.asset === m.id + '.svg' &&
    (m.grayscaleArtwork === undefined || safeArtwork(m.grayscaleArtwork)), 'Invalid machine artwork');
  check(m.kind !== 'synth' || typeof m.artwork === 'string', 'Missing synth artwork');
  // A synth's, a drum kit's or a drawing note player's preview (tooling.browser_kit.machine_entry,
  // tooling.preview.previewed): a kit's with its models, a player's marked as one (its page, silent,
  // with its own artwork), a synth's Shift row's eight words only with that row.
  const word = n => Number.isInteger(n) && n >= 0 && n <= 0x7fffffff;
  check(m.preview === undefined || m.preview && typeof m.preview === 'object' && ['synth', 'drum', 'player'].includes(m.kind) &&
    Object.keys(m.preview).every(key => ['wasm', 'sha256', 'graphics', 'defaults', 'shift', 'kit', 'player'].includes(key)) &&
    (m.kind === 'player' ? m.preview.player === true && typeof m.artwork === 'string' : m.preview.player === undefined) &&
    typeof m.preview.wasm === 'string' &&
    m.preview.wasm.length <= 16 * 1024 ** 2 && /^[a-f0-9]{64}$/.test(m.preview.sha256) &&
    Array.isArray(m.preview.defaults) && m.preview.defaults.length === m.controls.length && m.preview.defaults.every(word) &&
    (m.preview.shift === undefined || m.shiftRow === true && Array.isArray(m.preview.shift) &&
      m.preview.shift.length === 8 && m.preview.shift.every(word)) &&
    (m.kind === 'drum' ? packKitPreview(m.preview.kit, features) : m.preview.kit === undefined), 'Invalid machine preview');
  // A Shift row is declared both ways (machine_entry): its feature and its presets' row.
  check((m.shiftRow === undefined || m.shiftRow === true && m.kind === 'synth') &&
    features.includes('synthShift') === (m.shiftRow === true), 'Invalid machine Shift row');
  check(m.fullCanvas === undefined || m.fullCanvas === 1, 'Invalid full canvas flag');
  check(m.grayscaleArtwork === undefined || typeof m.artwork === 'string', 'Invalid machine artwork');
  check(m.heapVoices === undefined || m.kind === 'synth' && Number.isInteger(m.heapVoices) && m.heapVoices > 0,
    'Invalid machine heap voices');
  check(m.hotFunctions === undefined || m.hotFunctions === true, 'Invalid machine hot functions');
  // What it adds to its build's SDK objects beyond its services (tooling.native.machine_build):
  // only its kind's defines, the kit controls' exactly with that feature, and shared headers.
  const build = m.build ?? {defines:[], headers:[]};
  check(Boolean(build) && typeof build === 'object' && !Array.isArray(build) &&
    Object.keys(build).sort().join() === 'defines,headers' && Array.isArray(build.defines) && Array.isArray(build.headers) &&
    new Set(build.defines).size === build.defines.length && new Set(build.headers).size === build.headers.length &&
    build.defines.every(d => (PACK_DEFINES[m.kind] ?? []).includes(d)) && build.headers.every(h => PACK_HEADERS.includes(h)) &&
    build.defines.includes('-DOPXY_KIT_CONTROLS=1') === features.includes('kitControls') &&
    (m.build === undefined || build.defines.length + build.headers.length > 0), 'Invalid machine build');
}
// What shaped a kit's or a pack's objects (tooling.native.shared_build).
function validBuild(build) {
  const names = list => Array.isArray(list) && list.length <= 64 && list.every(v => typeof v === 'string');
  return Boolean(build) && typeof build === 'object' && !Array.isArray(build) &&
    Object.keys(build).sort().join() === 'defines,headers,services' &&
    names(build.services) && names(build.defines) && names(build.headers);
}
// The define every SDK unit of a collection offering hot_code compiles with (tooling.native.HOT_CODE_DEFINE).
const HOT_CODE_DEFINE = '-DOPXY_HOT_CODE=1';
// Every machine compiles its own C++ units one section per function exactly when its build offers hot_code
// (tooling.native.hot_code_offered, HOT_CODE_DEFINE in the build's defines), whether or not it lists hot
// functions: a native build of this site's collection with a pack's machine (`id`) compiles them as the site's
// build does, which the pack's (`build`) must match.
function checkHotCode(base, build, id) {
  const packHot = build.defines.includes(HOT_CODE_DEFINE), siteHot = base.build.defines.includes(HOT_CODE_DEFINE);
  check(packHot === siteHot,
    `${id} comes from a pack exported from a collection that ` +
    (packHot ? 'offers' : 'does not offer') + ' hot code, which this site ' + (siteHot ? 'offers' : 'does not') +
    '. Ask its author for a pack exported from a collection that ' + (siteHot ? 'offers' : 'does not offer') +
    ' hot code too.');
}
// The SDK unit defines in the order a build gives them (tooling.native.DEFINE_ORDER).
const DEFINE_ORDER = ['-DOPXY_KIT_CONTROLS=1', '-DOPXY_MODEL_EDIT=1', '-DOPXY_MASTER_SHARED=1', HOT_CODE_DEFINE];
// The defines a kit's variants may carry (tooling.native.VARIANT_DEFINES); the master bus's comes
// from the site's extensions alone.
const VARIANT_DEFINES = ['-DOPXY_KIT_CONTROLS=1', '-DOPXY_MODEL_EDIT=1'];
const NO_VARIANTS = {services:[], defines:[], headers:[]};
// What a site kit's variants may add besides those defines (tooling.native.VARIANT_SERVICES and
// HEADER_SHAPES): services whose units they carry, each with the service a site must link for its
// kit to carry it (null: any site lacking it carries it), and headers that reshape their units.
const VARIANT_SERVICES = {amp_envelope:'drums', kit_controls:'drums', played_pad:'drums', track_instrument:'players',
  telemetry:null, audio_tick:null, track_stage:null, track_call:null, device_identity:null, parameter_receive:null};
const VARIANT_HEADERS = ['control_interaction'];
// What a site's SDK objects must have been built with for pack machines (tooling.machine_pack.variant_build):
// a native build of the site's collection with them links exactly what the site then links.
// `site` is its kit's build record (tooling.native.shared_build), `carried` what the site's variants
// can add (kit.variants.build, tooling.native.carried_variants) and `machines` each pack machine's
// services, defines and header-tied units. A machine may add only what the site has or carries; its
// own objects are the same in any build (tooling.native.own_unit_defines). {target}: the site's
// build with everything the machines add (the site's own when they add nothing), or
// {refused: [machine index, 'service' | 'define' | 'header', what]}.
export function variantBuild(site, carried, machines) {
  const services = new Set(site.services), defines = new Set(site.defines), headers = new Set(site.headers);
  for (const [index, m] of machines.entries()) {
    for (const [what, list, built, extra] of [['service', m.services, site.services, carried.services],
      ['define', m.defines, site.defines, carried.defines], ['header', m.headers, site.headers, carried.headers]]) {
      const missing = list.find(x => !built.includes(x) && !extra.includes(x));
      if (missing !== undefined) return {refused:[index, what, missing]};
    }
    m.services.forEach(x => services.add(x)); m.defines.forEach(x => defines.add(x)); m.headers.forEach(x => headers.add(x));
  }
  const added = services.size > new Set(site.services).size || defines.size > new Set(site.defines).size ||
    headers.size > new Set(site.headers).size;
  return {target:!added ? site : {services:[...services].sort(), defines:DEFINE_ORDER.filter(d => defines.has(d)),
    headers:PACK_HEADERS.filter(h => headers.has(h))}};
}
// What each service a site kit's variants add brings to its fallbacks: {service: {service it
// falls back from: {entry point: fallback}}}. A kit exported before a carried service could
// bring another's kept only the service's own, flat ({service: {entry point: fallback}}); that
// is the same as the service's own under its name, so such a kit opens and imports as it did.
function variantFallbacks(v) {
  const flat = added => Boolean(added) && typeof added === 'object' && !Array.isArray(added) &&
    Object.keys(added).length > 0 && Object.values(added).every(x => typeof x === 'string');
  return Object.fromEntries(Object.entries(v.serviceFallbacks).map(([service, added]) =>
    [service, flat(added) ? {[service]:added} : added]));
}
// A site kit's variants (tooling.browser_kit.kit_variants): what they can add, none of it the site's
// and each something a pack machine may add (checkPackMachine); the link order of every SDK object
// a build may link, the site's own in their order; the units each header-tied unit reshapes; the
// fallbacks of the services they add; and their objects, each a kit SDK object's or a unit of a
// service they add, rebuilt for each build listed, or an arithmetic runtime member.
function validVariants(kit) {
  const v = kit.variants, site = kit.build;
  const names = list => Array.isArray(list) && list.length <= 256 && new Set(list).size === list.length &&
    list.every(x => typeof x === 'string');
  const plain = x => Boolean(x) && typeof x === 'object' && !Array.isArray(x);
  if (!(plain(v) && Object.keys(v).sort().join() === 'build,objects,order,serviceFallbacks,shapes' && site !== undefined &&
    plain(v.build) && Object.keys(v.build).sort().join() === 'defines,headers,services' &&
    ['services', 'defines', 'headers'].every(key => names(v.build[key]) && v.build[key].every(x => !site[key].includes(x))) &&
    v.build.services.every(x => Object.hasOwn(VARIANT_SERVICES, x) && Object.hasOwn(kit.profile.services ?? {}, x)) &&
    v.build.defines.every(x => VARIANT_DEFINES.includes(x)) && v.build.headers.every(x => VARIANT_HEADERS.includes(x)) &&
    // Each service they add comes with a unit of its own, or only hooks whose handlers a service
    // they add defines (the profile hook's symbols, hookSymbol).
    v.build.services.every(x => v.objects?.some?.(o => o?.service === x) ||
      (kit.profile.patches ?? []).some(e => e.service === x) && (kit.profile.patches ?? []).every(e => e.service !== x ||
        e.kind === 'hook' && Object.keys(e.symbols ?? {}).some(s => s !== x && v.build.services.includes(s)))) &&
    names(v.order) && plain(v.shapes) && Object.entries(v.shapes).every(([h, units]) => VARIANT_HEADERS.includes(h) &&
      names(units) && units.every(name => v.order.includes(name))) &&
    // What each service they add brings to the kit's fallbacks (tooling.native.carried_fallbacks).
    plain(v.serviceFallbacks) && Object.entries(variantFallbacks(v)).every(([service, added]) =>
      v.build.services.includes(service) && plain(added) && Object.entries(added).every(([absent, fallbacks]) =>
        Object.hasOwn(kit.profile.services ?? {}, absent) && plain(fallbacks) &&
        Object.entries(fallbacks).every(pair => pair.every(x => typeof x === 'string' && x.length > 0)))) &&
    Array.isArray(v.objects) && v.objects.length <= 4096)) return false;
  // The on-chip loader's units (a switch's, linked only at its setting 1) are not in the variants' order.
  const shared = kit.objects.filter(o => o.owner === null && !o.runtime && o.service !== 'l2_loader').map(o => o.name);
  if (!sameValue(v.order.filter(name => shared.includes(name)), shared)) return false;
  const keys = new Set();
  const unitSources = new Set(Object.values(kit.unitSources ?? {}).flatMap(values => Object.values(values).flat().map(o => o.name)));
  const within = (list, built, extra) => names(list) && built.every(x => list.includes(x)) &&
    list.every(x => built.includes(x) || extra.includes(x));
  return v.objects.every(o => {
    if (!(plain(o) && typeof o.name === 'string' && typeof o.bytes === 'string' && /^[a-f0-9]{64}$/.test(o.sha256) &&
      !unitSources.has(o.name))) return false;
    const base = kit.objects.find(b => b.name === o.name);
    if (o.runtime !== undefined)
      return Object.keys(o).sort().join() === 'bytes,name,owner,runtime,sha256' && o.runtime === true && o.owner === null &&
        /^sdk\/runtime\/_[A-Za-z0-9_]+\.o$/.test(o.name) && base === undefined;
    if (!(Object.keys(o).every(key => ['name', 'owner', 'service', 'builds', 'bytes', 'sha256'].includes(key)) &&
      o.owner === null && Array.isArray(o.builds) && o.builds.length > 0 && o.builds.every(plain))) return false;
    const fits = v.order.includes(o.name) && (base ? base.owner === null && !base.runtime && base.extension === undefined &&
        o.service === base.service : v.build.services.includes(o.service)) &&
      o.builds.every(b => Object.keys(b).every(key => key === 'defines' || key === 'headers') &&
        within(b.defines, site.defines, v.build.defines) &&
        // A site object's variant is never built as the site's own object was.
        !(base && within(b.defines, site.defines, []) && within(b.headers ?? [],
          (site.headers ?? []).filter(h => (v.shapes[h] ?? []).includes(o.name)), [])) &&
        (b.headers === undefined || b.headers.length > 0 && within(b.headers, [], PACK_HEADERS) &&
          b.headers.every(h => (v.shapes[h] ?? []).includes(o.name))));
    // No two objects of one name for one build.
    return fits && o.builds.every(b => {
      const key = canonical([o.name, b.defines.toSorted(), (b.headers ?? []).toSorted()]);
      if (keys.has(key)) return false;
      keys.add(key);
      return true;
    });
  });
}
async function checkVariants(kit) {
  check(kit.variants === undefined || validVariants(kit), 'Invalid kit variants');
  for (const o of kit.variants?.objects ?? [])
    check(await sha256(decode64(o.bytes)) === o.sha256, 'Curated object hash mismatch: ' + o.name);
}
// The site's kit as a native build of its collection with pack machines needing `target` (variantBuild)
// would have exported it: the variants built for it in place of the objects they rebuild, the units
// of the services it adds in link order, the arithmetic runtime members its variants need, those
// services' fallbacks and `target` as its build. `base` is the site's kit as exported (validVariants).
function variantKit(base, target) {
  const v = base.variants;
  const same = (a, b) => sameValue(a.toSorted(), b.toSorted());
  const built = o => o.builds?.some(b => same(b.defines, target.defines) &&
    same(b.headers ?? [], target.headers.filter(h => (v.shapes[h] ?? []).includes(o.name))));
  const chosen = new Map(v.objects.filter(built).map(o => [o.name, o]));
  // Every unit a header it adds reshapes is built for it: a unit missing one is never the site's.
  check(target.headers.every(h => (base.build.headers ?? []).includes(h) ||
    (v.shapes[h] ?? []).every(name => chosen.has(name))), 'Invalid kit variants');
  const objects = base.objects.map(o => chosen.has(o.name) ? {...o, bytes:chosen.get(o.name).bytes, sha256:chosen.get(o.name).sha256} : o);
  const names = new Set(base.objects.map(o => o.name));
  const added = [...chosen.values()].filter(o => !names.has(o.name) && target.services.includes(o.service))
    .map(o => ({name:o.name, owner:null, bytes:o.bytes, sha256:o.sha256, service:o.service}));
  // Every service it adds links all its units built for it (tooling.native.kit_variants builds
  // each for every define set it links with).
  check(target.services.every(service => base.build.services.includes(service) ||
    v.order.every(name => !v.objects.some(o => o.name === name && o.service === service) ||
      added.some(o => o.name === name))), 'Invalid kit variants');
  const shared = [...objects.filter(o => o.owner === null && !o.runtime), ...added]
    .sort((a, b) => v.order.indexOf(a.name) - v.order.indexOf(b.name));
  const runtime = [...objects.filter(o => o.runtime),
    ...v.objects.filter(o => o.runtime).map(o => ({name:o.name, owner:null, bytes:o.bytes, sha256:o.sha256, runtime:true}))];
  const fallbacks = structuredClone(base.serviceFallbacks ?? {});
  for (const [service, added] of Object.entries(variantFallbacks(v))) if (target.services.includes(service))
    for (const [absent, entries] of Object.entries(added)) fallbacks[absent] = {...fallbacks[absent] ?? {}, ...entries};
  const {variants, ...kit} = base;
  return {...kit, objects:[...objects.filter(o => o.owner !== null), ...shared, ...runtime], build:target,
    ...(Object.keys(fallbacks).length ? {serviceFallbacks:fallbacks} : {})};
}

// Import custom machines into the site's collection, matched by ID: a pack carries only
// its own machines and their objects, their records included, and no shared object
// depends on which machines a selection holds (machine records), so it extends the site
// whatever its catalog holds, as long as both come from one release and SDK revision and the
// site's SDK objects were built with everything the pack's machines use, or the site carries
// them built so (variantBuild): then those variants replace them for every selection, as a
// native build of the site's collection with the pack's machines compiles them (variantKit).
// Never replace the site's firmware profile, stock content, fixed numbers or machines. `base`
// is the site's kit as exported, before openKit: the candidate is opened from it, keeping its
// unit sources and service fallbacks.
export async function importMachinePack(base, pack) {
  const keys = ['format', 'version', 'sdk', 'profileSha256', 'definitions', 'fixed', 'build', 'machines', 'objects',
    'notices'];
  check(pack && typeof pack === 'object' && !Array.isArray(pack) && typeof pack.format === 'string' &&
    pack.format.startsWith('opxy-machine-pack/'), 'Unsupported machine pack');
  check(pack.format === MACHINE_PACK_FORMAT, 'This pack comes from a different Open-XY release. Ask its author for one ' +
    'exported with this release.');
  // A format 2 pack without its build record predates packs of every kind.
  check(Object.hasOwn(pack, 'build'), 'This pack comes from an earlier Open-XY release. Ask its author for one ' +
    'exported with this release.');
  // layoutObjects: a heap voice synth's units for the experimental 4 MiB layout (memoryKit), only in a
  // pack that has such a synth (tooling.machine_pack.write).
  check(Object.keys(pack).filter(key => key !== 'layoutObjects').sort().join() === keys.sort().join(), 'Unsupported machine pack');
  check(pack.version === base.version && typeof base.sdk === 'string' && pack.sdk === base.sdk &&
    pack.profileSha256 === await sha256(decode64(base.profileSource)) &&
    sameValue(pack.definitions, base.definitions) && sameValue(pack.fixed, base.fixed),
    'This pack targets a different Open-XY release or SDK revision. Ask its author for a matching pack.');
  check(validBuild(pack.build), 'Unsupported machine pack');
  check(validBuild(base.build), 'This site predates machine packs of every kind. Export its kit again.');
  await checkVariants(base);
  check(Array.isArray(pack.machines) && pack.machines.length > 0 &&
    base.machines.length + pack.machines.length <= base.profile.identities.engines, 'Invalid custom machines');
  // The menu entry is rebuilt from its checked values in tooling.adapters.catalog_entry's
  // layout, so the stock menu gets exactly those (an effect's or a player's number is the
  // layout's); an aux machine has none.
  const users = new Set(Object.values(base.profile.services ?? {}).flat());
  const existing = new Set(base.machines.flatMap(m => [m.id, m.prefix]));
  const added = pack.machines.map(m => {
    checkPackMachine(m, base.fixed);
    check(!existing.has(m.id), `${m.id} is already one of this site's machines. Ask its author for a pack ` +
      'that names it differently, or use the site\'s.');
    check((m.features ?? []).every(f => users.has(f)), 'Invalid machine features');
    // What the machine says it adds is part of what its author's build was shaped by.
    const own = m.build ?? {defines:[], headers:[]};
    check([...activeServices(base.profile, [m])].every(s => pack.build.services.includes(s)) &&
      own.defines.every(d => pack.build.defines.includes(d)) && own.headers.every(h => pack.build.headers.includes(h)),
      'Invalid machine build');
    checkHotCode(base, pack.build, m.id);
    if (m.catalog === '') return m;
    const entry = JSON.parse(m.catalog.trim().slice(1)), indent = '\n            ';
    const numbered = ['effect', 'player'].includes(m.kind);
    // A menu number stock offers (catalogEntry replaces it with the layout's): an effect's, or a
    // player's type after stock's four (tooling.adapters.PLAYER_CATALOG_OFFSET).
    check(m.kind === 'effect' ? base.profile.identities.effects.includes(entry.id) :
      m.kind !== 'player' || base.profile.identities.players.includes(entry.id - 4), 'Invalid machine menu');
    return {...m, catalog: ',\n        {' + indent + '"type": ' + JSON.stringify(entry.type) +
      (numbered ? ',' + indent + '"id": ' + entry.id : '') +
      ',' + indent + '"default_params": [' + entry.default_params.join(', ') + ']\n        }' + (numbered ? '' : '\n')};
  });
  // What the site's SDK objects must have been built with for these machines: its own, or variants it carries.
  const chosen = variantBuild(base.build, base.variants?.build ?? NO_VARIANTS, pack.machines.map(m =>
    ({kind:m.kind, services:[...activeServices(base.profile, [m])], defines:m.build?.defines ?? [], headers:m.build?.headers ?? []})));
  if (chosen.refused) {
    const [index, what, name] = chosen.refused, id = pack.machines[index].id;
    throw new Error(`${id} needs ` + {service:`the ${name} service, which this site does not link`,
      define:`SDK objects built with ${name}, which this site's are not`,
      header:`SDK objects built for opxy/${name}.hpp, which this site's are not`}[what] +
      '. It can extend only a site whose collection already uses that' +
      // A kit exported before kits carried variants, or before they carried this one (a feature
      // service such as audio snapshots): exported again, it carries a header's, and a service's or
      // define's when the site links the service it goes with, if any (tooling.native
      // carried_variants: players for the track instrument, drums for the drum-kit items). A kit
      // exported now carries all of these, so one it refuses is such an earlier kit.
      ((VARIANT_HEADERS.includes(name) ||
        Object.hasOwn(VARIANT_SERVICES, name) && (VARIANT_SERVICES[name] === null ||
          base.build.services.includes(VARIANT_SERVICES[name])) ||
        VARIANT_DEFINES.includes(name) && base.build.services.includes('drums'))
        ? ", or whose kit carries it built in: export the site's kit again." : '.'));
  }
  // The site's kit as a native build of its collection with these machines exports it, the
  // arithmetic runtime members its variants carry included: a link takes one only when an object
  // needs it (selectRuntime), as a native build does.
  const site = base.variants === undefined ? base : variantKit(base, chosen.target);
  // A native build refuses a collection with more machines taking over an aux track than its
  // chooser lists (tooling.adapters.AUX_CHOICES, the stock role first).
  const auxMachines = [...base.machines, ...added].filter(m => (m.features ?? []).includes('auxTrack')).length;
  check(auxMachines <= 31, `With this pack, ${auxMachines} machines would take over the aux track; the OP-XY lists 31.`);
  // Nor one whose heap voices outgrow the stock heap a collection's synths may hold (voice_heap.VOICE_HEAP_LIMIT).
  const heap = [...base.machines, ...added].reduce((n, m) => n + (m.heapVoices ?? 0), 0);
  check(heap <= 1024 * 1024, `With this pack, heap voices would hold ${heap} bytes of stock heap; the OP-XY allows 1048576.`);
  // Nor one whose aux machines' presets the device cannot list whole (tooling.adapters.check_aux_presets).
  const auxPaths = new Set([...base.machines, ...added].flatMap(m => Object.keys(m.auxPresets ?? {})));
  const auxFolders = new Set([...auxPaths].map(path => path.split('/')[2])).size;
  check(auxPaths.size <= 64 && auxFolders <= 16, `With this pack, the aux machines would have ${auxPaths.size} presets in ` +
    `${auxFolders} folders; the OP-XY lists 64 in 16.`);
  check(new Set(pack.machines.map(m => m.id)).size === pack.machines.length, 'Duplicate machine identity');
  const addedIds = new Set(added.map(m => m.id));
  check(Array.isArray(pack.objects) && pack.objects.length <= 4096 &&
    pack.objects.every(o => o && sameValue(o, objectRecord(o)) && typeof o.name === 'string' &&
      typeof o.bytes === 'string' && /^[a-f0-9]{64}$/.test(o.sha256)) &&
    new Set(pack.objects.map(o => o.name)).size === pack.objects.length, 'Invalid machine objects');
  check(pack.objects.every(o => addedIds.has(o.owner) && o.name.startsWith(o.owner + '/') &&
    /^[A-Za-z0-9_./-]+\.o$/.test(o.name) && !o.name.split('/').includes('..') &&
    o.service === undefined && o.extension === undefined && o.runtime === undefined) &&
    added.every(m => pack.objects.some(o => o.owner === m.id)), 'Missing or unowned machine objects');
  check(typeof pack.notices === 'string' && pack.notices.length <= 1024 ** 2, 'Invalid machine notices');
  // Each replaces one of the pack's own objects with the 4 MiB layout, a synth's voice and
  // registration units together (pairedUnits); openKit checks the rest (a synth with heap voices
  // owns them).
  const moved = pack.layoutObjects?.expanded;
  check(pack.layoutObjects === undefined || pack.layoutObjects && typeof pack.layoutObjects === 'object' &&
    Object.keys(pack.layoutObjects).join() === 'expanded' && Array.isArray(moved) && moved.length > 0 &&
    moved.length <= pack.objects.length && moved.every(o => o && sameValue(o, objectRecord(o)) &&
      Object.keys(o).sort().join() === 'bytes,name,owner,sha256' && addedIds.has(o.owner) &&
      pack.objects.some(p => p.name === o.name && p.owner === o.owner)) && pairedUnits(moved), 'Invalid machine objects');
  // Machine objects before the SDK's, as a native build of the site's collection with these
  // machines after its own links them (tooling/native.py plan).
  const first = site.objects.findIndex(o => o.owner === null), shared = first < 0 ? site.objects.length : first;
  const objects = [...site.objects.slice(0, shared), ...pack.objects, ...site.objects.slice(shared)];
  const layoutObjects = [...(site.layoutObjects?.expanded ?? []), ...(moved ?? [])];
  const candidate = await openKit({...site, linked:undefined, variants:undefined, machines:[...base.machines, ...added], objects,
    layoutObjects:layoutObjects.length ? {expanded:layoutObjects} : undefined,
    notices:base.notices + '\n\nImported machine pack\n\n' + pack.notices});
  // What the SDK's objects name, and the entry points services fall back from: no machine
  // object may define one, so a selection links the same shared code with or without it.
  // The arithmetic runtime members a link takes only when called (selectRuntime) aside, as a native
  // build's runtime.select takes them.
  const named = new Set([...candidate.objects.filter(o => o.owner === null && !o.runtime)
    .flatMap(o => o.symbols.filter(s => s.binding && !s.section && s.name).map(s => s.name)),
    ...Object.values(candidate.serviceFallbacks ?? {}).flatMap(f => Object.keys(f))]);
  // What every other machine defines: a native build refuses a collection in which two
  // machines define the same symbol, so the site's and the pack's must never share one.
  const definedBy = new Map();
  for (const o of candidate.objects) if (o.owner !== null)
    for (const s of o.symbols) if (s.binding === 1 && s.section && s.name) {
      const owners = definedBy.get(s.name) ?? new Set();
      owners.add(o.owner); definedBy.set(s.name, owners);
    }
  // What the SDK's objects define: the handlers a pack machine's hooks may enter.
  const sdkDefined = new Set(candidate.objects.filter(o => o.owner === null)
    .flatMap(o => o.symbols.filter(s => s.binding === 1 && s.section && s.name).map(s => s.name)));
  for (const m of added) {
    const own = candidate.objects.filter(o => o.owner === m.id);
    const defined = own.flatMap(o => o.symbols.filter(s => s.binding === 1 && s.section && s.name).map(s => s.name));
    check(defined.includes(m.prefix + '_record'), `${m.id} has no machine record: export it with this release's SDK`);
    const taken = defined.find(name => named.has(name));
    check(taken === undefined, `${m.id} defines ${taken}, which the SDK's objects use`);
    const shared = defined.find(name => definedBy.get(name).size > 1);
    if (shared !== undefined)
      throw new Error(`${m.id} defines ${shared}, which ${[...definedBy.get(shared)].find(id => id !== m.id)} also defines`);
    if (m.preview) check(await sha256(decode64(m.preview.wasm)) === m.preview.sha256, 'Machine preview hash mismatch');
    // A service it switches on with hooks must have the handlers those hooks enter, with the site's
    // machines (hookSymbol), among this kit's SDK objects as well as in its build record: a pack
    // never adds them, and a build would hook into nothing.
    const services = activeServices(base.profile, [...base.machines, m]);
    for (const service of activeServices(base.profile, [m]))
      check(base.profile.patches.every(edit => edit.service !== service || edit.kind !== 'hook' ||
        sdkDefined.has(hookSymbol(edit, services))), `${m.id} needs the ${service} service, which this site does not link`);
    // Catch missing imports (an SDK header unit, arithmetic runtime member or service
    // object the site does not link), duplicate exports and machines that cannot fit even
    // alone, in the larger memory a site offers. The user's combined selection is
    // checked by the normal memory meter.
    try {
      try { linkKit(candidate, [m.id]); }
      catch (error) {
        if (error.capacity !== true || !offersExpandedMemory(candidate.profile)) throw error;
        linkKit(memoryKit(candidate, true), [m.id]);
      }
    } catch (error) {
      const missing = /^Unresolved import: (.+)$/.exec(error.message ?? '');
      if (!missing) throw error;
      // A compiler runtime name ('__' in C) from a site kit whose variants carry no arithmetic
      // runtime members: one exported before kits carried them, which exported again carries them.
      const earlierKit = missing[1].startsWith('___') && !(base.variants?.objects ?? []).some(o => o.runtime);
      throw new Error(`${m.id} needs ${missing[1]}, which this site's SDK objects do not provide. ` + (earlierKit ?
        "Export the site's kit again: a kit exported now carries the arithmetic runtime." :
        'Rebuild it with the matching SDK and catalog.'));
    }
  }
  // A native build numbers its whole collection: one with more players or effects than stock
  // offers numbers for is refused there, so it is here.
  try { assignNumbers(candidate, candidate.machines.map(m => m.id)); }
  catch (error) { throw new Error("With this pack, the site's machines and the pack's cannot all be numbered: " + error.message); }
  linkKit(candidate, [base.machines[0].id]);
  return candidate;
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
