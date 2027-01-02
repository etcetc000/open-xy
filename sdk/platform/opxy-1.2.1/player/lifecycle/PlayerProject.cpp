/// @file

// Players' project state (SDK 1.41, docs/machines/player.md#a-players-project-state): the
// player_project service, linked only in a loader base or with a player declaring resources.projectState
// (which needs lifecycle). What saves and loads projects (project/) and the
// player_lifecycle service reach it through startup.cpp's sdk_project_players_* calls,
// which call these entry points in every build; a build without the service resolves
// them to kit_absent (tooling/native.py service_fallbacks), which answers 0.
//
// Save (ProjectSave.cpp, where stock saves): for each instrument track whose player
// declares projectState, the player's save runs on a copy of its State that no change
// overlapped (copy_state), into a buffer of opxy::player::project_state_bytes. An answer of
// 0 saves nothing for the track; one larger than the buffer says the state does not fit,
// and the track is saved without it, never cut short. When no whole copy can be had, the
// track keeps the bytes last saved or loaded for that player there, if any. open-xy.players (docs/projects.md) lists each saved track's player
// ID and bytes, base64.
//
// Load (inside stock's deserialize, ProjectSections.hpp): each listed track's ID and bytes
// are staged, kept only when they belong to the project (loaded()). Publication of
// the newly active project (PlayerLifecycle.cpp sdk_life_project, before it removes every
// SDK player) makes the staged entries pending when they were loaded for that project (the
// same buffer, its instrument tracks' patterns and machine numbers as loaded), and drops
// them otherwise. Once every old kept copy is forgotten, install() makes each the track's kept
// copy of that player (entry_to_kept), which the track's next build of it takes: the scene the
// project opens on may have another player there. One without an area for it stays pending until
// the track's next build, which takes it or, of another player, drops it. A project without the section, or a companion that does not
// match, leaves every player zeroed.
//
// Kept copies: a track keeps a copy of each player the player menu switched away
// from this project (PlayerLifecycle.cpp), its State and its eight parameter words. The
// section's `kept` object holds them by track and machine ID, for every player declaring
// projectState that is not the track's own: its save's bytes of the copy's State and the
// words, base64. A load stages them in each track's slot past its kept copies
// (player_kept_pool), and the publication of the project they were loaded for installs them
// as that project's kept copies (install()), after every old copy is forgotten.
//
// Room: a player's save gets opxy::player::project_state_bytes (1024), or what
// it declares (resources.projectStateBytes, 1 to 4096). A build with such a player compiles
// this unit with OPXY_PLAYER_PROJECT_SIZES, each such player's ID and room
// (tooling/native.py project_state_sizes); this unit's buffers keep 1024, and a player with
// more (a big room) brings its own buffers in its own object, its entries and its staged kept
// copies among them, so the memory is that machine's. Every other player is given 1024 and read
// back to 1024 as before. A player declaring extra state (stateExtraBytes; OPXY_PLAYER_PROJECT_EXTRAS)
// has its track's extra bytes copied beside each copy of State its save runs on. Without these
// this unit is the one it was before the options.
//
// Loaded players (OPXY_PLAYER_PROJECT_LOADED, in every build with the machine loader): a player in a
// .xymod file states its room and extra state in its manifest, and the loader holds them for its slot
// (loadable/LoadRooms.hpp). The lists above name only the players linked in; for any other the unit asks
// the loader (sdk_loader_player_room, sdk_loader_player_extra). A big room's buffers are the loader's,
// one set per slot, which the slot's waiting player and the player itself share; the loader takes them
// when the file is placed or when bytes read for the slot outgrow the service's own, and asks the unit to
// forget them before it gives them back (sdk_player_project_forget). A slot without them (its file missing,
// or no memory for its room) spills a track's entry instead: a heap block of what the entry holds
// (sdk_loader_player_spill), which the next save writes again as it came and the player's own load gets when
// its slot is activated (sdk_player_project_spilled). A kept copy of such a player is spilled the same way, a
// record per track (KeptSpill): installed as the project's kept copy (its words, a zeroed State), written again
// as it came while the copy is kept, and given back at a project change or once the player has its room. While that
// player is the track's own its bytes are the track's entry's, and the kept copy's again when it leaves. Copies past
// the slot's room are staged in such records too. One of a player that isn't here is kept there under its ID alone,
// without a slot, until a pattern brings that player to the track (spill_to_entry).
#include "Players.hpp"
#include "ProjectMods.hpp"
#include "ProjectPart.hpp"
#include "ProjectPaths.hpp"
#include "MachineRecord.hpp"
#include "Stock.hpp"
#include "CodeCache.hpp"

extern "C" {
void sdk_player_project_write(void* part) __asm__("sdk_player_project_write");
void sdk_player_project_begin() __asm__("sdk_player_project_begin");
void sdk_player_project_entry(opxy::u32 track) __asm__("sdk_player_project_entry");
void sdk_player_project_id(const char* id, opxy::u32 length) __asm__("sdk_player_project_id");
void sdk_player_project_state() __asm__("sdk_player_project_state");
void sdk_player_project_byte(opxy::u32 byte) __asm__("sdk_player_project_byte");
opxy::u32 sdk_player_project_end(opxy::u32 ok) __asm__("sdk_player_project_end");
opxy::u32 sdk_player_project_loaded(void* project, opxy::u32 valid) __asm__("sdk_player_project_loaded");
void sdk_player_project_publish(opxy::u32 project) __asm__("sdk_player_project_publish");
void sdk_player_project_restore(opxy::u32 track, opxy::u32 type, void* object) __asm__("sdk_player_project_restore");
void sdk_player_project_kept(opxy::u32 track, const char* id, opxy::u32 length) __asm__("sdk_player_project_kept");
void sdk_player_project_words() __asm__("sdk_player_project_words");
void sdk_player_project_install() __asm__("sdk_player_project_install");
opxy::u32 sdk_player_project_holds(opxy::u32 track, opxy::u32 type) __asm__("sdk_player_project_holds");
}

#if defined(OPXY_PLAYER_PROJECT_LOADED) && !defined(OPXY_PLAYER_PROJECT_SIZES)
#define OPXY_PLAYER_PROJECT_SIZES
#endif

