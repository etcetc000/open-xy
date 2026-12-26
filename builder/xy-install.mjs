// What the Connect mode writes to an OP–XY in XY Forever's menu (connect.mjs has its screens): the build as its own
// Open-XY in the library, its machines and extensions, and what starts. `client` is xy-forever.mjs, `connection` an open
// one, `device` what connect.mjs readDevice read just before.
import {packagedNumbers, parseState, seedState} from './core.mjs';

const STATE = '/yaffs2/open-xy/state.json';
const utf8 = new TextEncoder();
// While an install is under way: which firmware is to start afterwards (null: Open-XY). A cable pulled while the firmware
// is replaced leaves OP-XY 1.2.1 as that, so the choice is kept in this browser until the install is finished, for that
// OP–XY and the Open-XY it writes over, and for a day at most.
const UNFINISHED_KEY = 'open-xy-unfinished-install', UNFINISHED_MS = 24 * 3600_000;
// The Open-XY firmwares this browser installed, by their image's SHA-256: Install writes over these without asking. And
// the mod files it sent, by the CRC-32 in their header, which a plan doesn't name as someone else's.
const INSTALLED_KEY = 'open-xy-installed', INSTALLED_LIMIT = 20, FILES_KEY = 'open-xy-installed-files', FILES_LIMIT = 500;

// An OP–XY as far as an install can tell it from another: its library's firmwares that Install leaves alone. Web Serial
// shows no serial number, so two with the same firmwares are alike.
export const deviceKey = ({library}) => library.filter(entry => entry.kind !== 'open-xy').map(entry => entry.id).sort().join();

