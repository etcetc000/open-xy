/// @file

// Stock OS 1.2.1 GUI tick for track control. 8c0baacc, the GUI's per-tick
// update, calls 8d580074 (a void leaf) just before the sequencer tick; the
// hook replaces that CALL.A, so stock calls it with the C ABI.
//
// Stock keeps each track's live parameters in g_project + 0x4080, 58 words a
// track: the values edits, locks and sequencing set, which 8d5acea8 writes and
// publishes to the audio side. The saved project holds separate base values,
// so an overlay written here never reaches a saved project. Each tick the SDK
// notices stock's own writes over an overlaid value, runs every machine on
// tracks 0..7, then on the aux tracks machines took over (AuxTracks.cpp), in
// track order with every value without overlays, writes their
// overlays through 8d5acea8 (the later track's winning a parameter both
// overlay), and restores what stock last set wherever no machine overlays.
//
// Edits: 8d5ad564, the encoder edit stock's controllers reach through
// 8d5ad5bc, reads the base value at track data + 0x3864 and, unless a step is
// held for a lock, calls the setter 8d5acf28 with the new value. That call at
// 8d5ad5ae routes through sdk_param_edit_set, which notes the parameter turned
// (Display, below) and makes the call.
//
// Locks win: the sequencer writes a step's parameter locks to the live values in
// lock_apply_step (8d5936c0), plain or sliding toward the next lock, with three
// calls of 8d5acea8 (8d5937b4, 8d5938c2, 8d59396a), which route through
// sdk_param_step_set. It makes the call as stock would, so the lock plays at its
// own value, and notes the parameter as locked. While it is, no machine's overlay
// is written over it. The lock ends when the live value is no longer the lock's
// (stock's next step sets it back); when the song has moved on a step (24 ticks of
// 96 per quarter note) and the live value is the track's own, which a lock of that
// same value leaves; when the sequencer stops; or with the project. The next tick
// overlays it again.
//
// Display: stock's displayed-value getter 8d5ac9dc shows a parameter's live
// value while the sequencer plays and its base value otherwise, plus any LFO
// amount. A jump hook at 8d5aca48 (track_control_hooks.s) asks
// sdk_param_shown instead, which shows an overlaid parameter's overlay either
// way, except for a moment after an encoder edit of it, when it shows the base
// value the edit changed. Every other parameter shows as stock shows it. The
// host track's own engine controls reach the machine as that getter shows
// them, so an LFO on one of them moves the machine like a turn.
//
// Stored writes (control::store): after a machine's control() returns, each
// write sets the stored value at track data + 0x3864 first (stock's setter
// stores it only on synth tracks), then calls the setter an encoder edit ends in,
// 8d5acf28, which publishes it; beneath an overlay it becomes stock's value,
// which the overlay's release restores. While a step's lock holds the parameter,
// only the stored value is written: the lock plays on, and stock's next step
// plays the stored value.
//
// Loading: while stock loads a project (the word at 840a0528), the tick runs
// stock's own call, the hidden-pages check and the aux service's marks only. The
// load hook has already given machines the new project's data and the aux service
// its kept controls, so neither machines nor the aux service's restore run against
// the old project until it is replaced.
//
// Mute: stock keeps it per scene, in the scene records at g_project (the word
// at 840a0524) + 0x98, 33 bytes each: each track's pattern, then each track's
// flags, in which 0x02 is muted, then one more byte; the current scene is the
// byte at g_project + 6. Aux + track key and the mixer both set it; a new
// scene copies the current one's (measured on the device with a memory probe).
// While a machine's track is muted, as with stock's brain, none of its
// overlays apply; it still runs and is told (Input.muted).
//
// Notes: stock's live note-on 8d595738 and note-off 8d595420, called with the
// arguments of its preview call sites (8c0a6410): source 1, flags 0, no event,
// so stock plays them on the track as a keyboard note and never records them.
// The SDK holds every note it starts and makes its note-off.
//
// Own turns: the turn hooks (SynthControls.cpp) offer each detent of a
// track's encoders to sdk_control_turn before stock's editor sees it.
#include "TrackControl.hpp"
#ifdef OPXY_MULTI_LFO
#include "MultiLfo.hpp"
#endif
#ifdef OPXY_INSTRUMENT_SCREEN
#include "InstrumentOffer.hpp"
#ifdef OPXY_INSTRUMENT_INPUT
#include "InstrumentPanel.hpp"
#endif
#endif
#include "Stock.hpp"
#include "SynthControls.hpp"
#ifdef OPXY_GUARDED_EDITS
#include "SynthShift.hpp"
#endif
#include "Benchmark.hpp"
#ifdef OPXY_TAPE_HOST
#include "StockBrowser.hpp"
#include "InputMonitorPopup.hpp"
#include "TapeHost.hpp"
#endif

namespace {
/// Local name for `__INT32_TYPE__` in auxiliary controller overlays and note routing.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in auxiliary controller overlays and note routing.
using opxy::u32;
/// Local name for `__UINT8_TYPE__` in auxiliary controller overlays and note routing.
using opxy::u8;
using namespace opxy::platform;
namespace control = opxy::control;

/// Stock address for project in this firmware profile.
OPXY_STOCK_AT(kProject, 86bd027c);
/// Profile constant for live in auxiliary controller overlays and note routing (kProject + 0x4080).
OPXY_STOCK_AT(kLive, 86bd42fc);
/// Stock address for project loading in this firmware profile.
OPXY_STOCK_AT(kProjectLoading, 840a0528);

/// @brief Resolve live for auxiliary controller overlays and note routing.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return The encoded result `*at<i32>(kLive + (track * control::track_parameters + index) * 4)`.
i32& live(u32 track, u32 index) {
    return *at<i32>(kLive + (track * control::track_parameters + index) * 4);
}
/// @brief Handle live set during auxiliary controller overlays and note routing.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
void live_set(u32 track, u32 index, i32 value) {
    stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d5acea8))(kProject, track, index, value);
}
/// @brief Handle param set during auxiliary controller overlays and note routing.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
void param_set(u32 project, u32 track, u32 index, i32 value) {
    stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d5acf28))(project, track, index, value);
}
/// Stock's displayed value: 8d5ac9dc(project, track, index, 1), as the pages ask.
const u32 kEngineControls = 8;
/// @brief Whether track is muted in the current scene.
/// @param track Zero-based stock track index.
/// @return Whether the muted check succeeded.
bool muted(u32 track) {
    const u32 project = word(OPXY_STOCK(840a0524));
    return byte(project + 0x98 + byte(project + 6) * 33 + 16 + track) & 0x02;
}
/// @brief Mapping between visible controls and stored positions.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Shown in the representation used by auxiliary controller overlays and note routing.
i32 shown(u32 track, u32 index) {
    return stock<i32(u32, u32, u32, u32)>(OPXY_STOCK(8d5ac9dc))(kProject, track, index, 1);
}
/// @brief Resolve stored word for auxiliary controller overlays and note routing.
/// @param block Storage for this processing interval.
/// @param index Zero-based position in the selected table.
/// @return Stored word in the representation used by auxiliary controller overlays and note routing.
i32 stored_word(u32 block, u32 index) {
    return static_cast<i32>(word(block + 0x3864 + index * 4));
}
/// @brief Origin for relative addressing.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Base in the representation used by auxiliary controller overlays and note routing.
i32 base(u32 track, u32 index) {
    return stored_word(opxy::platform::track_block(track), index);
}

/// One overlaid parameter: the value written, stock's own value beneath it, and the track of the machine
///     whose overlay it is.
struct Applied {
    u8 track, /**< Stock track index for this operation. */
        index, /**< Zero-based position within the valid prefix. */
        wanted, /**< Overlay requested during this tick. */
        owner; /**< Identity that must still match before reusing this record. */
    i32 written, /**< Amount emitted before the current operation. */
        underlying; /**< Last stock value to restore when the overlay ends. */
    u32 block; /**< Retained block for auxiliary controller overlays and note routing. */
};
/// Every machine's overlays together.
const u32 kAppliedCapacity = 2 * control::overlay_capacity;
/// Fixed storage for applied in auxiliary controller overlays and note routing.
Applied applied[kAppliedCapacity];
/// Valid applied entries in the adjacent storage.
u32 applied_count;
/// This tick's overlays from every machine, the later track's winning a parameter.
struct Wanted {
    u8 track, /**< Stock track index for this operation. */
        index, /**< Zero-based position within the valid prefix. */
        owner; /**< Identity that must still match before reusing this record. */
    i32 value; /**< Word associated with the selected slot. */
};
/// Overlay requested during this tick.
Wanted wanted[kAppliedCapacity];
/// Valid wanted entries in the adjacent storage.
u32 wanted_count;
/// Retained input for auxiliary controller overlays and note routing.
control::Input input;
/// Pending parameter writes for this controller.
control::Overlay overlay;

/// @brief Read the underlying pattern value before temporary overlays.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @return False if `!block` or a subsequent check fails.
bool read_stored(u32 track, u32 index, i32& value) {
    if (!input.read_stored || track >= control::tracks || index >= control::track_parameters ||
        word(kProjectLoading)) return false;
    const u32 block = stock<u32(u32)>(OPXY_STOCK(8d587708))(track);
    if (!block) return false;
    value = stored_word(block, index);
    return true;
}

/// Every track, aux tracks included, can host a machine; kNoTrack is none.
const u32 kNoTrack = control::all_tracks;
/// The machine each track ran last tick, to reset a copy that arrives, and whether that copy's next tick is
///     timed.
const ControlMachine* hosts[control::all_tracks];
#ifdef OPXY_TAPE_HOST
// The stock instrument picker stores its choice on a synth track. Use the
// same browser with a Tape-local callback. Never retain a project pointer.
stock_browser::StockSelector<6> tape_filters = {};
// Match the instrument list order. Keep bypass available at the end.
const u32 tape_filter_models[] = {5, 3, 2, 4, 1, 0};
bool tape_filter_open;
// Defer a filter bypass tap until M3 comes up. A hold owns the turns
// until release, even when the user turns before the popup appears.
struct TapeSends {
    u32 held;
    bool active, visible;
    void reset() { held = 0; active = visible = false; }
    void update(control::Input& in, bool graph) {
        if (!graph || !in.page_shown || tape_filter_open || word(kProjectLoading)) {
            reset();
            return;
        }
        if (in.page_key) {
            reset();
            if (in.page_key != 3 || in.shift || !(in.page_held & 4)) return;
            in.page_key = 0;
            held = 1;
        } else if (!held) return;
        else if (!(in.page_held & 4)) {
            if (!active && !in.shift) in.page_key = 3;
            if (active) in.turn_count = 0;
            reset();
            return;
        } else if (held < 250001) held += in.elapsed_us;
        if (held >= 250001 || in.turn_count) active = true;
        if (!active) return;
        for (u32 i = 0; i < in.turn_count; ++i) {
            const control::Turn& turn = in.turns[i];
            const u32 knob = turn.slot & 3;
            if (turn.reserved != 1) continue;
            // Aux 4 uses the same stored parameters as the mixer. The
            // audio stage reads all four sends and guards capture.
            const u32 index = 20 + knob;
            const opxy::i64 next = opxy::i64(base(11, index)) + opxy::i64(turn.direction) * 65536;
            const i32 value = next < 0 ? 0 : next > 0x7fffffff ? 0x7fffffff : i32(next);
            param_set(kProject, 11, index, value);
        }
        in.turn_count = 0;
    }
    void draw(i32 elapsed);
};
TapeSends tape_sends;
void TapeSends::draw(i32 elapsed) {
    using input_monitor_popup::Popup;
    static Popup panel;
    static bool constructed, bound;
    if (!constructed) {
        stock<void(Popup*,u32,const char*)>(OPXY_STOCK(8d520844))(&panel, 0, "fx_send.svg");
        constructed = true;
    }
    if (!panel.svg) stock<void(Popup*)>(OPXY_STOCK(8d520ce0))(&panel);
    if (!panel.svg) return;
    if (!bound) { stock<void(Popup*)>(OPXY_STOCK(8d53b04c))(&panel); bound = true; }
    if (!visible) { stock<void(Popup*)>(OPXY_STOCK(8d53adc4))(&panel); visible = true; }
    const void* doc = panel.svg;
    panel.svg = nullptr;
    stock<void(Popup*,i32)>(OPXY_STOCK(8d53ae00))(&panel, elapsed);
    panel.svg = doc;
    for (u32 i = 0; i < 4; ++i) {
        const i32 raw = shown(11,20+i);
        const u32 amount = raw <= 0 ? 0 : (u32(raw >> 15) * 99 + 32768) >> 16;
        const char text[] = {char('0'+amount/10),char('0'+amount%10),0};
        if (panel.values[i]) set_text(panel.values[i], raw > 0 ? text : "no send");
    }
    stock<void(Popup*,u32)>(OPXY_STOCK(8d51fe1c))(&panel, 0);
}
u32 tape_filter_choice;
void forget_filter_menu() {
    tape_filter_open = false;
    tape_filter_choice = 0;
}
void choose_filter(void*, u32 index) {
    if (tape_filter_open && index < 6) tape_filter_choice = 0x100u + tape_filter_models[index];
}
void cancel_filter(void*) { forget_filter_menu(); }
void show_filter_menu(u32 model) {
    static const char* const names[] = {"dynamic", "ladder", "svf", "z hipass", "z lowpass", "off"};
    u32 row = 0;
    while (row < 6 && tape_filter_models[row] != model) ++row;
    if (!tape_filter_open && row < 6)
        tape_filter_open = tape_filters.open("filter", names, 6, row,
            {nullptr, choose_filter, cancel_filter, nullptr}, 11);
}
#endif
/// Tracks whether timed applies during auxiliary controller overlays and note routing.
bool timed[control::all_tracks];
/// The core clock, 400 MHz, as cycles per microsecond, and the cycle count at the last tick, for each tick's
///     elapsed time.
const u32 kCyclesPerMicrosecond = 400;
/// Most recent cycles retained between calls.
u32 last_cycles;
// The input and GUI callbacks run on the same controller path. Keep each
// accepted event until the next GUI tick, in arrival order and bounded.
/// The input and GUI callbacks run on the same controller path.
control::InputNote pending_notes[control::input_note_capacity];
u32 pending_note_count, /**< Valid pending note entries in the adjacent storage. */
    pending_note_overflow, /**< Note overflow awaiting delivery to its owner. */
    pending_note_track = kNoTrack; /**< Track associated with pending note in this update. */
