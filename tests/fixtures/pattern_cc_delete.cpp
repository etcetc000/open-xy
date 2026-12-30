// Host test of the real pattern_cc delete path: the queue guards, record shift,
// count, freed record, scene remap, pending launch indices, and deleting the
// last pattern (cleared, or refused while a note is still held by stock).
#include "Stock.hpp"
#include "PatternCc.hpp"
#include "NoteContainer.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace opxy { namespace platform {
Address host_stock_address(Address address);
}}

namespace {
using namespace opxy;
using namespace opxy::platform;
namespace pc = opxy::platform::pattern_cc;
namespace notes = opxy::platform::notes;

const u32 kProjectBase = 0x20000000;
const u32 kProjectMem = 0x550000;
const u32 kAddressProject = 0x840a0524;
const u32 kAddressTicks = 0x86bd0080, kAddressPlaying = 0x860c9b39;
const u32 kAddressSelectedTrack = 0x840a0534;
const u32 kPatternsOffset = 0xd7c, kTrackBytes = 0x53f44, kPatternBytes = 0x53f4;
const u32 kSceneOffset = 0x98, kSceneBytes = 33, kSceneByte = 6;
const u32 kNotesOffset = 0x457c, kEditedFlag = 0x14;

u8 project_mem[kProjectMem];
u32 project_ptr = kProjectBase, project_loading = 0;
u32 ticks = 0, selected_track_value = 0;
i32 position_value = 0;
u8 playing[2] = {0, 0};
u32 pasted, dirty_calls, refresh_calls, publish_calls, mute_calls,
    scene_select_calls, scene_refresh_calls, scene_tracks_calls, scene_dirty_calls,
    automation_reset_calls, clear_undo_calls;
u32 song_mode_clear_calls, song_play_calls, song_tick_calls,
    song_play_controller, song_tick_controller, song_position,
    song_position_second, pattern_length_value = 16;
u8 song_started;
u8 last_paste[kSceneBytes];

void require_at(bool ok, int line) {
    if (!ok) { std::fprintf(stderr, "line %d\n", line); std::abort(); }
}
#define require(ok) require_at(ok, __LINE__)

u32 base(u32 track) { return kProjectBase + kPatternsOffset + track * kTrackBytes; }
u32 count_addr(u32 track) { return base(track) + pc::kPatterns * kPatternBytes; }
u32 record_addr(u32 track, u32 pattern) { return base(track) + pattern * kPatternBytes; }
u8* record(u32 track, u32 pattern) {
    return project_mem + (record_addr(track, pattern) - kProjectBase);
}
u32 scene_addr(u32 scene, u32 track) {
    return kProjectBase + kSceneOffset + scene * kSceneBytes + track;
}
u8* scene_slot(u32 scene, u32 track) {
    return project_mem + (scene_addr(scene, track) - kProjectBase);
}
void set_count(u32 track, u32 stored) {
    u32* p = reinterpret_cast<u32*>(project_mem + (count_addr(track) - kProjectBase));
    *p = stored;
}
u32 get_count(u32 track) {
    return *reinterpret_cast<u32*>(project_mem + (count_addr(track) - kProjectBase));
}
u32 marker(u32 track, u32 pattern) {
    return *reinterpret_cast<u32*>(record(track, pattern) + 0x100);
}
void set_marker(u32 track, u32 pattern, u32 value) {
    *reinterpret_cast<u32*>(record(track, pattern) + 0x100) = value;
}
notes::Container& notes_of(u32 track, u32 pattern) {
    return *reinterpret_cast<notes::Container*>(record(track, pattern) + kNotesOffset);
}
void init_notes(u32 track, u32 pattern, bool held) {
    notes::Container& c = notes_of(track, pattern);
    std::memset(&c, 0, sizeof c);
    c.head = c.tail = -1;
    c.count = 0;
    c.free = 0;
    for (u32 i = 0; i < notes::capacity; ++i) {
        c.slots[i].previous = -1;
        c.slots[i].next = static_cast<i16>(i + 1u < notes::capacity ? i + 1u : -1);
    }
    c.free = 1;
    c.head = c.tail = 0;
    c.count = 1;
    c.slots[0].previous = -1;
    c.slots[0].next = -1;
    c.slots[0].note.position = 0;
    c.slots[0].note.length = 16;
    c.slots[0].note.pitch = 60;
    c.slots[0].note.velocity = 100;
    c.slots[0].note.flags = held ? notes::held_flag : 0;
}
void reset_all() {
    std::memset(project_mem, 0, sizeof project_mem);
    project_ptr = kProjectBase;
    project_loading = 0;
    ticks = 0;
    selected_track_value = 0;
    position_value = 0;
    playing[0] = playing[1] = 0;
    pasted = dirty_calls = refresh_calls = publish_calls = mute_calls = 0;
    scene_select_calls = scene_refresh_calls = scene_tracks_calls = scene_dirty_calls = 0;
    automation_reset_calls = clear_undo_calls = 0;
    song_mode_clear_calls = song_play_calls = song_tick_calls = 0;
    song_play_controller = song_tick_controller = 0;
    song_position = song_position_second = 0;
    song_started = 0;
    pattern_length_value = 16;
    std::memset(last_paste, 0, sizeof last_paste);
}
void update() { pc::controller_update(0); }

u8* cfg_read_file = nullptr;
u32 cfg_read_pos = 0;
u8 cfg_written[40];
u32 cfg_written_count = 0;
void* stock_open(const char* path, const char* mode) {
    if (!path || std::strcmp(path, "user/launchpad.cfg") != 0) return nullptr;
    if (mode && mode[0] == 'r') {
        if (!cfg_read_file) return nullptr;
        cfg_read_pos = 0;
        return cfg_read_file;
    }
    if (mode && mode[0] == 'w') {
        cfg_written_count = 0;
        return cfg_written;
    }
    return nullptr;
}
u32 stock_read(void* dst, u32 size, u32 count, void* file) {
    if (!cfg_read_file || file != cfg_read_file || !size) return 0;
    u32 total = size * count;
    if (cfg_read_pos + total > sizeof cfg_written) total = sizeof cfg_written - cfg_read_pos;
    std::memcpy(dst, cfg_read_file + cfg_read_pos, total);
    cfg_read_pos += total;
    return total / size;
}
u32 stock_write(const void* src, u32 size, u32 count, void* file) {
    if (file != cfg_written || !size) return 0;
    u32 total = size * count;
    if (total > sizeof cfg_written) total = sizeof cfg_written;
    std::memcpy(cfg_written, src, total);
    cfg_written_count = total;
    return total / size;
}
int stock_close(void*) { return 0; }
void stock_dirty() { ++dirty_calls; }
void stock_refresh(u32) { ++refresh_calls; }
void stock_publish(u32, u32) { ++publish_calls; }
void stock_reset_automation(u32) { ++automation_reset_calls; }
void stock_clear_undo(u32) { ++clear_undo_calls; }
void stock_mute(u32, u32, u32) { ++mute_calls; }
u32 stock_pattern_length(u32) { return pattern_length_value; }
i32 stock_position(u32, u32) { return position_value; }
void stock_scene_select(u32, u32) { ++scene_select_calls; }
void stock_scene_refresh(u32, u32) { ++scene_refresh_calls; }
void stock_scene_tracks() { ++scene_tracks_calls; }
void stock_scene_dirty() { ++scene_dirty_calls; }
void stock_song_mode_clear() { ++song_mode_clear_calls; }
void stock_song_play(u32 controller) { ++song_play_calls; song_play_controller = controller; }
void stock_song_tick(u32 controller) { ++song_tick_calls; song_tick_controller = controller; }
void stock_paste(const void* value) {
    const u8* bytes = static_cast<const u8*>(value);
    std::memcpy(last_paste, bytes, kSceneBytes);
    ++pasted;
    const u32 scene = project_mem[kSceneByte];
    if (scene < 100) {
        u8* live = project_mem + kSceneOffset + scene * kSceneBytes;
        std::memcpy(live, bytes, kSceneBytes);
    }
}
}