namespace opxy { namespace platform { namespace player_project {
#ifdef OPXY_PLAYER_PROJECT_SIZES
// The service's own buffers keep the default room. A player declaring more (a big room) brings
// its own, in its own object (player_object.cpp.in, <id>_project_room), so its memory is counted
// as that machine's: each track's entry, its save's output, the kept copy being read and each
// track's staged kept copy (a KeptRecord and the bytes), at its room (room_layout).
const u32 kBytes = opxy::player::project_state_bytes;
// Each player declaring a room other than the default: its machine ID and room, and for a big room
// its buffers, which its Player's PlayerSavedMore gives (Players.hpp) when it is in the build (then
// an end); bind_rooms sets the buffers, null while its player is not in the build. The service names no
// symbol of a player's: a selection without it links as well.
using Sized = PlayerRoom;
#define OPXY_PROJECT_SIZE(id, bytes) {#id, bytes, false, nullptr},
#define OPXY_PROJECT_BIG(id, bytes) {#id, bytes, true, nullptr},
Sized kSized[] = {OPXY_PLAYER_PROJECT_SIZES {nullptr, 0, false, nullptr}};
#undef OPXY_PROJECT_SIZE
#undef OPXY_PROJECT_BIG
// The extended calls of player `id` in the build (a big room or extra state), or null.
const PlayerSavedMore* more_of(const char* id) {
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->saved && project_file::same(p->saved->id, id)) return reinterpret_cast<const PlayerSavedMore*>(p->saved);
    }
    return nullptr;
}
void bind_rooms() {
    for (Sized* sized = kSized; sized->id; ++sized) {
        const PlayerSavedMore* more = sized->big ? more_of(sized->id) : nullptr;
        sized->room = more ? more->room : nullptr;
    }
}
const Sized* sized_of(const char* id) {
    for (const Sized* sized = kSized; sized->id; ++sized)
        if (project_file::same(sized->id, id)) return sized;
    return nullptr;
}
#ifdef OPXY_PLAYER_PROJECT_LOADED
// A loaded player's room (the loader's), or null for one with the default room or no loaded player.
const Sized* loaded_of(const char* id) { return sdk_loader_player_room(id, project_file::lengthOf(id), 0); }
// The same with a big room's buffers, taken now if it has none: bytes read for it outgrew the service's
// own (the companion's reader, on the loader's worker). Null without them.
const Sized* grown(const char* id, u32 length) {
    const Sized* sized = sdk_loader_player_room(id, length, 1);
    return sized && sized->room ? sized : nullptr;
}
#endif
// The most `p`'s save may write: its declared room, else the default.
u32 room_of(const Player* p) {
    const Sized* sized = sized_of(p->saved->id);
#ifdef OPXY_PLAYER_PROJECT_LOADED
    // A loaded big room writes into its buffers, so without them it gets no more than the default.
    if (!sized && (sized = loaded_of(p->saved->id)) && !sized->room && sized->bytes > kBytes) return kBytes;
#endif
    return sized ? sized->bytes : opxy::player::project_state_bytes;
}
#define OPXY_PROJECT_ROOM(p) opxy::platform::player_project::room_of(p)
// A big room's buffers (opxy/player.hpp project_room_bytes), each the room rounded to 4: eight
// entries, the output, the kept copy being read, then eight staged kept copies, each 44 bytes more.
u32 round4(u32 n) { return (n + 3) & ~3u; }
u8* big_entry(const Sized* s, u32 track) { return s->room + track * round4(s->bytes); }
u8* big_out(const Sized* s) { return s->room + kTracks * round4(s->bytes); }
u8* big_read(const Sized* s) { return s->room + (kTracks + 1) * round4(s->bytes); }
u8* big_stage(const Sized* s, u32 track) {
    return s->room + (kTracks + 2) * round4(s->bytes) + track * (44 + round4(s->bytes));
}
const Sized* big_of(const Player* p) {
    if (!p) return nullptr;
    bind_rooms();
    const Sized* sized = sized_of(p->saved->id);
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (!sized) sized = loaded_of(p->saved->id);
#endif
    return sized && sized->room ? sized : nullptr;
}
// Each player declaring extra state (stateExtraBytes, SDK 1.44): its ID and bytes; its banks (one per
// instrument track, then the copy beside the save's copy of State) are its PlayerSavedMore's.
#ifndef OPXY_PLAYER_PROJECT_EXTRAS
#define OPXY_PLAYER_PROJECT_EXTRAS
#endif
struct Extra {
    const char* id;
    u32 bytes;
};
#define OPXY_PROJECT_EXTRA(id, bytes) {#id, bytes},
const Extra kExtras[] = {OPXY_PLAYER_PROJECT_EXTRAS {nullptr, 0}};
#undef OPXY_PROJECT_EXTRA
// Set before a copy of a State that has extra state: the track's bytes, copied beside it inside the
// same unchanged count (copy_state, kept_copy), into the copy save then sees.
const u8* extra_from;
u8* extra_to;
u32 extra_bytes;
// The bytes of p's extra state, the track's and the copy's.
u32 extra_of(const Player* p, u32 track, const u8** from, u8** to) {
    for (const Extra* x = kExtras; x->id; ++x)
        if (project_file::same(x->id, p->saved->id)) {
            const PlayerSavedMore* more = reinterpret_cast<const PlayerSavedMore*>(p->saved);
            *from = more->extra_bank(track);
            *to = more->extra_bank(kTracks);
            return x->bytes;
        }
#ifdef OPXY_PLAYER_PROJECT_LOADED
    // A loaded player's extra state, or what a waiting player keeps past its State.
    return sdk_loader_player_extra(p, track, from, to);
#else
    return 0;
#endif
}
void extra_prepare(const Player* p, u32 track) { extra_bytes = extra_of(p, track, &extra_from, &extra_to); }
#define OPXY_PROJECT_EXTRA_PREPARE(p, track) opxy::platform::player_project::extra_prepare(p, track)
#define OPXY_PROJECT_EXTRA_COPY() if (extra_bytes) __builtin_memcpy(extra_to, extra_from, extra_bytes)
#else
/// Byte budget of the fixed working area.
const u32 kBytes = opxy::player::project_state_bytes;
/// Available space for player data in the companion.
#define OPXY_PROJECT_ROOM(p) opxy::platform::player_project::kBytes
/// Prepare optional player state for serialization.
#define OPXY_PROJECT_EXTRA_PREPARE(p, track) (void)0
/// Copy optional state into the project buffer.
#define OPXY_PROJECT_EXTRA_COPY() (void)0
#endif
/// A player's ID, as a project file may give it.
const u32 kIdBytes = opxy::platform::project_file::kModIdBytes;
using opxy::platform::project_file::PartWriter;

/// A track's entry: staged while a companion is read, then pending for the published project; or, kSaved,
///     the bytes last saved or loaded for the player of type on the track, which a save keeps when it cannot
///     copy that player's State whole.
enum Stage : u8 {
    kEmpty, /**< Select empty for project-scoped player storage. */
        kReading, /**< Select reading for project-scoped player storage. */
        kStaged, /**< Select staged for project-scoped player storage. */
        kPending, /**< Select pending for project-scoped player storage. */
        kSaved /**< Select saved for project-scoped player storage. */
};
/// One occupied position in the owning table.
struct Entry {
    /// Retained stage for project-scoped player storage.
    u8 stage;
    /// Byte length of the adjacent identifier.
    u8 id_length;
    /// Whether output exceeded the available project space.
    u8 overflow;
    /// Stable lookup key within the owning registry.
    char id[kIdBytes + 1];
    /// Discriminator selecting the registered implementation.
    u32 type;
    /// Number of elements accounted for by this operation.
    u32 count;
    /// Size of the payload in bytes.
    u8 bytes[kBytes];
#ifdef OPXY_PLAYER_PROJECT_SIZES
    const Sized* big;  // a big room's player: its bytes are in its own buffers
#endif
#ifdef OPXY_PLAYER_PROJECT_LOADED
    u8* spill;          // a loaded player's entry without a room: its bytes (sdk_loader_player_spill), or null
    u32 spill_bytes;    // that block's size
#endif
};
/// Contiguous items in registration order.
Entry entries[kTracks];
/// The entry a companion is filling, or kTracks.
u32 reading = kTracks;
/// The project the staged entries were loaded for, or 0.
u32 staged_project;
/// The same, as the pointer the reader had.
const void* staged_buffer;
/// And its instrument tracks' patterns as loaded (pattern_hash).
u32 staged_hash;

/// @brief The instrument tracks' pattern counts and machine numbers (docs/abi-1.2.1.md, project companions):
///     what a project loaded into a buffer has and another one there would not.
/// @param project Current project binding, invalidated on project change.
/// @return Fingerprint of the pattern used for state matching.
u32 pattern_hash(const void* project) {
    u32 hash = 2166136261u;
    const auto mix = [&](u32 word) { hash = (hash ^ word) * 16777619u; };
    const unsigned char* p = static_cast<const unsigned char*>(project);
    for (u32 track = 0; track < kTracks; ++track) {
        const unsigned char* base = p + 0xd7c + track * 0x53f44;
        u32 patterns = *reinterpret_cast<const u32*>(base + 0x53f40);
        mix(patterns);
        if (patterns > 16) patterns = 16;
        for (u32 k = 0; k < patterns; ++k) mix(*reinterpret_cast<const u32*>(base + k * 0x53f4 + 0x18));
    }
    return hash;
}

/// The save's copy of a State and the player's answer.
alignas(opxy::player::state_alignment) u8 snapshot[opxy::player::state_bytes];
/// Fixed storage for out in project-scoped player storage.
u8 out[kBytes];
#ifdef OPXY_PLAYER_PROJECT_SIZES
// The bytes of track `track`'s entry, for `big` (null: the service's own), and `p`'s save's output.
#ifdef OPXY_PLAYER_PROJECT_LOADED
u8* entry_of(Entry& e, u32 track) { return e.big ? big_entry(e.big, track) : e.spill ? e.spill : e.bytes; }
// The most a loaded player's entry may hold (contract::kPlayerRoomMost, the most a player may declare).
const u32 kLoadedMost = 4096;
// The worker's: an entry's spilled bytes given back. Taken off the entry first, in one step: a build on the sequencer's
// task may let the same entry go meanwhile (retire), and the block goes back once.
void unspill(Entry& e) {
    u8* block;
    {
        const InterruptsMasked masked;
        block = e.spill;
        e.spill = nullptr;
        e.spill_bytes = 0;
    }
    if (block) sdk_loader_player_spill(e.id, e.id_length, block, 0);
}
// Spilled blocks a build let go (sdk_player_project_restore): a build may run on the sequencer's task, which takes and
// gives no memory, and between a save's size() and write(), which may still write a block size() planned. So it only
// sets the block here, and the worker gives it back at the next size(), begin() or entry(). A track's entry takes a
// block only on the worker, after those, so at most one per track waits.
u8* retired[kTracks];
// A build's: the entry's spilled block set apart, none given back.
void retire(Entry& e) {
    if (!e.spill) return;
    u8* const block = e.spill;
    e.spill = nullptr;
    e.spill_bytes = 0;
    const InterruptsMasked masked;
    for (u8*& r : retired)
        if (!r) {
            r = block;
            return;
        }
}
// The worker's: each block set apart given back.
void give_retired() {
    for (u8*& r : retired) {
        u8* block;
        {
            const InterruptsMasked masked;
            block = r;
            r = nullptr;
        }
        if (block) sdk_loader_player_spill("", 0, block, 0);
    }
}
// A build's: an entry no longer kept, its spilled block set apart.
void empty(Entry& e) {
    e.stage = kEmpty;
    retire(e);
}
// A spilled entry whose player has no room: the bytes are the entry's alone (the player is a stand-in that
// cannot hold them), so saves write them as they came.
bool spilled(const Entry& e, const Player* p) { return e.spill && !e.big && !big_of(p); }
// Whether an entry just read is whole and for a known player within its room (a spilled one: within what its file
// states, else what a player may declare), its type set.
bool same_id(const Entry& e, const char* id);
void ready_spills();
bool stage_loaded(Entry& e, u32 ok) {
    if (!ok || e.overflow || !e.count || !e.id_length) return false;
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->saved || !same_id(e, p->saved->id)) continue;
        const Sized* stated = e.spill && !e.big ? loaded_of(p->saved->id) : nullptr;
        const u32 most = e.spill && !e.big ? (stated ? stated->bytes : kLoadedMost) : room_of(p);
        if (e.count > most) return false;  // more than its room: none of it
        e.type = p->type();
        if (e.spill) ready_spills();
        return true;
    }
    return false;
}
#else
u8* entry_of(Entry& e, u32 track) { return e.big ? big_entry(e.big, track) : e.bytes; }
#endif
u8* out_of(const Player* p) { return big_of(p) ? big_out(big_of(p)) : out; }
#define OPXY_ENTRY_BYTES(e, track) opxy::platform::player_project::entry_of(e, track)
#define OPXY_OUT(p) opxy::platform::player_project::out_of(p)
#else
/// Storage needed for one serialized player entry.
#define OPXY_ENTRY_BYTES(e, track) (e).bytes
/// Retained opxy out for project-scoped player storage.
#define OPXY_OUT(p) opxy::platform::player_project::out
#endif

