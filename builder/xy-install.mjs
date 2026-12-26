// What the Connect mode writes to an OP–XY in XY Forever's menu (connect.mjs has its screens): the build as its own
// Open-XY in the library, its machines and extensions, and what starts. `client` is xy-forever.mjs, `connection` an open
// one, `device` what connect.mjs readDevice read just before.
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
// `entry` and `name`: the Open-XY written over, and the name it is to have.
const remember = (storage, startup, device, images, entry = device.openXy?.id ?? null, name = null) => {
  const known = [...begunImages(storage, device), ...images].filter(Boolean);
  try { storage.setItem(UNFINISHED_KEY, JSON.stringify({startup, device: deviceKey(device), entry, name, images: [...new Set(known)], at: Date.now()})); } catch {}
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

// A refusal, with nothing written: the screen connect.mjs shows for it, and that screen's line where it has none.
export const refusal = (state, detail) => Object.assign(new Error(detail ?? state), {state, detail});

// The firmware that is to start afterwards; null: Open-XY, as after a first install.
export function startupAfter({library, startup, openXy}, kept) {
  if (kept) return library.some(entry => entry.id === kept.startup) && kept.startup !== openXy?.id ? kept.startup : null;
  return openXy && openXy.id !== startup ? startup : null;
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

// The name for a new Open-XY. A cable pulled between the two renames of XY Forever's swap leaves none of the one written
// over (`kept`, unfinished's): it comes back under the name it was to have, or under the one that gives it its ID back,
// which the workspace XY Forever parks its open project in goes by.
function newName(client, library, bundle, kept) {
  const taken = library.map(entry => entry.name), name = client.defaultOpenXyName(bundle, taken);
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

// Room for the new files beside what they replace, and for the content's working copy.
async function checkSpace(client, connection, {mods}, bundle, firmware) {
  const held = new Map(mods.files.map(file => [file.id, file.crc32]));
  const sent = [...bundle.mods].filter(([id, data]) => held.get(id) !== crcOf(data)).map(([, data]) => data);
  const needs = sizes(sent) + (firmware ? bundle.osLdr.length + 2 * sizes(bundle.content.values()) : 0);
  const free = await client.freeSpace(connection);
  if (needs > free) throw refusal('space', `This needs ${mb(needs)} and your OP–XY has ${Math.floor(free / 1e6)} MB free.`);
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
// options and the numbers stay. onProgress(share): 0 to 1 of the whole.
export async function writeBuild(client, connection, device, bundle, {packaged, storage, onProgress = () => {}}) {
  refuse(client, device);
  const {openXy, library} = device, turnOn = [...bundle.mods.keys()], kept = begun(storage, device);
  const name = openXy ? null : newName(client, library, bundle, kept), startup = startupAfter(device, kept);
  const firmware = !settled(device, bundle) || !await sameFirmware(client, connection, openXy.id, bundle);
  // Every refusal before the first write: what XY Forever's own add would refuse too.
  const why = firmware && client.firmwareRefusal(bundle.osLdr);
  if (why) throw new Error('This build isn’t an OP–XY firmware: ' + why);
  if (name && client.nameRefusal(name)) throw new Error(client.nameRefusal(name));
  if (firmware) await checkAdd(client, connection, device, bundle);
  await checkSpace(client, connection, device, bundle, firmware);
  await client.checkMods(connection, turnOn);
  const image = client.hex(await client.sha256(bundle.osLdr));
  remember(storage, startup, device, [openXy && await imageOf(client, connection, openXy.id), image], openXy?.id ?? kept?.entry ?? null,
    name ?? client.updatedOpenXyName(openXy.name, library.filter(({id}) => id !== openXy.id).map(entry => entry.name)));

  // Bytes for what is sent; putting a firmware's content in place counts as half a megabyte.
  const modBytes = sizes(bundle.mods.values()), content = 5e5;
  const firmwareBytes = firmware ? bundle.osLdr.length + sizes(bundle.content.values()) : 0;
  const total = modBytes + firmwareBytes + (firmware && openXy ? 2 * content : 0) || 1;
  const at = {mods: 0, 'restore-official': modBytes, upload: modBytes + (openXy ? content : 0), 'install-content': total - content};
  let shown = 0;  // a mod removed before is sent last
  const report = (kind, bytes) => onProgress(shown = Math.max(shown, Math.min(1, (at[kind] + bytes) / total)));

  let id = openXy?.id, taken = true;
  if (firmware) {
    ({id} = await client.addOpenXyFirmware(connection, bundle, openXy ? {replace: id} : {name}, {turnOn,
      onStage: ({kind, done, total: size, fraction}) => report(kind, kind === 'mods' ? done
        : kind === 'upload' ? done / size * firmwareBytes : (fraction ?? 0) * content)}));
  } else taken = await client.updateMods(connection, bundle, {turnOn, onProgress: done => report('mods', done)});
  const off = packaged.filter(mod => device.mods.settings.on.has(mod) && !turnOn.includes(mod));
  if (taken && off.length) taken = await client.setMods(connection, new Map(off.map(mod => [mod, false])));
  if (!taken) throw new Error('The OP–XY didn’t take the mod settings.');
  // The first one is to start, and so is the one a cut install was for.
  if ((await client.configGet(connection)).base !== (startup ?? id)) await client.setStartup(connection, startup ?? id);
  await untilStored(client, connection);
  forget(storage);
  keepInstalled(storage, image, [...bundle.mods.values()].map(crcOf));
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
