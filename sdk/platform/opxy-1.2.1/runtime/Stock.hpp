/// @file

// Stock OS 1.2.1 functions and globals that more than one platform unit uses.
// Addresses used by a single unit stay beside that unit's code.
#pragma once
#include <opxy/transport.hpp>
#include <opxy/types.hpp>
#include "StockSymbol.hpp"

// Stock OS 1.2.1 data the fast_memory capability can move into L1 data memory
// (tooling/data_moves.py, docs/cpu-capabilities.md#fast_memory). Each name is a link-time
// symbol (the profile's "data_symbols"): stock's own address, or its place in L1 in a build
// with fast_memory, so one object serves both builds and a build without it links the same as one
// without the capability.
// SDK code names an address in a moved block only through these (tests/test_data_moves.py);
// assembly uses the two block symbols plus an offset.
extern "C" {
// 84c696fc: the audio engine object, the audio loop's first argument.
/// @return Linker-supplied address for stock.
extern unsigned char stock_audio_engine[] __asm__("stock_audio_engine");
// 84c69700: the engine's dry word per track (engine + 4 + 4 * track).
/// @return Linker-supplied address for stock.
extern const opxy::i32 stock_dry_words[] __asm__("stock_dry_words");
// 84c69824: the audio clock's tempo, two words: BPM (IEEE-754 binary32 bits) and the delay's tempo.
/// @return Linker-supplied address for stock.
extern const volatile opxy::u32 stock_audio_tempo[] __asm__("stock_audio_tempo");
// 84caa140, 84caa340: the FX I and FX II send buses (64 interleaved stereo frames each).
/// @return Linker-supplied address for stock.
extern opxy::i32 stock_fx1_bus[] __asm__("stock_fx1_bus");
/// @return Linker-supplied address for stock.
extern opxy::i32 stock_fx2_bus[] __asm__("stock_fx2_bus");
}

