// The hot_code capability's post-link step in the browser builder: the same step as sdk.py build's
// (tooling/hot_code.py, tooling/l1_decode.py), line for line, on the image patchFirmware assembles, so the
// site's OS file is sdk.py build's byte for byte (tests/test_browser_kit_export_hot_code.py). Every check
// of the Python step is here too and refuses the build the same way; see tooling/hot_code.py for what each proves.
// readLdr and header are core.mjs's, passed in (no import cycle).

const FORMAT = 'opxy-hot-code/1';
// The SDK edits a region may hold: a hook, and fixed bytes that are whole instructions (`limit`; `move`, an edit that
// moves a stock address an instruction names).
const EDIT_KINDS = ['hook', 'limit', 'move'];
const HOOK_FORMS = {'4,false': 'jumpl', '4,true': 'call', '8,false': 'jumpa', '8,true': 'calla'};

function require(ok, message) { if (!ok) throw new Error('hot_code: ' + message); }
// A refusal of the Drumline move that comes from what the module holds, not from the plan, the firmware or the SDK's
// edits (tooling/hot_code.py LeftOut): hotCodeStep then leaves the step out, as sdk.py build does.
class LeftOut extends Error {}
function leaveOut(message) { throw new LeftOut('hot_code: ' + message); }
const hex = v => '0x' + (v >>> 0).toString(16);
const h = v => { require(typeof v === 'string' && /^0x[0-9a-f]+$/i.test(v), 'invalid address ' + v); return parseInt(v, 16); };
const u16 = (bytes, at) => bytes[at] | bytes[at + 1] << 8;
const u32 = (bytes, at) => (bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | bytes[at + 3] << 24) >>> 0;
const equalBytes = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);
const le32 = (...values) => {
  const out = new Uint8Array(4 * values.length);
  values.forEach((v, i) => { for (let j = 0; j < 4; j++) out[4 * i + j] = (v >>> (8 * j)) & 0xff; });
  return out;
};
const le16 = (...values) => {
  const out = new Uint8Array(2 * values.length);
  values.forEach((v, i) => { out[2 * i] = v & 0xff; out[2 * i + 1] = (v >>> 8) & 0xff; });
  return out;
};
const toHex = bytes => Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('');
const range = (lo, hi, step = 1) => { const out = []; for (let i = lo; i < hi; i += step) out.push(i); return out; };

// SHA-256 of bytes, lowercase hex, synchronously (the step names regions by it; crypto.subtle is async).
const K256 = Uint32Array.from([
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
  0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
  0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
  0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
  0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
  0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2]);
