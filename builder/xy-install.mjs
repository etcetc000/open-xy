// What the Connect mode writes to an OP–XY in XY Forever's menu (connect.mjs has its screens): the build as its own
// Open-XY in the library, its machines and extensions, and what starts. `client` is xy-forever.mjs, `connection` an open
// one, `device` what connect.mjs readDevice read just before.
import {LAYOUT_FORMAT, ownPages, packagedNumbers, preferred, readLayout, usableNumbers} from './core.mjs';

// What every published Open-XY without the loader left in the top folder: its build's machine numbers and file hashes.
const LAYOUT = '/yaffs2/layout.json', BUILD = '/yaffs2/build.json', BUILD_FORMAT = 'opxy-kit-build/1';
const PROJECTS = '/fat32/projects/user';
const utf8 = new TextEncoder();
// While an install is under way: which firmware is to start afterwards (null: Open-XY). A cable pulled while the firmware
// is replaced leaves OP-XY 1.2.1 as that, so the choice is kept in this browser until the install is finished, for that
// OP–XY and the Open-XY it writes over, and for a day at most. With it the images (SHA-256) that Open-XY can have meanwhile:
// the one written over, for which the person has given their word where that was needed, and the new one.
const UNFINISHED_KEY = 'open-xy-unfinished-install', UNFINISHED_MS = 24 * 3600_000;
// The Open-XY firmwares this browser installed, by their image's SHA-256: Install writes over these without asking. And
// the mod files it sent, by the CRC-32 in their header, which a plan doesn't name as someone else's.
const INSTALLED_KEY = 'open-xy-installed', INSTALLED_LIMIT = 20, FILES_KEY = 'open-xy-installed-files', FILES_LIMIT = 500;

// An OP–XY as far as an install can tell it from another: its library's firmwares that Install leaves alone. Web Serial
// shows no serial number, so two with the same firmwares are alike.
export const deviceKey = ({library}) => library.filter(entry => entry.kind !== 'open-xy').map(entry => entry.id).sort().join();

// The unfinished install of `device`: null when it was for another OP–XY or Open-XY, which keeps it for when
// that one is back. Only its age and a finished install drop it.
function begun(storage, device, now = Date.now()) {
  let kept;
  try { kept = JSON.parse(storage.getItem(UNFINISHED_KEY)); } catch { return null; }
  if (!kept || !(kept.startup === null || typeof kept.startup === 'string')) return null;
  if (!(now - kept.at >= 0 && now - kept.at < UNFINISHED_MS)) { forget(storage); return null; }
  const entry = device.openXy?.id ?? null;
  // Either is null where a first install was cut, or one that had taken the old Open-XY out and not yet put the new one in.
  return kept.device === deviceKey(device) && (kept.entry === entry || kept.entry === null || entry === null) ? kept : null;
}
// Its choice of what starts.
export function unfinished(storage, device, now) {
  const kept = begun(storage, device, now);
  return kept && {startup: kept.startup};
}
const begunImages = (storage, device) => { const images = begun(storage, device)?.images; return Array.isArray(images) ? images : []; };
// `entry`, `name` and `was`: the Open-XY written over, the name it is to have, and what it was called with its version.
const remember = (storage, startup, device, images, entry = device.openXy?.id ?? null, name = null, was = null) => {
  const known = [...begunImages(storage, device), ...images].filter(Boolean);
  try { storage.setItem(UNFINISHED_KEY, JSON.stringify({startup, device: deviceKey(device), entry, name, was, images: [...new Set(known)], at: Date.now()})); } catch {}
};
const forget = storage => { try { storage.removeItem(UNFINISHED_KEY); } catch {} };
function installed(storage) {
  try { const images = JSON.parse(storage.getItem(INSTALLED_KEY)); return Array.isArray(images) ? images : []; } catch { return []; }
}
export function installedFiles(storage) {
  try { const crcs = JSON.parse(storage.getItem(FILES_KEY)); return Array.isArray(crcs) ? crcs : []; } catch { return []; }
}
function keepInstalled(storage, image, crcs) {
  try {
    storage.setItem(INSTALLED_KEY, JSON.stringify([image, ...installed(storage).filter(held => held !== image)].slice(0, INSTALLED_LIMIT)));
    storage.setItem(FILES_KEY, JSON.stringify([...new Set([...crcs, ...installedFiles(storage)])].slice(0, FILES_LIMIT)));
  } catch {}
}
// A mod file's CRC-32, as its header, the kit's index and the client give it.
const crcOf = data => new DataView(data.buffer, data.byteOffset).getUint32(12, true).toString(16).padStart(8, '0');

