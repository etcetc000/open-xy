import * as Core from '../../builder/core.mjs';

const utf8 = new TextEncoder();

const CRC_TABLE = Uint32Array.from({length: 256}, (_, n) => {
  for (let i = 0; i < 8; i++) n = (n >>> 1) ^ (n & 1 ? 0xedb88320 : 0);
  return n;
});
function crc32(bytes) {
  let c = 0xffffffff;
  for (const b of bytes) c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
function pad(bytes, align) {
  const rem = bytes.length % align;
  if (!rem) return bytes;
  const out = new Uint8Array(bytes.length + align - rem);
  out.set(bytes);
  return out;
}
function concat(...parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) { out.set(p, at); at += p.length; }
  return out;
}

// Encode a valid format-4 CONT section matching tooling/loadable/container.py:encode_cont.
export function encodeCont(files) {
  const entries = Object.entries(files).sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0));
  const head = new Uint8Array(4);
  new DataView(head.buffer).setUint32(0, entries.length, true);
  const parts = [head];
  for (const [path, body] of entries) {
    const p = utf8.encode(path);
    const hdr = new Uint8Array(2 + p.length);
    new DataView(hdr.buffer).setUint16(0, p.length, true);
    hdr.set(p, 2);
    const len = new Uint8Array(4);
    new DataView(len.buffer).setUint32(0, body.length, true);
    parts.push(pad(hdr, 4), len, pad(body, 4));
  }
  return concat(...parts);
}

// Encode a valid minimal DESC section (with optional display & track-control records).
function encodeDesc({display = null, control = null} = {}) {
  const descHead = 48;
  const parts = [new Uint8Array(descHead)];
  let at = descHead;
  let dispAt = 0, dispSize = 0;
  if (display) {
    dispAt = at; dispSize = 96;
    const rec = new Uint8Array(dispSize);
    rec.set(utf8.encode(display.stem), 32);
    rec.set(utf8.encode(display.asset), 64);
    parts.push(rec);
    at += dispSize;
  }
  let ctrlAt = 0, ctrlSize = 0;
  if (control) {
    ctrlAt = at; ctrlSize = 52;
    const rec = new Uint8Array(ctrlSize);
    const v = new DataView(rec.buffer);
    v.setUint32(0, control.savedBytes ?? 0, true);
    v.setUint32(4, control.auxMask ?? 0, true);
    v.setUint32(8, control.flags ?? 0, true);
    const defs = control.defaults ?? [16384, 16384, 16384, 16384, 16384, 16384, 16384, 16384];
    for (let i = 0; i < 8; i++) v.setInt32(12 + i * 4, defs[i] << 16, true);
    parts.push(rec);
    at += ctrlSize;
  }
  const body = concat(...parts);
  const dv = new DataView(body.buffer);
  dv.setUint32(0, 0, true);
  dv.setUint32(16, 0, true);
  dv.setUint32(20, descHead, true);
  dv.setUint32(24, 32, true);
  dv.setUint32(28, 0, true);
  dv.setUint32(32, dispAt, true);
  dv.setUint32(36, dispSize, true);
  dv.setUint32(40, ctrlAt, true);
  dv.setUint32(44, ctrlSize, true);
  return body;
}

