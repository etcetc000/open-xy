"""hot_code's place and verify steps on a tiny synthetic firmware (no compile or link: the "linked" image is
built here): place a pinned plan into it, then verify the result, and see verify refuse an image whose clone,
entry jump or moved group was altered afterwards, and place refuse module code that reaches the moved group.

The firmware: L1 code with a 256-byte group in the slot (its method slot and jump table in data), one stock
code region of NOPs ending in RTS, and a module reservation zero-filled by stock's heap record. The linked
image adds a module record; place moves the group to the reservation's free tail and clones the region into
the slot.
"""
import hashlib
import json
import struct
import subprocess
import unittest

from tooling import hot_code
from tooling.formats import header
from tooling.pipeline import ROOT

L1, SLOT, METHOD, TABLE, CODE, MODULE = 0x11a00000, 0x11a00100, 0x84000000, 0x84000010, 0x8d500000, 0x8d000000
GROUP = struct.pack('<H', 0x0010) * 128            # RTS everywhere: decodable, names nothing
REGION = struct.pack('<H', 0) * 15 + struct.pack('<H', 0x0010)   # NOP x15, RTS: 32 bytes


def image(module=b'', l1=L1, group=GROUP):
    slot = l1 + 0x100
    records = [(l1, bytes(0x100) + group + bytes(0x400 - 0x100 - len(group))),
               (METHOD, struct.pack('<4I', slot, 0, 0, 0) + struct.pack('<I', slot + 4) + bytes(12)),
               (CODE, REGION + bytes(0x100 - len(REGION)))]
    body = header(0x0104, MODULE, 0x10000, 0) + b''.join(header(1, a, len(d), 0) + d for a, d in records)
    if module:
        body += header(4, MODULE, len(module), 0) + module
    body += header(0x8004, 0, 0, 0)
    return header(0x5004, 0x1000, 0, len(body)) + body


PROFILE = dict(module_base=hex(MODULE), reserved_bytes=0x10000, table_bytes=0, firmware_version='synthetic',
               l1_code=[hex(L1), hex(L1 + 0x400)],
               hot_code=dict(slot=[hex(SLOT), hex(SLOT + 0x100)], method_slot=hex(METHOD), method_entry=hex(SLOT),
                             jump_table=hex(TABLE), jump_entries=[hex(SLOT + 4)], near_calls={}, near_targets=[],
                             stock_code=[[hex(CODE), hex(CODE + 0x100)]], group='synthetic'))
PROFILE['module_base'] = MODULE
SYMBOLS = {'__extensions_module_end': MODULE + 0x100, '__extensions_reserved_end': MODULE + 0x10000}
PINNED = {'regions': [dict(entry=hex(CODE), end=hex(CODE + len(REGION)), subs=[],
                           sha256=hashlib.sha256(REGION).hexdigest(), dismissed=[])]}