// An older Open-XY as the menu names it, without the "Old " giveWay puts there.
export const olderLabel = (client, entry) => client.firmwareName({...entry, name: entry.name?.replace(/^Old (Open-XY)( \d+)?$/, '$1')});

// A refusal, with nothing written: the screen connect.mjs shows for it, and that screen's line where it has none.
export const refusal = (state, detail) => Object.assign(new Error(detail ?? state), {state, detail});

// The firmware that is to start afterwards; null: Open-XY, as after a first install or in place of one in `gone` (ids).
export function startupAfter({library, startup, openXy}, kept, gone = []) {
  if (!kept && !openXy) return null;
  const id = kept ? kept.startup : startup;
  return library.some(entry => entry.id === id) && id !== openXy?.id && !gone.includes(id) ? id : null;
}

// The image of a library entry, by its record's SHA-256; null: unknown.
async function imageOf(client, connection, id) {
  try { return JSON.parse(new TextDecoder().decode(await connection.readFile(`${client.LIBRARY_ROOT}/${id}/manifest.json`))).sha256 ?? null; }
  catch (error) { if (client.isXyfError(error) && !client.isXyfError(error, 'not_found')) throw error; return null; }
}

// Whether writing over the Open-XY that loads from files needs the person's word: it holds other files than `bundle`,
// and its image isn't one this browser installed, or began to. It may be a build of someone's own.
export async function unknownOpenXy(client, connection, device, bundle, storage) {
  const {openXy} = device;
  if (!openXy || await sameFirmware(client, connection, openXy.id, bundle)) return false;
  const image = await imageOf(client, connection, openXy.id);
  return !image || ![...installed(storage), ...begunImages(storage, device)].includes(image);
}

// What XY Forever's own add refuses only once the page may have written (its activeSwitchPlan and checkOfficialContent,
// read the same way): a damaged content record, no official entry to switch to meanwhile for an Open-XY whose content is in
// place or a content switch that was cut (which the add finishes when there is one), or content at an official path.
async function checkAdd(client, connection, {library, openXy}, bundle) {
  const read = path => connection.readFile(path).catch(error => { if (client.isXyfError(error, 'not_found')) return null; throw error; });
  const list = await read(`${client.LIBRARY_ROOT}/${client.STOCK_ID}/content.sha256`);
  const official = new Set(list ? new TextDecoder().decode(list).split('\n').map(line => line.slice(66)).filter(Boolean) : []);
  const clash = [...bundle.content.keys()].find(rel => rel !== 'op1_factory.json' && official.has(rel));
  if (clash) throw new Error(`content/${clash} would replace a file of the official OS.`);
  if (!openXy) return;
  const record = await read(client.CONTENT_STATE), head = record && client.contentStateHead(record);
  if (record && !head) throw refusal('repair');
  const cut = head ? head.state === 'switching' : await read(client.CONTENT_STATE_OLD) !== null;
  if ((cut || head?.state === 'installed' && head.entry === openXy.id) &&
    !library.some(entry => !entry.pending && (entry.id === client.STOCK_ID || entry.kind === 'official'))) throw refusal('official');
}

// The ID XY Forever gives a new firmware of that name (its client's userId), as far as `library` tells the IDs taken.
function idFor(name, library) {
  const slug = name.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 22).replace(/-+$/, '') || 'firmware';
  for (let n = 1;; n++) { const id = `user-${slug}${n === 1 ? '' : '-' + n}`; if (!library.some(entry => entry.id === id)) return id; }
}

