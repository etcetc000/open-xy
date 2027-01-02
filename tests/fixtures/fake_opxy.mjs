// An OP–XY in XY Forever's menu, for tests of the site's Connect mode with the real client (builder/xy-forever.mjs): its
// files, its library and what starts, kept in memory. `cut` pulls the cable at that write (1 is the next one); `refuse` has the
// error for a write or a kind of write (`{config: 'refused'}`).
import {createHash} from 'node:crypto';
import * as Client from '../../builder/xy-forever.mjs';
import {zipFiles} from '../../builder/core.mjs';

const utf8 = text => new TextEncoder().encode(text), json = value => utf8(JSON.stringify(value) + '\n');
const sha = data => createHash('sha256').update(data).digest('hex');
const FIRMWARE = Client.LIBRARY_ROOT, OPEN_XY = '/yaffs2/open-xy';
const fail = code => { throw new Client.XyfError(code, code); };

export class Opxy {
  files = new Map(); startup = ''; packs = ''; space = 1e9; proto = '1.58'; writes = []; cut = 0; refuse = {}; opened = 0;
  constructor() {
    this.firmware(Client.STOCK_ID, {name: 'OP-XY', version: '1.2.1', kind: 'official'});
    this.startup = Client.STOCK_ID; this.content(Client.STOCK_ID);
  }
  // A library entry as XY Forever keeps one.
  firmware(id, record, os = Uint8Array.of(1), more = {}) {
    const files = {'manifest.json': json({schema: 'xy-forever.package', schema_version: 1, type: 'firmware', ...record, sha256: sha(os), bytes: os.length}), 'os.ldr': os, ...more};
    for (const [path, data] of Object.entries(files)) this.files.set(`${FIRMWARE}/${id}/${path}`, data);
    this.files.set(`${FIRMWARE}/${id}/files.sha256`, utf8(Object.keys(files).sort().map(path => `${sha(files[path])}  ${path}\n`).join('')));
  }
  // The firmware whose content is in place.
  content(id) { this.files.set('/yaffs2/xy-forever/content-state.json', utf8(`{"schema":"xy-forever.content-state","schema_version":1,"state":"installed","entry":"${id}","files":[\n]}\n`)); }
  put(path, value) { this.files.set(`${OPEN_XY}/${path}`, value instanceof Uint8Array ? value : json(value)); }
  read(path) { const data = this.files.get(`${OPEN_XY}/${path}`); return data ? JSON.parse(new TextDecoder().decode(data)) : null; }
  mod(id) { return this.files.get(`${OPEN_XY}/modules/${id}.xymod`) ?? null; }
  record(id) { return JSON.parse(new TextDecoder().decode(this.files.get(`${FIRMWARE}/${id}/manifest.json`))); }
  get library() { return this.under(FIRMWARE).filter(({kind}) => kind === 'folder').map(({name}) => name); }
  // Each mod in settings.json: on or off.
  get mods() { return Object.fromEntries(Object.entries(this.read('settings.json')?.modules ?? {}).map(([id, {enabled}]) => [id, enabled])); }
  copy() { return Object.assign(new Opxy(), {files: new Map(this.files), startup: this.startup, packs: this.packs, space: this.space, proto: this.proto}); }
  under(folder) {
    const found = new Map();
    for (const [path, data] of this.files) if (path.startsWith(folder + '/')) {
      const [name, ...rest] = path.slice(folder.length + 1).split('/');
      found.set(name, rest.length ? {name, kind: 'folder', size: 0} : {name, kind: 'file', size: data.length});
    }
    return [...found.values()].filter(({name}) => name);
  }

