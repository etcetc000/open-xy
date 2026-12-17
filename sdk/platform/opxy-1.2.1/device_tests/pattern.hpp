// The pattern request (opxy-dev pattern): select a track's pattern in the current scene through stock's own
// setter, as stock does when it adds a pattern and selects it (8d587d58), or only read the selection.
#pragma once
#include "state.hpp"

namespace opxy { namespace extensions { namespace opxy_dev {
const u32 pattern_type = 0xd3;
// [track 0..15, pattern 0..: or 0xff to only read] -> [track][1 selected, 0 refused: no project, or the track
// has no such pattern][the selected pattern][the track's pattern count]
// The project (its pointer at 0x840a0524): track t's records start at +0xd7c + t * 0x53f44 with their count
// at +0x53f40; the current scene is the byte at +6, and its record of 33 bytes at +0x98 + scene * 33 holds each
// track's selected pattern (8d586014 reads it, 8d585c34 sets it).
const u32 project_tracks = 0xd7c, project_track_bytes = 0x53f44, track_pattern_count = 0x53f40;
const u32 project_scene = 6, project_scenes = 0x98, scene_bytes = 33;
const u8 read_only = 0xff;

inline u32 pattern_answer(const u8* request, u32 bytes, u8* out) {
    if (bytes != 2 || request[0] >= tracks) return 0;
    const u32 track = request[0], wanted = request[1];
    out[0] = static_cast<u8>(track);
    const u32 project = *stock.project;
    if (!project) {
        out[1] = out[2] = out[3] = 0;
        return 4;
    }
    const u8* base = stock.at(project);
    const u32 count = load(base + project_tracks + track * project_track_bytes + track_pattern_count);
    const bool selectable = wanted != read_only && wanted < count;
    if (selectable) stock.select_pattern(track, wanted);
    out[1] = selectable ? 1 : 0;
    out[2] = base[project_scenes + base[project_scene] * scene_bytes + track];
    out[3] = static_cast<u8>(count);
    return 4;
}
}}}
