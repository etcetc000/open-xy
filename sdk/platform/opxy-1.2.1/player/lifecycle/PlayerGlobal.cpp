/// @file

// Players' device-wide state (SDK 1.44, docs/machines/player.md#a-players-global-state): the
// player_global service, linked only with a player declaring resources.globalState (which needs
// projectState). Each such player keeps one set of bytes for every track and project, in two
// files of user storage it alternates between, user/<id>.g0 and user/<id>.g1.
//
// Reading: at the first GUI frame (Players.cpp sdk_player_substitute calls in every frame) each
// player's two files are read and the valid one with the later sequence number is kept: a
// file is valid with its header (magic, format 1, a count of at most global_state_bytes and the
// bytes' checksum) and exactly that many bytes after it. With none (a first boot, or both
// unreadable), the stored bytes are none (count 0). Either way they get generation 1.
//
// Taking: a declaring player's adapter, on the sequencer before a press, a release's drain or
// any drain, gives them to load_global whenever their generation differs from the one its
// State took last (Players.hpp PlayerLife::global_seen; 0 after each build).
//
// Noticing: every kCheckFrames GUI frames, for each track whose player declares it and took
// the latest bytes, save_global runs on a copy of State no change overlapped (the projectState
// writing count, as PlayerProject.cpp copies it). An answer that differs from the stored
// bytes becomes them, with the next generation, so every other track's player takes them
// too; a player that has not taken the latest yet is not asked (its own older bytes would win).
//
// Writing: kWriteFrames GUI frames after the last change, on the GUI, to the file the last
// write did not use, with the next sequence number: a write cut short leaves the other file.
// Nothing here runs on the audio side.
#include "Players.hpp"
#include "MachineRecord.hpp"
#include "Stock.hpp"

extern "C" {
void sdk_player_global_frame() __asm__("sdk_player_global_frame");
}

