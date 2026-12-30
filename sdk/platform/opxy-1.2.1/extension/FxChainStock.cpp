/// @file

// FX chain: what the second effect on each send needs from stock OS 1.2.1
// (docs/abi-1.2.1.md#fx-chain).
#include "FxChain.hpp"
#include "FxChainLink.hpp"
#include "SendBus.hpp"
#include "Stock.hpp"

using opxy::i32;
using opxy::u32;
using opxy::platform::at;
using opxy::platform::stock;
namespace platform = opxy::platform;
namespace fx_chain = opxy::platform::fx_chain;

namespace {
/// FX I's track; FX II's is the next.
const u32 kFirstSend = 14;
/// FX I and FX II.
const u32 kSends = 2;
/// The effect object of each track.
const u32 kObjects = 0x11b01d88;
/// The audio side's copy of every track's 58 words.
OPXY_STOCK_AT(kTrackWords, 84eab39c);
/// Bytes of one track there.
const u32 kTrackStride = 0xe8;
} // namespace

// The audio side: a second effect's object, buffer and words.
namespace {
/// Two words: each send's 1 MiB scratch region, set at start-up. FX II's is first: stock's scratch
/// call (8d50e048) indexes them by slot == 14.
OPXY_STOCK_AT(kScratch, 84a50b90);
/// Stock's scratch call gives at most a region's first 512 KiB, its one stereo call 64 KiB.
const u32 kUpperHalf = 0x80000;
/// Sends whose second effect must be built again: at start-up and after an engine reset. A new
/// first effect leaves it alone, so its tail rings on.
volatile bool chain_stale[kSends] = {true, true};
} // namespace
extern "C" u32 sdkFxChainSend(const void* object) __asm__("sdk_fx_chain_send");
extern "C" bool sdkFxChainStale(u32 send) __asm__("sdk_fx_chain_stale");
extern "C" u32 sdkFxChainStart(u32 send, void* object) __asm__("sdk_fx_chain_start");
extern "C" volatile i32* sdkFxChainHeard(u32 send) __asm__("sdk_fx_chain_heard");
extern "C" u32 sdkFxChainReset(u32 a, u32 b, u32 c) __asm__("sdk_fx_chain_reset");
/// @brief The effect table, 63 records of 48 bytes: the factory first.
/// @return Address of its first record, which the linker sets.
extern "C" const char stock_effect_records[] __asm__("__stock_effect_records");
/// Builds an effect in the storage it is given.
using Factory = void*(void*);
extern "C" Factory* sdkFxChainFactory(u32 effect) __asm__("sdk_fx_chain_factory");

/// @brief An effect's factory, stock's or a machine's, or null for a number without one.
/// @param effect An effect number of this build.
/// @return The factory, or null.
Factory* sdkFxChainFactory(u32 effect)
{
    return effect < fx_chain::effect_limit
               ? *reinterpret_cast<Factory* const*>(stock_effect_records +
                                                    static_cast<platform::Address>(effect) * 48)
               : nullptr;
}

/// @brief The send (0 or 1) whose first effect is object, or 2 for any other object.
/// @param object An effect object.
/// @return 0, 1 or 2.
u32 sdkFxChainSend(const void* object)
{
    for (u32 send = 0; send < kSends; ++send) {
        if (static_cast<u32>(reinterpret_cast<platform::Address>(object)) ==
            *at<const volatile u32>(kObjects + (kFirstSend + send) * 4)) {
            return send;
        }
    }
    return kSends;
}
/// @brief Whether the send's second effect must be built again; asking clears it.
/// @param send 0 for FX I, 1 for FX II.
/// @return True once after each reset.
bool sdkFxChainStale(u32 send)
{
    const bool stale = chain_stale[send];
    chain_stale[send] = false;
    return stale;
}
/// @brief Runs a second effect's init as the send's own, with the upper half of the send's scratch
/// region as its buffer. The first effect's record in sdk_send_bus is kept.
/// @param send 0 for FX I, 1 for FX II.
/// @param object The second effect, already built.
/// @return The hold the init declared, or the SDK's for one that declares none, as stock's effects.
u32 sdkFxChainStart(u32 send, void* object)
{
    volatile u32* const region = at<volatile u32>(kScratch + (send ? 0 : 4));
    const u32 base = *region;
#ifdef OPXY_FX_CHAIN_IDLE
    platform::send_bus::Slot& bus = sdk_send_bus[send];
    const u32 hold = bus.hold;
    const void* const vtable = bus.vtable;
    bus.vtable = nullptr;
#endif
    *region = base + kUpperHalf;
    (*static_cast<void (*const* const*)(void*, u32)>(object))[5](object, kFirstSend + send);
    *region = base;
#ifdef OPXY_FX_CHAIN_IDLE
    const u32 own = bus.vtable ? bus.hold : platform::send_bus::stock_hold;
    bus.vtable = nullptr;
    bus.hold = hold;
    bus.vtable = vtable;
    return own;
#else
    return 0; // no send idles in this build
#endif
}
/// @brief The audio processor's copy of the send track's 58 words.
/// @param send 0 for FX I, 1 for FX II.
/// @return The words, which stock may change between blocks.
volatile i32* sdkFxChainHeard(u32 send)
{
    return at<volatile i32>(kTrackWords +
                            static_cast<platform::Address>(kFirstSend + send) * kTrackStride);
}
/// @brief In place of a call in stock's engine reset, just before it runs every effect's init
/// again.
/// @param a First argument of the replaced call.
/// @param b Second argument.
/// @param c Third argument.
/// @return The replaced call's result.
u32 sdkFxChainReset(u32 a, u32 b, u32 c)
{
    for (u32 send = 0; send < kSends; ++send) {
        chain_stale[send] = true;
    }
    return stock<u32(u32, u32, u32)>(OPXY_STOCK(8d51c808))(a, b, c);
}