export function sha256Sync(bytes) {
  const n = bytes.length, padded = new Uint8Array(Math.ceil((n + 9) / 64) * 64);
  padded.set(bytes); padded[n] = 0x80;
  const bits = n * 8, end = padded.length;
  for (let i = 0; i < 8; i++) padded[end - 1 - i] = Math.floor(bits / 2 ** (8 * i)) & 0xff;
  const H = Uint32Array.from([0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19]);
  const w = new Uint32Array(64), rot = (x, r) => (x >>> r) | (x << (32 - r));
  for (let at = 0; at < end; at += 64) {
    for (let i = 0; i < 16; i++) w[i] = (padded[at + 4 * i] << 24 | padded[at + 4 * i + 1] << 16 | padded[at + 4 * i + 2] << 8 | padded[at + 4 * i + 3]) >>> 0;
    for (let i = 16; i < 64; i++) {
      const s0 = rot(w[i - 15], 7) ^ rot(w[i - 15], 18) ^ (w[i - 15] >>> 3), s1 = rot(w[i - 2], 17) ^ rot(w[i - 2], 19) ^ (w[i - 2] >>> 10);
      w[i] = (w[i - 16] + s0 + w[i - 7] + s1) >>> 0;
    }
    let [a, b, c, d, e, f, g, hh] = H;
    for (let i = 0; i < 64; i++) {
      const t1 = (hh + (rot(e, 6) ^ rot(e, 11) ^ rot(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i]) >>> 0;
      const t2 = ((rot(a, 2) ^ rot(a, 13) ^ rot(a, 22)) + ((a & b) ^ (a & c) ^ (b & c))) >>> 0;
      hh = g; g = f; f = e; e = (d + t1) >>> 0; d = c; c = b; b = a; a = (t1 + t2) >>> 0;
    }
    [a, b, c, d, e, f, g, hh].forEach((v, i) => { H[i] = (H[i] + v) >>> 0; });
  }
  return Array.from(H, v => v.toString(16).padStart(8, '0')).join('');
}

// ---------------------------------------------------------------- loaded memory (l1_decode.View)
export class View {
  constructor(data, readLdr) {
    this.raw = data;
    this.blocks = readLdr(data);
    this.recs = this.blocks.filter(b => b.count);
  }
  byte(a) {
    for (let i = this.recs.length - 1; i >= 0; i--) {
      const b = this.recs[i];
      if (b.target <= a && a < b.target + b.count)
        return b.fill ? (b.argument >>> (8 * ((a - b.target) % 4))) & 0xff : this.raw[b.offset + 16 + a - b.target];
    }
    return null;
  }
  read(a, n) {
    for (let i = this.recs.length - 1; i >= 0; i--) {
      const b = this.recs[i], t = b.target, c = b.count;
      if (t < a + n && a < t + c) {
        if (t <= a && a + n <= t + c && !b.fill) return this.raw.subarray(b.offset + 16 + a - t, b.offset + 16 + a - t + n);
        break;
      }
    }
    const out = new Uint8Array(n);
    for (let i = 0; i < n; i++) {
      const v = this.byte(a + i);
      require(v !== null, 'address ' + hex(a) + ' not loaded');
      out[i] = v;
    }
    return out;
  }
  stored() { return this.recs.filter(b => !b.fill).map(b => [b.target, this.raw.subarray(b.offset + 16, b.offset + 16 + b.count)]); }
  pieces(address, size) {
    const out = [], end = address + size;
    this.blocks.forEach((b, index) => {
      const lo = Math.max(address, b.target), hi = Math.min(end, b.target + b.count);
      if (lo >= hi) return;
      if (b.fill) { require(!out.length, 'a fill record after a stored one overwrites ' + hex(lo)); return; }
      const later = this.blocks.slice(index + 1).filter(c => c.target < hi && lo < c.target + c.count);
      require(!later.length, 'a later record overwrites ' + hex(lo));
      out.push([b.offset + 16 + lo - b.target, lo, hi - lo]);
    });
    out.sort((x, y) => x[1] - y[1]);
    let cursor = address;
    for (const [, lo, n] of out) { require(lo === cursor, 'range ' + hex(address) + ' not loaded contiguously'); cursor += n; }
    require(cursor === end, 'range ' + hex(address) + '..' + hex(end) + ' not fully loaded');
    return out;
  }
}

// ---------------------------------------------------------------- decoder
export function sext(v, bits) {
  v = v % 2 ** bits; if (v < 0) v += 2 ** bits;
  return v >= 2 ** (bits - 1) ? v - 2 ** bits : v;
}
function length(h0) {
  if ((h0 & 0xf800) === 0xd800 || (h0 & 0xf800) === 0xc800) return 8;
  if ((h0 & 0xc000) === 0xc000) return 4;
  return 2;
}
function loopBounds(pc, h0, h1) {
  const rop = (h0 >> 5) & 3, z = (h1 >> 10) & 3, bottom = pc + 2 * (h1 & 0x3ff);
  if (rop === 2) return [pc + 4, bottom];
  if (z === 0) return [pc + 2 * (h0 & 0xf), bottom];
  if ((rop === 1 || rop === 3) && (z === 1 || z === 2)) return [pc + 4, bottom];
  return null;
}
function kind(pc, hws) {
  const h0 = hws[0], n = length(h0);
  if (n === 2) {
    if (h0 === 0x0010) return ['rts', null, null];
    if (h0 >= 0x0011 && h0 <= 0x0014) return ['ret_other', null, null];
    if (h0 === 0x0020 || h0 === 0x0025 || (h0 >= 0x0090 && h0 <= 0x00af)) return ['excpt', null, null];
    if (h0 >= 0x0050 && h0 <= 0x0057) return ['jump_ind', null, null];
    if (h0 >= 0x0060 && h0 <= 0x0067) return ['call_ind', null, null];
    if ((h0 >= 0x0070 && h0 <= 0x0077) || (h0 >= 0x0080 && h0 <= 0x0087)) return ['pcrel_ind', null, null];
    if (h0 >= 0x1000 && h0 <= 0x1fff) return ['brcc', pc + 2 * sext(h0 & 0x3ff, 10), null];
    if (h0 >= 0x2000 && h0 <= 0x2fff) return ['jumps', pc + 2 * sext(h0 & 0xfff, 12), null];
    if (h0 >= 0x3000 && h0 <= 0x3fff) {
      const gd = (h0 >> 9) & 7, gs = (h0 >> 6) & 7, d = (h0 >> 3) & 7, s = h0 & 7;
      if (gd === 6 && [1, 2, 4, 5].includes(d)) return ['loopreg_write', null, null];
      if (gs === 4 && s === 7) return ['rets_read', null, null];
      if (gs === 7 && s >= 3) return ['retx_read', null, null];
      if (gd === 7 || (gd === 4 && d === 7)) return ['sysreg_write', null, null];
    }
    if ((h0 & 0xff00) === 0xf800 || (h0 & 0xff00) === 0xf900) return ['pseudo', null, null];
    return [null, null, null];
  }
  if (n === 4) {
    const h1 = hws[1];
    if (h0 >= 0xe080 && h0 <= 0xe0ff) {
      const bounds = loopBounds(pc, h0, h1);
      return bounds ? ['lsetup', ...bounds] : ['unknown32', null, null];
    }
    if (h0 >= 0xe000 && h0 <= 0xe07f) return ['unknown32', null, null];
    if ((h0 & 0xff00) === 0xe200) return ['jumpl', pc + 2 * sext((h0 & 0xff) * 65536 + h1, 24), null];
    if ((h0 & 0xff00) === 0xe300) return ['call', pc + 2 * sext((h0 & 0xff) * 65536 + h1, 24), null];
    if ((h0 & 0xff00) === 0xe100) return ['ldimm', null, null];
    if ((h0 & 0xf000) === 0xf000) return ['pseudo', null, null];
    if (h0 >= 0xd000 && h0 <= 0xd7ff) return ['bfp32', null, null];
    return [null, null, null];
  }
  if ((h0 & 0xf800) === 0xc800) return [null, null, null];
  if (h0 === 0xdc00 && hws[3] === 0) return ['jumpa', hws[1] * 65536 + hws[2], null];
  if (h0 === 0xde00 && hws[3] === 0) return ['calla', hws[1] * 65536 + hws[2], null];
  if (h0 >> 8 === 0xd8 || h0 >> 8 === 0xda) return ['imm64', hws[1] * 65536 + hws[2], null];
  return ['unknown64', null, null];
}
// [length, class, a, b, halfwords]
export function decode(read, pc) {
  const bytes = read(pc, 8), hws = [0, 1, 2, 3].map(i => u16(bytes, 2 * i));
  const [k, a, b] = kind(pc, hws);
  return [length(hws[0]), k, a, b, hws];
}
export function encPcrel24(op, pc, target) {
  const delta = target - pc, d = delta / 2;
  require(delta % 2 === 0 && d >= -(2 ** 23) && d < 2 ** 23, 'pcrel24 out of range at ' + hex(pc));
  const v = d < 0 ? d + 2 ** 24 : d;
  return le16(op | Math.floor(v / 65536) & 0xff, v & 0xffff);
}
export function encJumps(pc, target) {
  const delta = target - pc, d = delta / 2;
  require(delta % 2 === 0 && d >= -2048 && d < 2048, 'JUMP.S out of range at ' + hex(pc));
  return le16(0x2000 | (d & 0xfff));
}
export function encAbs(op, target) { return le16(op, Math.floor(target / 65536), target & 0xffff, 0); }
export function jumpAbsolute(target) { return encAbs(0xdc00, target); }

// ---------------------------------------------------------------- regions
const STOPS = ['rts', 'ret_other', 'jump_ind', 'jumpa', 'pcrel_ind'];
const UNSAFE = ['ret_other', 'pcrel_ind', 'loopreg_write', 'rets_read', 'retx_read', 'excpt', 'unknown64',
  'unknown32', 'pseudo', 'bfp32', 'sysreg_write'];

export function region(read, entry, end) {
  const ins = new Map(), out = [], errors = [], work = [entry];
  while (work.length) {
    let pc = work.pop();
    while (!ins.has(pc)) {
      if (!(entry <= pc && pc < end)) { errors.push('flow leaves the region at ' + hex(pc)); break; }
      const d = decode(read, pc), [n, k, a, b] = d;
      if (pc + n > end) errors.push('instruction at ' + hex(pc) + ' crosses the region end');
      ins.set(pc, d);
      if (UNSAFE.includes(k)) errors.push(k + ' at ' + hex(pc));
      if (k === 'brcc') {
        if (entry <= a && a < end) work.push(a);
        else errors.push('conditional branch leaves the region at ' + hex(pc));
      } else if (k === 'lsetup') {
        if (!(entry <= a && a < end && entry <= b && b < end)) errors.push('hardware loop outside the region at ' + hex(pc));
      } else if (k === 'jumps' || k === 'jumpl') {
        if (entry <= a && a < end) { pc = a; continue; }
        out.push([pc, k, a]); break;
      } else if (['call', 'calla', 'call_ind', 'jumpa', 'jump_ind'].includes(k)) {
        out.push([pc, k, a]);
      }
      if (STOPS.includes(k)) break;
      pc += n;
    }
  }
  for (const [pc, [, k, a]] of ins) if (k === 'imm64' && entry <= a && a < end)
    errors.push('absolute address ' + hex(a) + ' into the region at ' + hex(pc));
  const highs = new Map(), lows = new Map();
  for (const [, [, k, , , hws]] of ins) if (k === 'ldimm') {
    const reg = hws[0] & 0x1f;
    const into = (hws[0] & 0xe0) === 0x40 ? highs : !(hws[0] & 0x40) ? lows : null;
    if (into) { if (!into.has(reg)) into.set(reg, new Set()); into.get(reg).add(hws[1]); }
  }
  for (const [reg, hs] of highs) for (const hi of hs) for (const lo of lows.get(reg) ?? []) {
    const v = hi * 65536 + lo;
    if (entry <= v && v < end) errors.push('half-immediate address ' + hex(v) + ' into the region (register ' + reg + ')');
  }
  return {ins, out, errors};
}

export function branchTargets(info) {
  const t = new Set();
  for (const [, [, k, a, b]] of info.ins) {
    if (['brcc', 'jumps', 'jumpl', 'call', 'jumpa', 'calla'].includes(k)) t.add(a);
    else if (k === 'lsetup') { t.add(a); t.add(b); t.add(info.ins.has(b) ? b + info.ins.get(b)[0] : b); }
  }
  return t;
}

// ---------------------------------------------------------------- reference scan
export function references(view, targets, codeRanges) {
  const hits = [];
  let loT = Infinity, hiT = -Infinity;
  for (const v of targets) { if (v < loT) loT = v; if (v > hiT) hiT = v; }
  for (const [t, d] of view.stored()) {
    const n = Math.floor(d.length / 2), hw = new Uint16Array(n);
    for (let k = 0; k < n; k++) hw[k] = d[2 * k] | d[2 * k + 1] << 8;
    const code = codeRanges.some(([lo, hi]) => lo < t + d.length && t < hi);
    for (let i = ((-t % 4) + 4) % 4; i < d.length - 3; i += 4) {
      const v = u32(d, i);
      if (loT <= v && v <= hiT && targets.has(v)) hits.push(['word', t + i, v]);
    }
    for (let k = 0; k < n; k++) {
      const a = t + 2 * k, h0 = hw[k];
      if (k + 2 < n && [0xd8, 0xda, 0xdc, 0xde].includes(h0 >> 8)) {
        const v = hw[k + 1] * 65536 + hw[k + 2];
        if (targets.has(v)) hits.push(['imm64', a, v]);
      }
      if (k + 1 < n && (h0 & 0xfe00) === 0xe200) {
        const v = a + 2 * sext((h0 & 0xff) * 65536 + hw[k + 1], 24);
        if (targets.has(v)) hits.push(['pcrel24', a, v]);
      }
      if (k + 1 < n && (h0 & 0xffe0) === 0xe140 && hw[k + 1] * 65536 + 0xffff >= loT && hw[k + 1] * 65536 <= hiT) {
        const reg = h0 & 0x1f;
        for (let j = Math.max(0, k - 32); j < Math.min(n - 1, k + 32); j++) {
          if ((hw[j] & 0xff00) === 0xe100 && !(hw[j] & 0x40) && (hw[j] & 0x1f) === reg) {
            const v = hw[k + 1] * 65536 + hw[j + 1];
            if (targets.has(v)) hits.push(['ldimm', a, v]);
          }
        }
      }
      if (code) {
        if (h0 >= 0x1000 && h0 < 0x3000) {
          const v = a + 2 * (h0 < 0x2000 ? sext(h0 & 0x3ff, 10) : sext(h0 & 0xfff, 12));
          if (targets.has(v)) hits.push(['short', a, v]);
        }
        if (k + 1 < n && h0 >= 0xe080 && h0 <= 0xe0ff) {
          for (const v of [a + 2 * (h0 & 0xf), a + 4, a + 2 * (hw[k + 1] & 0x3ff)])
            if (targets.has(v)) hits.push(['lsetup', a, v]);
        }
      }
    }
  }
  return hits;
}

export function walk(read, start, span = 0x4000) {
  const seen = new Map(), work = [start];
  while (work.length) {
    let pc = work.pop();
    while (!seen.has(pc) && Math.abs(pc - start) < span) {
      const [n, k, a] = decode(read, pc);
      seen.set(pc, n);
      if (k === 'brcc' && Math.abs(a - start) < span) work.push(a);
      if ((k === 'jumps' || k === 'jumpl') && Math.abs(a - start) < span) { pc = a; continue; }
      if (STOPS.includes(k) || k === 'jumps' || k === 'jumpl') break;
      pc += n;
    }
  }
  return seen;
}

export function constants(read, start, span = 0x4000) {
  const highs = [], lows = [], out = new Set();
  for (const pc of walk(read, start, span).keys()) {
    const [, k, a, , hws] = decode(read, pc);
    if (k === 'ldimm') {
      if ((hws[0] & 0xe0) === 0x40) highs.push([pc, hws[0] & 0x1f, hws[1]]);
      else if (!(hws[0] & 0x40)) lows.push([pc, hws[0] & 0x1f, hws[1]]);
    } else if (['imm64', 'jumpa', 'calla', 'jumpl', 'call', 'jumps'].includes(k) && a !== null) out.add(a);
  }
  // A half pairs only with one of the other kind that no load of the same half of that register overwrites
  // between them (tooling/l1_decode.py constants).
  const between = (loads, reg, a, b) => loads.some(([pc, r]) => r === reg && Math.min(a, b) < pc && pc < Math.max(a, b));
  for (const [ph, reg, hi] of highs) for (const [pl, r, lo] of lows)
    if (r === reg && Math.abs(pl - ph) <= 16 && !between(lows, reg, pl, ph) && !between(highs, reg, pl, ph))
      out.add(hi * 65536 + lo);
  return out;
}

export function operandHit(read, at, witness) {
  const seen = walk(read, witness);
  if (seen.has(at)) return false;
  for (const [pc, n] of seen) if (pc < at && at < pc + n) return true;
  return false;
}

function loadedMemory(view, lo, size) {
  const memory = new Uint8Array(size), loaded = new Uint8Array(size);
  for (const b of view.recs) {
    const a = Math.max(lo, b.target), c = Math.min(lo + size, b.target + b.count);
    if (a >= c) continue;
    if (b.fill) {
      for (let x = a; x < c; x++) memory[x - lo] = (b.argument >>> (8 * ((x - b.target) % 4))) & 0xff;
    } else memory.set(view.raw.subarray(b.offset + 16 + a - b.target, b.offset + 16 + c - b.target), a - lo);
    loaded.fill(1, a - lo, c - lo);
  }
  return [memory, loaded];
}

// (value << n) mod 2**32, for 0 < n < 32.
const shifted = (value, n) => (value << n) >>> 0;

function shiftBuilt([lo, hi]) {
  const out = new Set();
  for (let n = 1; n < 32; n++) {
    const width = 32 - n, step = 2 ** Math.min(width, 16);
    for (let t = Math.ceil(lo / 2 ** n) * 2 ** n; t < hi; t += 2 ** n) {
      const m = Math.floor(t / 2 ** n);
      for (let imm = m % step; imm < 0x10000; imm += step) {
        for (const [form, value] of [['Z', imm], ['X', imm & 0x8000 ? (imm | 0xffff0000) >>> 0 : imm]])
          if (shifted(value, n) === t) out.add(form + ':' + imm);
      }
    }
  }
  return out;
}

export function pageLowLoads(view, lo, hi, guarded) {
  const built = shiftBuilt(guarded);
  if (!built.size) return [];
  const imms = new Set([...built].map(x => Number(x.split(':')[1])));
  lo -= lo % 2;
  const size = hi + 2 - lo, [memory, loaded] = loadedMemory(view, lo, size), out = [];
  let at = memory.indexOf(0xe1, 1);
  while (at !== -1) {
    if (at % 2 && at + 3 <= size && !(memory[at - 1] & 0x40) && loaded.subarray(at - 1, at + 3).every(Boolean) && at - 1 < hi - lo) {
      const imm = memory[at + 1] | memory[at + 2] << 8, h0 = memory[at - 1];
      const forms = h0 & 0x80 ? ['Z'] : h0 & 0x20 ? ['X'] : ['Z', 'X'];
      const match = imms.has(imm) ? forms.filter(f => built.has(f + ':' + imm)) : [];
      if (match.length) {
        const value = match[0] === 'X' && imm & 0x8000 ? (imm | 0xffff0000) >>> 0 : imm;
        const into = range(1, 32).map(n => shifted(value, n)).filter(v => guarded[0] <= v && v < guarded[1]);
        out.push([lo + at - 1, h0 & 0x1f, into[0], h0 & 0x80 ? '(Z)' : h0 & 0x20 ? '(X)' : '.L']);
      }
    }
    at = memory.indexOf(0xe1, at + 1);
  }
  return out;
}

export function pageHighHalves(view, lo, hi, pages) {
  lo -= lo % 2;
  const size = hi + 2 - lo, [memory, loaded] = loadedMemory(view, lo, size), out = [];
  let at = memory.indexOf(0xe1, 1);
  while (at !== -1) {
    if (at % 2 && at + 3 <= size && (memory[at - 1] & 0xe0) === 0x40 && loaded.subarray(at - 1, at + 3).every(Boolean)) {
      const page = memory[at + 1] | memory[at + 2] << 8;
      if (pages.has(page) && at - 1 < hi - lo) out.push([lo + at - 1, memory[at - 1] & 0x1f, page]);
    }
    at = memory.indexOf(0xe1, at + 1);
  }
  return out;
}

// ---------------------------------------------------------------- the step (tooling/hot_code.py)
export class Facts {
  constructor(profile) {
    const f = profile.hot_code;
    require(f && typeof f === 'object', 'no firmware facts for OP-XY OS ' + profile.firmware_version);
    this.slot = f.slot.map(h);
    this.method_slot = h(f.method_slot); this.method_entry = h(f.method_entry);
    this.jump_table = h(f.jump_table);
    this.jump_entries = f.jump_entries.map(h);
    this.near_calls = new Map(Object.entries(f.near_calls).map(([k, v]) => [h(k), h(v)]));
    this.near_targets = f.near_targets.map(h);
    const calls = new Set(this.near_calls.values());
    require(calls.size === new Set(this.near_targets).size && this.near_targets.every(t => calls.has(t)), 'invalid near calls');
    this.stock_code = f.stock_code.map(r => r.map(h));
    require(!('l1_code' in f), 'the facts repeat l1_code');
    this.l1_code = profile.l1_code.map(h);
    require(this.l1_code[0] <= this.slot[0] && this.slot[0] < this.slot[1] && this.slot[1] <= this.l1_code[1], 'slot outside L1 code');
    this.group = f.group;
    this.pages = new Set(range(Math.floor(this.slot[0] / 65536), Math.floor((this.slot[1] - 1) / 65536) + 1));
    const base = profile.module_base;
    this.module = [base, base + profile.reserved_bytes - profile.table_bytes];
    this.reservation = [base, base + profile.reserved_bytes];
    this.scan_code = [...this.stock_code, this.l1_code, [base, base + profile.reserved_bytes]];
    this.home_bytes = (this.slot[1] - this.slot[0]) + 8 * this.near_targets.length;
  }
}

function callTarget(pc, data) {
  const high = u16(data, 0), low = u16(data, 2);
  require((high & 0xff00) === 0xe300, 'not a near call at ' + hex(pc));
  return pc + 2 * sext((high & 0xff) * 65536 + low, 24);
}

export function readPlan(plan, profile) {
  require(plan && typeof plan === 'object' && plan.format === FORMAT, 'not a hot-code plan (' + FORMAT + ')');
  require(plan.firmware === profile.id, 'a plan for ' + plan.firmware + ', not ' + profile.id);
  require(Object.keys(plan).every(k => ['format', 'firmware', 'note', 'regions', 'direct_calls'].includes(k)) &&
    Array.isArray(plan.regions) && plan.regions.length, 'a plan lists its regions');
  for (const r of plan.regions) {
    const keys = Object.keys(r ?? {});
    require(['entry', 'end', 'stock_sha256'].every(k => keys.includes(k)) &&
      keys.every(k => ['entry', 'end', 'subs', 'cls', 'stock_sha256', 'dismissed'].includes(k)), 'invalid region');
    for (const d of r.dismissed ?? []) {
      const dk = Object.keys(d ?? {});
      require(['at', 'value', 'witness'].every(k => dk.includes(k)) && dk.every(k => ['kind', 'at', 'value', 'witness'].includes(k)),
        'invalid dismissal in region ' + r.entry);
    }
  }
  for (const d of plan.direct_calls ?? []) {
    const keys = Object.keys(d ?? {});
    require(['caller', 'end'].every(k => keys.includes(k)) && keys.every(k => ['caller', 'end', 'what'].includes(k)), 'invalid direct call');
  }
  return plan;
}

function checkWitnesses(plan, called) {
  const entries = new Set(called);
  for (const r of plan.regions) for (const x of [r.entry, ...(r.subs ?? [])]) entries.add(h(x));
  for (const d of plan.direct_calls ?? []) entries.add(h(d.caller));
  for (const r of plan.regions) for (const d of r.dismissed ?? []) {
    require((d.kind ?? 'short') === 'short', 'region ' + r.entry + ': a plan dismisses short branches only');
    require(entries.has(h(d.witness)), 'region ' + r.entry + ': witness ' + d.witness + ' is not vouched for');
  }
}

function stockCalls(stock, plan) {
  const called = new Set();
  for (const r of plan.regions)
    for (const [, k, a] of region(stock.read.bind(stock), h(r.entry), h(r.end)).out) if (k === 'call' || k === 'calla') called.add(a);
  return called;
}

function pin(plan, view, stock, facts, patches, symbols, sha) {
  plan = structuredClone(plan);
  checkWitnesses(plan, stockCalls(stock, plan));
  const spans = plan.regions.map(r => [h(r.entry), h(r.end)]);
  const sites = patches.map(p => [h(p.address), p]);
  const vread = view.read.bind(view), sread = stock.read.bind(stock);
  const report = [];
  for (const reg of plan.regions) {
    const e = h(reg.entry), end = h(reg.end), sb = stock.read(e, end - e), nb = view.read(e, end - e).slice();
    require(sha(sb) === reg.stock_sha256, 'region ' + hex(e) + ': stock does not hold the plan\'s bytes');
    const diff = range(0, sb.length).filter(i => sb[i] !== nb[i]).map(i => e + i);
    const info = region(vread, e, end);
    const absorbed = [], covered = new Set();
    for (const at of diff) {
      if (covered.has(at)) continue;
      const hit = sites.filter(([pa, p]) => pa <= at && at < pa + p.length);
      require(hit.length === 1, 'region ' + hex(e) + ': byte ' + hex(at) + ' changed outside any SDK edit');
      const [pa, p] = hit[0];
      require(EDIT_KINDS.includes(p.kind) && p.after !== p.before && !('choices' in p),
        'region ' + hex(e) + ': edit ' + (p.name ?? hex(pa)) + ' is a ' + p.kind + ' edit');
      require(e <= pa && pa + p.length <= end && toHex(nb.subarray(pa - e, pa - e + p.length)) === p.after,
        'region ' + hex(e) + ': edit at ' + hex(pa) + ' does not explain the bytes');
      let extra = {};
      if (p.kind === 'hook') {
        const want = HOOK_FORMS[p.length + ',' + p.call];
        require(want !== undefined, 'region ' + hex(e) + ': hook at ' + hex(pa) + ' has an unsupported footprint');
        const i = info.ins.get(pa);
        require(i && i[0] === p.length && i[1] === want, 'region ' + hex(e) + ': hook at ' + hex(pa) + ' is not one ' + want + ' instruction');
        const target = i[2];
        require(symbols.has(p.symbol) && target === symbols.get(p.symbol), 'region ' + hex(e) + ': hook at ' + hex(pa) + ' does not go to ' + p.symbol);
        require(!spans.some(([s, n]) => s <= target && target < n), 'region ' + hex(e) + ': hook at ' + hex(pa) + ' goes into a region');
        extra = {symbol: p.symbol, target: hex(target)};
        if (want === 'jumpl' || want === 'jumpa')
          extra.resumes = checkResumes(view, info, e, end, pa, target, reg, region(sread, e, end),
            sites.filter(([qa]) => e <= qa && qa < end).map(([qa, q]) => [qa, q.length]));
      } else {
        let q = pa;
        while (q < pa + p.length && info.ins.has(q)) q += info.ins.get(q)[0];
        require(q === pa + p.length, 'region ' + hex(e) + ': edit at ' + hex(pa) + ' is not whole instructions of the region');
      }
      for (const s of [e, ...(reg.subs ?? []).map(h)])
        require(!(s < pa + p.length && pa < s + 8), 'region ' + hex(e) + ': edit at ' + hex(pa) + ' in an entry window');
      for (let x = pa; x < pa + p.length; x++) covered.add(x);
      absorbed.push({at: hex(pa), length: p.length, name: p.name ?? null, kind: p.kind, ...extra});
    }
    reg.sha256 = sha(nb);
    reg.absorbed = absorbed;
    report.push({entry: hex(e), changed_bytes: diff.length, edits: absorbed.length});
  }
  const windows = new Map();
  for (const reg of plan.regions) for (const s of [reg.entry, ...(reg.subs ?? [])]) windows.set(h(s), reg);
  const targets = new Set();
  for (const w of windows.keys()) for (const d of [2, 4, 6]) targets.add(w + d);
  const editSites = sites.filter(([, p]) => EDIT_KINDS.includes(p.kind));
  for (const [k, at, v] of references(view, targets, facts.stock_code)) {
    const w = Math.max(...[...windows.keys()].filter(x => x <= v && v < x + 8));
    const reg = windows.get(w);
    if ((reg.dismissed ?? []).some(d => h(d.at) === at)) continue;
    if (k !== 'short') continue;
    const site = editSites.filter(([pa, p]) => pa < at && at < pa + p.length).map(([pa]) => pa);
    if (site.length && operandHit(vread, at, site[0]))
      (reg.dismissed ??= []).push({kind: 'short', at: hex(at), value: hex(v), witness: hex(site[0])});
  }
  return [plan, report];
}

const loops = info => [...info.ins].filter(([, d]) => d[1] === 'lsetup').map(([, d]) => [d[2], d[3]]);

function resumePair(read, pc, hws, walked, landing) {
  const reg = 8 + (hws[0] & 7), loads = [];
  for (const back of [8, 4]) {
    if (walked !== null && !walked.has(pc - back) || landing.has(pc - back + 4)) return null;
    let d;
    try { d = decode(read, pc - back); } catch { return null; }
    const [n, k, , , hw] = d;
    if (n !== 4 || k !== 'ldimm' || (hw[0] & 0x1f) !== reg) return null;
    loads.push(hw);
  }
  const [, second] = loads;
  const hi = loads.filter(x => (x[0] & 0xe0) === 0x40), lo = loads.filter(x => !(x[0] & 0x40));
  if (hi.length !== 1 || lo.length !== 1 || (second === lo[0] && lo[0][0] & 0xe0)) return null;
  return hi[0][1] * 65536 + lo[0][1];
}

function checkResumes(view, info, entry, end, at, target, reg, stockInfo, edits) {
  const read = view.read.bind(view);
  const starts = new Set(info.ins.keys()), bodies = loops(info);
  if (stockInfo) {
    for (const pc of stockInfo.ins.keys()) if (!edits.some(([a, n]) => a <= pc && pc < a + n)) starts.add(pc);
    bodies.push(...loops(stockInfo));
  }
  require(!bodies.some(([t, b]) => t <= at && at <= b), 'region ' + hex(entry) + ': jump-form hook at ' + hex(at) + ' inside a hardware loop');
  const named = constants(read, target);
  const walked = walk(read, target), landing = new Set([...walked.keys()].map(pc => decode(read, pc)[2]));
  for (const pc of [...walked.keys()].sort((a, b) => a - b)) {
    const [, k, , , hws] = decode(read, pc);
    if (k !== 'jump_ind' && k !== 'pcrel_ind') continue;
    const v = resumePair(read, pc, hws, walked, landing);
    require(v !== null && k === 'jump_ind', 'region ' + hex(entry) + ': hook at ' + hex(at) + ' leaves at ' + hex(pc) +
      ' through an indirect jump whose resume is not an LDIMM pair of its register directly before it');
    named.add(v);
  }
  const resumes = [...named].filter(v => entry <= v && v < end).sort((a, b) => a - b);
  const windows = new Set([entry, ...(reg.subs ?? []).map(h)]);
  for (const v of resumes) {
    require(starts.has(v), 'region ' + hex(entry) + ': hook at ' + hex(at) + ' resumes mid-instruction at ' + hex(v));
    require(!bodies.some(([t, b]) => t <= v && v <= b), 'region ' + hex(entry) + ': hook at ' + hex(at) + ' resumes at ' + hex(v) + ' inside a hardware loop');
  }
  return resumes.map(v => ({at: hex(v), in_clone: windows.has(v)}));
}

function stockSelfNames(stockInfo) {
  const out = new Set();
  for (const e of stockInfo.errors)
    if (e.startsWith('absolute address ') || e.startsWith('half-immediate address '))
      out.add(parseInt(e.split('address ')[1].split(' ')[0], 16));
  return out;
}

// tooling/hot_code.py analyse: refuses any hit of the image-wide scan (scanWindows); place leaves such a region out.
function analyse(view, stock, regs, facts, sha) {
  const windows = checkRegions(view, stock, regs, facts, sha);
  const [dismissed, bad] = scanWindows(view, regs, windows, facts);
  require(!bad.length, 'references into entry windows: ' + JSON.stringify(bad.slice(0, 6).map(b => b.slice(0, 3))));
  return [windows, dismissed];
}

function checkRegions(view, stock, regs, facts, sha) {
  const vread = view.read.bind(view), sread = stock.read.bind(stock);
  const diff = new Set();
  for (const [lo, hi] of facts.stock_code) {
    const a = view.read(lo, hi - lo), b = stock.read(lo, hi - lo);
    for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) diff.add(lo + i);
  }
  const windows = new Map();
  for (const r of regs) {
    const data = view.read(r.entry, r.end - r.entry);
    require(sha(data) === r.sha256, 'region ' + hex(r.entry) + ': bytes differ from the plan');
    require(facts.stock_code.some(([lo, hi]) => lo <= r.entry && r.end <= hi), 'region ' + hex(r.entry) + ' not in stock code');
    const info = region(vread, r.entry, r.end);
    require(!info.errors.length, 'region ' + hex(r.entry) + ': ' + info.errors.slice(0, 3).join('; '));
    r.info = info;
    const stockInfo = region(sread, r.entry, r.end);
    r.cover = new Set();
    for (const d of [info, stockInfo]) for (const [pc, v] of d.ins) for (let i = 0; i < v[0]; i++) r.cover.add(pc + i);
    const bt = new Set([...branchTargets(info), ...branchTargets(stockInfo)]);
    const named = stockSelfNames(stockInfo);
    for (const s of [r.entry, ...r.subs]) {
      require(info.ins.has(s), 'entry ' + hex(s) + ' is not an instruction of its region');
      require(s + 8 <= r.end, 'entry ' + hex(s) + ': fewer than 8 bytes before the region end');
      require(![...bt].some(t => s < t && t < s + 8), 'entry ' + hex(s) + ': a branch in the region lands in its window');
      require(![...named].some(t => s < t && t < s + 8), 'entry ' + hex(s) + ': a constant in the region names an address in its window');
      require(!range(s, s + 8).some(a => diff.has(a)), 'entry ' + hex(s) + ': an SDK edit in its window');
      require(equalBytes(view.read(s, 8), stock.read(s, 8)), 'entry ' + hex(s) + ': window differs from stock');
      windows.set(s, r);
    }
  }
  const ws = [...windows.keys()].sort((a, b) => a - b);
  for (let i = 1; i < ws.length; i++) require(ws[i] - ws[i - 1] >= 8, 'entry windows ' + hex(ws[i - 1]) + ' and ' + hex(ws[i]) + ' overlap');
  const spans = regs.map(r => [r.entry, r.end]).sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  for (let i = 1; i < spans.length; i++) require(spans[i - 1][1] <= spans[i][0], 'regions ' + hex(spans[i - 1][0]) + ' and ' + hex(spans[i][0]) + ' overlap');
  return windows;
}

