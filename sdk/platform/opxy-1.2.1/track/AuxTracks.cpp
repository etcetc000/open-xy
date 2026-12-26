/// @file

// Track control machines on aux tracks (issue #220). A machine whose
// trackControl lists "aux" tracks can take over one of them, chosen with
// Shift + M1 on that track as an engine is on tracks 1-8; the list's first
// entry is the track's stock role; each pattern holds its own choice (below).
// While a machine holds the current pattern, its M1 page shows the machine's
// own page, its knobs edit the machine's controls (SynthControls.cpp), track
// control runs it there (TrackControl.cpp) and the stock role is kept silent.
// Page keys and encoders belong to the machine; only an explicitly enabled
// shared LFO page delegates to stock. Part of the control service.
//
// Stock OS 1.2.1, GUI side. The aux controller (method table 0803fb6c) serves
// tracks 8..15; the selected track is the byte at 840a0534 and its page tab
// (M1..M4 as 0..3) the word at 0801eae4.
// - Its shifted-key method (8c08f6b0) ignores Shift + M1..M4. Its Shift + M1
//   case (8c08f6ec) is hooked (aux_hooks.s): on a track a machine can take
//   over, it opens the chooser, titled "engine"; on the sends (14, 15), the
//   effect list, as their Shift + track key does (8c08f60c), so Shift + M1
//   chooses what runs on every aux track that has a choice.
// - Shift + track key reaches 8c08f60c(controller, track), which opens the
//   effect list on the sends only. The hook after its LINK (8c08f610) lists the
//   presets for the track from content/aux_presets, titled "preset", as Shift +
//   track key does on tracks 1-8 (below).
// Both lists show the track's number under the title, as stock's do.
// - Its page method 8c08f53c answers the screen page for the selected track
//   and tab; the hook at 8c08f540 answers the machine's page on tab 0.
// - The aux LFO names its four engine destinations from a fixed table
//   ("param1".."param4", 84056d50) in 8d53d160(track, group, slot); the hook at
//   8d53d2a0 names them after the machine holding the track instead, through
//   the engine record's names (8d506c4c), as tracks 1-8 name theirs.
//
// A track holds a machine per pattern, as tracks 1-8 hold an engine: by its
// engine number in the engine word (+0x18) of each pattern, which stock reads
// with 8d58781c, sets with 8d5877e4 (marking the project changed), copies with
// the pattern and saves. Stock keeps 18 there on aux tracks, and its readers on
// them only compare it with stock engines (MIDI 29, Drumline 4, sample
// engines). The project companion maps those numbers on load as it does tracks
// 1-8's (ProjectCompanion.cpp), and a machine the build lacks becomes 18: the
// stock role. Taking a pattern over keeps the stock role's eight controls aside
// and gives the machine its defaults, through stock's set (8d5acf28), which
// stores and publishes them; giving it back restores them. The role's controls
// are kept with the project, by pattern (TrackControlProject.cpp).
//
// Silencing, audio side. GUI and audio share no memory: a held track carries
// kAuxMark in its last live word, which stock never locks, and the GUI sets it
// each tick through stock's live set (8d5acea8), which publishes it. It is
// never a stored value: stock's base setter does not bound the index, and the
// project must not keep it. The audio hooks read it from the audio side's copy
// of the track's words (84eab39c + track * 0xe8). Stock resets live values now
// and then (when the sequencer starts, for one), so the audio side stays
// silent until the mark has been missing for kHeldCalls of its calls, or until
// it sees kAuxRelease, which the GUI publishes for a few ticks when the track
// is given back.
// - CV (track 12, index 11): the audio loop's CV output (8d50f1cc, from
//   8d512214) sets the voltage from word 0 and its mode from word 14, and a
//   note on raises the gate (8d5b5fe0, from 8d50e95c). Both are skipped while
//   held. When the track is taken, the audio side clears stock's held CV notes
//   (8d5b59a0) and lowers the gate (8d5b5f78(0)) once.
#include "TrackControl.hpp"
#include "Stock.hpp"
#include "StockBrowser.hpp"
#include "SynthControls.hpp"
#include "ThirdSend.hpp"

// In a build without the input overlay, the original aux hooks call these
// handlers directly. With the overlay they are fallbacks for its dispatcher.
#ifdef OPXY_STOCK_AUX_MENU
#define sdk_aux_machine_menu sdk_aux_shift_m1
#define sdk_aux_machine_turn sdk_aux_turn
#define AUX_MENU_SYMBOL "sdk_aux_shift_m1"
#define AUX_TURN_SYMBOL "sdk_aux_turn"
#else
/// Link the auxiliary control hook to the firmware profile.
#define AUX_MENU_SYMBOL "sdk_aux_machine_menu"
/// Link the auxiliary control hook to the firmware profile.
#define AUX_TURN_SYMBOL "sdk_aux_machine_turn"
#endif