namespace opxy { namespace platform { namespace player_global {
/// Byte budget of the fixed working area.
const u32 kBytes = opxy::player::global_state_bytes;
/// Declaring players a build may hold.
const u32 kMost = 2;
const u32 kCheckFrames = 30, /**< Check frames reserved for device-wide player settings. */
    kWriteFrames = 60; /**< Write frames reserved for device-wide player settings. */
/// "OXYG", little-endian.
const u32 kMagic = 0x4759584fu;
/// Profile constant for format in device-wide player settings.
const u32 kFormat = 1;
/// Profile constant for copy tries in device-wide player settings.
const u32 kCopyTries = 8;
/// Byte budget for ID in device-wide player settings.
const u32 kIdBytes = 15;
/// Control labels and values bound independently of the animated artwork.
struct Header {
    u32 magic, /**< Format marker checked before reading the payload. */
        format, /**< Revision of the serialized player state. */
        sequence, /**< Wrapping counter used to distinguish successive publications. */
        count, /**< Number of elements accounted for by this operation. */
        sum; /**< Checksum used to detect changes in saved state. */
};
/// A declaring player's stored bytes, in two buffers: the sequencer reads current, the GUI fills the other
///     one and then publishes it.
struct Stored {
    /// Reference to player used by device-wide player settings.
    const Player* player;
    /// Number of elements accounted for by this operation.
    u32 count[2];
    /// Selection observed by this update.
    u32 current;
    /// 0 until read.
    volatile u32 generation;
    /// The last file's.
    u32 sequence;
    /// Changes remain to be published.
    bool dirty;
    /// Destination position of the next serialized byte.
    u32 write_at;
    /// Size of the payload in bytes.
    u8 bytes[2][kBytes];
};
/// Fixed storage for stored in device-wide player settings.
Stored stored[kMost];
/// Player entries represented by this record.
u32 players;
/// Tracks whether started applies during device-wide player settings.
bool started;
/// Retained output for the current repaint.
u32 frame;
/// Borrow the underlying wire record for the lifetime of the typed view.
alignas(opxy::player::state_alignment) u8 snapshot[opxy::player::state_bytes];
/// Fixed storage for out in device-wide player settings.
u8 out[kBytes];

/// Local name for `void` in device-wide player settings.
typedef void File;
/// @brief Acquire a stock file handle on the storage path.
/// @param path Storage path valid for this operation.
/// @param mode Encoding or operating mode.
/// @return Pointer into the storage used for device-wide player settings.
File* file_open(const char* path, const char* mode) { return stock<File*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, mode); }
/// @brief Read a bounded range through the stock file service.
/// @param data Storage valid for the current call.
/// @param size Extent of the supplied storage.
/// @param file Live file used by device-wide player settings.
/// @return Whole elements transferred before EOF or an error.
u32 file_read(void* data, u32 size, File* file) { return stock<u32(void*, u32, u32, File*)>(OPXY_STOCK(8fed05bc))(data, 1, size, file); }
/// @brief Write a bounded range and propagate a short transfer.
/// @param data Storage valid for the current call.
/// @param size Extent of the supplied storage.
/// @param file Live file used by device-wide player settings.
/// @return Whole elements transferred before EOF or an error.
u32 file_write(const void* data, u32 size, File* file) {
    return stock<u32(const void*, u32, u32, File*)>(OPXY_STOCK(8fed0780))(data, 1, size, file);
}
/// @brief Release the file handle after the last operation.
/// @param file Live file used by device-wide player settings.
void file_close(File* file) { stock<int(File*)>(OPXY_STOCK(8fed00ae))(file); }

/// @brief FNV-1a over the bytes.
/// @param data Storage valid for the current call.
/// @param count Number of valid elements.
/// @return Checksum in the representation used by device-wide player settings.
u32 checksum(const u8* data, u32 count) {
    u32 sum = 2166136261u;
    for (u32 i = 0; i < count; ++i) sum = (sum ^ data[i]) * 16777619u;
    return sum;
}

/// @brief Whether two byte runs match (no memcmp in the module's runtime).
/// @param a,b Backing storage borrowed for this call.
/// @param count Number of valid elements.
/// @return False if `a[i] != b[i]` or a subsequent check fails.
bool same(const u8* a, const u8* b, u32 count) {
    for (u32 i = 0; i < count; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

/// @brief User/`<id>`.g<n>; false for an ID too long.
/// @param p Read-only player borrowed for this call.
/// @param n Input to the current conversion.
/// @param path Storage path valid for this operation.
/// @return False if `i == kIdBytes` or a subsequent check fails.
bool path_of(const Player* p, u32 n, char (&path)[5 + kIdBytes + 4]) {
    const char* id = p->global->id;
    u32 at = 0;
    for (const char* s = "user/"; *s; ++s) path[at++] = *s;
    for (u32 i = 0; id[i]; ++i) {
        if (i == kIdBytes) return false;
        path[at++] = id[i];
    }
    path[at++] = '.';
    path[at++] = 'g';
    path[at++] = static_cast<char>('0' + n);
    path[at] = 0;
    return true;
}

/// @brief File n of the player into into when valid: its count and sequence.
/// @param p Read-only player borrowed for this call.
/// @param n Input to the current conversion.
/// @param into Borrowed into for this call.
/// @param count Number of valid elements.
/// @param sequence Wrapping counter used to distinguish successive publications.
/// @return False if `!path_of(p, n, path)` or a subsequent check fails.
bool read_file(const Player* p, u32 n, u8* into, u32& count, u32& sequence) {
    char path[5 + kIdBytes + 4];
    if (!path_of(p, n, path)) return false;
    File* file = file_open(path, "rb");
    if (!file) return false;
    Header h;
    u8 extra;
    const bool ok = file_read(&h, sizeof h, file) == sizeof h && h.magic == kMagic && h.format == kFormat &&
                    h.count <= kBytes && file_read(into, h.count, file) == h.count && !file_read(&extra, 1, file) &&
                    checksum(into, h.count) == h.sum;
    file_close(file);
    if (!ok) return false;
    count = h.count;
    sequence = h.sequence;
    return true;
}

/// @brief Beginning of the active interval.
void start() {
    started = true;
    sdk_machine_tables();
    players = 0;
    for (u32 i = 0; i < sdk_player_count && players < kMost; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->global) continue;
        Stored& s = stored[players++];
        s.player = p;
        s.current = 0;
        s.count[0] = 0;
        s.sequence = 0;
        s.dirty = false;
        u32 count[2], sequence[2];
        const bool valid[2] = {read_file(p, 0, s.bytes[0], count[0], sequence[0]),
                               read_file(p, 1, s.bytes[1], count[1], sequence[1])};
        // The later of the valid files (sequence numbers compared as they wrap).
        if (valid[0] || valid[1]) {
            const u32 n = !valid[0] ? 1 : !valid[1] ? 0 : static_cast<i32>(sequence[1] - sequence[0]) > 0 ? 1 : 0;
            s.current = n;
            s.count[n] = count[n];
            s.sequence = sequence[n];
        }
        __asm__ volatile("" ::: "memory");
        s.generation = 1;
    }
}

/// @brief A copy of the track's player State no change overlapped, as PlayerProject.cpp's.
/// @param track Zero-based stock track index.
/// @param p Read-only player borrowed for this call.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Whether the copy state check succeeded.
bool copy_state(u32 track, const Player* p, void* object) {
    const volatile u32* count = &player_life(object)->writing;
    const u8* state = static_cast<const u8*>(player_state(object));
    for (u32 attempt = 0; attempt < kCopyTries; ++attempt) {
        const u32 before = *count;
        __asm__ volatile("" ::: "memory");
        if (before & 1) continue;
        __builtin_memcpy(snapshot, state, sizeof snapshot);
        __asm__ volatile("" ::: "memory");
        if (*count != before) continue;
        return player_object(track, p->vtable) == object;
    }
    return false;
}

/// @brief A change of one player's bytes on any track: they become the stored ones.
/// @param s Live stored used by device-wide player settings.
void notice(Stored& s) {
    for (u32 track = 0; track < kTracks; ++track) {
        void* object = player_object(track, s.player->vtable);
        if (!object || player_life(object)->global_seen != s.generation || !copy_state(track, s.player, object)) continue;
        const u32 n = s.player->global->save(snapshot, out, kBytes);
        if (n > kBytes) continue;  // does not fit: nothing kept
        const u32 now = s.count[s.current];
        if (n == now && same(out, s.bytes[s.current], n)) continue;
        const u32 next = 1 - s.current;
        __builtin_memcpy(s.bytes[next], out, n);
        s.count[next] = n;
        __asm__ volatile("" ::: "memory");
        s.current = next;
        s.generation = s.generation + 1 ? s.generation + 1 : 1;
        s.dirty = true;
        s.write_at = frame + kWriteFrames;
        return;  // one change a check: the other tracks take it first
    }
}

/// @brief Cursor used for the next transfer.
/// @param s Live stored used by device-wide player settings.
void write(Stored& s) {
    s.dirty = false;
    char path[5 + kIdBytes + 4];
    const u32 sequence = s.sequence + 1;
    if (!path_of(s.player, sequence & 1, path)) return;
    File* file = file_open(path, "wb");
    if (!file) return;
    const Header h = {kMagic, kFormat, sequence, s.count[s.current], checksum(s.bytes[s.current], s.count[s.current])};
    const bool ok = file_write(&h, sizeof h, file) == sizeof h &&
                    file_write(s.bytes[s.current], h.count, file) == h.count;
    file_close(file);
    if (ok) s.sequence = sequence;
    else s.dirty = true, s.write_at = frame + kWriteFrames;  // try again later
}
}}}

namespace pg = opxy::platform::player_global;
/// Local name for `__UINT32_TYPE__` in device-wide player settings.
using opxy::u32;

const opxy::u8* opxy::platform::player_global_bytes(u32 type, u32& count, u32& generation) {
    for (u32 i = 0; i < pg::players; ++i) {
        pg::Stored& s = pg::stored[i];
        if (s.player->type() != type) continue;
        generation = s.generation;
        __asm__ volatile("" ::: "memory");
        count = s.count[s.current];
        return s.bytes[s.current];
    }
    count = generation = 0;
    return nullptr;
}

/// @brief Perform pending device-wide player storage work from the GUI.
void sdk_player_global_frame() {
    ++pg::frame;
    if (!pg::started) pg::start();
    const bool check = pg::frame % pg::kCheckFrames == 0;
    for (u32 i = 0; i < pg::players; ++i) {
        pg::Stored& s = pg::stored[i];
        if (check) pg::notice(s);
        if (s.dirty && static_cast<opxy::i32>(pg::frame - s.write_at) >= 0) pg::write(s);
    }
}
