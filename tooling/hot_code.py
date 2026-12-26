"""The hot_code build capability: the hottest stock audio code runs from L1 code memory.

A post-link step of sdk.py build (docs/cpu-capabilities.md "hot_code"), run on the linked image when an
extension selects the capability (it has no setting), driven by a plan the collection names
({"hot_code": "<plan>"}, format opxy-hot-code/1): the stock regions to copy, named by stock's own bytes, so one
plan serves every build of a firmware version.

Stock fills all 48 KB of L1 code memory. This step frees the 12,288 bytes of stock Drumline synthesis (the
profile's hot_code facts: `slot`) by moving that group to ordinary memory, unchanged except its near calls
(bridged by 8-byte absolute jumps back into L1) and with its method slot and jump table pointed at the copy.
The copy's home is a new loader record in the module reservation's free tail, after the module's .bss and
before the relocated stock tables: the same kind of record the SDK appends for the module itself.

The freed slot then holds verbatim clones of the stock code regions the plan lists: code that runs every
block in every project, or for every voice whatever its engine. For each region [entry, end):
- every instruction reachable from the entry inside the region is decoded (l1_decode.region); the region
  is refused if any is PC-dependent (PC-relative indirect jumps, loop-register writes, RETS/RETx reads,
  returns from interrupts, exceptions, unknown encodings), if a conditional branch or hardware loop
  leaves it, or if it names its own code with an absolute constant;
- the DDR original stays intact except an 8-byte JUMP.A to the clone at the entry (and at each listed
  sub-entry). The step refuses an entry when anything could reach the 7 bytes after it: a branch inside
  the region, or an SDK edit in those 8 bytes. A region that any word, immediate, LDIMM pair, PC-relative
  transfer or short branch anywhere else in the loaded image could reach that way (or whose code a loop set up
  outside it names) is left out of the build instead (leave_out): no entry jump, no copy, its DDR original as
  the linked image holds it, so the build goes on and whatever reaches it runs stock's bytes. Such a hit depends
  on the collection: a machine's data table, or a pattern whose target moves with the link's layout. A short-branch hit is accepted
  only as an operand halfword of a function the plan (or pin) names as its witness (l1_decode.operand_hit):
  a region entry or sub-entry, a direct caller, or a function a region's stock bytes call (check_witnesses);
  an LDIMM pair is never dismissed;
- in the clone, absolute calls, jumps and loads need nothing (calls and jumps to another clone's entry are
  pointed at that clone); every PC-relative call or jump that leaves the region goes to the target's clone
  when it is in the slot, else to an 8-byte JUMP.A bridge placed in the slot.
The plan's optional "direct_calls" ({"caller", "end"}: stock functions in L1 code outside the slot): every
absolute call or jump such a function makes to a cloned entry is pointed at the clone itself.

The plan names each region by its STOCK bytes (stock_sha256). pin() derives this build's view of it from the
build's own edits and symbols: every byte of a region that differs from stock must lie in one SDK edit the
build applied, never in an entry window: a hook (one branch or call instruction of the region going to its SDK
symbol, outside every region) or a fixed-byte edit (`limit` with no setting, or a `move`: whole instructions of the build's decode of the region, such as
load_governor's, or fast_memory's address immediates). So the
plan needs no re-pinning for a build; a region the build changed any other way is refused. Every byte written
is checked first against what it must replace, and verify() re-checks the output independently; any failure
fails the build, but for a region left out (above) and a refused Drumline move (below), which leaves the step out.

The moved group's L1 page (`pages`: every 64 KiB page the slot touches, which is all of stock L1 code) is never
half-loaded by the module: no halfword pair anywhere in the module reservation (code, operands, data, the
relocated stock tables, stored records and fills alike) reads as a high-half immediate load (`reg.H = page`) of
it, whatever the register and wherever a low half is (l1_decode.page_high_halves). Nor does any halfword pair there
read as a low-half immediate load (`Rx = imm16 (Z)`, `(X)` or `Rx.L = imm16`) whose value shifted left by 1 to 31
lands in the slot (l1_decode.page_low_loads): the compiler builds an address with 13 or more low zero bits from a
16-bit immediate and a shift, with no high half (0x11a06000 = `R0 = 36099 (Z); R0 <<= 13`). In a build with this
capability on, SDK code loads every stock L1 address whole (Stock.hpp stock_whole, `Pn = imm32` in assembly, under
OPXY_HOT_CODE), as stock does, so an address the module builds in that page is one instruction the scan reads
exactly (its 64-bit immediate). Such a load of the moved group's render (Drumline.cpp, the method slot's entry), as
a decoded instruction of a module function (module_load), is pointed at the render's new place. A value that lies
inside one of the group's instructions, never at a start (group_interior: stock's decode of the group), names nothing
that can run, in stock or after the move, so it is no reference. Every other reference into the group, and every
page pattern above, refuses the move (LeftOut): these come from what the module holds, so run() then leaves the whole
step out of the build, with a warning, and the image is the linked one byte for byte.

Not checked (docs/cpu-capabilities.md lists them with the measurements): an address computed at run time; a data
word naming the slot at an offset that is not a multiple of 4; a reference through the core-local view of L1 code
(0xFFA0xxxx), which no SDK source uses; data words and 64-bit forms in fill records; SDK edits in stock bytes outside
the reservation beyond `references`; other compilers and hand-written assembly beyond the byte patterns.
"""
import copy
import hashlib
import json
import struct
from pathlib import Path

from . import l1_decode as hc
from .formats import header, ldr, require

FORMAT = 'opxy-hot-code/1'
SERVICE = 'hot_code'
# The SDK edits a region may hold: a hook, and fixed bytes that are whole instructions (`limit`; `move`, an edit that
# moves a stock address an instruction names).
EDIT_KINDS = ('hook', 'limit', 'move')
HOOK_FORMS = {(4, False): 'jumpl', (4, True): 'call', (8, False): 'jumpa', (8, True): 'calla'}
# LDIMM register numbers (reg(5) of 1110 0001 Z H S reg): R0-R7, P0-P5, SP, FP, I0-I3, M0-M3, B0-B3, L0-L3.
REGISTERS = ['R%d' % i for i in range(8)] + ['P%d' % i for i in range(6)] + ['SP', 'FP'] + \
    ['%s%d' % (g, i) for g in 'IMBL' for i in range(4)]


class LeftOut(ValueError):
    """A refusal of the Drumline move that comes from what the module holds (machines' code and data, which the link
    lays out), not from the plan, the firmware or the SDK's edits: run() then leaves the whole step out of the build,
    with a warning, instead of stopping it. Nothing the refusal names is patched either way."""


class Facts:
    """The firmware facts the step needs (the profile's "hot_code"), and the module reservation the build
    links into (the profile it was built with)."""

    def __init__(self, profile):
        f = profile.get(SERVICE)
        require(isinstance(f, dict), 'The hot_code capability has no firmware facts for OP-XY OS ' +
                str(profile.get('firmware_version')))
        h = lambda v: int(v, 16)
        self.slot = tuple(h(v) for v in f['slot'])
        self.method_slot, self.method_entry = h(f['method_slot']), h(f['method_entry'])
        self.jump_table = h(f['jump_table'])
        self.jump_entries = tuple(h(v) for v in f['jump_entries'])
        self.near_calls = {h(k): h(v) for k, v in f['near_calls'].items()}
        self.near_targets = tuple(h(v) for v in f['near_targets'])
        require(set(self.near_calls.values()) == set(self.near_targets), 'Invalid hot_code near calls')
        self.stock_code = [tuple(h(v) for v in r) for r in f['stock_code']]
        # The L1 code range is one fact of the profile (top level), and the slot lies inside it.
        require('l1_code' not in f, 'The hot_code facts repeat l1_code; the profile states it once, at the top level')
        self.l1_code = tuple(h(v) for v in profile['l1_code'])
        require(self.l1_code[0] <= self.slot[0] < self.slot[1] <= self.l1_code[1],
                'The hot_code slot %#x..%#x is not inside the L1 code range %#x..%#x' % (*self.slot, *self.l1_code))
        self.group = f['group']
        # The guarded pages: every 64 KiB page the slot touches.
        self.pages = frozenset(range(self.slot[0] >> 16, ((self.slot[1] - 1) >> 16) + 1))
        base = profile['module_base']
        self.module = (base, base + profile['reserved_bytes'] - profile['table_bytes'])
        self.reservation = (base, base + profile['reserved_bytes'])
        self.scan_code = self.stock_code + [self.l1_code, (base, base + profile['reserved_bytes'])]
        self.home_bytes = (self.slot[1] - self.slot[0]) + 8 * len(self.near_targets)


