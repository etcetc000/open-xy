"""tooling/l2_escape.py (the l2_loader capability), the proof that a copied table's loaded address stays a load base, on synthetic
disassembly in objdump's format. Each case is one pattern the analysis must accept or refuse."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tooling import l2_escape  # noqa: E402


def module(*functions):
    """objdump -d text: functions [(name, [instruction text, ...])], 4 bytes each from 0x8d000000, 0x100 apart."""
    lines, at = [], 0x8d000000
    for name, body in functions:
        lines.append(f'{at:08x} <{name}>:')
        for k, text in enumerate(body):
            lines.append(f'{at + 4 * k:08x}:\t00 e1 00 00 \t{text};')
        at += 0x100
    return l2_escape.Code('\n'.join(lines))


F, G = 0x8d000000, 0x8d000100
PAIR = ['P2.H = 0x8d20', 'P2.L = 0x1000']          # the pair at F + 0 (high) and F + 4 (low)


def low(code):
    return l2_escape.escapes(code, F + 4 + 2)


def high(code):
    return l2_escape.escapes(code, F + 0 + 2)


class LongCalls(unittest.TestCase):
    def test_scratch_call_or_tail_jump(self):
        for op in ('CALL', 'JUMP'):
            code = module(('f', [PAIR[0], 'R1 = P5', PAIR[1], 'R0 += 0x4', f'{op} (P2)']))
            self.assertEqual(l2_escape.call_pair(code, F, 'P2'), F + 8)

    def test_saved_target_must_be_restored(self):
        body = ['P4.H = 0x8d20', 'P4.L = 0x1000', 'CALL (P4)', 'R1 = SP', 'CALL (P4)']
        restore = ['(R7:4, P5:3) = [SP++]', 'RTS']
        def pair(tail):
            return l2_escape.call_pair(module(('f', body + tail)), F, 'P4')
        self.assertEqual(pair(restore), F + 4)
        self.assertIsNone(pair(['RTS']))
        self.assertIsNone(pair(['[P5] = P4'] + restore))

    def test_other_uses_and_ambiguous_control_flow_are_left_alone(self):
        for text in ('R0 = P2', '[SP + 0x4] = P2', 'P2 = [P3]', 'CALL (P1)', 'JUMP (P3)',
                     'IF CC JUMP 0x8d000100', 'P2.H = 0x1', 'ILLEGAL'):
            with self.subTest(text=text):
                code = module(('f', PAIR + [text, 'CALL (P2)']))
                self.assertIsNone(l2_escape.call_pair(code, F, 'P2'))
        for prefix in ('IF CC JUMP 0x8d000008', 'LSETUP (0x8d000008, 0x8d00000c) LC0 = P1'):
            code = module(('f', [prefix] + PAIR + ['CALL (P2)']))
            self.assertIsNone(l2_escape.call_pair(code, F + 4, 'P2'))


class Escape(unittest.TestCase):
    def test_load_base_only_is_proven(self):
        code = module(('f', PAIR + ['R0 = [P2 + 0x4]', 'P1 = P2 + P0', 'R1 = W[P1++] (Z)', 'I0 = P1',
                                    'R2 = [I0++]', 'CC = P1 < P2', 'RTS']))
        self.assertIsNone(low(code))
        self.assertIsNone(high(code))

    def test_store_into_state_escapes(self):
        code = module(('f', PAIR + ['R1 = P2', '[P5 + 0x94] = R1', 'RTS']))
        self.assertIn('stored', low(code))

    def test_call_argument_and_return_escape(self):
        # The callee leaves it in R0, so the caller returns it.
        self.assertIn('result register at a return', low(module(('f', PAIR + ['R0 = P2', 'CALL 0x8d000100', 'RTS']),
                                                                 ('g', ['RTS']))))
        self.assertIn('result register at a return', low(module(('f', PAIR + ['R0 = P2', 'RTS']))))

    def test_a_callee_that_only_reads_its_argument_keeps_it(self):
        # The callee reads through the address and clears R0 before returning: the address never outlives the call.
        reads = ('g', ['P0 = R1', 'R2 = [P0 + 0x8]', 'R0 = 0 (X)', 'R1 = R0', 'RTS'])
        self.assertIsNone(low(module(('f', PAIR + ['R1 = P2', 'CALL 0x8d000100', 'R0 = [P2]', 'RTS']), reads)))
        # Through a second callee too.
        g = ('g', ['LINK 0x0', 'CALL 0x8d000200', 'R0 = 0 (X)', 'UNLINK', 'RTS'])
        h = ('h', ['P0 = R1', 'R3 = [P0]', 'R0 = 0 (X)', 'R1 = R0', 'RTS'])
        self.assertIsNone(low(module(('f', PAIR + ['R1 = P2', 'CALL 0x8d000100', 'RTS']), g, h)))

    def test_a_callee_that_lets_its_argument_escape(self):
        call = ('f', PAIR + ['R1 = P2', 'CALL 0x8d000100', 'RTS'])
        stored = low(module(call, ('g', ['[P5 + 0x10] = R1', 'R0 = 0 (X)', 'RTS'])))
        self.assertIn('argument register at a call', stored)
        self.assertIn('stored', stored)
        returned = low(module(call, ('g', ['R0 = R1', 'RTS'])))
        self.assertIn('result register at a return', returned)          # the caller returns it in turn
        # A copy the callee leaves in R0 or R1 is followed on in the caller: read through, it stays proven; stored,
        # it escapes there.
        back = ('g', ['R0 = R1', 'RTS'])
        self.assertIsNone(low(module(('f', PAIR + ['R1 = P2', 'CALL 0x8d000100', 'P0 = R0', 'R3 = [P0]', 'R0 = 0 (X)',
                                                   'R1 = R0', 'RTS']), back)))
        self.assertIn('stored', low(module(('f', PAIR + ['R1 = P2', 'CALL 0x8d000100', '[P5] = R0', 'R0 = 0 (X)',
                                                         'R1 = R0', 'RTS']), back)))
        # A cycle of calls, and an indirect call, keep the table in DDR.
        cycle = low(module(call, ('g', ['LINK 0x0', 'CALL 0x8d000100', 'R0 = 0 (X)', 'UNLINK', 'RTS'])))
        self.assertIn('cycle', cycle)
        self.assertIn('argument register at a call', low(module(('f', PAIR + ['R1 = P2', 'CALL (P3)', 'RTS']))))
        # A callee entered other than at its start, or not a whole function, fails closed.
        self.assertIn('no whole function', low(module(('f', PAIR + ['R1 = P2', 'CALL 0x8d000104', 'RTS']),
                                                      ('g', ['NOP', 'R0 = 0 (X)', 'RTS']))))

    def test_a_frame_address_is_not_followed_into_a_callee(self):
        # Rule b: a callee given an address of the frame could read a spilled copy through it, which no flow follows.
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'R0 = SP', 'R0 += 0x10', 'CALL 0x8d000100',
                                          'P0 = [SP + 0x18]', 'R0 = [P0]', 'UNLINK', 'RTS'])
        g = ('g', ['P0 = R0', 'R1 = [P0]', 'R0 = 0 (X)', 'R1 = R0', 'RTS'])
        self.assertIn('rule b fails', low(module(f, g)))

    def test_redefinition_by_both_halves_kills(self):
        code = module(('f', PAIR + ['R0 = [P2]', 'P2.H = 0x7fff', 'P2.L = 0x8000', 'R7 = P2', '[P5] = R7', 'RTS']))
        self.assertIsNone(low(code))
        self.assertIsNone(high(code))

    def test_one_half_rewritten_still_escapes(self):
        code = module(('f', PAIR + ['P2.H = 0x7fff', 'R7 = P2', '[P5] = R7', 'RTS']))
        self.assertIn('stored', low(code))

    def test_zero_extended_low_half_form(self):
        code = module(('f', ['R0 = 0x1000 (Z)', 'R0.H = 0x8d20', 'P1 = R0', 'R2 = [P1]', '[P5] = R0', 'RTS']))
        self.assertIn('stored', l2_escape.escapes(code, F + 2))

    def test_fail_closed(self):
        self.assertIn('indirect jump', low(module(('f', PAIR + ['R0 = [P2]', 'JUMP (P1)', 'RTS']))))
        self.assertIn('cannot decode', low(module(('f', PAIR + ['ILLEGAL', 'RTS']))))
        self.assertIn('middle of another function', low(module(('f', PAIR + ['R0 = [P2]', 'JUMP.S 0x8d000104']),
                                                                ('g', ['NOP', 'RTS']))))
        entered = module(('f', PAIR + ['R0 = [P2]', 'RTS']), ('g', ['JUMP.S 0x8d000008', 'RTS']))
        self.assertIn('entered other than at its start', low(entered))
        self.assertIn('unclassified', low(module(('f', PAIR + ['FOO P2', 'RTS']))))

    def test_a_switch_dispatch_follows_its_cases(self):
        # The pair names a jump table; the dispatch `P2 = P1 + (P2 << 2); P2 = [P2]; JUMP (P2)` goes to the cases at
        # +0x14 and +0x1c (Code.dispatch, tooling/l2_loader.py dispatch). Without them it fails closed.
        def switch(case_a, case_b, before=()):
            body = ['P1.H = 0x8d20', 'P1.L = 0x1000', *before, 'P2 = P1 + (P2 << 0x2)', 'P2 = [P2]', 'JUMP (P2)',
                    *case_a, *case_b]
            return module(('f', body)), F + 4 + 2
        code, site = switch(['R0 = [P1]', 'RTS'], ['R0 = 0x0 (X)', 'RTS'])
        self.assertIn('indirect jump', l2_escape.escapes(code, site))
        code.dispatch[F] = {F + 0x14, F + 0x1c}
        self.assertIsNone(l2_escape.escapes(code, site))
        # A case that stores the address: followed into the case, it escapes.
        code, site = switch(['R0 = [P1]', 'RTS'], ['[P5] = P1', 'RTS'])
        code.dispatch[F] = {F + 0x14, F + 0x1c}
        self.assertIn('stored', l2_escape.escapes(code, site))
        # The address in an argument register at the jump (it may be an indirect tail call): refused.
        code, site = switch(['RTS', 'RTS'], ['RTS', 'RTS'], before=['R0 = P1'])
        code.dispatch[F] = {F + 0x18}
        self.assertIn('argument register at an indirect jump', l2_escape.escapes(code, site))
        # A jump through the table's address itself (into the table, not through one of its words): refused.
        code = module(('f', ['P1.H = 0x8d20', 'P1.L = 0x1000', 'JUMP (P1)', 'RTS', 'RTS']))
        code.dispatch[F] = {F + 0xc, F + 0x10}
        self.assertIn('indirect jump through a tainted register', l2_escape.escapes(code, F + 4 + 2))
        # PC-relative: never followed.
        code = module(('f', ['P1.H = 0x8d20', 'P1.L = 0x1000', 'R0 = [P1]', 'JUMP (PC + P2)', 'RTS']))
        code.dispatch[F] = {F + 0x10}
        self.assertIn('indirect jump', l2_escape.escapes(code, F + 4 + 2))

    def test_loop_back_to_before_the_store(self):
        # The store comes first in the text; the address reaches it only around the loop.
        code = module(('f', ['LSETUP(0x8d000004, 0x8d000010) LC0 = P0', '[P5] = R1'] + PAIR + ['R1 = P2', 'RTS']))
        self.assertIn('stored', l2_escape.escapes(code, F + 0xc + 2))

    def test_spill_with_own_frame_is_proven(self):
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'CALL 0x8d000100', 'P0 = [SP + 0x18]', 'R0 = [P0]',
                                          'UNLINK', 'RTS'])
        g = ('g', ['LINK 0x0', 'R0 = [FP + 0x8]', 'UNLINK', 'RTS'])        # owns the 12-byte home area only
        self.assertIsNone(l2_escape.escapes(module(f, g), F + 8 + 2))

    def test_spill_inside_the_callee_argument_area_escapes(self):
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0xc] = P2', 'CALL 0x8d000100', 'UNLINK', 'RTS'])
        g = ('g', ['LINK 0x0', 'R0 = [FP + 0x14]', 'UNLINK', 'RTS'])       # reads its first stack argument
        self.assertIn("callee's argument area", l2_escape.escapes(module(f, g), F + 8 + 2))

    def test_spill_refused_when_the_frame_address_escapes(self):
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'R0 = SP', 'CALL 0x8d000100', 'UNLINK', 'RTS'])
        g = ('g', ['LINK 0x0', 'UNLINK', 'RTS'])
        self.assertIn('rule b fails', l2_escape.escapes(module(f, g), F + 8 + 2))

    def test_spill_reload_retaints(self):
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'P2 = 0x0 (X)', 'R3 = [SP + 0x18]', '[P5] = R3',
                                          'UNLINK', 'RTS'])
        self.assertIn('stored', l2_escape.escapes(module(f), F + 8 + 2))

    def test_spill_unknown_callee_area_escapes(self):
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'CALL (P1)', 'UNLINK', 'RTS'])
        self.assertIn('argument area is unknown', l2_escape.escapes(module(f), F + 8 + 2))
        g = ('g', ['R0 = [SP + 0xc]', 'RTS'])                               # no LINK, reads [SP + k]: unreadable
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'CALL 0x8d000100', 'UNLINK', 'RTS'])
        self.assertIn('cannot be read', l2_escape.escapes(module(f, g), F + 8 + 2))


class FailClosed(unittest.TestCase):
    """Eight ways an address could leave unseen (operand shapes an earlier model accepted), two cases each; then
    the operand model's fail-closed stance."""

    def at(self, functions, offset=0):
        return l2_escape.escapes(module(*functions), F + offset + 4 + 2)

    # 1. Every destination of a multi-clause instruction.
    def test_1_dual_destination(self):
        self.assertIn('stored', self.at([('f', PAIR + ['R1 = P2', 'R0 = R1 + R4, R3 = R1 - R4', '[P5] = R3', 'RTS'])]))
        self.assertIn('stored', self.at([('f', PAIR + ['R1 = P2', 'R3 = R4 - R5, R0 = R4 + R1', '[P5] = R0', 'RTS'])]))

    # 2. Accumulators written as a pair or inside an expression.
    def test_2_accumulator_side_writes(self):
        self.assertIn('stored', self.at([('f', PAIR + ['R1 = P2', 'A1:0 = R1 * R4 (IS)', 'R3 = A0.W', '[P5] = R3',
                                                       'RTS'])]))
        self.assertIn('stored', self.at([('f', PAIR + ['R1 = P2', 'R6 = (A0 += R1.L * R4.L)', 'R3 = A0.W',
                                                       '[P5] = R3', 'RTS'])]))

    # 3. A spill reloaded through a formed frame address; a frame address stored into the frame (rule b).
    def test_3_spill_and_formed_frame_addresses(self):
        self.assertIn('stored', self.at([('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'P0 = SP', 'P0 += 0x18',
                                                                       'R3 = [P0]', '[P5] = R3', 'UNLINK', 'RTS'])],
                                         4))
        self.assertIn('a frame address stored',
                      self.at([('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'P0 = SP', 'P0 += 0x10',
                                                             '[SP + 0x14] = P0', 'R0 = [P0]', 'UNLINK', 'RTS'])], 4))

    # 4. A callee that reads its stack arguments SP-relative (with a LINK, too).
    def test_4_callee_reads_sp_relative(self):
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x10] = P2', 'CALL 0x8d000100', 'UNLINK', 'RTS'])
        g = ('g', ['[--SP] = (R7:4)', 'LINK 0x0', 'P0 = [SP + 0x28]', '[P5] = P0', 'UNLINK', '(R7:4) = [SP++]', 'RTS'])
        self.assertIn('cannot be read', self.at([f, g], 4))
        g = ('g', ['LINK 0x0', 'R0 = W[SP + 0x2c] (Z)', 'UNLINK', 'RTS'])
        f = ('f', ['LINK 0x20'] + PAIR + ['[SP + 0x40] = P2', 'CALL 0x8d000100', 'UNLINK', 'RTS'])
        self.assertIn('cannot be read', self.at([f, g], 4))

    # 5. Falling through a function's last instruction (into the next function, or out of a loop at the end).
    def test_5_fall_through(self):
        self.assertIn('falls through', self.at([('f', PAIR + ['R1 = P2']), ('g', ['[P5] = R1', 'RTS'])]))
        self.assertIn('falls through', self.at([('f', PAIR + ['LSETUP(0x8d00000c, 0x8d000010) LC0 = P0',
                                                              'R0 = [P2++]', 'R1 = R1 + R0'])]))

    # 6. A loop counter set from the address.
    def test_6_loop_counter(self):
        self.assertIn('stored', self.at([('f', PAIR + ['LSETUP(0x8d000010, 0x8d000010) LC0 = P2', 'NOP', 'NOP',
                                                       'R3 = LC0', '[P5] = R3', 'RTS'])]))
        self.assertIn('stored', self.at([('f', PAIR + ['LSETUP(0x8d000010, 0x8d000010) LC1 = P2 >> 0x1', 'NOP',
                                                       'NOP', 'R3 = LC1', '[P5] = R3', 'RTS'])]))

    # 7. A post-modify by a tainted index makes the base an address too.
    def test_7_post_modify_index(self):
        self.assertIn('stored', self.at([('f', PAIR + ['R0 = [P1 ++ P2]', '[P5] = P1', 'RTS'])]))
        self.assertIn('stored', self.at([('f', PAIR + ['M0 = P2', 'R0 = [I0 ++ M0]', 'R3 = I0', '[P5] = R3',
                                                       'RTS'])]))

    # 8. Half or byte reloads of a spilled slot.
    def test_8_partial_reload(self):
        self.assertIn('stored', self.at([('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'R3 = W[SP + 0x1a] (Z)',
                                                                       'W[P5] = R3', 'UNLINK', 'RTS'])], 4))
        self.assertIn('stored', self.at([('f', ['LINK 0x20'] + PAIR + ['[SP + 0x18] = P2', 'R3 = B[SP + 0x19] (Z)',
                                                                       'B[P5] = R3', 'UNLINK', 'RTS'])], 4))

    def test_parallel_issue_and_mirror(self):
        # A slot-2 store reads R1 from before slot 1 rewrites it (proven by the earlier model too; kept).
        self.assertIn('stored', self.at([('f', PAIR + ['R1 = P2', 'R1 = R3 + R4 (NS) || [P5] = R1 || NOP', 'RTS'])]))
        # A compare against a DDR pointer is allowed by design (no address leaves).
        self.assertIsNone(self.at([('f', PAIR + ['R0 = [P5]', 'CC = P2 == P0', 'RTS'])]))

    # The stance: an instruction the operand model does not classify refuses while ANY taint is live, whether or not
    # it names a tainted register (its operands are not trusted to be what its syntax shows).
    def test_unknown_instruction_refuses_while_live(self):
        for unknown in ['SAA (R1:0, R3:2)', 'BITMUX (R0, R1, A0)', 'R0 = FOO R1', 'R0 = [P0 + P1]',
                        'R0.L = CC = BXORSHIFT (A0, R1)']:
            self.assertIn('not in the operand model', self.at([('f', PAIR + ['R0 = [P2]', unknown, 'RTS'])]), unknown)
        # Before the pair, or after the taint is dead, it does not matter.
        self.assertIsNone(self.at([('f', PAIR + ['R0 = [P2]', 'P2 = 0x0 (X)', 'SAA (R1:0, R3:2)', 'RTS'])]))

    def test_system_registers_and_sp(self):
        self.assertIn('system register', self.at([('f', PAIR + ['RETI = P2', 'RTS'])]))
        self.assertIn('system register', self.at([('f', PAIR + ['SP = P2', 'RTS'])]))

    def test_model_reads_real_forms(self):
        # Forms gcc emits that the model must classify (not refuse): negative offsets, branch prediction, LSETUP
        # from FP, compares, MAC with options, multi-push.
        code = [('f', ['[--SP] = (R7:4, P5:3)'] + PAIR + ['R0 = [P2 + -0x4]', 'R1 = W[P2 + -0x200] (X)',
                                                          'CC = R0 < R1 (IU)', 'IF CC JUMP 0x8d00001c (BP)',
                                                          'A0 = R0.L * R1.L (IS)', 'R2.L = (A0 += R0.L * R1.L)',
                                                          'LSETUP(0x8d000028, 0x8d000028) LC0 = FP',
                                                          'R3 = [P2++]', '(R7:4, P5:3) = [SP++]', 'RTS'])]
        self.assertIsNone(self.at(code, 4))


if __name__ == '__main__':
    unittest.main()
