/// @file

// Players' project state (SDK 1.41, docs/machines/player.md#a-players-project-state): the
// player_project service, linked only in a loader base or with a player declaring resources.projectState
// (which needs lifecycle). The project companion (ProjectCompanion.cpp) and the
// player_lifecycle service reach it through startup.cpp's sdk_project_players_* calls,
// which call these entry points in every build; a build without the service resolves
// them to kit_absent (tooling/native.py service_fallbacks), which answers 0.
//
// Save (the companion writer, where stock saves): for each instrument track whose player
// declares projectState, the player's save runs on a copy of its State that no change
// overlapped (copy_state), into a buffer of opxy::player::project_state_bytes. An answer of
// 0 saves nothing for the track; one larger than the buffer says the state does not fit,
// and the track is saved without it, never cut short. When no whole copy can be had, the
// track keeps the bytes last saved or loaded for that player there, if any. The section
// open-xy.players (docs/projects.md) lists each saved track's player ID and bytes, base64.
// size() runs the saves and answers what the section takes with their bytes; the next write()
// writes those bytes, so the section is exactly what the writer reserved for it, whatever a
// player answers in between. (A track whose entry is being read saves as the section is
// written, reserved at its full room. A track whose entry the open project gave it waits for its
// player's next build: until then a save writes that entry as it came.)
//
// Load (inside stock's deserialize, the companion reader): each listed track's ID and bytes
// are staged, kept only when the companion matches the project (loaded()). Publication of
// the newly active project (PlayerLifecycle.cpp sdk_life_project, before it removes every
// SDK player) makes the staged entries pending when they were loaded for that project (the
// same buffer, its instrument tracks' patterns and machine numbers as loaded), and drops
// them otherwise. The track's next build of a player with that ID (the track update
// rebuilding it) gives it the bytes through its load, on its zeroed State; any other build
// on the track drops them. A project without the section, or a companion that does not
// match, leaves every player zeroed.
//
// Kept copies: a track keeps a copy of each player the player menu switched away
// from this project (PlayerLifecycle.cpp), its State and its eight parameter words. The
// section's `kept` object holds them by track and machine ID, for every player declaring
// projectState that is not the track's own: its save's bytes of the copy's State and the
// words, base64. They take only the room the companion has left once the tracks' entries
// and open-xy.locks have theirs (room()), so they never cost those anything; one that does
// not fit is left out whole. A load stages them in each track's slot past its kept copies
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
// record per track (kept_spills): installed as the project's kept copy (its words, a zeroed State), written again
// as it came while the copy is kept, and given back at a project change or once the player has its room.
#include "Players.hpp"
#include "ProjectMods.hpp"
#include "MachineRecord.hpp"
#include "Stock.hpp"
#include "CodeCache.hpp"

