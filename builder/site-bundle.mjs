import {decode64, readObject, requireThat, sha256} from './core.mjs';

// Encrypted site bundles (tooling/site_bundle.py, docs/catalog.md#encrypted-site-bundles): machines a site lists
// greyed out until the file that unlocks them is dropped, then spliced into the site's kit, so selection, link,
// numbering, on-chip loader placement and hot code treat them as the site's own machines. An ownership check,
// not DRM: anyone with the unlock file can unlock them, and the unlocked machines are in this browser's memory.
// The third format seals the payload under a random content key, which its listing carries wrapped once for each
// accepted unlock file (tooling.site_bundle.wrap); the second sealed it under the unlock file's key itself.
export const BUNDLE_FORMAT = 'opxy-site-bundle/3';
const FORMATS = ['opxy-site-bundle/2', BUNDLE_FORMAT];
// The key's HKDF info (tooling.site_bundle.KEY_INFO), unchanged since the first format, so a kept key still opens a
// bundle sealed again with its salt and file.
const KEY_INFO = 'opxy-site-bundle/1';
// The most unlock files a bundle accepts, and one wrapped key's bytes: IV, content key, tag (tooling.site_bundle).
const UNLOCK_FILES = 16, WRAP_BYTES = 12 + 32 + 16;
// The bundle file, as tooling.site_bundle.MAX_BUNDLE_BYTES bounds it, and the unlock file.
export const BUNDLE_LIMIT = 64 * 1024 * 1024;
export const UNLOCK_LIMIT = 64 * 1024 * 1024;
const LISTING_MACHINES = 64;
const TEXT_LIMITS = {title: 80, label: 160, name: 80, description: 160, machineTitle: 40, tag: 16, helpStep: 300};
// The most steps an unlock's optional help lists (tooling.site_bundle.HELP_STEPS).
const HELP_STEPS = 8;
const KINDS = ['synth', 'drum', 'sample', 'effect', 'player'];
const MACHINE_ID = /^[a-z][a-z0-9_]{0,14}$/;
const NOT_UNLOCKED = 'This file does not unlock these machines.';
const check = requireThat;
const utf8 = new TextEncoder();
const encode64 = bytes => { let s = ''; for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000)); return btoa(s); };
const own = (value, key) => value !== null && typeof value === 'object' && Object.hasOwn(value, key);
const plainObject = value => value !== null && typeof value === 'object' && !Array.isArray(value);
// Listing text: no control characters, and no surrogates, so nothing outside the Basic Multilingual Plane, which
// tooling.site_bundle.text refuses as well (tests/fixtures/site_bundle_text.json).
const printable = (value, limit, empty = false) => typeof value === 'string' && (empty || value.length > 0) &&
  value.length <= limit && !/[\u0000-\u001f\u007f\ud800-\udfff]/.test(value);

// Canonical JSON (sorted keys, no spaces), as tooling.site_bundle.canonical writes the listing: its strings and
// integers only, so JSON.stringify's are Python's.
export function canonicalJson(value) {
  if (Array.isArray(value)) return '[' + value.map(canonicalJson).join(',') + ']';
  if (plainObject(value))
    return '{' + Object.keys(value).sort().map(k => JSON.stringify(k) + ':' + canonicalJson(value[k])).join(',') + '}';
  check(typeof value === 'string' || Number.isInteger(value), 'Unsupported site bundle');
  return JSON.stringify(value);
}

// An unlock's optional help: 1 to 8 steps of plain listing text, which the builder shows as text, never as markup
// (tooling.site_bundle.help_steps, tests/fixtures/site_bundle_help.json).
export const validHelp = help => Array.isArray(help) && help.length > 0 && help.length <= HELP_STEPS &&
  help.every(step => printable(step, TEXT_LIMITS.helpStep));

// One help step as text and links: each https:// URL in it, less the punctuation that ends a sentence, is a link;
// everything else is text. [{text}] or [{text, url}] in order.
export function helpParts(step) {
  const parts = [];
  let at = 0;
  for (const found of step.matchAll(/https:\/\/[^\s<>"'`]+/g)) {
    const url = found[0].replace(/[.,;:!?)\]}]+$/, '');
    let ok = false;
    try { ok = new URL(url).protocol === 'https:' && url.length > 'https://'.length; } catch {}
    if (!ok) continue;
    if (found.index > at) parts.push({text: step.slice(at, found.index)});
    parts.push({text: url, url});
    at = found.index + url.length;
  }
  if (at < step.length) parts.push({text: step.slice(at)});
  return parts;
}

function validListedMachine(m) {
  return plainObject(m) && Object.keys(m).every(k => ['id', 'name', 'kind', 'description', 'title'].includes(k)) &&
    typeof m.id === 'string' && MACHINE_ID.test(m.id) && KINDS.includes(m.kind) && printable(m.name, TEXT_LIMITS.name) &&
    printable(m.description, TEXT_LIMITS.description, true) && (m.title === undefined || printable(m.title, TEXT_LIMITS.machineTitle));
}

const HEX64 = /^[0-9a-f]{64}$/;
const digest = v => typeof v === 'string' && HEX64.test(v);
const numbers = v => plainObject(v) && Object.values(v).every(Number.isSafeInteger);
const strings = v => Array.isArray(v) && v.every(s => typeof s === 'string');
// A listing's requirements (tooling.site_bundle.valid_requirements): what its payload relies on in the site kit, and
// what the site must not hold.
const validRequirements = r => plainObject(r) && Object.keys(r).sort().join() ===
  'absent,alternatives,definitions,fixed,kit,objects,profile,reserved,runtime,serviceFallbacks' &&
  typeof r.kit === 'string' && digest(r.profile) && plainObject(r.fixed) && Object.values(r.fixed).every(numbers) &&
  plainObject(r.objects) && Object.values(r.objects).every(digest) &&
  plainObject(r.alternatives) && Object.values(r.alternatives).every(digest) && numbers(r.definitions) &&
  plainObject(r.serviceFallbacks) && Object.values(r.serviceFallbacks).every(e => plainObject(e) &&
    Object.values(e).every(v => typeof v === 'string')) &&
  plainObject(r.reserved) && Object.values(r.reserved).every(numbers) &&
  plainObject(r.absent) && Object.keys(r.absent).filter(k => k !== 'l2').sort().join() ===
    'fallbacks,ids,names,objects,prefixes,services,traits' &&
  ['ids', 'prefixes', 'objects', 'services', 'traits', 'names'].every(k => strings(r.absent[k])) &&
  plainObject(r.absent.fallbacks) && Object.values(r.absent.fallbacks).every(strings) &&
  (r.absent.l2 === undefined || plainObject(r.absent.l2) && Object.values(r.absent.l2).every(strings)) &&
  plainObject(r.runtime) && Object.values(r.runtime).every(m => plainObject(m) && Object.keys(m).sort().join() ===
    'names,sha256' && digest(m.sha256) && strings(m.names));