// Where a host test lets the sequencer run in the middle of a copy (nothing on the device).
#ifndef OPXY_PLAYER_PROJECT_POINT
/// Bind a player project hook to its firmware symbol.
#define OPXY_PLAYER_PROJECT_POINT(n) (void)0
#endif

// A copy of the track's player State that no change overlapped: the slot's writing count
// (Players.hpp PlayerLife) even before and unchanged after, and the same player still on the
// track. The sequencer changes State, and a build rebuilds the slot, between any two
// instructions here; a count that stays odd (the save began inside a change that cannot
// finish while the GUI holds on) or keeps moving gives up after a few tries, and another
// player on the track gives up at once.
/// A copy of the track's player State that no change overlapped: the slot's writing count (Players.hpp
///     PlayerLife) even before and unchanged after, and the same player still on the track.
const u32 kCopyTries = 8;
/// @brief Copy state during project-scoped player storage.
/// @param track Zero-based stock track index.
/// @param vtable Profile method slots in firmware order.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Whether the copy state check succeeded.
bool copy_state(u32 track, const void* const* vtable, void* object) {
    const volatile u32* count = &player_life(object)->writing;
    u8* state = static_cast<u8*>(player_state(object));
    const u32 half = sizeof snapshot / 2;
    for (u32 attempt = 0; attempt < kCopyTries; ++attempt) {
        OPXY_PLAYER_PROJECT_POINT(0);
        const u32 before = *count;
        __asm__ volatile("" ::: "memory");
        if (before & 1) continue;
        OPXY_PLAYER_PROJECT_POINT(1);
        __builtin_memcpy(snapshot, state, half);
        OPXY_PLAYER_PROJECT_POINT(2);
        __builtin_memcpy(snapshot + half, state + half, sizeof snapshot - half);
        OPXY_PROJECT_EXTRA_COPY();
        OPXY_PLAYER_PROJECT_POINT(3);
        __asm__ volatile("" ::: "memory");
        if (*count != before) continue;
        return player_object(track, vtable) == object;
    }
    return false;
}

/// @brief Resolve saved player for project-scoped player storage.
/// @param track Zero-based stock track index.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Borrowed pointer, null if no matching record is available.
const Player* saved_player(u32 track, void** object) {
    const Player* p = player_on(track, *object);
    return p && p->saved ? p : nullptr;
}

/// The keys of the instrument tracks.
const char* const kTrackKeys[kTracks] = {"0", "1", "2", "3", "4", "5", "6", "7"};
/// @brief Check the same ID condition for project-scoped player storage.
/// @param e Read-only entry borrowed for this call.
/// @param id Identifier used to resolve the registered entry.
/// @return True for an exact byte match including the identifier length.
bool same_id(const Entry& e, const char* id) {
    for (u32 i = 0; i < e.id_length; ++i)
        if (id[i] != e.id[i]) return false;
    return !id[e.id_length];
}

/// Number of bytes in a transport word.
const u32 kWordBytes = 32;

/// Staged kept copies, per track in its pool (player_kept_pool): records of a header, then the state's
///     bytes, each 4-aligned.
struct KeptRecord {
    /// Discriminator selecting the registered implementation.
    u32 type;
    /// The state's bytes, or 0 for none.
    u32 count;
    /// An input record supplied a payload.
    u32 has_words;
    /// 32-bit storage in the order expected by the adapter.
    i32 words[8];
};
static_assert(sizeof(KeptRecord) == 44, "tooling/definitions.py KEPT_RECORD_BYTES");
/// Fixed storage for pool used in project-scoped player storage.
u32 pool_used[kTracks];
bool kept_staged, /**< Tracks whether kept staged applies during project-scoped player storage. */
    kept_pending; /**< Tracks whether kept pending applies during project-scoped player storage. */
/// The kept copy being read: its track (kTracks for none), its player and bytes.
u32 kept_track = kTracks;
/// Identifier of the player that supplied the saved state.
u32 kept_type;
u32 kept_count, /**< Valid kept entries in the adjacent storage. */
    kept_word_count; /**< Valid kept word entries in the adjacent storage. */
bool kept_overflow, /**< Tracks whether kept overflow applies during project-scoped player storage. */
    kept_in_words, /**< 32-bit slots used by kept in. */
    kept_have_state, /**< Tracks whether kept have state applies during project-scoped player storage. */
    kept_have_words; /**< 32-bit slots used by kept have. */
