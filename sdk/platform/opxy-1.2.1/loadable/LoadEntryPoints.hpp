/// @file
/// @brief The functions stock and the SDK's tables call for one slot, as many as there are slots.
///
/// Stock calls a machine's callbacks without saying whose they are. So each slot has a few
/// instructions of its own for each, which the loader writes: they add the slot after the arguments
/// and go on in the function all slots share.
#pragma once

#include <opxy/types.hpp>

#include "../player/Players.hpp"
#include "../track/TrackControl.hpp"
#include "LoadStock.hpp"

namespace {
// BEGIN entry point
template <class F> struct EntryPoint;
/// One slot's own function.
/// @tparam R What it returns.
/// @tparam A Its arguments: at most three words, so the slot is in the next register, or for three
/// in the first word past the registers.
template <class R, class... A> struct EntryPoint<R(A...)> {
    static_assert(sizeof...(A) <= 3, "The slot is the fourth argument at most");
    /// Its instructions.
    opxy::u16 code[sizeof...(A) < 3 ? 9 : 15];

    /// Write them. They run once the caches are told (entriesStart).
    /// @param shared The function all slots share, which takes the slot last.
    /// @param k The slot.
    void write(R (*shared)(A..., u32), u32 k)
    {
        const u32 to = static_cast<u32>(reinterpret_cast<Address>(shared));
        const u32 at = sizeof...(A);
        opxy::u16* next = code;
        const auto put = [&next](u32 half) {
            *next++ = static_cast<opxy::u16>(half);
        };
        // Rn.L = k; Rn.H = k; P2.L = to; P2.H = to. P2 is free at a call, as for a part's veneers.
        put(0xe100 + at), put(k), put(0xe140 + at), put(k >> 16);
        put(0xe10a), put(to), put(0xe14a), put(to >> 16);
        if (at < 3) {
            put(0x0052); // JUMP (P2)
            return;
        }
        put(0xe800), put(4); // LINK 16
        put(0xb0f3);         // [SP + 12] = R3
        put(0x0062);         // CALL (P2)
        put(0xe801), put(0); // UNLINK
        put(0x0010);         // RTS
    }
    /// @return It, as the tables have it.
    R (*at())(A...)
    {
        return reinterpret_cast<R (*)(A...)>(reinterpret_cast<Address>(code));
    }
};
// END entry point
/// A slot's functions, in the slot block.
struct EntryPoints {
    /// Its row in the player table (playerAt).
    EntryPoint<const opxy::platform::Player*()> player;
    /// Its stand-in player's save (waitingSave).
    EntryPoint<u32(const void*, u8*, u32)> waitingSave;
    /// Its stand-in player's load (waitingLoad).
    EntryPoint<bool(void*, const u8*, u32)> waitingLoad;
    /// Its engine's or effect's factory (factoryOf).
    EntryPoint<void*(u32, u32)> factory;
    /// Whether its record and page are in place (readyOf).
    EntryPoint<int()> ready;
    /// Whether its record is (recordReadyOf), for the LFO row, which the audio processor reads too.
    EntryPoint<int()> recordReady;
    /// Its parameters' names (nameOf).
    EntryPoint<const char*(u32)> name;
    /// Its values as text (formatOf).
    EntryPoint<bool(u32, opxy::i32, char*)> format;
    /// Its controller's reset (controlResetFor).
    EntryPoint<void(u32)> controlReset;
    /// Its controller's tick (controlFor).
    EntryPoint<void(u32, const opxy::control::Input*, opxy::control::Overlay*)> control;
    /// Its controller's save (controlSaveFor).
    EntryPoint<u32(unsigned char*)> controlSave;
    /// Its controller's load (controlLoadFor).
    EntryPoint<void(const unsigned char*, u32)> controlLoad;
};
/// Those of the numbers no slot has, until there is a slot block.
EntryPoints no_slot_entries;
/// Each slot's, and one more for the numbers past them (startRecords).
EntryPoints* entries = &no_slot_entries;
} // namespace