/// Note owner awaiting delivery to its owner.
const ControlMachine* pending_note_owner;
// GUI ticks so far, and the last encoder edit's parameter and tick. For
// kTurnTicks after it the edited parameter shows its base value.
/// GUI ticks so far, and the last encoder edit's parameter and tick.
const u32 kTurnTicks = 40;
u32 gui_ticks; ///< GUI ticks so far.
#ifdef OPXY_TAPE_HOST
// The audio-side voice table can still name the previous synth until the
// first note. Tape routes keys elsewhere, so that note may never arrive.
void publish_tape_host(u32 host) {
    static u32 previous = 0xffffffffu, sent;
    if (host == previous && gui_ticks - sent < 32) return;   // since the last: most ticks don't come here
    sdkTapeHost(host);
    previous = host;
    sent = gui_ticks;
}
#endif
u32 turned_track = kNoTrack, /**< Track associated with turned in this update. */
    turned_index, /**< Parameter last edited with an encoder. */
    turned_tick; /**< GUI tick at which the last edit occurred. */
/// The parameters a step's lock holds now, two words a track, and each one's value and song position
///     (ticks96) when last written.
u32 locked[control::tracks][2];
/// Fixed storage for lock value in auxiliary controller overlays and note routing.
i32 lock_value[control::tracks][control::track_parameters];
/// Fixed storage for lock at in auxiliary controller overlays and note routing.
u32 lock_at[control::tracks][control::track_parameters];
/// Stock pattern ticks per step at normal scale.
const u32 kStepTicks = 24;
/// @brief Unlock the current record for auxiliary controller overlays and note routing.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
void unlock(u32 track, u32 index) { locked[track][index / 32] &= ~(1u << (index % 32)); }
/// @brief Check the lock holds condition for auxiliary controller overlays and note routing.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Whether the lock holds check succeeded.
bool lock_holds(u32 track, u32 index) {
    return track < control::tracks && index < control::track_parameters && (locked[track][index / 32] >> (index % 32) & 1);
}
/// What each track's machine passed to its display last tick.
i32 shown_words[control::all_tracks][control::display_words];
u32 shown_tracks; ///< One bit per track whose shown_words a machine wrote and nothing has cleared since.

/// The notes the SDK started and has yet to end: track, pitch, the track of the machine that played it and
///     the time it has left.
OPXY_STOCK_AT(kController, 860c6adc);
/// Profile constant for note source in auxiliary controller overlays and note routing.
const u32 kNoteSource = 1;
// Stock's table of sounding notes holds 50, shared with the keyboard and the
// sequencer; its count is at controller + 0x3048. SDK notes start only while
// it holds fewer than 32, so the keyboard and sequencer always keep 18.
/// Stock's table of sounding notes holds 50, shared with the keyboard and the sequencer; its count is at
///     controller + 0x3048.
OPXY_STOCK_AT(kNoteTableCount, 860c9b24);
/// Profile constant for note table limit in auxiliary controller overlays and note routing.
const u32 kNoteTableLimit = 32;
/// State kept from the initial press until the matching release.
struct Held {
    u8 track, /**< Stock track index for this operation. */
        pitch, /**< Note identifier passed through stock routing. */
        host, /**< Track running the machine that submitted the change. */
        reserved; /**< Retain these bytes when copying a stock record. */
    u32 remaining_us; /**< Time until the scheduled release in microseconds. */
};
/// Input retained until its matching release.
Held held[control::held_capacity];
/// Valid held entries in the adjacent storage.
u32 held_count;
/// Tracks whether was playing applies during auxiliary controller overlays and note routing.
bool was_playing;
/// Fixed storage for input routes in auxiliary controller overlays and note routing.
u32 input_routes[control::all_tracks];
/// Set when a project loads: the old project's notes end on the next tick.
bool release_all;

/// The tracks whose machine takes its own turns, and the turns of the one track that had some since its
///     machine last ran.
bool owning[control::all_tracks];
/// Stock track index for this operation.
u32 turn_track = kNoTrack;
/// Encoder movements collected since the previous tick.
control::Turn turns[control::turn_capacity];
/// Valid encoder events in the active prefix.
u32 turn_count;

/// The tracks whose machine takes the keyboard on its page, the keys taken since it last ran, and the pitches
/// whose press it took (their releases follow).
bool owning_keys[control::all_tracks];
bool owning_track_keys[control::all_tracks]; ///< Overlay::own_track_keys, by track.
u8 keep_double[control::all_tracks]; ///< Overlay::keep_double_press, by track.
u32 double_ms[control::all_tracks]; ///< Overlay::double_press_ms (0: 330)
/// 1/2 press and release the track key. 3/4 first switch to the instrument bank.
u8 leave_due, leave_key; ///< leave_key: the queued key number of the track key to leave by.
u8 play_on[control::all_tracks]; ///< 1 + the instrument track the page's keyboard plays, 0: its own
control::Key keys[control::all_tracks][control::key_capacity]; ///< What Input::keys gets next tick, by track.
u32 key_count[control::all_tracks]; ///< How many of them.
u8 note_source[128]; ///< Where the press in taken or played came from (key_source).
u8 taken[128]; ///< track + 1 that took a pitch's press, 0: none
signed char play_octaves[control::all_tracks]; ///< Overlay::play_octaves, by track.
u8 played_pitch[128]; ///< Note-offs follow the press through page and octave changes.
u8 played[128]; ///< 1 + the track a pitch's press was moved to, 0: none
u8 played_by[128]; ///< 1 + the page's track that moved it (its input gets the press and release too)
/// kNoTrack until a track no control machine runs on is selected (Input::last_instrument).
u32 last_instrument = control::all_tracks;
/// Keyboard routing excludes control machines. Navigation remembers those tracks too.
u32 current_instrument = kNoTrack;
u32 previous_instrument = kNoTrack; ///< The instrument track selected before it.
bool return_on_instrument[control::tracks]; ///< Overlay::return_on_instrument, by track.
bool instrument_taken; ///< The page took the instrument key's press, so its release too.
u32 return_from = kNoTrack; ///< The track whose page the user is leaving for the instrument before.
const u32 kInstrumentKey = 2; ///< KSynth, the top-left 1-8 key
const u32 kAuxKey = 3; ///< The aux tracks' key, right of it.
const u32 kAuxScreen = 1; ///< kScreen while the aux tracks show.
/// The aux tracks selected last, for going back from an aux page that takes the track keys
/// (Overlay::own_track_keys). Such a page counts only until its first overlay, hence the one before it too.
u32 last_aux = control::tracks;
u32 previous_aux = control::tracks; ///< The aux track before last_aux. Both Brain, the first, until others were.
bool aux_taken; ///< The SDK took the aux key's press, so its release too.
/// The player key. Its press shows screen 8 for the selected track, an aux track too (8c092628's case 0x16); with
/// Shift it lists that track's players (8c092304's).
const u32 kPlayerKey = 22;
/// Stock's track selection without a screen change (8c091d6c), as its instrument and aux keys make it: the track, then 0.
OPXY_STOCK_AT(kSelectTrack, 8c091d6c);
/// @brief Follow the instrument track selected.
/// @param track The track selected now.
void remember_instrument(u32 track) {
    if (track >= control::tracks || track == current_instrument || word(kScreen) != 0 || word(kProjectLoading)) return;
    previous_instrument = current_instrument;
    current_instrument = track;
}
/// @brief Follow the aux track selected.
/// @param track The track selected now.
void remember_aux(u32 track) {
    if (track < control::tracks || track >= control::all_tracks || track == last_aux || word(kScreen) != kAuxScreen ||
        word(kProjectLoading) || owning_track_keys[track]) return;
    previous_aux = last_aux;
    last_aux = track;
}
/// @brief Whether `track` counts as the keyboard's previous instrument.
/// @param track The track.
/// @return True for an instrument track no control machine runs on.
bool plain_instrument(u32 track);
/// The page keys M1..M4 (stock's queued keys 6..9, the codes the instrument and aux controllers' key handlers get:
/// aux_tracks.cpp sdk_aux_key) on a page that takes them (Overlay::own_page_keys): 1 + the track
/// whose page took each one's press, 0: stock's.
const u32 kPageKeyFirst = 6;
const u32 kPageKeys = 4; ///< How many page keys.
/// E1..E4's presses, queued keys 10..13 (the key table's entries 4..7, as the click and Shift-press
/// paths read them: docs/abi-1.2.1.md), on a page that takes them (Overlay::own_encoder_keys).
const u32 kEncoderKeyFirst = 10;
const u32 kEncoderKeys = 4; ///< How many encoder keys.
bool owning_encoder_keys[control::all_tracks]; ///< Overlay::own_encoder_keys, by track.
u8 encoder_key_taken[kEncoderKeys]; ///< 1 + the track whose page took each one's press, 0: stock's.
u8 owning_page_keys[control::all_tracks]; ///< Overlay::own_page_keys, by track.
u32 native_filter_track = kNoTrack; ///< The track showing stock's filter page at its page's request.
u32 shifted_page_track = kNoTrack; ///< The track whose page took Shift + M1.
u8 page_key_taken[kPageKeys]; ///< 1 + the track whose page took each one's press, 0: stock's.
/// The track keys (stock's queued key numbers, track 1..8) and what became of each press: 1 + the track whose page
/// took it, 0: stock's. The time of each one's last press taken, for the double press.
const u32 kTrackKeys[8] = {14, 15, 16, 17, 18, 19, 20, 21};   // 1.2.1: 8c092628 / 8c092304 cases 0xe..0x15, table 8400b6d8
u8 track_key_taken[8]; ///< 1 + the track whose page took each one's press, 0: stock's.
/// Record (stock's queued key 50) on a page that takes it: 1 + the track whose page took its press, 0: stock's.
/// keys_hooked: a queued key reached the hook this boot (Input::record_key_owned).
const u32 kRecordKey = 50;
bool owning_record_key[control::all_tracks]; ///< Overlay::own_record_key, by track.
u8 record_key_taken; ///< 1 + the track whose page took its press, 0: stock's.
bool take_record_play[control::all_tracks]; ///< Overlay::take_record_play, by track.
const u32 kFirstStep = 56; ///< Stock's queued key number of step 1.
const u32 kStepCount = 16; ///< How many step keys.
bool own_steps[control::all_tracks]; ///< Overlay::own_steps, by track.
bool step_cancel[control::all_tracks]; ///< A step's release was lost: the page is told next tick.
opxy::u16 step_lights[control::all_tracks]; ///< Overlay::step_lights, by track.
opxy::u16 step_focus[control::all_tracks]; ///< Overlay::step_focus, by track.
opxy::u16 step_red[control::all_tracks]; ///< Overlay::step_red, by track.
/// Who has a step key's press, which keeps its repeats and release: nobody, stock or the page.
const u8 step_up = 0;
const u8 step_stock = 1; ///< Stock has it.
const u8 step_page = 2; ///< The page has it.
u8 step_owner[kStepCount]; ///< Whose each step key's press is.
/// Play (stock's queued key 51: the shifted handler 8c092304 passes it to its default, which does nothing; the
/// unshifted 8c092628 starts the sequencer, table 8400b824 case 0x33 at 8c0929b8) on a page that takes it, as
/// Record; and a Play the SDK hands stock for a page (Overlay::play): 1 its press is due (this tick), 2 its release
/// (the next tick); then play_waiting while the SDK waits to see the sequencer play (play_since, stock's
/// milliseconds), pressing again after play_retry_ms up to play_tries presses (play_presses), then telling the page
/// (play_refused: 1 + its track, for its next tick). play_for: 1 + the track that asked.
const u32 kPlayKey = 51;
u8 owning_play_key[control::all_tracks]; ///< what the page asked (Overlay::own_play_key): 0, 1 take, 2 watch
u8 play_key_taken; ///< 1 + the track whose page got its press, 0: stock's alone.
u8 play_key_watched; ///< play_key_watched: the press taken was only watched (stock has it too)
u8 play_due; ///< What is due of a Play handed to stock: 1 its press, 2 its release.
u8 play_waiting; ///< Waiting to see the sequencer play.
u8 play_presses; ///< Presses handed to stock so far.
u8 play_for; ///< 1 + the track that asked.
u8 play_refused; ///< 1 + the track to tell that it was given up.
u32 play_since; ///< Stock's milliseconds at the last press.
/// Stop (stock's queued key 52: 8c092628's case 0x34, 8c092a50, stops the sequencer through 8d597d00 unless Record
/// is held) on a page that takes it while the sequencer is stopped.
const u32 kStopKey = 52;
bool owning_stop_key[control::all_tracks]; ///< Overlay::own_stop_key, by track.
u8 stop_key_taken; ///< 1 + the track whose page took its press, 0: stock's.
/// Minus and plus (stock's queued keys 53 and 54: 8c092628's cases 0x35 and 0x36, the keyboard's octave; shifted,
/// 8c092304's) on a page that takes them (Overlay::own_octave_keys), as Stop without the
/// sequencer's condition: 1 + the track whose page took each one's press, 0: stock's.
const u32 kMinusKey = 53;
const u32 kPlusKey = 54; ///< Plus, likewise.
bool owning_octave_keys[control::all_tracks]; ///< Overlay::own_octave_keys, by track.
u8 octave_key_taken[2]; ///< 1 + the track whose page took each one's press, 0: stock's.
/// Stock's Shift state (the byte 8d51f184 reads), which only Shift's own press and release set, through 8d51f198.
OPXY_STOCK_AT(kShiftSet, 8d51f198);
/// Stock's queued-key handler (key, value 0x7f or 0, time: the high word, then the low, as the key scanner
/// 8d5b2d90 queues it) and its clock (64-bit microseconds through a pointer, as the extensions' router reads it).
OPXY_STOCK_AT(kKeyHandler, 8c0b5d58);
OPXY_STOCK_AT(kClock, 8d5be3a0); ///< Stock's clock.
/// @brief Hand stock a queued key.
/// @param key Its number.
/// @param pressed Its press, or its release.
void stock_key(u32 key, bool pressed) {
    __UINT64_TYPE__ now = 0;
    stock<void(__UINT64_TYPE__*)>(kClock)(&now);
    const u32 event[4] = {key, pressed ? 0x7fu : 0u, static_cast<u32>(now >> 32), static_cast<u32>(now)};
    stock<void(const u32*)>(kKeyHandler)(event);
}
/// A key handed to stock as if Shift were up: stock sends a shifted Play to a handler that ignores it.
/// @param key Its number.
/// @param pressed Its press, or its release.
void stock_key_unshifted(u32 key, bool pressed) {
    const bool shifted = shift_held();
    if (shifted) stock<void(u32)>(kShiftSet)(0);
    stock_key(key, pressed);
    if (shifted) stock<void(u32)>(kShiftSet)(1);
    opxy::platform::control_ready_forget();   // a key can change a track's pattern
}
/// @brief Whether the sequencer plays or is about to.
/// @return True while it does.
bool sequencer_playing() { return byte(kPlaying) || byte(kPlaying + 1); }
bool keys_hooked; ///< A queued key reached the hook this boot (Input::record_key_owned).
OPXY_STOCK_AT(kMilliseconds, 8d5be290); ///< stock: milliseconds since boot (u64), as the telemetry wire reads it
u32 track_key_time[8]; ///< The time of each one's last press taken, for the double press.
/// @brief Keep a key for a page's next tick; one past the capacity is dropped.
/// @param t The page's track.
/// @param k The key.
void queue_key(u32 t, const control::Key& k) { if (key_count[t] < control::key_capacity) keys[t][key_count[t]++] = k; }
const ControlMachine* owner(u32 track);
/// @brief Whether a track's machine shows its page.
/// @param t The track.
/// @return True while the page is on the screen and its machine runs there.
bool page_shown(u32 t) {
    // The auxiliary screen can still report the previous instrument selection during a transition.
    if (t >= control::all_tracks || word(kScreen) > (t < control::tracks ? 0u : 1u) || word(kProjectLoading)) return false;
    if (t < control::tracks && return_on_instrument[t] && (word(kInstrumentPage) || leave_due == 1)) return false;
    return hosts[t] && owner(t) == hosts[t];
}
/// The player key on an aux page whose keyboard plays an instrument track (Overlay::play_keys_on): that track is
/// selected first, so stock shows its player, not the aux track's, whose player plays nothing. With Shift its page
/// opens under the list, so closing the list leaves an instrument's page showing. Stock still gets the key.
/// @param event Its number, its value (0 on release) and its time.
void player_key(const u32* event) {
    const u32 selected = byte(kSelectedTrack);
    if (!event[1] || selected < control::tracks || !page_shown(selected) ||
        !play_on[selected] || owning_keys[selected]) return;
    stock<void(u32, u32)>(kSelectTrack)(play_on[selected] - 1u, 0);
    if (!shift_held()) return;
    stock_key_unshifted(kPlayerKey, true);
    stock_key_unshifted(kPlayerKey, false);
}
}

