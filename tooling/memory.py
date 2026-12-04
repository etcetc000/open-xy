"""The module memory a build links for: the reviewed standard reservation, or the reviewed
experimental larger one the browser builder offers (profile `experimental_memory`).

The experimental layout grows the reservation to 4 MiB by taking 2 MiB more from the
stock application heap, which shrinks from 18 MiB to 16 MiB. Only the module base and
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
CHOICES = (STANDARD, EXPANDED)
# The derived linker script a build at the larger layout writes beside its objects, as the
# release check's GNU reference links do (tools/check_browser_kit.mjs).
EXPANDED_SCRIPT = 'opxy-1.2.1-experimental-memory.ld'


def expanded_profile(profile):
    """The reviewed experimental 4 MiB layout (builder/core.mjs expandedProfile), applied independently."""
    x = profile.get('experimental_memory')
    require(isinstance(x, dict) and set(x) == {'module_base', 'reserved_bytes', 'heap_after'} and
            isinstance(x['heap_after'], str) and re.fullmatch('[0-9a-f]{16}', x['heap_after']) is not None,
            'Experimental memory layout is inconsistent')
    # Checked here too, with the stock instruction decoder, rather than trusted.
    opcode, heap = stock_tables.decode('imm32', bytes.fromhex(x['heap_after']))
    heaps = [p for p in profile['patches'] if p['kind'] == 'heap']
    end = profile['module_base'] + profile['reserved_bytes']
    mib = 1024 * 1024
    require(len(heaps) == 2 and
            all(type(x[k]) is int for k in ('module_base', 'reserved_bytes')) and
            (profile['module_base'] - profile['heap_fill_base']) % mib == 0 and
            x['reserved_bytes'] > profile['reserved_bytes'] and x['reserved_bytes'] % mib == 0 and
            x['module_base'] + x['reserved_bytes'] == end == profile['heap_fill_base'] + profile['heap_fill_bytes'] and
            profile['heap_fill_base'] < x['module_base'] and heap == x['module_base'] - profile['heap_fill_base'] and
            heap % mib == 0 and profile['reserved_bytes'] % mib == 0 and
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


def summary(profile):
    """The label every larger-memory build carries: its size, and that it is experimental."""
    mib = profile['reserved_bytes'] // (1024 * 1024)
    return (f"{mib} MiB experimental memory ({(profile['reserved_bytes'] - profile['table_bytes']) // 1024} KiB for "
            f"machines; the stock application heap shrinks by the same amount, so the OS may be unstable under heavy use)")
