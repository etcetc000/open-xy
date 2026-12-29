/// @file
/// @brief Stock's string.
#pragma once
#include "../runtime/Stock.hpp"

namespace opxy::platform {
/// Its text is inline below a capacity of 16, else in a heap block of its own.
struct StockString {
    /// Not used here.
    u32 allocator;
    /// Where the text is.
    union {
        /// Inline.
        char text[16];
        /// In a block that whoever holds the string frees.
        char* allocated;
    };
    /// Characters.
    u32 length;
    /// Characters it has room for.
    u32 capacity;
    /// The text.
    /// @return Its characters, ended by a NUL.
    [[nodiscard]] const char* chars() const
    {
        return capacity >= sizeof text ? allocated : text;
    }
    /// Give a block of its own back. The string is empty then.
    [[gnu::always_inline]] void free()
    {
        if (capacity >= sizeof text) {
            stock<void(void*)>(OPXY_STOCK(8d4d2910))(allocated);
        }
        capacity = sizeof text - 1;
        length = 0;
        text[0] = 0;
    }
};
#if defined(__bfin__)
static_assert(sizeof(StockString) == 28, "stock's string");
#endif
/// The path of the open project, as op1.json has it: our own entry, `openxy_project_path`.
/// @return A string the caller frees.
static inline StockString openProject()
{
    StockString path = {};
    stock<void(StockString*)>(OPXY_STOCK(8d4e1980))(&path);
    return path;
}
/// Say which project is open.
/// @param path Its path.
static inline void setOpenProject(const StockString& path)
{
    stock<void(const StockString*)>(OPXY_STOCK(8d4e1a24))(&path);
}
} // namespace opxy::platform
