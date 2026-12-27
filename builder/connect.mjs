// The site's Connect mode, at #connect. In place of step 1 it finds an OP–XY in XY Forever's menu, reads OS 1.2.1, its
// mods, their settings and the machine numbers, and fills the builder with them, writing nothing unless asked (OS 1.2.1
// from a .tfw). In place of step 4 it
// builds, installs (xy-install.mjs) and starts Open-XY. Both steps are one screen. The client (xy-forever.mjs,
// docs/builder.md) is loaded when it first opens; the single-file builder has neither.
import {interfaceRefusal, machineTitle, packageMachine, parseState, readContractJson, usableNumbers} from './core.mjs';
import {siteChannel} from './browser.mjs';
import * as Visuals from './visuals.mjs';
import {addOs, deviceKey, installedFiles, olderLabel, readOlder, refuse, repaged, startOpenXy, unfinished, unknownOpenXy, writeBuild} from './xy-install.mjs';

const XY_FOREVER = 'https://xy-forever.trappar.com';
// XY Forever's Install page, which leads back here (its app/from.ts knows both sites).
export const getXyForever = hostname => `${XY_FOREVER}/install/?from=${siteChannel(hostname) === 'beta' ? 'open-xy-beta' : 'open-xy'}`;
// Set once this browser has read an OP–XY: the page then opens at Connect.
const CONNECTED_KEY = 'open-xy-connected';
export function hasConnected() { try { return localStorage.getItem(CONNECTED_KEY) === 'true'; } catch { return false; } }
const MENU = 'Hold ▶ while switching it on to open the XY Forever menu. Then connect it by USB.';
const AGAIN = 'To change it later, switch on while holding ▶ and open this page.';
// Whether an older Open-XY stays, by its image's SHA-256, where the person said so in this browser.
const KEEP_KEY = 'open-xy-keep-older';
// XY Forever's menu (its docs/guide/menu.md): knob 2 on Home's firmware row picks the startup firmware, m4 boots it.
const BACK = 'To go back to the official OS, switch on while holding ▶, turn knob 2 on the firmware row to OP-XY 1.2.1 and press m4.';
// What to do from here on: nothing goes back to the official OS where that starts already.
const after = ({startup}) => startup === 'opxy-121' ? AGAIN : AGAIN + ' ' + BACK;
// An install cut by a pulled cable goes on by itself when the same OP–XY is back within this time; later it asks.
const RESUME_MS = 120_000;
// Open-XY starts by itself this long after an install that left nothing to decide.
const START_MS = 5_000;
// The protocol minor (1.x) the page needs: delete marks for any firmware, as removeOlder sets them (XY Forever's
// docs/protocol/cmd-config.md: since 1.49).
const NEEDS_MINOR = 49;
// The menu answers shortly after its port appears, and later still after a slow start.
const AFTER_PORT_MS = [0, 500, 2000, 5000];
// Another tab closing the port is no event.
const IN_USE_MS = 2000;

// Each state's title, line and buttons. `art` is what the drawing points out (visuals.device).
const STATES = {
  unsupported: {title: 'Use Chrome, Edge or Opera on a computer.', detail: 'This browser can’t connect to your OP–XY.'},
  idle: {title: 'Connect your OP–XY.', detail: MENU, action: 'Connect', art: {play: true}},
  // Straight from XY Forever's site: the OP–XY is on, in its menu and connected.
  back: {title: 'Now connect this page.', detail: 'XY Forever is ready. Keep your OP–XY on and connected, and choose it in your browser’s list.', action: 'Connect', art: {cable: true}},
  choosing: {title: 'Choose your OP–XY in the list.', detail: 'It may be called OP-XY Boot.', art: {cable: true}},
  connecting: {title: 'Connecting…', art: {cable: true}},
  asking: {title: 'Press m4 on your OP–XY.', detail: 'It asks you to allow this computer.', art: {module: 4}},
  reading: {title: 'Reading your OP–XY…', detail: 'Keep the cable connected.', art: {cable: true}},
  // Step 4: the chosen machines' files in their looks, fetched and rewritten before they are compared (whenPrepared).
  preparing: {title: 'Preparing machine files…', detail: 'Fetching each machine’s file in its look, to compare with your OP–XY.', art: {cable: true}},
  connected: {title: 'OP–XY connected.', art: {cable: true}},
  notChosen: {title: 'No OP–XY chosen.', detail: 'Not in the list? ' + MENU, action: 'Try again', art: {play: true}},
  noAnswer: {title: 'Your OP–XY isn’t in the XY Forever menu.', detail: 'Hold ▶ while switching it on.', action: 'Try again', art: {play: true}},
  inUse: {title: 'Your OP–XY is in use in another tab or app.', detail: 'Close it there. This page then connects by itself.', action: 'Try again', art: {cable: true}},
  // Disconnect was clicked: the port is free, and only Connect takes it again.
  disconnecting: {title: 'Disconnecting…', art: {cable: true}},
  disconnected: {title: 'Disconnected.', detail: 'Other apps can use your OP–XY now.', action: 'Connect', art: {cable: true}},
  lost: {title: 'Connection lost.', detail: 'Reconnect the cable, with your OP–XY in the XY Forever menu.', action: 'Connect', art: {cable: true}},
  declined: {title: 'You chose not to allow this computer.', detail: 'Unplug the cable and connect it again to be asked again.', action: 'Try again', art: {cable: true}},
  serialOff: {title: 'Turn on serial on your OP–XY.', detail: 'In the XY Forever menu: Settings → USB → USB mode → MTP + serial.', action: 'Try again'},
  outdated: {title: 'Update XY Forever first.', detail: 'Its menu on your OP–XY is too old for this page.',
    link: ['Update XY Forever', getXyForever], action: 'Try again'},
  noOs: {title: 'Get OS 1.2.1.', detail: 'Open-XY is made from your own copy.'},
  // OS 1.2.1's .tfw waits in XY Forever's inbox: only a start unpacks it.
  pending: {title: 'Unpack OS 1.2.1.', detail: 'It waits in XY Forever’s inbox. Your OP–XY unpacks it by starting it once; then come back to the menu.', art: {cable: true}},
  adding: {title: 'Adding OS 1.2.1…', detail: 'Keep the cable connected.', art: {cable: true}},
  restart: {title: 'Restart your OP–XY.', detail: 'OS 1.2.1 is on it now. Switch it off, then hold ▶ while switching it on. This page goes on by itself.', art: {play: true}},
  failed: {title: 'Your OP–XY couldn’t be read.', action: 'Try again', art: {cable: true}},
  notPrepared: {title: 'Machine files couldn’t be prepared.', art: {cable: true}},
  unfinished: {title: 'The last install didn’t finish.', art: {cable: true}},
  ready: {title: 'Ready to install.', art: {cable: true}},
  installing: {title: 'Installing Open-XY…', detail: 'Keep the cable connected and your OP–XY on.', art: {cable: true}},
  installed: {title: 'Installed.', detail: after, art: {cable: true}},
  starting: {title: 'Starting Open-XY…', art: {cable: true}},
  started: {title: 'Open-XY is starting.', detail: after},
  replace: {title: 'Replace this Open-XY?', art: {cable: true}},
  // What XY Forever's own add would refuse, said before anything is written.
  repair: {title: 'Let XY Forever finish a firmware switch first.', detail: 'It was cut short. Press m4 in the XY Forever menu: your OP–XY finishes it and starts. Then switch it off, hold ▶ while switching it on, and install again.',
    action: 'Try again', art: {module: 4}},
  official: {title: 'Add OS 1.2.1 to XY Forever’s library first.', detail: 'Replacing your Open-XY needs OP-XY 1.2.1 there to switch to meanwhile. Add it on XY Forever’s Firmware page, then install again.',
    link: ['Open XY Forever', () => XY_FOREVER + '/manage/firmware'], action: 'Try again'},
  full: {title: 'XY Forever’s library is full.', detail: 'Delete a firmware there.', link: ['Open XY Forever', () => XY_FOREVER + '/manage/firmware'], action: 'Try again'},
  space: {title: 'Not enough space.', action: 'Try again'},
  notInstalled: {title: 'Open-XY couldn’t be installed.', action: 'Try again', art: {cable: true}},
  notStarted: {title: 'Open-XY couldn’t be started.', art: {cable: true}},
};
// These show the progress bar; nothing else can be done meanwhile.
const WORKING = new Set(['reading', 'preparing', 'adding', 'installing', 'starting']);
// How long Disconnect waits for a request under way to end, and then for the port to close.
const CLOSE_MS = 5000;
const WAITING = new Set(['choosing', 'connecting', 'asking', 'disconnecting', ...WORKING]);
// Step 4's own states: left with it, and shown again only by what leads to them.
const INSTALL = new Set(['preparing', 'notPrepared', 'ready', 'installed', 'started', 'replace', 'repair', 'official', 'full', 'space', 'notInstalled', 'notStarted']);
// Where an install can be started from: the page then says not to cut it.
const CARE = new Set(['ready', 'replace', 'repair', 'unfinished', 'notInstalled']);

