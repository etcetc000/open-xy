"""Loadable synths, package format 4 (docs/loadable-standard.md, docs/loadable.md).

A build that names synths with `--loadable <id>` leaves them out of the base: each
machine's voice adapter, sources and native routines are linked apart, against the
finished module's symbols, into the audio part of a self-describing machine file (xymod)
`<id>.xymod`, and its display unit into the file's GUI part. The base has no per-machine
code or data for them on either role: at its synth init the audio role reads
`settings.json` and `state.json`, loads each enabled file into a slot and registers the
engine with its slot's number. The GUI role prepares the same slots, registers each from
the file's descriptor and draws its page through the GUI part (LoadGui.hpp).

A part is linked twice, DELTA apart, keeping the link's relocations (`ld -q`). Every
relocation the image holds becomes a fix-up relative to its base: the part itself, a
request block (the voice array and shared state, in sections of their own), or an
import (an SDK routine the runtime's export table binds, sdk/abi/exports.json). Every
byte that differs between the links must be one of them. `place` (reference_loader.py)
is the reference loader; the device's (`place_file` in LoadFile.hpp) follows it check for check.
"""