/// Extent of kept in bytes.
u8 kept_bytes[kBytes];
/// Extent of kept word in bytes.
u8 kept_word_bytes[kWordBytes];
#ifdef OPXY_PLAYER_PROJECT_SIZES
const Sized* kept_big;  // the kept copy being read is a big room's: read into its own buffer
// A big room's staged kept copy on `track`: its record (type 0 for none) and bytes.
KeptRecord& big_record(const Sized* s, u32 track) { return *reinterpret_cast<KeptRecord*>(big_stage(s, track)); }
#ifdef OPXY_PLAYER_PROJECT_LOADED
// A loaded big room's staged kept copy on `track`, as its player's load makes it from the saved bytes (on failure,
// a zeroed State), and its words for the menu to give back: as the install of a linked player's.
void install_big(const Sized* sized, u32 track) {
    KeptRecord& record = big_record(sized, track);
    if (!record.type) return;
    const Player* p = player_owned(record.type);
    if (p && p->saved && record.count)
        if (void* state = player_kept_install(track, record.type))
            if (!p->saved->load(state, big_stage(sized, track) + sizeof record, record.count))
                __builtin_memset(state, 0, opxy::player::state_bytes);
    if (p && p->saved && record.has_words) player_kept_install_words(track, record.type, record.words);
    record.type = 0;
}
const char* kept_id;  // the kept copy being read is that player's, which the loader holds or which isn't here
char kept_name[kIdBytes + 1];  // the latter's ID
// The kept copy being read spilled (no room for its player): its block and size, as an entry's.
u8* kept_spill;
u32 kept_spill_bytes;
// How many kept copies each track is given.
u32 kept_given[kTracks];
// Kept copies in records of their own: read for the project being loaded, waiting for its publication, or installed for
// the open one while its player can't take the bytes.
enum SpillStage : u8 { kNoSpill, kSpillStaged, kSpillPending, kSpillLive };
struct KeptSpill {
    KeptSpill* next;
    u8 stage;
    bool has_words;
    char id[kIdBytes + 1];
    u32 track, type, count;  // type 0: the player isn't here
    u8* block;  // the bytes, null for words alone
    i32 words[8];
};
// The worker adds records, from the loader's heap, and uses those at kNoSpill again. None is given back.
KeptSpill* kept_spills;
KeptSpill* more_spill() {
    KeptSpill* const s = reinterpret_cast<KeptSpill*>(sdk_loader_player_spill("", 0, nullptr, sizeof(KeptSpill)));
    if (!s) return nullptr;
    __builtin_memset(s, 0, sizeof *s);
    s->next = kept_spills;
    __asm__ volatile("" ::: "memory");
    kept_spills = s;
    return s;
}
// A free record. On the worker.
KeptSpill* free_spill() {
    for (KeptSpill* s = kept_spills; s; s = s->next)
        if (s->stage == kNoSpill) return s;
    return more_spill();
}
void give_spill(u8*& block) {
    if (block) sdk_loader_player_spill("", 0, block, 0);
    block = nullptr;
}
// The worker's: a free record for each track's entry (entry_to_spill).
void ready_spills() {
    u32 free = 0;
    for (KeptSpill* s = kept_spills; s; s = s->next) free += s->stage == kNoSpill;
    while (free < kTracks && more_spill()) ++free;
}
// Each spilled kept copy at `stage` given back.
void drop_spills(u8 stage) {
    for (KeptSpill* s = kept_spills; s; s = s->next)
        if (s->stage == stage) {
            give_spill(s->block);
            s->stage = kNoSpill;
        }
}
// The installed spilled copy of `type` on `track`, or null.
KeptSpill* live_spill(u32 track, u32 type) {
    const char* const id = sdk_loader_player_missing(type) ? sdk_loader_player_id(type) : nullptr;
    for (KeptSpill* s = kept_spills; s; s = s->next)
        if (s->stage == kSpillLive && s->track == track && (id ? project_file::same(s->id, id) : s->type == type)) return s;
    return nullptr;
}
// The kept copy just read, in a record of its own. False without memory for it.
bool stage_apart(u32 track, u32 count) {
    for (KeptSpill* s = kept_spills; s; s = s->next)
        if (s->stage == kSpillStaged && s->track == track && project_file::same(s->id, kept_id)) {
            give_spill(s->block);  // an ID given twice in a track: the last counts
            s->stage = kNoSpill;
        }
    KeptSpill* const s = free_spill();
    if (s && count && !kept_spill && (kept_spill = sdk_loader_player_spill("", 0, nullptr, count)))
        __builtin_memcpy(kept_spill, kept_bytes, count);
    if (!s || (count && !kept_spill)) {
        give_spill(kept_spill);
        return false;
    }
    for (u32 i = 0; i <= kIdBytes; ++i) s->id[i] = i < project_file::lengthOf(kept_id) ? kept_id[i] : 0;
    s->has_words = kept_have_words;
    s->track = track;
    s->type = kept_type;
    s->count = count;
    s->block = kept_spill;
    __builtin_memcpy(s->words, kept_word_bytes, sizeof s->words);
    s->stage = kSpillStaged;
    kept_spill = nullptr;
    return true;
}
// A player leaves the track, or comes back to it: spilled bytes no player here can take are its kept copy's, and the
// track's entry's. In a build, so on the sequencer's task too: it takes no memory (stage_loaded saw to a free record).
void entry_to_spill(Entry& e, u32 track) {
    const InterruptsMasked masked;
    if (!e.spill || e.big) return;
    for (KeptSpill* s = kept_spills; s; s = s->next) {
        if (s->stage != kNoSpill) continue;
        for (u32 i = 0; i <= kIdBytes; ++i) s->id[i] = i < e.id_length ? e.id[i] : 0;
        s->has_words = false;
        s->track = track;
        s->type = e.type;
        s->count = e.count;
        s->block = e.spill;
        s->stage = kSpillLive;
        e.spill = nullptr;
        e.spill_bytes = 0;
        return;
    }
}
// The words of a copy kept by its ID, for the menu: its player has a type from here on.
void give_words(const KeptSpill& s, u32 type) {
    if (!s.type && s.has_words) player_kept_install_words(s.track, type, s.words);
}
void spill_to_entry(u32 track, u32 type, Entry& e) {
    const InterruptsMasked masked;
    KeptSpill* const s = e.stage == kEmpty && !e.spill ? live_spill(track, type) : nullptr;
    if (!s) return;
    give_words(*s, type);
    s->stage = kNoSpill;
    if (!s->block) return;
    e.id_length = static_cast<u8>(project_file::lengthOf(s->id));
    __builtin_memcpy(e.id, s->id, sizeof e.id);
    e.type = type;
    e.count = e.spill_bytes = s->count;
    e.spill = s->block;
    e.big = nullptr;
    e.overflow = 0;
    e.stage = kSaved;
    s->block = nullptr;
}
// Each loaded player's big room with its buffers (a slot's one row gives its waiting player or the player).
template<class F> void each_loaded(F f) {
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->saved || sized_of(p->saved->id)) continue;
        if (const Sized* sized = loaded_of(p->saved->id))
            if (sized->room) f(sized);
    }
}
#endif
void big_unstage() {
    bind_rooms();
    for (const Sized* sized = kSized; sized->id; ++sized)
        for (u32 track = 0; sized->room && track < kTracks; ++track) big_record(sized, track).type = 0;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    each_loaded([](const Sized* sized) {
        for (u32 track = 0; track < kTracks; ++track) big_record(sized, track).type = 0;
    });
#endif
}
#endif
/// Tracks whether kept reading applies during project-scoped player storage.
bool kept_reading;

/// @brief Whether ID a sorts after ID b.
/// @param a,b Character range supplied by the caller.
/// @return True if the first identifier sorts after the second by unsigned byte.
bool after(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return static_cast<u8>(*a) > static_cast<u8>(*b);
}

/// A player declaring projectState that a track keeps a copy of.
struct Kept {
    /// Its ID.
    const char* id;
    /// It, or null when nobody here has it.
    const Player* player;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    /// The record its bytes are in, if any.
    KeptSpill* spill;
#endif
};
/// @brief The next kept copy of a track, in the order of the IDs, its own player's too.
/// @param track Zero-based stock track index.
/// @param kept The one before it, or one without an ID for the first; set to the next.
/// @return False after the last.
bool next_kept(u32 track, Kept& kept) {
    for (;;) {
        const char* const last = kept.id;
        u32 type = 0, here;
        kept = {};
        const auto first = [&](const char* id) {
            return id && (!last || after(id, last)) && (!kept.id || after(kept.id, id));
        };
        for (u32 area = 0; player_kept_at(track, area, here); ++area) {
            if (!here) continue;
            const char* id = sdk_loader_player_id(here);  // at once; the players of the build itself are few
            if (const Player* p = id ? nullptr : player_owned(here)) id = p->saved ? p->saved->id : nullptr;
            if (first(id)) kept.id = id, type = here;
        }
#ifdef OPXY_PLAYER_PROJECT_LOADED
        for (KeptSpill* s = kept_spills; s; s = s->next) {
            if (s->stage != kSpillLive || s->track != track) continue;
            if (first(s->id)) kept.id = s->id, type = s->type;
            else if (!kept.id || !project_file::same(kept.id, s->id)) continue;
            kept.spill = s;
        }
        if (kept.spill && !project_file::same(kept.id, kept.spill->id)) kept.spill = nullptr;
#endif
        if (!kept.id) return false;
        kept.player = type ? player_owned(type) : nullptr;
        if (kept.player && !kept.player->saved) kept.player = nullptr;
#ifdef OPXY_PLAYER_PROJECT_LOADED
        if (kept.spill) return true;
#endif
        if (kept.player) return true;
    }
}

