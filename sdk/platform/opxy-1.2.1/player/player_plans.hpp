// Bounded edits to the records consumed by the stock player scheduler.
#pragma once
#include "player_activity.hpp"
namespace opxy { namespace platform {
inline bool valid_player_plan(const player::Plan& plan) {
    if (plan.count > player::max_tones) return false;
    for (u32 i = 0; i < plan.count; ++i)
        if (plan.tones[i].pitch > 127 || plan.tones[i].velocity > 127) return false;
    return true;
}
// Track mute (players.cpp player_mute_gate): a tone due while the track is muted is parked
// at this delay instead of sounding. Stock's step counts it down one a step, which would take
// weeks to reach zero, and stock's release ends only tones at or below zero, so a parked tone
// is never started and never ended: the note is dropped, as stock's arpeggiator drops its
// notes on a muted track. Its record, and the root it keeps, stay.
const i32 kPlayerParked = 0x7fffffff;
// Whether a tone is parked: stock counts a parked delay down every step, and a plan's delays
// are at most 0xffff, so any delay past 2^30 is one.
inline bool player_parked(i32 delay) { return delay > 0x40000000; }
// Parks every tone of the records that stock's next step would start (delay 0: the step
// starts a tone whose delay it finds at zero, then counts it down). Tones already sounding
// (negative) or still queued (positive) are left: the first end at their own release, the
// second are parked in turn if they come due while the track stays muted.
inline void player_park_due(PlayerChord* records, u32 held) {
    if (held > kPlayerChords) held = kPlayerChords;
    for (u32 i = 0; i < held; ++i) {
        const u32 count = records[i].count < player::max_tones ? records[i].count : player::max_tones;
        for (u32 j = 0; j < count; ++j)
            if (records[i].tones[j].delay == 0) records[i].tones[j].delay = kPlayerParked;
    }
}
// The track mute's whole decision on a stock player object, which players.cpp's
// player_mute_gate runs with stock's getter of the track's flags in the current scene
// (8d584474) and host tests with their own: the object's track (its word at +4, as stock's
// factory stores it), muted when its flags are exactly 2 (stock's own test after that getter),
// then the object's records (from +0x10c, their count at +0x34c, players.cpp kRecords and kHeld).
const u32 kPlayerTrackAt = 4, kPlayerRecordsAt = 0x10c, kPlayerHeldAt = 0x34c, kPlayerTracks = 8;
const u32 kTrackMuted = 2;
inline bool player_track_muted(u32 scene_flags) { return scene_flags == kTrackMuted; }
template <class SceneFlags> void player_mute_gate_at(void* object, SceneFlags scene_flags) {
    char* at = static_cast<char*>(object);
    const u32 track = *reinterpret_cast<const volatile u32*>(at + kPlayerTrackAt);
    if (track >= kPlayerTracks || !player_track_muted(scene_flags(track))) return;
    player_park_due(reinterpret_cast<PlayerChord*>(at + kPlayerRecordsAt),
                    *reinterpret_cast<const volatile u32*>(at + kPlayerHeldAt));
}
inline void player_append(PlayerChord& record, const player::Plan& plan) {
    u32 count = record.count;
    for (u32 i = 0; i < plan.count && count < player::max_tones; ++i) {
        bool exists = false;
        for (u32 j = 0; j < count; ++j) {
            if (record.tones[j].pitch != plan.tones[i].pitch) continue;
            exists = true;
            // A pitch parked by a mute never sounded: an Add asks for it again.
            if (player_parked(record.tones[j].delay)) {
                record.tones[j].delay = plan.tones[i].delay;
                record.tones[j].velocity = plan.tones[i].velocity;
            }
        }
        if (exists) continue;
        PlayerTone& tone = record.tones[count++];
        tone.delay = plan.tones[i].delay;
        tone.pitch = plan.tones[i].pitch;
        tone.velocity = plan.tones[i].velocity;
        tone.unused[0] = tone.unused[1] = 0;
    }
    record.count = count;
}
// Release is the stock note-off boundary. Reuse cleared records immediately,
// including when all eight slots were occupied before a chord replacement.
template<class Release> void player_store(PlayerChord* records, volatile u32& held,
        u32 root, const player::Plan& plan, bool existing_only, bool add, Release release) {
    if (root > 127 || held > kPlayerChords || !valid_player_plan(plan)) return;
    u32 at = kPlayerChords, empty = kPlayerChords;
    for (u32 i = 0; i < held; ++i) {
        if (records[i].count > player::max_tones) return;
        if (records[i].count && records[i].root == root) at = i;
        if (!records[i].count) empty = i;
    }
    if (existing_only && at == kPlayerChords) return;
    if (at != kPlayerChords && !add) release(root);
    if (!plan.count) return;
    if (at == kPlayerChords) {
        at = empty != kPlayerChords ? empty : held;
        if (at >= kPlayerChords) return;
        records[at].count = 0;
    }
    records[at].root = root;
    player_append(records[at], plan);
    if (at == held) held = held + 1;
}
}}
