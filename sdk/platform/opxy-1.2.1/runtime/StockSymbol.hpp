/// @file
/// @brief Stock OS addresses as link-time symbols (`stock_<hex>`).
///
/// Included by `runtime/Stock.hpp`; headers that need only stock symbols may include this directly.
#pragma once

namespace opxy {
namespace platform {

/// Unsigned integer wide enough to hold a firmware address or host pointer.
using Address = __UINTPTR_TYPE__;

// A stock address in SDRAM, apart from the data symbols (Stock.hpp), is named by the link-time
// symbol stock_<its eight hex digits>, which each link defines at that address
// (tooling/native/services.py stock_symbols, builder/core.mjs stockSymbols), never by a number
// (tests/test_stock_symbols.py). So is one in the chip's own memory (0803b9c4, 11902c00) in code that goes into a
// .xymod file: a number there would be wrong for good on another OS (tooling/loadable/part_link.py check_addresses).
// OPXY_STOCK(8d4d2910) is one in an expression in a function;
// OPXY_STOCK_AT(kName, 8d4d2910) names one in any scope. Either converts to its Address, and
// kName.pointer() is a constant for a static initializer. The compiler takes each symbol for a
// separate object, but two can name overlapping stock memory (an object and one of its fields), so
// a converted address passes through an empty asm: code may not assume that a store through one
// leaves a load through the other unchanged. Each symbol is aligned as its address is, up to 4
// bytes. A host build holds the number.
namespace stock_symbol { // Own namespace keeps argument-dependent lookup out of opxy::platform.

/// @brief Link-time stock SDRAM address wrapper.
#if defined(__bfin__)
struct StockAddress {
    unsigned char* symbol; /**< Linker-defined symbol for this stock SDRAM address. */

    /// @brief Convert to a numeric address through an empty asm barrier so separate symbols may
    ///     alias overlapping stock objects.
    /// @return Numeric SDRAM address of the stock symbol.
    operator Address() const
    {
        Address address;
        __asm__("" : "=r"(address) : "0"(symbol));
        return address;
    }

    /// @brief Constant pointer for static initializers.
    /// @return Pointer to the linker-defined symbol.
    constexpr unsigned char* pointer() const
    {
        return symbol;
    }
};
#else
struct StockAddress {
    Address address; /**< Numeric stock SDRAM address in host builds. */

    /// @brief Implicit conversion to the numeric stock SDRAM address.
    /// @return Numeric SDRAM address.
    constexpr operator Address() const
    {
        return address;
    }

    /// @brief Pointer view for host builds.
    /// @return Pointer cast from the stored address.
    unsigned char* pointer() const
    {
        return reinterpret_cast<unsigned char*>(address);
    }
};
#endif

} // namespace stock_symbol

using stock_symbol::StockAddress;

#if defined(__bfin__)
/// @brief Natural alignment of a stock SDRAM address, capped at 4 bytes.
/// @param address Stock SDRAM address.
/// @return 1, 2 or 4 depending on the address's low bits.
constexpr unsigned stockAlignment(unsigned address)
{
    return (address & 1u) != 0u ? 1u : (address & 2u) != 0u ? 2u : 4u;
}

#define OPXY_STOCK_SYMBOL(hex)                                                                     \
    extern unsigned char opxy_stock_##hex[] __asm__("stock_" #hex)                                 \
        __attribute__((aligned(::opxy::platform::stockAlignment(0x##hex))))
#define OPXY_STOCK(hex)                                                                            \
    __extension__({                                                                                \
        OPXY_STOCK_SYMBOL(hex);                                                                    \
        ::opxy::platform::StockAddress{opxy_stock_##hex};                                          \
    })
#define OPXY_STOCK_AT(name, hex)                                                                   \
    OPXY_STOCK_SYMBOL(hex);                                                                        \
    constexpr ::opxy::platform::StockAddress name = {opxy_stock_##hex}
#else
/// Resolve a stock SDRAM address in an expression.
/// @param hex Eight hexadecimal digits without a prefix.
/// @return The address assigned by the linker, or its numeric value on the host.
#define OPXY_STOCK(hex) ::opxy::platform::Address(0x##hex##u)
/// Declare a named stock address suitable for a static initializer.
/// @param name Identifier for the address wrapper.
/// @param hex Eight hexadecimal digits without a prefix.
#define OPXY_STOCK_AT(name, hex) constexpr ::opxy::platform::StockAddress name = {0x##hex##u}
#endif

/// @brief Pointer type for a stock object or function.
///
/// On Blackfin, stock functions are called through a register (`longcall`), as with a number: a
/// PC-relative call reaches only 16 MiB.
template <class T> struct StockPointer {
    using type = T*; /**< Pointer to a stock object or function. */
};

#if defined(__bfin__)
/// @brief Long-call function pointer specialization for stock functions.
template <class R, class... A> struct StockPointer<R(A...)> {
    typedef R (*type)(A...) __attribute__((longcall)); // NOLINT(modernize-use-using)
    using function = type; /**< Function-only alias for overload resolution. */
};

/// @brief Long-call variadic function pointer specialization for stock functions.
template <class R, class... A> struct StockPointer<R(A..., ...)> {
    typedef R (*type)(A..., ...) __attribute__((longcall)); // NOLINT(modernize-use-using)
    using function = type; /**< Function-only alias for overload resolution. */
};
#endif

} // namespace platform
} // namespace opxy
