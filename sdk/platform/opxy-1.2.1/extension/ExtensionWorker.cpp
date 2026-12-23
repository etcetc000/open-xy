/// @file
/// @brief Shared stock worker and card operations from the Sample Studio adapter.
#include <opxy/extension/Worker.hpp>

#include "../project/FileDelete.hpp"
#if defined(__bfin__)
#include "../runtime/Barrier.hpp"
#endif
#include "../runtime/Stock.hpp"

namespace opxy::worker {
using platform::stock;
using platform::word;
/// Sample pool mutex followed by the allocator handle.
constexpr u32 kSamplePool = 0x08039edc;
/// @brief Order access to state shared with the worker.
void barrier()
{
#if defined(__bfin__)
    platform::barrier();
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}
/// @brief Schedule work on the stock worker and return completion to the posting side.
/// @param job Worker callback.
/// @param done Completion handler on the posting side.
/// @param arg Word passed to both worker callbacks.
void post(void (*job)(u32), void (*done)(u32), u32 arg)
{
    stock<void(u32, u32, void (*)(u32), void (*)(u32))>(OPXY_STOCK(8d4dd728))(arg, 0, job, done);
}
/// @brief Open a card file on the worker. Pair a successful open with fileClose.
/// @param path File location on the card.
/// @param mode Newlib access mode.
/// @return Handle to close, or null if opening failed.
File* fileOpen(const char* path, const char* mode)
{
    return stock<File*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, mode);
}
/// @brief Read whole elements on the worker, allowing a short read at EOF.
/// @param to Storage for the requested elements.
/// @param size Bytes per element.
/// @param count Requested whole elements.
/// @param file Worker-side file handle.
/// @return Whole elements transferred, possibly fewer than requested.
u32 fileRead(void* to, u32 size, u32 count, File* file)
{
    return stock<u32(void*, u32, u32, File*)>(OPXY_STOCK(8fed05bc))(to, size, count, file);
}
/// @brief Write whole elements on the worker. Check for a short write.
/// @param from Buffer containing the elements.
/// @param size Bytes per element.
/// @param count Requested whole elements.
/// @param file Worker-side file handle.
/// @return Whole elements transferred, possibly fewer than requested.
u32 fileWrite(const void* from, u32 size, u32 count, File* file)
{
    return stock<u32(const void*, u32, u32, File*)>(OPXY_STOCK(8fed0780))(from, size, count, file);
}
/// @brief Release a card handle on the worker after the last operation.
/// @param file Worker-side file handle.
/// @return False if closing the stream or flushing buffered data failed.
bool fileClose(File* file)
{
    return stock<int(File*)>(OPXY_STOCK(8fed00ae))(file) == 0;
}
/// @brief Move a card entry on the worker.
/// @param from Source for this transfer.
/// @param to Destination for this transfer.
/// @return True on a successful rename.
bool renameFile(const char* from, const char* to)
{
    return stock<u32(const char*, const char*)>(OPXY_STOCK(8c040bd8))(from, to) != 0;
}
/// @brief Delete a card file on the worker.
/// @param path Card path available for the duration of this call.
/// @return True when the file was deleted.
bool removeFile(const char* path)
{
    return opxy::platform::delete_file(path);
}
/// @brief Create a directory on the card from the worker.
/// @param path Card path available for the duration of this call.
void makeFolder(const char* path)
{
    stock<i32(const char*, u32)>(OPXY_STOCK(8c0bd5bc))(path, 0);
}
/// @brief Check for a card path on the worker.
/// @param path File location on the card.
/// @return True when the worker can locate the path.
bool fileExists(const char* path)
{
    File* file = fileOpen(path, "rb");
    if (!file) {
        return false;
    }
    fileClose(file);
    return true;
}

/// @brief Reserve space in the audio board's sample pool.
/// @param bytes Requested storage in bytes.
/// @return Allocated block or null when the heap cannot satisfy the request.
void* poolAllocate(u32 bytes)
{
    const u32 mutex = word(kSamplePool);
    const u32 space = word(kSamplePool + 4);
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(mutex, -1);
    void* p = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(space, bytes);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(mutex, 0, 0, 0);
    return p;
}
/// @brief Return storage previously allocated from the sample pool.
/// @param block Storage previously allocated from this pool.
void poolFree(void* block)
{
    const u32 mutex = word(kSamplePool);
    const u32 space = word(kSamplePool + 4);
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(mutex, -1);
    stock<void(u32, void*)>(OPXY_STOCK(8c048a26))(space, block);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(mutex, 0, 0, 0);
}
/// @return Current usage of the shared sample pool.
u32 poolInUse()
{
    return stock<u32()>(OPXY_STOCK(8d509608))();
}
} // namespace opxy::worker
