/// @file
/// @brief Offline consumer for Open-XY player plans. No output dispatcher or live player state.
#pragma once
#include <opxy/player.hpp>

#include "PlayerPattern.hpp"

namespace opxy::platform::sequence {
/// @brief Reproduce the SDK's eight root records, pitch deduplication and Add/Replace updates.
struct Dry {
    /// One scheduled tone before release.
    struct Voice {
        u32 start;     ///< Time in ticks when the delayed tone sounded.
        u16 delay;     ///< Remaining player clocks before this voice starts.
        u8 pitch;      ///< MIDI key number.
        u8 velocity;   ///< MIDI note-on intensity.
        bool sounding; ///< True after the delay has elapsed.
    };
    /// Plans belonging to one held input.
    struct Root {
        u32 key;                         ///< MIDI root owning this plan.
        u32 count;                       ///< Number of valid entries in the associated fixed array.
        Voice voices[player::max_tones]; ///< Scheduled and sounding tones for the root.
    };
    Root active[8]; ///< Fixed bank of player records indexed by admission order.
    u32 now;        ///< Current simulation time in pattern ticks.
    u32 loop;       ///< Duration of one pattern in track ticks.
    Phrase* output; ///< Borrowed destination valid until completion or cancellation.
    Result error;   ///< First planning error or Pending.

    /// @brief Begin a new plan with an empty voice bank.
    /// @param out Output sequence valid for this pass.
    /// @param duration Pattern length in track ticks.
    void reset(Phrase& out, u32 duration)
    {
        for (auto& r : active) {
            r.count = 0;
        }
        output = &out;
        loop = duration;
        now = 0;
        error = Result::Pending;
    }

    /// @brief Close all sounding voices belonging to one root.
    /// @param r Root whose sounding tones will end.
    void finish(Root& r)
    {
        for (u32 j = 0; j < r.count && !error; ++j) {
            const auto& v = r.voices[j];
            if (!v.sounding || v.start >= now || v.start >= loop) {
                continue;
            }
            error = output->addGenerated(
                {static_cast<i32>(v.start), now - v.start, v.pitch, v.velocity, 0, 0});
        }
        r.count = 0;
    }

    /// @brief Close a released input's plan.
    /// @param key MIDI root of the plan.
    void end(u32 key)
    {
        for (auto& r : active) {
            if (r.count && r.key == key) {
                finish(r);
            }
        }
    }

    /// @brief Test for scheduled or sounding tones.
    /// @return True while any voice remains active.
    bool busy() const
    {
        for (const auto& r : active) {
            if (r.count) {
                return true;
            }
        }
        return false;
    }

    /// @brief Plan one root without audible dispatch.
    /// @param key MIDI root of the plan.
    /// @param plan Bounded player plan.
    /// @param update True for a plan update on an existing root.
    /// @param add Append instead of replacing.
    void plan(u32 key, const player::Plan& plan, bool update, bool add)
    {
        if (error || (!update && !plan.count)) {
            return;
        }
        if (key > 127 || plan.count > player::max_tones) {
            error = Result::InvalidPlayer;
            return;
        }
        Root* match = nullptr;
        Root* empty = nullptr;
        for (auto& r : active) {
            if (!r.count) {
                empty = &r;
            } else if (r.key == key) {
                match = &r;
            }
        }
        if (!match && update) {
            return;
        }
        if (match && !add) {
            finish(*match);
        }
        if (!plan.count) {
            return;
        }
        auto* root = match ? match : empty;
        if (!root) {
            // Match SDK player_store. Keep the eight active roots and drop only
            // this plan. A subsequent update cannot create a missing root.
            return;
        }
        root->key = key;
        for (u32 i = 0; i < plan.count; ++i) {
            const auto& t = plan.tones[i];
            bool exists = false;
            for (u32 j = 0; j < root->count; ++j) {
                if (root->voices[j].pitch == t.pitch) {
                    exists = true;
                }
            }
            if (exists) {
                continue;
            }
            if (root->count == player::max_tones || t.pitch >= 128 || t.velocity > 127) {
                error = Result::InvalidPlayer;
                return;
            }
            root->voices[root->count++] = {0, t.delay, t.pitch, t.velocity, false};
        }
    }