opxy::platform::Address opxy::platform::host_stock_address(opxy::platform::Address address) {
    const u32 a = static_cast<u32>(address);
    if (a == kAddressProject) return reinterpret_cast<Address>(&project_ptr);
    if (a == kAddressProject + 4) return reinterpret_cast<Address>(&project_loading);
    if (a == kAddressTicks) return reinterpret_cast<Address>(&ticks);
    if (a == kAddressPlaying) return reinterpret_cast<Address>(&playing[0]);
    if (a == kAddressPlaying + 1) return reinterpret_cast<Address>(&playing[1]);
    if (a == kAddressSelectedTrack) return reinterpret_cast<Address>(&selected_track_value);
    if (a >= kProjectBase && a < kProjectBase + kProjectMem)
        return reinterpret_cast<Address>(project_mem + (a - kProjectBase));
    if (a == 0x8d585b90) return reinterpret_cast<Address>(&stock_paste);
    if (a == 0x8d585ee8) return reinterpret_cast<Address>(&stock_dirty);
    if (a == 0x8d587668) return reinterpret_cast<Address>(&stock_refresh);
    if (a == 0x8d597730) return reinterpret_cast<Address>(&stock_publish);
    if (a == 0x8d587a68) return reinterpret_cast<Address>(&stock_reset_automation);
    if (a == 0x8d591948) return reinterpret_cast<Address>(&stock_clear_undo);
    if (a == 0x8d5934fc) return reinterpret_cast<Address>(&stock_mute);
    if (a == 0x8d586800) return reinterpret_cast<Address>(&stock_pattern_length);
    if (a == 0x8d592a94) return reinterpret_cast<Address>(&stock_position);
    if (a == 0x8d5857ac) return reinterpret_cast<Address>(&stock_scene_select);
    if (a == 0x8d597ad0) return reinterpret_cast<Address>(&stock_scene_refresh);
    if (a == 0x8d55adf0) return reinterpret_cast<Address>(&stock_scene_tracks);
    if (a == 0x8d584284) return reinterpret_cast<Address>(&stock_scene_dirty);
    if (a == 0x8d5842a0) return reinterpret_cast<Address>(&stock_song_mode_clear);
    if (a == 0x8d597f7c) return reinterpret_cast<Address>(&stock_song_play);
    if (a == 0x8d597e10) return reinterpret_cast<Address>(&stock_song_tick);
    if (a == 0x860c9b40) return reinterpret_cast<Address>(&song_position);
    if (a == 0x860c9b44) return reinterpret_cast<Address>(&song_position_second);
    if (a == 0x860c9b48) return reinterpret_cast<Address>(&song_started);
    if (a == 0x8fed0348) return reinterpret_cast<Address>(&stock_open);
    if (a == 0x8fed05bc) return reinterpret_cast<Address>(&stock_read);
    if (a == 0x8fed0780) return reinterpret_cast<Address>(&stock_write);
    if (a == 0x8fed00ae) return reinterpret_cast<Address>(&stock_close);
    std::fprintf(stderr, "unknown stock address %08x\n", a);
    std::abort();
}