// tooling/hot_code.py scan_windows: [dismissed, bad], each bad hit [kind, at, value, region entry].
function scanWindows(view, regs, windows, facts) {
  const vread = view.read.bind(view);
  const targets = new Set();
  for (const s of windows.keys()) for (const d of [2, 4, 6]) targets.add(s + d);
  const all = new Set(targets);
  for (const r of regs) for (let a = r.entry; a < r.end; a += 2) all.add(a);
  const hits = targets.size ? references(view, all, facts.scan_code) : [];
  const bad = [], dismissed = [];
  for (const [k, at, v] of hits) {
    if (!targets.has(v)) {
      const r = regs.find(r => r.entry <= v && v < r.end);
      if (k === 'lsetup' && !r.cover.has(at)) bad.push(['loop into a region', hex(at), hex(v), r.entry]);
      continue;
    }
    const s = Math.max(...[...windows.keys()].filter(x => x <= v && v < x + 8));
    if (windows.get(s).cover.has(at) && k !== 'ldimm') continue;
    const w = (windows.get(s).dismissed ?? []).filter(x => h(x.at) === at && (x.kind ?? 'short') === k).map(x => h(x.witness));
    if (k === 'short' && w.length && operandHit(vread, at, w[0])) { dismissed.push({at: hex(at), value: hex(v), witness: hex(w[0])}); continue; }
    bad.push([k, hex(at), hex(v), windows.get(s).entry]);
  }
  return [dismissed, bad];
}

