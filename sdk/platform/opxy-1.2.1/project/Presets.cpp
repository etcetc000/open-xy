/// @file

// Stock preset scan (db2, 8d4eed56): each preset's top-level "type" is read
// before the preset is listed, and a preset without one is never listed. A
// factory preset (content/presets) whose engine this build does not install,
// such as the default preset of a machine since removed, reads as typeless and
// so is hidden. User presets (/presets) stay listed: stock's cleanup deletes a
// user folder that lists no presets, so hiding them could delete them.
#include "Registration.hpp"
#include "Stock.hpp"

/// Local name for `__UINT32_TYPE__` in machine preset recall.
using opxy::u32;
using opxy::platform::registry::StockString;
/// @brief Resolve stock for machine preset recall.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for machine preset recall.
using opxy::platform::stock;

extern "C" {
void sdk_preset_type(StockString* type, const StockString* path, u32 flags) __asm__("sdk_preset_type");
/// @brief This build's machines and stock's engines (startup.cpp.in).
/// @param name Stable lookup name.
/// @return Whether the selected entry can be dispatched.
int sdk_engine_installed(const void* name) __asm__("sdk_engine_installed");
/// @brief Types a preset the machine loader's overlay serves from a .xymod, without reading it (loadable.cpp.in).
/// @param type Receives the preset's type.
/// @param path The preset's path.
/// @return 1 when it did, else 0; kit_absent answers in a build without the loader (service_fallbacks).
int sdk_loader_preset_type(StockString* type, const StockString* path) __asm__("sdk_loader_preset_type");
}

namespace {
/// The scan's flags: content/presets rather than /presets.
const u32 kFactoryPass = 1;
}

/// @brief Replaces the scan's call of read_preset_type(out, path) (8d4eead6); the flags are the scan's own,
///     passed through in R2.
/// @param type Live stock string used by machine preset recall.
/// @param path Read-only stock string borrowed for this call.
/// @param flags Bit mask controlling the optional paths in this record.
void sdk_preset_type(StockString* type, const StockString* path, u32 flags) {
    if ((flags & kFactoryPass) && sdk_loader_preset_type(type, path)) return;
    stock<void(StockString*, const StockString*)>(OPXY_STOCK(8d4eead6))(type, path);
    if (!(flags & kFactoryPass) || !type->length || sdk_engine_installed(type)) return;
    // Empty, keeping the capacity and any heap storage, which stock frees.
    char* text = type->capacity >= 16 ? *reinterpret_cast<char**>(type->text) : type->text;
    text[0] = 0;
    type->length = 0;
}