// The name for a new Open-XY. A cable pulled between the two renames of XY Forever's swap left none, with a client up to
// 4d3ff9ab, of the one written over (`kept`, unfinished's): it comes back under the name it was to have, or under the
// one that gives it its ID back, which the workspace XY Forever parks its open project in goes by. `taken`: the names other firmwares keep.
function newName(client, library, taken, bundle, kept) {
  const name = client.defaultOpenXyName(bundle, taken);
  if (!kept?.entry) return name;
  const free = [kept.name, name].filter(one => one && !client.nameRefusal(one) && !taken.some(other => other.toLowerCase() === one.toLowerCase()));
  return free.find(one => idFor(one, library) === kept.entry) ?? free[0] ?? name;
}

// Why nothing can be written, as far as the OP–XY alone says.
export function refuse(client, {openXy, library}) {
  if (!openXy && library.length >= client.protocol.MAX_LIBRARY) throw refusal('full');
}

// Whether mods can be sent alone. Settings of a newer version, a name of another one and whatever a crash, a cut install or
// a delete mark left are seen to with the firmware (the client's addOpenXyFirmware).
function settled({openXy, marked, mods, state}, {version}) {
  let skipped = {};
  try { skipped = JSON.parse(new TextDecoder().decode(state)).skipped ?? {}; } catch {}
  return openXy?.version === version && !marked.includes(openXy.id) && !mods.held && mods.settings.state !== 'newer' &&
    !Object.values(skipped).some(skip => skip?.crc32 && skip.reason);  // a later version's own stay
}

// The library entry holds this very os.ldr and content; its mods are not part of it.
async function sameFirmware(client, connection, id, bundle) {
  let list;
  try { list = await connection.readFile(`${client.LIBRARY_ROOT}/${id}/files.sha256`); }
  catch (error) { if (client.isXyfError(error, 'not_found')) return false; throw error; }
  const held = new TextDecoder().decode(list).split('\n').filter(line => line && !line.endsWith('  manifest.json'));
  const files = [['os.ldr', bundle.osLdr], ...[...bundle.content].map(([path, data]) => ['content/' + path, data])];
  const lines = await Promise.all(files.map(async ([path, data]) => `${client.hex(await client.sha256(data))}  ${path}`));
  return held.length === lines.length && lines.every(line => held.includes(line));
}

const sizes = files => [...files].reduce((sum, data) => sum + data.length, 0);
const mb = bytes => Math.ceil(bytes / 1e6) + ' MB';

// Room for the new files beside what they replace, and for the content's working copy. `freed`: the bytes of files deleted first.
async function checkSpace(client, connection, {mods}, bundle, firmware, freed) {
  const held = new Map(mods.files.map(file => [file.id, file.crc32]));
  const sent = [...bundle.mods].filter(([id, data]) => held.get(id) !== crcOf(data)).map(([, data]) => data);
  const needs = sizes(sent) + (firmware ? bundle.osLdr.length + 2 * sizes(bundle.content.values()) : 0);
  const free = await client.freeSpace(connection) + freed;
  if (needs > free) throw refusal('space', `This needs ${mb(needs)} and your OP–XY has ${Math.floor(free / 1e6)} MB free.`);
}

// A JSON file on the OP–XY; null: not there, or not JSON.
async function readJson(client, connection, path) {
  let data;
  try { data = await connection.readFile(path); }
  catch (error) { if (client.isXyfError(error, 'not_found')) return null; throw error; }
  try { return JSON.parse(new TextDecoder().decode(data)); } catch { return null; }
}