extern "C" {
void sdk_aux_machine_menu() __asm__(AUX_MENU_SYMBOL);
/// @brief Whether an engine number is a loadable machine's that is not active (startup.cpp.in).
/// @return One if so.
/// @param engine Engine number.
int sdk_engine_waiting(opxy::u32 engine) __asm__("sdk_engine_waiting");
/// @brief Handle a shifted page selection on a supported auxiliary track.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @return One if the preset chooser opened.
opxy::u32 sdk_aux_shift_track(opxy::u32 controller, opxy::u32 track) __asm__("sdk_aux_shift_track");
opxy::i32 sdk_aux_page() __asm__("sdk_aux_page");
/// @brief Offer the incoming key to the active auxiliary controller.
/// @return Key selected for this operation.
opxy::u32 sdk_aux_key(opxy::u32, const opxy::u32*) __asm__("sdk_aux_key");
/// @brief Move the highlighted machine in the auxiliary chooser.
/// @return Whether the gesture was handled by this path.
opxy::u32 sdk_aux_machine_turn(opxy::u32, opxy::u32, opxy::u32) __asm__(AUX_TURN_SYMBOL);
/// @brief Edit the currently visible parameter on a send track.
/// @return Whether the gesture was handled by this path.
opxy::u32 sdk_effect_turn(opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_effect_turn");
/// @brief Resolve the modulation target's name for the active page.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @return Pointer into the storage used for auxiliary track selection and retained assignments.
const char* sdk_aux_lfo_label(opxy::u32 track, opxy::u32 slot) __asm__("sdk_aux_lfo_label");
/// @brief Publish the current pitch and gate to the external CV output.
void sdk_cv_output(opxy::u32) __asm__("sdk_cv_output");
/// @brief Raise the external gate on a routed note start.
void sdk_cv_gate_on(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_cv_gate_on");
// For TrackControlProject.cpp: the machine ID holding each aux track, and
// the stock role's controls kept aside, to save; and their restoration on load.
}

namespace {
/// Local name for `__INT32_TYPE__` in auxiliary track selection and retained assignments.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in auxiliary track selection and retained assignments.
using opxy::u32;
using namespace opxy::platform;
namespace control = opxy::control;
namespace browser = opxy::platform::stock_browser;

/// Stock address for project in this firmware profile.
OPXY_STOCK_AT(kProject, 86bd027c);
/// Stock address for aux tab in this firmware profile.
const u32 kAuxTab = 0x0801eae4;
/// First firmware track index reserved for an auxiliary role.
const u32 kFirstAux = 8;
/// Profile constant for controls in auxiliary track selection and retained assignments.
const u32 kControls = 8;
/// The aux tracks a machine can take over: those whose stock role has a silencer.
const u32 kCv = 11;
/// Bit selection for takeable in the packed record.
const u32 kTakeable = 1u << kCv;
/// @brief Resolve role name for auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @return Borrowed pointer, null if no matching record is available.
const char* role_name(u32 track) { return track == kCv ? "cv" : nullptr; }

/// The last live word, which carries the mark (kAuxMark) while a machine holds the track, then the release
///     (kAuxRelease) for kReleaseTicks GUI ticks, which lets the audio side end the hold at once.
const u32 kMarkWord = control::track_parameters - 1;
/// Release ticks reserved for auxiliary track selection and retained assignments.
const u32 kReleaseTicks = 8;

/// The engine word stock keeps in an aux track's patterns, and the patterns a track holds (8d587708: up to
///     16, 0x53f4 bytes apart, their count at +0x53f40 of the track's block, g_project (840a0524) + 0xd7c +
///     track * 0x53f44).
const u32 kRoleEngine = 18;
/// Pattern slots per track in this firmware profile.
const u32 kPatterns = 16;
/// The stock role's controls of each pattern a machine took over, and which.
struct Kept {
    i32 values[kPatterns][kControls]; /**< Live values in declared slot order. */
    u32 patterns; /**< Pattern records in project order. */
};
/// CV settings preserved while the auxiliary controller owns the track.
Kept cv_kept;
/// @brief Recover the kept from the supplied record.
/// @param track Zero-based stock track index.
/// @return The encoded result `track == kCv ? &cv_kept : nullptr`.
Kept* kept_of(u32 track) { return track == kCv ? &cv_kept : nullptr; }
/// Whether this GUI set a track's mark (so it clears only its own), and the ticks left showing its release.
bool marked[control::all_tracks];
/// Fixed storage for releasing in auxiliary track selection and retained assignments.
u32 releasing[control::all_tracks];
/// After a project loads, the first GUI tick with it gives back the role's controls of every pattern that no longer
///     holds a machine (one the build lacks).
bool loaded;
/// Nonzero while a loaded project waits to replace the open one.
OPXY_STOCK_AT(kProjectLoading, 840a0528);
/// How many have (8d585cdc).
OPXY_STOCK_AT(kProjectsOpened, 840a0538);
/// That count when the controls kept for a loading project came: until it changes, the patterns are still the old
///     project's, which say nothing about them.
u32 loaded_over;
// Each aux track's current pattern block as the last GUI tick saw it. In song
// mode, stock's scene change between two patterns holding the same machine
// leaves the track's live values as they were until the next change; manual
// pattern and scene changes publish them. So a held track's new pattern gets
// its controls published on the next tick as its first step sets them, as
// stock's step locks do (lock_apply_step, 8d5936c0): a control locked on step 0
// (its bit in the step's 64-bit mask at pattern + 0x2c58) takes its 16-bit lock
// value (pattern + 0x258, 42 of them a step) shifted up, the others their
// stored value.
/// Each aux track's current pattern block as the last GUI tick saw it.
u32 seen_block[control::all_tracks];

/// @brief Check the takeable condition for auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @return True when `track < control::all_tracks && (kTakeable >> track & 1)`.
bool takeable(u32 track) { return track < control::all_tracks && (kTakeable >> track & 1); }
/// @brief Resolve pattern block for auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @param pattern Pattern belonging to the selected project.
/// @return The encoded result `word(0x840a0524) + 0xd7c + track * 0x53f44 + pattern * 0x53f4`.
u32 pattern_block(u32 track, u32 pattern) {
    return word(OPXY_STOCK(840a0524)) + 0xd7c + track * 0x53f44 + pattern * 0x53f4;
}
/// @brief Number of patterns visible to the current track.
/// @param track Zero-based stock track index.
/// @return Extent available to the caller for auxiliary track selection and retained assignments.
u32 pattern_count(u32 track) {
    const u32 count = word(pattern_block(track, 0) + 0x53f40);
    return count < kPatterns ? count : kPatterns;
}
/// @brief The current pattern's block, and its index.
/// @param track Zero-based stock track index.
/// @return Current block in the representation used by auxiliary track selection and retained assignments.
u32 current_block(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d587708))(track); }
/// @brief Resolve current pattern for auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @return The encoded result `(current_block(track) - pattern_block(track, 0)) / 0x53f4`.
u32 current_pattern(u32 track) { return (current_block(track) - pattern_block(track, 0)) / 0x53f4; }
/// @brief The machine that may run on track with engine number engine, or null.
/// @param track Zero-based stock track index.
/// @param engine Firmware engine assigned by this layout.
/// @return Borrowed pointer, null if no matching record is available.
const ControlMachine* machine_for(u32 track, u32 engine) {
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        if (m.engine() == engine && (m.aux >> track & 1) && m.page && m.ready() == 1) return &m;
    }
    return nullptr;
}
/// @brief Whether a machine can be chosen: one that runs, or a loadable one that is only not loaded.
/// @param m Its row.
/// @return False for one that is off or refused.
bool offered(const ControlMachine& m) { return m.ready() == 1 || sdk_engine_waiting(m.engine()) == 2; }
/// @brief The machine the current pattern of track names, whether or not it runs, or null.
/// @param track Zero-based stock track index.
/// @return Borrowed pointer, null if no matching record is available.
const ControlMachine* named(u32 track) {
    const u32 engine = takeable(track) ? word(current_block(track) + 0x18) : 0;
    for (u32 i = 0; engine && i < sdk_control_machine_count; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        if (m.engine() == engine && (m.aux >> track & 1) && m.page) return &m;
    }
    return nullptr;
}
/// @brief The machine the current pattern of track holds, or null for the stock role.
/// @param track Zero-based stock track index.
/// @return Borrowed pointer, null if no matching record is available.
const ControlMachine* holder(u32 track) {
    return takeable(track) ? machine_for(track, word(current_block(track) + 0x18)) : nullptr;
}
/// @brief Whether a pattern is a machine's: one that runs, or one that is off, refused or not answered for yet.
///     That one's stays as it was saved, its values and the role's controls kept aside, for when it is on again.
/// @param track Zero-based stock track index.
/// @param pattern Pattern belonging to the selected project, below its count.
/// @return False for the stock role's, and for a number no machine of this firmware has.
bool machine_has(u32 track, u32 pattern) {
    const u32 engine = word(pattern_block(track, pattern) + 0x18);
    return machine_for(track, engine) || sdk_engine_waiting(engine);
}
/// @brief Whether the current pattern is a machine's that can't run now: the role stays silent and its controls inert,
///     as its words hold the machine's values.
/// @param track Zero-based stock track index.
/// @return False as well when the role's own controls were not kept, so what the pattern holds is all it has.
bool waiting(u32 track) {
    const Kept* kept = kept_of(track);
    return kept && kept->patterns & 1u << current_pattern(track) && !holder(track) && machine_has(track, current_pattern(track));
}

