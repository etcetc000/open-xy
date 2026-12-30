#pragma once
#include "PlayerTransaction.hpp"

using namespace opxy;
using namespace opxy::platform::sequence;

namespace {
/// @brief Test clock and deterministic order/chord doubles. No instrument callbacks.
struct Host {
    Pattern pattern{};
    bool running = false;
    bool refuse = false;
    bool held = false;
    bool recording = false;
    bool moved = false;
    bool failStage = false;
    u32 micros = 0;
    u32 refreshes = 0;
    u32 highNotes = 0;
    bool silent = false;
    Result arpError = Result::Pending;
    u32 writes = 0;
    u32 noteWrites = 0;
    u32 undoSnapshots = 0;
    Grid clock{120, 1};
    u32 gateTicks = 60;
    u32 voices = 3;
    u32 root = 0;
    u32 volume = 0;
    u32 keys = 0;
    u32 step = 0;
    u32 visits = 0;
    u8 pitches[24]{};
    u8 velocities[24]{};

    bool playerEnabled(const Target&) const
    {
        return pattern.player.enabled != 0;
    }
    bool available(const PlayerSettings& p) const
    {
        return p.type <= 4 || p.type == 6;
    }
    bool accepts(u32, const PlayerSettings&) const
    {
        return true;
    }
    bool stagePart(const Target& t, const Phrase& p, u32&, bool& ready) const
    {
        ready = true;
        return stage(t, p);
    }
    using Sink = void (*)(void*, u32, const player::Plan*, bool, bool);
    Sink sink{};
    void* listener{};
    u32 mode{};
    Result customStart(u32 type, u32, void* ctx, Sink cb, Grid& g)
    {
        sink = cb;
        listener = ctx;
        visits = 0;
        g = clock;
        return type == 6 ? Result::Pending : Result::Unsupported;
    }
    bool customPress(u32 pitch, u32 velocity)
    {
        if (mode == 1) {
            return false;
        }
        root = pitch;
        player::Plan plan{};
        plan.count = 2;
        plan.tones[0] = {static_cast<u8>(pitch), static_cast<u8>(velocity), 0};
        plan.tones[1] = {static_cast<u8>(pitch + 7), static_cast<u8>(velocity), 2};
        sink(listener, pitch, &plan, false, false);
        return true;
    }
    void customRelease(u32 pitch)
    {
        sink(listener, pitch, nullptr, false, false);
    }
    bool customStep(bool busy)
    {
        if (mode == 3) {
            return false;
        }
        if (mode == 2 && busy && ++visits == 5) {
            player::Plan plan{};
            plan.count = 1;
            plan.tones[0] = {72, 80, 0};
            sink(listener, root, &plan, true, false);
        }
        return true;
    }
    bool read(const Target&, Pattern& p)
    {
        p = pattern;
        return true;
    }
    bool selected(const Target&) const
    {
        return !moved;
    }
    u32 now() const
    {
        return micros;
    }
    EditState state(const Target&) const
    {
        return {running, recording ? Result::Recording : held ? Result::KeysHeld : Result::Pending};
    }
    bool stage(const Target&, const Phrase&) const
    {
        return !failStage;
    }

    Result commit(const Target&, const Pattern& old, const Pattern& next, Edit edit, bool play)
    {
        const bool notes = edit != Edit::Paste;
        if (refuse || running != play || !(old == pattern)) {
            return Result::Interrupted;
        }
        if (running && notes) {
            ++refreshes;
        }
        ++writes;
        if (notes) {
            ++noteWrites;
            if (edit == Edit::Flatten) {
                ++undoSnapshots;
            }
        }
        pattern = next;
        return Result::Pending;
    }
    static i32 quantize(i32 p, u32 amount, u32)
    {
        if (!amount) {
            return p;
        }
        const i32 nearest = ((p + 240) / 480) * 480;
        return p + (((nearest - p) * static_cast<i32>(amount + 1)) >> 8);
    }
    Grid begin(const PlayerSettings&, u32)
    {
        keys = step = visits = 0;
        return clock;
    }
    u32 gate(u32) const
    {
        return gateTicks;
    }
    u32 arpResetTicks() const
    {
        return 384; // 120 BPM, unity track scale.
    }
    void idle()
    {
        step = 0;
        ++visits;
    }
    bool press(u32 pitch, u32 velocity)
    {
        for (u32 i = 0; i < keys; ++i) {
            if (pitches[i] == pitch) {
                return false;
            }
        }
        if (keys >= 24) {
            return false;
        }
        pitches[keys] = pitch;
        velocities[keys++] = velocity;
        return true;
    }
    void release(u32 pitch)
    {
        u32 i = 0;
        while (i < keys && pitches[i] != pitch) {
            ++i;
        }
        if (i == keys) {
            return;
        }
        --keys;
        for (; i < keys; ++i) {
            pitches[i] = pitches[i + 1];
            velocities[i] = velocities[i + 1];
        }
    }
    Result next(u8& pitch, u8& velocity)
    {
        if (!keys || arpError) {
            return arpError ? arpError : Result::InvalidPlayer;
        }
        ++visits;
        pitch = step < highNotes ? 128 : pitches[step % keys];
        velocity = silent ? 0 : velocities[step % keys];
        ++step;
        return Result::Pending;
    }
    // Model 8d58c418 independently of the renderer's choice of a stored pitch.
    i32 projectTranspose = 0;
    bool drum = false;
    u32 playbackPitch(u32 pitch) const
    {
        if (drum) {
            return pitch;
        }
        const i32 shifted = static_cast<i32>(pitch) + projectTranspose;
        if (shifted > 127) {
            return 116 + (shifted - 116) % 12;
        }
        return shifted < 0 ? (shifted % 12 + 12) % 12 : shifted;
    }
    u32 plan(u32 pitch, u32 velocity)
    {
        root = pitch;
        volume = velocity;
        return voices;
    }
    u32 tone(u32 i, u8& pitch, u8& velocity)
    {
        pitch = root + 4 * i;
        velocity = volume;
        return i * 2;
    }
};

Pattern phrase(u32 type)
{
    Pattern p{};
    p.loop = 1920;
    p.scale = 3;
    p.length = kDefaultGate;
    p.player.type = type;
    p.player.enabled = type ? 1 : 0;
    p.phrase.add({0, 240, 60, 100, 0, 0}, false);
    return p;
}

inline bool same(Result a, Result b)
{
    return a == b;
}
} // namespace