// An older Open-XY's `numbers`, to go beside those in `held`. A project names a machine by its engine, effect or player
// number alone, so one whose page another machine has here keeps that number and gets a free page.
export function repaged(kit, held, numbers) {
  const pages = ownPages(kit), {effect_page: effect, sample_pages: samples} = kit.profile.identities;
  const theirs = new Set([...Object.values(held), ...Object.values(kit.fixed)].map(({page}) => page));
  const taken = new Set([...theirs, ...Object.values(numbers ?? {}).map(({page}) => page)]);
  return Object.fromEntries(Object.entries(numbers ?? {}).map(([id, own]) => {
    if (!theirs.has(own.page) || [effect, ...samples].includes(own.page) || Object.hasOwn(held, id) || Object.hasOwn(kit.fixed, id)) return [id, own];
    const page = preferred(pages, id).find(free => !taken.has(free));
    taken.add(page);
    return [id, page === undefined ? own : {...own, page}];
  }));
}

// A layout.json's numbers that a build here can go on from, machine by machine: one of a malformed name or kind, or that
// no build could keep, is left out; those with fixed numbers have those anyway. Null: not a layout for this OS.
function keptNumbers(kit, layout) {
  if (layout?.format !== LAYOUT_FORMAT || !layout.machines || typeof layout.machines !== 'object' || Array.isArray(layout.machines)) return null;
  const read = machines => { try { readLayout(kit, {...layout, selected: undefined, machines}); return true; } catch { return false; } };
  if (!read({})) return null;
  return usableNumbers(kit, repaged(kit, {}, Object.fromEntries(Object.entries(layout.machines).filter(([name, identity]) => read({[name]: identity})))));
}

// The layout beside `build`, when both are of the firmware whose os.ldr has this SHA-256 and fit together; else null: they
// can be left from another build. Its numbers are checked one by one: `lost` are the machines built in whose numbers
// can't be kept.
function layoutOf(kit, image, layout, build) {
  if (!image || build?.format !== BUILD_FORMAT || build.files?.['os.ldr'] !== image || !Array.isArray(layout?.selected) ||
    layout.reserved_bytes !== build.reserved_bytes) return null;
  const built = Object.keys(build.files).map(path => /^content\/(?:presets|display)\/([^/.]+)/.exec(path)?.[1]).filter(Boolean);
  const extensions = Array.isArray(layout.extensions) ? layout.extensions : [];
  if (!built.every(id => layout.selected.includes(id) || extensions.includes(id))) return null;
  const machines = keptNumbers(kit, layout);
  if (!machines) return null;
  return {machines, selected: layout.selected, extensions, lost: layout.selected.filter(id => !Object.hasOwn(machines, id) && !Object.hasOwn(kit.fixed ?? {}, id))};
}

// The Open-XY firmwares without the loader, each with its name as the menu shows it, its image's SHA-256 and its layout
// (null: unknown); `maybe` are firmwares of unknown kind (XY Forever's "Previous OS"), which count when their image is the
// one build.json names. `own`: the machines and extensions in it that this site doesn't have. `loose`: the numbers of a
// layout.json that is of no firmware there (null: none), which projects made with an earlier Open-XY may still use.
export async function readOlder(client, connection, kit, entries, maybe = []) {
  const build = await readJson(client, connection, BUILD), layout = await readJson(client, connection, LAYOUT);
  const known = new Set([kit.machines, kit.packages?.packages, kit.extensions].flatMap(list => list ?? []).map(({id}) => id));
  const older = [];
  for (const entry of [...entries, ...maybe]) {
    const image = (await readJson(client, connection, `${client.LIBRARY_ROOT}/${entry.id}/manifest.json`))?.sha256 ?? null;
    if (!entries.includes(entry) && !(image && image === build?.files?.['os.ldr'])) continue;
    const its = layoutOf(kit, image, layout, build);
    older.push({...entry, label: olderLabel(client, entry), image, layout: its,
      own: its && [...its.selected, ...its.extensions].filter(id => !known.has(id))});
  }
  const loose = older.some(entry => entry.layout) ? null : keptNumbers(kit, layout);
  return {older, loose: loose && Object.keys(loose).length ? loose : null};
}

