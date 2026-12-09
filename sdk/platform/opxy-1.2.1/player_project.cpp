// Players' project state (SDK 1.41, docs/api.md#a-players-project-state-sdk-141): the
// player_project service, linked only with a player declaring resources.projectState
// (which needs lifecycle). The project companion (project_companion.cpp) and the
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
// size() answers the most the section can take (every such track at the full size, the
// longest ID), so the writer's budget never depends on what a player answers in between.
//
// Load (inside stock's deserialize, the companion reader): each listed track's ID and bytes
// are staged, kept only when the companion matches the project (loaded()). Publication of
// the newly active project (player_lifecycle.cpp sdk_life_project, before it removes every
// SDK player) makes the staged entries pending when they were loaded for that project (the
// same buffer, its instrument tracks' patterns and machine numbers as loaded), and drops
// them otherwise. The track's next build of a player with that ID (the track update
// rebuilding it) gives it the bytes through its load, on its zeroed State; any other build
// on the track drops them. A project without the section, or a companion that does not
// match, leaves every player zeroed.
#include "players.hpp"
#include "machine_record.hpp"
#include "stock.hpp"

extern "C" {
opxy::u32 sdk_player_project_size() __asm__("sdk_player_project_size");
void sdk_player_project_write(void* file) __asm__("sdk_player_project_write");
void sdk_player_project_begin() __asm__("sdk_player_project_begin");
void sdk_player_project_entry(opxy::u32 track) __asm__("sdk_player_project_entry");
void sdk_player_project_id(const char* id, opxy::u32 length) __asm__("sdk_player_project_id");
void sdk_player_project_state() __asm__("sdk_player_project_state");
void sdk_player_project_byte(opxy::u32 byte) __asm__("sdk_player_project_byte");
void sdk_player_project_end(opxy::u32 ok) __asm__("sdk_player_project_end");
void sdk_player_project_loaded(void* project, opxy::u32 valid) __asm__("sdk_player_project_loaded");
void sdk_player_project_publish(opxy::u32 project) __asm__("sdk_player_project_publish");
void sdk_player_project_restore(opxy::u32 track, opxy::u32 type, void* object) __asm__("sdk_player_project_restore");
}

namespace opxy { namespace platform { namespace player_project {
const u32 kBytes = opxy::player::project_state_bytes;
const u32 kIdBytes = 15;  // a machine ID (project_companion.cpp kMachineBytes)
// The section as the writer puts it: the opening (with the first entry's key quote), each
// further entry's separator, each entry around its key digit, ID and base64, the close.
const char kOpen[] = ",\n    \"open-xy.players\": {\n      \"tracks\": {\n        \"";
const char kNext[] = ",\n        \"";
const char kKey[] = "\": {\n          \"player\": \"";
const char kStateKey[] = "\",\n          \"state\": \"";
const char kEndEntry[] = "\"\n        }";
const char kClose[] = "\n      },\n      \"version\": 1\n    }";
// What one saved track's entry takes at most (its separator, the longest ID, base64 at full
// size), and the rest of the section: exact, so size() is what the longest section writes.
const u32 kEntryBytes = (sizeof kNext - 1) + 1 + (sizeof kKey - 1) + kIdBytes + (sizeof kStateKey - 1) +
                        (kBytes + 2) / 3 * 4 + (sizeof kEndEntry - 1);
const u32 kSectionBytes = (sizeof kOpen - 1) - (sizeof kNext - 1) + (sizeof kClose - 1);
const char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// A track's entry: staged while a companion is read, then pending for the published project;
// or, kSaved, the bytes last saved or loaded for the player of `type` on the track, which a
// save keeps when it cannot copy that player's State whole.
enum Stage : u8 { kEmpty, kReading, kStaged, kPending, kSaved };
struct Entry {
    u8 stage;
    u8 id_length;
    u8 overflow;
    char id[kIdBytes];
    u32 type;
    u32 count;
    u8 bytes[kBytes];
};
Entry entries[kTracks];
u32 reading = kTracks;     // the entry a companion is filling, or kTracks
u32 staged_project;        // the project the staged entries were loaded for, or 0
const void* staged_buffer; // the same, as the pointer the reader had
u32 staged_hash;           // and its instrument tracks' patterns as loaded (pattern_hash)

// The instrument tracks' pattern counts and machine numbers (docs/abi-1.2.1.md, project
// companions): what a project loaded into a buffer has and another one there would not.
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

// The save's copy of a State and the player's answer.
alignas(opxy::player::state_alignment) u8 snapshot[opxy::player::state_bytes];
u8 out[kBytes];

// Where a host test lets the sequencer run in the middle of a copy (nothing on the device).
#ifndef OPXY_PLAYER_PROJECT_POINT
#define OPXY_PLAYER_PROJECT_POINT(n) (void)0
#endif

// A copy of the track's player State that no change overlapped: the slot's writing count
// (players.hpp PlayerLife) even before and unchanged after, and the same player still on the
// track. The sequencer changes State, and a build rebuilds the slot, between any two
// instructions here; a count that stays odd (the save began inside a change that cannot
// finish while the GUI holds on) or keeps moving gives up after a few tries, and another
// player on the track gives up at once.
const u32 kCopyTries = 8;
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
        OPXY_PLAYER_PROJECT_POINT(3);
        __asm__ volatile("" ::: "memory");
        if (*count != before) continue;
        return player_object(track, vtable) == object;
    }
    return false;
}

const Player* saved_player(u32 track, void** object) {
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->saved) continue;
        void* o = player_object(track, p->vtable);
        if (o) { *object = o; return p; }
    }
    return nullptr;
}

