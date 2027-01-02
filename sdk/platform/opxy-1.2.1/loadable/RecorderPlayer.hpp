/// @file
/// @brief Worker-side take selection and streamed playback.
#pragma once
#include "RecorderState.hpp"
namespace recorder_io {
/// Control opcodes carried by the loader channel.
enum Command : u32 {
    EndTake,    ///< Stop recording.
    StartTake,  ///< Begin recording.
    Browse,     ///< Inspect the current take.
    PlayPause,  ///< Toggle playback.
    RewindTake, ///< Stop and rewind.
    Previous,   ///< Previous take.
    NextTake,   ///< Next take.
    Back,       ///< Seek backward.
    Ahead,      ///< Seek forward.
    SetLevel,   ///< Set playback level.
    EraseTake,  ///< Remove the explicitly confirmed stopped take.
};
/// Session-only level in percent on GUI. The audio side reads a Q8 amplitude.
constexpr u32 kInitialPercent = 12;
/// Playback volume in whole percent.
static u32 percent = kInitialPercent;
/// True until the latest volume is queued.
static bool levelDirty;
/// Playback gain in Q8, 0 to 256.
static volatile u32 targetGain = (kInitialPercent * 256 + 50) / 100;
/// Audio playback enable.
static Word output;
/// Playback position in blocks.
static Word cursor;
/// Published end of buffered blocks.
static Word available;
/// Stop request to the output consumer.
static Word halt;
/// Selected take number.
static u32 selected;
/// Length in blocks.
static u32 blocks;
/// Worker write position in blocks.
static u32 filled;
/// Pending transport opcode.
static u32 task;
/// Seek magnitude in seconds.
static u32 taskSteps;
/// Worker-owned input or null.
static File* source;
/// Take number bitmap indexed by groups of 32.
static u32 catalog[313]; // 10,000 bits, including unused zero
/// Whether to resume playback after seeking.
static bool resumed;

/// Validate the complete fixed PCM header emitted by OutputTake, in read-only mode.
/// @param number Take number from 1 through 9999.
/// @param length Receives length in blocks on success.
/// @return Open stream after its header, or null.
static File* inspect(u32 number, u32& length)
{
    Disk reader{};
    reader.number = number;
    reader.name(reader.path, "/mix.wav");
    File* f = fileOpen(reader.path, "rb");
    if (!f) {
        return nullptr;
    }
    u8 h[44];
    u8 expected[44];
    if (fileRead(h, 1, 44, f) == 44) {
        const u32 bytes = h[40] | u32(h[41]) << 8 | u32(h[42]) << 16 | u32(h[43]) << 24;
        const u32 count = bytes / output_take::kBlockBytes;
        if (count && count <= output_take::kMaxBlocks) {
            output_take::wave(expected, count);
            u32 i = 0;
            while (i < 44 && h[i] == expected[i]) {
                ++i;
            }
            if (i == 44) {
                length = count;
                return f;
            }
        }
    }
    fileClose(f);
    return nullptr;
}
/// Only names matching takeNNNN can enter the index. Skip partial takes on selection.
static void scan()
{
    for (auto& bits : catalog) {
        bits = 0;
    }
    void* dir = folderOpen("/fat32/album");
    if (!dir) {
        return;
    }
    for (const char* s; (s = folderNext(dir));) {
        if ((s[0] | 32) != 't' || (s[1] | 32) != 'a' || (s[2] | 32) != 'k' || (s[3] | 32) != 'e') {
            continue;
        }
        u32 n = 0;
        u32 i = 4;
        for (; i < 8 && s[i] >= '0' && s[i] <= '9'; ++i) {
            n = n * 10 + s[i] - '0';
        }
        if (i == 8 && !s[i] && n) {
            catalog[n / 32] |= 1u << (n % 32);
        }
    }
    folderClose(dir);
}
/// Next take number to inspect.
static u32 candidate;
/// Candidates left before wrapping.
static u32 remaining;
/// Inspect at most one matching take per worker job.
static void locate()
{
    while (remaining) {
        --remaining;
        candidate = task == NextTake ? (candidate >= 9999 ? 1 : candidate + 1)
                                     : (candidate <= 1 ? 9999 : candidate - 1);
        const u32 mask = 1u << (candidate % 32);
        if (!(catalog[candidate / 32] & mask)) {
            continue;
        }
        u32 n = 0;
        if (File* f = inspect(candidate, n)) {
            fileClose(f);
            if (candidate != selected || n != blocks || task != Browse) {
                cursor.store(0);
            }
            blocks = n;
            selected = candidate;
            phase = Stopped;
            task = 0;
        } else {
            catalog[candidate / 32] &= ~mask;
            if (!remaining) {
                break;
            }
        }
        return;
    }
    selected = blocks = task = 0;
    cursor.store(0);
    phase = Empty;
}
/// Reuse recording storage only after the output consumer has acknowledged a stop.
static void closeSource()
{
    if (source) {
        fileClose(source);
    }
    source = nullptr;
}
/// Fill contiguous 64-frame blocks, bounded to 24 KiB per worker dispatch.
static void refill()
{
    u32 count = blocks - filled;
    const u32 slot = filled & 2047;
    if (count > 64) {
        count = 64;
    }
    if (count > 2048 - slot) {
        count = 2048 - slot;
    }
    u8* dst = reinterpret_cast<u8*>(&engine->data) +
              static_cast<__SIZE_TYPE__>(slot) * output_take::kBlockBytes;
    for (u32 bytes = count * output_take::kBlockBytes; bytes;) {
        const u32 n = bytes > 6144 ? 6144 : bytes;
        if (fileRead(dst, 1, n, source) != n) {
            closeSource();
            halt.store(1);
            phase = ReadError;
            return;
        }
        dst += n;
        bytes -= n;
    }
    filled += count;
    available.store(filled);
    if (phase == Buffering && (filled == blocks || filled - cursor.load() >= 128)) {
        phase = Playing;
        output.store(1);
    }
}
/// Worker only. Match the confirmed ID and revalidate the header and duration.
/// Only the finished WAV is removed. Never unlink the folder or a partial file.
/// @return True only after a successful unlink.
static bool eraseSelected()
{
    if (!selected || selected > 9999 || selected != taskSteps || !blocks || active ||
        phase != Stopped || source || output.load()) {
        return false;
    }
    u32 count = 0;
    File* f = inspect(selected, count);
    if (!f) {
        return false;
    }
    fileClose(f);
    Disk target{};
    target.number = selected;
    target.name(target.path, "/mix.wav");
    return count == blocks && fileUnlink(target.path);
}
/// Worker only. The audio side owns cursor until output returns to zero.
static void playWork()
{
    if (task) {
        if (task == EraseTake) {
            if (!eraseSelected()) {
                task = 0;
                phase = DeleteFailed;
                halt.store(0);
                return;
            }
            task = Previous;
            remaining = 0;
        }
        closeSource();
        halt.store(0);
        if (task == Browse || task == Previous || task == NextTake) {
            if (!remaining) {
                scan();
                candidate = task == Browse ? (selected ? selected + 1 : 1) : selected;
                remaining = 9999;
            }
            locate();
            if (!task) {
                remaining = 0;
            }
            return;
        }
        const u32 action = task;
        task = 0;
        if (!selected || !blocks) {
            phase = Empty;
            return;
        }
        if (action == RewindTake) {
            cursor.store(0);
            phase = Stopped;
            return;
        }
        if (action == PlayPause && resumed) {
            phase = Paused;
            return;
        }
        u32 pos = cursor.load();
        if (action == Ahead || action == Back) {
            const u32 delta = taskSteps * 44100 / 64;
            pos = action == Back ? (pos > delta ? pos - delta : 0)
                                 : (pos + delta >= blocks ? blocks - 1 : pos + delta);
            cursor.store(pos);
            if (!resumed) {
                phase = Paused;
                return;
            }
        }
        if (!outputLive) {
            phase = Unavailable;
            return;
        }
        if (!engine) {
            engine = static_cast<Engine*>(heapKeep(sizeof(Engine)));
        }
        if (!engine) {
            phase = ReadError;
            return;
        }
        u32 length = 0;
        source = inspect(selected, length);
        if (pos >= blocks) {
            pos = 0;
        }
        if (!source || length != blocks ||
            (pos && stock<int(File*, u32, u32)>(OPXY_STOCK(8fed06cc))(
                        source, 44 + pos * output_take::kBlockBytes, 0))) {
            closeSource();
            phase = ReadError;
            return;
        }
        cursor.store(pos);
        filled = pos;
        available.store(pos);
        phase = Buffering;
    }
    if (phase == Playing && !output.load()) {
        closeSource();
        if (cursor.load() == blocks) {
            cursor.store(0);
            phase = Stopped;
        } else {
            phase = Underrun;
        }
        return;
    }
    refill();
}
/// @return True when a command or refill needs worker time.
static bool playDue()
{
    if (task) {
        return !output.load();
    }
    if (phase == Buffering) {
        return true;
    }
    if (phase != Playing) {
        return false;
    }
    return !output.load() || (filled < blocks && filled - cursor.load() <= 1984);
}
/// Signed PCM24 times Q8 (0..256) to Q31 with saturating live-bus addition.
/// @param dry Q31 monitor sample bits.
/// @param p Three little-endian PCM bytes.
/// @param gain Q8 amplitude, 0 through 256.
/// @return Saturated Q31 result bits.
static inline u32 mixSample(u32 dry, const u8* p, u32 gain)
{
    const u32 bits = (u32(p[0]) << 8) | (u32(p[1]) << 16) | (u32(p[2]) << 24);
    const u32 wet = u32((opxy::i32(bits) >> 8) * opxy::i32(gain));
    const u32 sum = dry + wet;
    if (((dry ^ sum) & (wet ^ sum)) >> 31) {
        return (dry >> 31) ? 0x80000000u : 0x7fffffffu;
    }
    return sum;
}
/// Audio only, one 64-frame Q31 interleaved block after the stock master
/// dynamics. Slew gain over the block, including mute, start and stop.
/// @param stereo In-place monitor buffer of 64 frame pairs.
static void render(opxy::i32* stereo)
{
    if (!output.value) {
        return;
    }
    barrier();
    const u32 pos = cursor.load();
    const u32 end = available.load();
    if (pos >= end) {
        output.store(0);
        return;
    }
    const bool last = halt.load() || pos + 1 == end;
    const u8* src = engine->data[pos & 2047];
    static u32 prior;
    const u32 target = last ? 0 : targetGain;
    for (u32 i = 0; i < 64; ++i) {
        const u32 gain = (prior * (63 - i) + target * (i + 1) + 32) >> 6;
        for (u32 ch = 0; ch < 2; ++ch) {
            const u32 j = 2 * i + ch;
            stereo[j] =
                opxy::i32(mixSample(u32(stereo[j]), src + static_cast<__SIZE_TYPE__>(3) * j, gain));
        }
    }
    prior = target;
    cursor.store(pos + 1);
    if (last) {
        output.store(0);
    }
}
} // namespace recorder_io
