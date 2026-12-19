// Note players: a player is a stock Maestro object whose method table
// replaces the type, routing mode, note-on and note-off methods (players.cpp). Stock's
// clocked step plays the chord records note-on appends, and releases them.
#pragma once
#include <opxy/player.hpp>

namespace opxy { namespace platform {
// A player's shift row (SDK 1.16): its enums' choice counts and default words.
// Entry i sits under page i / 4, encoder i % 4, as in a synth's Shift row.
struct PlayerShift {
    u32 count;               // 1..4 controls, 1..8 on a paged player
    u8 choices[8];           // 2..255 each, 0 beyond count
    i32 defaults[8];         // each default choice's centre word
};
// GUI-written input beside a player's State (players.cpp): the shift row's
// words, Shift+turn detent sums, encoder click counts and (SDK 1.39, the
// player_buttons service) Shift + button press counts. Written only by the
// GUI and read on any role.
struct PlayerInput {
    i32 shift_value[8];
    i32 shift_turns[8];
    u8 clicks[4];
    u8 shift_presses[4];
};
// SDK 1.44: the detent sums of every encoder's turns without Shift (players.cpp's
// turn entry), with a count of the turns that moved them: Controls.turns, for a
// player declaring encoderTurns. turns and events are written only by the GUI (and
// zeroed by a build); read is written by the player's adapter on the sequencer; all
// are read on any role.
// They follow the input but are not part of it: the lifecycle's kept copies
// (player_lifecycle.cpp) hold State and the input only, so their room is as it
// was without the counts, and every build, a restoring one too, zeroes them. read
// is where the player last took them (its adapter, after each press and update it
// handed them to): Controls.turned is the detents since, so the player keeps no
// baseline in State, which resets, the default reset's zeroing and saved project
// bytes could otherwise change under it.
struct PlayerTurns {
    i32 turns[8];
    u32 events;              // wrapping, one per turn with detents counted in turns
    u16 read[8];             // the counts' low 16 bits a press or an update last took
};
const u32 kPlayerTurnsOffset = 0x1048;
static_assert(0x800 + opxy::player::state_bytes + sizeof(PlayerInput) <= kPlayerTurnsOffset,
              "The turn counts overlap the player's input");
inline volatile PlayerTurns* player_turns(void* object) {
    return reinterpret_cast<volatile PlayerTurns*>(static_cast<char*>(object) + kPlayerTurnsOffset);
}
// SDK 1.41: a player declaring projectState (player_project.cpp): its machine ID and its
// adapter's calls of its own save and load on a State (opxy/player.hpp).
struct PlayerSaved {
    const char* id;
    u32 (*save)(const void* state, u8* out, u32 capacity);
    bool (*load)(void* state, const u8* in, u32 size);
};
// SDK 1.44: a player declaring a room above the default (projectStateBytes) or extra state
// (stateExtraBytes): its PlayerSaved leads this, which its adapter defines (adapters.py
// player_saved_values). The project service reads the rest only for a player its build lists
// (player_project.cpp kSized, kExtras): the project service's buffers for it (null for none) and
// its extra bytes' banks (one per instrument track, then the save's copy; null for none).
struct PlayerSavedMore {
    PlayerSaved saved;
    u8* room;
    u8* (*extra_bank)(u32 index);
};
// SDK 1.44: a player declaring globalState (player_global.cpp): its machine ID and its
// adapter's calls of its own save_global and load_global on a State (opxy/player.hpp).
struct PlayerGlobal {
    const char* id;
    u32 (*save)(const void* state, u8* out, u32 capacity);
    void (*load)(void* state, const u8* in, u32 size);
};
// A linked player. In a browser kit an unselected player's lookup resolves to
// a function returning null.
struct Player {
    const char* type_id;     // absolute symbol: the player's stock type, supplied at link time
    const char* name;
    const void* const* vtable;
    const char* page;        // absolute symbol: its own page ID, or null without one
    int (*page_ready)();     // 1 while that page is in its slot
    u8 steps[8];            // enum choice counts; one is an absent slot; zero keeps stock editing
    bool paged;              // a press switches the page between the first four and the last four
    bool clicks;             // "press": "click": encoder 4's press is only a click, never stock's toggle
    u8 shift_buttons;        // SDK 1.39: bit b, button b (opxy::player::minus_button..) it takes with Shift
    const PlayerShift* shift;  // its shift row, or null
    const PlayerSaved* saved;  // SDK 1.41: its project state's calls, or null
    void (*loop)(void* object, u32 start);  // SDK 1.44: its loop() on the object (start: a transport start), or null
    const PlayerGlobal* global;  // SDK 1.44: its device-wide state's calls, or null
    // SDK 1.44, encoderTurns: the encoders (bit row + k) whose turns, without Shift, the turn
    // entry only counts and does not edit their controls with, now; or null (edits them all).
    // Asked of the object, so the player answers from its State and the Controls its next
    // tick will read (a Shift-row turn not yet applied included).
    u32 (*turns_only)(void* object);
    u32 type() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(type_id)); }
};
struct Record;
struct Screen;
struct PlayerEntry {
    const Player* (*player)();
};