// tooling/hot_code.py leave_out: the regions this build copies, and each one something in the image could reach other
// than through its entry, left in DDR untouched with the hits that left it out.
function leaveRegionsOut(view, regs, windows, facts) {
  let [dismissed, bad] = scanWindows(view, regs, windows, facts);
  const out = new Set(bad.map(b => b[3]));
  const left = regs.filter(r => out.has(r.entry)).map(r => ({entry: hex(r.entry), end: hex(r.end),
    hits: bad.filter(b => b[3] === r.entry).map(b => b.slice(0, 3))}));
  regs = regs.filter(r => !out.has(r.entry));
  windows = new Map([...windows].filter(([, r]) => !out.has(r.entry)));
  dismissed = dismissed.filter(d => [...windows.keys()].some(s => s <= h(d.value) && h(d.value) < s + 8));
  return [regs, windows, dismissed, left];
}

// tooling/hot_code.py group_interior: the moved group's addresses inside one of its instructions, never at a start.
export function groupInterior(stock, facts) {
  const [lo, hi] = facts.slot, read = stock.read.bind(stock);
  const starts = new Map(), seen = new Set(), work = [facts.method_entry, ...facts.jump_entries];
  while (work.length) {
    const e = work.pop();
    if (seen.has(e) || !(lo <= e && e < hi)) continue;
    seen.add(e);
    for (const [pc, n] of walk(read, e)) starts.set(pc, n);
    for (const a of constants(read, e)) if (lo <= a && a < hi) work.push(a);
  }
  const inside = new Set();
  for (const [pc, n] of starts) for (let i = 1; i < n; i++) if (lo <= pc + i && pc + i < hi && !starts.has(pc + i)) inside.add(pc + i);
  return inside;
}