// XY Forever deletes a firmware's workspace, the project open in it, with the firmware. Unless nothing would be lost, that
// project is first saved among the others, and so is the one parked in its workspace; their names. They say the version
// ("Open-XY 0.0.8"), without the number XY Forever adds to a name that is taken ("Open-XY 2"). Beside a workspace.openxy
// there can be a workspace.xy, which stock or an older Open-XY saved: another project.
async function saveOpenProject(client, connection, {id, name: called, label, ...entry}) {
  label = /^(Old )?Open-XY( \d+)?$/.test(called) ? client.firmwareName({...entry, id, name: 'Open-XY'}) : label;
  const record = await readJson(client, connection, '/yaffs2/xy-forever/workspace-state.json') ?? {};
  const open = {active: record.entry, parking: record.from, restoring: record.to}[record.state] === id;
  const list = async folder => {
    try { return await connection.listDir(folder); }
    catch (error) { if (client.isXyfError(error, 'not_found')) return null; throw error; }
  };
  const saved = [];
  const folders = [...(open ? ['/fat32/projects'] : []), '/fat32/xy-forever/workspaces/' + id];
  for (const [folder, ending] of folders.flatMap(folder => ['.openxy', '.xy'].map(ending => [folder, ending]))) {
    const files = await list(folder) ?? [], project = files.find(file => file.name === 'workspace' + ending);
    if (!project) continue;
    const user = await list(PROJECTS), there = user ?? [], hash = async (path, size) => client.hex(await connection.fileSha256(path, size));
    // The same as the file here of that name, by size and SHA-256.
    const same = async (file, name) => {
      const held = there.find(other => other.name === name);
      return held?.size === file.size && await hash(`${PROJECTS}/${name}`, held.size) === await hash(`${folder}/${file.name}`, file.size);
    };
    const endings = ending === '.xy' ? ['.oxy', '@players.oxy', '.xy'] : [ending];
    const parts = endings.map(end => [end, files.find(file => file.name === 'workspace' + end)]).filter(([, file]) => file);
    for (let n = 1;; n++) {
      const name = `From ${label.replace(/[^\w .-]/g, '')}${n === 1 ? '' : ' ' + n}`;
      if (await same(project, name + ending)) { saved.push(name); break; }
      // Taken, unless by the parts of this project that a cut copy left (all but the project, which goes last).
      const taken = there.filter(file => file.name.startsWith(name + '.') || file.name.startsWith(name + '@'));
      let ours = !taken.some(file => file.name === name + ending);
      for (const file of taken) ours &&= await (async () => { const part = parts.find(([end]) => name + end === file.name); return Boolean(part) && same(part[1], file.name); })();
      if (taken.length && !ours) continue;
      if (!user) await connection.makeDir(PROJECTS);
      // The project last: with it, all of it is there.
      for (const [end, file] of parts)
        if (!taken.some(held => held.name === name + end)) await connection.copyFile(`${folder}/${file.name}`, `${PROJECTS}/${name}${end}`, {size: file.size});
      saved.push(name); break;
    }
  }
  return saved;
}

// Marks `entries` for deletion, as XY Forever's own Firmware page does: its next start puts the new Open-XY's files in
// place of theirs, then deletes them, and goes on after a power cut. Resolves with the names of the projects saved.
// One whose project can't be copied (too large for the room left, say) stays, with why, in `kept`: marking it would
// delete that project, and trying again would fail the same way.
async function removeOlder(client, connection, entries) {
  const projects = [], kept = [];
  for (const entry of entries) {
    try { projects.push(...await saveOpenProject(client, connection, entry)); }
    catch (error) {
      if (client.isXyfError(error, 'disconnected', 'timeout', 'in_use')) throw error;
      kept.push({id: entry.id, why: client.isXyfError(error) ? client.fileReason(error) : error.message || String(error)});
    }
  }
  const going = entries.filter(entry => !kept.some(({id}) => id === entry.id));
  if (going.length) {
    await client.savePackChanges(connection, going.map(entry => ({pack: {id: entry.id}, change: 'delete'})), []);
    const {base, write, packs} = await client.configGet(connection);
    if (write !== 'saved' || going.some(entry => entry.id === base || !packs.deleted.includes(entry.id)))
      throw new Error('The OP–XY didn’t save it.');
  }
  return {projects, kept};
}

