"""Every SDK source names a stock L1 code address (the profile's l1_code) only in a whole form.

tests/test_stock_l1_loads.py compiles the SDK units whose source is a fixed file and reads their objects; headers
and the units that only some builds link (the users of telemetry/xy_stock.hpp, for one) are read here, at the
source, so that no SDK source can bring a split load back: every
integer literal in l1_code, in any file under sdk/, must be the address argument of `stock_whole<Function,
address>()` (C++) or the immediate of a whole register load `Rn = address;` (assembly), and no assembly loads an
L1 page as a high half (`Rn.H = page`). Comments are not read. The old forms stay only as the `.else` of `.ifdef
OPXY_HOT_CODE` in assembly (profiling.s) and the `#else` of `#if defined(OPXY_HOT_CODE)` in C++
(telemetry/xy_stock.hpp), which builds without the hot_code capability compile as before; the whole form is the
other side, read as any line. (In C++ stock_whole itself compiles as before without OPXY_HOT_CODE.)
"""
import json
import re
import unittest

from tooling.pipeline import ROOT

PROFILE = json.loads((ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))
SOURCES = ('.cpp', '.hpp', '.h', '.inc', '.s', '.S', '.cc')
LITERAL = re.compile(r'(?<![\w.])(0[xX][0-9a-fA-F]+|\d+)[uUlL]*(?![\w.])')


def l1_literals(text, assembly, l1):
    """[(line number, line)] of every literal of `text` naming an address in l1 = (lo, hi) outside a whole form,
    and every assembly high-half load of an L1 page."""
    lo, hi = l1
    pages = set(range(lo >> 16, ((hi - 1) >> 16) + 1))
    bad = []
    state = None   # 'on' inside `.ifdef OPXY_HOT_CODE` (`#if defined(OPXY_HOT_CODE)`), 'off' in its `.else`
    for n, line in enumerate(text.splitlines(), 1):
        code = line.split('//')[0] if not assembly else re.split(r'//|/\*', line)[0]
        directive = code.strip()
        if directive == ('.ifdef OPXY_HOT_CODE' if assembly else '#if defined(OPXY_HOT_CODE)') and state is None:
            state = 'on'
            continue
        if directive == ('.else' if assembly else '#else') and state == 'on':
            state = 'off'
            continue
        if directive == ('.endif' if assembly else '#endif') and state is not None:
            state = None
            continue
        if state == 'off':
            continue
        for m in LITERAL.finditer(code):
            value = int(m[1], 16) if m[1][:2] in ('0x', '0X') else int(m[1], 10)
            if assembly:
                if value in pages and re.search(r'\.[hH]\s*=\s*$', code[:m.start()]):
                    bad.append((n, line.strip()))
                elif lo <= value < hi and not re.fullmatch(r'\s*[RP][0-7]\s*=\s*' + re.escape(m[0]) + r'\s*;\s*', code):
                    bad.append((n, line.strip()))
            elif lo <= value < hi and not re.search(r'stock_whole\s*<[^;]*,\s*$', code[:m.start()]):
                bad.append((n, line.strip()))
    return bad


class StockL1Sources(unittest.TestCase):
    L1 = tuple(int(v, 16) for v in PROFILE['l1_code'])

    def test_the_rule_reads_every_spelling(self):
        refused = ['stock<void()>(0x11a00ec0)();', 'reinterpret_cast<Sender>(0x11a00ec0u)(a);',
                   'take(295702208u);', 'const u32 table[] = {0x11A06D28};']
        accepted = ['stock_whole<void(), 0x11a00ec0u>()();', 'stock_whole<Sender,0x11a00ec0u>()(a);',
                    'take(0x11a10000u); // 0x11a00ec0 in a comment', 'stock<void()>(0x8d50ee74)();']
        for line in refused:
            with self.subTest(line):
                self.assertEqual(len(l1_literals(line, False, self.L1)), 1)
        for line in accepted:
            with self.subTest(line):
                self.assertEqual(l1_literals(line, False, self.L1), [])
        asm_refused = ['    P0.H = 0x11a0;', '    P0.L = 0x933c; P0.H = 4512;', '    R0 = 0x11a06000 (Z);',
                       '    .long 0x11a0933c']
        asm_accepted = ['    P0 = 0x11a0933c;', '    R3 = 295736124;', '    P0.H = 0x8d50;  // 0x11a0 page']
        for line in asm_refused:
            with self.subTest(line):
                self.assertEqual(len(l1_literals(line, True, self.L1)), 1)
        for line in asm_accepted:
            with self.subTest(line):
                self.assertEqual(l1_literals(line, True, self.L1), [])
        # The halves only as the .else of .ifdef OPXY_HOT_CODE; its .ifdef side is read as any other line.
        split = '    P0.H = 0x11a0;\n    P0.L = 0x933c;\n'
        whole = '    P0 = 0x11a0933c;\n'
        self.assertEqual(l1_literals('.ifdef OPXY_HOT_CODE\n' + whole + '.else\n' + split + '.endif\n', True, self.L1), [])
        for text in ('.ifdef OPXY_HOT_CODE\n' + split + '.else\n' + whole + '.endif\n',
                     '.ifdef OTHER\n    NOP;\n.else\n' + split + '.endif\n',
                     '.ifdef OPXY_HOT_CODE\n.else\n.endif\n' + split):
            with self.subTest(text):
                self.assertEqual(len(l1_literals(text, True, self.L1)), 1)   # the high half
        cast = '    reinterpret_cast<Sender>(0x11a00ec0u)(a);\n'
        self.assertEqual(l1_literals('#if defined(OPXY_HOT_CODE)\n    stock_whole<Sender, 0x11a00ec0u>()(a);\n#else\n' +
                                     cast + '#endif\n', False, self.L1), [])
        for text in ('#if defined(OPXY_HOT_CODE)\n' + cast + '#else\n#endif\n',
                     '#if defined(OTHER)\n#else\n' + cast + '#endif\n', '#ifdef OPXY_HOT_CODE\n#else\n' + cast + '#endif\n'):
            with self.subTest(text):
                self.assertEqual(len(l1_literals(text, False, self.L1)), 1)

    def test_no_sdk_source_names_a_stock_l1_address_but_whole(self):
        found = {}
        files = [p for p in sorted((ROOT / 'sdk').rglob('*')) if p.suffix in SOURCES and p.is_file()]
        for path in files:
            hits = l1_literals(path.read_text(encoding='utf-8', errors='replace'), path.suffix in ('.s', '.S'), self.L1)
            if hits:
                found[path.relative_to(ROOT).as_posix()] = hits
        self.assertEqual(found, {}, 'SDK sources name a stock L1 code address in a split form (load it whole: '
                                    'stock.hpp stock_whole<Function, address>(), or Pn = imm32 in assembly): %s' % found)


if __name__ == '__main__':
    unittest.main()
