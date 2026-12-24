/// @file

// Deleting a file on the card, OS 1.2.1: stock's posix unlink (8c0bd666), the call stock's own sample and project
// deletes reach through 8c0409c4. It resolves the path and calls the file system's unlink method (on the main board,
// stock's bridge call to the audio board, which holds the card), and answers 0 when the file was deleted, -1 when not.
// 8c040c24, a few routines away, only answers whether a path exists: it deletes nothing.
#pragma once
#include "../runtime/Stock.hpp"

namespace opxy { namespace platform {
/// Stock address for stock unlink in this firmware profile.
OPXY_STOCK_AT(kStockUnlink, 8c0bd666);
/// @brief True when stock reports the file deleted.
/// @param path Storage path valid for this operation.
/// @return True when `stock<i32(const char*)>(kStockUnlink)(path) == 0`.
inline bool delete_file(const char* path) { return stock<i32(const char*)>(kStockUnlink)(path) == 0; }
}}
