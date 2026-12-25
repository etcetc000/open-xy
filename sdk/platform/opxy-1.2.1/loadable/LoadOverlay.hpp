/// @file
/// @brief Presets, aux presets and samples that only a package holds, given to stock's file and
/// folder calls.
#pragma once

#include "../runtime/CodeCache.hpp"
#include "LoadBytes.hpp"
#include "LoadCatalog.hpp"
#include "LoadContent.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadPackage.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// The preset overlay. Stock lists content/presets (db2's preset scan, 8d4eb928) and the SDK's aux
// track browser lists content/aux_presets through these: after a root's real folders come the
// slots' folders that only CONT holds (presets/<id>/, aux_presets/<folder>/; a real folder of the
// same name wins), each a virtual folder whose files are CONT's. A listing entry is stock's: its
// type at +0xa (4 folder, 8 file), its name at +0xb. One root and one virtual folder are open at a
// time (stock's walk recurses one level).
/// Which of the two listed roots a path is.
enum RootKind : u32 {
    /// Neither: stock's own listing serves it.
    NoRoot,
    /// content/presets, which stock's preset scan lists.
    PresetRoot,
    /// content/aux_presets, which the aux track browser lists.
    AuxRoot,
};
/// The part of a path below content/.
/// @param path A path, with or without the storage root /yaffs2/.
/// @return What follows "content/", or null for a path elsewhere.
const char* contentPath(const char* path)
{ // what follows "content/", with or without the storage root
    if (const char* rest = after(path, "/yaffs2/")) {
        path = rest;
    }
    return after(path, "content/");
}
/// The root a content path names.
/// @param rest What contentPath gave, or null.
/// @return The root, NoRoot for any other path.
RootKind rootKind(const char* rest)
{
    return !rest                           ? NoRoot
           : sameText(rest, "presets")     ? PresetRoot
           : sameText(rest, "aux_presets") ? AuxRoot
                                           : NoRoot;
}
/// The most aux preset folders listed, real and packaged together.
const u32 kRootNames = 16;
/// The open listing of a root: the real folders first, then those only a package has.
struct Root {
    /// Stock's own listing, or null for a root only packages have.
    void* real; // stock's listing, or null for a root only CONT has
    /// Which root it is.
    RootKind kind;
    /// @var open
    /// Whether the listing is open.
    /// @var realDone
    /// Whether the real folders are all listed.
    /// @var auxDone
    /// Whether the packages' aux folders are collected (auxNames).
    bool open, realDone, auxDone;
    /// The next to list: a slot for presets, an index in `name` for aux presets.
    u32 next; // the next slot (presets) or name (aux) to list
    /// @var realNames
    /// How many of `name` are real folders.
    /// @var names
    /// How many of `name` are set.
    u32 realNames, names;
    /// Aux presets: the folders' names, the real ones first, then the packages'. 15 characters at
    /// most.
    char name[kRootNames][16]; // aux: the real folders, then CONT's
    /// For each of the packages' names, the slot whose package holds the folder.
    u32 slot[kRootNames]; // the slot whose CONT holds a CONT folder
    /// Presets: a bit for each slot that has a real folder, which wins over its package's.
    u32 seen[(kSlots + 31) / 32]; // presets: slots with a real folder
};
/// The open listing of a folder that only a package has.
struct Folder {
    /// Whether it is open.
    bool open;
    /// The open package, or null.
    File* file;
    /// Where the listing has got to in its content.
    cont::Walk walk;
    /// The folder's path below content/, with its slash.
    char prefix[48];
};
/// The root listing; one is open at a time.
Root root;
/// The packaged folder's listing; one is open at a time.
Folder folder;
/// The entry last given to stock, in stock's layout: the type at +0xa, the name at +0xb.
unsigned char entry[0xb + 48];
/// The handle stock gets for a root with no real folder.
void* const kVirtualRoot = &root;
/// Build a listing entry in `entry`, which the next one overwrites.
/// @param type 4 for a folder, 8 for a file.
/// @param name The name's first character; it needs no NUL.
/// @param n The name's characters, cut to 47.
/// @return The entry.
const unsigned char* entryOf(u32 type, const char* name, u32 n)
{
    for (u32 i = 0; i < 0xb; ++i) {
        entry[i] = 0;
    }
    entry[0xa] = static_cast<unsigned char>(type);
    for (u32 i = 0; i < n && i < 47; ++i) {
        entry[0xb + i] = static_cast<unsigned char>(name[i]);
    }
    entry[0xb + (n < 47 ? n : 47)] = 0;
    return entry;
}
/// Whether the open presets root listed a real folder for a slot.
/// @param k The slot.
/// @return True when it did.
bool seen(u32 k)
{
    return root.seen[k / 32] >> (k % 32) & 1;
}
/// Whether a slot's presets come from its package: it has some, and no real folder was listed for
/// it.
/// @param k The slot; slot_count gives false.
/// @return True when they do.
// A slot whose presets/<id>/ is served from CONT.
bool virtualPresets(u32 k)
{
    if (k >= slot_count) {
        return false;
    }
    contentScan(k);
    return slots[k].presets && !seen(k);
}
// The aux root's CONT folders: each aux_presets/<folder>/ of the slots, by its first slot, after
// the real ones.
/// Add the packages' aux preset folders to root.name, after the real ones, each once by the first
/// slot that has it.
void auxNames()
{
    for (u32 k = 0; k < slot_count && root.names < kRootNames; ++k) {
        contentScan(k);
        if (!slots[k].aux) {
            continue;
        }
        File* const file = moduleOpen(k);
        cont::Walk w{};
        if (file && cont::start(w, file, &fileReadAt)) {
            while (cont::next(w) && root.names < kRootNames) {
                const char* const rest = after(w.name, "aux_presets/");
                u32 n = 0;
                while (rest && rest[n] && rest[n] != '/') {
                    ++n;
                }
                if (!rest || !rest[n] || n >= 16) {
                    continue;
                }
                u32 i = 0;
                while (i < root.names &&
                       !(after(rest, root.name[i]) == rest + n && !root.name[i][n])) {
                    ++i;
                }
                if (i < root.names) {
                    continue;
                }
                for (u32 c = 0; c < 16; ++c) {
                    root.name[root.names][c] = c < n ? rest[c] : 0;
                }
                root.slot[root.names++] = k;
            }
        }
        if (file) {
            fileClose(file);
        }
    }
}
// A CONT file for a content path (presets/<id>/<name>, samples/<id>/<name> or
// aux_presets/<folder>/<name>) with no real file: its slot, data offset and bytes. A mod that is
// off still gives its samples: a project may play one in another engine.
/// Find the packaged file for a content path that has no real file. A mod that is off still gives
/// its samples.
/// @param path The path stock asks for.
/// @param k Receives the slot.
/// @param at Receives the data's offset in the slot's package.
/// @param bytes Receives the file's bytes.
/// @return False when no package has it.
bool contentFile(const char* path, u32& k, u32& at, u32& bytes)
{
    const char* rest = contentPath(path);
    if (!rest || !contentSlots()) {
        return false;
    }
    const char* inner = after(rest, "presets/");
    const bool sample = !inner && (inner = after(rest, "samples/"));
    const bool aux = !inner;
    if (aux) {
        inner = after(rest, "aux_presets/");
    }
    if (!inner) {
        return false;
    }
    u32 n = 0;
    while (inner[n] && inner[n] != '/') {
        ++n;
    }
    if (!inner[n]) {
        return false;
    }
    k = slot_count;
    if (!aux) {
        k = slotOf(inner, n);
        if (k == slot_count || (!sample && (contentScan(k), !slots[k].presets))) {
            return false;
        }
    }
    for (u32 j = aux ? 0 : k; j < (aux ? slot_count : k + 1); ++j) {
        if (aux && (contentScan(j), !slots[j].aux)) {
            continue;
        }
        File* const file = moduleOpen(j);
        cont::Walk w{};
        bool found = false;
        if (file && cont::start(w, file, &fileReadAt)) {
            while (!found && cont::next(w)) {
                found = sameText(w.name, rest);
            }
        }
        if (file) {
            fileClose(file);
        }
        if (found) {
            k = j;
            at = w.data;
            bytes = w.size;
            return true;
        }
    }
    return false;
}
// read_file's next open (sdkLoaderFileSize, then sdkLoaderFileOpen): the CONT file it sized.
/// @var pending
/// The one open that is expected.
/// @struct Pending
/// The CONT file that sdkLoaderFileSize sized, for the sdkLoaderFileOpen that follows.
struct Pending {
    /// The path as sdkLoaderFileSize got it, compared by address; null when none waits.
    const char* path;
    /// @var k
    /// The slot whose package has the file.
    /// @var at
    /// The data's offset in the package.
    /// @var bytes
    /// The file's bytes.
    u32 k, at, bytes;
} pending;
/// Open a slot's package at an offset.
/// @param k The slot.
/// @param at The offset from the file's start, in bytes.
/// @return The file, or null.
File* openAt(u32 k, u32 at)
{
    File* const file = moduleOpen(k);
    if (file && !stock<int(File*, u32, u32)>(OPXY_STOCK(8fed06cc))(file, at, 0)) {
        return file;
    }
    if (file) {
        fileClose(file);
    }
    return nullptr;
}
} // namespace