/// @brief Origin for relative addressing.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Base in the representation used by auxiliary track selection and retained assignments.
i32 base(u32 track, u32 index) {
    return static_cast<i32>(word(stock<u32(u32)>(OPXY_STOCK(8d587708))(track) + 0x3864 + index * 4));
}
/// @brief A held track control as its pattern's first step sets it (seen_block, above).
/// @param track Zero-based stock track index.
/// @param block Storage for this processing interval.
/// @param index Zero-based position in the selected table.
/// @return First step value in the representation used by auxiliary track selection and retained
///     assignments.
i32 first_step_value(u32 track, u32 block, u32 index) {
    if (!(word(block + 0x2c58) >> index & 1)) return base(track, index);
    return static_cast<i32>(static_cast<u32>(*at<const volatile unsigned short>(block + 0x258 + index * 2)) << 16);
}
/// @brief Handle param set during auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
void param_set(u32 track, u32 index, i32 value) {
    stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d5acf28))(kProject, track, index, value);
}
/// @brief Resolve live for auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Live in the representation used by auxiliary track selection and retained assignments.
i32 live(u32 track, u32 index) {
    return *at<const volatile i32>(kProject + 0x4080 + (track * control::track_parameters + index) * 4);
}
/// @brief Handle live set during auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
void live_set(u32 track, u32 index, i32 value) {
    stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d5acea8))(kProject, track, index, value);
}

/// @brief Publishes a held track's mark before anything else reaches the audio side, so the role stays
///     silent from the first word the machine sets.
/// @param track Zero-based stock track index.
void mark(u32 track) {
    if (live(track, kMarkWord) != kAuxMark) live_set(track, kMarkWord, kAuxMark);
    marked[track] = true;
    releasing[track] = 0;
}
/// @brief Unmark the current record for auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
void unmark(u32 track) {
    if (marked[track]) {
        live_set(track, kMarkWord, kAuxRelease);
        marked[track] = false;
        releasing[track] = kReleaseTicks;
    } else if (releasing[track]) {
        // Stock may republish the track's words meanwhile (a start): the release stays out.
        if (--releasing[track] == 0) {
            if (live(track, kMarkWord) == kAuxRelease) live_set(track, kMarkWord, base(track, kMarkWord));
        } else if (live(track, kMarkWord) != kAuxRelease) {
            live_set(track, kMarkWord, kAuxRelease);
        }
    }
}

// Gives the track's current pattern to machine `choice` (1 + its index) or back
// to its role (0); the next GUI tick clears the mark of a pattern given back.
// A pattern copied from one a machine holds has no role controls of its own:
// given back, it takes another pattern's, or keeps its values.
/// @brief Gives the track's current pattern to machine choice (1 + its index) or back to its role (0); the
///     next GUI tick clears the mark of a pattern given back.
/// @param track Zero-based stock track index.
/// @param choice Index into the declared choices.
void take(u32 track, u32 choice) {
    Kept* kept = kept_of(track);
    const ControlMachine* before = holder(track);
    const ControlMachine* m = choice ? &sdk_control_machines[choice - 1] : nullptr;
    if (!kept) return;
    const bool idle = waiting(track);
    if (m && m == named(track)) return;  // it is loading
    if (m == before && !idle) {
        // A machine number this build can't run gives way to the role, keeping the controls.
        if (!m && word(current_block(track) + 0x18) != kRoleEngine)
            stock<void(u32, u32)>(OPXY_STOCK(8d5877e4))(track, kRoleEngine);
        return;
    }
    sdk_synth_queue_page_key(control::all_tracks, 0);
    const u32 p = current_pattern(track), bit = 1u << p;
    // The role's controls, kept aside. A pattern naming a machine this build can't
    // run holds the role's controls too once a load gave them back (aux_tick), or
    // else what CV plays now; a waiting one's are kept already.
    if (!before && !idle) {
        for (u32 i = 0; i < kControls; ++i) kept->values[p][i] = base(track, i);
        kept->patterns |= bit;
    }
    stock<void(u32, u32)>(OPXY_STOCK(8d5877e4))(track, m ? m->engine() : kRoleEngine);
    if (m) {
        mark(track);
        for (u32 i = 0; i < kControls; ++i) param_set(track, i, m->defaults[i]);
        return;
    }
    // Another pattern's, from one a machine still holds: stock may have pasted or
    // cleared a role pattern over one whose controls are still kept.
    u32 from = p;
    if (!(kept->patterns & bit))
        for (from = 0; from < kPatterns; ++from)
            if (kept->patterns & 1u << from && from < pattern_count(track) &&
                machine_has(track, from))
                break;
    if (from < kPatterns)
        for (u32 i = 0; i < kControls; ++i) param_set(track, i, kept->values[from][i]);
    kept->patterns &= ~bit;
}