extern "C" {
opxy::u32 sdk_player_project_size() __asm__("sdk_player_project_size");
opxy::u32 sdk_player_project_write(void* file) __asm__("sdk_player_project_write");
/// Sdk_player_project_write's answer when a kept copy no longer fit (ProjectCompanion.cpp).
const opxy::u32 kWriteDropped = 0xffffffffu;
void sdk_player_project_begin() __asm__("sdk_player_project_begin");
void sdk_player_project_entry(opxy::u32 track) __asm__("sdk_player_project_entry");
void sdk_player_project_id(const char* id, opxy::u32 length) __asm__("sdk_player_project_id");
void sdk_player_project_state() __asm__("sdk_player_project_state");
void sdk_player_project_byte(opxy::u32 byte) __asm__("sdk_player_project_byte");
opxy::u32 sdk_player_project_end(opxy::u32 ok) __asm__("sdk_player_project_end");
void sdk_player_project_loaded(void* project, opxy::u32 valid) __asm__("sdk_player_project_loaded");
void sdk_player_project_publish(opxy::u32 project) __asm__("sdk_player_project_publish");
void sdk_player_project_restore(opxy::u32 track, opxy::u32 type, void* object) __asm__("sdk_player_project_restore");
opxy::u32 sdk_player_project_room(opxy::u32 room) __asm__("sdk_player_project_room");
void sdk_player_project_part(opxy::u32 part) __asm__("sdk_player_project_part");
void sdk_player_project_kept(opxy::u32 track, const char* id, opxy::u32 length) __asm__("sdk_player_project_kept");
void sdk_player_project_words() __asm__("sdk_player_project_words");
void sdk_player_project_install() __asm__("sdk_player_project_install");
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
bool same_text(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return !*a && !*b;
}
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
        if (p && p->saved && same_text(p->saved->id, id)) return reinterpret_cast<const PlayerSavedMore*>(p->saved);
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
        if (same_text(sized->id, id)) return sized;
    return nullptr;
}
#ifdef OPXY_PLAYER_PROJECT_LOADED
u32 id_length(const char* id) {
    u32 n = 0;
    while (id[n]) ++n;
    return n;
}
// A loaded player's room (the loader's), or null for one with the default room or no loaded player.
const Sized* loaded_of(const char* id) { return sdk_loader_player_room(id, id_length(id), 0); }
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
void extra_prepare(const Player* p, u32 track) {
    extra_bytes = 0;
    for (const Extra* x = kExtras; x->id; ++x)
        if (same_text(x->id, p->saved->id)) {
            const PlayerSavedMore* more = reinterpret_cast<const PlayerSavedMore*>(p->saved);
            extra_from = more->extra_bank(track);
            extra_to = more->extra_bank(kTracks);
            extra_bytes = x->bytes;
        }
#ifdef OPXY_PLAYER_PROJECT_LOADED
    // A loaded player's extra state, or what a waiting player keeps past its State.
    if (!extra_bytes) extra_bytes = sdk_loader_player_extra(p, track, &extra_from, &extra_to);
#endif
}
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
/// The section as the writer puts it: the opening (with the first entry's key quote), each further entry's
///     separator, each entry around its key digit, ID and base64, the close.
const char kOpen[] = ",\n    \"open-xy.players\": {\n      \"tracks\": {\n        \"";
/// Profile constant for next in project-scoped player storage.
const char kNext[] = ",\n        \"";
/// Profile constant for key in project-scoped player storage.
const char kKey[] = "\": {\n          \"player\": \"";
/// Profile constant for state key in project-scoped player storage.
const char kStateKey[] = "\",\n          \"state\": \"";
/// Profile constant for end entry in project-scoped player storage.
const char kEndEntry[] = "\"\n        }";
/// Profile constant for close in project-scoped player storage.
const char kClose[] = "\n      },\n      \"version\": 1\n    }";
/// What one saved track's entry takes at most (its separator, the longest ID, base64 at full size), and the
///     rest of the section: exact, so size() is what the longest section writes.
const u32 kSectionBytes = (sizeof kOpen - 1) - (sizeof kNext - 1) + (sizeof kClose - 1);
/// @brief One saved track's entry: an ID of id characters and bytes bytes.
/// @param id Identifier used to resolve the registered entry.
/// @param bytes Extent in bytes.
/// @return Byte count for the selected storage layout.
u32 entry_bytes(u32 id, u32 bytes) {
    return (sizeof kNext - 1) + 1 + (sizeof kKey - 1) + id + (sizeof kStateKey - 1) + (bytes + 2) / 3 * 4 +
           (sizeof kEndEntry - 1);
}
/// Encoding alphabet for companion payloads.
const char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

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
/// What size() found for each track, which the next write() writes: nothing; the entry's bytes (just saved,
///     or last saved or loaded for the player); or, for an entry being loaded, a save then.
enum How : u8 {
    kSkip, /**< Select skip for project-scoped player storage. */
        kKept, /**< Select kept for project-scoped player storage. */
        kFresh, /**< Select fresh for project-scoped player storage. */
        kHeld /**< The entry the open project gave the track, its player not built since: as it came, under its ID. */
};
/// Scheduled tone state waiting for playback.
struct Planned {
    /// Retained how for project-scoped player storage.
    How how;
    /// Reference to player used by project-scoped player storage.
    const Player* player;
    /// For kKept and kHeld: the bytes size() measured and their count, which write() writes whatever a build does to
    ///     the entry meanwhile (a build gives no block back: give_retired, on the next size()).
    const u8* bytes;
    /// Their count.
    u32 count;
};
/// Fixed storage for planned in project-scoped player storage.
Planned planned[kTracks];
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
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->saved) continue;
        void* o = player_object(track, p->vtable);
        if (o) { *object = o; return p; }
    }
    return nullptr;
}