// Deletes layout.json and build.json once they are of no use: of no firmware that stays (`images`: those' SHA-256), and
// with every number in the file the loader reads.
async function clearLayout(client, connection, images, rules) {
  const build = await readJson(client, connection, BUILD);
  if (build?.format !== BUILD_FORMAT || images.some(image => !image || image === build.files?.['os.ldr'])) return;
  const layout = await readJson(client, connection, LAYOUT);
  if (layout) {
    const numbers = (await readJson(client, connection, '/yaffs2/open-xy/state.json'))?.numbers ?? {};
    if (layout.format !== LAYOUT_FORMAT ||
      !Object.keys(packagedNumbers(layout.machines, Object.keys(layout.machines ?? {}), rules)).every(id => Object.hasOwn(numbers, id))) return;
    await connection.deleteFile(LAYOUT);
  }
  await connection.deleteFile(BUILD);
}

// Gives the library entry `id` another name by writing over its manifest.json, and that file's line in files.sha256
// first. Not XY Forever's renameFirmware: that moves the whole folder away and a copy into its place, and a cable pulled
// between the two loses the firmware, here the one that starts. Each of these writes takes effect at once and whole, and
// a start reads only manifest.json, so it works after either; the next install writes both again.
async function rename(client, connection, id, name) {
  const root = `${client.LIBRARY_ROOT}/${id}`, read = async file => new TextDecoder().decode(await connection.readFile(`${root}/${file}`));
  const manifest = utf8.encode(JSON.stringify({...JSON.parse(await read('manifest.json')), name}) + '\n');
  const list = await read('files.sha256'), line = /^[0-9a-f]{64}(?=  manifest\.json$)/m;
  if (!line.test(list)) throw new Error('This firmware’s file list is damaged.');
  await connection.writeFile(`${root}/files.sha256`, utf8.encode(list.replace(line, client.hex(await client.sha256(manifest)))));
  await connection.writeFile(`${root}/manifest.json`, manifest);
}

// One that goes at the next start keeps its name until then, and XY Forever wants each name once: it becomes "Old Open-XY".
async function giveWay(client, connection, library, name, gone) {
  const taken = new Set(library.map(entry => entry.name.toLowerCase()));
  for (const entry of library.filter(entry => gone.includes(entry.id) && entry.name.toLowerCase() === name.toLowerCase())) {
    let old = 'Old Open-XY';
    for (let n = 2; taken.has(old.toLowerCase()); n++) old = 'Old Open-XY ' + n;
    await rename(client, connection, entry.id, old); taken.add(old.toLowerCase());
  }
}

// The OP–XY stores its startup firmware a few seconds after it takes it: switched off before, it would start the old one.
async function untilStored(client, connection) {
  for (let i = 0;; i++) {
    const {write} = await client.configGet(connection);
    if (write === 'failed' || i === 150) throw new Error('The OP–XY didn’t save what starts. Try again.');
    if (write !== 'writing') return;
    await connection.pause(200);
  }
}