function layout(regs, windows, facts) {
  const [loSlot, hiSlot] = facts.slot, clone = new Map();
  let cursor = loSlot;
  for (const r of regs) {
    cursor = Math.ceil(cursor / 8) * 8;
    r.base = cursor;
    cursor += r.end - r.entry;
    r.local = [...new Set(r.info.out.filter(([, k]) => k === 'jumps').map(([, , t]) => t))].sort((a, b) => a - b);
    r.local_at = new Map();
    for (const t of r.local) { cursor = Math.ceil(cursor / 2) * 2; r.local_at.set(t, cursor); cursor += 8; }
  }
  for (const [s, r] of windows) clone.set(s, r.base + s - r.entry);
  const cloneOf = t => {
    if (t === null) return null;
    for (const r of regs)
      if (r.entry <= t && t < r.end && r.info.ins.has(t) && (t === r.entry || r.subs.includes(t))) return r.base + t - r.entry;
    return null;
  };
  const poolTargets = new Set();
  for (const r of regs) for (const [, k, t] of r.info.out) if ((k === 'call' || k === 'jumpl') && cloneOf(t) === null) poolTargets.add(t);
  cursor = Math.ceil(cursor / 8) * 8;
  const pool = new Map();
  for (const t of [...poolTargets].sort((a, b) => a - b)) { pool.set(t, cursor); cursor += 8; }
  require(cursor <= hiSlot, 'the plan needs ' + (cursor - loSlot) + ' bytes; the slot has ' + (hiSlot - loSlot));
  const slot = new Uint8Array(hiSlot - loSlot), fixups = [];
  for (const r of regs) {
    const code = r.data.slice();
    for (const [pc, k, t] of r.info.out) {
      const newPc = r.base + pc - r.entry, off = pc - r.entry, c = cloneOf(t);
      let dest;
      if (k === 'call' || k === 'jumpl') {
        dest = c !== null ? c : pool.get(t);
        code.set(encPcrel24(k === 'call' ? 0xe300 : 0xe200, newPc, dest), off);
      } else if (k === 'jumps') {
        dest = c !== null && c - newPc >= -4096 && c - newPc < 4096 ? c : r.local_at.get(t);
        code.set(encJumps(newPc, dest), off);
      } else if ((k === 'calla' || k === 'jumpa') && c !== null) {
        dest = c;
        code.set(encAbs(k === 'calla' ? 0xde00 : 0xdc00, dest), off);
      } else continue;
      fixups.push({at: hex(newPc), kind: k, target: hex(t), via: hex(dest)});
    }
    slot.set(code, r.base - loSlot);
    for (const [t, at] of r.local_at) slot.set(jumpAbsolute(t), at - loSlot);
  }
  for (const [t, at] of pool) slot.set(jumpAbsolute(t), at - loSlot);
  return [slot, clone, fixups, pool, cursor - loSlot];
}

// Where the moved group goes (tooling/hot_code.py home_address): the highest 32-byte-aligned `size` bytes below
// `reservedEnd` overlapping none of the `claims` ([[lo, hi]]: what other capabilities keep in the free tail at run
// time, kit.tailClaims), at or above `moduleEnd`.
export function homeAddress(reservedEnd, moduleEnd, size, claims = []) {
  let top = reservedEnd, home;
  for (;;) {
    home = Math.floor((top - size) / 32) * 32;
    const hit = claims.filter(([lo, hi]) => lo < home + size && home < hi).map(([lo]) => lo);
    if (!hit.length) break;
    top = Math.min(...hit);
  }
  require(home >= moduleEnd, 'no room for Drumline after the module (' + hex(moduleEnd) + ' > ' + hex(home) + ')');
  return home;
}

// True when `at` starts a 64-bit immediate load (`Rn = imm32`) of a module function: decoding from the function `at`
// lies in (the nearest of `functions` at or below it) reaches it as an instruction (tooling/hot_code.py module_load).
// A pattern in data, in another instruction's operand or past what decodes is not one.
export function moduleLoad(view, at, functions, module = null) {
  if (module && !(module[0] <= at && at < module[1])) return false;
  let start = -Infinity;
  for (const f of functions) if (f <= at && f > start) start = f;
  if (start === -Infinity) return false;
  const read = view.read.bind(view);
  try {
    return decode(read, at)[1] === 'imm64' && walk(read, start).has(at);
  } catch {
    return false;
  }
}

