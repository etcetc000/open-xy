/// @file

// Sample Studio's capability, audio board (opxy/sample_studio.hpp, docs/extensions/sample-studio.md): the
// master bus, the B3 receiver and the mixer's hooks handed to the extension's player, and the
// services it uses on this board, each a stock call or global of OS 1.2.1.
#include <opxy/sample_studio.hpp>
#include "Stock.hpp"

/// Local name for `__INT32_TYPE__` in sample library playback on the audio board.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in sample library playback on the audio board.
using opxy::u32;
/// @brief Resolve stock for sample library playback on the audio board.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for sample library playback on the audio board.
using opxy::platform::stock;
/// @brief Call the firmware implementation of whole through the current profile.
/// @return Pointer into the storage used for sample library playback on the audio board.
using opxy::platform::stock_whole;
using opxy::platform::word;
namespace studio = opxy::studio;

extern "C" {
#ifdef OPXY_MASTER_SHARED
// Beside a master processor, the master bus's shared handler (MasterBus.cpp) owns both calls
// and asks the player for its part.
void sdk_studio_master(i32* left, i32* right) __asm__("sdk_studio_master");
u32 sdk_studio_receive(u32 id, i32 value) __asm__("sdk_studio_receive");
#else
void sdk_master_process(void* object, i32* left, i32* right) __asm__("sdk_master_process");
void sdk_master_receive(u32 base, u32 id, i32 value) __asm__("sdk_master_receive");
#endif
void sdk_studio_voice(i32* out, u32 track) __asm__("sdk_studio_voice");
void sdk_studio_gain(u32 track, i32 gain) __asm__("sdk_studio_gain");
void sdk_studio_level(u32 track, i32 level) __asm__("sdk_studio_level");
void sdk_studio_mixer_begin() __asm__("sdk_studio_mixer_begin");
/// @brief The extension's player (generated beside its object, tooling/extensions.py).
/// @return Pointer into the storage used for sample library playback on the audio board.
const opxy::studio::Player* sdk_sample_studio_player() __asm__("sdk_sample_studio_player");
}

namespace {
// The master EQ call at 8d511b80 runs once a block (64 stereo frames, Q31, separate left and right
//    arrays) after dry + FX I + FX II are summed and before the master compressor and master volume.
//    Stock's EQ first, then the player (beside a master processor: its stage, then the player).
// B3 IDs 146..160 are the player's channels 0..14 (after stock's 0..3, the master processor's
// 128..137 and the device identity's 138..145); every other ID goes to stock's receiver.
/// First message number assigned to Sample Studio.
const u32 kFirstId = 146, kChannels = 15;

/// @var kChannels
/// Consecutive message numbers reserved for the player.

// The send effects' input buses this block (FX I's C, FX II's I), interleaved stereo Q31.
/// 84caa140, 84caa340 (Stock.hpp).
i32* const kFxBuses[2] = {stock_fx1_bus, stock_fx2_bus};
/// The sample pool stock loads samples into (mutex, then the dlmalloc mspace).
const u32 kSamplePool = 0x08039edc;
// Stock's sample cache on this board: the manager (its lock at +4), the map and a node's fields.
/// Stock sample cache manager, with its lock at offset 4.
OPXY_STOCK_AT(kSampleManager, 84048894);
const u32 kCacheMap = 0x08039f24; /**< Stock address for cache map in this firmware profile. */
const u32 kNodeObject = 0x14, /**< Profile layout value for node object in sample library playback on the audio board. */
    kNodeCount = 0x18, /**< Profile layout value for node count in sample library playback on the audio board. */
    kNodeLoaded = 0x1d; /**< Profile layout value for node loaded in sample library playback on the audio board. */
/// @brief Resolve player for sample library playback on the audio board.
/// @return Pointer into the storage used for sample library playback on the audio board.
const studio::Player* player() { return sdk_sample_studio_player(); }
}  // namespace