  connect() {
    const opxy = this, {files} = this;
    this.opened++;
    const at = path => files.get(path) ?? fail('not_found');
    const change = (what, run) => {
      if (!c.connected) fail('disconnected');
      if (opxy.cut && !--opxy.cut) { c.connected = false; fail('disconnected'); }
      const refused = opxy.refuse[what] ?? opxy.refuse[what.split(' ')[0]];
      if (refused === 'disconnected') c.connected = false;
      if (refused) fail(refused);
      opxy.writes.push(what); return run();
    };
    const moved = (from, to) => {
      const under = [...files].filter(([path]) => path === from || path.startsWith(from + '/'));
      if (!under.length) fail('not_found');
      for (const [path, data] of under) { files.delete(path); files.set(to + path.slice(from.length), data); }
    };
    const calls = {
      'config.get_v2': () => ({record: 1, flags: 0, saving: 0, generation: '1', base: opxy.startup, packs: opxy.packs, mods: ''}),
      'config.set_v2': ({packs}) => change('config', () => { opxy.packs = packs; return {}; }),
      'config.startup': ({id, prepare}) => {
        if (!files.has(`${FIRMWARE}/${id}/os.ldr`)) fail('not_found');
        return change((prepare ? 'content ' : 'startup ') + id, () => { opxy.startup = id; if (prepare) opxy.content(id); return {}; });
      },
      'package.session': () => ({}),
      'storage.space': () => ({free_high: 0, free_low: opxy.space}),
    };
    const c = {
      connected: true, info: {proto: opxy.proto, outdated: false, hello: {proto: opxy.proto, answers: () => true}, limits: {read: 512}},
      onAsk() {}, async pause() {}, async close() { c.connected = false; }, link: {waitClosed: async () => true},
      async call(name, fields) { if (!c.connected) fail('disconnected'); return (calls[name] ?? fail('refused'))(fields); },
      async listDir(path) { const found = opxy.under(path); return found.length || path === '/yaffs2' ? found : fail('not_found'); },
      async readFile(path) { return at(path).slice(); },
      async readRange(path, from, length) { return at(path).slice(from, from + length); },
      async fileSha256(path) { return new Uint8Array(createHash('sha256').update(at(path)).digest()); },
      async writeFile(path, data, {onProgress} = {}) { change('write ' + path, () => files.set(path, data.slice())); onProgress?.(data.length, data.length); },
      async copyFile(from, to) { const data = at(from); if (files.has(to)) fail('state'); change('write ' + to, () => files.set(to, data)); },
      async deleteFile(path) { at(path); change('delete ' + path, () => files.delete(path)); },
      async makeDir(path) { change('folder ' + path, () => files.set(path + '/', new Uint8Array())); },
      async removeDir(path) { change('folder ' + path, () => files.delete(path + '/')); },
      async renamePath(from, to) { change(`move ${from} ${to}`, () => moved(from, to)); },
    };
    return this.connection = c;
  }
}

// The client, connected to `opxy` whatever port is chosen.
export const clientFor = opxy => ({...Client, connectWebSerial: async () => opxy.connect()});

// A .xymod: its header and manifest alone. `version` makes another file of it, `needs` is the interface it asks for.
export function xymod(id, {version = '1.0.0', needs = '1.0', kind = 'synth', name = id} = {}) {
  const manifest = utf8(JSON.stringify({schema: 'open-xy.module', schema_version: 1, id, name, kind, version, device: 'op-xy', imports: {'open-xy': needs}}));
  const data = new Uint8Array(Math.ceil((32 + manifest.length) / 16) * 16), view = new DataView(data.buffer);
  data.set(utf8('XYMD')); view.setUint16(4, 4, true); view.setUint16(6, 32, true); view.setUint32(8, data.length, true);
  view.setUint32(20, 32, true); view.setUint32(24, manifest.length, true);
  view.setUint32(28, ['synth', 'drum', 'sample', 'effect', 'player', 'extension'].indexOf(kind), true);
  data.set(manifest, 32); view.setUint32(12, Client.crc32(data) >>> 0, true);
  return data;
}
export const crcOf = data => new DataView(data.buffer, data.byteOffset).getUint32(12, true).toString(16).padStart(8, '0');

// The smallest os.ldr an OP–XY starts; `word` makes another one of it.
export function ldr(word = 0) {
  const data = new Uint8Array(52), view = new DataView(data.buffer);
  for (const [at, flags, count, argument] of [[0, 0x5004, 0, 36], [16, 4, 4, 0], [36, 0x8004, 0, 0]]) {
    [0xad000000 + flags, 0x11a00000, count, argument].forEach((value, i) => view.setUint32(at + 4 * i, value, true));
    data[at + 2] = data.subarray(at, at + 16).reduce((sum, byte) => sum ^ byte, 0);
  }
  view.setUint32(32, word, true);
  return data;
}

// A build's ZIP, as app.mjs makes it for these mods ({id: file}).
export function buildZip({version = '0.0.8', channel = 'stable', interface: offers = '1.0', os = 1, content = {}, mods = {}, numbers = {}} = {}) {
  const files = {'content/op1_factory.json': json({version}), 'os.ldr': ldr(os), ...Object.fromEntries(Object.entries(content).map(([path, data]) => ['content/' + path, data])),
    'open-xy/settings.json': json({schema: 'open-xy.settings', schema_version: 1, modules: Object.fromEntries(Object.keys(mods).map(id => [id, {enabled: true}])), options: {}}),
    ...Object.fromEntries(Object.entries(mods).map(([id, data]) => [`open-xy/modules/${id}.xymod`, data]))};
  return zipFiles({...files, 'layout.json': json({format: 'opxy-layout/1', profile: 'opxy-1.2.1', selected: Object.keys(mods), extensions: [], machines: numbers}),
    'build.json': json({format: 'opxy-kit-build/1', version, channel, interface: offers, source_sha256: Client.STOCK_SHA256,
      files: Object.fromEntries(Object.entries(files).map(([path, data]) => [path, sha(data)]))})});
}