// The control link's stock calls (FxChainLink.hpp). Controller side; fx_chain_hooks.s receives on
// the audio side.
namespace {
/// Byte: the selected track, FX I and FX II being 14 and 15.
OPXY_STOCK_AT(kChainSelected, 840a0534);
} // namespace
extern "C" void sdkFxChainSendWord(u32 id, i32 value) __asm__("sdk_fx_chain_send_word");
extern "C" u32 sdkFxChainSelected() __asm__("sdk_fx_chain_selected");

/// @brief Controller: sends one global parameter message to the audio processor.
/// @param id Stock's message ID.
/// @param value The message's value.
void sdkFxChainSendWord(u32 id, i32 value)
{
    stock<void(u32, i32)>(OPXY_STOCK(8d4dc84c))(id, value);
}
/// @brief Controller: the selected send (0 or 1), or 2 on any other track.
/// @return 0, 1 or 2.
u32 sdkFxChainSelected()
{
    const u32 send = *at<const volatile unsigned char>(kChainSelected) - kFirstSend;
    return send < kSends ? send : kSends;
}

// The send's part of its current pattern, for FxChainControl.cpp. Controller only. A pattern is
// named by its words, so a change of pattern between two calls cannot send half of them to another.
extern "C" i32* sdkFxChainWords(u32 send) __asm__("sdk_fx_chain_words");
extern "C" void sdkFxChainStore(i32* words, u32 index, i32 value) __asm__("sdk_fx_chain_store");
extern "C" void sdkFxChainPlay(u32 send, u32 index, i32 value) __asm__("sdk_fx_chain_play");
extern "C" u32 sdkFxChainFirst(const i32* words) __asm__("sdk_fx_chain_first");
extern "C" void sdkFxChainSetFirst(u32 send, i32* words,
                                   u32 effect) __asm__("sdk_fx_chain_set_first");
namespace {
/// What stock's setter of a track's live words takes as the project.
OPXY_STOCK_AT(kChainLive, 86bd027c);
/// A byte set when the open project changes, and four bytes on the count of changes.
OPXY_STOCK_AT(kChainChanged, 840a052c);
/// A flags byte in a pattern's part for one track.
const u32 kPatternFlags = 0x14;
/// The effect there.
const u32 kPatternEffect = 0x18;
/// The 58 words there.
const u32 kPatternWords = 0x3864;

/// @brief Notes a change of a pattern as stock's setters 8d5877e4 and 8d587a20 do.
/// @param pattern Address of the pattern's part for the send track.
void patternChanged(u32 pattern)
{
    *at<volatile unsigned char>(kChainChanged) = 1;
    *at<volatile unsigned char>(pattern + kPatternFlags) &= static_cast<unsigned char>(~8u);
    volatile u32* const count = at<volatile u32>(kChainChanged + 4);
    *count = *count + 1;
}
/// @brief The pattern that some words belong to.
/// @param words The pattern's 58 stored words.
/// @return Address of the part that holds them.
u32 patternOf(const i32* words)
{
    return static_cast<u32>(reinterpret_cast<platform::Address>(words)) - kPatternWords;
}
} // namespace