namespace opxy { namespace platform {
/// Binding between a firmware location and a runtime slot.
typedef __UINTPTR_TYPE__ Address;

/// @brief A stock object or function at an absolute address; functions use the C ABI.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for stock.
template <class T> T* at(Address address) { return reinterpret_cast<T*>(address); }
/// @brief Resolve stock for stock.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for stock.
#if defined(__bfin__)
template <class T> typename StockPointer<T>::type stock(u32 address) {
    return reinterpret_cast<typename StockPointer<T>::type>(address);
}
/// @brief A stock function by its symbol, which code never reads as memory, so it needs no asm.
/// @param address Link-time stock symbol address.
/// @return Long-call function pointer for the stock symbol.
template <class T> typename StockPointer<T>::function stock(StockAddress address) {
    return reinterpret_cast<typename StockPointer<T>::function>(address.symbol);
}
#else
template <class Function> Function* stock(u32 address) { return at<Function>(address); }
#endif
// A stock function in L1 code memory (the profile's l1_code). In a build of a collection offering hot_code (it
// names a plan, at 0 or 1: OPXY_HOT_CODE, docs/cpu-capabilities.md#hot_code) its address is loaded whole: one 64-bit
// immediate load into a pointer register, as stock's own code reaches L1. The compiler builds most constant
// addresses from two 16-bit halves (Pn.H, Pn.L, often apart), and one whose low 13 or more bits are zero from a
// 16-bit immediate and a shift; loaded whole, every reference to stock L1 in the image is one instruction that
// the hot_code step reads exactly, and may point elsewhere (tests/test_stock_l1_loads.py). Same size as two
// halves: one 8-byte instruction for two 4-byte ones. Every other build compiles it as stock<Function>(address),
// so its image is the one without the capability (tests/test_stock_l1_loads.py, tests/test_hot_code.py).
/// @brief A stock function in L1 code memory (the profile's l1_code).
/// @return Pointer into the storage used for stock.
template <class Function, u32 kAddress> Function* stock_whole() {
#if defined(__bfin__) && defined(OPXY_HOT_CODE)
    Function* function;
    __asm__("%0 = %1;" : "=a"(function) : "i"(kAddress));
    return function;
#else
    return at<Function>(kAddress);
#endif
}
/// @brief Resolve word for stock.
/// @param address Profile-specific location of the target.
/// @return Value read at the requested address on this access.
inline u32 word(u32 address) { return *reinterpret_cast<const volatile u32*>(address); }
/// @brief Resolve byte for stock.
/// @param address Profile-specific location of the target.
/// @return Value read at the requested address on this access.
inline u32 byte(u32 address) { return *reinterpret_cast<const volatile unsigned char*>(address); }

// Globals.
/// Byte: the GUI's selected track.
OPXY_STOCK_AT(kSelectedTrack, 840a0534);
/// Current GUI screen.
OPXY_STOCK_AT(kScreen, 8400b9d0);
/// KScreen while the sample browser is open.
const u32 kSampleBrowserScreen = 4;
/// 64 per-sample phase increments of the voice being rendered.
OPXY_STOCK_AT(kPitchIncrements, 11902c00);
/// Sample object the allocator publishes before a factory call.
OPXY_STOCK_AT(kCurrentSample, 84052fc0);
/// Stock voice method-table entry +40.
OPXY_STOCK_AT(kVoiceDefaultMethod, 8d5051c4);
/// Total track slots in the active profile.
const u32 kTracks = 8;
/// Stock "none" engine ID.
const u32 kNoEngine = 33;

// The audio clock's tempo as Transport::bpm_x10, decoding its positive binary32
// BPM without floating-point helpers; 0 outside 20..300 BPM. The bounded
// exponent gives shifts 15..19; mantissa*10 and rounding fit u32.
/// @brief The audio clock's tempo as Transport::bpm_x10, decoding its positive binary32 BPM without
///     floating-point helpers; 0 outside 20..300 BPM.
/// @return Tempo in tenths of a beat per minute, zero when unavailable.
inline u32 audio_bpm_x10() {
    const u32 bits = stock_audio_tempo[0];  // 84c69824 (a data symbol, above)
    if (bits < 0x41a00000u || bits > 0x43960000u) return 0;
    const u32 shift = 150u - (bits >> 23);
    return (((bits & 0x007fffffu) | 0x00800000u) * 10u + (1u << (shift - 1u))) >> shift;
}

// Audio-role transport, read once per block without floating-point work.
/// Two bytes; either set while playing.
OPXY_STOCK_AT(kPlaying, 860c9b39);
/// Stock address for ticks96 in this firmware profile.
OPXY_STOCK_AT(kTicks96, 86bd0080);
/// Whether a track's player is on in its current pattern (track -> byte): stock's own test before it routes
///     a note to the player (8d57f29c).
OPXY_STOCK_AT(kPlayerOn, 8d586150);
/// @brief Resolve audio transport for stock.
/// @return Snapshot of tempo, tick count and playback state.
inline Transport audio_transport() {
    return Transport{audio_bpm_x10(), word(kTicks96), byte(kPlaying) || byte(kPlaying + 1)};
}

// Assignment runs on the GUI side. Read the project's stored tenths of BPM,
// as the internal-clock branch of stock's tempo display does (8d57ff6c).
// The audio clock is a separate cached value and may not reflect GUI edits.
/// @brief Assignment runs on the GUI side.
/// @return Tempo in tenths of a beat per minute, zero when unavailable.
inline u32 project_bpm_x10() {
    const volatile u16* project = stock<const volatile u16*()>(OPXY_STOCK(8d584210))();
    const u32 tempo = project ? *project : 0;
    return tempo >= 200 && tempo <= 3000 ? tempo : 0;
}

/// @brief Nonzero on the GUI processor, zero on the audio one.
/// @return True when `byte(0x86c05ca4u) != 0`.
inline bool gui_role() { return byte(OPXY_STOCK(86c05ca4)) != 0; }

/// @brief Read stock's FX meter pair for the given send, GUI processor only.
/// @param track Firmware track, 14 for FX I or 15 for FX II.
/// @param input Destination for the signed Q31 input.
/// @param output Destination for the signed Q31 return.
/// @return True when the track provides both readings.
inline bool send_levels(u32 track, i32* input, i32* output) {
    if (track < 14 || track > 15 || !gui_role()) return false;
    const volatile i32* table = at<const volatile i32>(OPXY_STOCK(080376e4));
    const u32 send = track - 14;
    *input = table[26 + send];
    *output = table[28 + send];
    return true;
}

/// @brief Resolve audio frame index for stock.
/// @return Current audio frame counter, wrapping at 16 bits.
inline u32 audio_frame_index() {
    return *at<const volatile u16>(OPXY_STOCK(84a50b98));
}

/// @brief Track engine during stock.
/// @param track Zero-based stock track index.
/// @return Engine number assigned to the requested track.
inline u32 track_engine(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d58781c))(track); }
/// @brief Stock's set: stores a track's parameter word and sends it to the audio side (0x8d5acd9c), as it
///     does for every edit.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @return Result of publishing the edit through the stock setter.
inline u32 set_parameter(u32 project, u32 track, u32 index, i32 value) {
    return stock<u32(u32, u32, u32, i32)>(OPXY_STOCK(8d5acf28))(project, track, index, value);
}
/// @brief Stock track index for this operation.
/// @return Index of the track currently selected in the UI.
inline u32 selected_track() { return stock<u32()>(OPXY_STOCK(8d4d6f14))(); }
/// @brief Check the shift held condition for stock.
/// @return True when `stock<u32()>(0x8d51f184)() != 0`.
inline bool shift_held() { return stock<u32()>(OPXY_STOCK(8d51f184))() != 0; }
// Tracks 0..7 show the instrument track controller (GUI screen 0); its page
// word is 0 on the engine page and 1..3 on the other three pages.
/// Its vtable.
OPXY_STOCK_AT(kInstrumentController, 8400dff8);
/// Vtable of the auxiliary-track controller, including the send FX page.
OPXY_STOCK_AT(kAuxControllerVtable, 0803fb6c);
/// Vtable of the controller showing the track's note-player page.
OPXY_STOCK_AT(kPlayerController, 8400d320);
/// Stock address for instrument page in this firmware profile.
OPXY_STOCK_AT(kInstrumentPage, 080238bc);
/// @brief Read the current GUI controller, including during screen changes.
/// @return The foreground controller's vtable, or zero while the stack is empty.
inline u32 top_controller_vtable() {
    const auto* top = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    return top ? *top : 0;
}
// Stock's held-key list survives encoder turns; its separate pending-click
// flag does not. A turn while held suppresses the release's click action.
/// @brief Stock's held-key list survives encoder turns; its separate pending-click flag does not.
/// @param encoder Physical control position before parameter remapping.
/// @return True when `encoder < 4 && stock<u32(u32)>(0x8d5b7d7c)(10 + encoder) != 0`.
inline bool encoder_held(u32 encoder) {
    return encoder < 4 && stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(10 + encoder) != 0;
}
/// @brief The stored pad record of a track's key, or null.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @return Pointer into the storage used for stock.
inline void* pad_region(u32 track, u32 key) {
    u32 scratch;
    return stock<void*(u32, u32, u32*, u32)>(OPXY_STOCK(8d58926c))(track, key, &scratch, 0);
}
// The key stock's instrument controller hands its per-key editor (8c0b1344,
// 8c0b1448..8c0b1454): the key it holds for editing at 0x8400dfc8 (a held or
// Shift-selected pad, 8c0b29ce), or, when that is -1 (each page or track change
// sets it so, 8c0b1a04, 8c091d92), the track's last played key (8d4d6cb0, a
// byte at 0x080379f0 + track that every note start sets, sequenced notes too,
// 8d595838), which the turn then latches there (8c0b1678). Stock's dbox page
// shows the same key (8d530724, 8d52d7c8). The track's selected key (8d4d6c98, a
// byte at 0x08037a00 + track) is the last key played from the GUI (8d59429a).
/// Stock address for drum edit key in this firmware profile.
OPXY_STOCK_AT(kDrumEditKey, 8400dfc8);
/// @brief Resolve drum held key for stock.
/// @return Held edit key, at least 128 if no key is held.
inline u32 drum_held_key() { return word(kDrumEditKey); }
/// @brief Resolve drum played key for stock.
/// @param track Zero-based stock track index.
/// @return Last pad key triggered on the requested track.
inline u32 drum_played_key(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d4d6cb0))(track); }
/// Stock's GUI getter of a track's control parameter vector: {stock, begin, end}, eight Q31 words from begin
///     (the screen's controls and a kit's track offsets).
struct TrackParameters {
    u32 stock0; /**< Uninterpreted bytes preserving the stock field offsets. */
    u32 begin, /**< First address in the range. */
        end; /**< Exclusive upper bound of the range. */
};
/// @brief Track parameters during stock.
/// @param track Zero-based stock track index.
/// @return Pointer into the storage used for stock.
inline const TrackParameters* track_parameters(u32 track) {
    return stock<const TrackParameters*(u32)>(OPXY_STOCK(8d4d72a8))(track);
}
/// @brief Resolve drum selected key for stock.
/// @param track Zero-based stock track index.
/// @return Currently selected pad key on the requested track.
inline u32 drum_selected_key(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d4d6c98))(track); }
// An owned kit's key, which its screen, Shift row and locks show and its
// per-key edits change: the held key, else the selected one. The SDK never
// writes the held key: on an owned kit's track the turn's fallback to the last
// played key (8c0b14b4) gives the selected key instead and its latch
// (8c0b167a) keeps -1 (DrumValuesStock.cpp), so only a pad held or
// Shift-selected is held, and a turn edits the key the screen shows.
/// @brief An owned kit's key, which its screen, Shift row and locks show and its per-key edits change: the
///     held key, else the selected one.
/// @param track Zero-based stock track index.
/// @return Held key if available, otherwise the selected pad.
inline u32 drum_edit_key(u32 track) {
    const u32 held = drum_held_key();
    return held < 128 ? held : drum_selected_key(track);
}
/// @brief Set text during stock.
/// @param node Retained artwork element.
/// @param text Character input for this operation.
inline void set_text(void* node, const char* text) { stock<void(void*, const char*)>(OPXY_STOCK(8d6011f0))(node, text); }
/// @brief Find node during stock.
/// @param page Assigned firmware screen number.
/// @param id Identifier used to resolve the registered entry.
/// @return Pointer into the storage used for stock.
inline void* find_node(void* page, const char* id) { return stock<void*(void*, const char*, u32)>(OPXY_STOCK(8d520308))(page, id, 1); }
}}