export function place(raw, stockRaw, symbols, functions, plan, facts, edits, {readLdr, header}, sha, claims) {
  const [loSlot, hiSlot] = facts.slot;
  const view = new View(raw, readLdr), stock = new View(stockRaw, readLdr), vread = view.read.bind(view);
  let regs = plan.regions.map(r => ({entry: h(r.entry), end: h(r.end), subs: (r.subs ?? []).map(h), sha256: r.sha256,
    dismissed: r.dismissed ?? []}));

  // 1. What this step replaces holds stock's bytes.
  const l1Stock = stock.read(loSlot, hiSlot - loSlot).slice();
  require(equalBytes(view.read(loSlot, hiSlot - loSlot), l1Stock), 'the L1 slot differs from stock');
  require(u32(view.read(facts.method_slot, 4), 0) === facts.method_entry, 'Drumline method slot differs from stock');
  const count = facts.jump_entries.length, table = view.read(facts.jump_table, 4 * count);
  require(facts.jump_entries.every((v, i) => u32(table, 4 * i) === v), 'Drumline jump table differs from stock');
  for (const [pc, target] of facts.near_calls)
    require(callTarget(pc, l1Stock.subarray(pc - loSlot, pc - loSlot + 4)) === target, 'near call ' + hex(pc) + ' differs');
  const WHOLE = 'so the address it makes cannot be read. Load a stock L1 address whole: Stock.hpp ' +
    'stock_whole<Function, address>() in C++, Pn = imm32 in assembly';
  for (const [at, , page] of pageHighHalves(view, facts.reservation[0], facts.reservation[1], facts.pages))
    leaveOut('possible reference into Drumline: the module loads the high half ' + hex(page) +
      ' of the moved group\'s L1 page at ' + hex(at) + ', ' + WHOLE);
  for (const [at, , value] of pageLowLoads(view, facts.reservation[0], facts.reservation[1], facts.slot))
    leaveOut('possible reference into Drumline: the module loads an immediate at ' + hex(at) + ' that shifted left makes ' +
      hex(value) + ' inside the moved group, ' + WHOLE);
  const refs = references(view, new Set(range(loSlot, hiSlot)),
    [[facts.l1_code[0], loSlot], [hiSlot, facts.l1_code[1]], ...facts.stock_code, facts.module]);
  const allowed = new Set([facts.method_slot, ...range(0, count).map(i => facts.jump_table + 4 * i)]);
  // And the module's own whole loads of the group's render (the method slot's entry): SDK code's stock_whole of it
  // (Drumline.cpp), each pointed at the render's new place below.
  const loads = [...new Set(refs.filter(([k, at, v]) => k === 'imm64' && v === facts.method_entry &&
    moduleLoad(view, at, functions, facts.module)).map(([, at]) => at))].sort((a, b) => a - b);
  for (const at of loads) allowed.add(at);
  const stray = refs.filter(([, at]) => !(loSlot <= at && at < hiSlot) && !allowed.has(at));
  const editOperand = at => edits.some(pa => pa < at && at < pa + 8 && at < pa + decode(vread, pa)[0]);
  // A value inside one of the group's instructions names nothing that runs (groupInterior).
  const interior = groupInterior(stock, facts);
  for (const [k, at, v] of stray) {
    if (interior.has(v)) continue;
    if (k === 'short') {
      if (!(facts.l1_code[0] <= at && at < facts.l1_code[1] && equalBytes(view.read(at - at % 2, 2), stock.read(at - at % 2, 2)) ||
        editOperand(at))) leaveOut('short branch pattern into Drumline at ' + hex(at));
    } else leaveOut('reference into Drumline: ' + k + ' ' + hex(at) + ' ' + hex(v));
  }

  // 2. The home for Drumline: a new loader record in the module reservation's free tail.
  const moduleEnd = symbols.get('__extensions_module_end'), reservedEnd = symbols.get('__extensions_reserved_end');
  require(reservedEnd === facts.module[1], 'module reservation differs from the linker script');
  const home = homeAddress(reservedEnd, moduleEnd, facts.home_bytes, claims);
  require(!view.blocks.some(b => b.target < home + facts.home_bytes && home < b.target + b.count && !b.fill),
    'the home range is already loaded by a stored record');
  for (const b of view.blocks)
    if (b.fill && b.count && b.target < home + facts.home_bytes && home < b.target + b.count)
      require(b.target <= facts.module[0] && facts.module[1] <= b.target + b.count && b.argument === 0,
        'a fill record at ' + hex(b.target) + ' overlaps the home');
  const bridge = new Map(facts.near_targets.map((t, i) => [t, home + (hiSlot - loSlot) + 8 * i]));
  const moved = new Uint8Array(facts.home_bytes);
  moved.set(l1Stock);
  for (const [pc, target] of facts.near_calls) {
    const newPc = home + pc - loSlot;
    moved.set(encPcrel24(0xe300, newPc, bridge.get(target)), pc - loSlot);
    require(callTarget(newPc, moved.subarray(pc - loSlot, pc - loSlot + 4)) === bridge.get(target), 'call encoding');
  }
  facts.near_targets.forEach((t, i) => moved.set(jumpAbsolute(t), (hiSlot - loSlot) + 8 * i));

  // 3. The regions: static checks, then clones and bridges in the slot; a region the image-wide scan finds reachable
  // other than through its entry is left out of this build, never copied (tooling/hot_code.py leave_out).
  const [placedRegs, windows, dismissed, left] = leaveRegionsOut(view, regs, checkRegions(view, stock, regs, facts, sha), facts);
  regs = placedRegs;
  for (const r of regs) r.data = view.read(r.entry, r.end - r.entry).slice();
  const [slot, clone, fixups, pool, used] = layout(regs, windows, facts);

  // 3b. Direct calls from stock L1 functions outside the slot to the clones.
  const direct = [];
  for (const dc of plan.direct_calls ?? []) {
    const lo = h(dc.caller), hi = h(dc.end);
    require(facts.l1_code[0] <= lo && lo < hi && hi <= facts.l1_code[1] && (hi <= loSlot || hiSlot <= lo),
      'direct-call caller ' + hex(lo) + '..' + hex(hi) + ' is not stock L1 code outside the slot');
    const info = region(vread, lo, hi);
    require(!info.errors.length, 'direct-call caller ' + hex(lo) + ': ' + info.errors.slice(0, 3).join('; '));
    for (const [pc, k, t] of info.out) {
      if ((k !== 'calla' && k !== 'jumpa') || !clone.has(t)) continue;
      require(info.ins.has(pc) && info.ins.get(pc)[0] === 8, 'direct call ' + hex(pc) + ' is not a decoded 8-byte instruction');
      require(equalBytes(view.read(pc, 8), stock.read(pc, 8)), 'direct call ' + hex(pc) + ': bytes differ from stock');
      require(equalBytes(view.read(pc, 8), encAbs(k === 'calla' ? 0xde00 : 0xdc00, t)), 'direct call ' + hex(pc) + ': unexpected encoding');
      direct.push({at: pc, kind: k, target: t, via: clone.get(t), caller: lo});
    }
  }

  // 4. Write. Stored-record bytes in place; then the new record before FINAL, and FIRST's length.
  let image = raw.slice();
  const put = (address, payload) => {
    for (const [o, lo, n] of view.pieces(address, payload.length)) image.set(payload.subarray(lo - address, lo - address + n), o);
  };
  put(loSlot, slot);
  for (const d of direct) put(d.at, encAbs(d.kind === 'calla' ? 0xde00 : 0xdc00, d.via));
  for (const [s, c] of clone) put(s, jumpAbsolute(c));
  put(facts.method_slot, le32(home + facts.method_entry - loSlot));
  const render = home + facts.method_entry - loSlot;
  for (const at of loads) put(at + 2, le16(render >>> 16, render & 0xffff));
  put(facts.jump_table, le32(...facts.jump_entries.map(e => home + e - loSlot)));
  const first = view.blocks[0], final = view.blocks.at(-1);
  require((first.code & 0xffff) === 0x5004 && (final.code & 0xffff) === 0x8004 && final.count === 0, 'FIRST/FINAL');
  const at = final.offset, joined = new Uint8Array(image.length + 16 + moved.length);
  joined.set(image.subarray(0, at)); joined.set(header(4, home, moved.length, 0), at); joined.set(moved, at + 16);
  joined.set(image.subarray(at), at + 16 + moved.length);
  joined.set(header(0x5004, first.target, 0, joined.length - 16), 0);
  image = joined;
  require(readLdr(image).length === view.blocks.length + 1, 'loader record count');
  const report = {format: 'opxy-hot-code-report/1', slot: [hex(loSlot), hex(hiSlot)], slot_used: used, slot_free: (hiSlot - loSlot) - used,
    drumline: {group: facts.group, moved_to: hex(home), bytes: facts.home_bytes, record: 'new loader record before FINAL',
      module_end: hex(moduleEnd), reserved_end: hex(reservedEnd), method_slot: hex(facts.method_slot),
      jump_table: hex(facts.jump_table), near_calls: [...facts.near_calls.keys()].map(hex), module_loads: loads.map(hex),
      scan_hits_ignored: stray.map(([k, a, v]) => [k, hex(a), hex(v)])},
    regions: regs.map(r => ({entry: hex(r.entry), end: hex(r.end), bytes: r.end - r.entry, clone: hex(r.base), subs: r.subs.map(hex),
      sha256: r.sha256, local_bridges: Object.fromEntries([...r.local_at].map(([t, v]) => [hex(t), hex(v)]))})),
    entry_jumps: Object.fromEntries([...clone].sort((a, b) => a[0] - b[0]).map(([s, c]) => [hex(s), hex(c)])),
    bridges: Object.fromEntries([...pool].sort((a, b) => a[0] - b[0]).map(([t, v]) => [hex(t), hex(v)])),
    fixups, dismissed_operand_patterns: dismissed, left_out: left,
    direct_calls: direct.map(d => ({at: hex(d.at), kind: d.kind, target: hex(d.target), via: hex(d.via), caller: hex(d.caller)})),
    direct_callers: plan.direct_calls ?? []};
  return [image, report];
}

