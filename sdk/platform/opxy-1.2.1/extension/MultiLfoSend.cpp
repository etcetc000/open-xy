// The GUI role's stock boundary of the four LFOs (MultiLfo.hpp).
// - B3 global-parameter publication 8d4dc84c(id, value), as the master
//   processor sends its snapshots; the audio role's receiver (MultiLfoControl.cpp)
//   takes the LFOs' virtual IDs before stock's setter.
// - Stock's own LFO storage on the track's current pattern (8d587708(track)):
//   type +0x20 (8d587920), on +0x24 (8d5879c0), stored words +0x3864 (8d5ac910).
// - Loading it as stock's LFO type list does (8c0b242c: 8d4e1f88, then
//   8d5accf8): the stored words (8d587a20), type (8d5878e8) and on (8d587984),
//   the type and on to the audio role (8d4dc794), then the stored words copied
//   to the live words and the track marked for publication (8d5accf8). The
//   page draws from that storage every frame: M4 and the type list call nothing
//   else to redraw it. The encoder's word setter (8d5acf28) is not used: while
//   recording it would record a step lock.
// All three message kinds share stock's one GUI-to-audio queue (11a00ec0 on
// 0x841460b4), in order.
#include "MultiLfo.hpp"
#include "Stock.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {
namespace {
/// Stock GUI parameter table for the selected pattern.
OPXY_STOCK_AT(kGuiWords, 86bd027c);
} // namespace
// Match the pattern selection used by the stock controls. A track override
// takes precedence over the scene. The old project stays open during load.
bool patternView(PatternView& out)
{
    const u32 project = word(OPXY_STOCK(840a0524));
    if (!project || word(OPXY_STOCK(840a0528))) {
        return false;
    }
    out.project = reinterpret_cast<const void*>(static_cast<Address>(project));
    const u32 scene = byte(project + 6);
    if (scene >= 100) {
        return false;
    }
    const u32 mask = byte(project + 12) | (byte(project + 13) << 8);
    for (u32 t = 0; t < tracks; ++t) {
        const u32 n = word(project + 0x54cbc + t * 0x53f44);
        const u32 selected = byte(project + 0x98 + scene * 33 + t);
        const u32 i = mask & (1u << t) ? byte(project + 14 + t) : selected;
        if (n > patterns || (n && (selected >= n || i >= n))) {
            return false;
        }
        out.selected[t] = static_cast<unsigned char>(n ? selected : 0);
        out.count[t] = static_cast<unsigned char>(n);
        out.current[t] = static_cast<unsigned char>(n ? i : 0);
    }
    return true;
}

// Stock's complete pattern clipboard copies. Decode the actual pointer,
// since the selected scene and a track override may address different rows.
extern "C" void* sdkMultiLfoPattern(void*, const void*, u32) __asm__("sdk_multi_lfo_pattern");
/// @param dst Stock pattern or clipboard.
/// @param src Stock clipboard or pattern.
/// @param size Whole record size.
/// @return The destination, just like the replaced ROM copy.
extern "C" void* sdkMultiLfoPattern(void* dst, const void* src, u32 size)
{
    void* result = __builtin_memcpy(dst, src, size);
    const u32 project = word(OPXY_STOCK(840a0524));
    const bool paste = reinterpret_cast<Address>(src) == OPXY_STOCK(84ffd208);
    const Address at = reinterpret_cast<Address>(paste ? dst : src);
    if (project && size == 0x53f4 && at >= project + 0xd7c) {
        const Address offset = at - project - 0xd7c;
        const u32 track = offset / 0x53f44;
        const u32 within = offset % 0x53f44;
        if (track < tracks && within % 0x53f4 == 0) {
            patternClipboard(track, within / 0x53f4, paste);
        }
    }
    return result;
}

void send(u32 id, i32 value)
{
    stock<void(u32, i32)>(OPXY_STOCK(8d4dc84c))(id, value);
}

void readStock(u32 track, Settings& out)
{
    out.type = track >= instruments ? 0 : stock<u32(u32)>(OPXY_STOCK(8d587920))(track);
    out.on = stock<u32(u32)>(OPXY_STOCK(8d5879c0))(track) & 0xffu ? 1u : 0u;
    for (u32 i = 0; i < settingWords(track); ++i) {
        out.words[i] =
            stock<i32(u32, u32, u32)>(OPXY_STOCK(8d5ac910))(kGuiWords, track, first_word + i);
    }
}

void loadStock(u32 track, const Settings& s)
{
    for (u32 i = 0; i < settingWords(track); ++i) {
        stock<void(u32, u32, i32)>(OPXY_STOCK(8d587a20))(track, first_word + i, s.words[i]);
    }
    if (track < instruments) {
        stock<void(u32, u32)>(OPXY_STOCK(8d5878e8))(track, s.type);
    }
    stock<void(u32, u32)>(OPXY_STOCK(8d587984))(track, s.on ? 1u : 0u);
    stock<void(u32, u32, u32)>(OPXY_STOCK(8d4dc794))(
        track & 0xffu, track < instruments ? s.type : stock<u32(u32)>(OPXY_STOCK(8d587920))(track),
        s.on ? 1u : 0u);
    stock<void(u32, u32)>(OPXY_STOCK(8d5accf8))(kGuiWords, track);
}
} // namespace multi_lfo
} // namespace platform
} // namespace opxy