/// Retained SDK aux for auxiliary controller overlays and note routing.
opxy::platform::AuxService sdk_aux;

// A machine that takes over aux tracks runs there only: on tracks 1-8 (from a
// project or preset that names its engine) it is not a control machine and does
// not count as a copy.
namespace {
/// Whether control_ready may keep what it finds: only inside sdk_gui_tick.
bool ready_kept;
/// The machines (by row, the first 32) found in place since the last control_ready_forget().
u32 ready_rows;
/// Each track's engine as last looked up, kept as ready_rows is.
u32 seen_engines[control::tracks];
/// Each track's pattern, likewise.
u32 seen_blocks[control::all_tracks];
/// One bit per track whose engine was looked up.
u32 engines_seen;
/// One bit per track whose pattern was.
u32 blocks_seen;
/// @brief Keeps control_ready's findings until the end of the scope.
struct ReadyScope {
    /// @brief Start keeping findings, with none yet.
    ReadyScope() { ready_kept = true; ready_rows = engines_seen = blocks_seen = 0; }
    /// @brief Stop keeping them.
    ~ReadyScope() { ready_kept = false; }
};
}
// The check compares the whole registered record, and the tick asks for the same few machines many times over.
bool opxy::platform::control_ready(const ControlMachine& m) {
    const u32 row = static_cast<u32>(&m - sdk_control_machines);
    if (!ready_kept || row >= 32) return m.ready() == 1;
    if (ready_rows >> row & 1) return true;
    if (m.ready() != 1) return false;
    ready_rows |= 1u << row;
    return true;
}
void opxy::platform::control_ready_forget() { ready_rows = engines_seen = blocks_seen = 0; }
u32 opxy::platform::instrument_engine(u32 track) {
    if (!ready_kept || track >= control::tracks) return track_engine(track);
    if (!(engines_seen >> track & 1)) {
        seen_engines[track] = track_engine(track);
        engines_seen |= 1u << track;
    }
    return seen_engines[track];
}
u32 opxy::platform::track_block(u32 track) {
    const auto look = stock<u32(u32)>(OPXY_STOCK(8d587708));
    if (!ready_kept || track >= control::all_tracks) return look(track);
    if (!(blocks_seen >> track & 1)) {
        seen_blocks[track] = look(track);
        blocks_seen |= 1u << track;
    }
    return seen_blocks[track];
}
u32 opxy::platform::control_engine(u32 track) {
    if (track >= control::tracks) return sdk_aux.engine ? sdk_aux.engine(track) : 0;
    const u32 engine = instrument_engine(track);
    for (u32 i = 0; engine && i < sdk_control_machine_count; ++i)
        if (sdk_control_machines[i].aux && sdk_control_machines[i].engine() == engine) return 0;
    return engine;
}

namespace {
/// The caller already resolved this slot to an AUX machine. Registered AUX
/// engines cannot match instrument tracks. Still reject any other AUX copy.
/// Do not cache this result across callbacks, guards or commit boundaries.
/// @param host Index of the candidate AUX track.
/// @param engine Engine number resolved for that track.
/// @return Whether a competing AUX copy exists.
bool anotherAux(u32 host, u32 engine) {
    for (u32 t = control::tracks; t < control::all_tracks; ++t)
        if (t != host && control_engine(t) == engine) return true;
    return false;
}

/// @brief Identity that must still match before reusing this record.
/// @param track Zero-based stock track index.
/// @return Borrowed pointer, null if no matching record is available.
const ControlMachine* owner(u32 track) {
    const u32 engine = control_engine(track);
    if (!engine) return nullptr;
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        if (m.engine() == engine) {
            if (!control_ready(m)) return nullptr;
            if (m.unique) {
                const bool duplicate = m.aux && track >= control::tracks ?
                    anotherAux(track, engine) : sdk_control_copies(track) > 1;
                if (duplicate) return nullptr;
            }
            return &m;
        }
    }
    return nullptr;
}
bool plain_instrument(u32 track) {
    if (track >= control::tracks) return false;
    const u32 engine = control_engine(track);
    for (u32 i = 0; engine && i < sdk_control_machine_count; ++i)
        if (sdk_control_machines[i].engine() == engine) return false;   // a copy too (two of a unique machine)
    return true;
}
#ifdef OPXY_INSTRUMENT_SCREEN
/// One active provider for all eight instruments. The lowest eligible AUX slot wins.
struct ScreenProvider {
    const ControlMachine* machine; ///< Registered machine, null when withdrawn.
    u32 host; ///< Zero-based AUX index.
    opxy::track_control::InstrumentScreen hooks; ///< GUI callbacks retained until the next tick.
};
/// Provider visible to the compositor between ticks.
ScreenProvider activeScreen{};
/// Scratch registration. Only the current control callback can submit an offer.
opxy::track_control::InstrumentScreen* collectingScreen;

/// @brief Receive the opted-in controller's callback pair during control().
/// @param screen Callbacks copied before the caller returns.
extern "C" void sdk_control_offer_screen(const opxy::track_control::InstrumentScreen& screen) {
    if (collectingScreen) *collectingScreen = screen;
}

/// @brief Change providers and release the old selection before the next draw.
/// @param next Winner of the last tick, or an empty provider on withdrawal.
void bindScreen(const ScreenProvider& next);

#ifdef OPXY_INSTRUMENT_INPUT
/// One queue for the compositor winner, independent of ordinary AUX turns.
InstrumentPanel panel{};
constexpr u32 trackTapLimit = 150000u * kCyclesPerMicrosecond;

/// @return Whether the machine that earned the display is still available.
bool currentProvider() {
    return activeScreen.machine && activeScreen.hooks.input.claim && !word(kProjectLoading) &&
           word(OPXY_STOCK(840a0524)) && owner(activeScreen.host) == activeScreen.machine && !muted(activeScreen.host);
}

/// @param code Physical key code.
/// @param pressed True for a press or repeat.
/// @param pairedOnly True before chord dispatch, false on the normal forward path.
/// @return Whether to consume this key.
bool panelKey(u32 code, bool pressed, bool pairedOnly) {
    // A modifier can go down and up entirely inside an encoder press.
    // Let the panel disarm a pending click without claiming the modifier.
    const auto& input = activeScreen.hooks.input;
    const bool timeEdge = !pairedOnly && code >= 14 && code <= 21 && input.activeTrackTap;
    return panel.key(code, pressed, pairedOnly, code >= 6 && code <= 21 && currentProvider(),
                     input, timeEdge ? opxy::benchmark::cycles() : 0u, trackTapLimit);
}

/// @param track Zero-based instrument.
/// @param index Stock track word or physical position.
/// @param values Native motion and detents.
/// @param physical True on the sample-page path.
/// @return Whether the controller claimed this movement.
bool panelTurn(u32 track, u32 index, const i32* values, bool physical) {
    return panel.turn(track, index, values, physical, currentProvider());
}

/// @param track Candidate instrument, empty off the instrument pages.
/// @param shown True only if the compositor accepted the registered page.
void decidePanel(opxy::core::Optional<opxy::hardware::InstrumentTrack> track, bool shown) {
    panel.select(shown ? activeScreen.hooks.input : opxy::track_control::InstrumentInput{});
    activeScreen.hooks.selected(track, shown);
}
#endif