class PlaceAndVerify(unittest.TestCase):
    def setUp(self):
        self.stock, self.linked = image(), image(bytes(0x100))
        self.facts = hot_code.Facts(PROFILE)
        self.placed, self.report = hot_code.place(self.linked, self.stock, SYMBOLS, frozenset(), PINNED, self.facts)

    def test_a_placed_image_verifies(self):
        self.assertEqual(len(self.report['regions']), 1)
        clone = int(self.report['regions'][0]['clone'], 16)
        self.assertTrue(SLOT <= clone < SLOT + 0x100)
        self.assertEqual(self.report['entry_jumps'], {hex(CODE): hex(clone)})
        hot_code.verify(self.linked, self.placed, self.stock, self.report, self.facts, PINNED)

    def test_verify_refuses_a_home_on_a_claim_on_both_sides(self):
        # A claim (the on-chip loader's moved log ring, say) over the home that place chose without it: verify
        # refuses that image when given the claim; placed with the claim, the home lies below it and verifies.
        # builder/hot_code.mjs verify does the same with the same claim.
        home = int(self.report['drumline']['moved_to'], 16)
        claim = [(home + 4, home + 0x100)]
        with self.assertRaisesRegex(ValueError, 'home overlaps a claim'):
            hot_code.verify(self.linked, self.placed, self.stock, self.report, self.facts, PINNED, claim)
        placed, report = hot_code.place(self.linked, self.stock, SYMBOLS, frozenset(), PINNED, self.facts, claims=claim)
        self.assertLessEqual(int(report['drumline']['moved_to'], 16) + self.facts.home_bytes, claim[0][0])
        hot_code.verify(self.linked, placed, self.stock, report, self.facts, PINNED, claim)
        script = ("import {verify, Facts} from './builder/hot_code.mjs';\n"
                  "import {readLdr} from './builder/core.mjs';\n"
                  "const [linked, placed, stock, report, plan, profile, claims] = JSON.parse(process.argv[1]);\n"
                  "const bytes = x => Uint8Array.from(Buffer.from(x, 'hex')), facts = new Facts(profile);\n"
                  "const run = c => { try { verify(bytes(linked), bytes(placed), bytes(stock), report, facts, plan, readLdr, c);"
                  " return ''; } catch (e) { return e.message; } };\n"
                  "console.log(JSON.stringify([run([]), run(claims)]));")
        result = subprocess.run(['node', '--input-type=module', '-e', script,
                                 json.dumps([self.linked.hex(), self.placed.hex(), self.stock.hex(), self.report, PINNED,
                                             PROFILE, claim])], cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        without, with_claim = json.loads(result.stdout)
        self.assertEqual(without, '')
        self.assertIn('home overlaps a claim', with_claim)

    def tamper(self, address, data):
        view = hot_code.hc.View(self.placed, hot_code.ldr)
        out = bytearray(self.placed)
        for offset, lo, n in view.pieces(address, len(data)):
            out[offset:offset + n] = data[lo - address:lo - address + n]
        return bytes(out)

    def test_module_code_that_loads_an_address_in_the_moved_group_is_refused(self):
        # An LDIMM pair is how GCC loads a constant address. P2 = SLOT + 0x10;
        # CALL (P2) would run a clone (or zeros) once the group has moved: refused, as the 64-bit form is,
        # unless decoding the containing module function shows the pair is never P2's value.
        target = SLOT + 0x10
        code = struct.pack('<6H', 0xe10a, target & 0xffff, 0xe14a, target >> 16, 0x0062, 0x0010)
        live = image(code + bytes(0x100 - len(code)))
        for functions in (frozenset(), frozenset({MODULE})):
            with self.subTest(functions=sorted(functions)), self.assertRaisesRegex(ValueError, 'reference into Drumline'):
                hot_code.place(live, self.stock, SYMBOLS, functions, PINNED, self.facts)

    def test_a_load_whose_high_half_ends_a_hardware_loop_is_refused(self):
        # P1.H = 0x1234; P1.L = lo; LSETUP (top, bottom);
        # top: CALL (P1); NOP; bottom: P1.H = hi; P1.L = 0x0044; RTS. Pass one calls 0x1234:lo, every later
        # pass calls hi:lo, an address in the moved group. The low half loaded straight after the high one
        # is never reached before the loop jumps back, so the pair is live: refused.
        target = SLOT + 0x10
        H = lambda *h: struct.pack('<%dH' % len(h), *h)
        code = bytes(0x40) + (H(0xe149, 0x1234) + H(0xe109, target & 0xffff) + H(0xe0a2, 0x0004) + H(0x0061, 0) +
                              H(0xe149, target >> 16) + H(0xe109, 0x0044) + H(0x0010))
        live = image(code + bytes(0x100 - len(code)))
        with self.assertRaisesRegex(ValueError, 'reference into Drumline'):
            hot_code.place(live, self.stock, SYMBOLS, frozenset({MODULE + 0x40}), PINNED, self.facts)

    def test_a_short_pattern_inside_an_sdk_edits_operand_is_not_a_branch(self):
        # An SDK hook writes CALL.A 0x8d502076 at L1 + 0x20; its operand's low half, at L1 + 0x24, reads as
        # JUMP.S to SLOT + 0x10. The edit's own instruction covers it, so it is accepted for that edit, and
        # refused as a branch without it.
        view = hot_code.hc.View(self.linked, hot_code.ldr)
        out = bytearray(self.linked)
        call = struct.pack('<4H', 0xde00, 0x8d50, 0x2076, 0)
        for offset, lo, n in view.pieces(L1 + 0x20, 8):
            out[offset:offset + n] = call[lo - (L1 + 0x20):lo - (L1 + 0x20) + n]
        hot_code.place(bytes(out), self.stock, SYMBOLS, frozenset(), PINNED, self.facts, edits=[L1 + 0x20])
        with self.assertRaisesRegex(ValueError, 'short branch pattern into Drumline at %#x' % (L1 + 0x24)):
            hot_code.place(bytes(out), self.stock, SYMBOLS, frozenset(), PINNED, self.facts)

    def test_verify_refuses_an_image_altered_after_placing(self):
        clone = int(self.report['regions'][0]['clone'], 16)
        home = int(self.report['drumline']['moved_to'], 16)
        for name, address, data in (('clone byte', clone + 2, b'\x10\x00'), ('entry jump', CODE + 2, b'\x00\x00'),
                                    ('moved group', home + 8, b'\x00\x00'), ('method slot', METHOD, struct.pack('<I', SLOT))):
            with self.subTest(name=name), self.assertRaises(ValueError):
                hot_code.verify(self.linked, self.tamper(address, data), self.stock, self.report, self.facts, PINNED)


H = lambda *h: struct.pack('<%dH' % len(h), *h)
HALF = 'loads P2.H = 0x11a0, the high half of the moved group\'s L1 page'


class Unplace(unittest.TestCase):
    """unplace gives the image place started from, in Python and in the builder (builder/hot_code.mjs), for a region
    whose copy has a call fixed up through a bridge in its entry window."""
    # CALL CODE + 0x40 (outside the region), NOP x13, RTS: 32 bytes.
    CALLING = struct.pack('<HH', 0xe300, 0x0020) + struct.pack('<H', 0) * 13 + struct.pack('<H', 0x0010)

    def setUp(self):
        self.stock = calling_image()
        self.linked = calling_image(bytes(0x100))
        self.plan = {'regions': [dict(entry=hex(CODE), end=hex(CODE + len(self.CALLING)), subs=[],
                                      sha256=hashlib.sha256(self.CALLING).hexdigest(), dismissed=[])]}
        self.placed, self.report = hot_code.place(self.linked, self.stock, SYMBOLS, frozenset(), self.plan, hot_code.Facts(PROFILE))

    def test_python_gives_back_the_linked_image(self):
        self.assertEqual(len(self.report['fixups']), 1)
        self.assertEqual(hot_code.unplace(self.placed, self.plan, PROFILE), self.linked)

    def test_the_builder_gives_back_the_same(self):
        script = ("import {unplace} from './builder/hot_code.mjs';\n"
                  "import {readLdr, header} from './builder/core.mjs';\n"
                  "const [image, plan, profile] = JSON.parse(process.argv[1]);\n"
                  "const out = unplace(Uint8Array.from(Buffer.from(image, 'hex')), plan, profile, {readLdr, header});\n"
                  "console.log(Buffer.from(out).toString('hex'));")
        profile = dict(PROFILE, module_base=MODULE)
        result = subprocess.run(['node', '--input-type=module', '-e', script, json.dumps([self.placed.hex(), self.plan, profile])],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        self.assertEqual(bytes.fromhex(result.stdout.strip()), self.linked)


def calling_image(module=b''):
    """image() with Unplace.CALLING as the stock code region."""
    records = [(L1, bytes(0x100) + GROUP + bytes(0x400 - 0x100 - len(GROUP))),
               (METHOD, struct.pack('<4I', SLOT, 0, 0, 0) + struct.pack('<I', SLOT + 4) + bytes(12)),
               (CODE, Unplace.CALLING + bytes(0x100 - len(Unplace.CALLING)))]
    body = header(0x0104, MODULE, 0x10000, 0) + b''.join(header(1, a, len(d), 0) + d for a, d in records)
    if module:
        body += header(4, MODULE, len(module), 0) + module
    body += header(0x8004, 0, 0, 0)
    return header(0x5004, 0x1000, 0, len(body)) + body


def with_records(module, *records):
    """The linked image with more records after the module's: (target, bytes) stored, (target, count, word) fills."""
    body = image(module)
    final = body[-16:]
    extra = b''.join(header(4, r[0], len(r[1]), 0) + r[1] if len(r) == 2 else header(0x0104, *r) for r in records)
    body = body[16:-16] + extra + final
    return header(0x5004, 0x1000, 0, len(body) + 16) + body


class StrictPage(unittest.TestCase):
    """The module never half-loads the guarded L1 page (hot_code docstring): a high-half immediate load of the
    slot's page anywhere in the module reservation is refused, whatever its register and wherever its low half
    lies, in code, in an operand, in data or in a fill record. A whole (64-bit) load is read exactly instead."""

    def setUp(self):
        self.stock, self.facts = image(), hot_code.Facts(PROFILE)

    def place(self, linked, symbols=SYMBOLS, functions=frozenset(), objects=()):
        return hot_code.place(linked, self.stock, symbols, functions, PINNED, self.facts, objects)

    def test_the_page_is_every_page_the_slot_touches(self):
        self.assertEqual(self.facts.pages, {SLOT >> 16})

    def test_the_l1_code_range_is_stated_once_and_holds_the_slot(self):
        # One copy of the range, at the profile's top level, and the slot inside it.
        self.assertEqual(self.facts.l1_code, (L1, L1 + 0x400))
        repeated = dict(PROFILE, hot_code=dict(PROFILE['hot_code'], l1_code=PROFILE['l1_code']))
        with self.assertRaisesRegex(ValueError, 'repeat l1_code'):
            hot_code.Facts(repeated)
        for name, l1 in (('below', [hex(SLOT + 0x80), hex(L1 + 0x400)]), ('above', [hex(L1), hex(SLOT + 0x80)])):
            with self.subTest(name), self.assertRaisesRegex(ValueError, 'not inside the L1 code range'):
                hot_code.Facts(dict(PROFILE, l1_code=l1))

    def test_a_high_half_of_the_page_in_code_is_refused_without_any_low_half(self):
        code = H(0xe14a, 0x11a0, 0x0010)                       # P2.H = 0x11a0; RTS: no low half anywhere
        with self.assertRaisesRegex(ValueError, HALF):
            self.place(image(code + bytes(0x100 - len(code))))

    def test_a_high_half_of_the_page_in_an_operand_is_refused(self):
        # R0 = 0xe14a (X); IF !CC JUMP: the operand and the next instruction read as P2.H = 0x11a0.
        code = H(0xe120, 0xe14a, 0x11a0, 0x0010)
        with self.assertRaisesRegex(ValueError, HALF):
            self.place(image(code + bytes(0x100 - len(code))))

    def test_a_high_half_of_the_page_in_read_only_data_is_refused(self):
        data = H(0x0010) + bytes(2) + struct.pack('<I', 0x11a0e14a)     # RTS, then a table word
        with self.assertRaisesRegex(ValueError, HALF):
            self.place(image(data + bytes(0x100 - len(data))))

    def test_a_high_half_of_the_page_in_a_fill_record_is_refused(self):
        linked = with_records(bytes(0x100), (MODULE + 0x4000, 0x20, 0x11a0e14a))
        with self.assertRaisesRegex(ValueError, HALF):
            self.place(linked)

    def test_a_whole_load_is_accepted_outside_the_slot_and_refused_inside(self):
        outside = H(0xda0a, 0x11a0, 0x0010, 0, 0x0062, 0x0010)                 # P2 = 0x11a00010; CALL (P2); RTS
        placed, _report = self.place(image(outside + bytes(0x100 - len(outside))))
        self.assertTrue(placed)
        inside = H(0xda0a, 0x11a0, 0x0110, 0, 0x0062, 0x0010)                  # P2 = 0x11a00110: in the slot
        with self.assertRaisesRegex(ValueError, 'reference into Drumline: imm64'):
            self.place(image(inside + bytes(0x100 - len(inside))))

    def test_a_whole_load_of_the_render_in_a_module_function_follows_the_move(self):
        # drumline.cpp's stock_whole of the render (the method slot's entry), as a hot_code build compiles it:
        # P2 = render; CALL (P2); RTS. Decoded from its function, it is pointed at the render's new place, and
        # verify checks it; the same bytes outside any function, or naming another address in the group, are refused.
        code = H(0xda0a, SLOT >> 16, SLOT & 0xffff, 0, 0x0062, 0x0010)
        linked = image(code + bytes(0x100 - len(code)))
        placed, report = self.place(linked, functions=frozenset({MODULE}))
        home = int(report['drumline']['moved_to'], 16)
        self.assertEqual(report['drumline']['module_loads'], [hex(MODULE)])
        after = hot_code.hc.View(placed, hot_code.ldr)
        self.assertEqual(hot_code.hc.decode(after.read, MODULE)[1:3], ('imm64', home))
        self.assertEqual(after.read(MODULE + 8, 4), H(0x0062, 0x0010))
        hot_code.verify(linked, placed, self.stock, report, self.facts, PINNED)
        # unplace points the load back at stock's render: recovery gets back the module the step started from.
        self.assertEqual(hot_code.unplace(placed, PINNED, PROFILE), linked)
        # verify: the load must be the moved render's, and was the render's.
        moved = bytearray(placed)
        for offset, lo, n in after.pieces(MODULE + 4, 2):
            moved[offset:offset + n] = H(0x1234)[lo - (MODULE + 4):lo - (MODULE + 4) + n]
        with self.assertRaisesRegex(ValueError, 'not of the moved render'):
            hot_code.verify(linked, bytes(moved), self.stock, report, self.facts, PINNED)
        with self.assertRaisesRegex(ValueError, 'reference into Drumline: imm64'):
            self.place(linked)                                                 # no function: data, not a load
        operand = H(0xe120) + code                                             # R0 = 0xda0a (X): inside an operand
        with self.assertRaisesRegex(ValueError, 'reference into Drumline: imm64'):
            self.place(image(operand + bytes(0x100 - len(operand))), functions=frozenset({MODULE}))
        other = H(0xda0a, SLOT >> 16, (SLOT + 4) & 0xffff, 0, 0x0062, 0x0010)  # a jump-table entry, not the render
        with self.assertRaisesRegex(ValueError, 'reference into Drumline: imm64'):
            self.place(image(other + bytes(0x100 - len(other))), functions=frozenset({MODULE}))

    def test_the_builder_points_the_render_load_at_the_move_the_same_way(self):
        # builder/hot_code.mjs place and verify on the same image and function starts: the same image and module loads
        # as Python's, and verify refuses the load once it no longer names the moved render.
        code = H(0xda0a, SLOT >> 16, SLOT & 0xffff, 0, 0x0062, 0x0010)
        linked = image(code + bytes(0x100 - len(code)))
        placed, report = self.place(linked, functions=frozenset({MODULE}))
        script = ("import {place, verify, unplace, Facts, sha256Sync, View} from './builder/hot_code.mjs';\n"
                  "import {readLdr, header} from './builder/core.mjs';\n"
                  "const [linked, stock, symbols, functions, plan, profile] = JSON.parse(process.argv[1]);\n"
                  "const bytes = x => Uint8Array.from(Buffer.from(x, 'hex'));\n"
                  "const facts = new Facts(profile), raw = bytes(linked), stockRaw = bytes(stock);\n"
                  "const [image, report] = place(raw, stockRaw, new Map(Object.entries(symbols)), new Set(functions), plan,"
                  " facts, [], {readLdr, header}, sha256Sync, []);\n"
                  "verify(raw, image, stockRaw, report, facts, plan, readLdr);\n"
                  "const view = new View(image, readLdr), moved = image.slice(), at = report.drumline.module_loads.map(Number)[0];\n"
                  "for (const [o, lo, n] of view.pieces(at + 4, 2)) moved.set([0x34, 0x12].slice(lo - at - 4, lo - at - 4 + n), o);\n"
                  "let refused = '';\n"
                  "try { verify(raw, moved, stockRaw, report, facts, plan, readLdr); } catch (e) { refused = e.message; }\n"
                  "const back = unplace(image, plan, profile, {readLdr, header});\n"
                  "console.log(JSON.stringify([Buffer.from(image).toString('hex'), report.drumline.module_loads, refused,"
                  " Buffer.from(back).toString('hex')]));")
        profile = dict(PROFILE, module_base=MODULE)
        result = subprocess.run(['node', '--input-type=module', '-e', script,
                                 json.dumps([linked.hex(), self.stock.hex(), SYMBOLS, [MODULE], PINNED, profile])],
                                cwd=ROOT, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        image_hex, loads, refused, back = json.loads(result.stdout)
        self.assertEqual(bytes.fromhex(image_hex), placed)
        self.assertEqual(loads, report['drumline']['module_loads'])
        self.assertIn('is not of the moved render', refused)
        self.assertEqual(bytes.fromhex(back), linked)

    def test_a_split_load_written_the_old_way_is_refused_and_says_what_to_do(self):
        # sdk_sample_slice_send as GCC compiled a cast integer: P2.H = 0x11a0; R2 = R1 + R3; P2.L = 0x0ec0;
        # CALL (P2); RTS. The next function: P2.H = 0x8d47; P2.L = 0x0110; P2 = [P2]; RTS. Paired by the
        # scan, 0x11a0 and 0x0110 name the slot; no execution makes that value, and none needs proving now.
        send = H(0xe14a, 0x11a0, 0x5099, 0xe10a, 0x0ec0, 0x0062, 0x0010)
        preview = H(0xe14a, 0x8d47, 0xe10a, 0x0110, 0x9152, 0x0010)
        code = send + preview
        symbols = dict(SYMBOLS, sdk_sample_slice_send=MODULE, sdk_sample_slice_preview=MODULE + len(send))
        objects = [(MODULE, MODULE + len(code), 'sdk/drum_controls_stock.o')]
        with self.assertRaises(ValueError) as refused:
            self.place(image(code + bytes(0x100 - len(code))), symbols, frozenset({MODULE, MODULE + len(send)}), objects)
        message = str(refused.exception)
        for part in (HALF, 'at %#x' % MODULE, 'sdk_sample_slice_send+0x0', 'sdk/drum_controls_stock.o',
                     'stock_whole<Function, address>()', 'Pn = imm32'):
            self.assertIn(part, message)

    def test_an_entry_window_pair_the_old_proof_dismissed_is_refused(self):
        # Module code P1.H = 0x8d50; P1.L = 0x3904; P1.H = 0x8d46; P1.L = 0x0002; JUMP (P1): the scan pairs
        # 0x8d50 with 0x0002, the region entry + 2. Two different loads that never meet (the old dead-pair
        # proof dismissed it with the module function as witness); now no LDIMM hit is ever dismissed.
        at = MODULE + 0x40
        code = bytes(0x40) + H(0xe149, CODE >> 16, 0xe109, 0x3904, 0xe149, 0x8d46, 0xe109, (CODE + 2) & 0xffff, 0x0051)
        plan = {'regions': [dict(PINNED['regions'][0], dismissed=[dict(kind='ldimm', at=hex(at), value=hex(CODE + 2),
                                                                         witness=hex(at))])]}
        with self.assertRaisesRegex(ValueError, 'references into entry windows'):
            hot_code.place(image(code + bytes(0x100 - len(code))), self.stock, SYMBOLS, frozenset({at}), plan, self.facts)


# A slot holding an address the compiler builds from a 16-bit immediate and a shift: 0x11a06000 = 36099 (Z) << 13.
L1_SHIFT = 0x11a05e00
SLOT_SHIFT = L1_SHIFT + 0x100
GROUP_SHIFT = struct.pack('<H', 0x0010) * 256        # 0x11a05f00..0x11a06100
PROFILE_SHIFT = dict(PROFILE, l1_code=[hex(L1_SHIFT), hex(L1_SHIFT + 0x400)],
                     hot_code=dict(PROFILE['hot_code'], slot=[hex(SLOT_SHIFT), hex(SLOT_SHIFT + 0x200)],
                                   method_entry=hex(SLOT_SHIFT), jump_entries=[hex(SLOT_SHIFT + 4)]))
SHIFT = r'loads R0 = 0x8d03 \(Z\), which shifted left makes 0x11a06000 inside the moved group'


class ShiftBuilt(unittest.TestCase):
    """GCC builds a constant address whose low 13 bits are zero as `Rx = 36099 (Z);
    Rx <<= 13` (0x11a06000), with no high half and no 64-bit immediate. Every 16-bit immediate load whose value
    shifted left lands in the slot is refused wherever it lies (l1_decode.page_low_loads), the values derived from
    the slot (shift_built), whatever the register, in code, in data and in fills."""

    def setUp(self):
        self.stock, self.facts = image(l1=L1_SHIFT, group=GROUP_SHIFT), hot_code.Facts(PROFILE_SHIFT)

    def place(self, module):
        linked = image(module + bytes(0x100 - len(module)), L1_SHIFT, GROUP_SHIFT)
        return hot_code.place(linked, self.stock, SYMBOLS, frozenset(), PINNED, self.facts)

    def test_the_values_come_from_the_slot(self):
        self.assertEqual(hot_code.hc.shift_built(self.facts.slot), {('Z', 0x8d03)})
        self.assertEqual(hot_code.hc.shift_built((0x11a04748, 0x11a07748)), {('Z', 0x8d03)})   # opxy-1.2.1's slot
        self.assertEqual(hot_code.hc.shift_built(hot_code.Facts(PROFILE).slot), set())       # no such value there
        page_base = hot_code.hc.shift_built((0x11a00000, 0x11a00001))                         # every shift, 1 to 31
        self.assertTrue({('Z', 0x8d00), ('Z', 0x4680), ('X', 0x4680), ('Z', 0x11a0), ('X', 141)} <= page_base)
        self.assertNotIn(('X', 0x8d00), page_base)                                            # 0xffff8d00 << 13

    def test_the_compiled_shift_form_is_refused(self):
        # As GCC compiles take(0x11a06000u): R0 = 36099 (Z); R0 <<= 13; P2 = R0; CALL (P2); RTS.
        with self.assertRaisesRegex(ValueError, SHIFT):
            self.place(H(0xe180, 0x8d03, 0x4f68, 0x3210, 0x0062, 0x0010))

    def test_the_shift_form_is_refused_in_any_register_without_its_shift(self):
        with self.assertRaisesRegex(ValueError, r'loads R3 = 0x8d03 \(Z\)'):
            self.place(H(0xe183, 0x8d03, 0x0010))                     # R3 = 36099 (Z); RTS: no shift anywhere

    def test_the_low_half_form_is_refused(self):
        with self.assertRaisesRegex(ValueError, r'loads R0\.L = 0x8d03, which shifted left makes 0x11a06000'):
            self.place(H(0xe100, 0x8d03, 0x4f68, 0x0010))                # R0.L = 0x8d03; R0 <<= 13; RTS

    def test_the_shift_form_is_refused_in_data_and_in_a_fill(self):
        with self.assertRaisesRegex(ValueError, SHIFT):
            self.place(H(0x0010, 0) + struct.pack('<I', 0x8d03e180))     # RTS, then a table word
        linked = image(bytes(0x100), L1_SHIFT, GROUP_SHIFT)
        body = linked[16:-16] + header(0x0104, MODULE + 0x4000, 0x20, 0x8d03e180) + linked[-16:]
        with self.assertRaisesRegex(ValueError, SHIFT):
            hot_code.place(header(0x5004, 0x1000, 0, len(body) + 16) + body, self.stock, SYMBOLS, frozenset(), PINNED,
                           self.facts)

    def test_values_that_shift_outside_the_slot_are_accepted(self):
        for name, code in (('0x8d04 (Z) << 13 = 0x11a08000', H(0xe180, 0x8d04, 0x4f68, 0x0010)),
                           ('0x8d03 (X) << 13 = 0xf1a06000', H(0xe120, 0x8d03, 0x4f68, 0x0010)),
                           ('0x8d03 shifted into the high half of P2', H(0xe14a, 0x8d03, 0x0010))):
            with self.subTest(name):
                placed, _report = self.place(code)
                self.assertTrue(placed)


if __name__ == '__main__':
    unittest.main()