/// @brief Write a bounded range and propagate a short transfer.
/// @param data Storage valid for the current call.
/// @param size Extent of the supplied storage.
/// @param file Open stream owned by the caller.
void file_write(const void* data, u32 size, void* file) {
    stock<u32(const void*, u32, u32, void*)>(OPXY_STOCK(8fed0780))(data, size, 1, file);
}

/// Streams the section through a small buffer.
class Writer {
public:
    /// @brief Bounded serializer that tracks the complete length as it emits data.
    /// @param file Open stream owned by the caller.
    explicit Writer(void* file) : file_(file) {}
    /// @brief Put the current record for project-scoped player storage.
    /// @param s Character range supplied by the caller.
    void put(const char* s) { while (*s) byte(*s++); }
    /// @brief Handle byte during project-scoped player storage.
    /// @param c Character or code from the current record.
    void byte(char c) {
        if (length_ == sizeof text_) flush();
        text_[length_++] = c;
        ++total_;
    }
    /// @brief Number of elements accounted for by this operation.
    /// @return Bytes emitted so far, including buffered output.
    u32 total() const { return total_; }
    /// @brief Handle base64 during project-scoped player storage.
    /// @param data Storage valid for the current call.
    /// @param count Number of valid elements.
    void base64(const u8* data, u32 count) {
        for (u32 i = 0; i < count; i += 3) {
            const u32 n = count - i < 3 ? count - i : 3;
            const u32 v = static_cast<u32>(data[i]) << 16 | (n > 1 ? static_cast<u32>(data[i + 1]) << 8 : 0) |
                          (n > 2 ? data[i + 2] : 0);
            byte(kBase64[v >> 18]);
            byte(kBase64[v >> 12 & 63]);
            byte(n > 1 ? kBase64[v >> 6 & 63] : '=');
            byte(n > 2 ? kBase64[v & 63] : '=');
        }
    }
    /// @brief Flush the current record for project-scoped player storage.
    void flush() {
        if (length_) file_write(text_, length_, file_);
        length_ = 0;
    }

private:
    /// Handle owned by this stream until close.
    void* file_;
    /// Displayed character storage.
    char text_[256];
    /// Extent of the active range.
    u32 length_ = 0;
    /// Number of elements accounted for by this operation.
    u32 total_ = 0;
};

/// @brief Check the same ID condition for project-scoped player storage.
/// @param e Read-only entry borrowed for this call.
/// @param id Identifier used to resolve the registered entry.
/// @return True for an exact byte match including the identifier length.
bool same_id(const Entry& e, const char* id) {
    for (u32 i = 0; i < e.id_length; ++i)
        if (id[i] != e.id[i]) return false;
    return !id[e.id_length];
}