// A copy the track keeps of a player: its save's bytes (into out, count 0 for none) and its
// words. Of the track's own player only the words, which the menu gives back: its State is the
// track's entry. False when there is no such copy, or no whole one could be had (a menu build
// changing the slot throughout).
/// The bytes of a kept copy a save writes (kept_copy): the player's output, or a spilled copy's block.
const u8* kept_out;
/// @brief A copy the track keeps of a player: its save's bytes (kept_out, count 0 for none, as for the track's
///     own player) and its words.
/// @param track Zero-based stock track index.
/// @param p Read-only player borrowed for this call.
/// @param count Number of valid elements.
/// @param has_words An input record supplied a payload.
/// @param words Contiguous words in firmware order.
/// @return Whether the kept copy check succeeded.
bool kept_copy(u32 track, const Player* p, u32& count, bool& has_words, i32* words) {
    const volatile u32* writing = &player_life(player_track_slot(track))->writing;
    OPXY_PROJECT_EXTRA_PREPARE(p, track);
    for (u32 attempt = 0; attempt < kCopyTries; ++attempt) {
        const u32 before = *writing;
        __asm__ volatile("" ::: "memory");
        if (before & 1) continue;
        const bool own = player_object(track, p->vtable) != nullptr;
        const void* state;
        const i32* kept;
        if (!player_kept(track, p->type(), &state, &kept)) return false;
        if (state) __builtin_memcpy(snapshot, state, sizeof snapshot);
        if (state) OPXY_PROJECT_EXTRA_COPY();
        if (kept) __builtin_memcpy(words, kept, kWordBytes);
        __asm__ volatile("" ::: "memory");
        if (*writing != before) continue;
        has_words = kept != nullptr;
        count = 0;
        if (own) return has_words;
        kept_out = OPXY_OUT(p);
#ifdef OPXY_PLAYER_PROJECT_LOADED
        if (KeptSpill* s = live_spill(track, p->type())) {
            if (!big_of(p)) {  // as it came, the words as they are kept now
                count = s->count;
                kept_out = s->block;
                return true;
            }
            give_spill(s->block);  // its player has its room now and holds them
            s->stage = kNoSpill;
        }
#endif
        count = state ? p->saved->save(snapshot, OPXY_OUT(p), OPXY_PROJECT_ROOM(p)) : 0;
        if (count > OPXY_PROJECT_ROOM(p)) count = 0;  // more than fits: none of it
        return count || has_words;
    }
    return false;
}

/// @brief A kept copy, for the save.
/// @param track Zero-based stock track index.
/// @param one Which, from next_kept.
/// @param count Set to its State's bytes.
/// @param has_words Set when it has words.
/// @param words Set to them.
/// @return Whether there is one.
bool kept_one(u32 track, const Kept& one, u32& count, bool& has_words, i32* words) {
#ifdef OPXY_PLAYER_PROJECT_LOADED
    const void* state;
    const i32* kept;
    // Of a player nobody here has, or that no area had room for: as it came.
    if (one.spill && (!one.player || (!player_object(track, one.player->vtable) &&
                                      !player_kept(track, one.player->type(), &state, &kept)))) {
        count = one.spill->count;
        kept_out = one.spill->block;
        has_words = one.spill->has_words;
        __builtin_memcpy(words, one.spill->words, kWordBytes);
        return true;
    }
#endif
    return kept_copy(track, one.player, count, has_words, words);
}

/// @brief Write the copies the tracks keep of players.
/// @param part The part being written.
void write_kept(PartWriter& part) {
    part.open("kept");
    for (u32 track = 0; track < kTracks; ++track) {
        part.open(kTrackKeys[track]);
        for (Kept one = {}; next_kept(track, one);) {
            u32 count;
            bool has_words;
            i32 words[8];
            if (!kept_one(track, one, count, has_words, words)) continue;
            part.mod(one.id, one.player != nullptr);
            part.open(one.id);
            if (count) part.bytes("state", kept_out, count);
            if (has_words) part.bytes("words", words, kWordBytes);
            part.close();
        }
        part.close();
    }
    part.close();
}

/// @brief Write one track's player.
/// @param part The part being written.
/// @param track Zero-based stock track index.
/// @param id The player's ID.
/// @param bytes Its state.
/// @param count The state's bytes.
/// @param here Whether the player saved them itself, not another build that had them before.
void write_entry(PartWriter& part, u32 track, const char* id, const u8* bytes, u32 count, bool here) {
    part.mod(id, here);
    part.open(kTrackKeys[track]);
    part.text("player", id);
    part.bytes("state", bytes, count);
    part.close();
}

/// @brief Write the player on a track, if it keeps anything.
/// @param part The part being written.
/// @param track Zero-based stock track index.
void write_track(PartWriter& part, u32 track) {
    Entry& e = entries[track];
    // What the open project gave the track, which no build of its player has taken yet (the track's next build does): the
    // project's bytes for the track, as they came, whatever the track holds until then. A build may take them meanwhile,
    // but gives no block back, so they stay readable.
    if (e.stage == kPending) return write_entry(part, track, e.id, OPXY_ENTRY_BYTES(e, track), e.count, false);
    void* object;
    const Player* p = saved_player(track, &object);
    if (!p) return;
    const char* const id = p->saved->id;
    const bool ours = e.stage == kEmpty || e.stage == kSaved;  // else it is being read for another project
    const bool last = e.stage == kSaved && e.type == p->type();  // the bytes last kept
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (last && spilled(e, p)) return write_entry(part, track, id, OPXY_ENTRY_BYTES(e, track), e.count, false);
#endif
    OPXY_PROJECT_EXTRA_PREPARE(p, track);
    if (!copy_state(track, p->vtable, object)) {
        if (last) write_entry(part, track, id, OPXY_ENTRY_BYTES(e, track), e.count, true);
        return;
    }
    const u32 count = p->saved->save(snapshot, OPXY_OUT(p), OPXY_PROJECT_ROOM(p));
    if (!count || count > OPXY_PROJECT_ROOM(p)) {  // nothing, or more than fits: none of it
        if (last) e.stage = kEmpty;
        return;
    }
    write_entry(part, track, id, OPXY_OUT(p), count, true);
    if (!ours) return;
#ifdef OPXY_PLAYER_PROJECT_SIZES
    e.big = big_of(p);
#endif
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (e.big || count <= kBytes) unspill(e);  // its room, or the service's own, holds it
#endif
    __builtin_memcpy(OPXY_ENTRY_BYTES(e, track), OPXY_OUT(p), count);
    e.count = count;
    e.type = p->type();
    e.stage = kSaved;
}
/// @brief Forget the kept copies that are staged or waiting.
void forget_kept() {
    for (u32 track = 0; track < kTracks; ++track) pool_used[track] = 0;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    drop_spills(kSpillStaged);
    drop_spills(kSpillPending);
    for (u32& given : kept_given) given = 0;
#endif
#ifdef OPXY_PLAYER_PROJECT_SIZES
    big_unstage();
#endif
    kept_reading = false;
}

/// @brief What the open project gave a track's player becomes the track's kept copy of it, which the player's next build
///     there takes: the track may be on a pattern with another player by now. Without an area for it the entry goes on
///     waiting for the track's next build.
/// @param track Zero-based stock track index.
void entry_to_kept(u32 track) {
    Entry& e = entries[track];
    const Player* const p = e.stage == kPending ? player_owned(e.type) : nullptr;
    void* const state = p && p->saved ? player_kept_install(track, e.type) : nullptr;
    if (!state) return;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (KeptSpill* const s = live_spill(track, e.type); s && !s->block) {  // its words, kept by its ID: the area's now
        give_words(*s, e.type);
        s->stage = kNoSpill;
    }
    if (spilled(e, p)) {  // the player can't take them yet: a record's, the area only says that there are some
        entry_to_spill(e, track);
        if (!e.spill) e.stage = kEmpty;
        return;
    }
#endif
    if (p->saved->load(state, OPXY_ENTRY_BYTES(e, track), e.count)) {
        e.stage = kSaved;
        return;
    }
    __builtin_memset(state, 0, opxy::player::state_bytes);
    e.stage = kEmpty;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    unspill(e);
#endif
}
}}}

namespace pp = opxy::platform::player_project;
/// Local name for `__UINT32_TYPE__` in project-scoped player storage.
using opxy::u32;
using opxy::platform::Player;
/// Total track slots in the active profile.
using opxy::platform::kTracks;
/// Binding between a firmware location and a runtime slot.
using opxy::platform::Address;
/// @brief Resolve player state for project-scoped player storage.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Pointer into the storage used for project-scoped player storage.
using opxy::platform::player_state;
/// @brief Resolve player owned for project-scoped player storage.
/// @param type Firmware type discriminator.
/// @return Pointer into the storage used for project-scoped player storage.
using opxy::platform::player_owned;

/// @brief Write the players' members of the project being saved.
/// @param to The part being written (ProjectPart.hpp).
void sdk_player_project_write(void* to) {
    sdk_machine_tables();
#ifdef OPXY_PLAYER_PROJECT_LOADED
    pp::give_retired();  // the last save is done with them
#endif
    auto& part = *static_cast<pp::PartWriter*>(to);
    pp::write_kept(part);
    part.open("tracks");
    for (u32 track = 0; track < kTracks; ++track) pp::write_track(part, track);
    // Readers want it there, also with kept copies alone.
    if (!part.close() && part.written()) part.empty("tracks");
}

