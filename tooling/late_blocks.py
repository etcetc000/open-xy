"""The late-block counter's report on the host (sdk/platform/opxy-1.2.1/runtime/LateBlocks.hpp,
docs/profiling.md#late-blocks-while-you-play): a hardware-profiling build sends it after each of
the DSP board's live stage reports while the host subscribes there (command 0x93, route 0x25), every 200 ms
or so.

decode() reads one frame's payload; line() prints one reading, measured from a baseline
reading when given. No device access here: tools/benchmark.py `profile late` does that.
"""
import struct

from .formats import require

COMMAND = 0x9b            # the report's frame command (LateBlocks.hpp kCommand)
MAGIC = 0x314b424c        # "LBK1"
SUBSCRIBE = 0x93          # stock's stage report subscription: payload [enable, page]
RESET_PAGE = 0x80         # page bit 7: the counts start over (LateBlocks.cpp sdk_late_subscribe)
# Frame routes are (source << 4) | destination. Stock's nodes: 2 the host, 1 the GUI board (the one with USB),
# 5 the DSP board. The GUI board's router passes frames for 5 over the bridge between the boards and the DSP
# board's replies for 2 back to USB, and each board's dispatcher keeps the subscriber's source as the reply route.
# The counting (the audio task, the governor) runs on the DSP board, so the subscription goes there.
HOST, GUI, DSP = 2, 1, 5
BOARDS = {GUI: 'GUI board', DSP: 'DSP board'}
SUBSCRIBE_ROUTE = HOST << 4 | DSP
BLOCK_SECONDS = 64 / 44100
# LateBlocks.hpp Counters, in order.
NAMES = ('flags', 'period', 'blocks', 'late', 'absorbed', 'overruns', 'repeats', 'skips', 'behind', 'worst',
          'worst_at', 'last_late', 'last_overrun', 'cut_blocks', 'cut_kills', 'tail_events', 'tail_kills',
          'budget_min', 'slack_blocks', 'unflagged', 'resets', 'budget', 'extra', 'active',
          'relief_cuts', 'relief_kills', 'relief_passed')
# Counts a baseline subtracts; the rest are readings or block indexes.
COUNTS = ('blocks', 'late', 'absorbed', 'overruns', 'repeats', 'skips', 'behind', 'cut_blocks', 'cut_kills',
          'tail_events', 'tail_kills', 'slack_blocks', 'unflagged', 'relief_cuts', 'relief_kills', 'relief_passed')


def decode(payload):
    """One report's words by name; a payload of another kind or size is refused."""
    require(len(payload) == 4 * (1 + len(NAMES)), 'Unexpected late-block report size')
    words = struct.unpack('<%dI' % (1 + len(NAMES)), payload)
    require(words[0] == MAGIC, 'Not a late-block report')
    value = dict(zip(NAMES, words[1:]))
    value['slack'] = bool(value['flags'] & 1)
    value['anchored'] = bool(value['flags'] & 2)
    value['role'] = value['flags'] >> 8 & 0xff
    return value


def subscription(enable, reset=False):
    """(route, command, payload) of the frame that starts (or stops) the DSP board's reports."""
    return SUBSCRIBE_ROUTE, SUBSCRIBE, bytes([1 if enable else 0, RESET_PAGE if enable and reset else 0])


def received(route, payload):
    """A report frame's reading, with the board it came from; counts from any board but the DSP board are refused
    (a report's role byte is 0 on the DSP board, and its frame's source is node 5)."""
    value = decode(payload)
    source = route >> 4
    require(route & 15 == HOST, 'Late-block report not addressed to the host')
    require(source == DSP and value['role'] == 0,
            'Late-block counts from the %s, not the DSP board' % BOARDS.get(source, 'node %d' % source))
    value['board'] = BOARDS[DSP]
    return value


def percent(cycles, period):
    return 100 * cycles / period if period else 0.0


def ago(now, at):
    """Seconds from block index `at` to `now` (both since the counts' last reset); None for none (0)."""
    return None if not at or at > now else (now - at) * BLOCK_SECONDS


def since(reading, baseline):
    """`reading`'s counts from `baseline` (a reading of the same session) on: a host-side reset. The worst
    block and the last-at indexes count only when they fall after the baseline."""
    if baseline is None or baseline['resets'] != reading['resets']:
        return dict(reading)
    value = dict(reading)
    for name in COUNTS:
        value[name] = (reading[name] - baseline[name]) & 0xffffffff
    start = baseline['blocks']
    for name in ('last_late', 'last_overrun', 'worst_at'):
        value[name] = reading[name] - start if reading[name] > start else 0
    if reading['worst_at'] <= start:
        value['worst'] = 0
    value['budget_min'] = reading['budget_min'] if reading['cut_blocks'] != baseline['cut_blocks'] else 0
    return value


def line(value):
    """One reading for the console."""
    seconds = value['blocks'] * BLOCK_SECONDS
    late = value['late']
    if value['slack']:
        absorbed = f"{value['absorbed']} absorbed by the output slack"
    else:
        absorbed = 'absorbed n/a (no output slack delivering)'
    glitches = (f"glitches {value['overruns']} (repeated {value['repeats']}, dropped {value['skips']})"
                if value['anchored'] else 'glitches n/a (no block boundary seen yet)')
    worst = (f"worst block {percent(value['worst'], value['period']):.1f}% ({value['worst']:,} cycles, "
             f"{value['worst_at'] * BLOCK_SECONDS:.1f} s in)" if value['worst'] else 'worst block -')
    last = ago(value['blocks'], value['last_late'])
    last_text = f'last late {last:.1f} s ago' if last is not None else 'no late block'
    governor = (f"governor cuts {value['cut_blocks']} (killed {value['cut_kills']}), "
                f"tail kills {value['tail_kills']} in {value['tail_events']} blocks, budget {value['budget']}"
                f"+{value['extra']}, {value['active']} voices"
                + (f", lowest cut to {value['budget_min']}" if value['budget_min'] else ''))
    if value['relief_cuts'] or value['relief_passed']:
        governor += (f" | overload relief {value['relief_cuts']} (killed {value['relief_kills']}), "
                     f"let {value['relief_passed']} blocks pass")
    return (f"{value.get('board', 'board ?')} {seconds:6.1f} s | late {late} ({absorbed}) | {glitches} | behind {value['behind']} | {worst} | "
            f"{last_text} | {governor}")
