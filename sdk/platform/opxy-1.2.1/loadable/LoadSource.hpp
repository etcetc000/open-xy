/// @file
/// @brief A contract file read whole, however long, with room for what its reader makes of it.
#pragma once

#include "LoadBytes.hpp"
#include "LoadContract.hpp"
#include "LoadHeap.hpp"
#include "LoadStock.hpp"

namespace {
// BEGIN source file
/// A contract file in temporary blocks, given back with it.
class SourceFile {
public:
    /// No file yet.
    SourceFile() = default;
    /// Read a file.
    /// @param path The file.
    explicit SourceFile(const char* path)
    {
        read(path);
    }
    SourceFile(const SourceFile&) = delete;
    SourceFile& operator=(const SourceFile&) = delete;
    /// Give the file's memory back.
    ~SourceFile()
    {
        giveUp();
    }
    /// Read a file in place of the one here.
    /// @param path The file.
    /// @return It, for the contract's readers. Without memory for it, as if there were none (`ok`).
    const contract::Source& read(const char* path)
    {
        giveUp();
        File* const file = fileOpen(path, "rb");
        const int size = file ? fileSize(path) : 0;
        source.text = static_cast<unsigned char*>(heapTake(size > 0 ? size : 1));
        const u32 bytes = size > 0 && source.text ? fileRead(source.text, 1, size, file) : 0;
        if (file) {
            fileClose(file);
        }
        const u32 values = contract::valuesIn(source.text, bytes);
        const u32 rows = contract::rowsIn(source.text, bytes);
        source.tokens = static_cast<contract::Token*>(heapTake(values * sizeof(contract::Token)));
        source.rows = heapTake(rows * sizeof(contract::Skip));
        ok = ok && source.text && source.tokens && source.rows;
        source.values = values;
        source.bytes = file && ok ? bytes : ~0u;
        return source;
    }
    /// The file, as read gave it.
    contract::Source source{};
    /// False once there was no memory for a file: then nothing may be made of it.
    bool ok = true;

private:
    /// Give the blocks back.
    void giveUp()
    {
        void* const blocks[] = {source.text, source.tokens, source.rows};
        for (void* const block : blocks) {
            if (block) {
                heapGive(block);
            }
        }
        source = {};
    }
};
// END source file
} // namespace