const fileIds = ({mods}) => mods.files.map(file => file.id);
// An older Open-XY on the screen: never by its version alone, which the new one can have too. Its label follows where there
// are several, or where it has a name of its own.
const oldName = (label, several) => /^Open-XY\b/.test(label) ? 'old ' + (several ? label : 'Open-XY') : `old Open-XY “${label}”`;
const sentence = text => text[0].toUpperCase() + text.slice(1);

// The state that says what went wrong. `reading`: the OP–XY had answered.
export function errorState(client, error, reading = false) {
  if (error?.name === 'NotFoundError') return 'notChosen';  // the browser's list was closed
  const is = (...codes) => client.isXyfError(error, ...codes);
  if (is('in_use')) return 'inUse';
  if (is('declined')) return 'declined';
  if (is('serial_off')) return 'serialOff';
  if (is('update_required')) return 'outdated';
  if (is('timeout', 'disconnected')) return reading ? 'lost' : 'noAnswer';
  return 'failed';
}

const counted = (n, one, many) => n ? [n + ' ' + (n === 1 ? one : many)] : [];

// state.json as the client reads it: a later version may add fields, and entries of another form (docs/loadable-standard.md).
// `kept` is what those may hold: the mods they are of, and every number from 1 to 255 in them. A value that a known field
// can't have is damage.
const isHeld = n => Number.isInteger(n) && n >= 1 && n <= 255, isObject = value => value !== null && typeof value === 'object' && !Array.isArray(value);
const NUMBER_FIELDS = ['engine', 'effect', 'player', 'page'], MOD_ID = /^[a-z][a-z0-9_]{0,18}$/;
const SKIP_FIELDS = {crc32: /^[0-9a-f]{8}$/, reason: /^[a-z0-9-]{1,23}$/};
const wholeNumbers = value => value !== null && typeof value === 'object' ? Object.values(value).flatMap(wholeNumbers) : isHeld(value) ? [value] : [];
export function readNumbers(bytes) {
  const kept = {ids: new Set(), taken: new Set()}, no = how => ({numbers: {}, how, kept: {ids: new Set(), taken: new Set()}});
  if (!bytes) return no('missing');
  let value;
  try { value = readContractJson(bytes); } catch { return no('invalid'); }
  const {schema, schema_version, numbers = {}, skipped = {}} = isObject(value) ? value : {}, newer = schema_version > 1;
  if (!isObject(numbers) || !isObject(skipped)) return no('invalid');
  const known = {numbers: {}, skipped: {}};
  let sound = true;
  for (const [id, entry] of Object.entries(numbers)) {
    const names = isObject(entry) ? NUMBER_FIELDS.filter(name => Object.hasOwn(entry, name)) : [], good = names.every(name => isHeld(entry[name]));
    const whole = good && MOD_ID.test(id) && names.length === 2 && names[1] === 'page';
    if (whole) known.numbers[id] = Object.fromEntries(names.map(name => [name, entry[name]]));
    else kept.ids.add(id);
    wholeNumbers(whole ? Object.entries(entry).filter(([name]) => !names.includes(name)) : entry).forEach(n => kept.taken.add(n));
    sound &&= good;
  }
  for (const [id, skip] of Object.entries(skipped)) {
    const names = isObject(skip) ? Object.keys(SKIP_FIELDS).filter(name => Object.hasOwn(skip, name)) : [];
    sound &&= names.every(name => typeof skip[name] === 'string' && SKIP_FIELDS[name].test(skip[name]));
    if (names.length === 2 && MOD_ID.test(id)) known.skipped[id] = {crc32: skip.crc32, reason: skip.reason};
  }
  // No number twice, and no more entries than there may be.
  const {how} = parseState(new TextEncoder().encode(JSON.stringify({schema, schema_version, ...known})));
  if (newer && schema === 'open-xy.state') return {numbers: known.numbers, how: 'too-new', kept};
  return sound && how === 'ok' ? {numbers: known.numbers, how, kept} : no('invalid');
}

