"""The module memory a build links for: the reviewed standard reservation, or the reviewed
experimental larger one the browser builder offers (profile `experimental_memory`).

The experimental layout grows the reservation to 3936 KiB (about 3.84 MiB) by taking
1888 KiB more from the stock application heap, which shrinks from 18 MiB to 16544 KiB
(about 16.2 MiB). Every size is a whole number of 16 KiB steps (LAYOUT_STEP), so the
module base keeps its offset within 16 KiB: sections pad alike and module data maps to
the same data-cache sets in every layout. Only the module base and
the immediates of the two heap edits change (builder/core.mjs expandedProfile); the
relocated tables, hooks and every other edit stay where the reviewed profile puts them.
Less heap for the stock OS is untested under heavy use, so this is opt-in and always
labelled experimental. A standard build is unchanged by it: same profile, same linker
script, same package bytes (tests/test_experimental_memory.py).
"""
import copy
import re

from . import stock_tables
from .formats import require

STANDARD, EXPANDED = 'standard', 'expanded'
# The step every layout size is a whole number of (builder/core.mjs LAYOUT_STEP).
LAYOUT_STEP = 16 * 1024
CHOICES = (STANDARD, EXPANDED)
# The derived linker script a build at the larger layout writes beside its objects, as the
# release check's GNU reference links do (tools/check_browser_kit.mjs).
EXPANDED_SCRIPT = 'opxy-1.2.1-experimental-memory.ld'


def library_bytes(owners, size_of):
    """Subset of the existing SDK allocation, before alignment. One entry per linked object."""
    totals = dict(sdk_tables=0, machine_modules=0)
    for name, owner in owners.items():
        if owner is None:
            if name.startswith('sdk/runtime/_opxy_'):
                totals['sdk_tables'] += size_of(name)
            elif name.startswith('sdk/modules/'):
                totals['machine_modules'] += size_of(name)
    return totals


def expanded_profile(profile):
    """The reviewed experimental larger layout (builder/core.mjs expandedProfile), applied independently."""
    x = profile.get('experimental_memory')
    require(isinstance(x, dict) and set(x) == {'module_base', 'reserved_bytes', 'heap_after'} and
            isinstance(x['heap_after'], str) and re.fullmatch('[0-9a-f]{16}', x['heap_after']) is not None,
            'Experimental memory layout is inconsistent')
    # Checked here too, with the stock instruction decoder, rather than trusted.
    opcode, heap = stock_tables.decode('imm32', bytes.fromhex(x['heap_after']))
    heaps = [p for p in profile['patches'] if p['kind'] == 'heap']
    end = profile['module_base'] + profile['reserved_bytes']
    step = LAYOUT_STEP
    require(len(heaps) == 2 and
            all(type(x[k]) is int for k in ('module_base', 'reserved_bytes')) and
            (profile['module_base'] - profile['heap_fill_base']) % step == 0 and
            x['reserved_bytes'] > profile['reserved_bytes'] and x['reserved_bytes'] % step == 0 and
            x['module_base'] + x['reserved_bytes'] == end == profile['heap_fill_base'] + profile['heap_fill_bytes'] and
            profile['heap_fill_base'] < x['module_base'] and heap == x['module_base'] - profile['heap_fill_base'] and
            heap % step == 0 and profile['reserved_bytes'] % step == 0 and
            all(stock_tables.decode('imm32', bytes.fromhex(p['before'])) == (opcode, profile['heap_fill_bytes']) and
                stock_tables.decode('imm32', bytes.fromhex(p['after'])) == (opcode, profile['module_base'] - profile['heap_fill_base'])
                for p in heaps), 'Experimental memory layout is inconsistent')
    expanded = copy.deepcopy(profile)
    del expanded['experimental_memory']  # the derived profile is the layout itself
    expanded.update(module_base=x['module_base'], reserved_bytes=x['reserved_bytes'])
    for patch in expanded['patches']:
        if patch['kind'] == 'heap':
            patch['after'] = x['heap_after']
    return expanded


def memory_profile(profile, memory):
    """The profile a build links for: the reviewed one itself for standard memory."""
    require(memory in CHOICES, f'Memory must be one of {", ".join(CHOICES)}')
    return profile if memory == STANDARD else expanded_profile(profile)


def memory_of(profile, reviewed):
    """Which layout a profile from memory_profile is."""
    return STANDARD if profile['module_base'] == reviewed['module_base'] else EXPANDED


def memory_line(profile):
    """The linker script's module region for a profile, as tools/check_browser_kit.mjs writes it."""
    return (f"MEMORY {{ MODULE (rwx) : ORIGIN = 0x{profile['module_base']:x}, "
            f"LENGTH = 0x{profile['reserved_bytes'] - profile['table_bytes']:x} }}")


def linker_text(reviewed_script, reviewed, profile):
    """The reviewed linker script with only its module region moved and grown for `profile`."""
    standard = memory_line(reviewed)
    require(reviewed_script.count(standard) == 1, 'Linker module region differs from the profile')
    return reviewed_script.replace(standard, memory_line(profile))


def mib_name(size):
    """A byte count in MiB to two decimals, trailing zeros dropped, as the builder names sizes (4030464 is
    3.84 MiB, the earlier 3981312 is 3.8 MiB and 4194304 is 4 MiB)."""
    return f"{round(size / (1024 * 1024), 2):g} MiB"


def summary(profile):
    """The label every larger-memory build carries: its size, and that it is experimental."""
    return (f"{mib_name(profile['reserved_bytes'])} experimental memory ({(profile['reserved_bytes'] - profile['table_bytes']) // 1024} KiB for "
            f"machines; the stock application heap shrinks by the same amount, so the OS may be unstable under heavy use)")