/// @brief Revalidate the AUX assignment at frame time, even between GUI ticks.
/// @param selected Source page, or zero when outside the compositor table.
/// @param offer Frame-local response. A zero page leaves the stock traversal intact.
void offerScreen(u32 selected, InstrumentOffer& offer) {
    if (word(kProjectLoading) || !word(OPXY_STOCK(840a0524)) ||
        owner(activeScreen.host) != activeScreen.machine || muted(activeScreen.host)) {
        bindScreen({});
        return;
    }
    const u32 track = selected_track();
    offer.selected = activeScreen.hooks.selected;
#ifdef OPXY_INSTRUMENT_INPUT
    const auto& inputHooks = activeScreen.hooks.input;
    if (inputHooks.claim) offer.selected = decidePanel;
    // Instrument also clears a latch from M4, which cannot itself present a HUD.
    if (inputHooks.claim && inputHooks.dismiss && stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(2)) inputHooks.dismiss();
#endif
    if (track >= control::tracks) return;
    offer.track = opxy::hardware::InstrumentTrack::fromNumber(track + 1);
    if (!selected || selected == activeScreen.machine->page_id()) return;
    const auto* top = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    if (!top) return;
#ifdef OPXY_INSTRUMENT_INPUT
    // Only the identified held-track menu can stand in for the instrument controller.
    const bool menu = selected == kTrackMenuPage && inputHooks.claim;
    if (!*top || *top == kPlayerController || *top == kAuxControllerVtable) return;
    if (*top != kInstrumentController && !menu) return;
    if (menu) panel.menuController(*top);
#else
    if (*top != kInstrumentController) return;
#endif
    const u32 module = word(kInstrumentPage);
    if (module > 2) return;
    const auto key = stock<u32(u32)>(OPXY_STOCK(8d5b7d7c));
    const u32 firstTrackKey = 14;
    const u32 instrumentKey = 2;
    u32 held = 0;
    for (u32 t = 0; t < control::tracks; ++t)
        if (key(firstTrackKey + t)) held |= 1u << t;
    const opxy::track_control::InstrumentFrame frame{
        offer.track.value(), static_cast<opxy::hardware::Module>(module + 1), selected, held,
        shift_held(), key(static_cast<u32>(opxy::hardware::Key::Metronome)) != 0, key(instrumentKey) != 0};
#ifdef OPXY_INSTRUMENT_INPUT
    if (inputHooks.claim && (!panel.eligible(frame) || (menu && !held))) return;
#endif
    if (!activeScreen.hooks.request(frame)) return;
#ifdef OPXY_INSTRUMENT_INPUT
    if (inputHooks.claim && held && inputHooks.hideTrackMenu) offer.hideTrackMenu = inputHooks.hideTrackMenu();
    if (menu && !offer.hideTrackMenu) return;
#endif
    offer.page = activeScreen.machine->page_id();
}

void bindScreen(const ScreenProvider& next) {
#ifdef OPXY_INSTRUMENT_INPUT
    const auto& previous = activeScreen.hooks.input;
    const auto& incoming = next.hooks.input;
#endif
    if (activeScreen.machine == next.machine && activeScreen.host == next.host &&
#ifdef OPXY_INSTRUMENT_INPUT
#ifdef OPXY_INSTRUMENT_MAPPING
        previous.layout == incoming.layout && previous.bankButton.hasValue() == incoming.bankButton.hasValue() &&
        (!previous.bankButton || previous.bankButton.value() == incoming.bankButton.value()) &&
#endif
        previous.claim == incoming.claim && previous.receive == incoming.receive &&
        previous.cancel == incoming.cancel && previous.hideTrackMenu == incoming.hideTrackMenu &&
        previous.dismiss == incoming.dismiss && previous.activeTrackTap == incoming.activeTrackTap &&
        previous.tapStage == incoming.tapStage &&
#endif
        activeScreen.hooks.request == next.hooks.request && activeScreen.hooks.selected == next.hooks.selected) return;
#ifdef OPXY_INSTRUMENT_INPUT
    if (activeScreen.machine) panel.withdraw();
    if (previous.activeTrackTap && previous.dismiss &&
        (activeScreen.machine != next.machine || activeScreen.host != next.host ||
         previous.activeTrackTap != incoming.activeTrackTap)) previous.dismiss();
#endif
    if (activeScreen.hooks.selected) activeScreen.hooks.selected({}, false);
    activeScreen = next;
    sdk_instrument_screen = next.machine ? offerScreen : nullptr;
}
#endif

/// @brief Drop pending input after delivery or a change of owner.
void clear_input_notes() {
    pending_note_count = pending_note_overflow = 0;
    pending_note_track = kNoTrack;
    pending_note_owner = nullptr;
}
/// @brief Capture a note transition within the per-tick limit.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param velocity Note attack intensity.
/// @param pressed Enable the pressed path for this call.
void receive_input_note(u32 track, u32 pitch, u32 velocity, bool pressed) {
    if (word(kProjectLoading) || track >= control::all_tracks || pitch > 127 || velocity > 127 || selected_track() != track) return;
    const ControlMachine* m = owner(track);
    if (!m || !m->input_notes) return;
    if (pending_note_track != track || pending_note_owner != m) {
        clear_input_notes();
        pending_note_track = track;
        pending_note_owner = m;
    }
    if (pending_note_count == control::input_note_capacity) { pending_note_overflow = 1; return; }
    pending_notes[pending_note_count++] = {static_cast<u8>(pitch), static_cast<u8>(velocity), pressed, 0};
}
/// @brief Resolve find for auxiliary controller overlays and note routing.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Borrowed pointer, null if no matching record is available.
Applied* find(u32 track, u32 index) {
    for (u32 i = 0; i < applied_count; ++i)
        if (applied[i].track == track && applied[i].index == index) return &applied[i];
    return nullptr;
}

#ifdef OPXY_GUARDED_EDITS
} // namespace
#include "GuardedEdits.inc"
namespace {
using opxy::detail::guards;
#endif

/// @brief Applies the stored writes of the machine on host: in range, not on its own track, in order.
/// @param host Host operations supplied to the callback.
void store(u32 host) {
    for (u32 i = 0; i < overlay.stored_count; ++i) {
#ifdef OPXY_GUARDED_EDITS
        if (guards.finish(i)) continue;
#endif
        const control::Entry& e = overlay.stored[i];
        if (e.track >= control::tracks || e.index >= control::track_parameters || e.track == host) continue;
#ifdef OPXY_GUARDED_EDITS
        guards.edited(e.track, e.index);
#endif
        const i32 value = e.value < 0 ? 0 : e.value;
        *at<i32>(stock<u32(u32)>(OPXY_STOCK(8d587708))(e.track) + 0x3864 + e.index * 4) = value;
        if (lock_holds(e.track, e.index)) continue;
        param_set(kProject, e.track, e.index, value);
        opxy::platform::control_stock_set(e.track, e.index, value);
    }
}

// Adds the overlay of the machine on `host`: entries in range and not on its
// own track; a later entry, or a later track's, replaces one for the same parameter.
/// @brief Apply the accepted changes to the current track snapshot.
/// @param host Host operations supplied to the callback.
void merge(u32 host) {
    for (u32 i = 0; i < overlay.count; ++i) {
        const control::Entry& e = overlay.entries[i];
        if (e.track >= control::tracks || e.index >= control::track_parameters || e.track == host) continue;
        Wanted* w = nullptr;
        for (u32 j = 0; j < wanted_count && !w; ++j)
            if (wanted[j].track == e.track && wanted[j].index == e.index) w = &wanted[j];
        if (!w) {
            if (wanted_count >= kAppliedCapacity) continue;
            w = &wanted[wanted_count++];
            w->track = e.track;
            w->index = e.index;
        }
        w->owner = static_cast<u8>(host);
        w->value = e.value < 0 ? 0 : e.value;
    }
}

/// @brief Handle note on during auxiliary controller overlays and note routing.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param velocity Note attack intensity.
void note_on(u32 track, u32 pitch, u32 velocity) {
    const __UINT64_TYPE__ now = stock<__UINT64_TYPE__(u32)>(OPXY_STOCK(8d59357c))(kController);
    stock<void(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, const void*)>(OPXY_STOCK(8d595738))(
        kController, track, pitch, 0xf0, 0, velocity, 0, kNoteSource, static_cast<u32>(now),
        static_cast<u32>(now >> 32), 0, nullptr);
}
/// @brief Ends held note i; the last held note takes its place.
/// @param i Zero-based iteration position.
void release(u32 i) {
    stock<void(u32, u32, u32, u32, u32, const void*)>(OPXY_STOCK(8d595420))(kController, held[i].track, held[i].pitch,
                                                                  kNoteSource, 0, nullptr);
    held[i] = held[--held_count];
}
/// @brief Stop active notes associated with a departing controller.
/// @param host Host operations supplied to the callback.
void release_host(u32 host) {
    for (u32 i = held_count; i-- > 0;)
        if (held[i].host == host) release(i);
}
/// @brief Release held notes on the previous input destination.
/// @param host Host operations supplied to the callback.
void release_routed(u32 host) {
    for (u32 i = held_count; i-- > 0;)
        if (held[i].host == host && held[i].reserved) release(i);
}
/// @brief Advance scheduled note durations and release expired notes.
/// @param us Elapsed time in microseconds.
void age_notes(u32 us) {
    for (u32 i = held_count; i-- > 0;) {
        if (held[i].reserved) continue;
        if (held[i].remaining_us <= us) release(i);
        else held[i].remaining_us -= us;
    }
}
// Starts the notes of the machine on `host`.
/// @brief Forward accepted note requests to the target instrument.
/// @param host Host operations supplied to the callback.
void play_notes(u32 host) {
    const u32 count = overlay.note_count < control::note_capacity ? overlay.note_count : control::note_capacity;
    for (u32 n = 0; n < count; ++n) {
        const control::Note& note = overlay.notes[n];
        if (note.track >= control::tracks || note.pitch > 127 || !note.velocity || note.velocity > 127 ||
            !note.length_us)
            continue;
        for (u32 i = 0; i < held_count; ++i) {
            if (held[i].host == host && held[i].track == note.track && held[i].pitch == note.pitch) {
                release(i);
                break;
            }
        }
        if (held_count >= control::held_capacity || byte(kNoteTableCount) >= kNoteTableLimit) continue;
        note_on(note.track, note.pitch, note.velocity);
        Held& h = held[held_count++];
        h.track = note.track;
        h.pitch = note.pitch;
        h.host = static_cast<u8>(host);
        h.reserved = 0;
        h.remaining_us = note.length_us < control::longest_note_us ? note.length_us : control::longest_note_us;
    }
}
// Route accepted presses and releases using the same bounded stock note pool.
/// @brief Resolve the current destination for live input.
/// @param host Host operations supplied to the callback.
/// @param route Destination selected for this message.
void route_input(u32 host, u32 route) {
    if (route > control::tracks) route = 0;
    if (selected_track() != host || input.muted || !route || input.note_overflow) {
        release_routed(host);
        input_routes[host] = 0;
        return;
    }
    if (input_routes[host] != route) release_routed(host);
    input_routes[host] = route;
    for (u32 n = 0; n < input.note_count; ++n) {
        const control::InputNote& note = input.notes[n];
        for (u32 i = held_count; i-- > 0;)
            if (held[i].host == host && held[i].reserved && held[i].pitch == note.pitch) release(i);
        if (!note.pressed || !note.velocity) continue;
        const u32 target = route - 1;
        bool occupied = false;
        for (u32 i = 0; i < held_count; ++i)
            if (held[i].track == target && held[i].pitch == note.pitch) occupied = true;
        if (occupied || held_count >= control::held_capacity || byte(kNoteTableCount) >= kNoteTableLimit) continue;
        note_on(target, note.pitch, note.velocity);
        held[held_count++] = {static_cast<u8>(target), note.pitch, static_cast<u8>(host), 1, 0};
    }
}

}
/// The extensions' live-note hooks (extension_stock.cpp), before stock plays a keyboard key: 1 when the selected
/// track's machine takes the keyboard on its page (aux_tracks.cpp sdk_aux_page: its page; screen 0/1: the
/// instrument/aux screen, nothing over it), so the key plays nothing. A release follows its press.
/// @param to The instrument track.
/// @param note The key.
/// @return sdk_control_key_offer's answer for a key that plays on that track.
static u32 preview_route(u32 to, u32 note) {
    const u32 pitch = played_pitch[note];
    return 0x100u | to | (pitch == note ? 0u : (pitch + 1u) << 16);
}
/// @brief Where a live note comes from, so a release ends only its own source's press.
/// @param event The hook's: null for the device's keys, a MIDI-in note's message from its fifth byte on
///     (stock 8d58e4a4 and 8d58e44a pass message + 4 for a press and a release alike).
/// @return 0 for the device's keys, 1 + the MIDI channel for MIDI-in.
static u8 key_source(const void* event) {
    return event ? static_cast<u8>(1 + (static_cast<const u8*>(event)[-4] & 15)) : 0;
}
/// @brief A keyboard key, before stock plays it (TrackControl.hpp).
/// @param track The track it is for: the selected one, or the one a MIDI channel plays.
/// @param note The key.
/// @param pressed Its press, or 0 for its release.
/// @param event Null for the device's keys; a MIDI-in note's message, 4 bytes on.
/// @return 0 for stock, 1 when the page took it, or where it plays.
extern "C" u32 sdk_control_key_offer(u32 track, u32 note, u32 pressed, const void* event) {
    if (note >= 128) return 0;
    const u8 source = key_source(event);
    if (!pressed && note_source[note] != source) return 0;
    if (!pressed && played[note]) {
        const u32 to = played[note] - 1u;
        played[note] = 0;
        if (played_by[note]) {
            queue_key(played_by[note] - 1u, control::Key{static_cast<u8>(note), static_cast<u8>((note + 120 - 53) % 24), 0,
                                                       static_cast<u8>(shift_held() ? 1 : 0)});
            played_by[note] = 0;
        }
        return preview_route(to, note);
    }
    if (!pressed) {
        const u32 holder = taken[note];
        if (!holder) return 0;
        taken[note] = 0;
        const u32 t = holder - 1;
        if (key_count[t] < control::key_capacity)
            keys[t][key_count[t]++] = control::Key{static_cast<u8>(note), static_cast<u8>((note + 120 - 53) % 24), 0,
                                                   static_cast<u8>(shift_held() ? 1 : 0)};
        return 1;
    }
    const u32 selected = byte(kSelectedTrack);
    if (plain_instrument(selected)) last_instrument = selected;
    // MIDI-in for another track isn't played on this page.
    if (source && track != selected) return 0;
    if (!page_shown(selected)) return 0;
    if (!owning_keys[selected]) {
        // The page's keyboard plays an instrument track: the note goes there, its release after it.
        if (!play_on[selected]) return 0;
        const u32 to = play_on[selected] - 1u;
        // Saturate in whole octaves, preserving the pitch class at MIDI limits.
        int pitch = int(note) + 12 * play_octaves[selected];
        while (pitch < 0) pitch += 12;
        while (pitch > 127) pitch -= 12;
        played_pitch[note] = static_cast<u8>(pitch);
        played[note] = static_cast<u8>(to + 1);
        note_source[note] = source;
        // The page sees the key too (it still plays): a press now, its release after it.
        played_by[note] = static_cast<u8>(selected + 1);
        queue_key(selected, control::Key{static_cast<u8>(note), static_cast<u8>((note + 120 - 53) % 24), 1,
                                         static_cast<u8>(shift_held() ? 1 : 0)});
        return preview_route(to, note);
    }
    taken[note] = static_cast<u8>(selected + 1);
    note_source[note] = source;
    if (key_count[selected] < control::key_capacity)
        keys[selected][key_count[selected]++] = control::Key{static_cast<u8>(note), static_cast<u8>((note + 120 - 53) % 24), 1,
                                                             static_cast<u8>(shift_held() ? 1 : 0)};
    return 1;
}

