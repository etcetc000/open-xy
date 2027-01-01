/// @file
/// @brief The audio processor's slots: working towards the wanted set, and a machine leaving memory
/// once nothing can reach it.
#pragma once

#include "../drum/DrumSend.hpp"
#include "../player/Players.hpp"
#include "../runtime/Barrier.hpp"
#include "../synth/TrackStage.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadExtensions.hpp"
#include "LoadFile.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadOnChip.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStock.hpp"
#include "LoadWanted.hpp"

namespace {
/// Whether this base links the extensions' runtime; without it their parts are kitAbsent's address.
/// @return True when it does.
bool extensionsLinked()
{
    Address running = reinterpret_cast<Address>(&sdkExtensionsRunning);
    Address absent = reinterpret_cast<Address>(&kitAbsent);
    // Keeps the compiler from taking two functions' addresses to differ (as MasterBus.cpp).
    __asm__("" : "+r"(running), "+r"(absent));
    return running != absent;
}
// What the track call and stock's mixer skip (track_call.s, mixer_hooks.s): 0 nothing, as a kit
// with sends, a Drumline page or Sample Studio is active, 1 the mixer's callbacks, 2 the track
// stages too, as there are none. Call it after a change to any of them (audio role).

// BEGIN mixer bypass
/// Tell the track call and stock's mixer what they may skip (sdk_mixer_bypass), after a kit, page,
/// Sample Studio or track stage came or went (audio role).
void setMixerBypass()
{
    opxy::platform::barrier();
    const bool mixes =
        sdk_drum_send_kit_count ||
        (extensionsLinked() && (sdk_extension_parts.page || sdk_extension_parts.player));
    sdk_mixer_bypass = mixes ? 0 : sdk_track_stage_count || sdkTapeNumber() ? 1 : 2;
}

// END mixer bypass

// ---- A machine leaves memory ----
// "Unused" is the GUI role's word: for kRest no pattern of the open project named it and nothing
// brought it (followUse). It then wants it no more, and changes nothing else yet. The audio role
// still runs it, so its tails end as stock ends them, and counts all along how long nothing has
// played it. Once that is kRest without a break too, its slot goes off and its rows are hidden:
// from then on nothing new can reach the part. Its L2 copy goes (sdkL2Remove), what began before
// that ends, and no voice or send may hold one of its objects: then its memory goes, and the answer
// says resting. Only then does the GUI role take off its page, rows and controller, and its worker
// frees that part kLeaveFrames later. Whatever is unsure waits and is looked at again. Used again
// before its slot is off, it was never gone. A sample engine's analysis callbacks run in jobs of
// the worker that frees it, so none is under way then, and with its row hidden none begins. The
// results aren't in its part: they stay with their samples (SampleCache.cpp). Only the GUI role
// runs a player, so the audio role has nothing to wait for. The GUI role counts it as used while
// playerHeld.
/// How long nothing may use a machine before it leaves, in sdk_voice_ticks, on each role.
const u32 kRest = OPXY_LOAD_REST; // of sdk_voice_ticks, on each role
/// Whether a slot's part can leave memory while the device runs.
/// @param s The slot.
/// @return True for a placed one that isn't an extension's, in a build without --loadable-preload.
bool leaves(const Slot& s)
{
    // A tape machine's disk task runs in its part until the restart.
    return !kPreload && s.placed && s.pool != contract::Extensions && !s.tape;
}

// BEGIN leaving
// Stock's 27 voices (abi: stock voice allocation). A voice keeps its last object after it is free,
// and a note's start and its end before the next block are both told to that one, not to a new one.
/// @var kVoices
/// How many voices stock has.
/// @var kVoiceIndex
/// The offset of a voice's index, a byte.
/// @var kVoiceNote
/// The offset of a voice's note, a byte.
/// @var kVoiceObject
/// The offset of the address of a voice's object, a word.
/// @var kVoiceEngine
/// The offset of a voice's engine number, a word.
/// @var kVoiceFree
/// The note of a free voice.
const u32 kVoices = 27, kVoiceIndex = 0, kVoiceNote = 0x50, kVoiceObject = 0x94,
          kVoiceEngine = 0x114, kVoiceFree = 0xff;
/// For each track, of which the last two are the sends (abi: send effects): its effect's object, in
/// stock's memory, whose first word is its method table; and the effect it is to have, and the one
/// that object is.
const u32 kEffectObjects = 0x11b01d88;
/// For each track, the effect number it is to have, a word each.
OPXY_STOCK_AT(kRequestedEffects, 84042700);
/// For each track, the effect number its object is, a word each.
OPXY_STOCK_AT(kCurrentEffects, 8404cb38);
/// A word stock changes each audio block, so a change shows that a block has passed.
OPXY_STOCK_AT(kBlockFlag, 84038a1c); // another value each block
/// @var kLook
/// The time between two looks at the voices, in sdk_voice_ticks.
/// @var kDrain
/// The least time a hidden machine's part stays, in sdk_voice_ticks.
const u32 kLook = 64, kDrain = 305; // about 21 and 100 ms
/// @var passes
/// The audio role's background ticks so far.
/// @var blocks_passed
/// The audio blocks seen to pass, at most one a tick.
/// @var block_flag
/// What kBlockFlag held at the last tick.
/// @var looked_at
/// When look last read the voices, in sdk_voice_ticks.
u32 passes, blocks_passed, block_flag, looked_at;
/// Set by look when a machine is due to be hidden or freed, for sdkLoaderTick to post the job,
/// which clears it.
volatile bool leave_due;
/// Read a word of stock's memory that another task writes.
/// @param at Its address.
/// @return The word.
u32 wordAt(u32 at)
{
    return *reinterpret_cast<const volatile u32*>(atAddress(at));
}
/// Call something with each voice stock has made.
/// @tparam Each A callable taking the voice's first byte.
/// @param each What to call.
template <class Each> void eachVoice(const Each& each)
{
    for (u32 v = 0; v < kVoices; ++v) {
        const u32 at = reinterpret_cast<const volatile u32*>(stock_voice_wrappers)[v];
        if (at - 0x80000000u < 0x10000000u) {
            each(atAddress(at));
        }
    }
}
/// Whether an address is in a slot's memory.
/// @param s The slot.
/// @param at The address.
/// @return True when one of its heap blocks holds it.
bool holds(const Slot& s, u32 at)
{
    for (u32 b = 0; b < s.taken; ++b) {
        if (at - static_cast<u32>(reinterpret_cast<Address>(s.blocks[b])) < s.blockBytes[b]) {
            return true;
        }
    }
    return false;
}
/// A voice's object: the word stock keeps its address in.
/// @param voice The voice's first byte.
/// @return That word, to read or replace.
u32& objectOf(unsigned char* voice)
{
    return *reinterpret_cast<u32*>(voice + kVoiceObject);
}
/// Whether a send's object is this effect's. Stock builds the next one over it once it has faded
/// out.
/// @param s The effect's slot.
/// @return True when a track's object has its method table in the slot's memory.
bool sendsHold(const Slot& s)
{
    for (u32 t = 0; t < opxy::control::all_tracks; ++t) {
        if (const u32 object = wordAt(kEffectObjects + 4 * t)) {
            if (holds(s, wordAt(object))) {
                return true;
            }
        }
    }
    return false;
}
/// The engine and the object of each voice that sounds, read once for all slots.
struct Sounding {
    /// @var count
    /// How many voices sound.
    /// @var engine
    /// Each one's engine number.
    /// @var object
    /// The address of each one's object.
    u32 count, engine[kVoices], object[kVoices];
};
/// Read which voices sound.
/// @param v Receives them.
void readVoices(Sounding& v)
{
    v.count = 0;
    eachVoice([&](unsigned char* voice) {
        if (voice[kVoiceNote] == kVoiceFree) {
            return;
        }
        v.engine[v.count] = *reinterpret_cast<const u32*>(voice + kVoiceEngine);
        v.object[v.count++] = objectOf(voice);
    });
}
/// Whether a sounding voice has this engine, or a send this effect, its fade included. The engine
/// words of the tracks (11b01d48) don't count: stock leaves one as it was when another engine is
/// chosen, until that one's first note.
/// @param s The slot.
/// @param voices The sounding voices.
/// @return True when stock can still play the machine; false for a player, which the audio role
/// never runs.
bool inUse(const Slot& s, const Sounding& voices)
{
    if (s.pool == contract::Players) {
        return false; // its number can be an engine's too
    }
    if (s.pool == contract::Effects) {
        const u32 requested = static_cast<u32>(static_cast<Address>(kRequestedEffects));
        const u32 current = static_cast<u32>(static_cast<Address>(kCurrentEffects));
        for (u32 t = 0; t < opxy::control::all_tracks; ++t) {
            if (wordAt(requested + 4 * t) == s.number || wordAt(current + 4 * t) == s.number) {
                return true;
            }
        }
#ifdef OPXY_FX_CHAIN
        if (sdkFxChainUses(s.number)) {
            return true;
        }
#endif
        return sendsHold(s);
    }
    for (u32 v = 0; v < voices.count; ++v) {
        if (voices.engine[v] == s.number || holds(s, voices.object[v])) {
            return true;
        }
    }
    return false;
}
/// The audio role's tick: how long each machine has been quiet, wanted or not, and whether an
/// unwanted one is due for the worker.
/// @param now The time, in sdk_voice_ticks.
void look(u32 now)
{
    const u32 flag = wordAt(static_cast<u32>(static_cast<Address>(kBlockFlag)));
    ++passes;
    blocks_passed += flag != block_flag;
    block_flag = flag;
    if (now - looked_at < kLook) {
        return;
    }
    looked_at = now;
    Sounding voices{};
    readVoices(voices);
    for (u32 k = 0; k < slot_count; ++k) {
        Slot& s = slots[k];
        if (s.hidden) {
            leave_due = true;
        }
        if (s.hidden || !s.active || !leaves(s)) {
            continue;
        }
        if (inUse(s, voices)) {
            s.quiet = false;
        } else if (!s.quiet) {
            s.quietAt = now, s.quiet = true;
        } else if (!s.wanted && now - s.quietAt >= kRest) {
            leave_due = true;
        }
    }
}
/// On the worker, for a quiet machine: off, and nothing finds its part any more. Not one that was
/// just taken up again: a kit's voice must not lose its row while it sounds, and a send would stay
/// on the effect.
/// @param s The slot.
void hide(Slot& s)
{
    {
        const opxy::platform::InterruptsMasked masked;
        Sounding voices{};
        readVoices(voices);
        if (inUse(s, voices)) {
            return;
        }
        s.running = s.active = false;
    }
    stopMachine(s);
    setMixerBypass();
    s.quiet = false;
    s.hidden = true;
    s.hiddenAt = sdk_voice_ticks();
    s.hiddenPass = passes;
    s.hiddenBlock = blocks_passed;
}
/// Its memory, when nothing is in it: false to ask again. No task is inside the part while the
/// worker runs, unless it waits for something; the time, passes and blocks since are for that.
/// @param s The hidden slot.
/// @return True when its memory is given back.
bool leave(Slot& s)
{
    if (s.l2Entry) {
        if (sdkL2Remove(s.number, blobOf(s)->cls) != ll::kGone) {
            return false;
        }
        s.l2Entry = 0;
    }
    if (sdk_voice_ticks() - s.hiddenAt < kDrain || passes - s.hiddenPass < 2 ||
        blocks_passed - s.hiddenBlock < 3) {
        return false;
    }
    if (s.pool != contract::Players) {
        const opxy::platform::InterruptsMasked masked;
        bool held = s.pool == contract::Effects && sendsHold(s);
#ifdef OPXY_FX_CHAIN
        // One only requested waits for the part to come again, so it keeps nothing.
        held = held || (s.pool == contract::Effects &&
                        sdkFxChainUses(s.number) == opxy::platform::fx_chain::Built);
#endif
        eachVoice([&](unsigned char* voice) {
            held = held || (voice[kVoiceNote] != kVoiceFree && holds(s, objectOf(voice)));
        });
        if (held) {
            return false;
        }
        // A page's last snapshot can still be on its way from the part.
        sdkTelemetryForget(s.number, s.pool == contract::Effects);
        eachVoice([&](unsigned char* voice) {
            if (!holds(s, objectOf(voice))) {
                return;
            }
            objectOf(voice) = static_cast<u32>(
                reinterpret_cast<Address>(silentObject(isKit(s), voice[kVoiceIndex])));
        });
    }
    giveBack(s);
    s.hidden = false;
    return true;
}

// END leaving

// BEGIN work slots
// A loaded slot starts to run on the audio role, and stops: from then on a new note gets the silent
// object, and an effect newly put on a send the waiting one. Its part, rows and L2 blob stay, so
// what stock still holds of it plays on, and it can start again. An extension doesn't stop. A
// machine goes on until it can leave.
/// Start a loaded slot on the audio role: new notes and sends get the machine from here on.
/// @param s The slot, placed.
void activate(Slot& s)
{
    if (s.machine) {
        loaded::byEngine[s.number] = s.machine;
    }
    if (s.made) {
        activateMachine(s);
    }
    if (s.extension) {
        sdkExtensionsActivate(s.number);
    }
    // Its blob after its factory: the loader copies it once a track selects the machine
    // (L2Loader.cpp).
    if (s.l2 && !s.l2Entry) {
        addL2(s);
    }
    s.quiet = false;
    opxy::platform::barrier();
    s.active = true;
}
/// Stop a slot without giving its part back: new notes and sends get the stand-in, and what sounds
/// plays on. An extension goes on.
/// @param s The slot.
void rest(Slot& s)
{
    if (s.extension) {
        return;
    }
    s.running = s.active = false; // byEngine stays: the methods of its sounding voices go through it
}
/// One slot, wanted or not: its state then (LoadWanted.hpp work). One refused for now is tried
/// again whenever it is asked for.
/// @param k The slot.
/// @param wanted Whether the newest set has it.
/// @return kActive, kResting or kLeaving, or the reason it was refused.
u32 workSlot(u32 k, bool wanted)
{
    Slot& s = slots[k];
    if (s.reason) {
        return s.reason;
    }
    s.wanted = wanted;
    if (s.hidden) {
        if (!leave(s)) {
            return contract::kLeaving;
        }
        status_due = true;
        emit(put(put(put(put(put(0, "leave t=", sdk_voice_ticks()), " slot ", k), " "), s.id),
                 " heap used=", heapUsed()));
    }
    if (!wanted && s.active && leaves(s)) {
        if (s.quiet && sdk_voice_ticks() - s.quietAt >= kRest) {
            hide(s);
        }
        return contract::kLeaving;
    }
    if (wanted != s.active) {
        status_due = true;
        if (wanted) {
            s.refused = s.placed ? 0 : loadSlot(k);
            if (s.refused) {
                return s.refused;
            }
            activate(s);
        } else {
            rest(s);
        }
        const u32 line =
            put(put(put(put(0, "slot ", k), " "), s.id), s.active ? " active" : " resting");
        emit(s.l2 ? put(line, " l2-added=", s.l2Entry != 0) : line);
    }
    return s.active ? contract::kActive : contract::kResting;
}

// END work slots

/// Whether a track has an active player's object, or keeps its State or controls
/// (PlayerLifecycle.cpp). What is kept is as the player left it, and may point into its part. Stock
/// keeps nothing else of a player.
/// @param s The player's slot, placed.
/// @return True when a track still has something of the player's (GUI role).
bool playerHeld(const Slot& s)
{
    const opxy::platform::Player* const own = s.player;
    for (u32 track = 0; track < opxy::control::all_tracks; ++track) {
        const void* state;
        const opxy::i32* words;
        if (opxy::platform::player_object(track, own->vtable) ||
            opxy::platform::player_kept(track, s.number, &state, &words)) {
            return true;
        }
    }
    return false;
}
} // namespace