// Puts `bundle` (parseOpenXyZip) on the OP–XY and turns its mods on. When only machines differ, only those are sent.
// `packaged`: the IDs this site has files for; one that is on and not in the bundle is turned off. Any other mod, the
// options and the numbers stay. `updates`: files for mods that are there, which stay on or off as they are. `removeMods`:
// the IDs whose files are deleted. onProgress(share): 0 to 1 of the whole. `remove`: the older ones it replaces, which go
// last, once Open-XY is whole and set to start; `numbers` are the machine numbers after the build and `rules` the kit's
// for them. Resolves with what became of the older ones: {removed: false when they couldn't be marked, which the next
// install does, projects: the names of those saved}.
export async function writeBuild(client, connection, device, bundle, {packaged, storage, onProgress = () => {}, updates = new Map(), removeMods = [],
  remove = [], numbers = {}, rules = null}) {
  refuse(client, device);
  const {openXy, library} = device, turnOn = [...bundle.mods.keys()], kept = begun(storage, device);
  const gone = [...remove.map(entry => entry.id), ...device.marked ?? []], startup = startupAfter(device, kept, gone);
  // Also the numbers of the older ones' machines that aren't chosen now, so no other machine gets one that a project may name.
  const old = packagedNumbers(numbers, [...(device.others ?? []).map(({layout}) => layout?.machines), device.loose].flatMap(machines => Object.keys(machines ?? {})), rules);
  bundle = {...bundle, numbers: new Map([...Object.entries(old).map(([id, {page, ...own}]) =>
    [id, {pool: Object.keys(own)[0], number: Object.values(own)[0], page}]), ...bundle.numbers])};
  const firmware = !settled(device, bundle) || !await sameFirmware(client, connection, openXy.id, bundle);
  // Every refusal before the first write: what XY Forever's own add would refuse too.
  const why = firmware && client.firmwareRefusal(bundle.osLdr);
  if (why) throw new Error('This build isn’t an OP–XY firmware: ' + why);
  // A name that ends in a version gets a new one with the update, as the client does it; those in `gone` give theirs up.
  const names = without => library.filter(({id}) => id !== openXy?.id && !without.includes(id)).map(entry => entry.name);
  const nameFor = without => openXy ? client.updatedOpenXyName(openXy.name, names(without)) : newName(client, library, names(without), bundle, kept);
  let name = nameFor(gone);
  if (!openXy && client.nameRefusal(name)) throw new Error(client.nameRefusal(name));
  if (firmware) await checkAdd(client, connection, device, bundle);
  const freed = device.mods.files.filter(file => removeMods.includes(file.id)).reduce((sum, file) => sum + file.size, 0);
  await checkSpace(client, connection, device, {...bundle, mods: new Map([...bundle.mods, ...updates])}, firmware, freed);
  await client.checkMods(connection, turnOn);
  // XY Forever's add of one in place refuses when the OP–XY can't save what starts: so do the writes before it.
  if (firmware && openXy) await untilStored(client, connection);
  const image = client.hex(await client.sha256(bundle.osLdr));
  remember(storage, startup, device, [openXy && await imageOf(client, connection, openXy.id), image], openXy?.id ?? kept?.entry ?? null, name,
    openXy ? olderLabel(client, openXy) : kept?.was ?? null);
  // Not yet over a newer version's settings: once this one's are in their place.
  const deleted = !removeMods.length || await client.removeMods(connection, removeMods);

  // Bytes for what is sent; putting a firmware's content in place counts as half a megabyte.
  const updateBytes = sizes(updates.values()), modBytes = sizes(bundle.mods.values()), content = 5e5;
  const firmwareBytes = firmware ? bundle.osLdr.length + sizes(bundle.content.values()) : 0;
  const total = updateBytes + modBytes + firmwareBytes + (firmware && openXy ? 2 * content : 0) || 1;
  const at = {mods: 0, 'restore-official': modBytes, upload: modBytes + (openXy ? content : 0), 'install-content': total - updateBytes - content, updates: total - updateBytes};
  let shown = 0;  // a mod removed before is sent last
  const report = (kind, bytes) => onProgress(shown = Math.max(shown, Math.min(1, (at[kind] + bytes) / total)));

  // A pulled cable ends the install, which goes on later. Anything else is left at that: what matters is done without it.
  const attempt = async work => {
    try { await work(); return true; }
    catch (error) { if (client.isXyfError(error, 'disconnected', 'timeout', 'in_use')) throw error; return false; }
  };
  // One an earlier client lost in a cut swap that comes back under another ID: the project open in it, which XY Forever
  // parks under the old one, is saved among the others. Where that fails it stays in the old one's workspace folder.
  const back = [];
  if (!openXy && kept?.entry && idFor(name, library) !== kept.entry)
    await attempt(async () => back.push(...await saveOpenProject(client, connection, {id: kept.entry, label: kept.was ?? 'Open-XY'})));
  if (firmware && !await attempt(() => giveWay(client, connection, library, name, gone))) name = nameFor([]);
  let id = openXy?.id, taken = true;
  if (firmware) {
    ({id} = await client.addOpenXyFirmware(connection, bundle, openXy ? {replace: id} : {name}, {turnOn,
      onStage: ({kind, done, total: size, fraction}) => report(kind, kind === 'mods' ? done
        : kind === 'upload' ? done / size * firmwareBytes : (fraction ?? 0) * content)}));
  } else taken = await client.updateMods(connection, bundle, {turnOn, onProgress: done => report('mods', done)});
  // After XY Forever's add, which may still refuse: a file for an Open-XY that isn't there won't load.
  if (updates.size) await client.sendMods(connection, updates, {onProgress: done => report('updates', done)});
  const off = packaged.filter(mod => device.mods.settings.on.has(mod) && !turnOn.includes(mod) && !removeMods.includes(mod));
  if (taken && off.length) taken = await client.setMods(connection, new Map(off.map(mod => [mod, false])));
  if (taken && !deleted) taken = await client.removeMods(connection, removeMods);
  if (!taken) throw new Error('The OP–XY didn’t take the mod settings.');
  // The first one is to start, and so is the one a cut install was for.
  if ((await client.configGet(connection)).base !== (startup ?? id)) await client.setStartup(connection, startup ?? id);

  const result = {removed: true, projects: back, kept: []};
  result.removed = await attempt(async () => {
    if (!remove.length) return;
    const {projects, kept} = await removeOlder(client, connection, remove);
    result.projects.push(...projects); result.kept = kept;
  });
  const staying = (device.others ?? []).filter(entry => !gone.includes(entry.id) || result.kept.some(({id}) => id === entry.id));
  if (result.removed) await attempt(() => clearLayout(client, connection, staying.map(entry => entry.image), rules));
  await untilStored(client, connection);
  forget(storage);
  keepInstalled(storage, image, [...bundle.mods.values(), ...updates.values()].map(crcOf));
  return result;
}

