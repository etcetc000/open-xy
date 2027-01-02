# OP-XY 1.2.1 firmware contract

How the SDK integrates machines into stock OP-XY OS 1.2.1. This is a
reverse-engineered, version-bound contract for SDK maintainers, not a
manufacturer ABI; machine authors need only the [engine API](api.md).

[The firmware profile](../profiles/opxy-1.2.1.json) is the single source
both the Python SDK and the browser builder read: stock and tool hashes, the
reservation and its table bytes, identity ranges, stock catalog insertion
offsets and every edit. Heap, table and text edits carry their replacement bytes; a
hook names the module symbol it calls or jumps to, and each build computes and
verifies its bytes. The builder pins the profile digest. Stock
addresses live beside the code that uses them: the adapter templates in
`sdk/platform/opxy-1.2.1/`,
[`stock_tables.py`](../tooling/stock_tables.py) and
[`firmware.py`](../tooling/firmware.py). This page says what they mean.

Only platform units and SDK-generated adapters can import stock symbols.
Both linkers check each object's imports before they combine references. A
machine or extension cannot obtain access through another unit in the build.

Compiled code names a stock address in SDRAM (`84000000` and up) by the link-time symbol
`stock_<eight hex digits>` (`OPXY_STOCK(8d4d2910)` in C++, `stock_8d4d2910` in assembly,
[`StockSymbol.hpp`](../sdk/platform/opxy-1.2.1/runtime/StockSymbol.hpp)), never by a number
(`tests/test_stock_symbols.py`). Both linkers define each symbol a link imports at its
address (`tooling/native/services.py` `stock_symbols`, `builder/core.mjs` `stockSymbols`);
either takes a function that places an address elsewhere. Code calls a stock function through
a register, as before. A `.xymod` file names an address in the chip's L1 and L2 memory the same way, and reaches the boot
ROM's float routines through the base's exports; the packer refuses one that holds either address as a number
([imports](loadable.md#the-file)). Elsewhere L1 and L2 addresses, the boot ROM and registers stay numbers.

## What a build changes

The input is decrypted stock `os.ldr` 1.2.1
(`60358afd…b52f`, pinned in the profile). An encrypted `.tfw` or any other
version is rejected. The output differs from stock in exactly these places:

| Change | Edits | Purpose |
| --- | --- | --- |
| Reservation | 2 | Shrinks the application heap by 2 MiB (20 MiB to 18 MiB); the module lives in the freed tail. The builder's experimental 3.84 MiB option writes 16544 KiB instead (profile `experimental_memory`: reservation 3936 KiB from `0x8d0f8380`; [builder](builder.md#capacity-and-machine-numbers)) |
| Boot log | 1 | The GUI board's log-sink switch (`8400ea65`, a data byte) goes from 1 to 0, so its log lines are not forwarded over the SPI bridge to the audio board. With forwarding on, a slow audio board at boot lets the GUI's log fill the bridge's 32 KB ring, and stock asserts in `comm_spibridge.cpp` on the splash (seen on several builds, intermittently). The only loss is that diagnostic log copy; not yet shown on a device to stop the crash |
| Voice limiter | 3 | Stock's voice limiter passes over voices that already died, so it cuts a sounding one instead ([Voice limiter](#voice-limiter)) |
| Voice recount | 2 | The note-on's and the budget cut's recount of the voice pool run with interrupts masked, so the audio task can't make the count too high ([Voice recount](#voice-recount)) |
| Overload relief | 1 | The audio task's wait for the next block boundary; when it left the rest of the processor under 1/32 of the time for 64 blocks, it takes voices off stock's budget until there is, and with none left to take lets a late boundary pass ([Overload relief](#overload-relief)) |
| Hooks | 5 | Branches from the synth initializer, both screen factories and both catalog-insertion calls into SDK startup code |
| Sample dispatch | 2 | Recognizes owned SDK sample registrations and selects the stock sampler's (page 2) or multisampler's (page 7) audio payload |
| Preset serialization | 1 | Includes owned sample engines in sample-file and slice-region export while preserving the saved engine identity |
| Sampler page | 9 | Shows an owned page-2 engine's track as the stock sampler's page, with its one sample in region 0 for every key |
| Sample analysis | 10 | Schedules bounded background work, snapshots committed assignments, releases cached analysis and reports progress |
| Drum-page services | 29 | Routes controls, source audition, assignment, waveform projection and held-pad slice/copy/paste and multi-edit actions |
| Synthesis drum transport | 19 | Classifies owned drum kits for per-key editing, lookup, note start, project load, preset persistence and the track menu's scramble while retaining their registered engine IDs |
| Send slot | 1 | Clears a send's 480 bytes before stock builds an effect there ([send effects](#send-effects)); linked with a send effect and in every loader base |
| Per-key sends | 6, one the track call | Lets a drum kit's keys follow the track's FX I and FX II sends or send their own amounts; linked only with a `padMix` kit or a `drumline_page` extension |
| Track stages | the track call | Runs a synth's [track stage](machines/synth.md#track-stage) on its tracks' voice sums ([track stage](#track-stage)); linked with a synth declaring `trackStage` and in every loader base |
| Step locks of a kit's Shift fields | 3 | Notes the [step-lock handle](#step-lock-handles) the sequencer's lock pass applied, and adds that step's locks for the played key to its pan, level, pad controls and sends when its note starts, or a synth's [Shift row](#a-synths-shift-row) locks to its live words; linked only with a `padMix` kit, a Shift-row synth or a `drumline_page` extension |
| A kit's amp envelope | 1 | Wraps the drum renderer's filter-envelope step for each voice to publish the voice's note-off to its adapter; linked only with a kit declaring [`ampEnvelope`](#the-drum-kit-controls) or `trackEnvelope` |
| A kit's track envelope page | 2 | Answers stock's drum test as a synth's at M2's page choice and the envelope page's tabs, so a `trackEnvelope` kit's M2 is the synth ADSR page; linked only with such a kit |
| Drumline's second page | 2 | Shows stock Drumline's second page and wraps its voices' render for an extension's per-hit processor and settings; linked only with a [`drumline_page` extension](extensions/drumline-page.md) |
| Keyboard octaves | 1 | Publishes the track keyboard octave for sample engines, drum kits and note players |
| Note players | 8 | Routes owned player construction, project loading, controllers, enum editing, a paged player's encoder 4 click and names |
| Player project state | none | Writes and reads the companion's `open-xy.players` through the project companion's save and load hooks, and gives each track's player its saved bytes at its first build after the project is published (the lifecycle service's entries); linked only in a [loader base](loadable.md#note-players) or with a player declaring [`projectState`](#players-project-state) |
| Player lifecycle | `8c0af380` (the menu's default words), `8d598aaa` (project publication); two of the note players' hooks | Enters its own handlers at the factory and turn hooks: lifecycle words and kept states for each build of a player, the menu's words kept per player, every SDK player rebuilt for a newly active project, and a one-page player's shift row in parameter words 4..7; linked only in a [loader base](loadable.md#note-players) or with a player declaring [`controlUpdates`, `lifecycle` or `saveShift`](#players-lifecycle) |
| Recorder | 6 | Recognizes owned sample engines when the stock recorder selects, releases and saves a pad, and assigns completed recordings to owned pads |
| Relocated tables | 21 + 1 hook | Moves the effect records (63), engine records (256) and screen slots (256) into the last 16 KiB of the reservation; the engine validity check's 7-bit bound is a call (`sdk_engine_bound`) that compares against 256 |
| Screen order | 2 | Paints a selected owned synth page before stock overlays, and a page-2 sample engine's own screen right after the sampler's page it covers |
| Sample screen controls | 5 | Routes the sampler page's encoder turns on its engine page (the instrument page word 0) to a page-2 sample engine's own controls through stock's parameter editor, or, for each encoder its `stockShift` names, the Shift turn to one of stock's own eight turns (or a window of two) by replaying it through the page's handler (`8c0b12e4`) as stock's encoder, with the handler's Shift test (`8c0b13e6`) answered for that row, leaving its envelope, filter and LFO pages' turns to stock, saves those edits as a synth's, and keeps them where stock sets a sampler's eight words to neutral: at project load and when a stored track is copied back |
| Synth and effect controls | 8 | Lets an encoder press on an owned synth's or send effect's page select an alternate parameter, which its turns, titles and values then follow; scales fine turns on owned synth and send-effect pages; steps owned enums one choice per detent; names owned enums' choices, and an owned effect's division values on the send page; extends the track menu's scramble to an owned synth's alternates; turns, names and captions a synth's [Shift row](#a-synths-shift-row) while Shift is held |
| LFO destinations | 15 | Selects and modulates all declared engine parameters on owned instrument machines with five to eight parameters, using their assigned encoder icons |
| Display note releases | 2 | Observes both stock note-off map updates while preserving their original calls |
| Project companions | 7 | Writes a [companion](projects.md) after every project save, maps a project's machine numbers through its companion on every load, gives track control machines what they kept after every load (and nothing after a new project), and shows companions beside projects over MTP |
| DSP block hook | 1 | After the DSP callback for each block (`8c0c6ffe`) calls `sdk_dsp_block` (`DspBlock.cpp`), which arms the output slack (`OutputSlack.hpp`). Nothing is shown or reported; [`output_slack` capability](cpu-capabilities.md#output_slack) only |
| Aux Brain | 3 | Maps each note start's pitch on the MIDI and CV aux tracks through stock's Brain, and sends the same pitch at its release and retrigger cut ([Aux Brain](#aux-brain)); [`aux_brain` capability](extensions.md#aux-brain) only |
| Developer tools | 1 | Answers a computer's requests of types `0xd0` to `0xd3` over USB MIDI and passes every other one to stock ([Developer tools](#developer-tools)); [`dev_tools` capability](dev-tools.md) only |
| Diagnostic benchmark | 1 | Extends explicit command 0xc8 with the selected machines; no normal-playback callbacks added |
| Per-voice profiling | 10 optional (11 with `block_trims`) | Bypasses diagnostic timing in both stock voice renderers, and (with [`block_trims`](cpu-capabilities.md#block_trims)) the audio loop's per-track monitor-tap timer, when built with profiling off |
| Track control | 6 | Runs a synth's track control once per GUI tick, after stock's own call at that site, notes encoder edits, lets it play notes and take its own encoder turns, shows its overlays as parameter values, and keeps overlays off a parameter a step's lock holds (three lock writes) |
| Audio floor | 3 | The LFO evaluator's pass check without its two DDR calls ([LFO pass check](#lfo-pass-check)); the tape track's playback and mixing skipped while the tape is silent ([idle tape](#idle-tape)); exact, with [`block_trims`](cpu-capabilities.md#block_trims) |
| Aux tracks | 13 | Lets a track control machine take over aux track 12 (CV): its chooser on Shift + M1 (the effect list on the sends), its presets on Shift + track key, its page on M1, its parameter names on the LFO's destinations, its own LFO whichever track is selected, and CV and gate kept silent; four MTP allowlist edits show the user's aux presets |
| Aux Shift menu | 1 shared | Reuses the existing Shift + M1 dispatch for aux machine choices and the optional input-monitoring preference |
| Automatic input envelope | 1 optional | Fades only live-input scratch before dry/FX additions, preserving manual monitoring and stock protection |
| Preset scan | 2 | Hides factory presets whose engine the build does not install; finds packs and their presets without listing every sample ([presets](#presets)) |
| Startup label | 1 | Shows `OPEN <version>-1.2.1` at boot, `<version>` from [`VERSION`](../VERSION), through the stock startup text renderer |
| Device identity | 1, and the global parameter receiver call | Reads the [device identity](api.md#device-identity) on the GUI processor and sends it to the audio processor ([device identity](#device-identity)); linked only with a machine declaring `"deviceIdentity": 1` or `"deviceSeed": 1`, and in every [loader base](loadable.md#a-machines-part) |
| Extension events | 8 | Observes live input, stock transport and queued controls for extensions, lets a Record double-tap owner edit notes through stock editing and undo, and lets an extension add [USB host drivers](#usb-host-drivers) while the host stack starts; linked when an extension is selected or a track-control machine subscribes to input notes |
| Bar loops | 9 | Holds tracks in one bar each, starts or restarts play from a bar, and shows the playing and looped bars in the bar menu ([bar loops](#bar-loops)); linked only with an extension declaring `loop_bars` or `play_from` |
| Audio transport | 2 | Runs the SDK's snapshot service after stock's background service on the audio processor (`8c0ba4f4`, stock `8d4d6a10` first) and takes SDK packets before stock's receive between the processors (`8d5b1af4`): only a packet starting with the SDK header (4, then `OXAD`) is taken, every other packet, empty ones included, goes to stock `8d4d669e` with its registers; a taken packet returns 0, which the caller does not read (it reloads R0 at `8d5b17a8`); linked only with a synth or effect declaring [`audioTransport`](display.md#audio-snapshots) |
| Live input | 2 | Transforms the monitored Aux 5 analog input scratch and tracks interruptions |
| Module | 1 record | One loader block holding the linked module |

With [full memory](#full-memory) the stock image is moved first, and these edits then apply at the moved addresses.

The sample rows (sample dispatch, analysis, drum-page services and recorder)
form the profile's `samples` service (apart from octave publication,
which is shared with players and drum kits): a build applies those edits, and links
the SDK code behind them, only when it includes a sample engine or synthesis drum
kit. Synthesis drum transport is the `drums` service, used by drum kits and,
for its preset sites, by a synth with a [Shift row](#a-synths-shift-row), and
per-key sends the `drum_sends` service, used only by a kit declaring `padMix` and
by a `drumline_page` extension.
A stock site has at most one hook. Services that need the same site share one
handler that runs them in a fixed order: the site's record belongs to a service
used by every user of them, and its `symbols` map each of them to the handler a
build with it enters, the first one the build has winning (`tooling/firmware.py`
`hook_symbol`). The mixer's call of a track's voice loop (`8d510bea`) is such a
site: its record is the `track_call` service, used by per-key sends and [track
stages](#track-stage) alike; a build with a track stage enters the shared
handler, which runs both, and one with per-key sends alone their own, as before.
Three more of the mixer sites the sends hook (each voice, the track gain and
the end of the send loops) are the `mixer` service (`mixer_hooks.s`, `Mixer.cpp`),
which per-key sends share with a `sample_studio` extension; the track call's
record lists `mixer` too, entering the mixer's own handler when no track stage
takes it. A build with one user resolves the others' entry points to
`kit_absent`. The send buses' two sources stay `drum_sends`.
Stock's call of its global parameter setter (`8d5b145e`) is another: its record
is the `parameter_receive` service, used by the master processor, the
[device identity](#device-identity) and a `sample_studio` extension; a build with
the device identity enters its receiver, which hands every number it does not own
to the master processor's or Sample Studio's receiver, or to stock's setter in a
build without either. A collection with both the master processor and Sample
Studio shares that receiver and the master EQ call (`8d511b80`) through one
handler, `MasterBus.cpp`: Sample Studio's numbers, then the master processor's
receiver; the master processor's stage, then Sample Studio's player. Each service owns its own numbers, which
`tests/test_sample_studio.py` checks never overlap:

- stock: 0 to 3;
- the master processor: 128 to 137;
- the device identity: 138 to 145;
- Sample Studio: 146 to 160.

The step locks of a kit's Shift fields are the `drum_locks` service, used by a
`padMix` kit, by a synth with a Shift row and by a `drumline_page` extension.
The `played_pad` service has no edit: it links the [drum trigger](#screens)
snapshot (`DrumTrigger.cpp`) only with a kit declaring SDK 1.21 or later,
whose screen reads it. The [drum-kit controls](#the-drum-kit-controls) are the
`kit_controls` service, which has no edit and links their GUI unit only with a
kit declaring `padVolume`, `padRandom`, `ampEnvelope` or `trackEnvelope`; the
`amp_envelope` service, the amp envelope's one hook, only with a kit
declaring `ampEnvelope` or `trackEnvelope`; and the `track_envelope` service,
M2's two page hooks, only with a kit declaring `trackEnvelope`. The [track filter](#the-track-filter-on-kit-voices) on
kit voices needs no hook: it is in every kit's adapter.
A [`drumline_page` extension](extensions/drumline-page.md) uses the `drumline` service and
also those of samples, octaves, drum transport, sends and the note-start hooks,
whose hooks it extends ([Drumline's second page](#drumlines-second-page)).
Otherwise their sites stay stock. The track control rows (and the project read of the
project companion rows) form the `control` service in the same way: a build
uses them only when it includes a machine with [track control](machines/track-control.md#track-control)
or [hidden pages](parameters.md#alternate-controls). The aux track rows form the `aux`
service, used only by a machine that [takes over aux tracks](machines/track-control.md#aux-tracks).
The audio transport rows form the `telemetry` service, used only by a synth or
effect declaring `audioTransport`. Its registry of which machines publish, and
each one's declared shape, is another shared table startup builds from the
selected machines' records. An effect's words are its send's: its
process finds its send by comparing itself with stock's effect objects of slots
14 and 15 (`11b01d88 + 4 × track`, read only), and the transport reads them only
while that slot still holds an object with the effect's method table. The
service sends its packets with stock's sender between the processors
(`11a00ec0`, opcode `b5`, endpoint `841460b4`) and its flush (`8c043a24`),
setting the queue's batch byte (`+172`) for the call and restoring it, the
only stock memory it writes. It also reads stock's timer (`8d5be290`), the
audio side's engine per track (`11b01d48`), the audio frame index (`84a50b98`),
the prepared amplitude (`11903400`), the processor role byte (`86c05ca4`), and,
before each send, the sender's state, read only: the endpoint's fields at
`841460b4 + 3f4dd`, `+ 3f4ee`, `+ 3f4ef`, `+ 3f4f0` and `+ 3f4f8`, and the queue object
`84185824` at `+0`, `+0c`, `+10`, `+14`, `+18`, its opcode bitmap at `+38` and the batch byte.
[Extended drawing](display.md#extended-drawing) otherwise needs no edit: [output
levels](display.md#output-levels) read entries 0..2 of stock's GUI level table
(`080376e4`, read only: output left, output right, the selected input); its encoder
activity reads stock's per-frame encoder flags (`8d51f1be`, read only), and the
last control touched is recorded in the existing encoder press and turn hooks,
compiled in only when a machine includes `opxy/ui/ControlInteraction.hpp` or the build is a loader base, reading
the edited value through stock's displayed-value getter (`8d5ac9dc`).
Everything else must reconstruct byte for byte. Protected ranges in
[`pipeline.py`](../tooling/pipeline.py) admit only hooks into the module and
the reviewed startup label.
The bootloader is never modified.

The `profiling: false` profile hooks apply only when the build disables
per-voice profiling. SDK builds default to on; the website selects off
([build flag](build.md#4-build)). Six hooks cover the normal renderer's
oscillator, filter and whole-voice measurements, and four cover the alternate
renderer's oscillator and whole-voice measurements. The shims in
[`profiling.s`](../sdk/platform/opxy-1.2.1/runtime/profiling.s) replay useful loads mixed
into stock bookkeeping and jump to stock continuations in the existing frame.
They preserve audio processing and voice-lifetime return paths. Counter
initialization, resets, exporters, coarse timing and deadline clocks remain
stock. These shims are linked in both modes so the browser can select the mode
without recompilation; enabled builds leave all their stock hook sites intact
(ten, or eleven with [`block_trims`](cpu-capabilities.md#block_trims)).

The eleventh, at `8d510f04` (`CLI R0; R2 = CYCLES`), exists only with
[`block_trims`](cpu-capabilities.md#block_trims): it is the end of the audio
loop's stage timer around each sounding track's monitor tap (slot 17,
`08035228`): read the cycle counter, subtract the start, update last, max,
min, sum and count, once a sounding track and block. Without
profiling it jumps straight to `sdk_track_mix` ([track mixing](#track-mixing)),
which recomputes the first aux term and `P3` the timer code also set up and
reads none of the registers it writes. Only stock's diagnostic exporter and
its resets read slot 17; it simply stays at its reset values. On the BF707
Functional-Sim (160 random cases, the hook
entered with junk in every register the timer code writes): memory and `P3`
identical to stock's timer then mixes, 1,800 cycles against 1,039 a sounding
track.

The diagnostic runner calls stock's nine synth tests, then the selected SDK
machines in build order. Synths reuse stock's benchmark-one routine,
`8d57c848(0x84c696fc, test, index, total)`, which sets track 0's M3 from the
test's third word: below 19 it writes cutoff `0x33333333` and resonance
`0x26666666` (words 16 and 17; 18 and 19 are 0) and calls
`8d50ebd2(object, 0, setup, 1)` (`8d57cb10`..`8d57cb7e`); otherwise
`8d50ebd2(object, 0, 9, 0)` (`8d57c9b8`..`8d57c9c4`). `8d50ebd2(object, track,
type, on)` stores a type below 19 at `0x84042700 + track * 4` and `on` at byte
`0x11b01dc8 + track` (`8d50ec20`..`8d50ec3e`), the tables the normal renderer
reads ([track filter](#the-track-filter-on-kit-voices)). Stock's table at
`0x8409f3b4` gives prism, simple, hardsync, dissolve and chord a filter type
(M3 on); axis, organ, epiano and wavetable get 19. The SDK passes 19 for every
SDK synth, so its runs have M3 off, as a kit's do
([workloads](profiling.md#what-is-measured)). Effects and
sample engines use generated wrappers beside their real C++ callbacks, isolated
state/heap storage and a two-instruction CYCLES reader. Only the explicit command
publishes those callback statistics into the existing diagnostic records and
exporter. The heap calls match the bounded allocation path used by sample analysis;
allocation, preparation and cleanup are outside the timed callback. No callback
wrapper is inserted into normal audio processing. See [workloads](profiling.md#what-is-measured).

## Full memory

`sdk.py build --memory full` moves the stock SDRAM code and data to
`0x80000000`..`0x82400000`, with the relocated stock tables and the on-chip loader's log
ring. Each processor shares the rest:

| Range | Holds |
| --- | --- |
| from `0x82400000` | The module, then the home of [`hot_code`](cpu-capabilities.md) when it is on |
| to `0x8ffff000` | One heap for samples, the main heap and the C library (`SharedPool.cpp`) |

The heap starts at the first 64 KiB boundary after the module, so module and heap are about
220 MiB together and no size is set aside for the module. The build writes that address and
size into the stock heap setup. A build stops if the module would reach the stock bootloader
at `0x88000000`. Samples always leave 21 MiB for the OS: its 20 MiB main heap and 1 MiB for
the C library. The two buffers stock keeps for converting old projects (11 MiB) come from the
heap when a project needs them. What the [loader](loadable.md#heap-budgets)'s synths hold is kept besides the
21 MiB. Below the moved stock image, `800c0000` holds the addresses of the two conversion buffers and `800c1000` the
loader's crash record.

The relocation map, `profiles/opxy-1.2.1-full-memory.json`, lists the moved ranges, every
stock instruction, word and fill that holds a moved address, and the edits for the shared
heap. `tooling/full_memory.py` and `builder/core.mjs` each pin its SHA-256 and apply it alike.
Both check the stock image's hash before the move and the moved image's hash after it, and
move the profile's own edits the same way. SDK code reaches stock through link-time symbols,
so the same objects link for every layout. `tests/test_full_memory.py` compares the two sides.

## Live input

The `live_input` service is enabled for a collection with a selected
[live input processor](extensions.md#live-input-processor), and for one with the startup loader. The stock Aux 5
mixer at `8d50fdc0` checks monitoring and the microphone feedback guard
before producing interleaved Q31 scratch at `11903600`. The input gain has
nine bits of headroom (`8d50fe12`), so the processor receives much smaller
sample values than full-scale Q31. The bundle at
`8d50fff4` writes the last right sample and loads a stock mix flag. The
hook replays the store, reads the live track parameter block through R2 and
calls the processor for source indices 0 (mic), 1 (headset) and 2 (line). The same hook runs
the input-monitor envelope after processing, then replays the flag load. The source index uses the same five-way
quantizer as `8d50fdf4`. Dry and FX mixing follow.

Both stock early-outs and the normal path reach `8d51011e`. The exit hook
marks a missed block and replays the stock epilogue. The next processed block
starts with a reset after a missed block or source change. Both hooks run on
the audio role. The DSP lives in the extension, and the SDK adapter leaves
the original monitor and routing controls in stock.

The existing Aux encoder hook at `8c08fa14` routes Shift turns on M1 to
the shared overlay. The GUI publishes the controls together in the external
audio track's unused live word 57 through `8d5acea8`. The controller update
refreshes the word after stock clears it. The upper three bits tag the word,
bits 24–28 carry stock's Brain scale index, bits 6–23 carry the processor's
declared choice indices, and the low six carry the monitor epoch and gate.
The SDK sizes each choice field from its declared count and encodes the
initial selection as zero. The audio role decodes the scale into its pitch classes and retains
the last tagged word across an interruption.

For the Brain context, the GUI reads the same Brain state as its M1 page
(`8d5442c8`–`8d544476`). The manual scale triple starts at `84eb5584+0x74`.
When stock uses the resolved scale, its getter `8d58b324` selects a triple
from `860bf520` at offset 0x0c, 0x40 or 0x74 depending on bytes 0 and 8.
As in stock's keyboard membership check at `8d5ab190`, the first word
transposes the seven pitch classes selected by the third word. The adapter
publishes zero for a missing project, a load in progress or an invalid scale.

## Stock browser

The internal GUI adapter in
[`StockBrowser.hpp`](../sdk/platform/opxy-1.2.1/sample/StockBrowser.hpp) reuses the
stock engine/preset browser for flat selectors. It is specific to authenticated
OS 1.2.1 and is not part of the public machine or WASM drawing API. Linking the
adapter adds no stock patch, shortcut, startup action or audio callback.

Declare `opxy::platform::stock_browser::StockSelector<N>` as a zero-initialized
static aggregate. It owns N rows, copied strings, the catalog and its delegate.
Call `open(title, labels, initial, callbacks)` from the native GUI role:

```cpp
#include "StockBrowser.hpp"
namespace browser = opxy::platform::stock_browser;
static browser::StockSelector<3> shape_selector = {};
static opxy::u32 selected_shape = 1;
static void choose_shape(void*, opxy::u32 index) { selected_shape = index; }

bool show_shapes() {
    const char* labels[3] = {"soft", "medium", "hard"};
    return shape_selector.open("shape", labels, selected_shape,
        browser::Callbacks{nullptr, choose_shape, nullptr});
}
```

N must be nonzero. Titles and labels must contain 1–15 printable ASCII
characters; `open` rejects invalid strings, an out-of-range initial index or a
missing confirmation callback. It copies strings, so the label array and
source strings need not outlive the call. The selector and callback context
must remain alive and unmodified until the browser closes.

Only one adapter selector may be active. Opening while it or another stock
browser (GUI screen 9) is active returns false without replacing it. Stock
owns the modal screen, scrolling and controller stack: the left encoder
selects rows, either the left or white click confirms, and M2 cancels. Other
stock browser users retain their existing controls. Unsupported encoder
clicks are consumed. The adapter does not change stock turn routing.

Highlighting changes only a pending index. Confirmation receives that index
once; a subsequent close does not cancel it. Closing without confirmation
calls the optional cancellation callback once. Ownership remains held during
callbacks, so synchronous reopen attempts fail. Defer another selector to a
later GUI event. The adapter only delivers a GUI choice; its client owns
persistence and any parameter transport to audio. Never call this API from
an audio callback or publish audio state by sharing the GUI selector storage.

The stock call contract is in `StockBrowser.cpp`: browser getter `8c09dc28`,
setup `8c0a0b90(browser, catalog, initial, delegate, mode=0)`, screen getter
`8d550e70`, plain heading `8d551c48(screen, -1, title)` and preset-bank visibility
`8d5501ec(screen, 0)`. The catalog uses 28-byte inline strings, 36-byte items,
72-byte rows and a 20-byte root on the 32-bit target. The delegate's +0x10
method receives highlights, +0x1c handles clicks (0 left, 3 white), +0x24 observes
close, and +0x30 returns an empty options vector through a hidden result pointer.
These details remain behind the adapter; clients must not recreate the ABI or
install global input hooks to use it.

Two further forms serve [aux tracks](#aux-tracks). `open(title, labels, count,
initial, callbacks, track)` lists the first `count` (1..N) labels and shows
`track` under the title, as stock's own selectors pass theirs to the heading
(the effect list passes its send's track). `detail::open_rows` opens rows the
caller filled, each holding items, as a second column: it shows that column's
controls (`8d5501ec(screen, 1)`, as stock's preset browser does), where knobs
2..4 scroll and confirm. An optional `highlight(context, mode, id)` callback
receives every highlight stock reports.

The shared host fixture exercises two clients, input rejection, both stock
click paths, cancellation, modal ownership and callback reentry. Native build
and release verification check the target ABI and reconstruction. Hardware
observations must be tied to the tested image; host doubles do not establish
device timing or acceptance.

## USB host drivers

The stock host stack is the commercial smx USB stack (smxUSBH, with smxUSBD for the
device side) on FreeRTOS. This section is a reading of the OS 1.2.1 image, checked on a
device with a USB-C Ethernet adapter (Realtek RTL8153): enumeration at high speed, claiming
an interface, control transfers, `SET_INTERFACE`, and bulk IN and OUT transfers. Stock
addresses are for that release only.

The extension hook for `usb_host_ready` replaces two
adjacent stock calls at `0x8c073c34` in the host stack's init (`0x8c073c00`): `0x8c071a50`,
the last class-driver initialiser, and `0x8c070350`, which starts the host. The hook
(`sdk_extensions_usb_host_init`) repeats both in order, with the extension's drivers
added between them, and returns the second call's result, which the following code tests.
Both stock calls take no arguments. Four 4-byte relative calls would not reach the module
from `0x8c07`, so the profile entry is eight bytes: an absolute call.

**Class drivers.** Each is a 28-byte record the stack links onto a circular list headed at
RAM `0x080113d4`: `+0` and `+4` the list links, `+8` the name, `+0xc` probe, `+0x10`
remove, `+0x14` the match table, `+0x18` a mutex that the registration creates.
`0x8c0734a4(record)` adds it (0, or -1 when it cannot). The stock drivers are the hub
(interface class 9), audio/MIDI (interface class 1, subclasses 1 and 3), an Apple role
switch (vendor `0x05ac`) and the USB-IF test device (vendor `0x1a0a`): there is no stock
CDC, HID or mass-storage host driver.

**Matching.** A match table is an array of 12-byte entries ended by an all-zero entry:
`+0` a 16-bit flags word (bit 0 interface class, 1 interface subclass, 2 interface
protocol, 3 device class, 4 device subclass, 5 device protocol, 6 vendor ID, 7 product ID),
`+2` vendor ID, `+4` product ID, `+6..+8` device class, subclass, protocol, `+9..+11` interface
class, subclass, protocol. `0x8c0731e8(device, interface)` walks the list: device-level flags
are compared with the device structure's copy of the device descriptor (class, subclass,
protocol at `+0x60..+0x62`, vendor `+0x64`, product `+0x66`), interface-level flags by
`0x8c073132`. On a match it first calls `SetConfiguration` (`0x8c0728bc`) with the current
configuration's value, then `probe(device, interface, matched)`. A non-zero return claims the
interface; the stack records the driver and the return value, which it hands back as the
second argument of `remove(device, context)` when the device is removed (`0x8c073976`).

**Enumeration.** `0x8c072ed4` reads the device descriptor, assigns the address, reads the
device descriptor again and then every configuration descriptor into 60-byte records (raw
9-byte configuration descriptor first, a pointer to the interface records at `+0xc`),
pointed to by device `+0x70`, with `bNumConfigurations` at `+0x6d`. The record being tried is
at device `+0x74` and the current configuration value at `+0x78` (-1 for none). It tries each
configuration in order, calling the binder `0x8c073aa0`, which matches each interface, and
stops at the first for which a driver claims one. `SetConfiguration` refuses, with -23, a
configuration whose `bMaxPower` is above 50 (100 mA at high speed) while the flag byte at
`0x84007874` and the device's `+2` byte are 0.

**Transfers.** `0x8c07389c(device, pipe, bRequest, bmRequestType, wValue, wIndex, data,
wLength, timeout_ms)` sends a control request and waits for it, returning the bytes
transferred or a negative status. The default pipe word is the device address in bits 8 to
14, bit 26 for a low-speed device and, for an IN request, **bit 7**: without it the
controller's interrupt handlers fail every IN request at once with -13. `SetInterface`
(`0x8c0729b8(device, interface, alternate)`) issues the request and records the alternate
setting. A request object comes from `0x8c0736e4(iso_packet_count)` (80 bytes plus 16 per
isochronous packet, zeroed, with a semaphore at `+0x44`) and is submitted with `0x8c0737e4`.
Its fields: the pipe word at `+0x08`, a value the audio driver sets to 8 on its bulk requests
at `+0x0c` (its meaning is not known), the status at `+0x10` (-20 while pending, negative on
error), the length at `+0x14`, the actual length at `+0x18`, -1 at `+0x1c`, the data buffer at
`+0x2c`, a context pointer at `+0x34`, the completion callback at `+0x40` and the device at
`+0x48`. A bulk or interrupt endpoint's pipe word adds the endpoint number in bits 15 to 18,
bit 7 for IN, and **the transfer type in bits 30 and 31** (the endpoint's `bmAttributes` type:
2 bulk, 3 interrupt). The control function waits with `0x8c03e6f4(semaphore, ms)` (0 on
timeout) on a completion, `0x8c07347c`, that gives the semaphore; on a timeout it cancels the
request with `0x8c073840`, and it frees the object with `0x8c07375c`. The SDK's bulk and
interrupt service builds a request the same way, with that completion. A bulk IN buffer should be
32-byte aligned (the stack's allocator aligns its own) and its length a multiple of the
endpoint's packet size.

The glue (`UsbHost.cpp`) copies a device's fields into an `opxy::usb::Device` before each
callback, offers the control, `SET_INTERFACE` and transfer services above, and sends
`Services::log` to the device's own log through the stock logger `0x8c042efc(level, file,
line, format, ...)` (level 3, as most of the stock's own calls), where it appears tagged
`usb_host_ext`.

## Extension events

The [extension runtime](extensions.md) shares these hooks among the statically
selected extensions; each hook's `events` field in the profile names the public
events it feeds. `ExtensionStock.cpp` supplies version-specific recording
context, note editing and stock forwarding. Its `sdk_extensions_*` symbols are
named for the stock calls they replace; they are adapter entry points, not
extension APIs. Capture ([open-xy-core-machines](https://github.com/etcetc000/open-xy-core-machines/tree/main/extensions/capture)) is the first
subscriber: it owns the bounded current-track ghost pattern and the Record gesture.

The same controller-update wrapper samples motion after forwarding stock and
dispatches the `motion` event once, including while stopped. No sensor patch is
added. Keyboard-controller message `0x45` carries signed big-endian 16-bit
channels 8..10; `8d5b2814` calls `8c0b6414`, which scales channels 0 and 1 by
-64 and channel 2 by +64. The setters `8d4db624`, `8d4db5f8`
and `8d4db5d0` populate the three signed words at `08037ba0`. Stock publishes
them in message `0xab`, subcommand 4 (`8d4dbc70`), and its audio-side receiver
calls the same setters (`8d4dc18e`). The motion LFO consumes the second channel
through `8d4db5bc` at `8d504308`; punch-in processing reads it at `8d58c9f4`.
The event exposes these stock units without assigning a physical scale.

Input monitoring uses stock's enable getter `8d4db490` and setter `8d4db4a4`
(byte `84039579`). The external-audio controller's first encoder click on
track index 12, page 0 toggles this flag at `8c08f7d2`; the shared publisher
`8d4db758` transports changes to the audio role. The stock mix path at
`8d50fdc0` checks the flag, then `8d4dc450(source)` for microphone feedback
protection. The adapter uses this checker and decodes source word 0 of track
12 like `8d58534c`; source 0 is the internal microphone. A monitoring lease
sets that enable flag and publishes an ownership/target token through stock's
LIVE-only parameter setter `8d5acea8`, external-audio track 12, word 57 (the
same unused last-word transport the aux service uses on CV). No stored track
word is changed. The audio-side copy is at `84eab39c + 12*0xe8 + 57*4`.

The [shared input hook](#live-input) runs the audio-only envelope on the
completed scratch before mixing. It scales its 64 stereo frames, 2,205
frames in and 8,820 out at 44.1 kHz. The controller retains the monitoring flag
for 205 ms on ordinary release, then clears the flag. It publishes the envelope
release token after the following stock controller update has published that
flag, preventing a last full-volume block caused by early envelope bypass. Manual stop, project
replacement, sampling, disabling Auto or lost eligibility release immediately.
Explicit release tokens bypass stale envelope state for later manual monitoring;
brief live-value resets retain the current envelope for at most 12 audio blocks.
No audio callback allocates, blocks, logs or accesses files. Neither codec
registers nor saved routing/gain/level controls change.

The `aux_menu` service shares the existing Aux encoder hook at `8c08fa14`
with aux machine routing. On external-audio track 12, tab 0, holding Shift
reveals the monitor owner’s control; the dark encoder (index 0 or shifted index 4)
selects Off counterclockwise and Auto clockwise. When a live input processor
supplies controls, the other three encoders edit them in the same overlay.
The existing compositor traversal draws a private instance of stock's send
popup immediately after input page 63, before later stock dialogs. Its 96-byte
layout has value leaves at +24, row groups at +40, palette IDs at +56, icons at
+64 and binary32 motion states at +80. A node's byte +92 is visible when nonzero;
the renderer at `8d5f0df6` skips a node when it is zero. Base construction with page zero leaves
stock's registered page 22 alone. The adapter loads `fx_send.svg`, binds with
`8d53b04c`, resets with `8d53adc4`, and advances with `8d53ae00`. This retains
the stock easing and dimmed background. It defers the presenter's SVG draw,
then centers the active rows and replaces their captions with the current values.
The stock frame reads routing values into this private presenter; no routing
setter is called. Releasing Shift hides it, and reopening restarts the native
animation. No additional artwork is installed.
Shift + M1 also opens the stock Off/Auto selector through the shared menu hook.
GUI startup, or the loader once it activates the owner, reads bounded, versioned `user/<extension-id>.cfg`; an actual mode change
writes it, and failed saves retain the previous mode. Motion callbacks perform
no file I/O; the GUI presenter uses the stock SVG loader. These controls and the audio hook are selected
only for a collection with a `monitor_input` action owner or the startup loader.

The eight hooks replace the controller-update call at `0x8c0baaf0`, queued key
dispatch at `0x8c0b6184` (a site shared with [players' Shift buttons](#players-shift-buttons)), normalized live onset/release at `0x8d594376` and
`0x8d59420a`, accepted-note bookkeeping at `0x8d595844`, recorder tick at
`0x8d59819c`, Stop cleanup at `0x8d597db8`, and the host stack's start at
`0x8c073c34` ([USB host drivers](#usb-host-drivers)).
The controller-update call follows the GUI tick call in the same main loop;
they are separate sites. The Stop hook observes a stop/restart pair within one controller update. The key
span also replaces the following queue-address load; its wrapper returns that
address in R0. This
permits an absolute call without changing the stock stack or adding assembly.
Immediate input is restricted by stock to keyboard keys 26–49; Record (50)
uses the queue. The live-note wrappers also cancel interrupted tap gestures.
The onset wrapper establishes a scoped live-input identity; only stock-accepted
notes inside that scope enter history. Direct sequencer calls and step entry do
not. Stock input arguments and normal recording actions are forwarded unchanged,
except an enabled claim's registered chords. The key wrapper routes those before
stock at the same authenticated site; it defers the modifier, consumes matching
presses/repeats/releases, and replays ordinary modifier taps/combinations. Normal
screens are instrument/aux (0/1), project (5), mix (7), bar (13), arrange/song
(40/41); modal screens retain stock. Metronome is key 1, Record 50, minus 53, plus 54.

The optional `checkpoint` service links only for an extension declaring that
action. Stock's pattern clipboard copies 0x53f4-byte value records
(`8d581a2c`, `8d581a74`, memcpy `040201c4`), at project + 0xd7c + track *
0x53f44 + pattern * 0x53f4. The track count follows sixteen records. Current
scene is project byte +6, its 33 bytes at +0x98 + scene * 33; sound link uses
the mask at +0xc and sixteen source indices at +0xe. Project identity includes
the generation at `840a0538`, which stock's pending-project swap (`8d585cdc`)
increments, so a reused project buffer cannot revive a checkpoint.

`Checkpoint.cpp` captures up to 32 active/source records; recovery includes their
union with the current scene's records, at most 64. The checkpoint lives at the
start of a bounded heap pool allocated on first store. Staging uses the space
after both committed snapshots. A successful project deserialize clears the
snapshots in the existing project-loaded callback before stock publishes the
new project. Generation checks also clear state when stock resets the project.
Recovery can encode
an XOR difference against a matching checkpoint record. Undo reads both saved
streams to reconstruct the record independently of subsequent live edits.
Inline sample paths start at pattern +0x396c, 24 rows of
128 bytes. File-backed engines retain resident path hashes (`8d4e813a`) through
the stock sample manager (`84048894`), acquire `8d509d70`, release `8d509df8`.
SDK sample-engine classification follows its selected service. No file I/O or
PCM copying runs in the action.

After complete validation, restore copies records, follows stock's edited flag
at +0x14, pastes the scene (`8d585b90`), restores SDK saved/aux-kept data and
publishes each track (`8d587668`) through stock's post-paste refresh
(`8d597730(controller, track)`). Stock undo identities are cleared (`8d591948`);
transport is not stopped or restarted and the clipboard is untouched. The
`checkpoint_control` service exists only when both checkpoint and control are
selected. It serializes control data into the shared pool and compares it with
one reusable machine-sized scratch buffer. Its per-pattern aux restore accepts
null to clear that pattern's kept controls without discarding another pattern's.
Browser service fallbacks
omit checkpoint storage and optional support when their owners are unselected.

**Claim conditions.** `Context::page` and a claim's `pages` read the word
`0x84039230`, which each controller update sets from the top of stock's
controller stack (`8c093f50` reads the top controller's page method, `+0x2c`).
The song page is controller 0x29, page 48. A claim's `shift` reads stock's
Shift query `8d51f184` (nonzero while Shift is held), as `Control::unmodified`
does. A claim's `record` reads the byte `C+0x3060` (`C` = `0x860c6adc`, the
sequencer controller; `0x860c9b3c`, Record held):
Record's press handler sets it (`8c092964` → `8d597a50(C, 1)`) and its release
clears it (`8c092f22`); it is a hold, not the armed byte `+0x305f`, and it is
the byte stock's own Stop press tests. The key hook reads all three before
stock's key dispatch, so a claim's conditions are those the key arrived under:
the dispatch itself may change the page or Record's byte. The key queue hands
events over one at a time, so a Record press queued before Stop has already
been handled when Stop arrives (inferred from the pump, `8c0b60ec`).

**Withheld keys.** A withholding claim needs no new site. At the key hook
(`0x8c0b6184`) an event goes first to the players' Shift buttons where a build
links them ([Players: Shift buttons](#players-shift-buttons)), then to the
extensions' router; the router's path to stock skips stock's key dispatch
(`8c0b5d58`) for a withheld press and its release, and still reports both to
`queued_control`. M keys are always
queued (only keyboard keys can dispatch at once), so that dispatch is the single
way stock reaches the song page's Shift + M1-M4: the Shift press dispatcher
`8c0b5b80` asks the top controller's Shift press method (`+0x10`, the song
page's `8c0afe3c`), which hands keys 6-9 to `8c0afcd4`. It returns 1 for them on
every path, so the global Shift table never sees them. Its jump table runs clear
all for M1 (`8c0afdb6`: `8d5859f8` deletes each entry, then the cursor goes to
the end) and delete for M4 (`8c0afe00`: the entry before the cursor), only while
song playback is on and no white key is held. The same dispatch keeps stock's
held-key list (`0x86bda0d4`): `8d5b8100` adds the key after its press handler,
`8d5b8030` removes it first on release. Skipping both events together leaves the
list consistent; a key absent from it reads as not held. The M key release does
nothing on the song page (its release method `8c0af79c` returns 0; the global
release for keys 6-9 is read up to a table whose entries for them were not
extracted, inferred to return at once), and nothing set by the press needs it.
Checked on hardware in development builds: Shift + M1 and Shift + M4 withheld on
the song page leave the song as it was.

**Rec + Stop.** Stop (key 52) with Record held reaches the global press table
only (`0x8400b824[52]` = `8c092a50`; the song page's press method takes keys 6-9
alone; other pages' press methods were not swept for key 52). With `C+0x3060`
set, `8c092a50` only sets the byte `G+0x12` (`G` = `0x0801ebec`, the global
controller) and returns: nothing is cleared and the transport is not stopped.
The global periodic `8c0911c8` is the only reader of `G+0x12`: with keys 50 and
52 both in the held-key list and the shorter of their held times at least 800
(`8c0915c4`; milliseconds inferred), it clears the selected track's current
pattern (`8d5940a4` → `8d593db0` over the selected track, then `8d593484`, which
zeroes that track's pattern areas; which bytes are notes and which locks was not
traced), then clears `G+0x12`. Both calls set `C+0x4610` to -1, the state in
which stock's undo (`8d5929f0`, Shift + Record) returns at once, so the clear is
beyond undo (checked on hardware). Stop's release (`8c092f12`) only clears `G+0x12`.
Withholding the Stop press and its release leaves 52 out of the held-key list
and `G+0x12` clear, so nothing is armed; Record's byte and the armed byte are
untouched, and the next Rec + Stop press stock gets starts its own 800 ms
(read). Shift + Stop is the Shift table's `8c0925f8`, another gesture. The same
code runs playing or stopped; what the clear does to notes already sounding was
not traced. Checked on hardware: a withheld first press clears nothing, a second
press held clears the pattern, playing carries on, and Shift + Record does not
restore it.

**Popup time.** `Actions::notify` and `notify_for` call stock's message popup
`8d549168(text, 1, 0, seconds)`. The fourth argument is the display time in
seconds as binary32 bits: stock scales it by 1024.0 (ROM calls inferred to be a
float multiply and conversion) into an integer countdown at `0x84eb5ba0`, which
the popup's per-frame update (slot 3 of its method table `0x840579e8`,
`8d5494e4`) lowers by the elapsed time; the message stays up while it is
positive. A 2 s `notify_for` was checked on hardware in a development build. Every stock caller passes 2.0 (`0x40000000`);
`notify` passes 0.5, and `notify_for` builds the bits with integer arithmetic
from milliseconds. A later message, stock's or an extension's, replaces the text
and the countdown.

History uses the same position getter, pickup convention and scaled Q8 duration
deltas as stock recording. Pattern quantization remains stock playback behavior.
Completed notes do not expire with elapsed time. New onsets replace same-pitch
notes strictly inside the stock scale-dependent collision radius; a full ghost
pattern rejects new onsets before pruning, as the stock container does. Tick
updates advance held-note duration, capped at one loop. The first clean Record
press snapshots the take; completing the second tap commits that snapshot.
Interrupted/expired pairs never commit the saved snapshot.
Capture replaces the track's notes. After resetting and taking one stock undo
snapshot, the SDK unlinks every note from the stock note list
([`NoteContainer.hpp`](../sdk/platform/opxy-1.2.1/player/NoteContainer.hpp)), as
stock's own editor does inline; it first validates the whole used and free
lists and refuses, before the undo snapshot, if a note is still being recorded
(flag bit 1). It then inserts the take through the stock note container with
its scale-dependent collision radius, and publishes the pattern once, without
calling the audible note dispatcher or moving the playhead. Stock undo restores
the previous notes. Parameter locks and step components stay. An empty cache
produces no success popup. History
retains at most 120 notes and 20 simultaneously held notes; it is cleared
after a successful insertion, on track/context changes and on a new playback
start. Stop preserves the partial take. Host adapter tests use stock doubles;
they do not establish device scheduling or timing.

### Bar loops

`loop_bars` and `play_from` ([`ExtensionLoop.cpp`](../sdk/platform/opxy-1.2.1/extension/ExtensionLoop.cpp))
use nine hooks of their own `bar_loop` service, which a build links only when an extension declares
one of them. The sequencer's 16 track objects sit at `0x860c6adc + 0x108 + track *
0x290`; each keeps its time (`+0x198`, 1680 units per pattern tick), the last
time whose events it played (`+0x19c`) and its step (`+0x1a0`). Every playhead
move goes through `0x8d5ac4d8(track, time, events, steps, edit)`, which plays
the events after `+0x19c` up to the new time, applies step components on
entering a step, and takes a move behind `+0x19c` for a pattern wrap. Its three
callers are replaced: advance by a tick (`0x8d5ab84c`), set position
(`0x8d5ab7d0`, step jumps and play start) and resync from the song clock
(`0x8d5ac000`). The step components' go-to target is written by `0x8d583e44`,
called at `0x8d5ac76e`.

A looped track's moves stay in its bar. A move past the bar's end plays to the
end, restarts the pass as stock's pattern wrap does (`0x8d5accf8` copies the
saved parameters over the live ones), jumps to the bar's start without events,
restores the step it left so the first step's components run, and plays on. A
jump elsewhere lands at the same offset within the bar; one behind `+0x19c` is
first reached without events. A go-to target lands on the same step of the bar.
A component on the bar's last step that jumps keeps its jump. Loops end when the
project word, the selected song (the low four bits of `g_project + 7`; bit 4 is
a flag that a scene picked by hand or the song screen changes) or a looped track's playing
pattern (`g_project + 0x98 + scene * 33 + track`, the scene at `g_project + 6`)
changes. The scene index alone is not checked: a song changes it at its scene
ends; a track whose looped bar
no longer exists lets go of that track only. Tracks driven by another
caller of `0x8d5ac4d8` are not held.

The step display follows the playhead: a move with steps on that enters
another bar shows it (`0x8d587458(track, bar)` at `0x8d5ac6ce`). Play start
(`0x8d597f7c`) positions every track, then shows bar 1 of each; that call
(`0x8d598038`) is replaced so a looped track shows its looped bar, which it
never leaves; another bar can still be shown and edited.

A scene ends when the transport's scene clock (`+4`) reaches the scene's
length, its longest track. Its tick (`11a0a8a4`) reports that to the sequencer
tick (`0x8d5986b8`), whose handler (`0x8d598040`) then moves a song (one with
scenes) to its next entry, or switches to a scene change queued for the scene
end (`0x8d597e10`, at `0x8d598548`; `seq + 0x8434`). While bars loop, the
advance hook sets the scene clock from the longest track right after that track
advances (its time / `factor[scale]`), so the clock stays inside the looped bar
and never reaches the scene's end: the song stays in its scene. In the scene's
last bar it is held half a step short of the end, because each tick the
transport adds its time before the track wraps back. Once more after
a loop ends (by the holder, or because the pattern, song or project changed),
the same keeps the next scene end in step with the tracks.

The bar menu's refresh (`0x8d547474`) colours each of its 4 bar boxes with
`0x8d520608(screen, node, rgba)` (at `0x8d5474ee`; node ids at `screen + 0x38`):
black for the shown bar, the theme colour (`0x84eb3ad8`) for the others, for
the track `0x8d4d6f14` returns. That call is replaced so the looped bar's box
is half the theme colour's brightness, shown or not. Each bar is a group
`barN` in `bar.svg` with a `rect` (the box), a `frame` (hidden for bars that
don't exist, `screen + 0x40 + 4N`) and a `val` text node (its number, `screen +
0x50 + 4N`, stock's text kind, set like its other texts with `0x8d6011f0(node,
text)`); the replacement also gives the number of the bar that track is playing
a dot ("3."), set only when it changes.

The transport (`0x86bd0064`) keeps the scene clock at `+4` (song ticks into the
scene, wrapping at the longest pattern, which ends the scene) and a total count
at `+8` (the metronome's). A track takes its place from the scene clock at play
start and at each pattern end (`0x8d5abf80(track, 0)`: the clock times
`factor[scale]`, mod the track's length; a second argument of 1 asserts the two
agree instead). The Play key (51)
asks the transport to start (`0x8d5aa9ee(transport, 1)`, after copying the
count-in setting `seq + 0x305f` to `seq + 0x3061`), stopped or playing (a
restart from the top); it calls `0x8d592998` instead when `seq + 0x3060` is
set, or when playing with the count-in on (pressed during a count-in, it turns
recording off and plays on). Play start (`0x8d597f7c`)
then resets the transport (`0x8d5aaa38(transport, count_in)`). `play_from` asks
the same way, and that reset (`0x8d597ffc`) is replaced by
`sdk_extensions_play_reset`: after stock's reset it sets the scene clock, places
each track with `0x8d5abf80`, and shows the bar each starts in. A count-in
(`transport + 0x31`) resets the transport again when it ends, from the
transport tick (`0x8d5aaa38(transport, 0)` at `0x11a0aa80`, after which the
tick re-reads the scene clock); that call is replaced by
`sdk_extensions_count_in_end`, which sets the clock for a start that counted
in. With Record held (`seq + 0x3060`), Play arms recording instead
(`0x8d592998(seq, 1)`: `seq + 0x305f`); once armed, Play counts in and a note
played while stopped starts the transport at once (`0x8d5aa9ee` from the live
note path, `0x8d594464`), both through play start. `play_from` arms the same
way and places the tracks at once; the start that follows takes the place,
unless recording was disarmed first. Such a start places its tracks already at play start, with the clock put
back to zero for the count-in, so a note played just before the count-in ends
is picked up on the start's bar.

Stock's key dispatch (`0x8c0b5d58`) sends a press to the screen's controller
and the global handler (`0x8c0b5b10`; with Shift `0x8c0b5b80`), then records
the key as held (`0x8d5b8100`).
A claim's `bar` reads that held-key list for BAR (`0x8d5b7d7c(25)`, nonzero
while held), before the dispatch, as `shift` and `record` are read. Shift + BAR
locks the bar menu open (byte `0x0801ebec + 0x1d`, the global controller's;
`0x8c09257a`); a BAR press with the lock set closes it (`0x8c09291c`), and a
BAR release with the lock set leaves it open (`0x8c093030`). While a claim
with `"bar": "held"` has an owner, the adapter
([`extension_stock.cpp`](../sdk/platform/opxy-1.2.1/extension/ExtensionStock.cpp))
only records a BAR press there as held, and acts
at BAR's release unless another key was pressed meanwhile. With Shift held at
the press, it dispatches the press without Shift (`0x8c0b5b10`), which unlocks
and closes the menu. Without, it shows the selected track's next bar, as a BAR
tap does on the unlocked menu (the bar menu's key handler,
`0x8c0845e0`–`0x8c08464c`, skipped while locked): the shown bar (`0x8d585fb4`)
plus one, wrapping at the bar count (`0x8d585fe4`), shown with
`0x8d587458(track, bar)`; playing, the byte at `0x860c9b39 + 0x17` cleared;
then `0x8d54addc(0x8d54b438(), bar)`. Each sequencer track's
bar length in song ticks is `16 * 480 * 1680 / factor[scale]`, with the factors
at `0x840aa47c`.

The bar menu builds its M-key labels once (`0x8d546de8`) through its label
object (`0x8d56a758(labels, slot, text, shown, enabled)`), M1's first
(`0x8d546fca`). That call goes to `sdk_extensions_bar_menu_built`
([`ExtensionLoop.cpp`](../sdk/platform/opxy-1.2.1/extension/ExtensionLoop.cpp)), which
passes it on and redraws the bar numbers (the playing bar's dot) from scratch.

### Extension settings in COM

Settings pages ([`ExtensionSettings.cpp`](../sdk/platform/opxy-1.2.1/extension/ExtensionSettings.cpp))
add an "open-xy" page to stock's settings screen (COM), listing the extensions
that declare a `settings_page`; each one's page opens in its place. Stock builds the
screen once at boot. `8c098ccc` makes its "system" and
"midi" pages, each a 0xb8-byte object from stock's `new` (`8d4d2900`) built by
`8c097d00(page, title, menu)`, keeps both at its frame + 8, and passes them to
`8c0989f8(pages, array, 2)`, which assigns them to the screen's page vector.
An absolute call replaces `R1 += 8; R2 = 2; CALL 8c0989f8` at `0x8c098d36`
with `sdk_extensions_settings_pages(pages, frame)`, which passes stock's two
pages and then the open-xy page to the same call. A menu is a word stock leaves
alone and a vector of 16-byte rows `{label, setting, display, setter}`, filled
by `8c097f0c(menu, rows, count)`. A setting is a 0x18-byte object built by
`8c089110(setting, key, initial, min, max)`; it keeps the key's address (+8)
and is saved and loaded under it, like stock's own. `8c088da0` loads it and
`8c088caa` returns its value; loading (`8c089238`, the setting's method +0x10)
keeps the saved value without checking min and max, so the adapter checks it.
The open-xy list's rows and the info rows share one setting, `sdk_ext_list`
(0 only). The menu shows a value through
`display(text, value)`, which builds the text with stock's string constructor
`8c041788(text, chars)` (as stock's on/off display `8c098cae` does), and calls
`setter(value)` after an edit. The adapter makes each extension's settings and
menu once, on screen construction or the first controller sync, whichever
comes first. It reads saved values once before delivering settings.

COM is `prefs_ctl` (method table `0x8400c234`, the top controller
`0x8c0944b0` returns while it is open). Its pages are subscreens: a vector at
`0x0801eff0` (begin +4, end +8), the one shown at index `0x0801efe4`; knob 1
moves between them and its other knobs and keys go to the one shown (M1, key 6,
opens screen 13 on every page). A page (`8c097d00`) holds its method table
(+0), title (+0xc), selected row (+0x10) and menu (+0x14), and draws the title
and menu from those fields each frame; knob 2 moves a position (+0x30) by a
step per row (+0x24) and the row is position / step, knobs 3 and 4 edit the
row's setting, and activate (method +0x10, `8c097cc4`) selects row 0. Its
other methods ignore key presses. A knob click is a knob pressed and let go
without a turn: its pending byte at `0x08023c4c + knob` is still set at the
release, and stock (`8c0b5c90`) then dispatches it as a press of keys 10–13.
The open-xy page is a stock page with a copy of stock's method table whose
activate starts it on its list. On the queued release of such a click, while
COM shows that page, knob 2 sets its title and menu to the selected
extension's and activates it; knob 1 sets the list back and selects the row it
came from. M1 does the same there: the adapter only records its press as held
(`0x8d5b8100`), so stock's screen 13 doesn't open; on the list it stays
stock's.

## Startup

1. The synth initializer's exit registers every effect, then, on the audio
   role, every synth and sample engine.
2. On the GUI role, a synth registers only after its screen is ready: the
   screen factory exit constructs it and checks its loaded artwork.
3. The catalog adapter admits a machine's menu entry only while its engine
   record and screen are owned and ready, and delegates every other name to stock.

Registration is checked: the record must be empty or already ours, and the
name map must not point elsewhere. The stock initializer clears and refills the
records on every run, so registration is re-checked each time rather than cached.

The startup and catalog glue
([`startup.cpp.in`](../sdk/platform/opxy-1.2.1/runtime/startup.cpp.in), generated only
for the profile services a build links) names no machine. Each machine's own
objects define its record
([`MachineRecord.hpp`](../sdk/platform/opxy-1.2.1/runtime/MachineRecord.hpp)): its
registration entry points, its numbers and its rows in the SDK's shared tables.
A build's one selection-specific object lists the selected machines' records by
kind (synths, drum kits, sample engines, effects, players), then ID, and reserves
the space the shared tables take. Startup, on each role, first builds the tables
by copying every record's rows
([`MachineTables.cpp`](../sdk/platform/opxy-1.2.1/runtime/MachineTables.cpp)), then
registers effects, then engines, then (on the GUI role) players' pages, each kind
in record order.
The second role's build writes the same bytes at the same addresses, so a reader
on the first never sees a row change; each table's address is published before
its count. The checks are
[`Registration.cpp`](../sdk/platform/opxy-1.2.1/runtime/Registration.cpp), bound to the
stock tables in `registration_stock.cpp.in`. The two initializer hooks jump
into the middle of stock functions, so
[`startup_exit.s`](../sdk/platform/opxy-1.2.1/runtime/startup_exit.s) calls the C++
and then completes the stock epilogue it replaced.

## Identities

| Table | Size | Never use | Notes |
| --- | --- | --- | --- |
| Engines | 256 (relocated) | 33 (stock "none"), IDs stock registers | IDs above 32 exist only with the relocated tables |
| Screen pages | 256 (relocated) | 81 (stock "none"), 255 (the shown mod's page) | Sample engines show stock page 2 or 7 instead |
| Effects | 63 (relocated) | 19 (stock "none"), IDs stock registers, stock engine IDs (2–4, 6, 7, 20, 22, 29–33) | Free IDs: 1, 8, 11, 21, 23–28, 34–62; all effects use page 21 |

Presets store the engine **name**. Projects store the engine **number**.
Firmware without the relocated tables opens a project that uses an engine above
32 with Prism (18) instead. A firmware's numbers therefore never change: layouts
keep them ([identity](rules.md#identity)), and engine and page IDs reach the
module only as absolute link-time symbols, so one set of objects serves any
numbering.

## Release floor

The normal voice renderer (`11a09308`) calls the shared envelope routine
`8d50e110` once per block for each voice's filter envelope (`11a09484`, state at
voice `+0x2c`) and amplitude envelope (`11a0956e`, state at voice `+0x14`: Q31
level at `+0x18`, stage at `+0x24`). The routine dispatches on the stage through
the table at `8404caa8`: 0 idle, 1 attack, 2 decay, 3 sustain, 4 release, 5 forced
fade (linear to silence over one block, then idle), 6 stolen-voice fade, 7 start
the waiting stolen note. Release ends at `8d50e226`: a level at or below
1,073,741 (2^31 / 2000, -66 dB) enters stage 0, and the renderer retires a voice
whose amplitude stage is then idle. The `release_floor` capability rewrites that
immediate (one reviewed encoding per dB value) and the stage written below it,
`8d50e232`, from 0 to 5, so a raised floor fades over one block rather than
stopping abruptly. The same register is also stored as the envelope's slope
(state `+0xc`, with target `0x70000000` at `+0x8`), so in the block that crosses
the floor the slope is +5, a negligible rise. From the next block the stage-5
handler (`8d50e262`, the table's sixth entry) sets its own slope, minus the level
shifted right by 6, and enters idle once the level is at or below stock's -66 dB
constant. A release therefore ends one block after it crosses the floor, then
fades over one block. This is read from stock's code and has not been timed on
a device. The steal ranking (`8d51ca94`) and the renderers' stage-6
checks (`11a09aaa`, `8d51b880`) stay stock.

### Idle cut

The same threshold, relative to each note's own peak, for the voices stock's
release floor never sees (`IdleCut.hpp`, `IdleCut.cpp`). The track's voice loop
`8d51c708` calls the renderer chooser `8d51bbaa` at `8d51c7a6`; that call goes to
`sdk_idle_render`, which calls the chooser and, for a voice it did not finish
(amplitude stage not 0, 6 or 7), may call stock's kill `8d51a998` (gate off,
both envelopes to stage 6: the one-block steal fade, then retirement). The
threshold in force is found once by running `8d50e110` on a scratch released
envelope: stock enters stage 0 at level 0, the setting stage 5, and a binary
search finds the floor. Without `release_floor` stock enters stage 0 even at level 0,
so the threshold is 0: the hook only calls the chooser and cuts no voice, and the SDK
adapters' own cut never fires (only the idle sends act). The hook is the
[`idle` capability](cpu-capabilities.md#idle)'s; without it the call stays stock's.

- **Normal renderer** (synths, sampler, multisampler: the drum predicate
  `8d5b79f0` is true only for engines 3 and 4): stock's floor, unchanged. An SDK
  synth whose engine defines `settled` registers its method table; the hook asks
  it for a voice whose gate (`+0x51`) is off.
- **Drum renderer, stock drum sampler** (vtable `8404d648`, object state `+0x3c`,
  position Q11 `+0x18`, level `+0x34`, block count `+0x40`, reverse `+0x45`;
  sample `+8` PCM, `+0x30` frames, `+0x3c` stereo): a table of 512 chunk maxima
  and their suffix maxima per sample (16 tables, 1024 samples scanned a block,
  rebuilt when a sample's address, length or 8-point signature changes). A voice
  is cut when the loudest the rest of its sample can play, at the larger of its
  level and the pad's (track words from `8d518d94`, pad level region `+0x1c`),
  is at most half the threshold times its own peak. Held gate and loop notes
  (play mode 0 or 3, state 1) and reverse notes are never cut; a released loop
  plays on to the sample's end (stock wraps to the loop start only while
  `+0x3c` is 1), so it is judged from its position. A new note is a block count
  that went back, a moved start, or, for a note that cannot loop, a position
  that went back. The envelope gain `+0x1c` is not trusted to fall.
- **Drum renderer, Drumline** (vtable `8404ce3c`): not cut. Its 11 synthesis
  routines have no quantity that cannot rise.
- **SDK kits** (drum adapter): `settled` as for synths, ending in the adapter's
  choke fade.

## Synth voices

Stock asks the factory for a voice object per voice index and calls
it through an 11-entry method table (for sample engines the index is a voice
wrapper's number, 0..26, see [sample engines](#sample-engines); the synth
adapter answers any index from 0 to 255 and does not rely on that): render once per 64-sample block, start on
a note, and unchanged stock defaults for the rest, except the last entry with an
[output gain](machines/synth.md#output-gain) (see
[`voice.cpp.in`](../sdk/platform/opxy-1.2.1/audio/voice.cpp.in)). It never checks
for a missing object, so the factory gives every index a small handle. Stock
asks for an index's object again before each note it starts there, renders the
index once per block while its note sounds, and never calls the destructor
entries for a note: a note ends when stock stops rendering its index. Stock's
free-voice allocator (`8d51c994`) hands out its 27 voice slots and limits each
track to 8 notes; at the limit it takes the quietest
voice on the track, fades it over one block and restarts the same index
(`8d51ca94`, `8d51ad04`).

Stock has 27 voice slots, so the adapter keeps at most 27 voices, plus one
spare: `min(voiceCapacity, 27) + 1`. They go to handles as their notes start:
the lowest free voice, else one whose index has missed two blocks of renders
(blocks are counted from the renders themselves), or, once nothing of the
machine has rendered for 60 ticks of CPU cycles (`sdk_voice_ticks`, about 20
ms), any whose note did not just start. Ended voices are released once per
counted block, and at a note start after such a pause. A note that finds a free
voice takes it without first asking the owned voices before it, which those
checks have already settled; the pool keeps a bit per owned voice, so the lowest
free one is found in one step. A counted block asks only the owned voices whose
indices did not render since the last one, unless a note waits for a voice: a
voice that rendered is still sounding, so asking it would free nothing. A render
whose index holds its voice skips the waiting steps. Each of these chooses what
the full scan and sweep would (`tests/test_voice_pick.py` compares the two
adapters on random call streams). When a whole chord of `voiceCapacity` notes
changes at once on new indices, the spare covers one note and the rest start
about two blocks late, until their old notes have missed two blocks; a capacity
above the chord size avoids that delay. A factory call for an index
frees the voice it held, so a voice stock takes keeps its place for the
restarted note. The spare covers a note that ended just before another starts.
Only with more notes sounding than that (a capacity below 8, or the machine on
several tracks) does a note take a sounding voice: one no other note waits for,
then one past its first 8 blocks (as stock spares young voices), then the one
rendered least recently, then the one whose note started first. As stock does
with a voice it takes, that note fades linearly to silence over its next
block, and the new note starts in the voice once it has, or once stock has
stopped rendering the old note. A note the adapter took renders silence. A
note whose voice was freed as ended while stock still renders it (its index
missed renders, or the cycle clock jumped past 60 ticks during an audio stall)
takes a free voice at its next render and restarts there, instead of staying
silent until its index's next note (`tests/test_voice_chords.py`). One adapter
serves every synth.

**Heap voices.** A synth whose voices take more than 128 KiB
(`voiceBytes × (min(voiceCapacity, 27) + 1)`) and that declares SDK 1.19 keeps
them in an arena from the stock application heap instead of in module memory
([`voice_heap.py`](../tooling/voice_heap.py),
[`VoiceHeap.hpp`](../sdk/platform/opxy-1.2.1/audio/VoiceHeap.hpp)). Its
`_register` reserves the arena before registering the engine. Startup calls
`_register` on the audio role and, for an engine with its own page, again on
the GUI role, and the initializers may run more than once; only the first call
while stock's role flag says audio (`stock_gui_role` answering 0) reserves, and
the lock and re-check below keep it to one arena even if a GUI-role call saw 0.
If stock has not yet created its heap (its mutex word at `0x08036aa4` still 0,
before stock's malloc first runs `8d4d0380`), the arena is refused. Otherwise it takes the
heap's lock, as sample analysis allocates, checks the status again under it,
allocates, aligns and zeroes the block, and publishes the zeroed voices before
the pointer and status. A browser selection that leaves the synth out never
reserves. The handles and each voice's bookkeeping stay in module memory, and
no note takes a voice before the arena exists. If the heap refuses,
`<prefix>_voice_heap_status` returns 2, the heap is never asked again, and the
synth's notes are silent. The arena is never freed. The profile's heap fill,
`0x8c0d0380` to `0x8d4d0380`, holds both the application heap and the module
cut from its tail; stock's data page table (DCPLB, `0x840af2f0`) maps all of
DDR as identical 64 MiB pages, write-back and cached in L1 (with the experimental
`l2_data` capability, one 256 MiB page with the same attributes), so heap and module
voices are cached alike. A collection's heap arenas take at most 1 MiB. The
builder's experimental 3.84 MiB memory takes that heap's room for module memory
instead, so there the synth keeps its voices in module memory, as the adapter
does for any smaller pool: the browser kit carries the synth's voice and
registration units built that way (`layoutObjects`), linked in place of the
heap ones, and they reserve nothing. `sdk.py build --memory expanded` builds the
same units for that memory, so its module equals the builder's. [Full memory](#full-memory)
links them too.

Render receives 64 output words and 8 parameter words. The SDK adds the stock
per-sample pitch increments. Output is mono Q31 peaking at most at half scale. Stock
velocity, envelope, filter and mixing run afterwards.

### Engine level

The method table's last entry is the voice's engine level. Both of stock's voice
renderers, the normal one and the drum renderer, call it once per voice per
block and multiply the voice by the Q31 word it returns, together with
velocity, the amplitude envelope, pan and gain. The normal renderer first
shifts the render's samples down 3 bits; the drum renderer shifts the level
down 3 bits instead, so the two scale a voice alike. Stock's default for that
entry, used by its synths, its drum sampler and every SDK adapter, returns a
constant 0x03ffffff (1/32). A machine declaring `outputGainDb` gets the
adapter's own function there, returning that constant raised by the gain and
capped at 0x7fffffff (`tooling/definitions.py` `output_level`).

## Screens

A synth's page is a stock screen object: 76 stock bytes, plus adapter state,
plus an SVG asset named after the machine. The SDK screen shell
([`Screen.hpp`](../sdk/platform/opxy-1.2.1/display/Screen.hpp)) supplies the four
control titles and values that stock fills in. The machine's artwork
supplies the rest. One drawing renderer
([`ScreenDrawing.hpp`](../sdk/platform/opxy-1.2.1/display/ScreenDrawing.hpp)),
sized by the machine's declaration (see the [display API](display.md)), binds
the artwork's nodes, text slots and palette entries by ID and applies each
frame through stock's own setters: matrix words for a node's transform, palette
selectors for its paint, path commands rewritten in place for outlines, and
text leaves. Nothing is created or freed.

Drawing input reads the GUI's existing note-start counter at `8d4d6c08` and
the per-track 128-pitch note map at `86bda258` (the reader at `8d5b7d10`, set
at `8d5b7d54`, clear at `8d5b7d2c`). The calls to clear at `8d5954b2` and
`8d595514` route through `sdk_note_off`: it checks whether that pitch was held,
delegates the unchanged clear exactly once, preserves its result, and counts
the closure. The screen reads the held count and release serial on the GUI
side; no audio callback or cross-role publication is added. The two calls are
authenticated profile edits. Other stock instructions and note routing remain
unchanged. This reports stock note activity, not audio-envelope state.

The amp envelope comes from stock's GUI getter `8d4d7680(track)`, which
returns a vector of the track's parameter words 8..15, read like words 0..7 by
the parameter getter at `8d4d72a8`
([`AmpEnvelope.hpp`](../sdk/platform/opxy-1.2.1/audio/AmpEnvelope.hpp)). Stock's
envelope page (frame `8d5292bc`, layout `8d527fdc`) draws words 8..11 as the
amp attack, decay, sustain and release, reading them through `8d4d7458(track, 8)`
as floats; the filter envelope starts at word 32. The screen reads the first
four words of a bounds-checked vector on instrument tracks only, and adds no hook.

Drum trigger drawing reads the last played pitch at `8d4d6cb0`, which stock's
counter writer `8d4d6c32` updates from both sequenced-note dispatch
(`8d592092`) and live-note dispatch (`8d595838`). The live held-key map is
not a sequencer event map. The GUI resolves that played pitch to its canonical
pad and decodes its model/control snapshot independently of the selected
pad used by the header. It adds no hook or cross-role state. Intermediate
hits can coalesce between display frames; current GUI offsets are not a
record of past audio-side step locks. The screen calls it only once the
track's note-start counter has moved since the page's activation or a track
change, and gives a zero snapshot until then. It reads the counter once a
frame, the value the machine gets as `note_serial`. As long as only a note
start moves the counter (the writer above also sets the byte), the byte's value
at boot or from another kit's hits never shows. Whether a project load
re-activates the page or moves the counter is not established; if it does
neither, the screen keeps naming the pad of the last hit before the load,
resolved on the loaded kit. Only the screen of a kit declaring SDK 1.21 or later calls it, so its unit
(`DrumTrigger.cpp`) is the `played_pad` service's, which a build links only
with such a kit.

A drum kit's [extended](display.md#extended-drawing) screen is drawn by
the extended renderer
([`ExtendedDrawing.hpp`](../sdk/platform/opxy-1.2.1/display/ExtendedDrawing.hpp)) with the
same kit input as the plain one, from the same calls
([`KitScreen.hpp`](../sdk/platform/opxy-1.2.1/drum/KitScreen.hpp)). A whole-screen
kit's display file carries the template's header after the kit's drawing, its
bar as eight paths `bar_0`..`bar_7`; stock's control binder `8d521704` finds its
values and titles as on any kit's page. While Shift is not held, the renderer
clears each bar path's visibility byte (+92, which stock's path draw reads, as
for an extended display's hidden node) and blanks the eight texts each frame
after the kit's page has written them. A note player's extended page applies
its frame with the same retained frame application (`ExtendedRetained`,
[`ExtendedRetained.hpp`](../sdk/platform/opxy-1.2.1/display/ExtendedRetained.hpp)) in
the player's own unit. Neither adds an edit.

Stock paints the screen slots in ascending page order each frame, so page
numbers are layers. The compositor's loop advance is hooked: when the selected
page is an owned synth's, it is painted right after slot 0, beneath stock
overlays such as the octave indicator. Every other slot keeps its order and
page IDs are unchanged. The last slot is for the mod's page that shows, whose
number is past the table ([pages](loadable.md#pages)): it is painted only
out of order, never in its turn.

The stock SVG parser **asserts (halts) on a number with five or more decimal
places**, and parses exponents on a separate, unverified path. Every authored
asset is limited to at most four decimal places and no exponents.

### Alternate controls

On the engine page of an instrument track, an unshifted turn of encoder `e`
edits parameter `e` through stock's controller, which owns stepping, parameter
locks and publication; shifted turns edit `4 + e`. The engine page's
parameters are the first eight words of the vector the voice renders. Stock's
key dispatcher passes an encoder click (released without a turn or shift) to a
handler the engine page ignores.
[`SynthControls.cpp`](../sdk/platform/opxy-1.2.1/synth/SynthControls.cpp) replaces
both calls: while the engine page shows an owned synth with
[alternates](parameters.md#alternate-controls), a press moves the position to its next
parameter slot and a turn edits that slot. For owned synths, Shift's indices
4..7 map back to the same shown positions; continuous controls receive a copy
of the turn event with its step divided by ten, keeping detents and
acceleration. Stock consumes the event synchronously and still owns lock
editing and publication. The selection is GUI state per track, reset when the
track's engine changes. Other pages and unowned engines retain stock routing.

Holding the track key and choosing scramble randomizes the track's parameters
0..3 and its other preset groups, but never 4..7. Its last stock write is
hooked: for an owned synth, every alternate except an empty placeholder then
gets a value from the same stock generator.

On a drum track scramble takes another branch. It asks the selected track's
engine at `8c0b5314` and, for Drumline (4), calls `8d4d622c`, which re-rolls
each of the 24 pads' instrument type and settings, keeping its choke group,
publishing each pad through `8d4d5f18` and the change through `8d585ee8`.
An owned kit's engine ID failed that check, so stock took the synth branch:
it randomized the track's parameters 0..3, which a kit reads as offsets, and
left every key's stored settings as they were. The SDK aliases the check, as
it does the editor's, and at `8d4d622c`'s call re-rolls an owned kit's keys
instead: each key's model, and each control that model uses within its
scramble range, packed as the editor packs them, the pad marked with its
choke group kept, then published the same way. A key's pan, level and pad
fields (sends included) stay; a `padMix` kit's key it had not set up is set up
as its first edit would set it up, so it plays as before apart from the
scramble. Other tracks keep stock's.

The auxiliary-track controller already folds Shift into positions 0..3; owned
send effects on tracks 14/15 get the same fine scaling. Encoder turns clear the
pending-click flag, so a press-and-turn does not also click on release.

The same press handler sees clicks on a send track's FX page when the
auxiliary controller (vtable `0803fb6c`) is on top. For an owned effect with
alternates, a click moves the position to its next slot, and the turn hook
passes stock the shown slot, so stock's editor (`8d5ad5bc`) steps and
publishes it as any other. The selection is GUI state per send, reset when the
send's effect changes. The send page titles each position through the effect
record's parameter-name callback (`8d506c90`); its call at `8d53b642` is
hooked to name the shown slot. The value-text hook (`8d53b636`) reads a shown
alternate's current word (`8d587708(track) + 0x3864 + slot × 4`) and captions
it as stock does, 00..99, or with the machine's enum or division text.

When an effect is put on a send, stock fills all eight current words with the
effect's defaults but stores and publishes only the first four, so the audio
side would render words 4..7 as 0 until each is edited. Once per frame, from
the compositor's advance at its first page, the SDK checks each send: for an
owned effect new on it, it passes every word 4..7 whose stored value
(`project + 0x4080 + track × 0xe8 + slot × 4`, project `86bd027c`) differs
from the current one to stock's set (`8d5acf28`). Stock stores it and sends
it to the audio side (`8d5acd9c`, message 0xa1) as it does for any edit. This
runs once per placement, so a later parameter lock is left alone. GUI and
audio share no memory: values reach audio only through stock's messages.

Both controllers' edits, plain or locked, reach stock's encoder step
`8d5ad2e8(track, index, current, event)`. Its call at `8d5ad306` asks
`8c0b2468(track, index, &scale)` for the parameter's step count, or -1 for a
continuous one, with `scale` preset to 2. A stepped parameter moves
`scale × count` buckets, one per detent at speed 0 (`event[2]`, else two, and
more from 100 steps), from the bucket the current word falls in
(`word × buckets >> 31`), and stores the bucket's centre; the product must stay
below 256. The hook answers an owned synth's or send effect's enum slot with
its choice count and `scale` 1, so a detent selects the next choice, and passes
every other query to stock.

Stock draws each position's title from the engine record's parameter-name
callback and its value as a percentage of the vector word. The adapter
passes the selected track to the screen's parameter-vector getter after
refreshing alternate-control selection.
The engine-page title call maps the position to its shown slot; the record's
parameter-name callback always names the raw slot, including when called by
an LFO page. The screen shell passes stock a copy
of the vector with each position's shown word in place. Generated metadata
then supplies one-decimal amounts (0.0–100.0 without a suffix) and bounded positive
anchor-ratio captions on custom synth screens; enums and machine text overrides remain
discrete. FX pages retain their stock captions, except that a send page
hook (`8d53b636`, the value-text call in its loop over positions) lets an owned
effect name a `division` control's value, as stock does only for its delay
(effect 0, table `0x84056aa0`).

### LFO destinations

[`Lfo.cpp`](../sdk/platform/opxy-1.2.1/synth/Lfo.cpp) extends the engine destination
group of the Value, Random and Element LFOs on instrument tracks 0..7.
Generated metadata supplies each instrument's declared parameter count, encoder assignments and
record-ownership probe, without requiring its screen to be loaded. Only an
owned machine with five to eight parameters uses the extended routing.

Four calls to the stock range helper (`8d53f828`, `8d53fb18`, `8d540afa`,
`8d543280`) retain the selector's eight positions instead of folding them
into four. The live and parameter-lock quantizer calls (`8d5ad59e`,
`8d5ad4ba`) step among the declared slots and store their Q31 midpoints.
The instrument controller's click-publication call (`8c0b2d54`) cycles the
current full slot modulo the declared count before delegating to stock's
original setter. This bypasses its four-position click quantization without
changing other parameters or destination groups.
The engine-group audio call (`11a04260`) takes the full selector from R4,
decodes the same slot and delegates to stock's modulation function, which
still owns saturation and restoration. This path reads the audio engine
table and record ownership only; it does not call GUI or project getters.
It also corrects stock's destination scratch word (`84047950`) before the
existing modulation telemetry publication (`11a04628`). The GUI therefore
animates the same full parameter slot that audio modulates, while stock
retains the publication timing, amount and selected-track filtering.
Other destination groups and stock engines retain their original routing.
Three icon-strip animation calls (`8d54023e`, `8d541736`, `8d543d92`)
map slots 4..7 to their declared encoder using the caller's decoded group
and slot; sample engines repeat the four positions for their second row.
Element's name call (`8d53ffb0`) also restores the strip's
visibility for those slots. Its initializer's offset calculation (`8d53f888`)
uses the same mapping after stock stores the full slot, so reopening the page also shows the
correct icon. The full slot still selects the label and audio
destination; only the strip's scroll position is remapped.
The three name calls (`8d53ffb0`, `8d54107e`, `8d543970`) and icon mapping
clamp retained selectors beyond the declared count to the last slot, just
as audio does. Changing from a larger machine therefore keeps a valid name
and icon until the user edits the destination.
The [API guide](parameters.md#alternate-controls) describes saved-selector compatibility.

### Drawn shapes

Stock draws every visible shape again each frame. A path's outline is a 64-byte object of its Anti-Grain
rasterizer, in 1/32 pixels: a reset (`8d5ecdfc`), a start (`8d5ed96c`), lines (`8d5ed8a4`), and for a painter
its cells in order (`8d5edb28`, which closes the outline and sorts it with `8d5eda84`). A cell is one pixel that a
line crosses, 8 bytes, and the solid fill (`8d5ede3c`) walks them all. The screen's memory rows are its columns
([Developer tools](#developer-tools)), so a bar along the screen has two cells for every pixel of its length.

A build with the machine loader hooks those six entries
([`ShapeFill.cpp`](../sdk/platform/opxy-1.2.1/display/ShapeFill.cpp)):

- While every line of an outline runs along a row or a column, it keeps the corners in the outline's first
  block instead of making cells (state bit 8 at +56). The solid fill reads them as rectangles and draws those
  from the corners, with the opacity the cells would give. Rectangles that share a pixel, any other polygon,
  more than 60 corners, or another painter get their cells: the corners go through stock's own functions,
  and the outline keeps cells until its next reset (bit 9).
- An outline with cells is sorted by rows: its cells are counted by row, placed, and each row put in order.
  One over 2,048 rows tall or 65,535 cells is sorted by comparing.

Every pixel is stock's: `tests/test_shape_fill.py` compares both with stock's way, done pixel by pixel, on
random outlines. A build without the loader has stock's bytes there.

### Hidden pages

[`SynthPages.cpp`](../sdk/platform/opxy-1.2.1/synth/SynthPages.cpp) runs once per
GUI tick from track control's tick. The instrument controller's page word
(`080238bc`: 0 for the engine page, 1..3 for M2..M4) is set by `8c0b19c4`,
which M1..M4, track changes and menus all reach. When the selected track's synth
hides the page shown, the SDK calls `8c0b19c4` with the page shown before, or
the engine page. Only the envelope (M2) and filter (M3) pages can be hidden;
the LFO page (M4) always stays. A drum kit's page is in the same table; no kit
hides M3 unless it says so, since M3 is its [track filter](#the-track-filter-on-kit-voices).

### Track control

Stock keeps each track's live parameters at `g_project + 0x4080` (`g_project`
is the object at `86bd027c`), 58 words a track: the engine's eight controls,
then stock's own track parameters. They are the values edits, parameter locks
and sequencing set; the project saves separate base values. `8d5acea8(project,
track, index, value)` writes one live value and publishes it to the audio side
when it changed.

`8c0baacc`, the GUI's per-tick update, calls the void leaf `8d580074` just
before the sequencer tick. That call at `8c0baade` routes through
`sdk_gui_tick` ([`TrackControl.cpp`](../sdk/platform/opxy-1.2.1/track/TrackControl.cpp)),
which makes the original call first. The rest waits until 2.9 ms have passed
since it last ran, unless a key, a turn, a note or one of the SDK's own presses
waits, the selected track or the sequencer's state changed, or a live value
differs from the one written. Then it treats any live value that
differs from the one it last wrote as stock's, and runs every instrument
track's synth with [track control](machines/track-control.md#track-control) in track order (track
engines from `8d58781c`; a unique one only while no other track holds the same
engine), then the machine holding each aux track ([aux tracks](#aux-tracks)),
giving each every track's values without overlays. It writes their overlays through `8d5acea8`, the later track's
winning a parameter two overlay, and writes stock's last value back wherever
no machine overlays any more, unless stock has written there since. Values written this
way are live values only: the saved project keeps stock's base values. With no
such synth on a track, the hook makes only the original call.

The sequencer writes a step's parameter locks to the live values in
`8d5936c0`, plain or sliding toward the next lock, with three calls of
`8d5acea8` (`8d5937b4`, `8d5938c2`, `8d59396a`). They route through
`sdk_param_step_set`, which makes the call as stock would and notes the
parameter as locked: a lock always plays at its own value. While it holds, no
synth's overlay is written over that parameter; once stock sets it to anything
else (its next step), the next tick overlays it again.

Stock's controllers reach encoder edits through `8d5ad5bc`, which reads the
base value at track data (`8d587708`) + `0x3864` and passes it to `8d5ad564`.
Unless a step is held for a parameter lock, that calls the setter `8d5acf28`
with the new value; the setter writes the live value, the base value for synth
tracks, and publishes. The call at `8d5ad5ae` routes through
`sdk_param_edit_set`, which notes the parameter turned (pages show its own
value for a moment) and always makes the original call.

A machine's notes reach stock's live note-on, `8d595738(controller, track,
pitch, a3, a4, velocity, a6, source, time_low, time_high, flags, event)`, with
the arguments of stock's preview call sites (`8c0a6410`, `8d58e002`): the
note controller `860c6adc`, `a3` 0xf0, `a4` 0, `a6` 0 (a step object pointer
elsewhere), source 1, the time from `8d59357c(controller)`, flags 0 and no
event. Flag bit 0 marks a note stock's ordinary recording may take (the
extensions' accepted-note hook applies the same gate), so flags 0 is not
recorded. Stock keeps sounding
notes in a 50-entry table at `controller + 0x2a08` (count at `+ 0x3048`,
32-byte entries: track at `+ 0xc`, pitch at `+ 0xd`, source at `+ 0x11`) and
drops a note-on when it is full; the SDK starts a note only while the count
is below 32. The SDK's note-off is `8d595420(controller,
track, pitch, source, flags, event)` with source 1, flags 0 and no event,
which ends the table's note of that source. The SDK calls both from
`sdk_gui_tick`, in the main loop that also calls the controller update.

The turn hooks of the instrument controller (`8c0b15aa`) and the aux
controller (`8c08fade`) offer each event of an owned synth's position, at its
shown slot, to `sdk_control_turn` (set by the control service's GUI tick)
before stock's editor sees it; while the track's machine takes its own turns,
the hook records the sign of the event's first word (stock's step) with the
detents in its second, as the LFO's pick reads them (1..8), and returns
without calling stock.

Every page shows a parameter's value through `8d5ac9dc(project, track, index,
…)`. With a step held it shows that step's lock; otherwise it reads the live
value while either play flag (`860c9b39`, `860c9b3a`) is set and the base value
(`8d5ac910`) when not, adds the track's LFO amount when the LFO targets that
index, and clamps at 0. A jump hook replaces its choice at `8d5aca48` with
`sdk_param_shown(project, track, index, playing)`
([`track_control_hooks.s`](../sdk/platform/opxy-1.2.1/track/track_control_hooks.s)),
then resumes at `8d5aca8e` to add the LFO amount. An overlaid parameter shows
its overlay, playing or not, except for 40 GUI ticks after an encoder edit of
it (`sdk_param_edit_set`), when it shows the base value that edit changed;
every other parameter shows as stock shows it. The host track's eight engine
controls reach the synth through the same getter, so their LFO amounts are
included.

That LFO amount comes from stock's telemetry, a table of 31 words at `080376e4`,
one table on each board. `8d4d666a(id, value)` sets a word and marks it changed,
and the audio board sends changed words to the GUI's table (message `0xb4`,
received at `8d5b1ad2`). Ids 0x16 and 0x17 are the LFO amount: one pair with no
track in it, published only for the selected track (`11a045d2`, and again in
`8d4d68b8`). The getter adds it to whichever track's parameter matches its slot,
so a machine's LFO stops when another track is selected.

For a machine on track 12, the aux evaluator's publish call at `8d50f422`
(`sdk_lfo_aux_publish`) makes stock's call, then puts the track's own amount in
id 25: `0xa` in the top four bits, the track in the next four, the slot in the
next eight, and the amount's top 16 bits. `8d5aca48`'s stub then asks
`sdk_lfo_held_amount`, which uses that amount for this track in place of the pair
while the track's LFO is on (track data `+0x24`). No stock code writes or reads
id 25. Ids 4..11 are the instrument tracks' meters, and 12..19 have no writer but
are read as `selected + 4`, so they would show on aux pages. One word carries one
track. Silent machines on instrument tracks are not covered: their LFO is
evaluated only for the selected track (fallback pass, `8d5123e4`).

Stock keeps mute per scene, in the scene records at the project's data (the
word at `840a0524`) `+ 0x98`, 33 bytes a scene: each track's pattern, then each
track's flags, in which `0x02` is muted, then one more byte. The current scene
is the byte at `+ 6`. Aux + track key and the mixer both set it, and a new scene
copies the current one's flags (measured on the device with a read-only memory
probe). While a synth's track is muted in the current scene, the tick hook
applies none of its overlays and tells it (`Input.muted`).

### Aux tracks

With the optional Four LFOs capability the Aux turn entry at `8c08fa0c`
checks for the active controller and the shared LFO page (31). Other turns
replay the prologue and continue through the usual Aux router. The audio loop
gets each track's words at `8d5106e8` before testing the visible on flag.
R7 points at its current phase in either memory layout. The three copies run
through `8d50f3a4` with independent phases, reset alongside stock at
`8d50f2f6`. The visible oscillator runs last. At `8d51072c` stock restores
that slot, then the SDK unwinds just that track's three saves in reverse order.
The calls at `8d50f422` and `11a04628` pass the visible slot to stock.
For each background slot the renderer keeps the most recent destination
and signed high 13 bits of waveform and depth in one word. At most once
every 32 ms the audio service takes the selected track's three readings,
clears them and tries one 42-byte B5 snapshot after machine telemetry.
An empty set sends nothing. Service key `0x4002` uses wire track zero and
the actual track plus one as generation. The GUI discards old sequences,
multiplies the signed fractions and checks for stale knob readings every
eight GUI ticks. Readings expire after 96 ms without a new frame.
At `8d5aca48` it sums matching enabled slots with the visible amount and
saturates before the stock base or live addition. A controller on the shared
CV page bypasses this sum to avoid counting its modulation twice.

For a shared CV controller, id 25 instead carries the combined engine-control
deltas. Its high nibble selects controls 0-3. The other bits store signed
amounts in index order with 28, 14, 9 or 7 bits each for one to four changed
controls. This packing affects only the GUI-side controller input.

One controller object serves the aux tracks (method table `0803fb6c`, object
`08014db4`). The selected track is the byte at `840a0534`; its page tab, M1..M4
as 0..3, is the word at `0801eae4`, which `8c08f74c(controller, tab)` sets. Its
sites are in `8c0…`, out of relative-branch range of the module, so each hook
there replaces eight bytes with an absolute call, and a stub
([`aux_hooks.s`](../sdk/platform/opxy-1.2.1/track/aux_hooks.s)) either replays those
bytes or leaves the stock method as its own epilogue would. No stock branch
lands inside any of the eight bytes; the M1 handler's call at `8c08fd5a` is not
usable for that reason (its branches share `8c08fd60`).

| Site | Replaces | Does |
| --- | --- | --- |
| `8c08f6ec` | `UNLINK; R0 = 1; RTS`: Shift + M1 in the shifted-key method (+0x10, `8c08f6b0`), which ignores Shift + M1..M4 | Opens the chooser on track 12; on the sends, stock's effect list (`8c08f60c`) |
| `8c08f610` | Just after the `LINK` of `8c08f60c(controller, track)`, Shift + track key, which acts on the sends only | Opens the preset list on track 12; otherwise replays the four instructions and returns into stock |
| `8c08f540` | `P1 = 840a0534` in the page method (+0x2c, `8c08f53c`) | Returns the machine's page on every tab except its explicitly enabled shared M4 LFO |
| `8d512214` | The audio loop's call of the CV output `8d50f1cc` (voltage from word 0, mode from word 14) | Skipped while a machine holds track 12; once, clears stock's held CV notes (`8d5b59a0`) and lowers the gate (`8d5b5f78(0)`) |
| `8d50e95c` | Note on's call of the CV gate `8d5b5fe0` | Skipped while a machine holds track 12 |
| `8d53d2a0` | `P2 = 84056d50` in the aux LFO's destination label `8d53d160(track, group, slot)`, for group 0: stock's fixed `param1`..`param4` | While a machine holds the track, returns its parameter's name from the engine record (`8d506c4c`), as tracks 1-8 show theirs; otherwise replays the load |

A track holds a machine per pattern, as tracks 0–7 hold an engine: by its
engine number in the pattern's engine word (`+0x18`), which `8d58781c` reads
and `8d5877e4` sets, marking the project changed. Stock keeps 18 there on aux
tracks, copies the word with a pattern and saves it; its readers on aux tracks
only compare it with stock engines (MIDI 29, Drumline 4, the sample engines).
Taking a pattern over keeps the role's eight controls aside, with the project
in its [companion](projects.md#open-xycontrol)
([`AuxTracks.cpp`](../sdk/platform/opxy-1.2.1/track/AuxTracks.cpp)). GUI and
audio share no memory: while a machine holds track 12, the GUI writes the mark
`0x4f584155` to its last live word (57), which stock never locks, through
`8d5acea8`, which publishes it; the audio hooks read it from the audio side's
copy of the track's words (`84eab39c + track × 0xe8`). The mark is never a
stored value: the base setter (`8d5acf28`, then `8d587a20`) bounds no index,
and stock re-publishes live values now and then (when the sequencer starts),
so the audio side stays silent until the mark has been missing for 512 of its
blocks. Giving the track back publishes `0x4f58524c` there instead for a few GUI
ticks, which ends that hold at once; machines see the stored value of word 57,
never either mark. Taking the track over keeps the role's eight controls aside and sets
the machine's defaults through `8d5acf28`; giving it back restores them.

A project load reaches the SDK from inside stock's read (`8d58913e`), before
the loaded project is in use: touching a track there (`8d587708` and the
setters above) fails stock's assertion `data.cpp:985` at boot. The restore only
records the holder; the next GUI tick marks the track.

The patterns are still the old project's until stock swaps the loaded one in (`8d585cdc`), and with them the count at
`840a0538` changes. Only then does the tick drop the controls kept for a pattern that holds no machine.

A held aux track owns its input before stock's CV dispatch. The hook at
`8c08fd30` covers 12 complete bytes after the unshifted key handler's prologue
(`P2 = 50`, the parallel `R2 = R0; P1 = [P0]`, and `R7 = R0`). It consumes
M1?M4 and machine-page encoder clicks. The hook at `8c08fa14` covers the
complete eight-byte `P5 = 840a0534` load after the encoder handler's prologue.
It sends machine-page turns directly to the SDK editor. Neither interval has
an internal branch target. Both stubs preserve stock's input arguments and
replay replaced instructions on fallback; handled paths unwind the original
method's saved registers and frame. Only `sharedLfo: true` delegates M4's
page and input to stock. Instrument `hidePages` polling never handles aux
tracks. The shared LFO retains the track's existing LFO settings.

Project load/new-project callbacks discard transient overlay bookkeeping
without dereferencing stock's project during deserialization.

**Presets.** Stock's instrument preset browser is a folder browser: the
factory's `content/presets/<category>/<name>.json` and the user's
`/fat32/presets/<folder>/` (presets as `<name>.preset/patch.json`), each naming
its engine in `type`. It lists any `.json` in the user's folders, so aux
presets live apart: `content/aux_presets/<folder>/<name>.json` (installed) and
`/fat32/aux_presets/<folder>/<name>.json` (the user's). The SDK lists them with
stock's folder calls, as its preset scan (`8d56db50`) makes them:
`8c0be54a(path)` opens a folder, `8c0be6a4(folder)` gives the next entry (its
name inline at +0xb), `8c0be7b2(folder)` closes it. The list is the [stock
browser](#stock-browser) with a second column: folders as rows, presets as
their items. Stock's preset browser shows that column's controls with
`8d5501ec(screen, 1)`; knobs 2..4 then scroll and press it. Moving onto a
folder highlights its first preset.

**MTP.** Stock's MTP allowlist is a table of 16 folder patterns, then file
patterns (pointers at `os.ldr` offset `0x5c538`). Four text edits make room
without losing a stock path: both sample folder depths share one folder
pattern (`840ae32c`), freeing `840ae308` for `^/aux_presets/?[\w\- #-)]*$`; the
`.aiff` and `.aifc` patterns of preset folders share one file pattern
(`840aedfc`), freeing `840aee6c` for the user's aux preset files.

## Aux Brain

Stock's Brain (track 9, 8 from 0) moves the notes of instrument tracks 1 to 8 only. Every
note start on any track, sequenced or live (keys `8d594278`, MIDI in `8d57cef8` and
`8d57d5e8`, previews), goes through `8d595738`, which builds a 32-byte note record (its
track at +0xc, its pitch at +0xd, the source pitch at +0xe) and, on its immediate path,
loads +0xd into R1 at `8d595a3c` for `8d58c418`, the project transpose, at `8d595a40`.
The result goes to the audio board (`8d4dc490`) and, for the MIDI track, out as MIDI
(`8d57a174`). Stock's per-tick remap (`8d58c474`) maps its held notes' source pitch through
the Brain, `8d58c250(track, pitch, flags)` with flags `{0, 0}` (the key's transpose, then
the chord's or the scale's snap; the pitch unchanged with no Brain set), for tracks up to 7
only, and retunes them through the audio board (message 0xc3), never through MIDI; raising
its limit would leave MIDI notes on.

The `aux_brain` capability takes three loads of a record's pitch into R1 instead, each
4 bytes, `R1 = B [SP + n] (Z)`, replaced by a CALL to a stub in `aux_brain_hooks.s` that
does the load itself and then maps R1 with every other register kept (`hook.inc`); stock's
next instruction calls the project transpose with R0 the track and R1 the pitch:

| Site | Stock function | Track | Pitch | SDK |
| --- | --- | --- | --- | --- |
| `8d595a3c` | note start, `8d595882` | R0 | SP + 0x65 | `sdk_aux_brain_start`: the Brain map with flags `{0, 0}`, remembered per aux track and source pitch |
| `8d59554c` | release, `8d595420`, after it found the record | R6 | SP + 0x49 | `sdk_aux_brain_held`: the remembered pitch |
| `8d59285e` | retrigger cut, `8d592750`, before the same key starts again | R0 | SP + 0x35 | `sdk_aux_brain_held` |

The record's +0xd stays the source pitch, so every stock lookup by pitch (a key's release
`8d5941ac`, MIDI in's `8d57d6d0`, the retrigger's) finds the note as stock does. Tracks
other than 10 (MIDI) and 11 (CV) pass unchanged. The Brain map runs on the controller
path, where stock runs its remap.

## Developer tools

The `dev_tools` capability ([messages](dev-tools.md#messages)) is `DevTools.cpp`, linked with its one hook.

**Messages.** te-serial frames from USB MIDI are queued for the MIDI command handler, whose update
(`8d5774b8`) runs in the GUI main loop just before the controller update. It copies each frame to a stack
buffer (route, number, type, length, payload, CRC), handles types `0xba` to `0xc2` through a table, and
calls the common dispatcher `8d5aeb58(handler, frame)` for every other type. The dispatcher handles types 1 to
14, `0x70`, `0x71`, `0x73`, `0x93`, `0xb0`, `0xbd` and `0xc8`; any other only reaches a log line. The hook
replaces that call at `8d577530`. Answers go out as stock's do, through `11a00cbc(link, frame)` with the link
at handler + 4: it numbers the frame and fills a zero route with the link's reply route. On a device,
answers of 248 payload bytes arrived and longer ones never did.

**The screen.** The display task (`8c0b5888`) draws into two buffers in turn, whose addresses are the words
at `84017a60` and `84017a64`. It stores the one it is about to draw into at `08035d44`, draws and presents it,
then clears the byte at `8400e6f1`, which the vsync callback (`8c0b5994`) sets when it wakes the task. So
the finished frame is the buffer at `08035d44` while that byte is clear, otherwise the other one. A buffer is 480
columns stored right to left, each 256 RGB565 pixels from the top, of which 222 are visible.

**Keys.** The MIDI router (word `840706cc`) holds eight port records of 0x6c bytes from +4: in use when the
first word is not 0, the port's id at +4 (`a5bd0000` is the computer) and flags at +0x2c. Bit 3 is remote
mode. Stock's SysEx `0x70` sets the same bit (`8d576f26`), only if the file `/yaffs2/op1.dev` was there at
start-up.

**Patterns.** `8d585c34(track, pattern)` selects a track's pattern in the current scene, as stock does after
adding one (`8d587d58`). The project (word `840a0524`) holds the current scene at +6, each scene's 33-byte record
from +0x98, starting with the tracks' selected patterns, and track t's pattern count at
+0xd7c + t * 0x53f44 + 0x53f40.

Four LFOs wraps the display task's draw call at 8c0b590a. The original
renderer runs first. Only stock LFO pages 26 through 31 on the matching
instrument or Aux M4 page receive markers. The GUI task checks the current
buffer against the display pair and writes the empty left margin before
stock flushes the frame. The selected slot uses the stock pattern's enable
flag. The other three use their GUI enable flags. The display task caches
four shapes for the on/off and selected/unselected combinations. Knob
animation continues to use the modulation reports independently.

Four LFOs reads the sound link mask at +0xc and source pattern indices
at +0xe before consulting the scene. Its two full-pattern clipboard hooks
replace the ROM copy calls at `8d581a5e` and `8d581ad8`. They copy the original
record and mirror the corresponding companion row by pattern address.
Partial paste across track groups leaves the destination LFOs in place.
Sound copy and paste at 8d581d7c and 8d581f02 retain destination automation.
Synth presets carry the optional open-xy.lfo-v1 hex row through the stock
writer and apply calls at 8d4e5918 and 8d4e35bc. The selected oscillator
remains in the ordinary preset. The step handlers at 8d5939b0 and 8d593b2c
follow both native lock paths. The pattern refresh at 8d597682 sends the
settings for all four oscillators in one processor-link message (type 0xe1). The dispatcher
at 8d5b18c4 validates a complete row before publishing it to the renderer.
Loadable builds share the dispatcher. The LFO service does not claim USB.

## Sample engines

Stock's sampler, multisampler, drum and drumline engines are synth
registrations with record flag 1. Before calling such an engine's factory, the
voice allocator acquires the track's cached sample and publishes it in a global
that the factory reads. The SDK registers sample engines the same way and
passes the sample as a read-only `opxy::SampleView`: 16-bit PCM in RAM, frame
count, rate and channel layout. Tempo, tick position and play state come as an
advisory `opxy::Transport`. Sample selection uses the stock sample page.

Sample engines declaring stereo output write 64 interleaved L/R frames to
the stock 128-word scratch buffer and select the stock stereo mixer; mono
declarations retain 64-word output.
The stock stereo PCM reader consumes packed left/right 16-bit pairs, while
its output writes alternating 32-bit left/right words.

Requirements: flag 1, an engine ID of 34–255, and page 2 or 7. The engine never
touches the sample cache or its lock.

A nonzero byte at `840a052d` has the next GUI frame gather every track's samples again (`8d593594`). The loader sets it
when a machine becomes active, as stock gathered none for an engine that wasn't there.

Stock's sample predicate and note-region dispatcher also have explicit engine
ID checks. One table, built at startup from the selected sample machines'
records, describes them ([`SampleCallbacks.cpp`](../sdk/platform/opxy-1.2.1/sample/SampleCallbacks.cpp));
[`SampleMachines.cpp`](../sdk/platform/opxy-1.2.1/sample/SampleMachines.cpp)
admits an ID only while its registration is still ours, and an owned engine
borrows a stock payload: the sampler's on page 2, routed as the sampler's one
sample for every key, and the multisampler's on page 7. Track and voice IDs
stay unchanged. Stock,
absent and conflicting registrations follow the original paths. The first
sample machine in a build enables the `samples` service; further ones add no
firmware patch sites.

The preset writer has a separate engine-ID switch before its sample-region
serializer. The SDK aliases only that switch to the owned engine's sampler
base. The writer retains the machine's saved type and exports the sample paths,
outer and inner markers, tuning, level, flags and tagged settings. This also
preserves the live sample when stock reloads a newly saved preset.

Stock starts these voices through a separate note-start method; factory
creation alone does not start or choke a voice.

The factory's index is a voice wrapper's number. At audio init the voice
manager (`8d51c640`) builds its 27 wrappers in one loop, and the wrapper
constructor (`8d51c546`) stores the loop count, 0..26, in the wrapper's byte 0.
The engine factory dispatcher, `8d506e92`, has one direct caller in the image,
the voice start (`8d51adf8`), which passes that byte, for the sampler's and the
drum sampler's voices alike; indirect calls to the dispatcher were not traced.
No note, steal or start path writes the byte. The voice start stores
whatever the factory returns at `wrapper + 0x94` and calls it at once (method
`+0x14` for a sample engine) and on every render, never checking for null; so
a sample adapter below 256 voices answers an index it refuses with a shared
inert object, not null. Page 7 maps notes to
the stock 24 canonical pads. Optional same-key choke is scoped to track and
canonical pad, and checked before DSP or analysis lookup.

### Hooks

Hooks that replace a CALL are C++ with the C ABI. Hooks entered inside a stock
function are tiny assembly stubs: they save everything compiled C++ may
clobber through one routine pair ([`hook.s`](../sdk/platform/opxy-1.2.1/runtime/hook.s):
R0-R3, P0-P2, ASTAT, the I/M/B/L registers, both hardware loops and both
accumulators), call C++, and replay or deliver what stock expects. Stubs remain
only where the contract is not C: an argument in R5, outputs in R5/R7/P4/CC, a
return-address marker, the caller's frame, and replayed instructions.
Stock addresses used by more than one unit are in
[`Stock.hpp`](../sdk/platform/opxy-1.2.1/runtime/Stock.hpp); every sample record
offset is in [`StockSample.hpp`](../sdk/platform/opxy-1.2.1/sample/StockSample.hpp).

### Sample analysis

The analysis service owns preparation, allocation and reclamation; the audio
callback only reads published data. Entries are keyed by sample object and
engine. The GUI marks assigned paths of analysis machines through the cache
message's priority byte, which carries only "assigned", so the file worker
prepares each such sample for every registered analysis machine, each within
its own budget and all within the 2 MiB they share. Browser page 4 suppresses
new requests: stock auditions replace regions while it is open. Results are
released before stock frees the PCM object.

### Pad settings and the drum page

The paired held-pad key handlers recognize owned drum-page machines as stock
drum ID 3 for slicing and pad copy/paste; the track retains its real ID. Stock
copies the complete pad record for each slice. The clipboard bridge preserves
settings within the same machine, uses destination defaults across machines,
and removes SDK tags when pasting into stock. It restores the clipboard after
each paste, including failure, so subsequent pastes retain the source settings.

The tap slicer auditions an owned drum-page source once, forwards. Machines
with `sliceTiming` supply a source clock matching frozen settings, live
parameters, track transpose and project tempo. Other machines audition raw PCM
at the original file rate. The SDK extends only the scoped source note's stock
packet with a versioned snapshot, keeping the original note prefix unchanged.
The audio receiver validates length, tag, engine ownership, track, key and range
before publishing role-local state; GUI globals are not a transport. Snapshots
are retained per track/key because stock can construct a pending voice even
after its note-off. A new ordinary manual note clears only its matching slot.

The factory matches the parent note's identity and manual provenance, then
copies the snapshot into the voice. Subsequent cuts cannot move that audition's
playhead; later control and tempo edits apply to the next audition. Scoped
source note-on/off calls preserve the source pad through stock keyboard
remapping and project transpose. Ordinary and sequencer notes retain their
normal routing and playback. No audition state is saved in a preset or project.

Pad settings occupy the stock pad record's fade word as a tagged 18-bit value,
padded to survive stock's integer/float serialization. Values up to 65535
retain the original 16-bit tag; larger values use an extended tag. Both tags
round-trip exactly and are recognized in assignment, audio and copy/paste.
For a machine with pad
settings the drum bridge owns that word: stock does not paint a fade, the
Shift encoders 2/3 never reach stock, and presses never enter stock's mode
cycle. With drum controls they reach the machine instead. Unowned
registrations delegate to stock.

The edit-multiple controller's separate turn and encoder-click paths route
through the same machine callbacks. Stock owns the selection mask. Canonical
pad indices are converted back to played notes before the octave-aware region
lookup and publisher, so edits reach the selected pads in either octave.

The assignment bridge validates worker generation, track, key and frame count
before supplying file metadata to `sample_assign`, then initializes the owned
region over the full loaded sample and restores the replaced pad's pitch,
reverse and volume before stock publishes it. A completed recording takes the
same path when the recorder initializes its region, with `recorded` set, the
recorder's frame count and 44.1 kHz rate, and no file metadata; it never
consumes the file worker's pending metadata. The loader caps a file at
882,000 decoded frames (20 s at 44.1 kHz). With the `long_samples` capability
([settings extensions](extensions.md#settings-extensions)) the
profile's `limit` edits raise that to 1,048,575 (2^20 - 1) in the loader, the
region setter and the project region parser; the recorder keeps 882,000. Assignment looks up the raw note once and
stores the canonical key through the owned initializer hook, avoiding a
second octave conversion.

The drum page paints a temporary copy of the pad record: the machine's
effective pitch and play mode, never the saved tuning, markers or reverse. A
local GUI parameter vector keeps stock from adding the live pitch offset twice;
the original vector still drives stock's waveform trim overlays. Owned pages
show the outer markers. The live/step editor's pitch classification also
recognizes owned drum-page machines, so parameter zero uses stock's ten-cent
stepping and lock handling. Saved pad pitch uses the same step, stored in
stock root/fine fields and published through the existing region handler.

The sample adapter reads track transpose from the stock per-track audio
parameter table using stock note-start's 73-position mapping to -36..36
semitones, separately from pitch increments, which also include absolute note
pitch and modulation. Drum-key routing passes stock's track octave to its key
mapper and publishes the octave in a per-track word; the octave setter also
publishes each change. Audio maps notes with that snapshot and the same
integer mapping, without calling GUI project or pattern getters. Choke uses
the canonical pad; the raw note minus the canonical pad is `drum_transpose`.

## Project companions

Stock saves every project, the workspace included, through one function,
`save(project, path)` (`0x8d599074`), which `0x8d585e98` calls once, at
`0x8d585eda`, with stock's project object. That call is hooked: the SDK calls
stock `save`, and when it succeeds reads the saved file back with stock's
newlib `fopen`, `fread` and `fclose` (`0x8fed0348`, `0x8fed05bc`,
`0x8fed00ae`) for its size and CRC-32, then writes the companion beside it with
`fwrite` (`0x8fed0780`) ([`ProjectCompanion.cpp`](../sdk/platform/opxy-1.2.1/project/ProjectCompanion.cpp)).
The machines it lists are the collection's, from their link-time numbers; a
kit leaves out machines with number 0. A failed save writes nothing.

Stock loads every project, the workspace at startup and each project opened,
through `load_project(path, commit)` (`0x8d5890b0`). It deserializes the file
into the inactive of its two project buffers with one call,
`deserialize(project, path)` (`0x8d599b10`, at `0x8d58913e`), then validates
the buffer (`0x8d589024`) and makes it pending. The buffer is the inactive one,
so no other reader should see it mid-edit (inferred from the buffer selection,
not traced end to end). That call is hooked: the SDK calls stock `deserialize`, and when it
succeeds opens the `.oxy` beside the `.xy`, measures the `.xy` as the writer
does, and uses the companion only when its binding matches, its
`open-xy.machines` section is version 1 for `opxy-1.2.1`, and the whole file
is valid JSON of at most 144 KiB ([format](projects.md#format)). The reader
streams the file through a 4 KiB buffer and keeps no document; its
[limits](projects.md#reader-limits) are part of the format. Any problem
leaves the project as saved, and the load never fails because of its
companion.

A project holds its machine per pattern: track `t` (0–15) starts at
`project + 0xd7c + t * 0x53f44`, its pattern count is the word at track
`+ 0x53f40`, pattern `k` starts at track `+ k * 0x53f4`, and the pattern's
machine number is the word at pattern `+ 0x18`, the one stock's track-engine
getter reads. Instrument tracks 0–7 hold engine numbers there and send tracks
14 and 15 effect numbers. Stock keeps 18 on tracks 8–13; on the CV track (11) a
pattern a machine [took over](#aux-tracks) holds its engine number. Projects
store no page number. The reader maps every pattern's number on tracks 0–7 and
11 through the companion's engines and on 14–15 through its effects, all at
once, so two machines can trade numbers. A number the companion does not list,
a stock machine's, stays.

A listed machine this firmware lacks (absent, left out of a kit, or now the
other kind) gets stock's own fallback written into every pattern: Prism (18)
on an instrument track, which on the CV track is stock's own value, so the
pattern is CV again, and no effect (0) on a send. No pattern is left with a
number stock would have to correct, and none can open the machine this
firmware's layout gave the old number. A number two listed machines claim is
treated the same way, and a machine listed twice counts once, by its last
entry, as in `tooling/projects.py`. The firmware shows no notice for a missing
machine yet.

Each pattern's note player type is the word at pattern `+ 0x34`. Stock reads it
only after deserialize: `load_project` calls its validation (`0x8d589024`, at
`0x8d589184`), which calls `0x8d588f2e` for each of the 16 tracks and that
`0x8d588d80` for each pattern, where the players hook (`0x8d588d94`) keeps a type
a player of the build has and stock turns 1 and every other type from 5 into
Arpeggio (2). So the same hook, after the machines, maps every pattern's type on
all 16 tracks through the companion's `open-xy.player-types`, all at once, when
the companion's machines apply ([format](projects.md#open-xyplayer-types)).
Its machine IDs are matched against `sdk_player_machine`
([`PlayerMachines.cpp`](../sdk/platform/opxy-1.2.1/player/PlayerMachines.cpp),
the players service; `kit_absent` without it): each row of the player table with
its type, the ID from a built-in player's record (its companion row, which the
machine tables keep out of `sdk_companion_machines`) or from the loader's slot
(`sdk_loader_player_id`, for a file that is off, refused or missing too). A listed
player this firmware lacks, and a type two listed players claim, become Arpeggio.
A companion without the section takes the types its `open-xy.players` names
(read from the players' part first, when it has one): the current scene is the
byte at project `+ 6` and track `t`'s current pattern its record's byte
`+ 0x98 + scene * 33 + t`. The writer lists the same players, sorted by ID,
between `open-xy.parts` and `open-xy.players`, and the locks' budget leaves 128
bytes for the section and 32 for each player. The loader then loads the slots
the translated types name, and publication finds them.

After those numbers, the same hook gives track control machines what they kept:
in builds with the control service (through `startup.cpp`), it decodes each
machine's `open-xy.control` entry from a companion whose binding matches and
calls its `control_load`; with no matching entry, `control_load` gets 0 bytes.
A failed load changes nothing. The same save and load hooks keep the
[step-lock handles'](#step-lock-handles) `open-xy.locks` section, in builds that
link them.

A new project reads no file. Stock clears the project through `0x8d588114`, or
clears it at random through `0x8d588988`, called for a new project only at
`0x8d572f70` and `0x8d572ff8` (the clear's other caller is the boot fallback, when
no machine has kept anything yet). Both calls are hooked: unless a project is
loading (the word at `0x840a0528`, which makes both clears do nothing), every
track control machine that keeps data then gets 0 bytes from `control_load`.

Stock's MTP view lists only paths matching a table of regular expressions
(`0x840ae0c4`…), and under `/projects` only `.xy`. Three text edits rewrite
the workspace and project patterns in place to `\.o?xy$`. Dropping a redundant
`\d` (already in `\w`) from one character class keeps each string's length;
the workspace pattern uses its padding.

## Presets

At boot, stock scans `content/presets` (factory presets, which the device
never deletes or moves) and then `/presets` (the user's). For each preset it
reads the top-level `"type"` at `8d4eed56`, and lists only presets with one.
The SDK hook ([`Presets.cpp`](../sdk/platform/opxy-1.2.1/project/Presets.cpp)) calls
the stock reader unchanged and then, on the factory pass, empties the type
when no engine of that name is installed: neither stock's resolver knows it
nor is it one of the build's machines. Such a preset, for example the default
preset of a machine a later build left out, is then not listed; its file stays
on the device. Until stock's engine name map exists, every name counts as
installed. User presets stay listed: stock deletes a user folder that lists no
presets, so hiding them could delete them.

Sound packs (`content/dlc/<id>`) go through stock's folder walk `8c042934`, which
lists a folder, hands its folders and files to a callback, and walks each of those
folders. Stock walks all of `content/dlc` for the names of the packs, on both
processors for the sample browser's shortcuts (callback `8d5b92c6`) and once in the
preset scan (`8d4e97a0`), then each pack's `presets` folder (`8d4ea9fc`). It keeps
only `.json` files there, and only `patch.json` in a `.preset` folder.
`sdk_walk_folder` takes over the walk's call of itself at `8c042a78`:

| Callback | A folder in the listed one |
|---|---|
| Pack names (`8d5b92c6`, `8d4e97a0`) | Not entered |
| A pack's presets (`8d4ea9fc`), `.preset` folder | Not listed: `patch.json` is looked up by name, and a folder without one is left out, as in stock |
| Anything else | Stock |

One difference: a preset inside another preset's `.preset` folder, as a folder or a
`.json` file, is no longer found. The file browsers, factory presets, user presets and MTP do not use this walk;
the files of a single preset (`8d4e3018`) are still listed in full.

### Preset jobs

Stock reads a preset on `bg_worker` and applies it (`8d4e35a8`) in the job's completion, on the events task. A job has
its type (a vtable) at `+0`, a key at `+4` and its track at `+8`. Vtable entries: run at `+8`, cancel at `+0xc`,
whether it has a completion at `+0x14`, completion at `+0x18`.

| Type | Posted by | Run | The parsed preset | Applied when |
|---|---|---|---|---|
| `84039c44` | `8d4df688`: a track's engine is chosen, with that engine's default preset | `8d4dec40` | `+0x10` | its byte `+0xdcc` is set |
| `84039c68` | `8d4df400`: a preset in a USB MIDI message | `8d4de7bc` | `+0x28` | always |
| `84039c8c` | `8d4df490`: a preset file is chosen or auditioned | `8d4ddcec` | `+0x30` | its ticket `+0xc` is the track's newest (`84039bd8 + 4 track`) |

All three read the preset with `8d4e556c(preset, track, json)`, which stores its engine's number at `+0x128`, then the rest
with `8d4e4074` (called at `8d4e56e4`). The queue is at `08037d78`: 128 jobs, the index of the next one, that of the first
free place. The running job is at `8403984c`. The worker skips a job when the next in the queue has the same key: `0` for the
first two types, `-1` (never the same) for a file's. So only a file's jobs can queue up, and those with an old ticket return at once.
Confirmed by disassembly.

## Stock voice allocation

Stock's note-on (`8d51ddc4`, the DSP board) refreshes the pool (`8d51cc4a`), tries
the same note (`8d51c8ae`), then a free voice (`8d51c994`, at `8d51de82`), then a
steal (`8d51ca94`, at `8d51deb0`), which `8d51ad04` fades over one block before the
note starts on that voice; a steal clears pool `+0xd8`, so the next refresh
recounts the tracks. The pool: 27 voice pointers, limit words `+0x6c` (0 means 8),
counts `+0x8c` (category 0) and `+0xac` (category 1, `R2` of the note-on: its
argument 6 equal to 1; meaning unknown), category 1's active count `+0xd0` and extra
budget `+0xf0`, active `+0xd4`, budget `+0xec`. A voice: note `+0x50` (0xff free),
gate `+0x51` (set at a start, `8d51a820`/`8d51ad04`; cleared by the note-off `8d51a928`, which also calls the voice's release, and the one-block kill `8d51a998`), the
drum classifier byte `+0x4e` (as in [Idle cut](#idle-cut)), the amplitude envelope
stage `+0x24`, level `+0x18`, age in blocks `+0x8c`, and the track and category it
plays for, `+0x65` and `+0x66`. Stock's choice (`8d51ca94`): at the note's track's
limit only its own voices; otherwise its own, any over its track's limit, and any
auto track's (category 1 ones for a category 0 note only while category 1 is over
its budget). It prefers voices whose gate is off, then the note's own track, then
the lowest score, then the oldest. A voice's engine number is `+0x114` and its object `+0x94`. A free voice keeps both,
and until the next block builds the new note's object, a note's start and its note-off (`8d51e268`) call the old one: an
object's memory may go only once no voice names it. The score is `INT_MAX` under 8 blocks old; for
a drum voice (`+0x4e` set) 0 with its gate off, else `INT_MAX`; for any other voice
`INT_MAX` at stage 1, else its level.

### Voice limiter

At the end of every block stock's limiter (`8d51e4c4`) sheds voices under load: the
budget cut (`8d51cf3c`, choosing in `8d51ce6a`) and the quiet-tail kill (`8d51e3fc`).
The audio task has the highest priority on its processor, so while blocks take longer
than their period nothing else there runs, note-offs included: the limiter alone can
bring the load down.

A killed voice is in envelope stage 6 with its gate off (`8d51a998`). Its next render
moves it to stage 7 (`8d51b894`, the only writer of 7; nothing writes a higher stage), and
the block after frees it if it still is in stage 7 (`8d51b1ec`). Stock's limiter passes
over stage 6 only, and prefers released, quiet voices: on overloaded blocks in a row it
kills the same dead voice again, back to stage 6, before it can be freed. That voice then
takes the cut's place every block, no sounding voice is cut, and the load never falls.

Every build changes the three tests (`8d51ceac`, `8d51d066`, `8d51e442`) from stage 6 to
stage 6 or more, each still only with the gate off. A stage-7 voice with its gate on is a
stolen voice about to restart its note; it can be cut as before.

### Voice recount

The recount (`8d51cc4a`) counts in the pool itself: it zeroes `+0xd4`, `+0xd0` and the
tracks' counts, adds one per voice, and sets `+0xd8` (done) last; rendering clears
`+0xd8` every block. The note-on calls it (`8d51de08`) in a task the audio task can
interrupt. The limiter's own recount (`8d51e57a`) then runs in between, the note-on adds
the rest of its count on top, and the pool says up to twice the voices there are. The
note-on takes that for a budget overrun (`8d51c4d6`), and its cut (`8d51df7a`, to
`8d51cf3c`) kills as many sounding voices as the count is too high.

Every build sends the two calls that can run outside the audio task, `8d51de08` and the
budget cut's `8d51cf46`, to `sdk_voice_recount`, which masks interrupts around stock's
recount and puts them back as they were.

### Overload relief

Stock's limiter stops cutting at 12 active voices (`8d51e582`), so it settles at 13. Thirteen
voices of costly synths can take more than a block, and then nothing but the audio task runs
and every note stays held. No fixed floor is safe: what a voice costs depends on the synth.

Every build therefore replaces the audio task's wait for the next block boundary
(`8d4d247e`, `AudioRelief.cpp`) and measures how long the task waited, which is all the
time the rest of the processor gets. When that was under 1/32 over 64 blocks (93 ms), it
acts every 8 blocks (12 ms) until there is time again:

1. It lowers stock's voice budget by one and calls stock's own cut (`8d51cf3c`).
2. With no voice left to take (one active, or the budget at 0) and every block since the
   last step late for its boundary, it waits for one more boundary instead. Blocks that are on
   time are never repeated. The DMA repeats the last block it was given, as it does after any
   block that long, and the rest of the processor gets the time.

The windows follow each other, so an overload is noticed after 64 to 128 blocks, and the
rest gets a turn within about half a second, whatever the voices, effects and tracks cost.
The limiter's floor and its thresholds are stock's, and it gives the budget back one voice
every 32 blocks as the load falls. One long block or wait counts for at most 3.6 periods,
so setting up a synth or a stopped transmit DMA is usually no overload. A profiling build reports
the steps, the voices cut and the boundaries let pass
([late blocks](profiling.md#late-blocks-while-you-play)).

## Send effects

Effects live in a separate registry (19 stock entries, 63 relocated). Stock
registers send effects and the per-track filter types in it; the filter setter
keeps the stock bound, so IDs above 18 are send effects only. Stock firmware's
send-slot setter (`0x8d50e740`) rejects types above 18. The audio mixer keeps one
**480-byte** slot per track (`0x84c66b9c + 480 * slot`); the two sends are
slots 14 and 15, and either may hold any effect, including the same one. When a
send's effect changes, the old object fades out over a few blocks and only
then is the new one constructed in place, so a slot never holds two live
effects. The mixer calls `init(object, slot)` after construction and again on
an engine reset, then `process(left, right, parameters)` once per 64-sample
block on in-place stereo buffers. **No destructor ever runs**, so an effect may
hold no resources. The first slot word is the object's method table, which
leaves 476 bytes of effect state.

Stock does not clear the slot, and two of its effects read words that neither
their constructor nor their `init` writes. `lofi` (`8d505bb4`, `8d501c30`) takes its
filters' and oversampling's past samples from `+0xa4`..`+0xb3`, `+0xbc`..`+0xc3`
and `+0xe4`..`+0x123`, and its drift from `+0xd4`..`+0xe3`; `chorus` (`8d5006f6`)
the phase of its LFO from `+0x08`. Stock's effects use at most the first `0x128`
bytes, and only `lofi` writes past `+0x80`, so in stock it finds zeros or what it
left there itself. An SDK effect's state can be anything up to `+0x1df`: after one,
`lofi` played it near full scale for as long as it was selected, with nothing
sent to it. `delay`, `reverb`, `phaser` and `dist` set every word they read.
A build with an effect or the startup loader therefore calls `sdk_effect_slot`
(`effect_slot.s`) at `8d506f54` in `create_send_fx` (`8d506f10`), the only place that
runs a factory: it clears the 480 bytes, then runs the factory. The old effect
has faded out by then, so its tail is as long as before. `lofi` and `chorus` now start
from zeros after a stock effect too. The scratchpad below stays as it is.

A send track reports its effect ID where an instrument track reports its
engine, and stock's parameter stepping (`0x8d5ad254`) treats that ID as an
engine. On the first four controls, ID 2 gets engine 2's eighth-size steps,
which round a detent to nothing, and IDs 3 and 4 get pitch stepping in cents.
Other stock paths test engines 6 and 29–31, and split at 29. Effects
therefore use only free IDs that no stock engine holds and stock never tests:
1, 8, 11, 21, 23–28 and 34–62, never the stock "none" engine 33. For the same
reason a layout never gives an effect and an engine the same number, so an SDK
hook that asks about an engine number never mistakes a send track for an SDK
engine.

Stock delay, reverb and chorus keep their delay lines in a static per-send
scratchpad, two 1 MiB regions that `scratch(slot, bytes)` (`0x8d50e048`)
returns for slots 14 and 15, at most 512 KiB per request; it is never cleared
or freed. An effect that declares `bufferBytes` gets the same memory: the
adapter's `init` asks `scratch` for its slot, only for slots 14 and 15, and
keeps the address in the word after the effect's state, which leaves at most
472 bytes of state.

Each effect also answers a dry-level query, `(object, parameters) -> Q31`;
stock delay and reverb return parameter word 3. The stock mixer reduces the
source dry contribution by `send * (1 - dry)`. The effect's DSP
supplies only wet audio. The generated adapter exposes the machine's declared
`dryParameter`, or returns `INT32_MAX` when none is declared, matching stock's
absent-object fallback. This is a source-mixer control, not a wet/dry crossfade
inside the effect. See the [effect API](machines/effect.md#effects).

The change of a send's effect, as the audio loop (`8d510760`) and the send
call (`8d50f594`) do it: at the start of a block, before any mixing, the loop
builds the requested effect (`84042700 + 4 × track`) once the send's fade gain
(`8404caf8 + 4 × track`) is within `0x346dc` of zero, calls its init and makes
it current (`8404cb38 + 4 × track`). The track mix then asks the object for its
dry level and ramps each track's dry factor sample by sample from the last
block's value to this block's: one block of smoothing, no more. After the mix
the send call moves the gain towards full while the requested effect is the
current one and towards zero otherwise, by at most 2^29 a block (a saturating
shift left by two and back limits the step): a linear fade over 4 blocks down
and 5 up, which the return's coefficients follow sample by sample. Stock's
answer does not move with the gain, so an object answering below unity holds
the tracks' dry down while its return fades out, and the dry steps when the
next object answers. The generated adapter of an effect declaring a Dry answers
`1 - g'*(1-d)` instead (`sdk/platform/opxy-1.2.1/audio/SendFade.hpp`), `g'` the gain
this block's send call reaches from the stored one, so the dry ramps opposite
to the return on the same blocks. A query for an object in neither send gets
`d` unchanged. Stock's own delay and reverb keep stock's answer.

### Send idling

The audio loop clears both send buses (`84caa140`, `84caa340`: 64
interleaved stereo frames each), sums the tracks' sends into them, then runs
each through `8d50f594(engine, track, bus)`: track 14 from `8d5116a0`, track
15 from `8d511908` after adding track 14's result by track 14's word 23. With
an effect object (`11b01d88 + 4 × track`) that call meters the bus (telemetry
`0x1a`/`0x1b`), copies it into the scratch buffers `84ca9f40`/`84caa040`, runs
the object's process (`+0x10`) there with the track's words (`84eab39c +
0xe8 × track`), applies the send's post filter while its flag byte
(`11b01dc8 + track`) is set, fades the send's gain (`8404caf8`) towards full
while the requested effect (`84042700`) is the current one (`8404cb38`) and
towards zero otherwise, writes its level and pan matrix of the result back to
the bus and meters that (`0x1c`/`0x1d`); the loop adds both buses to the
master. Without an object it returns at once.

With the [`idle` capability](cpu-capabilities.md#idle) both calls go to `sdk_send_fx` (`SendFx.cpp`, linked only with `idle`). A send idles,
skipping the call with silence left in its bus, after its hold of blocks in a
row in which its object existed, was the requested effect at full gain,
no engine reset was pending (the engine's first byte, which stock's reset
`8d50f23c` clears at the end of the block while calling every object's init),
its input, the scratch output and the bus result stayed below the send's
floor (64 raw, 2^6, in raw bus units for every effect, whatever its
[bus shift](machines/effect.md#bus-shift); chosen well under the send levels the author read on one
OP-XY and above the small residue a stock effect was seen to leave at rest in a simulator
outside this repository, both observations this repository cannot reproduce) and nothing
else the call reads changed: the track's 58 words, both tempo
words (`84c69824`, the BPM; `84c69828`, which stock delay reads) and the
playing bytes (`860c9b39`) and the post filter flag. In builds with `idle`
every SDK effect's init records its vtable and hold in
`sdk_send_bus` (`SendBus.hpp`); the hook uses them while the send's object
still has that vtable. The hold is the effect's tail plus 64 blocks: its
declared `tailFrames`, or its memory read as a 16-bit mono line
([Idle sends](machines/effect.md#idle-sends)); for stock's effects, which record nothing,
4,096 + 64 blocks, the 262,144 frames of the largest scratchpad request
(512 KiB) as 16-bit mono. Whether stock's own lines are 16- or 32-bit is not
established; the hold assumes the longer. So an output below the floor through
all of it leaves every line below the floor too: idling cuts nothing stock
would still play, and smoothing has settled. An effect with an unbounded tail
never idles, and the hook scans nothing for it. Each scan reads its buffer whole as the largest
magnitude (a saturating `ABS` and a `MAX` a word, one hardware loop of two instructions a word; -2^31
counts as loud): 384 words a send when every buffer is below the floor. The first block in
which any condition fails runs the call on that block, on the state as it was.
On idling the send's two meters are published as zero.

## Track mixing

The audio loop `8d510760` runs each instrument track whose silence counter is
below 2 (a voice rendered, or its level follower above 1%, within the last two
blocks) through its gain ramp, meter and monitor tap, then mixes the track
buffer `11903600` (64 stereo frames, 128 words) into five buses with five
128-word loops, `8d511014`..`8d511180`:

| bus | where | gain |
| --- | --- | --- |
| aux (the loop's third argument, tapped as monitor slot 8) | `[FP-0x7c]` | `R5`, each product shifted left 11 with saturation |
| tape input | `84caa740` | `R6` |
| FX I | `84caa140` | `[FP-8]`, stepping by `[FP-0xc]` per word (always 0: stock stores `R4`), the last value stored back |
| FX II | `84caa340` | `R7` |
| master | `[SP+0x58]` | a ramp per word from the track's ramp state `[FP-0x34]` (+0 step, +4 gain, +8 halfword shift, +0xa snap byte) towards `[FP-0x50]` times `[[FP+0xc]]`; `[FP+0xc]` stepped by `[SP+0x48]` into `P3`, read at `8d5111b4` |

Each word is `bus = sat(bus + gain * x (T))`. The `(T)` product of a zero
operand is exactly 0 and a saturating add of 0 returns the bus unchanged, so a
loop with a zero gain, or over an all-zero buffer, changes nothing; only the
two gain sequences carry state. The hook at `8d511014` (`R0 = [P2++]` and the
aux loop's `LSETUP`, after stock's stage timing of the tap) jumps to
`sdk_track_mix` (`track_hooks.s`, with the [`block_trims` capability](cpu-capabilities.md#block_trims)). It scans the buffer (both
halves at once, leaving at the first nonzero word) and runs the same five
mixes, skipping a loop whose gain is 0 (FX I only while its step is 0; the
master only while its first gain and step are both 0) and every loop when the
buffer is all zero, while still stepping the master ramp and storing FX I's
last gain as stock does. A track with a key that sends its own amount
([per-key sends](#per-key-sends)) in the block takes the aux and tape mixes
there and then stock's own FX and master loops, from `8d511088`, whose three
edits mix that key's sends and dry (`sdk_mixer_kept`, asked once a sounding
track; `kit_absent` without the mixer). Otherwise it jumps back to `8d511182`
with `P3` as stock leaves it; `R4` (0), `P4`, `P5`, `FP` and `SP` are untouched and every other
register it uses is written before it is read there. On the BF707
Functional-Sim, against stock's own relocated bytes from the same memory
(400 random cases plus four named ones, no
mismatch): stock spends 1,704 cycles a sounding track; the hook 402 on a
silent buffer (a count moves by a few
cycles with where the harness places the code). The sim has no DDR model; the
buses are in DDR on the device.

### Track stage

The audio loop takes the eight instrument tracks in turn. It skips a track whose
audio-side engine word (`0x11b01d48 + 4 × track`) is 29 altogether (choosing a stock sampler or drum
engine sends no message, so the word stays as it was until that engine's first note, for which `8d595a30` sends one); for every
other, every block, sounding or silent, it clears the track buffer `11903600`
(`8d510a72`) and calls the voice loop `8d51c708` from `8d510bea`, with R0 the
voice manager, R1 the track and R2 the buffer. The loop adds each voice it
renders into the buffer and returns their count in R0 (`8d51c7ac`, `8d51c7e0`):
with a count of 0 the buffer is still all zero. After the call the engine reads
only R0 (`8d510bee`), writing every other register before it reads it. The loop
reads only R0..R2;
like any C function it stores R2, P1 and P2 into its caller's 12-byte argument
area and reads them back from there (`8d51c722`..`8d51c756`, `8d51c7ea`).

From the count `c` the engine decides whether the track still sounds
(`8d510bee`..`8d510cbe`). Its level follower (state `0x84ca9ba4 + 0x18 × track`)
follows the magnitude of the buffer's first word, shifted left 8 with
saturation, and `c` plus one if the follower is above `0x147ae14` decides. If
that is nonzero, `8d51020c` processes the buffer in place (a DC-blocking
filter, an engine-specific step and a per-track processor, `8d500340`) and sets
the track's silence counter (`W[manager + 0x76 + 2 × track]`) to 0 or 1
(`8d5105aa`); if zero, the counter goes up by one (`8d510c84`). From 2
(`8d510cba`), the track takes the silent path (`8d51237a`): its follower and
filter states are cleared and it skips the gain, meter, tap and buses. A
nonzero count also has stock put back, after the buses (`8d518d36`, from
`8d5111ba`), the track word that an engine-group LFO modulation changed for a
block (`8d518ec4`).

With a track stage, the record at `8d510bea` enters `sdk_track_call`
(`track_call.s`). After each of the loader's wanted sets, a single word tells it which work
can be skipped. With neither a mixer client nor a stage it jumps directly to
the voice loop. Otherwise it saves RETS and R5–R7, reserves the loop's 12-byte
argument area and calls the loop with the original R0–R2. A mixer client
gets its reset before the loop. When stage rows exist, `sdk_track_stage`
(`TrackStage.cpp`) receives the track, buffer and voice count after the loop.
It reads the track's engine word. A track with no stage keeps the original
count and buffer. On a stage's track it zeroes the stage's state and calls its
reset when the engine changed, processes the buffer in place, and returns the
count, or, when no voice rendered, 1 if any word of the processed buffer is
nonzero: stock then post-processes and mixes the stage's tail, and puts back the
LFO's word, as it does in a block with a voice. A stage whose track has had no
voice and whose largest output word has stayed below 64 for its hold (its tail
in blocks plus 64) is not called; with no voice the buffer is stock's zeros and
the count stays 0. The handler adds no stack beyond its frame and the
runtime's; the voice loop runs 32 bytes deeper than from the engine.

## LFO pass check

Stock's LFO evaluator `11a0446e(state, track, params, pass)` (L1) runs for
each track (passes 2, 4 and 3) and, while a track's LFO is on, for each of its
voices (passes 0 and 1). Before anything else it works out which pass the LFO
belongs to with two helpers in DDR and returns 0 unless the asked pass is that
one: `8d504ad4(type, p60, p68, p6c, flag pointer)` (types 0 and 6: 3; type 3:
a 9-bit field of `p68`, or of `p6c` plus 3, and the flag from `p60`; other
types: `((p68 >>> 8) * 6) >>> 24` and the flag from bit 23) and
`8d504a50(r, dest, engine, flag, track)` (1 for r >= 3; 2 for r 0, destination
3 and engine 6, 0x20 or 0x12; 4 for r 2 and engine 3 or 4 (`8d5b79f0`) or
`84042700[track] == 0x12`; else 2 when the flag is clear, 0 when set). Both are
pure. The hook at `11a044e6` (`ABSCALL 8d504ad4`, 8 bytes) jumps to
`sdk_lfo_pass` (`floor_hooks.s`, with `block_trims`), which does both with stock's own
arithmetic and makes the same stores stock makes between and around the calls
(the flag byte, `[FP+0x10]`, `[SP+0xc]`, `[SP+0x10]`, `[SP+0x14]`, `R7`), then
returns to `11a0451c` with `R0` the pass as stock leaves it (`R1` is written
before it is read on every path from there). Functional-Sim, stock's relocated
`11a044e6`..`11a0451c` against the hook from the same registers and frame
(3,000 random cases over every type, field value
and engine, no mismatch): 58 cycles a call against 45. It runs only while
LFOs are on, up to 72 calls a block.

## Idle tape

The tape track `8d50fa88` (stage slot 6) runs every block. Its tape machine
`8d50374c` calls `8d503548(tape, L, R, rate)` (`8d503878`), which reads 64
frames through two heads into two scratch buffers, stepping the heads (`+8`,
`+0xc`) by `rate` a frame and the crossfade `+0xf4` by `+0xf8` (saturating,
floored at 0); then it writes the tape buffer `11903600` (128 words) as the
output gain times the scratch words `(T)`, the gain stepping from `+0xf0`
towards the play gain while `+0x100` (playing) is set and towards 0 otherwise.
The track then runs the tape filter `8d50f944` while `11b01dd5` is set, steps
its level and pan ramps (`84c68c08`, `84c68c14`), writes the pan curve
`11902e00`, mixes the buffer into the master, FX I and FX II buses, and meters
it (`84ca9d9c`, `8d4d666a(0x11, m)`).

While the target gain and `+0xf0` are both 0 (not playing and faded out: the
normal state of a project that does not use the tape), every output word is
`0 * x (T)` = 0. `sdk_tape_play` (a jump at `8d503878`, with `block_trims`) then steps
the heads and the crossfade as `8d503548` would, writes the 128 zero words and
continues at `8d503904` (stock's stores of the gain and `+0x20`); otherwise it
makes stock's call and returns to `8d50387c`. The two scratch buffers keep
their last contents; only that gain loop reads them, after `8d503548` rewrites
them. `sdk_tape_tail` (a jump at `8d50fac4`, `IMM32 P1 = 11b01dd5`) takes the
filter-off case with both ramps constructed and an all-zero buffer (marked by
`sdk_tape_play` this block, or checked word by word): every mixed term has a
buffer word as a factor, so the buses stay as they are; it does the two ramps,
the pan curve, the 64 level steps and the meter with stock's instructions and
leaves through stock's epilogue (`8d50fd22`). Otherwise it loads `P1` as the
replaced instruction did and returns to `8d50facc`. The start-up clear (16 KiB
a block until `+4` reaches `0x80000`) and the record path are unchanged.

Functional-Sim with stock OS 1.2.1 loaded at its own addresses and built by
its own constructor table: 400 tape-track calls
from the same memory (idle, filter on, fading, playing at gain 0, playing,
random, with the same registers for both: stock's tape machine can read the
caller's `R4` before setting it, which in the firmware is the audio loop's own
`R4` either way) leave the tape, filter, ramp, bus, meter and pan-curve state
as stock's; the whole audio loop from start-up with and without the hooks (160
blocks; a hash of the audio state after every block) differs only in
`84c69918`, stock's smoothed CPU load, which follows `CYCLES`. A steady idle block costs
32,563 cycles against 29,953.

## Data moves

Stock OS 1.2.1 keeps its most accessed audio data in DDR behind a 16 KB data
cache (L1 data bank A's upper half; stock configures no other cache). A data
move (`tooling/data_moves.py`, the [`fast_memory` capability](cpu-capabilities.md#fast_memory))
relocates one block of stock objects into free L1 data memory, where accesses
never miss, by one delta, so offsets, strides and alignment inside the block
stay as they were. The profile's `data_moves` lists the blocks; its `move` edits
are exactly their audited sites, each a Blackfin+ 64-bit form whose immediate
alone changes, by the block's delta: `Dreg/Preg/Ireg = imm32` (`daRR hi lo 0000`),
or an absolute load or store `d800 hi lo tail` with one of the audited tails
(32-bit `R0`/`R2 = [abs]` and `[abs] = R0`/`R2`; halfword `W [abs] = R0.L`/`R1.L`/`R0.H`
and `R0.L`/`R1.L`/`R2.L = W [abs]`), the halfword forms on even addresses only. A
build with the capability adds one loader zero-fill record per block after the
module (the old range was zeroed by stock's BSS fill; L1 holds whatever the last
run left), so the new range is zero before any code of either board runs. SDK
code takes the addresses through link-time symbols (the profile's
`data_symbols`, declared in `sdk/platform/opxy-1.2.1/runtime/Stock.hpp`), which
every link defines: at stock's address, or the moved one with the capability.
`python -m tooling.data_moves scan --image os.ldr` lists every constant left in
an image pointing into a block's old range (data words, 64-bit immediates,
`.H`/`.L` pairs).

Free L1 data: bank B `119059a8-11907fff` (above stock's last loaded object
`1190593c` + `0x6c`; stock forms no address at or above `11905988` other than
the address classifier's bound `11908000`). Stock's CPLB set-up (control word
`0x3b`, passed at `11a0013e`) writes `DCTL` with `CFG` = bank A as cache only
(`11a0b8aa..11a0b8d4`), and stock loads tables into bank B's upper half
(`11904010-119059a8`), so bank B is all SRAM. Bank A's free top is the boot
stack (`SP = 11803ffc` at `11a00034`) and is not used. L1 data is not covered
by the data CPLB table (`840af2f0`): `L1DM_DCPLB_DFLT`, which stock never
writes, gives the access rights for all of L1 data at once, the same that let
the audio task use bank B's track buffer (`11903600`) every block.

| block | stock range | moved to | edits | what |
| --- | --- | --- | --- | --- |
| `mix_buses` | `84ca9ba4-84caad40` (4,508 bytes) | `11905ba4-11906d40` | 56 | filter objects (8 and 16 of `0x18` bytes), track meters and ramps, 2 x 8 objects of 8 bytes, the effect scratch L/R (`84ca9f40`, `84caa040`) and the FX I, FX II, aux, tape and master-chain buses of 128 words (`84caa140`..`84caad3c`) |
| `engine_state` | `84c6899c-84c69aa4` (4,360 bytes) | `11906d9c-11907ea4` | 137 | a GUI word (`84c6899c`), the audio loop's track and tape-track state (`84c689bc`..), the engine object (`84c696fc`, the audio loop's first argument, with the audio tempo words `84c69824`..`84c69836`), the tape machine (`84c6992c`) and the object at `84c69a30` |

`mix_buses`: the 8 objects of `0x8020` bytes at `84c69aa4` end exactly at
`84ca9ba4` (stock reads `84ca9ba0` through one of them); the parameter object
at `84caad40` starts the next. Its 56 sites are the static constructors'
array bases (`8d51271e`, `8d512736`, `8d512756`, `8d51276e`), the filter setup
`8d50e640` (`8d50e686`, `8d50e6ba`), and the audio loop and its stages
(`8d504530`..`8d511ca2`), including the USB monitor taps' sources (`8d51179e`,
`8d511a10`). It moves by `-0x733a4000` (a multiple of 16 KiB), leaving 508 free
bytes below it.

`engine_state`: the 16 effect slots of 480 bytes at `84c66b9c` end exactly at
`84c6899c`; the 8 objects of `0x8020` bytes start at `84c69aa4` (their first
word is read through `84c69aa4` and stays). The whole range is inside stock's
BSS zero-fill record, so a zero-fill record at the new place carries its
initial contents; the constructor table builds the objects in it from the
moved constants. Every raw constant into the range in stock (137) is the
immediate of one of the forms above (115 immediate loads, 22 absolute
accesses; one odd target, `84c69799`, is a single byte read with `B [P1]`).
Sites: the audio loop and its stages (`8d50124a`..`8d51279c`, constructors
`8d512452`..`8d51279c`), the tape machine's commands (`8d4d6930`), the
inter-board message handlers (`8d5b1260`, table `840ab380`; `8d5b1ab8`, the
telemetry receiver), the 9-test benchmark (`8d57cbbc`), a GUI routine around
the EQ screen (`8d537b60`..) and two sites in stock's DSP callback in L1 code
(`11a02652`, `LOAD P1 = 84c69834` before a byte read; `11a02b32`,
`LOAD R0 = 84c696fc` before the audio loop call `8d510760`). Those two are
the only edits admitted inside `pipeline.PROTECTED`, and only as `move`
edits at exactly these addresses (`data_moves.PROTECTED_SITES`). It moves by
`+0x8cc9e400` (mod 2^32), a multiple of 1 KiB, after the buses. Of the free range, 948 bytes stay
free: 508 below `mix_buses`, 92 between the blocks and 348 above.

SDK code names an address in either block only through the data symbols: in
C++ the arrays `Stock.hpp` declares (the engine, its dry words and tempo,
the two send buses), in assembly the two blocks' own symbols plus an offset
(`stock_mix_buses + 0xb9c` for the tape bus), in every build. Only the deprecated
idle send hook keeps stock's addresses (their stock symbols), so a build refuses idle together
with the capability ([fast_memory](cpu-capabilities.md#fast_memory)).
`data_moves.raw_references` finds any other literal or stock symbol in a block's range in `sdk/`
and `tests/test_data_moves.py` requires there are none; that scan is a heuristic
for the literal forms its docstring lists, not a proof.

## Synthesis drum transport

An owned `drum` registration uses flag 1, its own engine ID and drawing page.
The SDK aliases only the local Drumline classification branches to engine 4;
stock and occupied registrations retain their behavior. Twenty-five exact hooks cover
the drum predicate, region lookup, note start, project load, editor dispatch, the
editor's key ([below](#step-locks-of-a-kits-shift-fields)), Shift and a pad, preset
import/export (the regions' `random` included), preset load, the track menu's
scramble and a held pad's actions (below). Project load's track check at `8d588ec8` resets a
Drumline track's eight parameters to neutral offsets (`0x40000000`); without
the alias a loaded kit kept zero offsets and every note decoded 64 below its
stored values. Note start tests for Drumline at `8d595a4c`; only that branch
finds the played pad's region and packs its index into bits 16..23 of the note
word, which `8d51a820` stores in voice `+0x5c` and the constructor turns into
the region pointer at `+0x10`. Without the alias every note carries index 0.
The shared sample note hook selects the Drumline payload only for owned kits.
Drum classification checks exact engine-record ownership without requiring a
GUI screen: the audio role registers engines but does not construct their pages.
Catalog and screen readiness retain their loaded-page checks.
The classifier result is stored in voice byte `+0x4e` at `8d51ae48`.
The renderer chooser at `8d51bbaa` selects the drum renderer `8d51b274`
when that byte is nonzero. Its call at `8d51b55a` uses vtable `+12` with
`(self, output, region, track_parameters)`; the fourth argument is on the
stack. The payload is passed directly, rather than through the normal
renderer's published region pointer. The constructor calls vtable `+20`
at `8d51af48` with `(self, key, velocity, region, track_parameters)` to start
the note. Both calls have dedicated SDK adapters. Vtable `+24` reports whether
the handle still owns a voice. Zero causes the renderer to report completion;
the caller at `8d51c7a6` retires it after mixing that block. Active handles
remain allocated until the stock amplitude envelope completes or the SDK
steals their slot. The SDK also reports zero, having already destroyed and
freed the voice, once a `chokeSameKey` fade has rendered its last frame or the
engine's optional `finished` hook returns true: the same state as a stolen or
destroyed handle, which renders silence and whose later `+0` destroy finds no
voice. Vtable `+32` returns zero
for mono output; the unused normal-render entry `+8` fills its output with
silence. The kit never calls stock Drumline synthesis.
Unlike the normal synth path, this renderer leaves amplitude application to
the drum DSP. The SDK multiplies normalized output by each Q31 envelope/gain
word at `11903400` exactly once, using the native fixed-point multiply. It
retains the SDK's normal gain query; Drumline's private output-level shifts
do not apply to the public Q31 contract.
The drum renderer writes the pitch buffer at `11902c00` with each phase
increment shifted right by 16 (`8d51b440`–`8d51b444`). The SDK expands those
64 values back to the public `Pitch` units before the contributor callback;
the lower 16 bits are zero because stock has already quantized them.
For a kit declaring SDK 1.10 or later, the `+12` adapter also reads the audio
clock's tempo, ticks and play state, as a sample engine's renderer does, and
passes them to the kit's `drum_transport` before its `render`.

Each key's four parameter words store 60 bits that stock exports as positive
Q15 integers and restores with a left shift of 16. The SDK packs the key's
eight 7-bit controls into 56 bits and its model into the other 4. A kit of more
than 16 models (up to 64) uses a prefix code over the same 60 bits: a key on one
of its at most 15 full models (eight controls) stores its rank among them in
bits 56..59 and its eight controls in 0..55; a key on any other stores 15 in
bits 56..59, its model in 49..54 and its first seven controls in 0..48. The pad's
model byte (record `+0x18`: Drumline's instrument type in the low nibble, its
choke group in the high one) marks the layout with type 7, which stock's
editor skips (`8d4d6028`) and its default kit never uses; the choke group is
kept unless Shift's CHOKE chooses one. The high nibble is the
pad's play mode, which presets name in a region's `playmode`: 0 `gate`,
1 `oneshot` (the default, omitted), 2 `mute1`, 3 `loop`, 4 `mute2`,
5 `mute3`. Pads sharing a mute cut each other off. Stock's default kit has BD
and SD in `mute2`, CH, OH and RC in `mute1`, the rest `oneshot`. A preset
names type 7 `fm slap`, and its `params` are the top halves of the four
words. On the audio side the note payload's first word is stock's reading of
that byte, `(6 type + group)` over 66 bins (`8d5ad6ec`), so type 7 is bins
42..47. Every other saved pad field is audible (`pan`, `gain`, `tune`,
`group`) or not exported in presets (`+0x19`), which is why a kit of more than 16
models needs the prefix code. Unmarked pads, including the earlier tag-10 eight-value layout, use
the key's defaults. Stock's per-key editor (`8d4d5f60`, jump table at
`84039070`) gives controls 0..3 the four words and Shift's encoders 4..7 the
type, `+0x14`, pan (`+0x1e`) and gain (`+0x1d`); the SDK gives Shift's encoders
what `DrumMachine::shift` names: the model (with groups and no `padMix`, the
group, then the model in it), the choke group, then nothing, or on a `padMix`
kit pan and level, its second row the key's pad fields. Track modulation is
applied after decoding. GUI edits repack and use the stock dirty/publication
calls; no audio callback writes preset state or performs file I/O. A
`modelEdit` kit's control turn takes the same route with the model
its editor answers: no new hook or stock address. Only a build with such a kit
compiles that arm of `sdk_drum_edit` (`OPXY_MODEL_EDIT`) and generates its
table (`sdk_drum_model_edits`, `DrumModelEdit.hpp`).

A `padMix` kit's Shift pan and level edit the pad's own bytes as stock's
editor does: pan (`8d4d60b0`) adds `(event[2] + 1) * event[1]` to the signed
byte at `+0x1e` within -100..100; level (`8d4d60d8`) adds `event[1]` to the
signed dB byte at `+0x1d`, which stock bounds to -30..+20 and the kit to
-30..0. Stock's payload builder
(`8d5ad660`, the Drumline branch) writes pan as payload word 5,
`byte * 10737418 + 0x40000000` (`8d5ad71a`), and level as word 7 through
`8d5ad604`: `10^(dB / 20) / 16 * 2^31`, Q27 with 0 dB unity (`8d5ad740`). The
drum voice constructor reads word 5 (`8d51af1e`), combines it with the track's
pan modulation (`8d51a688`) and keeps it at voice `+0x88`; the drum renderer
recomputes it each block (`8d51b6a4`) and, for a mono voice (vtable `+32`
zero), mixes the output at left `2 (1 - p)` and right `2 p`, each saturated and
ramped over the block (`8d51ba50`, `8d51bad0`). So an owned kit is panned by
stock without SDK code. Stock Drumline applies word 7 in its own DSP
(`11a073f8`, its payload at `[FP - 0x10]`), which an owned kit replaces; a
`padMix` kit's adapter multiplies the output of a key it has set up (below)
by word 7 shifted to Q31 when it is below unity, and otherwise leaves it, so a
stored boost plays at 0 dB. The
drum profiling workload supplies stock's eight payload words: for the kit's
own keys word 6 neutral and word 7 at unity, and for every other run each pad
control at its top and, with `padMix`, a 6 dB cut, the heaviest path.

Stock's key layer sends an encoder click released while Shift is held not to
the key dispatcher `8c0b5b10` (whose press call `sdk_synth_press` hooks) but to
the top controller's shifted key handler (`8c0b5c90` -> `8c0b5b80`, vtable
`+16`; the instrument controller's is `8c0b28a8`), which for codes 10..13 runs
stock's Shift-press action `8c0b270e`. That action acts only for the samplers
(2, 3, 30) and Drumline (4: on encoder 1, `8d4d6180`). Its engine query at
`8c0b2730` is already the drum page's hook (`sdk_sample_press_engine`, button
4..7 in `R5`); for an owned kit with a second Shift row it now switches the
encoders' row as an unshifted press does (`sdk_drum_shift_press`), and stock
still sees the kit's own engine, for which it does nothing. Every other press,
and a Shift press no such row takes, gets the hook's answer as before.

A `padMix` kit's pad fields live in bits 16..30 of the pad word at `+0x14`:
its `padControls` packed from bit 16 in declaration order (at most 9 bits),
then FX I's step at bits 25..27 and FX II's at 28..30. Since SDK 1.15 a key's own
send amounts also take a byte each of the record, FX I's at `+0x19` and FX II's
at `+0x1b`, with the step its nearest ([per-key sends](#per-key-sends)). Stock's payload builder delivers
the word as payload word 6, `max(word, flag)` with a flag of 0 on a kit
(`8d5ad738`). Stock's project writer (`8d598ce8`) saves a pattern's 24 pad
entries (`+0x394c`, 128 bytes each, the record first) byte for byte through
its run-length writer `8d5914bc`, and pad copy and paste copy the whole
record, so projects keep the word and the level byte exactly.

Stock fills the word itself. Preset import (`8d4e35a8`) clears the 24
entries and copies the preset object's own 24 (`+0x184`, `8d4e3690`) over
them. Stock's preset reader (`8d4e4074`) cleared those (`8d4e47b2`) and gave
each region's word 0 unless the region holds a sample's `framecount` or
fades (`8d4e49f0`..`8d4e4a04`, `8d4e4cba`). Then, for a Drumline-classified
track, import parses each region: its `params`, model and `playmode`, its
`random` as `max(random << 16, 0)` (`8d4e3558`, stored at `8d4e3b9e`) only
when the region names one (`8d4e38b4`), and its `hikey`. A kit's region
without `random` therefore keeps a word of 0. A key with no region, or with
one import rejects (no `model` or `params`), takes its default kit's whole
entry instead (`8d4e391c`..`8d4e3960`): the word (from the table at
`8403a7b4`: 0 on every key but the last, `0x26660000`), a stock model byte
whose type is never 7, so the key is never marked, and a gain from
`8403a79c`, -5..+8 dB. Stock's preset writer names a region's `random`, the
word shifted right 16, whenever the word is nonzero (`8d4e7322`), so on every
key the SDK has set up. Stock's Drumline editor writes
`b * 10737418 + 5368709` for one of 200 steps `b` (`8d4d6098`, `8d4d6cc8`).
Kits before SDK 1.10 never wrote the word and ignored word 7, so their keys,
marked or not, can hold any of those values in the word and the level byte.

The SDK therefore sets a key up before it plays any of these fields: the low
half of the word is `kDrumPadReady` (`0x4d4b`) and bit 31 is clear
(`DrumStorage.hpp`). None of stock's writers above leaves that low half: each
leaves 0 or the low half of one of the editor's 200 values, and a test checks
all of them. Only a marked key that is set up plays its level, pad controls
and sends; any other plays at 0 dB with every field neutral, as an owned kit
did before. A `padMix` kit's first edit of a key that is not set up sets it
up: it packs the key's model and controls with the mark, writes the word as
the set-up value alone (every field 0) and the level byte 0 dB, then applies
the edit. Its pan, which stock always played, stays.

Presets carry the word's top half (stock's preset writer exports it as a
region's `random`; import writes `max(random << 16, 0)`), the level (`gain`)
and pan, but not the mark. Stock's preset import `8d4e35a8(preset, flag)` has
three callers, `8d4dda96`, `8d4ddb84` and `8d4dde44`, each hooked
(`sdk_drum_preset_load`, the `drums` service): after stock's import, if the
pattern it wrote (the current pattern `8d587708` of the track at the preset's
`+4`, `8d4e22d4`) runs a `padMix` kit (its machine at `+0x18`), every marked key
of its 24 pad entries that is not set up gets the mark in its word's low half,
the preset's fields, level and pan kept. So a preset plays the per-key settings
it was saved with. Projects load through `deserialize`, never the preset import,
so an old project's keys still read as they were saved. A region without
`random` sets the key up with every pad field 0, as above. A key's level and
pan come with the pad entries import first copies from the preset object;
what a region that names no `gain` or `pan` gets there is not traced, and a
preset an SDK 1.9 kit saved names neither when it held 0; whatever it gets
now plays.

A region's `random` also carries the key's send amounts. Stock's
writer exports it as the pad word `>>> 16` through `8d4e3ece(&word)`, called at
`8d4e73ac` with the record in P4, and stores the result as a JSON integer
(`8c05361e`, type 1, 32 bits). Its import converts it with `8d4e3558(value)`
(an int through `8c054310` when `8c0535a2` finds a number, then
`max(n << 16, 0)`), called at `8d4e3b9a`, and stores that at `P5 + 0x10`, the
pad word of the preset object's record (`P5` is the record + 4). Bits 16 and up
of the number therefore never reach the pad word on any firmware. Both calls are
hooked (the `drums` service). On export a key the kit has set up whose sends are
amounts gets FX I's index (amount + 1) in bits 16..22 and FX II's in 23..29,
still a positive int. On import the same bits go into the record's `+0x19` and
`+0x1b`, which the reader had cleared (`8d4e47b2`), and import's copy of the
24 entries (`8d4e3690`) carries them to the pattern. A preset without them (any
before SDK 1.15, or stock's) leaves both 0, so its keys play their steps as
before; older firmware reading a new preset plays each amount's nearest step.

### Per-key sends

Stock mixes a track in the engine block `8d510760`, one instrument track at a
time. Its voice loop `8d51c708`, called only at `8d510bea`, renders each voice
into `0x11b01548` (64 interleaved stereo frames, after stock's per-voice pan
and gain) and adds it with a saturating add into the track's stereo sum at
`0x11903600` (`8d51c7b0`..`8d51c7d8`). Before any bus reads it, the engine
scales that sum in place by the track's gain `g` (`8d510e14`..`8d510e98`): the
track's engine volume (record word 15, `+0x3c`) × its scene
mute (eight words copied from `0x8404cb78` at `8d51084a`, each × the mute bit)
× the group level of drum or synth tracks (`0x84c696fc + 0x44` for a drum or
Drumline track by `8d50ec46`, `+ 0x48` otherwise). A one-pole
smoother ramps it: the step is `(target - gain) >>> 8` (`8d510e54`; the shift is
set at `8d50e61c`), or 0 with the gain at the target on the smoother's first
block (`8d510e4a`), and frame n of the block is scaled by the gain stepped
n + 1 times (`8d510e60`..`8d510e98`, the loop ending at `8d510e8e`); `8d510eb0`
keeps the gain reached. The engine then scales that sum into
the main mix at a constant gain (`8d511038`), into FX I's bus `0x84caa140` at a
gain stepped every word by a step of 0 (`8d511088`..`8d5110c8`) and into FX
II's bus `0x84caa340` at a constant gain (`8d5110ca`..`8d51110e`); `8d50f594`
then runs send slots 14 and 15 on those buses. The gains come from the track's
mixer record (`0x84eab39c + 0xe8 * track`, 58 Q31 words written by
`8d518d78(record, track, index, value)`; a pattern saves the same 58 words at
`+0x3864`) and the sends' dry queries. FX I's knob is word 22 (`+0x58`) and FX
II's word 23 (`+0x5c`), each the knob's position in Q31 as the project stores
it (50 is `0x40002e00`). With `L` the track's level (`[FP - 0x68]`,
`(1 - w20 (1 - m)) (1 - w21 (1 - g))`, `8d510ce2`..`8d510d38`), FX I's gain is
`L (0.8 k² + 0.2 k)` (`8d510d7a`..`8d510daa`), FX II's `L k` (`8d510e0a`), and
the dry gain `L (1 - t (1 - d1)) - L k (1 - d2)` (`[FP - 0x50]`,
`8d510da2`..`8d510e44`, applied from `8d511122`),
`t` FX I's taper and `d1`, `d2` the dry queries of slots 14 and 15 (method
`+0x1c`, given the effect track's record; `0x7fffffff` for an empty slot). That
is `D = L - G1 (1 - d1) - G2 (1 - d2)` with `G1`, `G2` the send gains, each
subtraction saturating: the sends add, and with both at 100 into effects that
keep no dry, `D` is `-L`, the dry inverted. From `8d511122` the engine scales
`D` by the track's dry word (`0x84c696fc + 4 + 4 * track`, `0x7fffffff` from
`8d50e6f6`), smooths that target with the smoother at `[FP - 0x34]` (the
current gain stepping by `(target - current) >>> W[+8]` every word, or the
target held when `B[+0xa]` is set) and adds the scaled sum into the engine's
main out (`[SP + 0x58]`, `8d51114a`..`8d51117e`; the engine's SP is `FP - 0xe4`
after `LINK 0xb4`, seven registers and `SP += -0x14`). A track stock
finds silent (`8d51237a`) skips every bus.

A key's send is a 7-bit **index** (`DrumSend.hpp`): 0 (`TRK`) follows the
track's send; 1..101 send the key's own amount, 0..100 percent of a full send,
whatever the track's send knob; 102..108 are the 3-bit codes 1..7 of SDK
1.10..1.14, the steps 0, 17, 33, 50, 67, 83 and 100 at knob positions `(c - 1) / 6`,
with the gains they had then.

**Storage.** A `padMix` key keeps each send's 3-bit step in its pad word
`+0x14`, FX I at bits 25..27 and FX II at 28..30, and since SDK 1.15 its amount
in a byte of the record, FX I's at `+0x19` and FX II's at `+0x1b` (`kDrumSendByte`).
Stock's Drumline never reads or writes either byte: not its editor (`8d4d5f60`,
whose cases `8d4d5fac`..`8d4d60d8` from the table at `84039070` touch words 1..4,
`+0x14`, `+0x18`, `+0x1d` and `+0x1e`), the payload builder's Drumline branch
(`8d5ad6ce`..`8d5ad776`), the preset writer (`8d4e6a60`..`8d4e74b0`) or reader
(`8d4e3880`..`8d4e3bb0`), the dbox page (`8d52d700`..`8d531600`) or its scramble
(`8d4d622c`, words 1..4 and `+0x18`). `+0x1b` is a sampler's play mode, read in
the builder's other branch (`8d5ad7c0`) and a sampler case of the editor
(`8d4d6580`). Pad copy and paste copy the whole 128-byte entry (`8d581f34` and
`8d581f90`: 32 words, the paste keeping only the destination's `+0x1a`), pattern
copies copy the pattern, and the project writer saves the 24 entries as one
block (`8d598e68`), so the bytes go wherever the pad goes. A byte `s` and the
step `c` read as the amount `s - 1` when `s` is 1..101 and `c` is that amount's
nearest step (`drum_send_shadow`, `1 + round(6 (s - 1) / 100)`), and as the old
code `c` otherwise. A key nobody edited since SDK 1.15 has bytes of 0 and plays
its step exactly as before; an edit writes the byte and the step together. A
step older firmware changed since, or a byte stock left from a sampler's pad,
rarely matches its byte, and then the step wins; every amount's step is 1..7,
so a byte under step 0 never plays. Older firmware plays each amount's nearest
step.

**Carrying.** Every publication of a kit's pad passes the builder's call of
`8d5ad194` (`8d5ad776`, `sdk_drum_lock_publish`), which writes the key's two
indices (a note's with its step's send locks in their place) into payload word
0's bits 0..6 and 8..14. Word 0 is stock's reading of the model byte,
`bin * 0x01f07c1f + 0x00f83e0f` (`8d5ad6ec`..`8d5ad708`): mid-bin, `2^22` from an
edge, and both of its readers decode bits 16 and up only (a kit's
`(w >> 16) * 66 >> 15`; the dbox DSP's `((w >>> 8) * 66) >>> 23`, `11a06d62`), so
the low 16 bits move no bin. The adapter keeps the indices of the first block a
voice's note rendered, on a key the kit has set up (TRK on any other, whatever
word 0 holds). Only the handle holding the voice reports them (or one whose
voice its own choke fade freed in that block); a handle whose voice went to
another note rendered silence and reports TRK. Six hooks, each replacing one
whole instruction outside every hardware loop body and replaying it:

- `8d510bea`, the call of the voice loop: resets the per-key state, then jumps
  to the loop with the engine's arguments and return address. In a build with a
  [track stage](#track-stage), the shared track call handler resets it instead.
- `8d51c7b2`, `P2 = 0x11b01548` before a voice is added: for each send, while
  every voice so far follows the track nothing is kept. The first voice of the
  track with an amount of its own copies stock's sum so far into a followers'
  sum and starts an own-amount sum; from then on a follower (a `TRK` key or a
  stock voice) goes into the followers' sum, and an own-amount voice into the
  other, scaled by its amount. The voice record's machine object (`+0x94`,
  `8d51b53e`) identifies a kit's voice by its method table.
- `8d510ea8`, `P2 = 0x11903600` just after the track gain's in-place loop: with
  the gain the ramp reached (R0) and its step (R2), gives each sum the track
  kept the same ramp, so the followers and the own-amount keys take the
  track's gain once, as stock's sum does. The step never carries the gain past
  its target by more than its rounding, so no add saturates and the ramp's
  start is the gain less 64 steps.
- `8d511088` and `8d5110ca`, `P1 = 0x11903600` before FX I's and FX II's
  loops: the track's followers' sum for that send when it kept one (the track
  index is the engine's `[FP + 8]`), otherwise stock's address. Only P1 changes.
- `8d511116`, `P0 = [SP + 0x48]` after FX II's loop: adds each own-amount sum
  into its bus at the engine's level for the track (`[FP - 0x68]`, written at
  `8d510d38`), which both send gains are built from (FX I's as
  level × (0.8x² + 0.2x) of its knob x, FX II's as level × x). A key's amount N
  goes through the same curve as its send's knob at `round(N 2^31 / 100)`, an old
  step at `(c - 1) / 6` (`kDrumSendLevels`, one 128-word table a send, looked up
  as the 3-bit codes' table was), so it sends what the track's knob at N sends, and the track's gain (engine
  volume, scene mute, group level) and level still apply. The level is this block's, as stock's own send gains are: FX I's loop
  adds a step to its gain each word (`8d5110aa`), but the step is always 0
  (`R4`, cleared at `8d5107a8`, stored at `8d510d74`). Then, before stock's dry
  loop, the hook gives each own-amount key the dry its own amounts give: for
  each send it overrides, `(1 - d) (G - L c)` of its voice at the track's dry
  word, `c` its curve, so the key plays at `D` with its curves in place of the
  track's knobs on those sends, both sends combined as stock combines them
  (`D` below 0 included). The voice loop hook keeps a third sum per send for
  this, the overriding voices unweighted, which the track gain ramps too. It
  asks the slots' dry queries as the engine does (`0x11b01d88 + 0x38` and
  `+ 0x3c`, method word 7, the send track's record), reads FX I's gain at
  `[FP - 0x8]` (`8d510db6`, stored back by its loop with a step of 0), works FX
  II's out as `8d510e0a` does, and runs the two gains through smoothers of its
  own with the dry smoother's shift and reset, so while knobs move stock's
  smoothed `D` and the correction still add up to the key's own dry. A key at 0
  under the track's send at 100 into an effect that keeps no dry plays dry at
  the level instead of falling silent.

Stock's loops do the followers' mixing, and the main mix always reads stock's
sum. A send every voice follows, every stock track and every block of a kit
whose keys all follow are mixed bit for bit as stock mixes them: the dry
correction runs only on a track with an own-amount key.

### The drum-kit controls

A kit's [drum-kit controls](machines/drum.md#the-drum-kit-controls) keep
everything in the key's pad record, which projects save byte for byte
(`8d598e68`) and stock's pad and track copies move whole (`8d581e50`), and
reach the voice through stock's own note payload:

- `padVolume`: stock's signed level byte at `+0x1d`, whole dB, which its own
  per-key editor steps from -30 to +20 (`8d4d60d8`) and presets export as the
  region's `gain`. The payload builder puts it in word 7 as Q27 with 0 dB unity,
  10^(dB / 20) / 16 × 2^31 (`8d5ad604`). Stock's drum renderer applies a pad's pan
  to a kit's voices but leaves its gain to the voice (Drumline applies it in its
  own DSP), so the adapter applies it.
- `padRandom`: stock Drumline's pad word at `+0x14`, Q31, which presets export as
  the region's `random` (the word >> 16) and import as max(random << 16, 0); the
  payload carries max(word, 0) as word 6 (`8d5ad738`). The SDK writes it in 1%
  steps.
- `ampEnvelope`: each of M2's four values in the low half of one of the key's four
  parameter words, as its top 15 bits plus one (0 is unset). The SDK's own
  packing (`DrumStorage.hpp`) uses only the top halves, which presets keep (>> 16
  out, << 16 in), so a preset carries no amp values. Publication copies the four
  words whole into payload words 1..4 (`8d5ad70a`..`718`).

The first time a kit with these controls marks a key (model byte type 7), the SDK
clears its level byte and pad word, which a key the kit never marked holds from
stock (its default kit gives the last key a pad word of `0x26660000`). Only a
marked key's payload words 6 and 7 play.

M2 on a kit is the drum sampler's amp page (`0x19`), whose knobs write track words
8..11 through stock's set (`8d5acf28`); stock's drum renderer applies none of
them (it runs only a declick on the voice's amp state, `8d50e2dc`). Once a GUI
frame (the samples service's frame hook, `sdk_sample_gui_tick`) the SDK puts the
selected key's values on those words when the selection changes, and stores them
to the key when M2 has changed them since, then publishes the key as an edit does
(`8d585ee8`, `8d4d5f18`). The adapter shapes the gain as the drum sampler's render
does (`11a07c2c`, which keeps its envelope inline with its sample playback and
cannot be called): its attack and fade step tables at `8404650c` and `840512e4`,
indexed by (1 - (1 - word)^2) >> 25 (`11a07dea`..`e56`, `11a07e1c`..`e60`), read in
place. For the note-off the `amp_envelope` service hooks the drum renderer's call
of stock's ADSR stepper (`8d50e358`) at `8d51b38a`, made for every drum voice just
before its render (`8d51b55a`), with the voice's filter envelope at `+0x2c` and
track words 32..35: the wrapper publishes the voice's amp release request (voice
`+0x29`, set by the note-off at `8d51a928`, or at the note's start when its gate
has already closed, `8d51afc4`) for the render that follows (whose adapter takes and clears it), then calls the
stepper unchanged, so the filter envelope is stock's for every kit.

For `trackEnvelope` (`DrumTrackEnvelope.cpp`, the `track_envelope` service)
M2's page comes from the instrument controller's page choice `8c0b1198`: its M2
case gives Drumline (engine 4) its own page 9, then asks the drum predicate
`8d5b79f0` at `8c0b127c` (an 8-byte absolute call, engine in R0): a drum engine
gets the drum sampler's amp page `0x19`, any other the synth ADSR page `0x18`.
The envelope page's frame `8d5292bc` asks it once more at `8d529384` (a 4-byte
call) to leave out the amp tab on a drum track's filter envelope (sub-page 2,
Shift + M2). Both calls go to `sdk_track_envelope_drum`, which answers 0 for a
`trackEnvelope` kit and stock's answer for any other engine. The page's knobs
write words 8..11 through the encoder handler `8c0b12e4` (`8d5ad5bc`), which
tests the drum predicate only on the engine page, and stock's set `8d5acf28`
publishes words 8 and up for every engine. The adapter takes the words from
the render's track words (the drum renderer's track record, `[SP + 0xc]` at
`8d51b55a`; words 32..35 there are the filter envelope at `+0x80`) and steps
them as stock's synth stepper `8d50e358` does, with the attack table at
`8404650c` and the decay table at `8404670c` (decay by `word >> 24`, at least
table entry 1's factor as stock's stepper takes it, release by
`127 - (word >> 24)`, each factor raised to the 64th per block), and takes a
note-off from the `amp_envelope` hook above in any stage, as stock's
`8d50e110` does. Not yet checked on the device: other screens that ask the
drum predicate about M2 (the envelope copy and paste at `8c0b1afc` and
`8c0b1b94` still treat the kit's envelope as a drum's), and the LFO pages'
names for the amp words (`8d4d7f88`, still the drum sampler's row).

The shared GUI units reach the controls' unit (`DrumKitControls.cpp`) only in a
build with such a kit, which compiles every SDK unit with `OPXY_KIT_CONTROLS`.
In a browser selection of such a build that leaves those kits out, the calls
resolve to `kit_absent`, a kit without the controls.

### The track filter on kit voices

Stock builds a filter object for each voice index and runs it on every synth
voice, but never on a kit voice. The renderer chooser `8d51bbaa` sends a kit
voice (byte `+0x4e`) to the drum renderer `8d51b274`, which never calls a filter;
the voice constructor's kit path (`8d51aee2`..`8d51b06e`) writes neither the
object (`+0x44`) nor its type (`+0x48`). The normal renderer `11a09308` runs it
after the machine's render and before the amplitude envelope:

- the track record `8d518d94(0x84eab39c, B[voice + 0x55])` in R4 (`11a0933e`);
- the machine's output shifted right by 3 (`11a097a0`);
- if the track's byte at `0x11b01dc8` is set (M3 on) and its word at `0x84042700`
  (M3's type) is the voice's `+0x48` (`11a097d0`..`11a09804`), the object's
  `+0x8` (mono) or `+0xc` (stereo) with the block `0x11b01948`, the record, the
  key `B[voice + 0x50] * 0xffffff + 0x7fffff` (saturated, `11a0980a`..`11a09836`)
  and the filter envelope's last value this block, `[0x11903500 + 0xfc]`
  (`11a09612`);
- on a type change, `8d505220(type, &voice + 0x44, B[voice], track)` and the
  object's `+0x14` with R1 = 0 (`11a09e44`..`11a09e78`), as the constructor does
  for every note (`8d51b0d0`..`8d51b180`).

The factory `8d505220` takes types 0..18, calls the registration at
`0x08039b2c + type * 0x30` with (index, track) and stores the object, or 0 for a
type with none (18, dynamic). The registrations (`8d506bd4`..`8d506c3e`) include
svf (10), the ladder (16), z lowpass (9) and z hipass (17); each factory
constructs in place at `0x84c6239c + index * 0x90` and refuses an index of 128
or more. The process methods read words 16..19 of the record (cutoff, resonance,
envelope amount, key amount; z lowpass's `8d51bc44` at `+0x40`..`+0x4c`). The drum
renderer already computes a kit voice's filter envelope from words 32..35 with
`8d50e358` (`8d51b36e`..`8d51b38a`) into the same buffer at `0x11903500`
(`8d51b3a6`), before it calls the machine's `+0xc` render.

The kit adapter ([`DrumFilter.hpp`](../sdk/platform/opxy-1.2.1/drum/DrumFilter.hpp),
[`drum_voice.cpp.in`](../sdk/platform/opxy-1.2.1/drum/drum_voice.cpp.in)) does the
same inside its `+0xc` render, with no stock hook. With the track's M3 on it
builds the object in its voice index's slot (the handle's index, below 128) and
resets it at a note's first filtered block and whenever the track's type
differs from the one built; shifts the engine's output down by 3, runs the
object's `+0x8` with the track record stock passes the render, the note's key
and `[0x11903500 + 0xfc]`, and shifts it back up by 3, saturating. Then come the
amplitude envelope, the pad's level and the choke fade, as before. With M3 off
the voice's samples are exactly as before. A slot belongs to its voice index: the
normal renderer never runs for an index that plays a kit note, and stock's
constructor rebuilds the slot when the index next plays a synth note. Unlike a
synth voice, whose output stock keeps 3 bits down from here to the mix, a kit
voice is full scale after the adapter, so a resonant peak more than 6 dB above
a kit's half-scale ceiling clips at full scale.

### Step locks of a kit's Shift fields

Stock's step locks live in each pattern's track data (`[0x840a0524] + 0xd7c +
track * 0x53f44 + pattern * 0x53f4`): at `+0x258` one 16-bit slot per step for
each of the words 0..41 (the top half of the Q31 word), at `+0x2c58` a 64-bit
mask per step, and the stored words at `+0x3864`. Words 42..57 have no slot, and
the lock writer `8d586f40` never checks the index. The sequencer's lock pass
`8d5936c0` writes a step's locked words (indices 0..41) into the GUI's live
words (`0x86bd027c + 0x4080 + track * 0xe8`), after `8d5accf8` has copied the
stored words there, and only then does note start (`8d595738`) run. With the
track filter, M3's words 16..19 are a kit's real filter and lock as on a synth.

A `padMix` kit's per-hit locks (PAN, LEVEL, two pad controls, FX I, FX II;
[`DrumLocks.hpp`](../sdk/platform/opxy-1.2.1/drum/DrumLocks.hpp)) sit behind a
storage interface
([`DrumLockStore.hpp`](../sdk/platform/opxy-1.2.1/drum/DrumLockStore.hpp)): write a
field for the held step, read the playing step's fields at note start, read the
held step's for the screen, and keep the stored base at "no lock". The backend
is the [step-lock handles](#step-lock-handles): every field, PAN included, is a
16-bit value in the SDK pool under the handle the step keeps in word 37, in an
entry for one key (the client writes only those) or for every key the step
plays. Words 36 and 38 carry nothing.

- **36, 37.** No accessor call passes index 36 or 37, no load reads
  `+0x90`/`+0x94` of a track record, a GUI block or a pattern's stored words, no
  modulation or LFO target reaches them, and no preset key maps to them (preset
  load leaves them 0). The one reader, `8d4d7458` reading words 32..39 for a
  screen, uses only 32..35. The [step-lock handles](#step-lock-handles) give the
  audio side's loads at those offsets.
- **38.** Stock's note-start pan term: the kit constructor sets a voice's pan
  once, `8d51a688(pad pan word, w38)` (`8d51af24`..`8d51af2e`). It stays at its
  centre, `0x40000000`, which preset load stores; PAN is an offset in the pool,
  folded into the payload, so it can be per key.

- **Editing.** With a step held (`8d5b7e34`: the step word at `0x86bda0c8` is
  not -1) the instrument controller's turn handler `8c0b12e4` skips the per-key
  editor call at `8c0b147a` and makes its generic call at `8c0b15aa`
  (`sdk_synth_turn`) with Shift's index 4..7. For such a kit the SDK maps the
  position through `DrumMachine::shift` and the encoders' row. Each of the six
  fields reads what the held step plays for the kit's key, and a turn changes it
  by the turn's detents within its range (a send from what the key plays): the
  event's word 1, PAN's and a send's times its speed (word 2) plus 1 (a send's
  at most 25), as the per-key editor steps pan (`8d4d60b0`). A send locks its
  index, stored as 128 + the index (`drum_send_lock_of`; TRK or an amount, never
  turned off by a turn); a lock SDK 1.10..1.14 stored, 1 + a 3-bit code, keeps
  its meaning. Word 0, the continuous motion stock adds to a Q31
  word (`8d5ad254`), is not a step. The SDK writes the value for that key
  through the handles (`held_set`), which allocate or copy the step's handle
  and write it with stock's lock writer; a field turned back to 0 is unlocked.
  MACHINE and CHOKE turn nothing.
- **The key.** The kit's key (`drum_edit_key`) is the key stock's controller
  holds for its per-key editing at `0x8400dfc8` (a held or Shift-selected pad,
  `8c0b29ce`), else the track's selected key `8d4d6c98`. Each page or track
  change sets that word to -1 (`8c0b1a04`, `8c091d92`). The turn handler then
  asks for the track's last played key (`8d4d6cb0`, which every note start
  sets, sequenced ones too, `8d595838`) twice: at `8c0b1678` to latch it in the
  word, and at `8c0b14b2` for the per-key editor's key. Both calls are hooked
  for an owned kit's track (`sdk_drum_latch_key` at `8c0b167a`,
  `sdk_drum_unheld_key` at `8c0b14b4`, the `drums` service): the latch keeps -1
  and the editor gets the selected key. So a turn edits the key the screen
  shows, the selected one as it moves, never one the sequencer just played.
  A plain pad press holds its pad there for any engine (the key-down handler,
  `8c0b2ff4`); Shift and a pad hold it only for stock's drum pages (the shifted
  key handler `8c0b28a8` tests the track's own engine, 3 or 4, at `8c0b2986`, then
  stores the pad's canonical key at `8c0b29ce`, not while playing). Its pad check
  at `8c0b2978` (`8d5b8814`) is hooked (`sdk_drum_shift_pad`): on an owned kit's
  track it holds the pad the same way, so Shift and a pad move the Shift row and
  the encoders to it, as on Drumline. Before, the last plain press stayed held
  until a track or page change cleared the word. Other tracks keep stock's
  answers.
- **A held pad's actions.** With a pad held, M1..M4 run the key-down handler's
  held-pad actions (table `0x8400e36c`): scramble, copy, paste and reset of the held
  key. Stock runs them only for its drum pages (engine 3 or 4) with its held-pad
  overlay on (controller `+0x2c`, which `8c0b2068` sets at a pad's key-down and clears
  at its key-up); otherwise M1..M4 switch pages. The engine both handlers ask
  (`8c0b2e68`, `8c0b214e`, `sdk_sample_pad_key_engine`) is 4 for an owned kit, so a
  kit's held pad gets the same mode, and `8c0b2068`'s own query (`8c0b20a2`,
  `sdk_drum_held_pad_engine`), which picks the page it marks, is 4 too, never the drum
  sampler's. Copy and paste (`8d581f34`, `8d581f90`, through `sdk_sample_pad_copy` and
  `sdk_sample_pad_paste`) move the whole 128-byte entry, the key's sends included.
  M1's one-pad scramble (`8d4d60f4` at `8c0b3170`, `sdk_drum_pad_scramble`) re-rolls a
  kit's key's controls within the kit's scramble range and keeps its model, as stock's
  re-rolls a pad's four parameter words and keeps its type, and M4's reset (`8d582048(track,
  key)` at `8c0b32d6`, `sdk_drum_pad_reset`), which writes Drumline's default kit entry,
  gives a kit's key its default model and controls, stock's default choke group for the
  pad (`0x8409fce0 + 4 * slot`), every pad field neutral, its sends `TRK`, 0 dB and
  centre pan. Both then audition the pad as stock does.
- **A held pad's strip.** Stock draws the held-pad menu, the strip that slides up
  naming scramble, copy, paste and reset, from its own drum pages' frames only.
  Drumline's page (`8d531ccc`, a static object `8d531d64` builds once: guard byte
  `0x84eb3dd4`, object `0x84eb3ddc`) embeds a strip widget at `+0xbc` (`8d56a790`,
  `tbuttons.svg`, the track-hold menu's widget). `8c0b2068` marks the page with
  `8d52dc12(page, on)`: on is the pad's key-down without Shift (`8d51f184`); a
  rising edge sets the delay at `+0xb8` to `0x133` (0.3 s, Q10) and the flag byte
  `+0xb4` follows on. Drumline's frame (`8d531192..8d531260`) then, while the flag
  is on or the strip is still sliding in (`8d56a308`), waits out the delay, sets the
  four items (`8d56a758(strip, i, text, 1, 1)`, texts at `0x8405488c` + `0x20`,
  `0x2c`, `0x34`, `0x3c`) and animates it (`8d56ae28(strip, elapsed)`, which draws the
  strip's own screen object, `8d56abcc` -> `8d51fe1c`); otherwise it parks it
  (`8d56a2f4`). An owned kit's held pad marks Drumline's page (above), but that frame
  does not run on a kit's track, so the SDK runs the same steps on the same strip from
  the kit's own frame, after it draws the page, so the strip covers the kit's art as
  the track-hold strip covers a track's page
  ([`DrumHoldStrip.hpp`](../sdk/platform/opxy-1.2.1/drum/DrumHoldStrip.hpp)). It does
  nothing until stock has built Drumline's page, which stock does at a kit's first
  pad press.
- **Latching.** Note start's Drumline branch calls the pad payload builder
  `8d5ad660` at `8d595b50` (`00e388bd`) with the project, track, key, the track's
  engine and three of its own pointers. The builder fills the eight words at
  `0x86bd025c` from the played pad's record (word 0 the model byte's bin, 1..4
  the record's words, 5 the pan, `byte * 10737418 + 0x40000000`, 6 the pad word,
  7 the level through `8d5ad604`) and publishes them with `8d5ad194(project, track,
  kind, payload)` at `8d5ad776` (`ffe30ffd`). Both calls are hooked
  (`sdk_drum_lock_note`, `sdk_drum_lock_publish`, the `drum_locks` service): the
  first notes the note's track and key, takes the handle the step hook noted for
  this note's step (none for a note played live) and calls the builder; the
  second, for that note only, first publishes the track's live words that
  changed with `8d5acb9c(project, track)`, the tick's own flush
  (`8d595242`..`8d59524e`), then folds the step's locks for the note's key into
  the payload: PAN into word 5 (within -100..100 from the key's pan), LEVEL into
  word 7 (through `8d5ad604`, within -30..0 dB from the level the kit plays), the
  pad controls into word 6 (each within its field) and the sends, each lock's
  index in place of the key's, into word 0 ([per-key sends](#per-key-sends)); then
  publishes. A value outside its field's range counts
  as none. The builder's other callers (`8d4d5f56`, `8d4dcdce`, `8d582128`: the
  per-key editor and its previews) publish the key's own values. A level,
  pad-control or send lock on a key the kit has not set up first gives the
  payload a set-up key's form, as the kit's first edit of the key would: on an
  unmarked pad word 0 the mark with the pad's choke group and words 1..4 the
  key's defaults packed; word 6 the set-up value with every field neutral; word
  7 0 dB. The record itself is not changed. Pan is copied into the voice when it
  is built (voice `+0x88`, `8d51af1e`); the adapter keeps a note's level, pad
  controls and send codes from its first block's payload. Words 6 and 7 live in
  the pad's region, which the next note on the pad replaces, so each hit plays
  its own locks and voices still sounding keep theirs.
- **Slide.** The step hook takes each step's own handle whatever the slide byte,
  so these locks hold their step's values and do not blend.
- **Showing.** The kit's selected-key values (`sdk_drum_values`, the pan,
  level, choke and pad fields, the selected pad) are those of the same key
  (`drum_edit_key`): a pad held or selected with Shift shows. With a step held that key's pan, level and pad fields
  (`sdk_drum_pan`, `sdk_drum_level`, `sdk_drum_pad_values`, which the Shift row
  and the display's input read) show the held step's locks for that key: pan,
  level and the pad controls with their offsets, a send with its override.
- **Stored base.** Project load's track check (`8d588ec8`, the `drums`
  service's alias hook) also stores 0 in words 36 and 37 and `0x40000000` in 38
  of each pattern's track object (`+0x3864`), as stock stores a Drumline track's
  words 0..7 just after (`8d588dfe`). The track menu's scramble takes its
  Drumline branch on an owned kit (above), which writes none of the track
  object's words. Its synth branch (`8c0b52fc`) randomizes words 0..3, 8..11,
  32..35, 16..19 and 24..31 and leaves 36..41; should it run on a kit, after
  its last write (13, `8c0b541c`, `sdk_synth_scramble`) the SDK sets the
  three back all the same. Once a frame (`sdk_send_refresh`), outside a project
  load (the word at `840a0528`), the selected kit's are set back if they differ:
  the stored word directly and the live one through `8d5acea8`, which publishes
  it, rather than `8d5acf28`, which while recording would also record a lock.
  Word 37's stored 0 is what the step hook compares the live word against.

The engine controls' offsets (words 0..7) and M3's words are not latched: the
drum renderer and the filter read them from the track's audio record every
block, so a lock on one moves every voice the track is sounding during that
step, as on a synth.

### Step-lock handles

A step can carry SDK locks that stock has no word for: per-key values, and more
fields than the 42 slots a step has
([`LockHandles.hpp`](../sdk/platform/opxy-1.2.1/drum/LockHandles.hpp),
[`LockPool.hpp`](../sdk/platform/opxy-1.2.1/drum/LockPool.hpp)). The step keeps a
16-bit **handle** as an ordinary stock lock on word 37; the values live in an SDK
pool under that handle. It is the `drum_locks` service's, so a build links it only
with a `padMix` kit, a synth with a [Shift row](#a-synths-shift-row) or a
`drumline_page` extension, and asks its
client three things, `handle_client(track)`, `pattern_client(engine)` and, after
each step's lock pass, `step_applied(project, track, handle)`, which the glue
answers for an owned `padMix` kit, such a synth and, with a `drumline_page`
extension, stock Drumline. Units every build links reach it only
through startup's calls (`sdk_project_locks_*`), which forward to it or, in a build
without it, answer 0; a browser selection without it resolves them to
`kit_absent`, which answers the same.

**Why a lock word.** Stock moves a step's lock row whole, its 42 halfwords
(`0x54` bytes) and its 64-bit mask together, in every step operation traced: copy
step (`8d5824e0`, into the step clipboard: values from `0x84ffd1ac`, the mask at
`0x84ffd200`), paste step (`8d582218`), page duplication (`8d582680`, a row
`memcpy` of `0x54`), nudge (`8d5930e8`, rows moved by `memcpy` of `0x54` with
wrap), step clear (`8d593db0`, the whole mask zeroed after a snapshot through
`8d5adaf4`), the take's restore (`8d5adde4`, from the recorder's snapshot at
`0x860c6adc + 0x461c`: rows at `+0x788`, masks at `+0x3188`), and whole
patterns in copy and paste (`8d581a2c`, `8d581a74`, the pattern clipboard at
`0x84ffd208`), clear locks and clear steps (`8d593484`, `8d587a88`), add pattern
(`8d587b3c`), save and load (three raw chunks: values, masks, union). A handle in
a lock slot follows its step through all of them with no hook. Word 37 has a slot
(index < 42) but no page, preset key or known engine use: preset load zeroes it
(`8d4e4130`), and none of the 99 calls of stock's word setters and readers by
index (`8d518d78`, `8d518d94`, `8d5acf28`, `8d5acea8`, `8d5ad5bc`) loads 36 or
37 as its index, while the lock pass, which applies it, publishes it to the
track's audio record (tested from the stock bytes). No 32-bit load at `+0x90`
or `+0x94` (words 36, 37) in the audio code (`8d4e0000`..`8d520000` and stock's
L1 code at `0x11a00000`) reads a track record either. There are 25, each of
another record: a voice's machine object at its `+0x94`, called through its
method table next (`8d51a93e`..`8d51b8a8` in the voice code, `11a0964e`,
`11a0977c` and `11a099ae` in the normal renderer); a voice's `+0x90` in the
voice loop (`8d51b1fc`, `8d51c78c`); and objects' own fields, which the same
code writes (`8d4f4a0c`, `8d4f5fb8`, `8d4f6064`, `8d4ffb8c`, `8d4ffbaa`,
`8d5165c8`, `8d516732`, `8d5167a8`), one engine's `this` past a track record's
end (`8d5020f4` in `8d501cc8`) and a count beside its array (`8d4fd62c`). A
test lists them from the stock bytes. Stock reads a track record's words from
the record itself, as the kit constructor reads word 38 (`8d51af24`, `[P5 +
0x98]`). The audio side's note-on and note-off for drum tracks (`8d50e81c`,
`8d50e964`, where `8d5b79f0` is tested) read only the play mode (word 12) and,
through `8d5047fe`, the LFO's words. A read by a computed index is not covered.
On hardware, patterns with these locks copied onto a stock synth track and a
stock Drumline track played exactly as the same patterns without them. Word 36
is no spare: the effect shift row keeps its choices there on the send tracks
([shift rows](#effect-pages-and-shift-rows)). Without word 37 the handle has no
home in stock's slots (the spare mask bits 58..63 are too few).

**The pool.** Handles 1..2457; each holds up to 25 entries (one step-wide, which
every key the step plays takes, and up to 24 per key, which win field by field)
of up to 16 fields, each a 16-bit value. Blocks of 16-bit words (handle, entry
count, then each entry's field mask, key and values) fill a 24 KiB arena; a block
that grows is rebuilt at its end and the arena compacts when full. A step with
one field for one key takes 10 bytes, so 2,457 such steps fit (12,288 words of 5),
as many as there are handles; one with four fields, 16 bytes. The active pool and
a staged one take 59 KiB of module memory.

**Editing.** At the held step (`8d5b7e4c() + 16 * 8d585fb4(track)` of the
current pattern `8d586014(track)`, as stock's editor `8d5ad42c` finds it) a new
value allocates a handle that no pool entry, step, clipboard or the snapshot
holds, and writes it with stock's lock writer `8d586f40(track, step, 37,
handle)`, which sets the step's mask bit and the union; then the editor's own
redraw request (`8d54b438`, `8d54b3b6`). A handle that any other step, either
clipboard or the snapshot also holds is copied to a fresh one first
(copy-on-write), so a paste is a snapshot of the values copied. When a step's
last field goes, its handle word is cleared (mask bit, value, union through
`8d5843ec`). When the pool is full, the edit collects garbage once (below) and,
still full, changes nothing.

**Playback.** The sequencer starts each step note through `8d593980`: stock's
stored words into the live words (`8d5accf8`), the lock pass `8d5936c0(gui
project, track, position)` (called at `8d5939aa`, `ffe38bfe`), then note start
(`8d595738`). The call at `8d5939aa` is hooked (`sdk_lock_step`): after the pass,
for a client track, it notes the handle on the step the pass used, `(position +
240) / 480` of the current pattern, when the pass applied it: without slide the
live word 37 then holds the handle in its top half; the pass's gate (`8d58393c`)
can hold a step's locks back, and then the live word is still the stored one.
That note's start takes the handle once; a note played live takes none. Note
start can return before the payload builder (`8d59576a`, `8d59582e`,
`8d595a02`), and then nothing takes it: once a GUI frame (`sdk_send_refresh`)
an untaken handle expires, so a note played by hand later can't take the
step's locks. With the pattern's slide byte (`+0x3060`) set the pass blends
word 37 between steps; the step's own handle is taken whenever the live word
differs from the stored one, so handle values do not slide.

**Which patterns.** The handles live only in a client's patterns: on instrument
tracks 0..7, a pattern whose machine (`+0x18`, as `8d58781c` reads it) is a
`padMix` kit, a synth with a Shift row or, with a `drumline_page` extension,
Drumline (`pattern_client`). Garbage collection, the load's sweep and the
carry below search those, and the pattern clipboard only when its machine is one;
word 37 on every other track and pattern stays stock's. The step clipboard and
the recorder's snapshot don't record their track, so they are searched whatever
they hold: a step copied from another track, with a value in word 37 that equals
a live handle, is renumbered with it when another project is opened. That word
37 is unused on aux and send tracks is not verified.

**Saving.** Before the companion is written, garbage collection marks every
handle the saved project's client patterns (each pattern below its count, all
128 steps), the pattern and step clipboards and the snapshot hold, and frees the
rest of the pool. The companion then gets `open-xy.locks`
([format](projects.md#open-xylocks)). Its size comes first: the writer gives it
up to 64 KiB less 2 KiB and 128 bytes for each machine listed, and
`open-xy.control`, written before it, takes what is left
(`sdk_companion_reserved`), so the locks take room before track control's state
and the players (which go to their part when they do not fit beside the locks).
A build with the step-lock service refuses more machines than leave the whole
pool room (`native.check_companion_room`); blocks that do not fit, in handle
order, would be left out; a save of a buffer other
than the active one writes no section. A build without a `padMix` kit, a
Shift-row synth or a `drumline_page` extension writes no section: a project saved there keeps its steps' handles but loses their values.

**Loading.** The section's pool decodes into the staged pool while the
companion streams. When the companion is valid, matches the project and holds a
whole version 1 pool, every step of the loaded buffer whose handle the pool
lacks (a block left out at save) has its word 37 cleared, and each pattern's
union is recomputed once. Otherwise (no companion, one stock or another build
rewrote, a newer version, a section cut short or malformed) the staged pool is
empty and the handles stay as saved: they play nothing here, no new lock takes
their numbers (an edit's fresh handle is one no step holds), and firmware that
reads their values still finds them. The staged pool becomes the active one the
first time the SDK finds stock's active buffer (`[0x840a0524]`) is the loaded
one; then each handle in the clipboards and the snapshot is copied from the old
pool under a handle the new project does not use, and the copy written in its
place. A handle the old pool has no values for is left as it is, and one whose
copy does not fit is cleared. A load that never becomes active leaves the
active pool as it was.

### Drumline's second page

A [`drumline_page` extension](extensions/drumline-page.md) (the `drumline` service, which
also turns on `samples`, `octaves`, `drums`, `mixer`, `drum_sends` and `drum_locks`)
extends stock's own Drumline, engine 4 ("dbox": its page `dbox.svg`, its factory
`8d513d1c`, its voices' method table `0x8404ce3c`), on every Drumline track
([`Drumline.hpp`](../sdk/platform/opxy-1.2.1/drum/Drumline.hpp)). The extension
supplies the page's parameters and a per-voice processor; the SDK keeps every
site below. Without one none of it is linked: the shared hooks below find no
service through the generated startup's `sdk_drumline_get` (null; the browser
builder resolves `sdk_drumline_service` to `kit_absent` when the extension is
left out), and the two hooks of its own stay stock. Every path tests the track's own engine (`8d58781c`) against 4,
never a kit's alias (`sdk_drum_alias`); an SDK kit's track never has engine 4.

- **Storage.** A Drumline track's 24 pads are the 0x80-byte records at the
  track object (`8d587708`) + `0x394c` + slot * 0x80; for engine 4 the region
  lookup `8d58926c` returns slot *key* and writes it through its third
  argument. Drumline's editor (`8d4d5f60`), payload builder (`8d5ad6ce`..
  `8d5ad776`), page and preset reader and writer never use the record's word
  `+0x00` (the samplers' frame count). The page keeps its owner tag (16 bits
  from the extension's ID) in the upper half and its parameters' codes in the
  lower half, each code its choice less the default, so 0 is neutral; a word
  without the tag reads as every default, and one with every choice at its
  default is written 0. A send is a `padMix` key's ([per-key sends](#per-key-sends)):
  its code is its 3-bit step, and its amount is in the record's byte `+0x19`
  (FX I) or `+0x1b` (FX II), read only behind the tag. A pad with an amount has a
  step of 1..7, so its word is never 0. Projects save the records whole
  (0xc00 bytes at `+0x394c`, `8d598e68`), and pattern and pad copies copy them.
  Stock's Drumline preset writer exports only `model`, `playmode`, `params`,
  `random`, `pan`, `hikey` and `gain`, and its reader clears the pads first
  (`8d4e367c`), so presets do not keep them.
- **Page 2.** A click of encoder 1..4 on the instrument controller's engine page
  (codes 10..13, the key table `0x8400e36c` entries 4..7, `8c0b3314` ->
  `8c0b2a6c`) does nothing for Drumline: its engine-page words are continuous, and
  that branch only writes -1 to a field (`8c0b2cca`). The click hook
  (`8c0b5b72`, `sdk_synth_press`) toggles the track's page there. Shift's clicks
  stay stock's (encoder 1: the play-mode cycle, `8c0b2752`..`8c0b275a`). The
  per-key editor call (`8c0b147a`, `sdk_drum_edit`), reached for engine 4 only
  with no step held: on page 2 the unshifted positions 0..3 edit the page's
  parameters one choice a detent (the event's word 1; a position past them does
  nothing), then call `8d585ee8` and `8d4d5f18(key)` as stock's editor does;
  Shift's positions 4..7, and page 1, call stock's editor.
- **The key.** Stock's per-key editing acts on the key the controller holds at
  `0x8400dfc8` (a held or Shift-selected pad, `8c0b29ce`; the first turn latches
  the last played key there, `8c0b1678`), else on the track's last played key
  (`8d4d6cb0`, the byte `0x080379f0 + track` note start sets, `8d595838`), and
  the dbox page shows that key (`8d530724`, `8d52d7c8`). Page 2's texts and
  locks use the same (`edit_key` in `Drumline.cpp`), as page 1 does, never the
  track's selected key (`8d4d6c98`, set only by a played GUI note), which can be
  another. (An owned kit instead holds its selected key there, Stock.hpp
  `drum_edit_key`; Drumline keeps stock's choice.)
- **The page.** Both of the dbox page's branches end at `8d531192`
  (`R0 = B[P4 + 0xb4] (Z)`, `a0e4 b400`): the Shift branch (`8d530fb8`..
  `8d531190`, behind `8d51f184`) falls through, the unshifted one jumps back
  from `8d5314e2` (`582e`). Each sets, every pass, the four titles (nodes at page
  + `0x54`..`0x60`) and values (+`0x44`..`0x50`) through `8d6011f0`, and the
  play mode shows as one of six icons (nodes at +`0x6c`..`0x80`, shown by their
  byte +`0x5c`). A hook there (`sdk_drumline_page_hook`, P4 the page) runs
  after them: unshifted on page 2 it sets the parameters' labels and their
  choices' captions (with a step held, as that step plays them; blank past the
  page's parameters) and hides the icons, which stock sets again on its next
  pass. Shift and page 1 are stock's.
  The page has four title and four value nodes and no spare one, so page 2
  replaces page 1's texts in place: the SDK's stacked two-page header (an SDK
  screen's own artwork covering the stock header) has no counterpart on a
  stock page.
- **Carrying the codes.** At every publication of a Drumline pad (the
  builder's call `8d5ad776`, `sdk_drum_lock_publish`, with `R2 = B[P5]` the
  slot, `8d5ad766`) the GUI writes the hit's two send indices into payload word
  0's bits 0..6 and 8..14, as a kit's ([per-key sends](#per-key-sends)), and the
  page's other codes (from the lowest bit of its own parameters up: the sends'
  codes come first, bits 0..5) into word 6's bits 0..15, with word 0's bit 7 set,
  only when they are not all 0. The dbox DSP decodes word 0 as
  `((w >>> 8) * 66) >>> 23` (`11a06d62`..`11a06d80`) and the builder centres it in
  its bin, so its low 16 bits never move it; word 6 is random, which it squares
  (`11a06db8`), and the codes change it by less than 2^(16 - low) LSB, below 2^-21
  of full scale for a page with both sends. Sends alone never touch word 6.
- **The render wrapper.** The drum renderer `8d51b274` calls a voice's machine
  at `8d51b55a`: `P1 = [voice + 0x94]` (`8d51b53e`), `R2 = [voice + 0x10]` the
  pad's payload and the track's words at `[SP + 0xc]` (`8d51b542`, `8d51b54a`),
  `R1 = 0x11b01948` the mono block, then `P0 = [P1]; R0 = P1` (`8d51b554`),
  `P0 = [P0 + 0xc]` and `CALL (P0)`. The hook at `8d51b554` (`4891 4130`,
  `sdk_dbox_render_select`) replays the pair and, for the dbox method table
  only, puts `sdk_dbox_methods` in P0, whose +12 is `sdk_dbox_render`; every
  other voice keeps its own (the dbox table's own +8, the normal renderer's
  slot, only reports an error, `8d513bd0`). The wrapper finds the voice's index
  from its object (`0x84c50b9c` + index * 0x230, 27 of them). At the voice's
  first block (its block count `+0x30` is 0: the trigger `8d513bea` zeroes it
  at `8d513c0e`, and the DSP counts each block at `11a06fa6`) it copies the
  eight payload words, decodes the choices, zeroes the voice's processor state
  and, when one of the extension's own parameters is off its default, calls the
  processor's `start`; every block it hands the copy to stock's render
  `11a06d28`, which reads the region only through `[FP - 0x10]` and applies the
  level, word 7, and the envelope at its end (`11a073f8`..), and then, for such
  a hit, the processor's `process` on the 64-sample mono block, before the
  renderer pans it. So each hit keeps its own settings, and a later hit or edit
  of the key no longer changes a voice still sounding. Otherwise the block is
  stock's, bit for bit, and the wrapper costs the index, the copy test and a
  call.
- **Sends.** The voice hook `8d51c7b2` (per-key sends) takes a voice whose
  object's method table is `0x8404ce3c` as a stock Drumline voice: its indices
  are those its render kept from word 0 (`sdk_drum_send_dbox`), 0 in every build
  without the service. The processor's `Choices` gets each send's 3-bit step. Only stock's dbox factory makes such an object.
- **Step locks.** With a step held the instrument controller's turn skips the
  per-key editor and makes its generic call at `8c0b15aa` (`sdk_synth_turn`)
  with the unshifted positions 0..3. On page 2 the SDK locks the position's
  parameter for the step's hits of the key stock edits, as a choice (stored as
  the choice plus 1; a detent a choice from what the step plays, and back at the
  key's own choice it is unlocked; a send as a kit's send lock, its index, a
  percent a detent), in the step-lock handles' pool under fields
  8..11 (`drumline_pool_field`), apart from a `padMix` kit's 0..5: stock copies a
  step's handle with the step to any track, so a pattern copied from a kit to
  Drumline, or back, locks nothing on the other. Engine 4 is a pattern client
  while the service is linked (`pattern_client`), so the sequencer's step hook
  (`8d5939aa`) notes a Drumline step's handle and note start (`8d595b50`) takes
  it; the publication hook (`8d5ad776`) puts the note's key's locked choices in
  place of the pad's before carrying them (`drumline_lock_choices`). On page 1
  and with Shift a held step's turn is stock's (it locks words 0..7). Word 37,
  which carries the handle, has no reader on a Drumline track as far as traced
  (the drum renderer reads 0, 4, 32..35, 39..41, 48, 55..57, the voice
  constructor 38..41 and 51, the dbox DSP 0..11), and on overnight-001 a kit's
  locked pattern copied onto a Drumline track sounded as with no locks.

## Note players

The `players` service adds eight hooks only when a collection includes a player:
factory construction, the project-load type guard, two controller lookups,
enum editing, the encoder 4 click, and type/name conversion. The authenticated preimages and destinations are
in the profile. The factory delegates stock types unchanged. An owned type
uses a stock Maestro object with its type, routing mode, note-on, note-off,
reset, all-notes-off and step methods replaced; the other nine method pointers are checked against authenticated
stock OS 1.2.1 during release verification.
Reset and all-notes-off call their authenticated stock methods before clearing
machine-held state through its optional reset callback.
The routing-mode query returns zero, so machine controls cannot enable
Maestro's special note-routing mode through its fourth encoder.

The stock player object occupies one 64 KiB slot per track. The SDK reserves
2048 bytes after the stock object for machine state. A plan appends one of
eight bounded Maestro chord records, each holding at most eight tones. The
record array starts at `+0x10c`, with its count at `+0x34c`; release checks
authenticate both offsets against stock's step and note-off instructions. The
step wrapper drains machine updates, then calls the authenticated stock step
to emit zero-delay tones and decrement their delays;
note-off removes the root's record. The GUI snapshots negative-delay tones
from these records for the output keyboard, bounding every observed count.
It neither calls the audio renderer nor allocates.
Optional machine updates replace or extend existing root records after input
events and before stock stepping. Replacements first call the stock root-release method; additions keep
existing attacks and queued delays. Cleared records can be reused before the
next stock compaction step. Updates cannot revive a released root and remain
bounded to eight records of eight tones, with at most eight updates per event or step.

The Maestro turn hook handles all controls of an owned player, bypassing the
post-edit hold-mode callback that would interpret its fourth control as stock
hold mode. Declared enums use the event's signed detent word without
continuous-motion acceleration, clamp to the choice range, and publish the
bucket centre through stock's player-parameter setter. Other mappings retain
stock's bucket counts or continuous editor. Both preserve pattern storage and
dirty state. Stock players replay the displaced step-count query and continue stock.
From SDK 1.44 the hook also adds each turn's signed detents without Shift (or
on a player without a shift row) to the encoder's wrapping count in the
player's slot (`PlayerTurns::turns[row + k]`, `+0x1048`, right after the
input, and one more `events`, `+0x1068`), before the edit and whatever the
control does: an enum's word stops at its ends, the count never does, and an
absent slot's encoder counts too. They are not part of the input: the
lifecycle's kept copies leave them out, so their room is unchanged, and
`sdk_player_build` zeroes them at every build, a restoring one too, with the
mark beside them (`read`, eight 16-bit words at `+0x106c`) of the counts the
player's adapter last handed to a press or an update. A player declaring
`encoderTurns` reads them as `Controls.turns` and, from the mark,
`Controls.turned` ([api](machines/player.md#a-players-encoder-turns)). Its `Player`
record's last member (`turns_only`, called with the object) calls its optional
`turns_only(const State&, const Controls&)` or `turns_only(const State&)`, the
Controls built from the object as the next tick will read them: an encoder whose
bit it sets is counted and the hook returns handled
without editing its control. Every other player's record leaves it null and its
code is unchanged, and the hook site and its stock addresses are as before.

A paged player's press arrives through the synth press handler
(`sdk_synth_press`) while the player controller (vtable `8400d320`) is on top,
and switches the selected track's page between parameters 0..3 and 4..7. The
turn hook edits the shown four; stock's setter and continuous editor store
words 4..7 as they do the first four, and selecting a type stores all eight
catalog defaults through that setter. The page is GUI state per track, reset
when the factory builds the track's player. Maestro's key handler answers an
encoder 4 click by toggling parameter 3 and running its hold-mode callback;
the click hook replaces its hold-mode query and returns a paged player through
the handler's exit instead, as it does a player whose presses are only its
clicks (`"press": "click"`), whose press the dispatch has already counted.
Other players continue to the stock query. A
player counts as paged only while its own page is in place (`page_ready`):
if stock did not place it, the Maestro page shows the first four, so the
press switches nothing, the turn hook edits parameters 0..3 and encoder 4's
click continues to the stock query.

Player types use the profile's unused 6..31 range and `seq_types` catalog IDs
are type + 4. A project stores each pattern's type; its companion records them
by machine ID and the reader translates them before stock's check
([project companions](#project-companions)). The UI selects Maestro's controller for owned types, keeping
its five-entry controller table in bounds. The compositor substitutes an
owned, ready player page for Maestro's page at its original layer, skips
the replacement's later slot, and retains stock overlays. Page construction
and readiness use the same occupied-slot and object-identity guards as synths.

The octave setter is in the shared `octaves` service, enabled for sample
engines, drum kits or players. It retains the existing stock setter call and then reads
stock's effective keyboard octave, which scales the stored value according
to instrument type. When players are registered, the compositor refreshes all
instrument tracks once per GUI frame, including while another page is selected.
This covers project loads and instrument changes without an octave key press.
Note callbacks only read the published word; sample-engine GUI lookups
publish into the same storage. No audio callback uses GUI pattern getters.

### Players: track mute

Stock keeps a track's mute as its flag byte in the current scene's record, which
`8d584474(track)` returns (the scene record at the project word `840a0524`
`+ 0x98 + scene * 0x21`, past its sixteen pattern bytes, plus the track); 2 is muted.
Stock's note start (`8d595738`) asks it for each of the eight tracks a note reaches
(`8d5957e2`) and drops the note there when the track is muted and the note's source
argument is 0, a sequenced note; a note with a source (1 from the key path `8d594278`)
still plays on a muted track. Notes whose flags carry bit 5 or bit 3 skip that loop
(`8d5957be`, `8d5957c4`): a player's tones (the arpeggiator's and Maestro's start with
`0x60` or `0x64`) and notes handed to a track's player. The arpeggiator asks itself before
each note-on (`8d57d020`, in the note-on `8d57cef8` that its step `8d57d034`, method table
`8409f54c`, calls) and starts none while it is 2, with the same exception: each held key's
entry keeps whether its note-on came live (the source test `8d57ede0` passes to a player's
`+0x14`, stored by `8d580458`, read back by `8d580ef6`), and a live key's notes skip the
test (`8d57cfc4`). The sequencer's lock pass also skips a muted track (`8d593972`). None
stops on a mute: the arpeggiator keeps stepping and sounding notes end at their own
note-off. The byte `860beb60`, which three other callers of the getter test first, is set
only while `8d58a644` re-sends a track's parameter values to MIDI out; those callers
(`8d58a584`, `8d58a730`) send parameters, which a muted track skips unless forced, and
play no note. Maestro's step, which plays an SDK player's chord records (`8d57d5e8`: a
tone whose delay is 0 starts through note start with `0x60` or `0x64`, then every delay
counts down), asks nothing, so a player's own notes (a free-running engine's, or a held
key's) sounded on a muted track.

The step wrapper of every player (`player_object.cpp.in`) calls `player_mute_gate`
(`Players.cpp`) after the updates and right before stock's step. On a muted track it
parks every tone of the object's records whose delay is 0 at `0x7fffffff`: the step
starts none of them, and Maestro's release (`8d57d6d0`) ends only tones at or below 0, so
a parked tone is never started or ended. Records, roots and queued or sounding tones are
left, so the player's records and timing carry through the mute and its next tone due
after the unmute sounds. An `Add` re-arms a parked pitch (any delay above 2^30: stock keeps
counting it down, and a plan's delays are at most `0xffff`). The GUI's output keyboard shows
only negative delays, so a parked tone is not shown as sounding. Unlike the arpeggiator, the gate parks the tones
of keys played live too: a player's tones are not tied to the key that started them
(a free-running player's have none), and the player's note-on flag is not kept.
`tests/test_players.py` checks the getter, note start's and the arpeggiator's tests (with
the live exception) and Maestro's start and release tests against the authenticated image.

### Players: track instrument

The track instrument adds no hook site and no stock address for players. Only a build
with a player declaring `resources.trackInstrument`, or a player declaring
SDK 1.25 to 1.30, links the `track_instrument` service (`TrackInstrument.cpp`, `track_instrument_hooks.s`);
any other build applies the compositor's loop-advance hook (`8d5214c2`) as
before. With the service, that hook enters `sdk_instrument_advance` in place
of `sdk_screen_advance` (the record's `symbols`): the same handler but for the
C++ it calls, which at a frame's first slot publishes each instrument track's
kind of instrument (`Controls.instrument`) into eight bytes of the service,
then runs the compositor's step (`sdk_screen_next`) as without it. The
declaring player's own units compile with `OPXY_PLAYER_INSTRUMENT`; their
`player_controls` calls reach `sdk_instrument_controls`, which has
`Players.cpp` copy its 112-byte `Controls` into its own (`player_base_controls`)
and appends the track's published kind. `Players.cpp` and
every other player compile as in a build without the service. The kinds come
from stock calls on the GUI: the track's engine getter `8d58781c` (`LINK`, `CALL
8d587708`, `R0 = [P1 + 0x18]`: the engine word of the current pattern's track
object), which the drum services already call, and stock's drum predicate
`8d5b79f0` on that engine (1 for engine 3 or 4, else 0). The drums service
hooks the predicate's entry (`extensions_drum_classify`) to alias an SDK kit
to 4 first. Both built-in and loaded kits mark their engine's low byte in
`sdk_drum_possible` before publishing their rows (`DrumMark`, `DrumMachines.hpp`).
A zero byte skips the registry scan. A built-in kit's mark still requires an exact
engine match and a ready kit. A loadable kit's number is marked as a kit's for good
when its slot registers, and answers 4 without a scan while the kit is off, refused
or not loaded: stock asks this inside project load, and otherwise drops the pads'
step locks. Its callbacks come only from its row, and the hooks of stock's pad
editor `8d4d5f60` and track scramble `8d4d622c` leave the pads of a kit without one
as they are. `8d587708` indexes the project at `[0x840a0524]` by track
(stride `0x53f44`) and checks its indices only with stock's assert
`8c042f2c`: the publication calls it for tracks 0..7 only, on the GUI, where
stock calls it too; note callbacks read only the published byte, and any other
track reads 0. The getter's and the predicate's instructions are checked
against the authenticated stock image by `tests/test_players.py`.

### Players: lifecycle

The lifecycle options (SDK 1.38: `controlUpdates`, `lifecycle`, `saveShift`) add
no hook site. Only a build with a player declaring one links the
`player_lifecycle` service (`PlayerLifecycle.cpp`, `player_lifecycle_hooks.s`);
any other build applies the factory hook (`8d57ee6c`) and Maestro's turn hook
(`8c084d18`) as before. With the service those hooks enter
`sdk_life_player_build` and `sdk_life_player_turn` in place of
`extensions_player_build` and `extensions_player_turn` (the records' `symbols`;
the `players` service lists the three options among its users, so a shared
record's services keep the same users): the same handlers but for the C++ they
call, which calls `sdk_player_build` and `sdk_player_turn` as before. The
declaring player's own unit compiles with `OPXY_PLAYER_CONTROL_UPDATES`,
`OPXY_PLAYER_LIFECYCLE` or `OPXY_PLAYER_SAVE_SHIFT` (the shift row's length);
everything they add to `player_object.cpp.in` is inside those conditions, so a
player declaring none preprocesses to its unit without them. `Players.cpp` and
every other unit compile as in a build without the service.

The service keeps 124 bytes of words at `+0x1080` of the track's 64 KiB slot
(120 before SDK 1.44's encoder turns appended the turn events a drain read; 116
before the global state's generation, also SDK 1.44; 112 before SDK 1.41 appended the writing count, 108 before SDK 1.39 appended the
Shift button counts a drain read), after the
input (which ends at `+0x1048`; `+0x1044` before SDK 1.39 appended
`shift_presses`) and the turn counts and their mark (`+0x1048` to `+0x107c`, SDK 1.44), and
from `+0x1100` one copy of `State`, the input and the
eight parameter words the menu overwrote (2152 bytes, at a 2160-byte stride) per
owned type 6..31, the last of which ends at `+0xec58` (`+0xec60` by stride). Stock objects end below `+0x480`, and the factory
constructs only that object in the slot.

- **Stock's question `+0x2c`.** Stock's per-track player clock `8d57e9fc` calls
  `+0x2c` first on every call and starts, steps and stops the player's clock on
  its answer; `8d57f23e` calls it for each track holding a player from the
  sequencer's tick (`8d5980e0`) whenever the tick's elapsed count is positive,
  and for the selected track separately (`8d5985bc`); neither is gated on the transport's play flags
  (`+0x305d`, `+0x305e` of the sequencer); the clock itself returns before
  stepping only when the byte at `86bd0094` is set and both flags are clear.
  Maestro's own `+0x2c` (`8d57d464`) answers whether it holds a chord record.
  The table's entry 11 is that stock method for a player declaring neither
  `controlUpdates` nor `lifecycle`, and the adapter's `active` otherwise. It
  answers Maestro's method, or with `lifecycle` also `running`, except while the
  quiet word is set. With `controlUpdates`, when both answers are false (stock
  will not step the player, and with no record an update can release nothing)
  it drains `update` when the words it read last (copied after every drain)
  differ from the controls, or no drain has read them since the build, with no
  role test: stock creates the thread that runs the tick (`8d598040`, loop
  `8c0babcc`) only where `stock_gui_role` is set (`8c0b68ec`), so every ask
  comes from the GUI processor; a stepped player drains only in its step
  wrapper, right before stock's step, as without the option.
- **Clock start on a press.** When `+0x2c` turns true with the clock's started
  byte (`+0x08`) clear, `8d57e9fc` takes its start path (`8d57ec98..8d57ecd2`):
  start = the current tick (`86bd006c`) with the transport stopped, 0 while
  playing. When it turns false, `8d57e936` zeroes the start and calls `+0x20`
  (Maestro's empty `8d57d408`), then clears the byte. A `running` player keeps
  `+0x2c` true, so with `lifecycle` a taken press finding no record clears the
  byte itself (also for a press whose plan sounds nothing), and the next call
  takes the start path as for a stock press; skipping `8d57e936` loses nothing,
  since the start path rewrites the start. Starting playback (`8d5921e4` ->
  `8d5aaa38`) zeroes the tick counter at `86bd006c` (`8d5aaa4e..aa52`) and calls
  `8d57ee34`, which runs `8d57e936` on the player objects, so a clock that kept
  running from a stopped transport steps on the song's grid, as a stock
  player's does.
  Stock's track update `8d57f004` calls all-notes-off and reset while `+0x2c` is
  true to switch a player off; reset and all-notes-off set the quiet word and
  clear every record, so it calls them once.
- **All-notes-off.** Maestro's all-notes-off (`8d57d414`) silences the track and
  keeps its records; with `lifecycle` the adapter then calls Maestro's reset
  (`8d57d9a2`), which clears them, before clearing `State`.
- **Kept copies.** Switching a track's player through the menu (`8c0af2a4`)
  stores the type (`8d5861f0`), calls `8d57f114(track, type, 1)`, which removes
  the old player through `8d57ed9a` (all-notes-off, then reset, then the
  object's pointer cleared) and builds the new one through the factory with the
  flag set, then stores the catalog's eight `default_params` through the
  parameter setter `8d586474` (each `<< 16`). The track update `8d57f004`
  (from the sequencer's tick) compares the type stock stores for the track
  (`8d586298`) with the object's `+0x08`: when they differ it removes the
  object through `8d57ed9a` as well and builds the stored type through the
  factory without the flag; when they match but the track's pattern (`8d584238`,
  the scene's pattern byte) changed, it calls all-notes-off and reset only, and
  the object, with `State`, stays. While playing, the sequencer updates every track so;
  stopped, only the selected one. Each pass of its task (loop `8c0babcc`, priority 8, above the frame's
  task at 3 and the worker at 1) ends by adding 1 to the word at `080352d4` (`8c0badf0`), stopped or
  playing, about 226 times a second in the emulator. The service's build entry lets
  `sdk_player_build` build, sets the quiet and seen words to 0 for an owned
  type, and, with or without the flag, restores the copy reset or all-notes-off
  kept for that type on that track this boot (a bit per type in 16 words of the
  service, zero at boot). The copies are the player's own: the adapter keeps
  them only for a player declaring `lifecycle`. `sdk_player_build` builds an
  owned type as a Maestro through the factory's entry (`8d57ee6c`, type 4, no
  flag), which is this hook again: while a build of the track is inside
  `sdk_player_build` the entry passes that inner build straight to it, so the
  menu's notes, the rebuild count and both restores are the outer build's only.
  Otherwise the inner build would clear the notes before the menu's defaults
  (a player chosen again would get the defaults in place of its kept words) and
  take the project's bytes for the track as the Maestro's (no owned player would
  receive them).
- **Menu press release.** Stock counts an encoder click as the encoder is
  released, on the page then on top; the menu builds the chosen player as it
  takes its press, so that press's release can land on the new player's page
  as a click the player never saw pressed. `Players.cpp` counts no click on a
  track for 20 GUI frames (`sdk_player_substitute` calls) after a build with the
  flag there.
- **Menu defaults.** The menu's eight stores of `default_params` (the call to the
  setter at `8c0af380`, `00de588d74640000`, `R0` the track, `R1` the word's
  index, `R2` the word) enter `sdk_life_menu_parameter`, which calls the setter
  itself. The build before them notes the lifecycle type whose reset kept a copy
  since the previous build on the track (the player the menu removed) and the
  owned type built. For the first, each store keeps the word the getter
  `8d5863d8` still returns for that index with its copy before the setter
  overwrites it (a bit per type once the eighth is kept); for the second, if its
  copy holds such words, the kept word is stored instead of the default. Only a
  build with the flag sets either, and the eighth store clears them.
- **Project publication.** Stock makes a loaded or new project active in
  `8d5989c0` (from `8d4df9d4` and `8d5730a8`), which runs every track's update
  (`8d57f230`) and later asks the active project (`8d584210`) at `8d598aaa`
  (`ffe3b35b`; `8d598a3c` is the master filter's). That call enters
  `sdk_life_project`: for each track holding an SDK player (its method table is a
  linked player's) it calls `8d57ed9a`, as stock removes a player, then forgets
  every kept copy and word, installs the project's own player copies, then calls
  the track update `8d57f004` again on each track it removed a player from, which
  builds the pattern's player through the factory without the flag, from a zeroed
  `State`, and returns the active project. Stock would run that update again only
  when the pattern's player changes or the player button builds one, so without
  the second call every SDK player stayed off after boot or a project load.
- **Running after a reset.** A player declaring `runAfterReset` (SDK 1.44,
  `OPXY_PLAYER_RUN_AFTER_RESET`) answers `+0x2c` with `running` even while the
  quiet word is set, as long as the track's player is on in its current pattern
  (`8d586150(track)`, the test stock's note routing makes at `8d57f29c`); off
  there, it answers false as any other player.
- **Shift row in words 4..7.** A `saveShift` player's routing-mode method
  (`+0x0c`) is the service's `sdk_life_routing`, which returns 0 as every
  player's does; the turn entry knows such a player by it. While Shift is held
  it takes the selected track's turn as `Players.cpp` does (index 0..3, or 4..7
  should stock pass Shift's row so; one page, so row 0), adds its detents to
  `shift_turns`, and for an entry of the row writes word `4 + k` through the
  setter `8d586474` with the entry's next choice, from the word the getter
  `8d5863d8` returns. The setter stores the live parameter and the pattern's, as
  for a paged player's second page; the catalog entry's `default_params` 4..7
  are the row's defaults. The player's adapter reads `shift_value[k]` from
  `value[4 + k]`; every other turn continues to `sdk_player_turn`.

### Players: pattern loop

Players' pattern loops (SDK 1.44, `patternLoop`) share the sequencer's lock-pass
call at `8d5939aa` with the step-lock handles: the profile's `step_pass` service,
whose users are both's, enters `LockHandles.cpp` `sdk_lock_step` in a build with
the handles, else `PlayerLoops.cpp` `sdk_loop_step`. Either calls the stock pass
(`8d5936c0(project, track, position)`), then `sdk_player_loop_note(track,
position)`, which a build without a declaring player or a loader base resolves to
`kit_absent`. Step notes reach note start (`8d595738`) only through `8d593980`, which makes this
call first, with the note's place in the track's current pattern (480 a step);
every note start whose flags carry bit 1 (the track's player takes notes:
`8d57f29c`, for keys at `8d594326` and for step notes at `8d5abcc8`) reaches the
player's `+0x14` through `8d57ede0` (`8d595b6e`), so a recorded key plays back
into the player as the key did. For each instrument track the service keeps the
last such note's position and the song position (`86bd0080`); a note at an earlier
position, or at the same position and another song position, begins a new pass, and an earlier
song position or the first note since boot a transport start. On either it calls
the track's declaring player's `loop` (its `Player`'s last member but one), with 1 for a transport start.

### Players: global state

Players' global state (SDK 1.44, `globalState`) adds no hook site. `Players.cpp`'s
compositor substitute (once a GUI frame) calls `sdk_player_global_frame`, which a
build without a declaring player resolves to `kit_absent`. The service
(`PlayerGlobal.cpp`) reads `user/<id>.g0` and `.g1` through stock's newlib calls
(`8fed0348` open, `8fed05bc` read, `8fed0780` write, `8fed00ae` close) at the first
frame: a 20-byte header (magic `OXYG`, format 1, sequence, count of at most 2048,
FNV-1a checksum), then exactly that many bytes. It keeps two buffers per player:
the sequencer's adapter reads the current one (its generation against the
lifecycle words' `global_seen`, `+0x10f4`, zeroed by every build), the GUI fills
the other and publishes it. On one core the sequencer's take runs whole between
GUI instructions, so it never reads a buffer being filled.

### Players: project state

Players' project state (SDK 1.41, `projectState`) adds no hook site. A build
with a declaring player links the `player_project` service
(`PlayerProject.cpp`); the project companion and the lifecycle service reach
it through `startup.cpp`'s `sdk_project_players_*` calls. `startup.cpp` calls
the service's `sdk_player_project_*` entry points in every build, so it is the
same object whether or not a machine declares the option (a sealed site bundle
may add SDK objects, never change one); a selection without the service
resolves each entry point to `kit_absent` (`tooling/native/services.py`
`service_fallbacks`, in every collection), which answers 0, so the companion
writes no section and builds restore nothing. A declaring player's `Player` ends with a pointer to
its machine ID and its adapter's calls of its own `save` and `load` on a
`State`; every other player's `Player` leaves it null.

- **Save.** The companion writer (`ProjectCompanion.cpp`, after stock's save
  `8d599074`) asks the service's size first: 77 bytes plus 1455 per instrument
  track whose live player (its method table is a declaring player's, as
  `Players.cpp` finds it) declares the option, exactly what the section takes
  when every entry has a 15-character ID and 1024 bytes (11,717 bytes for eight
  tracks). `open-xy.locks` is sized in the room left, and
  `open-xy.control` leaves room for both. After `open-xy.master-filter` the
  service writes the section itself: for each such track it copies `State`
  (2048 bytes) into its own buffer, calls the player's `save` with a 1024-byte
  buffer, and lists the track only for an answer of 1 to 1024. The copy is kept
  only when the lifecycle words' writing count (`+0x10f0`) was even before it and
  unchanged after, and the same player is still on the track (its method table
  in the track's object) after it. The declaring adapter (compiled with
  `OPXY_PLAYER_PROJECT_STATE`) adds one on entering and one on leaving each
  method that may change `State` (press, release, reset, all-notes-off, `+0x2c`
  and the step), all on the sequencer. The lifecycle build entry makes the count
  of the slot an SDK player last had on the track odd before stock's factory and
  sets it 2 past its even value after the kept copy and the project's bytes are
  restored, even if the factory wrote over it; it never goes back. After eight
  tries without such a copy, or at once when another player is on the track,
  the track keeps the bytes last saved or loaded for that player type there
  this project (an answer of 0 or one too large forgets them), or is left out
  when there are none.
- **Load.** The reader (inside stock's deserialize `8d599b10`) hands each
  entry of a version 1 section to the service, which stages it whole (track,
  ID, bytes) or not at all, with this build's type for the ID; the patterns'
  types are translated to this build's before the project is published
  ([project companions](#project-companions)), so builds find the entries. Only when the companion's binding matches the
  project does the service note the project buffer they were loaded for, with a
  hash of its instrument tracks' pattern counts and machine numbers as loaded.
- **Publication.** `sdk_life_project` (the lifecycle service's entry at
  `8d598aaa`), before removing every SDK player, passes the active project to
  the service: entries loaded for it (the same buffer, the same hash) become
  pending, all others are dropped, the last saved bytes too. A load stock
  refuses after deserialize (its validation `8d589024`) leaves the entries
  staged; the next project stock places in that buffer without a load does not
  match the hash. A later load starts by dropping them.
- **Build.** The lifecycle service's build entry, after any kept copy, passes
  each build to the service: a pending entry for that track goes to the first
  build on it, to the player's `load` on its zeroed `State` when the player's
  type is the one the ID named (else it is dropped); a stock player's build
  drops it too, as it does the last saved bytes of another type. `State` is
  zeroed before `load`, even after a kept copy of that type was restored. A `load`
  answering false leaves `State` zeroed; one answering true makes the bytes the
  track's last saved ones.
- **Memory.** Eight entries of 1024 bytes and their headers, a `State` copy and
  the 1024-byte output buffer, and the kept copy being read (1056 bytes): about
  12.3 KiB of the service's own data.
- **More room** (SDK 1.44, `projectStateBytes`). A build with a player declaring
  a room other than 1024 compiles the service alone with `OPXY_PLAYER_PROJECT_SIZES`
  (each such player's ID and room, `OPXY_PROJECT_BIG` above 1024; `tooling/native/services.py`
  `project_state_sizes`); its own buffers stay at 1024. A player declaring more compiles
  its own units with `OPXY_PLAYER_PROJECT_ROOM` and its adapter holds the service's
  buffers for it (`project_room_bytes(n)`: eight entries, the output, the kept copy
  being read and eight staged kept copies, each 44 bytes more), which its `PlayerSavedMore`
  (`Players.hpp`) gives the service. That player's `save` gets its room, its tracks are
  sized at it (87 bytes plus its room in base64), an entry or kept copy is staged only
  within its room, and its kept copies wait in its buffers, not the slot's pool. Every
  other player is given 1024 and read back to 1024. Without such a player the service's
  object is the one built before the option.
- **Extra state** (SDK 1.44, `stateExtraBytes`). The declaring player's adapter
  keeps nine banks of its bytes (one per instrument track, then the save's copy),
  which its `PlayerSavedMore` gives the service, and defines `opxy::player::state_extra`,
  which maps a `State` inside track t's 64 KiB slot (from `0x84efc7a8 + (t << 16)`) to
  bank t and any other address to the copy's bank. The service, compiled with
  `OPXY_PLAYER_PROJECT_EXTRAS` (each such player's ID and bytes), copies the track's
  bank into the copy's beside each copy of `State` it saves (`copy_state` and
  `kept_copy`, inside the same writing count check). A project load's `load` runs on
  the track's slot, so it fills the track's bank.
- **Sizing and the players' part.** `sdk_project_players_size` runs each track's
  save and answers the section with those bytes; the next write writes them (a
  track whose entry is being loaded saves then, reserved at its room). After the
  locks are sized, whole, the service measures every kept copy
  (`sdk_project_players_room`). When the section and the copies fit in the room
  the locks leave, they go in the companion; else `write_part` writes them all to
  `song@players.oxy` (the same envelope and binding, up to 256 KiB, `kPartLimit`) before
  the companion, which then holds `open-xy.parts` with the part's size and CRC-32
  (`kPartsBytes`, 134, and 64 more: `kPartsRoom`, taken off the locks' budget). The part counts as
  written only when its measured size is what the writers wrote and no kept copy
  was left out; else (or when `song@players.xy` exists) the companion keeps what
  fits whole and says `"players": "unwritten"` if anything was left out.
  `sdk_project_players_write` answers its bytes, or `0xffffffff` when a kept copy
  changed since measuring no longer fits: `sdk_project_save` then writes the
  companion again (`write_companion`'s answer), with the players in the part, or,
  the part unwritten, saying `"unwritten"`; three writes at most. A save that
  leaves players unsaved, or whose project (`song@players.xy`, with players) replaced
  another project's part that still binds it, sets a notice (cleared as each save starts) that `sdk_project_notice_frame` (Players.cpp's
  GUI frame) shows with stock's popup (`0x8d549168`, two seconds) once stock's
  own (`0x8d5492b0`) has gone, or after 300 frames. The reader measures the part and
  reads it only when both match and its binding does; else its players stage nothing.
- **Kept copies of other players.** The service measures the `kept` object and
  writes exactly that; `sdk_companion_reserved` includes it, so `open-xy.control`
  leaves room too. The base budget is 64 KiB plus 80 KiB reserved for extra LFO patterns and their locks. Each copy is a non-current declaring type's kept area (its
  `save` on a copy taken with the slot's writing count even and unchanged, as
  above) and its kept words; at most 1505 bytes each (a 15-character ID, 1024
  bytes and the words), plus 23 to 25 per track and 26 for the close. While a
  companion is read, valid copies are staged in the track's slot past the kept
  copies (`+0xec60` to the slot's end, 5024 bytes: a 44-byte header and the
  bytes, 4-aligned, each); one that does not fit is dropped, and an ID given
  twice in a track keeps its last value. Publication makes
  them pending only for the project they were loaded for, and
  `sdk_life_project`, after forgetting every copy, installs them
  (`sdk_project_players_install`): each copy's area is zeroed, its input set as
  a build sets it, the player's `load` given the bytes (false leaves the area
  zeroed), and the words stored as the menu keeps them.

### Players: Shift buttons

The Shift buttons (SDK 1.39, `shiftButtons`) add no hook site. Stock's queued
key dispatch (the call to `8c0b5d58` at `8c0b6184`, the extensions' key site
above) becomes a site the extensions and the `player_buttons` service share:
its record's service is `control_keys`, whose users are an extension, a
track-control machine declaring `inputNotes` (which links the extensions) and a
player declaring `shiftButtons`, and its `symbols` enter
`sdk_buttons_key_queue` (`PlayerButtons.cpp`) whenever the build links that
service, else `sdk_extensions_key_queue` as before. Without either, the site is
not patched. Both entries return the queue address the span's following load
gave (`0x08023c78`). The buttons' entry takes an event for minus (53) or plus
(54) when it is a press while Shift is held (`8d51f184`), key input is enabled
(the byte at `08023c48`, which `8c0b5d58` itself tests first), the GUI's screen
(`8400b9d0`, the mode switcher's current mode) is 8, the mode of the player
page's controller (the seq manager, vtable `8400d320`, whose constructor
`8c0af664` passes 8 to the controller base `8c086794`; stock's global key
handler sets mode 8 for key 0x16), so a menu or overlay pushed over the page,
which sets its own mode, keeps its keys (the extensions' router refuses chords
on mode 8, so they never defer on this page), the last GUI
frame's selected page is Maestro's (46, published by the compositor's
substitute in `Players.cpp`, `player_page_selected`) and the selected track's
player (`8d4d6f14`, its type `8d57efb8`, its object in the player table) is an
owned type whose record sets that button's bit (`Player::shift_buttons`, a byte
in what was padding after `clicks`, so a record without buttons has the same
bytes). It adds one to the button's byte in the player's input (`+0x1044`,
`PlayerInput::shift_presses`, which `sdk_player_build` zeroes) and keeps that
button's repeats and release from stock until the release; it tracks each
button's press so a press it passed on keeps its repeats and release on the
same path. A taken press whose release never reaches this site (one dispatched
through the other caller below, or a flushed queue) leaves its route taken: the
next event of that button, pressed or not, is then neither counted nor given to
stock, and its release resets the route. Every other event goes to `sdk_extensions_key` (the extensions'
router, which forwards to `8c0b5d58` itself, except a press a withholding claim
keeps and its release: [Withheld keys](#extension-events)) in a build with extensions, and to
`8c0b5d58` in one without: there the link resolves `sdk_extensions_key` to
`kit_absent` (`tooling/native/services.py` `service_fallbacks`), which the entry
recognises by address.

In `8c0b5d58` a press with Shift held goes to the top controller's shifted key
handler (`8c0b5b80`: its method `+0x10`, else the global shifted handler
`8c092304`), then to the held-key list (`8d5b8100`); a release leaves the list
(`8d5b8030`) and goes to `8c0b5bbc`. A taken press and its release skip all of
these together. What the player page's controller does with Shift + 53 or 54
was not traced. `8c0b5d58` has one other caller, `8c0b6394`, which the hook does
not see; minus and plus reaching stock that way is not excluded by this reading
(the extensions' chords make the same assumption). With an extension's chord
modifier held (Record, or Metronome with a checkpoint), a taken Shift + button
never reaches the router, so the router replays the modifier's press to stock
as a tap at its release rather than at once.

The declaring player's own units compile with `OPXY_PLAYER_BUTTONS`: its
`player_controls` calls (the adapter's `OPXY_PLAYER_CONTROLS`) reach
`controls_with_presses` (`Players.hpp`), which has `Players.cpp`
(`player_base_controls`, a copy of `player_controls`' result) or, with
`trackInstrument`, the track instrument (`sdk_instrument_controls_into`) write
the controls before the new member into its own `Controls`, then appends the
four bytes from the input. `player_controls` itself, which every other player
calls, is unchanged. The
service finds the selected track's player with `Players.cpp`'s lookup
(`player_owned`). With `controlUpdates` the drain also compares and copies
those bytes (`PlayerLife::shift_presses`, `+0x10ec`). `Players.cpp` now zeroes
the four bytes when it builds a player and exports the published page; every
player's own unit without the declaration compiles to the same object as before.

### Players: note source

The note source (SDK 1.46, `noteSource`) is the `player_source` service
(`player_source_hooks.s`), linked only with a declaring player or in a
[loader base](loadable.md#note-players); its one hook, and so the call it
replaces, is stock in any other build.

Stock hands a track's player a note in one place: note start (`8d595738`,
`LINK 0x4c`; arguments controller, track, note, `a3`, `a4`, velocity, `a6`,
then on the stack source, low, high, flags and event), whose call
`CALL 8d57ede0` at `8d595b6e` reaches the track's player's note-on (vtable
`+0x14`, `(object, note, 0, flag, velocity)`, `flag` = source == 1). It makes
the call only for a note whose flags carry bit 1. `8d57ede0` has no other
caller and no other code calls a player's `+0x14`. The callers that set that
bit, read from stock:

| Note | Caller | source | event |
| --- | --- | --- | --- |
| A step of the track's pattern | the sequencer, `8d5abc86` → `8d593980` | 0 | null |
| A key of the OP-XY's keyboard | the key path `8d594278` (its call at `8d594376`), from `8c092188`, `8c0b2e4c` and `8c0a5d8c`, each passing a null event | 1 | null |
| A MIDI-in note-on | `8d579cf8` → `8d58ec3a` (status `0x90`) → `8d58e4a4`, through `8c092188` on the selected track or straight to `8d594278` | 1 | the MIDI message + 4 |
| A held key replayed | `8d594cfc` (octave change), `8d594e84` (track switch) | the key's stored source | null |

Previews, stock machines' own notes and the SDK's track-control notes pass flags
without bit 1 and never reach a player. A key an aux page plays on another track
(`play_keys_on`) gets the bits stock's key path sets for that track, less bit 0: bit 1
while its player is on (`8d57f29c`) and bit 3 for a player with its own routing (`8d57f260`). Note start never writes its source
(`[FP + 0x24]`) or event (`[FP + 0x34]`) slots, and `8d595d00`'s re-dispatch
passes both through. So the service's stub, entered by the hooked call in note
start's frame, writes `sdk_player_note_source` (one byte): source 0 is
`SequencedNote`, source 1 with a null event `KeyboardNote`, with an event
`MidiNote`, anything else `OtherNote`. It then jumps to `8d57ede0` with every
register and stack argument as stock set them (it uses only `P0`, `P1`, `R3` and
`CC`, which the call may clobber), and the declaring player's `press` reads the
byte into its `Controls` (`player_object.cpp.in`). All of this runs before any
engine-specific code, so it is the same on every track's instrument.

### Players: tone pitch

The tone pitch (SDK 1.46, `tonePitch`) is two services, with decisions in
`TonePitch.hpp`. The GUI side, `tone_pitch` (`TonePitch.cpp`,
`tone_pitch_hooks.s`, the hook at `8d57d6c8`), links only with a declaring
player or in a [loader base](loadable.md#note-players). The audio side,
`tone_voices` (`ToneVoices.cpp`, `tone_voices_hooks.s`, the other seven hooks),
links with them. All eight hooks are stock in any other build. A drum kit
declaring `tonePitch` uses the `kit_tone` service, which links nothing: its
`sdk_tone_voice_offset` resolves to `ToneVoices.cpp`'s with a declaring player in
the selection or in a loader base, and to `kit_absent`
(answers 0) otherwise (`native.service_fallbacks`).

GUI. A declaring player's plans are stored as every player's (`Players.cpp`), then
`tone_play` and `tone_update` put each new tone's offset in its chord record's
first spare byte (`PlayerTone::unused[0]`, record tone + 6); `player_append`
already zeroes both spare bytes of each tone it adds. Stock never reads them:
Maestro's tone start (`8d57d5e8`) reads a tone's delay, pitch and velocity, its
release (`8d57d6d0`) the delay and pitch, and the step itself (`8d57d8cc`), when
it compacts the records, moves whole 72-byte records, so the byte moves with its tone.
Stock Maestro's own add (`8d57d56a`) writes the spare bytes with whatever is on
its stack, so they are read only while a declaring player's step runs: its
adapter calls stock's step through `tone_step`, which sets `sdk_tone_stepping`
around it. Maestro's tone start calls note start at `8d57d6c8` (`CALL 8d595738`)
with `P5` the tone's pitch byte (`P5 = record + 4`, `+ 8` a tone; the pitch it
passes is `B[P5]`); the service's hook there passes any other call straight to
note start, and for a tone whose spare byte is not 0 jumps to `sdk_tone_start`,
which sends the audio processor a message of kind `0x9a` (track, offset) through
stock's note-message channel (`11a00ec0` on endpoint `841460b4`, as stock's
note-on `0x98` is sent from inside note start), calls note start with the same
arguments, then sends `0x9a` (track, 0). A note start that sends no note-on
(a muted track, a full note list) leaves nothing behind.

Audio. Stock's message receiver (`8d5b1260`) reads the kind at message + 2 and
dispatches kinds `0x98..0xc9` through the table at `840ab380`; kind `0x9a`'s
entry, like every kind stock does not handle, is its exit `8d5b1298`
(`R0 = 0 || P5 = [SP + 0x18]`, then `UNLINK; RTS`), which no stock sender
reaches with `0x9a`. The service's hook replaces that bundle with a jump to
`sdk_tone_receive_hook`, which for kind `0x9a` stores the offset as the track's
pending one (`sdk_tone_receive`) and answers 1, and for any other kind answers 0
as stock does, then repeats the exit. The voice manager's note-on call
`CALL 8d51ddc4` at `8d50e954` (in `8d50e81c`, kind `0x98`'s handler, tracks 0..7)
enters `sdk_tone_note_on`, which records the track's pending offset for the
note's key (8 × 128 signed bytes), clears the pending one (so a lost end message
moves one note at most) and calls `8d51ddc4` with its arguments. That handler
returns early for engine `0x1d` before the call, and `8d51ddc4`'s other caller,
`8d51e33c` (a mono voice returning to a key still held), passes no message:
there the key keeps the offset its own note-on recorded.

Messages are sent only when stock's queue sends kind `0x9a` as it sends any
other kind, in order: the queue object the channel names (its word at
`+ 0x3f4f8`, the intercore queue `84185824`, vtable `0803f134`) with the bits of
`0x9a` and of stock's note-on `0x98` clear in its per-kind bitmap at `+ 0x38`, which stock's enqueue (`11a00838`)
tests to send a kind by another path. The telemetry service tests the same for
its own kind. Otherwise the tone starts unmoved. A
voice's pitch (`8d51aa70`, the voice's key at wrapper `+0x50`) computes the target
phase increment for every kind of instrument (from the key and transpose for a
synth or sampler voice, from the tune table `840ad1b8` for Drumline, from the
sample rate, region tuning and transpose for the drum sampler and SDK kits)
and hands it to `8d51a6d2(wrapper + 0x74, track, flag, increment, glide, x)` by
its three calls at `8d51abf6`, `8d51ac7e` and `8d51acf4`, its only callers. Each
enters `sdk_tone_target`, which scales the increment by 2^(offset/12) for the
key being computed, held at `0x7fffffff`, and calls `8d51a6d2`. `8d51aa70` has
two callers: a voice's start (`CALL` at `8d51aed6` in `8d51adf8`, with
`R1 = B[voice + 0x50]`, the key it holds) and a legato retune (`CALL` at
`8d51adf2` in `8d51ad04`, with `R1` the new key, which the voice takes only
after, at `8d51adae`). Both calls enter `sdk_tone_pitch`, which notes the key
argument and the voice for `sdk_tone_target` and calls `8d51aa70`. Its third
caller, stock's normal voice renderer in L1 (an absolute `CALL` at `11a09f1e`,
with `R1 = B[voice + 0x50]` and `R2 = 1`, for each sounding voice of a track
whose pitch stock asks to recompute, `8d5be958`), is not hooked. A voice's
offset is fixed where it is computed for a key: the service keeps it per voice,
by the wrapper's number (its byte 0, 0..26, stored by the wrapper constructor
`8d51c546`), with the key, the track and the pitch state's address, and the
renderer's recompute, or any computation for a voice other than the noted one,
reads that entry while the voice holds the same key on the same track
(`B[wrapper + 0x50]`, its pitch state's address − 0x24), else its key's latest
offset. (A voice start whose engine factory returns 0 returns before computing
the pitch, leaving the voice's entry as it was; the key and track checks keep it
from applying to the new note.) The renderers read the result: the synth
renderer and SDK synths and sample engines through the per-voice increments
(`11902c00`), the drum renderer (`8d51b274`) through the increment's top half
(`8d51b440`), from which SDK kits get `pitch` (`drum_voice.cpp.in`).

A drum kit declaring `tonePitch` reads, beside a declaring player (otherwise its
call resolves to `kit_absent`, 0), its voice's
entry through `sdk_tone_voice_offset(owner)`: `owner` is the SDK drum adapter's
stock voice index plus one (`drum_voice.cpp.in`), and that index is the
wrapper's number, which the voice start (`8d51adf8`) passes to the engine
factory (`8d506e92`) from the wrapper's byte 0 before it computes the pitch. An
entry the service never wrote, or an owner past the table, reads 0.

Not established: whether a note start on another GUI task (a key or MIDI in)
can run between a tone's offset message and its note start, which would hand
that note the offset; and what stock's queue does when full, now that a tone
with an offset adds two messages to its note-on.

Kind `0x9a` and the exit's bytes, the receiver's table entries, the tone
start's `P5` and its pitch read, note start's frame and its player call, and the
bytes of every hooked call are checked against the authenticated stock image by
`tests/test_player_source_pitch.py`. Not traced: whether every Drumline engine's
synthesis follows the rate `8d51a6d2` sets.

## Effect pages and shift rows

A paged effect's press, on a send page, moves every position to its next
slot, through the same press handler as a synth's (`sdk_synth_press`).

A shift row is up to four enum controls packed into one word of the send
track, word 36 of its 58: index × bucket + bucket / 2, the first control most
significant, a bucket being `0x7fffffff / combinations`
([`ShiftRow.hpp`](../sdk/platform/opxy-1.2.1/synth/ShiftRow.hpp)). Word 36 is 0
on all 16 tracks in every project examined, no stock page edits it (the aux
controller edits words 0..3, 8..15, 16..19 and 24..27; the instrument
controller's Shift + M2 row is 32..35), and no stock code reads it: no GUI
reference to its pattern offset (`+0x38f4`) and no audio-side load near the
per-track table at `84eab39c`. Words 29..33 hold stock defaults on aux tracks
and 46 has GUI readers. The audio side's loads at word 37's offset are of other
records, not a track's ([step-lock handles](#step-lock-handles)). That is a static reading, which can't
see an access computed at run time. Stock's reload and its copy of a send track
have not been checked on the device for this word.

With Shift held, the send page's turn hook (`8c08fade`) steps the turned
control's choice by the event's sign and stores the word through stock's set
(`8d5acf28`), which saves it with the pattern and sends it to the audio side
(message 0xa1). The title and value hooks (`8d53b642`, `8d53b636`) name the
row's controls and their choices while Shift is held, and on a stock-drawn page
the value hook's stand-in vector puts the same choices in the bars. The effect's adapter
keeps its slot from `init(object, slot)`, reads word 36 of track 14 or 15
from `84eab39c + slot × 0xe8`, and passes the DSP its eight words and each
control's choice as a ninth to twelfth.

**Send meters.** Stock's FX page (`8d53b676`) moves its two meter
lines by the GUI's level table at `080376e4`, a word per meter that the setter
at `8d4d666a` writes and flags. Entry 26 + send is the send's input and
28 + send its return (send A 0, B 1); the page converts each word as a signed
Q31 value and moves its `vu_in` and `vu_out` lines by `trunc(70 × word / 2^31)`
px, down when positive and up when negative. The SDK reads the same two words on request from the GUI processor.

## A synth's Shift row

A synth's Shift row ([API](machines/synth.md#a-synths-shift-row)) adds one firmware edit
of its own, for paging with Shift held (below): the turn, title and caption
hooks of [alternate controls](#alternate-controls) act on it, its values travel
in two words of the instrument track, and its presets and step locks use the
hooks of the `drums` and `drum_locks` services, which a build links for such a
synth (profile user `synthShift`), as a drum kit's keys and a `padMix` kit's
Shift fields do.

**Storage.** Entries 0..3 live in word 36 of the track's 58, entries 4..7 in
word 37: four 7-bit fields each, the first entry lowest, and `0x40000000` as a
mark ([`SynthShift.hpp`](../sdk/platform/opxy-1.2.1/synth/SynthShift.hpp)). On a
synth track no stock code uses either word: no accessor call passes index 36
or 37, no load reads `+0x90` or `+0x94` of a track record, a GUI block or a
pattern's stored words, no page, modulation or LFO target reaches them, and the
one reader of words 32..39 (`8d4d7458`) uses only 32..35
([kit Shift fields](#step-locks-of-a-kits-shift-fields), [step-lock
handles](#step-lock-handles)). A pattern stores all 58 words at `+0x3864`, and
the project saves and loads them, as it does word 36 of a send track's
[shift row](#effect-pages-and-shift-rows). The SDK's other users of the two
words stay apart: the effect shift row is on send tracks 14 and 15, and a
`padMix` kit's lock handles and neutral stored words (load `8d588ec8`,
`sdk_send_refresh`, scramble) touch only patterns and tracks whose machine is
such a kit, whose handles never carry the mark (at most 2,457, in a word's top
half).

**Presets.** Stock's preset reader clears the whole 58-word block of its
preset object (`memset` of `0xe8` bytes from `+0x30`, `8d4e4130`) before it
fills the words its keys name, and no key names 36 or 37, so the words
themselves never reach a preset. A preset keeps the row as it keeps a drum
kit's key instead ([synthesis drum transport](#synthesis-drum-transport)): in
the pattern's first pad record (`+0x394c`, key 53), its model byte marked type
7 and its four parameter words holding the eight fields, 15 bits each, as
`drum_pack` packs a key's eight controls with model 0. The writer exports a
pattern's 24 pad records as regions only for a sampler or a Drumline-classified
machine: its switch at `8d4e6a7e` (`CC = R0 == 3`, else `8d4e74b0`) and, for 4,
its region loop's empty-filename test (`8d4e6aa8`), the `model`/`params`/`random`
export (`8d4e6bd0`) and the gain (`8d4e6e08`). The `drums` service's stubs at
those sites, and at import's region parse (`8d4e36a8`), now ask
`sdk_preset_alias`, which answers 4 for an owned kit and for a synth with a
Shift row. At `8d4e74b0`, where `P1` is the pattern's track object and `R0` its
machine, `sdk_synth_shift_export` first packs the stored words 36 and 37 into
that record, so the writer exports the row as region `params` (each word's top
half). Import's neutral track offsets (`8d4e39c0`, which set a Drumline track's
words 0..7 to `0x40000000`) still alias kits only, so the eight controls load as
any synth's. After stock's import (its three callers, `sdk_drum_preset_load`),
`sdk_synth_shift_import` reads the first record back: marked, its fields go to
the stored words 36 and 37 and live through `8d5acea8`; unmarked (a preset
saved before SDK 1.13, on stock, or by a firmware without the machine, whose
import took the default kit's entry, never type 7), the words stay as import
cleared them and play the defaults. A preset with these regions loaded on a
firmware without the hooks loads its eight controls as before and ignores the
regions, which import parses only for Drumline. The synth's pad records serve
nothing else. Not yet checked on the device: a save and load of such a preset.

**Editing.** With Shift held on an owned synth's engine page, the instrument
controller passes its turn to `sdk_synth_turn` (`8c0b15aa`) with index 4..7.
For a synth with a Shift row the SDK maps the position to the entry under the
page the encoders are on (the second once a press has moved any position to
its alternate), steps its field by the event's detents (word 1, times its
speed, word 2, plus one, at most four, for an amount), writes the word to the
selected pattern's stored words (`8d587708(track) + 0x3864`) and live through
`8d5acea8`, which publishes it to the audio side when it changed. It does not
call stock's set (`8d5acf28`), which while recording would record the value as
a lock, and a lock keeps only a word's top 16 bits. The sequencer copies
stored words into the live ones at each step note (`8d5accf8`), so the stored
word is the one that plays.

**Step locks.** With a step held (`8d5b7e34`) a turn locks the entry at that
step through the [step-lock handles](#step-lock-handles), whose client a synth
with a Shift row now is (`pattern_client`, `DrumLocks.cpp`): the step's handle,
a stock lock on word 37, and in the SDK pool its step-wide entry, field = the
entry, value = the field. Turned back to the track's own field, it is unlocked.
Stock's lock pass writes the handle into live word 37 (`handle << 16`, through
`8d5acea8`); the step hook `sdk_lock_step` (`8d5939aa`), which runs after the
pass and before the note starts, then calls the client's `step_applied`, which
for such a synth writes live words 36 and 37 as the step plays the row (each
locked field the lock's, the others the stored ones) through `8d5acea8`, or the
stored row when the step has no handle (undoing any slide of word 37), so both
reach the audio side before the note-on. The next step note's copy of the
stored words (`8d5accf8`) restores the track's own row. Stored word 37 holds
the row, not 0 as on a kit, which the hook's gate test (`now == stored`) needs
only to differ from `handle << 16`, and does: a stored row has bit 30 set, a
handle (at most 2,457) never. The audio adapter reads a word without the mark
that isn't 0 as that handle, between the two writes, and keeps playing the row
it last read until the step's row arrives. With slide on, the hook rewrites
both words at every step note, so the row's locks don't slide; whether stock
also moves word 37 between step notes while sliding toward a step with a handle
has not been traced, and such a word would play wrong values for entries 4..7
until the next note. Whether a project saved after only a Shift-row edit is written as
modified has not been checked on the device.

**Showing.** The engine-page title hook (`8d5466f6`, `sdk_synth_title`) names
the entry for each position while Shift is held, and the screen's value text
(`sdk_synth_value`) captions it through the machine's formatter as slot
8 + entry; the display reads the row through `opxy_synth_shift`.

**Paging with Shift held.** An encoder click released while Shift is held never
reaches the press hook (`8c0b5b72`, `sdk_synth_press`): stock's key layer sends
it to the top controller's shifted key handler (`8c0b5c90` -> `8c0b5b80`, which
calls vtable `+16`; the instrument controller's vtable `8400dff8` holds
`8c0b28a8` there). That handler reads the selected track (`B[840a0534]`) into
`R4`, and its jump table at `8400e324` (code - 2) sends codes 10..13 to
`8c0b2a56`, which calls stock's Shift-press action
`8c0b270e(track, code, controller + 12)` at `8c0b2a5e` and leaves through
`R1 = 0; JUMP.S 8c0b28f6`, eight bytes no stock branch enters. The action
toggles its last Shift press in the controller's word `+12`, asks the track's
engine (`8c0b2730`, the `samples` service's hook, where a `padMix` kit switches
its row) and acts only for the samplers and Drumline: for a synth it does
nothing. The `synth_shift` service, which a build links only for a synth with a
Shift row (profile user `synthShift`), replaces those eight bytes with an
absolute call of `sdk_synth_shift_press_hook` (`synth_shift_hooks.s`). The stub
passes `R0`..`R2` to `sdk_synth_shift_press`, which makes stock's call first and
then, on the selected track's engine page of a synth with a Shift row (the
instrument controller on top, page word `080238bc` 0), switches the synth's
pages as an unshifted press does. The stub then sets `R1 = 0` and jumps to
`8c0b28f6` through `P0`, which that path reads only after a call. The title,
caption and `opxy_synth_shift` all follow the page the press moved to. Every
other press, track, page and machine gets stock's action alone, and a build
without such a synth leaves the site stock.

**Audio.** Stock's normal renderer gets the voice's track record,
`8d518d94(0x84eab39c, B[voice + 0x55])`, into R4 (`11a0933e`), keeps it there
and calls the machine object's render (method table `+8`, `11a0966a`) with
`R2 = R4` (`11a09652`): the render's parameter pointer is the track's audio
record of 58 words, of which the machine receives the first eight. For a synth
with a Shift row the generated adapter also reads words 36 and 37 there,
decodes them with constant tables (no division) and passes the machine sixteen
words. In a profiling build's control sweep the eight controls come from the
sweep and the row still from the track.

## Master-processor capability

The conditional `master_filter` service redirects these stock 1.2.1 sites (the
B3 parameter receiver call through the shared `parameter_receive` record).
Eight-byte entry branches replay their exact original prologues in adapter
trampolines before resuming stock. Four-byte call sites remain relative; the
master audio call retains its eight-byte absolute footprint. The existing
project save/deserialize hooks are shared, not replaced or duplicated.

| Site | Purpose | Original bytes |
| --- | --- | --- |
| `8c093a70` | MIX ordinary buttons entry | `00e80000eb052132` |
| `8c09392c` | MIX Shift buttons entry | `093200e803006160` |
| `8c093888` | MIX encoder entry | `4360990900e80300` |
| `8d537d04` | EQ frame entry | `00e82400e305666f` |
| `8d511b80` | Master stereo EQ processing call | `00dea011102c0000` |
| `8d5b145e` | B3 parameter receiver call (shared with the [device identity](#device-identity)) | `fae397eb` |
| `8d598a3c` | Active project publication getter call | `ffe3ea5b` |
| `8d588114` | New-project preparation entry | `00e80c15e305666f` |

MIX page is word `+0x88`, with EQ at index 1; M2 key 7 takes the shifted
vtable method while Shift is held. Keys 10–13 are encoder clicks. Stock
continuous stepping is `8d4d6cc8`; an actual edit uses dirty marker `8d585ee8`.
B3 virtual IDs 128–137, and in a build with the [device identity](#device-identity)
138–145, are consumed before stock's unbounded parameter setter
`8d50eb8c`, including malformed values. A tape machine's IDs 161–222 are its own in a loader base, and
never reach that setter: until its audio part is there, `TapeHost.cpp` keeps them, in order.
Of the numbers nothing takes, only stock's own 0–3 go on to the setter. ID 128 begins a parameter transaction:
selection in bits 0–4 (0 is EQ, 1–16 the extension's row plus one), count in bits
5–8, explicit audio reset in bit 9, and a 21-bit sequence in bits 10–30.
IDs 129–136 stage full nonnegative Q31 slot values. ID 137 commits the sequence
only if every declared slot has arrived. Incomplete/mismatched transactions leave
the previous audio snapshot intact; no virtual ID reaches a stock array index. Audio state is private to the audio
role; processing is 64 stereo Q31 samples at 44.1 kHz. A committed reset request
advances an audio epoch so a later parameter update cannot erase it. Audio block
boundaries implement the reset/fade policy in the [processor contract](extensions/master-filter.md#parameters-and-audio).

Project publication calls getter `8d584210` after activation. Companion
state is associated with the deserialized project buffer and consumed once
when that buffer is published; new-project preparation clears pending state.
The existing deserialize call at `8d58913e` still performs machine remapping
before stock validation.

For standalone panels, constructor `8d520844` with ID zero explicitly avoids
stock screen registration. Per-document loader `8d520ce0` loads that document
before binding; EQ slot 33 is never overwritten. Path commands remain fixed
32-byte records (type at +24); the shared retained renderer checks exact command counts
and types and caches geometry/palette references. Author frames use the normal
positive-scale hide transform for degenerate geometry. All this runs on the GUI role.

## Device identity

The `device_identity` service gives machines declaring `"deviceIdentity": 1` (or a
device seed), and every machine a [loader base](loadable.md#a-machines-part) loads from its file, the
[device identity](api.md#device-identity) (`DeviceIdentity.cpp`,
`device_identity_hooks.s`). Each processor keeps its own copy, which never
changes once marked known; `opxy_device_identity` copies it out.

| Site | Purpose | Original bytes |
| --- | --- | --- |
| `8c0b73a8` | The main loop's call of `8d57c0f8` (no arguments), every pass, whatever the screen | `00de578df8c00000` |
| `8d5b145e` | B3 parameter receiver call (the `parameter_receive` record, shared with the [master processor](#master-processor-capability)) | `fae397eb` |

The main-loop handler makes stock's call, then saves every register, runs the
service and restores them, so the loop continues as after stock's call. The
service does nothing on the audio processor (role byte `86c05ca4` zero). On the
GUI processor, until it has the identity, it looks every 100 ms (stock's
microsecond clock `8d5be3a0`), 600 times at most (a minute or more, as the loop passes): the boot information's word at `08010e68` must
hold an address in the 1000 bytes from `0x84000`, the 18 bytes at `08010e52`
are the identity, and the word must be unchanged after they are read. It then
sends the identity at most once a second, 32 times, and after that does nothing more
than check that it is done. Each time is eight B3 global parameter messages
(`8d4dc84c(id, value)`, a five-byte payload: the ID byte and the value's four
bytes): ID 138 with a 24-bit sequence number, IDs 139–144 with the bytes three
to a word, little-endian (byte `i` is byte `i % 3` of word `i / 3`), and ID 145
with the low 24 bits of FNV-1a, 32-bit, over the sequence's three bytes and the
18 identity bytes, little-endian. Every value is below 2^24, so none is
negative. Stock's own B3 messages carry its master EQ's parameters, IDs 0–3
(the callers of `8d4dc84c` at `8c09361e`, `8c0936ba`, `8c093c50`, `8d58ea0e`
and `8d598a6e`); the master processor's carry 128–137.

The audio processor's receiver consumes IDs 138–145 before stock's unbounded
setter `8d50eb8c`, whatever their values, and passes every other ID on
unchanged: to the master processor's receiver, or, in a build without it, where
that symbol resolves to `kit_absent`, to stock's setter as the call did. A begin
starts a message and the six words follow it; a value of 2^24 or more ends it.
The commit sets the identity only if all six words arrived since the begin and
the check matches. The first such message sets it and later ones change
nothing. The check guards against a lost or mixed-up message, not against a
forged one. The GUI processor ignores these IDs and does not pass them to
stock's setter either. Neither path has a computed stack bound, as the master
processor's audio entry does: the GUI handler adds its saved registers and the
service's few words to the main loop's stack, the receiver one small frame in
front of the master processor's. Nothing else in the GUI's or
the audio processor's traffic changes, and a build without the service sends
none of them.

## Boot ROM float routines

ROM float ([`romFloat`](api.md#rom-float), SDK 1.34) calls routines of the
processor's boot ROM, not of stock's OS: the vendor's utility ROM at
`0x04000000`, the same whatever the OP-XY's firmware. The profile's
`boot_rom` record names each routine the SDK uses, its address, the vendor's
name for it and the stack it takes. Every build checks the record
([`rom_float.py`](../tooling/rom_float.py) `check_profile`); a build with a
declaring machine, and every [loader base](loadable.md#a-machines-part), links the
addresses from it natively, and a browser kit whose collection has one, or with a
loader base, carries them for every selection (a selection that uses neither
links the same bytes as without them).

| Helper or function | ROM address | Vendor routine |
| --- | --- | --- |
| `__addsf3`, `__subsf3` | `040218e2`, `040218e0` | `___float32_add`, `___float32_sub` |
| `__mulsf3`, `__divsf3` | `04021ac0`, `040219e4` | `___float32_mul`, `___float32_div` |
| `__floatsisf`, `__floatunsisf` | `04021854`, `040218a0` | `___int32_to_float32`, `___unsigned_int32_to_float32` |
| `__fixsfsi`, `__fixunssfsi` | `04020fd8`, `0402101c` | `___float32_to_int32_round_to_zero`, `___float32_to_unsigned_int32` |
| `sqrtf`, `sinf`, `logf` | `0401d7e0`, `0401cfb8`, `0401a76c` | `__sqrtf`, `__sinf`, `__logf` |
| `log10f` | `0401a450` | `__log10f` |

**Which chip.** The ROM is the ADSP-BF70x family's utility ROM. Its map is
the vendor's, published with CrossCore Embedded Studio 2.12.1 for silicon
revisions 1.0 and 1.1 (`Blackfin/lib/bf707_rev_1.0` and `bf707_rev_1.1`,
`ADSP-BF707-ROM_LIBCC.h` and `ADSP-BF707-ROM_LIBDSP.h`), and every BF70x part's
linker file uses that one map. Both revisions give each routine the same
address, and the vendor's images of the two ROMs
(`ADSP-BF707-UTILITY-ROM-RTL-V10.dxe` and `-V11.dxe`) are byte-identical, so
the routines are the same on either revision. The addresses were confirmed
three ways: they are the published map's, the images hold each routine there,
and the SDK's own entries, built with the pinned compiler, ran every routine in
the vendor's BF707 functional simulator (results and cycles in
[ROM float](api.md#rom-float)). Neither the build nor the device checks the
silicon revision: the record assumes revision 1.0 or 1.1, which has not been
confirmed on a device, and a future revision with another ROM would need a new
record.

**Linking.** Every object a declaring machine compiles (its units and the
adapters the SDK generates for it, not its native routines) keeps the compiler's names for the
helpers (`___addsf3`) and the functions (`_sinf`) until the build renames each
undefined reference in them to an entry of
[`rom_float.s`](../sdk/platform/blackfin/rom_float.s) (`opxy_rom_addsf3`,
`opxy_rom_sinf`): the symbol string table is copied to the end of the file
with the new names, its section header's offset and size and those symbols'
name offsets change, and the code, data and relocations keep their bytes. The module
is too far from the ROM for a relative call, so each entry loads the routine's
address (`opxy_boot_rom_<name>`, from the record) into P1 and jumps, adding no
frame of its own: the routine returns straight to the machine and may use the
caller's 12-byte argument area, as any GNU callee may. An object that defines one of these
names itself is refused. Other machines' objects are not touched, their float
operations link libgcc's members as before, and a build without a declaring
machine, other than a loader base, links neither the unit nor any reference to the
addresses. A machine in its own file imports the entries from the base
([interface](loadable.md#a-machines-part)), so no file holds a ROM address.

**Calling convention.** Each routine takes its operands in R0 and R1 and
returns R0, as the GNU helpers do. In the simulator, over 2000 to 3400 operands
of each routine, every edge case among them, called as GNU code calls it with every
callee-saved register, FP and the I, M and B registers set to known words and
the L registers 0, no routine changed any of them, SP, or the
caller's 12-byte argument area except `sinf`, `logf` and `log10f`, which may
write it (as a GNU callee may), and none left an L register nonzero. The
registers a GNU call may change (R0 to R3, P0 to P2, A0, A1, ASTAT and the loop
registers) were not checked and may change.

**Memory.** Read from the vendor's images, the routines and the ROM routines
they call store only to their own stack frames, read only their arguments and
constants in the ROM, and jump nowhere computed, so they keep no state between
calls: two callers may use them at the same time, on either processor that
maps the ROM. Stock's
instruction and data page tables map the ROM (two 256 KB pages at
`0x04000000`, read-only), so a call needs no page-table change. This was read
from the start-up code in stock's OS image, not established for each
processor separately. The routines have run on a device in a test image in
which many machines declared the key, through a benchmark of every machine and a
listening run, with no faults; their edge-case results
([ROM float](api.md#rom-float)) were measured only in the simulator.

**Stack.** The audio stack bound counts an entry as its routine's
`stack_bytes` and follows nothing further from it. That is the deepest stack
the simulator saw the routine write over those operands, and it equals, for
every routine, the sum of the stack reservations (pushes, `LINK` and SP
adjustments) along the deepest path of its call tree in the vendor's code.

## Audio and sequencer units

The audio adapter supplies 64 frames per block at 44,100 frames per second.
A send slot can reserve up to 524,288 bytes. The delay selector divides its
travel into eight equal parts. In sixteenths of a quarter note these last
2, 3, 4, 6, 8, 12, 16 and 32 units, from a thirty-second to a half note.
See the [effect buffer and timing contract](machines/effect.md).

The tempo word counts tenths of a BPM. Zero means unavailable. Transport
positions use 96 ticks per quarter while playing. The player scheduler
appears to use 1,920 sequencer ticks per quarter and advance a player once
every eight ticks, giving 240 player steps per quarter. These last two
rates are inferred from code and still need hardware timing.
See the [player clock](machines/player.md).