export function verify(before, after, stockRaw, rep, facts, pinned, readLdr, claims = []) {
  const [loSlot, hiSlot] = facts.slot;
  const B = new View(before, readLdr), A = new View(after, readLdr), S = new View(stockRaw, readLdr);
  const bread = B.read.bind(B), aread = A.read.bind(A);
  const count = facts.jump_entries.length, bb = B.blocks, ab = A.blocks;
  require(ab.length === bb.length + 1, 'verify: record count');
  const key = b => [b.target, b.count, b.fill, b.argument, (b.code & 0xff00ffff) >>> 0].join(',');
  require(bb.slice(1, -1).every((b, i) => key(b) === key(ab[i + 1])) && bb.length - 2 === ab.length - 3 &&
    key(bb.at(-1)) === key(ab.at(-1)), 'verify: records changed');
  require(bb[0].target === ab[0].target && bb[0].count === ab[0].count && ab[0].argument === after.length - 16, 'verify: FIRST record');
  const home = h(rep.drumline.moved_to), added = ab.at(-2);
  require(added.target === home && added.count === facts.home_bytes && !added.fill, 'verify: home record');
  require(h(rep.drumline.module_end) <= home && home + facts.home_bytes <= facts.module[1], 'verify: home outside the free tail');
  for (const [lo, hi] of claims) require(!(lo < home + facts.home_bytes && home < hi), 'verify: home overlaps a claim at ' + hex(lo));
  const entryJumps = Object.keys(rep.entry_jumps).map(h), directs = rep.direct_calls.map(d => h(d.at));
  const loads = rep.drumline.module_loads.map(h);
  bb.slice(1, -1).forEach((b, i) => {
    if (b.fill) return;
    const c = ab[i + 1], x = before.subarray(b.offset + 16, b.offset + 16 + b.count), y = after.subarray(c.offset + 16, c.offset + 16 + c.count);
    for (let j = 0; j < x.length; j++) if (x[j] !== y[j]) {
      const addr = b.target + j;
      require(loSlot <= addr && addr < hiSlot || facts.method_slot <= addr && addr < facts.method_slot + 4 ||
        loads.some(m => m + 2 <= addr && addr < m + 6) ||
        facts.jump_table <= addr && addr < facts.jump_table + 4 * count ||
        entryJumps.some(s => s <= addr && addr < s + 8) || directs.some(d => d <= addr && addr < d + 8),
        'verify: byte changed outside the overlay at ' + hex(addr));
    }
  });
  const moved = A.read(home, hiSlot - loSlot), original = S.read(loSlot, hiSlot - loSlot);
  const diffs = new Set();
  for (const pc of facts.near_calls.keys()) for (let i = pc - loSlot; i < pc - loSlot + 4; i++) diffs.add(i);
  require(range(0, moved.length).every(i => diffs.has(i) || moved[i] === original[i]), 'verify: moved Drumline differs from stock');
  const jumps = new Map(facts.near_targets.map((t, i) => [t, home + (hiSlot - loSlot) + 8 * i]));
  for (const [pc, target] of facts.near_calls) {
    const newPc = home + pc - loSlot;
    require(callTarget(newPc, A.read(newPc, 4)) === jumps.get(target), 'verify: Drumline call at ' + hex(pc));
  }
  for (const [target, at] of jumps) require(equalBytes(A.read(at, 8), jumpAbsolute(target)), 'verify: Drumline jump back to ' + hex(target));
  require(u32(A.read(facts.method_slot, 4), 0) === home + facts.method_entry - loSlot, 'verify: method slot');
  // The module's whole loads of the render: each was one of stock's render in a module function, and is one of its
  // new place.
  for (const at of loads) {
    require(facts.module[0] <= at && at < facts.module[1], 'verify: module load ' + hex(at) + ' outside the module');
    const [n, k, a] = decode(bread, at);
    require(n === 8 && k === 'imm64' && a === facts.method_entry, 'verify: module load ' + hex(at) + ' was not of the render');
    const [n2, k2, a2] = decode(aread, at);
    require(n2 === 8 && k2 === 'imm64' && a2 === home + facts.method_entry - loSlot,
      'verify: module load ' + hex(at) + ' is not of the moved render');
  }
  const table = A.read(facts.jump_table, 4 * count);
  require(facts.jump_entries.every((e, i) => u32(table, 4 * i) === home + e - loSlot), 'verify: jump table');

  const regs = rep.regions, placed = [], cloneEntries = new Map();
  for (const r of regs) {
    const e = h(r.entry), end = h(r.end), base = h(r.clone);
    placed.push([base, base + end - e]);
    for (const v of Object.values(r.local_bridges)) placed.push([h(v), h(v) + 8]);
    for (const s of [e, ...r.subs.map(h)]) cloneEntries.set(base + s - e, s);
  }
  for (const v of Object.values(rep.bridges)) placed.push([h(v), h(v) + 8]);
  placed.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  require(placed.every(([lo, hi]) => loSlot <= lo && hi <= hiSlot), 'verify: something placed outside the slot');
  for (let i = 1; i < placed.length; i++) require(placed[i - 1][1] <= placed[i][0], 'verify: placed things overlap');
  const left = rep.left_out ?? [], leftEntries = new Set(left.map(r => r.entry));
  if (pinned) {
    const shape = rs => JSON.stringify(rs.map(r => [r.entry, r.end, [...(r.subs ?? [])].sort()]));
    require(JSON.stringify(left.map(r => [r.entry, r.end])) ===
      JSON.stringify(pinned.regions.filter(r => leftEntries.has(r.entry)).map(r => [r.entry, r.end])),
      'verify: the regions left out are not pinned plan regions');
    require(shape(regs) === shape(pinned.regions.filter(r => !leftEntries.has(r.entry))),
      'verify: the regions reported are not the pinned plan regions');
  }
  const slotAfter = A.read(loSlot, hiSlot - loSlot), usedBytes = new Uint8Array(hiSlot - loSlot);
  for (const [lo, hi] of placed) usedBytes.fill(1, lo - loSlot, hi - loSlot);
  require(slotAfter.every((v, i) => usedBytes[i] || v === 0), 'verify: bytes in the unused slot');
  const bridgeAt = new Map();
  for (const [lo, hi] of placed) if (hi - lo === 8) {
    const [, k, t] = decode(aread, lo);
    if (k === 'jumpa') bridgeAt.set(lo, t);
  }
  const fixed = new Set(rep.fixups.map(f => h(f.at)));
  let nfix = 0;
  for (const r of regs) {
    const e = h(r.entry), end = h(r.end), base = h(r.clone), size = end - e;
    const orig = B.read(e, size), cl = A.read(base, size);
    const infoO = region(bread, e, end), infoC = region(aread, base, base + size);
    require(!infoO.errors.length && !infoC.errors.length, 'verify: region ' + hex(e) + ' decode');
    const offsets = (info, at) => [...info.ins.keys()].map(p => p - at).sort((a, b) => a - b).join(',');
    require(offsets(infoO, e) === offsets(infoC, base), 'verify: clone ' + hex(e) + ' decodes differently');
    const mask = new Set();
    for (const [pc, k, t] of infoO.out) {
      const npc = base + pc - e, nk = infoC.ins.get(npc);
      if (k === 'call' || k === 'jumpl' || k === 'jumps') {
        const dest = nk[2];
        if (cloneEntries.has(dest)) require(cloneEntries.get(dest) === t, 'verify: transfer at ' + hex(npc) + ' reaches the wrong clone');
        else require(bridgeAt.get(dest) === t, 'verify: transfer at ' + hex(npc) + ': no bridge to ' + hex(t));
        for (let i = pc - e; i < pc - e + nk[0]; i++) mask.add(i);
        nfix += 1;
        require(fixed.has(npc), 'verify: unreported fix-up at ' + hex(npc));
      } else if (k === 'calla' || k === 'jumpa') {
        const dest = nk[2];
        if (dest !== t) {
          require(cloneEntries.has(dest) && cloneEntries.get(dest) === t, 'verify: absolute transfer at ' + hex(npc) + ' redirected wrongly');
          for (let i = pc - e; i < pc - e + 8; i++) mask.add(i);
          nfix += 1;
        }
      }
    }
    require(range(0, size).every(i => mask.has(i) || orig[i] === cl[i]), 'verify: clone ' + hex(e) + ' differs from its original');
    for (const s of [e, ...r.subs.map(h)]) {
      require(equalBytes(A.read(s, 8), jumpAbsolute(base + s - e)), 'verify: entry window ' + hex(s));
      require(equalBytes(B.read(s, 8), S.read(s, 8)), 'verify: entry window ' + hex(s) + ' was not stock');
    }
  }
  require(nfix === fixed.size, 'verify: fix-up count ' + nfix + ', report ' + fixed.size);
  // A region left out keeps its DDR original as the linked image holds it: no entry jump, no copy.
  for (const r of left) {
    const e = h(r.entry), end = h(r.end);
    require(equalBytes(A.read(e, end - e), B.read(e, end - e)), 'verify: region ' + hex(e) + ' is left out but changed');
    require(![...cloneEntries.values()].includes(e), 'verify: region ' + hex(e) + ' is left out but copied');
  }
  const origToClone = new Map([...cloneEntries].map(([c, s]) => [s, c]));
  const reported = new Map(rep.direct_calls.map(d => [h(d.at), d])), seen = new Set();
  for (const dc of rep.direct_callers) {
    const lo = h(dc.caller), hi = h(dc.end);
    require(facts.l1_code[0] <= lo && lo < hi && hi <= facts.l1_code[1] && (hi <= loSlot || hiSlot <= lo), 'verify: direct caller ' + hex(lo));
    const ib = region(bread, lo, hi), ia = region(aread, lo, hi);
    require(!ib.errors.length && !ia.errors.length, 'verify: direct caller ' + hex(lo) + ' decode');
    const starts = info => [...info.ins.keys()].sort((a, b) => a - b).join(',');
    require(starts(ib) === starts(ia), 'verify: direct caller ' + hex(lo) + ' decodes differently after');
    for (const [pc, k, t] of ib.out) {
      if ((k !== 'calla' && k !== 'jumpa') || !origToClone.has(t)) continue;
      require(reported.has(pc), 'verify: direct call ' + hex(pc) + ' not reported');
      const d = reported.get(pc);
      require(d.kind === k && h(d.target) === t && h(d.via) === origToClone.get(t), 'verify: direct call ' + hex(pc) + ' report');
      require(equalBytes(B.read(pc, 8), S.read(pc, 8)), 'verify: direct call ' + hex(pc) + ' was not stock');
      const [n, ka, ta] = decode(aread, pc);
      require(n === 8 && ka === k && ta === origToClone.get(t), 'verify: direct call ' + hex(pc) + ' after');
      require(equalBytes(A.read(pc, 8), encAbs(k === 'calla' ? 0xde00 : 0xdc00, origToClone.get(t))), 'verify: direct call ' + hex(pc) + ' bytes');
      seen.add(pc);
    }
    const x = B.read(lo, hi - lo), y = A.read(lo, hi - lo);
    for (let i = 0; i < x.length; i++) if (x[i] !== y[i])
      require([...seen].some(p => p <= lo + i && lo + i < p + 8), 'verify: direct caller ' + hex(lo) + ': an unreported change');
  }
  require(seen.size === reported.size && [...reported.keys()].every(k => seen.has(k)), 'verify: direct calls reported outside the listed callers');
  const entrySet = new Set([...cloneEntries.values()].map(hex));
  require(Object.keys(rep.entry_jumps).length === entrySet.size && Object.keys(rep.entry_jumps).every(k => entrySet.has(k)), 'verify: entry jumps');
  return {regions: regs.length, slot_used: rep.slot_used, entry_jumps: Object.keys(rep.entry_jumps).length,
    bridges: Object.keys(rep.bridges).length, fixups: nfix, direct_calls: seen.size, drumline_home: hex(home), checks: 'all passed'};
}

