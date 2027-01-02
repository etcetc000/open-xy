// 1.2.1 defaults, in active and pending voice order.

#include <opxy/math/Q31.hpp>
namespace opxy::platform::gain {
using namespace opxy;
// Index zero passes the voice through. The remaining indices match performance::Ramp.
const u32 frames[] = {0, 44100, 88200, 132300, 220500, 11025, 22050};
const u32 gainStep[] = {0,
                        2147483647u / 44100,
                        2147483647u / 88200,
                        2147483647u / 132300,
                        2147483647u / 220500,
                        2147483647u / 11025,
                        2147483647u / 22050};
struct Tag {
    u32 owner;
    u8 source, dest, fade;
    u32 start; // Local board clock. Only elapsed ticks cross the wire.
};
inline u32 wire_age(u32 now, u32 start)
{
    const u32 age = now - start;
    return age < 65535 ? age : 65535;
}
inline Tag decode(const u8* m, u32 now = 0)
{
    if (m[2] != 0x98 || (m[3] != 16 && m[3] != 20)) {
        return {};
    }
    const u8* p = m + 4;
    if (p[0] >= 8 || p[8] != 'H' || p[9] != 'K' || p[11] >= 8) {
        return {};
    }
    const u32 id = u32(p[12]) | (u32(p[13]) << 8) | (u32(p[14]) << 16) | (u32(p[15]) << 24);
    if (m[3] == 16 && p[10] == 1) {
        return {id, p[11], p[0], 0, 0};
    }
    if (m[3] != 20 || p[10] != 2 || !p[16] || p[16] > 6 || p[17]) {
        return {};
    }
    return {id, p[11], p[0], p[16], now - (p[18] | (u32(p[19]) << 8))};
}
inline u32 encode(u8* p, Tag t, u32 now = 0)
{
    p[8] = 'H';
    p[9] = 'K';
    p[10] = t.fade ? 2 : 1;
    p[11] = t.source;
    for (u32 i = 0; i < 4; ++i) {
        p[12 + i] = static_cast<u8>(t.owner >> (8 * i));
    }
    if (!t.fade) {
        return 16;
    }
    const u32 age = wire_age(now, t.start);
    p[16] = t.fade;
    p[17] = 0;
    p[18] = static_cast<u8>(age);
    p[19] = static_cast<u8>(age >> 8);
    return 20;
}
struct Block {
    Tag tag;
    u32 elapsed;
    bool first;
    void apply(i32* out) const
    {
        if (!tag.fade) {
            return;
        }
        const u32 total = frames[tag.fade], step = gainStep[tag.fade];
        u32 left = elapsed < total ? total - elapsed : 0;
        u32 gain = left * step;
        for (u32 i = 0; i < 64; ++i, out += 2) {
            if (!left) {
                out[0] = 0;
                out[1] = 0;
                continue;
            }
            if (left != total) {
                out[0] = q31::multiply(out[0], static_cast<i32>(gain));
                out[1] = q31::multiply(out[1], static_cast<i32>(gain));
            }
            --left;
            gain -= step;
        }
    }
};
struct Watches {
    struct Entry {
        const void* voice;
        Tag active, pending;
        u32 nextFrame;
        bool mirror, seen;
    };
    Entry entries[27];
    u32 size;
    u32 find(const void* voice) const
    {
        u32 i = 0;
        while (i < size && entries[i].voice != voice) {
            ++i;
        }
        return i;
    }
    void remove(u32 i)
    {
        if (i < size) {
            entries[i] = entries[--size];
        }
    }
    void bind(const void* voice, Tag t, bool fresh)
    {
        u32 i = find(voice);
        if (i == size) {
            if (!t.owner || size == 27) {
                return;
            }
            entries[size++] = {voice, {}, {}, 0, false, false};
        }
        Entry& e = entries[i];
        if (fresh) {
            e.active = t;
            e.nextFrame = 0;
            e.seen = false;
        }
        e.pending = t;
        e.mirror = fresh;
        if (!e.active.owner && !e.pending.owner) {
            remove(i);
        }
    }
    void promote(const void* voice)
    {
        const u32 i = find(voice);
        if (i == size) {
            return;
        }
        Entry& e = entries[i];
        if (!e.mirror) {
            e.nextFrame = 0;
            e.seen = false;
        }
        e.active = e.pending;
        e.pending = {};
        e.mirror = false;
        if (!e.active.owner) {
            remove(i);
        }
    }
    static void release_tag(Tag& voice, Tag t)
    {
        if (voice.owner == t.owner && voice.source == t.source && voice.dest == t.dest &&
            !voice.fade) {
            voice.fade = t.fade;
            voice.start = t.start;
        }
    }
    void release(Tag t)
    {
        for (u32 i = 0; i < size; ++i) {
            release_tag(entries[i].active, t);
            release_tag(entries[i].pending, t);
        }
    }
    Block begin(u32 i, u32 now)
    {
        if (i >= size) {
            return {};
        }
        Entry& e = entries[i];
        Block block = {e.active, 0, !e.seen};
        e.seen = true;
        if (e.active.fade) {
            const u32 total = frames[e.active.fade], age = now - e.active.start;
            // 44.1 kHz, 400 MHz timer divided by 2^17. Clamp before multiplying.
            u32 sample = age >= 15260 ? total : (age * 59190u) >> 12;
            if (sample < e.nextFrame) {
                sample = e.nextFrame;
            }
            block.elapsed = sample;
            e.nextFrame = sample >= total ? total : sample + 64;
        }
        return block;
    }
};
} // namespace opxy::platform::gain