/// A queued key: a track key on a page that takes them arrives in its input instead of selecting a track; a second
/// plain press within a third of a second (and its release) goes to stock, unless the page keeps that key's double
/// press (Overlay::keep_double_press). A press with Shift held always stays with the page and starts no double press:
/// stock's Shift + track key does something else than leaving the page (on an aux page, its presets).
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
extern "C" u32 sdk_control_track_key(const u32* event) {
    if (!event) return 0;
    u32 index = 8;
    for (u32 i = 0; i < 8; ++i) if (kTrackKeys[i] == event[0]) index = i;
    if (index == 8) return 0;
    const bool pressed = event[1] != 0;
    if (!pressed) {
        const u32 holder = track_key_taken[index];
        if (!holder) return 0;
        track_key_taken[index] = 0;
        queue_key(holder - 1, control::Key{0, static_cast<u8>(control::track_key_position + index), 0,
                                           static_cast<u8>(shift_held() ? 1 : 0)});
        return 1;
    }
    if (track_key_taken[index]) return 1;   // a repeat
    const u32 selected = byte(kSelectedTrack);
    if (plain_instrument(selected)) last_instrument = selected;
    remember_instrument(selected);
    if (!page_shown(selected) || !owning_track_keys[selected]) return 0;
    if (shift_held() || (keep_double[selected] >> index & 1)) {
        track_key_time[index] = 0;
    } else {
        const u32 now = u32(stock<__UINT64_TYPE__(u32, u32)>(kMilliseconds)(0, 0));
        const u32 window = double_ms[selected] ? double_ms[selected] : 330;
        if (track_key_time[index] && now - track_key_time[index] < window) { track_key_time[index] = 0; return 0; }
        track_key_time[index] = now ? now : 1;
    }
    track_key_taken[index] = static_cast<u8>(selected + 1);
    queue_key(selected, control::Key{0, static_cast<u8>(control::track_key_position + index), 1,
                                     static_cast<u8>(shift_held() ? 1 : 0)});
    return 1;
}

/// A queued key, before the track keys: Record on a page that takes it arrives in its input, and stock never sees
/// it (1.2.1: Record is queued, not dispatched at once (8c0b6334 dispatches only keyboard keys 26..49 at once,
/// 8d5b8814), and stock handles a queued key only in 8c0b5d58, whose queue drain at 8c0b6184 is this hook's site:
/// its held-key list (8d5b8100) and controllers never get it, so its Record-held and recording state (the bytes
/// at 860c9b3b/860c9b3c that the step LEDs and Record + Play read) stay off).
/// Play on a page that takes it (Overlay::own_play_key), the same way: its press and release reach the page only.
/// A page that only watches Play (own_play_key 2) gets the same press and release while stock still gets both: the
/// sequencer starts as ever, and the page sees how long Play is held (and a Play with Shift held, which stock ignores).
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
u32 play_key(const u32* event) {
    const bool pressed = event[1] != 0;
    if (pressed) play_waiting = 0;   // the user's own Play: no more of the SDK's
    if (!pressed) {
        const u32 holder = play_key_taken;
        if (!holder) return 0;
        play_key_taken = 0;
        queue_key(holder - 1, control::Key{0, static_cast<u8>(control::play_key_position), 0,
                                           static_cast<u8>(shift_held() ? 1 : 0)});
        return play_key_watched ? 0 : 1;
    }
    if (play_key_taken) return play_key_watched ? 0 : 1;   // a repeat
    const u32 selected = byte(kSelectedTrack);
    if (!page_shown(selected) || !owning_play_key[selected]) return 0;
    play_key_taken = static_cast<u8>(selected + 1);
    play_key_watched = owning_play_key[selected] == 2 ? 1 : 0;
    if (take_record_play[selected] && !sequencer_playing()) {
        for (u32 i = 0; i < key_count[selected]; ++i) {
            const control::Key& k = keys[selected][i];
            if (k.position == control::record_key_position && k.pressed) play_key_watched = 0;
        }
    }
    queue_key(selected, control::Key{0, static_cast<u8>(control::play_key_position), 1,
                                     static_cast<u8>(shift_held() ? 1 : 0)});
    return play_key_watched ? 0 : 1;
}
/// Stop on a page that takes it (Overlay::own_stop_key), the same way, only while the sequencer is stopped at the
/// press: while it plays, stock stops it.
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
u32 stop_key(const u32* event) {
    play_waiting = 0;   // the user's Stop: the SDK presses Play no more
    const bool pressed = event[1] != 0;
    if (!pressed) {
        const u32 holder = stop_key_taken;
        if (!holder) return 0;
        stop_key_taken = 0;
        queue_key(holder - 1, control::Key{0, static_cast<u8>(control::stop_key_position), 0,
                                           static_cast<u8>(shift_held() ? 1 : 0)});
        return 1;
    }
    if (stop_key_taken) return 1;   // a repeat
    const u32 selected = byte(kSelectedTrack);
    if (!page_shown(selected) || !owning_stop_key[selected] || sequencer_playing()) return 0;
    stop_key_taken = static_cast<u8>(selected + 1);
    queue_key(selected, control::Key{0, static_cast<u8>(control::stop_key_position), 1,
                                     static_cast<u8>(shift_held() ? 1 : 0)});
    return 1;
}
/// Minus or plus on a page that takes them (Overlay::own_octave_keys), the same way: the page's only, press and
/// release, Shift held or not; stock's octave doesn't move.
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
u32 octave_key(const u32* event) {
    const u32 k = event[0] == kPlusKey ? 1 : 0;
    const u8 position = static_cast<u8>(k ? control::plus_key_position : control::minus_key_position);
    const bool pressed = event[1] != 0;
    if (!pressed) {
        const u32 holder = octave_key_taken[k];
        if (!holder) return 0;
        octave_key_taken[k] = 0;
        queue_key(holder - 1, control::Key{0, position, 0, static_cast<u8>(shift_held() ? 1 : 0)});
        return 1;
    }
    if (octave_key_taken[k]) return 1;   // a repeat
    const u32 selected = byte(kSelectedTrack);
    if (!page_shown(selected) || !owning_octave_keys[selected]) return 0;
    octave_key_taken[k] = static_cast<u8>(selected + 1);
    queue_key(selected, control::Key{0, position, 1, static_cast<u8>(shift_held() ? 1 : 0)});
    return 1;
}
/// M1..M4 on a page that takes them (Overlay::own_page_keys), the same way: the press goes to the page as its page
/// key (Input::page_key, through synth_pages.cpp's queue), its held state through Input::page_held. Shift + M1 normally opens the stock engine list.
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
u32 page_key_event(const u32* event) {
    const u32 k = event[0] - kPageKeyFirst;
    const bool pressed = event[1] != 0;
    if (!pressed) {
        const u32 holder = page_key_taken[k];
        if (!holder) return 0;
        page_key_taken[k] = 0;
        return 1;
    }
    if (page_key_taken[k]) return 1;   // a repeat
    const u32 selected = byte(kSelectedTrack);
    if (!page_shown(selected) || !(owning_page_keys[selected] & 1))
        return 0;
    const bool shifted = shift_held();
    if (k == 0 && shifted && !(owning_page_keys[selected] & 2))
        return 0;
    page_key_taken[k] = static_cast<u8>(selected + 1);
    shifted_page_track = shifted ? selected : kNoTrack;
    sdk_synth_queue_page_key(selected, k + 1);
    return 1;
}
/// E1..E4's presses on a page that takes them (Overlay::own_encoder_keys): press and release to the page, Shift held
/// or not; stock never sees them (no click on the release).
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
u32 encoder_key(const u32* event) {
    const u32 k = event[0] - kEncoderKeyFirst;
    const u8 position = static_cast<u8>(control::encoder_key_position + k);
    const bool pressed = event[1] != 0;
    if (!pressed) {
        const u32 holder = encoder_key_taken[k];
        if (!holder) return 0;
        encoder_key_taken[k] = 0;
        queue_key(holder - 1, control::Key{0, position, 0, static_cast<u8>(shift_held() ? 1 : 0)});
        return 1;
    }
    if (encoder_key_taken[k]) return 1;   // a repeat
    const u32 selected = byte(kSelectedTrack);
    if (!page_shown(selected) || !owning_encoder_keys[selected]) return 0;
    encoder_key_taken[k] = static_cast<u8>(selected + 1);
    queue_key(selected, control::Key{0, position, 1, static_cast<u8>(shift_held() ? 1 : 0)});
    return 1;
}
/// Stock passes its 72 key levels in the second argument, after composing them
/// and before the transmit loop. Preserve the original housekeeping call.
/// @param context Stock's argument, passed on.
/// @param levels The 72 key levels.
extern "C" void sdk_step_lights(u32 context, opxy::u16* levels) {
    stock<void(u32, opxy::u16*)>(OPXY_STOCK(8d58b0e4))(context, levels);
    const u32 t = byte(kSelectedTrack);
    if (t >= control::all_tracks || !own_steps[t] || !page_shown(t)) return;
    for (u32 i = 0; i < kStepCount; ++i) {
        const u32 bit = 1u << i;
        const bool red = (step_red[t] & bit) != 0;
        levels[kFirstStep + i] = (step_focus[t] & bit) ? (red ? 0x7f00 : 255) :
            (step_lights[t] & bit) ? (red ? (t == 11 ? 0x4c00 : 0x2600) : 152) : 0;
    }
}