// Build a synthetic format-4 .xymod matching tooling/loadable/container.py:pack for host/JS tests (whole: a whole synth's).
export async function makeXymod({
  id, name = id, iface = '0.7', format = 4, needs = ['service.audio_tick', 'service.loadable'],
  display = {stem: id, asset: `${id}.svg`}, control = null, content = null,
  manifestOverrides = {}, defaultParams = [1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000],
  corruptSums = false, whole = false, kindCode = whole ? 16 : 0,
} = {}) {
  const contMap = content ?? (control?.auxMask ? {
    [`display/${display.asset}`]: utf8.encode(`<svg id="${id}"/>\n`),
    'aux_presets/cv/init.json': utf8.encode('{"platform":"OP-XY","type":"cv","version":1}\n'),
    [`aux_presets/${id}/default.json`]: utf8.encode(JSON.stringify({params: defaultParams, platform: 'OP-XY', type: id, version: 1}) + '\n'),
  } : {
    [`display/${display.asset}`]: utf8.encode(`<svg id="${id}"/>\n`),
    [`presets/${id}/default.json`]: utf8.encode(JSON.stringify({
      type: name, version: 4, engine: {params: defaultParams},
    }, null, 2) + '\n'),
    [`presets/${id}/warm.json`]: utf8.encode(JSON.stringify({
      type: name, version: 4, engine: {params: [8000, 7000, 6000, 5000, 4000, 3000, 2000, 1000]},
    }, null, 2) + '\n'),
  });
  const contEntries = Object.entries(contMap).sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0));
  const manifest = {
    schema: 'open-xy.module', schema_version: 1,
    id, name, kind: 'synth', device: 'op-xy', os: ['1.2.1'],
    imports: {'open-xy': iface}, needs,
    own_page: Boolean(display),
    content: contEntries.map(([path, bytes]) => ({path, bytes: bytes.length})),
    ...manifestOverrides,
  };
  const manifestBytes = utf8.encode(JSON.stringify(manifest));
  const baseSections = whole ? [['MACH', new Uint8Array(16), (1 << 8) | (1 << 16)]] : [
    ['DESC', encodeDesc({display, control}), (1 << 8) | (1 << 16)],
    ['REQS', new Uint8Array(8), (1 << 8) | (1 << 16)],
    ['AUDP', new Uint8Array(16), (1 << 8) | (1 << 16)],
  ];
  if (contEntries.length) baseSections.push(['CONT', encodeCont(contMap), 1 << 8]);
  const sums = new Uint8Array(4 + 8 * baseSections.length);
  const sv = new DataView(sums.buffer);
  sv.setUint32(0, baseSections.length, true);
  baseSections.forEach(([tag, body], i) => {
    const at = 4 + 8 * i;
    for (let j = 0; j < 4; j++) sums[at + j] = tag.charCodeAt(j);
    sv.setUint32(at + 4, (crc32(body) ^ (corruptSums && tag === 'AUDP' ? 1 : 0)) >>> 0, true);
  });
  const sections = [...baseSections, ['SUMS', sums, 1 << 8]];
  const headerSize = 32;
  const tableEnd = headerSize + 16 * sections.length;
  const manifestAt = Math.ceil(tableEnd / 16) * 16;
  let cursor = Math.ceil((manifestAt + manifestBytes.length) / 16) * 16;
  const placed = sections.map(([tag, body, word]) => {
    const offset = cursor;
    cursor = Math.ceil((offset + body.length) / 16) * 16;
    return {tag, body, word, offset};
  });
  const total = Math.ceil(cursor / 4) * 4;
  const out = new Uint8Array(total);
  const v = new DataView(out.buffer);
  out.set(utf8.encode('XYMD'), 0);
  v.setUint16(4, format, true);
  v.setUint16(6, headerSize, true);
  v.setUint32(8, total, true);
  v.setUint32(12, 0, true);
  v.setUint16(16, placed.length, true);
  v.setUint16(18, 0, true);
  v.setUint32(20, manifestAt, true);
  v.setUint32(24, manifestBytes.length, true);
  v.setUint32(28, kindCode, true);
  placed.forEach((s, i) => {
    const row = headerSize + i * 16;
    for (let j = 0; j < 4; j++) out[row + j] = s.tag.charCodeAt(j);
    v.setUint32(row + 4, s.offset, true);
    v.setUint32(row + 8, s.body.length, true);
    v.setUint32(row + 12, s.word, true);
    out.set(s.body, s.offset);
  });
  out.set(manifestBytes, manifestAt);
  const wholeCrc = crc32(out);
  v.setUint32(12, wholeCrc, true);
  const sha = await Core.sha256(out);
  return {
    bytes: out,
    pkg: {
      id, name, kind: 'synth', file: `${id}.xymod`,
      bytes: out.length, sha256: sha, crc32: wholeCrc.toString(16).padStart(8, '0'),
      format, interface: iface, imports: {'open-xy': iface}, needs,
      own_page: Boolean(display), has_gui_part: Boolean(display), has_l2: false,
      description: `Synth ${name}`,
      content: contEntries.map(([path, bytes]) => ({path, bytes: bytes.length})),
    },
  };
}
