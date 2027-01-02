/// @file

// Synths with track control: their table, built at startup from their records
// (MachineTables.cpp); the GUI-tick overlay lives in TrackControl.cpp.
#pragma once
#include <opxy/track_control.hpp>

namespace opxy { namespace platform {

/// Registration for an auxiliary controller and its callback state.
struct ControlMachine {
    /// Absolute symbol: the engine ID, supplied at link time.
    const char* id;
    /// The producer has completed its update.
    int (*ready)();
    /// Each copy's state: copy 0 for a unique machine, else the copy's track.
    void (*reset)(u32 copy);
    /// Control values captured for this callback.
    void (*control)(u32 copy, const control::Input*, control::Overlay*);
    /// What it keeps with each project (ProjectCompanion.cpp): its machine ID, at most saved_bytes, and
    ///     save/load, or 0 and null when it keeps nothing.
    const char* name;
    /// Extent of saved in bytes.
    u32 saved_bytes;
    /// Dispatch save through the registration for auxiliary controller overlays and note routing.
    u32 (*save)(u8* data);
    /// Dispatch load through the registration for auxiliary controller overlays and note routing.
    void (*load)(const u8* data, u32 bytes);
    /// Runs only while one track holds it.
    bool unique;
    // The aux tracks it may take over (AuxTracks.cpp), one bit per track
    // index, or 0; then its own screen page (an absolute symbol, or null) and
    // its eight controls' defaults, which it starts from on an aux track.
    /// Controller assigned to an auxiliary track.
    u32 aux;
    /// Page number assigned by the active layout.
    const char* page;
    /// Fixed storage for defaults in auxiliary controller overlays and note routing.
    i32 defaults[8];
    /// Explicitly use the shared M4 page; otherwise all page keys belong to the machine.
    bool shared_lfo;
    /// This machine subscribes to live input on its selected aux track.
    bool input_notes;
    /// @brief Firmware machine number in the current selection.
    /// @return Engine in the representation used by auxiliary controller overlays and note routing.
    u32 engine() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(id)); }
    /// @brief Resolve page ID for auxiliary controller overlays and note routing.
    /// @return Layout identifier for this selection.
    u32 page_id() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(page)); }
};
#if defined(OPXY_PRESET_STORAGE)
// Registration is private to the resident base. A downloaded machine may not
// extend ControlMachine, acquire a preset namespace or change the file ABI.
/// @brief Length of the preset prefix registered for this complete controller ID.
/// @param row Borrowed live control row.
/// @return Zero for unregistered controllers and all unloaded rows.
inline u32 residentPrefix(const ControlMachine& row) {
    if (!row.name) return 0;
#ifdef OPXY_RESIDENT_PRESETS
    struct Entry { const char* name; u32 length; };
#define OPXY_PRESET_ENTRY(id, length) {#id, length},
    static constexpr Entry owners[] = {OPXY_RESIDENT_PRESETS(OPXY_PRESET_ENTRY)};
#undef OPXY_PRESET_ENTRY
    for (const auto& owner : owners) {
        u32 i = 0;
        while (owner.name[i] && owner.name[i] == row.name[i]) ++i;
        if (!owner.name[i] && !row.name[i]) return owner.length;
    }
#endif
    return 0;
}
#endif
// The engine whose machine runs on a track: stock's engine on an instrument
// track, the machine holding an aux track, else 0. GUI only (TrackControl.cpp).
/// @brief The engine whose machine runs on a track: stock's engine on an instrument track, the machine
///     holding an aux track, else 0.
/// @param track Zero-based stock track index.
/// @return Layout identifier for this selection.
u32 control_engine(u32 track);
/// @brief Whether a control machine's registration is in place. Within one stretch of the GUI tick that runs no
///     machine and changes no assignment, a machine found in place is not checked again.
/// @param m Its row of sdk_control_machines.
/// @return True when it can run.
bool control_ready(const ControlMachine& m);
/// @brief Forget what control_ready, instrument_engine and track_block found: called before anything that can change a
///     registration or a track's engine or pattern.
void control_ready_forget();
/// @brief Stock's engine on an instrument track, looked up once in such a stretch: stock's lookup is slow, and one
///     tick asks for the same tracks many times.
/// @param track Zero-based instrument track index.
/// @return Stock's engine number.
u32 instrument_engine(u32 track);
/// @brief A track's current pattern, looked up as instrument_engine is.
/// @param track Zero-based stock track index.
/// @return Its address in the open project.
u32 track_block(u32 track);
// A machine that keeps data with projects, before control_load gives it a project's
// (TrackControlProject.cpp): reset now, as it never is on arrival. GUI only.
/// @brief A machine that keeps data with projects, before control_load gives it a project's
///     (TrackControlProject.cpp): reset now, as it never is on arrival.
/// @param machine Read-only control machine borrowed for this call.
void control_loaded(const ControlMachine& machine);
// Stock's value of a parameter changed beneath any overlay (a stored write):
// what the overlay's release restores. GUI only (TrackControl.cpp).
/// @brief Stock's value of a parameter changed beneath any overlay (a stored write): what the overlay's
///     release restores.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
void control_stock_set(u32 track, u32 index, i32 value);
// What the aux service publishes in a held aux track's last live word (AuxTracks.cpp):
// the mark while a machine holds it, then for a few ticks the release. Never
// stored; machines see the stored value instead.
const i32 kAuxMark = 0x4f584155, /**< Stock address for aux mark in this firmware profile. */
    kAuxRelease = 0x4f58524c; /**< Stock address for aux release in this firmware profile. */  // "OXAU", "OXRL"