/// @brief A queued key, before stock: Record, and the other keys a page can take.
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
extern "C" __attribute__((optimize("Os"))) u32 sdk_control_record_key(const u32* event) {
    if (!event) return 0;
    keys_hooked = true;
    if (event[0] - kFirstStep < kStepCount) {
        const u32 step = event[0] - kFirstStep;
        u8& held = step_owner[step];
        const bool down = event[1] != 0;
        if (down && held != step_up) return held >= step_page;
        if (down) {
            const u32 t = byte(kSelectedTrack);
            held = t < control::all_tracks && own_steps[t] && page_shown(t) ? u8(step_page + t) : u8(step_stock);
        }
        const u8 owner = held;
        if (!down) held = step_up;
        if (owner < step_page) return false;
        const u32 t = owner - step_page;
        if (key_count[t] < control::key_capacity)
            queue_key(t, control::Key{0, u8(control::step_key_position + step), u8(down), u8(shift_held())});
        else if (!down) step_cancel[t] = true;
        return true;
    }
    if (event[0] == kInstrumentKey) {
        if (instrument_taken) {
            if (!event[1]) instrument_taken = false;
            return 1;   // repeat or release, including after the track changed
        }
        const u32 t = byte(kSelectedTrack);
        if (!event[1] || shift_held() || leave_due || t >= control::tracks || !return_on_instrument[t] ||
            !page_shown(t)) return 0;
        // After loading a project directly on this page there may be no history.
        // The instrument being auditioned is still a useful destination.
        u32 dest = current_instrument == t ? previous_instrument : current_instrument;
        if (dest >= control::tracks || dest == t) dest = play_on[t] ? play_on[t] - 1u : kNoTrack;
        if (dest >= control::tracks || dest == t) return 0;
        return_from = t;
        leave_key = static_cast<u8>(dest);
        leave_due = 1;
        instrument_taken = true;
        return 1;
    }
    if (event[0] == kAuxKey) {
        if (aux_taken) {
            if (!event[1]) aux_taken = false;
            return 1;   // repeat or release, including after the track changed
        }
        // An aux page with the track keys would keep the other aux tracks out of reach: the aux key goes back.
        const u32 t = byte(kSelectedTrack);
        if (!event[1] || shift_held() || leave_due || t < control::tracks || t >= control::all_tracks ||
            word(kScreen) != kAuxScreen || !owning_track_keys[t] || !page_shown(t)) return 0;
        const u32 dest = last_aux != t ? last_aux : previous_aux;
        if (dest == t) return 0;
        return_from = t;
        leave_key = static_cast<u8>(dest - control::tracks);
        leave_due = 1;
        aux_taken = true;
        return 1;
    }
    if (event[0] == kPlayerKey) player_key(event);   // then stock's
    if (event[0] >= kPageKeyFirst && event[0] < kPageKeyFirst + kPageKeys) return page_key_event(event);
    if (event[0] >= kEncoderKeyFirst && event[0] < kEncoderKeyFirst + kEncoderKeys) return encoder_key(event);
    if (event[0] == kPlayKey) return play_key(event);
    if (event[0] == kStopKey) return stop_key(event);
    if (event[0] == kMinusKey || event[0] == kPlusKey) return octave_key(event);
    if (event[0] != kRecordKey) return 0;
    const bool pressed = event[1] != 0;
    if (!pressed) {
        const u32 holder = record_key_taken;
        if (!holder) return 0;
        record_key_taken = 0;
        queue_key(holder - 1, control::Key{0, static_cast<u8>(control::record_key_position), 0,
                                           static_cast<u8>(shift_held() ? 1 : 0)});
        return 1;
    }
    if (record_key_taken) return 1;   // a repeat
    const u32 selected = byte(kSelectedTrack);
    if (!page_shown(selected) || !owning_record_key[selected]) return 0;
    record_key_taken = static_cast<u8>(selected + 1);
    queue_key(selected, control::Key{0, static_cast<u8>(control::record_key_position), 1,
                                     static_cast<u8>(shift_held() ? 1 : 0)});
    return 1;
}

/// @brief Offer physical movement to an interested controller before stock editing.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @param event Incoming event borrowed until return.
/// @return False if `track >= control::all_tracks || !owning[track] || slot >= kEngineControls` or a
///     subsequent check fails.
extern "C" bool sdk_control_turn_offer(u32 track, u32 slot, const i32* event) {
    if (track >= control::all_tracks || !owning[track] || slot >= kEngineControls) return false;
    if (track < control::tracks && return_on_instrument[track] &&
        (byte(kSelectedTrack) != track || !page_shown(track))) return false;
    // Stock can select a different controller between GUI ticks.
    if (word(kProjectLoading) || owner(track) != hosts[track]) {
        owning[track] = false;
        if (turn_track == track) turn_count = 0;
        return false;
    }
    const i32 step = event ? event[0] : 0;
    if (!step) return true;
    // Stock's event: the step, then the detents it covers (as the LFO's pick
    // reads them, sdk_lfo_step), so a fast turn arrives as one event of
    // several detents. The direction carries the detents, 1..8, signed.
    i32 detents = event[1] < -8 ? 8 : event[1] < 0 ? -event[1] : event[1];
    if (detents < 1) detents = 1;
    if (detents > 8) detents = 8;
    if (turn_track != track) {
        turn_track = track;
        turn_count = 0;
    }
    if (turn_count < control::turn_capacity) {
        control::Turn& turn = turns[turn_count++];
        turn.slot = static_cast<u8>(slot);
        turn.reserved = 0;
        turn.direction = static_cast<opxy::i16>(step > 0 ? detents : -detents);
#ifdef OPXY_TAPE_HOST
        // Only the Aux 4 Tape filter uses the instrument's accelerated
        // parameter delta. Preserve signed detents on all other pages.
        if (track == 11 && (shown_words[track][3] & 0x70) == 0x50 &&
            page_shown(track) && hosts[track]->engine() == sdkTapeNumber()) {
            turn.reserved = 1;
            turn.direction = static_cast<opxy::i16>((event[2] < 2 ? step >> 2 : step) / 65536);
        }
#endif
    }
    return true;
}

#ifdef OPXY_TAPE_HOST
extern "C" void sdk_tape_graph_body(u32, i32, u32, const void*) __asm__("sdk_tape_graph_body");
extern "C" bool sdkTapeGraph(i32) __asm__("sdk_tape_graph");
// The instrument M3 renderer takes a normalized eight-word vector. Feed it
// the return controls directly. Leave the selected track and project intact.
extern "C" bool sdkTapeGraph(i32 elapsed) {
    if (byte(kSelectedTrack) != 11 || word(kProjectLoading) ||
        (shown_words[11][3] & 0x70) != 0x50) return false;
    const u32 settings = u32(shown_words[11][4]), model = settings >> 28;
    if (model > 5) return false;
    const u32 popup = model ? 0 : stock<u32()>(OPXY_STOCK(8d53a6f0))();
    if (!model && (!popup || !word(popup + 8))) return false;
    const u32 page = stock<u32()>(OPXY_STOCK(8d539598))();
    if (!page || !word(page + 8) || !word(page + 24) || !word(page + 80)) return false;
    u32 parameters[8] = {};
    for (u32 n = 0; n < 4; ++n) {
        const u32 value = (settings >> (7 * n)) & 127;
        if (!value) continue;
        // Exact float bits for the Q31 knob divided by 2^31.
        u32 mantissa = value, exponent = 127;
        while (mantissa < 128) { mantissa <<= 1; --exponent; }
        parameters[n] = value == 127 ? 0x3f800000u : (exponent << 23) | ((mantissa - 128) << 16);
    }
    struct Vector { u32 allocator; u32 *begin, *end, *capacity; };
    const Vector view = {0, parameters, parameters+8, parameters+8};
    static const u32 types[] = {0, 9, 10, 16, 17, 18};
    sdk_tape_graph_body(page, elapsed, types[model ? model : 1], &view);
    if (tape_sends.active) tape_sends.draw(elapsed);
    else if (!model) stock<void(u32, i32)>(OPXY_STOCK(8d53a6a8))(popup, elapsed);
    return true;
}
#endif

/// @brief Read a controller word published for the current display tick.
/// @param index Zero-based position in the selected table.
/// @return Published display word for the selected controller.
extern "C" i32 sdk_control_display(u32 index) {
#ifdef OPXY_INSTRUMENT_SCREEN
    if (sdk_drawing_instrument && activeScreen.machine)
        return index < control::display_words ? shown_words[activeScreen.host][index] : 0;
#endif
    const u32 track = selected_track();
    return track < control::all_tracks && index < control::display_words ? shown_words[track][index] : 0;
}

/// @brief Count tracks currently hosting this control machine.
/// @param track Zero-based stock track index.
/// @return Number of tracks holding this controller.
extern "C" u32 sdk_control_copies(u32 track) {
    if (track >= control::all_tracks) return 0;
    const u32 engine = control_engine(track);
    if (!engine) return 0;
    // control_engine() maps every registered AUX engine to zero on T1-T8.
    // These eight lookups cannot add a copy of that engine. Check every
    // AUX slot again, including the host, on each ownership check. No cache.
    u32 first = 0;
    if (track >= control::tracks) {
        for (u32 i = 0; i < sdk_control_machine_count; ++i) {
            const ControlMachine& m = sdk_control_machines[i];
            if (m.aux && m.engine() == engine) {
                first = control::tracks;
                break;
            }
        }
    }
    u32 count = 0;
    for (u32 t = first; t < control::all_tracks; ++t) count += control_engine(t) == engine;
    return count;
}

/// @brief Map a visible position to its stored parameter slot.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param playing Whether the sequencer is advancing.
/// @return Visible control word after resolving overlays, live edits and stock modulation.
extern "C" i32 sdk_param_shown(u32 project, u32 track, u32 index, u32 playing) {
    const Applied* a = track < control::tracks && index < control::track_parameters ? find(track, index) : nullptr;
    const bool turned = track == turned_track && index == turned_index && gui_ticks - turned_tick < kTurnTicks;
    if (a && !turned) return a->written;
    if (playing && !a) return live(track, index);
    return stock<i32(u32, u32, u32)>(OPXY_STOCK(8d5ac910))(project, track, index);
}

// A machine on the CV track keeps its own LFO whatever track is selected. Stock's
// LFO telemetry (ids 0x16/0x17) is one pair with no track in it, published only
// for the selected track. So the aux evaluator's publish (8d50f422) also puts this
// track's amount in id 25, which stock neither writes nor reads: a tag, the track,
// the slot and the amount's top 16 bits. The telemetry table (080376e4, one on each
// board) carries it to the GUI, where the displayed-value getter uses it for this
// track in place of the pair. One word carries one track.
namespace {
const u32 kTelemetry = 0x080376e4, /**< Stock address for telemetry in this firmware profile. */
    kHeldId = 25, /**< Profile constant for held ID in auxiliary controller overlays and note routing. */
    kHeldTrack = 11, /**< Profile constant for held track in auxiliary controller overlays and note routing. */
    kHeldTag = 0xa0000000u | kHeldTrack << 24; /**< Stock address for held tag in this firmware profile. */
}

/// @brief Read the modulation depth while editing a held step.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param stock_amount Original stock control value.
/// @return Modulation applied to the displayed held parameter.
extern "C" i32 sdk_lfo_held_amount(u32 track, u32 index, i32 stock_amount) {
    if (track != kHeldTrack || !hosts[track]) {
#ifdef OPXY_MULTI_LFO
        if (opxy::platform::multi_lfo::enabled())
            return opxy::platform::multi_lfo::animationAmount(track, index, stock_amount);
#endif
        return stock_amount;
    }
    if (!hosts[track]->shared_lfo) return 0;
    const u32 held = word(kTelemetry + kHeldId * 4);
#ifdef OPXY_MULTI_LFO
    if (opxy::platform::multi_lfo::enabled()) return opxy::platform::multi_lfo::heldAmount(held, index);
#endif
    // Not published yet: stock's pair is this track's only while it is selected.
    if ((held & 0xff000000u) != kHeldTag) return selected_track() == track ? stock_amount : 0;
    if (!byte(stock<u32(u32)>(OPXY_STOCK(8d587708))(track) + 0x24) || ((held >> 16) & 0xff) != index) return 0;
    return static_cast<i32>(held << 16);
}

#ifdef OPXY_PERFORMANCE_SOURCES
#include "PerformanceSources.inc"
#endif
#ifdef OPXY_PRESET_STORAGE
#include "PresetStorage.inc"
#endif

// A machine that keeps data with projects is reset here, before control_load, and
// on arrival only when no load has reset it since startup: its state is the
// project's, through every pattern change. By table index (at most 31, the chooser's).
/// A machine that keeps data with projects is reset here, before control_load, and on arrival only when no
///     load has reset it since startup: its state is the project's, through every pattern change.
u32 started_machines;
void opxy::platform::control_loaded(const ControlMachine& machine) {
    if (machine.reset) machine.reset(0);
    const u32 index = static_cast<u32>(&machine - sdk_control_machines);
    if (index < 32) started_machines |= 1u << index;
}

void opxy::platform::control_stock_set(u32 track, u32 index, i32 value) {
    if (Applied* a = track < control::tracks && index < control::track_parameters ? find(track, index) : nullptr)
        a->underlying = value;
}

/// @brief Apply an edit through the stock step-lock path.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
extern "C" void sdk_param_step_set(u32 project, u32 track, u32 index, i32 value) {
    stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d5acea8))(project, track, index, value);
    if (track >= control::tracks || index >= control::track_parameters) return;
    locked[track][index / 32] |= 1u << (index % 32);
    lock_value[track][index] = value;
    lock_at[track][index] = word(kTicks96);
    // The lock is stock's value beneath any overlay, even when it equals the
    // overlay's, so releasing the overlay leaves the lock playing.
    if (Applied* a = find(track, index)) a->underlying = value;
}

/// @brief Request an edit to the saved track parameter.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
extern "C" void sdk_param_edit_set(u32 project, u32 track, u32 index, i32 value) {
#ifdef OPXY_GUARDED_EDITS
    guards.edited(track, index);
#endif
    turned_track = track;
    turned_index = index;
    turned_tick = gui_ticks;
    param_set(project, track, index, value);
}