int main() {
    // A version 9 config with the legacy expanded Keys layout byte loads on the
    // keys page, and the next save writes version 12 with empty custom slots
    // and the default long (350 ms) long press time. The real PatternCc loader
    // runs here, before any other call loads settings.
    {
        u8 config[17] = {'O', 'X', 'L', 'P', 9, 1, pc::kQuant32, 0, pc::kScaleChromatic, 0,
                         pc::kSceneDescending, pc::kQuant32, 3, pc::kKeyModeExpanded,
                         0xff, 0x0f, 0};
        const u32 check = 1u ^ (static_cast<u32>(pc::kQuant32) * 17u) ^
                          (static_cast<u32>(pc::kQuant32) * 67u) ^ (3u * 71u) ^
                          (static_cast<u32>(pc::kKeyModeExpanded) * 73u) ^
                          (0xffu * 79u) ^ (0x0fu * 83u) ^ 0x5au;
        config[16] = static_cast<u8>(check);
        cfg_read_file = config;
        pc::ensure_settings();
        require(pc::new_pattern_length() == 3);
        require(pc::default_key_mode() == pc::kKeyModeKeysPage);
        require(pc::long_press() == pc::kLongPressLong);  // default 350 ms
        pc::set_scene_order(pc::kSceneAscending);
        require(cfg_written_count == 35);
        require(cfg_written[0] == 'O' && cfg_written[1] == 'X' &&
                cfg_written[2] == 'L' && cfg_written[3] == 'P' && cfg_written[4] == 13);
        require(cfg_written[12] == 3);
        require(cfg_written[13] == static_cast<u8>(pc::kKeyModeKeysPage));
        require(cfg_written[16] == 0);
        require(cfg_written[31] == static_cast<u8>(pc::kLongPressLong));
        require(cfg_written[32] == 0);  // Auto Capture Settings defaults off
        const u32 saved_mask = cfg_written[14] | ((cfg_written[15] & 0x0fu) << 8);
        const u32 saved_check = (cfg_written[5] ^ (cfg_written[6] * 17u) ^
                                (cfg_written[7] * 29u) ^ (cfg_written[8] * 43u) ^
                                (cfg_written[9] * 59u) ^ (cfg_written[10] * 61u) ^
                                (cfg_written[11] * 67u) ^ (cfg_written[12] * 71u) ^
                                (cfg_written[13] * 73u) ^ ((saved_mask & 0xffu) * 79u) ^
                                (((saved_mask >> 8) & 0x0fu) * 83u) ^
                                (cfg_written[32] * 103u) ^ 0x5au ^
                                (static_cast<u32>(pc::kLongPressLong) * 101u));
        require(cfg_written[33] == static_cast<u8>(saved_check));
        require(cfg_written[34] == 0);  // Track 11 starts in Keys mode
        // Saving a custom scale slot writes version 13 slot bits and mask.
        require(pc::custom_scale_slot(0) == 0 && pc::custom_scale_slot(6) == 0);
        require(pc::save_custom_scale_slot(0, 0x2ad));
        require(pc::custom_scale_slot(0) == 0x2ad && pc::custom_scale_slot(1) == 0);
        require(cfg_written_count == 35 && cfg_written[4] == 13);
        require(cfg_written[16] == 1);
        require(cfg_written[17] == 0xad && cfg_written[18] == 0x02);
        const u32 slot_check = 1u ^ (0xadu * 89u) ^ (2u * 97u);
        require(cfg_written[33] == static_cast<u8>(saved_check ^ slot_check));
        // Toggling Auto Capture Settings writes byte 32 and updates the check.
        pc::set_auto_capture(true);
        require(pc::auto_capture() && cfg_written[32] == 1 && cfg_written_count == 35);
        require(cfg_written[33] == static_cast<u8>(saved_check ^ slot_check ^ 103u));
        pc::set_auto_capture(false);
        require(!pc::auto_capture() && cfg_written[32] == 0);
        // Deleting a saved slot clears its valid bit and saves the config.
        require(pc::delete_custom_scale_slot(0));
        require(pc::custom_scale_slot(0) == 0 && !pc::delete_custom_scale_slot(0));
        require(cfg_written_count == 35 && cfg_written[16] == 0);
        // Changing the long press time saves the choice in byte 31.
        pc::set_long_press(pc::kLongPressShort);
        require(pc::long_press() == pc::kLongPressShort && cfg_written[31] == 0);
        // Track 11 mode saves in byte 34 and changes the config checksum.
        pc::set_track11_mode(pc::kTrack11ModeDrums);
        require(pc::track11_mode() == pc::kTrack11ModeDrums && cfg_written[34] == 1);
        require(cfg_written[33] == static_cast<u8>(saved_check ^ (static_cast<u32>(pc::kLongPressLong) * 101u) ^ 107u));
        pc::set_track11_mode(pc::kTrack11ModeKeys);
        cfg_read_file = nullptr;
        cfg_written_count = 0;
        pc::set_new_pattern_length(1);      // restore defaults for later cases
        pc::set_scene_order(pc::kSceneDescending);
        pc::set_long_press(pc::kLongPressLong);
    }

    // Deleting from the middle shifts later records down, clears the freed
    // record, drops the count, and remaps every scene slot for that track only.
    reset_all();
    set_count(0, 4);
    for (u32 i = 0; i < 4; ++i) set_marker(0, i, 0x100u + i);
    scene_slot(0, 0)[0] = 0;
    scene_slot(1, 0)[0] = 1;
    scene_slot(2, 0)[0] = 2;
    scene_slot(3, 0)[0] = 3;
    scene_slot(4, 0)[0] = 9;  // stale reference past the track's count
    scene_slot(0, 1)[0] = 2;  // another track is untouched
    pc::queue_delete(0, 1);
    pc::queue_delete(0, 1);  // duplicate before the controller update: ignored
    update();
    require(get_count(0) == 3);
    require(marker(0, 0) == 0x100 && marker(0, 1) == 0x102 && marker(0, 2) == 0x103);
    require(marker(0, 3) == 0);
    require(scene_slot(0, 0)[0] == 0);
    require(scene_slot(1, 0)[0] == 1);
    require(scene_slot(2, 0)[0] == 1);
    require(scene_slot(3, 0)[0] == 2);
    require(scene_slot(4, 0)[0] == 2);
    require(scene_slot(0, 1)[0] == 2);
    require(dirty_calls == 1 && refresh_calls == 1 && publish_calls == 1);

    // Deleting the last remaining pattern keeps one empty pattern and clears
    // its edited bit.
    reset_all();
    set_count(0, 1);
    init_notes(0, 0, false);
    record(0, 0)[kEditedFlag] = 0x08;
    pc::queue_delete(0, 0);
    update();
    require(get_count(0) == 1);
    require(notes_of(0, 0).count == 0);
    require((record(0, 0)[kEditedFlag] & 0x08) == 0);
    require(dirty_calls == 1);

    // A note still held by stock blocks clearing the last pattern; nothing
    // changes and no dirty mark is sent.
    reset_all();
    set_count(0, 1);
    init_notes(0, 0, true);
    record(0, 0)[kEditedFlag] = 0x08;
    pc::queue_delete(0, 0);
    update();
    require(get_count(0) == 1);
    require(notes_of(0, 0).count == 1);
    require((notes_of(0, 0).slots[0].note.flags & notes::held_flag) != 0);
    require((record(0, 0)[kEditedFlag] & 0x08) != 0);
    require(dirty_calls == 0);

    // A queued launch after the deleted pattern follows the shifted record.
    reset_all();
    set_count(0, 4);
    for (u32 i = 0; i < 4; ++i) set_marker(0, i, 0x200u + i);
    playing[0] = 1;
    pc::control_change(108, 3);  // track 1, pattern index 2
    update();
    require(pc::queued(0) == 3);
    pc::queue_delete(0, 0);
    update();
    require(get_count(0) == 3);
    require(pc::queued(0) == 2);  // index 2 became index 1
    require(pasted == 0);
    ticks = 12;
    update();
    require(pc::queued(0) == 0);
    require(pasted == 1 && last_paste[0] == 1);

    // Deleting the last pattern while it is queued clamps the launch to the
    // new last pattern.
    reset_all();
    set_count(0, 3);
    for (u32 i = 0; i < 3; ++i) set_marker(0, i, 0x300u + i);
    playing[0] = 1;
    pc::control_change(108, 3);  // pattern index 2 (last)
    update();
    require(pc::queued(0) == 3);
    pc::queue_delete(0, 2);
    update();
    require(get_count(0) == 2);
    require(pc::queued(0) == 2);  // clamped to index 1
    ticks = 12;
    update();
    require(pasted == 1 && last_paste[0] == 1);

    // Deleting the queued middle pattern keeps the same index, now pointing at
    // the next pattern.
    reset_all();
    set_count(0, 4);
    for (u32 i = 0; i < 4; ++i) set_marker(0, i, 0x400u + i);
    playing[0] = 1;
    pc::control_change(108, 3);  // index 2
    update();
    pc::queue_delete(0, 2);
    update();
    require(get_count(0) == 3);
    require(pc::queued(0) == 3);  // index stays 2, now old pattern 4
    ticks = 12;
    update();
    require(pasted == 1 && last_paste[0] == 2);

    // Changing a pattern length keeps stock's sequencer edit page inside the
    // new loop: when the pattern is not playing an out-of-range page clamps to
    // the last bar, and while it plays the page follows the bar playing now.
    {
        const u32 edited = 0x14, locks_offset = 0x258, lock_step = 0x54,
                  masks_offset = 0x2c58, mask_step = 8;
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 64;  // 4 bars
        record(0, 0)[edited] = 0x08 | 3;  // edited bit + page 4
        pc::queue_length(0, 0, 2);
        update();
        require(record(0, 0)[0] == 32);
        require(record(0, 0)[edited] == 1);  // clamped to the last bar, edited cleared
        require(dirty_calls == 1 && refresh_calls == 1 && publish_calls == 1);
        // Playing pattern: position in bar 6 modulo the 2-bar loop is bar 2.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 64;
        record(0, 0)[edited] = 0x08 | 3;
        playing[0] = 1;
        position_value = 5 * 7680 + 100;
        pc::queue_length(0, 0, 2);
        update();
        require(record(0, 0)[0] == 32);
        require(record(0, 0)[edited] == 1);  // 5 % 2 = 1 (bar 2)
        position_value = 4 * 7680 + 100;
        pc::queue_length(0, 0, 3);  // 4 % 3 = 1 (bar 2)
        update();
        require(record(0, 0)[0] == 48);
        require(record(0, 0)[edited] == 1);
        position_value = 5 * 7680;
        pc::queue_length(0, 0, 1);  // always page 0
        update();
        require(record(0, 0)[0] == 16);
        require(record(0, 0)[edited] == 0);
        // A playing non-current pattern clamps; the current pattern follows.
        reset_all();
        set_count(0, 2);
        scene_slot(0, 0)[0] = 1;
        record(0, 0)[0] = 64;
        record(0, 0)[edited] = 0x08 | 3;
        record(0, 0 + 1)[0] = 64;
        record(0, 1)[edited] = 0x08 | 3;
        playing[0] = 1;
        position_value = 2 * 7680 + 10;
        pc::queue_length(0, 0, 2);
        update();
        require(record(0, 0)[edited] == 1);  // not current: last bar
        pc::queue_length(0, 1, 2);
        update();
        require(record(0, 1)[edited] == 0);  // 2 % 2 = 0
        // An in-range page is kept; invalid lengths are refused.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 32;
        record(0, 0)[edited] = 0x08 | 1;
        pc::queue_length(0, 0, 3);
        update();
        require(record(0, 0)[0] == 48);
        require(record(0, 0)[edited] == 1);
        dirty_calls = refresh_calls = publish_calls = 0;
        pc::queue_length(0, 0, 9);
        pc::queue_length(0, 0, 0);
        update();
        require(record(0, 0)[0] == 48 && dirty_calls == 0 && refresh_calls == 0);
        // The periodic repair fixes stale pages from any source, following the
        // playing bar on a current pattern and clamping other patterns.
        reset_all();
        set_count(0, 1);
        set_count(1, 1);
        record(0, 0)[0] = 32;
        record(0, 0)[edited] = 0x08 | 5;
        record(1, 0)[0] = 16;
        record(1, 0)[edited] = 0x08 | 3;
        pc::repair_edit_pages();
        require(record(0, 0)[edited] == (0x08 | 1));
        require(record(1, 0)[edited] == 0x08);
        require(refresh_calls == 2);
        refresh_calls = 0;
        pc::repair_edit_pages();  // already valid: no refresh
        require(refresh_calls == 0);
        // While playing, a current pattern's stale page follows the bar now.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 48;  // 3 bars
        record(0, 0)[edited] = 0x08 | 6;
        playing[0] = 1;
        position_value = 4 * 7680 + 5;  // 4 % 3 = 1
        pc::repair_edit_pages();
        require(record(0, 0)[edited] == (0x08 | 1));
        require(refresh_calls == 1);
        // Not playing: a stale page on the current pattern clamps to the last
        // bar regardless of the stored position.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 48;
        record(0, 0)[edited] = 0x08 | 6;
        position_value = 4 * 7680 + 5;
        pc::repair_edit_pages();
        require(record(0, 0)[edited] == (0x08 | 2));

        // Double clones bars 1..N into bars N+1..2N and replaces any notes
        // already there; step locks and masks are cloned step by step.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 32;  // 2 bars -> 4
        record(0, 0)[edited] = 0x08 | 1;
        {
            notes::Container& c = notes_of(0, 0);
            std::memset(&c, 0, sizeof c);
            c.slots[0].previous = -1;
            c.slots[0].next = 1;
            c.slots[0].note = notes::Note{0, 240, 60, 100, 0, 0};
            c.slots[1].previous = 0;
            c.slots[1].next = 2;
            c.slots[1].note = notes::Note{480, 240, 64, 90, 0, 0};
            c.slots[2].previous = 1;
            c.slots[2].next = -1;
            c.slots[2].note = notes::Note{15360 + 10, 480, 70, 80, 0, 0};
            for (u32 i = 3; i < notes::capacity; ++i) {
                c.slots[i].previous = -1;
                c.slots[i].next = static_cast<i16>(i + 1 < notes::capacity ? i + 1 : -1);
            }
            c.free = 3;
            c.head = 0;
            c.tail = 2;
            c.count = 3;
        }
        for (u32 i = 0; i < 32; ++i)
            record(0, 0)[locks_offset + i * lock_step] = static_cast<u8>(0x40 + i);
        for (u32 i = 0; i < 32 * mask_step; ++i)
            record(0, 0)[masks_offset + i] = static_cast<u8>(i * 3 + 1);
        pc::queue_double(0, 0);
        update();
        require(record(0, 0)[0] == 64);
        require((record(0, 0)[edited] & 0x08) == 0);
        {
            notes::Container& c = notes_of(0, 0);
            bool used[notes::capacity];
            require(notes::valid(c, used));
            require(c.count == 4);
            u32 positions[4] = {}, pitches[4] = {}, found = 0;
            for (u32 i = 0; i < notes::capacity; ++i) {
                if (!used[i]) continue;
                positions[found] = static_cast<u32>(c.slots[i].note.position);
                pitches[found] = c.slots[i].note.pitch;
                ++found;
            }
            require(found == 4);
            require(positions[0] == 0 && pitches[0] == 60);
            require(positions[1] == 480 && pitches[1] == 64);
            require(positions[2] == 15360 && pitches[2] == 60);
            require(positions[3] == 15840 && pitches[3] == 64);
            for (u32 i = 0; i < 4; ++i) require(pitches[i] != 70);
        }
        for (u32 i = 0; i < 32; ++i)
            require(record(0, 0)[locks_offset + (32 + i) * lock_step] == static_cast<u8>(0x40 + i));
        for (u32 i = 0; i < 32 * mask_step; ++i)
            require(record(0, 0)[masks_offset + 32 * mask_step + i] == static_cast<u8>(i * 3 + 1));
        require(automation_reset_calls == 1 && clear_undo_calls == 1);
        require(dirty_calls == 1 && refresh_calls == 1 && publish_calls == 1);
        // Doubling while playing follows the bar actually playing now even
        // when the old valid edit page is below the new length, and recomputes
        // the cached mask union after replacing the upper-half masks.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 32;  // 2 bars -> 4
        record(0, 0)[edited] = 0x08 | 1;  // valid page 2 before and after
        playing[0] = 1;
        position_value = 3 * 7680 + 100;  // bar 4 now -> index 3 modulo 4
        init_notes(0, 0, false);
        const u32 union_offset = 0x3058;
        for (u32 i = 0; i < 8; ++i) {
            record(0, 0)[union_offset + i] = 0xaa;
            for (u32 step = 0; step < 128; ++step)
                record(0, 0)[masks_offset + step * mask_step + i] = 0;
        }
        record(0, 0)[masks_offset + 0] = 0x05;
        record(0, 0)[masks_offset + 5 * mask_step + 1] = 0x80;
        pc::queue_double(0, 0);
        update();
        require(record(0, 0)[0] == 64);
        require((record(0, 0)[edited] & 0x07) == 3);
        require((record(0, 0)[edited] & 0x08) == 0);
        for (u32 i = 0; i < 8; ++i) {
            const u8 expected = i == 0 ? 0x05 : i == 1 ? 0x80 : 0;
            require(record(0, 0)[union_offset + i] == expected);
        }
        // Hidden notes after the doubled loop stay in chronological order after
        // the inserted clones, even when their slots come first in the table.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 32;  // 2 bars -> 4; span = 15360, 2*span = 30720
        {
            notes::Container& c = notes_of(0, 0);
            std::memset(&c, 0, sizeof c);
            c.slots[0].previous = 3;
            c.slots[0].next = 1;
            c.slots[0].note = notes::Note{30820, 240, 70, 90, 0, 0};
            c.slots[1].previous = 0;
            c.slots[1].next = -1;
            c.slots[1].note = notes::Note{31320, 240, 72, 90, 0, 0};
            c.slots[2].previous = -1;
            c.slots[2].next = 3;
            c.slots[2].note = notes::Note{0, 240, 60, 100, 0, 0};
            c.slots[3].previous = 2;
            c.slots[3].next = 0;
            c.slots[3].note = notes::Note{480, 240, 64, 100, 0, 0};
            for (u32 i = 4; i < notes::capacity; ++i) {
                c.slots[i].previous = -1;
                c.slots[i].next = static_cast<i16>(i + 1u < notes::capacity ? i + 1u : -1);
            }
            c.free = 4;
            c.head = 2;
            c.tail = 1;
            c.count = 4;
        }
        pc::queue_double(0, 0);
        update();
        require(record(0, 0)[0] == 64);
        {
            notes::Container& c = notes_of(0, 0);
            bool used2[notes::capacity];
            require(notes::valid(c, used2));
            require(c.count == 6);
            const i32 expected_pos[6] = {0, 480, 15360, 15840, 30820, 31320};
            const u8 expected_pitch[6] = {60, 64, 60, 64, 70, 72};
            u32 found = 0;
            for (i32 at = c.head; at != -1; at = c.slots[at].next) {
                require(found < 6);
                require(c.slots[at].note.position == expected_pos[found]);
                require(c.slots[at].note.pitch == expected_pitch[found]);
                ++found;
            }
            require(found == 6);
        }
        // A 4-bar loop doubles to 8 bars; 8 bars, empty, malformed and missing
        // patterns are refused without changes.
        reset_all();
        set_count(0, 1);
        init_notes(0, 0, false);
        record(0, 0)[0] = 64;
        pc::queue_double(0, 0);
        update();
        require(record(0, 0)[0] == 128);
        require(notes_of(0, 0).count == 2);
        // 8 bars already at the maximum: refused.
        reset_all();
        set_count(0, 1);
        init_notes(0, 0, false);
        record(0, 0)[0] = 128;
        pc::queue_double(0, 0);
        update();
        require(record(0, 0)[0] == 128 && notes_of(0, 0).count == 1);
        require(dirty_calls == 0 && refresh_calls == 0 && publish_calls == 0);
        // 5 bars cannot double; a record with 20 steps is malformed.
        reset_all();
        set_count(0, 2);
        init_notes(0, 0, false);
        record(0, 0)[0] = 80;
        init_notes(0, 1, false);
        record(0, 1)[0] = 20;
        pc::queue_double(0, 0);
        pc::queue_double(0, 1);
        pc::queue_double(0, 2);  // missing pattern
        update();
        require(record(0, 0)[0] == 80 && record(0, 1)[0] == 20);
        require(dirty_calls == 0);
        // A full list of 120 notes in the lower half cannot double.
        reset_all();
        set_count(0, 1);
        record(0, 0)[0] = 16;
        {
            notes::Container& c = notes_of(0, 0);
            std::memset(&c, 0, sizeof c);
            for (u32 i = 0; i < notes::capacity; ++i) {
                c.slots[i].previous = static_cast<i16>(i == 0 ? -1 : i - 1);
                c.slots[i].next = static_cast<i16>(i + 1 < notes::capacity ? i + 1 : -1);
                c.slots[i].note = notes::Note{static_cast<i32>(i * 4), 4, 60, 100, 0, 0};
            }
            c.free = -1;
            c.head = 0;
            c.tail = static_cast<i16>(notes::capacity - 1);
            c.count = static_cast<i16>(notes::capacity);
        }
        pc::queue_double(0, 0);
        update();
        require(record(0, 0)[0] == 16 && notes_of(0, 0).count == 120);
        require(dirty_calls == 0 && automation_reset_calls == 0);
    }

    // Remaining ticks for timed transitions: the real pattern position and
    // loop length give the ticks left in the playing pattern.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 32;  // 2 bars = 32 steps = 15360 pattern ticks
    scene_slot(0, 0)[0] = 0;
    playing[0] = 1;
    position_value = 0;
    require(pc::pattern_remaining_ticks(0) == 15360);
    position_value = 1;
    require(pc::pattern_remaining_ticks(0) == 15359);
    position_value = 4799;
    require(pc::pattern_remaining_ticks(0) == 10561);
    position_value = 15359;
    require(pc::pattern_remaining_ticks(0) == 1);
    position_value = 15360;  // at the loop boundary: one full loop left
    require(pc::pattern_remaining_ticks(0) == 15360);
    position_value = 16000;  // position keeps counting: 16000 % 15360 = 640
    require(pc::pattern_remaining_ticks(0) == 14720);
    position_value = -100;   // negative clamps to zero
    require(pc::pattern_remaining_ticks(0) == 15360);
    playing[0] = 0;
    require(pc::pattern_remaining_ticks(0) == 0);
    playing[0] = 1;
    require(pc::pattern_remaining_ticks(16) == 0);  // invalid track
    scene_slot(0, 0)[0] = 1;  // invalid current pattern
    require(pc::pattern_remaining_ticks(0) == 0);
    scene_slot(0, 0)[0] = 0;
    record(0, 0)[0] = 0;  // unset length
    require(pc::pattern_remaining_ticks(0) == 0);
    record(0, 0)[0] = 129;  // over 8 bars
    require(pc::pattern_remaining_ticks(0) == 0);

    // Playing step inside the active bar: (position / 480) % 16, or 0xffffffff
    // when the transport is stopped or the pattern is invalid.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 32;  // two bars
    scene_slot(0, 0)[0] = 0;
    playing[0] = 0;
    playing[1] = 0;
    require(pc::pattern_playing_step(0) == 0xffffffffu);
    playing[0] = 1;
    position_value = 0;
    require(pc::pattern_playing_step(0) == 0);
    position_value = 479;
    require(pc::pattern_playing_step(0) == 0);
    position_value = 480;
    require(pc::pattern_playing_step(0) == 1);
    position_value = 480 * 15 + 7;
    require(pc::pattern_playing_step(0) == 15);
    position_value = 480 * 16;  // bar 2 starts again at step 0
    require(pc::pattern_playing_step(0) == 0);
    position_value = 480 * 22 + 100;
    require(pc::pattern_playing_step(0) == 6);
    position_value = -5;  // negative clamps to step 0
    require(pc::pattern_playing_step(0) == 0);
    playing[0] = 0;
    playing[1] = 1;  // either stock play byte means playing
    position_value = 480 * 3;
    require(pc::pattern_playing_step(0) == 3);
    require(pc::pattern_playing_step(16) == 0xffffffffu);
    scene_slot(0, 0)[0] = 1;  // invalid current pattern
    require(pc::pattern_playing_step(0) == 0xffffffffu);
    scene_slot(0, 0)[0] = 0;
    record(0, 0)[0] = 0;  // unset length
    require(pc::pattern_playing_step(0) == 0xffffffffu);

    // Song slot cue follows the scene launch quantization: immediate when
    // stopped or quant is off, a timed grid line while playing, and the end of
    // the playing pattern for pattern end. The song record comes from the
    // project's selected song and the selected track gives the pattern end.
    u8* const song = project_mem + 0x5401bc;
    auto setup_song = [&]() {
        std::memset(song, 0, 0x68);
        song[0] = 3;
        song[1] = 5;
        song[2] = 7;
        *reinterpret_cast<u32*>(project_mem + 0x5401bc + 0x60) = 3;
        project_mem[7] = 0;  // song 0 selected
    };
    // Stopped: the cue starts at once through the stock play entry.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 16;
    scene_slot(0, 0)[0] = 0;
    setup_song();
    pc::set_scene_quantization(pc::kQuantBar);
    pc::queue_song(2);
    require(pc::queued_song() == 0);  // not drained yet
    update();
    require(pc::queued_song() == 0 && song_mode_clear_calls == 1 &&
            song_play_calls == 1 && song_tick_calls == 0);
    require(song_play_controller == 0 && song_position == 2 &&
            song_position_second == 2 && song_started == 1);
    require(scene_tracks_calls == 1);  // song redraw
    // Playing with 1/32 quantization: wait for the next 12-tick grid line.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 16;
    scene_slot(0, 0)[0] = 0;
    setup_song();
    playing[0] = 1;
    ticks = 0;
    pc::set_scene_quantization(pc::kQuant32);
    pc::queue_song(1);
    update();
    require(pc::queued_song() == 2 && song_play_calls == 0 &&
            song_tick_calls == 0 && song_mode_clear_calls == 0);
    ticks = 11;
    update();
    require(pc::queued_song() == 2 && song_tick_calls == 0);
    ticks = 12;
    update();
    require(pc::queued_song() == 0 && song_mode_clear_calls == 1 &&
            song_play_calls == 0 && song_tick_calls == 1 &&
            song_tick_controller == 0);
    require(song_position == 1 && song_position_second == 1 &&
            song_started == 1 && scene_tracks_calls == 1);
    // A later tap replaces the pending cue; the grid line is measured from
    // the current transport tick at the new tap.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 16;
    scene_slot(0, 0)[0] = 0;
    setup_song();
    playing[0] = 1;
    ticks = 0;
    pc::set_scene_quantization(pc::kQuant32);
    pc::queue_song(0);
    update();
    require(pc::queued_song() == 1);
    ticks = 4;
    pc::queue_song(2);  // next grid line is 12, not 24
    update();
    require(pc::queued_song() == 3 && song_tick_calls == 0 &&
            song_mode_clear_calls == 0);
    ticks = 12;
    update();
    require(pc::queued_song() == 0 && song_tick_calls == 1 &&
            song_position == 2 && song_position_second == 2);
    // Playing with pattern end: wait for the selected track's pattern wrap.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 16;
    scene_slot(0, 0)[0] = 0;
    setup_song();
    playing[0] = 1;
    position_value = 10;
    ticks = 4;
    pc::set_scene_quantization(pc::kQuantPatternEnd);
    pc::queue_song(0);
    update();  // arms with position 10
    require(pc::queued_song() == 1 && song_tick_calls == 0 &&
            song_mode_clear_calls == 0);
    position_value = 15;
    update();  // forward: still waiting
    require(pc::queued_song() == 1 && song_tick_calls == 0);
    position_value = 5;  // pattern wrapped
    update();
    require(pc::queued_song() == 0 && song_tick_calls == 1 &&
            song_mode_clear_calls == 1 && song_position == 0 &&
            song_position_second == 0 && song_started == 1);
    // Pattern end with no pattern length starts at once on the first update.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 16;
    scene_slot(0, 0)[0] = 0;
    setup_song();
    playing[0] = 1;
    pattern_length_value = 0;
    pc::set_scene_quantization(pc::kQuantPatternEnd);
    pc::queue_song(1);
    update();
    require(pc::queued_song() == 0 && song_tick_calls == 1 &&
            song_position == 1);
    // Quantization off starts immediately even while playing.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 16;
    scene_slot(0, 0)[0] = 0;
    setup_song();
    playing[0] = 1;
    ticks = 7;
    pc::set_scene_quantization(pc::kQuantOff);
    pc::queue_song(1);
    update();
    require(pc::queued_song() == 0 && song_tick_calls == 1 &&
            song_play_calls == 0 && song_position == 1);
    // A slot past the selected song's length is ignored (the pending cue
    // clears without touching playback), and slots at or above 96 never queue.
    reset_all();
    set_count(0, 1);
    record(0, 0)[0] = 16;
    scene_slot(0, 0)[0] = 0;
    setup_song();
    *reinterpret_cast<u32*>(project_mem + 0x5401bc + 0x60) = 2;
    playing[0] = 1;
    pc::set_scene_quantization(pc::kQuantOff);
    pc::queue_song(5);
    update();
    require(pc::queued_song() == 0 && song_mode_clear_calls == 0 &&
            song_play_calls == 0 && song_tick_calls == 0 &&
            song_position == 0 && song_started == 0);
    pc::queue_song(96);
    update();
    require(song_mode_clear_calls == 0 && song_play_calls == 0 &&
            song_tick_calls == 0);

    std::puts("ok");
    return 0;
}