/// @brief Start staging a new payload without disturbing the live state (player state).
void sdk_player_project_begin() {
#ifdef OPXY_PLAYER_PROJECT_LOADED
    pp::give_retired();
#endif
    for (u32 track = 0; track < kTracks; ++track) {
        pp::Entry& e = pp::entries[track];
#ifdef OPXY_PLAYER_PROJECT_LOADED
        // A spilled entry's bytes are nowhere else: they stay for the open project until its track is read again or
        // another project is published.
        if (e.stage == pp::kSaved && e.spill) continue;
#endif
        if (e.stage != pp::kPending) e.stage = pp::kEmpty;
    }
    pp::reading = kTracks;
    pp::forget_kept();
    pp::kept_staged = false;
    pp::staged_project = 0;
}

/// @brief A kept copy of the player id on track (an empty ID: not a machine ID), whose state and words
///     follow, then end().
/// @param track Zero-based stock track index.
/// @param id Identifier used to resolve the registered entry.
/// @param length Extent of the current range.
void sdk_player_project_kept(u32 track, const char* id, u32 length) {
    pp::reading = kTracks;
    pp::kept_reading = true;
    pp::kept_track = track < kTracks ? track : kTracks;
    pp::kept_type = 0;
    pp::kept_count = pp::kept_word_count = 0;
    pp::kept_overflow = pp::kept_in_words = pp::kept_have_state = pp::kept_have_words = false;
#ifdef OPXY_PLAYER_PROJECT_SIZES
    pp::kept_big = nullptr;
#endif
#ifdef OPXY_PLAYER_PROJECT_LOADED
    pp::kept_id = nullptr;
    pp::give_spill(pp::kept_spill);
#endif
    if (!length || length > pp::kIdBytes) return;
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->saved) continue;
        const char* saved = p->saved->id;
        u32 n = 0;
        while (n < length && saved[n] == id[n]) ++n;
        if (n == length && !saved[n]) {
#ifdef OPXY_PLAYER_PROJECT_LOADED
            if (sdk_loader_player_missing(p->type())) break;
#endif
            pp::kept_type = p->type();
#ifdef OPXY_PLAYER_PROJECT_SIZES
            pp::kept_big = pp::big_of(p);
#endif
#ifdef OPXY_PLAYER_PROJECT_LOADED
            pp::kept_id = saved;
#endif
            return;
        }
    }
#ifdef OPXY_PLAYER_PROJECT_LOADED
    for (u32 i = 0; i <= pp::kIdBytes; ++i) pp::kept_name[i] = i < length ? id[i] : 0;
    pp::kept_id = pp::kept_name;
#endif
}

/// @brief Identify the saved control words associated with the current pattern (player state).
void sdk_player_project_words() {
    if (!pp::kept_reading) return;
    pp::kept_in_words = pp::kept_have_words = true;
    pp::kept_word_count = 0;
}

/// @brief Select the record associated with this saved identifier (player state).
/// @param track Zero-based stock track index.
void sdk_player_project_entry(u32 track) {
    pp::reading = track < kTracks ? track : kTracks;
    if (pp::reading == kTracks) return;
    pp::Entry& e = pp::entries[track];
#ifdef OPXY_PLAYER_PROJECT_LOADED
    pp::unspill(e);
#endif
    e.stage = pp::kReading;
    e.id_length = 0;
    e.count = 0;
    e.overflow = 0;
#ifdef OPXY_PLAYER_PROJECT_SIZES
    e.big = nullptr;
#endif
}

/// @brief Resolve the stable identifier before matching saved state (player state).
/// @param id Identifier used to resolve the registered entry.
/// @param length Extent of the current range.
void sdk_player_project_id(const char* id, u32 length) {
    if (pp::reading == kTracks) return;
    pp::Entry& e = pp::entries[pp::reading];
    e.id_length = static_cast<opxy::u8>(length <= pp::kIdBytes ? length : 0);
    for (u32 i = 0; i <= pp::kIdBytes; ++i) e.id[i] = i < e.id_length ? id[i] : 0;
#ifdef OPXY_PLAYER_PROJECT_SIZES
    // A big room's entry reads into its own buffer (an ID after the state's bytes: none is big).
    e.big = nullptr;
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count && e.id_length; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->saved && pp::same_id(e, p->saved->id)) e.big = pp::big_of(p);
    }
#endif
}

/// @brief Borrow the retained storage for this saved instance (player state).
void sdk_player_project_state() {
    if (pp::kept_reading) {
        pp::kept_in_words = false;
        pp::kept_have_state = true;
        pp::kept_count = 0;
        return;
    }
    if (pp::reading == kTracks) return;
    pp::entries[pp::reading].count = 0;
    pp::entries[pp::reading].overflow = 0;
}

/// @brief Accept the next encoded byte within the declared capacity (player state).
/// @param byte Single encoded byte.
void sdk_player_project_byte(u32 byte) {
    if (pp::kept_reading) {
        if (pp::kept_in_words) {
            if (pp::kept_word_count < pp::kWordBytes) pp::kept_word_bytes[pp::kept_word_count++] = static_cast<opxy::u8>(byte);
            else pp::kept_overflow = true;
#ifdef OPXY_PLAYER_PROJECT_SIZES
        } else if (pp::kept_big) {
            if (pp::kept_count < pp::kept_big->bytes) pp::big_read(pp::kept_big)[pp::kept_count++] = static_cast<opxy::u8>(byte);
            else pp::kept_overflow = true;
#endif
        } else if (pp::kept_count < pp::kBytes) {
            pp::kept_bytes[pp::kept_count++] = static_cast<opxy::u8>(byte);
#ifdef OPXY_PLAYER_PROJECT_LOADED
        } else if (pp::kept_id && !pp::kept_overflow && !pp::kept_spill &&
                   (pp::kept_big = pp::grown(pp::kept_id, opxy::platform::project_file::lengthOf(pp::kept_id)))) {
            // A loaded player's copy outgrew the service's buffer: on in its room's.
            __builtin_memcpy(pp::big_read(pp::kept_big), pp::kept_bytes, pp::kept_count);
            pp::big_read(pp::kept_big)[pp::kept_count++] = static_cast<opxy::u8>(byte);
        } else if (pp::kept_id && !pp::kept_overflow && pp::kept_count < pp::kLoadedMost) {
            // Or, no room, in a spilled block as an entry's.
            if (pp::kept_count == (pp::kept_spill ? pp::kept_spill_bytes : pp::kBytes)) {
                const u32 more = pp::kept_count + pp::kBytes < pp::kLoadedMost ? pp::kept_count + pp::kBytes : pp::kLoadedMost;
                opxy::u8* block = sdk_loader_player_spill(
                    pp::kept_id, pp::kept_type ? opxy::platform::project_file::lengthOf(pp::kept_id) : 0, pp::kept_spill, more);
                if (block && !pp::kept_spill) __builtin_memcpy(block, pp::kept_bytes, pp::kept_count);
                if (block) pp::kept_spill = block, pp::kept_spill_bytes = more;
                else pp::kept_overflow = true;
            }
            if (!pp::kept_overflow) pp::kept_spill[pp::kept_count++] = static_cast<opxy::u8>(byte);
#endif
        } else {
            pp::kept_overflow = true;
        }
        return;
    }
    if (pp::reading == kTracks) return;
    pp::Entry& e = pp::entries[pp::reading];
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (e.count >= (e.big ? e.big->bytes : e.spill ? e.spill_bytes : pp::kBytes) && !e.big && e.id_length &&
        !e.overflow) {
        // A loaded player's entry outgrew the service's buffer: on in its room's (asked for once), or else in a
        // spilled block that grows a step at a time, never past what a player may declare.
        const pp::Sized* room = e.spill ? nullptr : pp::grown(e.id, e.id_length);
        if (room) {
            __builtin_memcpy(pp::big_entry(room, pp::reading), e.bytes, e.count);
            e.big = room;
        } else if (e.count < pp::kLoadedMost) {
            const u32 more = e.count + pp::kBytes < pp::kLoadedMost ? e.count + pp::kBytes : pp::kLoadedMost;
            if (opxy::u8* block = sdk_loader_player_spill(e.id, e.id_length, e.spill, more)) {
                if (!e.spill) __builtin_memcpy(block, e.bytes, e.count);
                e.spill = block;
                e.spill_bytes = more;
            }
        }
    }
    if (e.count < (e.big ? e.big->bytes : e.spill ? e.spill_bytes : pp::kBytes))
        OPXY_ENTRY_BYTES(e, pp::reading)[e.count++] = static_cast<opxy::u8>(byte);
#elif defined(OPXY_PLAYER_PROJECT_SIZES)
    if (e.count < (e.big ? e.big->bytes : pp::kBytes)) OPXY_ENTRY_BYTES(e, pp::reading)[e.count++] = static_cast<opxy::u8>(byte);
#else
    if (e.count < pp::kBytes) e.bytes[e.count++] = static_cast<opxy::u8>(byte);
#endif
    else e.overflow = 1;
}