    /// @brief Invoked by the SDK bridge. A null plan closes all tones for this root.
    /// @param ctx Caller-owned context valid for this rendering pass.
    /// @param key MIDI root of the plan.
    /// @param plan Bounded player plan, null on release.
    /// @param update True for a plan update on an existing root.
    /// @param add Append instead of replacing.
    static void accept(void* ctx, u32 key, const player::Plan* plan, bool update, bool add)
    {
        auto& self = *static_cast<Dry*>(ctx);
        if (plan) {
            self.plan(key, *plan, update, add);
        } else {
            self.end(key);
        }
    }

    /// @brief Advance each voice by one player clock.
    void tick()
    {
        for (auto& root : active) {
            for (u32 i = 0; i < root.count; ++i) {
                auto& v = root.voices[i];
                if (v.sounding) {
                    continue;
                }
                if (v.delay) {
                    --v.delay;
                } else {
                    v.start = now;
                    v.sounding = true;
                }
            }
        }
    }

    Grid grid;          ///< Exact conversion between player clocks and pattern ticks.
    u32 steps;          ///< Number of player clocks in the loop.
    u32 step;           ///< Next clock to process.
    u32 first;          ///< Index of the next input onset.
    u32 closing;        ///< Cursor for the final voice flush.
    u8 down[kCapacity]; ///< Indexes of admitted roots awaiting release.
    u32 held;           ///< Number of accepted roots awaiting release.
    bool complete;      ///< True once all remaining voices have been closed.

    /// @brief Bind a private player once. No borrowed input or OS object is kept between calls.
    /// @param engine Private player adapter, valid across slices.
    /// @param source Immutable starting pattern.
    /// @param out Output sequence valid for this pass.
    /// @return Pending on success, otherwise the first refusal reason.
    template <class Engine> Result begin(Engine& engine, const Pattern& source, Phrase& out)
    {
        reset(out, source.loop);
        if (auto reason =
                engine.customStart(source.player.type, source.scale, this, accept, grid)) {
            return reason;
        }
        if (!grid.numerator || !grid.denominator) {
            return Result::InvalidPlayer;
        }
        steps = grid.next(loop);
        first = step = held = closing = 0;
        complete = false;
        // The controller slices live renders. Both paths enforce elapsed-time limits.
        return Result::Pending;
    }

    /// @brief Perform one release, press, player clock or final root flush. Ties run in that order.
    /// @param engine Private player adapter, valid across slices.
    /// @param roots BAR-adjusted notes in onset order.
    /// @return Pending on success, otherwise the first refusal reason.
    template <class Engine> Result advance(Engine& engine, const Phrase& roots)
    {
        const u32 clock = step < steps ? grid.position(step) : loop;
        const u32 press =
            first < roots.count ? static_cast<u32>(roots.notes[first].position) : loop;
        now = clock < press ? clock : press;
        u32 release = held;
        // Only scan notes which the player actually took and has not released.
        for (u32 i = 0; i < held; ++i) {
            const auto& n = roots.notes[down[i]];
            const u32 end = n.position + n.length;
            if (end < now || (end == now && release == held)) {
                release = i;
                now = end;
            }
        }
        if (now >= loop) {
            // Close generated voices in bounded groups. No more input can arrive.
            held = 0;
            finish(active[closing++]);
            complete = closing == 8;
            if (complete && !error && !output->count) {
                return Result::Unchanged;
            }
        } else if (release < held) {
            engine.customRelease(roots.notes[down[release]].pitch);
            --held;
            for (u32 i = release; i < held; ++i) {
                down[i] = down[i + 1];
            }
        } else if (now == press) {
            const auto& n = roots.notes[first];
            if (engine.customPress(n.pitch, n.velocity)) {
                down[held++] = static_cast<u8>(first);
            } else {
                // The instrument receives this gate directly. Let its tail cross loop zero.
                // Only a retrigger of this pitch should cut it short.
                error = output->add(n, true);
            }
            ++first;
        } else {
            if (!engine.customStep(busy())) {
                return Result::Interrupted;
            }
            tick();
            ++step;
        }
        return error;
    }
};
} // namespace opxy::platform::sequence