// FileManager::read_file (8c041488): its size (8c0414a0, through sdk_loader_file_size_hook), open
// (8c0414fc) and read (8c041554), for the catalog's read and for a preset only CONT holds.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderFileSize(const char* path)
{
    const int size = stock<int(const char*)>(OPXY_STOCK(8c0409d4))(path);
    if (catalog_on) {
        return size > 0 ? size + static_cast<int>(catalog_bytes) : size;
    }
    pending.path = nullptr;
    if (size > 0) {
        return size;
    }
    u32 k;
    u32 at;
    u32 bytes;
    if (!contentFile(path, k, at, bytes) || !bytes) {
        return size;
    }
    pending = {path, k, at, bytes};
    return static_cast<int>(bytes);
}
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void* sdkLoaderFileOpen(const char* path, const char* mode)
{
    if (pending.path && pending.path == path) {
        pending.path = nullptr;
        return openAt(pending.k, pending.at);
    }
    File* const file = fileOpen(path, mode);
    if (catalog_on) {
        catalog_file = file;
    }
    return file;
}

// BEGIN wav reader
// Stock's WAV reader keeps a sample's file open and seeks in it (its open 8d4fda5c, its seek
// 8d4fd85a): one only CONT has is its .xymod, opened where the sample starts, and a seek from the
// start counts from there. Stock's seek goes from the start or the current position only (its third
// argument is 0 or 1), so none needs the sample's end. `inside` has where each starts. The C
// library reuses its files, so an entry is written over when a later sample is opened in the same
// one.
/// @var inside
/// The open samples that lie in a package.
/// @struct Inside
/// Where a sample starts in the file stock's WAV reader has open.
static struct Inside {
    /// The open file, or null for a free entry.
    File* file;
    /// The sample's offset in it, in bytes; 0 for a real file.
    u32 at;
} inside[16];
/// The entry of an open file.
/// @param file The file, or null for a free entry.
/// @return The entry, or null.
static Inside* insideOf(const void* file)
{
    for (Inside& i : inside) {
        if (i.file == file) {
            return &i;
        }
    }
    return nullptr;
}
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void* sdkLoaderWavOpen(const char* path, const char* mode)
{
    File* file = fileOpen(path, mode);
    u32 k;
    u32 at = 0;
    u32 bytes;
    if (!file && contentFile(path, k, at, bytes)) {
        file = openAt(k, at);
    }
    if (!file) {
        return nullptr;
    }
    bool held = !at;
    {
        const opxy::platform::InterruptsMasked masked;
        Inside* i = insideOf(file);
        if (!i && at) {
            i = insideOf(nullptr);
        }
        if (i) {
            *i = {file, at};
            held = true;
        }
    }
    if (held) {
        return file;
    }
    fileClose(file);
    return nullptr;
}
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderWavSeek(void* file, opxy::i32 offset, u32 from)
{
    const Inside* const i = from ? nullptr : insideOf(file);
    return stock<int(void*, opxy::i32, u32)>(OPXY_STOCK(8fed06cc))(
        file, offset + static_cast<opxy::i32>(i ? i->at : 0), from);
}

