"""The hooks that find a machine by its number, run in the instruction model (blackfin_model.py) from their own text:
stock's record lookups (registration_stock.cpp.in) and the drum predicate (drum_hooks.s). That the sites are hooked, and
what they replace, is test_stock_tables.py's; that stock goes on from there is seen on the device or in an emulator."""
import unittest

from blackfin_model import MASK, Machine, expand
from tooling import stock_tables as tables
from tooling.definitions import ROOT

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
SAVE = (PLATFORM / 'runtime/hook.s').read_text(encoding='utf-8')
MODS, SLOTS = 0x10000, 4
STOCK_RECORDS, MOD_RECORDS, MEMORY = 0x2000, 0x4000, 0x1000
# What each hook stands for: stock's instructions there, to the getter's end for one that is jumped to.
STOCK = dict(
    page='R2 = {base}; R0 *= R1; R0 = R2 + R0; P1 = R0; R0 = [P1 + 12]; RTS;',
    name='R2 = {base}; R0 *= R1; R0 = R2 + R0; R0 += 16; RTS;',
    valid='R2 = {base}; RTS;',
    add='P0 = {base}; RTS;',
    parameter='R1 = {base}; RTS;',
    factory='P0 = {base}; RTS;',
    bound='R1 = {bound}; CC = R0 < R1; RTS;',
    factory_bound='R1 = {bound}; CC = R1 <= R0; RTS;',
    set_bound='R0 = {bound}; CC = R0 <= R7 (IU); RTS;')
IN_R7 = ('add', 'parameter', 'set_bound')


def base(number):
    """As recordBase (ModNumbers.hpp), whose own test is fixtures/registration.cpp."""
    if number < MODS:
        return STOCK_RECORDS
    return (MOD_RECORDS + 48 * min(number - MODS, SLOTS) - 48 * number) & MASK


def run(text, label, registers, **links):
    machine = Machine(text, MEMORY, 0x6000, **links)
    for at in range(0, len(machine.memory), 4):
        machine.memory[at:at + 4] = (0x5e000000 + at).to_bytes(4, 'little')
    machine.call(label, **registers)
    return {name: value for name, value in machine.reg.items() if name[0] in 'RP' or name in ('FP', 'SP')}, machine.cc


class RecordHooks(unittest.TestCase):
    def test_each_does_what_stocks_instructions_do_with_the_numbers_own_table(self):
        source = (PLATFORM / 'runtime/registration_stock.cpp.in').read_text(encoding='utf-8')
        text = expand(source[source.index('asm(R"(') + 7:source.index(')");')]) + '\n' + SAVE
        for site in tables.NUMBER_SITES:
            kind, what = site.symbol.split('_', 2)[1:]
            limit = lambda number: 0x7fffffff if number >= MODS else site.table.count
            for number in (0, 5, site.table.count, MODS, MODS + 2, MODS + SLOTS, 0x7ffffffe):
                with self.subTest(site.symbol, number=number):
                    # The register the site doesn't have the number in has another machine's.
                    other = MODS + 1 if number != MODS + 1 else 5
                    registers = dict(R0=other, R7=number) if what in IN_R7 else dict(R0=number, R7=other)
                    if what in ('page', 'name'):
                        registers['R1'] = 48
                    stock = STOCK[what].format(base=base(number), bound=limit(number))
                    self.assertEqual(
                        run(text, site.symbol, registers, compiled={f'sdk_{kind}_base': base, f'sdk_{kind}_limit': limit}),
                        run('stock: ' + stock, 'stock', registers))


class DrumPredicate(unittest.TestCase):
    def test_the_project_reader_gets_stocks_answer_for_the_files_numbers(self):
        # Slot 2 has a kit in this session. In the file being read its number can be any machine's.
        tail = """stock_drum_classify_tail:
            IF CC JUMP none; CC = R0 == 3; IF CC JUMP kit; R1 = 4 (X); CC = R0 == 4; IF !CC JUMP none;
            kit: UNLINK; R0 = 1 (X); RTS;
            none: UNLINK; R0 = 0 (X); RTS;"""
        text = expand('\n'.join((PLATFORM / name).read_text(encoding='utf-8') for name in
                                ('runtime/hook.inc', 'drum/drum_hooks.s'))) + '\n' + tail + '\n' + SAVE
        symbols = dict(sdk_mod_marks=0x1004, sdk_mod_mark_count=0x1008,
                       sdk_drum_possible=0x2000)

        def answers(label):
            found = []
            for number in (2, 3, 4, 18, MODS + 2, MODS + 3, MODS + 0x102, MODS + 0x103):
                machine = Machine(text, MEMORY, 0x6000, symbols=symbols,
                                  compiled=dict(sdk_drum_alias=lambda n: 4 if n in (MODS + 2, MODS + 0x102, MODS + 0x103) else n))
                # A mark for each of 0x103 slots: the last one's kit, and a number past them.
                machine.store(symbols['sdk_mod_marks'], 4, 0x3000)
                machine.store(symbols['sdk_mod_mark_count'], 4, 0x103)
                for at in (2, 0x102, 0x103):
                    machine.store(0x3000 + at, 1, 1)
                found.append(machine.call(label, R0=number).get('R0'))
            return found
        self.assertEqual(answers('extensions_drum_classify'), [0, 1, 1, 0, 1, 0, 1, 0])
        self.assertEqual(answers('extensions_drum_classify_file'), [0, 1, 1, 0, 0, 0, 0, 0])


if __name__ == '__main__':
    unittest.main()