// What is on the OP–XY, without the OS.
export async function readDevice(client, connection, kit) {
  const library = await client.libraryBases(connection), {base: startup, packs} = await client.configGet(connection);
  const mods = await client.installedMods(connection);
  // Install writes over `openXy`, the one that loads mods from files. `others` are older, with their machines built in:
  // olderPlan says which it removes. `marked` are deleted at the next start. A developer's test slots have a source.
  const openXy = await client.findOpenXy(connection) ?? null, marked = packs?.deleted ?? [];
  const beside = kind => library.filter(entry => entry.kind === kind && !entry.source && entry.id !== openXy?.id && entry.loader !== 'yes' && !marked.includes(entry.id));
  const {older: others, loose} = await readOlder(client, connection, kit, beside('open-xy'), beside('unverified'));
  let state = null;
  try { state = await connection.readFile('/yaffs2/open-xy/state.json'); }
  catch (error) { if (!client.isXyfError(error, 'not_found')) throw error; }
  const going = library.filter(({id}) => marked.includes(id) && id !== openXy?.id), isOpenXy = ({kind}) => kind === 'open-xy';
  const several = going.filter(isOpenXy).length + others.length > 1;
  const leaving = going.map(entry => isOpenXy(entry) ? 'Your ' + oldName(olderLabel(client, entry), several) : client.firmwareName(entry));
  return {library, startup, openXy, others, loose, marked, leaving, mods, problems: client.modProblems(mods), state, numbers: readNumbers(state)};
}

// OS 1.2.1 as `load` accepts it: the OP–XY's own copy, or the one inside an Open-XY of its library.
async function readOs(client, connection, {library}, load, onProgress) {
  const stock = await client.readStockOs(connection, {onProgress});
  if (stock) return load(stock);
  for (const entry of library.filter(({kind}) => kind === 'open-xy')) {
    if (await load(await connection.readFile(`${client.LIBRARY_ROOT}/${entry.id}/os.ldr`, {onProgress}))) return true;
  }
  return false;
}

// Of numbers from elsewhere, those that state.json has no entry for and can't hold in what a later version added.
const notKept = ({kept}, numbers) => Object.fromEntries(Object.entries(numbers ?? {}).filter(([id, {engine, effect, player}]) =>
  !kept?.ids.has(id) && !kept?.taken.has(engine ?? effect ?? player)));

// The numbers to build with: the OP–XY's, those of its older Open-XY, whose projects name machines by them, this
// browser's for machines it holds none for, and last those of a layout.json no firmware there is known to go with.
export function buildNumbers(kit, {numbers, others = [], loose = null}, remembered = null) {
  const own = usableNumbers(kit, numbers.numbers), older = others.find(entry => entry.layout)?.layout.machines;
  const held = usableNumbers(kit, own, repaged(kit, own, notKept(numbers, older)), notKept(numbers, remembered));
  return usableNumbers(kit, held, repaged(kit, held, notKept(numbers, loose)));
}

// The older ones, and whether each stays: `keep` is what the person chose. Only one whose machines this site all has is
// replaced without asking; any other may be someone's own.
// XY Forever's own `previous` entry (the OS from before it) is what its uninstall restores when it has no OS 1.2.1 of its
// own: then it stays too.
export const olderPlan = ({others, library = []}, keep = {}) => {
  const stock = library.some(entry => entry.id === 'opxy-121' && !entry.pending);
  return others.map(entry => ({...entry, called: oldName(entry.label, others.length > 1), needed: entry.id === 'previous' && !stock,
    stays: keep[entry.image ?? entry.id] ?? (!(entry.own && !entry.own.length) || entry.id === 'previous' && !stock)}));
};

// What the builder takes from the OP–XY, and what to say of it. `on`: null leaves the builder's own choice. An older
// Open-XY's machines are chosen where nothing was in this browser (`remembered`). `found` counts what this site offers, as
// the builder does its choice; `others` names the rest. `held` is buildNumbers' answer, `kept` whether the person said that
// an older one stays.
export function deviceChoices(kit, {openXy, others = [], loose = null, mods, problems, numbers, kept = false}, remembered = true, held = buildNumbers(kit, {numbers, others, loose})) {
  const packages = new Map((kit.packages?.packages ?? []).map(pkg => [pkg.id, pkg]));
  const {state, on} = mods.settings, present = mods.files.filter(file => on.has(file.id)), offered = present.filter(file => packages.has(file.id));
  const extension = file => file.kind === 'extension';
  const counts = [...counted(offered.filter(file => !extension(file)).length, 'machine', 'machines'),
    ...counted(offered.filter(extension).length, 'extension', 'extensions')].join(', ');
  const added = present.filter(file => !packages.has(file.id)).map(file => file.name);
  const older = others.find(entry => entry.layout)?.layout;
  const nameOf = file => packages.has(file.id) ? machineTitle(packageMachine(packages.get(file.id))) : file.name;
  const title = id => (m => m ? machineTitle(m) : id)(kit.machines?.find(m => m.id === id) ?? (packages.has(id) ? packageMachine(packages.get(id)) : null));
  const list = ids => (ids.length > 6 ? ids.slice(0, 5) : ids).map(title).join(', ') + (ids.length > 6 ? ` and ${ids.length - 5} more` : '');
  // An older one's numbers: those it takes over (`fresh`: not on the OP–XY yet, which Install writes), and those that
  // another machine has here, or this one has others for (`lost`). Said until an install has taken over the rest.
  const number = n => Object.entries(n ?? {}).find(([key]) => key !== 'page')?.join(' '), theirs = older?.machines ?? loose ?? {};
  const lost = [...older?.lost ?? [], ...Object.keys(theirs).filter(id => number(held[id]) !== number(theirs[id]))];
  const fresh = Object.keys(theirs).filter(id => !lost.includes(id) && !Object.hasOwn(numbers.numbers ?? {}, id));
  const from = older ? 'your old' : 'an earlier';
  // Numbers whose source isn't certain are said, never applied silently.
  const unsure = others.length && !older ? [loose ? 'Machine numbers come from a layout.json an earlier Open-XY left on your OP–XY, which may not be your old Open-XY’s: some projects may open other machines.'
    : 'Your old Open-XY’s machine numbers aren’t on your OP–XY: projects made with it may open other machines in the new one. Keep the old one to open them there.']
    : [...(!older && fresh.length ? [`The machine numbers of ${list(fresh)} come from a layout.json that an earlier Open-XY left on your OP–XY.`] : []),
      ...(lost.length && (fresh.length || older && !kept) ? [`In projects made with ${from} Open-XY, ${list(lost)} may open as ${lost.length > 1 ? 'other machines' : 'another machine'}.`] : [])];
  return {
    on: state === 'damaged' ? null : mods.files.length || on.size ? [...packages.keys()].filter(id => on.has(id))
      : older && !remembered ? [...packages.keys()].filter(id => older.selected.includes(id) || older.extensions.includes(id)) : null,
    found: openXy || counts ? [[openXy && 'Open-XY', counts].filter(Boolean).join(' · ')] : [],
    others: added.length ? ['Not offered here: ' + added.join(', ')] : [],
    notes: [
      ...(state === 'damaged' ? ['Its settings are damaged, so none of its machines are on. Choose them again.'] : []),
      ...(numbers.how === 'invalid' ? ['Its machine numbers are damaged. Projects may open other machines.'] : []),
      ...mods.files.filter(file => problems.has(file.id)).map(file => nameOf(file) + ': ' + problems.get(file.id)),
      ...unsure,
    ],
  };
}