void file_write(const void* data, u32 size, void* file) {
    stock<u32(const void*, u32, u32, void*)>(0x8fed0780)(data, size, 1, file);
}

// Streams the section through a small buffer.
class Writer {
public:
    explicit Writer(void* file) : file_(file) {}
    void put(const char* s) { while (*s) byte(*s++); }
    void byte(char c) {
        if (length_ == sizeof text_) flush();
        text_[length_++] = c;
    }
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
    void flush() {
        if (length_) file_write(text_, length_, file_);
        length_ = 0;
    }

private:
    void* file_;
    char text_[256];
    u32 length_ = 0;
};

bool same_id(const Entry& e, const char* id) {
    for (u32 i = 0; i < e.id_length; ++i)
        if (id[i] != e.id[i]) return false;
    return !id[e.id_length];
}
}}}

namespace pp = opxy::platform::player_project;
using opxy::u32;
using opxy::platform::Player;
using opxy::platform::kTracks;
using opxy::platform::Address;
using opxy::platform::player_state;
using opxy::platform::player_owned;

u32 sdk_player_project_size() {
    sdk_machine_tables();
    u32 tracks = 0;
    for (u32 track = 0; track < kTracks; ++track) {
        void* object;
        if (pp::saved_player(track, &object)) ++tracks;
    }
    return tracks ? pp::kSectionBytes + tracks * pp::kEntryBytes : 0;
}

void sdk_player_project_write(void* file) {
    sdk_machine_tables();
    pp::Writer w(file);
    u32 written = 0;
    for (u32 track = 0; track < kTracks; ++track) {
        void* object;
        const Player* p = pp::saved_player(track, &object);
        if (!p) continue;
        pp::Entry& e = pp::entries[track];
        const bool last = e.stage == pp::kSaved && e.type == p->type();  // the bytes last kept
        const opxy::u8* bytes;
        u32 count;
        if (pp::copy_state(track, p->vtable, object)) {
            count = p->saved->save(pp::snapshot, pp::out, pp::kBytes);
            if (!count || count > pp::kBytes) {  // nothing, or more than fits: none of it
                if (last) e.stage = pp::kEmpty;
                continue;
            }
            bytes = pp::out;
            if (e.stage == pp::kEmpty || e.stage == pp::kSaved) {  // never an entry being loaded
                __builtin_memcpy(e.bytes, pp::out, count);
                e.count = count;
                e.type = p->type();
                e.stage = pp::kSaved;
            }
        } else if (last) {
            bytes = e.bytes;  // no whole copy: what was last saved or loaded for it stays
            count = e.count;
        } else {
            continue;
        }
        w.put(written++ ? pp::kNext : pp::kOpen);
        w.byte(static_cast<char>('0' + track));
        w.put(pp::kKey);
        w.put(p->saved->id);
        w.put(pp::kStateKey);
        w.base64(bytes, count);
        w.put(pp::kEndEntry);
    }
    if (written) w.put(pp::kClose);
    w.flush();
}