/// @brief An entry is staged whole or not at all: a known player declaring projectState, and
///     1..project_state_bytes bytes (or the more that player declares) read as valid base64.
/// @param ok Success indicator propagated to the caller.
/// @return Whether what was read is staged.
u32 sdk_player_project_end(u32 ok) {
    if (pp::kept_reading) {  // a kept copy: staged whole in its track's pool, or not at all
        pp::kept_reading = false;
        const u32 track = pp::kept_track;
        const bool valid = ok && !pp::kept_overflow && track < kTracks &&
#ifdef OPXY_PLAYER_PROJECT_LOADED
                           pp::kept_id &&
#else
                           pp::kept_type &&
#endif
                           (pp::kept_have_state || pp::kept_have_words) && (!pp::kept_have_state || pp::kept_count) &&
                           (!pp::kept_have_words || pp::kept_word_count == pp::kWordBytes);
#ifdef OPXY_PLAYER_PROJECT_LOADED
        if (!valid) {
            pp::give_spill(pp::kept_spill);
            return 0;
        }
        ++pp::kept_given[track];
        if (pp::kept_spill || !pp::kept_type) {  // within what its player may declare
            const opxy::platform::PlayerRoom* stated = pp::kept_type ? pp::loaded_of(pp::kept_id) : nullptr;
            if (pp::kept_count > (stated ? stated->bytes : pp::kLoadedMost)) {
                pp::give_spill(pp::kept_spill);
                return 0;
            }
            return pp::stage_apart(track, pp::kept_have_state ? pp::kept_count : 0);
        }
#endif
        if (!valid) return 0;
        const u32 count = pp::kept_have_state ? pp::kept_count : 0;
#ifdef OPXY_PLAYER_PROJECT_SIZES
        const Player* owner = player_owned(pp::kept_type);
        if (!owner || !owner->saved || count > OPXY_PROJECT_ROOM(owner)) return 0;  // more than its room: left out whole
#endif
#ifdef OPXY_PLAYER_PROJECT_SIZES
        if (pp::kept_big) {  // staged in its own buffer, the track's one copy of it
            pp::KeptRecord& record = pp::big_record(pp::kept_big, track);
            record.type = pp::kept_type;
            record.count = count;
            record.has_words = pp::kept_have_words;
            __builtin_memcpy(record.words, pp::kept_word_bytes, sizeof record.words);
            __builtin_memcpy(pp::big_stage(pp::kept_big, track) + sizeof record, pp::big_read(pp::kept_big), count);
            return 1;
        }
#endif
        const u32 bytes = sizeof(pp::KeptRecord) + ((count + 3) & ~3u);
        u32 size;
        opxy::u8* pool = opxy::platform::player_kept_pool(track, size);
        if (!pool) return 0;
        // An ID given twice in a track counts once, its last value deciding: the earlier
        // record is dropped (type 0, which install skips).
        for (u32 at = 0; at + sizeof(pp::KeptRecord) <= pp::pool_used[track];) {
            pp::KeptRecord earlier;
            __builtin_memcpy(&earlier, pool + at, sizeof earlier);
            if (earlier.type == pp::kept_type) {
                earlier.type = 0;
                __builtin_memcpy(pool + at, &earlier, sizeof earlier);
            }
            at += sizeof earlier + ((earlier.count + 3) & ~3u);
        }
#ifdef OPXY_PLAYER_PROJECT_LOADED
        if (pp::pool_used[track] + bytes > size) return pp::stage_apart(track, count);
#endif
        if (pp::pool_used[track] + bytes > size) return 0;  // no room: left out whole
        pp::KeptRecord record;
        record.type = pp::kept_type;
        record.count = count;
        record.has_words = pp::kept_have_words;
        __builtin_memcpy(record.words, pp::kept_word_bytes, sizeof record.words);
        __builtin_memcpy(pool + pp::pool_used[track], &record, sizeof record);
        __builtin_memcpy(pool + pp::pool_used[track] + sizeof record, pp::kept_bytes, count);
        pp::pool_used[track] += bytes;
        return 1;
    }
    if (pp::reading == kTracks) return 0;
    pp::Entry& e = pp::entries[pp::reading];
    pp::reading = kTracks;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    // Staged whole, its spilled bytes with it; any entry left out gives them back.
    e.stage = pp::kEmpty;
    if (pp::stage_loaded(e, ok)) e.stage = pp::kStaged;
    else pp::unspill(e);
    return e.stage == pp::kStaged;
#else
    e.stage = pp::kEmpty;
    if (!ok || e.overflow || !e.count || !e.id_length) return 0;
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->saved && pp::same_id(e, p->saved->id)) {
#ifdef OPXY_PLAYER_PROJECT_SIZES
            if (e.count > OPXY_PROJECT_ROOM(p)) return 0;  // more than its room: none of it
#endif
            e.type = p->type();
            e.stage = pp::kStaged;
            return 1;
        }
    }
    return 0;
#endif
}

/// @brief Commit the validated payload after stock finishes loading (player state).
/// @param project Current project binding, invalidated on project change.
/// @param valid Success indicator propagated to the caller.
/// @return Whether there is room for all of it.
u32 sdk_player_project_loaded(void* project, u32 valid) {
    if (valid) {
        bool room = true;
        pp::staged_project = static_cast<u32>(reinterpret_cast<Address>(project));
        pp::staged_buffer = project;
        pp::staged_hash = pp::pattern_hash(project);
        pp::kept_staged = true;
#ifdef OPXY_PLAYER_PROJECT_LOADED
        for (u32 track = 0; track < kTracks; ++track)  // one more for its own player's (entry_to_kept)
            room = opxy::platform::player_kept_reserve(track, pp::kept_given[track] + 1) && room;
#endif
        return room;
    }
    sdk_player_project_begin();
    return 0;
}

// As the published project's players are about to be removed: what was loaded for it waits
// for each track's next build; anything else is dropped, a previous project's pending and
// last kept bytes too. "For it" is the buffer the companion was read for still holding the
// patterns read: a load stock refused after reading leaves the buffer to the next project
// stock puts there, which pattern_hash tells apart.
/// @brief As the published project's players are about to be removed: what was loaded for it waits for each
///     track's next build; anything else is dropped, a previous project's pending and last kept bytes too.
/// @param project Current project binding, invalidated on project change.
void sdk_player_project_publish(u32 project) {
    const bool ours = project && project == pp::staged_project && pp::pattern_hash(pp::staged_buffer) == pp::staged_hash;
    for (u32 track = 0; track < kTracks; ++track) {
        pp::Entry& e = pp::entries[track];
        e.stage = ours && e.stage == pp::kStaged ? pp::kPending : pp::kEmpty;
#ifdef OPXY_PLAYER_PROJECT_LOADED
        if (e.stage == pp::kEmpty) pp::unspill(e);
#endif
    }
    pp::kept_pending = ours && pp::kept_staged;
    pp::kept_staged = false;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    // The open project's spilled kept copies end with it, whether or not the next one has copies of its own.
    pp::drop_spills(pp::kSpillLive);
    for (pp::KeptSpill* s = pp::kept_spills; s; s = s->next)
        if (pp::kept_pending && s->stage == pp::kSpillStaged) s->stage = pp::kSpillPending;
#endif
    if (!pp::kept_pending) pp::forget_kept();
    pp::staged_project = 0;
    pp::reading = kTracks;
}

