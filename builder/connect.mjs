// The site's Connect screen, at #connect in place of step 1: finds an OP–XY in XY Forever's menu, reads OS 1.2.1, its
// mods, their settings and the machine numbers, and fills the builder with them. It writes nothing to the OP–XY. The
// client (xy-forever.mjs, docs/builder.md) is loaded when this screen first opens; the single-file builder has neither.
import {machineTitle, packageMachine, parseState, readContractJson, usableNumbers} from './core.mjs';
import * as Visuals from './visuals.mjs';

const XY_FOREVER = 'https://xy-forever.trappar.com';
const MENU = 'Hold ▶ while switching it on to open the XY Forever menu. Then connect it by USB.';
// The menu answers shortly after its port appears, and later still after a slow start.
const AFTER_PORT_MS = [0, 500, 2000, 5000];
// Another tab closing the port is no event.
const IN_USE_MS = 2000;

// Each state's title, line and buttons. `art` is what the drawing points out (visuals.device).
const STATES = {
  unsupported: {title: 'Use Chrome, Edge or Opera on a computer.', detail: 'This browser can’t connect to your OP–XY.'},
  idle: {title: 'Connect your OP–XY.', detail: MENU, action: 'Connect', art: {play: true}},
  choosing: {title: 'Choose your OP–XY in the list.', detail: 'It may be called OP-XY Boot.', art: {cable: true}},
  connecting: {title: 'Connecting…', art: {cable: true}},
  asking: {title: 'Press m4 on your OP–XY.', detail: 'It asks you to allow this computer.', art: {module: 4}},
  reading: {title: 'Reading your OP–XY…', detail: 'Keep the cable connected.', art: {cable: true}},
  connected: {title: 'OP–XY connected.', art: {cable: true}},
  notChosen: {title: 'No OP–XY chosen.', detail: 'Not in the list? ' + MENU, action: 'Try again', art: {play: true}},
  noAnswer: {title: 'Your OP–XY isn’t in the XY Forever menu.', detail: 'Hold ▶ while switching it on.', action: 'Try again', art: {play: true}},
  inUse: {title: 'Your OP–XY is in use in another tab or app.', detail: 'Close it there. This page then connects by itself.', action: 'Try again', art: {cable: true}},
  lost: {title: 'Connection lost.', detail: 'Reconnect the cable, with your OP–XY in the XY Forever menu.', action: 'Connect', art: {cable: true}},
  declined: {title: 'You chose not to allow this computer.', detail: 'Unplug the cable and connect it again to be asked again.', action: 'Try again', art: {cable: true}},
  serialOff: {title: 'Turn on serial on your OP–XY.', detail: 'In the XY Forever menu: Settings → USB → USB mode → MTP + serial.', action: 'Try again'},
  outdated: {title: 'Update XY Forever first.', detail: 'Its menu on your OP–XY is too old for this page.',
    link: ['Update XY Forever', '/install/'], action: 'Try again'},
  noOs: {title: 'Your OP–XY has no copy of OS 1.2.1.', detail: 'Open-XY is made from it. Add the official 1.2.1 .tfw in XY Forever, then come back.',
    link: ['Open XY Forever', '/manage/firmware'], action: 'Try again'},
  failed: {title: 'Your OP–XY couldn’t be read.', action: 'Try again', art: {cable: true}},
};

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
export async function readDevice(client, connection) {
  const library = await client.libraryBases(connection), startup = (await client.configGet(connection)).base;
  const mods = await client.installedMods(connection);
  const openXy = await client.findOpenXy(connection) ?? null;
  let state = null;
  try { state = await connection.readFile('/yaffs2/open-xy/state.json'); }
  catch (error) { if (!client.isXyfError(error, 'not_found')) throw error; }
  return {library, startup, openXy, mods, problems: client.modProblems(mods), numbers: readNumbers(state)};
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

// The numbers to build with: the OP–XY's, and this browser's for machines it holds none for.
export const buildNumbers = (kit, {numbers}, remembered) => usableNumbers(kit, numbers.numbers, notKept(numbers, remembered));

// What the builder takes from the OP–XY, and what to say of it. `on`: null leaves the builder's own choice. `found` counts
// what this site offers, as the builder does its choice; `others` names the rest.
export function deviceChoices(kit, {openXy, mods, problems, numbers}) {
  const packages = new Map((kit.packages?.packages ?? []).map(pkg => [pkg.id, pkg]));
  const {state, on} = mods.settings, present = mods.files.filter(file => on.has(file.id)), offered = present.filter(file => packages.has(file.id));
  const extension = file => file.kind === 'extension';
  const counts = [...counted(offered.filter(file => !extension(file)).length, 'machine', 'machines'),
    ...counted(offered.filter(extension).length, 'extension', 'extensions')].join(', ');
  const added = present.filter(file => !packages.has(file.id)).map(file => file.name);
  const nameOf = file => packages.has(file.id) ? machineTitle(packageMachine(packages.get(file.id))) : file.name;
  return {
    on: state === 'damaged' || !mods.files.length && !on.size ? null : [...packages.keys()].filter(id => on.has(id)),
    found: openXy || counts ? [[openXy && 'Open-XY', counts].filter(Boolean).join(' · ')] : [],
    others: added.length ? ['Not offered here: ' + added.join(', ')] : [],
    notes: [
      ...(state === 'damaged' ? ['Its settings are damaged, so none of its machines are on. Choose them again.'] : []),
      ...(numbers.how === 'invalid' ? ['Its machine numbers are damaged. Projects may open other machines.'] : []),
      ...mods.files.filter(file => problems.has(file.id)).map(file => nameOf(file) + ': ' + problems.get(file.id)),
    ],
  };
}

// `builder` is what the page's builder offers this screen (app.mjs).
export function createConnect(builder, {load = () => import('./xy-forever.mjs'), serial = globalThis.navigator?.serial,
  visuals = Visuals, later = (run, ms) => setTimeout(run, ms)} = {}) {
  const $ = id => document.getElementById(id);
  const node = (tag, text, className) => Object.assign(document.createElement(tag), {textContent: text, className});
  let client = null, connection = null, device = null, state = 'idle', active = false, busy = false, ticket = 0;
  let filled = null;  // the choice this screen last put in the builder

  function show(next, {detail, found = [], others = [], notes = [], onward = false} = {}) {
    state = next;
    const view = STATES[next], had = $('connect-actions').contains(document.activeElement);
    $('connect-screen').dataset.state = next;
    $('connect-screen').setAttribute('aria-busy', String(['choosing', 'connecting', 'asking', 'reading'].includes(next)));
    $('connect-art').replaceChildren(visuals.device(view.art ?? {}));
    $('connect-title').textContent = view.title;
    const line = detail ?? view.detail ?? '';
    $('connect-detail').textContent = line; $('connect-detail').hidden = !line;
    $('connect-progress').hidden = next !== 'reading';
    for (const [id, lines] of [['connect-found', [...found.map(text => [text, '']), ...others.map(text => [text, 'unticked'])]], ['connect-notes', notes.map(text => [text, ''])]]) {
      $(id).replaceChildren(...lines.map(([text, name]) => node('li', text, name)));
      $(id).hidden = !lines.length;
    }
    const actions = [];
    if (onward) actions.push(Object.assign(node('button', 'Choose machines →', 'primary'), {type: 'button', onclick: builder.next}));
    if (view.link) actions.push(Object.assign(node('a', view.link[0], 'primary'), {href: XY_FOREVER + view.link[1]}));
    if (view.action) actions.push(Object.assign(node('button', view.action, actions.length ? 'secondary' : 'primary'),
      {type: 'button', onclick: () => connect(true)}));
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

  async function read(mine) {
    show('reading'); progress('Machines and settings');
    const found = await readDevice(client, connection);
    if (mine !== ticket) return;
    const total = builder.kit().profile.stock_bytes, mb = bytes => (bytes / 1e6).toFixed(1);
    // Read once a visit: the OS file is the same whenever this OP–XY comes back.
    const loadOs = bytes => { progress('Checking OS 1.2.1', 1); return builder.loadOs(bytes); };
    if (!builder.hasOs()) progress('OS 1.2.1', 0);
    const hasOs = builder.hasOs() || await readOs(client, connection, found, loadOs, done =>
      mine === ticket && progress(`OS 1.2.1 · ${mb(Math.min(done, total))} of ${mb(total)} MB`, Math.min(1, done / total)));
    if (mine !== ticket) return;
    const choices = deviceChoices(builder.kit(), found), first = device === null;
    device = found;
    // Coming back after a pulled cable keeps what was changed here meanwhile.
    const chosen = () => [...builder.selection()].sort().join(), untouched = filled === null || filled === chosen();
    builder.use({on: untouched ? choices.on : null, numbers: buildNumbers(builder.kit(), found, builder.numbers())});
    if (untouched) filled = chosen();
    // XY Forever's site needs the port to add it.
    if (!hasOs) { drop(); return show('noOs'); }
    show('connected', {...choices, found: [...choices.found, 'OS 1.2.1'], onward: true});
    if (first && !choices.notes.length && active) builder.next();
  }

  const words = error => sentence(client.isXyfError(error) ? client.fileReason(error) : error.message || String(error));

  // From a click the browser's list opens when no OP–XY that this site was allowed before answers.
  async function connect(clicked) {
    // A click takes over from a look that is still under way.
    if (busy && !clicked || !builder.kit()) return;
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
        if (state !== 'inUse' || clicked) show('connecting');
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
        connection.onAsk(asking => { if (mine === ticket && connection === opened) show(asking ? 'asking' : 'reading'); });
      }
      reading = true;
      if (connection.info.outdated) { drop(); return show('outdated'); }
      await read(mine);
    } catch (error) {
      if (mine !== ticket) return;
      drop();
      // Looking without a click found nothing: the screen stays as it was.
      if (!clicked && !reading && client?.isXyfError(error, 'disconnected')) return show(state === 'connecting' ? 'idle' : state);
      if (!client) return show('failed', {detail: 'Reload the page to try again.'});
      const next = errorState(client, error, reading);
      show(next, next === 'failed' ? {detail: words(error)} : {});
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

  return {
    supported: Boolean(serial),
    // The screen's step is open to use; again whenever the builder shows it.
    start() {
      if (!active) {
        active = true;
        show(serial ? 'idle' : 'unsupported');
        if (serial) whileInUse();
      }
      if (state === 'idle') connect(false);
    },
    // The address left #connect: the port is free for others again.
    stop() {
      if (!active) return;
      active = busy = false; ticket++; device = null; filled = null;
      drop(); show('idle');
    },
  };
}