namespace opxy { namespace studio {
void* pool_allocate(u32 bytes) {
    const u32 mutex = word(kSamplePool), space = word(kSamplePool + 4);
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(mutex, -1);
    void* p = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(space, bytes);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(mutex, 0, 0, 0);
    return p;
}
void pool_free(void* block) {
    const u32 mutex = word(kSamplePool), space = word(kSamplePool + 4);
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(mutex, -1);
    stock<void(u32, void*)>(OPXY_STOCK(8c048a26))(space, block);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(mutex, 0, 0, 0);
}
u32 pool_in_use() { return stock<u32()>(OPXY_STOCK(8d509608))(); }
// A cached sample held while it plays, counted as stock counts a voice's hold.
const void* pin(u32 key) {
    const u32 lock = word(kSampleManager) + 4;
    stock<void(u32)>(OPXY_STOCK(8d5be032))(lock);
    u32 wanted = key;
    unsigned char* node = stock<unsigned char*(u32, u32*)>(OPXY_STOCK(8d509824))(kCacheMap, &wanted);
    const void* object = nullptr;
    if (reinterpret_cast<u32>(node) != word(kCacheMap + 4)) {
        const u32 o = *reinterpret_cast<volatile u32*>(node + kNodeObject);
        if (node[kNodeLoaded] && o && word(o) && word(o + 0x30)) {
            *reinterpret_cast<volatile u32*>(node + kNodeCount) += 1;
            object = reinterpret_cast<const void*>(o);
        }
    }
    stock<void(u32)>(OPXY_STOCK(8d5be060))(lock);
    return object;
}
void unpin(u32 key) { stock<void(u32, u32)>(OPXY_STOCK(8d509df8))(word(kSampleManager), key); }
i32* fx_bus(u32 send) { return send < 2 ? kFxBuses[send] : nullptr; }
}}  // namespace opxy::studio

#ifdef OPXY_MASTER_SHARED
// After the master processor's stage (or stock's EQ when none is selected).
void sdk_studio_master(i32* left, i32* right) {
    if (const studio::Player* p = player()) p->master(left, right);
}
// 1 when the number is the player's; the shared handler passes the rest on.
u32 sdk_studio_receive(u32 id, i32 value) {
    const studio::Player* p = player();
    if (!p || id < kFirstId || id >= kFirstId + kChannels) return 0;
    p->receive(id - kFirstId, value);
    return 1;
}
#else
/// @brief Process the master stereo block with the currently selected implementation.
/// @param object Borrowed object supplied by the current stock callback.
/// @param left,right Independent channel state retained across blocks.
void sdk_master_process(void* object, i32* left, i32* right) {
    stock_whole<void(void*, i32*, i32*), 0x11a02c10>()(object, left, right);   // stock's master EQ, as before
    if (const studio::Player* p = player()) p->master(left, right);
}
void sdk_master_receive(u32 base, u32 id, i32 value) {
    const studio::Player* p = player();
    if (p && id >= kFirstId && id < kFirstId + kChannels) {
        p->receive(id - kFirstId, value);
        return;
    }
    stock<void(u32, u32, i32)>(OPXY_STOCK(8d50eb8c))(base, id, value);
}
#endif
/// @brief Notify the sample extension before send processing starts.
void sdk_studio_mixer_begin() {
    if (const studio::Player* p = player()) p->mixer_begin();
}
/// @brief Offer the completed voice block before it joins the track sum.
/// @param out Caller-owned destination.
/// @param track Zero-based stock track index.
void sdk_studio_voice(i32* out, u32 track) {
    if (const studio::Player* p = player()) p->voice(out, track);
}
/// @brief Resolve the playback level applied to this sample voice.
/// @param track Zero-based stock track index.
/// @param gain Level multiplier in the current processing format.
void sdk_studio_gain(u32 track, i32 gain) {
    if (const studio::Player* p = player()) p->track_gain(track, gain);
}
/// @brief Resolve the playback level applied to this sample voice.
/// @param track Zero-based stock track index.
/// @param level Amplitude in the current processing format.
void sdk_studio_level(u32 track, i32 level) {
    if (const studio::Player* p = player()) p->track_level(track, level);
}