// The section as the writer puts it with kept copies: the opening, then the kept object
// before "tracks" (canonical form sorts keys): its opening with the first track's key quote,
// or the next track's; each track's key end; each further player's separator; each player's
// ID end, state, words and end; its close. Without a track entry, tracks are kNoTracks.
/// Profile constant for section in project-scoped player storage.
const char kSection[] = ",\n    \"open-xy.players\": {\n      ";
/// Profile constant for tracks open in project-scoped player storage.
const char kTracksOpen[] = "\"tracks\": {\n        \"";
/// Sentinel for an unavailable tracks.
const char kNoTracks[] = "\"tracks\": {},\n      \"version\": 1\n    }";
/// Profile constant for kept open in project-scoped player storage.
const char kKeptOpen[] = "\"kept\": {\n        \"";
/// Profile constant for kept next track in project-scoped player storage.
const char kKeptNextTrack[] = "\n        },\n        \"";
/// Profile constant for kept track in project-scoped player storage.
const char kKeptTrack[] = "\": {\n          \"";
/// Profile constant for kept next in project-scoped player storage.
const char kKeptNext[] = ",\n          \"";
/// Profile constant for kept ID in project-scoped player storage.
const char kKeptId[] = "\": {\n            ";
/// Profile constant for kept state in project-scoped player storage.
const char kKeptState[] = "\"state\": \"";
/// Profile constant for kept between in project-scoped player storage.
const char kKeptBetween[] = ",\n            ";
/// Kept words reserved for project-scoped player storage.
const char kKeptWords[] = "\"words\": \"";
/// Profile constant for kept end in project-scoped player storage.
const char kKeptEnd[] = "\n          }";
/// Profile constant for kept close in project-scoped player storage.
const char kKeptClose[] = "\n        }\n      },\n      ";
/// @brief Displayed character storage.
/// @param s Character range supplied by the caller.
/// @return Text in the representation used by project-scoped player storage.
u32 text(const char* s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}
/// @brief Resolve encoded for project-scoped player storage.
/// @param count Number of valid elements.
/// @return The encoded result `(count + 2) / 3 * 4`.
constexpr u32 encoded(u32 count) { return (count + 2) / 3 * 4; }
static_assert((sizeof kOpen - 1) == (sizeof kSection - 1) + (sizeof kTracksOpen - 1), "The section's opening");
/// The most the section takes around the kept object with no track entry.
const u32 kEmptySectionBytes = (sizeof kSection - 1) + (sizeof kNoTracks - 1);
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
const char* kept_id;  // the kept copy being read is that loaded player's: its room may grow
// The kept copy being read spilled (no room for its player): its block and size, as an entry's.
u8* kept_spill;
u32 kept_spill_bytes;
// Spilled kept copies: read for the project being loaded, waiting for its publication, or installed for the open one.
enum SpillStage : u8 { kNoSpill, kSpillStaged, kSpillPending, kSpillLive };
struct KeptSpill {
    u8 stage, has_words;
    u32 track, type, count;
    u8* block;
    i32 words[8];
};
KeptSpill kept_spills[2 * kTracks];
void give_spill(u8*& block) {
    if (block) sdk_loader_player_spill("", 0, block, 0);
    block = nullptr;
}
// Each spilled kept copy at `stage` given back.
void drop_spills(u8 stage) {
    for (KeptSpill& s : kept_spills)
        if (s.stage == stage) {
            give_spill(s.block);
            s.stage = kNoSpill;
        }
}
// The installed spilled copy of `type` on `track`, or null.
KeptSpill* live_spill(u32 track, u32 type) {
    for (KeptSpill& s : kept_spills)
        if (s.stage == kSpillLive && s.track == track && s.type == type) return &s;
    return nullptr;
}
// The kept copy's bytes a save writes (kept_copy): its output, or a spilled copy's block.
const u8* kept_out;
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
// What room() measured for the kept object, which write() never exceeds, and whether size()
// reserved the section around it.
/// The kept object's bytes as room() measured them.
u32 kept_room;
/// And the room it was given, which write() keeps within.
u32 kept_limit;
/// A copy write() left out whole: it did not fit kept_limit.
bool kept_dropped;
/// Tracks whether framed applies during project-scoped player storage.
bool framed;
/// Tracks whether kept reading applies during project-scoped player storage.
bool kept_reading;

/// @brief Whether ID a sorts after ID b.
/// @param a,b Character range supplied by the caller.
/// @return True if the first identifier sorts after the second by unsigned byte.
bool after(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return static_cast<u8>(*a) > static_cast<u8>(*b);
}

/// The players declaring projectState sorted by ID, as indices into sdk_players.
const u32 kMostPlayers = 32;
/// @brief Resolve sorted players for project-scoped player storage.
/// @param order Borrowed order for this call.
/// @return Number of entries placed in identifier order.
u32 sorted_players(u32* order) {
    u32 count = 0;
    for (u32 i = 0; i < sdk_player_count && count < kMostPlayers; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->saved) continue;
        u32 at = count++;
        while (at && after(sdk_players[order[at - 1]].player()->saved->id, p->saved->id)) {
            order[at] = order[at - 1];
            --at;
        }
        order[at] = i;
    }
    return count;
}

// A copy the track keeps of a player that is not its own: its save's bytes (into out, count
// 0 for none) and its words. False when there is no such copy, or no whole one could be had
// (a menu build changing the slot throughout).
/// @brief A copy the track keeps of a player that is not its own: its save's bytes (into out, count 0 for
///     none) and its words.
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
        if (player_object(track, p->vtable)) return false;  // the track's own
        const u32 before = *writing;
        __asm__ volatile("" ::: "memory");
        if (before & 1) continue;
        const void* state;
        const i32* kept;
        if (!player_kept(track, p->type(), &state, &kept)) return false;
        if (state) __builtin_memcpy(snapshot, state, sizeof snapshot);
        if (state) OPXY_PROJECT_EXTRA_COPY();
        if (kept) __builtin_memcpy(words, kept, kWordBytes);
        __asm__ volatile("" ::: "memory");
        if (*writing != before) continue;