/// @brief After the publication forgot every old copy: the published project's kept copies, each as its
///     player's load makes it from the saved bytes (on failure, a zeroed State, as a build starts), and its
///     words for the menu to give back.
static void install_kept() {
    if (!pp::kept_pending) return;
    pp::kept_pending = false;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    // The open project's spilled copies end with it; the published one's are its kept copies: their words, and a State
    // its player loads now if it has its room, else zeroed (its stand-in holds nothing), the bytes kept in the record.
    pp::drop_spills(pp::kSpillLive);
    for (pp::KeptSpill* s = pp::kept_spills; s; s = s->next) {
        if (s->stage != pp::kSpillPending) continue;
        s->stage = pp::kSpillLive;
        const Player* p = s->type ? player_owned(s->type) : nullptr;
        if (!p || !p->saved) continue;
        void* state = s->count ? opxy::platform::player_kept_install(s->track, s->type) : nullptr;
        if (s->has_words) opxy::platform::player_kept_install_words(s->track, s->type, s->words);
        if (!s->count || (state && (pp::big_of(p) || s->count <= pp::kBytes) && p->saved->load(state, s->block, s->count))) {
            pp::give_spill(s->block);
            s->stage = pp::kNoSpill;
        }
    }
#endif
    for (u32 track = 0; track < kTracks; ++track) {
        u32 size;
        const opxy::u8* pool = opxy::platform::player_kept_pool(track, size);
        for (u32 at = 0; pool && at + sizeof(pp::KeptRecord) <= pp::pool_used[track];) {
            pp::KeptRecord record;
            __builtin_memcpy(&record, pool + at, sizeof record);
            const opxy::u8* bytes = pool + at + sizeof record;
            at += sizeof record + ((record.count + 3) & ~3u);
            const Player* p = player_owned(record.type);
            if (!p || !p->saved) continue;
            if (record.count) {
                if (void* state = opxy::platform::player_kept_install(track, record.type))
                    if (!p->saved->load(state, bytes, record.count)) __builtin_memset(state, 0, opxy::player::state_bytes);
            }
            if (record.has_words) opxy::platform::player_kept_install_words(track, record.type, record.words);
        }
        pp::pool_used[track] = 0;
#ifdef OPXY_PLAYER_PROJECT_SIZES
        pp::bind_rooms();
        for (const pp::Sized* sized = pp::kSized; sized->id; ++sized) {
            if (!sized->room) continue;
            pp::KeptRecord& record = pp::big_record(sized, track);
            if (!record.type) continue;
            const Player* p = player_owned(record.type);
            if (p && p->saved && record.count)
                if (void* state = opxy::platform::player_kept_install(track, record.type))
                    if (!p->saved->load(state, pp::big_stage(sized, track) + sizeof record, record.count))
                        __builtin_memset(state, 0, opxy::player::state_bytes);
            if (p && p->saved && record.has_words) opxy::platform::player_kept_install_words(track, record.type, record.words);
            record.type = 0;
        }
#endif
    }
#ifdef OPXY_PLAYER_PROJECT_LOADED
    pp::each_loaded([](const pp::Sized* sized) {
        for (u32 track = 0; track < kTracks; ++track) pp::install_big(sized, track);
    });
#endif
}

/// @brief After the publication forgot every old copy: the published project's, and what it has for each track's player.
void sdk_player_project_install() {
    install_kept();
    for (u32 track = 0; track < kTracks; ++track) pp::entry_to_kept(track);  // last: they win over a kept copy
}

#ifdef OPXY_PLAYER_PROJECT_LOADED
/// @brief The track whose slot holds `state`, or kTracks (Players.hpp).
/// @param state A State.
/// @return The track.
u32 sdk_player_state_track(const void* state) {
    const opxy::platform::Address base = reinterpret_cast<opxy::platform::Address>(opxy::platform::player_track_slot(0));
    const opxy::platform::Address at = reinterpret_cast<opxy::platform::Address>(state);
    if (at >= base && at - base < (kTracks << 16)) return (at - base) >> 16;
    const u32 track = opxy::platform::player_kept_track(state);
    return track < kTracks ? track : kTracks;
}

/// @brief Before a loaded player's room goes back to the heap (loadable/LoadRooms.hpp): no entry or copy being read
///     points into it from here on. On the loader's worker, which reads and writes companions too.
/// @param room The room.
void sdk_player_project_forget(const opxy::platform::PlayerRoom* room) {
    for (u32 track = 0; track < kTracks; ++track) {
        pp::Entry& e = pp::entries[track];
        if (e.big != room) continue;
        // An entry the project still needs (waiting for its track's build, or last saved there): its bytes in a
        // spilled block, as when its player has no room, which saves write as they came. Without one, lost (the
        // screen says so). The entry changes over in one step, its bytes copied: a build on the sequencer's task may
        // take them, or let the entry go, meanwhile.
        const auto needed = [&e, track] {
            return pp::reading != track && e.count &&
                   (e.stage == pp::kPending || e.stage == pp::kSaved || e.stage == pp::kStaged);
        };
        opxy::u8* block = needed() ? sdk_loader_player_spill(e.id, e.id_length, nullptr, e.count) : nullptr;
        if (block) pp::ready_spills();
        if (block) __builtin_memcpy(block, pp::big_entry(room, track), e.count);
        {
            const opxy::platform::InterruptsMasked masked;
            e.big = nullptr;
            if (block && needed()) {
                e.spill = block;
                e.spill_bytes = e.count;
                block = nullptr;
            } else {
                e.stage = pp::kEmpty;
            }
        }
        if (block) sdk_loader_player_spill("", 0, block, 0);
        if (pp::reading == track) e.overflow = 1;
    }
    if (pp::kept_big == room) {
        pp::kept_big = nullptr;
        pp::kept_overflow = true;
    }
}

/// @brief The spilled bytes a project gave track's player of `type` (Players.hpp).
/// @param track The track.
/// @param type The player's type.
/// @param kept Its kept copy's on the track, else the track's own player's.
/// @param count Set to their count.
/// @return The bytes, or null.
const opxy::u8* sdk_player_project_spilled(u32 track, u32 type, u32 kept, u32* count) {
    if (track >= kTracks) return nullptr;
    if (kept) {  // a kept copy's, which its next save gives back once its player has its room
        const pp::KeptSpill* s = pp::live_spill(track, type);
        if (s) *count = s->count;
        return s ? s->block : nullptr;
    }
    const pp::Entry& e = pp::entries[track];
    if (e.stage != pp::kSaved || e.type != type || !e.spill || e.big) return nullptr;
    *count = e.count;
    return e.spill;
}
#endif

/// @brief Copy a retained payload into the newly active instance (player state).
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @param object Borrowed object supplied by the current stock callback.
void sdk_player_project_restore(u32 track, u32 type, void* object) {
    if (track >= kTracks) return;
    pp::Entry& e = pp::entries[track];
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (e.stage == pp::kSaved && (e.type != type || !object)) {  // another player
        pp::entry_to_spill(e, track);
        pp::empty(e);
    }
    if (e.stage == pp::kPending && (e.type != type || !object)) pp::empty(e);
    if (e.stage == pp::kEmpty && object) pp::spill_to_entry(track, type, e);
    if (e.stage != pp::kPending) return;
    const Player* p = player_owned(type);
    if (!p || !p->saved) return pp::empty(e);
    e.stage = pp::kEmpty;
    // Spilled bytes for a player without a room (its stand-in): kept as the entry's, which saves write as they came
    // and the player's own load gets at its activation (sdk_player_project_spilled).
    if (pp::spilled(e, p)) {
        e.stage = pp::kSaved;
        return;
    }
#else
    if (e.stage == pp::kSaved && (e.type != type || !object)) e.stage = pp::kEmpty;  // another player
    if (e.stage != pp::kPending) return;
    e.stage = pp::kEmpty;
    if (e.type != type || !object) return;
    const Player* p = player_owned(type);
    if (!p || !p->saved) return;
#endif
    // On a zeroed State, as load is promised, even when the build just restored a kept copy of
    // this type (one a project's kept object listed for the track's own player).
    __builtin_memset(player_state(object), 0, opxy::player::state_bytes);
    if (p->saved->load(player_state(object), OPXY_ENTRY_BYTES(e, track), e.count)) e.stage = pp::kSaved;
    else __builtin_memset(player_state(object), 0, opxy::player::state_bytes);
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (e.stage != pp::kSaved) pp::retire(e);
#endif
}

/// @brief Whether a player has something on a track beside its State: bytes a project gave it that it can't take, or
///     extra state.
/// @param track Zero-based stock track index.
/// @param type Its type.
/// @return 1 when it has.
u32 sdk_player_project_holds(u32 track, u32 type) {
    if (track >= kTracks) return 0;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    u32 count;
    if (sdk_player_project_spilled(track, type, 0, &count) || sdk_player_project_spilled(track, type, 1, &count)) return 1;
#endif
#ifdef OPXY_PLAYER_PROJECT_SIZES
    const Player* p = player_owned(type);
    const opxy::u8* from;
    opxy::u8* to;
    for (u32 n = p && p->saved ? pp::extra_of(p, track, &from, &to) : 0; n--;)
        if (from[n]) return 1;
#endif
    return 0;
}
