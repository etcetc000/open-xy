/// @file

// Mod numbers. A machine compiled into the firmware has a small number, from its layout. A loadable
// one has kFirstModNumber and its slot (LoadSlots.hpp), whatever its kind, for one session: files
// name it by ID. Stock reads machine numbers as 32-bit words and multiplies them to find their
// records, so a mod's records are in a table of their own, which its hooks choose by number
// (registration_stock.cpp.in).
#pragma once
#include <opxy/types.hpp>

extern "C" {
/// The mods' stock records, 48 bytes each by slot, then one more: the record of every number past
/// them. Null without the loader.
/// @return The table's address, on this processor.
extern const char* sdk_mod_records __asm__("sdk_mod_records");
/// The records before the last one.
/// @return The count's address, on this processor.
extern opxy::u32 sdk_mod_record_count __asm__("sdk_mod_record_count");
}

namespace opxy {
namespace platform {
/// The first mod's number. Stock's own and the firmware's are below it.
const u32 kFirstModNumber = 0x10000;
/// The most characters a mod's ID has in a project. A mod in a file has at most 15.
const u32 kModIdBytes = 63;
/// The most bytes a mod's name or version has in a project.
const u32 kNameBytes = 64;
/// Copy a name or version.
/// @param to Receives it. One too long is cut between two characters.
/// @param text It, or null.
inline void copyName(char (&to)[kNameBytes + 1], const char* text)
{
    u32 length = 0;
    while (text && length < kNameBytes && text[length]) {
        to[length] = text[length];
        ++length;
    }
    if (length == kNameBytes) {
        while ((static_cast<unsigned char>(text[length]) & 0xc0) == 0x80) {
            --length;
        }
    }
    to[length] = 0;
}

/// Where a number's record is, for code that adds 48 times the number itself. A mod's number past
/// the records gives the last one.
/// @param number The machine's number.
/// @param records The table of the numbers below the mods'.
/// @return The address that 48 times `number` more is the number's record.
inline __UINTPTR_TYPE__ recordBase(u32 number, const char* records)
{
    if (number < kFirstModNumber) {
        return reinterpret_cast<__UINTPTR_TYPE__>(records);
    }
    const u32 slot = number - kFirstModNumber;
    const u32 row = slot < sdk_mod_record_count ? slot : sdk_mod_record_count;
    return reinterpret_cast<__UINTPTR_TYPE__>(sdk_mod_records) +
           static_cast<__UINTPTR_TYPE__>(48) * row - static_cast<__UINTPTR_TYPE__>(48) * number;
}
/// The bound a valid number is under.
/// @param number The machine's number.
/// @param limit The numbers of the table below the mods'.
/// @return `limit`, or one above every number for a mod's.
inline u32 recordLimit(u32 number, u32 limit)
{
    return number < kFirstModNumber || !sdk_mod_records ? limit : 0x7fffffff;
}
} // namespace platform
} // namespace opxy