/// @brief The pattern's 58 stored words.
/// @param send 0 for FX I, 1 for FX II.
/// @return The words, which also name the pattern in the calls below.
i32* sdkFxChainWords(u32 send)
{
    return at<i32>(stock<u32(u32)>(OPXY_STOCK(8d587708))(kFirstSend + send) + kPatternWords);
}
/// @brief Sets one of them. Records nothing and leaves the live word alone.
/// @param words The pattern's 58 stored words.
/// @param index Word of the track, 0 to 57.
/// @param value The new value, Q31.
void sdkFxChainStore(i32* words, u32 index, i32 value)
{
    words[index] = value;
    patternChanged(patternOf(words));
}
/// @brief Sets a live word and sends it to the audio processor.
/// @param send 0 for FX I, 1 for FX II.
/// @param index Word of the track, 0 to 57.
/// @param value The new value, Q31.
void sdkFxChainPlay(u32 send, u32 index, i32 value)
{
    stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d5acea8))(kChainLive, kFirstSend + send, index,
                                                          value);
}
/// @brief The pattern's first effect.
/// @param words The pattern's 58 stored words.
/// @return Its effect number.
u32 sdkFxChainFirst(const i32* words)
{
    return *at<const volatile u32>(patternOf(words) + kPatternEffect);
}
/// @brief Sets and starts it as the end of stock's load 8d4e208c does.
/// @param send 0 for FX I, 1 for FX II.
/// @param words The pattern's 58 stored words.
/// @param effect An effect number of this build.
void sdkFxChainSetFirst(u32 send, i32* words, u32 effect)
{
    *at<volatile u32>(patternOf(words) + kPatternEffect) = effect;
    patternChanged(patternOf(words));
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8d4dc5c0))(kFirstSend + send, effect, 0, 7);
}

// fx_chain_hooks.s, inside stock's note of a moved encoder (8d51f1fc).
namespace {
/// The encoder dispatcher 8c0b5c0c after that note.
OPXY_STOCK_AT(kTurnNoted, 8c0b5c58);
/// Its way out past the page on top.
OPXY_STOCK_AT(kTurnDone, 8c0b5c84);
} // namespace
extern "C" void sdkFxChainMoved(u32 encoder, const i32* event,
                                u32* returnAddress) __asm__("sdk_fx_chain_moved");

/// @brief Controller: gives the turn to sdkFxChainTurn first; one it takes returns past the page. A
/// click's note is left alone, and its event is not one.
/// @param encoder Physical encoder, from 0.
/// @param event Stock's encoder event.
/// @param returnAddress Where stock's note returns to; changed for a turn that is taken.
void sdkFxChainMoved(u32 encoder, const i32* event, u32* returnAddress)
{
    if (*returnAddress == kTurnNoted && sdkFxChainTurn(encoder, event)) {
        *returnAddress = kTurnDone;
    }
}

// Stock's effect list and header, for a send whose page shows its second effect
// (FxChainControl.cpp). Controller.
extern "C" bool sdkFxChainChoose(u32 track, u32 effect, u32 caller) __asm__("sdk_fx_chain_choose");
extern "C" u32 sdkFxChainListed(u32 track) __asm__("sdk_fx_chain_listed");
extern "C" u32 sdkFxChainPage(u32 first) __asm__("sdk_fx_chain_page");
extern "C" const char* sdkFxChainName(u32 track) __asm__("sdk_fx_chain_name");
namespace {
/// Stock's FX page.
const u32 kChainPage = 21;
/// Where the list's deferred load (8c090018) called from.
OPXY_STOCK_AT(kListLoads, 8c090036);

/// @brief An effect's default settings from the content catalog, read as stock's load 8d4e208c
/// reads them.
/// @param effect An effect number of this build.
/// @param values Receives the eight settings, Q31.
/// @return Whether the catalog has the effect.
bool catalogDefaults(u32 effect, i32 (&values)[8])
{
    const auto release = [](void* json) {
        stock<void(void*)>(OPXY_STOCK(8c053fc0))(json);
    };
    u32 entry[4] = {};
    u32 listWords[4] = {};
    stock<void(void*, u32)>(OPXY_STOCK(8c0555c0))(entry, 0);
    const bool found = stock<u32(u32, const char*, u32, void*)>(OPXY_STOCK(8d4e132c))(
                           1, "fx_types", effect, entry) != 0;
    if (found) {
        void* const list =
            stock<void*(void*, const char*)>(OPXY_STOCK(8c05589c))(entry, "default_params");
        stock<void(void*, void*)>(OPXY_STOCK(8c055178))(listWords, list);
        for (u32 i = 0; i < 8; ++i) {
            values[i] =
                static_cast<i32>(stock<u32(void*)>(OPXY_STOCK(8c054310))(
                                     stock<void*(void*, u32)>(OPXY_STOCK(8c05566c))(listWords, i))
                                 << 16);
        }
        release(listWords);
    }
    release(entry);
    return found;
}
/// No second effect is shown.
const u32 kNoSecond = ~0u;
/// @brief The second effect the selected send's page shows, or kNoSecond when it shows the first.
/// @return An effect number, empty or kNoSecond.
u32 shownSecond()
{
    const u32 send = sdkFxChainSelected();
    return send < kSends && sdkFxChainSecond(send) ? sdkFxChainEngine(send) : kNoSecond;
}
} // namespace