void sdk_player_project_begin() {
    for (u32 track = 0; track < kTracks; ++track)
        if (pp::entries[track].stage != pp::kPending) pp::entries[track].stage = pp::kEmpty;
    pp::reading = kTracks;
    pp::staged_project = 0;
}

void sdk_player_project_entry(u32 track) {
    pp::reading = track < kTracks ? track : kTracks;
    if (pp::reading == kTracks) return;
    pp::Entry& e = pp::entries[track];
    e.stage = pp::kReading;
    e.id_length = 0;
    e.count = 0;
    e.overflow = 0;
}

void sdk_player_project_id(const char* id, u32 length) {
    if (pp::reading == kTracks) return;
    pp::Entry& e = pp::entries[pp::reading];
    e.id_length = static_cast<opxy::u8>(length <= pp::kIdBytes ? length : 0);
    for (u32 i = 0; i < e.id_length; ++i) e.id[i] = id[i];
}

void sdk_player_project_state() {
    if (pp::reading == kTracks) return;
    pp::entries[pp::reading].count = 0;
    pp::entries[pp::reading].overflow = 0;
}

void sdk_player_project_byte(u32 byte) {
    if (pp::reading == kTracks) return;
    pp::Entry& e = pp::entries[pp::reading];
    if (e.count < pp::kBytes) e.bytes[e.count++] = static_cast<opxy::u8>(byte);
    else e.overflow = 1;
}

// An entry is staged whole or not at all: a known player declaring projectState, and
// 1..project_state_bytes bytes read as valid base64.
void sdk_player_project_end(u32 ok) {
    if (pp::reading == kTracks) return;
    pp::Entry& e = pp::entries[pp::reading];
    pp::reading = kTracks;
    e.stage = pp::kEmpty;
    if (!ok || e.overflow || !e.count || !e.id_length) return;
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->saved && pp::same_id(e, p->saved->id)) {
            e.type = p->type();
            e.stage = pp::kStaged;
            return;
        }
    }
}

void sdk_player_project_loaded(void* project, u32 valid) {
    if (valid) {
        pp::staged_project = static_cast<u32>(reinterpret_cast<Address>(project));
        pp::staged_buffer = project;
        pp::staged_hash = pp::pattern_hash(project);
        return;
    }
    sdk_player_project_begin();
}

// As the published project's players are about to be removed: what was loaded for it waits
// for each track's next build; anything else is dropped, a previous project's pending and
// last kept bytes too. "For it" is the buffer the companion was read for still holding the
// patterns read: a load stock refused after reading leaves the buffer to the next project
// stock puts there, which pattern_hash tells apart.
void sdk_player_project_publish(u32 project) {
    const bool ours = project && project == pp::staged_project && pp::pattern_hash(pp::staged_buffer) == pp::staged_hash;
    for (u32 track = 0; track < kTracks; ++track) {
        pp::Entry& e = pp::entries[track];
        e.stage = ours && e.stage == pp::kStaged ? pp::kPending : pp::kEmpty;
    }
    pp::staged_project = 0;
    pp::reading = kTracks;
}

void sdk_player_project_restore(u32 track, u32 type, void* object) {
    if (track >= kTracks) return;
    pp::Entry& e = pp::entries[track];
    if (e.stage == pp::kSaved && (e.type != type || !object)) e.stage = pp::kEmpty;  // another player
    if (e.stage != pp::kPending) return;
    e.stage = pp::kEmpty;
    if (e.type != type || !object) return;
    const Player* p = player_owned(type);
    if (!p || !p->saved) return;
    if (p->saved->load(player_state(object), e.bytes, e.count)) e.stage = pp::kSaved;
    else __builtin_memset(player_state(object), 0, opxy::player::state_bytes);
}
