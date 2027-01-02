/// @file

// Note players: a player is a stock Maestro object whose method table
// replaces the type, routing mode, note-on and note-off methods (Players.cpp). Stock's
// clocked step plays the chord records note-on appends, and releases them.
#pragma once
#include <opxy/player.hpp>
#include "../runtime/StockSymbol.hpp"

namespace opxy { namespace platform {
/// Accepted MIDI notes, including keys temporarily silent during a rest.
struct PlayerRoots {
    u32 bits[4]; ///< One bit per MIDI pitch.
    /// @param root MIDI pitch to query.
    /// @return Whether this root is owned by the player.
    bool owns(u32 root) const { return root < 128 && (bits[root / 32] & (1u << (root % 32))); }
    /// @brief Accept a root on press.
    /// @param root MIDI pitch to update. Values above 127 are ignored.
    void take(u32 root) { if (root < 128) bits[root / 32] |= 1u << (root % 32); }
    /// @brief Revoke a released root.
    /// @param root MIDI pitch to update. Values above 127 are ignored.
    void forget(u32 root) { if (root < 128) bits[root / 32] &= ~(1u << (root % 32)); }
    /// @brief Forget all roots.
    void clear() { for (u32 i = 0; i < 4; ++i) bits[i] = 0; }
};
// The stock object ends below 0x480, and State starts at 0x800 (Players.cpp).
// The transient ledger is outside both and outside all lifecycle kept copies.
/// Start of the transient notes in the player slot.
const u32 kPlayerRootsOffset = 0x7f0;
static_assert(kPlayerRootsOffset >= 0x480 && kPlayerRootsOffset + sizeof(PlayerRoots) <= 0x800,
              "Root ownership overlaps the stock object or State");
/// @param object Current player slot.
/// @return Temporary root ownership for this track slot.
inline PlayerRoots& player_roots(void* object) {
    return *reinterpret_cast<PlayerRoots*>(static_cast<char*>(object) + kPlayerRootsOffset);
}
// A player's shift row: its enums' choice counts and default words.
// Entry i sits under page i / 4, encoder i % 4, as in a synth's Shift row.
/// A player's shift row: its enums' choice counts and default words.
struct PlayerShift {
    /// 1..4 controls, 1..8 on a paged player.
    u32 count;
    /// 2..255 each, 0 beyond count.
    u8 choices[8];
    /// Each default choice's centre word.
    i32 defaults[8];
};
// GUI-written input beside a player's State (Players.cpp): the shift row's
// words, Shift+turn detent sums, encoder click counts and (SDK 1.39, the
// player_buttons service) Shift + button press counts. Written only by the
// GUI and read on any role.
/// GUI-written input beside a player's State (Players.cpp): the shift row's words, Shift+turn detent sums,
///     encoder click counts and (the player_buttons service) Shift + button press counts.
struct PlayerInput {
    /// Normalized controls on the Shift row.
    i32 shift_value[8];
    /// Wrapping detent counters for turns made with Shift.
    i32 shift_turns[8];
    /// Per-encoder counters observed by the player.
    u8 clicks[4];
    /// Button press counters for claimed Shift chords.
    u8 shift_presses[4];
};
// SDK 1.44: the detent sums of every encoder's turns without Shift (Players.cpp's
// turn entry), with a count of the turns that moved them: Controls.turns, for a
// player declaring encoderTurns. turns and events are written only by the GUI (and
// zeroed by a build); read is written by the player's adapter on the sequencer; all
// are read on any role.
// They follow the input but are not part of it: the lifecycle's kept copies
// (PlayerLifecycle.cpp) hold State and the input only, so their room is as it
// was without the counts, and every build, a restoring one too, zeroes them. read
// is where the player last took them (its adapter, after each press and update it
// handed them to): Controls.turned is the detents since, so the player keeps no
// baseline in State, which resets, the default reset's zeroing and saved project
// bytes could otherwise change under it.
/// The detent sums of every encoder's turns without Shift (Players.cpp's turn entry), with a count of the
///     turns that moved them: Controls.turns, for a player declaring encoderTurns.
struct PlayerTurns {
    /// Encoder movements collected since the previous tick.
    i32 turns[8];
    /// Wrapping, one per turn with detents counted in turns.
    u32 events;
    /// The counts' low 16 bits a press or an update last took.
    u16 read[8];
};
/// Profile layout value for player turns offset in scheduling held chords on the player clock.
const u32 kPlayerTurnsOffset = 0x1048;
static_assert(0x800 + opxy::player::state_bytes + sizeof(PlayerInput) <= kPlayerTurnsOffset,
              "The turn counts overlap the player's input");
/// @brief Resolve player turns for scheduling held chords on the player clock.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Pointer into the storage used for scheduling held chords on the player clock.
inline volatile PlayerTurns* player_turns(void* object) {
    return reinterpret_cast<volatile PlayerTurns*>(static_cast<char*>(object) + kPlayerTurnsOffset);
}
/// A player declaring projectState (PlayerProject.cpp): its machine ID and its adapter's calls of its own
///     save and load on a State (opxy/player.hpp).
struct PlayerSaved {
    /// Stable lookup key within the owning registry.
    const char* id;
    /// Dispatch save through the registration for scheduling held chords on the player clock.
    u32 (*save)(const void* state, u8* out, u32 capacity);
    /// Dispatch load through the registration for scheduling held chords on the player clock.
    bool (*load)(void* state, const u8* in, u32 size);
};
// SDK 1.44: a player declaring a room above the default (projectStateBytes) or extra state
// (stateExtraBytes): its PlayerSaved leads this, which its adapter defines (adapters.py
// player_saved_values). The project service reads the rest only for a player its build lists
// (PlayerProject.cpp kSized, kExtras): the project service's buffers for it (null for none) and
// its extra bytes' banks (one per instrument track, then the save's copy; null for none).
/// A player declaring a room above the default (projectStateBytes) or extra state (stateExtraBytes): its
///     PlayerSaved leads this, which its adapter defines (adapters.py player_saved_values).
struct PlayerSavedMore {
    /// State preserved across replacement of the active selection.
    PlayerSaved saved;
    /// Reference to room used by scheduling held chords on the player clock.
    u8* room;
    /// Dispatch extra bank through the registration for scheduling held chords on the player clock.
    u8* (*extra_bank)(u32 index);
};
/// A player's room with the project service (PlayerProject.cpp): its machine ID, the most its save may write,
///     whether that is above the default (a big room) and, for one, the service's buffers for it
///     (opxy/player.hpp project_room_bytes), or null while it has none.
struct PlayerRoom {
    /// The machine ID.
    const char* id;
    /// The most its save may write.
    u32 bytes;
    /// Above opxy::player::project_state_bytes.
    bool big;
    /// A big room's buffers, or null.
    u8* room;
};
/// A player declaring globalState (PlayerGlobal.cpp): its machine ID and its adapter's calls of its own
///     save_global and load_global on a State (opxy/player.hpp).
struct PlayerGlobal {
    /// Stable lookup key within the owning registry.
    const char* id;
    /// Dispatch save through the registration for scheduling held chords on the player clock.
    u32 (*save)(const void* state, u8* out, u32 capacity);
    /// Dispatch load through the registration for scheduling held chords on the player clock.
    void (*load)(void* state, const u8* in, u32 size);
};
// A linked player. In a browser kit an unselected player's lookup resolves to
// a function returning null.
/// A linked player.
struct Player {
    /// Absolute symbol: the player's stock type, supplied at link time.
    const char* type_id;
    /// Display string borrowed from the registration record.
    const char* name;
    /// Profile method slots in firmware order.
    const void* const* vtable;
    /// Absolute symbol: its own page ID, or null without one.
    const char* page;
    /// 1 while that page is in its slot.
    int (*page_ready)();
    /// Enum choice counts; one is an absent slot; zero keeps stock editing.
    u8 steps[8];
    /// A press switches the page between the first four and the last four.
    bool paged;
    /// "press": "click": encoder 4's press is only a click, never stock's toggle.
    bool clicks;
    /// Bit b, button b (opxy::player::minus_button..) it takes with Shift.
    u8 shift_buttons;
    /// Its shift row, or null.
    const PlayerShift* shift;
    /// Its project state's calls, or null.
    const PlayerSaved* saved;
    /// Its loop() on the object (start: a transport start), or null.
    void (*loop)(void* object, u32 start);
    /// Its device-wide state's calls, or null.
    const PlayerGlobal* global;
    // SDK 1.44, encoderTurns: the encoders (bit row + k) whose turns, without Shift, the turn
    // entry only counts and does not edit their controls with, now; or null (edits them all).
    // Asked of the object, so the player answers from its State and the Controls its next
    // tick will read (a Shift-row turn not yet applied included).
    /// EncoderTurns: the encoders (bit row + k) whose turns, without Shift, the turn entry only counts and
    ///     does not edit their controls with, now; or null (edits them all).
    u32 (*turns_only)(void* object);
    /// @brief Discriminator selecting the registered implementation.
    /// @return Type in the representation used by scheduling held chords on the player clock.
    u32 type() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(type_id)); }
};
struct Record;
struct Screen;
/// Registered callbacks and storage for one player type.
struct PlayerEntry {
    /// Dispatch player through the registration for scheduling held chords on the player clock.
    const Player* (*player)();
};