/// @brief Takes a choice from the list for the second slot, leaving stock's effect alone.
/// @param caller Where stock's load returns to; only the list's is taken.
/// @param track Zero-based stock track index.
/// @param effect An effect number of this build.
/// @return Whether the choice was taken.
bool sdkFxChainChoose(u32 track, u32 effect, u32 caller)
{
    const u32 send = track - kFirstSend;
    if (caller != kListLoads || send >= kSends || !sdkFxChainSecond(send)) {
        return false;
    }
    i32 values[8];
    if (catalogDefaults(effect, values)) {
        sdkFxChainLoad(send, effect, values);
    }
    return true;
}
/// @brief In place of the opening list's call for the effect to start at.
/// @param track Zero-based stock track index.
/// @return The effect number.
u32 sdkFxChainListed(u32 track)
{
    const u32 second = shownSecond();
    return second == kNoSecond || second == fx_chain::empty
               ? stock<u32(u32)>(OPXY_STOCK(8d58781c))(track)
               : second;
}
/// @brief In place of stock's page of an effect, for the selected track.
/// @param first The first effect.
/// @return The page to open.
u32 sdkFxChainPage(u32 first)
{
    const u32 second = shownSecond();
    if (second == fx_chain::empty) {
        return kChainPage;
    }
    return stock<u32(u32)>(OPXY_STOCK(8d505274))(second == kNoSecond ? first : second);
}
/// @brief In place of stock's name of a send's effect in the FX page's header.
/// @param track Zero-based stock track index.
/// @return The name to show.
const char* sdkFxChainName(u32 track)
{
    const u32 second = shownSecond();
    if (second == kNoSecond) {
        return stock<const char*(u32)>(OPXY_STOCK(8d53b53a))(track);
    }
    return second == fx_chain::empty ? "empty"
                                     : stock<const char*(u32)>(OPXY_STOCK(8d5b7810))(second);
}

// The end of the display task's page loop, 8d5214d8.
extern "C" void sdkFxChainFrame(u32 argument) __asm__("sdk_fx_chain_frame");
namespace {
/// The word that names the aux controller's tab: 0 is a send's FX page.
const u32 kChainTab = 0x0801eae4;
/// The buffer being drawn, one of the two whose addresses follow.
const u32 kChainDrawing = 0x08035d44;
/// Two words: the addresses of the frame buffers.
OPXY_STOCK_AT(kChainFrames, 84017a60);
/// Word: the screen shown, 1 for the aux controller's.
OPXY_STOCK_AT(kChainScreen, 8400b9d0);
} // namespace

/// @brief Makes the call the hook replaced, then marks the frame if it shows a send's FX page.
/// @param argument Argument of the replaced call.
void sdkFxChainFrame(u32 argument)
{
    stock<void(u32)>(OPXY_STOCK(8d51f3a8))(argument);
    const auto read = [](u32 address) {
        return *at<const volatile u32>(address);
    };
    const u32 send = sdkFxChainSelected();
    const u32 frame = read(kChainDrawing);
    if (send >= kSends || read(kChainScreen) != 1 || read(kChainTab) != 0) {
        return;
    }
    if (!frame || (frame != read(kChainFrames) && frame != read(kChainFrames + 4))) {
        return;
    }
    const u32 first = stock<u32(u32)>(OPXY_STOCK(8d58781c))(kFirstSend + send);
    sdkFxChainDraw(at<unsigned short>(frame), send, sdkFxChainPage(first) == kChainPage);
}