#ifdef OPXY_PLAYER_PROJECT_LOADED
        kept_out = OPXY_OUT(p);
        if (KeptSpill* s = live_spill(track, p->type())) {
            if (!big_of(p)) {  // as it came, the words as they are kept now
                count = s->count;
                kept_out = s->block;
                has_words = kept != nullptr;
                return true;
            }
            give_spill(s->block);  // its player has its room now and holds them
            s->stage = kNoSpill;
        }
#endif
        count = state ? p->saved->save(snapshot, OPXY_OUT(p), OPXY_PROJECT_ROOM(p)) : 0;
        if (count > OPXY_PROJECT_ROOM(p)) count = 0;  // more than fits: none of it
        has_words = kept != nullptr;
        return count || has_words;
    }
    return false;
}

// The kept object, measured (file null) or written within `room`: its bytes (written, the
// section's opening too). Writing opens the section first when it writes anything (`opened`).
/// @brief The kept object, measured (file null) or written within room: its bytes (written, the section's
///     opening too).
/// @param file Open stream owned by the caller.
/// @param room Maximum writable extent remaining.
/// @param opened Borrowed opened for this call.
/// @return Number of serialized bytes, including in sizing mode.
u32 kept_object(void* file, u32 room, bool& opened) {
    u32 order[kMostPlayers];
    const u32 players = sorted_players(order);
    Writer w(file);
    u32 total = 0;
    bool any = false;
    i32 words[8];
    for (u32 track = 0; track < kTracks; ++track) {
        bool track_open = false;
        for (u32 n = 0; n < players; ++n) {
            const Player* p = sdk_players[order[n]].player();
            u32 count;
            bool has_words;
            if (!kept_copy(track, p, count, has_words, words)) continue;
            const char* id = p->saved->id;
            const u32 bytes = (track_open ? (sizeof kKeptNext - 1) : (any ? (sizeof kKeptNextTrack - 1) : (sizeof kKeptOpen - 1)) + 1 + (sizeof kKeptTrack - 1)) +
                              text(id) + (sizeof kKeptId - 1) + (count ? (sizeof kKeptState - 1) + encoded(count) + 1 : 0) +
                              (count && has_words ? (sizeof kKeptBetween - 1) : 0) +
                              (has_words ? (sizeof kKeptWords - 1) + encoded(kWordBytes) + 1 : 0) + (sizeof kKeptEnd - 1);
            if (total + bytes + (sizeof kKeptClose - 1) > room) {  // left out whole
                if (file) kept_dropped = true;
                continue;
            }
            if (file) {
                if (!opened) w.put(kSection);
                opened = true;
                if (track_open) {
                    w.put(kKeptNext);
                } else {
                    w.put(any ? kKeptNextTrack : kKeptOpen);
                    w.byte(static_cast<char>('0' + track));
                    w.put(kKeptTrack);
                }
                w.put(id);
                w.put(kKeptId);
                if (count) {
                    w.put(kKeptState);
#ifdef OPXY_PLAYER_PROJECT_LOADED
                    w.base64(kept_out, count);
#else
                    w.base64(OPXY_OUT(p), count);
#endif
                    w.byte('"');
                }
                if (count && has_words) w.put(kKeptBetween);
                if (has_words) {
                    w.put(kKeptWords);
                    w.base64(reinterpret_cast<const u8*>(words), kWordBytes);
                    w.byte('"');
                }
                w.put(kKeptEnd);
            }
            total += bytes;
            track_open = any = true;
        }
    }
    if (any) {
        total += (sizeof kKeptClose - 1);
        if (file) w.put(kKeptClose);
    }
    w.flush();
    return file ? w.total() : total;  // written: with the section's opening, when it opened it
}