// The chooser: the stock role, then each machine that may take the track over.
/// Tooling.adapters.AUX_CHOICES: the build refuses more machines.
const u32 kChoices = 32;
/// State of the auxiliary track selection menu.
browser::StockSelector<kChoices> chooser = {};
u32 chooser_track, /**< Track associated with chooser in this update. */
    chooser_machines[kChoices]; /**< Fixed storage for chooser machines in auxiliary track selection and retained assignments. */
/// @brief Choose the current record for auxiliary track selection and retained assignments.
/// @param index Zero-based position in the selected table.
void choose(void*, u32 index) { take(chooser_track, chooser_machines[index]); }

/// @brief Open chooser during auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @return Whether the open chooser check succeeded.
bool open_chooser(u32 track) {
    const char* labels[kChoices] = {role_name(track)};
    u32 count = 1, initial = 0;
    chooser_machines[0] = 0;
    for (u32 i = 0; i < sdk_control_machine_count && count < kChoices; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        if (!(m.aux >> track & 1) || !m.page || !offered(m)) continue;
        if (named(track) == &m) initial = count;
        chooser_machines[count] = i + 1;
        labels[count++] = m.name;
    }
    if (count == 1 && !waiting(track)) return false;  // nothing to choose: M1 as stock
    chooser_track = track;
    return chooser.open("engine", labels, count, initial, browser::Callbacks{nullptr, choose, nullptr},
                        static_cast<i32>(track));
}

// Presets for aux tracks, as files: those the builder installs in
// content/aux_presets/<folder>/<name>.json, then the user's in
// /fat32/aux_presets/<folder>/<name>.json, which MTP shows (allowlist edits in the
// profile) and stock's instrument browser never reads: it lists any .json in
// /fat32/presets' folders. Each names what it is for in "type"
// (a machine's ID, or a stock role such as "cv") and its eight controls in
// "params" (0..32767, as instrument presets store them); without "params" it
// only gives the track to that machine or role, as the role's installed "init"
// does. Shift + track key on a track a machine can take over lists, as stock's
// preset browser does, the folders and in each the presets that can run on the
// track; choosing one gives the track to its machine (or role) and sets the
// controls it holds.
//
// Stock's folder calls, as its preset scan (8d56db50) makes them: 8c0be54a(path)
// opens a folder (0 when it can't), 8c0be6a4(folder) gives the next entry (its
// name inline at +0xb) or 0, 8c0be7b2(folder) closes it; newlib's fopen family
// reads the files.
// With the machine loader linked (LoadOverlay.hpp), its overlay adds the presets loaded machines carry in
// their .xymod: the folders and files the same calls list, and the file's bytes (content_read). A build
// without it resolves them to kit_absent (tooling/native/services.py service_fallbacks).
extern "C" {
/// @brief What a service absent from the build answers.
/// @return 0.
int kit_absent() __asm__("kit_absent");
/// @brief stock's opendir, with the loaded machines' folders and files added.
/// @return The open folder, or null.
void* sdk_loader_dir_open(const char*) __asm__("sdk_loader_dir_open");
/// @brief stock's readdir on a folder sdk_loader_dir_open opened.
/// @return The next entry, or null past the last one.
const char* sdk_loader_dir_next(void*) __asm__("sdk_loader_dir_next");
/// @brief stock's closedir on a folder sdk_loader_dir_open opened.
/// @return stock's result.
int sdk_loader_dir_close(void*) __asm__("sdk_loader_dir_close");
/// @brief Reads a file a loaded machine carries.
/// @return The bytes copied, or ~0 when no loaded machine has the file.
u32 sdk_loader_content_read(const char*, void*, u32) __asm__("sdk_loader_content_read");
}
/// @brief Whether this build has the machine loader.
/// @return True when the overlay's calls are its own.
bool loader() {
    opxy::platform::Address open = reinterpret_cast<opxy::platform::Address>(&sdk_loader_dir_open);
    opxy::platform::Address absent = reinterpret_cast<opxy::platform::Address>(&kit_absent);
    __asm__("" : "+r"(open), "+r"(absent));  // two symbols the link may make one: compared, not assumed apart
    return open != absent;
}
/// @brief Start a directory traversal through the stock file service.
/// @param path Storage path valid for this operation.
/// @return Pointer into the storage used for auxiliary track selection and retained assignments.
void* folder_open(const char* path) {
    return loader() ? sdk_loader_dir_open(path) : stock<void*(const char*)>(OPXY_STOCK(8c0be54a))(path);
}
/// @brief Advance to the next entry while the directory remains open.
/// @param folder Borrowed folder for this call.
/// @return Borrowed pointer, null if no matching record is available.
const char* folder_next(void* folder) {
    const char* entry = loader() ? sdk_loader_dir_next(folder) : stock<const char*(void*)>(OPXY_STOCK(8c0be6a4))(folder);
    return entry ? entry + 0xb : nullptr;
}
/// @brief Release directory traversal state after the last entry.
/// @param folder Borrowed folder for this call.
void folder_close(void* folder) {
    if (loader()) sdk_loader_dir_close(folder);
    else stock<void(void*)>(OPXY_STOCK(8c0be7b2))(folder);
}
/// @brief Acquire a stock file handle on the storage path.
/// @param path Storage path valid for this operation.
/// @return Pointer into the storage used for auxiliary track selection and retained assignments.
void* file_open(const char* path) { return stock<void*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, "rb"); }
/// @brief Read a bounded range through the stock file service.
/// @param data Storage valid for the current call.
/// @param bytes Extent in bytes.
/// @param file Open stream owned by the caller.
/// @return Whole elements transferred before EOF or an error.
u32 file_read(void* data, u32 bytes, void* file) {
    return stock<u32(void*, u32, u32, void*)>(OPXY_STOCK(8fed05bc))(data, 1, bytes, file);
}
/// @brief Release the file handle after the last operation.
/// @param file Open stream owned by the caller.
void file_close(void* file) { stock<int(void*)>(OPXY_STOCK(8fed00ae))(file); }

