/// @file
/// @brief Stereo recording on the loader worker. Only the producer touches a TX buffer.
#pragma once
#include <opxy/extension/Recorder.hpp>

#include "../runtime/Barrier.hpp"
#include "OutputTake.hpp"
#ifndef OPXY_RECORDER_TEST
#include "LoadStock.hpp"
namespace {
/// Background worker ownership shared with the loader.
extern volatile bool job_posted;
/// Keep bytes from the loader budget on the worker, or return null.
/// @param bytes Requested storage.
/// @return Allocation or null.
void* heapKeep(u32 bytes);
/// Send a bounded loader message to the other processor.
/// @param payload Borrowed message bytes.
/// @param bytes Message length.
void boardSend(const unsigned char* payload, u32 bytes);
} // namespace
#endif
namespace recorder_io {
using opxy::u32;
using opxy::u8;
using opxy::platform::barrier;
/// Aligned, same-processor counters. Publish data before its index.
struct Word {
    /// Shared aligned counter.
    volatile u32 value;
    /// @return Value before reading its associated payload.
    u32 load() const
    {
        const u32 n = value;
        barrier();
        return n;
    }
    /// @param n New value after updating the associated payload.
    void store(u32 n)
    {
        barrier();
        value = n;
    }
};
/// Recorder with a 2048-block ring.
using Engine = output_take::Take<Word>;
/// Bounded paths. Each new take owns a freshly created directory, even after a crash.
struct Disk {
    /// Exclusive worker handle or null.
    File* file;
    /// Byte cursor.
    u32 offset;
    /// Current take number, 1 through 9999.
    u32 number;
    /// Path of the incomplete take.
    char path[48];
    /// Destination after closing successfully.
    char finalName[48];
    /// Compose the ASCII take path without format or heap calls.
    /// @param out Destination of at least 48 bytes.
    /// @param suffix Empty or a fixed mix filename including the slash.
    void name(char* out, const char* suffix) const
    {
        const char* root = "/fat32/album/take";
        while (*root) {
            *out++ = *root++;
        }
        for (u32 divisor = 1000; divisor; divisor /= 10) {
            *out++ = '0' + (number / divisor) % 10;
        }
        while (*suffix) {
            *out++ = *suffix++;
        }
        *out = 0;
    }
    /// On FAT the only way in is successful directory creation. Existing takes
    /// are skipped. A failed mkdir on an absent path stops the operation.
    /// @return True when a fresh temporary file is open.
    bool open()
    {
        makeFolder("/fat32/album");
        while (number < 9999) {
            ++number;
            name(path, "");
            if (stock<int(const char*, u32)>(OPXY_STOCK(8c0bd5bc))(path, 0777) == 0) {
                name(path, "/mix.part");
                name(finalName, "/mix.wav");
                if (fileExists(path) || fileExists(finalName)) {
                    return false;
                }
                file = fileOpen(path, "wb");
                offset = 0;
                return file != nullptr;
            }
            void* existing = folderOpen(path);
            if (!existing) {
                return false;
            }
            folderClose(existing);
        }
        return false;
    }
    /// Only the final header needs a seek. Keep transfers below the loader's 8 KiB piece.
    /// @param off Absolute byte offset.
    /// @param data Borrowed source.
    /// @param count Bytes to copy.
    /// @return False on seek or short write.
    bool writeAt(u32 off, const u8* data, u32 count)
    {
        if (offset != off && stock<int(File*, u32, u32)>(OPXY_STOCK(8fed06cc))(file, off, 0)) {
            return false;
        }
        offset = off;
        while (count) {
            const u32 n = count > 6144 ? 6144 : count;
            if (fileWrite(data, 1, n, file) != n) {
                offset = ~0u;
                return false;
            }
            count -= n;
            data += n;
            offset += n;
        }
        return true;
    }
    /// @return True when the temporary file closed cleanly.
    bool close()
    {
        const int result = stock<int(File*)>(OPXY_STOCK(8fed00ae))(file);
        file = nullptr;
        return result == 0;
    }
    /// @return True when the closed file acquired its final name.
    bool publish()
    {
        return !fileExists(finalName) && fileRename(path, finalName);
    }
};

/// One outstanding GUI command. Retransmit its sequence, never a second toggle.
using namespace opxy::recorder;
/// GUI to audio command message type.
constexpr u32 kRequest = 0x41;
/// Audio to GUI status message type.
constexpr u32 kReport = 0x42;
/// Last received command.
static Word incoming;
/// Latest acknowledgement.
static Word reply;
/// Reported frame count.
static Word samples;
/// Reported take number.
static Word takeNo;
/// Packed stereo peaks.
static Word meter;
/// Most recent stereo peaks in the low two bytes.
static volatile u32 peak;
/// Command number, 1 through 255.
static u32 sequence;
/// Transmission time in ticks.
static u32 sentAt;
/// True while awaiting acknowledgement.
static bool waiting;
/// Worker file and path storage.
static Disk disk;
/// Recorder with a 2048-block ring.
/// Shared spool allocated once by the worker.
static Engine* volatile engine;
/// Capture enable.
static volatile u32 active;
/// Transmit queue readiness.
static volatile u32 outputLive;
/// Current transport phase.
static volatile u32 phase;
/// Last accepted command number.
static volatile u32 accepted;
/// Last status time in ticks.
static u32 lastReport;
/// Last reported phase.
static u32 lastPhase;
/// Last reported sequence.
static u32 lastAccepted;
/// Displayed phase.
static u32 shown;
/// Phase start in ticks.
static u32 shownSince;
/// MIX press time in ticks.
static u32 pressedAt;
/// MIX down.
static bool held;
/// Chord already used.
static bool chord;
/// Directory checked during this hold.
static bool inspected;
/// Selected length in frames.
static Word duration;
/// Bounded command FIFO.
static u32 commands[16];
/// Pending command count.
static u32 queued;
/// Read index, masked on access.
static u32 first;
/// In-flight command.
static u32 sending;
} // namespace recorder_io