// The SDK state area inside a stock player slot, zeroed when the player is created.
void* player_state(void* object);
// The GUI-written input area after it, set to the shift row's defaults then.
volatile PlayerInput* player_input(void* object);
// The track's player object when it has this method table, else null.
void* player_object(u32 track, const void* const* vtable);
// The linked player of this stock type, else null (building the machine tables first). A mod's is its slot's, at once.
const Player* player_owned(u32 type);
// The linked player whose object the track holds, and that object; else null. It goes over no table: the object tells
// its type.
const Player* player_on(u32 track, void*& object);
// The controls Players.cpp builds for every player (Controls up to clicks, without
// SDK 1.31's instrument and SDK 1.39's shift_presses), written to the first bytes of
// *into, which a declaring player's larger Controls extends.
void player_base_controls(void* object, void* into);
// Registers a player's own page (sdk_register_screen) and, once one is in
// place, lets the compositor paint it for the Maestro page. Installs the
// per-frame Shift publication and routes the press either way: the press
// switches a paged player's page only while that page is in place, and is
// counted in an unpaged player's clicks.
int register_player_page(const Record* record, const Screen* screen);
// The first parameter the track's page shows: 4 on a paged player's second page, else 0.
u32 player_row(u32 track);
// The page stock selected for the last GUI frame (Players.cpp, published by the
// compositor's substitute); kMaestroPage while a player's page is shown.
extern volatile u32 player_page_selected;
/// The stock Maestro page (chord.svg), which a player's page replaces.
const u32 kMaestroPage = 46;
// The track's eight parameters.
#if OPXY_PLAYER_INSTRUMENT
// A player declaring resources.trackInstrument (or SDK 1.25 to 1.30) compiles its own units with
// OPXY_PLAYER_INSTRUMENT (tooling/native.py): its controls come from the track
// instrument's unit, which adds Controls.instrument to Players.cpp's.
// The track instrument's controls with instrument (TrackInstrument.cpp), written to
// the first bytes of *into, as player_base_controls.
void sdk_instrument_controls_into(void* object, void* into) __asm__("sdk_instrument_controls_into");
static inline void own_base_controls(void* object, void* into) { sdk_instrument_controls_into(object, into); }
#if !defined(OPXY_SDK_V2) && !OPXY_PLAYER_BUTTONS && !OPXY_PLAYER_TURNS && !OPXY_PLAYER_NOTE_SOURCE
opxy::player::Controls sdk_instrument_controls(void* object) __asm__("sdk_instrument_controls");
static inline opxy::player::Controls player_controls(void* object) { return sdk_instrument_controls(object); }
#endif
#else
/// @brief Handle own base controls during scheduling held chords on the player clock.
/// @param object Borrowed object supplied by the current stock callback.
/// @param into Borrowed into for this call.
static inline void own_base_controls(void* object, void* into) { player_base_controls(object, into); }
#if !defined(OPXY_SDK_V2) && !OPXY_PLAYER_BUTTONS && !OPXY_PLAYER_TURNS && !OPXY_PLAYER_NOTE_SOURCE
opxy::player::Controls player_controls(void* object);
#endif
#endif
#if defined(OPXY_SDK_V2) || OPXY_PLAYER_BUTTONS || OPXY_PLAYER_TURNS || OPXY_PLAYER_NOTE_SOURCE
// SDK 1.39: a player declaring resources.shiftButtons compiles its own units with
// OPXY_PLAYER_BUTTONS (tooling/native.py), SDK 1.44: one declaring
// resources.encoderTurns with OPXY_PLAYER_TURNS, and SDK 1.46: one declaring
// resources.noteSource with OPXY_PLAYER_NOTE_SOURCE. Its controls are those above, filled
// in place, with the members it declares appended from the input beside State: the
// Shift + button presses (PlayerButtons.cpp counts them), then the turn counts
// after the input (Players.cpp's turn entry counts them), then the note source, which
// is OtherNote here and the press's own in press (player_object.cpp.in).
/// @brief Resolve controls with presses for scheduling held chords on the player clock.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Computed controls for this operation.
static inline opxy::player::Controls controls_with_presses(void* object) {
#if defined(OPXY_SDK_V2)
    // The platform fills its original 112- or 116-byte record. Copy only that
    // prefix into the fixed snapshot. Never reinterpret the full v2 object as v1.
    opxy::player::v1::Controls prefix;
    static_assert(sizeof(prefix) == (opxy::player::hasTrackInstrument() ? 116 : 112),
                  "The control prefix must match the requested service");
    own_base_controls(object, &prefix);
    opxy::player::Controls controls{};
    __builtin_memcpy(&controls, &prefix, sizeof(prefix));
#else
    opxy::player::Controls controls;
    own_base_controls(object, &controls);
#endif
#if OPXY_PLAYER_BUTTONS
    const volatile PlayerInput* input = player_input(object);
    for (u32 i = 0; i < 4; ++i) controls.shift_presses[i] = input->shift_presses[i];
#endif
#if OPXY_PLAYER_TURNS
    const volatile PlayerTurns* turns = player_turns(object);
    for (u32 i = 0; i < 8; ++i) {
        const i32 now = turns->turns[i];
        controls.turns[i] = now;
        controls.turned[i] = static_cast<short>(static_cast<u16>(static_cast<u16>(now) - turns->read[i]));
    }
#endif
#if OPXY_PLAYER_NOTE_SOURCE
    controls.note_source = opxy::player::NoteSource::OtherNote;
#endif
    return controls;
}
#endif
/// @brief Appends one chord record that stock plays from the next step and releases with the key root; drops
///     the plan when the object already holds eight.
/// @param object Borrowed object supplied by the current stock callback.
/// @param root Note that owns the scheduled chord.
/// @param plan Read-only plan borrowed for this call.
void play_plan(void* object, u32 root, const opxy::player::Plan& plan);
/// @brief Changes an existing root only; a stale update cannot revive a released key.
/// @param object Borrowed object supplied by the current stock callback.
/// @param update Read-only update borrowed for this call.
void update_plan(void* object, const opxy::player::v1::Update& update);
// GUI snapshot of notes stock has emitted and still holds.
void player_output(void* object, opxy::player::Display& display);
// Track mute, on the sequencer right before stock's step: while the object's track is muted in
// the current scene, the tones that step would start are dropped (PlayerPlans.hpp
// player_park_due). Stock's sequencer and its arpeggiator ask the same scene flags of the
// track (8d584474, muted when they are 2) before each note-on, and neither stops on a mute:
// the player keeps running, its sounding notes end at their own release, and it sounds again
// from the first tone due after the unmute.
void player_mute_gate(void* object);
#if OPXY_PLAYER_NOTE_SOURCE
// SDK 1.46, the player_source service (player_source_hooks.s), linked only with a player
// declaring resources.noteSource: where the note stock is handing the track's player came
// from (opxy::player::NoteSource). The service's stub at stock's call of the player's note-on
// (8d595b6e, in note start) writes it from note start's own arguments right before the call,
// on the sequencer role; the declaring player's press reads it.
extern "C" volatile u8 sdk_player_note_source __asm__("sdk_player_note_source");
#endif
#if OPXY_PLAYER_TONE_PITCH
// SDK 1.46, the tone_pitch service (TonePitch.cpp), linked only with a player declaring
// resources.tonePitch: play_plan and update_plan, then the offset of each tone they added
// kept in its chord record's spare byte (PlayerTone::unused[0], which stock never reads),
// so it moves with the tone when stock compacts the records.
void tone_play(void* object, u32 root, const opxy::player::Plan& plan);
/// @brief Handle tone update during scheduling held chords on the player clock.
/// @param object Borrowed object supplied by the current stock callback.
/// @param update Read-only update borrowed for this call.
void tone_update(void* object, const opxy::player::v1::Update& update);
// Stock's step of the object (kMaestroStep), during which the service's start hook reads
// the offset of each tone the step starts; no other object's tones are read.
void tone_step(void* object);
#endif
/// Stock Maestro methods a player keeps.
OPXY_STOCK_AT(kMaestroVtable, 8409f6d0);
/// +0x18 (object, note).
OPXY_STOCK_AT(kMaestroRelease, 8d57d744);
/// +0x1c (object).
OPXY_STOCK_AT(kMaestroReset, 8d57d9a2);
/// +0x28 (object).
OPXY_STOCK_AT(kMaestroAllOff, 8d57d414);
/// +0x2c (object): whether it holds a chord record.
OPXY_STOCK_AT(kMaestroActive, 8d57d464);
/// +0x34 (object), sequencer role.
OPXY_STOCK_AT(kMaestroStep, 8d57d8cc);