namespace opxy::platform::gain {
OPXY_STOCK_AT(renderVoice, 8d51bbaa);
OPXY_STOCK_AT(dispatch, 8d5b1260);
OPXY_STOCK_AT(guiRole, 8d5c3eac);
} // namespace opxy::platform::gain

#include <Stock.hpp>
using namespace opxy;
using opxy::platform::stock;
using opxy::platform::gain::Tag;
extern "C" u32 sdk_voice_ticks() __asm__("sdk_voice_ticks");
namespace {
Tag receiving;
opxy::platform::gain::Watches watches;
constexpr u32 reportType = 0xb5;
Tag for_track(u32 track)
{
    return receiving.dest == track ? receiving : Tag{};
}
u32 read32(const u8* p)
{
    return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
}
bool report(const u8* m)
{
    const u8* p = m + 4;
    if (m[2] != reportType) {
        return false;
    }
    if (m[3] == 13 && p[0] == 'H' && p[1] == 'K' && p[2] == 1 && p[3] < 8 && p[4] == 'F' &&
        p[9] < 8 && p[10] >= 1 && p[10] <= 6 && read32(p + 5)) {
        if (!stock<u32()>(::opxy::platform::gain::guiRole)()) {
            const u32 age = p[11] | (u32(p[12]) << 8);
            watches.release({read32(p + 5), p[3], p[9], p[10], sdk_voice_ticks() - age});
        }
        return true;
    }
    return false;
}
} // namespace
extern "C" {
u32 sdk_perf_dispatch(void*, const u8*) __asm__("sdk_perf_dispatch");
void* sdk_perf_fresh(u8*, const u8*, u32) __asm__("sdk_perf_fresh");
void sdk_perf_pending(void*, u32) __asm__("sdk_perf_pending");
void* sdk_perf_promote(u8*, const u8*, u32) __asm__("sdk_perf_promote");

u32 sdk_perf_render(void*, i32*) __asm__("sdk_perf_render");

u32 sdk_perf_dispatch(void* context, const u8* message)
{
    if (report(message)) {
        return 1;
    }
    const Tag previous = receiving;
    receiving = opxy::platform::gain::decode(
        message, message[2] == 0x98 && message[3] == 20 ? sdk_voice_ticks() : 0);
    // A decay-phase attack also supplies the release if an earlier notice was lost.
    if (receiving.owner && receiving.fade) {
        watches.release(receiving);
    }
    const u32 result =
        stock<u32(void*, const u8*)>(::opxy::platform::gain::dispatch)(context, message);
    receiving = previous;
    return result;
}
void* sdk_perf_fresh(u8* dst, const u8* src, u32 n)
{
    // Stock initializes active state then mirrors it into pending.
    if (n == 13) {
        watches.bind(dst - 0x64, for_track(src[1]), true);
    }
    return stock<void*(void*, const void*, u32)>(0x040230c4)(dst, src, n);
}
void sdk_perf_pending(void* voice, u32 track)
{
    watches.bind(voice, for_track(track), false);
}
void* sdk_perf_promote(u8* dst, const u8* src, u32 n)
{
    if (n == 13) {
        watches.promote(dst - 0x54);
    }
    return stock<void*(void*, const void*, u32)>(0x040230c4)(dst, src, n);
}
u32 sdk_perf_render(void* voice, i32* output)
{
    const u32 index = watches.find(voice);
    const bool fading = index < watches.size && watches.entries[index].active.fade;
    const opxy::platform::gain::Block block = watches.begin(index, fading ? sdk_voice_ticks() : 0);
    const u32 result = stock<u32(void*, i32*)>(::opxy::platform::gain::renderVoice)(voice, output);
    block.apply(output);
    if (result && block.tag.owner) {
        watches.remove(watches.find(voice));
    }
    return result;
}
}

#if defined(__bfin__)
__asm__(R"pending(
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.section .text
.align 2
/* This write commits the pending velocity on both stock reuse branches. */
.global sdk_perf_pending_hook
.type sdk_perf_pending_hook, STT_FUNC
sdk_perf_pending_hook:
    HOOK_SAVE
    R0 = P5;
    R1 = R5;
    CALL sdk_perf_pending;
    HOOK_RESTORE
    B[P5 + 0x64] = R6;
    RTS;
.size sdk_perf_pending_hook, .-sdk_perf_pending_hook
)pending");
#endif