const u32 kFolders = 16, /**< Profile constant for folders in auxiliary track selection and retained assignments. */
    kPresets = 64, /**< Profile constant for presets in auxiliary track selection and retained assignments. */
    kNameBytes = 16, /**< Fixed buffer size in bytes, including termination where required. */
    kPathBytes = 128, /**< Fixed buffer size in bytes, including termination where required. */
    kPresetBytes = 2048; /**< Byte budget for preset in auxiliary track selection and retained assignments. */
/// Profile constant for preset roots in auxiliary track selection and retained assignments.
const char* const kPresetRoots[] = {"content/aux_presets", "/fat32/aux_presets"};
/// Saved defaults used when selecting a machine.
struct Preset {
    u32 choice; /**< Selected auxiliary controller. */
    bool values_given; /**< Mask of fields supplied by the preset. */
    i32 values[kControls]; /**< Live values in declared slot order. */
};
/// Fixed storage for folders in auxiliary track selection and retained assignments.
browser::detail::Row folders[kFolders];
/// Fixed storage for items in auxiliary track selection and retained assignments.
browser::detail::Item items[kPresets];
/// Fixed storage for presets in auxiliary track selection and retained assignments.
Preset presets[kPresets];
/// Current preset browser instance.
browser::detail::Session preset_session;
u32 preset_track, /**< Track associated with preset in this update. */
    preset_count, /**< Valid preset entries in the adjacent storage. */
    picked = kPresets; /**< Selection returned by the browser. */
/// Displayed character storage.
char text[kPresetBytes];

/// @brief A + "/" + b into path; false when it doesn't fit.
/// @param path Storage path valid for this operation.
/// @param a,b Character range supplied by the caller.
/// @return False if `n + 2 >= kPathBytes` or a subsequent check fails.
bool join(char* path, const char* a, const char* b) {
    u32 n = 0;
    for (const char* p = a; *p; ++p) { if (n + 2 >= kPathBytes) return false; path[n++] = *p; }
    path[n++] = '/';
    for (const char* p = b; *p; ++p) { if (n + 1 >= kPathBytes) return false; path[n++] = *p; }
    path[n] = 0;
    return true;
}
/// @brief Compare the fields required for reuse under this profile.
/// @param a,b Character range supplied by the caller.
/// @param n Input to the current conversion.
/// @return True when all compared fields agree.
bool same(const char* a, const char* b, u32 n) {
    for (u32 i = 0; i < n; ++i) if (a[i] != b[i]) return false;
    return !b[n];
}

/// @brief What a preset's "type" names, for this track: 1 + a machine's index, 0 for the track's stock role,
///     or -1 when it can't run here.
/// @param type Firmware type discriminator.
/// @param length Extent of the current range.
/// @param track Zero-based stock track index.
/// @return Choice for with an explicit zero fallback.
i32 choice_for(const char* type, u32 length, u32 track) {
    if (role_name(track) && same(type, role_name(track), length)) return 0;
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        if ((m.aux >> track & 1) && m.page && offered(m) && same(type, m.name, length))
            return static_cast<i32>(i + 1);
    }
    return -1;
}

/// @brief The span of the string or array after "key": in text[0, length), or false.
/// @param length Extent of the current range.
/// @param key Key associated with the event.
/// @param at Current position within the bounded range.
/// @return Whether the field check succeeded.
bool field(u32 length, const char* key, u32& at) {
    for (u32 i = 0; i + 1 < length; ++i) {
        if (text[i] != '"') continue;
        u32 k = 0;
        while (key[k] && i + 1 + k < length && text[i + 1 + k] == key[k]) ++k;
        if (key[k] || i + 1 + k >= length || text[i + 1 + k] != '"') continue;
        // A key is followed by a colon; the same text as a string value is not.
        u32 j = i + 2 + k;
        while (j < length && (text[j] == ' ' || text[j] == '\n' || text[j] == '\t' || text[j] == '\r')) ++j;
        if (j >= length || text[j] != ':') continue;
        ++j;
        while (j < length && (text[j] == ' ' || text[j] == '\n' || text[j] == '\t' || text[j] == '\r')) ++j;
        if (j < length) { at = j; return true; }
    }
    return false;
}

/// @brief Reads one preset file: true with its choice and controls when it can run on track.
/// @param path Storage path valid for this operation.
/// @param track Zero-based stock track index.
/// @param preset Live preset used by auxiliary track selection and retained assignments.
/// @return False if `!file` or a subsequent check fails.
bool read_preset(const char* path, u32 track, Preset& preset) {
    void* file = file_open(path);
    u32 length = 0;
    if (file) {
        // One byte more than a preset may hold, to tell a longer file.
        length = file_read(text, kPresetBytes, file);
        file_close(file);
    } else if (!loader() || (length = sdk_loader_content_read(path, text, kPresetBytes)) == ~0u) {
        return false;
    }
    if (!length || length >= kPresetBytes) return false;
    u32 at, end;
    if (!field(length, "type", at) || text[at] != '"') return false;
    for (end = at + 1; end < length && text[end] != '"'; ++end) {}
    const i32 choice = choice_for(text + at + 1, end - at - 1, track);
    if (choice < 0) return false;
    preset.choice = static_cast<u32>(choice);
    preset.values_given = field(length, "params", at);
    if (!preset.values_given) return true;
    if (text[at] != '[') return false;
    u32 n = 0, i = at + 1;
    while (n < kControls) {
        while (i < length && (text[i] == ' ' || text[i] == ',' || text[i] == '\n' || text[i] == '\t' || text[i] == '\r')) ++i;
        if (i >= length || text[i] < '0' || text[i] > '9') break;
        u32 v = 0;
        while (i < length && text[i] >= '0' && text[i] <= '9') v = v > 32767 ? v : v * 10 + static_cast<u32>(text[i++] - '0');
        if (v > 32767) return false;
        preset.values[n++] = static_cast<i32>(v << 16);
    }
    return n == kControls;
}