// SDK 1.38, the player_lifecycle service (PlayerLifecycle.cpp), linked only with a
// player declaring controlUpdates, lifecycle or saveShift: these words follow the
// input in the track's slot. The service's build entry sets quiet and seen to 0
// whenever it builds an owned type; otherwise only the player's own unit writes
// them, on the sequencer role (seen and the copy in a drain; quiet in press,
// reset and all-notes-off).
/// The player_lifecycle service (PlayerLifecycle.cpp), linked only with a player declaring controlUpdates,
///     lifecycle or saveShift: these words follow the input in the track's slot.
struct PlayerLife {
    /// Lifecycle: 1 from reset or all-notes-off until the next press.
    u32 quiet;
    /// ControlUpdates: 0 until a drain has read the controls.
    u32 seen;
    /// ControlUpdates: the controls that drain read.
    i32 value[8];
    /// Normalized controls on the Shift row.
    i32 shift_value[8];
    /// Wrapping detent counters for turns made with Shift.
    i32 shift_turns[8];
    /// Per-encoder counters observed by the player.
    u8 clicks[4];
    /// With shiftButtons.
    u8 shift_presses[4];
    // SDK 1.41, projectState: odd while State changes, so the project save's copy on the
    // GUI can tell it saw no change in the middle (PlayerProject.cpp). The player's own
    // unit adds 1 entering and 1 leaving a press, a release, a step, a drain, a reset or
    // all-notes-off; a build (PlayerLifecycle.cpp) holds it odd from before stock's factory
    // until both restores are done, and leaves it 2 past where it found it.
    /// ProjectState: odd while State changes, so the project save's copy on the GUI can tell it saw no
    ///     change in the middle (PlayerProject.cpp).
    u32 writing;
    /// GlobalState: the stored bytes' generation State took last (PlayerGlobal.cpp), 0 after a build
    ///     (PlayerLifecycle.cpp), so the player takes them again.
    u32 global_seen;
    /// EncoderTurns with controlUpdates: the turn counts' events the last drain read, 0 after a build
    ///     (PlayerLifecycle.cpp), as the events are.
    u32 turns_seen;
};
/// Profile layout value for player life offset in scheduling held chords on the player clock.
const u32 kPlayerLifeOffset = 0x1080;
static_assert(kPlayerTurnsOffset + sizeof(PlayerTurns) <= kPlayerLifeOffset,
              "The turn counts overlap the lifecycle words");
