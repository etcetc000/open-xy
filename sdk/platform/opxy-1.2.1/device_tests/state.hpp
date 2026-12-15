// The state request (opxy-dev state): what the running OS shows and plays, read where stock's own UI reads
// it, and stock's own patch dump. Each answer starts with the request's first two bytes.
#pragma once
#include "screen.hpp"
#include "stock.hpp"

namespace opxy { namespace extensions { namespace opxy_dev {
const u32 state_type = 0xd2;
// [0, 0] -> [selected track][screen][instrument page][aux page][Shift held][voices playing][voice limit]
//           [project name length][project name][transport: 0 not seen yet, 1 stopped, 2 playing]
//           [the selected track's pattern, an opaque token (u32): it changes when another pattern is selected]
const u32 summary_part = 0;
// The SDK's context event (each controller update): playing, and the selected track's pattern.
struct Transport { bool seen, playing; u32 pattern; };
extern Transport transport;
// [1, track 0..15] -> [kind: 0 engine, 1 effect][id][name length][name][player type][name length][name]
//                     [8 parameter values, i32 each]
const u32 track_part = 1;
// [2, first: u16] -> [rows: u16][highlighted: u16][first: u16][names from first, each [length][name], as many
//                    as fit]; rows 0 when no list is open
const u32 list_part = 2;
// [3, track 0..15] -> [1]: stock sends the track's patch as JSON in SysEx 0x72, as its own SysEx 0x71 does when
// /yaffs2/op1.dev turned on the developer flag
const u32 patch_part = 3;
const u32 tracks = 16, send_tracks = 14, values = 8, most_name = 15, most_project = 63;

namespace state {
inline u32 text(u8* out, const char* name, u32 most) {
    u32 n = 0;
    while (name && n < most && name[n]) { out[1 + n] = static_cast<u8>(name[n]); ++n; }
    out[0] = static_cast<u8>(n);
    return 1 + n;
}

inline u32 summary(u8* out) {
    const u32 voices = *stock.voices;
    out[0] = *stock.selected_track;
    out[1] = static_cast<u8>(*stock.screen);
    out[2] = static_cast<u8>(*stock.instrument_page);
    out[3] = static_cast<u8>(*stock.aux_page);
    out[4] = *stock.shift ? 1 : 0;
    out[5] = voices & 0x1f;
    out[6] = voices >> 5 & 0x1f;
    char name[most_project];
    const u32 n = stock.project_name(name, most_project);
    out[7] = static_cast<u8>(n);
    for (u32 i = 0; i < n; ++i) out[8 + i] = static_cast<u8>(name[i]);
    out[8 + n] = !transport.seen ? 0 : transport.playing ? 2 : 1;
    put(out + 9 + n, transport.pattern, 4);
    return 13 + n;
}

inline u32 track(u32 index, u8* out) {
    if (index >= tracks) return 0;
    const u8* object = stock.track(index);
    if (!object) return 0;
    const u32 id = load(object + track_engine);
    const bool effect = index >= send_tracks;
    const char* name = effect ? (stock.effect_valid(id) ? stock.effect_name(id) : nullptr)
                              : (stock.engine_valid(id) ? stock.engine_name(id) : nullptr);
    u32 at = 0;
    out[at++] = effect ? 1 : 0;
    out[at++] = static_cast<u8>(id);
    at += text(out + at, name, most_name);
    const u32 type = stock.player_type(index);
    out[at++] = static_cast<u8>(type);
    at += text(out + at, stock.player_name(type), most_name);
    for (u32 i = 0; i < values; ++i, at += 4) put(out + at, load(object + track_values + 4 * i), 4);
    return at;
}

inline u32 list(u32 first, u8* out) {
    u32 count = 0, highlighted = 0;
    const u8* rows = nullptr;
    const u32 catalog = *stock.screen == list_screen ? load(stock.browser + browser_catalog) : 0;
    if (catalog) {
        const u32 begin = load(stock.at(catalog) + 4), end = load(stock.at(catalog) + 8);
        rows = stock.at(begin);
        count = begin && end > begin ? (end - begin) / row_bytes : 0;
        const i32 step = static_cast<i32>(load(stock.browser + browser_step));
        const i32 position = static_cast<i32>(load(stock.browser + browser_position));
        highlighted = step > 0 && position >= 0 ? static_cast<u32>(position / step) : 0;
    }
    put(out, count, 2);
    put(out + 2, highlighted < count ? highlighted : 0, 2);
    put(out + 4, first, 2);
    u32 at = 6;
    for (u32 i = first; i < count; ++i) {
        const StockString& name = *reinterpret_cast<const StockString*>(rows + i * row_bytes);
        const u32 n = name.length < most_name ? name.length : most_name;
        if (2 + at + 1 + n > host_reply_bytes) break;
        at += text(out + at, characters(name), n);
    }
    return at;
}
}

// The answer to a state request, written to out (host_reply_bytes); returns its length, or 0 for a malformed one.
inline u32 state_answer(const u8* request, u32 bytes, u8* out) {
    if (bytes < 2 || !*stock.project) return 0;
    out[0] = request[0];
    out[1] = request[1];
    u32 n = 0;
    if (request[0] == summary_part && bytes == 2) n = state::summary(out + 2);
    else if (request[0] == track_part && bytes == 2) n = state::track(request[1], out + 2);
    else if (request[0] == list_part && bytes == 3) n = state::list(request[1] | request[2] << 8, out + 2);
    else if (request[0] == patch_part && bytes == 2 && request[1] < tracks) {
        stock.patch(request[1]);
        out[2] = 1;
        n = 1;
    }
    return n ? 2 + n : 0;
}
}}}
