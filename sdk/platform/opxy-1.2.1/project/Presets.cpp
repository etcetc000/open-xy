/// @file

// Stock preset scan (db2, 8d4eed56): each preset's top-level "type" is read
// before the preset is listed, and a preset without one is never listed. A
// factory preset (content/presets) whose engine this build does not install,
// such as the default preset of a machine since removed, reads as typeless and
// so is hidden. User presets (/presets) stay listed: stock's cleanup deletes a
// user folder that lists no presets, so hiding them could delete them.
//
// Stock's folder walk (8c042934) lists a folder, hands its folders and files to
// a callback and then walks each folder. Two callbacks want only the names of
// the packs in content/dlc, and one the presets of a pack, which are .json files
// and <name>.preset folders. sdk_walk_folder stands in for the walk's call of
// itself, so a start no longer lists every sample of every pack.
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
/// @brief Types a preset the machine loader's overlay serves from a .xymod, without reading it (LoadOverlay.hpp).
/// @param type Receives the preset's type.
/// @param path The preset's path.
/// @return 1 when it did, else 0; kit_absent answers in a build without the loader (service_fallbacks).
int sdk_loader_preset_type(StockString* type, const StockString* path) __asm__("sdk_loader_preset_type");
/// @brief Walks one folder of a folder being walked (folder_hooks.s).
/// @param list The callback's own argument.
/// @param path The folder.
/// @param found The walk's callback, a stock address.
/// @param before Whether the callback sees a folder before the folders in it.
void sdk_walk_folder(void* list, const StockString* path, opxy::platform::Address found, u32 before) __asm__("sdk_walk_folder");
}

namespace {
/// The scan's flags: content/presets rather than /presets.
const u32 kFactoryPass = 1;

/// Stock's vector of strings.
struct Names {
    /// Zero, as stock leaves it.
    u32 zero;
    /// The first name.
    const StockString* begin;
    /// Past the last name.
    const StockString* end;
    /// Past the last place.
    const StockString* limit;
};
/// The walk's callback: its own argument, the folder, the folders and the files in it.
using Found = void(void*, const StockString*, const Names* folders, const Names* files);

/// The only file stock takes from a .preset folder (8d4ec060).
const StockString kPatch = {0, "patch.json", 10, 15};

/// @brief Whether a path names a .preset folder.
/// @param path Stock string borrowed for this call.
/// @return Whether it ends in .preset.
bool preset_folder(const StockString* path) {
    static const char kEnd[] = ".preset";
    const u32 n = sizeof kEnd - 1;
    if (path->length < n) return false;
    const char* text = (path->capacity >= 16 ? *reinterpret_cast<char* const*>(path->text) : path->text) + path->length - n;
    for (u32 k = 0; k < n; ++k)
        if (text[k] != kEnd[k]) return false;
    return true;
}

/// @brief Whether a folder holds a patch.json, by a lookup of that one name.
/// @param folder Stock string borrowed for this call.
/// @return Whether it exists.
bool has_patch(const StockString* folder) {
    StockString path;
    stock<void(StockString*, const StockString*, const StockString*)>(OPXY_STOCK(8c0421fa))(&path, folder, &kPatch);
    const char* text = path.capacity >= 16 ? *reinterpret_cast<char* const*>(path.text) : path.text;
    const bool found = stock<u32(const char*)>(OPXY_STOCK(8c040c24))(text) != 0;
    stock<void(void*, StockString*, StockString*)>(OPXY_STOCK(8c04232c))(nullptr, &path, &path + 1);  // frees it
    return found;
}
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

void sdk_walk_folder(void* list, const StockString* path, opxy::platform::Address found, u32 before) {
    // path_shortcuts' and the preset scan's lists of pack names: both take the folders of content/dlc and no more.
    if (found == OPXY_STOCK(8d5b92c6) || found == OPXY_STOCK(8d4e97a0)) return;
    // The preset scan of a pack.
    if (found == OPXY_STOCK(8d4ea9fc) && preset_folder(path)) {
        if (!has_patch(path)) return;
        const Names folders = {}, files = {0, &kPatch, &kPatch + 1, &kPatch + 1};
        stock<Found>(found)(list, path, &folders, &files);
        return;
    }
    stock<void(void*, const StockString*, opxy::platform::Address, u32)>(OPXY_STOCK(8c042934))(list, path, found, before);
}