/// @brief Any copy a track keeps of a player declaring projectState that is not its own.
/// @return Whether a track has serializable player data.
bool any_kept() {
    for (u32 track = 0; track < kTracks; ++track)
        for (u32 i = 0; i < sdk_player_count; ++i) {
            const Player* p = sdk_players[i].player();
            const void* state;
            const i32* words;
            if (p && p->saved && !player_object(track, p->vtable) && player_kept(track, p->type(), &state, &words))
                return true;
        }
    return false;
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

/// @brief Measure the buffer needed to encode the current selection (player state).
/// @return Byte count for the selected storage layout.
u32 sdk_player_project_size() {
    sdk_machine_tables();
#ifdef OPXY_PLAYER_PROJECT_LOADED
    pp::give_retired();  // the last write() is done with them
#endif
    u32 tracks = 0, entries = 0;  // each track to write, and its entry's bytes
    for (u32 track = 0; track < kTracks; ++track) {
        void* object;
        const Player* p = pp::saved_player(track, &object);
        pp::Planned& planned = pp::planned[track];
        planned = {pp::kSkip, p, nullptr, 0};
        pp::Entry& e = pp::entries[track];
        // What the open project gave the track, which no build of its player has taken yet (the track's next build
        // does): the project's bytes for the track, as they came, whatever the track holds until then.
        if (e.stage == pp::kPending) {
            planned.how = pp::kHeld;
            planned.bytes = OPXY_ENTRY_BYTES(e, track);
            planned.count = e.count;
            entries += pp::entry_bytes(e.id_length, e.count);
            ++tracks;
            continue;
        }
        if (!p) continue;
#ifdef OPXY_PLAYER_PROJECT_LOADED
        if (e.stage == pp::kSaved && e.type == p->type() && pp::spilled(e, p)) {  // as they came
            planned = {pp::kKept, p, OPXY_ENTRY_BYTES(e, track), e.count};
            entries += pp::entry_bytes(pp::text(p->saved->id), e.count);
            ++tracks;
            continue;
        }
#endif
        if (e.stage == pp::kEmpty || e.stage == pp::kSaved) {
            const bool last = e.stage == pp::kSaved && e.type == p->type();  // the bytes last kept
            OPXY_PROJECT_EXTRA_PREPARE(p, track);
            if (pp::copy_state(track, p->vtable, object)) {
                const u32 count = p->saved->save(pp::snapshot, OPXY_OUT(p), OPXY_PROJECT_ROOM(p));
                if (!count || count > OPXY_PROJECT_ROOM(p)) {  // nothing, or more than fits: none of it
                    if (last) e.stage = pp::kEmpty;
                    continue;
                }
#ifdef OPXY_PLAYER_PROJECT_SIZES
                e.big = pp::big_of(p);
#endif
#ifdef OPXY_PLAYER_PROJECT_LOADED
                if (e.big || count <= pp::kBytes) pp::unspill(e);  // its room, or the service's own, holds it
#endif
                __builtin_memcpy(OPXY_ENTRY_BYTES(e, track), OPXY_OUT(p), count);
                e.count = count;
                e.type = p->type();
                e.stage = pp::kSaved;
            } else if (!last) {
                continue;  // no whole copy, and nothing kept for it
            }
            planned = {pp::kKept, p, OPXY_ENTRY_BYTES(e, track), e.count};  // just saved, or last saved or loaded
            entries += pp::entry_bytes(pp::text(p->saved->id), e.count);
        } else {
            planned.how = pp::kFresh;  // an entry being read for another project: saved as the section is written
            entries += pp::entry_bytes(pp::kIdBytes, OPXY_PROJECT_ROOM(p));
        }
        ++tracks;
    }
    // With no track entry, the section still holds the tracks' kept copies, if any.
    const u32 size = tracks ? pp::kSectionBytes + entries : pp::any_kept() ? pp::kEmptySectionBytes : 0;
    pp::framed = size != 0;
    pp::kept_room = pp::kept_limit = 0;
    return size;
}

/// @brief After size() and open-xy.locks: the kept object's bytes within room, which the next write() never
///     exceeds (0 when size() answered 0: no section to hold them).
/// @param room Maximum writable extent remaining.
/// @return Byte count for the selected storage layout.
u32 sdk_player_project_room(u32 room) {
    sdk_machine_tables();
    bool opened = false;
    pp::kept_room = pp::framed ? pp::kept_object(nullptr, room, opened) : 0;
    pp::kept_limit = pp::framed ? room : 0;
    return pp::kept_room;
}

// The section as size() and room() measured it: its bytes, or kWriteDropped when a kept copy
// (one a build changed or made since room()) no longer fit the room room() was given. It may be
// written again (a companion's fallback) until the next size().
/// @brief The section as size() and room() measured it: its bytes, or kWriteDropped when a kept copy (one a
///     build changed or made since room()) no longer fit the room room() was given.
/// @param file Open stream owned by the caller.
/// @return Value of `pp::kept_dropped ? kWriteDropped : kept + w.total()` on completion.
u32 sdk_player_project_write(void* file) {
    sdk_machine_tables();
    bool opened = false;
    pp::kept_dropped = false;
    const u32 kept = pp::kept_limit ? pp::kept_object(file, pp::kept_limit, opened) : 0;
    pp::Writer w(file);
    u32 written = 0;
    for (u32 track = 0; track < kTracks; ++track) {
        // What size() measured: the bytes it kept for the player it found, whatever the track
        // holds now, so the section takes no more than it said.
        const pp::Planned planned = pp::planned[track];
        const Player* p = planned.player;
        if (planned.how == pp::kSkip) continue;
        pp::Entry& e = pp::entries[track];
        const opxy::u8* bytes;
        u32 count;
        if (planned.how == pp::kHeld) {  // under the entry's own ID, as size() measured it
            // Whatever a build did to the entry since size() (took it, or another player's build dropped it): the
            // song file stock wrote before this names the player the entry is for, and its bytes are still there.
            w.put(written++ ? pp::kNext : opened ? pp::kTracksOpen : pp::kOpen);
            w.byte(static_cast<char>('0' + track));
            w.put(pp::kKey);
            for (u32 i = 0; i < e.id_length; ++i) w.byte(e.id[i]);
            w.put(pp::kStateKey);
            w.base64(planned.bytes, planned.count);
            w.put(pp::kEndEntry);
            continue;
        }
        if (planned.how == pp::kKept) {  // the bytes size() measured, as for kHeld
            bytes = planned.bytes;
            count = planned.count;
        } else {
            void* object = opxy::platform::player_object(track, p->vtable);
            OPXY_PROJECT_EXTRA_PREPARE(p, track);
            if (!object || !pp::copy_state(track, p->vtable, object)) continue;
            count = p->saved->save(pp::snapshot, OPXY_OUT(p), OPXY_PROJECT_ROOM(p));
            if (!count || count > OPXY_PROJECT_ROOM(p)) continue;  // nothing, or more than fits: none of it
            bytes = OPXY_OUT(p);
        }
        w.put(written++ ? pp::kNext : opened ? pp::kTracksOpen : pp::kOpen);
        w.byte(static_cast<char>('0' + track));
        w.put(pp::kKey);
        w.put(p->saved->id);
        w.put(pp::kStateKey);
        w.base64(bytes, count);
        w.put(pp::kEndEntry);
    }
    if (written) w.put(pp::kClose);
    else if (opened) w.put(pp::kNoTracks);
    w.flush();
    return pp::kept_dropped ? kWriteDropped : kept + w.total();
}

/// @brief Process an externally stored portion of a large companion (player state).
/// @param part Current section of a split project file.
void sdk_player_project_part(u32 part) {
    if (part) {  // the kept object
        for (u32 track = 0; track < kTracks; ++track) pp::pool_used[track] = 0;
#ifdef OPXY_PLAYER_PROJECT_LOADED
        pp::drop_spills(pp::kSpillStaged);
        pp::drop_spills(pp::kSpillPending);
#endif
#ifdef OPXY_PLAYER_PROJECT_SIZES
        pp::big_unstage();
#endif
        pp::kept_reading = false;
        return;
    }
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
}

/// @brief Start staging a new payload without disturbing the live state (player state).
void sdk_player_project_begin() {
#ifdef OPXY_PLAYER_PROJECT_LOADED
    pp::give_retired();
#endif
    sdk_player_project_part(0);
    sdk_player_project_part(1);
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
                   (pp::kept_big = pp::grown(pp::kept_id, pp::id_length(pp::kept_id)))) {
            // A loaded player's copy outgrew the service's buffer: on in its room's.
            __builtin_memcpy(pp::big_read(pp::kept_big), pp::kept_bytes, pp::kept_count);
            pp::big_read(pp::kept_big)[pp::kept_count++] = static_cast<opxy::u8>(byte);
        } else if (pp::kept_id && !pp::kept_overflow && pp::kept_count < pp::kLoadedMost) {
            // Or, no room, in a spilled block as an entry's.
            if (pp::kept_count == (pp::kept_spill ? pp::kept_spill_bytes : pp::kBytes)) {
                const u32 more = pp::kept_count + pp::kBytes < pp::kLoadedMost ? pp::kept_count + pp::kBytes : pp::kLoadedMost;
                opxy::u8* block = sdk_loader_player_spill(pp::kept_id, pp::id_length(pp::kept_id), pp::kept_spill, more);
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
        const bool valid = ok && !pp::kept_overflow && pp::kept_type && track < kTracks &&
                           (pp::kept_have_state || pp::kept_have_words) && (!pp::kept_have_state || pp::kept_count) &&
                           (!pp::kept_have_words || pp::kept_word_count == pp::kWordBytes);
#ifdef OPXY_PLAYER_PROJECT_LOADED
        if (pp::kept_spill) {  // a spilled copy: a record of its own, within what its player may declare
            const opxy::platform::PlayerRoom* stated = pp::kept_id ? pp::loaded_of(pp::kept_id) : nullptr;
            pp::KeptSpill* free = nullptr;
            for (pp::KeptSpill& s : pp::kept_spills) {
                if (s.stage == pp::kSpillStaged && s.track == track && s.type == pp::kept_type) {
                    pp::give_spill(s.block);  // an ID given twice in a track: the last counts
                    s.stage = pp::kNoSpill;
                }
                if (!free && s.stage == pp::kNoSpill) free = &s;
            }
            const bool taken = valid && pp::kept_have_state && free && pp::kept_count <= (stated ? stated->bytes : pp::kLoadedMost);
            if (taken) {
                *free = {pp::kSpillStaged, pp::kept_have_words, track, pp::kept_type, pp::kept_count, pp::kept_spill, {}};
                __builtin_memcpy(free->words, pp::kept_word_bytes, sizeof free->words);
                pp::kept_spill = nullptr;
            }
            pp::give_spill(pp::kept_spill);
            return taken;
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
void sdk_player_project_loaded(void* project, u32 valid) {
    if (valid) {
        pp::staged_project = static_cast<u32>(reinterpret_cast<Address>(project));
        pp::staged_buffer = project;
        pp::staged_hash = pp::pattern_hash(project);
        pp::kept_staged = true;
        return;
    }
    sdk_player_project_begin();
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
    for (pp::KeptSpill& s : pp::kept_spills)
        if (pp::kept_pending && s.stage == pp::kSpillStaged) s.stage = pp::kSpillPending;
#endif
    if (!pp::kept_pending) sdk_player_project_part(1);
    pp::staged_project = 0;
    pp::reading = kTracks;
}

/// @brief After the publication forgot every old copy: the published project's kept copies, each as its
///     player's load makes it from the saved bytes (on failure, a zeroed State, as a build starts), and its
///     words for the menu to give back.
void sdk_player_project_install() {
    if (!pp::kept_pending) return;
    pp::kept_pending = false;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    // The open project's spilled copies end with it; the published one's are its kept copies: their words, and a State
    // its player loads now if it has its room, else zeroed (its stand-in holds nothing), the bytes kept in the record.
    pp::drop_spills(pp::kSpillLive);
    for (pp::KeptSpill& s : pp::kept_spills) {
        if (s.stage != pp::kSpillPending) continue;
        s.stage = pp::kSpillLive;
        const Player* p = player_owned(s.type);
        void* state = p && p->saved ? opxy::platform::player_kept_install(s.track, s.type) : nullptr;
        if (state && s.has_words) opxy::platform::player_kept_install_words(s.track, s.type, s.words);
        if (state && pp::big_of(p) && p->saved->load(state, s.block, s.count)) {
            pp::give_spill(s.block);
            s.stage = pp::kNoSpill;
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
#ifdef OPXY_PLAYER_PROJECT_LOADED
        pp::each_loaded([track](const pp::Sized* sized) { pp::install_big(sized, track); });
#endif
    }
}

#ifdef OPXY_PLAYER_PROJECT_LOADED
/// @brief The track whose slot holds `state`, or kTracks (Players.hpp).
/// @param state A State.
/// @return The track.
u32 sdk_player_state_track(const void* state) {
    const opxy::platform::Address base = reinterpret_cast<opxy::platform::Address>(opxy::platform::player_track_slot(0));
    const opxy::platform::Address at = reinterpret_cast<opxy::platform::Address>(state);
    return at >= base && at - base < (kTracks << 16) ? (at - base) >> 16 : kTracks;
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
    if (e.stage == pp::kSaved && (e.type != type || !object)) pp::empty(e);  // another player
    if (e.stage != pp::kPending) return;
    if (e.type != type || !object) return pp::empty(e);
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
