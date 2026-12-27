import {createGraphicsConfiguration} from './graphics-configuration.mjs';
import {createSnapshotService} from './machine-snapshots.mjs';
import {createGraphicsDialog} from './graphics-dialog.mjs';
import * as Core from './core.mjs';
import * as Wizard from './wizard.mjs';
import * as Retained from '../sdk/browser/display.mjs';
import * as Visuals from './visuals.mjs';
import {HARDWARE, editedShown, shownControls} from '../sdk/browser/controls.mjs';
import {siteChannel, supportsDeviceApis} from './browser.mjs';
import * as Bundles from './site-bundle.mjs';

// Pointer, button and typed inputs may hold the same preview note. Only the first
// owner presses it and the last release lifts it; a panic forgets every owner.
export function createPreviewKeyOwners(press, lift) {
  const owners = new Set();
  const release = source => {
    if (owners.delete(source) && !owners.size) lift();
  };
  return {
    press(source) {
      if (owners.has(source)) return;
      const first = owners.size === 0;
      owners.add(source);
      if (first) press();
    },
    release,
    releaseWhere(predicate) { for (const source of owners) if (predicate(source)) release(source); },
    clear() { owners.clear(); },
  };
}

// The entry point supplies audition's bundled worker sources; the controller
// can also be mounted with explicit adapters by firmware-free integration tests.
export async function createBuilder({core = Core, wizardApi = Wizard, retained = Retained, visuals = Visuals,
  audition, supportsBrowser = supportsDeviceApis, generatedStore = null, connect = null,
  fetchPackage = url => fetch(url, {cache: 'no-store'})} = {}) {
  const $ = id => document.getElementById(id);
  document.querySelectorAll('[data-icon]').forEach(el => el.append(visuals.icon(el.dataset.icon)));
  document.querySelectorAll('[data-device-art]').forEach(el => el.append(visuals.device()));
  // Preview links can show the guide immediately; using the builder still needs acknowledgement.
  let acknowledged = false, cameBack = false;
  let builderPreview = false, loadCollection, expertMode = false, building = false;
  try { expertMode = localStorage.getItem('open-xy-expert') === 'true'; } catch {}
  const browserAllowed = supportsBrowser();
  // At #connect the site's Connect mode (connect.mjs, null in the single-file builder) takes the place of steps 1 and 4,
  // and keeps it while the machines are browsed from there. It needs other browser features than the guide. Elsewhere
  // step 1 first asks which way to install (`guide`: without XY Forever).
  let connecting = false, guide = false;
  const allowed = () => connecting ? connection.supported : browserAllowed;
  // Expert mode is for installing without XY Forever only.
  const expertOffered = () => !connecting && (guide || !connection?.supported);
  const homeUrl = () => location.pathname + location.search + (connecting ? '#connect' : '');
  $('browser-blocked').hidden = browserAllowed;
  $('risk-acknowledgement').checked = false;
  $('risk-acknowledgement').disabled = !browserAllowed;
  $('risk-continue').disabled = true;
  // MiB to two decimals, trailing zeros dropped: the experimental 4030464 bytes read as 3.84 MiB, the earlier
  // 3981312 as 3.8 MiB and 4194304 as 4 MiB (tooling.memory.mib_name).
  const kib = n => (n / 1024).toFixed(1) + ' KiB', amount = n => n < 1024 ? n + ' bytes' : kib(n), mib = n => Number((n / 1024 ** 2).toFixed(2)) + ' MiB';
  const cpuWarning = 'Uses more CPU than usual. This may reduce the total number of voices you can play at once.';
  let cpuTooltip;
  function cpuBadge(badge, high) {
    badge.removeAttribute('title');
    badge.replaceChildren('CPU-high', ...(high ? [node('span', ': ' + cpuWarning, 'sr-only')] : []));
    const show = () => {
      if (!high) return;
      if (!cpuTooltip) {
        cpuTooltip = document.createElement('div');
        cpuTooltip.className = 'cpu-high-tooltip';
        cpuTooltip.setAttribute('role', 'tooltip');
        cpuTooltip.textContent = cpuWarning; document.body.append(cpuTooltip);
      }
      cpuTooltip.hidden = false;
      const box = badge.getBoundingClientRect(), tip = cpuTooltip.getBoundingClientRect();
      cpuTooltip.style.left = Math.max(8, Math.min(box.left, window.innerWidth - tip.width - 8)) + 'px';
      cpuTooltip.style.top = (box.bottom + tip.height + 8 < window.innerHeight
        ? box.bottom + 6 : Math.max(8, box.top - tip.height - 6)) + 'px';
    };
    const hide = () => { if (cpuTooltip) cpuTooltip.hidden = true; };
    badge.onmouseenter = show; badge.onmouseleave = hide;
    const focusTarget = badge.closest('button') ?? badge;
    if (focusTarget === badge) badge.tabIndex = high ? 0 : -1;
    focusTarget.onfocus = show; focusTarget.onblur = hide;
    focusTarget.onkeydown = event => { if (event.key === 'Escape') hide(); };
  }
  document.addEventListener('scroll', () => { if (cpuTooltip) cpuTooltip.hidden = true; }, true);

  const graphicsConfiguration = createGraphicsConfiguration();
  // Experimental larger module memory (about 3.84 MiB, core.memoryKit) and shared RAM
  // (machines and one heap share about 220 MiB, core.fullMemoryKit), chosen on the machines page.
  // New selections use shared RAM when available, then expanded or standard memory (a base with the startup
  // loader never offers expanded). A saved selection keeps its own choice, and restoring a build or its
  // layout sets it.
  let expandedKit = null, fullKit = null;
  const memoryInput = $('expanded-memory'), fullMemoryInput = $('full-memory');
  memoryInput.checked = false; memoryInput.disabled = true;
  fullMemoryInput.checked = false; fullMemoryInput.disabled = true;
  const memoryMode = () => fullMemoryInput.checked ? 'full' : memoryInput.checked ? 'expanded' : 'standard';
  const expandedMemory = () => memoryMode() === 'expanded', fullMemory = () => memoryMode() === 'full';
  // Loader-base builds never offer experimental expanded memory: it shrinks the working heap loaded machines share.
  const offersExpanded = value => !value.loader && core.offersExpandedMemory(value.profile);
  // Each link also takes the machine graphics chosen (core.graphicsKit): a grayscale design with its own display
  // units links them.
  // The kit with each machine's graphics choice: the selected machines', or those of a selection about to be applied
  // (a saved layout's, a does-not-fit hint's), by ID.
  const graphicsFor = (memory, selection) => core.graphicsKit(memory, graphicsConfiguration.settings(
    selection ? kit.machines.filter(m => selection.includes(m.id)) : selectedBuiltIns()));
  const defaultMemory = () => fullKit ? 'full' : 'expanded';
  const memoryKitFor = mode => mode === 'full' ? fullKit : (mode === 'expanded' || mode === true) ? expandedKit : kit;
  const kitFor = (mode, selection) => graphicsFor(memoryKitFor(mode), selection), chosenKit = () => kitFor(memoryMode());
  const expandedSize = () => mib(expandedKit.profile.reserved_bytes);
  const fullTotalSize = () => mib(fullKit.fullMemory.pool_end - fullKit.fullMemory.module_base);
  // The pool the firmware gets, after the module and what hot_code keeps behind it.
  const fullPoolFor = (memory, {sizes, extensions = []}) => core.fullPoolLayout(memory.profile, sizes.allocated,
    core.stepSettings(memory, extensions).hot_code === 1 ? core.hotHomeBytes(memory.profile) : 0);
  // A does-not-fit message, pointing to the smallest larger option this site offers that
  // would fit the selection (any failure there means no hint).
  // Only after a selection fails to fit: at most two in-browser links, under a millisecond.
  const fitsOption = (mode, selection, layoutNumbers, extensions) => {
    const candidate = memoryKitFor(mode);
    if (!candidate) return false;
    try {
      const {builtIn, loadable} = core.partitionSelection(candidate, selection);
      const result = core.linkKit(graphicsFor(candidate, builtIn), builtIn, layoutNumbers, extensions);
      core.checkLoadableSelection(candidate, result, loadable);
      return true;
    } catch { return false; }
  };
  const fitsLarger = (selection, layoutNumbers, extensions, current = memoryMode()) => {
    const candidates = current === 'standard' ? ['expanded', 'full'] : current === 'expanded' ? ['full'] : [];
    return candidates.find(mode => fitsOption(mode, selection, layoutNumbers, extensions)) ?? null;
  };
  // No hint while an OS is being checked: it sets the option itself.
  const sentence = message => /[.!?]$/.test(message) ? message : message + '.';
  const largerHint = (then, target = 'expanded') => target === 'full'
    ? ` Turn on “Use shared RAM (${fullTotalSize()})” (experimental) ${then}.`
    : ` Turn on “Use ${expandedSize()} for machines” (experimental) ${then}.`;
  // A selection over the limit in one short line, from the failed link's sizes when it says them (core.linkKit's own
  // message, naming every machine's size, is for the tools); any other capacity error as it is.
  const brief = error => error.sizes ? 'Over the memory limit by ' + amount(error.sizes.over) + '.' : error.message;
  const roomHint = (message, then, ...selection) => {
    const target = !checkingOs && fitsLarger(...selection);
    return sentence(message) + (target ? largerHint(then, target) : '');
  };
  let kit, stock, catalog, selected = [], selectedExtensions = [], inspected, inspectedLocked = null, inspectedExtension, linked, downloadUrl, built, builtZip = null, builtMeta = null, layout, revision = 0;
  const packageCache = new Map();
  // Encrypted site bundles (site-bundle.mjs): the site's kit as served, which unlocked bundles are spliced into;
  // the bundles it lists; those unlocked here; and the tail of the queue unlocks and forgets run in, one at a time.
  let siteSource = null, siteBundles = [], unlockedBundles = [], bundleQueue = Promise.resolve(), bundleEpoch = 0;
  // The machine numbers of this person's firmware (core.mjs assignNumbers): from their
  // last build here, or a layout.json they load. Kept in this browser as a convenience;
  // the layout.json in every download is the record.
  const NUMBERS_KEY = 'open-xy-machine-numbers';
  const SELECTION_KEY = 'open-xy-selection';
  // Ticked for a browser with no saved selection (for now, the CPU extension: ticked, every speed-up it names is
  // on, as it has no settings); a saved selection keeps its own extensions.
  const DEFAULT_EXTENSIONS = ['cpu'];
  let selectionError = '', selectionRemembered = false;
  // Connect mode: the mod files on the OP–XY (IDs), and those of them the next Install removes, each with whether it
  // was ticked before. Ticking one keeps it.
  let installed = new Set();
  const removing = new Map();
  const keepSelected = () => { for (const id of selected) removing.delete(id); };
  const installedState = m => !m?.loadable || !installed.has(m.id) ? ''
    : removing.has(m.id) ? 'Will be removed' : selected.includes(m.id) ? 'Installed' : 'Installed, off';
  // The last machine on an OP–XY can go too: a loader base builds without any.
  const needsMachine = () => !selected.length && !(kit?.loader && installed.size);
  // Each unlocked bundle's machines, as its listing names them.
  const bundleMachines = bundles => bundles.map(b => b.listing.machines.map(m => m.id));
  function rememberSelection() {
    selectionRemembered = true; keepSelected();
    try {
      let saved = null;
      try { saved = JSON.parse(localStorage.getItem(SELECTION_KEY) ?? 'null'); } catch { /* none to carry */ }
      // The bundle machines this browser has been offered, so one a bundle adds later is taken (core.bundleSelection).
      localStorage.setItem(SELECTION_KEY, JSON.stringify({format:'opxy-selection/1', profile:kit.profile.id,
        selected, extensions:selectedExtensions, expandedMemory:expandedMemory(), memoryMode:memoryMode(),
        offered:core.offeredMachines(saved, bundleMachines(unlockedBundles))}));
      $('selection-memory').textContent = 'Selections are saved automatically in this browser.';
    } catch {
      $('selection-memory').textContent = 'Browser storage is unavailable. Selections will not survive a refresh.';
    }
  }
  let numbers = null;
  function rememberNumbers(value) {
    numbers = value;
    try { localStorage.setItem(NUMBERS_KEY, JSON.stringify({profile: kit.profile.id, machines: value})); } catch {}
  }
  // How the machine list is searched, filtered and sorted (core.browseMachines).
  // Favorites are kept in this browser only, by machine ID.
  const FAVORITES_KEY = 'open-xy-favorite-machines';
  // Sources are toggled each on its own, as keywords are: none shown means all.
  const browsing = {query: '', kind: 'all', keywords: [], favoritesOnly: false, sort: 'featured', sources: []};
  // The sources toggled on and the sections folded, kept for this browser session only.
  const GALLERY_KEY = 'open-xy-gallery-view';
  const ACCEPTED_KEY = 'open-xy-risks-accepted';
  let folded = new Set();
  try {
    const stored = JSON.parse(sessionStorage.getItem(GALLERY_KEY) ?? '{}');
    if (Array.isArray(stored.sources)) browsing.sources = stored.sources.filter(source => typeof source === 'string');
    if (Array.isArray(stored.folded)) folded = new Set(stored.folded.filter(source => typeof source === 'string'));
  } catch {}
  function rememberGallery() {
    try { sessionStorage.setItem(GALLERY_KEY, JSON.stringify({sources: browsing.sources, folded: [...folded]})); } catch {}
  }
  let favorites = new Set();
  try {
    const stored = JSON.parse(localStorage.getItem(FAVORITES_KEY) ?? '[]');
    if (Array.isArray(stored)) favorites = new Set(stored.filter(id => typeof id === 'string'));
  } catch {}
  function toggleFavorite(id) {
    if (!favorites.delete(id)) favorites.add(id);
    try { localStorage.setItem(FAVORITES_KEY, JSON.stringify([...favorites])); } catch {}
  }
  // What changed since this browser last opened these machines (core.machineNews): a New or Updated tag on cards.
  const SEEN_KEY = 'open-xy-seen-machines';
  let news = new Map();
  function noteNews() {
    let stored = null;
    try { stored = JSON.parse(localStorage.getItem(SEEN_KEY) ?? 'null'); } catch {}
    const result = core.machineNews(catalogMachines(), stored, Date.now());
    news = result.news;
    try { localStorage.setItem(SEEN_KEY, JSON.stringify(result.seen)); } catch {}
  }
  // Named machine selections, kept in this browser only (core.readPresets). A preset
  // chooses machines; their numbers still come from the layout.
  const PRESETS_KEY = 'open-xy-machine-presets';
  let presets = [];
  try { presets = core.readPresets(JSON.parse(localStorage.getItem(PRESETS_KEY) ?? '[]')); } catch {}
  function storePresets(next) {
    presets = next;
    try { localStorage.setItem(PRESETS_KEY, JSON.stringify(presets)); }
    catch { $('preset-message').textContent = 'This browser could not keep the preset; it lasts until you leave the page.'; }
    renderPresets();
  }
  let stopPreview = () => {}, previewRevision = 0;
  let stopAudio = () => {};
  window.addEventListener('blur', () => stopAudio());
  window.addEventListener('pagehide', () => stopPreview());
  document.addEventListener('visibilitychange', () => { if (document.hidden) stopAudio(); });
  document.addEventListener('keydown', event => { if (event.key === 'Escape') stopAudio(); });
  const status = (message = '', error = false) => { $('status').textContent = message; $('status').dataset.error = String(error); };
  const fail = error => status(error.message || String(error), true);
  function invalidate(stopWizard = true) {
    if (stopWizard) wizard.invalidate();
    revision++; layout = built = builtMeta = builtZip = null;
    if (downloadUrl) { URL.revokeObjectURL(downloadUrl); downloadUrl = null; }
    $('download').removeAttribute('href');
    $('flow-download').removeAttribute('href');
    document.querySelector('[data-step="4"]').disabled = true;
  }
  function navigate(step) {
    stopAudio();
    if ($('selected-previews').open) $('selected-previews').close();
    if (builderPreview && ![2, 3, 5].includes(step)) {
      builderPreview = false;
      history.replaceState(null, '', homeUrl());
      ready();
      if (!acknowledged) { showEntryGate(); return; }
    }
    wizard.navigate(step);
    closeDrawer(false);
    if ([2, 3].includes(step)) $(step === 2 ? 'machine-memory-host' : 'extension-memory-host').append($('memory-choice'));
    const page = connecting && [1, 4].includes(step) ? 6 : step === 1 && connection?.supported && !guide ? 7 : step;
    document.querySelectorAll('[data-page]').forEach(p => p.hidden = Number(p.dataset.page) !== page);
    document.querySelectorAll('.steps button').forEach(b => {
      if (Number(b.dataset.step) === step) b.setAttribute('aria-current', 'step'); else b.removeAttribute('aria-current');
    });
    $('expert-mode').hidden = !expertOffered();
    document.querySelector(`[data-page="${page}"] h1`).focus();
    visuals.reveal(document.querySelector(`[data-page="${page}"]`));
    if (page !== 6) { connection?.leave(); return; }
    $('connect-eyebrow').textContent = step === 1 ? 'Step 1 of 4 · OP–XY' : 'Step 4 of 4 · Install';
    $('connect-step').textContent = step === 1 ? 'Connect' : 'Install';
    connection.start(step, cameBack);
  }
  function ready() {
    $('choose').disabled = !(kit && stock);
    // Without an OS, Machines and Extensions open the browsing preview instead.
    document.querySelector('.steps [data-step="2"]').disabled = !kit;
    // Extensions in files need no machine beside them.
    $('choose-extensions').disabled = !(kit && (selected.length || core.loadableExtensions(kit).length) && (stock || builderPreview));
    document.querySelector('.steps [data-step="3"]').disabled = stock ? $('choose-extensions').disabled : !kit;
    const reason = builderPreview ? 'You are in audition preview. Open the builder and load your OS to build firmware.'
      : !stock ? 'Load your OS in Step 1 before building. Your selections will be kept.'
      : needsMachine() ? 'Choose at least one machine.'
      : !linked ? 'This selection cannot be built. ' + (selectionError || 'Choose fewer machines.') : '';
    $('build').disabled = !!reason || building;
    // Connect mode builds in step 4; the guide opens it with a finished build.
    document.querySelector('.steps [data-step="4"]').disabled = connecting ? !!reason : !built;
    $('expert-mode').disabled = builderPreview || !acknowledged || !kit;
    $('just-browsing').hidden = builderPreview;
    $('expert-build').disabled = !!reason || building;
    $('expert-run').disabled = !!reason || building || !wizard.supportsQuickInstall();
    $('expert-save').disabled = !kit || builderPreview;
    $('expert-reason').textContent = reason || (!wizard.supportsQuickInstall() ? 'USB copying needs a desktop browser with WebUSB. You can still build a ZIP.' : 'Ready to build and copy.');
    if (kit) facts($('expert-summary'), {
      OS: stock ? 'Verified OS 1.2.1 loaded' : 'Choose os.ldr',
      Machines: selectedMachines().map(m => m.title ?? m.name).join(' + ') || 'None',
      ...memoryFact(),
      Extensions: chosenExtensions().map(e => e.name).join(', ') || 'None',
    });
    $('build-reason').textContent = reason;
    $('build-setup').hidden = !(builderPreview || !stock);
    $('preview-selected').disabled = !(kit && selectedMachines().length);
  }

  const wizard = wizardApi.createWizard({ getKit: () => kit, getSelected: () => selected, hasDownload: () => !!downloadUrl,
    getFiles: () => built, getBuildMeta: () => builtMeta,
    onFirmware: (file, isCurrent) => acceptFirmware(file, isCurrent),
    onQuickExit() { navigate(5); },
    onPreviewExit() {
      history.replaceState(null, '', homeUrl());
      if (acknowledged) navigate(1); else showEntryGate();
    },
  });
  const connection = connect?.({
    // The kit as this page installs it: each file in the look chosen for it, once worked out (prepare).
    kit: () => kit && core.lookedKit(kit, fileLooks.current(packageRows())),
    // Works out, before Connect compares them with what the OP–XY holds (`held`: CRC-32 by ID), the file of each chosen
    // machine in its look, and every look of a file there that isn't chosen and isn't the published one, so that a copy in
    // either look of this release counts as up to date. `onProgress(done, total)`. Null when there is nothing to fetch.
    prepare(held, chosen, onProgress = () => {}) {
      const work = packageRows().flatMap(pkg => {
        const m = fileMachine(pkg);
        if (!m) return [];
        const look = chosen.includes(pkg.id) ? graphicsConfiguration.modeFor(m)
          : held.has(pkg.id) && held.get(pkg.id) !== pkg.crc32 ? 'grayscale' : null;
        return look && !fileLooks.known(pkg, look) ? [[pkg, look]] : [];
      });
      if (!work.length) return null;
      onProgress(0, work.length);
      return core.inTurns(work, LOOKS_AT_ONCE, ([pkg, look]) => fileLooks.look(pkg, look), onProgress);
    },
    selection: () => selected, numbers: () => numbers, hasOs: () => stock != null,
    // Whether a choice was made in this browser, now or before.
    remembered: () => selectionRemembered,
    // One OS file, or an Open-XY made from it: whether it was accepted.
    async loadOs(bytes) {
      const accepted = await acceptFirmware(new File([bytes], 'os.ldr'), () => connecting);
      if (!accepted) status();
      return accepted;
    },
    // The loadable machines and extensions that are on there (null: this page's choice stays), and the machine numbers.
    use({on, numbers: held}) {
      const next = on ? [...core.partitionSelection(kit, selected).builtIn, ...on] : selected;
      const same = (a, b) => JSON.stringify([...a].sort()) === JSON.stringify([...b].sort());
      // Nothing new (the OP–XY came back): a finished build stays.
      if (same(next, selected) && same(Object.entries(held), Object.entries(numbers ?? {}))) return;
      selected = next; numbers = held; keepSelected();
      invalidate(); renderMachines(); renderExtensions(); recalculate();
    },
    // The mod files on the OP–XY (IDs), after each read of it.
    present(ids) {
      // The same files as before: the lists stay, so a read never takes a row from under a click.
      const same = installed.size === new Set(ids).size && ids.every(id => installed.has(id));
      installed = new Set(ids);
      for (const id of [...removing.keys()]) if (!installed.has(id)) removing.delete(id);
      if (kit && !same) { showInspected(); renderExtensions(); recalculate(); }
    },
    removing: () => [...removing.keys()],
    next() { navigate(2); recalculate(); },
    extensions() { navigate(3); recalculate(); },
    install,
    // The first screen, with every way to install.
    other() { guide = false; location.hash = ''; },
    loadable: () => core.partitionSelection(kitFor(memoryMode()), selected).loadable,
    // It counts what goes on the OP–XY as files, as Connect counts what is there: not the extensions linked into the OS.
    summary() {
      const files = this.loadable(), extensions = core.loadableExtensions(kit).filter(({id}) => files.includes(id)).length;
      return {version: kit.version + (siteChannel() === 'beta' ? ' beta' : ''), machines: files.length - extensions, extensions};
    },
    // The build's ZIP; throws what stops it.
    async build() {
      let why = null;
      if (await build(false, {say() {}, failed(error) { why = error; }})) return builtZip;
      throw why ?? new Error(selectionError || 'The build was stopped.');
    },
    // This site's files of these mods, by ID, whether they are selected or not, each in its look. A selected one whose
    // look couldn't be worked out stops the install rather than go as published (one not selected goes as published).
    async modFiles(ids) {
      const files = new Map();
      await core.inTurns(packageRows().filter(({id}) => ids.includes(id)), LOOKS_AT_ONCE, async pkg => {
        files.set(pkg.id, await lookedBytes(pkg, selected.includes(pkg.id)) ?? await publishedBytes(pkg));
      });
      return files;
    },
    // While it builds and writes, nothing else on the page can be used, and the address stays (openPreviewLink).
    installing(on) {
      writing = on;
      if (on) rememberSelection();
      for (const id of ['phase-nav', 'just-browsing']) $(id).inert = on;
      window[on ? 'addEventListener' : 'removeEventListener']('beforeunload', stayOpen);
    },
  });
  const stayOpen = event => event.preventDefault();
  let writing = false;
  // Step 4 of Connect mode, already under way.
  function install() { navigate(4); connection.install(); }
  // Whether the address asks for the Connect screen; a preview opened from it leads back to it.
  function setConnecting(on) {
    if (!connection || on === connecting) return false;
    connecting = on;
    if (!on) connection.stop();
    document.querySelector('.steps [data-step="1"]').lastElementChild.lastChild.data = on ? 'OP–XY' : 'OS';
    document.querySelector('.machine-tray [data-step="1"]').textContent = on ? '← OP–XY' : '← OS';
    $('build-setup').textContent = on ? 'Connect your OP–XY' : 'Go to OS setup';
    $('build').textContent = on ? 'Continue →' : 'Build firmware →';
    return true;
  }
  function showEntryGate() {
    stopPreview();
    ++previewRevision;
    if (connecting && !connection.supported) {
      $('browser-gate').hidden = $('risk-gate').hidden = $('phase-nav').hidden = true;
      $('builder-workspace').hidden = $('builder-workspace').inert = false;
      status(); navigate(1);
      return;
    }
    $('risk-acknowledgement').disabled = !allowed();
    wizard.navigate(1);
    $('browser-gate').hidden = allowed();
    $('risk-gate').hidden = !allowed();
    $('phase-nav').hidden = true;
    $('builder-workspace').hidden = true;
    $('builder-workspace').inert = true;
  }
  function openPreviewLink() {
    // Leaving #connect closes the port: while Open-XY is written, Back or another address is undone.
    if (writing && location.hash !== '#connect') {
      history.pushState(null, '', location.pathname + location.search + '#connect');
      return status('Wait until Open-XY is installed: leaving now would cut it short.');
    }
    if (/^#preview\/expert\b/.test(location.hash) && !expertOffered()) history.replaceState(null, '', homeUrl());
    const match = /^#preview\/(machines|extensions|settings|expert)(?:\/([a-z0-9_-]+))?$/.exec(location.hash);
    const leavingMachines = builderPreview && !match;
    const moved = setConnecting(location.hash === '#connect' || connecting && location.hash.startsWith('#preview/'));
    builderPreview = !!match;
    if (builderPreview || wizard.previewLink(location.hash)) {
      $('browser-gate').hidden = true;
      $('risk-gate').hidden = true;
      $('builder-workspace').hidden = false;
      $('builder-workspace').inert = false;
      if (!acknowledged) $('status').textContent = '';
      if (builderPreview) {
        loadCollection?.();
        $('phase-nav').hidden = false;
        navigate(match[1] === 'expert' ? 5 : match[1] === 'machines' ? 2 : 3);
        if (kit) {
          if (match[1] !== 'machines') inspectExtension((offeredExtensions().find(e => e.id === match[2]) ?? offeredExtensions()[0])?.id);
          else {
            const all = catalogMachines();
            inspect(all.find(m => m.id === match[2])?.id ?? all[0]?.id);
            if (match[2]) cards.get(match[2])?.card.scrollIntoView?.({block: 'center'});
          }
          recalculate();
        }
      } else {
        $('phase-nav').hidden = !acknowledged;
        guide = true;
        navigate(wizard.previewPage());
      }
    } else if (!acknowledged) showEntryGate();
    else if (leavingMachines || moved) navigate(1);
    if (connecting && acknowledged && kit) connection.start(1, cameBack);
    if (builderPreview || leavingMachines || moved) ready();
  }
  window.addEventListener('hashchange', openPreviewLink);
  if (connection?.supported) {
    $('ways-get').href = connection.getXyForever;
    // Connected before: the page opens at Connect.
    if (!location.hash && connection.before) history.replaceState(null, '', location.pathname + location.search + '#connect');
    $('ways-connect').onclick = () => {
      history.pushState(null, '', location.pathname + location.search + '#connect');
      openPreviewLink();
    };
    $('ways-without').onclick = () => { guide = true; navigate(expertMode ? 5 : 1); };
  }
  openPreviewLink();
  // Machine previews may load the collection without acknowledging the notice.
  // Leaving a preview still returns to the gate; installing requires acknowledgement.
  await new Promise(resolve => {
    loadCollection = resolve;
    if (builderPreview) resolve();
    $('risk-acknowledgement').onchange = () => {
      $('risk-continue').disabled = !allowed() || !$('risk-acknowledgement').checked;
    };
    const enter = () => {
      acknowledged = true;
      $('risk-gate').hidden = true;
      $('phase-nav').hidden = false;
      $('builder-workspace').hidden = false;
      $('builder-workspace').inert = false;
      navigate(expertMode && expertOffered() ? 5 : 1);
      if (kit) ready();
      resolve();
    };
    $('risk-form').onsubmit = event => {
      event.preventDefault();
      if (!allowed() || !$('risk-acknowledgement').checked || !$('risk-form').reportValidity()) return;
      try { sessionStorage.setItem(ACCEPTED_KEY, 'true'); } catch { /* asked again next time */ }
      enter();
    };
    // Back from XY Forever's site in the same tab: the notice was accepted on the way there.
    let accepted = false;
    try { accepted = sessionStorage.getItem(ACCEPTED_KEY) === 'true'; } catch { /* asked again */ }
    if (accepted && connecting && allowed()) {
      cameBack = document.referrer.startsWith(new URL(connection.getXyForever).origin + '/');
      enter();
    }
  });

  async function readBounded(file, limit) {
    core.requireThat(file && file.size > 0 && file.size <= limit, 'Missing or oversized file');
    return new Uint8Array(await file.arrayBuffer());
  }
  // These authored examples use the same paint conversion as packaged artwork.
  const graphicsExamples = visuals.graphicsExamples(core.artworkForGraphics);
  $('graphics-examples').replaceChildren(...graphicsExamples.elements);
  $('preview-controls-panel').ontoggle = () => {
    if (!$('preview-controls-panel').open) stopAudio();
  };
  const catalogMachines = () => core.allMachines(kit);
  // A machine in its own file: its preview file beside its package, fetched when its screen shows or it is inspected
  // (core.loadPackagePreview). Without it, its card keeps its icon.
  const fetchBytes = async url => {
    const response = await fetchPackage(url);
    // The status goes with the error: a 4xx answer means the site has no such file (core.loadPackagePreview).
    if (!response?.ok) throw Object.assign(new Error(`missing ${url} (HTTP ${response?.status ?? 'error'})`), {status: response?.status});
    return new Uint8Array(await response.arrayBuffer());
  };
  // A bundle machine's comes from the unlocked bundle (Bundles.bundledPreview), never from the site, even once forgotten.
  const previewBytes = m => async url => {
    if (!m.previewFile?.bundled) return fetchBytes(url);
    const bundled = Bundles.bundledPreview(unlockedBundles, m);
    core.requireThat(bundled instanceof Uint8Array, `${m.id}: no unlocked bundle holds its preview`);
    return bundled;
  };
  // A preview found missing for good (a card or the side panel may find it first) changes what the note says.
  const loadPreview = m => core.loadPackagePreview(m, previewBytes(m)).then(found => {
    if (!found && core.previewMissing(m) && selected.includes(m.id)) updateOverrideCount();
    return found;
  });
  // Each machine file in the look chosen for it (core.createFileLooks), as this page installs it. A refusal found later
  // changes what the summary says.
  const LOOKS_AT_ONCE = 4;
  const packageRows = () => kit?.packages?.packages ?? [];
  const fileMachine = pkg => catalogMachines().find(m => m.id === pkg.id);
  const fileLooks = core.createFileLooks({machineFor: fileMachine, modeFor: m => graphicsConfiguration.modeFor(m), loadPreview,
    publishedBytes, settled(pkg, look, {refused}) { if (refused) keptInColour(pkg.id); }});
  // A file found to install as published: the summary says so at once; its card and side panel show it in colour, those
  // found together redrawn once.
  let keptIds = null;
  function keptInColour(id) {
    updateOverrideCount();
    if (keptIds) { keptIds.add(id); return; }
    keptIds = new Set([id]);
    setTimeout(() => {
      const ids = keptIds; keptIds = null;
      if (!kit) return;
      redrawMachines();
      if (ids.has(inspected)) inspect(inspected, {retry: false});
    }, 0);
  }
  // The machine list drawn again, its focused card or checkbox focused again.
  function redrawMachines() {
    const focused = document.activeElement, list = $('machines');
    const id = focused?.dataset?.id, label = focused?.getAttribute?.('aria-label');
    const again = focused && list.contains?.(focused) ? id ? `.card-open[data-id="${CSS.escape(id)}"]`
      : label ? `[aria-label="${CSS.escape(label)}"]` : null : null;
    renderMachines();
    if (again) list.querySelector?.(again)?.focus();
  }
  const refusedLook = m => { const pkg = m.loadable && packageRows().find(row => row.id === m.id); return Boolean(pkg && fileLooks.refused(pkg)); };
  // A file's bytes in its look now, or null for the published file. `required`: a look that couldn't be worked out (a
  // fetch failed) throws instead, so a file isn't installed in colour while the page says grayscale.
  async function lookedBytes(pkg, required) {
    const {file, sure, error} = await fileLooks.look(pkg);
    if (!sure && required) throw new Error(`${core.machineTitle(fileMachine(pkg))}: its file couldn’t be prepared in grayscale (${error}). Try again.`);
    return file?.bytes ?? null;
  }
  const selectedBuiltIns = () => kit?.machines.filter(machine => selected.includes(machine.id)) ?? [];
  const selectedMachines = () => catalogMachines().filter(machine => selected.includes(machine.id));
  // The Extensions page's: those linked into the OS, whose choice is selectedExtensions, then those the loader loads
  // from files, whose choice is in `selected` with the machines' files.
  const offeredExtensions = () => [...(kit?.extensions ?? []), ...core.loadableExtensions(kit)];
  const extensionChosen = e => (e.loadable ? selected : selectedExtensions).includes(e.id);
  const chosenExtensions = () => offeredExtensions().filter(extensionChosen);
  // The memory chosen, for the summaries, where this kit offers a choice.
  const memoryFact = () => !expandedKit && !fullKit ? {} : {Memory: fullMemory() ? 'Shared RAM, ' + fullTotalSize() + ' (experimental)'
    : expandedMemory() ? expandedSize() + ' (experimental)' : 'Standard'};
  const GRAPHICS_NOTE = $('graphics-note').textContent;
  // The selected machine files whose grayscale design has its own display code: a file can't swap it, so they stay in
  // colour (core.graphicsForMachine).
  // So are those whose file can't be rewritten exactly (FileLooks.refused), once tried.
  const filesKeptInColour = () => selectedMachines().filter(m => m.loadable && (m.grayscaleCode === true || refusedLook(m)));
  // The look a machine is installed in, as the summary says it and its card and side panel show it.
  const installedLook = m => refusedLook(m) ? 'colorful' : graphicsConfiguration.modeFor(m);
  // What a build does to machine screens, from the looks of the selected machines with screens (`modes`), as the summary
  // and the download page say it.
  function graphicsWords(modes, count = 0) {
    const set = new Set(modes);
    return (set.size > 1 ? 'Per-machine settings' : set.has('grayscale') ? 'Grayscale' : set.size ? 'Original designs' : 'Stock screens unchanged') +
      (count ? ' · ' + count + ' customized' : '');
  }
  function updateOverrideCount() {
    const {enabled:grayscale, customized:count} = graphicsConfiguration.summary(selectedMachines());
    $('grayscale-graphics').checked = grayscale;
    graphicsExamples.setGraphics(grayscale ? 'grayscale' : 'colorful');
    $('graphics-overrides-count').textContent = count ? `${count} machine${count === 1 ? '' : 's'} customized` : 'All machines use the default.';
    $('graphics-extension').className = 'machine graphics-extension' + (grayscale ? ' selected' : '');
    const kept = grayscale ? filesKeptInColour() : [];
    $('graphics-note').textContent = GRAPHICS_NOTE + (kept.length
      ? ' ' + kept.map(core.machineTitle).join(', ') + ' stay in colour: ' + (kept.every(m => m.grayscaleCode === true)
        ? 'a machine file can’t change the display code of its grayscale design.' : 'their files can’t be recoloured here, so they install as published.') : '');
    if (!kit) return;
    const enabled = chosenExtensions().length + Number(grayscale);
    $('extension-count').textContent = enabled ? enabled + ' selected' : 'None selected';
    facts($('build-selection'), {
      Machines: selectedMachines().map(m => m.title ?? m.name).join(', ') || 'None',
      Extensions: chosenExtensions().map(e => e.name).join(', ') || 'None',
      ...memoryFact(),
      'Machine graphics': graphicsWords(selectedMachines().filter(core.hasScreen).map(installedLook), count),
    });
  }
  function graphicsChanged(machine) {
    updateOverrideCount(); invalidate(); ready();
    // A grayscale design with its own display units links other code: the memory it takes is linked again.
    if (kit?.graphicsObjects) recalculate();
    if (kit) renderMachines();  // the cards' screens follow each machine's graphics
    if (inspected && (!machine || inspected === machine.id)) inspect(inspected);
  }
  // Machine screens, for the gallery's cards and the graphics dialog.
  const snapshots = createSnapshotService();
  const graphicsDialog = createGraphicsDialog({
    elements:Object.fromEntries(['selected-previews', 'selected-previews-list', 'selected-previews-count',
      'close-selected-previews', 'graphics-all-grayscale', 'graphics-all-original'].map(id => [id, $(id)])),
    configuration:graphicsConfiguration, snapshots, onChange:graphicsChanged, beforeOpen:() => stopAudio(), keptInColour:m => refusedLook(m),
  });
  window.addEventListener('pagehide', graphicsDialog.clear);
  // The screens of machines in their own files are fetched first (one that fails shows as it would without), the button
  // saying so meanwhile; the dialog then opens on the selection as it is by then, for the last click only.
  let configuring = 0;
  $('preview-selected').onclick = async () => {
    const mine = ++configuring, button = $('preview-selected'), pending = selectedMachines().filter(core.pendingPreview);
    if (pending.length) { button.disabled = true; button.setAttribute('aria-busy', 'true'); button.textContent = 'Loading screens…'; }
    try { await Promise.all(pending.map(loadPreview)); }
    finally {
      if (mine === configuring) { button.removeAttribute('aria-busy'); button.textContent = 'Configure'; ready(); }
    }
    if (mine !== configuring || !kit || !selectedMachines().length) return;
    graphicsDialog.open({machines:selectedMachines(), screenTemplate:kit.screenTemplate});
  };
  // osApplied counts OS loads that set the memory and selection (layout restores wait for them).
  let ticket = 0, checkingOs = false, osApplied = 0;
  // An OS check is over (or abandoned): the option and layouts can change memory again.
  const endOsCheck = () => { checkingOs = false; memoryInput.disabled = !expandedKit; fullMemoryInput.disabled = !fullKit; $('restore').disabled = false; };
  async function acceptFirmware(file, isCurrent = () => true) {
    if (!file || !kit || !isCurrent()) return false;
    wizard.clearSourceBackup();
    const current = ++ticket; invalidate();
    stock = null; ready();
    try {
      // The OS sets the memory choice, so neither it nor a layout can change it while it is checked.
      memoryInput.disabled = fullMemoryInput.disabled = $('restore').disabled = true; checkingOs = true;
      wizard.setFirmwareState('checking');
      $('firmware-result').textContent = 'Verifying ' + file.name + '…';
      const recovered = await core.recoverFirmware(kit, await readBounded(file, 16 * 1024 ** 2), numbers);
      if (current !== ticket || !isCurrent()) return false;
      stock = recovered.stock;
      // An open-xy OS whose module base and heap edits match a layout sets the choice
      // to it, even when its machines cannot be rebuilt here. Stock OS, or an OS of
      // no known layout, keeps the current one. A change is said, never silent.
      const memoryChange = recovered.memory === 'expanded' && !expandedKit
        ? 'it uses experimental expanded memory, which this site does not offer; ' +
          (fullMemory() ? 'shared RAM' : 'standard memory') + ' is used'
        : recovered.memory ? setMemoryMode(recovered.memory) : '';
      const memoryNote = memoryChange && ' · ' + memoryChange;
      if (recovered.selected) {
        if (!selectionRemembered) {
          osApplied++;  // a layout read meanwhile would undo it (a memory change is caught by itself)
          selected = recovered.selected; selectedExtensions = recovered.extensions ?? [];
          // An OS whose machines' grayscale designs have their own units says which look each was built in: those
          // machines are set to it, so the next build gives the same OS.
          if (graphicsConfiguration.recovered(selectedMachines(), recovered.graphics)) updateOverrideCount();
          renderMachines();
        }
        // The capability values recovery reports (recovered.settings) are not carried: an extension has no
        // settings here, so the next build turns on everything its extensions declare.
        renderExtensions();
        $('firmware-result').textContent = (selectionRemembered
          ? '✓ open-xy OS verified · your saved choices are kept'
          : '✓ open-xy OS with ' + selectionNames().join(' + ')) + memoryNote;
      } else {
        $('firmware-result').textContent = (recovered.looksUnmatched
          ? '✓ OP–XY OS 1.2.1 verified · this OS’s machine graphics could not be matched (more than ' +
            core.RECOVERABLE_LOOK_OWNERS + ' machines with their own grayscale design, set differently) · choose your machines, extensions and graphics again'
          : recovered.earlier
          ? '✓ OP–XY OS 1.2.1 recovered from an earlier open-xy OS · choose your machines and extensions again'
          : '✓ OP–XY OS 1.2.1 verified · ' + file.name) + memoryNote;
      }
      wizard.setFirmwareState('loaded');
      $('files-title').focus();
      // One link for what this OS set, after clearing the status so a selection
      // that cannot be built says why.
      // The check is over: the option can change again, and the link below may suggest it.
      endOsCheck();
      status(); recalculate();
      ready();
      return true;
    } catch (error) {
      if (current !== ticket || !isCurrent()) return false;
      $('firmware-result').textContent = 'OS not loaded';
      fail(error); ready();
      return false;
    } finally {
      if (current === ticket) endOsCheck();
      if (current === ticket && !stock) {
        wizard.setFirmwareState('empty');
        $('firmware-result').textContent = 'OS not loaded';
      }
    }
  }
  function node(tag, text, className) {
    const el = document.createElement(tag); if (text !== undefined) el.textContent = text;
    if (className) el.className = className; return el;
  }
  function facts(target, values) {
    target.replaceChildren(...Object.entries(values).flatMap(([name, value]) => [node('dt', name), node('dd', value)]));
  }
  function sourceLinks(source) {
    const link = (text, url) => {
      const anchor = node('a', text);
      anchor.href = url; anchor.target = '_blank'; anchor.rel = 'noopener noreferrer';
      return anchor;
    };
    return ['Maintained by ', link('@' + source.maintainer, 'https://github.com/' + source.maintainer),
      ' · ', link(core.sourceName(source), source.repository),
      ' · ', link('Source at ' + source.tag, core.sourceUrl(source))];
  }
  const KIND_TITLES = {synth: 'Synthesizer', effect: 'Send effect', drum: 'Synthesis drum kit', sample: 'Sample engine', player: 'Note player', controller: 'Controller · Aux 12 (CV)'};
  const KIND_NAMES = {synth: 'Synth', effect: 'Effect', drum: 'Drum kit', sample: 'Sample', player: 'Player', controller: 'Aux controller'};
  function describeMachine(target, m) {
    const part = name => target.querySelector('.' + name);
    // A builder title (SDK 1.32) names the machine here; the OP–XY shows its name.
    part('detail-kind').textContent = KIND_TITLES[core.browseKind(m)] +
      (m.title ? ' · “' + m.name + '” on the OP–XY' : '');
    part('detail-name').textContent = m.title ?? m.name; part('detail-description').textContent = m.description;
    // Each catalog keyword lists every machine that shares it.
    part('detail-keywords').hidden = !m.keywords?.length;
    part('detail-keywords').replaceChildren(...(m.keywords ?? []).map(keyword => {
      const button = node('button', keyword, 'tag'); button.type = 'button';
      button.setAttribute('aria-label', 'Show all ' + keyword + ' machines');
      button.onclick = () => {
        Object.assign(browsing, {query: '', kind: 'all', keywords: [keyword], favoritesOnly: false, sources: []});
        rememberGallery();
        syncBrowsing(); renderMachines();
      };
      return button;
    }));
    // Explain the practical voice-count tradeoff immediately on hover or focus.
    const high = core.cpuHigh(m);
    part('detail-cpu-high').hidden = !high;
    cpuBadge(part('detail-cpu-high'), high);
    part('community-notice').hidden = m.origin !== 'catalog';
    // A site bundle's machine carries its bundle's tag.
    const bundle = bundleOf(m.id);
    part('detail-bundle').hidden = !bundle;
    part('detail-bundle').textContent = bundle ? Bundles.bundleTag(bundle) : '';
    part('detail-locked').hidden = true;
    // Credit the catalog's maintainer and repository, with the exact release source;
    // Open-XY's own catalog machines (core.ORIGINS) name the project instead.
    if (m.origin === 'catalog') {
      part('detail-source').replaceChildren(...sourceLinks(m.source));
    } else if (m.origin === 'official') {
      part('detail-source').replaceChildren('Open-XY machine', ...sourceLinks(m.source).slice(2));
    } else part('detail-source').textContent = bundle ? 'From ' + bundle.listing.title + ', unlocked in this browser'
      : 'Your machine, from this kit';
  }
  function sizeMachineSummary() {
    // Overlapping, inert copies let CSS reserve the tallest summary in this kit,
    // including wrapped attribution and the notice, at any window or font size.
    const summary = $('machine-summary');
    summary.parentElement.querySelectorAll('.summary-sizing').forEach(el => el.remove());
    for (const m of catalogMachines()) {
      const sizing = summary.cloneNode(true);
      sizing.removeAttribute('id');
      sizing.querySelectorAll('[id]').forEach(el => el.removeAttribute('id'));
      sizing.classList.add('summary-sizing');
      sizing.inert = true; sizing.setAttribute('aria-hidden', 'true');
      describeMachine(sizing, m);
      summary.parentElement.append(sizing);
    }
  }
  // `retry`: fetch again a preview file that failed before (not when the panel shows again after a fetch).
  async function inspect(id, {retry = true} = {}) {
    stopPreview();
    const ticket = ++previewRevision;
    inspected = id; inspectedLocked = null; const m = catalogMachines().find(x => x.id === id);
    if (!m) return;
    if (retry) core.retryPackagePreview(m);
    describeMachine($('machine-summary'), m); renderInspectorUnlock();
    $('preview-controls-panel').hidden = $('machine-details').hidden = false;
    showInspected();
    $('art-preview').replaceChildren();
    $('audition-controls').replaceChildren();
    stopAudio = () => {};
    const controller = core.browseKind(m) === 'controller';
    const track = controller ? HARDWARE.tracks.ExternalCv : HARDWARE.tracks.Track1;
    if (controller) {
      $('art-caption').textContent = 'Select this controller on Aux track 12 (CV) with Shift + M1. The browser cannot control other tracks.';
    } else if (m.preview) {
      $('art-caption').textContent = m.preview.kit
        ? 'Play the kit’s keys: each plays its own machine, one hit at a time, and shows it on the screen. The OP–XY’s own effects aren’t included.'
        : m.preview.player ? 'Play keys to see the player’s page. The preview plays no sound.'
        : 'Audition the sound and screen. The OP–XY’s own envelopes and effects aren’t included.';
      $('art-caption').textContent += ' Your computer keyboard plays too: A to ’, with Z and X for octaves.';
    } else if (core.pendingPreview(m)) {
      // Its preview file, then the panel again: with its preview, or saying it has none.
      $('art-preview').append(node('span', 'Loading the preview…', 'art-placeholder'));
      $('art-caption').textContent = '';
      loadPreview(m).then(() => { if (ticket === previewRevision && inspected === id) inspect(id, {retry: false}); });
    } else if (m.artwork) {
      // Its screen as drawn, as its card shows it: the browser has no module of it to play.
      $('art-caption').textContent = 'Its screen as drawn. The browser has no preview of this machine to play.';
      snapshots.screen(m, core.selectArtwork(m, installedLook(m)), kit.screenTemplate).then(svg => {
        if (ticket !== previewRevision) return;
        const image = node('img'); image.alt = core.machineTitle(m) + ' screen';
        image.src = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(svg);
        $('art-preview').replaceChildren(image);
      }).catch(error => { if (ticket === previewRevision) $('art-caption').textContent = 'Screen unavailable: ' + error.message; });
    } else {
      $('art-preview').append(node('span', 'No browser preview for this machine yet.', 'art-placeholder'));
      $('art-caption').textContent = '';
    }
    $('controls').replaceChildren(...(m.controls ?? []).map(c => node('div', c, 'control')));
    if (m.loadable) {
      facts($('machine-facts'), {
        'Package': `${m.file} (${kib(m.bytes)})`,
        'Interface': m.interface,
        'Loading': 'Loaded from /open-xy/modules/ at start',
        ...(core.packageAudioBytes(m) ? {'Runtime memory': kib(core.packageAudioBytes(m)) + ' (audio), ' +
          kib(core.packageGuiBytes(m)) + ' (screen)'} : {}),
        ...(m.needs?.length ? {'Requires': m.needs.join(', ')} : {}),
        ...(m.source ? {'Release': m.source.tag, 'Commit': m.source.commit.slice(0, 12)} : {}),
      });
    } else {
      const own = kit.objects.filter(o => o.owner === id).flatMap(o => o.sections.filter(s => s.group));
      facts($('machine-facts'), {'Code and data': kib(own.filter(s => s.type !== 8).reduce((n, s) => n + s.size, 0)),
        'Working memory': kib(own.filter(s => s.type === 8).reduce((n, s) => n + s.size, 0)),
        // The numbers this selection gives it, or those it asks for: none, from SDK 1.5, until selected.
        ...(own => ({[m.kind === 'player' ? 'Player type' : m.kind === 'effect' ? 'Effect number' : 'Engine number']: own.player ?? own.effect ?? own.engine ?? 'When selected',
          'Page': own.page ?? 'When selected'}))(linked?.numbers?.[m.id] ?? m.identity),
        ...(m.source ? {'Release': m.source.tag, 'Commit': m.source.commit.slice(0, 12)} : {})});
    }
    if (m.preview) {
      try {
        // A grayscale design with its own display code runs its own module under its artwork.
        const module = core.previewModule(m, installedLook(m));
        const wasm = core.decode64(module.wasm);
        core.requireThat(await core.sha256(wasm) === module.sha256, 'Preview module hash mismatch');
        const compiled = await WebAssembly.compile(wasm);
        if (ticket !== previewRevision) return;
        const display = new retained.PreviewDisplay(compiled);
        const renderer = new retained.SvgDisplay(core.selectArtwork(m, installedLook(m)), m.preview.graphics);
        const ns = 'http://www.w3.org/2000/svg', canvas = document.createElementNS(ns, 'svg');
        canvas.setAttribute('viewBox', '0 0 480 220'); canvas.setAttribute('aria-label', core.machineTitle(m) + ' display preview');
        // The device page: the stock four-control header under the machine's drawing,
        // which can cover it, as on the device.
        const header = document.createElementNS(ns, 'g');
        canvas.append(header, renderer.root); $('art-preview').replaceChildren(canvas);
        // Eight parameter words; each control position shows the parameter last edited there.
        const parameters = Object.assign(Array(8).fill(0), m.preview.defaults), shown = [0, 1, 2, 3];
        // A synth's Shift row (SDK 1.13): render's words 8..15, played at their defaults.
        const shiftWords = m.preview.shift ?? [];
        const voiceWords = () => [...parameters, ...shiftWords];
        // A drum kit (SDK kits): each key keeps its own model and controls, set up as the kit's
        // drum_defaults sets them; pressing a key selects it, as on the device. Controls are 0..127.
        const kit = m.preview.kit, keys = new Map();
        // A note player's page (SDK 1.26): its keys run the player itself; nothing sounds.
        const player = m.preview.player === true;
        let selected = null, names = null;
        const selectKey = key => {
          if (!keys.has(key)) keys.set(key, core.kitKey(display.api, kit, key));
          selected = keys.get(key); names = core.kitModel(display.api, kit, selected.model);
          parameters.splice(0, 8, ...selected.controls.map(core.kitWord));
        };
        if (kit) selectKey(53);
        let serial = 0, previous = 0, handle, cancelled = false, steps = 0;
        const noteActivity = new retained.NoteActivity();
        // A small keyboard from middle C: a key plays its note while held. The preview plays
        // one note at a time, the newest held key; letting it go returns to the one before.
        // A kit's keyboard is its 24 keys, F3 to E5; each hit plays out until the next.
        const noteNames = ['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'], held = [];
        // Each on-screen key's press and release, by note, for the computer keyboard below.
        const keyActions = new Map();
        const keyboard = node('div', undefined, 'preview-keys');
        keyboard.id = 'preview-keys'; keyboard.setAttribute('role', 'group'); keyboard.setAttribute('aria-label', 'Preview keyboard');
        // A player's keyboard is the device's live range from its lowest key, F3 to E5, as a kit's.
        for (const note of kit || player ? core.KIT_KEYS : Array.from({length:18}, (_, i) => 60 + i)) {
          const black = [1, 3, 6, 8, 10].includes(note % 12), name = noteNames[note % 12] + (Math.floor(note / 12) - 1);
          const key = node('button', note % 12 === 0 ? name : undefined, 'preview-key' + (black ? ' black' : ''));
          key.type = 'button'; key.setAttribute('aria-label', name);
          const press = () => {
            if (key.dataset.down === 'true') return;
            if (kit && selected.key !== note) chooseKey(note);
            key.dataset.down = 'true'; held.push(note); noteActivity.noteOn(note);
            if (player) display.api.opxy_player_press(note, 100);
            trigger(); audio.play(note);
          };
          const lift = () => {
            if (key.dataset.down !== 'true') return;
            key.dataset.down = 'false';
            const sounding = held.at(-1) === note;
            held.splice(held.indexOf(note), 1);
            if (player) display.api.opxy_player_release(note);
            noteActivity.noteOff(note); frame(0);
            // A kit's hit plays out, as a kit's voices on the device ignore the key's release.
            if (kit) return;
            if (sounding && held.length) audio.play(held.at(-1)); else audio.release(note);
          };
          if (kit) { key.dataset.note = String(note); key.dataset.selected = String(note === selected.key); }
          const owners = createPreviewKeyOwners(press, lift);
          key.onpointerdown = e => { e.preventDefault(); key.setPointerCapture(e.pointerId); key.focus(); owners.press(`pointer:${e.pointerId}`); };
          key.onpointerup = key.onpointercancel = key.onlostpointercapture = e => owners.release(`pointer:${e.pointerId}`);
          key.onkeydown = e => { if (e.key === ' ' || e.key === 'Enter') { e.preventDefault(); if (!e.repeat) owners.press(`button:${e.key}`); } };
          key.onkeyup = e => { if (e.key === ' ' || e.key === 'Enter') owners.release(`button:${e.key}`); };
          key.onblur = () => owners.releaseWhere(source => !source.startsWith('typed:'));
          keyActions.set(note, {press: owners.press, lift: owners.release, clear: owners.clear});
          keyboard.append(key);
        }
        const volume = node('label', 'Volume', 'audition-volume'), level = node('input');
        level.type = 'range'; level.min = '0'; level.max = '100'; level.value = '50'; level.setAttribute('aria-label', 'Preview volume');
        volume.append(level);
        const silent = {play() {}, release() {}, stop() {}, destroy() {}, setVolume() {}, setParameters() {}, setModel() {}};
        const audio = player || controller ? silent : new audition(compiled, voiceWords(), (playing, error) => {
          if (!cancelled) frame(0);
          if (error && ticket === previewRevision) $('art-caption').textContent = 'Audio unavailable: ' + error;
        });
        // A kit's selected key's model, chosen on the device with Shift and the first encoder.
        const model = node('label', undefined, 'audition-model'), modelSelect = node('select');
        if (kit) {
          audio.setModel(selected.model);
          model.append(node('span', 'Machine'), modelSelect);
          modelSelect.setAttribute('aria-label', 'Selected key’s machine');
          for (let i = 0; i < kit.models; i++) {
            const label = core.kitGroup(kit, i).label;
            const option = node('option', (label ? label + ' ' : '') + core.kitModel(display.api, kit, i).name);
            option.value = String(i); modelSelect.append(option);
          }
          modelSelect.value = String(selected.model);
          // A new model keeps the key's controls, as on the device.
          modelSelect.onchange = () => {
            selected.model = Number(modelSelect.value); names = core.kitModel(display.api, kit, selected.model);
            audio.setModel(selected.model); syncControls(); frame(0);
          };
        }
        stopAudio = () => {
          // A player lets go of every key it holds, as the device's keys would.
          if (player) for (const note of held) display.api.opxy_player_release(note);
          held.length = 0; typed.clear();
          for (const actions of keyActions.values()) actions.clear();
          for (const key of keyboard.children) key.dataset.down = 'false';
          noteActivity.panic(); frame(0); audio.stop();
        };
        level.oninput = () => audio.setVolume(Number(level.value) / 100);
        // A computer keyboard plays the on-screen keys while the preview's screen shows, even with
        // the keys folded away. Keys go by position, so any layout works: A to ' are white keys
        // from C, W E T Y U O P the black keys between, and Z and X move down or up an octave.
        // Notes off the on-screen keyboard don't play.
        const TYPED = ['KeyA', 'KeyW', 'KeyS', 'KeyE', 'KeyD', 'KeyF', 'KeyT', 'KeyG', 'KeyY', 'KeyH',
          'KeyU', 'KeyJ', 'KeyK', 'KeyO', 'KeyL', 'KeyP', 'Semicolon', 'Quote'];
        const lowest = Math.min(...keyActions.keys()), highest = Math.max(...keyActions.keys());
        let typedBase = lowest + (12 - lowest % 12) % 12;
        const typed = new Map();
        const typing = event => {
          const el = event.target;
          return el.isContentEditable || el.closest?.('textarea, select') ||
            el.tagName === 'INPUT' && !['range', 'checkbox', 'radio', 'button'].includes(el.type);
        };
        const onTypedDown = event => {
          if (event.ctrlKey || event.metaKey || event.altKey || typing(event) || !canvas.getClientRects().length) return;
          if (event.code === 'KeyZ' || event.code === 'KeyX') {
            event.preventDefault();
            const base = typedBase + (event.code === 'KeyZ' ? -12 : 12);
            // An octave stays only if some of its notes are on the keyboard.
            if (!event.repeat && base <= highest && base + TYPED.length - 1 >= lowest) typedBase = base;
            return;
          }
          const index = TYPED.indexOf(event.code);
          if (index < 0) return;
          event.preventDefault();
          const note = typedBase + index;
          if (event.repeat || typed.has(event.code) || !keyActions.has(note)) return;
          typed.set(event.code, note); keyActions.get(note).press(`typed:${event.code}`);
        };
        const onTypedUp = event => {
          const note = typed.get(event.code);
          if (note === undefined) return;
          typed.delete(event.code); keyActions.get(note).lift(`typed:${event.code}`);
        };
        $('audition-controls').classList.toggle('kit', Boolean(kit));
        if (!controller) {
          document.addEventListener('keydown', onTypedDown);
          document.addEventListener('keyup', onTypedUp);
          $('audition-controls').append(keyboard, ...(kit ? [model] : []), ...(player ? [] : [volume]));
        }
        const reduced = matchMedia('(prefers-reduced-motion: reduce)');
        // An audio or levels display's frame waits for the worklet; elapsed time accumulates meanwhile.
        let framePending = false, pendingElapsed = 0;
        function frame(dt = 34) {
          pendingElapsed = Math.min(8192, pendingElapsed + dt);
          if (framePending || cancelled) return;
          if (controller || (!display.audioWords && !display.outputLevels)) return draw(null);
          framePending = true;
          audio.takeAudio(display.audioResetRequested(), display.audioResetTarget() || 1).then(draw).catch(error => { if (!cancelled) $('art-caption').textContent = error.message; })
            .finally(() => { framePending = false; });
        }
        function draw(taken) {
          if (cancelled) return;
          const dt = pendingElapsed;
          pendingElapsed = 0;
          // A player's steps since the last frame, at 480 a second as sdk.py test runs them; the
          // fraction carries to the next frame. With reduced motion only key presses draw.
          if (player) {
            steps = Math.min(64, steps + dt * 480 / 1024);
            for (; steps >= 1; --steps) display.api.opxy_player_step();
          }
          const input = shownControls(parameters, shown);
          // The preview is one track: a changing track would tell the machine to start over.
          const row = shiftWords.length ? [0, 0, [0, 0, 0, 0], null, {pan:0, level:0}, 0,
            {held:0, line:shown.some(slot => slot >= 4) ? 1 : 0, values:shiftWords}]
            // A player's line, as on the device: 1 on a paged player's second page.
            : player ? [0, 0, [0, 0, 0, 0], null, {pan:0, level:0}, shown.some(slot => slot >= 4) ? 1 : 0] : [];
          // A kit's selected key: its model, Shift's choices for it, and its pan, level and pad fields.
          const drum = kit ? [selected.model, 0, core.kitChoices(kit, selected.model, selected.choke), null, core.kitMix(kit),
            shown.some(slot => slot >= 4) ? 1 : 0, null, null, null, core.kitSelectedKey(kit, selected.key)] : [];
          // An audio display's snapshot and levels follow every other argument (docs/display.md#audio-snapshots).
          const rest = display.audioWords || display.outputLevels ? [...(kit ? drum : [...(row.length ? row : [0, 0, [0, 0, 0, 0],
            null, {pan:0, level:0}, 0, null]), null, null, 0]), taken?.snapshot ?? null, taken?.levels ?? null] : [...row, ...drum];
          renderer.apply(display.tick(input, dt, serial, track, reduced.matches, noteActivity, ...rest));
          // A whole-screen canvas has no header, nor a paged player's page, which draws its own.
          if (renderer.fullCanvas || player && m.pages) { header.innerHTML = ''; return; }
          // The machine's header text, or the stock header: a synth's percentage of the shown
          // parameter, a kit's model's label and 0..127 value.
          const [titles, values] = kit ? core.kitHeader(names, selected.controls, shown)
            : [shown.map(slot => m.controls[slot].toLowerCase()),
               // A player's absent slot (empty name) keeps an empty value, as on the device.
               shown.map(slot => player && m.controls[slot] === '' ? '' : String(Math.round(parameters[slot] / 0x7fffffff * 100)))];
          header.innerHTML = retained.headerSvg(titles, values.map((value, i) =>
            player && m.controls[shown[i]] === '' ? '' : renderer.header[i] || value));
        }
        const controls = m.controls.map((name, i) => {
          const label = node('label', undefined, 'preview-control'), input = node('input');
          label.title = name;
          label.append(node('span', name));
          input.type = 'range'; input.min = '0'; input.max = kit ? '127' : '1000'; input.step = '1';
          input.value = String(parameters[i] / 0x7fffffff * 1000); input.setAttribute('aria-label', name + ' preview');
          input.oninput = () => {
            if (kit) selected.controls[i] = Number(input.value);
            parameters[i] = kit ? core.kitWord(selected.controls[i]) : Math.round(Number(input.value) / 1000 * 0x7fffffff);
            shown.splice(0, 4, ...editedShown(shown, m.positions, i, m.pages));
            frame(0); audio.setParameters(voiceWords());
          };
          label.append(input); return label;
        });
        // A kit's sliders follow the selected key: its model's labels and its values. An unused
        // slot is blank and ignores turns, as on the device.
        function syncControls() {
          controls.forEach((label, i) => {
            const name = names.labels[i] || m.controls[i], input = label.children[1];
            label.title = name; label.children[0].textContent = names.used[i] ? name : '–';
            input.setAttribute('aria-label', name + ' preview');
            input.value = String(selected.controls[i]); input.disabled = !names.used[i];
          });
        }
        function chooseKey(note) {
          selectKey(note);
          for (const key of keyboard.children) key.dataset.selected = String(Number(key.dataset.note) === note);
          modelSelect.value = String(selected.model); audio.setModel(selected.model);
          syncControls(); audio.setParameters(voiceWords());
        }
        if (kit) syncControls();
        $('controls').replaceChildren(...controls);
        const trigger = () => { serial = serial + 1 >>> 0; frame(0); };
        // Controllers receive no instrument note events. Players take notes only from keys.
        const canTrigger = !player && !controller;
        if (canTrigger) {
          canvas.setAttribute('role', 'button'); canvas.setAttribute('tabindex', '0'); canvas.setAttribute('aria-label', 'Trigger ' + core.machineTitle(m) + ' display preview');
          canvas.onclick = trigger; canvas.onkeydown = e => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); trigger(); } };
        }
        frame(0); if (canTrigger) trigger();
        function animate(time) {
          if (cancelled) return;
          if (time - previous >= 32 && !document.hidden && !document.querySelector('[data-page="2"]').hidden) {
            frame(Math.min(100, Math.round((time - previous) * 1024 / 1000))); previous = time;
          }
          handle = requestAnimationFrame(animate);
        }
        if (!reduced.matches) handle = requestAnimationFrame(animate);
        stopPreview = () => {
          cancelled = true; cancelAnimationFrame(handle); audio.destroy();
          document.removeEventListener('keydown', onTypedDown); document.removeEventListener('keyup', onTypedUp);
        };
      } catch (error) { if (ticket === previewRevision) $('art-caption').textContent = 'Display preview unavailable: ' + error.message; }
    }
  }
  // The browsing controls, matched to `browsing`.
  function syncBrowsing() {
    $('machine-search').value = browsing.query;
    $('machine-sort').value = browsing.sort;
    document.querySelectorAll('[data-filter]').forEach(b => b.setAttribute('aria-pressed', String(b.dataset.filter === browsing.kind)));
    $('favorites-filter').setAttribute('aria-pressed', String(browsing.favoritesOnly));
    for (const chip of $('keyword-filters').querySelectorAll('.keyword-filter')) chip.setAttribute('aria-pressed', String(browsing.keywords.includes(chip.dataset.keyword)));
    fitKeywords();
  }
  // Keyword filters take at most three lines, still in alphabetical order: the least used
  // (core.keywordsByUse) give way first, a keyword in use as a filter always shows, and
  // "+N more" shows the rest. Fitted again when the row's width changes, including when the
  // Machines step first appears (a hidden row has no width to measure).
  const KEYWORD_LINES = 3;
  let keywordsExpanded = false, keywordsWidth = 0;
  function fitKeywords() {
    const row = $('keyword-filters'), more = row.querySelector?.('.keyword-more');
    if (!more) return;
    const chips = [...row.querySelectorAll('.keyword-filter')];
    chips.forEach(chip => chip.hidden = false);
    more.hidden = true;
    keywordsWidth = row.clientWidth;
    if (!keywordsWidth || !chips.length) return;
    const gap = parseFloat(getComputedStyle(row).rowGap) || 0;
    const limit = KEYWORD_LINES * chips[0].offsetHeight + (KEYWORD_LINES - 1) * gap + 1;
    if (row.offsetHeight <= limit) return;
    // Least used first, keeping the ones filtering the list.
    const giving = core.keywordsByUse(catalogMachines()).map(k => k.keyword).reverse()
      .filter(keyword => !browsing.keywords.includes(keyword));
    const hidden = [];
    more.hidden = false;
    const label = () => {
      more.textContent = keywordsExpanded ? 'Fewer' : '+' + hidden.length + ' more';
      more.setAttribute('aria-expanded', String(keywordsExpanded));
      more.setAttribute('aria-label', keywordsExpanded ? 'Show fewer keywords' : 'Show ' + hidden.length + ' more keywords');
    };
    label();
    for (const keyword of giving) {
      if (row.offsetHeight <= limit && hidden.length) break;
      chips.find(chip => chip.dataset.keyword === keyword).hidden = true;
      hidden.push(keyword);
      label();
    }
    if (keywordsExpanded) { chips.forEach(chip => chip.hidden = false); label(); }
  }
  if (typeof ResizeObserver === 'function') new ResizeObserver(() => {
    if ($('keyword-filters').clientWidth !== keywordsWidth) fitKeywords();
  }).observe($('keyword-filters'));
  function clearBrowsing() {
    Object.assign(browsing, {query: '', kind: 'all', keywords: [], favoritesOnly: false, sources: []});
    rememberGallery(); syncBrowsing(); renderMachines();
  }
  // Kinds and keywords this kit has: the others are not offered as filters.
  function renderBrowsing() {
    const all = catalogMachines();
    const kinds = new Set([...all, ...Bundles.lockedMachines(siteBundles, unlockedBundles)].map(core.browseKind));
    document.querySelectorAll('[data-filter]').forEach(b =>
      b.hidden = b.dataset.filter !== 'all' && !kinds.has(b.dataset.filter));
    if (!kinds.has(browsing.kind)) browsing.kind = 'all';
    const counts = new Map(core.MACHINE_KEYWORDS.map(keyword => [keyword, all.filter(m => m.keywords?.includes(keyword)).length]));
    const offered = core.MACHINE_KEYWORDS.filter(keyword => counts.get(keyword));
    browsing.keywords = browsing.keywords.filter(keyword => offered.includes(keyword));
    $('keyword-filters').hidden = !offered.length;
    $('keyword-filters').replaceChildren(...offered.map(keyword => {
      const chip = node('button', keyword, 'keyword-filter'); chip.type = 'button'; chip.dataset.keyword = keyword;
      const count = node('span', String(counts.get(keyword)), 'keyword-count'); count.setAttribute('aria-hidden', 'true');
      chip.append(count); chip.setAttribute('aria-label', keyword + ', ' + counts.get(keyword) + (counts.get(keyword) === 1 ? ' machine' : ' machines'));
      chip.onclick = () => {
        browsing.keywords = browsing.keywords.includes(keyword) ? browsing.keywords.filter(t => t !== keyword) : [...browsing.keywords, keyword];
        syncBrowsing(); renderMachines();
      };
      return chip;
    }));
    const more = node('button', undefined, 'keyword-more'); more.type = 'button'; more.hidden = true;
    more.onclick = () => { keywordsExpanded = !keywordsExpanded; fitKeywords(); more.focus(); };
    $('keyword-filters').append(more);
    syncBrowsing();
  }
  // The machines as a gallery: a section per source (Core, each site bundle, Community, then your own), each a grid
  // of cards, its heading folding it away. Clicking a card shows it in the side panel; only its check box, or the panel's button, selects it.
  // Cards are cheap to make; their screen previews render one at a time as they scroll into view.
  const SOURCE_NAMES = {core: 'Core', community: 'Community', personal: 'Yours'};
  // A padlock, drawn like visuals.icon's glyphs.
  const LOCK = 'M14 22v-6a9 9 0 0 1 18 0v6M10 22h26v20H10zM23 30v5';
  let cards = new Map(), lockedCards = new Map(), sectionSelects = [], ownSizes = new Map(), sizesOf = null;
  // The unlocked site bundle a machine of the kit came from, if any.
  const bundleOf = id => unlockedBundles.find(b => b.listing.machines.some(m => m.id === id));
  const listedBundles = () => siteBundles.filter(b => b.listing);
  const sourceOf = m => {
    const bundle = bundleOf(m.id);
    return bundle ? 'bundle:' + bundle.id : m.origin === 'catalog' ? 'community' : m.origin === 'personal' ? 'personal' : 'core';
  };
  // The site's own machines, then its bundles' (the site offers them, locked or not), before the community's.
  const sourceOrder = () => ['core', ...listedBundles().map(b => 'bundle:' + b.id), 'community', 'personal'];
  // The sources toggled on that this collection offers (renderSources); a toggled source it lacks, such as a bundle
  // still loading, is kept for when it is offered.
  let shownSources = [];
  const showsSource = source => !shownSources.length || shownSources.includes(source);
  const sourceBundle = source => listedBundles().find(b => 'bundle:' + b.id === source);
  const plural = (n, word) => n + ' ' + word + (n === 1 ? '' : 's');
  // Screen previews: the machine's default page (machine-snapshots.mjs), as an image, kept per machine and artwork.
  const screens = new WeakMap(), waiting = new WeakMap();
  let screenQueue = Promise.resolve();
  const screenObserver = typeof IntersectionObserver === 'function' ? new IntersectionObserver(entries => {
    for (const entry of entries) if (entry.isIntersecting) { screenObserver.unobserve(entry.target); drawScreen(entry.target); }
  }, {rootMargin: '300px 0px'}) : null;
  function showScreen(element, m, url) {
    const image = node('img'); image.src = url; image.alt = ''; image.decoding = 'async';
    element.replaceChildren(image); element.dataset.drawn = 'true';
  }
  function lazyScreen(element, m) {
    element.append(visuals.icon(core.browseKind(m), m.icon));
    // A machine with its own screen: drawn by its preview module, or its artwork as it is without one (a player or
    // effect that draws nothing of its own), as the landing page shows it (cards.mjs createScreens).
    if (!m.artwork && !core.pendingPreview(m)) return;
    const kept = screens.get(m);
    // Artwork the chosen look cannot convert is left to drawScreen, which keeps the icon.
    if (kept && kept.artwork === (() => { try { return core.selectArtwork(m, installedLook(m)); } catch { return null; } })())
      return showScreen(element, m, kept.url);
    waiting.set(element, m);
    screenObserver?.observe(element);
  }
  function drawScreen(element) {
    const m = waiting.get(element);
    if (!m) return;
    waiting.delete(element);
    // A machine in its own file fetches its preview first, beside the screens being drawn.
    const ready = core.pendingPreview(m) ? loadPreview(m) : Promise.resolve(true);
    screenQueue = screenQueue.then(async () => {
      if (!await ready || !m.artwork || !element.isConnected || !catalogMachines().includes(m)) return;
      const artwork = core.selectArtwork(m, installedLook(m));
      const url = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(await snapshots.screen(m, artwork, kit.screenTemplate));
      screens.set(m, {artwork, url});
      if (element.isConnected) showScreen(element, m, url);
      // A turn of the event loop between screens, so scrolling and clicks are never held up.
      await new Promise(resolve => setTimeout(resolve));
    }).catch(() => {});  // A screen that cannot render keeps its icon; the side panel says why.
  }
  // A card's face, the button that shows the machine in the side panel: its screen, name, author, kind and size,
  // and its tags.
  function cardFace(m, {bundle = null, size = '', locked = false, source = false, state = null} = {}) {
    const face = node('button', undefined, 'card-open'); face.type = 'button'; face.dataset.id = m.id;
    face.setAttribute('aria-pressed', 'false');
    const screen = node('span', undefined, 'card-screen'); screen.setAttribute('aria-hidden', 'true');
    if (locked) {
      screen.append(visuals.icon(core.browseKind(m)));
      const lock = node('span', undefined, 'card-lock'); lock.append(visuals.icon('lock', LOCK)); screen.append(lock);
    } else lazyScreen(screen, m);
    const meta = node('span', undefined, 'card-meta');
    meta.append(...[core.machineAuthor(m), KIND_NAMES[core.browseKind(m)], size].filter(Boolean).map(text => node('span', text)));
    const tags = node('span', undefined, 'card-tags');
    tags.append(node('span', bundle ? Bundles.bundleTag(bundle) : SOURCE_NAMES[sourceOf(m)], 'tag card-origin'));
    if (state) tags.append(state);
    const status = !locked && news.get(m.id);
    if (status) tags.append(node('span', status === 'new' ? 'New' : 'Updated', 'tag card-news'));
    const high = !locked && core.cpuHigh(m);
    if (high) tags.append(node('span', 'CPU-high', 'tag card-cpu-high'));
    if (locked) tags.append(node('span', 'Locked', 'tag'));
    face.append(screen, node('span', m.title ?? m.name, 'card-name'), meta, tags);
    const badge = high && tags.children.at?.(-1);
    if (badge) cpuBadge(badge, high);
    // Room at the end of the tags for the card's Source link (cardSource), which sits over it.
    if (source) {
      const room = node('span', SOURCE_LINK, 'card-source-room'); room.setAttribute('aria-hidden', 'true');
      tags.append(room);
    }
    return face;
  }
  // A released machine's card links to the exact source it was built from, as the side panel does. It sits beside the
  // face, not in it, so following it never opens the panel or selects the card. A site bundle's machines are sealed
  // and link nowhere.
  // One text for the link and its room, so the room is always the link's width.
  const SOURCE_LINK = 'Source ↗';
  const linksSource = (m, bundle) => !bundle && (m.origin === 'catalog' || m.origin === 'official') && Boolean(m.source);
  function cardSource(m) {
    const link = node('a', SOURCE_LINK, 'card-source');
    link.href = core.sourceUrl(m.source); link.target = '_blank'; link.rel = 'noopener noreferrer';
    link.setAttribute('aria-label', 'Source of ' + core.machineTitle(m) + ' (opens in a new tab)');
    return link;
  }
  // On narrow screens the side panel is a drawer, which a card's info button opens.
  function infoButton(m, show) {
    const info = node('button', 'i', 'card-info'); info.type = 'button';
    info.setAttribute('aria-label', 'Details for ' + (m.title ?? m.name));
    info.onclick = () => { show(); openDrawer(info); };
    return info;
  }
  function machineCard(m) {
    const card = node('article', undefined, 'machine-card'), bundle = bundleOf(m.id);
    card.dataset.card = m.id; card.dataset.origin = m.origin;
    const source = linksSource(m, bundle), state = node('span', '', 'tag');  // its state on the OP–XY (showInspected)
    const face = cardFace(m, {bundle, size: kib(m.loadable ? m.bytes : (ownSizes.get(m.id) ?? 0)), source, state});
    face.onclick = () => { inspect(m.id); if (narrow()) openDrawer(face); };
    const check = node('input', undefined, 'card-check'); check.type = 'checkbox';
    check.setAttribute('aria-label', 'Include ' + (m.title ?? m.name));
    check.onchange = () => setSelected([m.id], check.checked);
    // Outlined or filled, so its state does not rest on colour alone. A card stays listed when unstarred under
    // Favorites, until the list changes, so a mistaken click can be undone in place.
    const star = node('button', undefined, 'card-favorite'); star.type = 'button';
    star.setAttribute('aria-label', 'Favorite ' + core.machineTitle(m));
    const showFavorite = () => {
      star.textContent = favorites.has(m.id) ? '★' : '☆';
      star.setAttribute('aria-pressed', String(favorites.has(m.id)));
    };
    showFavorite();
    star.onclick = () => { toggleFavorite(m.id); showFavorite(); };
    card.append(face, ...(source ? [cardSource(m)] : []), star, infoButton(m, () => inspect(m.id)), check);
    cards.set(m.id, {m, card, check, face, state});
    return card;
  }
  // Where a locked bundle's unlock file goes: its section's banner and the side panel, each taking the file dropped
  // on it or opening the file chooser when clicked, and each of its locked cards, which takes a dropped file. Any of
  // them unlocks the whole bundle. `variant` is banner (the section's) or panel (the side panel's).
  // Each status line shown, the gallery's remade with it (renderMachines), the panel's with its targets.
  const unlockStatus = new WeakMap();
  let galleryStatus = [], panelStatus = [];
  function acceptUnlockDrop(target, bundle) {
    target.ondragover = e => { e.preventDefault(); e.stopPropagation(); target.dataset.drag = 'true'; };
    target.ondragleave = e => { if (!target.contains?.(e.relatedTarget)) target.dataset.drag = 'false'; };
    target.ondrop = e => {
      e.preventDefault(); e.stopPropagation(); target.dataset.drag = 'false';
      // A bundle with generated content takes a dropped folder (Bundles.folderFromEntry); any bundle takes a file.
      const entry = bundle.listing.unlock.folder !== undefined ? e.dataTransfer?.items?.[0]?.webkitGetAsEntry?.() : null;
      if (entry?.isDirectory) return unlockBundle(bundle, {folder: Bundles.folderFromEntry(entry), name: entry.name});
      const dropped = e.dataTransfer?.files?.[0];
      return dropped ? unlockBundle(bundle, dropped) : undefined;
    };
  }
  const PIRACY_NOTE = 'Open-XY does not condone piracy. Use only files from a device you own.';
  function unlockZone(bundle, variant, statuses = galleryStatus) {
    const label = bundle.listing.unlock.label, tag = Bundles.bundleTag(bundle);
    // A bundle with generated content asks for a folder: the chooser picks one, and only the files it needs are read.
    const asksFolder = bundle.listing.unlock.folder !== undefined;
    const zone = node('label', undefined, 'unlock-zone unlock-' + variant);
    const file = node('input', undefined, 'unlock-file'); file.type = 'file';
    if (asksFolder) file.webkitdirectory = true;
    file.setAttribute('aria-label', 'Choose ' + label + ' to unlock ' + bundle.listing.title);
    file.onchange = e => {
      const chosen = [...(e.target.files ?? [])]; e.target.value = '';
      if (!chosen.length) return undefined;
      return asksFolder ? unlockBundle(bundle, {folder: Bundles.folderFromFiles(chosen),
        name: (chosen[0].webkitRelativePath || chosen[0].name).split('/')[0]}) : unlockBundle(bundle, chosen[0]);
    };
    const lock = node('span', undefined, 'unlock-icon'); lock.setAttribute('aria-hidden', 'true');
    lock.append(visuals.icon('lock', LOCK));
    const count = bundle.listing.machines.length;
    const text = node('span', undefined, 'unlock-text');
    text.append(node('strong', 'Unlock ' + (variant === 'panel' ? tag : plural(count, 'machine'))),
      node('span', 'Drop ' + label + ' here, or click to choose it.', 'unlock-what'),
      node('span', asksFolder ? 'Only the files these machines need are read, and nothing leaves this computer; this browser keeps the unlock.'
        : 'It stays on this computer; this browser keeps the unlock.', 'unlock-note'));
    const status = node('span', unlockStatus.get(bundle) ?? '', 'unlock-status');
    status.setAttribute('aria-hidden', 'true');  // #bundle-result announces it.
    statuses.push({bundle, status});
    text.append(status);
    zone.append(lock, text, node('span', asksFolder ? 'Choose folder…' : 'Choose file…', 'secondary unlock-choose'), file);
    acceptUnlockDrop(zone, bundle);
    return zone;
  }
  // How to get a bundle's unlock file, when its listing says (unlock.help): steps beside its drop target, as text,
  // with only its https:// URLs as links; open under a section's heading, folded in the side panel.
  function unlockHelp(bundle, open = false) {
    const help = bundle.listing.unlock.help;
    if (!help) return [];
    const details = node('details', undefined, 'unlock-help');
    if (open) details.open = true;
    const steps = node('ol');
    steps.append(...help.map(step => {
      const item = node('li');
      item.append(...Bundles.helpParts(step).map(({text, url}) => {
        if (!url) return text;
        const link = node('a', text);
        link.href = url; link.target = '_blank'; link.rel = 'noopener noreferrer';
        return link;
      }));
      return item;
    }));
    details.append(node('summary', 'How do I get this?'), steps);
    return [details];
  }
  // What the last unlock of a bundle said, beside each of its drop targets as well as above the gallery.
  function sayUnlock(bundle, text) {
    $('bundle-result').textContent = text;
    unlockStatus.set(bundle, text);
    for (const shown of [...galleryStatus, ...panelStatus]) if (shown.bundle === bundle) shown.status.textContent = text;
  }
  // A site bundle's machine before it is unlocked: shown in the side panel, never selected; its file dropped on it
  // unlocks its bundle, which a hint says on hover and while a file is dragged over it.
  function lockedCard({bundle, ...m}) {
    const card = node('article', undefined, 'machine-card locked');
    card.dataset.card = m.id; card.dataset.origin = 'locked';
    const face = cardFace(m, {bundle, locked: true}), show = () => inspectLocked(bundle, m);
    face.onclick = () => { show(); if (narrow()) openDrawer(face); };
    card.dataset.hint = 'Drop ' + bundle.listing.unlock.label + ' here to unlock';
    card.title = 'Drop ' + bundle.listing.unlock.label + ' here to unlock ' + bundle.listing.title;
    card.append(face, infoButton(m, show));
    acceptUnlockDrop(card, bundle);
    lockedCards.set(bundle.id + '/' + m.id, {card, face});
    return card;
  }
  // The side panel's unlock target: only while it shows a locked machine, for that machine's bundle.
  // Remade only when it changes, so a drag over the panel is not cut short by the gallery redrawing.
  let inspectorUnlocks = null;
  function renderInspectorUnlock() {
    const locked = listedBundles().filter(b => !unlockedBundles.includes(b));
    const shown = inspectedLocked ? locked.filter(b => inspectedLocked.startsWith(b.id + '/')) : [];
    if (inspectorUnlocks && inspectorUnlocks.length === shown.length && shown.every((b, i) => inspectorUnlocks[i] === b)) return;
    inspectorUnlocks = shown;
    panelStatus = [];
    $('inspector-unlock').replaceChildren(...shown.flatMap(b => [unlockZone(b, 'panel', panelStatus), ...unlockHelp(b)]));
    $('inspector-unlock').hidden = !shown.length;
  }
  // One source's section: its heading, which folds it, its count, and Select all and Deselect all, which take the whole
  // section whatever the filters show; for a locked bundle one unlock banner instead, the whole section taking the
  // dropped file; for an unlocked one, Forget unlock too.
  function machineSection(source, rows, closed) {
    const bundle = sourceBundle(source), unlocked = bundle && unlockedBundles.includes(bundle);
    // The section's machines, all of them, linked into the OS or loaded from files; a locked bundle has none yet.
    const ids = catalogMachines().filter(m => sourceOf(m) === source).map(m => m.id);
    const count = rows.length + closed.length;
    const section = node('section', undefined, 'machine-section'); section.dataset.source = source;
    const open = !folded.has(source);
    section.dataset.folded = String(!open);
    const head = node('div', undefined, 'section-head');
    const fold = node('button', undefined, 'section-fold'); fold.type = 'button';
    fold.setAttribute('aria-expanded', String(open));
    const chevron = node('span', undefined, 'section-chevron'); chevron.setAttribute('aria-hidden', 'true');
    fold.append(chevron, node('span', bundle ? bundle.listing.title : SOURCE_NAMES[source], 'section-title'));
    fold.onclick = () => {
      if (!folded.delete(source)) folded.add(source);
      rememberGallery(); renderMachines();
    };
    const title = node('h2', undefined, 'section-heading'); title.append(fold);
    head.append(title,
      node('span', (!closed.length && count < ids.length ? count + ' of ' + plural(ids.length, 'machine') + ' shown'
        : plural(count, 'machine')) + (closed.length ? ' · locked' : ''), 'section-count'));
    section.append(head);
    if (ids.length) {
      // Whatever memory they need: the memory warning says when they do not fit.
      const [all, none] = [['Select all ' + ids.length, true], ['Deselect all', false]].map(([text, on]) => {
        const button = node('button', text, 'secondary section-select'); button.type = 'button';
        button.setAttribute('aria-label', text + ' in ' + (bundle ? bundle.listing.title : SOURCE_NAMES[source]));
        // Dimmed, it changes nothing, so a finished build stays.
        button.onclick = () => { if (ids.some(id => selected.includes(id) !== on)) setSelected(ids, on); };
        return button;
      });
      head.append(all, none);
      sectionSelects.push({all, none, ids});
    }
    if (unlocked) {
      const forget = node('button', 'Forget unlock', 'text-button section-forget'); forget.type = 'button';
      forget.onclick = () => forgetBundle(bundle);
      head.append(forget);
    }
    // A folded locked bundle still takes its file, dropped on its heading; how to get the file sits open under the
    // heading's divider, folded or not.
    if (closed.length) {
      acceptUnlockDrop(section, bundle);
      // A bundle unlocked with files copied from a device says, under its heading, whose files they must be.
      if (bundle.listing.unlock.folder !== undefined) section.append(node('p', PIRACY_NOTE, 'unlock-disclaimer'));
      section.append(...unlockHelp(bundle, true));
    }
    if (!open) return section;
    if (closed.length) section.append(unlockZone(bundle, 'banner'));
    const grid = node('div', undefined, 'machine-grid');
    grid.append(...rows.map(({m}) => machineCard(m)), ...closed.map(lockedCard));
    section.append(grid);
    return section;
  }
  function renderSources() {
    const all = [...catalogMachines().map(sourceOf), ...Bundles.lockedMachines(siteBundles, unlockedBundles).map(m => 'bundle:' + m.bundle.id)];
    const offered = sourceOrder().filter(source => all.includes(source));
    shownSources = browsing.sources.filter(source => offered.includes(source));
    $('source-filters').hidden = !offered.length;
    $('source-filters').replaceChildren(...offered.map(source => {
      const bundle = sourceBundle(source), count = all.filter(s => s === source).length;
      const chip = node('button', bundle ? Bundles.bundleTag(bundle) : SOURCE_NAMES[source], 'keyword-filter source-filter');
      chip.type = 'button'; chip.dataset.source = source;
      chip.setAttribute('aria-pressed', String(browsing.sources.includes(source)));
      chip.setAttribute('aria-label', (bundle ? bundle.listing.title : SOURCE_NAMES[source]) + ', ' + plural(count, 'machine'));
      const counted = node('span', String(count), 'keyword-count'); counted.setAttribute('aria-hidden', 'true');
      chip.append(counted);
      chip.onclick = () => {
        browsing.sources = browsing.sources.includes(source) ? browsing.sources.filter(s => s !== source) : [...browsing.sources, source];
        rememberGallery(); renderMachines();
      };
      return chip;
    }));
  }
  function renderMachines() {
    if (sizesOf !== kit) {
      // Each machine's own code, data and working memory, without shared code.
      sizesOf = kit; ownSizes = new Map();
      for (const o of kit.objects) if (o.owner) ownSizes.set(o.owner, (ownSizes.get(o.owner) ?? 0) +
        o.sections.filter(s => s.group).reduce((total, s) => total + s.size, 0));
    }
    renderSources();
    // The cards drawn before go: their screens are no longer watched.
    screenObserver?.disconnect();
    const catalogList = catalogMachines();
    const rows = core.browseMachines(catalogList, {...browsing, favorites: browsing.favoritesOnly ? favorites : null})
      .filter(({m}) => showsSource(sourceOf(m)));
    // Locked machines are found by kind and words alone: they have no keywords and cannot be favorites yet.
    const words = browsing.query.toLocaleLowerCase().split(/\s+/).filter(Boolean);
    const everyLocked = Bundles.lockedMachines(siteBundles, unlockedBundles);
    const locked = everyLocked.filter(m => !browsing.favoritesOnly && !browsing.keywords.length &&
      (browsing.kind === 'all' || browsing.kind === core.browseKind(m)) && showsSource('bundle:' + m.bundle.id) &&
      words.every(word => [m.title ?? '', m.name, m.description, KIND_TITLES[core.browseKind(m)], m.bundle.listing.title, Bundles.bundleTag(m.bundle)]
        .join('\n').toLocaleLowerCase().includes(word)));
    const filtered = Boolean(words.length || browsing.kind !== 'all' || browsing.keywords.length || browsing.favoritesOnly || shownSources.length);
    const hiddenSelected = selectedMachines().filter(({id}) => !rows.some(({m}) => m.id === id)).length;
    $('browse-result').textContent = !filtered ? '' : rows.length + locked.length + ' of ' +
      plural(catalogList.length + everyLocked.length, 'machine') + (hiddenSelected ? ' · ' + hiddenSelected + ' selected not shown' : '');
    cards = new Map(); lockedCards = new Map(); sectionSelects = []; galleryStatus = [];
    // An unlocked bundle's section stays, so its Forget unlock does, when the filters show none of its machines.
    const sections = sourceOrder().map(source => [source, rows.filter(({m}) => sourceOf(m) === source),
      locked.filter(m => 'bundle:' + m.bundle.id === source)]).filter(([source, own, closed]) => own.length ||
        closed.length || unlockedBundles.includes(sourceBundle(source)))
      .map(([source, own, closed]) => machineSection(source, own, closed));
    if (!rows.length && !locked.length) {
      const empty = node('p', browsing.favoritesOnly && !favorites.size ? 'No favorites yet. Star a machine to keep it here.'
        : 'No machines match.', 'machine-empty');
      const clear = node('button', 'Clear filters', 'text-button'); clear.type = 'button';
      clear.onclick = () => { clearBrowsing(); $('machine-search').focus(); };
      empty.append(' ', clear); sections.unshift(empty);
    }
    $('machines').replaceChildren(...sections);
    showInspected();
    renderInspectorUnlock();
  }
  // The cards, section buttons and side panel, matched to the selection and the machine shown.
  function showInspected() {
    for (const [id, {m, card, check, face, state}] of cards) {
      const on = selected.includes(id);
      check.checked = on; card.dataset.selected = String(on);
      check.title = selectLabel(m);
      state.textContent = installedState(m); state.hidden = !state.textContent;
      face.setAttribute('aria-pressed', String(!inspectedLocked && inspected === id));
    }
    for (const [key, {face}] of lockedCards) face.setAttribute('aria-pressed', String(inspectedLocked === key));
    // aria-disabled, not disabled: the button just pressed keeps the keyboard's focus.
    for (const {all, none, ids} of sectionSelects) {
      const chosen = ids.filter(id => selected.includes(id)).length;
      all.setAttribute('aria-disabled', String(chosen === ids.length)); none.setAttribute('aria-disabled', String(!chosen));
    }
    const button = $('inspect-select'), on = selected.includes(inspected);
    const m = !inspectedLocked && inspected ? catalogMachines().find(m => m.id === inspected) : null;
    button.hidden = !m || removing.has(m.id);
    button.textContent = selectLabel(m);
    button.className = (on ? 'secondary' : 'primary') + ' inspect-select';
    showRemove($('inspect-remove'), m);
  }
  function selectLabel(m) {
    const on = selected.includes(m?.id);
    return installedState(m) ? on ? 'Turn off' : 'Turn on' : on ? 'Remove from selection' : 'Add to selection';
  }
  function showRemove(button, m) {
    button.hidden = !installedState(m);
    button.textContent = removing.has(m?.id) ? 'Don’t remove' : 'Remove';
  }
  // Has the next Install remove a machine or extension from the OP–XY, or keeps it after all, ticked as it was.
  function toggleRemoval(id) {
    const ticked = removing.get(id) ?? false;
    if (!removing.delete(id)) removing.set(id, selected.includes(id));
    setSelected([id], ticked);
  }
  $('inspect-remove').onclick = () => toggleRemoval(inspected);
  function setSelected(ids, on) {
    selected = on ? [...selected, ...ids.filter(id => !selected.includes(id))] : selected.filter(id => !ids.includes(id));
    rememberSelection(); invalidate(); recalculate(); showInspected();
  }
  $('inspect-select').onclick = () => { if (inspected && !inspectedLocked) setSelected([inspected], !selected.includes(inspected)); };
  // A locked machine in the side panel: what its listing says, and how to unlock it.
  function inspectLocked(bundle, m) {
    stopPreview(); ++previewRevision; stopAudio(); stopAudio = () => {};
    inspectedLocked = bundle.id + '/' + m.id;
    const part = name => $('machine-summary').querySelector('.' + name);
    $('detail-kind').textContent = KIND_TITLES[core.browseKind(m)];
    $('detail-name').textContent = m.title ?? m.name; $('detail-description').textContent = m.description;
    $('detail-keywords').hidden = true; $('detail-keywords').replaceChildren();
    part('detail-cpu-high').hidden = true; $('community-notice').hidden = true;
    part('detail-bundle').hidden = false; part('detail-bundle').textContent = Bundles.bundleTag(bundle);
    part('detail-locked').hidden = false;
    $('detail-source').textContent = 'From ' + bundle.listing.title + '. Drop ' + bundle.listing.unlock.label +
      ' below, on this card or on its section, to unlock it.';
    $('art-preview').replaceChildren(node('span', 'Unlock to audition this machine.', 'art-placeholder'));
    $('art-caption').textContent = ''; $('audition-controls').replaceChildren(); $('controls').replaceChildren();
    $('preview-controls-panel').hidden = $('machine-details').hidden = true;
    showInspected(); renderInspectorUnlock();
  }
  // Below 1000 px (style.css) the side panel is a drawer: a modal dialog, named by the machine it shows, opened from a
  // card. Tab stays inside it; Escape or Close closes it and gives focus back to what opened it.
  const narrow = () => typeof matchMedia === 'function' && matchMedia('(max-width: 999px)').matches;
  let drawerOpener = null;
  function drawerOpen() { return $('machine-inspector').dataset.open === 'true'; }
  function openDrawer(opener) {
    const drawer = $('machine-inspector');
    drawerOpener = opener;
    drawer.dataset.open = 'true';
    drawer.setAttribute('role', 'dialog'); drawer.setAttribute('aria-modal', 'true');
    drawer.setAttribute('aria-labelledby', 'detail-name');
    $('inspector-close').focus();
  }
  function closeDrawer(returnFocus = true) {
    const drawer = $('machine-inspector');
    if (!drawerOpen()) return;
    drawer.dataset.open = 'false';
    drawer.removeAttribute('role'); drawer.removeAttribute('aria-modal'); drawer.removeAttribute('aria-labelledby');
    const opener = drawerOpener;
    drawerOpener = null;
    if (returnFocus && opener?.isConnected) opener.focus();
  }
  // What Tab can reach in the drawer, in order: its visible controls.
  const drawerStops = () => [...$('machine-inspector').querySelectorAll(
    'button, [href], input, select, summary, [tabindex]:not([tabindex="-1"])')]
    .filter(el => !el.disabled && el.getClientRects().length);
  $('inspector-close').onclick = () => closeDrawer();
  document.addEventListener('keydown', event => {
    if (!drawerOpen()) return;
    if (event.key === 'Escape') { closeDrawer(); return; }
    if (event.key !== 'Tab') return;
    const stops = drawerStops();
    if (!stops.length) return;
    const first = stops[0], last = stops.at(-1), inside = $('machine-inspector').contains(document.activeElement);
    if (event.shiftKey ? !inside || document.activeElement === first : !inside || document.activeElement === last) {
      event.preventDefault(); (event.shiftKey ? last : first).focus();
    }
  });
  // Focus that leaves the open drawer some other way (a click outside it) closes it.
  document.addEventListener('focusin', event => {
    if (drawerOpen() && !$('machine-inspector').contains(event.target)) closeDrawer(false);
  });
  function selectionNames() {
    return [...selectedMachines().map(core.machineTitle), ...chosenExtensions().map(e => e.name)];
  }
  function renderExtensions() {
    const entries = offeredExtensions();
    $('extensions').replaceChildren();
    $('extensions-empty').hidden = entries.length !== 0;
    for (const extension of entries) {
      const row = node('article', undefined, 'machine' + (extensionChosen(extension) ? ' selected' : ''));
      const label = node('label'), input = node('input');
      input.type = 'checkbox'; input.checked = extensionChosen(extension);
      input.setAttribute('aria-label', 'Include ' + extension.name); label.append(input);
      const button = node('button'); button.dataset.id = extension.id;
      button.setAttribute('aria-pressed', String(inspectedExtension === extension.id));
      // The first selected extension also links the shared extension runtime.
      const others = selectedExtensions.some(id => id !== extension.id);
      const ownBytes = extension.loadable ? extension.bytes : kit.objects.filter(o => o.extension === extension.id || (!others && o.service === 'extensions'))
        .flatMap(o => o.sections.filter(s => s.group)).reduce((total, s) => total + s.size, 0);
      const meta = node('span', undefined, 'machine-meta');
      meta.append(node('span', extension.source ? core.machineAuthor(extension) : 'Extension'), node('span', kib(ownBytes), 'machine-memory'),
        node('span', {official: 'Core', catalog: 'Community', personal: 'Yours'}[extension.origin], 'machine-origin'));
      const state = installedState(extension);
      if (state) meta.append(node('span', state, 'machine-origin machine-state'));
      button.append(node('span', extension.name, 'machine-name'), meta);
      button.onclick = () => inspectExtension(extension.id);
      const conflict = entries.find(e => e.id !== extension.id && extensionChosen(e) &&
        core.sharedClaim([e, extension]));
      if (conflict && !input.checked) {
        input.disabled = true;
        const claim = core.sharedClaim([conflict, extension]);
        const message = node('p', 'Uses ' + core.claimLabel([conflict, extension], claim) + ', like ' + conflict.name +
          '. Deselect it first.', 'extension-conflict');
        message.id = 'conflict-' + extension.id; input.setAttribute('aria-describedby', message.id); button.append(message);
      }
      input.onchange = () => {
        const chosen = extension.loadable ? selected : selectedExtensions;
        const next = input.checked ? [...chosen, extension.id] : chosen.filter(id => id !== extension.id);
        if (extension.loadable) selected = next;
        else selectedExtensions = input.checked ? core.extensionSelection(kit, next) : next;
        rememberSelection();
        invalidate(); renderExtensions(); recalculate();
        document.querySelector('#extensions input[aria-label="Include ' + CSS.escape(extension.name) + '"]')?.focus();
      };
      const glyph = node('span', undefined, 'machine-icon'); glyph.append(visuals.icon('controls'));
      row.append(label, glyph, button); $('extensions').append(row);
    }
    inspectExtension(entries.find(e => e.id === inspectedExtension)?.id ?? entries[0]?.id);
  }
  $('extension-remove').onclick = () => { toggleRemoval(inspectedExtension); renderExtensions(); };
  function inspectExtension(id) {
    const extension = offeredExtensions().find(e => e.id === id);
    inspectedExtension = extension?.id;
    $('extension-details').hidden = !extension;
    if (!extension) return;
    $('extension-name').textContent = extension.name;
    $('extension-description').textContent = extension.description;
    $('extension-note').textContent = extension.note ?? '';
    $('extension-note').hidden = !extension.note;
    showRemove($('extension-remove'), extension);
    $('extension-source').hidden = !extension.source;
    $('extension-source').replaceChildren(...(extension.source ? sourceLinks(extension.source) : []));
    document.querySelectorAll('#extensions button').forEach(b => b.setAttribute('aria-pressed', String(b.dataset.id === id)));
  }
  // Why the selection cannot be built, beside Choose extensions, which stays in view as the gallery scrolls. A
  // screen reader hears it once, when the selection stops fitting, not again as each machine changes the list.
  let overLimit = false;
  function warnSelection() {
    const warning = $('selection-warning');
    if (warning.textContent !== selectionError) warning.textContent = warning.title = selectionError;
    if (Boolean(selectionError) !== overLimit) {
      overLimit = Boolean(selectionError);
      $('selection-announcement').textContent = overLimit ? 'This selection does not fit in memory; why is shown beside Choose extensions.' : '';
    }
  }
  function recalculate() {
    selectionError = '';
    updateOverrideCount();
    linked = null; $('selection-count').textContent = selectedMachines().length + ' selected';
    try {
      if (needsMachine()) { status(); warnSelection(); ready(); return; }
      const memory = chosenKit();
      const {builtIn, loadable} = core.partitionSelection(memory, selected);
      const result = core.linkKit(memory, builtIn, numbers, selectedExtensions);
      core.checkLoadableSelection(memory, result, loadable);
      linked = result;
      status();
    } catch (error) {
      // A selection that does not fit the current memory points to a larger option this site offers.
      const larger = error.capacity === true && !checkingOs ? fitsLarger(selected, numbers, selectedExtensions) : null;
      // A failed link that says its sizes is said in one short line, how far over, with the larger memory's hint when
      // it would make room: beside Choose extensions, in the build's reason and at the top of the extensions page
      // alike. core.linkKit's own message, naming every machine's size, is for the tools.
      if (error.capacity === true && error.sizes) error.message = brief(error) + (larger ? largerHint('to make room', larger) : '');
      else if (error.capacity === true && (memoryMode() === 'standard' || larger)) error.message = sentence(error.message) + (larger ? largerHint('to make room', larger) : '');
      selectionError = error.message;
      // Not fitting is said beside Choose extensions alone on the machines page, and at the top too on the extensions
      // page. Anywhere else (a saved selection restored as the site opens, an OS loaded on the first page) it stays
      // quiet, and clears what the top said before (Loading machines…): the warning is ready for the machines page,
      // and the build says it (ready).
      const onPage = n => !document.querySelector(`[data-page="${n}"]`).hidden;
      if (error.capacity !== true || onPage(3)) fail(error); else status();
    }
    warnSelection();
    ready();
  }
  // A package's published bytes, checked against its listing.
  async function publishedBytes(pkg) {
    const bytes = await packageBytes(pkg);
    core.requireThat(await core.sha256(bytes) === pkg.sha256, `${pkg.id}: package artifact ${pkg.file} SHA-256 mismatch.`);
    packageCache.set(`${pkg.file}:${pkg.sha256}`, bytes);
    return bytes;
  }
  // A package's bytes: an unlocked bundle's file, held in this page (Bundles.bundledFile), else this page's copy, else
  // the site's packages/ folder. Every use of a package's bytes comes here, so a bundle's files are never fetched.
  async function packageBytes(pkg) {
    const bundled = Bundles.bundledFile(unlockedBundles, pkg);
    if (bundled) return bundled;
    const cached = packageCache.get(`${pkg.file}:${pkg.sha256}`);
    if (cached) return cached;
    let response;
    try { response = await fetchPackage('packages/' + pkg.file); }
    catch (error) { throw new Error(`${pkg.id}: could not download packages/${pkg.file} (${error.message || String(error)}).`); }
    core.requireThat(response && response.ok, `${pkg.id}: missing package artifact packages/${pkg.file} (HTTP ${response?.status ?? 'error'}).`);
    return new Uint8Array(await response.arrayBuffer());
  }
  async function build(showOutput = true, {say = status, failed = fail} = {}) {
    if (builderPreview || !acknowledged || building || !stock || !linked) return false;
    invalidate(false); building = true; ready();
    const ticket = revision; $('build').disabled = true; say('Linking and checking your build…');
    try {
      const selection = [...selected], settings = graphicsConfiguration.settings(selectedBuiltIns()), extensions = core.extensionSelection(kit, selectedExtensions);
      const mode = memoryMode(), memory = kitFor(mode);
      const {builtIn, loadable} = core.partitionSelection(memory, selection);
      const result = core.linkKit(memory, builtIn, numbers, extensions);
      const checked = core.checkLoadableSelection(memory, result, loadable);
      const artifacts = {};
      if (checked.packages.length) {
        say(`Downloading ${plural(checked.packages.length, 'package')}…`);
        for (const pkg of checked.packages) {
          const bytes = await packageBytes(pkg);
          if (ticket !== revision) return false;
          artifacts[pkg.file] = bytes;
        }
      }
      const validated = await core.validateLoadableSelection(memory, result, loadable, artifacts);
      if (ticket !== revision) return false;
      for (const pkg of validated.packages) packageCache.set(`${pkg.file}:${pkg.sha256}`, artifacts[pkg.file]);
      // Each file in the look chosen for its machine, a few fetched at a time; one that can't be read back as a file
      // stays as published (lookedXymod has read each back already).
      const lookedFiles = await core.inTurns(validated.packages, LOOKS_AT_ONCE, pkg => lookedBytes(pkg, true));
      if (ticket !== revision) return false;
      for (const [i, pkg] of validated.packages.entries()) {
        const looked = lookedFiles[i];
        if (looked) try {
          validated.xymods[i] = await core.readXymod(looked, {expectedId: pkg.id,
            baseInterface: memory.loader.interface, offeredCapabilities: core.offeredLoadableCapabilities(memory, result)});
        } catch {}
      }
      const files = await core.buildAssets(memory, builtIn, catalog, result.numbers, settings, result.extensions, {loadablePackages: validated.xymods});
      for (const mod of validated.xymods) files[`open-xy/modules/${mod.id}.xymod`] = mod.data;
      files['os.ldr'] = await core.patchFirmware(memory, result, stock, {profiling: false});
      // Copying the ZIP replaces the device's settings with these; sending over USB merges them (transferBuild).
      if (memory.loader) files['open-xy/settings.json'] = core.mergeSettings(null, loadable);
      const hashes = {};
      for (const [name, bytes] of Object.entries(files)) hashes[name] = await core.sha256(bytes);
      const pool = mode === 'full' ? fullPoolFor(memory, result) : null;
      // Every number this firmware has given out, for the next build (core.readLayout).
      const nextLayout = {format: 'opxy-layout/1', profile: kit.profile.id, selected: selection, extensions, machines: result.numbers,
        ...(mode === 'full' ? {memory: 'full'} : mode === 'expanded' ? {memory: 'expanded', reserved_bytes: memory.profile.reserved_bytes} : {})};
      const encode = value => new TextEncoder().encode(JSON.stringify(value, null, 2) + '\n');
      files['layout.json'] = encode(nextLayout);
      files['build.json'] = encode({format: 'opxy-kit-build/1', version: kit.version, channel: siteChannel(), ...(memory.loader && {interface: memory.loader.interface}), source_sha256: kit.profile.stock_sha256,
        settings, sizes: result.sizes, ...(mode === 'full' ? {memory: 'full', pool_base: pool.poolBase, pool_bytes: pool.poolSize}
          : mode === 'expanded' ? {reserved_bytes: memory.profile.reserved_bytes} : {}), files: hashes, hardware_qualified: false, cpu_measured: false});
      const zip = core.zipFiles(files);
      if (ticket !== revision) return false;
      layout = nextLayout; built = files; builtZip = zip;
      builtMeta = {loadableIds: memory.loader ? loadable : null, hasLoader: Boolean(memory.loader),
        packagedIds: (memory.packages?.packages ?? []).map(p => p.id), numbers: result.numbers, numberRules: kit.profile.identities, numberPages: core.ownPages(kit)};
      rememberNumbers(result.numbers); downloadUrl = URL.createObjectURL(new Blob([zip], {type: 'application/zip'}));
      $('download').href = $('flow-download').href = downloadUrl;
      const looks = selectedMachines().filter(core.hasScreen).map(installedLook);
      const modes = new Set(looks);
      $('download-summary').textContent = selectionNames().concat(modes.has('grayscale') ? ['Grayscale machine graphics'] : [],
        mode === 'full' ? ['Shared RAM, ' + fullTotalSize() + ' (experimental)']
          : mode === 'expanded' ? [expandedSize() + ' experimental memory (may be unstable)'] : []).join(' + ');
      $('download-graphics').textContent = 'Machine graphics: ' + graphicsWords(looks).replace(/^./, c => c.toLowerCase());
      $('bundle-art').replaceChildren(visuals.bundle(Object.keys(files)));
      $('output-hash').textContent = 'OS (os.ldr) SHA-256: ' + hashes['os.ldr'];
      document.querySelector('.steps [data-step="4"]').disabled = false;
      say(); if (showOutput) navigate(4);
      return true;
    } catch (error) { if (ticket === revision) failed(error); return false; } finally { building = false; ready(); }
  }
  document.querySelectorAll('[data-step]').forEach(b => b.onclick = () => {
    const step = Number(b.dataset.step);
    if (!stock && !builderPreview && (step === 2 || step === 3)) location.hash = step === 2 ? '#preview/machines' : '#preview/extensions';
    else navigate(step);
  });
  $('choose').onclick = () => { navigate(2); recalculate(); };
  $('build-setup').onclick = () => navigate(1);
  const graphicsInput = $('grayscale-graphics');
  graphicsInput.checked = false;
  graphicsInput.onchange = () => {
    if (graphicsConfiguration.setAll(selectedMachines(), graphicsInput.checked ? 'grayscale' : 'colorful')) graphicsChanged();
    else updateOverrideCount();
  };
  $('choose-extensions').onclick = () => { navigate(3); recalculate(); };
  $('build').onclick = () => connecting ? navigate(4) : build();
  // Browsing opens the machine preview: no OS file, nothing to install.
  $('just-browsing').onclick = () => { location.hash = '#preview/machines'; };
  $('show-notices').onclick = () => $('notices-dialog').showModal();
  $('close-notices').onclick = () => $('notices-dialog').close();
  $('expert-mode').onclick = () => {
    if (!acknowledged || builderPreview || !kit) return;
    expertMode = true;
    try { localStorage.setItem('open-xy-expert', 'true'); } catch {}
    navigate(5); ready();
  };
  $('expert-guided').onclick = () => {
    expertMode = false;
    try { localStorage.setItem('open-xy-expert', 'false'); } catch {}
    navigate(1);
  };
  $('expert-edit').onclick = () => navigate(2);
  $('expert-extensions').onclick = () => navigate(3);
  $('expert-firmware').onchange = e => acceptFirmware(e.target.files[0]);
  $('expert-config').onchange = e => $('restore').onchange(e);
  $('expert-build').onclick = () => build();
  $('expert-save').onclick = () => {
    if (!kit || builderPreview || !acknowledged) return;
    const mode = memoryMode();
    const config = {format:'opxy-layout/1', profile:kit.profile.id, selected, extensions:selectedExtensions,
      ...(mode === 'full' ? {memory:'full'} : mode === 'expanded' ? {memory:'expanded', reserved_bytes:chosenKit().profile.reserved_bytes} : {}),
      machines:linked?.numbers ?? numbers ?? {}};
    const url = URL.createObjectURL(new Blob([JSON.stringify(config, null, 2)], {type:'application/json'}));
    const a = node('a'); a.href = url; a.download = 'layout.json'; a.click(); setTimeout(() => URL.revokeObjectURL(url), 1000);
  };
  $('expert-run').onclick = () => {
    if (!acknowledged || builderPreview || !stock || !linked || building) return;
    navigate(4);
    wizard.quickInstall(() => build(false));
  };
  // Sets the memory choice (only offered memory can be chosen) and describes a
  // change for the caller's message, or returns '' when it stays the same.
  function setMemoryMode(value) {
    const before = memoryMode();
    const wanted = value === true ? 'expanded' : value === false ? 'standard' : value;
    fullMemoryInput.checked = wanted === 'full' && fullKit !== null;
    memoryInput.checked = wanted === 'expanded' && expandedKit !== null;
    const after = memoryMode();
    if (after === before) return '';
    if (after === 'full') return 'it uses shared RAM (' + fullTotalSize() + ', experimental), now turned on';
    if (after === 'expanded') return 'it uses ' + expandedSize() + ' experimental memory, now turned on';
    if (before === 'full') return fullKit ? 'it uses standard memory, so shared RAM is turned off' : '';
    return expandedKit ? 'it uses standard memory, so ' + expandedSize() + ' is turned off' : '';
  }
  // The larger memories this kit offers.
  function offerMemory() {
    memoryInput.disabled = !expandedKit;
    $('expanded-memory-option').hidden = !expandedKit;
    if (expandedKit) $('expanded-memory-size').textContent = expandedSize();
    fullMemoryInput.disabled = !fullKit;
    $('full-memory-option').hidden = $('full-memory-note').hidden = !fullKit;
    $('memory-choice').hidden = !expandedKit && !fullKit;
    if (fullKit) $('full-memory-size').textContent = fullTotalSize();
  }
  memoryInput.onchange = () => {
    setMemoryMode(memoryInput.checked ? 'expanded' : 'standard');
    rememberSelection(); invalidate(); recalculate();
  };
  fullMemoryInput.onchange = () => {
    setMemoryMode(fullMemoryInput.checked ? 'full' : 'standard');
    rememberSelection(); invalidate(); recalculate();
  };
  $('firmware').onchange = e => acceptFirmware(e.target.files[0]);
  const drop = $('firmware-drop');
  for (const type of ['dragover', 'dragleave', 'drop']) drop.addEventListener(type, e => {
    e.preventDefault(); drop.dataset.drag = String(type === 'dragover');
    if (type === 'drop') acceptFirmware(e.dataTransfer.files[0]);
  });
  document.querySelectorAll('[data-filter]').forEach(b => b.onclick = () => {
    browsing.kind = b.dataset.filter; syncBrowsing(); renderMachines();
  });
  $('favorites-filter').onclick = () => { browsing.favoritesOnly = !browsing.favoritesOnly; syncBrowsing(); renderMachines(); };
  $('machine-search').oninput = e => { browsing.query = e.target.value; renderMachines(); };
  $('machine-sort').onchange = e => { browsing.sort = e.target.value; renderMachines(); };
  // Each saved preset: choose it, update it to the current selection, or delete it. A machine
  // this collection lacks is counted apart, since choosing the preset cannot select it here.
  // Rendered again whenever the menu opens, so Update reflects the selection made since.
  function renderPresets() {
    const machines = selectedMachines().map(m => m.id), files = core.loadableExtensions(kit).map(e => e.id).filter(id => selected.includes(id));
    $('presets-empty').hidden = presets.length > 0;
    $('presets-list').hidden = !presets.length;
    $('presets-list').replaceChildren(...presets.map(preset => {
      const {selected: offered, extensions = [], missing} = kit ? core.applyPreset(kit, preset) : {selected: preset.machines, missing: []};
      const item = node('li', undefined, 'preset');
      const choose = node('button', undefined, 'preset-apply'); choose.type = 'button';
      choose.append(node('span', preset.name, 'preset-name'),
        node('span', offered.length + (offered.length === 1 ? ' machine' : ' machines') +
          (extensions.length ? ' · ' + plural(extensions.length, 'extension') : '') +
          (missing.length ? ' · ' + missing.length + ' not here' : ''), 'preset-count'));
      choose.title = [...offered.map(id => (m => m ? core.machineTitle(m) : id)(catalogMachines().find(m => m.id === id))),
        ...extensions.map(id => core.loadableExtensions(kit).find(e => e.id === id).name), ...missing].join(', ');
      choose.onclick = () => choosePreset(preset);
      // Saves the current selection into this preset; nothing to do when it already matches.
      const update = node('button', 'Update', 'preset-update'); update.type = 'button';
      update.setAttribute('aria-label', 'Update preset ' + preset.name + ' to the selected machines');
      update.disabled = !machines.length || core.presetMatches(preset, machines, files);
      update.title = !machines.length ? 'Select machines to update this preset'
        : update.disabled ? 'Already the selected machines'
        : machines.length === 1 ? 'Replace with the selected machine' : 'Replace with the ' + machines.length + ' selected machines';
      update.onclick = () => {
        storePresets(core.savePreset(presets, preset.name, machines));
        $('preset-message').textContent = 'Updated “' + preset.name + '”: ' + plural(machines.length, 'machine') + '.';
        // Its row is drawn again; keep focus on it.
        [...$('presets-list').querySelectorAll('.preset-apply')].find(b => b.querySelector('.preset-name').textContent === preset.name)?.focus();
      };
      const remove = node('button', '✕', 'preset-delete'); remove.type = 'button';
      remove.setAttribute('aria-label', 'Delete preset ' + preset.name);
      remove.onclick = () => {
        storePresets(core.deletePreset(presets, preset.name));
        $('preset-message').textContent = 'Deleted “' + preset.name + '”.';
        $('preset-name').focus();
      };
      item.append(choose, update, remove);
      return item;
    }));
  }
  $('machine-presets').addEventListener('toggle', () => {
    if ($('machine-presets').open) { $('preset-message').textContent = ''; renderPresets(); }
  });
  // Choosing a preset replaces the machines, as ticking them would, and keeps the extensions. One saved while an
  // extension was a machine chooses that extension's file too.
  function choosePreset(preset) {
    const {selected: chosen, extensions, missing} = core.applyPreset(kit, preset);
    selected = [...chosen, ...core.loadableExtensions(kit).map(e => e.id).filter(id => selected.includes(id) || extensions.includes(id))];
    rememberSelection();
    invalidate(); renderMachines(); renderExtensions(); recalculate();
    $('machine-presets').open = false;
    const names = extensions.map(id => core.loadableExtensions(kit).find(e => e.id === id).name);
    status('Preset “' + preset.name + '”: ' + chosen.length + (chosen.length === 1 ? ' machine' : ' machines') + ' selected' +
      (names.length ? ', with ' + names.join(', ') : '') + '.' +
      (missing.length ? ' Not in this collection: ' + missing.join(', ') + '.' : ''));
  }
  // The menu closes as menus do: Escape returns to its button, and a click elsewhere leaves it.
  document.addEventListener('keydown', event => {
    if (event.key !== 'Escape' || !$('machine-presets').open) return;
    $('machine-presets').open = false; $('machine-presets').querySelector('summary').focus();
  });
  document.addEventListener('pointerdown', event => {
    if ($('machine-presets').open && !$('machine-presets').contains(event.target)) $('machine-presets').open = false;
  });
  $('preset-form').onsubmit = event => {
    event.preventDefault();
    try {
      const name = $('preset-name').value;
      const replaced = presets.some(p => p.name.localeCompare(name.trim(), undefined, {sensitivity: 'base'}) === 0);
      const machines = selectedMachines().map(m => m.id);
      storePresets(core.savePreset(presets, name, machines));
      $('preset-name').value = '';
      $('preset-message').textContent = (replaced ? 'Updated “' : 'Saved “') + name.trim().replace(/\s+/g, ' ') + '”: ' +
        plural(machines.length, 'machine') + '.';
    } catch (error) { $('preset-message').textContent = error.message; }
  };
  $('restore').onchange = async e => {
    try {
      // The input is disabled while an OS is checked. An OS check that started, or even
      // finished, during the read set the memory and selection, so this layout waits.
      const applied = osApplied, collection = kit, memoryBefore = memoryMode();
      const saved = JSON.parse(new TextDecoder().decode(await readBounded(e.target.files[0], 65536)));
      core.requireThat(!checkingOs && osApplied === applied && kit === collection && memoryMode() === memoryBefore,
        'Your OS file, the machines or the memory choice changed meanwhile. Load the layout again if you still want it.');
      const loaded = core.readLayout(kit, saved);
      core.requireThat(core.numbersFit(kit, loaded.machines),
        'The machine numbers in this file can’t be used here. Load the one saved with your last build.');
      // A layout keeps its machine numbers even when an extension it names is no
      // longer offered; that extension is left out and named.
      const requested = Array.isArray(saved.extensions) ? saved.extensions : [];
      const linkedIn = new Set((kit.extensions ?? []).map(e => e.id));
      const extensions = core.extensionSelection(kit, requested.filter(id => linkedIn.has(id)));
      const missing = requested.filter(id => !offeredExtensions().some(e => e.id === id));
      const filed = core.loadableExtensions(kit).map(e => e.id).filter(id => requested.includes(id));
      // Nothing is applied unless the selection links. A numbers-only layout leaves the
      // current memory choice alone. A layout with a selection restores with the memory
      // it records, or, for an experimental size this site lacks, the current choice. A
      // selection that needs more uses this site's larger option when it is on, and
      // otherwise the error says to turn it on.
      const unavailableLabel = loaded.memoryUnavailable === 'full' ? 'full memory'
        : loaded.memoryUnavailable ? `${mib(loaded.memoryUnavailable)} experimental memory` : '';
      const context = unavailableLabel
        ? `This layout used ${unavailableLabel}, which this site doesn’t offer. ` : '';
      let wanted = loaded.selected && !loaded.memoryUnavailable
        ? (loaded.full === true ? 'full' : loaded.expanded === true ? 'expanded' : 'standard')
        : memoryMode(), grown = false;
      if (loaded.selected) {
        // With the loaded selection's own graphics choices, as the build after it links.
        const link = memory => {
          const target = kitFor(memory, loaded.selected);
          const {builtIn, loadable} = core.partitionSelection(target, loaded.selected);
          const res = core.linkKit(target, builtIn, loaded.machines, extensions);
          core.checkLoadableSelection(target, res, loadable);
          return res;
        };
        const rank = mode => mode === 'full' ? 2 : mode === 'expanded' ? 1 : 0;
        try { link(wanted); }
        catch (error) {
          if (error.capacity !== true) throw error;
          if (rank(memoryMode()) <= rank(wanted)) {
            const target = !checkingOs && wanted !== 'full'
              ? fitsLarger(loaded.selected, loaded.machines, extensions, wanted) : null;
            error.message = context + (wanted === 'standard'
              ? roomHint(brief(error), 'and load the layout again', loaded.selected, loaded.machines, extensions, wanted)
              : (target ? sentence(brief(error)) + largerHint('and load the layout again', target) : brief(error)));
            throw error;
          }
          try { link(memoryMode()); } catch (larger) { if (larger.capacity === true) larger.message = context + brief(larger); throw larger; }
          wanted = memoryMode(); grown = true;
        }
      }
      const memoryChange = setMemoryMode(wanted);
      selectedExtensions = extensions;
      rememberNumbers(loaded.machines);
      if (loaded.selected) { selected = [...loaded.selected]; rememberSelection(); }
      // A layout without machines still chooses the extensions it names that load from files now.
      else if (filed.some(id => !selected.includes(id))) { selected = [...selected, ...filed.filter(id => !selected.includes(id))]; rememberSelection(); }
      invalidate(); renderMachines(); renderExtensions(); recalculate();
      // A selection that cannot be built (a numbers-only layout is not linked first) says
      // why after the layout's own message.
      const unbuildable = !linked && selected.length ? ' ' + selectionError : '';
      // A layout from an experimental size this site lacks gets one message, not two.
      const unavailable = loaded.memoryUnavailable && loaded.selected;
      const wantedName = wanted === 'full' ? `shared RAM (${fullTotalSize()})`
        : wanted === 'expanded' ? `experimental ${expandedSize()}` : 'standard memory';
      status('Layout loaded: your machines keep their numbers.' +
        (unavailable ? ` It used ${unavailableLabel}, which this site doesn’t offer; it ${
            wanted !== 'standard' ? `uses this site’s ${wantedName}` : 'builds with standard memory'}.`
          : grown ? ` Its machines need more than the standard memory it used, so they use the ${wantedName} you turned on.`
          : memoryChange && ' ' + memoryChange[0].toUpperCase() + memoryChange.slice(1) + '.') +
        // A numbers-only layout keeps the current memory choice; its own is named, not applied.
        (!loaded.selected && (loaded.expanded || loaded.full || loaded.memoryUnavailable)
          ? ' It lists no machines, so its experimental memory choice is not applied; the current one stays.' : '') +
        (missing.length ? ' Extensions this site no longer offers: ' + missing.join(', ') + '.' : '') + unbuildable,
        Boolean(unbuildable));
    } catch (error) { fail(error); } finally { e.target.value = ''; }  // the same file can be chosen again
  };
  $('save-layout').onclick = () => {
    if (!layout) return;
    const url = URL.createObjectURL(new Blob([JSON.stringify(layout, null, 2)], {type: 'application/json'}));
    const a = node('a'); a.href = url; a.download = 'layout.json'; a.click(); setTimeout(() => URL.revokeObjectURL(url), 1000);
  };
  // Site bundles. Every unlock and forget runs in one queue, so the kit one makes is never replaced by another's
  // older one; a new collection (bundleEpoch) drops whatever is still queued.
  const bundleStorage = () => { try { return localStorage; } catch { return null; } };
  // What generated-content bundles made here, kept for their kept unlocks (Bundles.generatedStore, IndexedDB).
  let contentStore = generatedStore, partsPruned = false;
  const keptContent = () => contentStore ??= Bundles.generatedStore((() => { try { return indexedDB; } catch { return null; } })());
  function queueBundles(operation) {
    const epoch = bundleEpoch, run = bundleQueue.then(() => epoch === bundleEpoch ? operation() : undefined);
    bundleQueue = run.catch(() => {});
    return run;
  }
  // The site's kit with these bundles spliced in, in listing order, opened as any kit is.
  async function bundledKit(unlocked) {
    const ordered = siteBundles.filter(b => unlocked.includes(b));
    return core.openKit(ordered.reduce((source, b) => Bundles.spliceBundle(source, b.payload), siteSource));
  }
  // Use a kit with other unlocked bundles: the OS, memory choice and machine numbers stay; a selection keeps the
  // machines still listed, and gets back saved ones that an unlock lists again.
  function useBundledKit(value, unlocked) {
    stopPreview(); ++previewRevision;
    // An OS still being checked used the previous collection: it is loaded again.
    if (checkingOs) {
      ticket++; endOsCheck();
      wizard.setFirmwareState('empty'); $('firmware-result').textContent = 'OS not loaded';
      $('firmware').value = '';
    }
    kit = value; unlockedBundles = unlocked; noteNews();
    // The copies of packages this kit no longer lists (a locked bundle's files) go.
    const listed = new Set((kit.packages?.packages ?? []).map(p => `${p.file}:${p.sha256}`));
    for (const key of [...packageCache.keys()]) if (!listed.has(key)) packageCache.delete(key);
    // A loader base offers full memory alone.
    expandedKit = offersExpanded(kit) ? core.memoryKit(kit, true) : null;
    fullKit = core.offersFullMemory?.(kit) ? core.fullMemoryKit(kit) : null;
    offerMemory();
    if ((expandedMemory() && !expandedKit) || (fullMemory() && !fullKit)) setMemoryMode('standard');
    const all = catalogMachines();
    selected = selected.filter(id => [...all, ...core.loadableExtensions(kit)].some(m => m.id === id));
    try {
      const saved = JSON.parse(localStorage.getItem(SELECTION_KEY) ?? 'null');
      const restored = saved ? core.readSelection(kit, saved).selected : [];
      // And, for a bundle it holds machines of, those the bundle has added since it was saved.
      const taken = [...restored, ...core.bundleSelection(saved, bundleMachines(unlocked))];
      selected = [...selected, ...taken.filter((id, i) => !selected.includes(id) && taken.indexOf(id) === i)];
    } catch { /* A malformed convenience save adds nothing. */ }
    invalidate();
    $('notices').textContent = kit.notices;
    sizeMachineSummary(); renderBrowsing(); renderMachines(); renderPresets(); renderExtensions(); recalculate();
    inspect(all.some(m => m.id === inspected) ? inspected : all[0]?.id);
    renderBundles();
  }
  // Listed bundles left out, with the reason. (Each bundle's section offers its unlock, or Forget unlock.)
  function renderBundles() {
    const rows = [];
    const missing = siteBundles.filter(b => b.error).length;
    if (missing) rows.push(node('p', `${missing} listed ${missing === 1 ? 'bundle' : 'bundles'} could not be loaded and ` +
      `${missing === 1 ? 'is' : 'are'} left out: ` + siteBundles.filter(b => b.error).map(b => b.error).join('; '), 'site-bundle'));
    $('site-bundles').replaceChildren(...rows);
    $('site-bundles').hidden = !rows.length;
  }
  // The dropped file is read here only: its digest makes the key (Bundles.bundleKey), which this browser keeps
  // for the bundle's salt; the file and its digest are never kept.
  // `source` is the dropped or chosen file, or {folder, name} for a folder (a bundle with generated content: its
  // unlock file is the one at the listing's path in it, and its content is made from the folder's files and kept in
  // this browser's generated store, never the files themselves).
  function unlockBundle(bundle, source) {
    sayUnlock(bundle, 'Checking ' + source.name + '…');
    return queueBundles(async () => {
      // A collection loaded during any wait below is left alone: this unlock was for the one before it.
      const epoch = bundleEpoch;
      try {
        const folder = source.folder ?? null, at = bundle.listing.unlock.folder;
        if (folder) await folder.find(at);
        const contents = folder ? (await Bundles.readFolder(folder, [at])).get(at) : await readBounded(source, Bundles.UNLOCK_LIMIT);
        if (epoch !== bundleEpoch) return;
        const key = await Bundles.bundleKey(bundle, contents);
        if (epoch !== bundleEpoch) return;
        let payload = await Bundles.openBundle(bundle, key), keepable = true;
        if (epoch !== bundleEpoch) return;
        if (payload.generated !== undefined) {
          const digests = Bundles.generatedDigests(payload);
          let content = await keptContent().get(digests);
          if (digests.some(d => !content.has(d))) {
            core.requireThat(folder, 'Choose the folder that holds ' + at + ' (' + bundle.listing.unlock.label +
              '): these machines are made from files in it.');
            sayUnlock(bundle, 'Making ' + bundle.listing.title + ' from ' + source.name + '…');
            content = await Bundles.makeGenerated(payload, await Bundles.readFolder(folder, Object.keys(payload.generated.files)));
            if (epoch !== bundleEpoch) return;
          }
          payload = await Bundles.fillGenerated(payload, content);
          // Which parts this unlock uses is written before they are kept, so no forget can remove them meanwhile.
          // Either failing (storage full or refused) means this unlock is not kept: it works until the page reloads.
          keepable = Bundles.rememberBundleParts(bundleStorage(), bundle, digests) && await keptContent().put(content);
          if (epoch !== bundleEpoch) return;
        }
        bundle.payload = payload;
        const unlocked = [...unlockedBundles.filter(b => b !== bundle), bundle], value = await bundledKit(unlocked);
        if (epoch !== bundleEpoch) return;
        useBundledKit(value, unlocked);
        if (!keepable) Bundles.forgetBundleKey(bundleStorage(), bundle);
        const kept = keepable && Bundles.rememberBundleKey(bundleStorage(), bundle, key), count = bundle.listing.machines.length;
        const chosen = bundle.listing.machines.filter(m => selected.includes(m.id)).length;
        const again = bundle.listing.unlock.folder === undefined ? 'drop the file' : 'choose the folder';
        sayUnlock(bundle, `${count} ${count === 1 ? 'machine' : 'machines'} unlocked` +
          (chosen === count ? ' and selected. ' : chosen ? `, ${chosen} of them selected. ` : '. Select them below. ') +
          (kept ? 'This browser keeps the unlock; Forget unlock removes it.'
            : `This browser could not keep the unlock, so it lasts until this page is reloaded: then ${again} again.`));
      } catch (error) {
        if (epoch !== bundleEpoch) return;
        // A folder whose unlock file opens none of the bundle's keys holds a build of it the bundle does not accept.
        const message = error.wrongKey === true && source.folder ? await Bundles.unsupportedBuild(bundle, source.folder)
          : error.message || String(error);
        if (epoch === bundleEpoch) sayUnlock(bundle, message);
      }
    });
  }
  function forgetBundle(bundle) {
    // The key goes at once, so a reload never reopens the bundle, whatever is still queued; what was made goes in turn.
    Bundles.forgetBundleKey(bundleStorage(), bundle);
    return queueBundles(async () => {
      const epoch = bundleEpoch;
      // Again after any unlock of it queued before, which kept its key; then its list and the parts no other list
      // names.
      Bundles.forgetBundleKey(bundleStorage(), bundle);
      const unused = Bundles.forgetBundleParts(bundleStorage(), bundle);
      if (unused.length) await keptContent().remove(unused);
      try {
        const unlocked = unlockedBundles.filter(b => b !== bundle);
        const value = unlocked.length ? await bundledKit(unlocked) : await core.openKit(siteSource);
        if (epoch !== bundleEpoch) return;
        useBundledKit(value, unlocked);
        delete bundle.payload;  // its machines, files included, leave this page
        $('bundle-result').textContent = bundle.listing.title + ' is locked again. Saved machine numbers are kept.';
      } catch (error) { if (epoch === bundleEpoch) $('bundle-result').textContent = error.message || String(error); }
    });
  }
  // The bundles a newly loaded site lists, fetched and opened with the keys this browser kept. A kept key that no
  // longer opens its bundle (the cipher refuses it) is dropped, and the bundle stays locked; any other failure keeps
  // the key for the next load. Either is said.
  function listBundles(data) {
    return queueBundles(async () => {
      const epoch = bundleEpoch, listed = await Bundles.fetchBundles(data);
      if (epoch !== bundleEpoch) return;
      siteBundles = listed;
      // Once a visit: lists left by unlocks whose key is gone, and the parts no list names, are dropped.
      if (!partsPruned) {
        partsPruned = true;
        await keptContent().retain?.(() => Bundles.prunedBundleParts(bundleStorage()));
        if (epoch !== bundleEpoch) return;
      }
      const opened = [], notes = [];
      for (const bundle of listed.filter(b => b.listing)) {
        const key = Bundles.keptBundleKey(bundleStorage(), bundle);
        if (!key) continue;
        try {
          let payload = await Bundles.openBundle(bundle, key);
          if (payload.generated !== undefined) {
            const digests = Bundles.generatedDigests(payload);
            payload = await Bundles.fillGenerated(payload, await keptContent().get(digests));
            if (!Bundles.rememberBundleParts(bundleStorage(), bundle, digests)) {
              // Its parts are no longer safe from another bundle's forget: open this visit only.
              Bundles.forgetBundleKey(bundleStorage(), bundle);
              notes.push(`This browser could not keep the unlock of ${bundle.listing.title}, so it lasts until this ` +
                `page is reloaded: then choose ${bundle.listing.unlock.label} again.`);
            }
          }
          bundle.payload = payload; opened.push(bundle);
        } catch (error) {
          if (error.missing === true)
            notes.push(`This browser no longer has what was made for ${bundle.listing.title}. Choose ` +
              `${bundle.listing.unlock.label} again.`);
          else if (error.wrongKey === true) {
            Bundles.forgetBundleKey(bundleStorage(), bundle);
            notes.push(`This browser's kept unlock no longer opens ${bundle.listing.title}. Drop ` +
              `${bundle.listing.unlock.label} again.`);
          } else notes.push(`${bundle.listing.title} could not be opened with this browser's kept unlock, which is ` +
            `kept: ${error.message || String(error)}`);
        }
      }
      if (epoch !== bundleEpoch) return;
      const say = () => { $('bundle-result').textContent = notes.join(' '); };
      if (opened.length) {
        try {
          const value = await bundledKit(opened);
          if (epoch !== bundleEpoch) return;
          useBundledKit(value, opened); say(); return;
        } catch (error) { if (epoch !== bundleEpoch) return; notes.push(error.message || String(error)); }
      }
      say(); renderBrowsing(); renderMachines(); renderBundles();
    });
  }
  async function loadCollectionData(data) {
    const next = await core.openKit(data);
    const hadOs = stock != null || checkingOs;
    invalidate(); stock = null; kit = next; packageCache.clear(); noteNews();
    selectionRemembered = false; selectedExtensions = [];
    $('selection-memory').textContent = '';
    // A loaded or still-checking OS was for the previous collection: it is loaded again.
    if (hadOs) {
      ticket++; endOsCheck();
      wizard.setFirmwareState('empty'); $('firmware-result').textContent = 'OS not loaded';
      $('firmware').value = '';  // the same os.ldr can be chosen again
    }
    // A tap opens the memory breakdown on screens without hover.
    $('builder-version').textContent = 'v' + kit.version + (siteChannel() === 'beta' ? ' beta' : '');
    expandedKit = offersExpanded(kit) ? core.memoryKit(kit, true) : null;
    fullKit = core.offersFullMemory?.(kit) ? core.fullMemoryKit(kit) : null;
    offerMemory();
    setMemoryMode(defaultMemory());
    selectedExtensions = DEFAULT_EXTENSIONS.filter(id => (kit.extensions ?? []).some(e => e.id === id));
    const all = catalogMachines();
    selected = all.filter(core.chosenByDefault).map(machine => machine.id);
    try {
      const remembered = JSON.parse(localStorage.getItem(NUMBERS_KEY) ?? 'null');
      if (remembered) numbers = core.usableNumbers(kit, core.readLayout(kit, {format: 'opxy-layout/1', ...remembered}).machines);
    } catch { numbers = null; }
    try {
      const saved = JSON.parse(localStorage.getItem(SELECTION_KEY) ?? 'null');
      if (saved) {
        const restored = core.readSelection(kit, saved);
        selected = restored.selected; selectedExtensions = restored.extensions; selectionRemembered = true;
        // The memory choice is saved with the selection, so machines that need it come back with it.
        const mode = saved.memoryMode ?? (saved.expandedMemory === true ? 'expanded' : 'standard');
        // A loader base has no expanded memory: a selection saved with it takes the default.
        setMemoryMode(mode === 'expanded' && kit.loader ? defaultMemory() : mode);
      }
    } catch { /* Malformed convenience saves leave the collection defaults. */ }
    catalog = core.decode64(kit.stockCatalog);
    $('notices').textContent = kit.notices;
    $('show-notices').hidden = false;
    // The bundles this site lists, unlocked again where this browser kept the key; a kit listing none fetches nothing.
    // The previous collection's are gone before the list is drawn, and its unlocks and forgets still waiting stop.
    siteSource = data; siteBundles = []; unlockedBundles = []; ++bundleEpoch;
    sizeMachineSummary(); renderBrowsing(); renderMachines(); renderPresets(); renderExtensions(); inspect(all[0]?.id); recalculate();
    $('bundle-result').textContent = ''; renderBundles();
    if ((data.bundles ?? []).length) listBundles(data);
  }
  try {
    const data = $('kit-data').textContent.trim();
    core.requireThat(data, 'The machines couldn’t load. Reload this page.');
    await loadCollectionData(JSON.parse(data));
  } catch (error) { fail(error); }
  openPreviewLink();
  return {loadCollection:loadCollectionData};
}