// Starts Open-XY; the OP–XY leaves the menu, and `connection` is closed. Another firmware that is set to start stays set.
export async function startOpenXy(client, connection, {openXy, startup}, onProgress) {
  if (openXy.id === startup) return client.startFirmware(connection, {onProgress});
  const fields = {version: 1, mode: 2, id: openXy.id};
  const body = client.protocol.encodeMenuConvergeRequest({...fields, sha256: new Uint8Array(32)}).subarray(0, -32);
  await connection.call('menu.converge', {...fields, sha256: await client.sha256(body)});
  // As XY Forever's own start: it has failed once the OP–XY neither boots nor works on it for 10 s; and after 10 minutes.
  for (let waited = 0, idle = 0; connection.connected; waited += 250, idle += 250) {
    if (idle > 10_000 || waited > 600_000) throw new Error('Open-XY didn’t start in time.');
    try {
      const {state, reason} = await client.sequenceReport(connection);
      if (state === 'stopped') throw new Error(reason || 'The OP–XY stayed in its menu.');
      if (state !== 'running') break;
      idle = 0;
    } catch (error) {
      if (client.isXyfError(error, 'disconnected', 'booting')) break;
      if (!client.isXyfError(error, 'busy', 'not_found')) throw error;
    }
    await connection.pause(250);
  }
  if (!await connection.link.waitClosed(10_000)) await connection.close();
}

// The official .tfw, for an OP–XY without its copy of OS 1.2.1: true once it is unpacked, false when that waits for
// the next start.
export async function addOs(client, connection, data, onProgress) {
  if (client.firmwareTfw(data)?.id !== client.STOCK_ID) throw new Error('That isn’t the official 1.2.1 .tfw.');
  const {id, outcome} = await client.addFirmwareTfw(connection, data, {onProgress: (done, total) => onProgress(done / total * .5)});
  if (outcome === 'installed') return true;
  if (outcome === 'repair') return false;
  const {ready, queued, reason} = await client.importQueuedFirmware(connection, id, {onProgress: share => onProgress(.5 + (share ?? 0) / 2)});
  if (!ready && !queued) throw new Error(reason);
  return ready;
}