// Called by project load/new-project handling before another GUI tick. It
// must not dereference stock's project while deserialization is in progress.
/// @brief Called by project load/new-project handling before another GUI tick.
extern "C" void sdk_control_forget() {
#ifdef OPXY_TAPE_HOST
    forget_filter_menu();
    tape_sends.reset();
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
    opxy::detail::performance.forget();
#endif
#ifdef OPXY_PRESET_STORAGE
    opxy::detail::storage.forget();
#endif
#ifdef OPXY_GUARDED_EDITS
    guards.forget();
#endif
#ifdef OPXY_INSTRUMENT_INPUT
    panel.withdraw();
#endif
#ifdef OPXY_INSTRUMENT_SCREEN
    bindScreen({});
#endif
    clear_input_notes();
    sdk_synth_queue_page_key(kNoTrack, 0);
    previous_instrument = current_instrument = last_instrument = kNoTrack;
    last_aux = previous_aux = control::tracks;
    native_filter_track = shifted_page_track = kNoTrack;
    if (leave_due == 4) leave_due = 5;  // Release the bank key only.
    else if (leave_due != 2 && leave_due != 5) leave_due = 0;
    return_from = kNoTrack;
    // A Play the last project's page asked for: no more presses, and nobody to tell. One already pressed is released.
    if (play_due == 1) play_due = 0;
    play_waiting = play_for = play_refused = 0;
    play_presses = control::play_tries;
    for (u32 t = 0; t < control::tracks; ++t) {
        return_on_instrument[t] = false;
        track_key_time[t] = 0;
    }
    applied_count = wanted_count = 0;
    turned_track = kNoTrack;
    for (u32 t = 0; t < control::tracks; ++t) locked[t][0] = locked[t][1] = 0;
    for (u32 t = 0; t < control::all_tracks; ++t) {
        hosts[t] = nullptr;
        key_count[t] = 0;
        own_steps[t] = step_cancel[t] = take_record_play[t] = false;
        timed[t] = false;
        owning[t] = false;
        input_routes[t] = 0;
        for (u32 i = 0; i < control::display_words; ++i) shown_words[t][i] = 0;
    }
    // Turns go back to stock while the project loads. Notes end on the first
    // tick after it, not here, while stock is still reading the project.
    turn_track = kNoTrack;
    turn_count = 0;
    release_all = held_count != 0;
}

