# Settings extensions of this SDK

`dev` ("Developer tools") is for developers: a computer reads the screen and state, presses keys
and selects patterns over USB MIDI ([docs/dev-tools.md](../docs/dev-tools.md)). It names one build capability,
`dev_tools`. No release or published kit holds it. The rest of this page is about `cpu`.

`cpu` ("CPU (experimental)") names ten CPU capabilities
([docs/cpu-capabilities.md](../docs/cpu-capabilities.md)):
`block_trims`, `output_slack`, `load_governor`, `pitch_constants`, `fast_helpers`,
`hot_code`, `l2_loader`, `l2_wide`, `l2_data` and `fast_memory`, every one on. It has no
settings: selecting it is the one switch. It is experimental, always.
Like every settings extension it holds only `extension.json`: the SDK owns every
patch site, and the extension only names capabilities. Add it to a collection's
`extensions` (`{"path": ".../extensions/cpu"}`) and build with `sdk.py build`, or
select it in the builder. A build without it has none of them.

`idle` is deprecated and not in `cpu` (docs/cpu-capabilities.md#idle). Its code stays:
a collection can still name it, with `release_floor` for the idle cut, in a settings
extension of its own built with `sdk.py build`; the builder refuses it.

`load_governor` is a plain switch, on when named: stock's governor then acts on a
short mean of the block load, cuts voices from 99 % of its scale (93.8 % of a real
block) instead of 94.5 % (89.6 %), and gives them back under 93 % (88.1 %) instead
of 84.8 % (80.3 %). It never sheds overload that comes in bursts between lighter
blocks: such a project lags or clicks until its load drops
(docs/cpu-capabilities.md lists what it misses). Like every build
capability it is chosen when the firmware is built, by `sdk.py build` or the builder:
`sdk.py settings apply` refuses it.

`pitch_constants` is a plain switch like `load_governor`: stock's note-to-pitch routine
loads its two constants ready-made (about 600 cycles less a call in the simulator, one
call a synth voice start, with every result equal to stock's).

`fast_helpers` links hand-written fill, copy and divide routines in place of the
plain ones. Every native machine calls them; their results are checked against C
in an instruction model, not on silicon (docs/cpu-capabilities.md lists the risks).

With `cpu`, `hot_code` always runs with the SDK's shipped plan for the firmware
(a plan the collection names is ignored), so `cpu` is always fully on; if hot
code cannot be applied, the build stops.

No build capability has a setting. A copy of an older `extension.json` with
`"settings"` (such as `"hot_code": 0`) still loads; `sdk.py build` warns and ignores
the values, so every capability it declares is on.

A collection that wants only some of the capabilities selects them with a settings
extension of its own that names just those, in place of `cpu`.

These two are the SDK's only extensions: others live in repositories of their own and
reach the builder through `catalog/extensions/<id>.json`. `cpu` stays with the SDK
because everything it names is SDK code chosen when the firmware is built; the
release kit carries it as one of the SDK's own (`sdk.py release`).
