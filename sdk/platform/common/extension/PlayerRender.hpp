/// @file
/// @brief Dry render of one pattern in track ticks.
#pragma once
#include <opxy/hardware/Facts.hpp>

#include "PlayerVoices.hpp"

namespace opxy::platform::sequence {
/// @brief Clear temporary data between renders. No edits reach the pattern on a failed render.
struct Renderer {
    Dry dry;      ///< Isolated planner for a linked player.
    Phrase roots; ///< Notes after applying BAR timing and duration.
    /// Admission and order-reset state for one sequenced root.
    struct ArpKey {
        bool held : 1;    ///< Currently in the arpeggio order.
        bool tail : 1;    ///< Carry-in retained from the preceding loop.
        bool onset : 1;   ///< Press admitted during this pass.
        bool restart : 1; ///< Order must restart after the preceding gap.
    };
    ArpKey keys[kCapacity]; ///< Per-root admission and clock state.

    /// @brief Stock 8d57d180 uses a fresh uniform draw times Shift 3 times 0.9.
    /// Store the midpoint, rounded to Q31. Split the product to avoid 32-bit overflow.
    /// @param amount BAR amount or normalized control value.
    /// @return Midpoint approximation as a Q31 word.
    static u32 staticGlide(u32 amount)
    {
        return (amount / 20) * 9 + ((amount % 20) * 9 + 10) / 20;
    }

    /// @brief A held group lasts to the next distinct onset, including across loop zero.
    /// @param loop Duration of one pattern in track ticks.
    /// @param latch Sustain until the next group of roots.
    void sustain(u32 loop, bool latch)
    {
        for (u32 i = 0; i < roots.count;) {
            u32 j = i + 1;
            while (j < roots.count && roots.notes[j].position == roots.notes[i].position) {
                ++j;
            }
            const u32 end =
                j < roots.count ? roots.notes[j].position : loop + roots.notes[0].position;
            for (; i < j; ++i) {
                auto& note = roots.notes[i];
                if (latch || (note.flags & 4)) {
                    note.length = end - note.position;
                }
            }
        }
    }

    /// @brief Admit presses in order, including carry-in from the previous loop.
    /// Stock Arpeggio takes 24 keys. Maestro's planner at 8d57d9f0 takes eight roots.
    /// @param loop Duration of one pattern in track ticks.
    template <u32 Capacity> void admitRoots(u32 loop)
    {
        for (u32 i = 0; i < roots.count; ++i) {
            keys[i] = {false, true, true, false};
        }
        if (roots.count <= Capacity) {
            return;
        }
        // A rejected press stays rejected even if another slot opens before its first pulse.
        u32 freeAt[Capacity]{};
        for (u32 pass = 0; pass < 2; ++pass) {
            for (u32 i = 0; i < roots.count; ++i) {
                const auto& note = roots.notes[i];
                const u32 at = pass * loop + note.position;
                bool accepted = false;
                for (auto& end : freeAt) {
                    if (end <= at) {
                        end = at + note.length;
                        if constexpr (Capacity == hardware::kPlayerChordRoots) {
                            // Maestro clears a released record (8d57d744) but only
                            // reclaims its slot on a player clock (8d57d8cc).
                            end = grid.position(grid.next(end));
                        }
                        accepted = true;
                        break;
                    }
                }
                if (pass) {
                    keys[i].onset = accepted;
                } else {
                    keys[i].tail = accepted;
                }
            }
        }
    }

    /// Next unit of work in a sliced render.
    enum class Phase : u8 {
        Roots,  ///< Prepare the input notes.
        Setup,  ///< Initialize the player.
        Arp,    ///< Advance the arpeggio clock.
        Chords, ///< Plan a Maestro root.
        Custom, ///< Advance a linked player.
        Done,   ///< All output is final.
    };
    Phase phase; ///< Current stage of the bounded render.
    Grid grid;   ///< Exact conversion between player clocks and pattern ticks.
    u32 index;   ///< Input or chord cursor for this stage.
    u32 gate;    ///< Effective arpeggio gate in pattern ticks.
    u32 step;    ///< Next player clock to process.
    u32 steps;   ///< Number of player clocks before the pattern boundary.
    u32 active;  ///< Number of keys currently in the order.
    bool high;   ///< At least one pitch exceeded the MIDI range.
    u32 prefix;  ///< Initial pulses revisited after an order reset.