// END wav reader
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderFileRead(void* to, u32 size, u32 count, void* file)
{
    if (!catalog_on || file != catalog_file || size != 1 || count < catalog_bytes) {
        return fileRead(to, size, count, file);
    }
    const u32 n = fileRead(to, 1, count - catalog_bytes, file);
    catalogSplice(static_cast<char*>(to), n);
    return n + catalog_bytes;
}
// The folder calls of db2's preset scan (8d4eb948, 8d4eb97c, 8d4ebbf4) and the aux track browser:
// see Root.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void* sdkLoaderDirOpen(const char* path)
{
    const char* const rest = contentPath(path);
    const RootKind kind = rootKind(rest);
    if (kind != NoRoot && contentSlots()) {
        if (root.open && root.real) {
            folderClose(root.real);
        }
        root = Root{};
        root.real = folderOpen(path);
        root.kind = kind;
        root.open = true;
        return root.real ? root.real : kVirtualRoot;
    }
    const char* inner = rest && root.open
                            ? after(rest, root.kind == AuxRoot ? "aux_presets/" : "presets/")
                            : nullptr;
    u32 n = 0;
    while (inner && inner[n] && inner[n] != '/') {
        ++n;
    }
    if (inner && n && !inner[n] && !folder.open) {
        u32 k = slot_count;
        if (root.kind == PresetRoot) {
            k = slotOf(inner, n);
            if (!virtualPresets(k)) {
                k = slot_count;
            }
        } else {
            for (u32 i = root.realNames; i < root.names; ++i) {
                if (after(inner, root.name[i]) == inner + n && !root.name[i][n]) {
                    k = root.slot[i];
                }
            }
        }
        if (k < slot_count) {
            folder = Folder{};
            u32 p = 0;
            for (const char* c = rest; *c && p < 46; ++c) {
                folder.prefix[p++] = *c;
            }
            folder.prefix[p++] = '/';
            folder.prefix[p] = 0;
            folder.file = moduleOpen(k);
            folder.open = folder.file && cont::start(folder.walk, folder.file, &fileReadAt);
            if (folder.open) {
                return &folder;
            }
            if (folder.file) {
                fileClose(folder.file);
            }
            return nullptr;
        }
    }
    return folderOpen(path);
}
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const unsigned char* sdkLoaderDirNext(void* dir)
{
    if (dir == &folder && folder.open) {
        while (cont::next(folder.walk)) {
            const char* const name = after(folder.walk.name, folder.prefix);
            u32 n = 0;
            while (name && name[n] && name[n] != '/') {
                ++n;
            }
            if (name && n && !name[n]) {
                return entryOf(8, name, n);
            }
        }
        return nullptr;
    }
    if (!root.open || (dir != kVirtualRoot && dir != root.real)) {
        return stock<const unsigned char*(void*)>(OPXY_STOCK(8c0be6a4))(dir);
    }
    if (root.real && !root.realDone) {
        if (const unsigned char* real =
                stock<const unsigned char*(void*)>(OPXY_STOCK(8c0be6a4))(dir)) {
            const char* const name = reinterpret_cast<const char*>(real + 0xb);
            u32 n = 0;
            while (name[n]) {
                ++n;
            }
            if (root.kind == PresetRoot) {
                const u32 k = slotOf(name, n);
                if (k < slot_count) {
                    root.seen[k / 32] |= 1u << k % 32;
                }
            } else if (n < 16 && root.names < kRootNames) {
                for (u32 c = 0; c < 16; ++c) {
                    root.name[root.names][c] = c < n ? name[c] : 0;
                }
                root.realNames = ++root.names;
            }
            return real;
        }
        root.realDone = true;
    }
    if (root.kind == PresetRoot) {
        while (root.next < slot_count) {
            const u32 k = root.next++;
            if (virtualPresets(k)) {
                u32 n = 0;
                while (n < contract::kIdBytes && slots[k].id[n]) {
                    ++n;
                }
                return entryOf(4, slots[k].id, n);
            }
        }
        return nullptr;
    }
    if (!root.auxDone) {
        auxNames();
        root.auxDone = true;
        root.next = root.realNames;
    }
    if (root.next >= root.names) {
        return nullptr;
    }
    const char* const name = root.name[root.next++];
    u32 n = 0;
    while (n < 16 && name[n]) {
        ++n;
    }
    return entryOf(4, name, n);
}
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderDirClose(void* dir)
{
    if (dir == &folder) {
        if (folder.open) {
            fileClose(folder.file);
        }
        folder.open = false;
        return 0;
    }
    if (root.open && (dir == kVirtualRoot || dir == root.real)) {
        root.open = false;
        if (dir == kVirtualRoot) {
            return 0;
        }
    }
    folderClose(dir);
    return 0;
}