/// @brief Check the before condition for auxiliary track selection and retained assignments.
/// @param a,b Read-only string borrowed for this call.
/// @return Whether the before check succeeded.
bool before(const browser::detail::String& a, const browser::detail::String& b) {
    for (u32 i = 0; i < a.length && i < b.length; ++i)
        if (a.text[i] != b.text[i]) return a.text[i] < b.text[i];
    return a.length < b.length;
}

// The folders of both roots with at least one preset that can run on this track,
// the installed ones first. Returns the folder count.
/// @brief The folders of both roots with at least one preset that can run on this track, the installed ones
///     first.
/// @param root_path Byte range for root path.
/// @param track Zero-based stock track index.
/// @param count Number of valid elements.
/// @return Scan root in the representation used by auxiliary track selection and retained assignments.
u32 scan_root(const char* root_path, u32 track, u32 count) {
    void* root = folder_open(root_path);
    if (!root) return count;
    char folder_path[kPathBytes], file_path[kPathBytes];
    for (const char* name; count < kFolders && (name = folder_next(root));) {
        if (name[0] == '.' || !join(folder_path, root_path, name)) continue;
        void* folder = folder_open(folder_path);
        if (!folder) continue;
        browser::detail::Row& row = folders[count];
        row = browser::detail::Row{};
        if (!browser::detail::name(row.name, name)) { folder_close(folder); continue; }
        row.id = static_cast<i32>(count);
        browser::detail::Item* first = items + preset_count;
        for (const char* file; preset_count < kPresets && (file = folder_next(folder));) {
            u32 n = 0;
            while (file[n]) ++n;
            if (file[0] == '.' || n < 6 || n - 5 >= kNameBytes || !same(file + n - 5, ".json", 5)) continue;
            if (!join(file_path, folder_path, file) || !read_preset(file_path, track, presets[preset_count])) continue;
            char label[kNameBytes];
            for (u32 i = 0; i < n - 5; ++i) label[i] = file[i];
            label[n - 5] = 0;
            browser::detail::Item& item = items[preset_count];
            item = browser::detail::Item{};
            if (!browser::detail::name(item.name, label)) continue;
            // Preset ids follow folder ids, so a highlight tells the two apart.
            item.id = static_cast<i32>(kFolders + preset_count);
            ++preset_count;
        }
        folder_close(folder);
        browser::detail::Item* last = items + preset_count;
        if (first == last) continue;  // nothing for this track in it
        row.items = browser::detail::Vector<browser::detail::Item>{0, first, last, last};
        ++count;
    }
    folder_close(root);
    return count;
}

/// @brief Resolve scan presets for auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @return Scan presets in the representation used by auxiliary track selection and retained assignments.
u32 scan_presets(u32 track) {
    preset_count = 0;
    u32 count = 0;
    for (const char* root : kPresetRoots) count = scan_root(root, track, count);
    // By name, as stock lists its folders; each row keeps its own items.
    for (u32 i = 1; i < count; ++i)
        for (u32 j = i; j > 0 && before(folders[j].name, folders[j - 1].name); --j) {
            const browser::detail::Row row = folders[j];
            folders[j] = folders[j - 1];
            folders[j - 1] = row;
        }
    for (u32 i = 0; i < count; ++i) folders[i].id = static_cast<i32>(i);
    return count;
}

// Stock reports highlights in both columns; moving onto a folder highlights its
// first preset. Whatever the mode, the last preset highlighted is the one a press
// of knobs 2-4 applies.
/// @brief Stock reports highlights in both columns; moving onto a folder highlights its first preset.
/// @param id Identifier used to resolve the registered entry.
void preset_highlight(void*, u32, i32 id) {
    if (id >= static_cast<i32>(kFolders) && id < static_cast<i32>(kFolders + preset_count))
        picked = static_cast<u32>(id) - kFolders;
}
/// @brief Apply preset during auxiliary track selection and retained assignments.
void apply_preset(void*, u32) {
    if (picked >= preset_count) return;
    const Preset& preset = presets[picked];
    take(preset_track, preset.choice);
    if (preset.values_given)
        for (u32 i = 0; i < kControls; ++i) param_set(preset_track, i, preset.values[i]);
}

/// @brief Open presets during auxiliary track selection and retained assignments.
/// @param track Zero-based stock track index.
/// @return Whether the open presets check succeeded.
bool open_presets(u32 track) {
    if (!takeable(track)) return false;
    const u32 count = scan_presets(track);
    if (!count) return false;
    preset_track = track;
    picked = kPresets;
    u32 initial = 0;
    if (const ControlMachine* m = holder(track))
        for (u32 i = 0; i < count; ++i)
            if (same(folders[i].name.text, m->name, folders[i].name.length)) initial = i;
    return browser::detail::open_rows(preset_session, folders, count, "preset", initial,
                                      browser::Callbacks{nullptr, apply_preset, nullptr, preset_highlight},
                                      static_cast<i32>(track), true);
}

/// @brief The audio side's copy of a track's words, as stock's audio loop reads them.
/// @param track Zero-based stock track index.
/// @return The encoded result `at<const volatile i32>(0x84eab39c + track * 0xe8)`.
const volatile i32* audio_words(u32 track) { return at<const volatile i32>(OPXY_STOCK(84eab39c) + track * 0xe8); }
// Audio side: CV output calls (one per audio block) since the CV track's mark
// was last seen, capped; it counts as held for kHeldCalls of them, far longer
// than the GUI takes to publish the mark again after a stock reset, unless the
// release ends the hold first.
/// Polling interval before a CV key is considered held.
const u32 kHeldCalls = 512;
/// Whether stored CV settings are unavailable.
u32 cv_missing = kHeldCalls;
/// @brief Check the CV held condition for auxiliary track selection and retained assignments.
/// @return Whether the CV held check succeeded.
bool cv_held() {
    const i32 last = audio_words(kCv)[kMarkWord];
    if (last == kAuxMark) cv_missing = 0;
    else if (last == kAuxRelease) cv_missing = kHeldCalls;
    else if (cv_missing < kHeldCalls) ++cv_missing;
    return cv_missing < kHeldCalls;
}
/// Audio side: the held CV notes were cleared and the gate lowered.
bool cv_silenced;
}