    /// @brief Mark rests between accepted presses, independent of the arp clock.
    /// Stock resets its order after 100 ms with no held keys, including across loop zero.
    /// @param loop Duration of one pattern in track ticks.
    /// @param resetTicks Release window converted to track ticks.
    /// @return Pending on success, otherwise the first refusal reason.
    Result arpPhrases(u32 loop, u32 resetTicks)
    {
        u32 covered = 0;
        for (u32 i = 0; i < roots.count; ++i) {
            const auto& n = roots.notes[i];
            const u32 end = n.position + n.length;
            if (keys[i].tail && end > covered) {
                covered = end;
            }
        }
        u32 lastRestart = 0;
        for (u32 i = 0; i < roots.count; ++i) {
            if (!keys[i].onset) {
                continue;
            }
            const auto& n = roots.notes[i];
            const u32 at = loop + n.position;
            if (at > covered) {
                // The first press with no carry-in already starts from a clean cursor.
                if (!resetTicks && (i || covered > loop)) {
                    return Result::Interrupted;
                }
                if (at - covered >= resetTicks) {
                    keys[i].restart = true;
                    lastRestart = n.position;
                }
            }
            if (at + n.length > covered) {
                covered = at + n.length;
            }
        }
        // Start at the last reset, then visit the prefix with the same order cursor.
        // If the reset follows the final pulse, the first pulse is at zero. Rotate
        // only if the grid repeats exactly so no clock is shifted or duplicated.
        const bool repeats = steps * grid.numerator == loop * grid.denominator;
        const u32 first = repeats ? grid.next(lastRestart) : 0;
        step = prefix = first < steps ? first : 0;
        return Result::Pending;
    }

    /// @brief Advance one stock clock on the private arpeggiator.
    /// @param engine Private player adapter, valid across slices.
    /// @param source Immutable starting pattern.
    /// @param out Output sequence valid for this pass.
    /// @return Pending on success, otherwise the first refusal reason.
    template <class Engine> Result arpClock(Engine& engine, const Pattern& source, Phrase& out)
    {
        const u32 tick = grid.position(step++);
        for (u32 i = 0; i < roots.count; ++i) {
            const auto& n = roots.notes[i];
            const u32 start = n.position;
            const u32 age = tick < start ? tick + source.loop - start : tick - start;
            // A carried key can release and be struck again between two pulses.
            const bool struck = i >= index && tick >= start;
            if (keys[i].held && (age >= n.length || struck || (tick < start && !keys[i].tail))) {
                engine.release(n.pitch);
                keys[i].held = false;
                --active;
            }
        }
        // A long rest can fit between clocks. Conversely an empty clock can
        // fall inside a short rest. Neither case can be decided by active alone.
        bool restart = false;
        while (index < roots.count && static_cast<u32>(roots.notes[index].position) <= tick) {
            restart |= keys[index++].restart;
        }
        if (restart) {
            engine.idle();
        }
        // Wrap tails precede new notes in play-order mode.
        for (u32 pass = 0; pass < 2; ++pass) {
            for (u32 i = 0; i < roots.count; ++i) {
                const auto& n = roots.notes[i];
                const u32 start = n.position;
                if (keys[i].held || (tick < start) != (pass == 0) ||
                    !(pass ? keys[i].onset : keys[i].tail)) {
                    continue;
                }
                const u32 age = tick < start ? tick + source.loop - start : tick - start;
                if (age < n.length) {
                    if (!engine.press(n.pitch, n.velocity)) {
                        return Result::Interrupted;
                    }
                    ++active;
                    keys[i].held = true;
                }
            }
        }
        if (active) {
            Event n{static_cast<i32>(tick), gate, 0, 0, 0, 0};
            if (Result reason = engine.next(n.pitch, n.velocity)) {
                return reason;
            }
            // Stock 8d57cf54 skips pitches above 127 but advances the order.
            if (n.pitch >= 128) {
                high = true;
                return Result::Pending;
            }
            if (!n.velocity || n.velocity > 127) {
                return Result::InvalidPlayer;
            }
            if (auto error = out.addGenerated(n)) {
                return error;
            }
        } else {
            // Skip empty clocks without advancing or resetting the octave cursor.
            const u32 next = index < roots.count ? grid.next(roots.notes[index].position) : steps;
            if (next > step) {
                step = next;
            }
        }
        return Result::Pending;
    }