// The objects builder settings link in place of these SDK objects (tooling.site_bundle.alternatives): each unit
// capability's for each value and each switch's, by where the kit lists it, to its SHA-256.
function alternatives(kit, names) {
  const out = {};
  for (const [c, values] of Object.entries(kit.unitSources ?? {}))
    for (const [value, entries] of Object.entries(values))
      for (const o of entries) if (names.has(o.name)) out[`units/${c}/${value}/${o.name}`] = o.sha256;
  for (const [c, entries] of Object.entries(kit.switchUnits ?? {}))
    for (const o of entries) if (names.has(o.name)) out[`switch/${c}/${o.name}`] = o.sha256;
  return out;
}
const sameEntries = (a, b) => Object.keys(a).length === Object.keys(b).length &&
  Object.entries(a).every(([k, v]) => own(b, k) && b[k] === v);
// A global name an object defines or imports, as tooling.runtime.symbols reads them: global or weak, named, and
// not a file symbol.
const isGlobal = s => (s.binding === 1 || s.binding === 2) && Boolean(s.name) && s.type !== 4;
const globalNames = o => readObject(decode64(o.bytes)).symbols.filter(isGlobal).map(s => s.name);

// The first part of the site kit a bundle requires that it lacks, holds changed or must not hold (a name), else
// null (tooling.site_bundle.unmet): its kit format, profile and fixed numbers, each SDK object by its SHA-256 and
// what builder settings link in its place, each stock address and service fallback, the numbers reserved for the
// bundle's machines; and none of what the bundle adds, which the splice would refuse to find. A site kit that meets
// them all takes the splice. Its other parts may change.
export async function unmet(kit, requires) {
  if (kit.format !== requires.kit) return 'format';
  let profile = null;
  try { profile = await sha256(decode64(kit.profileSource)); } catch {}
  if (profile !== requires.profile) return 'profile';
  const fixed = kit.fixed ?? {};
  if (!plainObject(fixed) || Object.keys(fixed).length !== Object.keys(requires.fixed).length ||
    !Object.entries(requires.fixed).every(([k, v]) => own(fixed, k) && plainObject(fixed[k]) && sameEntries(v, fixed[k])))
    return 'fixed';
  const objects = new Map(kit.objects.map(o => [o.name, o]));
  for (const [name, value] of Object.entries(requires.objects))
    if (objects.get(name)?.owner !== null || objects.get(name).sha256 !== value) return name;
  if (!sameEntries(alternatives(kit, new Set(Object.keys(requires.objects))), requires.alternatives)) return 'alternatives';
  for (const [name, value] of Object.entries(requires.definitions))
    if (!own(kit.definitions, name) || kit.definitions[name] !== value) return name;
  const had = kit.serviceFallbacks ?? {};
  for (const [service, entries] of Object.entries(requires.serviceFallbacks))
    for (const [name, value] of Object.entries(entries))
      if (!own(had[service], name) || had[service][name] !== value) return name;
  const reserved = new Map((kit.reserved ?? []).map(r => [r.machine, r.numbers]));
  for (const [machine, numbers] of Object.entries(requires.reserved))
    if (!plainObject(reserved.get(machine)) || !sameEntries(numbers, reserved.get(machine))) return machine;
  // What the splice refuses to find (spliceBundle): the bundle's machines, objects, units and what turns them on.
  const absent = requires.absent;
  for (const m of kit.machines) if (absent.ids.includes(m.id) || absent.prefixes.includes(m.prefix)) return m.id;
  for (const name of absent.objects) if (objects.has(name)) return name;
  for (const o of kit.objects) if (absent.services.includes(o.service)) return o.name;
  for (const m of kit.machines) for (const t of [m.kind, ...(m.features ?? [])]) if (absent.traits.includes(t)) return t;
  for (const [service, names] of Object.entries(absent.fallbacks))
    for (const name of names) if (own(had[service], name)) return name;
  if (absent.l2 !== undefined) {
    if (!plainObject(kit.l2)) return 'l2';
    for (const [part, keys] of Object.entries(absent.l2)) for (const name of keys) if (own(kit.l2[part], name)) return name;
  }
  // A runtime member the site holds byte for byte is the bundle's; any other must be new to it.
  const fresh = Object.entries(requires.runtime).filter(([name, r]) =>
    !(objects.get(name)?.runtime === true && objects.get(name).sha256 === r.sha256));
  for (const [name] of fresh) if (objects.has(name)) return name;
  const names = [...absent.names, ...fresh.flatMap(([, r]) => r.names)];
  if (names.length) {
    const taken = new Set([...Object.keys(kit.definitions ?? {}), ...Object.values(had).flatMap(e => Object.keys(e)),
      ...kit.objects.flatMap(globalNames)]);
    for (const name of names) if (taken.has(name)) return name;
  }
  return null;
}