namespace {
/// @brief The service's entry points (TrackControl.hpp's AuxService).
/// @param track Zero-based stock track index.
/// @return Layout identifier for this selection.
u32 aux_engine(u32 track) {
    const ControlMachine* m = track >= kFirstAux ? holder(track) : nullptr;
    return m ? m->engine() : 0;
}

/// @brief Handle aux tick during auxiliary track selection and retained assignments.
void aux_tick() {
    // While stock loads a project, only the marks: the old project still plays.
    const bool loading = word(kProjectLoading);
    for (u32 t = kFirstAux; t < control::all_tracks; ++t) {
        if (!takeable(t)) continue;
        Kept* kept = kept_of(t);
        if (loaded && kept && !loading && word(kProjectsOpened) != loaded_over) {
            const u32 current = current_pattern(t), count = pattern_count(t);
            for (u32 p = 0; p < kPatterns; ++p) {
                if (!(kept->patterns & 1u << p)) continue;
                if (p < count && machine_has(t, p)) continue;
                kept->patterns &= ~(1u << p);
                if (p >= count) continue;
                for (u32 i = 0; i < kControls; ++i) {
                    if (p == current) param_set(t, i, kept->values[p][i]);
                    else *at<volatile i32>(pattern_block(t, p) + 0x3864 + i * 4) = kept->values[p][i];
                }
            }
        }
        // The mark goes out before a new pattern's controls, so the role never
        // plays them.
        const ControlMachine* m = holder(t);
        const u32 block = current_block(t);
        if (m || waiting(t)) mark(t);
        else unmark(t);
        if (loading) continue;
        // Only while playing: stopped, stock's own publish of the stored values stands.
        if (m && seen_block[t] && block != seen_block[t] && (byte(kPlaying) || byte(kPlaying + 1)))
            for (u32 i = 0; i < kControls; ++i) live_set(t, i, first_step_value(t, block, i));
        seen_block[t] = block;
    }
    if (!loading && word(kProjectsOpened) != loaded_over) loaded = false;
}
}

// 8c08f6ec: Shift + M1 on an aux track, which stock ignores. A track a
// machine can take over opens the chooser; a send opens its effect list
// through stock's Shift + track key (8c08f60c, from 8c091e24 with the aux
// controller), whose hook passes the sends on to stock.
/// 8c08f6ec: Shift + M1 on an aux track, which stock ignores.
const u32 kAuxController = 0x08014db4;
/// @brief Open the machine chooser for a supported auxiliary track.
void sdk_aux_machine_menu() {
#ifdef OPXY_STOCK_AUX_MENU
    // Without the input overlay this is the site's handler: the third send first, as
    // aux_menu.cpp asks it with the overlay.
    if (sdk_third_send && sdk_third_send->shiftM1()) return;
#endif
    const u32 track = byte(kSelectedTrack);
    if (takeable(track)) open_chooser(track);
    else if (track == 14 || track == 15) stock<void(u32, u32)>(OPXY_STOCK(8c08f60c))(kAuxController, track);
}

// 8c08f610: Shift + track key on an aux track. On one a machine holds, its
// presets; 1 when the list opened, else 0 and stock goes on (the sends' effects).
/// @brief 8c08f610: Shift + track key on an aux track (the third send answers first).
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @return One if the third send took it or the preset chooser opened.
u32 sdk_aux_shift_track(u32 controller, u32 track) {
    if (sdk_third_send && sdk_third_send->shiftTrack(controller, track)) return 1;
    return open_presets(track) ? 1 : 0;
}

// The shared LFO is the only stock page a replacement may use. The predicate
// also gates encoder presses, before the aux controller receives them.
/// @brief The shared LFO is the only stock page a replacement may use.
/// @param track Zero-based stock track index.
/// @return Whether the owns page check succeeded.
bool owns_page(u32 track) {
    const ControlMachine* m = holder(track);
    return m && !(m->shared_lfo && word(kAuxTab) == 3);
}

// 8c08f540: there is no implicit stock page fallback for a held track.
// Tabs inherited from another track/pattern resolve to the machine's page.
/// @brief 8c08f540: there is no implicit stock page fallback for a held track.
/// @return Page assigned to this auxiliary machine, subject to shared LFO handling.
i32 sdk_aux_page() {
    if (sdk_third_send) {
        const i32 page = sdk_third_send->page();
        if (page >= 0) return page;
    }
    const u32 track = byte(kSelectedTrack);
    const ControlMachine* m = waiting(track) ? named(track) : holder(track);  // a waiting one's page says why
    return m && !(m->shared_lfo && word(kAuxTab) == 3) ? static_cast<i32>(m->page_id()) : -1;
}

// Before stock's aux key dispatch: CV's M2 may otherwise ignore the key and
// M3 may toggle its stock function. M2/M3 (and M4 without sharedLfo) are machine
// actions and leave the current page alone. The callback sees the last key
// once on its next tick. Encoder clicks have already selected alternates in
// sdk_synth_press; consume them so CV cannot perform another action.
// 0 delegates; 1/2 return stock's page-key/click result (0/1) from the stub.
/// @brief Before stock's aux key dispatch: CV's M2 may otherwise ignore the key and M3 may toggle its stock
///     function.
/// @param controller Active controller borrowed from stock.
/// @param event Incoming event borrowed until return.
/// @return Key selected for this operation.
u32 sdk_aux_key(u32 controller, const u32* event) {
    if (sdk_third_send && event) sdk_third_send->key(controller, event);  // always goes on
    const u32 track = byte(kSelectedTrack);
    const ControlMachine* m = holder(track);
    if (!event) return 0;
    const u32 key = event[0];
    if (!m) return !waiting(track) ? 0 : key == 7 || key == 8 ? 1 : key >= 10 && key <= 13 ? 2 : 0;
    if (key >= 6 && key <= 9) {
        if (key == 9 && m->shared_lfo) return 0;
        if (key == 6) stock<void(u32, u32)>(OPXY_STOCK(8c08f74c))(controller, 0);
        sdk_synth_queue_page_key(track, key - 5);
        return 1;
    }
    return key >= 10 && key <= 13 && owns_page(track) ? 2 : 0;
}