/// @brief The time some cycles take.
/// @param cycles Core cycles.
/// @return Microseconds.
__attribute__((noinline)) static u32 elapsed_us(u32 cycles) { return cycles / kCyclesPerMicrosecond; }
/// Every track's live values are wanted at the next tick: the first after a load, or a machine's first.
static bool copy_all = true;
/// The selected track, as the last pass saw it.
static u32 pass_selected = kNoTrack;
/// Passes in which every track's live values are copied once, a share of the tracks in each.
const u32 kCopyPasses = 4;
/// Passes so far. Not the ticks: with a fixed number of those between two passes, some tracks' turn would never come.
static u32 passes;
/// @brief Copy tracks' live values into the input, runs of words in stock's memory and there.
/// @param all Copy every track, not only those with a machine, the selected one and this pass's share of the others.
__attribute__((noinline, optimize("O2"))) static void copy_live(bool all) {
    for (u32 t = 0; t < control::all_tracks; ++t) {
        if (!all && !hosts[t] && t != pass_selected && (t ^ passes) % kCopyPasses) continue;
        const i32* from = &live(t, 0);
        i32* to = input.values[t];
        for (u32 n = control::track_parameters; n; --n) *to++ = *from++;
        i32& last = input.values[t][control::track_parameters - 1];
        if (last == kAuxMark || last == kAuxRelease) last = base(t, control::track_parameters - 1);
    }
}
/// Microseconds between two passes over the machines with nothing waiting: stock's update runs more often than the audio
/// side takes values, a block of 2.9 ms, and what a pass finds in between is what the one before did.
const u32 kPassUs = 2900;
/// Microseconds the last pass came late, taken off the wait for the next: passes keep their pace whatever stock's is.
static u32 pass_late;
/// @brief Whether something waits for the machines: a key, a turn, a note, a press of the SDK's own under way, another
///     track selected, the sequencer started or stopped, or a value stock has set where a machine overlays one.
/// @param playing Whether the sequencer plays.
/// @return True when the pass can't wait.
__attribute__((noinline)) static bool pass_due(bool playing) {
    if (copy_all || turn_count || pending_note_count || pending_note_overflow || release_all || leave_due || play_due ||
        playing != was_playing || byte(kSelectedTrack) != pass_selected) return true;
    for (u32 t = 0; t < control::all_tracks; ++t) if (key_count[t] || step_cancel[t]) return true;
    for (u32 i = 0; i < applied_count; ++i)
        if (live(applied[i].track, applied[i].index) != applied[i].written) return true;
    return false;
}
/// @brief Dispatch GUI-side work once per stock controller update.
extern "C" __attribute__((optimize("Os"))) void sdk_gui_tick() {
    sdk_control_activity = receive_input_note;
    stock<void()>(OPXY_STOCK(8d580074))();
    ++gui_ticks;
#ifdef OPXY_PRESET_STORAGE
    opxy::detail::workspaceRequest.tick();
#endif
    const ReadyScope ready_scope;
#ifdef OPXY_TAPE_HOST
    sdkTapeLiftTick();
#endif
    sdk_synth_pages();
    // The filter picker temporarily covers the instrument page. Keep the
    // filter until the underlying page changes or its track loses ownership.
    if (native_filter_track != kNoTrack && (native_filter_track != byte(kSelectedTrack) ||
        word(kProjectLoading) || (!word(kScreen) && word(kInstrumentPage) != 2))) native_filter_track = kNoTrack;
    // the keyboard's previous instrument follows the selection, not only key presses.
    remember_instrument(byte(kSelectedTrack));
    remember_aux(byte(kSelectedTrack));
    // A project load can briefly select unrelated instruments before Aux 4 returns.
    if (!word(kProjectLoading) && plain_instrument(byte(kSelectedTrack))) last_instrument = byte(kSelectedTrack);
    if (!sdk_control_machine_count && !applied_count) return;
    // The turn hooks (SynthControls.cpp) reach this service through a pointer,
    // set here so it is set only where the service is linked.
    sdk_control_turn = sdk_control_turn_offer;
#ifdef OPXY_INSTRUMENT_INPUT
    sdk_instrument_input = {panelKey, panelTurn};
#endif
    // The aux service still keeps a held track's mark while a project loads.
    if (sdk_aux.tick) sdk_aux.tick();
    if (word(kProjectLoading)) {
#ifdef OPXY_TAPE_HOST
        publish_tape_host(0);
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
        opxy::detail::performance.forget();
#endif
#ifdef OPXY_PRESET_STORAGE
        opxy::detail::storage.pause();
#endif
#ifdef OPXY_GUARDED_EDITS
        guards.forget();
#endif
#ifdef OPXY_INSTRUMENT_SCREEN
        bindScreen({});
#endif
        clear_input_notes();
        copy_all = true;
        return;
    }

    const u32 now = opxy::benchmark::cycles(), us = elapsed_us(now - last_cycles);
    const bool playing = byte(kPlaying) || byte(kPlaying + 1);
    const u32 waited = us + pass_late;
    if (waited < kPassUs && !pass_due(playing)) return;
    pass_late = waited < kPassUs || waited >= 2 * kPassUs ? 0 : waited - kPassUs;   // a long gap is not made up for
    pass_selected = byte(kSelectedTrack);
    ++passes;

#ifdef OPXY_GUARDED_EDITS
    guards.tick();
#endif
    // A value that differs from the one written is stock's: an edit, a lock or a step.
    // A track now on another pattern drops its overlays; one stock left playing
    // (a song's scene change between patterns of one engine) gives way to the
    // new pattern's own value.
    u32 retained = 0;
    for (u32 i = 0; i < applied_count; ++i) {
        Applied a = applied[i];
        if (a.block != opxy::platform::track_block(a.track)) {
            if (live(a.track, a.index) == a.written && !lock_holds(a.track, a.index))
                live_set(a.track, a.index, base(a.track, a.index));
            continue;
        }
        const i32 value = live(a.track, a.index);
        if (value != a.written) a.underlying = value;
        a.wanted = 0;
        applied[retained++] = a;
    }
    applied_count = retained;

    // A lock ends once stock has set its parameter to something else, a step
    // after it was written when the track plays its own value, or on stop.
    const u32 position = word(kTicks96);
    for (u32 t = 0; t < control::tracks; ++t)
        if (locked[t][0] | locked[t][1])
            for (u32 index = 0; index < control::track_parameters; ++index)
                if (lock_holds(t, index) &&
                    (!playing || live(t, index) != lock_value[t][index] ||
                     (position - lock_at[t][index] >= kStepTicks && live(t, index) == base(t, index))))
                    unlock(t, index);

    // Every track's ready control machine runs, in track order:
    // each copy of a machine with its own state, except a unique machine that
    // more than one track holds, which none runs.
    last_cycles = now;
    age_notes(us);
    if (release_all) while (held_count) release(held_count - 1);
    else if (was_playing && !playing)
        for (u32 i = held_count; i-- > 0;) if (!held[i].reserved) release(i);
    release_all = false;
    was_playing = playing;
    wanted_count = 0;
    bool loaded = false;
#ifdef OPXY_TAPE_HOST
    u32 tape_host = 0;
#endif
#ifdef OPXY_INSTRUMENT_SCREEN
    ScreenProvider nextScreen{};
#endif
    for (u32 t = 0; t < control::all_tracks; ++t) {
        const ControlMachine* m = owner(t);
#ifdef OPXY_TAPE_HOST
        // owner() already rejects unready and duplicate unique machines.
        if (m && (t < control::tracks || t == 11) && m->engine() == sdkTapeNumber())
            tape_host = t + 1 + (t == 11 && muted(t) ? 16 : 0);
#endif
        const u32 copy = m && !m->unique ? t : 0;
#ifdef OPXY_TAPE_HOST
        if (t == 11 && (m != hosts[t] || byte(kSelectedTrack) != t || word(kProjectLoading))) {
            forget_filter_menu();
            tape_sends.reset();
        }
#endif
        if (m != hosts[t]) {
#ifdef OPXY_PRESET_STORAGE
            opxy::detail::storage.withdraw(t);
#endif
#ifdef OPXY_GUARDED_EDITS
            guards.withdraw(t);
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
            if (t == kHeldTrack) opxy::detail::performance.forget();
#endif
            release_host(t);
            key_count[t] = 0;
            if (native_filter_track == t) native_filter_track = kNoTrack;
            if (turn_track == t) turn_count = 0;
            if (t < control::tracks) return_on_instrument[t] = false;
            own_steps[t] = step_cancel[t] = take_record_play[t] = false;
            hosts[t] = m;
            copy_all = true;
            loaded = false;
            timed[t] = false;
            const u32 index = m ? static_cast<u32>(m - sdk_control_machines) : 32;
            const bool started = m && m->load && index < 32 && (started_machines >> index & 1);
            if (m && !started) {
                m->reset(copy);
                control_ready_forget();
            }
            if (m && m->load && index < 32) started_machines |= 1u << index;
        }
#ifdef OPXY_TAPE_HOST
        // Classify this key against the page the user saw at press time.
        const bool tape_graph = t == 11 && (shown_words[t][3] & 0x70) == 0x50;
#endif
        owning[t] = false;
        if (shown_tracks >> t & 1) for (u32 i = 0; i < control::display_words; ++i) shown_words[t][i] = 0;
        shown_tracks &= ~(1u << t);
        if (!m) { release_routed(t); input_routes[t] = 0; continue; }
        if (!loaded) {
            // A parameter a machine overlays is its underlying value, below, at every tick.
            copy_live(copy_all);
            copy_all = false;
            for (u32 i = 0; i < applied_count; ++i)
                input.values[applied[i].track][applied[i].index] = applied[i].underlying;
            input.transport = opxy::Transport{project_bpm_x10(), word(kTicks96), playing};
            loaded = true;
        }
        // The host's own controls as its page shows them, LFO included.
        i32 own[kEngineControls];
        for (u32 p = 0; p < kEngineControls; ++p) {
            own[p] = input.values[t][p];
            input.values[t][p] = shown(t, p);
        }
        input.track = t;
        input.page_key = sdk_synth_page_key(t);
        input.page_held = 0;
        for (u32 k = 0; k < kPageKeys; ++k)
            if (page_key_taken[k] == t + 1) input.page_held |= 1u << k;
        input.muted = muted(t);
        input.shift = shift_held() || (input.page_key && shifted_page_track == t);
        if (input.page_key) shifted_page_track = kNoTrack;
        input.turn_count = turn_track == t ? turn_count : 0;
        for (u32 i = 0; i < input.turn_count; ++i) input.turns[i] = turns[i];
        if (turn_track == t) turn_count = 0;
        input.note_count = input.note_overflow = 0;
        if (m->input_notes && t == pending_note_track && m == pending_note_owner && selected_track() == t) {
            input.note_count = pending_note_count;
            input.note_overflow = pending_note_overflow;
            for (u32 n = 0; n < pending_note_count; ++n) input.notes[n] = pending_notes[n];
        }
        input.elapsed_us = timed[t] ? (us < 1000000 ? us : 1000000) : 0;
        timed[t] = true;
        overlay.count = overlay.stored_count = 0;
        overlay.note_count = 0;
        overlay.own_turns = 0;
        overlay.input_route = 0;
        for (u32 i = 0; i < control::display_words; ++i) overlay.display[i] = 0;
        input.read_stored = read_stored;
        input.key_count = key_count[t];
        for (u32 i = 0; i < input.key_count; ++i) input.keys[i] = keys[t][i];
        key_count[t] = 0;
        // Keep note and transport releases intact. Cancel a lost step release before the next gesture.
        if (step_cancel[t]) {
            queue_key(t, control::Key{0, u8(control::step_key_position + kStepCount), 0, 0});
            step_cancel[t] = false;
        }
        input.last_instrument = last_instrument;
        input.record_key_owned = keys_hooked ? 1 : 0;
        input.page_shown = byte(kSelectedTrack) == t && page_shown(t) ? 1 : 0;
#ifdef OPXY_TAPE_HOST
        if (t == 11 && m->engine() == sdkTapeNumber())
            tape_sends.update(input, tape_graph);
        if (t == 11 && tape_filter_open) {
            if (word(kScreen) == 9) {
                // A modal covers Tape. Keep transport and monitoring active.
                // Stock owns the knobs until it closes the list.
                input.page_shown = 1;
                input.page_key = input.turn_count = 0;
            } else if (input.page_shown && tape_filter_choice) {
                input.page_key = tape_filter_choice;
                forget_filter_menu();
            } else if (!input.page_shown) forget_filter_menu();
        }
#endif
        input.play_refused = play_refused == t + 1 ? 1 : 0;
        if (play_refused == t + 1) play_refused = 0;
        overlay.own_keys = 0;
        overlay.play_keys_on = 0;
        overlay.play_octaves = 0;
        overlay.follow_instrument_octave = 0;
        overlay.instrument_octave_step = 0;
        overlay.own_track_keys = 0;
        overlay.keep_double_press = 0;
        overlay.own_record_key = 0;
        overlay.own_play_key = 0;
        overlay.own_stop_key = 0;
        overlay.own_octave_keys = 0;
        overlay.own_page_keys = 0;
        overlay.own_encoder_keys = 0;
        overlay.play = 0;
        overlay.double_press_ms = 0;
        overlay.leave_by_key = 0;
        overlay.return_on_instrument = overlay.take_record_play = 0;
        overlay.own_steps = overlay.step_lights = overlay.step_focus = overlay.step_red = 0;
#ifdef OPXY_INSTRUMENT_SCREEN
        opxy::track_control::InstrumentScreen registration{};
        collectingScreen = &registration;
#endif
#ifdef OPXY_GUARDED_EDITS
        guards.begin(t);
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
        opxy::detail::performance.begin();
#endif
#ifdef OPXY_PRESET_STORAGE
        opxy::detail::storage.begin(t, *m);
#endif
        m->control(copy, &input, &overlay);
#ifdef OPXY_PRESET_STORAGE
        opxy::detail::storage.token = 0;
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
        opxy::detail::performance.finish();
#endif
#ifdef OPXY_GUARDED_EDITS
        guards.collecting = false;
#endif
#ifdef OPXY_INSTRUMENT_SCREEN
        collectingScreen = nullptr;
        if (!nextScreen.machine && m->unique && (m->aux & (1u << t)) && m->page &&
            !input.muted && registration.request && registration.selected)
            nextScreen = {m, t, registration};
#endif
        control_ready_forget();
        input.read_stored = nullptr;
        if (t < control::tracks) return_on_instrument[t] = overlay.return_on_instrument != 0;
        take_record_play[t] = overlay.take_record_play != 0;
        own_steps[t] = overlay.own_steps != 0;
        step_lights[t] = static_cast<opxy::u16>(overlay.step_lights);
        step_focus[t] = static_cast<opxy::u16>(overlay.step_focus);
        step_red[t] = static_cast<opxy::u16>(overlay.step_red);
        owning[t] = overlay.own_turns != 0;
        owning_keys[t] = overlay.own_keys != 0;
        if (overlay.return_on_instrument && owning_track_keys[t] && !overlay.own_track_keys)
            for (u32 i = 0; i < 8; ++i) track_key_time[i] = 0;
        owning_track_keys[t] = overlay.own_track_keys != 0;
        keep_double[t] = static_cast<u8>(overlay.keep_double_press & 0xff);
        double_ms[t] = (overlay.double_press_ms <= 2000 ? overlay.double_press_ms : 2000);
        if (overlay.leave_by_key >= 1 && overlay.leave_by_key <= 8 && input.page_shown && !leave_due) {
            leave_due = t >= control::tracks && overlay.return_on_instrument ? 3 : 1;
            leave_key = static_cast<u8>(overlay.leave_by_key - 1);
        }
        owning_record_key[t] = overlay.own_record_key != 0;
        owning_play_key[t] = static_cast<u8>(overlay.own_play_key <= 2 ? overlay.own_play_key : 1);
        owning_stop_key[t] = overlay.own_stop_key != 0;
        owning_octave_keys[t] = overlay.own_octave_keys != 0;
        owning_page_keys[t] = static_cast<u8>(overlay.own_page_keys & 3);
#ifdef OPXY_TAPE_HOST
        if (t == 11 && (overlay.own_page_keys & 8) && m->engine() == sdkTapeNumber() &&
            byte(kSelectedTrack) == t && page_shown(t))
            show_filter_menu(overlay.own_page_keys >> 4);
        control_ready_forget();
#endif
        if (input.page_shown && t < control::tracks && (overlay.own_page_keys & 5) == 5 &&
            byte(kSelectedTrack) == t && !word(kProjectLoading) && !word(kScreen)) {
            native_filter_track = t;
            stock<void(u32)>(OPXY_STOCK(8c0b19c4))(2);
        }
        owning_encoder_keys[t] = overlay.own_encoder_keys != 0;
        // Its track selected on another of its pages (the page word stock kept from the track selected before): the
        // engine page, the machine's, comes back.
        if (t < control::tracks && (owning_page_keys[t] || return_on_instrument[t]) &&
            byte(kSelectedTrack) == t && word(kScreen) == 0 && !word(kProjectLoading) &&
            word(kInstrumentPage) != 0 && native_filter_track != t)
            stock<void(u32)>(OPXY_STOCK(8c0b19c4))(0);
        if (overlay.play && !play_due) {
            play_due = 1;
            play_waiting = 0;
            play_presses = 0;
            play_for = static_cast<u8>(t + 1);
        }
        play_on[t] = overlay.play_keys_on >= 1 && overlay.play_keys_on <= 8 ? static_cast<u8>(overlay.play_keys_on) : 0;
        play_octaves[t] = overlay.play_octaves >= -4 && overlay.play_octaves <= 4
            ? static_cast<signed char>(overlay.play_octaves) : 0;
        const bool linked = overlay.follow_instrument_octave && t >= control::tracks;
        if (input.page_shown && play_on[t] && byte(kSelectedTrack) == t && page_shown(t)) {
            bool show = overlay.own_octave_keys == 3;
            i32 indicator = play_octaves[t];
            if (linked) {
                const u32 destination = play_on[t] - 1;
                const i32 step = overlay.instrument_octave_step;
                show = overlay.own_octave_keys && step && step >= -i32(control::key_capacity) &&
                       step <= i32(control::key_capacity);
                // Stock applies the instrument's bounds and returns the stored
                // setting for the popup. Its effective pitch can step by two.
                if (show) indicator = stock<i32(u32, i32)>(OPXY_STOCK(8d58f610))(destination, step);
                const i32 octave = stock<i32(u32)>(OPXY_STOCK(8d58f65c))(destination);
                play_octaves[t] = static_cast<signed char>(octave);
            }
            if (show) {
                stock<u32()>(OPXY_STOCK(8d54991c))();
                stock<void(i32)>(OPXY_STOCK(8d5497d0))(indicator);
            }
        }
        if (input.muted) {
            overlay.note_count = 0;
            release_host(t);
        }
        route_input(t, m->input_notes ? overlay.input_route : 0);
        play_notes(t);
        for (u32 p = 0; p < kEngineControls; ++p) input.values[t][p] = own[p];
        if (overlay.count > control::overlay_capacity) overlay.count = control::overlay_capacity;
        if (overlay.stored_count > control::store_capacity) overlay.stored_count = control::store_capacity;
        if (input.muted) overlay.count = overlay.stored_count = 0;
        store(t);
        for (u32 i = 0; i < control::display_words; ++i) shown_words[t][i] = overlay.display[i];
        shown_tracks |= 1u << t;
        merge(t);
    }
#ifdef OPXY_TAPE_HOST
    publish_tape_host(tape_host);
#endif
    clear_input_notes();

    // A Play a page asked for (Overlay::play): the press now, its release on the next tick, through stock's
    // queued-key handler as an unshifted Play press would go (the SDK's own hook, which a page's own_play_key uses,
    // sits before it in the queue drain, so a page that takes Play never takes this one). Then, until the sequencer
    // is seen playing, another press play_retry_ms after the last while it isn't, up to play_tries presses; then
    // the page is told (Input::play_refused).
    // A page's leave (Overlay::leave_by_key): stock's press of that track key now, its release on the next tick,
    // past the SDK's own track key hook (which sits before the handler in the queue drain), unshifted.
    if (leave_due == 1 && return_from != kNoTrack) {
        // A screen change may have won the race between the key queue and this tick.
        const bool there = return_from < control::tracks ?
            !word(kScreen) && !word(kInstrumentPage) && return_on_instrument[return_from] :
            word(kScreen) == kAuxScreen && owning_track_keys[return_from];
        if (return_from != byte(kSelectedTrack) || word(kProjectLoading) || !there) leave_due = 0;
        return_from = kNoTrack;
    }
    if (leave_due == 4 || leave_due == 5) {
        stock_key_unshifted(kInstrumentKey, false);
        leave_due = leave_due == 4 && byte(kSelectedTrack) < control::tracks &&
            !word(kScreen) && !word(kProjectLoading) ? 1 : 0;
    }
    if (leave_due == 3) {
        leave_due = 4;
        stock_key_unshifted(kInstrumentKey, true);
    } else if (leave_due == 2) {
        leave_due = 0;
        stock_key_unshifted(kTrackKeys[leave_key & 7], false);
    } else if (leave_due == 1) {
        leave_due = 2;
        for (u32 i = 0; i < 8; ++i) track_key_time[i] = 0;
        stock_key_unshifted(kTrackKeys[leave_key & 7], true);
    }
    const u32 now_ms = play_due || play_waiting ? u32(stock<__UINT64_TYPE__(u32, u32)>(kMilliseconds)(0, 0)) : 0;
    if (play_due == 2) {
        play_due = 0;
        stock_key_unshifted(kPlayKey, false);
        play_waiting = 1;
        play_since = now_ms;
    } else if (play_due == 1) {
        play_due = 2;
        ++play_presses;
        stock_key_unshifted(kPlayKey, true);
    } else if (play_waiting && sequencer_playing()) {
        play_waiting = 0;
    } else if (play_waiting && now_ms - play_since >= control::play_retry_ms) {
        play_waiting = 0;
        if (play_presses < control::play_tries) {
            play_due = 2;
            ++play_presses;
            stock_key_unshifted(kPlayKey, true);
        } else {
            play_refused = play_for;
        }
    }

#ifdef OPXY_INSTRUMENT_SCREEN
    bindScreen(nextScreen);
#ifdef OPXY_INSTRUMENT_INPUT
    // Resolve every AUX registration first. No pending turn may cross a handoff.
    panel.checkTap(now, trackTapLimit);
    panel.finishReturn(now, trackTapLimit, activeScreen.hooks.input);
    panel.deliver(currentProvider());
#endif
#endif
    // A lock plays as written: no overlay over a parameter it holds.
    u32 kept_wanted = 0;
    for (u32 i = 0; i < wanted_count; ++i)
        if (!lock_holds(wanted[i].track, wanted[i].index)) wanted[kept_wanted++] = wanted[i];
    wanted_count = kept_wanted;

    // Keep what the machines still overlay; restore and drop the rest.
    for (u32 i = 0; i < wanted_count; ++i)
        if (Applied* a = find(wanted[i].track, wanted[i].index)) a->wanted = 1;
    u32 count = 0;
    for (u32 i = 0; i < applied_count; ++i) {
        const Applied& a = applied[i];
        if (a.wanted) applied[count++] = a;
        else if (live(a.track, a.index) == a.written && a.underlying != a.written) live_set(a.track, a.index, a.underlying);
    }
    applied_count = count;

    // Write the overlays.
    for (u32 i = 0; i < wanted_count; ++i) {
        const Wanted& w = wanted[i];
        Applied* a = find(w.track, w.index);
        if (!a) {
            if (applied_count >= kAppliedCapacity) continue;
            a = &applied[applied_count++];
            a->track = w.track;
            a->index = w.index;
            a->block = opxy::platform::track_block(w.track);
            a->underlying = live(w.track, w.index);
        }
        a->wanted = 1;
        a->owner = w.owner;
        a->written = w.value;
        if (live(w.track, w.index) != w.value) live_set(w.track, w.index, w.value);
    }
}

/// Machines that declare trackControl.pageKeys name this, so their files need a base that has the page keys.
extern "C" int sdk_control_page_keys() __asm__("sdk_control_page_keys");
extern "C" int sdk_control_page_keys() { return 1; }