def elf_functions(path):
    """Values of the module ELF's function symbols (STT_FUNC)."""
    data = Path(path).read_bytes()
    require(data[:6] == b'\x7fELF\x01\x01', 'module.elf is not a little-endian ELF32 file')
    shoff, = struct.unpack_from('<I', data, 32)
    shentsize, shnum = struct.unpack_from('<HH', data, 46)
    secs = [struct.unpack_from('<10I', data, shoff + i * shentsize) for i in range(shnum)]
    out = set()
    for s in secs:
        if s[1] != 2:   # SHT_SYMTAB
            continue
        for i in range(s[5] // 16):
            name, value, size, info, other, shndx = struct.unpack_from('<IIIBBH', data, s[4] + 16 * i)
            if info & 0xf == 2 and shndx:
                out.add(value)
    return out


def elf_symbols(path):
    """name -> value for the module ELF's symbols."""
    data = Path(path).read_bytes()
    require(data[:6] == b'\x7fELF\x01\x01', 'module.elf is not a little-endian ELF32 file')
    shoff, = struct.unpack_from('<I', data, 32)
    shentsize, shnum = struct.unpack_from('<HH', data, 46)
    secs = [struct.unpack_from('<10I', data, shoff + i * shentsize) for i in range(shnum)]
    out = {}
    for s in secs:
        if s[1] != 2:   # SHT_SYMTAB
            continue
        strtab = secs[s[6]]
        for i in range(s[5] // 16):
            name, value, size, info, other, shndx = struct.unpack_from('<IIIBBH', data, s[4] + 16 * i)
            end = data.index(b'\0', strtab[4] + name)
            out[data[strtab[4] + name:end].decode('ascii', 'replace')] = value
    return out


def map_objects(path):
    """[(start, end, object)] of every input section a GNU ld map file places, sorted; [] without a map."""
    import re
    path = Path(path)
    if not path.is_file():
        return []
    out = []
    for line in path.read_text(encoding='utf-8', errors='replace').splitlines():
        m = re.match(r'^\s*(?:\S+\s+)?0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+\.o)\s*$', line)
        if m and int(m.group(2), 16):
            out.append((int(m.group(1), 16), int(m.group(1), 16) + int(m.group(2), 16), m.group(3)))
    return sorted(out)


def where(at, symbols, functions, objects):
    """'function+offset, object' for an address of the linked module, as far as the ELF and the map say."""
    named = sorted((v, n) for n, v in symbols.items() if v in functions and v <= at)
    function = '%s+%#x' % (named[-1][1], at - named[-1][0]) if named else 'no function'
    obj = [o for s, e, o in objects if s <= at < e]
    return '%s, %s' % (function, obj[-1] if obj else 'no object in the link map')


def module_load(view, at, functions, module=None):
    """True when `at` starts a 64-bit immediate load (`Rn = imm32`) of a module function: decoding from the
    function `at` lies in (the nearest of `functions` at or below it) reaches it as an instruction. A pattern in
    data, in another instruction's operand or past what decodes is not one."""
    if module is not None and not module[0] <= at < module[1]:
        return False
    starts = [f for f in functions if f <= at]
    if not starts:
        return False
    try:
        return hc.decode(view.read, at)[1] == 'imm64' and at in hc.walk(view.read, max(starts))
    except (ValueError, KeyError, IndexError, struct.error):
        return False


def call_target(pc, data):
    high, low = struct.unpack('<HH', data)
    require(high & 0xff00 == 0xe300, 'not a near call at %#x' % pc)
    return pc + 2 * hc.sext(((high & 0xff) << 16) | low, 24)


# ---------------------------------------------------------------- the plan
def read_plan(path, profile):
    """A collection's hot-code plan, checked for its firmware and shape."""
    plan = json.loads(Path(path).read_text(encoding='utf-8'))
    require(isinstance(plan, dict) and plan.get('format') == FORMAT, f'{path}: not a hot-code plan ({FORMAT})')
    require(plan.get('firmware') == profile['id'], f'{path}: a plan for {plan.get("firmware")}, not {profile["id"]}')
    require(set(plan) <= {'format', 'firmware', 'note', 'regions', 'direct_calls'} and
            isinstance(plan.get('regions'), list) and plan['regions'], f'{path}: a plan lists its regions')
    for r in plan['regions']:
        require(isinstance(r, dict) and {'entry', 'end', 'stock_sha256'} <= set(r) <=
                {'entry', 'end', 'subs', 'cls', 'stock_sha256', 'dismissed'}, f'{path}: invalid region')
    for d in plan.get('direct_calls', []):
        require(isinstance(d, dict) and {'caller', 'end'} <= set(d) <= {'caller', 'end', 'what'}, f'{path}: invalid direct call')
    for r in plan['regions']:
        for d in r.get('dismissed', []):
            require(isinstance(d, dict) and {'at', 'value', 'witness'} <= set(d) <= {'kind', 'at', 'value', 'witness'},
                    f'{path}: invalid dismissal in region {r["entry"]}')
    return plan


def check_witnesses(plan, path, called):
    """A short-branch dismissal the plan supplies is proved by decoding from its witness, so the witness must
    be a function entry the plan vouches for: a region's entry or sub-entry, a direct-call caller, or the
    target of a call decoded in a region's stock bytes (`called`: an instruction stock really starts, reached
    from an entry the plan vouches for). (pin adds its own, witnessed by the SDK edit it proved them in. No
    LDIMM hit is ever dismissed.)"""
    entries = {int(x, 16) for r in plan['regions'] for x in [r['entry']] + r.get('subs', [])}
    entries |= {int(d['caller'], 16) for d in plan.get('direct_calls', [])}
    entries |= set(called)
    for r in plan['regions']:
        for d in r.get('dismissed', []):
            # Every dismissal is a short-branch one: no LDIMM hit is ever dismissed, so a plan cannot carry
            # one, under any label.
            require(d.get('kind', 'short') == 'short',
                    f'{path}: region {r["entry"]}: dismissal at {d.get("at")} is of kind {d.get("kind")!r}; a plan '
                    'dismisses short branches only')
            require(int(d['witness'], 16) in entries,
                    f'{path}: region {r["entry"]}: witness {d["witness"]} is not a region entry, direct caller '
                    'or function a region calls')


def stock_calls(stock, plan):
    """The targets of the direct calls decoded in every planned region's stock bytes."""
    called = set()
    for r in plan['regions']:
        e, end = int(r['entry'], 16), int(r['end'], 16)
        called |= {a for _pc, k, a in hc.region(stock.read, e, end)['out'] if k in ('call', 'calla')}
    return called


def pin(plan, view, stock, facts, patch_profile, symbols, functions):
    """The plan as this build's image holds it (module docstring): each region's sha256 of the build's bytes,
    the SDK edits each absorbed, and the operand patterns the build's edits and link create, dismissed with
    a witness where l1_decode proves them harmless. Refuses anything else."""
    plan = copy.deepcopy(plan)
    check_witnesses(plan, 'hot-code plan', stock_calls(stock, plan))
    spans = [(int(r['entry'], 16), int(r['end'], 16)) for r in plan['regions']]
    patches = [(int(p['address'], 16), p) for p in patch_profile['patches']]
    report = []
    for reg in plan['regions']:
        e, end = int(reg['entry'], 16), int(reg['end'], 16)
        sb, nb = stock.read(e, end - e), view.read(e, end - e)
        require(hashlib.sha256(sb).hexdigest() == reg['stock_sha256'],
                'hot_code region %#x: stock does not hold the plan\'s bytes' % e)
        diff = [e + i for i in range(len(sb)) if sb[i] != nb[i]]
        info = hc.region(view.read, e, end)
        stock_info = (lambda e=e, end=end: hc.region(stock.read, e, end))
        absorbed, covered = [], set()
        for at in diff:
            if at in covered:
                continue
            hit = [(pa, p) for pa, p in patches if pa <= at < pa + p['length']]
            require(len(hit) == 1, 'hot_code region %#x: byte %#x changed outside any SDK edit' % (e, at))
            pa, p = hit[0]
            require(p['kind'] in EDIT_KINDS and p['after'] != p['before'] and 'choices' not in p,
                    'hot_code region %#x: edit %s is a %s edit' % (e, p.get('name', hex(pa)), p['kind']))
            require(nb[pa - e:pa - e + p['length']].hex() == p['after'] if e <= pa and pa + p['length'] <= end else False,
                    'hot_code region %#x: edit at %#x does not explain the bytes' % (e, pa))
            extra = {}
            if p['kind'] == 'hook':
                want = HOOK_FORMS.get((p['length'], p['call']))
                require(want is not None, 'hot_code region %#x: hook at %#x has an unsupported footprint' % (e, pa))
                require(pa in info['ins'] and info['ins'][pa][0] == p['length'] and info['ins'][pa][1] == want,
                        'hot_code region %#x: hook at %#x is not one %s instruction of the region' % (e, pa, want))
                target = info['ins'][pa][2]
                require(p['symbol'] in symbols and target == symbols[p['symbol']],
                        'hot_code region %#x: hook at %#x does not go to %s' % (e, pa, p['symbol']))
                require(not any(s <= target < n for s, n in spans), 'hot_code region %#x: hook at %#x goes into a region' % (e, pa))
                extra = dict(symbol=p['symbol'], target=hex(target))
                if want in ('jumpl', 'jumpa'):
                    extra['resumes'] = check_resumes(view, info, e, end, pa, target, reg, stock_info(),
                                                     [(qa, q['length']) for qa, q in patches if e <= qa < end])
            else:
                # Fixed bytes: whole instructions of the build's own decode, which analyse and layout read too.
                q = pa
                while q < pa + p['length'] and q in info['ins']:
                    q += info['ins'][q][0]
                require(q == pa + p['length'],
                        'hot_code region %#x: edit at %#x is not whole instructions of the region' % (e, pa))
            for s in [e] + [int(x, 16) for x in reg.get('subs', [])]:
                require(not (s < pa + p['length'] and pa < s + 8), 'hot_code region %#x: edit at %#x in an entry window' % (e, pa))
            covered.update(range(pa, pa + p['length']))
            absorbed.append(dict(at=hex(pa), length=p['length'], name=p.get('name'), kind=p['kind'], **extra))
        reg['sha256'] = hashlib.sha256(nb).hexdigest()
        reg['absorbed'] = absorbed
        report.append(dict(entry=hex(e), changed_bytes=len(diff), edits=len(absorbed)))
    # Patterns into entry windows the build's edits and link create: a short-branch pattern inside the operand
    # of an SDK edit's instruction. Every other hit (an LDIMM pair included) stands, and analyse refuses it.
    windows = {}
    for reg in plan['regions']:
        for s_ in [reg['entry']] + reg.get('subs', []):
            windows[int(s_, 16)] = reg
    targets = {w + d for w in windows for d in (2, 4, 6)}
    edit_sites = [(pa, p) for pa, p in patches if p['kind'] in EDIT_KINDS]
    for k, at, v in hc.references(view, targets, facts.stock_code):
        w = max(x for x in windows if x <= v < x + 8)
        reg = windows[w]
        if any(int(d['at'], 16) == at for d in reg.get('dismissed', [])):
            continue
        if k != 'short':
            continue
        site = [pa for pa, p in edit_sites if pa < at < pa + p['length']]
        if site and hc.operand_hit(view.read, at, site[0]):
            reg.setdefault('dismissed', []).append(dict(kind='short', at=hex(at), value=hex(v), witness=hex(site[0])))
    return plan, report


def loops(info):
    """(top, bottom) of every hardware loop the decoded region sets up."""
    return [(a, b) for pc, (n, k, a, b, hws) in info['ins'].items() if k == 'lsetup']


def resume_pair(read, pc, hws, walked=None, landing=frozenset()):
    """The address an indirect JUMP (Pn) at `pc` goes to when the two instructions before it load Pn's halves
    (Pn.L = lo; Pn.H = hi, either order), else None."""
    # LDIMM (l1_decode.region): first halfword 0xe1, then Z H S reg(5); Pn is register 8 + n. A high half
    # (H set) and a low half (H clear): .L keeps the high half, so it may come second; (Z) / (X) set the
    # whole register, so only first.
    reg = 8 + (hws[0] & 7)
    loads = []
    for back in (8, 4):
        # Both loads are instructions of the hook's own walk (`walked`) that nothing branches past
        # (`landing`: its branch targets), so they run straight before the jump.
        if walked is not None and pc - back not in walked or pc - back + 4 in landing:
            return None
        try:
            n, k, a, b, h = hc.decode(read, pc - back)
        except ValueError:   # before the hook's code: nothing loaded there
            return None
        if n != 4 or k != 'ldimm' or h[0] & 0x1f != reg:
            return None
        loads.append(h)
    (first, second) = loads
    hi = [h for h in loads if h[0] & 0xe0 == 0x40]
    lo = [h for h in loads if not h[0] & 0x40]
    if len(hi) != 1 or len(lo) != 1 or (second is lo[0] and lo[0][0] & 0xe0):
        return None
    return (hi[0][1] << 16) | lo[0][1]


def check_resumes(view, info, entry, end, at, target, reg, stock_info=None, edits=()):
    """A jump-form hook leaves the region for SDK code that jumps back into stock itself. Refused when the
    hook or any address its code names inside the region (a resume: an LDIMM pair, a 64-bit immediate or a
    long jump of the code reachable from the hook) lies in one of the region's hardware loops, whose top and
    bottom are clone addresses then, or is not an instruction start of the region. The instruction starts
    are the build's decode of the region and, because that decode stops at the hook's jump, the stock
    decode's starts outside the SDK edits (`stock_info`, `edits`: (address, length)): the instruction after
    a call the hook replaced is one. A resume that is not an entry or sub-entry runs the rest of the region
    from the DDR original; the report lists them. Every indirect jump the hook's code reaches must take its
    register from an LDIMM pair directly before it (resume_pair), else the build is refused."""
    starts = set(info['ins'])
    bodies = loops(info)
    if stock_info is not None:
        starts |= {pc for pc in stock_info['ins'] if not any(a <= pc < a + n for a, n in edits)}
        bodies += loops(stock_info)
    require(not any(t <= at <= b for t, b in bodies), 'hot_code region %#x: jump-form hook at %#x inside a hardware loop' % (entry, at))
    named = set(hc.constants(view.read, target))
    # Every indirect jump the hook's code can reach must take its register from an LDIMM pair (Pn.L, Pn.H in
    # either order) directly before it: that pair is the resume, and it is checked below like any other. A
    # resume this check cannot see (a table, a computed offset, a helper's return value, a register set
    # anywhere else) is refused, whatever else the hook names.
    walked = set(hc.walk(view.read, target))
    landing = {hc.decode(view.read, pc)[2] for pc in walked}
    for pc in sorted(walked):
        n, k, a, b, hws = hc.decode(view.read, pc)
        if k not in ('jump_ind', 'pcrel_ind'):
            continue
        v = resume_pair(view.read, pc, hws, walked, landing)
        require(v is not None and k == 'jump_ind',
                'hot_code region %#x: hook at %#x leaves at %#x through an indirect jump whose resume is not an '
                'LDIMM pair of its register directly before it' % (entry, at, pc))
        named.add(v)
    resumes = sorted(v for v in named if entry <= v < end)
    windows = {entry} | {int(s, 16) for s in reg.get('subs', [])}
    for v in resumes:
        require(v in starts, 'hot_code region %#x: hook at %#x resumes mid-instruction at %#x' % (entry, at, v))
        require(not any(t <= v <= b for t, b in bodies),
                'hot_code region %#x: hook at %#x resumes at %#x inside a hardware loop' % (entry, at, v))
    return [dict(at=hex(v), in_clone=v in windows) for v in resumes]


# ---------------------------------------------------------------- the step
def stock_self_names(stock_info):
    """The region addresses the stock decode's own 64-bit immediates and LDIMM pairs name (its errors)."""
    out = set()
    for e in stock_info['errors']:
        if e.startswith(('absolute address ', 'half-immediate address ')):
            out.add(int(e.split('address ')[1].split()[0], 16))
    return out


def analyse(view, stock, regs, facts):
    """Static checks of every planned region against `view`; returns the entry windows and dismissals. Refuses any
    hit of the image-wide scan (scan_windows); place leaves such a region out instead (leave_out)."""
    windows = check_regions(view, stock, regs, facts)
    dismissed, bad = scan_windows(view, regs, windows, facts)
    require(not bad, 'references into entry windows: %s' % [b[:3] for b in bad[:6]])
    return windows, dismissed


def check_regions(view, stock, regs, facts):
    """The checks of each region's own bytes against the plan and the build's edits; returns the entry windows."""
    diff = set()
    for lo, hi in facts.stock_code:
        a, b = view.read(lo, hi - lo), stock.read(lo, hi - lo)
        diff.update(lo + i for i in range(len(a)) if a[i] != b[i])
    windows = {}
    for r in regs:
        data = view.read(r['entry'], r['end'] - r['entry'])
        require(hashlib.sha256(data).hexdigest() == r['sha256'], 'region %#x: bytes differ from the plan' % r['entry'])
        require(any(lo <= r['entry'] and r['end'] <= hi for lo, hi in facts.stock_code), 'region %#x not in stock code' % r['entry'])
        info = hc.region(view.read, r['entry'], r['end'])
        require(not info['errors'], 'region %#x: %s' % (r['entry'], info['errors'][:3]))
        r['info'] = info
        # The region's own instructions: the build's decode, which stops at a jump-form hook, and the stock
        # decode's past it (the rest of the region, which the hook's resume runs). Both decodes' branches are
        # checked against the entry windows below, so a hit inside either is checked exactly.
        stock_info = hc.region(stock.read, r['entry'], r['end'])
        r['cover'] = {pc + i for d in (info, stock_info) for pc, v in d['ins'].items() for i in range(v[0])}
        bt = hc.branch_targets(info) | hc.branch_targets(stock_info)
        # Hits inside either decode are skipped by the reference scan below (LDIMM pairs aside, which it checks
        # whenever one half lies outside the decode), so every way an instruction of either names an address
        # is checked here: transfers (relative and absolute) through branch_targets, 64-bit immediates and
        # LDIMM pairs with both halves decoded through the decodes' own self-names (the build's must have none;
        # the stock decode's, past a jump hook, none into an entry window).
        named = stock_self_names(stock_info)
        for s in [r['entry']] + r['subs']:
            require(s in info['ins'], 'entry %#x is not an instruction of its region' % s)
            require(s + 8 <= r['end'], 'entry %#x: fewer than 8 bytes before the region end' % s)
            require(not any(s < t < s + 8 for t in bt), 'entry %#x: a branch in the region lands in its window' % s)
            require(not any(s < t < s + 8 for t in named),
                    'entry %#x: a constant in the region names an address in its window' % s)
            require(not any(a in diff for a in range(s, s + 8)), 'entry %#x: an SDK edit in its window' % s)
            require(view.read(s, 8) == stock.read(s, 8), 'entry %#x: window differs from stock' % s)
            windows[s] = r
    ws = sorted(windows)
    for a, b in zip(ws, ws[1:]):
        require(b - a >= 8, 'entry windows %#x and %#x overlap' % (a, b))
    spans = sorted((r['entry'], r['end']) for r in regs)
    for (a0, a1), (b0, b1) in zip(spans, spans[1:]):
        require(a1 <= b0, 'regions %#x and %#x overlap' % (a0, b0))
    return windows


def scan_windows(view, regs, windows, facts):
    """The image-wide scan: everything in the loaded image that could reach an entry window, or set up a hardware loop
    in a region, from outside the region's own decoded instructions. Returns (dismissed, bad): the short-branch hits
    the plan's witnesses prove operands, and every other hit as (kind, at, value, region entry)."""
    # Instructions are 2-byte aligned: anything that can execute from a window starts at entry+2, +4 or +6.
    targets = {s + d for s in windows for d in (2, 4, 6)}
    # A hardware loop set up outside a region whose top or bottom lies anywhere in it would loop in DDR while
    # execution runs in the clone: any loop-setup pattern naming a region address is refused unless it is
    # one of that region's own decoded instructions.
    interior = {a for r in regs for a in range(r['entry'], r['end'], 2)}
    hits = hc.references(view, targets | interior, facts.scan_code) if targets else []
    bad, dismissed = [], []
    for k, at, v in hits:
        if v not in targets:
            r = next(r for r in regs if r['entry'] <= v < r['end'])
            if k == 'lsetup' and at not in r['cover']:
                bad.append(('loop into a region', hex(at), hex(v), r['entry']))
            continue
        s = max(x for x in windows if x <= v < x + 8)
        if at in windows[s]['cover'] and k != 'ldimm':
            continue   # inside a decoded instruction of the region itself: checked exactly above
        # An LDIMM pair is checked above only when both halves are in the decode; a high half in it paired
        # with a low half outside it is not, so it is never skipped here.
        # Only a short-branch hit can be dismissed, by a dismissal of its own kind whose witness proves it an
        # operand; a label never lends that proof to another kind, and every other hit stands.
        w = [int(x['witness'], 16) for x in windows[s].get('dismissed', [])
             if int(x['at'], 16) == at and x.get('kind', 'short') == k]
        if k == 'short' and w and hc.operand_hit(view.read, at, w[0]):
            dismissed.append(dict(at=hex(at), value=hex(v), witness=hex(w[0])))
            continue
        bad.append((k, hex(at), hex(v), windows[s]['entry']))
    return dismissed, bad


def leave_out(view, regs, windows, facts):
    """The regions this build copies, and the ones it leaves out: a region something in the image could reach other
    than through its entry (scan_windows: a pattern in a machine's data, or a PC-relative transfer whose target moves
    with the link's layout) keeps its DDR original untouched, no entry jump and no copy, so whatever reaches it runs
    stock's bytes as before. Returns (regions, windows, dismissed, left): `left` lists each left-out region with
    the hits that left it out."""
    dismissed, bad = scan_windows(view, regs, windows, facts)
    out = {b[3] for b in bad}
    left = [dict(entry=hex(r['entry']), end=hex(r['end']), hits=[list(b[:3]) for b in bad if b[3] == r['entry']])
            for r in regs if r['entry'] in out]
    regs = [r for r in regs if r['entry'] not in out]
    windows = {s: r for s, r in windows.items() if r['entry'] not in out}
    dismissed = [d for d in dismissed if any(s <= int(d['value'], 16) < s + 8 for s in windows)]
    return regs, windows, dismissed, left


def layout(regs, windows, facts):
    """Place clones and bridges in the slot; return (slot bytes, clone base per entry, fixups, bridges, used)."""
    lo_slot, hi_slot = facts.slot
    clone = {}
    cursor = lo_slot
    for r in regs:
        cursor = (cursor + 7) & ~7
        r['base'] = cursor
        cursor += r['end'] - r['entry']
        # JUMP.S tail transfers need a bridge within +-4 KB: right after this clone
        r['local'] = sorted({t for pc, k, t in r['info']['out'] if k == 'jumps'})
        r['local_at'] = {}
        for t in r['local']:
            cursor = (cursor + 1) & ~1
            r['local_at'][t] = cursor
            cursor += 8
    for s, r in windows.items():
        clone[s] = r['base'] + s - r['entry']

    def clone_of(t):
        if t is None:
            return None
        for r in regs:
            if r['entry'] <= t < r['end'] and t in r['info']['ins'] and (t == r['entry'] or t in r['subs']):
                return r['base'] + t - r['entry']
        return None

    pool = {}
    for r in regs:
        for pc, k, t in r['info']['out']:
            if k in ('call', 'jumpl') and clone_of(t) is None and t not in pool:
                pool[t] = None
    cursor = (cursor + 7) & ~7
    for t in sorted(pool):
        pool[t] = cursor
        cursor += 8
    require(cursor <= hi_slot, 'the plan needs %d bytes; the slot has %d' % (cursor - lo_slot, hi_slot - lo_slot))
    slot = bytearray(hi_slot - lo_slot)
    fixups = []
    for r in regs:
        code = bytearray(r['data'])
        for pc, k, t in r['info']['out']:
            new_pc = r['base'] + pc - r['entry']
            off = pc - r['entry']
            c = clone_of(t)
            if k in ('call', 'jumpl'):
                dest = c if c is not None else pool[t]
                op = 0xe300 if k == 'call' else 0xe200
                code[off:off + 4] = hc.enc_pcrel24(op, new_pc, dest)
            elif k == 'jumps':
                dest = c if c is not None and -4096 <= c - new_pc < 4096 else r['local_at'][t]
                code[off:off + 2] = hc.enc_jumps(new_pc, dest)
            elif k in ('calla', 'jumpa') and c is not None:
                dest = c
                code[off:off + 8] = hc.enc_abs(0xde00 if k == 'calla' else 0xdc00, dest)
            else:
                continue
            fixups.append(dict(at=hex(new_pc), kind=k, target=hex(t), via=hex(dest)))
        slot[r['base'] - lo_slot:r['base'] - lo_slot + len(code)] = code
        for t, at in r['local_at'].items():
            slot[at - lo_slot:at - lo_slot + 8] = hc.jump_absolute(t)
    for t, at in pool.items():
        slot[at - lo_slot:at - lo_slot + 8] = hc.jump_absolute(t)
    used = cursor - lo_slot
    return bytes(slot), clone, fixups, pool, used


def group_interior(stock, facts):
    """The addresses of the moved group that lie inside one of its instructions, never at a start: stock's decode of
    the group from its method entry and jump table entries, following its branches and the calls, jumps and
    addresses its instructions name inside the slot (l1_decode.walk, constants), every byte of each instruction
    decoded but its first. Nothing can run from such an address, in stock or after the move: execution there would
    start in the middle of an instruction (at an odd address, a misaligned fetch). A reference to one is a value that
    merely falls in the group's range. Bytes no decode reaches (padding, or code reached some other way) are never
    in it."""
    lo, hi = facts.slot
    starts, seen, work = {}, set(), [facts.method_entry, *facts.jump_entries]
    while work:
        e = work.pop()
        if e in seen or not lo <= e < hi:
            continue
        seen.add(e)
        starts.update(hc.walk(stock.read, e))
        work += [a for a in hc.constants(stock.read, e) if lo <= a < hi]
    inside = {pc + i for pc, n in starts.items() for i in range(1, n) if lo <= pc + i < hi}
    return inside - set(starts)


def home_address(reserved_end, module_end, size, claims=()):
    """Where the moved group goes: the highest 32-byte-aligned `size` bytes below `reserved_end` that overlap none of
    the `claims` ([(lo, hi)]: what other capabilities keep in the free tail at run time, native.tail_claims), and
    start at or above `module_end`. The builder computes the same (builder/hot_code.mjs homeAddress)."""
    top = reserved_end
    while True:
        home = (top - size) & ~0x1f
        hit = [lo for lo, hi in claims if lo < home + size and home < hi]
        if not hit:
            break
        top = min(hit)
    require(home >= module_end, 'no room for Drumline after the module (%#x > %#x)' % (module_end, home))
    return home


def place(raw, stock_raw, symbols, functions, plan, facts, objects=(), edits=(), claims=()):
    """The overlaid image and its report, from the build's linked image and a pinned plan (`objects`: the link
    map's input sections, map_objects, which refusals name; `edits`: the stock addresses of the SDK edits the build
    applied, applied_edits; `claims`: the free-tail ranges other capabilities keep, home_address)."""
    lo_slot, hi_slot = facts.slot
    view, stock = hc.View(raw, ldr), hc.View(stock_raw, ldr)
    regs = [dict(entry=int(r['entry'], 16), end=int(r['end'], 16), subs=[int(s, 16) for s in r.get('subs', [])],
                 sha256=r['sha256'], dismissed=r.get('dismissed', [])) for r in plan['regions']]

    # 1. What this step replaces holds stock's bytes.
    l1_stock = stock.read(lo_slot, hi_slot - lo_slot)
    require(view.read(lo_slot, hi_slot - lo_slot) == l1_stock, 'the L1 slot differs from stock')
    require(struct.unpack('<I', view.read(facts.method_slot, 4))[0] == facts.method_entry, 'Drumline method slot differs from stock')
    count = len(facts.jump_entries)
    require(struct.unpack('<%dI' % count, view.read(facts.jump_table, 4 * count)) == facts.jump_entries,
            'Drumline jump table differs from stock')
    for pc, target in facts.near_calls.items():
        require(call_target(pc, l1_stock[pc - lo_slot:pc - lo_slot + 4]) == target, 'near call %#x differs' % pc)
    # The module never half-loads the guarded page (module docstring): every halfword of the reservation.
    for at, reg, page in hc.page_high_halves(view, facts.reservation[0], facts.reservation[1], facts.pages):
        raise LeftOut('possible reference into Drumline: the module loads %s.H = %#06x, the high half of the moved '
                'group\'s L1 page, at %#x (%s), so the address it makes cannot be read. Load a stock L1 address '
                'whole: Stock.hpp stock_whole<Function, address>() in C++, Pn = imm32 in assembly'
                % (REGISTERS[reg], page, at, where(at, symbols, functions, objects)))
    # Nor builds a guarded address from a 16-bit immediate and a shift (module docstring): every halfword again.
    for at, reg, value, form in hc.page_low_loads(view, facts.reservation[0], facts.reservation[1], facts.slot):
        imm = struct.unpack('<H', view.read(at + 2, 2))[0]
        load = '%s.L = %#06x' % (REGISTERS[reg], imm) if form == '.L' else '%s = %#06x %s' % (REGISTERS[reg], imm, form)
        raise LeftOut('possible reference into Drumline: the module loads %s, which shifted left makes %#x inside the '
                'moved group, at %#x (%s), so the address it makes cannot be read. Load a stock L1 address whole: '
                'Stock.hpp stock_whole<Function, address>() in C++, Pn = imm32 in assembly'
                % (load, value, at, where(at, symbols, functions, objects)))
    # Nothing outside the Drumline group names an address inside it but its method slot, jump table and the
    # module's whole loads of its render.
    refs = hc.references(view, set(range(lo_slot, hi_slot)),
                         [(facts.l1_code[0], lo_slot), (hi_slot, facts.l1_code[1])] + facts.stock_code + [facts.module])
    allowed = {facts.method_slot} | {facts.jump_table + 4 * i for i in range(count)}
    # And the module's own whole loads of the group's render (the method slot's entry): SDK code's stock_whole of
    # it (Drumline.cpp), each pointed at the render's new place below (module_loads).
    interior = group_interior(stock, facts)
    loads = sorted({at for k, at, v in refs if k == 'imm64' and v == facts.method_entry and
                    module_load(view, at, functions, facts.module)})
    allowed |= set(loads)
    stray = [(k, hex(at), hex(v)) for k, at, v in refs if not (lo_slot <= at < hi_slot) and at not in allowed]
    # Short-branch hits are pattern matches at any halfword, accepted only where they cannot be real: in L1 code
    # holding stock's bytes (stock's L1 was decoded from all 150 function entries: no branch into the group), or
    # inside the operand of an SDK edit's own instruction (an edit replaces a stock instruction at its start, and
    # its bytes decode there as one instruction that covers the halfword). Every other hit is refused.
    def edit_operand(at):
        return any(pa < at < pa + hc.decode(view.read, pa)[0] for pa in edits if pa < at < pa + 8)
    for k, at, v in [(k, at, v) for k, at, v in refs if not (lo_slot <= at < hi_slot) and at not in allowed]:
        # A value inside one of the group's instructions (group_interior) names nothing that runs in stock either: a
        # table entry or constant that merely falls in the group's range, as in a machine's packed data.
        if v in interior:
            continue
        if k == 'short':
            if not (facts.l1_code[0] <= at < facts.l1_code[1] and view.read(at & ~1, 2) == stock.read(at & ~1, 2) or
                    edit_operand(at)):
                raise LeftOut('short branch pattern into Drumline at %#x' % at)
        else:
            raise LeftOut('reference into Drumline: %s %#x %#x (%s)' % (k, at, v, where(at, symbols, functions, objects)))

    # 2. The home for Drumline: a new loader record in the module reservation's free tail.
    module_end, reserved_end = symbols['__extensions_module_end'], symbols['__extensions_reserved_end']
    require(reserved_end == facts.module[1], 'module reservation differs from the linker script')
    home = home_address(reserved_end, module_end, facts.home_bytes, claims)
    require(not any(b['target'] < home + facts.home_bytes and home < b['target'] + b['count'] and not b['fill']
                    for b in view.blocks), 'the home range is already loaded by a stored record')
    # Fill records may cover it only if they are the stock heap fill the module record itself sits in (it comes
    # before every record added before FINAL, so the home's stored record overwrites it).
    for b in view.blocks:
        if b['fill'] and b['count'] and b['target'] < home + facts.home_bytes and home < b['target'] + b['count']:
            require(b['target'] <= facts.module[0] and facts.module[1] <= b['target'] + b['count'] and b['argument'] == 0,
                    'a fill record at %#x overlaps the home' % b['target'])
    moved = bytearray(l1_stock)
    bridge = {t: home + (hi_slot - lo_slot) + 8 * i for i, t in enumerate(facts.near_targets)}
    for pc, target in facts.near_calls.items():
        new_pc = home + pc - lo_slot
        moved[pc - lo_slot:pc - lo_slot + 4] = hc.enc_pcrel24(0xe300, new_pc, bridge[target])
        require(call_target(new_pc, bytes(moved[pc - lo_slot:pc - lo_slot + 4])) == bridge[target], 'call encoding')
    for t in facts.near_targets:
        moved += hc.jump_absolute(t)
    require(len(moved) == facts.home_bytes, 'home size')

    # 3. The regions: static checks, then clones and bridges in the slot. A region the image-wide scan finds reachable
    # other than through its entry is left out of this build (leave_out), never copied.
    windows = check_regions(view, stock, regs, facts)
    regs, windows, dismissed, left = leave_out(view, regs, windows, facts)
    for r in regs:
        r['data'] = view.read(r['entry'], r['end'] - r['entry'])
    slot, clone, fixups, pool, used = layout(regs, windows, facts)

    # 3b. Direct calls from stock L1 functions outside the slot to the clones.
    direct = []
    for dc in plan.get('direct_calls', []):
        lo, hi = int(dc['caller'], 16), int(dc['end'], 16)
        require(facts.l1_code[0] <= lo < hi <= facts.l1_code[1] and (hi <= lo_slot or hi_slot <= lo),
                'direct-call caller %#x..%#x is not stock L1 code outside the slot' % (lo, hi))
        info = hc.region(view.read, lo, hi)
        require(not info['errors'], 'direct-call caller %#x: %s' % (lo, info['errors'][:3]))
        for pc, k, t in info['out']:
            if k not in ('calla', 'jumpa') or t not in clone:
                continue
            require(pc in info['ins'] and info['ins'][pc][0] == 8, 'direct call %#x is not a decoded 8-byte instruction' % pc)
            require(view.read(pc, 8) == stock.read(pc, 8), 'direct call %#x: bytes differ from stock' % pc)
            op = 0xde00 if k == 'calla' else 0xdc00
            require(view.read(pc, 8) == hc.enc_abs(op, t), 'direct call %#x: unexpected encoding' % pc)
            direct.append(dict(at=pc, kind=k, target=t, via=clone[t], caller=lo))

    # 4. Write. Stored-record bytes in place; then the new record before FINAL, and FIRST's length.
    image = bytearray(raw)

    def put(address, payload):
        for o, lo, n in view.pieces(address, len(payload)):
            image[o:o + n] = payload[lo - address:lo - address + n]
    put(lo_slot, slot)
    for d in direct:
        put(d['at'], hc.enc_abs(0xde00 if d['kind'] == 'calla' else 0xdc00, d['via']))
    for s, c in clone.items():
        put(s, hc.jump_absolute(c))
    put(facts.method_slot, struct.pack('<I', home + facts.method_entry - lo_slot))
    render = home + facts.method_entry - lo_slot
    for at in loads:
        put(at + 2, struct.pack('<HH', render >> 16, render & 0xffff))
    put(facts.jump_table, struct.pack('<%dI' % count, *(home + e - lo_slot for e in facts.jump_entries)))
    first, final = view.blocks[0], view.blocks[-1]
    require(first['code'] & 0xffff == 0x5004 and final['code'] & 0xffff == 0x8004 and final['count'] == 0, 'FIRST/FINAL')
    at = final['offset']
    image = image[:at] + header(4, home, len(moved), 0) + bytes(moved) + image[at:]
    image = bytearray(header(0x5004, first['target'], 0, len(image) - 16) + bytes(image[16:]))
    require(len(ldr(bytes(image))) == len(view.blocks) + 1, 'loader record count')
    report = dict(format='opxy-hot-code-report/1', slot=[hex(lo_slot), hex(hi_slot)], slot_used=used,
                  slot_free=(hi_slot - lo_slot) - used,
                  drumline=dict(group=facts.group, moved_to=hex(home), bytes=facts.home_bytes,
                                record='new loader record before FINAL', module_end=hex(module_end),
                                reserved_end=hex(reserved_end), method_slot=hex(facts.method_slot),
                                jump_table=hex(facts.jump_table), near_calls=[hex(p) for p in facts.near_calls],
                                module_loads=[hex(at) for at in loads], scan_hits_ignored=stray),
                  regions=[dict(entry=hex(r['entry']), end=hex(r['end']), bytes=r['end'] - r['entry'], clone=hex(r['base']),
                                subs=[hex(s) for s in r['subs']], sha256=r['sha256'],
                                local_bridges={hex(t): hex(v) for t, v in r['local_at'].items()}) for r in regs],
                  entry_jumps={hex(s): hex(c) for s, c in sorted(clone.items())},
                  bridges={hex(t): hex(v) for t, v in sorted(pool.items())},
                  fixups=fixups, dismissed_operand_patterns=dismissed, left_out=left,
                  direct_calls=[dict(at=hex(d['at']), kind=d['kind'], target=hex(d['target']), via=hex(d['via']),
                                     caller=hex(d['caller'])) for d in direct],
                  direct_callers=plan.get('direct_calls', []),
                  input_sha256=hashlib.sha256(raw).hexdigest(), output_sha256=hashlib.sha256(bytes(image)).hexdigest())
    return bytes(image), report


def verify(before, after, stock_raw, rep, facts, pinned=None, claims=()):
    """Check of place()'s output: every byte that differs between the linked image and the overlaid one is
    accounted for, each written structure decodes to what it must, the slot holds nothing else (zero), and
    the report's regions are the pinned plan's, and the moved Drumline overlaps none of the `claims` (the free-tail
    ranges other capabilities keep, as place was given them). It shares the decoder with place (a misclassified instruction
    fools both) and does not re-run analyse's reference scan. Returns a summary."""
    lo_slot, hi_slot = facts.slot
    B, A, S = hc.View(before, ldr), hc.View(after, ldr), hc.View(stock_raw, ldr)
    count = len(facts.jump_entries)
    # loader records
    bb, ab = B.blocks, A.blocks
    require(len(ab) == len(bb) + 1, 'hot_code verify: record count')
    key = lambda b: (b['target'], b['count'], b['fill'], b['argument'], b['code'] & 0xff00ffff)
    require([key(b) for b in bb[1:-1]] == [key(b) for b in ab[1:-2]] and key(bb[-1]) == key(ab[-1]), 'hot_code verify: records changed')
    require(key(bb[0])[:2] == key(ab[0])[:2] and ab[0]['argument'] == len(after) - 16, 'hot_code verify: FIRST record')
    home = int(rep['drumline']['moved_to'], 16)
    new = ab[-2]
    require(new['target'] == home and new['count'] == facts.home_bytes and not new['fill'], 'hot_code verify: home record')
    require(int(rep['drumline']['module_end'], 16) <= home and home + facts.home_bytes <= facts.module[1],
            'hot_code verify: home outside the free tail')
    for lo, hi in claims:
        require(not (lo < home + facts.home_bytes and home < hi), 'hot_code verify: home overlaps a claim at %#x' % lo)
    for b, c in zip(bb[1:-1], ab[1:-2]):
        if b['fill']:
            continue
        x = before[b['offset'] + 16:b['offset'] + 16 + b['count']]
        y = after[c['offset'] + 16:c['offset'] + 16 + c['count']]
        if x != y:
            for i in range(len(x)):
                if x[i] != y[i]:
                    addr = b['target'] + i
                    ok = (lo_slot <= addr < hi_slot or facts.method_slot <= addr < facts.method_slot + 4 or
                          any(int(m, 16) + 2 <= addr < int(m, 16) + 6 for m in rep['drumline']['module_loads']) or
                          facts.jump_table <= addr < facts.jump_table + 4 * count or
                          any(int(s, 16) <= addr < int(s, 16) + 8 for s in rep['entry_jumps']) or
                          any(int(d['at'], 16) <= addr < int(d['at'], 16) + 8 for d in rep.get('direct_calls', [])))
                    require(ok, 'hot_code verify: byte changed outside the overlay at %#x' % addr)

    # Drumline home
    moved, original = A.read(home, hi_slot - lo_slot), S.read(lo_slot, hi_slot - lo_slot)
    diffs = {i for pc in facts.near_calls for i in range(pc - lo_slot, pc - lo_slot + 4)}
    require(all(moved[i] == original[i] for i in range(len(moved)) if i not in diffs), 'hot_code verify: moved Drumline differs from stock')
    jumps = {t: home + (hi_slot - lo_slot) + 8 * i for i, t in enumerate(facts.near_targets)}
    for pc, target in facts.near_calls.items():
        new_pc = home + pc - lo_slot
        require(call_target(new_pc, A.read(new_pc, 4)) == jumps[target], 'hot_code verify: Drumline call at %#x' % pc)
    for target, at in jumps.items():
        require(A.read(at, 8) == hc.jump_absolute(target), 'hot_code verify: Drumline jump back to %#x' % target)
    require(struct.unpack('<I', A.read(facts.method_slot, 4))[0] == home + facts.method_entry - lo_slot, 'hot_code verify: method slot')
    # The module's whole loads of the render: each was one of stock's render in a module function, and is one
    # of its new place.
    for m in rep['drumline']['module_loads']:
        at = int(m, 16)
        require(facts.module[0] <= at < facts.module[1], 'hot_code verify: module load %#x outside the module' % at)
        n, k, a, _b, _h = hc.decode(B.read, at)
        require(n == 8 and k == 'imm64' and a == facts.method_entry, 'hot_code verify: module load %#x was not of the render' % at)
        n, k, a, _b, _h = hc.decode(A.read, at)
        require(n == 8 and k == 'imm64' and a == home + facts.method_entry - lo_slot,
                'hot_code verify: module load %#x is not of the moved render' % at)
    require(list(struct.unpack('<%dI' % count, A.read(facts.jump_table, 4 * count))) ==
            [home + e - lo_slot for e in facts.jump_entries], 'hot_code verify: jump table')

    # Regions, clones, windows
    regs = rep['regions']
    placed = []
    clone_entries = {}
    for r in regs:
        e, end, base = int(r['entry'], 16), int(r['end'], 16), int(r['clone'], 16)
        placed.append((base, base + end - e))
        for t, v in r['local_bridges'].items():
            placed.append((int(v, 16), int(v, 16) + 8))
        for s in [e] + [int(x, 16) for x in r['subs']]:
            clone_entries[base + s - e] = s
    for t, v in rep['bridges'].items():
        placed.append((int(v, 16), int(v, 16) + 8))
    placed.sort()
    require(all(lo_slot <= lo and hi <= hi_slot for lo, hi in placed), 'hot_code verify: something placed outside the slot')
    require(all(p[1] <= q[0] for p, q in zip(placed, placed[1:])), 'hot_code verify: placed things overlap')
    left = rep.get('left_out', [])
    if pinned is not None:
        planned = [(r['entry'], r['end'], sorted(r.get('subs', []))) for r in pinned['regions']]
        require([(r['entry'], r['end']) for r in left] == [(e, n) for e, n, _s in planned if e in {r['entry'] for r in left}],
                'hot_code verify: the regions left out are not pinned plan regions')
        require([(r['entry'], r['end'], sorted(r['subs'])) for r in regs] ==
                [p for p in planned if p[0] not in {r['entry'] for r in left}],
                'hot_code verify: the regions reported are not the pinned plan regions')
    slot_after = A.read(lo_slot, hi_slot - lo_slot)
    used_bytes = {a for lo, hi in placed for a in range(lo, hi)}
    require(all(slot_after[i] == 0 for i in range(hi_slot - lo_slot) if lo_slot + i not in used_bytes),
            'hot_code verify: bytes in the unused slot')
    bridge_at = {}
    for lo, hi in placed:
        if hi - lo == 8:
            n, k, t, _b, _h = hc.decode(A.read, lo)
            if k == 'jumpa':
                bridge_at[lo] = t
    fixed = {int(f['at'], 16): f for f in rep['fixups']}
    nfix = 0
    for r in regs:
        e, end, base = int(r['entry'], 16), int(r['end'], 16), int(r['clone'], 16)
        size = end - e
        orig, cl = B.read(e, size), A.read(base, size)
        info_o = hc.region(B.read, e, end)
        info_c = hc.region(A.read, base, base + size)
        require(not info_o['errors'] and not info_c['errors'],
                'hot_code verify: region %#x decode: %s %s' % (e, info_o['errors'][:2], info_c['errors'][:2]))
        require(sorted(p - e for p in info_o['ins']) == sorted(p - base for p in info_c['ins']),
                'hot_code verify: clone %#x decodes differently' % e)
        mask = set()
        for pc, k, t in info_o['out']:
            npc = base + pc - e
            nk = info_c['ins'][npc]
            if k in ('call', 'jumpl', 'jumps'):
                dest = nk[2]
                if dest in clone_entries:
                    require(clone_entries[dest] == t, 'hot_code verify: transfer at %#x reaches the wrong clone' % npc)
                else:
                    require(bridge_at.get(dest) == t, 'hot_code verify: transfer at %#x: no bridge to %#x' % (npc, t))
                mask.update(range(pc - e, pc - e + nk[0])); nfix += 1
                require(npc in fixed, 'hot_code verify: unreported fix-up at %#x' % npc)
            elif k in ('calla', 'jumpa'):
                dest = nk[2]
                if dest != t:
                    require(dest in clone_entries and clone_entries[dest] == t,
                            'hot_code verify: absolute transfer at %#x redirected wrongly' % npc)
                    mask.update(range(pc - e, pc - e + 8)); nfix += 1
        require(all(orig[i] == cl[i] for i in range(size) if i not in mask), 'hot_code verify: clone %#x differs from its original' % e)
        for s in [e] + [int(x, 16) for x in r['subs']]:
            require(A.read(s, 8) == hc.jump_absolute(base + s - e), 'hot_code verify: entry window %#x' % s)
            require(B.read(s, 8) == S.read(s, 8), 'hot_code verify: entry window %#x was not stock' % s)
    require(nfix == len(fixed), 'hot_code verify: fix-up count %d, report %d' % (nfix, len(fixed)))
    # A region left out keeps its DDR original as the linked image holds it: no entry jump, no copy.
    for r in left:
        e, end = int(r['entry'], 16), int(r['end'], 16)
        require(A.read(e, end - e) == B.read(e, end - e), 'hot_code verify: region %#x is left out but changed' % e)
        require(e not in clone_entries.values(), 'hot_code verify: region %#x is left out but copied' % e)
    # Direct calls from listed stock L1 callers to the clones.
    orig_to_clone = {s: c for c, s in clone_entries.items()}
    reported = {int(d['at'], 16): d for d in rep.get('direct_calls', [])}
    seen = set()
    for dc in rep.get('direct_callers', []):
        lo, hi = int(dc['caller'], 16), int(dc['end'], 16)
        require(facts.l1_code[0] <= lo < hi <= facts.l1_code[1] and (hi <= lo_slot or hi_slot <= lo),
                'hot_code verify: direct caller %#x' % lo)
        ib, ia = hc.region(B.read, lo, hi), hc.region(A.read, lo, hi)
        require(not ib['errors'] and not ia['errors'], 'hot_code verify: direct caller %#x decode' % lo)
        require(sorted(ib['ins']) == sorted(ia['ins']), 'hot_code verify: direct caller %#x decodes differently after' % lo)
        for pc, k, t in ib['out']:
            if k in ('calla', 'jumpa') and t in orig_to_clone:
                require(pc in reported, 'hot_code verify: direct call %#x not reported' % pc)
                d = reported[pc]
                require(d['kind'] == k and int(d['target'], 16) == t and int(d['via'], 16) == orig_to_clone[t],
                        'hot_code verify: direct call %#x report' % pc)
                require(B.read(pc, 8) == S.read(pc, 8), 'hot_code verify: direct call %#x was not stock' % pc)
                n, ka, ta, _b, _h = hc.decode(A.read, pc)
                require(n == 8 and ka == k and ta == orig_to_clone[t], 'hot_code verify: direct call %#x after: %s %s' % (pc, ka, ta))
                require(A.read(pc, 8) == hc.enc_abs(0xde00 if k == 'calla' else 0xdc00, orig_to_clone[t]),
                        'hot_code verify: direct call %#x bytes' % pc)
                seen.add(pc)
        diff = [lo + i for i, (x, y) in enumerate(zip(B.read(lo, hi - lo), A.read(lo, hi - lo))) if x != y]
        require(all(any(p <= x < p + 8 for p in seen) for x in diff), 'hot_code verify: direct caller %#x: an unreported change' % lo)
    require(seen == set(reported), 'hot_code verify: direct calls reported outside the listed callers')
    require(set(rep['entry_jumps']) == {hex(s) for s in clone_entries.values()}, 'hot_code verify: entry jumps')
    return dict(regions=len(regs), cloned_bytes=sum(int(r['end'], 16) - int(r['entry'], 16) for r in regs),
                slot_used=rep['slot_used'], entry_jumps=len(rep['entry_jumps']), bridges=len(rep['bridges']),
                fixups=nfix, direct_calls=len(seen), drumline_home=hex(home), checks='all passed')


def module_render_loads(view, facts, home, render):
    """The module's whole loads (`Rn = imm32`, decoded as such) of `render`, the moved render's address, in the module
    reservation outside the moved group's own record `home`: the loads place pointed there (module_loads)."""
    lo, hi = facts.module
    return sorted({at for k, at, _v in hc.references(view, {render}, []) if k == 'imm64' and lo <= at < hi and
                   not home['target'] <= at < home['target'] + home['count'] and
                   hc.decode(view.read, at)[1] == 'imm64'})


def unplace(image, plan, profile):
    """The image the step started from, from one it made with `plan` (as place left it): the moved group back in the
    slot from its loader record, its near calls as stock has them; each entry window back from its copy in the slot,
    the copy's transfers pointed where the original's go; each direct call back to its entry; the module's whole loads
    of the render back to stock's render; the method slot and
    jump table back to stock's values; and the group's record (the last before FINAL) dropped. Recovery reads stock
    from it (builder/core.mjs recoverFirmware, which does the same with builder/hot_code.mjs unplace)."""
    facts = Facts(profile)
    lo_slot, hi_slot = facts.slot
    view = hc.View(image, ldr)
    first, home = view.blocks[0], view.blocks[-2]
    require(len(view.blocks) > 2 and not home['fill'] and home['count'] == facts.home_bytes,
            'not an image the hot_code step made: its last record is not the moved group')
    moved = image[home['offset'] + 16:home['offset'] + 16 + home['count']]
    slot = bytearray(moved[:hi_slot - lo_slot])
    for pc, target in facts.near_calls.items():
        slot[pc - lo_slot:pc - lo_slot + 4] = hc.enc_pcrel24(0xe300, pc, target)

    def jump_into_slot(at):
        _n, k, t, _b, _h = hc.decode(view.read, at)
        require(k == 'jumpa' and lo_slot <= t < hi_slot, 'no jump into the slot at %#x' % at)
        return t

    def copied(at):
        _n, k, t, _b, _h = hc.decode(view.read, at)
        return k == 'jumpa' and lo_slot <= t < hi_slot
    # A region the build left out (place's leave_out) has no entry jump: it holds the bytes the step started from.
    regions = [(int(r['entry'], 16), int(r['end'], 16), [int(s, 16) for s in r.get('subs', [])]) for r in plan['regions']
               if copied(int(r['entry'], 16))]
    clone_of = {jump_into_slot(s): s for e, _end, subs in regions for s in [e] + subs}
    out = bytearray(image)

    def put(address, payload):
        for o, lo, n in view.pieces(address, len(payload)):
            out[o:o + n] = payload[lo - address:lo - address + n]
    for e, end, subs in regions:
        base, size = jump_into_slot(e), end - e
        code = bytearray(view.read(base, size))
        info = hc.region(view.read, base, base + size)
        require(not info['errors'], 'the copy of %#x does not decode: %s' % (e, info['errors'][:2]))
        for pc, k, t in info['out']:
            at = pc - base
            if k in ('call', 'jumpl', 'jumps'):
                original = clone_of.get(t)
                if original is None:
                    _n, kind, original, _b, _h = hc.decode(view.read, t)
                    require(kind == 'jumpa' and lo_slot <= t < hi_slot, 'the copy of %#x: no bridge at %#x' % (e, t))
                code[at:at + (2 if k == 'jumps' else 4)] = (hc.enc_jumps(e + at, original) if k == 'jumps' else
                                                            hc.enc_pcrel24(0xe300 if k == 'call' else 0xe200, e + at, original))
            elif k in ('calla', 'jumpa') and t in clone_of:
                code[at:at + 8] = hc.enc_abs(0xde00 if k == 'calla' else 0xdc00, clone_of[t])
        windows = {s - e + i for s in [e] + subs for i in range(8)}
        original = view.read(e, size)
        require(all(code[i] == original[i] for i in range(size) if i not in windows),
                'the copy of %#x differs from its original outside the entry windows' % e)
        for s in [e] + subs:
            put(s, bytes(code[s - e:s - e + 8]))
    for d in plan.get('direct_calls', []):
        info = hc.region(view.read, int(d['caller'], 16), int(d['end'], 16))
        for pc, k, t in info['out']:
            if k in ('calla', 'jumpa') and t in clone_of:
                put(pc, hc.enc_abs(0xde00 if k == 'calla' else 0xdc00, clone_of[t]))
    # The module's whole loads of the render, which place pointed at its new place (module_loads), back to stock's.
    # Only a rebuild that makes this image again is accepted, so a load named here that place did not point can only
    # fail the recovery, never pass a wrong one.
    render = home['target'] + facts.method_entry - lo_slot
    for at in module_render_loads(view, facts, home, render):
        put(at + 2, struct.pack('<2H', facts.method_entry >> 16, facts.method_entry & 0xffff))
    put(facts.method_slot, struct.pack('<I', facts.method_entry))
    put(facts.jump_table, struct.pack('<%dI' % len(facts.jump_entries), *facts.jump_entries))
    put(lo_slot, bytes(slot))
    out = out[:home['offset']] + out[home['offset'] + 16 + home['count']:]
    return header(0x5004, first['target'], 0, len(out) - 16) + bytes(out[16:])


def applied_edits(view, patch_profile):
    """The stock address of every hook or fixed-byte edit the build applied (its bytes in the image, not stock's)."""
    return sorted(int(p['address'], 16) for p in patch_profile['patches'] if p['kind'] in EDIT_KINDS and
                  p['after'] != p['before'] and view.read(int(p['address'], 16), p['length']).hex() == p['after'])


def translate_plan(plan, profile, orig_stock, base_stock):
    """Translate a stock-addressed hot-code plan for the full-memory layout, verifying every
    region against original stock before re-hashing its moved base bytes."""
    from . import full_memory
    place = full_memory.place_for(profile)
    out = copy.deepcopy(plan)
    for r in out['regions']:
        oe, oend = int(r['entry'], 16), int(r['end'], 16)
        require(hashlib.sha256(orig_stock.read(oe, oend - oe)).hexdigest() == r['stock_sha256'],
                'hot_code region %#x: stock does not hold the plan\'s bytes' % oe)
        me = place(oe)
        mend = me + (oend - oe)
        r['entry'] = hex(me)
        r['end'] = hex(mend)
        if 'subs' in r:
            r['subs'] = [hex(place(int(s, 16))) for s in r['subs']]
        for d in r.get('dismissed', ()):
            for key in ('at', 'value', 'witness'):
                if key in d:
                    d[key] = hex(place(int(d[key], 16)))
        r['stock_sha256'] = hashlib.sha256(base_stock.read(me, mend - me)).hexdigest()
    for d in out.get('direct_calls', ()):
        oc, oend = int(d['caller'], 16), int(d['end'], 16)
        mc = place(oc)
        d['caller'] = hex(mc)
        d['end'] = hex(mc + (oend - oc))
    return out


def run(linked, stock_raw, elf, plan_path, profile, patch_profile, claims=(), orig_stock_raw=None):
    """The step: pin the collection's plan to this build, place, verify. Returns (image, record): the record
    holds the pinned plan, the report and the verification, as the package keeps them."""
    fm = profile.get('full_memory')
    hot_profile = dict(profile, reserved_bytes=fm['pool_base'] - profile['module_base'], table_bytes=0) if fm and 'pool_base' in fm else profile
    facts = Facts(hot_profile)
    plan = read_plan(plan_path, hot_profile)
    symbols, functions = elf_symbols(elf), elf_functions(elf)
    if fm and 'pool_base' in fm:
        symbols['__extensions_reserved_end'] = fm['pool_base']
    view, stock = hc.View(linked, ldr), hc.View(stock_raw, ldr)
    if fm:
        require(orig_stock_raw is not None, 'Full-memory hot_code requires original stock image')
        plan = translate_plan(plan, hot_profile, hc.View(orig_stock_raw, ldr), stock)
    pinned, pins = pin(plan, view, stock, facts, patch_profile, symbols, functions)
    plan_sha256 = hashlib.sha256(Path(plan_path).read_bytes()).hexdigest()
    objects = map_objects(Path(elf).with_suffix('.map'))
    try:
        image, report = place(linked, stock_raw, symbols, functions, pinned, facts, objects,
                              applied_edits(view, patch_profile), claims)
    except LeftOut as refused:
        # The module holds something the Drumline move cannot be proved safe with: the build goes on without the step,
        # its image the linked one byte for byte (the builder does the same, builder/hot_code.mjs hotCodeStep).
        print('WARNING: hot_code left out of this build, which runs as without it: %s' % refused)
        return linked, dict(format='opxy-hot-code-record/1', plan_sha256=plan_sha256, pinned=pinned, pins=pins,
                            left_out=str(refused))
    checked = verify(linked, image, stock_raw, report, facts, pinned, claims)
    for r in report['left_out']:
        hits = ['%s pattern at %s%s' % (k, at, ''.join(' in %s' % o for s, e, o in objects if s <= int(at, 16) < e)[-80:])
                for k, at, _v in r['hits'][:3]]
        print('WARNING: hot_code leaves stock region %s out of L1 code in this build (it stays in DDR, as without the '
              'step): the image could reach it other than through its entry: %s' % (r['entry'], '; '.join(hits)))
    record = dict(format='opxy-hot-code-record/1', plan_sha256=plan_sha256,
                  pinned=pinned, pins=pins, report=report, verification=checked)
    return image, record
