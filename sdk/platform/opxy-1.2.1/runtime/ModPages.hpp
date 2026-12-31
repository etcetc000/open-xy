/// @file

// Page numbers of loadable mods. A machine compiled into the firmware has a page of stock's table,
// from its layout. A loadable one has kFirstModPage and its slot (LoadSlots.hpp), for one start:
// projects name no page. Stock only compares page numbers, and its table holds the one mod's page
// that shows, in the last place, so any number of mods can have one.
#pragma once
#include <opxy/types.hpp>

extern "C" {
/// The mods' page objects by slot, each null until its page registers. Null on the audio processor and without the
/// loader.
/// @return The table's address, on this processor.
extern char** sdk_mod_pages __asm__("sdk_mod_pages");
/// How many slots there are, so how many mods' page numbers are valid, on the audio processor too.
/// @return The count's address, on this processor.
extern opxy::u32 sdk_mod_page_count __asm__("sdk_mod_page_count");
}

namespace opxy {
namespace platform {
/// The first mod's page number. Stock's own and the firmware's are below it.
const u32 kFirstModPage = 0x10000;
} // namespace platform
} // namespace opxy
