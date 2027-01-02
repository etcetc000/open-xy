/// @file
/// @brief Stereo output spool, for the DSP task and its worker.
#pragma once
#include <opxy/types.hpp>

namespace output_take {
using opxy::i32;
using opxy::u32;
/// Unsigned storage octet.
using Byte = unsigned char;
/// Sampling rate in Hz.
constexpr u32 kRate = 44100;
/// Frames per audio callback.
constexpr u32 kFrames = 64;
/// Bytes per stereo PCM24 frame.
constexpr u32 kFrameBytes = 6;
/// Bytes per packed output block.
constexpr u32 kBlockBytes = kFrames * kFrameBytes;
/// Largest whole-block payload below the signed 2 GiB file limit.
constexpr u32 kMaxBlocks = (0x7fffffffu - 44u) / kBlockBytes;

/// Interleaved signed PCM24 little endian. Input is two Q31 planes.
/// Unsigned shifts preserve the high 24 bits including the sign bit.
/// @param out Destination of 384 bytes.
/// @param left Left plane of 64 Q31 samples.
/// @param right Right plane of 64 Q31 samples.
inline void pack(Byte* out, const volatile u32* left, const volatile u32* right)
{
    for (u32 n = 0; n < kFrames; ++n) {
        const u32 l = left[n];
        const u32 r = right[n];
        *out++ = l >> 8;
        *out++ = l >> 16;
        *out++ = l >> 24;
        *out++ = r >> 8;
        *out++ = r >> 16;
        *out++ = r >> 24;
    }
}

/// Make a PCM WAV header for a whole number of 64-frame blocks.
/// @param h Destination of 44 bytes.
/// @param blocks Payload blocks up to kMaxBlocks.
inline void wave(Byte* h, u32 blocks)
{
    const u32 bytes = blocks * kBlockBytes;
    const u32 words[] = {0x46464952, 36 + bytes,          0x45564157, 0x20746d66, 16,   0x00020001,
                         kRate,      kRate * kFrameBytes, 0x00180006, 0x61746164, bytes};
    for (u32 word : words) {
        for (u32 n = 0; n < 4; ++n) {
            *h++ = word >> (8 * n);
        }
    }
}

/// Writer lifecycle, observed through the shared state counter.
enum State : u32 {
    Idle,     ///< Unused.
    Running,  ///< Accept audio.
    Stopping, ///< Stop requested.
    Drained,  ///< Producer stopped.
    Overflow, ///< Ring exhausted.
    Limit,    ///< File limit reached.
    Failed,   ///< Storage failure.
    Saved,    ///< Published file.
    Partial,  ///< Incomplete file.
};

/// Single audio producer, one writer. Word provides acquire load / release
/// store. A platform must guarantee coherent payloads across that handoff.
/// File::writeAt writes exactly the requested bytes or fails, on writer only.
/// Use a fresh zero-initialized Take per file. Never recycle until quiescent.
template <class Word, u32 Slots = 2048> struct Take {
    static_assert(Slots && !(Slots & (Slots - 1)), "ring size must be a power of two");
    /// Writer lifecycle.
    Word state{};
    /// Producer block index.
    Word head{};
    /// Consumer block index.
    Word tail{};
    /// Stop request flag.
    Word stop{};
    /// One PCM block per slot, shared exclusively with playback when idle.
    Byte data[Slots][kBlockBytes]{};
    /// Number of blocks committed by the worker.
    u32 written = 0;
    /// Whether the worker has closed the file.
    bool closed = false;

    /// Writer only. File is already exclusively created as an incomplete take.
    /// @param file Worker-owned output.
    /// @return True once the placeholder header is written.
    template <class File> bool begin(File& file)
    {
        if (state.load() != Idle) {
            return false;
        }
        Byte h[44];
        wave(h, 0);
        if (!file.writeAt(0, h, 44)) {
            file.close();
            closed = true;
            state.store(Failed);
            return false;
        }
        state.store(Running);
        return true;
    }

    /// Control side, independent of sequencer transport.
    void requestStop()
    {
        if (state.load() == Running) {
            stop.store(1);
        }
    }
    /// @return Published phase with any pending stop reflected.
    State status() const
    {
        const auto s = static_cast<State>(state.load());
        return s == Running && stop.load() ? Stopping : s;
    }

    /// Audio thread only, bounded copy. A stop is acknowledged between blocks.
    /// @param left Main left plane, 64 signed Q31 samples.
    /// @param right Main right plane of equal size.
    void audio(const volatile u32* left, const volatile u32* right)
    {
        if (state.load() != Running) {
            return;
        }
        if (stop.load()) {
            state.store(Drained);
            return;
        }
        const u32 h = head.load();
        if (h == kMaxBlocks) {
            state.store(Limit);
            return;
        }
        if (h - tail.load() >= Slots) {
            state.store(Overflow);
            return;
        }
        pack(data[h & (Slots - 1)], left, right);
        head.store(h + 1);
    }

    /// Writer thread only. Batch contiguous blocks, at most 24 KiB per call.
    /// On a failed write request an audio stop, then close only after ack.
    bool ioError = false;
    /// @param file Active worker file, closed after the final block.
    template <class File> void pump(File& file)
    {
        const u32 s = state.load();
        if (s == Idle || closed) {
            return;
        }
        const u32 available = head.load() - written;
        if (!ioError && available) {
            const u32 start = written & (Slots - 1);
            u32 count = available < 64 ? available : 64;
            if (count > Slots - start) {
                count = Slots - start;
            }
            const Byte* base = reinterpret_cast<const Byte*>(&data);
            if (!file.writeAt(44 + written * kBlockBytes,
                              base + static_cast<__SIZE_TYPE__>(start) * kBlockBytes,
                              count * kBlockBytes)) {
                ioError = true;
                stop.store(1);
                return;
            }
            written += count;
            tail.store(written);
            return;
        }
        if (s == Running) {
            return;
        }
        Byte h[44];
        wave(h, written);
        const bool sealed = file.writeAt(0, h, 44);
        const bool complete = file.close();
        closed = true;
        if (!sealed || !complete || ioError) {
            state.store(Failed);
        } else if ((s != Drained && s != Limit) || !written) {
            state.store(Partial);
        } else {
            state.store(file.publish() ? Saved : Failed);
        }
    }
};
} // namespace output_take