/// The aux service (AuxTracks.cpp), linked only for a machine that takes over aux tracks: its entry points,
///     which its startup fills in; null without it.
struct AuxService {
    /// The engine of the machine holding an aux track, or 0.
    u32 (*engine)(u32 track);
    /// Once per GUI tick, before the machines run.
    void (*tick)();
    /// What to save: the stock role's controls kept aside for a pattern a machine holds, or null.
    const i32* (*kept)(u32 track, u32 pattern);
    /// Restore one pattern's kept controls; null clears only that pattern.
    void (*restore)(u32 track, u32 pattern, const i32* controls);
    /// Before a load and for a new project: nothing kept.
    void (*forget)();
};
}}

extern "C" {
// The table startup builds from the selected machines' records (MachineTables.cpp).
/// @return Linker-supplied address for auxiliary controller overlays and note routing.
extern const opxy::platform::ControlMachine* sdk_control_machines __asm__("sdk_control_machines");
/// @return Linker-supplied address for auxiliary controller overlays and note routing.
extern opxy::u32 sdk_control_machine_count __asm__("sdk_control_machine_count");
/// What to call with a running machine's row before its code goes, so the project keeps its data; null until the
///     control service has seen a project (TrackControlProject.cpp).
extern void (*sdk_control_stopping)(const opxy::platform::ControlMachine&) __asm__("sdk_control_stopping");
/// What to call with a machine's row once its code is there, before it is ready: it gets what the project holds for
///     it. On the worker. Null as sdk_control_stopping is.
extern void (*sdk_control_starting)(const opxy::platform::ControlMachine&) __asm__("sdk_control_starting");
/// @brief GUI-side work, once per stock controller update.
void sdk_gui_tick() __asm__("sdk_gui_tick");
/// @brief The base has the page keys (trackControl.pageKeys).
/// @return 1.
int sdk_control_page_keys() __asm__("sdk_control_page_keys");
/// @brief Draw the step lights of the page that owns them, after stock has composed the key levels.
/// @param context Stock's argument, passed on.
/// @param levels The 72 key levels.
void sdk_step_lights(opxy::u32 context, opxy::u16* levels) __asm__("sdk_step_lights");
#ifdef OPXY_PERFORMANCE_SOURCES
/// @brief Route a physical key before stock page dispatch.
/// @param track Zero-based AUX index.
/// @param key Stock key code.
/// @return 0 for ordinary SDK dispatch, 1 for machine, 2 for a stock chord.
opxy::u32 sdk_performance_key(opxy::u32 track, opxy::u32 key);
/// @brief Capture encoder movement before the ordinary parameter editor.
/// @param track Zero-based AUX index.
/// @param encoder Physical position, zero through three.
/// @param event Borrowed movement data.
/// @return True when the AUX machine owns this turn.
bool sdk_performance_turn(opxy::u32 track, opxy::u32 encoder, const opxy::i32* event);
#endif
// A project replacement invalidates transient edits/overlays without touching stock's buffers.
void sdk_control_forget() __asm__("sdk_control_forget");
/// @return Linker-supplied address for auxiliary controller overlays and note routing.
extern opxy::platform::AuxService sdk_aux __asm__("sdk_aux");
// The aux service's startup on the GUI role, from startup.cpp when it is linked.
void sdk_aux_startup() __asm__("sdk_aux_startup");
/// @brief The sequencer's parameter-lock writes (TrackControl.cpp, "Locks win").
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
void sdk_param_step_set(opxy::u32 project, opxy::u32 track, opxy::u32 index, opxy::i32 value)
    __asm__("sdk_param_step_set");
/// @brief Request an edit to the saved track parameter.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
void sdk_param_edit_set(opxy::u32 project, opxy::u32 track, opxy::u32 index, opxy::i32 value)
    __asm__("sdk_param_edit_set");
/// @brief A turn event (stock's step first) of track's encoder at parameter slot: true when the track's
///     machine takes its own turns, which then edit nothing.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @param event Incoming event borrowed until return.
/// @return Whether the control turn offer check succeeded.
bool sdk_control_turn_offer(opxy::u32 track, opxy::u32 slot, const opxy::i32* event)
    __asm__("sdk_control_turn_offer");
/// @brief A keyboard key, before stock plays it (extension_stock.cpp): 1 when a page that takes the keyboard
/// took it (track_control.cpp).
/// 0 keeps stock routing, 1 consumes the key. Bit 8 selects preview routing.
/// The low byte is the track. The upper half is zero for the original pitch
/// or the destination MIDI pitch plus one (including MIDI pitch zero).
/// @param track The track it is for: the selected one, or the one a MIDI channel plays.
/// @param note The key.
/// @param pressed Its press, or 0 for its release.
/// @param event Null for the device's keys; a MIDI-in note's message, 4 bytes on.
/// @return The routing above.
opxy::u32 sdk_control_key_offer(opxy::u32 track, opxy::u32 note, opxy::u32 pressed, const void* event)
    __asm__("sdk_control_key_offer");
/// @brief A queued key event (extension_stock.cpp, before the extensions' router): 1 when a page that takes the
/// track keys took it.
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
opxy::u32 sdk_control_track_key(const opxy::u32* event) __asm__("sdk_control_track_key");
/// @brief A queued key event, first (extension_stock.cpp): 1 when a page that takes Record (own_record_key) took
/// it. Every event also tells the SDK the queued-key hook runs (Input::record_key_owned).
/// @param event The queued key: its number, its value (0 on release) and its time.
/// @return 1 when the page took it, 0 for stock.
opxy::u32 sdk_control_record_key(const opxy::u32* event) __asm__("sdk_control_record_key");
/// @brief The value stock's displayed-value getter shows before its LFO amount, through the jump hook
///     sdk_param_shown_hook (track_control_hooks.s).
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param stock_amount Original stock control value.
/// @return Modulation applied to the displayed held parameter.
opxy::i32 sdk_lfo_held_amount(opxy::u32 track, opxy::u32 index, opxy::i32 stock_amount) __asm__("sdk_lfo_held_amount");
/// @brief Expose an auxiliary controller's modulation target to the shared LFO page.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @param wave Selected source waveform.
/// @param depth Current nesting or traversal level.
void sdk_lfo_aux_publish(opxy::u32 track, opxy::u32 slot, opxy::i32 wave, opxy::i32 depth) __asm__("sdk_lfo_aux_publish");
/// @brief Map a visible position to its stored parameter slot.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param playing Whether the sequencer is advancing.
/// @return Visible control word after resolving overlays, live edits and stock modulation.
opxy::i32 sdk_param_shown(opxy::u32 project, opxy::u32 track, opxy::u32 index, opxy::u32 playing)
    __asm__("sdk_param_shown");
}
