/// @file
/// @brief Worker services for live input and sample library extensions.
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::worker {
/// @brief Order memory operations before publishing a result to another task.
void barrier();
/// Capacity of the audio processor sample pool, in bytes.
constexpr u32 kPoolCapacity = 0x03f00000u;
/// Suggested free space for other sample users, in bytes.
constexpr u32 kPoolHeadroom = 8u << 20;
/// @brief Schedule work on the stock worker and return completion to the posting side.
/// @param job Worker callback.
/// @param done Completion handler on the posting side.
/// @param arg Word passed to both worker callbacks.
void post(void (*job)(u32), void (*done)(u32), u32 arg = 0);
// Files on the card, through newlib (worker side only).
/// Opaque library handle. Close after the final operation.
using File = void;
/// @brief Open a card file on the worker. Pair a successful open with fileClose.
/// @param path File location on the card.
/// @param mode Newlib access mode.
/// @return Handle to close, or null if opening failed.
File* fileOpen(const char* path, const char* mode);
/// @brief Read whole elements on the worker, allowing a short read at EOF.
/// @param to Storage for the requested elements.
/// @param size Bytes per element.
/// @param count Requested whole elements.
/// @param file Worker-side file handle.
/// @return Whole elements transferred, possibly fewer than requested.
u32 fileRead(void* to, u32 size, u32 count, File* file);
/// @brief Write whole elements on the worker. Check for a short write.
/// @param from Buffer containing the elements.
/// @param size Bytes per element.
/// @param count Requested whole elements.
/// @param file Worker-side file handle.
/// @return Whole elements transferred, possibly fewer than requested.
u32 fileWrite(const void* from, u32 size, u32 count, File* file);
/// @brief Release a card handle on the worker after the last operation.
/// @param file Worker-side file handle.
/// @return False if closing the stream or flushing buffered data failed.
bool fileClose(File* file);
/// @brief Move a card entry on the worker.
/// @param from Source for this transfer.
/// @param to Destination for this transfer.
/// @return True on a successful rename.
bool renameFile(const char* from, const char* to);
/// @brief Delete a card file on the worker.
/// @param path Card path available for the duration of this call.
/// @return True when the file was deleted.
bool removeFile(const char* path); // true when the file was deleted
/// @brief Create a directory on the card from the worker.
/// @param path Card path available for the duration of this call.
void makeFolder(const char* path);
/// @brief Check for a card path on the worker.
/// @param path File location on the card.
/// @return True when the worker can locate the path.
bool fileExists(const char* path);
/// @brief Reserve space in the audio board's sample pool.
/// @param bytes Requested storage in bytes.
/// @return Allocated block or null when the heap cannot satisfy the request.
void* poolAllocate(u32 bytes);
/// @brief Return storage previously allocated from the sample pool.
/// @param block Storage previously allocated from this pool.
void poolFree(void* block);
/// @return Current usage of the shared sample pool.
u32 poolInUse();
} // namespace opxy::worker
