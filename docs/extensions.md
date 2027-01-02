# Firmware extensions

Use `<opxy/extension/Extension.hpp>` and [symbolic hook points](architecture.md).
Treat extension contracts separately from the machine version range. Check
the hook and firmware profile when updating an extension. See the
[prototype workflow](#local-platform-extensions) for unmerged SDK changes.

Extensions change how the OP-XY itself behaves: recording, controls, the
sequencer. Extensions observe firmware events and act through stock. Dedicated
audio adapters can also process monitored input or the master mix. Like
machines, extensions live in repositories of
their own and reach builds through the catalog
in `catalog/extensions/` (see [Capture](../catalog/extensions/capture.json)). Capture is the first,
in [open-xy-core-machines](https://github.com/etcetc000/open-xy-core-machines/tree/main/extensions/capture), and the worked example for the next.

An extension is ordinary C++17 compiled into the firmware. It has no firmware
addresses, assembly, platform conditionals or OS headers. The SDK installs each
authenticated hook once and forwards stock input unchanged. This interface is
experimental and source-level; it is not a dynamic loader or binary ABI.

## How the SDK exposes the firmware

Three layers, kept apart:

1. **Patch sites** are private and belong to one OS release: the hooks in
   [`profiles/opxy-1.2.1.json`](../profiles/opxy-1.2.1.json). The SDK owns every
   site, each exactly once; the build rejects two edits that overlap. No
   extension or machine patches the firmware.
2. **Events** are public and outlive an OS release: the callbacks of
   [`Hooks`](../sdk/include/opxy/extension/Extension.hpp). Each extension hook in the
   profile lists the events it feeds (`events`); the build checks every hook
   names known events and every event has a site. An OS port moves the sites;
   the events stay.
3. **Subscribers** are extensions and, later, machines. They take events and
   filter them; they never see a site.

### Name an event by where it happens, and by its scope

"Note on" is ambiguous: a note passes several stages, each its own event.

| Stage | Happens when | Event |
| --- | --- | --- |
| Input | A key or MIDI note arrives, before recording and the sequencer | `recordable_note_on` and `selected_note_off` (selected track only); `input_activity` (any track, optionally with note details) |
| Sequencer | A pattern step plays | Not exposed as an event; each track's bars, playing bar and shown bar are in `context` |
| Track | Live and sequenced notes reach a track, before its instrument | Not exposed |
| Voice | The instrument starts a voice | A machine's voice callbacks |

An event's name says what it delivers. `recordable_note_on` is not every note
on: it is a live onset stock accepted for recording, on the selected track,
while playing. A subscriber that wants a narrower scope filters; one that needs
a wider scope widens the event (below), never adds a nearby site. The same
holds for time (transport, GUI tick), controls (queued keys, keyboard keys,
encoder edits, page keys) and the project lifecycle (loading, starting a new
project, saving); of these, only queued keys are exposed.

Adjacent sites are still separate sites. The controller update behind `context`
follows stock's GUI tick in the same main loop; a GUI-tick event would be a site
of its own beside it.

### Access: observe, transform or claim

| Access | Rule | Here |
| --- | --- | --- |
| Observe | Read-only; every subscriber, in collection order | Every event |
| Transform | One ordered chain that may change or drop the event | None yet |
| Claim | One owner per build; a second claimant fails the build | `record_double_tap`, `metronome_checkpoint`; `song_page_shift_m1`, `song_page_shift_m4`, `record_stop` and `bar_menu`, which may keep a press from stock; `shift_play`; the `monitor_input` action also has one owner |

### Thread and host

Each event runs on one thread: audio, GUI and controller, or project load and
save. All current events run on the controller path. A subscriber is either
firmware-wide, as an extension, or hosted by a machine on a track, which
filters to that track for it.

### Four kinds of interface

| Kind | What | Here |
| --- | --- | --- |
| Events | Something happened | The `Hooks` callbacks |
| Actions | Change something through stock | `Actions::insert_notes`, `Actions::replace_notes`, `Actions::checkpoint`, `Actions::notify`, `Actions::notify_for`, `Actions::withhold`, `Actions::monitor_input`, `Actions::loop_bars`, `Actions::play_from`, `Actions::loop_at_bar_end` |
| Surfaces | Add to the screen | None for extensions yet: menu rows, pages, overlays |
| Saved state | Data kept with a project | None for extensions yet |

An event says something happened; an action asks stock to do something. Sending
a note to a track, clearing a pattern or changing a parameter is an action, not
an event. A feature that needs a kind with nothing here yet (a setting the user
chooses, saved state, note input for effect machines) starts with an SDK pull
request for that interface, which the feature then uses.

## Events

Callbacks run synchronously on the controller path, in collection order. Keep
them bounded: no allocation, blocking, I/O or logging. Borrow event references
only for the callback. The SDK does not sandbox native code.

| Event | Delivers | Sites |
| --- | --- | --- |
| `context` | Project, pattern, selected track, length, scale, quantization and play state, whether its pattern is `editable` and its live notes `recordable` (not while the recorder is in a step or sample workflow), the stock `page` selected (`pages::song` is the song page), and `sequencer` (with the bar_loop service, for an extension declaring `loop_bars` or `play_from`): each of the 16 tracks' bars, playing bar, shown bar, looped bar, bar length in song ticks, and how far the playhead is into its bar; before every other event | Controller update, Stop |
| `recordable_note_on` | A live onset stock accepted for recording, on the selected recordable instrument track, while playing; with stock's pickup position and collision radius | Live onset, accepted-note bookkeeping |
| `selected_note_off` | A live release on the selected track, playing or not; may have no preceding onset | Live release |
| `recording_tick` | The selected track's scaled Q8 recording time, while playing and recordable; a discontinuity asks the subscriber to discard timing | Recorder tick |
| `input_activity` | Any live note input, accepted or not, on any track; for cancelling gestures. A detailed subscriber receives track, integer note number, velocity and press/release, including while stopped | Live onset and release |
| `queued_control` | A queued key (not keyboard keys 26–49) after stock handled it or the SDK consumed a registered chord, with a microsecond time. `accepted`: stock took it as input (for Record, stock registered the press or release), or the chord was accepted; `unmodified`: no other key or Shift held. `modifier` is the chord's modifier key, otherwise `keys::none`; `before_stock`: false here (see [withholding claims](#claims-and-actions)). Key numbers are in `keys` | Key queue |
| `setting` | Row and choice indices for a [COM page](#settings-page-in-com) on load and edits | Settings screen |
| `motion` | Three signed stock motion channels and a monotonic microsecond time, plus live input-monitor status and scoped actions; once after each stock controller update, playing or stopped | Existing controller update |
| `usb_host_ready` | Once, while the stock USB host stack starts and before any device is enumerated: add USB host class drivers to the `Registry` ([USB host drivers](#usb-host-drivers)). Not on the controller path | Host stack start |
| `sequencer_change` | A track's bar count or step scale changed while bars loop or are armed, after `context`. With `Actions`: an extension declaring `loop_bars` may move those loops here (for example to keep tracks lined up), but not start one | Controller update |

Project and pattern IDs are opaque equality tokens. Lengths use pattern ticks;
scale 1 has 480 ticks per step. Stock's pickup gives negative positions near
pattern zero. Quantization belongs to stock playback; subscribers must not
invent a second grid conversion. Sequenced notes and step entry are not live
onsets.

`with_input_activity` accepts either the existing `void()` callback or
`void(const InputActivity&)`. The detailed form reports the note identifier
passed into the stock live-input path; release velocity is zero. It does not
read a pitch-wheel value or report the sounding frequency, and does not promise
that an earlier stock input stage has not transformed the note. It observes
input even when stock later rejects it. It cannot suppress or reroute the note.
Passing `nullptr` clears both input-activity callbacks.

## USB host drivers

Experimental, OS 1.2.1 only. The stock host stack matches each enumerated device against a
list of class drivers; an extension that takes `usb_host_ready` adds drivers to that list
([`opxy/extension/UsbHost.hpp`](../sdk/include/opxy/extension/UsbHost.hpp)). A `Driver` has a name, a table of
`Match` entries (the fields the stack compares: device or interface class, subclass and
protocol, vendor and product ID), a `probe` and an optional `remove`. At most two drivers
are added per build.

The stack tries a device's configurations in order and keeps the first for which a probe
returns non-zero, so a driver for a standard class (say CDC-ECM, which an RTL8153
adapter offers as its configuration 2) needs no code to select it. A probe that returns 0
declines, and the stack goes on as it would without the driver.

`probe` and `remove` run on the host stack's task, not the GUI's: no allocation or file
I/O. `Services::log` writes to the device's own log (the `logs/` file it starts at each boot,
visible over MTP), tagged `usb_host_ext`. `Services::control` (a control transfer on the
default pipe), `set_interface` and `transfer` (one bulk or interrupt transfer) block until the
device answers; a copy of the `Device` that `probe` received stays usable with them, from any
task, until `remove` runs for it. How the stack works is in
[the firmware contract](abi-1.2.1.md#usb-host-drivers).


### Subscribe to motion

Set `"motion": true` in `extension.json` and export a separate
`extern constexpr MotionHooks motion_hooks = {observe, nullptr};` in
`opxy::extensions::<id>`. Keep the ordinary `hooks` export, even if it has no
other subscriptions. The SDK calls the motion observer after each stock
controller update, including while stopped.

```cpp
void observe(const Motion& sample, const InputMonitor& monitor,
             const MotionActions& actions);
```

The sample contains three signed channels, a monotonic timestamp in
microseconds, and a validity flag. Motion alone selects no audio processor or
monitor hooks. A motion observer can ignore the monitor status and actions.
An extension that declares the exclusive `monitor_input` action can supply
its monitor text as the second member of `MotionHooks`. The motion action table
has no note-edit or popup actions.

## Claims and actions

[`profiles/extensions.json`](../profiles/extensions.json) holds the registry: the
SDK's claims and actions. Each extension's `extension.json` lists those it uses.

- **A claim** is an exclusive control on one key: a `label` the site shows and
  the `key` it governs, and optionally when: `pages` (the stock pages it applies
  on, as `Context::page` reports them, at most four), `shift`, `record` and
  `bar` (each `"held"` or `"released"`; `record` not on Record's own key,
  `bar` not on BAR's; BAR held is the bar menu open). One owner per build; two extensions with the same claim
  cannot be built together, and the site will not offer both. The owner
  files, the first by ID loads and the other stays off. The owner
  recognizes its gesture itself; the shared
  [`DoubleTap`](../sdk/include/opxy/extension/DoubleTap.hpp) helper handles taps, holds,
  repeats and timeouts on any key without delaying stock controls.
  A claim fires, granting its actions, when its key arrives with its
  conditions met, as the key arrived (the page, Shift, Record and BAR before
  stock acted on it). `Control::shift` reports Shift held then.
  - `record_double_tap` (key 50) is capture's.
  - A claim may declare `chords`, the queued keys used with its `key` as a
    modifier. The SDK defers that modifier's press on normal performance screens.
    A matching chord bypasses stock and reports its modifier in `Control`;
    repeats are suppressed and releases stay balanced in either order. An unused
    modifier tap replays on release; another combination replays the modifier
    before its next key. Shift, extra held controls and modal screens keep stock
    dispatch. With no owner selected, there is no deferral. A chord claim takes
    no conditions and does not withhold. The `metronome_checkpoint` claim owns
    Metronome + plus/minus/Record.
  - `song_page_shift_m1` (key 6, pages `[48]`, Shift held, withholds): Shift + M1
    on the song page, stock's **clear all** (it removes every entry of the
    selected song and puts the cursor at the end). `song_page_shift_m4` (key 9,
    the same conditions, withholds): Shift + M4, stock's **delete** (the entry
    before the cursor). Stock acts on them only while song playback is on and
    no white key is held (a held white key makes M2 copy and M3 paste and
    leaves M1 and M4 doing nothing); the claim fires on the key either way, so
    the owner sees the press and decides itself whether stock would have
    acted. Plain M1-M4 and Shift + M2/M3 (cursor back and on) stay stock's.
    They let an extension guard those edits, for example asking for a second
    press before clear all.
  - `record_stop` (key 52, Record held, Shift released, withholds; every page):
    Stop pressed while Record is held, stock's **hold to clear**. Stock clears
    nothing on the press and does not stop the transport: it clears the
    selected track's current pattern once Record and Stop have both been held
    about 800 ms (measured from the later press), playing or stopped, and the
    clear cannot be undone with Shift + Record. A quick Rec + Stop tap
    clears nothing. An owner that withholds the first press and lets a second
    one through turns the gesture into "press Stop twice with Record held,
    and hold the second": stock's 800 ms hold still applies to the second
    press. Shift + Stop is another stock gesture and does not fire the claim.
  - `bar_menu` (key 51, BAR held, withholds; every page): Play in the bar
    menu, with or without Shift. Stock's Play there starts or restarts
    playback; an owner that withholds it uses the gesture for itself. With
    the menu locked open (Shift + BAR) and an owner selected, a BAR press
    there counts as held without closing the menu, so BAR + Play works there
    too: BAR alone shows the next bar, as a BAR tap does on the unlocked
    menu, and Shift + BAR closes the menu as ever.
  - `shift_play` (key 51, Shift held, BAR released; every page): Shift +
    Play, which stock ignores.
  - **A withholding claim** (`"withholds": true`; not on an encoder or Shift)
    lets its owner keep the press from stock. The runtime calls the owner's
    `queued_control` **before** stock with the press (`before_stock` true;
    `accepted` true; the claim's actions, such as `notify`, granted as in any
    claim's call), and the owner calls `Actions::withhold()` to say stock must
    not have it. Without that call, stock gets the press as always. A withheld
    press and its release never reach stock (nor its held-key list): the
    release is withheld whatever Shift and the page are by then. The press
    stays owned until that release, so another press of the key before it (a
    key repeat) is withheld too, without asking the owner: a repeat can never
    count as the second press. A release ends ownership even with input
    disabled (stock then has it as ever). Every extension
    then gets the usual `queued_control` after stock (the owner too), with
    `before_stock` false and, for a withheld event, `accepted` false. The owner
    decides what counts as a second press; the shared
    [`Confirm`](../sdk/include/opxy/extension/Confirm.hpp) helper does the usual one:
    `press(control.key, control.time)` is false for a first press (withhold it
    and say what a second would do) and true for the same key again within its
    window (2 s unless given another), and another key's first press replaces a
    waiting one. Only presses with input enabled are asked, and `withhold` is
    ignored outside that one call.
- **An action** is permission to change stock state. The runtime grants an
  extension's actions inside its `queued_control` callback for a claim it
  holds, once stock accepted the event (and in a withholding claim's call
  before stock); an action's `requires` limits that to one claim, and without
  it any claim its holder owns grants it.
  - `edit_notes` uses the `record_double_tap` claim by default. In SDK 2.x,
    set `noteEditClaim` in `extension.json` to select another claim in your
    `claims` list. Only its owner can edit notes when that claim fires.
    Include `edit_notes` in `actions` to use `Actions::insert_notes`
    (add beside the existing notes) and `Actions::replace_notes` (clear the
    track's notes, then add), on any instrument track whose pattern is
    editable. The SDK checks the caller's context is still current, validates
    the bounded batch, opens one stock undo transaction, keeps stock collision
    and capacity behavior, returns the inserted prefix length and publishes
    once. Replacing is refused, changing nothing, while stock is still
    recording a held note there.
  - `notify` unlocks `Actions::notify` and `Actions::notify_for(text, milliseconds)`:
    one short popup per callback between them. `notify` stays up half a second;
    `notify_for` takes 250 to 5000 milliseconds (clamped), for a message the
    user needs to read, such as a prompt that stays up for a confirm window.
    The time is stock's own display time, accurate to a few percent; a later
    stock message replaces it.
  - `checkpoint` allows one extension to call `Actions::checkpoint` from an
    accepted queued control event that it claims. The claim defines the shortcut:
    `CheckpointCommand::store`, `restore` or `undo`. It stores one temporary
    scene checkpoint, recalls it or recovers the state before the last recall.
    The action returns a `CheckpointResult`; a refusal changes no live pattern.
  - `loop_bars` unlocks `Actions::loop_bars` (granted by any claim its holder
    owns, such as `bar_menu`): hold
    each track in one bar of its playing pattern (`BarLoop`, `no_bar` for the
    tracks stock keeps). Every playhead move stays in that bar: play start
    lands on its first step and shows that bar's steps (other bars can still
    be shown and edited; the bar menu draws the looped one grey and puts a
    dot after the number of the bar playing), a step component's
    jump on the same step of the
    bar, each pass restarts parameter locks as a pattern loop does, and a song
    (one with scenes) stays in the current scene. Bars
    are checked against the playing patterns of a current context. Ending
    every loop (all `no_bar`) needs no claim: its holder may do it in any
    `queued_control` callback, and may move loops that hold in
    `sequencer_change`. The SDK ends loops itself when a looped track's
    pattern changes (including by a scene change), another song is selected
    or the project changes; `context.sequencer` shows
    what holds.
  - `play_from` unlocks `Actions::play_from` (granted by any claim its holder
    owns, such as `shift_play`): start
    playback from a point of the scene, in song ticks (a track's bar is its
    `bar_ticks`), as if it had played from the top. Each track begins where
    stock's song clock puts it, as at its own pattern ends: bar N of the
    longest pattern lines up with bar N mod its length of the others, on any
    step scale. Its step keys show that bar. Playing, it restarts from there,
    as Play restarts from the top. It counts in as Play would (with
    recording armed) and starts from the place when the count-in ends; playing
    with the count-in on, where Play does something else, it is refused. With
    Record held, stopped, it arms recording as Record + Play does and moves the
    tracks there; the start that follows (Play, counting in, or the first
    note) is from the place. The
    metronome and the SDK's machine clock start as on any play. Loops hold as
    usual.
  - `Actions::loop_at_bar_end` needs both `loop_bars` and `play_from`: while
    playing, when the selected track's playing bar ends (its next bar line, or
    its looped bar wrapping), the loop is held and every track placed from the
    song tick, as `play_from` and `loop_bars` would do then, so a loop moves on
    the bar line. A later loop change, start or stop drops the request; it
    counts as the callback's loop change and start. The request keeps the
    project, song, pattern, length and time scale of each track. If any of
    these changes at any step before the bar line, the request is
    dropped for good (changing it back does not bring the request back), and
    the bar line is stock's. While it waits, a song stays in the current scene as
    it does while bars loop, so a request made in the scene's last bar takes
    over there instead of being dropped by the next scene's patterns.


- **An event action** declares its callback with `event` in the registry;
  it does not need a key claim. `monitor_input` declares `event: "motion"` and
  `exclusive: true`: only one extension in a build may request it, and that
  extension must subscribe to `motion`. Motion callbacks cannot edit notes or
  post popups, including when the same extension also owns a key claim.

  `MotionActions::monitor_input(true)` requests temporary internal-mic monitoring;
  `false` starts a 200 ms fade-out and releases it after the fade. Renew the
  request in each motion callback: omitting a renewal starts the same release. A second call in one callback is refused.
  The SDK requires the internal mic already selected on the external-audio
  track, no sample workflow or project load, enabled input and stock permission
  to monitor. The user must also opt in: on the external-audio Aux track,
  hold **Shift** on its input page to reveal the monitor owner's control. Turn
  the dark encoder counterclockwise to disable it or clockwise to enable it.
  The extension supplies the row and status captions. Changes save separately
  from projects in `user/<extension-id>.cfg`; failed saves retain the previous choice.
  Off is the default. **Shift + M1** also opens the stock selector; cancelling
  that selector leaves the preference unchanged.
  The Aux input track shows short native live/idle confirmations as automatic
  monitoring changes; the normal manual-monitor control remains available.
  It never changes the selected source, gain, routing or project
  parameters. `InputMonitor.active` reports stock monitoring;
  `owned` distinguishes monitoring the SDK enabled; `available` reports the
  current eligibility. Existing manual monitoring is never acquired or stopped.
  A manual monitoring stop or an eligibility/project change cancels an owned
  request; release it before trying again. Lowering before rearming is the
  subscriber's responsibility. Automatic monitoring fades in over 50 ms and
  out over 200 ms before the input reaches the dry mix and FX sends. Manual
  monitoring bypasses this envelope. Safety/manual cancellations release
  immediately; switching Auto off never switches off manually owned monitoring.

  `Motion.valid` rejects zero/uninitialized channels and disabled input. Channels
  are signed stock units before LFO smoothing; the interface does not claim a
  physical scale or infer face proximity. Observe timestamps to reject controller
  gaps. The event samples the existing controller stage and installs no nearby
  sensor hook.

  Calls outside their callback scope, with a stale context, or a second write,
  popup, loop change or start in one callback are refused.

Observers cannot transform notes or suppress stock input; only a withholding
claim's owner keeps a press from stock, and only that claim's key.

### Scene checkpoints

The SDK captures the scene's active instrument/aux patterns, linked sound-source
patterns, assignments and mute flags, plus SDK control-machine saved data and
the captured aux patterns' kept stock-role controls. Full pattern records include
notes, locks, components, length/scale, sound/sample assignments and per-pattern
mix parameters. Shared patterns and linked sources also affect other scenes
that use them. Tempo, song arrangement, global mixer/master settings, sample
files and transient voices/DSP state are outside the checkpoint.

A checkpoint is RAM-only, bound to its project generation and scene. Track and
page changes preserve it; visiting another scene preserves it but cannot recall
it there. Project replacement, including reloading the same project, clears it
and releases retained samples. Changed pattern counts refuse recall. A store
failure preserves the previous checkpoint. Normal saves/autosaves do not move
the checkpoint and still save the working project normally.

Restore validates the complete state before changing any pattern, preserves a
recovery state including displaced original targets, then refreshes all tracks
through stock's pattern-paste path at the current clock position. It discards
stock's stale single-track undo identities; `undo` recovers the complete
pre-recall state once, without redo. A redundant recall preserves that recovery.
Recording/held recording notes refuse the action. Stock paste can release voices;
device timing must be tested on the exact image.

Checkpoint allocates a bounded 640 KiB pool on the first store. It releases
the pool when both snapshots are discarded. A successful file load discards
the old snapshots before the loaded project is published. Recovery stores
differences from the checkpoint where they are smaller
than a full compressed pattern. Each snapshot can use up to 384 KiB for patterns
and 64 KiB for SDK saved data, subject to the free space in the pool. A replacement
capture also has to fit alongside both committed snapshots until it succeeds.
Failure preserves both the previous checkpoint and its undo state. SDK
saved data uses its actual serialized size, and only builds with control support
reserve the 8 KiB serialization scratch buffer. Capacity exhaustion refuses the
operation before live edits. Sample files must already be resident when captured.
The SDK retains their cache references without copying PCM or reading files.

## Add an extension

An extension is a folder in a repository of its own, beside this SDK checkout:

1. `extension.json`: its `id`, the site's row and details panel (a `name`, a
   one-line `description` saying what it does and how to use it, 140 characters
   at most, and optionally a `note` for its one limit, 100), and the `claims`
   and `actions` it uses from the registry, and optionally its `capabilities`
   ([settings extensions](#settings-extensions)). People scan this; put the full
   behavior in your repository's README.
2. `extension.cpp`, exporting `opxy::extensions::<id>::hooks`, naming only the
   events it takes:
   `extern constexpr Hooks hooks = Hooks().with_context(context).with_queued_control(queued_control);`
   Keep its helpers in the folder.
3. `tests/`: host tests (below). An extension without them is refused.

Check it with `python ../open-xy/sdk.py test --extension <folder>`, and build it
into your own firmware with `--extension <folder>` beside `--machine` on
`compile`, `build` and `kit`. To offer it in the builder, tag a release and open
a pull request that adds its entry to `catalog/extensions/<id>.json`: the same
format as [machines](catalog.md#entries), with `"kind": "extension"` and no
`cpu`. Origin follows the catalog: Open-XY's own (`catalog.OFFICIAL_EXTENSIONS`)
show as Core, others as Community, and folders outside the catalog as Yours.
The SDK's own extensions (`extensions/`, such as `cpu`, tracked and unchanged in
the checkout) show as Core without a catalog entry ([builder](builder.md)).

A build with the loader can also take an extension from a file at start
([machine files](loadable.md#extensions)): `--loadable <id>` beside `--extension <folder>`, or a package of
`sdk.py catalog package`. The same source serves both for eligible extensions.
Extensions using `loop_bars` or `play_from` must be built into the firmware so the
builder can install the bar transport hooks. Existing extension files keep their
original callbacks. New extension files need a base with interface 1.12 or later.

A build's collection lists its extensions after its machines; that order is the
callback order, and those loaded from files come after it. Native builds include the whole collection. The site's Extensions step follows
Machines, starts with none selected, saves choices with the layout and omits
unselected extensions entirely. The SDK's extension hooks form the profile's
`extensions` service: a build with no extension selected and no track-control
machine subscribing to input notes links none of the runtime and leaves every
one of its stock call sites unchanged.

## Settings page in COM

Built-in extensions can add a `settings_page` in `extension.json`. Open COM,
select **open-xy** after the stock pages and click knob 2 to open an
extension. Turn knob 2 to choose a row and knob 3 or 4 to edit it.
Click knob 1 or press M1 to return to the list.

```json
"settings_page": {
  "title": "bar tools",
  "rows": [
    {"label": "loop keys", "values": ["off", "1", "2"], "default": "2"},
    {"label": "shortcut", "text": "shift + play"}
  ]
}
```

Up to four built-in extensions can have a page. Each title takes up to 12
characters. Provide 1–12 rows with labels of up to 16 characters. Use 2–8
choices of up to 8 characters and a default from that list, or read-only
`text` of up to 16 characters. Text can be empty. Use lowercase letters,
digits, spaces and `. + / -`. Avoid leading spaces.

In `extension.cpp`, register a callback with `.with_setting(callback)`.
It receives the zero-based row and choice indices as two `opxy::u32`
arguments. Each editable row is delivered after loading and on changes,
before the other events of the next update. Read-only rows count towards
row indices and receive no callbacks.

Stock saves editable rows across projects under
`ext<id length>_<id>_<normalized label>`. The length separates IDs such as
`bar` and `bar_loop` even when labels overlap. Non-alphanumeric characters
in the label become underscores. Keep normalized labels unique within a
page. Moving a row preserves its value. Renaming it can give it a new key.
Append choices to keep saved indices stable. An out-of-range index uses
the default. Removing a row leaves its saved value unused.

An extension can also declare [build-time settings](#settings-extensions).
A COM page requires the built-in extension service.

## Settings extensions

Some firmware behavior is a setting, not something an extension does: the SDK
implements it, and a build either includes it or not. A **capability** in
[`profiles/extensions.json`](../profiles/extensions.json) names such a setting;
it is the firmware profile's service of the same name. (These registry
capabilities are fixed firmware edits, unlike the master-processor and
`drumline_page` capabilities below, which link an extension's code.) An
extension turns capabilities on with `"capabilities": [...]` in `extension.json`.

A settings extension holds only `extension.json` (and optionally README.md and
LICENSE): capabilities, no claims or actions, no `extension.cpp` and no tests.
It appears in the builder's Extensions step and the catalog like any extension,
but links no code: selecting only settings extensions leaves the extension
runtime out. An extension with code may declare capabilities too.

A capability may have one whole-number **setting** (a label, unit, range and
default in the registry). An extension chooses its value with
`"settings": {"<capability>": <value>}` in `extension.json`; the builder shows no
slider for it and writes the extension's own value (`sdk.py settings apply --set`
can change it in an image). Only `release_floor` has a setting; a build capability
has none (a value given for one is ignored with a warning).
Each value has its own reviewed bytes in the profile edit's `choices`, so the
builder reads a setting back from an image exactly. Two extensions in one build
may not declare the same capability that has a setting, whether or not they write a
value (one without a value chooses the default); a capability without a setting, such as
`long_samples`, may be declared by several.

| Capability | Setting | Effect |
| --- | --- | --- |
| `long_samples` | | A file loads up to 1,048,575 frames (2^20 - 1, 23.78 s at 44.1 kHz), the most a stock sample object holds, instead of stock's 882,000 (20 s). Recording still stops at 20 s. |
| `release_floor` | Idle threshold, -66..-20 dB (default -48) | A released note stops, and frees its voice, once its amplitude envelope falls below the threshold, fading over one block; stock stops at -66 dB. The level is the envelope's own, before velocity, filter and track volume. Held notes, stolen-voice fades and drum kits are unchanged; the filter envelope's release stops at the same level. It works on its own. With [`idle`](cpu-capabilities.md#idle) (deprecated, not in `cpu`) the idle cut also stops voices at this threshold. |
| `hot_code` | | Copies the stock code regions of the collection's plan into L1 code memory and links each machine's audio code first ([CPU capabilities](cpu-capabilities.md#hot_code)). Experimental, never measured on a device; a build capability: `sdk.py build` and the builder (with the SDK's shipped plan for `cpu`, otherwise the collection's plan or the shipped one; a build that cannot apply it stops), never `settings apply`. |
| `fast_memory` | | Stock's mix buses and engine state in L1 data memory instead of cached DDR ([CPU capabilities](cpu-capabilities.md#fast_memory)). Experimental; a build capability: chosen by `sdk.py build` or the builder, never by `settings apply`. |
| `aux_brain` | | The Brain also transposes and snaps the notes of the MIDI and CV aux tracks, as it does an instrument track's: sequenced steps, keys and MIDI in, at each note's start ([Aux Brain](#aux-brain)). A build capability: `sdk.py build` or the builder, never `settings apply`. |
| `dev_tools` | | A computer reads the screen and state, presses keys and selects patterns over USB MIDI ([developer tools](dev-tools.md)). A build capability for developers: `sdk.py build` or a personal kit, never a published one or `settings apply`. |
| `fast_helpers` | | The faster fill, copy and divide routines every native machine calls ([CPU capabilities](cpu-capabilities.md#fast_helpers)): on, the build links hand-written versions in place of the plain ones. Experimental; a build capability with no image site: chosen by `sdk.py build` or the builder, never by `settings apply`, and `settings show` cannot read it. |

`python sdk.py settings show --image os.ldr` lists the capabilities an OS image
has on; `python sdk.py settings apply --image os.ldr --extension <folder>
[--set release_floor=-40] --out <dir>` writes a copy with settings extensions
applied, to stock OS 1.2.1 or any open-xy OS made from it, without rebuilding its
machines. Every capability site must hold stock or reviewed bytes.

A **build capability** (`"build": true` in the registry) is switched the same way,
by a settings extension naming it, but only when the firmware is built
(`sdk.py build` or the builder): its edits are hooks into SDK code its service links (or, for
`load_governor` and `pitch_constants`, fixed bytes the firmware profile marks as
the build's; every limit edit of a build capability carries that mark; for
`fast_memory`, data moves, an edit kind only a build capability has), or,
for `fast_helpers`,
it has no edit and, on, chooses which source two SDK units compile from. A build
capability has no setting: declared by a selected extension, it is on.
So it cannot be written into an existing image (`settings apply` refuses it;
`settings show` reports whether an image was built with it, except for
`fast_helpers`, which no image site shows). The builder offers every build
capability but those that change every machine's generated code (`"adapters":
true`, `idle`, which is deprecated and not in the `cpu` extension): `sdk.py kit`
refuses an extension that names one ([builder](builder.md#capabilities)).
Off, every one of its sites stays stock and the SDK units of its service are not
linked (`load_governor` and `pitch_constants` have none). `fast_helpers` has no site and no unit of its
own: its two units, `divide` and `memory`, are linked in every native build, off
(0, the default) from the plain `divide.s` and `memory.cpp` and on (1) from
`divide_fast.s` and `MemoryFast.cpp`, under the same object names. Each
is listed, with what it changes, saves and risks and the firmware versions it has
addresses for, in
[CPU capabilities](cpu-capabilities.md). Selecting a capability that has no sites
in the build's firmware profile fails the build with a message naming it.

## Four LFOs

The `multi_lfo` settings extension enables four LFOs in total on each of the
eight instrument tracks and on every Aux track with the stock LFO page,
including FX I and FX II. The site offers it as a file, which now requires
interface 1.12 or later. Older Four LFOs files still load from interface 1.7 ([how](loadable.md#four-lfos)). While it is off the
LFO page is stock's, and a project keeps its other three LFOs unchanged
([companions](projects.md#sections)). Hold Shift and turn encoder 1 on that page to
choose one. A popup identifies the number. Stock controls edit the selected
LFO. A new slot starts switched off with a copy of the previous settings.
Enabled background slots also animate their destination knobs on the selected
track. Offsets targeting the same knob add together and can cancel. The display
samples the latest reported voice, so it can miss fast edges or show just one
note of a chord. The audio processor collects readings and sends at most one
extra display packet every 32 ms. The GUI calculates the background offsets.

The Aux roles use their own stock oscillator, rate, depth, group and target.
A send retains its usual destinations, including the first four effect controls.
Each Aux track keeps three phases and three parameter saves in ordinary memory.
A controller that owns M4 keeps it. A controller that opts into the shared page
receives the combined modulation on its first four controls.

Fully muted instruments skip evaluation when no edits are pending. Tracks with
only the selected LFO active skip the background slots.
The audio role applies pending changes at the start of each track's block
and skips copies whose destination cannot match the current render pass.
Matching copies share one save and restore of the selected LFO's controls.
Track-only copies leave voice processing to stock. The voice renderer can
skip its second LFO pass when the first pass applied modulation and no
enabled LFO needs the audio buffer. With per-note copies active, the
renderer reads the selected LFO's live destination on each note so that
step locks can change its routing without a page edit.
The same Four LFOs file works with or without the CPU extension. With CPU,
the 96 parameter restores use 576 bytes of L1 data SRAM. The audio processor
can also reserve [24 KiB of L2](cpu-capabilities.md#l2_data) for the extra
oscillator states. Without CPU both use ordinary RAM. These rules also apply
to builds with Four LFOs compiled in.
B3 IDs 223–253 carry the copies and swaps (a tape machine has 161–222). Other messages continue to the
device identity, master bus or stock receiver as applicable. The SDK retries
previously used slots in case the queue dropped a change. Each retry spans
four idle ticks. Edits take priority and unchanged copies do not wake the
audio handler.

On a stock LFO page, the four markers at left run from LFO 1 at the top
to LFO 4 at the bottom. The ring marks the slot being edited. A hollow
marker means off. A solid white marker means on, even at zero depth.
Playback and modulation leave the markers steady. Destination knobs
still animate.

Each pattern keeps its four LFOs and the selected number. Sound link uses
the linked sound and applies the scene's step locks by LFO number.
A new pattern inherits the scene pattern's settings even when another
pattern supplies the linked sound. Full pattern copy and paste carries
all four within the instrument or Aux group.
Each changed track travels in one packet. The renderer takes the whole
row at a block boundary. Different tracks can reach different blocks.

Hold a step and turn a control on the selected LFO. Switching pages exchanges
that slot's locks with the native editor. Up to 8,192 hidden control values
fit in a project. A page switch or full pattern paste that would exceed
this limit leaves the destination unchanged. Full pattern copies include
locks. Synth presets and sound-only copies carry all four settings and
keep the destination sequence. Plain presets clear background settings.
If recalling the saved selection would exceed the limit, the imported
front sound takes the current slot and the two imported slots trade places.
The destination locks stay on their original LFO numbers.

Scene checkpoint recall and undo include the
background slots and locks when a checkpoint controller is enabled.

Stock saves the selected oscillator and its locks. Keep the matching
`.oxy` project companion for the selection, background settings and locks
([format](projects.md#sections)). Back up both files before downgrading.
New and randomized projects clear the extra slots.

See the [hardware test collection](multi-lfo-hardware.json) and the test
instructions in the core machines repository under `extensions/multi_lfo`.
The builder lists it on the Extensions page, off by default. In a native build
or a [personal kit](builder.md#export-a-kit) with at least one machine, use
`--extension ../open-xy-core-machines/extensions/multi_lfo`. It cannot load from
a file: its stock hooks and project storage are part of the firmware.

## Aux Brain

The `aux_brain` build capability gives the MIDI aux track and the CV aux track the
Brain that stock gives the eight instrument tracks. Every note that starts on either
aux track, a sequenced step, a key, MIDI in or a preview, goes through stock's own Brain
map before stock's project transpose, as stock's remap of the instrument tracks' notes
orders them: the Brain's key transposes it, then its chord or scale snaps it. With no
Brain set, notes pass unchanged. There is no per-track switch: selecting an extension
that names it turns it on for both aux tracks.

A note keeps the pitch it started with. Its release, and stock's cut of it when the same
key starts again, send the pitch its start sent, so a chord change while a note is held
never leaves a MIDI or CV note on; held notes do not follow the new chord, as stock's
MIDI instrument's do not. The SDK keeps one byte per aux track and source pitch (256
bytes) for this. If two notes of the same source pitch overlap on one aux track and the
chord changed between their starts, the first one's release sends the second one's pitch.

A settings extension turns it on:

```json
{"id": "aux_brain", "name": "Aux Brain",
 "description": "The Brain also transposes and snaps notes on the MIDI and CV aux tracks.",
 "claims": [], "actions": [], "capabilities": ["aux_brain"]}
```

It also loads [from a file](loadable.md#extensions), as `long_samples` does.

Off, its three sites keep stock's bytes and its units (`aux_brain`, `aux_brain_hooks`)
are linked only in a build with the startup loader. The sites, and why each is where it is, are in
[the firmware contract](abi-1.2.1.md#aux-brain). OS 1.2.1 only.

## Master processor

A [master-processor extension](extensions/master-filter.md) supplies a stereo audio transform
and an authored panel through the SDK's shared master-processor capability, with one active processor at a time.
It uses the stock selector and the project companion service; it does not
intercept the controller recording events listed above.

## Live input processor

Declare `"live_input": true` to process the built-in mic, headset mic and
3.5 mm line input monitored on Aux 5. A collection may include one live input
processor. Selecting it in the builder or adding it with `--extension` enables
it whenever stock Aux 5 monitoring renders one of those sources.

Export `hooks` as usual (an empty `Hooks()` is valid) and supply these two
functions in `opxy::extensions::<id>`:

- `void reset_input()` discards retained audio. It runs before the first block
  and after a source change or a skipped block, immediately before processing resumes.
- `void process_input(i32* stereo)` transforms `opxy::block_frames` interleaved
  stereo Q31 frames at 44.1 kHz in place. Even indices are left. The buffer is
  borrowed for the callback.

To expose controls, declare `"live_input": {"controls": true}`, include
`<opxy/extension/LiveInput.hpp>`, and export `extern constexpr live_input::Controls
input_controls`. On Aux 5 M1, hold Shift to reach the first three rows on
encoders 2–4. The first encoder remains available to the monitor extension.
The last four rows are optional and use encoders 1–4 on a second page.
Shift + M1 switches pages when the second has a row, and releasing Shift
returns to the first page.

Each row declares its caption, choice captions, number of choices, and initial
index. Empty rows have no caption or choices. At least one row is required on
the first page. There are at most 32 choices per row and at most 18 total bits
of choice information (each row uses the smallest number of bits that fits
its declared count). The SDK checks defaults, storage, and the 31-byte
combined caption limit at build time. Choices last for the current session.

Supply `void prepare_input(const live_input::Parameters& parameters)`. It
receives the chosen indices in declaration order and the current Brain
pitch-class mask when available, with C in bit 0. The SDK does not interpret
choice indices; the extension decides what the controls and Brain mask mean.

The DSP callbacks run on the audio role. Use preallocated state and bounded work.
The callback runs before the monitored input is mixed into the dry and send
buses. Stock controls source selection, monitoring, feedback protection and
routing. This capability covers the Aux 5 monitoring path. The raw sampler
input uses its own path.

### Optional live input performance setting

The last member of `live_input::Controls` can point to a
`live_input::Performance` with a zero-based row, a choice index in that
row and a bounded GUI callback. When selected, the callback receives all
choice indices and the Brain code (0 unavailable, 1–12 major, 13–24 minor,
starting at C). Use the existing input activity hook for live notes.

Encode the complete audio state in the low 20 bits of the return value.
On the audio side, `Parameters.performance` carries those bits and
`choices[row]` identifies the selected choice. The remaining rows and
`brain` are zero. Other choices use the ordinary encoding. Omit the
pointer to retain the default behavior.

## Drumline page

A [Drumline-page extension](extensions/drumline-page.md) gives stock Drumline a second page
of one to four per-key parameters, with step locks, and processes each hit's
voice through the SDK's `drumline_page` capability. One extension per build owns
it; the builder offers it like a claim.

## Sample Studio

A [Sample Studio extension](extensions/sample-studio.md) puts an editor in stock's sample
library: `"sample_studio": {}` in `extension.json`, an editor and a player
exported from `extension.cpp`, and its artwork, `sample_studio.svg`. One
extension per build owns it. Beside a master processor, one handler runs both
on the master bus's sites (`MasterBus.cpp`): the master processor's stage, then
the studio's player.

## Change the SDK for an extension

Reuse first: read the events table. Most needs are a subscriber that filters an
existing event.

**Widen an event** when it fires too rarely for you: a track other than the
selected one, notes while stopped, keyboard keys. Relax the filter at the
existing site and add fields to its event struct (`LiveNote`, `Control`) that
let every current subscriber keep its behavior: a `selected` or `recordable`
flag it now tests. Do not add a second site for the same stage.

If the event's name stops being true, rename it, and change its parameters if
needed, in the same pull request. Extensions build from source in this
repository, so update every subscriber there, and the profile's `events` tags.
Prefer a new field in the event struct to a new callback parameter. For
example, notes from every track, playing or stopped, widen the onset event to
an `input_note_on` that carries `selected` and `recordable`; capture tests
`recordable`.

**Add an event** only for a stage, thread or kind no event covers: a member of
`Hooks`, its parameter in the full constructor and its `with_` builder (the
build reads the event list from the builders). The pull request states:

- the event's name, by what it delivers and its scope;
- its stage, access (observe, transform or claim), thread and host;
- each firmware site, tagged with `events` and the `extensions` service, and
  how it was found and verified in the stock OS;
- why widening an existing event would not serve.

Extensions name their callbacks, so adding one changes none of them. Renaming
or widening one updates every extension in the same pull request.

**Add a claim** with one registry entry in [`profiles/extensions.json`](../profiles/extensions.json): its
`label`, `key`, and where it needs them `chords` (queued keys only) or its conditions (`pages`, `shift`,
`record`) and `withholds`. Nothing else changes; the runtime reads claims from the
generated registry. Never add a per-claim field to the collection or a
per-claim branch to the runtime.

**Add a capability** for a build-time setting the SDK owns: a registry entry
(`{}`, or `{"setting": {...}}` with a range whose every value has reviewed bytes
in its edit's `choices`), a profile service of the same name used only by it,
and that service's reviewed edits. Its edits are fixed bytes, never hooks, and at
least one has no `choices` and differs from stock: that edit tells the builder and
`sdk.py settings` from an image whether the capability is on, even when a setting's
bytes equal stock's. Each capability also brings an audit module (like
[`tooling/release_floor.py`](../tooling/release_floor.py)) that checks its sites and
encodings, called from `configuration()` in `tooling/native/settings.py`. A build capability
whose service changes the code generated for every machine (as `idle` changes the
voice and effect adapters) says so with `"adapters": true`: a test compares every
fixture machine's generated sources with and without each build capability against
that mark, and browser kits refuse such a capability ([builder](builder.md#capabilities)).

**Add an action** with a registry entry (and its `requires`, if one claim must
grant it), a bit in
[`ExtensionRuntime.hpp`](../sdk/platform/common/extension/ExtensionRuntime.hpp) in registry
order (a test keeps them in step), its function appended to `Actions`, and its
stock work in the version adapter,
[`ExtensionStock.cpp`](../sdk/platform/opxy-1.2.1/extension/ExtensionStock.cpp), never
in the extension. The runtime already decides when it is granted. An action that drives a stock path the SDK hooks (playing a
note reaches the live-note sites) says how it avoids re-entry: events raised
during a callback are dropped. An action that changes stock state uses one
stock undo transaction. A claim exists only where stock behavior would
otherwise conflict: say what stock already does with that gesture.

## Verify

An extension's tests are its `tests/*.cpp`: each is a host program that returns
0 when its checks pass, built with the SDK headers and the extension's folder
on the include path. Drive the callbacks as the runtime does, with a fake
`Actions` table for the writes (capture's
[`gesture.cpp`](https://github.com/etcetc000/open-xy-core-machines/tree/main/extensions/capture/tests/gesture.cpp) does). `sdk.py test --extension`
and `sdk.py catalog test` run them. When constructing `Control` or `Actions` in a
host test, use their constructors. Designated initializers are unavailable
because these types have constructors.

For SDK changes, run `python sdk.py check`, then the full
[native release verification](build.md#release-verification). The SDK's own
tests exercise callback ordering, exclusive claims, the registry, grants from
data, every hook's events, stale-context and unauthorized edits, and the
adapter end to end with stock boundary doubles and the SDK's probe extension
([`tests/fixtures/extension_probe`](../tests/fixtures/extension_probe/extension.cpp)). Device scheduling still requires
testing the exact built image.

## Named hook points

Declare `"hooks": [{"site":"player.note_on","to":"observe"}]` in `extension.json`.
Declare `constexpr Hooks hooks{};` and the named function in the extension's usual
namespace. The SDK checks its type and adds it to the extension's table. A table
must not subscribe twice to the same event. Dispatch follows collection order.
The existing claim and action checks still apply.

| Site | Function pointer type in `opxy::extensions` |
| --- | --- |
| `player.note_on` | `OnRecordableNoteOn` |
| `player.note_off` | `OnSelectedNoteOff` |
| `recorder.tick` | `OnRecordingTick` |

Each profile entry in [hooks.json](../profiles/opxy-1.2.1/hooks.json) references
the authenticated stock preimages and the existing dispatcher. Several subscribers
share one dispatcher at each site.

## Local platform extensions

To prototype a missing service, add `"platformExtensions": ["platform/demo"]` to
a local machine or extension and put this in `platform/demo/platform-extension.json`.

```json
{
  "schema": 1,
  "id": "demo",
  "status": "prototype",
  "sdk": {"version": "2.1.0"},
  "profile": "opxy-1.2.1",
  "headers": "include",
  "units": [{"source": "service.cpp", "role": "gui"}],
  "requires": []
}
```

Keep public prototypes under `include/opxy/experimental/demo/`. Only the owner
can include them. Omit `headers` for an implementation-only service. List each
C++ or assembly unit with a `gui`, `audio`, `sequencer` or `hook` role. The role
documents the callback restrictions. Named subscriptions use one C++ hook unit
with the target functions in the global namespace. A dependency names another
declared prototype ID. Missing dependencies and cycles fail.

Pass `--allow-local-platform-extensions` explicitly to `sdk.py test`,
`compile` or `build`. Supply `--stock-os` for local address hooks. These hooks
require `at`, four stock bytes in `expect`, `kind` (call or jump), a bounded
function symbol in `to` and a `reason`. The same instruction, range, loader,
reservation and reconstruction checks apply. Supply the flag again to verify
a development package. Output package directories must end in `-dev`. Startup
uses `DEV`. The compile report and manifest record prototype identities and
file hashes. The catalog, browser builder and site distribution reject prototypes.

For a necessary change to an existing platform source, list `patches` with
a relative unified diff `file` and a `baseline` mapping one SDK path to its
original SHA-256. An optional `sdk.commit` pins the exact checkout for patches.
Rebase when the baseline changes. Only the temporary compiler tree receives
changes. [Protected inputs](../sdk/protected.json), including the validation
code and profiles, remain under SDK control. Native code is trusted and
unsandboxed. A successful build gives no hardware or recovery guarantee.

### Hand a prototype to the SDK team

From the machine repository, run
`python ../open-xy/sdk.py test --machine . --allow-local-platform-extensions`.
Keep a regression test that shows the missing behavior. A local manifest
can declare a new service before the SDK has a feature name for it. The
`experimental` list is for features already recognized by this SDK.

Use the [SDK request form](https://github.com/etcetc000/open-xy/issues/new?template=sdk-request.yml).
Include the smallest public call site, SDK revision, target profile, test
command and observed result. Attach only redistributable sources and diffs.
Keep firmware, private machine code and device data out of the request.

Open a separate SDK PR against `staging` for the shared API, implementation,
adapter, tests and documentation. Reviewers can reproduce the local prototype
from its pinned inputs. After adoption, replace the experimental includes and
remove the local manifest entry, patches and units. Build again without the flag
and recheck sound, graphics, memory, saves and CPU before submission.

## Companion display state

Use `<opxy/ui/Companion.hpp>` to share up to 16 words per channel between
one extension and a machine. Call `opxy::companionWords(channel, protocol)`
with the same nonzero format ID in both packages. Check for an empty span
before use. The first caller reserves the channel until restart. A conflicting
ID gets an empty span. A missing writer leaves zeroes.

An XYMod imports the channel storage from the loader. Both clients use
the same storage on each processor. A loader without this service rejects
the file. Install the matching writer and reader together.

Use one writer per channel. Access each channel only from serialized callbacks
on the same thread. Use `CompanionChannel::Audio` on the audio processor,
`Display` for GUI updates and `Reply` for display feedback on the GUI thread.
Use [audio snapshots](display.md) to move data between processors.
Do not store pointers or call from background jobs. Host tests share storage
within one executable. Browser previews have no live extension.