    /// @brief Schedule the delayed voices of a single Maestro key.
    /// @param engine Private player adapter, valid across slices.
    /// @param source Immutable starting pattern.
    /// @param out Output sequence valid for this pass.
    /// @param i Zero-based index within the validated input.
    /// @return Pending on success, otherwise the first refusal reason.
    template <class Engine> Result chord(Engine& engine, const Pattern& source, Phrase& out, u32 i)
    {
        const auto& n = roots.notes[i];
        const u32 first = grid.next(n.position);
        const u32 end = n.position + n.length;
        const u32 count = engine.plan(n.pitch, n.velocity);
        if (!count || count > 8) {
            return Result::InvalidPlayer;
        }
        for (u32 j = 0; j < count; ++j) {
            Event tone{};
            const u32 delay = engine.tone(j, tone.pitch, tone.velocity);
            if (delay > 65535) {
                return Result::InvalidPlayer;
            }
            const u32 pos = grid.position(first + delay);
            if (pos >= end) {
                continue;
            }
            // Stock 8d59596e drops the no-note marker before project transpose.
            if (tone.pitch == 0xff) {
                continue;
            }
            if (tone.pitch >= 128) {
                // Maestro sends a byte to 8d58c418. Store the highest legal octave only
                // if it plays identically. The project transpose must stay live.
                const u32 raw = tone.pitch;
                do {
                    tone.pitch -= 12;
                } while (tone.pitch >= 128);
                if (engine.playbackPitch(raw) != engine.playbackPitch(tone.pitch)) {
                    return Result::InvalidPlayer;
                }
            }
            tone.position = static_cast<i32>(pos % source.loop);
            tone.length = end - pos;
            if (auto error = out.addGenerated(tone)) {
                return error;
            }
        }
        return Result::Pending;
    }

    /// @brief Validate metadata and reset the continuation without running any player clocks.
    /// @param source Immutable starting pattern.
    /// @param result Caller-owned replacement pattern.
    /// @return Pending on success, otherwise the first refusal reason.
    Result start(const Pattern& source, Pattern& result)
    {
        const auto& player = source.player;
        if (!source.loop || source.loop > 64 * 480 || source.scale >= 16 || source.quantize > 255 ||
            !source.length || source.length > 480 || source.phrase.count > kCapacity) {
            return Result::Unreadable;
        }
        if (player.enabled && !player.supported()) {
            return Result::Unsupported;
        }
        if (!source.phrase.count && !(player.enabled && player.custom())) {
            return Result::Unchanged;
        }
        if (!player.enabled && !source.quantize && source.length == kDefaultGate) {
            return Result::Unchanged;
        }
        result = source;
        result.player.enabled = 0;
        result.length = kDefaultGate;
        result.quantize = 0;
        result.phrase.count = 0;
        roots.count = 0;
        phase = Phase::Roots;
        index = 0;
        return Result::Pending;
    }