// The mods on the OP–XY, on or off, that this site has another file of; those in `removed` go. A chosen one (`chosen`: the
// loadable IDs selected) is updated to its file in the look chosen for it; one not chosen only for a newer release: a copy
// in any look of this one (its row's `looks`, core.lookedKit) is up to date.
const outdated = (kit, {mods}, removed, chosen) => {
  const held = new Map(mods.files.map(file => [file.id, file.crc32]));
  return (kit.packages?.packages ?? []).filter(({id, crc32, looks = [crc32]}) => held.has(id) && held.get(id) !== crc32 &&
    !removed.includes(id) && (chosen.includes(id) || !looks.includes(held.get(id)))).map(({id}) => id);
};

// What an install undoes that the person or the OP–XY chose, as XY Forever's add does with the firmware: the Open-XY it
// takes to update may be its `previous` entry (the OS from before it) or one without the loader that Open-XY has run from,
// a delete mark on that one goes, and so does what keeps mods off after crashes. `chosen`: as installPlan's.
function undoes(client, kit, {openXy, marked = [], mods, state}, chosen) {
  const packages = new Map((kit.packages?.packages ?? []).map(pkg => [pkg.id, pkg]));
  const title = id => packages.has(id) ? machineTitle(packageMachine(packages.get(id))) : mods.files.find(file => file.id === id)?.name ?? id;
  const name = () => `“${client.firmwareName(openXy)}”`;
  // A crashed mod that is on afterwards: one chosen here, or one from elsewhere that is on.
  let skipped = {};
  try { skipped = JSON.parse(new TextDecoder().decode(state)).skipped ?? {}; } catch {}
  const crashed = Object.entries(isObject(skipped) ? skipped : {}).filter(([, skip]) => skip?.crc32 && skip.reason).map(([id]) => id)
    .filter(id => chosen.includes(id) || !packages.has(id) && mods.settings.on.has(id));
  return [
    ...(openXy?.loader === '' ? [`Updates ${name()}${openXy.id === 'previous' ? ', the OS XY Forever kept from before it,' : ''} in place: Open-XY has run from it.`] : []),
    ...(openXy && marked.includes(openXy.id) ? [`${name()} is marked for deletion: this keeps it.`] : []),
    ...(mods.held ? ['Your OP–XY turned every mod off after crashes: they load again.'] : []),
    ...(crashed.length ? [`Load again, though they crashed your OP–XY: ${crashed.map(title).join(', ')}`] : []),
  ];
}

// What Install will do, in names: `chosen` are the loadable IDs selected on the page, `version` the one it installs,
// `older` is olderPlan's, `removed` the IDs whose files go.
export function installPlan(client, kit, {library, openXy, marked = [], mods, state, known = []}, chosen, version, older = [], removed = []) {
  const packages = new Map((kit.packages?.packages ?? []).map(pkg => [pkg.id, pkg]));
  const {on} = mods.settings, nameOf = id => machineTitle(packageMachine(packages.get(id)));
  const names = ids => ids.length > 6 ? ids.slice(0, 5).map(nameOf).join(', ') + ` and ${ids.length - 5} more` : ids.map(nameOf).join(', ');
  // Mods from elsewhere stay on, but one made for a newer version, or for another major one, won't load.
  const refused = mods.files.filter(file => on.has(file.id) && !packages.has(file.id) && file.needs && kit.loader && interfaceRefusal(kit.loader.interface, file.needs));
  const there = new Set(fileIds({mods}));
  // A file of the same ID that is neither this site's nor one this browser sent (`known`: their CRC-32s) is written over: it
  // may be someone's own build. The site's earlier releases aren't listed anywhere the page can read.
  const held = new Map(mods.files.map(file => [file.id, file.crc32])), other = outdated(kit, {mods}, removed, chosen);
  const over = other.filter(id => !known.includes(held.get(id)));
  const changes = [['Updates', other.filter(id => !over.includes(id))], ['Adds', chosen.filter(id => !there.has(id))], ['Turns on', chosen.filter(id => there.has(id) && !on.has(id))],
    ['Turns off', [...packages.keys()].filter(id => there.has(id) && on.has(id) && !chosen.includes(id) && !removed.includes(id))]];
  const goes = older.filter(entry => !entry.stays), gone = [...goes.map(entry => entry.id), ...marked];
  const replaces = openXy?.version && openXy.version !== version ? `Open-XY ${version} replaces Open-XY ${openXy.version}.` : 'This updates the Open-XY on your OP–XY.';
  const kept = mods.settings.state === 'newer' ? 'Your projects and what’s on stay. Other mod settings start over.' : 'Your projects and settings stay.';
  return {
    detail: openXy ? `${replaces} ${kept}`
      : `${client.defaultOpenXyName({version}, library.filter(entry => !gone.includes(entry.id)).map(entry => entry.name))} starts when you switch your OP–XY on. Hold ▶ to open the XY Forever menu instead.`,
    notes: [
      ...(refused.length ? [`Won’t load on Open-XY ${version}: ${refused.map(file => file.name).join(', ')}`] : []),
      ...goes.map(({called, own}) => `${openXy ? 'Removes' : 'Replaces'} your ${called}. ` +
        (own && !own.length ? 'Your projects stay' : 'Some projects may sound different') + '. The project open in it is saved to your project list.'),
      ...older.filter(entry => entry.stays).map(({called, needed}) => `Your ${called} stays in the menu.` +
        (needed ? ' Without OS 1.2.1 in XY Forever’s library, uninstalling XY Forever would need it.' : '')),
      ...[...(openXy ? changes : []), ['Removes', removed]].filter(([, ids]) => ids.length).map(([does, ids]) => `${does} ${names(ids)}`),
      ...(over.length ? [`Replaces files already on your OP–XY: ${names(over)}`] : []),
      ...undoes(client, kit, {openXy, marked, mods, state}, chosen),
    ],
  };
}