/// @brief Resolve player life for scheduling held chords on the player clock.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Pointer into the storage used for scheduling held chords on the player clock.
inline volatile PlayerLife* player_life(void* object) {
    return reinterpret_cast<volatile PlayerLife*>(static_cast<char*>(object) + kPlayerLifeOffset);
}
/// @brief A build on a track's slot (the slot an SDK player last had there, or null): makes the count odd
///     and answers the even value it continues from.
/// @param slot Slot within the owning table.
/// @return Player rebuild begin with an explicit zero fallback.
inline u32 player_rebuild_begin(void* slot) {
    if (!slot) return 0;
    volatile u32* count = &player_life(slot)->writing;
    const u32 base = (*count + 1) & ~1u;
    *count = base + 1;
    __asm__ volatile("" ::: "memory");
    return base;
}
/// @brief After the build and its restores: 2 past the base on the slot begun, even if stock's factory wrote
///     over the word; an object at another address only turns even.
/// @param slot Slot within the owning table.
/// @param base Origin for relative offsets.
/// @param object Borrowed object supplied by the current stock callback.
inline void player_rebuild_end(void* slot, u32 base, void* object) {
    __asm__ volatile("" ::: "memory");
    if (slot) player_life(slot)->writing = base + 2;
    if (object && object != slot) {
        volatile u32* count = &player_life(object)->writing;
        *count = (*count + 2) & ~1u;
    }
}
// lifecycle: keeps a copy of State and input, as reset or all-notes-off left them,
// for the track and the player's type. Building that type on the track again this boot,
// from the player menu or for a pattern, restores it (PlayerLifecycle.cpp).
void player_keep_state(void* object, u32 type);
/// @brief GlobalState (PlayerGlobal.cpp): the stored bytes of the player of type, their count and
///     generation (0 before the GUI read user storage), for its adapter's load_global.
/// @param type Firmware type discriminator.
/// @param count Number of valid elements.
/// @param generation Changes when the source is replaced so stale work can be discarded.
/// @return Byte count for the selected storage layout.
const u8* player_global_bytes(u32 type, u32& count, u32& generation);
// With projectState (PlayerProject.cpp): the copies the menu keeps of the players a
// track had this project (PlayerLifecycle.cpp) go with the project too.
// The kept copy of `type` on `track`: its State, if a reset kept one, and its eight parameter
// words, if the player menu kept them (each null otherwise). False when neither.
bool player_kept(u32 track, u32 type, const void** state, const i32** words);
/// How many players a track's slot has room for a copy of; the loader's heap has the rest.
const u32 kKeptPlayers = 26;
// The type of the player in a track's area, 0 for a free one; false past the last area.
bool player_kept_at(u32 track, u32 area, u32& type);
// The loader's worker gives a track that player_kept_short names (from 1; 0 for none, which a build without the
// service answers too) its next areas, and one a project gives copies as many as it needs (false without the memory).
u32 player_kept_short();
void player_kept_more(u32 track);
bool player_kept_reserve(u32 track, u32 areas);
// The track whose copy, in the loader's heap, has this State; past the tracks for none.
u32 player_kept_track(const void* state);
// A loaded project's copy of `type` on `track`, as a build would start it (State zeroed, the
// input at its shift row's defaults), marked kept; answers its State for the player's load.
void* player_kept_install(u32 track, u32 type);
// A loaded project's eight words for `type` on `track`, which the menu gives it when chosen.
void player_kept_install_words(u32 track, u32 type, const i32* words);
// Room in the track's slot past every kept copy, where a project's copies wait while its
// companion is read, until the project is published: `size` bytes, 4-aligned.
u8* player_kept_pool(u32 track, u32& size);
// The track's slot (its lifecycle words' writing count marks a build in progress).
void* player_track_slot(u32 track);
}}

