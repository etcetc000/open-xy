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
/// @param sound True for a sound-only copy.
/// @param dst Stock pattern or clipboard.
/// @param src Stock clipboard or pattern.
/// @param size Whole record size.
/// @return The destination, just like the replaced ROM copy.
static void* mirrorPattern(void* dst, const void* src, u32 size, bool sound)
{
    const u32 project = word(OPXY_STOCK(840a0524));
    const bool paste = reinterpret_cast<Address>(src) == OPXY_STOCK(84ffd208);
    const Address at = reinterpret_cast<Address>(paste ? dst : src);
    if (enabled() && project && size == 0x53f4 && at >= project + 0xd7c) {
        const Address offset = at - project - 0xd7c;
        const u32 track = offset / 0x53f44;
        const u32 within = offset % 0x53f44;
        if (track < tracks && within % 0x53f4 == 0) {
            const Turn turn(Turn::Short);
            if (!turn) {
                if (paste) {
                    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))("LFO busy", 1, 0, 0x3f000000u);
                    return dst;
                }
                (sound ? missedSound : missedPattern) = true;
                return __builtin_memcpy(dst, src, size);
            }
            if (sound) {
                soundClipboard(track, within / 0x53f4, false);
            } else if (!patternClipboard(track, within / 0x53f4, paste) && paste) {
                // The entire stock record is still intact on capacity failure.
                stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))("LFO paste full", 1, 0, 0x3f000000u);
                return dst;
            }
        }
    }
    return __builtin_memcpy(dst, src, size);
}

extern "C" void* sdkMultiLfoPattern(void* dst, const void* src, u32 size)
{
    return mirrorPattern(dst, src, size, false);
}

extern "C" void* sdkLfoCopy(void*, const void*, u32) __asm__("sdk_lfo_sound_copy");
extern "C" u32 sdkLfoPaste(u32, u32, u32) __asm__("sdk_lfo_sound_paste");
extern "C" u32 sdkLfoRefresh(u32, u32, u32) __asm__("sdk_lfo_refresh");
extern "C" u32 sdkLfoStep(u32, u32) __asm__("sdk_multi_lfo_note_step");
extern "C" u32 sdkLfoBoard(void*, const unsigned char*) __asm__("sdk_lfo_board");

/// Preserve the native sound copy and capture its three background slots.
extern "C" void* sdkLfoCopy(void* dst, const void* src, u32 size)
{
    return mirrorPattern(dst, src, size, true);
}
/// Stock has copied the destination controls and is publishing the oscillator.
extern "C" u32 sdkLfoPaste(u32 t, u32 type, u32 on)
{
    if (enabled()) {
        const Turn turn(Turn::Short);
        if (turn) {
            soundClipboard(t, 0, true);
        }
    }
    return stock<u32(u32, u32, u32)>(OPXY_STOCK(8d4dc794))(t, type, on);
}
/// Keep stock's change cache in sync, then publish the matching row.
extern "C" u32 sdkLfoRefresh(u32 t, u32 type, u32 on)
{
    const u32 result = stock<u32(u32, u32, u32)>(OPXY_STOCK(8d4dc794))(t, type, on);
    refreshTrack(t);
    return result;
}
/// The note has passed stock's lock pass and has not yet started.
extern "C" u32 sdkLfoStep(u32 t, u32 position)
{
    step(t, position);
    return stock<u32(u32)>(OPXY_STOCK(8d58781c))(t);
}
extern "C" u32 sdkLfoAltStep(u32, u32, u32) __asm__("sdk_multi_lfo_alt_step");
/// Stock's other lock pass runs outside the note-start path.
extern "C" u32 sdkLfoAltStep(u32 controller, u32 t, u32 position)
{
    const u32 result = stock<u32(u32, u32, u32)>(OPXY_STOCK(8d5936c0))(controller, t, position);
    step(t, position);
    return result;
}
/// Only the processor link's default dispatch is extended. USB is untouched.
extern "C" u32 sdkLfoBoard(void* board, const unsigned char* message)
{
    if (message && message[2] == frame_type) {
        receiveFrame(message + 4, message[3]);
        return 0;
    }
    return stock<u32(void*, const unsigned char*)>(OPXY_STOCK(8d5aeb58))(board, message);
}

bool stepAllowed(u32 t, u32 index)
{
    return stock<u32(u32, u32, u32)>(OPXY_STOCK(8d58393c))(
        word(OPXY_STOCK(840a04ec)), t, index) != 0;
}
bool playing() { return byte(kPlaying) || byte(kPlaying + 1); }

/// vTaskDelay(1).
void sleepTick()
{
    stock<void(u32)>(OPXY_STOCK(8c040188))(1);
}

/// @return Low word of the stock millisecond clock used by telemetry.
u32 displayMillis()
{
    return static_cast<u32>(stock<unsigned long long(u32, u32)>(OPXY_STOCK(8d5be290))(0, 0));
}

void sendFrame(const unsigned char* data, u32 bytes)
{
    using Send = u32(u32, u32, const void*, u32, u32, u32, u32);
    stock_whole<Send, 0x11a00ec0>()(OPXY_STOCK(841460b4), frame_type, data, bytes, 0, 255, 255);
}


unsigned char* patternData(u32 t, u32 index)
{
    const u32 project = word(OPXY_STOCK(840a0524));
    if (!project || t >= tracks || index >= patterns || word(OPXY_STOCK(840a0528))) return nullptr;
    return at<unsigned char>(project + 0xd7c + t * 0x53f44 + index * 0x53f4);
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