// `builder` is what the page's builder offers this screen (app.mjs).
export function createConnect(builder, {load = () => import('./xy-forever.mjs'), serial = globalThis.navigator?.serial,
  visuals = Visuals, later = (run, ms) => setTimeout(run, ms), storage = globalThis.localStorage, clock = () => Date.now()} = {}) {
  const $ = id => document.getElementById(id);
  const node = (tag, text, className) => Object.assign(document.createElement(tag), {textContent: text, className});
  let client = null, connection = null, device = null, state = 'idle', active = false, busy = false, ticket = 0;
  let filled = null;  // the choice this screen last put in the builder
  let choices = null, step = 1;
  let keep = kept();
  let wanted = false;  // Install was clicked and hasn't finished: it goes on once the OP–XY is back
  let cut = null;  // when the cable was pulled during an install, and from which OP–XY (deviceKey)
  let replacing = null;  // the Open-XY the person said Install may write over, though this browser didn't install it
  let parked = false;  // Disconnect was clicked: nothing connects again but a click on Connect
  // What the page is writing to the OP–XY (writes): its screen, shown again after XY Forever asks to allow this computer.
  // Disconnect isn't offered meanwhile, and a click from before is ignored.
  let writing = null;
  let inflight = null;  // the connect() under way: a request it is sending ends before Disconnect closes the port

  let shown = null;  // show's last arguments: its screen is drawn again, with Disconnect, once a write has ended
  function show(next, {detail, found = [], others = [], notes = [], buttons = [], older = []} = {}) {
    state = next; shown = [next, {detail, found, others, notes, buttons, older}];
    const view = STATES[next], had = $('connect-actions').contains(document.activeElement) || document.activeElement === $('connect-tfw-file');
    $('connect-screen').dataset.state = next;
    $('connect-screen').setAttribute('aria-busy', String(WAITING.has(next)));
    $('connect-art').replaceChildren(visuals.device(view.art ?? {}));
    $('connect-title').textContent = view.title;
    const line = detail ?? (typeof view.detail === 'function' ? view.detail(device) : view.detail) ?? '';
    $('connect-detail').textContent = line; $('connect-detail').hidden = !line;
    $('connect-progress').hidden = !WORKING.has(next);
    $('connect-tfw').hidden = next !== 'noOs';
    $('connect-other').textContent = next === 'unsupported' ? 'Install without XY Forever' : 'I don’t have XY Forever';
    $('connect-other').hidden = step !== 1 || !['unsupported', 'idle', 'notChosen', 'noAnswer'].includes(next);
    for (const [id, lines] of [['connect-found', [...found.map(text => [text, '']), ...others.map(text => [text, 'unticked'])]], ['connect-notes', notes.map(text => [text, ''])]]) {
      $(id).replaceChildren(...lines.map(([text, name]) => node('li', text, name)));
      $(id).hidden = !lines.length;
    }
    $('connect-keep').replaceChildren(...older.map(entry => {
      const label = node('label', ''), box = Object.assign(node('input', ''), {type: 'checkbox', checked: entry.stays});
      box.onchange = () => keepOlder(entry, box.checked);
      label.replaceChildren(box, node('span', entry.called === 'old Open-XY' ? 'Keep the old one too' : `Keep the ${entry.called} too`));
      return label;
    }));
    $('connect-keep').hidden = !older.length;
    $('connect-care').hidden = !CARE.has(next);
    const actions = [];
    const button = (label, onclick) => Object.assign(node('button', label, actions.length ? 'secondary' : 'primary'), {type: 'button', onclick});
    for (const [label, run] of buttons) actions.push(button(label, run));
    if (view.link) actions.push(Object.assign(node('a', view.link[0], 'primary'), {href: view.link[1]()}));
    if (view.action) actions.push(button(view.action, () => {
      if (INSTALL.has(next)) wanted = true;
      return connect(true);
    }));
    // Wherever a connection is held and nothing is written, a quiet way to let it go (disconnect).
    if (connection && !writing) actions.push(Object.assign(node('button', 'Disconnect', 'text-button connect-disconnect'), {type: 'button', onclick: disconnect}));
    $('connect-actions').replaceChildren(...actions);
    $('connect-actions').hidden = !actions.length;
    if (had) $('connect-title').focus();
    const chip = $('connect-state');
    chip.textContent = !device ? '' : connection ? 'OP–XY connected' : 'OP–XY not connected';
    chip.dataset.connected = String(Boolean(connection)); chip.hidden = !device;
  }
  function progress(text, share = null) {
    $('connect-bar').style.width = (share ?? 0) * 100 + '%';
    $('connect-reading').textContent = text;
    const track = $('connect-track');
    track.dataset.moving = String(share === null);
    if (share === null) track.removeAttribute('aria-valuenow');
    else track.setAttribute('aria-valuenow', String(Math.round(share * 100)));
    track.setAttribute('aria-valuetext', text);
  }
  const drop = () => { const old = connection; connection = null; old?.close().catch(() => {}); };
  // Lets the OP–XY go for other apps and tabs: a read under way is cancelled (its ticket is no longer current); the
  // choices on the page and the step stay. An error while closing leaves it disconnected all the same.
  // It says so once the port has closed, or once CLOSE_MS has passed for each step, so a stuck close still ends there.
  async function disconnect() {
    if (!connection || writing) return;
    parked = true; busy = wanted = false; cut = null; device = null; choices = null;
    const mine = ++ticket, old = connection, under = inflight;
    connection = null;
    show('disconnecting');
    const bounded = run => Promise.race([Promise.resolve().then(run).catch(() => {}), new Promise(resolve => later(resolve, CLOSE_MS))]);
    // A request being sent holds the port's writer, and a port can't close while it is held: the cancelled read ends first.
    await bounded(() => under);
    await bounded(() => old.close());
    if (mine === ticket && parked) show('disconnected');
  }
  // Writes to the OP–XY as `screen`, which shows meanwhile (writing).
  async function writes(screen, run) {
    const outer = writing;
    writing = screen;
    try { return await run(); } finally {
      writing = outer;
      // The screen it ended on (installed, replace, …) offers Disconnect now.
      if (!writing && connection && shown?.[0] === state && !WORKING.has(state)) show(...shown);
    }
  }
  // Text set just before the page works without a pause is drawn first.
  const drawn = () => new Promise(resolve => setTimeout(resolve, 20));

  const showConnected = () => show('connected', {...choices, found: [...choices.found, 'OS 1.2.1'], buttons: [['Choose machines →', builder.next]]});
  const contents = ({version, machines, extensions}) => [`Open-XY ${version}`,
    [...counted(machines, 'machine', 'machines'), ...counted(extensions, 'extension', 'extensions')].join(', ')].filter(Boolean);
  function kept() { try { return JSON.parse(storage.getItem(KEEP_KEY)) ?? {}; } catch { return {}; } }
  const choicesOf = (found, ...more) => deviceChoices(builder.kit(), {...found, kept: found.others.some(({image, id}) => keep[image ?? id])}, ...more);
  function keepOlder({image, id}, stays) {
    keep = {...keep, [image ?? id]: stays};
    try { storage.setItem(KEEP_KEY, JSON.stringify(keep)); } catch {}
    const at = [...$('connect-keep').children].findIndex(label => label.contains(document.activeElement));
    showReady();
    $('connect-keep').children[at]?.children[0].focus();
  }
  // The files chosen, each in the look chosen for it, and those on the OP–XY (builder.prepare), before they are compared
  // with what the OP–XY holds: a file sent in that look is up to date. Meanwhile the screen says so, or, during an install,
  // its progress line. `then` runs at once when there is nothing to fetch. During an install what fails goes to the
  // install; otherwise the screen says it, never left preparing.
  function whenPrepared(found, then) {
    const mine = ticket, installing = state === 'installing';
    const say = (done, total) => mine === ticket && progress(`Preparing machine files · ${done} of ${total}`, total ? done / total : 0);
    const pending = builder.prepare?.(new Map(found.mods.files.map(file => [file.id, file.crc32])), builder.loadable(), say);
    if (!pending) return then();
    if (!installing) show('preparing');
    const done = pending.then(() => mine === ticket ? then() : undefined);
    return installing ? done : done.catch(error => {
      if (mine === ticket && state === 'preparing') show('notPrepared', {detail: error?.message || String(error),
        buttons: [['Try again', () => whenPrepared(found, readyHere)], ['← Extensions', builder.extensions]]});
    });
  }
  // Step 4's Ready, while it is still step 4 and the OP–XY still connected (a pulled cable stays lost).
  const readyHere = () => step === 4 && connection?.connected !== false && connection && device && showReady();
  function showReady() {
    const older = olderPlan(device, keep);
    show('ready', {...installPlan(client, builder.kit(), {...device, known: installedFiles(storage)}, builder.loadable(), builder.summary().version, older, builder.removing()), older, found: [contents(builder.summary()).join(' · ')],
      buttons: [['Install', () => { wanted = true; return connect(true); }], ['← Extensions', builder.extensions]]});
  }
  function showInstalled({removed, projects, kept = []}, older) {
    // One whose project couldn't be saved stays from now on, so the next install doesn't fail on it again.
    for (const {id, why} of kept) {
      const entry = older.find(other => other.id === id);
      keep = {...keep, [entry.image ?? id]: true};
      try { storage.setItem(KEEP_KEY, JSON.stringify(keep)); } catch {}
    }
    const starts = device.library.find(entry => entry.id === device.startup), when = 'when you switch your OP–XY on';
    // The button stays the only way where there is something to act on, or where another firmware is set to start.
    const itself = starts?.id === device.openXy.id && !kept.length && (removed || !older.length);
    show('installed', {...(itself && {detail: 'Open-XY starts in a few seconds. ' + after(device)}), found: [...contents(builder.summary()), ...(!starts ? [] : [starts.id === device.openXy.id ? `Starts ${when}` : `${client.firmwareName(starts)} starts ${when}`]),
        ...projects.map(name => `Your open project is in your project list as “${name}”`)],
      notes: [
        // With another firmware set to start, the page's Start boots Open-XY once: XY Forever then deletes the old one only
        // where that isn't what started last, and else at the next normal start.
        ...device.leaving.map(name => `${name} is removed ${starts?.id === device.openXy.id ? 'at the next start' : 'the next time you switch your OP–XY on'}.`),
        ...(removed ? [] : older.map(({called}) => `Your ${called} couldn’t be removed. Install again to retry.`)),
        ...kept.map(({id, why}) => `Your ${older.find(other => other.id === id).called} stays: the project open in it couldn’t be saved to your project list (${why}). Free some space, or save it as a project in the old one, then untick its Keep box to remove it.`),
      ],
      buttons: [['Start Open-XY', startIt], ['Change something else', () => { ticket++; return builder.next(); }]]});
    const mine = ticket;
    if (itself) later(() => { if (mine === ticket && state === 'installed' && step === 4) return startIt(); }, START_MS);
  }

  async function read(mine) {
    show('reading'); progress('Machines and settings');
    const found = await readDevice(client, connection, builder.kit());
    if (mine !== ticket) return;
    const total = builder.kit().profile.stock_bytes, mb = bytes => (bytes / 1e6).toFixed(1);
    // Read once a visit: the OS file is the same whenever this OP–XY comes back.
    const loadOs = bytes => { progress('Checking OS 1.2.1', 1); return builder.loadOs(bytes); };
    if (!builder.hasOs()) progress('OS 1.2.1', 0);
    const hasOs = builder.hasOs() || await readOs(client, connection, found, loadOs, done =>
      mine === ticket && progress(`OS 1.2.1 · ${mb(Math.min(done, total))} of ${mb(total)} MB`, Math.min(1, done / total)));
    if (mine !== ticket) return;
    try { storage.setItem(CONNECTED_KEY, 'true'); } catch {}
    const first = device === null, halfway = unfinished(storage, found, clock()) !== null;
    const numbers = buildNumbers(builder.kit(), found, builder.numbers());
    choices = choicesOf(found, builder.remembered(), numbers); device = found;
    // Coming back after a pulled cable keeps what was changed here meanwhile, and what an unfinished install was for.
    const chosen = () => [...builder.selection()].sort().join(), untouched = !halfway && !wanted && (filled === null || filled === chosen());
    builder.present(fileIds(found));
    builder.use({on: untouched ? choices.on : null, numbers});
    if (untouched) filled = chosen();
    if (!hasOs) return found.library.some(entry => entry.pending && entry.id === client.STOCK_ID) ? show('pending', {buttons: [['Unpack OS 1.2.1', unpackIt]]}) : show('noOs');
    if (wanted) return install(mine);
    // Not waited for: the reading is over, so a pulled cable meanwhile is said (lost) and leaving step 4 is possible.
    if (step === 4) { whenPrepared(found, readyHere); return; }
    if (halfway) return show('unfinished', {buttons: [['Finish installing', builder.install], ['Choose machines', builder.next]]});
    showConnected();
    if (first && !choices.notes.length && active) builder.next();
  }

  // OS 1.2.1's own .tfw is only unpacked on the way to a start, never while the menu stays open: the OP–XY leaves it.
  async function unpackIt() {
    if (busy || !connection) return;
    busy = true;
    const mine = ++ticket;
    try { await writes('adding', () => unpack(mine)); }
    catch (error) {
      if (mine !== ticket) return;
      if (errorState(client, error, true) === 'lost') { drop(); return show('lost'); }
      show('pending', {detail: words(error), buttons: [['Try again', unpackIt]]});
    } finally { if (mine === ticket) busy = false; }
  }
  async function unpack(mine) {
    show('adding');
    const say = share => mine === ticket && progress('Unpacking OS 1.2.1', share);
    say(null);
    await client.startFirmware(connection, {onProgress: say});
    if (mine !== ticket) return;
    connection = null; show('restart');
  }

  // Everything is read again just before it is written. `resumed`: after a pulled cable, without a click; only the same
  // OP–XY goes on.
  async function install(mine, resumed = false) {
    return writes('installing', () => installing(mine, resumed));
  }
  async function installing(mine, resumed) {
    show('installing'); progress('Reading your OP–XY', 0);
    builder.installing(true);
    try {
      const found = await readDevice(client, connection, builder.kit());
      if (mine !== ticket) return;
      const before = cut;
      cut = null;
      if (resumed && deviceKey(found) !== before.from) {
        wanted = false; device = found; choices = choicesOf(found);
        return show('unfinished', {detail: 'This may be another OP–XY than the one being installed.',
          buttons: [['Install on this one', builder.install], ['Choose machines', builder.next]]});
      }
      device = found; refuse(client, device);
      builder.present(fileIds(device));
      builder.use({on: null, numbers: buildNumbers(builder.kit(), device, builder.numbers())});
      progress('Building', .02); await drawn();
      const bundle = await client.parseOpenXyZip(await builder.build());
      if (mine !== ticket) return;
      // An Open-XY this browser didn't install may be someone's own build: Install writes over it only when told to.
      if (replacing !== device.openXy?.id && await unknownOpenXy(client, connection, device, bundle, storage)) {
        if (mine !== ticket) return;
        wanted = false;
        const {id, name} = device.openXy;
        return show('replace', {detail: `Install writes over “${name}”, which this site didn’t install from this browser. If it’s a build of your own, keep a copy first.`,
          buttons: [['Replace it', () => { replacing = id; wanted = true; return connect(true); }], ['← Extensions', builder.extensions]]});
      }
      // The files on it in the looks chosen for them, so those already sent in that look aren't sent again.
      if (!await whenPrepared(device, () => true)) return;
      const remove = olderPlan(device, keep).filter(entry => !entry.stays), removeMods = builder.removing();
      const updates = await builder.modFiles(outdated(builder.kit(), device, removeMods, builder.loadable()).filter(id => !bundle.mods.has(id)));
      if (mine !== ticket) return;
      progress('Sending', .1);
      const result = await writeBuild(client, connection, device, bundle, {remove, removeMods, updates, numbers: builder.numbers() ?? {}, rules: builder.kit().profile.identities ?? null,
        packaged: (builder.kit().packages?.packages ?? []).map(pkg => pkg.id), storage,
        onProgress: share => mine === ticket && progress('Sending', .1 + share * .85)});
      if (mine !== ticket) return;
      progress('Checking', .95);
      device = await readDevice(client, connection, builder.kit());
      if (mine !== ticket) return;
      if (!device.openXy || [...bundle.mods.keys()].some(id => !device.mods.settings.on.has(id))) throw new Error('What is on your OP–XY isn’t what was sent.');
      builder.present(fileIds(device));
      wanted = false; replacing = null; filled = [...builder.selection()].sort().join();
      choices = choicesOf(device);
      showInstalled(result, remove);
    } catch (error) {
      if (mine !== ticket) return;
      const next = error.state ?? errorState(client, error, true);
      if (next === 'lost' || next === 'inUse') { cut = {at: clock(), from: deviceKey(device)}; throw error; }  // it goes on once the OP–XY is back
      wanted = false;
      show(next === 'failed' ? 'notInstalled' : next, {detail: next === 'failed' ? words(error) : error.detail});
    } finally { builder.installing(false); }
  }

  async function startIt() {
    if (busy || !connection) return;
    busy = true;
    const mine = ++ticket, {found, notes} = shown[1];  // what the install said stays readable
    try {
      await writes('starting', () => {
        show('starting'); progress('Getting it ready');
        return startOpenXy(client, connection, device, share => mine === ticket && progress('Getting it ready', share));
      });
      if (mine !== ticket) return;
      connection = null; show('started', {found: found.filter(line => !line.startsWith('Starts when ')), notes});
    } catch (error) {
      if (mine !== ticket) return;
      if (errorState(client, error, true) === 'lost') { drop(); return show('lost'); }
      show('notStarted', {detail: words(error), buttons: [['Try again', startIt]]});
    } finally { if (mine === ticket) busy = false; }
  }

  async function addTfw(file) {
    if (!file || busy || state !== 'noOs') return;
    if (!connection) return connect(true);
    busy = true;
    const mine = ++ticket;
    builder.installing(true);  // the address stays while it is sent
    try {
      const added = await writes('adding', async () => {
        show('adding'); progress('Reading the file');
        const data = new Uint8Array(await file.arrayBuffer());
        return addOs(client, connection, data, share => mine === ticket && progress(share < .5 ? 'Sending OS 1.2.1' : 'Unpacking OS 1.2.1', share));
      });
      if (mine !== ticket) return;
      await (added ? read(mine) : writes('adding', () => unpack(mine)));
    } catch (error) {
      if (mine !== ticket) return;
      if (errorState(client, error, true) === 'lost') { drop(); return show('lost'); }
      show('noOs', {detail: words(error)});
    } finally { builder.installing(false); if (mine === ticket) busy = false; }
  }

  const words = error => sentence(client.isXyfError(error) ? client.fileReason(error) : error.message || String(error));

  // From a click the browser's list opens when no OP–XY that this site was allowed before answers.
  async function connect(clicked) {
    // A click takes over from a look that is still under way.
    // After Disconnect only a click connects (parked): no port event, poll or step does.
    if (busy && !clicked || !builder.kit() || parked && !clicked) return;
    const run = connecting(clicked);
    inflight = run;
    return run;
  }
  async function connecting(clicked) {
    parked = false;
    busy = true;
    const mine = ++ticket;
    let reading = false;
    try {
      client ??= await load();
      if (mine !== ticket) return;
      if (!clicked) {
        const known = (await serial.getPorts()).some(port => client.USB_FILTERS.some(ids =>
          ids.usbVendorId === port.getInfo().usbVendorId && ids.usbProductId === port.getInfo().usbProductId));
        if (!known || mine !== ticket) return;
      }
      if (connection && !connection.connected) drop();
      if (!connection) {
        if (!['inUse', 'started', 'restart'].includes(state) || clicked) show('connecting');
        const opened = await client.connectWebSerial({choose: clicked, timeoutMs: 5000, serial: {
          getPorts: () => serial.getPorts(),
          requestPort: async options => {
            show('choosing');
            const port = await serial.requestPort(options);
            if (mine === ticket) show('connecting');
            return port;
          },
        }});
        if (mine !== ticket) return void opened.close().catch(() => {});
        connection = opened;
        // During a write its screen comes back after the ask, with its progress.
        connection.onAsk(asking => { if (mine === ticket && connection === opened) show(asking ? 'asking' : writing ?? 'reading'); });
      }
      reading = true;
      // The client takes XY Forever from protocol 1.48; marking an older Open-XY for deletion (removeOlder) needs 1.49.
      if (connection.info.outdated || Number(String(connection.info.proto ?? '').split('.')[1]) < NEEDS_MINOR) { drop(); return show('outdated'); }
      // Install, with the OP–XY still connected: it reads what it needs itself. Without a click, only shortly after the cable
      // was pulled; later it asks.
      const resumed = !clicked && cut !== null && clock() - cut.at < RESUME_MS;
      if (wanted && !clicked && !resumed) { wanted = false; cut = null; }
      if (wanted && device && builder.hasOs()) await install(mine, resumed);
      else await read(mine);
    } catch (error) {
      if (mine !== ticket) return;
      drop();
      // Looking without a click found nothing: the screen stays as it was.
      if (!clicked && !reading && client?.isXyfError(error, 'disconnected')) return show(state === 'connecting' ? 'idle' : state);
      if (!client) return show('failed', {detail: 'Reload the page to try again.', buttons: [['Reload', () => location.reload()]]});
      const next = errorState(client, error, reading);
      show(next, next === 'failed' ? {detail: words(error)} : next === 'lost' && wanted ? {detail: STATES.lost.detail + ' The install then goes on by itself.'} : {});
    } finally { if (mine === ticket) busy = false; }
  }

  const waiting = () => active && !connection && !busy && state !== 'unsupported';
  if (serial) {
    serial.addEventListener('connect', () => { for (const ms of AFTER_PORT_MS) later(() => { if (waiting()) connect(false); }, ms); });
    // While reading, the read itself fails and says so.
    serial.addEventListener('disconnect', () => later(() => {
      if (!busy && connection && !connection.connected) { drop(); show('lost'); }
    }, 0));
  }
  let polling = false;
  function whileInUse() {
    if (polling) return;
    polling = true;
    later(() => { polling = false; if (state === 'inUse' && waiting()) connect(false); if (active) whileInUse(); }, IN_USE_MS);
  }
  const dropArea = $('connect-tfw-drop'), file = $('connect-tfw-file');
  file.onchange = () => { const [chosen] = file.files; file.value = ''; return addTfw(chosen); };
  for (const type of ['dragover', 'dragleave', 'drop']) dropArea.addEventListener(type, event => {
    event.preventDefault(); dropArea.dataset.drag = String(type === 'dragover');
    if (type === 'drop') addTfw(event.dataTransfer.files[0]);
  });
  // Back to the first screen, which this browser then opens at again (hasConnected) until it reads an OP–XY.
  $('connect-other').onclick = () => { try { storage.removeItem(CONNECTED_KEY); } catch {} builder.other(); };

  return {
    supported: Boolean(serial), before: hasConnected(), getXyForever: getXyForever(),
    // Step 1 or 4 is shown; again whenever the builder shows it.
    start(shown = 1, back = false) {
      if (shown === 1) wanted = false;
      if (!active) {
        active = true; step = shown;
        show(!serial ? 'unsupported' : parked ? 'disconnected' : back ? 'back' : 'idle');
        if (serial) whileInUse();
      }
      step = shown;
      if (busy) return;
      if (connection && device && builder.hasOs()) {
        if (step === 4) whenPrepared(device, readyHere);
        else if (INSTALL.has(state)) showConnected();
      } else if (INSTALL.has(state)) show('idle');
      if (['idle', 'back'].includes(state)) connect(false);
    },
    // Another step is shown: an install waiting for the cable is no longer wanted, nor Open-XY's start after one.
    leave() { if (!busy) { wanted = false; if (state === 'installed') ticket++; } },
    install() { wanted = true; return connect(true); },
    // The address left #connect: the port is free for others again.
    stop() {
      if (!active) return;
      active = busy = wanted = false; ticket++; device = null; filled = null;
      drop(); builder.present([]); show('idle');
    },
  };
}