// The SDK state area inside a stock player slot, zeroed when the player is created.
void* player_state(void* object);
// The GUI-written input area after it, set to the shift row's defaults then.
volatile PlayerInput* player_input(void* object);
// The track's player object when it has this method table, else null.
void* player_object(u32 track, const void* const* vtable);
// The linked player of this stock type, else null (building the machine tables first).
const Player* player_owned(u32 type);
// The controls players.cpp builds for every player (Controls up to clicks, without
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
// The page stock selected for the last GUI frame (players.cpp, published by the
// compositor's substitute); kMaestroPage while a player's page is shown.
extern volatile u32 player_page_selected;
const u32 kMaestroPage = 46;           // the stock Maestro page (chord.svg), which a player's page replaces
// The track's eight parameters.
#if OPXY_PLAYER_INSTRUMENT
// A player declaring resources.trackInstrument (or SDK 1.25 to 1.30) compiles its own units with
// OPXY_PLAYER_INSTRUMENT (tooling/native.py): its controls come from the track
// instrument's unit, which adds Controls.instrument to players.cpp's.
// The track instrument's controls with instrument (track_instrument.cpp), written to
// the first bytes of *into, as player_base_controls.
void sdk_instrument_controls_into(void* object, void* into) __asm__("sdk_instrument_controls_into");
static inline void own_base_controls(void* object, void* into) { sdk_instrument_controls_into(object, into); }
#if !defined(OPXY_SDK_V2) && !OPXY_PLAYER_BUTTONS && !OPXY_PLAYER_TURNS && !OPXY_PLAYER_NOTE_SOURCE
opxy::player::Controls sdk_instrument_controls(void* object) __asm__("sdk_instrument_controls");
static inline opxy::player::Controls player_controls(void* object) { return sdk_instrument_controls(object); }
#endif
#else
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
// Shift + button presses (player_buttons.cpp counts them), then the turn counts
// after the input (players.cpp's turn entry counts them), then the note source, which
// is OtherNote here and the press's own in press (player_object.cpp.in).
static inline opxy::player::Controls controls_with_presses(void* object) {
#if defined(OPXY_SDK_V2)
    // The platform fills its original 112- or 116-byte record. Copy only that
    // prefix into the fixed snapshot. Never reinterpret the full v2 object as v1.
    opxy::player::v1::Controls prefix;
#if OPXY_PLAYER_INSTRUMENT
    static_assert(sizeof(prefix) == 116, "Player instrument prefix");
#else
    static_assert(sizeof(prefix) == 112, "Player control prefix");
#endif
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
// Appends one chord record that stock plays from the next step and releases
// with the key `root`; drops the plan when the object already holds eight.
void play_plan(void* object, u32 root, const opxy::player::Plan& plan);
// Changes an existing root only; a stale update cannot revive a released key.
void update_plan(void* object, const opxy::player::v1::Update& update);
// GUI snapshot of notes stock has emitted and still holds.
void player_output(void* object, opxy::player::Display& display);
// Track mute, on the sequencer right before stock's step: while the object's track is muted in
// the current scene, the tones that step would start are dropped (player_plans.hpp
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
// SDK 1.46, the tone_pitch service (tone_pitch.cpp), linked only with a player declaring
// resources.tonePitch: play_plan and update_plan, then the offset of each tone they added
// kept in its chord record's spare byte (PlayerTone::unused[0], which stock never reads),
// so it moves with the tone when stock compacts the records.
void tone_play(void* object, u32 root, const opxy::player::Plan& plan);
void tone_update(void* object, const opxy::player::v1::Update& update);
// Stock's step of the object (kMaestroStep), during which the service's start hook reads
// the offset of each tone the step starts; no other object's tones are read.
void tone_step(void* object);
#endif
// Stock Maestro methods a player keeps.
const u32 kMaestroVtable = 0x8409f6d0;
const u32 kMaestroRelease = 0x8d57d744;  // +0x18 (object, note)
const u32 kMaestroReset = 0x8d57d9a2;    // +0x1c (object)
const u32 kMaestroAllOff = 0x8d57d414;   // +0x28 (object)
const u32 kMaestroActive = 0x8d57d464;   // +0x2c (object): whether it holds a chord record
const u32 kMaestroStep = 0x8d57d8cc;     // +0x34 (object), sequencer role

// SDK 1.38, the player_lifecycle service (player_lifecycle.cpp), linked only with a
// player declaring controlUpdates, lifecycle or saveShift: these words follow the
// input in the track's slot. The service's build entry sets quiet and seen to 0
// whenever it builds an owned type; otherwise only the player's own unit writes
// them, on the sequencer role (seen and the copy in a drain; quiet in press,
// reset and all-notes-off).
struct PlayerLife {
    u32 quiet;               // lifecycle: 1 from reset or all-notes-off until the next press
    u32 seen;                // controlUpdates: 0 until a drain has read the controls
    i32 value[8];            // controlUpdates: the controls that drain read
    i32 shift_value[8];
    i32 shift_turns[8];
    u8 clicks[4];
    u8 shift_presses[4];     // SDK 1.39, with shiftButtons
    // SDK 1.41, projectState: odd while State changes, so the project save's copy on the
    // GUI can tell it saw no change in the middle (player_project.cpp). The player's own
    // unit adds 1 entering and 1 leaving a press, a release, a step, a drain, a reset or
    // all-notes-off; a build (player_lifecycle.cpp) holds it odd from before stock's factory
    // until both restores are done, and leaves it 2 past where it found it.
    u32 writing;
    // SDK 1.44, globalState: the stored bytes' generation State took last (player_global.cpp),
    // 0 after a build (player_lifecycle.cpp), so the player takes them again.
    u32 global_seen;
    // SDK 1.44, encoderTurns with controlUpdates: the turn counts' events the last drain
    // read, 0 after a build (player_lifecycle.cpp), as the events are.
    u32 turns_seen;
};
const u32 kPlayerLifeOffset = 0x1080;
static_assert(kPlayerTurnsOffset + sizeof(PlayerTurns) <= kPlayerLifeOffset,
              "The turn counts overlap the lifecycle words");
inline volatile PlayerLife* player_life(void* object) {
    return reinterpret_cast<volatile PlayerLife*>(static_cast<char*>(object) + kPlayerLifeOffset);
}
// A build on a track's slot (the slot an SDK player last had there, or null): makes the
// count odd and answers the even value it continues from.
inline u32 player_rebuild_begin(void* slot) {
    if (!slot) return 0;
    volatile u32* count = &player_life(slot)->writing;
    const u32 base = (*count + 1) & ~1u;
    *count = base + 1;
    __asm__ volatile("" ::: "memory");
    return base;
}
// After the build and its restores: 2 past the base on the slot begun, even if stock's
// factory wrote over the word; an object at another address only turns even.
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
// from the player menu or for a pattern, restores it (player_lifecycle.cpp).
void player_keep_state(void* object, u32 type);
// SDK 1.44, globalState (player_global.cpp): the stored bytes of the player of `type`, their
// count and generation (0 before the GUI read user storage), for its adapter's load_global.
const u8* player_global_bytes(u32 type, u32& count, u32& generation);
// With projectState (player_project.cpp): the copies the menu keeps of the players a
// track had this project (player_lifecycle.cpp) go with the project too.
// The kept copy of `type` on `track`: its State, if a reset kept one, and its eight parameter
// words, if the player menu kept them (each null otherwise). False when neither.
bool player_kept(u32 track, u32 type, const void** state, const i32** words);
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
// The table startup builds from the selected machines' records (machine_tables.cpp).
extern const opxy::platform::PlayerEntry* sdk_players __asm__("sdk_players");
extern opxy::u32 sdk_player_count __asm__("sdk_player_count");
// saveShift: the routing-mode method (+0x0c) of a player whose shift row is its
// parameter words 4..7. It answers 0 as every player's does; the service's turn
// entry knows such a player by it (player_lifecycle.cpp).
opxy::u32 sdk_life_routing(void* object) __asm__("sdk_life_routing");
}