// Every number a listing's JSON writes is an integer as Python reads it: no fraction or exponent, which
// JSON.parse would read as an integer and the tooling would not (tooling.site_bundle.valid_requirements).
// A string is matched as runs between escapes, not one alternation a character: the sealed payload is one string of
// megabytes, and a per-character alternation exhausts the regular expression engine's stack on it. A string of
// millions of escapes still can: a file the scan cannot finish is refused like any other it cannot read.
const integralNumbers = text => {
  try {
    return [...text.matchAll(/"[^"\\]*(?:\\.[^"\\]*)*"|[-0-9][-+0-9.eE]*/g)]
      .every(([token]) => token[0] === '"' || /^-?(?:0|[1-9][0-9]*)$/.test(token));
  } catch (error) {
    if (error instanceof RangeError) return false;
    throw error;
  }
};

// A bundle file the site lists (kit.bundles): its public listing, IV and sealed payload. The site kit must still
// hold every part its listing requires, unchanged: the one check before unlocking.
export async function readBundle(kit, bytes) {
  check(bytes.length <= BUNDLE_LIMIT, 'This site bundle is too large.');
  let document, text;
  try { text = new TextDecoder('utf-8', {fatal: true}).decode(bytes); document = JSON.parse(text); }
  catch { throw new Error('Unsupported site bundle'); }
  check(integralNumbers(text), 'Unsupported site bundle');
  // A listing may carry a short tag for its machines' cards (tooling.site_bundle.header).
  check(plainObject(document) && Object.keys(document).filter(k => k !== 'tag').sort().join() ===
    'cipher,format,iv,machines,payload,requires,title,unlock', 'Unsupported site bundle');
  check(document.tag === undefined || printable(document.tag, TEXT_LIMITS.tag), 'Unsupported site bundle');
  check(FORMATS.includes(document.format) && document.cipher === 'AES-256-GCM' && validRequirements(document.requires),
    'Unsupported site bundle');
  check(await unmet(kit, document.requires) === null, 'This bundle was made for another release of this site.');
  check(printable(document.title, TEXT_LIMITS.title), 'Unsupported site bundle');
  check(Array.isArray(document.machines) && document.machines.length > 0 && document.machines.length <= LISTING_MACHINES &&
    document.machines.every(validListedMachine) && new Set(document.machines.map(m => m.id)).size === document.machines.length,
    'Unsupported site bundle');
  const unlock = document.unlock, wrapped = document.format !== FORMATS[0];
  // Its unlock may carry help: the steps to get the unlock file (tooling.site_bundle.header).
  // A bundle with generated content names the unlock file's path in the folder it asks for (unlock.folder), and may
  // name a file there whose text is the unlock file's version (unlock.version), shown when that file is not accepted.
  // The third format carries the wrapped content keys (unlock.wraps).
  check(plainObject(unlock) && Object.keys(unlock).filter(k => !['help', 'folder', 'version'].includes(k)).sort().join() ===
    (wrapped ? 'kind,label,salt,wraps' : 'kind,label,salt') &&
    unlock.kind === 'file-sha256' && printable(unlock.label, TEXT_LIMITS.label) && typeof unlock.salt === 'string' &&
    (unlock.help === undefined || validHelp(unlock.help)) && (unlock.folder === undefined || validPath(unlock.folder)) &&
    (unlock.version === undefined || unlock.folder !== undefined && validPath(unlock.version)) &&
    (!wrapped || Array.isArray(unlock.wraps) && unlock.wraps.length > 0 && unlock.wraps.length <= UNLOCK_FILES &&
      unlock.wraps.every(w => typeof w === 'string') && new Set(unlock.wraps).size === unlock.wraps.length),
    'Unsupported site bundle');
  let salt, iv, sealed, wraps = null;
  try {
    salt = decode64(unlock.salt); iv = decode64(document.iv); sealed = decode64(document.payload);
    if (wrapped) wraps = unlock.wraps.map(decode64);
  } catch { throw new Error('Unsupported site bundle'); }
  check(salt.length >= 16 && salt.length <= 64 && iv.length === 12 && sealed.length >= 16 &&
    (wraps === null || wraps.every(w => w.length === WRAP_BYTES)), 'Unsupported site bundle');
  const {iv: _iv, payload: _payload, ...listed} = document;
  return {listing: listed, iv, sealed, salt, wraps};
}

// The unlock file's key from its bytes: HKDF-SHA-256 of their SHA-256 with the listing's salt
// (tooling.site_bundle.key). It opens the content key wrapped for that file (the second format: the payload itself).
// Only the 32-byte key leaves here; the file and its digest are never kept.
export async function bundleKey(bundle, unlock) {
  check(unlock.length > 0 && unlock.length <= UNLOCK_LIMIT, 'The unlock file must hold 1 byte to 64 MiB.');
  const digest = await crypto.subtle.digest('SHA-256', unlock);
  const material = await crypto.subtle.importKey('raw', digest, 'HKDF', false, ['deriveBits']);
  return new Uint8Array(await crypto.subtle.deriveBits(
    {name: 'HKDF', hash: 'SHA-256', salt: bundle.salt, info: utf8.encode(KEY_INFO)}, material, 256));
}

// The bundle's payload under a key, checked against its listing; a wrong key, a changed payload and a changed
// listing all fail the tag, and only that failure is marked wrongKey: a payload that opens but cannot be read is
// another error, which says nothing about the key.
export async function openBundle(bundle, keyBytes) {
  let plain;
  try {
    let contentKey = keyBytes;
    if (bundle.wraps) {
      // The content key wrapped for this file: the first wrapped key that opens under its key.
      const fileKey = await crypto.subtle.importKey('raw', keyBytes, 'AES-GCM', false, ['decrypt']);
      contentKey = null;
      for (const w of bundle.wraps) {
        try {
          contentKey = new Uint8Array(await crypto.subtle.decrypt({name: 'AES-GCM', iv: w.subarray(0, 12)}, fileKey, w.subarray(12)));
          break;
        } catch {}
      }
      check(contentKey !== null && contentKey.length === 32, NOT_UNLOCKED);
    }
    const key = await crypto.subtle.importKey('raw', contentKey, 'AES-GCM', false, ['decrypt']);
    plain = new Uint8Array(await crypto.subtle.decrypt(
      {name: 'AES-GCM', iv: bundle.iv, additionalData: utf8.encode(canonicalJson(bundle.listing))}, key, bundle.sealed));
  } catch { throw Object.assign(new Error(NOT_UNLOCKED), {wrongKey: true}); }
  const payload = JSON.parse(new TextDecoder('utf-8', {fatal: true}).decode(plain));
  check(plainObject(payload) && Array.isArray(payload.machines) && Array.isArray(payload.objects) &&
    typeof payload.notices === 'string' &&
    Object.keys(payload).every(k => ['machines', 'objects', 'notices', 'layoutObjects', 'graphicsObjects', 'l2', 'shared',
      'definitions', 'serviceFallbacks', 'generated'].includes(k)) &&
    (payload.generated === undefined || bundle.listing.unlock.folder !== undefined && validGenerated(payload)) &&
    payload.machines.length === bundle.listing.machines.length &&
    payload.machines.every((m, i) => plainObject(m) && ['id', 'name', 'kind', 'description', 'title']
      .every(k => m[k] === bundle.listing.machines[i][k])), 'Unsupported site bundle');
  return payload;
}

// The site kit (as served, before openKit) with a bundle's machines added after its own, as
// tooling.site_bundle.splice adds them: their objects before the SDK's, their larger layout units, on-chip loader
// plans and verdicts, and notices. Nothing of the site's is replaced; openKit then checks the whole as any kit.
export function spliceBundle(kit, payload) {
  check(payload.generated === undefined, 'This bundle’s generated content has not been made: unlock it with its folder.');
  const ids = new Set(payload.machines.map(m => m.id));
  check(payload.machines.every(m => !kit.machines.some(x => x.id === m.id || x.prefix === m.prefix)),
    'A bundle machine is already one of this site\'s machines.');
  const owned = o => plainObject(o) && ids.has(o.owner) && typeof o.name === 'string' && o.name.startsWith(o.owner + '/') &&
    o.service === undefined && o.extension === undefined && o.runtime === undefined;
  check(payload.objects.every(owned) && [...ids].every(id => payload.objects.some(o => o.owner === id)) &&
    payload.objects.every(o => !kit.objects.some(x => x.name === o.name)), 'Unsupported site bundle objects');
  const at = kit.objects.findIndex(o => o.owner === null), shared = at < 0 ? kit.objects.length : at;
  const spliced = {...kit, machines: [...kit.machines, ...payload.machines],
    objects: [...kit.objects.slice(0, shared), ...payload.objects, ...kit.objects.slice(shared)],
    notices: kit.notices + payload.notices};
  if (payload.layoutObjects !== undefined) {
    check(Array.isArray(payload.layoutObjects) && payload.layoutObjects.every(owned), 'Unsupported site bundle objects');
    spliced.layoutObjects = {expanded: [...(kit.layoutObjects?.expanded ?? []), ...payload.layoutObjects]};
  }
  // A grayscale design's own display units (SDK 1.45), each in place of one of the bundle's own objects (graphicsKit).
  if (payload.graphicsObjects !== undefined) {
    check(Array.isArray(payload.graphicsObjects) && payload.graphicsObjects.every(owned), 'Unsupported site bundle objects');
    spliced.graphicsObjects = {grayscale: [...(kit.graphicsObjects?.grayscale ?? []), ...payload.graphicsObjects]};
  }
  if (payload.l2 !== undefined) {
    check(plainObject(kit.l2), 'This bundle carries on-chip loader plans, which this site does not.');
    const parts = ['plans', 'left', 'verdicts'];
    check(plainObject(payload.l2) && Object.keys(payload.l2).every(p => parts.includes(p)) &&
      parts.every(p => payload.l2[p] === undefined || plainObject(payload.l2[p])) &&
      ['plans', 'left'].every(p => Object.keys(payload.l2[p] ?? {}).every(id => ids.has(id))) &&
      parts.every(p => Object.keys(payload.l2[p] ?? {}).every(k => !own(kit.l2[p], k))), 'Unsupported site bundle plans');
    spliced.l2 = Object.fromEntries(parts.map(p => [p, {...(kit.l2[p] ?? {}), ...(payload.l2[p] ?? {})}]));
  }
  // The SDK's additions for these machines, never changes to the site's, so a selection of site machines alone links
  // exactly as before the unlock: service units for services only bundle machines use (every kind or feature that
  // turns the service on is a bundle machine's and no site machine's, so no site selection links them), and
  // arithmetic runtime members (one is linked only when a selected object calls it), each at its place among the
  // SDK's objects, after every machine's; the stock addresses they name and the fallbacks for those services' entry
  // points. A member's globals and a stock address name nothing the site already names (taken), so no site object
  // resolves to them.
  const fallbackNames = fallbacks => Object.values(plainObject(fallbacks) ? fallbacks : {})
    .flatMap(entries => Object.keys(plainObject(entries) ? entries : {}));
  let names = null;
  const taken = () => names ??= new Set([...Object.keys(kit.definitions ?? {}),
    ...fallbackNames(kit.serviceFallbacks), ...fallbackNames(payload.serviceFallbacks),
    ...kit.objects.flatMap(globalNames)]);
  if (payload.shared !== undefined) {
    const traits = machines => new Set(machines.flatMap(m => [m.kind, ...(m.features ?? [])]));
    const theirs = traits(payload.machines), site = traits(kit.machines);
    const additive = o => {
      if (o.runtime === true)
        return o.service === undefined && o.name.startsWith('sdk/runtime/') && readObject(decode64(o.bytes)).symbols
          .every(s => !(s.section && isGlobal(s)) || !taken().has(s.name));
      const users = kit.profile?.services?.[o.service];
      return typeof o.service === 'string' && o.runtime === undefined && Array.isArray(users) && users.length > 0 &&
        users.some(u => theirs.has(u)) && !users.some(u => site.has(u)) && !kit.objects.some(x => x.service === o.service);
    };
    // Each at its place among the SDK's objects, counted from the first, or after them all where this site has fewer.
    // A runtime member the site already holds byte for byte is the site's.
    const held = new Set(kit.objects.filter(o => o.runtime === true).map(o => o.name + ' ' + o.sha256));
    const shared = Array.isArray(payload.shared) ? payload.shared.filter(e => !(plainObject(e) && plainObject(e.object) &&
      e.object.runtime === true && held.has(e.object.name + ' ' + e.object.sha256))) : payload.shared;
    const objects = spliced.objects, found = objects.findIndex(o => o.owner === null);
    const first = found < 0 ? objects.length : found;
    check(Array.isArray(shared) && shared.every((e, i) => plainObject(e) &&
      Object.keys(e).sort().join() === 'at,object' && Number.isInteger(e.at) && e.at >= 0 &&
      (i === 0 || e.at > shared[i - 1].at) && plainObject(e.object) && e.object.owner === null &&
      typeof e.object.name === 'string' && e.object.name.startsWith('sdk/') && e.object.extension === undefined &&
      typeof e.object.bytes === 'string' && additive(e.object) &&
      !objects.some(o => o.name === e.object.name)), 'Unsupported site bundle objects');
    spliced.objects = [...objects];
    for (const e of shared) spliced.objects.splice(Math.min(first + e.at, spliced.objects.length), 0, e.object);
  }
  if (payload.definitions !== undefined) {
    check(plainObject(payload.definitions) && Object.entries(payload.definitions).every(([k, v]) =>
      Number.isInteger(v) && !taken().has(k)), 'Unsupported site bundle definitions');
    spliced.definitions = {...kit.definitions, ...payload.definitions};
  }
  if (payload.serviceFallbacks !== undefined) {
    const had = kit.serviceFallbacks ?? {};
    check(plainObject(payload.serviceFallbacks) && Object.entries(payload.serviceFallbacks).every(([service, entries]) =>
      plainObject(entries) && Object.entries(entries).every(([k, v]) => typeof v === 'string' && !own(had[service], k))),
      'Unsupported site bundle fallbacks');
    spliced.serviceFallbacks = {...had};
    for (const [service, entries] of Object.entries(payload.serviceFallbacks))
      spliced.serviceFallbacks[service] = {...(had[service] ?? {}), ...entries};
  }
  return spliced;
}

// Keys this browser keeps, by the salt they were derived with: a later release's bundle sealed with the same salt,
// label and file opens with it too. At most 16, one per salt; never the unlock file or its digest.
const KEY_STORE = 'opxy-site-bundle-keys';
const KEPT_KEYS = 16;
function keptKeys(storage) {
  try {
    const value = JSON.parse(storage?.getItem(KEY_STORE) ?? '{}');
    return plainObject(value) ? Object.fromEntries(Object.entries(value).filter(([salt, key]) =>
      typeof salt === 'string' && typeof key === 'string' && /^[A-Za-z0-9+/]{43}=$/.test(key))) : {};
  } catch { return {}; }
}
function storeKeys(storage, keys) {
  try { storage?.setItem(KEY_STORE, JSON.stringify(keys)); return Boolean(storage); } catch { return false; }
}
// The key kept for this bundle's salt, or null.
export function keptBundleKey(storage, bundle) {
  const key = keptKeys(storage)[bundle.listing.unlock.salt];
  return key === undefined ? null : decode64(key);
}
// Keep a key that opened this bundle; whether this browser could keep it.
export function rememberBundleKey(storage, bundle, key) {
  const keys = keptKeys(storage), salt = bundle.listing.unlock.salt;
  delete keys[salt];
  keys[salt] = encode64(key);
  const entries = Object.entries(keys);
  return storeKeys(storage, Object.fromEntries(entries.slice(Math.max(0, entries.length - KEPT_KEYS))));
}
export function forgetBundleKey(storage, bundle) {
  const keys = keptKeys(storage);
  delete keys[bundle.listing.unlock.salt];
  storeKeys(storage, keys);
}

// The generated parts (SHA-256) each kept unlock uses, by bundle (its SHA-256, as the site lists it), beside the keys:
// written before the parts are kept, so a part is removed only when no list refers to it. A list whose key is gone
// is dropped once it is older than PART_GRACE (an unlock under way in another tab writes its list before its key).
const PART_STORE = 'opxy-site-bundle-parts';
const PART_GRACE = 10 * 60 * 1000;
function keptParts(storage) {
  try {
    const value = JSON.parse(storage?.getItem(PART_STORE) ?? '{}');
    return plainObject(value) ? Object.fromEntries(Object.entries(value).filter(([, e]) => plainObject(e) &&
      typeof e.salt === 'string' && Number.isFinite(e.time) && Array.isArray(e.parts) && e.parts.every(digest))) : {};
  } catch { return {}; }
}
function storeParts(storage, parts) {
  try { storage?.setItem(PART_STORE, JSON.stringify(parts)); return Boolean(storage); } catch { return false; }
}
// Record the parts this bundle's unlock uses; whether this browser could (if not, its unlock must not be kept).
export function rememberBundleParts(storage, bundle, digests, now = Date.now()) {
  const parts = keptParts(storage);
  parts[bundle.id] = {salt: bundle.listing.unlock.salt, parts: [...digests], time: now};
  return storeParts(storage, parts);
}
// Drop this bundle's list: the parts it used that no other list names, to be removed.
export function forgetBundleParts(storage, bundle) {
  const parts = keptParts(storage), mine = parts[bundle.id]?.parts ?? [];
  delete parts[bundle.id];
  storeParts(storage, parts);
  const others = new Set(Object.values(parts).flatMap(e => e.parts));
  return mine.filter(d => !others.has(d));
}
// Whether this browser keeps a part list for this very bundle (its SHA-256): parts it lacks then were lost here,
// not made differently by a later release.
export function hasBundleParts(storage, bundle) {
  return own(keptParts(storage), bundle.id);
}
// Drop the lists of other bundles sealed with this one's salt that the site no longer lists (`listed`, the IDs it
// lists): a release's bundle replaces the one before it, and the next visit removes the parts no list names then.
export function forgetUnlistedParts(storage, bundle, listed) {
  const parts = keptParts(storage), salt = bundle.listing.unlock.salt, before = Object.keys(parts).length;
  for (const [id, e] of Object.entries(parts)) if (e.salt === salt && id !== bundle.id && !listed.includes(id)) delete parts[id];
  if (Object.keys(parts).length !== before) storeParts(storage, parts);
}
// Drop the lists whose key is gone (past the grace time): every part a remaining list names, to be kept.
export function prunedBundleParts(storage, now = Date.now()) {
  const keys = keptKeys(storage), parts = keptParts(storage);
  for (const [id, e] of Object.entries(parts)) if (!own(keys, e.salt) && now - e.time > PART_GRACE) delete parts[id];
  storeParts(storage, parts);
  return new Set(Object.values(parts).flatMap(e => e.parts));
}

// The short tag a bundle's machines show on their cards (tooling.site_bundle.bundle_tag): the tag the site lists it
// with (kit.bundles), else its listing's, else its listing's title.
export function bundleTag(bundle) {
  return bundle.tag || bundle.listing.tag || bundle.listing.title;
}

// The listed bundles' machines, greyed out until unlocked (`unlocked` the bundles spliced in), as the list shows them.
export function lockedMachines(bundles, unlocked = []) {
  return bundles.filter(b => b.listing && !unlocked.includes(b)).flatMap(b => b.listing.machines.map(m => ({...m, bundle: b})));
}

// The bundle files a kit lists (kit.bundles), fetched beside the page and checked against their SHA-256; one that
// is missing, changed or made for another site release is left out with its reason.
export async function fetchBundles(kit, fetchFile = url => fetch(url, {cache: 'no-store'})) {
  const out = [];
  for (const entry of kit.bundles ?? []) {
    try {
      check(plainObject(entry) && /^bundles\/[A-Za-z0-9][A-Za-z0-9_-]{0,63}\.json$/.test(entry.url) &&
        /^[0-9a-f]{64}$/.test(entry.sha256) && (entry.tag === undefined || printable(entry.tag, TEXT_LIMITS.tag)),
        'Invalid bundle entry');
      const response = await fetchFile(entry.url);
      check(response.ok, 'not found');
      const bytes = new Uint8Array(await response.arrayBuffer());
      check(await sha256(bytes) === entry.sha256, 'changed since the site listed it');
      out.push({id: entry.sha256, ...(entry.tag === undefined ? {} : {tag: entry.tag}), ...await readBundle(kit, bytes)});
    } catch (error) { out.push({id: entry?.sha256 ?? '', url: entry?.url, error: error.message}); }
  }
  return out;
}

// ---- Generated content (tooling.site_bundle.leave_out, docs/catalog.md#generated-content): parts of a bundle's
// machines its payload leaves out (data symbols of their objects, zeroed, also where the same bytes sit in a preview
// Wasm; whole artwork or presets fields), which a generator the payload carries makes again here from files in a
// folder the person chooses. Each part keeps its SHA-256 and each object its own: the builder fills only what was
// sealed, byte for byte, or refuses. The bundle file's SHA-256 (kit.bundles) and the cipher's tag pin the generator.

// A path in an unlock folder (tooling.site_bundle.FOLDER_PATH).
const FOLDER_PATH = /^(?!.*(?:^|\/)\.{1,2}(?:\/|$))[A-Za-z0-9 ._-]+(?:\/[A-Za-z0-9 ._-]+)*$/;
const validPath = p => typeof p === 'string' && p.length <= 160 && FOLDER_PATH.test(p);
const FOLDER_FILES = 256, FOLDER_BYTES = 256 * 1024 * 1024, GENERATOR_LIMIT = 4 * 1024 * 1024;
const GENERATED_FIELDS = ['artwork', 'presets', 'grayscaleArtwork'];
const count = v => Number.isSafeInteger(v) && v >= 0;
const keysAre = (v, keys) => plainObject(v) && Object.keys(v).sort().join() === keys;

function validGenerated(payload) {
  const g = payload.generated, ids = new Set(payload.machines.map(m => m.id));
  return keysAre(g, 'data,fields,files,generator,previews') && typeof g.generator === 'string' &&
    g.generator.length > 0 && g.generator.length <= GENERATOR_LIMIT &&
    plainObject(g.files) && Object.keys(g.files).length > 0 && Object.keys(g.files).length <= FOLDER_FILES &&
    Object.entries(g.files).every(([path, d]) => validPath(path) && (digest(d) || Array.isArray(d) && d.length > 0 &&
      d.length <= UNLOCK_FILES && d.every(digest))) &&
    new Set(Object.keys(g.files).map(p => p.toLowerCase())).size === Object.keys(g.files).length &&
    Array.isArray(g.data) && g.data.every(e => keysAre(e, 'list,machine,object,offset,sha256,size,symbol') &&
      ['objects', 'layoutObjects', 'graphicsObjects'].includes(e.list) && ids.has(e.machine) && typeof e.object === 'string' &&
      typeof e.symbol === 'string' && count(e.offset) && count(e.size) && e.size > 0 && digest(e.sha256)) &&
    // A grayscale design's preview (preview.grayscale, SDK 1.45): its places name it, and its look's parts their look.
    Array.isArray(g.previews) && g.previews.every(e => ['machine,offset,sha256,size,symbol', 'machine,offset,preview,sha256,size,symbol',
      'look,machine,offset,preview,sha256,size,symbol'].some(keys => keysAre(e, keys)) &&
      (e.preview === undefined || e.preview === 'grayscale') && (e.look === undefined || e.look === 'grayscale') &&
      ids.has(e.machine) && typeof e.symbol === 'string' && count(e.offset) && count(e.size) && e.size > 0 && digest(e.sha256)) &&
    Array.isArray(g.fields) && g.fields.every(e => keysAre(e, 'field,machine,sha256') && ids.has(e.machine) &&
      GENERATED_FIELDS.includes(e.field) && digest(e.sha256));
}

// Canonical JSON of a generated field (tooling.site_bundle.field_digest): sorted keys, no spaces; strings, integers,
// booleans, null, lists and objects only.
function canonicalValue(value) {
  if (value === null || typeof value === 'boolean' || typeof value === 'string' || Number.isSafeInteger(value))
    return JSON.stringify(value);
  if (Array.isArray(value)) return '[' + value.map(canonicalValue).join(',') + ']';
  check(plainObject(value), 'A generated field holds only strings, integers, booleans, null, lists and objects');
  return '{' + Object.keys(value).sort().map(k => JSON.stringify(k) + ':' + canonicalValue(value[k])).join(',') + '}';
}
export const fieldDigest = value => sha256(utf8.encode(canonicalValue(value)));

// Every SHA-256 a payload's generated content needs: what a kept unlock looks up in this browser's store.
export const generatedDigests = payload => payload.generated === undefined ? [] :
  [...new Set([...payload.generated.data, ...payload.generated.previews, ...payload.generated.fields].map(e => e.sha256))];

// A folder the person chose, as the browser gives it: the files of an <input webkitdirectory> (each with its
// webkitRelativePath, whose first part is the chosen folder), or a dropped directory (a FileSystemDirectoryEntry);
// tools/check_site_bundle_folder.mjs gives a folder on disk the same way (folderFromTree). Paths match
// case-insensitively. The base is the directory holding `key` (the listing's unlock path): the chosen folder itself,
// else one of its folders, else one of theirs (FOLDER_DEPTH), the first level holding it, which must hold it once. At
// most FOLDER_SEARCH folders are looked in at a level, and a directory listing holds at most FOLDER_LISTING entries. Only the files asked for are read; a dropped
// directory is listed only along the way to them.
const FOLDER_DEPTH = 2, FOLDER_SEARCH = 4096, FOLDER_LISTING = 100000;
const keyAgain = key => `This folder holds ${key} more than once: choose the folder that holds one copy.`;

// A folder from a tree: `list(directory)` gives its entries as [{name, directory (boolean), entry}] and `open(entry)`
// a file's {size, arrayBuffer()}; `root` is the chosen folder's directory.
export function folderFromTree({root, list, open}) {
  const listings = new Map();
  const listed = directory => {
    if (!listings.has(directory)) listings.set(directory, Promise.resolve(list(directory)).then(entries => {
      check(entries.length <= FOLDER_LISTING, 'This folder holds a folder with too many files in it.');
      return entries;
    }));
    return listings.get(directory);
  };
  // The entry at `path` below `directory`, or null.
  const resolve = async (directory, path) => {
    let at = {directory: true, entry: directory};
    for (const part of path.toLowerCase().split('/')) {
      if (!at.directory) return null;
      const found = (await listed(at.entry)).filter(e => e.name.toLowerCase() === part);
      check(found.length < 2, `This folder holds ${path} twice, in names that differ only in case.`);
      if (!found.length) return null;
      at = found[0];
    }
    return at.directory ? null : at.entry;
  };
  let base = null;
  return {
    async find(key) {
      // The shallowest level that holds it wins, and must hold it once; deeper levels are not looked at.
      let level = [root];
      for (let depth = 0; ; depth++) {
        const hits = [];
        for (const directory of level) if (await resolve(directory, key)) hits.push(directory);
        check(hits.length < 2, keyAgain(key));
        if (hits.length) { base = hits[0]; return; }
        const next = [];
        if (depth < FOLDER_DEPTH) for (const directory of level) for (const e of await listed(directory)) {
          if (!e.directory) continue;
          next.push(e.entry);
          check(next.length <= FOLDER_SEARCH, `${key} is not in this folder, and it holds too many folders to look ` +
            'further: choose the folder that holds it, or the one just above.');
        }
        check(next.length, `${key} is not in this folder.`);
        level = next;
      }
    },
    async file(path) {
      const entry = await resolve(base, path);
      return entry === null ? null : open(entry);
    },
  };
}

export function folderFromFiles(files) {
  const entries = [...files].map(file => ({parts: (file.webkitRelativePath || file.name).replace(/\\/g, '/').split('/'), file}));
  // The chosen folder is the first part every path shares; bare names (no folder) are its files.
  const top = entries.length && entries.every(e => e.parts.length > 1 && e.parts[0] === entries[0].parts[0]) ? 1 : 0;
  const directories = new Map([['', new Map()]]);
  for (const {parts, file} of entries) {
    let at = '';
    for (const [i, name] of parts.slice(top).entries()) {
      // Folders are one whatever the case their files' paths spell them in.
      const children = directories.get(at), last = i === parts.length - top - 1, path = at + '/' + name.toLowerCase();
      if (last) { children.set(path + '\u0000' + children.size, {name, directory: false, entry: file}); break; }
      if (!directories.has(path)) { directories.set(path, new Map()); children.set(path, {name, directory: true, entry: path}); }
      at = path;
    }
  }
  return folderFromTree({root: '', list: path => [...directories.get(path).values()], open: file => file});
}

export function folderFromEntry(root) {
  return folderFromTree({root, async list(directory) {
    const reader = directory.createReader(), out = [];
    for (;;) {
      const batch = await new Promise((resolve, reject) => reader.readEntries(resolve, reject));
      if (!batch.length) return out.map(e => ({name: e.name, directory: e.isDirectory, entry: e}));
      out.push(...batch);
      check(out.length <= FOLDER_LISTING, 'This folder holds a folder with too many files in it.');
    }
  }, open: entry => new Promise((resolve, reject) => entry.file(resolve, reject))});
}

// These paths of a folder whose base was found (folder.find, with the listing's unlock path), read: path -> bytes.
// Missing files are named together.
export async function readFolder(folder, paths) {
  const out = new Map(), missing = [];
  let total = 0;
  for (const path of paths) {
    const file = await folder.file(path);
    if (!file) { missing.push(path); continue; }
    total += file.size;
    check(file.size <= UNLOCK_LIMIT && total <= FOLDER_BYTES, 'These files are too large: ' + path);
    out.set(path, new Uint8Array(await file.arrayBuffer()));
  }
  check(!missing.length, `This folder lacks ${missing.join(', ')}. Copy ${missing.length === 1 ? 'it' : 'them'} from the device again.`);
  return out;
}

// What the builder says when a folder's unlock file opens none of a bundle's wrapped keys: a build of that file the
// bundle does not accept (yet), with the version the folder's unlock.version file names, when the listing has one and
// it can be read (its first line, printable characters only, at most 80), then what the machines accept (the listing's
// unlock label, which may name the accepted version) and to update the device. Never throws.
const VERSION_BYTES = 4096, VERSION_TEXT = 80;
export async function unsupportedBuild(bundle, folder) {
  const unlock = bundle.listing.unlock, name = (unlock.folder ?? '').split('/').at(-1) || 'unlock file';
  let version = '';
  try {
    const file = unlock.version === undefined ? null : await folder.file(unlock.version);
    if (file && file.size <= VERSION_BYTES) {
      const line = new TextDecoder().decode(new Uint8Array(await file.arrayBuffer())).split(/\r?\n/)[0];
      version = line.replace(/[\u0000-\u001f\u007f-\u009f\ud800-\udfff]/g, '').trim();
      if (version.length > VERSION_TEXT) version = version.slice(0, VERSION_TEXT - 1) + '…';
    }
  } catch { version = ''; }
  return `The ${name} in this folder is not one these machines support yet` +
    (version ? ` (version ${version})` : '') + `. These machines accept ${unlock.label}. If the device runs another ` +
    'version, update it, copy the folder over again and choose it here; if not, please report it.';
}

// The generator runs in a module Worker, from a blob: URL where the page's policy allows one (the site), else a
// data: URL (the single-file builder): which one is probed once with an empty module, so a generator that fails says
// its own error. It must answer within GENERATOR_SECONDS, or the worker is stopped and nothing is unlocked. Where
// there are no workers (Node), it runs in this thread under the same deadline.
const GENERATOR_SECONDS = 120;
let moduleScheme = null;
const moduleUrl = (source, kind) => kind === 'blob' ? URL.createObjectURL(new Blob([source], {type: 'text/javascript'}))
  : 'data:text/javascript;base64,' + encode64(utf8.encode(source));
async function schemeHere() {
  if (moduleScheme) return moduleScheme;
  for (const kind of ['blob', 'data']) {
    let url = null;
    try { url = moduleUrl('const ok = 1;', kind); await import(/* @vite-ignore */ url); return moduleScheme = kind; }
    catch {}
    finally { if (kind === 'blob' && url) URL.revokeObjectURL(url); }
  }
  throw new Error('This page cannot run the bundle\u2019s generator.');
}

async function runGenerator(source, input, {timeout = GENERATOR_SECONDS * 1000, worker = globalThis.Worker} = {}) {
  const kind = await schemeHere();
  const failed = message => new Error('The bundle\u2019s generator failed: ' + message + '. Nothing was unlocked.');
  const late = () => new Error(`The bundle\u2019s generator did not finish in ${Math.ceil(timeout / 1000)} s. Nothing was unlocked.`);
  const url = moduleUrl(source, kind);
  try {
    if (typeof worker === 'function') {
      const host = moduleUrl(`import generate from ${JSON.stringify(url)};\n` +
        'self.onmessage = async ({data}) => { try { self.postMessage({ok: true, result: await generate(data)}); }\n' +
        '  catch (error) { self.postMessage({ok: false, message: String(error?.message ?? error)}); } };\n', kind);
      let w = null, timer = null;
      try {
        return await new Promise((resolve, reject) => {
          timer = setTimeout(() => reject(late()), timeout);
          w = new worker(host, {type: 'module'});
          w.onmessage = ({data}) => data?.ok ? resolve(data.result) : reject(failed(data?.message ?? 'no answer'));
          w.onerror = event => { event?.preventDefault?.(); reject(failed(event?.message || 'it could not start')); };
          w.onmessageerror = () => reject(failed('its result could not be read'));
          w.postMessage(input);
        });
      } finally { clearTimeout(timer); w?.terminate(); if (kind === 'blob') URL.revokeObjectURL(host); }
    }
    let timer = null;
    try {
      const module = await import(/* @vite-ignore */ url);
      check(typeof module?.default === 'function', 'Unsupported site bundle generator');
      return await Promise.race([Promise.resolve().then(() => module.default(input)).catch(error => { throw failed(error?.message ?? String(error)); }),
        new Promise((_, reject) => { timer = setTimeout(() => reject(late()), timeout); })]);
    } finally { clearTimeout(timer); }
  } finally { if (kind === 'blob') URL.revokeObjectURL(url); }
}

// The payload's generated content, made from the folder's files (path -> bytes, every path the payload names): each
// file checked against the SHA-256 the payload pins, then the generator run and each part it makes checked against
// its own. SHA-256 -> bytes (data) or JSON text (a field): what fillGenerated takes and this browser keeps.
// The generator's module has a default function ({files, wanted}) -> {data: {machine: {symbol: Uint8Array}},
// fields: {machine: {field: value}}}, `wanted` listing {data: [{machine, symbol, size}], fields: [{machine, field}]}.
// A grayscale design's own units (list graphicsObjects, SDK 1.45) may hold other bytes under a symbol's name: those
// are wanted with look 'grayscale' and made under the result's grayscale.data instead.
const lookOf = e => e.list === 'graphicsObjects' || e.look === 'grayscale' ? 'grayscale' : undefined;
// `options`: {timeout (ms), worker (the Worker class)}, for tests.
export async function makeGenerated(payload, files, options = {}) {
  const g = payload.generated, changed = [];
  // Each file's SHA-256 is the one pinned, or one of those pinned (a bundle sealed to several builds).
  for (const [path, value] of Object.entries(g.files))
    if (![value].flat().includes(await sha256(files.get(path)))) changed.push(path);
  check(!changed.length, `${changed.join(', ')} in this folder ${changed.length === 1 ? 'is not the file' : 'are not the files'} ` +
    'these machines were made from. Update the device to the version the label names, then copy the folders again.');
  const symbols = new Map();
  for (const e of [...g.data, ...g.previews])
    symbols.set([lookOf(e) ?? '', e.machine, e.symbol].join('\u0000'),
      {machine: e.machine, symbol: e.symbol, size: e.size, ...(lookOf(e) ? {look: lookOf(e)} : {})});
  const wanted = {data: [...symbols.values()], fields: g.fields.map(({machine, field}) => ({machine, field}))};
  const made = await runGenerator(g.generator,
    {files: new Map([...files].filter(([path]) => Object.hasOwn(g.files, path))), wanted}, options);
  const content = new Map(), wrong = [];
  for (const e of [...g.data, ...g.previews]) {
    const bytes = (lookOf(e) ? made?.[lookOf(e)]?.data : made?.data)?.[e.machine]?.[e.symbol];
    const ok = bytes instanceof Uint8Array && bytes.length === e.size && await sha256(bytes) === e.sha256;
    // A copy of just these bytes: a view into a larger buffer would be kept whole.
    if (ok) content.set(e.sha256, bytes.slice()); else wrong.push(e.machine);
  }
  for (const e of g.fields) {
    const value = made?.fields?.[e.machine]?.[e.field];
    let ok = false;
    try { ok = value !== undefined && await fieldDigest(value) === e.sha256; } catch {}
    // Kept as the generator wrote it (key order and all); its canonical form is what the SHA-256 covers.
    if (ok) content.set(e.sha256, JSON.stringify(value)); else wrong.push(e.machine);
  }
  check(!wrong.length, 'This folder’s files did not make what these machines were sealed with (' +
    [...new Set(wrong)].join(', ') + '). Nothing was unlocked.');
  return content;
}

// The machines (IDs, in listing order) with generated content that `content` lacks: after a bundle is sealed again,
// those whose content was made differently, which only the folder can make again.
export function lackingMachines(payload, content) {
  const g = payload.generated;
  if (g === undefined) return [];
  const lacking = new Set([...g.data, ...g.previews, ...g.fields].filter(e => !content.has(e.sha256)).map(e => e.machine));
  return payload.machines.map(m => m.id).filter(id => lacking.has(id));
}

// The payload with its generated content put back from `content` (SHA-256 -> bytes or JSON text, as
// makeGenerated makes it or this browser kept it), every part checked again; without `generated`, ready to splice.
// A part `content` lacks is refused with `missing` set.
export async function fillGenerated(payload, content) {
  const g = payload.generated;
  if (g === undefined) return payload;
  const lacking = generatedDigests(payload).filter(d => !content.has(d));
  if (lacking.length) throw Object.assign(new Error('This browser does not have the content made for these machines.'), {missing: true});
  const piece = async d => {
    const v = content.get(d);
    if (v instanceof Uint8Array) check(await sha256(v) === d, 'Changed generated content');
    return v;
  };
  const out = {...payload, machines: payload.machines.map(m => ({...m}))};
  delete out.generated;
  for (const list of ['objects', 'layoutObjects', 'graphicsObjects']) {
    const entries = g.data.filter(e => e.list === list);
    if (!entries.length) continue;
    check(Array.isArray(payload[list]), 'Unsupported site bundle');
    out[list] = await Promise.all(payload[list].map(async o => {
      const mine = entries.filter(e => e.object === o.name);
      if (!mine.length) return o;
      const bytes = decode64(o.bytes);
      for (const e of mine) {
        const value = await piece(e.sha256);
        check(value instanceof Uint8Array && value.length === e.size && e.offset + e.size <= bytes.length &&
          bytes.subarray(e.offset, e.offset + e.size).every(b => b === 0), 'Unsupported site bundle');
        bytes.set(value, e.offset);
      }
      return {...o, bytes: encode64(bytes)};
    }));
  }
  for (const m of out.machines) for (const target of [undefined, 'grayscale']) {
    const mine = g.previews.filter(e => e.machine === m.id && e.preview === target);
    if (!mine.length) continue;
    const module = target ? m.preview?.grayscale : m.preview;
    check(plainObject(module) && typeof module.wasm === 'string', 'Unsupported site bundle');
    const wasm = decode64(module.wasm), filled = new Set();
    for (const e of mine) {
      // Symbols with the same bytes the compiler merged share one place: it is filled once.
      const place = `${e.offset}:${e.size}:${e.sha256}`;
      if (filled.has(place)) continue;
      filled.add(place);
      const value = await piece(e.sha256);
      check(value instanceof Uint8Array && value.length === e.size && e.offset + e.size <= wasm.length &&
        wasm.subarray(e.offset, e.offset + e.size).every(b => b === 0), 'Unsupported site bundle');
      wasm.set(value, e.offset);
    }
    m.preview = target ? {...m.preview, grayscale: {...module, wasm: encode64(wasm)}} : {...m.preview, wasm: encode64(wasm)};
  }
  for (const e of g.fields) {
    const m = out.machines.find(x => x.id === e.machine), text = await piece(e.sha256);
    let value;
    try { value = JSON.parse(text); } catch { value = undefined; }
    check(typeof text === 'string' && value !== undefined && await fieldDigest(value) === e.sha256 && !Object.hasOwn(m, e.field),
      'Unsupported site bundle');
    m[e.field] = value;
  }
  return out;
}

// The generated content this browser keeps for kept unlocks, by SHA-256, in IndexedDB (never the folder's files):
// at most 4096 parts and 64 MiB, the oldest dropped first. Without IndexedDB nothing is kept.
const STORE_DB = 'opxy-site-bundle-generated', STORE_PARTS = 4096, STORE_BYTES = 64 * 1024 * 1024;
export function generatedStore(indexedDB = globalThis.indexedDB) {
  let opened = null;
  const db = () => opened ??= new Promise((resolve, reject) => {
    const request = indexedDB.open(STORE_DB, 1);
    request.onupgradeneeded = () => request.result.createObjectStore('content');
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
  const run = async (mode, work) => {
    const transaction = (await db()).transaction('content', mode), store = transaction.objectStore('content');
    const result = work(store);
    await new Promise((resolve, reject) => { transaction.oncomplete = resolve; transaction.onerror = () => reject(transaction.error); transaction.onabort = () => reject(transaction.error); });
    return result;
  };
  const request = r => new Promise((resolve, reject) => { r.onsuccess = () => resolve(r.result); r.onerror = () => reject(r.error); });
  const sizeOf = v => typeof v === 'string' ? v.length * 2 : v.length;
  return {
    async get(digests) {
      const out = new Map();
      if (!indexedDB) return out;
      try {
        await run('readonly', store => Promise.all(digests.map(async d => {
          const row = await request(store.get(d));
          if (row) out.set(d, row.value);
        })));
      } catch { out.clear(); }
      return out;
    },
    async put(content) {
      if (!indexedDB) return false;
      try {
        const now = Date.now();
        // Each part copied on its own: a view into a larger buffer would be stored, and counted, whole.
        await run('readwrite', store => {
          for (const [d, value] of content)
            store.put({value: value instanceof Uint8Array ? value.slice() : value, size: sizeOf(value), time: now}, d);
        });
        await run('readwrite', async store => {
          const rows = [];
          await new Promise((resolve, reject) => {
            const cursor = store.openCursor();
            cursor.onsuccess = () => { const c = cursor.result; if (!c) return resolve(); rows.push([c.key, c.value.size, c.value.time]); c.continue(); };
            cursor.onerror = () => reject(cursor.error);
          });
          rows.sort((a, b) => a[2] - b[2]);
          let total = rows.reduce((n, r) => n + r[1], 0), parts = rows.length;
          for (const [key, size] of rows) {
            if (total <= STORE_BYTES && parts <= STORE_PARTS) break;
            store.delete(key); total -= size; parts--;
          }
        });
        return true;
      } catch { return false; }
    },
    async remove(digests) {
      if (!indexedDB) return;
      try { await run('readwrite', store => { for (const d of digests) store.delete(d); }); } catch {}
    },
    // Remove every part not in `keep()` (a Set of SHA-256), asked inside the transaction: a list another tab wrote
    // before its parts were stored is read, and parts stored after it are not touched.
    async retain(keep) {
      if (!indexedDB) return;
      try {
        await run('readwrite', store => new Promise((resolve, reject) => {
          const keeping = keep(), cursor = store.openKeyCursor();
          cursor.onsuccess = () => { const c = cursor.result; if (!c) return resolve(); if (!keeping.has(c.key)) store.delete(c.key); c.continue(); };
          cursor.onerror = () => reject(cursor.error);
        }));
      } catch {}
    },
  };
}