extern "C" {
// The table startup builds from the selected machines' records (MachineTables.cpp).
/// @return Linker-supplied address for scheduling held chords on the player clock.
extern const opxy::platform::PlayerEntry* sdk_players __asm__("sdk_players");
/// @return Linker-supplied address for scheduling held chords on the player clock.
extern opxy::u32 sdk_player_count __asm__("sdk_player_count");
// saveShift: the routing-mode method (+0x0c) of a player whose shift row is its
// parameter words 4..7. It answers 0 as every player's does; the service's turn
// entry knows such a player by it (PlayerLifecycle.cpp).
/// @brief SaveShift: the routing-mode method (+0x0c) of a player whose shift row is its parameter words
///     4..7.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Routing state for the player lifecycle callback.
opxy::u32 sdk_life_routing(void* object) __asm__("sdk_life_routing");
// A build with the machine loader (loadable/LoadStandIns.hpp), for the players its slots hold, which the project
// service of such a build asks (PlayerProject.cpp, OPXY_PLAYER_PROJECT_LOADED):
/// @brief The room of the loaded player whose ID is the `length` characters at `id`: null for a player the loader does
///     not hold, and for one with the default room and no extra state, whose project bytes are as any built-in
///     player's. `make` (never the sequencer or an audio callback) takes a big room's buffers now, from the loader's
///     heap and counted in its budget, if it has none: only for a slot whose file stated a big room. A slot whose
///     file stated nothing (it is missing, off, or was refused before its manifest was read) never takes one: its
///     player cannot run, and the bytes a project gives it are spilled (sdk_loader_player_spill).
/// @param id The machine ID, not necessarily ended by a NUL.
/// @param length Its characters.
/// @param make Whether to take the buffers now.
/// @return The room, or null.
const opxy::platform::PlayerRoom* sdk_loader_player_room(const char* id, opxy::u32 length, opxy::u32 make)
    __asm__("sdk_loader_player_room");
/// @brief The bytes the project service copies beside a copy of p's State from `track` (opxy::platform::kTracks:
///     the copy's own), and where from and to: a loaded player's extra state (stateExtraBytes), or what a waiting
///     player keeps past its State. 0 for none.
/// @param p A player the table gives.
/// @param track The track whose bytes are copied.
/// @param from Set to the track's bytes.
/// @param to Set to the copy's.
/// @return Their count.
opxy::u32 sdk_loader_player_extra(const opxy::platform::Player* p, opxy::u32 track, const opxy::u8** from,
                                  opxy::u8** to) __asm__("sdk_loader_player_extra");
/// @brief Before a loaded player's room goes back to the heap: nothing of the project service points into it from
///     here on.
/// @param room The room.
void sdk_player_project_forget(const opxy::platform::PlayerRoom* room) __asm__("sdk_player_project_forget");
/// @brief The track whose slot holds `state` (its live object's or a copy kept there), or kTracks for any other State
///     (the project save's copy): which of its extra-state banks a loaded player's state_extra gives
///     (player_object.cpp.in). A file holds no stock address; the base answers.
/// @param state A State.
/// @return The track, or kTracks.
opxy::u32 sdk_player_state_track(const void* state) __asm__("sdk_player_state_track");
/// @brief A heap block of `bytes` for a track's entry of the loaded player whose ID is the `length` characters at
///     `id`, when its bytes outgrow the service's own and it has no room: what `old` held copied to its start and
///     `old` given back. Bytes 0 gives `old` back. Taken from the loader's heap and counted in its budget; null (and
///     `old` kept as it was) for a player the loader does not hold or when there is no room, which the screen then
///     says. Without an ID, memory of any size for what tracks keep of their players. Never the sequencer or an audio
///     callback.
/// @param id The machine ID, not necessarily ended by a NUL.
/// @param length Its characters, or 0.
/// @param old The block it replaces, or null.
/// @param bytes Its size, for a player at most the most room one may declare.
/// @return The block, or null.
opxy::u8* sdk_loader_player_spill(const char* id, opxy::u32 length, opxy::u8* old, opxy::u32 bytes)
    __asm__("sdk_loader_player_spill");
/// @brief The machine ID of the loaded player whose slot holds type `type` (PlayerMachines.cpp asks), whether its file
///     is there, off or refused: null for a type no slot holds, and kit_absent's null in a build without the loader.
/// @param type The player's type.
/// @return The slot's machine ID, or null.
const char* sdk_loader_player_id(opxy::u32 type) __asm__("sdk_loader_player_id");
/// @brief Whether the player with a type has its slot only because a project names it: it isn't here, and the slot is
///     another player's once no project does. What is kept for longer goes by its ID.
/// @param type The player's type.
/// @return 1 when it is so.
opxy::u32 sdk_loader_player_missing(opxy::u32 type) __asm__("sdk_loader_player_missing");
/// @brief The player a mod's slot stands for now, by its number.
/// @param type A player's type.
/// @return It, or null when it is no mod's here.
const opxy::platform::Player* sdk_loader_player(opxy::u32 type) __asm__("sdk_loader_player");
/// @brief The bytes a project gave track's player of `type`, or (`kept`) the track's kept copy of it, that went to a
///     spilled block and not to a State (the slot had no room then), for the player's own load when its slot is
///     activated; null for none.
/// @param track The track.
/// @param type The player's type.
/// @param kept The kept copy's, else the track's own player's.
/// @param count Set to their count.
/// @return The bytes, or null.
const opxy::u8* sdk_player_project_spilled(opxy::u32 track, opxy::u32 type, opxy::u32 kept, opxy::u32* count)
    __asm__("sdk_player_project_spilled");
}