// Before stock translates a tab to CV parameter indices. The SDK editor
// retains stepping, fine turns and locks, but stock CV's page logic never runs.
/// @brief Before stock translates a tab to CV parameter indices.
/// @param controller Active controller borrowed from stock.
/// @param encoder Physical control position before parameter remapping.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
u32 sdk_aux_machine_turn(u32 controller, u32 encoder, u32 event) {
#ifdef OPXY_STOCK_AUX_MENU
    // Without the input overlay this is the site's handler: the third send first.
    if (sdk_third_send && sdk_third_send->turn(controller, encoder, event)) return 1;
#else
    (void)controller;
#endif
    const u32 track = byte(kSelectedTrack);
    if (!owns_page(track)) return waiting(track) && word(kAuxTab) != 3;
    if (encoder < 8) sdk_effect_turn(kProject, track, encoder % 4, event);
    return 1;
}

// 8d53d2a0: the name of the aux LFO's engine destination `slot` (0..3, the
// track's words 0..3) while a machine holds `track`: that parameter's name in
// the machine's engine record, as an instrument track's LFO shows it; else 0
// for stock's "param1".."param4".
/// @brief Resolve the modulation target's name for the active page.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @return Borrowed pointer, null if no matching record is available.
const char* sdk_aux_lfo_label(u32 track, u32 slot) {
    const ControlMachine* m = slot < opxy::page_controls ? holder(track) : nullptr;
    return m ? stock<const char*(u32, u32)>(OPXY_STOCK(8d506c4c))(m->engine(), slot) : nullptr;
}

/// @brief Audio-side LFO telemetry belongs to the aux service that installs its hook.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @param wave Selected source waveform.
/// @param depth Current nesting or traversal level.
extern "C" void sdk_lfo_aux_publish(u32 track, u32 slot, i32 wave, i32 depth) {
    stock<void(u32, u32, i32, i32)>(OPXY_STOCK(8d4d68b8))(track, slot, wave, depth);
    if (track != kCv) return;
    // Q15 x Q15, doubled: -1 x -1 would be 2^31, so it saturates. The product
    // fits 32 bits (at most 2^30), so no 64-bit multiply needs the runtime.
    const i32 product = (depth >> 16) * (wave >> 16);
    const i32 amount = product >= 0x40000000 ? 0x7fffffff : product * 2;
    stock<u32(u32, u32)>(OPXY_STOCK(8d4d666a))(25, (0xa0000000u | kCv << 24) | (slot & 0xff) << 16 | static_cast<u32>(amount) >> 16);
}

/// @brief 8d512214, audio side: CV output, unless a machine holds the CV track.
/// @param argument Payload retained until callback dispatch.
void sdk_cv_output(u32 argument) {
    if (!cv_held()) {
        cv_silenced = false;
        stock<void(u32)>(OPXY_STOCK(8d50f1cc))(argument);
        return;
    }
    if (cv_silenced) return;
    stock<void()>(OPXY_STOCK(8d5b59a0))();
    stock<void(u32)>(OPXY_STOCK(8d5b5f78))(0);
    cv_silenced = true;
}

/// @brief 8d50e95c, audio side: a note on the CV track raises the gate, unless held.
/// @param a Left operand.
/// @param b Right operand.
/// @param c Character or code from the current record.
void sdk_cv_gate_on(u32 a, u32 b, u32 c) {
    if (cv_missing >= kHeldCalls && audio_words(kCv)[kMarkWord] != kAuxMark)
        stock<void(u32, u32, u32)>(OPXY_STOCK(8d5b5fe0))(a, b, c);
}

namespace {
// The role's controls kept aside for a pattern a machine holds, or null.
// Only for a pattern a machine still holds: stock may have pasted or cleared a
// role pattern over one a machine held, without the chooser.
/// @brief The role's controls kept aside for a pattern a machine holds, or null.
/// @param track Zero-based stock track index.
/// @param pattern Pattern belonging to the selected project.
/// @return Borrowed pointer, null if no matching record is available.
const i32* aux_kept(u32 track, u32 pattern) {
    const Kept* kept = kept_of(track);
    if (!kept || pattern >= kPatterns || !(kept->patterns & 1u << pattern) || pattern >= pattern_count(track) ||
        !machine_has(track, pattern))
        return nullptr;
    return kept->values[pattern];
}

// After a project loads: the role's controls kept for `pattern` of `track`.
// Called from inside stock's project load, while the project is not yet in
// use (stock asserts if its track data is touched then, data.cpp:985): it only
// records them; the next GUI tick gives them back to a pattern that holds no
// machine any more and marks the track.
/// @brief After a project loads: the role's controls kept for pattern of track.
/// @param track Zero-based stock track index.
/// @param pattern Pattern belonging to the selected project.
/// @param controls Current parameter bank.
void aux_restore(u32 track, u32 pattern, const i32* controls) {
    Kept* kept = kept_of(track);
    if (!kept || pattern >= kPatterns) return;
    seen_block[track] = 0;
    if (!controls) { kept->patterns &= ~(1u << pattern); return; }
    for (u32 c = 0; c < kControls; ++c) kept->values[pattern][c] = controls[c];
    kept->patterns |= 1u << pattern;
}

// Before a project loads, and for a new one: no controls kept. Records only, as
// aux_restore does.
/// @brief Before a project loads, and for a new one: no controls kept.
void aux_forget() {
    cv_kept.patterns = 0;
    loaded = true;
    loaded_over = word(kProjectsOpened);
    // Another project's pattern blocks: no pattern change to publish.
    for (u32 t = 0; t < control::all_tracks; ++t) seen_block[t] = 0;
}
}

/// @brief On the GUI role at startup (startup.cpp): track control, the project companion and
///     SynthControls.cpp, a shared unit, reach this service through these pointers only.
void sdk_aux_startup() {
    sdk_aux = AuxService{aux_engine, aux_tick, aux_kept, aux_restore, aux_forget};
    sdk_aux_engine = aux_engine;
    sdk_aux_owns_page = owns_page;
}