// The module's whole loads (`Rn = imm32`, decoded as such) of `render`, the moved render's address, in the module
// reservation outside the moved group's own record `home`: the loads place pointed there (module_loads).
function moduleRenderLoads(view, facts, home, render) {
  const read = view.read.bind(view);
  return [...new Set(references(view, new Set([render]), []).filter(([k, at]) => k === 'imm64' &&
    facts.module[0] <= at && at < facts.module[1] && !(home.target <= at && at < home.target + home.count) &&
    decode(read, at)[1] === 'imm64').map(([, at]) => at))];
}

// A stock-addressed plan at the addresses the full-memory layout moved stock to (tooling/hot_code.py translate_plan):
// `place` maps a stock address. With `images`, each region is checked against the original stock, then named by its
// bytes in the moved base; without, only the addresses change, which is all unplace reads.
export function translatePlan(plan, place, images = null) {
  const move = address => hex(place(h(address)));
  const span = (start, end) => ({start: move(start), end: hex(place(h(start)) + h(end) - h(start))});
  return {...plan,
    regions: plan.regions.map(r => {
      const {start, end} = span(r.entry, r.end), size = h(r.end) - h(r.entry);
      const moved = {...r, entry: start, end,
        ...(r.subs ? {subs: r.subs.map(move)} : {}),
        ...(r.dismissed ? {dismissed: r.dismissed.map(d => ({...d, at: move(d.at), value: move(d.value), witness: move(d.witness)}))} : {})};
      if (!images) return moved;
      require(images.sha(images.original.read(h(r.entry), size)) === r.stock_sha256,
        'region ' + r.entry + ': stock does not hold the plan\'s bytes');
      return {...moved, stock_sha256: images.sha(images.base.read(h(start), size))};
    }),
    ...(plan.direct_calls ? {direct_calls: plan.direct_calls.map(d => {
      const {start, end} = span(d.caller, d.end);
      return {...d, caller: start, end};
    })} : {})};
}

// The image the step started from, from one it made with `plan` (tooling/hot_code.py unplace): the moved group back
// in the slot, its near calls as stock has them; each entry window back from its copy, the copy's transfers pointed
// where the original's go; each direct call back to its entry; the module's whole loads of the render back to
// stock's render; the method slot and jump table back; the group's
// record (the last before FINAL) dropped. recoverFirmware reads stock from it.
export function unplace(image, plan, profile, {readLdr, header}) {
  const facts = new Facts(profile), [loSlot, hiSlot] = facts.slot;
  const view = new View(image, readLdr), read = view.read.bind(view), first = view.blocks[0], home = view.blocks.at(-2);
  require(view.blocks.length > 2 && !home.fill && home.count === facts.home_bytes,
    'not an image the hot_code step made: its last record is not the moved group');
  const slot = image.slice(home.offset + 16, home.offset + 16 + (hiSlot - loSlot));
  for (const [pc, target] of facts.near_calls) slot.set(encPcrel24(0xe300, pc, target), pc - loSlot);
  const jumpIntoSlot = at => {
    const [, k, t] = decode(read, at);
    require(k === 'jumpa' && loSlot <= t && t < hiSlot, 'no jump into the slot at ' + hex(at));
    return t;
  };
  // A region the build left out (place's leaveRegionsOut) has no entry jump: it holds the bytes the step started from.
  const copied = at => { const [, k, t] = decode(read, at); return k === 'jumpa' && loSlot <= t && t < hiSlot; };
  const regions = plan.regions.map(r => [h(r.entry), h(r.end), (r.subs ?? []).map(h)]).filter(([e]) => copied(e));
  const cloneOf = new Map(regions.flatMap(([e, , subs]) => [e, ...subs].map(s => [jumpIntoSlot(s), s])));
  const out = image.slice();
  const put = (address, payload) => {
    for (const [o, lo, n] of view.pieces(address, payload.length)) out.set(payload.subarray(lo - address, lo - address + n), o);
  };
  for (const [e, end, subs] of regions) {
    const base = jumpIntoSlot(e), size = end - e, code = view.read(base, size).slice();
    const info = region(read, base, base + size);
    require(!info.errors.length, 'the copy of ' + hex(e) + ' does not decode: ' + info.errors.slice(0, 2).join('; '));
    for (const [pc, k, t] of info.out) {
      const at = pc - base;
      if (k === 'call' || k === 'jumpl' || k === 'jumps') {
        let original = cloneOf.get(t);
        if (original === undefined) {
          const [, kind, target] = decode(read, t);
          require(kind === 'jumpa' && loSlot <= t && t < hiSlot, 'the copy of ' + hex(e) + ': no bridge at ' + hex(t));
          original = target;
        }
        code.set(k === 'jumps' ? encJumps(e + at, original) : encPcrel24(k === 'call' ? 0xe300 : 0xe200, e + at, original), at);
      } else if ((k === 'calla' || k === 'jumpa') && cloneOf.has(t)) code.set(encAbs(k === 'calla' ? 0xde00 : 0xdc00, cloneOf.get(t)), at);
    }
    const windows = new Set([e, ...subs].flatMap(s => range(s - e, s - e + 8)));
    const original = view.read(e, size);
    require(range(0, size).every(i => windows.has(i) || code[i] === original[i]),
      'the copy of ' + hex(e) + ' differs from its original outside the entry windows');
    for (const s of [e, ...subs]) put(s, code.subarray(s - e, s - e + 8));
  }
  for (const d of plan.direct_calls ?? [])
    for (const [pc, k, t] of region(read, h(d.caller), h(d.end)).out)
      if ((k === 'calla' || k === 'jumpa') && cloneOf.has(t)) put(pc, encAbs(k === 'calla' ? 0xde00 : 0xdc00, cloneOf.get(t)));
  // The module's whole loads of the render, which place pointed at its new place (module_loads), back to stock's.
  // Only a rebuild that makes this image again is accepted (recoverFirmware), so a load named here that place did not
  // point can only fail the recovery, never pass a wrong one.
  const render = home.target + facts.method_entry - loSlot;
  for (const at of moduleRenderLoads(view, facts, home, render))
    put(at + 2, le16(facts.method_entry >>> 16, facts.method_entry & 0xffff));
  put(facts.method_slot, le32(facts.method_entry));
  put(facts.jump_table, le32(...facts.jump_entries));
  put(loSlot, slot);
  const joined = new Uint8Array(out.length - 16 - home.count);
  joined.set(out.subarray(0, home.offset)); joined.set(out.subarray(home.offset + 16 + home.count), home.offset);
  joined.set(header(0x5004, first.target, 0, joined.length - 16), 0);
  return joined;
}

// The step on the assembled image (tooling/hot_code.py run): `patches` are the build's edits with the bytes it
// applied (`after`, hex); `symbols` the link's global symbols (a Map) with the two reservation symbols; `sha`
// a synchronous SHA-256 to lowercase hex; `claims` the free-tail ranges other active capabilities keep
// (homeAddress). Returns {image, record}.
export function hotCodeStep(linked, stockRaw, plan, profile, patches, symbols, sha, ldr, claims = [], functions = new Set()) {
  const facts = new Facts(profile);
  plan = readPlan(plan, profile);
  const view = new View(linked, ldr.readLdr), stock = new View(stockRaw, ldr.readLdr);
  const [pinned, pins] = pin(plan, view, stock, facts, patches, symbols, sha);
  const edits = patches.filter(p => EDIT_KINDS.includes(p.kind) && p.after !== p.before &&
    toHex(view.read(h(p.address), p.length)) === p.after).map(p => h(p.address)).sort((a, b) => a - b);
  let image, report;
  try {
    [image, report] = place(linked, stockRaw, symbols, functions, pinned, facts, edits, ldr, sha, claims);
  } catch (e) {
    // The module holds something the Drumline move cannot be proved safe with: the OS is the linked image, as
    // sdk.py build's (tooling/hot_code.py run).
    if (!(e instanceof LeftOut)) throw e;
    return {image: linked, record: {format: 'opxy-hot-code-record/1', pinned, pins, left_out: e.message.replace(/^hot_code: /, '')}};
  }
  const checked = verify(linked, image, stockRaw, report, facts, pinned, ldr.readLdr, claims);
  return {image, record: {format: 'opxy-hot-code-record/1', pinned, pins, report, verification: checked}};
}
