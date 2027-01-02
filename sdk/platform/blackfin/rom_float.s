/* ROM float (SDK 1.34, docs/api.md#rom-float): the entries a machine declaring
 * "romFloat": 1 calls for its single-precision float operations and maths
 * functions. The build renames that machine's own references to them
 * (tooling/rom_float.py); no other machine's code is changed. Only a build
 * with such a machine links this unit, and every loader base, for the
 * machines loaded from files (docs/loadable.md).
 *
 * Each entry jumps to the chip's boot ROM routine whose address the link
 * defines from the profile (boot_rom, opxy_boot_rom_<name>). A machine's code
 * is too far from the ROM for a relative call, so it calls the entry, which
 * leaves the caller's frame and return address as they were: the routine
 * returns straight to the machine. The routines take their arguments in R0
 * and R1 and return R0, as the GNU helpers they replace do; P1 is scratch in
 * the GNU ABI. The stack each routine takes is the profile's boot_rom record;
 * what it preserves is in docs/abi-1.2.1.md#boot-rom-float-routines.
 */
.section .text

.macro ROM_ENTRY name
.align 2
.global opxy_rom_\name
.type opxy_rom_\name, STT_FUNC
opxy_rom_\name:
    P1.L = opxy_boot_rom_\name;
    P1.H = opxy_boot_rom_\name;
    JUMP (P1);
.size opxy_rom_\name, .-opxy_rom_\name
.endm

ROM_ENTRY addsf3
ROM_ENTRY subsf3
ROM_ENTRY mulsf3
ROM_ENTRY divsf3
ROM_ENTRY floatsisf
ROM_ENTRY floatunsisf
ROM_ENTRY fixsfsi
ROM_ENTRY fixunssfsi
ROM_ENTRY sqrtf
ROM_ENTRY sinf
ROM_ENTRY logf
ROM_ENTRY log10f