// BEGIN preset_type
// Presets.cpp sdk_preset_type: a preset in a CONT folder is the slot's (the packaging rule: its
// "type" is the mod's name), so the scan lists it without reading it. 1 when it wrote the type.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderPresetType(opxy::platform::registry::StockString* type,
                        const opxy::platform::registry::StockString* path)
{
    const char* const text =
        path->capacity >= 16 ? *reinterpret_cast<char* const*>(path->text) : path->text;
    const char* const rest = contentPath(text);
    const char* const inner = rest ? after(rest, "presets/") : nullptr;
    u32 n = 0;
    while (inner && inner[n] && inner[n] != '/') {
        ++n;
    }
    if (!inner || !inner[n] || !contentSlots()) {
        return 0;
    }
    const u32 k = slotOf(inner, n);
    if (!virtualPresets(k) || !slots[k].name[0]) {
        return 0;
    }
    // `type` is the caller's uninitialized return slot: stock's read_preset_type (8d4eead6) builds
    // the string there.
    type->capacity = 15;
    char* const to = type->text;
    u32 i = 0;
    while (i < 15 && slots[k].name[i]) {
        to[i] = slots[k].name[i], ++i;
    }
    to[i] = 0;
    type->length = i;
    return 1;
}

// END preset_type
// AuxTracks.cpp read_preset: a preset only CONT holds, read into `to` (up to room bytes): its
// bytes, or ~0u when CONT has none.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderContentRead(const char* path, unsigned char* to, u32 room)
{
    u32 k;
    u32 at;
    u32 bytes;
    if (!contentFile(path, k, at, bytes)) {
        return ~0u;
    }
    if (bytes > room) {
        bytes = room;
    }
    File* const file = moduleOpen(k);
    const bool read = file && fileReadAt(file, at, to, bytes);
    if (file) {
        fileClose(file);
    }
    return read ? bytes : ~0u;
}