// The unfinished install's choice for `device`: none when it was for another OP–XY or Open-XY, which keeps it for when
// that one is back. Only its age and a finished install drop it.
export function unfinished(storage, device, now = Date.now()) {
  let kept;
  try { kept = JSON.parse(storage.getItem(UNFINISHED_KEY)); } catch { return null; }
  if (!kept || !(kept.startup === null || typeof kept.startup === 'string')) return null;
  if (!(now - kept.at >= 0 && now - kept.at < UNFINISHED_MS)) { forget(storage); return null; }
  const entry = device.openXy?.id ?? null;
  return kept.device === deviceKey(device) && (kept.entry === entry || kept.entry === null && entry) ? {startup: kept.startup} : null;
}
const remember = (storage, startup, device) => {
  try { storage.setItem(UNFINISHED_KEY, JSON.stringify({startup, device: deviceKey(device), entry: device.openXy?.id ?? null, at: Date.now()})); } catch {}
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
const crcOf = data => new DataView(data.buffer, data.byteOffset).getUint32(12, true).toString(16).padStart(8, '0');

// A refusal, with nothing written: the screen connect.mjs shows for it, and that screen's line where it has none.
export const refusal = (state, detail) => Object.assign(new Error(detail ?? state), {state, detail});

// The entry's name in the library: "Open-XY", or "Open-XY 2" and so on beside another of that name, as XY Forever numbers
// its ids. On an update a name the person chose stays; one that names a version ("Open-XY 0.0.8") would be wrong.
export function entryName({library, openXy}) {
  if (openXy && !/^open-xy\s+v?\d/i.test(openXy.name)) return openXy.name;
  const taken = new Set(library.filter(entry => entry.id !== openXy?.id).map(entry => entry.name.toLowerCase()));
  for (let n = 1;; n++) {
    const name = n === 1 ? 'Open-XY' : 'Open-XY ' + n;
    if (!taken.has(name.toLowerCase())) return name;
  }
}

// The firmware that is to start afterwards; null: Open-XY, as after a first install.
export function startupAfter({library, startup, openXy}, kept) {
  if (kept) return library.some(entry => entry.id === kept.startup) && kept.startup !== openXy?.id ? kept.startup : null;
  return openXy && openXy.id !== startup ? startup : null;
}

// Whether writing over the Open-XY that loads from files needs the person's word: it holds other files than `bundle`,
// and its image isn't one this browser installed. It may be a build of someone's own.
export async function unknownOpenXy(client, connection, {openXy}, bundle, storage) {
  if (!openXy || await sameFirmware(client, connection, openXy.id, bundle)) return false;
  let image = null;
  try { image = JSON.parse(new TextDecoder().decode(await connection.readFile(`${client.LIBRARY_ROOT}/${openXy.id}/manifest.json`))).sha256 ?? null; }
  catch (error) { if (client.isXyfError(error) && !client.isXyfError(error, 'not_found')) throw error; }
  return !image || !installed(storage).includes(image);
}

// What XY Forever's own add refuses only once the page may have written (its activeSwitchPlan and checkOfficialContent,
// read the same way): a content switch left unfinished, an Open-XY whose content is in place with no official entry to
// switch to meanwhile, or content at an official path.
async function checkAdd(client, connection, {library, openXy}, bundle) {
  const read = path => connection.readFile(path).catch(error => { if (client.isXyfError(error, 'not_found')) return null; throw error; });
  const list = await read(`${client.LIBRARY_ROOT}/${client.STOCK_ID}/content.sha256`);
  const official = new Set(list ? new TextDecoder().decode(list).split('\n').map(line => line.slice(66)).filter(Boolean) : []);
  const clash = [...bundle.content.keys()].find(rel => rel !== 'op1_factory.json' && official.has(rel));
  if (clash) throw new Error(`content/${clash} would replace a file of the official OS.`);
  if (!openXy) return;
  const record = await read(client.CONTENT_STATE), head = record && client.contentStateHead(record);
  if (record ? !head || head.state === 'switching' : await read(client.CONTENT_STATE_OLD)) throw refusal('repair');
  if (head?.state === 'installed' && head.entry === openXy.id &&
    !library.some(entry => !entry.pending && (entry.id === client.STOCK_ID || entry.kind === 'official'))) throw refusal('official');
}

// Why nothing can be written, as far as the OP–XY alone says.
export function refuse(client, {mods, openXy, library}) {
  if (mods.settings.state === 'newer') throw refusal('newer');
  if (!openXy && library.length >= client.protocol.MAX_LIBRARY) throw refusal('full');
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

// Room for the new files beside what they replace, and for the content's working copy.
async function checkSpace(client, connection, {mods}, bundle, firmware) {
  const held = new Map(mods.files.map(file => [file.id, file.crc32]));
  const sent = [...bundle.mods].filter(([id, data]) => held.get(id) !== crcOf(data)).map(([, data]) => data);
  const needs = sizes(sent) + (firmware ? bundle.osLdr.length + 2 * sizes(bundle.content.values()) : 0);
  const free = await client.freeSpace(connection);
  if (needs > free) throw refusal('space', `This needs ${mb(needs)} and your OP–XY has ${Math.floor(free / 1e6)} MB free.`);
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

// The OP–XY stores its startup firmware a few seconds after it takes it: switched off before, it would start the old one.
async function untilStored(client, connection) {
  for (let i = 0;; i++) {
    const {write} = await client.configGet(connection);
    if (write === 'failed' || i === 150) throw new Error('The OP–XY didn’t save what starts. Try again.');
    if (write !== 'writing') return;
    await connection.pause(200);
  }
}

// Puts `bundle` (parseOpenXyZip) on the OP–XY. When only machines differ, only those are sent. `packaged`: the IDs this
// site has files for; one that is on and not chosen is turned off. Any other mod, the options and the numbers stay.
// onProgress(share): 0 to 1 of the whole. `numbers`: the machine numbers after the build, `rules` the kit's for them and
// `pages` the ones it may give (ownPages).
export async function writeBuild(client, connection, device, bundle, {packaged, storage, onProgress = () => {},
  numbers = {}, rules = null, pages = []}) {
  refuse(client, device);
  // Beside the numbers in `bundle`, those of machines on a stock page, which are to have a page of their own.
  const held = new Set(Object.values(numbers).map(({page}) => page)), free = pages.filter(page => !held.has(page));
  const seeded = seedState(device.state, {...Object.fromEntries([...bundle.numbers].map(([id, {pool, number, page}]) => [id, {[pool]: number, page}])),
    ...packagedNumbers(numbers, [...bundle.mods.keys()], rules)}, free);
  if (seeded) bundle = {...bundle, numbers: new Map(Object.entries(parseState(seeded).numbers)
    .map(([id, {page, ...own}]) => [id, {pool: Object.keys(own)[0], number: Object.values(own)[0], page}]))};
  const {openXy} = device, {settings} = device.mods;
  const startup = startupAfter(device, unfinished(storage, device));
  const firmware = !openXy || !await sameFirmware(client, connection, openXy.id, bundle);
  // Every refusal before the first write: what XY Forever's own add would refuse too.
  const why = firmware && client.firmwareRefusal(bundle.osLdr);
  if (why) throw new Error('This build isn’t an OP–XY firmware: ' + why);
  const name = entryName(device);
  if (!openXy && client.nameRefusal(name)) throw new Error(client.nameRefusal(name));
  if (firmware) await checkAdd(client, connection, device, bundle);
  await checkSpace(client, connection, device, bundle, firmware);
  await client.checkMods(connection, bundle.mods.keys());
  remember(storage, startup, device);

  // Bytes for what is sent; putting a firmware's content in place counts as half a megabyte.
  const modBytes = sizes(bundle.mods.values()), content = 5e5;
  const firmwareBytes = firmware ? bundle.osLdr.length + sizes(bundle.content.values()) : 0;
  const total = modBytes + firmwareBytes + (firmware && openXy ? 2 * content : 0) || 1;
  const at = {mods: 0, 'restore-official': modBytes, upload: modBytes + (openXy ? content : 0), 'install-content': total - content};
  const report = (kind, bytes) => onProgress(Math.min(1, (at[kind] + bytes) / total));

  // A pulled cable ends the install, which goes on later. Anything else is left at that: what matters is done without it.
  const attempt = async work => {
    try { await work(); return true; }
    catch (error) { if (client.isXyfError(error, 'disconnected', 'timeout', 'in_use')) throw error; return false; }
  };
  if (openXy && name !== openXy.name) await attempt(() => rename(client, connection, openXy.id, name));
  const off = packaged.filter(id => settings.on.has(id) && !bundle.mods.has(id)).map(id => [id, false]);
  let id = openXy?.id, changes = off;
  if (firmware) {
    const added = await client.addOpenXyFirmware(connection, bundle, openXy ? {replace: id} : {name}, {
      onStage: ({kind, done, total: size, fraction}) => report(kind, kind === 'mods' ? done
        : kind === 'upload' ? done / size * firmwareBytes : (fraction ?? 0) * content)});
    if (added.mods === 'kept') throw refusal('newer');
    id = added.id;
  } else {
    await client.sendMods(connection, bundle.mods, {onProgress: done => report('mods', done)});
    if (seeded) await connection.writeFile(STATE, seeded);
    changes = [...off, ...[...bundle.mods.keys()].map(mod => [mod, true])];
  }
  if (changes.length && !await client.setMods(connection, new Map(changes))) throw refusal('newer');
  // Replacing the firmware that ran last makes it the one that starts.
  if ((await client.configGet(connection)).base !== (startup ?? id)) await client.setStartup(connection, startup ?? id);
  await untilStored(client, connection);
  forget(storage);
  keepInstalled(storage, client.hex(await client.sha256(bundle.osLdr)), [...bundle.mods.values()].map(crcOf));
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