    /// @brief Perform one bounded unit of a dry pass. Only the controller resumes a job.
    /// @param engine Private player adapter, valid across slices.
    /// @param source Immutable starting pattern.
    /// @param result Caller-owned replacement pattern.
    /// @return Pending on success, otherwise the first refusal reason.
    template <class Engine> Result advance(Engine& engine, const Pattern& source, Pattern& result)
    {
        const auto& player = source.player;
        auto& out = result.phrase;
        if (phase == Phase::Roots && index < source.phrase.count) {
            const u32 i = index++;
            Event n = source.phrase.notes[i];
            if (n.position < -240 || n.position >= static_cast<i32>(source.loop) || !n.length ||
                n.length > source.loop || (n.flags & 2)) {
                return Result::Unreadable;
            }
            n.position = engine.quantize(n.position, source.quantize, source.scale);
            if (n.position >= static_cast<i32>(source.loop)) {
                n.position -= source.loop;
            }
            if (n.length == kDefaultGate) {
                n.length = source.length;
            }
            if (player.enabled && n.position < 0) {
                n.position += source.loop;
            }
            // Quantization can collapse two distinct keys onto the same tick.
            // Keep player inputs distinct until their hold and tie lengths are known.
            return roots.add(n, false, !player.enabled && source.quantize);
        }
        if (phase == Phase::Roots) {
            phase = Phase::Setup;
        }
        if (phase == Phase::Setup) {
            index = 0;
            if (!player.enabled) {
                out = roots;
                phase = Phase::Done;
                return Result::Pending;
            }
            if (player.custom()) {
                phase = Phase::Custom;
                return dry.begin(engine, source, out);
            }
            sustain(source.loop, player.type == kHold || player.words[3] >= 0x40000000u);
            if (player.type == kHold) {
                roots.resolveRetriggers(source.loop);
                out = roots;
                for (u32 i = 0; i < out.count; ++i) {
                    out.notes[i].flags = 0;
                }
                phase = Phase::Done;
                return Result::Pending;
            }
            grid = engine.begin(player, source.scale);
            if (!grid.numerator || !grid.denominator) {
                return Result::InvalidPlayer;
            }
            if (player.type == kArpeggio) {
                roots.resolveRetriggers(source.loop);
                gate = engine.gate(player.words[4]);
                if (!gate) {
                    return Result::InvalidPlayer;
                }
                high = false;
                active = step = 0;
                steps = grid.next(source.loop);
                admitRoots<hardware::kPlayerArpKeys>(source.loop);
                if (auto error = arpPhrases(source.loop, engine.arpResetTicks())) {
                    return error;
                }
                phase = Phase::Arp;
            } else {
                admitRoots<hardware::kPlayerChordRoots>(source.loop);
                phase = Phase::Chords;
            }
            return Result::Pending;
        }
        if (phase == Phase::Custom) {
            if (auto error = dry.advance(engine, roots)) {
                return error;
            }
            if (dry.complete) {
                out.resolveRetriggers(source.loop);
                phase = Phase::Done;
            }
            return Result::Pending;
        }
        if (phase == Phase::Arp) {
            if (prefix && step >= steps) {
                steps = prefix;
                step = prefix = index = 0;
            }
            if (step < steps && grid.position(step) < source.loop) {
                return arpClock(engine, source, out);
            }
            // Only a successful, audible stock Arpeggio pass owns this edit.
            if (out.count && source.glide.available && player.words[6]) {
                result.glide.value = staticGlide(player.words[6]);
            }
            if (high && !out.count) {
                // A completed, wholly out-of-range arp is an intentional silent print.
                phase = Phase::Done;
                return Result::Pending;
            }
        } else if (phase == Phase::Chords && index < roots.count) {
            const u32 root = index++;
            return keys[root].onset ? chord(engine, source, out, root) : Result::Pending;
        }
        // Insertion trims adjacent voices, but the final gate can cross the first
        // matching pitch in the next pass, or even exceed a whole short loop.
        out.resolveRetriggers(source.loop);
        phase = Phase::Done;
        return out.count ? Result::Pending : Result::Unchanged;
    }

    /// @brief Test completion of the current render.
    /// @return True after the last player clock and voice flush.
    bool done() const
    {
        return phase == Phase::Done;
    }

    /// @brief Complete the same state machine synchronously when transport is stopped.
    /// @param engine Private player adapter, valid across slices.
    /// @param source Immutable starting pattern.
    /// @param result Caller-owned replacement pattern.
    /// @return Pending on success, otherwise the first refusal reason.
    template <class Engine> Result render(Engine& engine, const Pattern& source, Pattern& result)
    {
        const u32 began = engine.now();
        if (auto error = start(source, result)) {
            return error;
        }
        while (!done()) {
            if (auto error = advance(engine, source, result)) {
                return error;
            }
            if (engine.now() - began >= 80000) {
                return Result::Interrupted;
            }
        }
        return Result::Pending;
    }
};
} // namespace opxy::platform::sequence
