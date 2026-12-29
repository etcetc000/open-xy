/// @file
// Saving projects (docs/project-file.md).
//
// Stock saves every project, the workspace included, through one call of save(project, path)
// (8d599074, from 8d585eda), which this unit takes the place of. Stock's code still writes its
// part: to `path.tmp`, which it closes and renames at the end. Its calls of the file system come
// here instead (8d5911c0, 8d591304, 8d59155a, 8d59159e; nothing else uses that writer). So its
// project becomes the first entry of our file, and ours follow before the new file takes the old
// one's place. Stock halts the device when one of those calls fails. They always succeed for it
// here, and the save fails afterwards instead, the old file still there.
//
// Stock first copies the project (8d585ebc) and saves the copy, on its file task. An edit
// interrupts that task any time, and the values of step locks are not in the project, so they are
// taken together with the copy.
#include "MachineRecord.hpp"
#include "MasterProcessor.hpp"
#include "ProjectCompanion.hpp"
#include "ProjectMods.hpp"
#include "ProjectNames.hpp"
#ifdef OPXY_MULTI_LFO
#include "MultiLfo.hpp"
#endif

using opxy::u32;

extern "C" {
/// Stock copies the open project to save it (040201c4, its memcpy).
/// @param to Where the copy goes.
/// @param from The project.
/// @param bytes Its size.
void sdkProjectCopy(void* to, void* from, u32 bytes) __asm__("sdk_project_copy");
/// Save a project, in stock's place.
/// @param project Stock's project.
/// @param path Its path.
/// @return 0 when it failed: the file at that path is as it was.
u32 sdkProjectSave(void* project, const char* path) __asm__("sdk_project_save");
/// Stock's writer opens its file.
/// @param path The path, with `.tmp`.
/// @param mode How.
/// @return The file.
void* sdkProjectCreate(const char* path, const char* mode) __asm__("sdk_project_create");
/// Stock's writer writes.
/// @param data The bytes.
/// @param size The size of an element.
/// @param count How many elements.
/// @param file The file.
/// @return `count`.
u32 sdkProjectWrite(const void* data, u32 size, u32 count, void* file) __asm__("sdk_project_write");
/// Stock's writer closes its file: it stays open for the rest.
/// @param file The file.
/// @return 0.
opxy::i32 sdkProjectClose(void* file) __asm__("sdk_project_close");
/// Stock's writer renames its file to the project's name.
/// @param from The path, with `.tmp`.
/// @param to The path.
/// @return 0.
opxy::i32 sdkProjectRename(const char* from, const char* to) __asm__("sdk_project_rename");

/// What track control machines keep: generated in startup.cpp, as the next two.
/// @param part The part being written.
/// @param path The path the project is saved to.
void sdkProjectKept(void* part, const char* path) __asm__("sdk_project_kept");
/// The open project is about to be copied.
/// @return What sdkProjectLocksCopied takes.
u32 sdkProjectLocksCopying() __asm__("sdk_project_locks_copying");
/// The open project was copied: take its step locks' values.
/// @param project The project.
/// @param before What sdkProjectLocksCopying gave.
/// @return 0 when they are those of the copy, else it has to be made again.
u32 sdkProjectLocksCopied(void* project, u32 before) __asm__("sdk_project_locks_copied");
/// The step locks.
/// @param project Stock's copy of the project.
/// @param part The part being written.
void sdkProjectLocksWrite(void* project, void* part) __asm__("sdk_project_locks_write");
/// What players keep.
/// @param part The part being written.
void sdkProjectPlayersWrite(void* part) __asm__("sdk_project_players_write");
/// The machine ID of this build's next player that has one (PlayerMachines.cpp).
/// @param index Where to look from in the player table, 0 at first. It moves past the player.
/// @param type Set to its type.
/// @return The ID, or null past the last. kit_absent, which answers null, in a build without them.
const char* sdkPlayerMachine(u32* index, u32* type) __asm__("sdk_player_machine");
// The name and version of a mod from a file (LoadStock.hpp). 0 in a build without the loader.
u32 sdkLoaderMod(u32 number, const char* id, const char** name,
                 const char** version) __asm__("sdk_loader_mod");
}

namespace opxy::platform::project_file {
namespace {
/// The mod that has a number here.
/// @param kind What the number stands for.
/// @param number It.
/// @return The mod's ID, or null for one of stock's.
const char* idOf(ModKind kind, u32 number)
{
    if (kind == ModKind::Player) {
        u32 type = 0;
        u32 i = 0;
        while (const char* const id = sdkPlayerMachine(&i, &type)) {
            if (type == number) {
                return id;
            }
        }
        return nullptr;
    }
    for (const CompanionMachine* m = sdk_companion_machines; number && m->id; ++m) {
        if (m->effect == (kind == ModKind::Effect) &&
            static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(m->number)) == number) {
            return m->id;
        }
    }
    return nullptr;
}
#ifdef OPXY_MULTI_LFO_MOD
/// The extension with the four LFOs, which this build has (tooling/native/units.py).
constexpr ExtensionMod kLfoMod = {OPXY_MULTI_LFO_MOD};
#elif defined(OPXY_MULTI_LFO)
/// The same, from a file: the loader knows the rest.
constexpr ExtensionMod kLfoMod = {"multi_lfo", nullptr, nullptr};
#endif
/// The name and version this firmware knows for a mod.
/// @param mod The mod.
/// @param name Set to its name.
/// @param version Set to its version, or null.
/// @return As sdkLoaderMod.
u32 knownNames(const ProjectMod& mod, const char*& name, const char*& version)
{
    const u32 loaded = sdkLoaderMod(mod.number, mod.id, &name, &version);
    if (loaded == 1 || loaded == 2) {
        return loaded;
    }
    const auto is = [&](const ExtensionMod& extension) {
        const bool found = mod.kind == ModKind::None && same(extension.id, mod.id);
        name = found ? extension.name : name;
        version = found ? extension.version : version;
        return found;
    };
#ifdef OPXY_MULTI_LFO_MOD
    if (is(kLfoMod)) {
        return 1;
    }
#endif
    for (const ExtensionMod* e = sdkExtensionsMods(); e && e->id; ++e) {
        if (is(*e)) {
            return 1;
        }
    }
    for (u32 i = 0; i < sdk_machine_record_count; ++i) {
        const NamedRecord& record = *sdk_machine_records[i];
        if (mod.number < kFirstModNumber && record.companion && same(record.companion->id, mod.id)) {
            name = record.name;
            version = record.version;
            return 1;
        }
    }
    return loaded;
}
/// Name the mods. The name and version go with the data: a mod that wrote it gives both, also when
/// it has stopped since, and for any other they stay as the project's file had them. Data that came
/// from another project, or back with an undo, has those the loader kept.
/// @param mods The mods.
/// @param before What the project's file said.
void nameMods(ProjectMods& mods, const ProjectMods& before)
{
    for (ProjectMod& mod : mods) {
        const char* name = nullptr;
        const char* version = nullptr;
        const u32 known = knownNames(mod, name, version);
        if (known == 2 || (known == 1 && mod.wrote)) {
            mods.call(mod, name, version);
        } else if (const ProjectMod* const last = before.find(mod.kind, mod.id)) {
            mods.call(mod, last->name, last->version);
        } else if (known == 3) {
            mods.call(mod, name, version);
        }
    }
}

/// A save, from stock's opening of its file to its rename.
struct Save {
    /// The project being saved.
    void* project = nullptr;
    /// The path it is saved to.
    const char* path = nullptr;
    /// The file being written.
    File* file = nullptr;
    /// Its path.
    Path partial;
    /// Whether the new file has taken the old one's place.
    bool done = false;
};
/// The one save there is at a time.
Save saving;
/// Writes its file.
ZipWriter zip;
/// Whether the step locks' values are those of the project being saved.
bool locksTaken;
/// Memory to read the finished file through.
unsigned char buffer[4096];

/// A value of the master processor.
using MasterValue = __typeof__(master_processor::Saved::values[0]);
/// End a part, if it has anything.
/// @param part The part being written.
/// @param version Its version.
void endPart(PartWriter& part, u32 version)
{
    if (part.written()) {
        part.number("version", version);
    }
    part.end();
}
/// Write the master processor's choice.
/// @param part The part being written.
void writeMaster(PartWriter& part)
{
    static master_processor::Saved master;
    bool plays = false;
    if (!master_processor::save_state(master, plays)) {
        return;
    }
    if (master.mod[0]) {
        part.mod(master.mod, plays);
        part.text("mod", master.mod);
    }
    part.open("parameters");
    // Sorted by their names, as every object's keys.
    const char* last = nullptr;
    for (u32 written = 0; written < master.count; ++written) {
        const MasterValue* next = nullptr;
        for (u32 i = 0; i < master.count; ++i) {
            const auto& value = master.values[i];
            if ((!last || compare(last, value.id) < 0) &&
                (!next || compare(value.id, next->id) < 0)) {
                next = &value;
            }
        }
        if (!next) {
            break;
        }
        last = next->id;
        part.number(next->id, static_cast<u32>(next->value));
    }
    if (!part.close()) {
        part.empty("parameters");
    }
    part.text("processor", master.owner);
}
/// Write the parts, sorted by name.
/// @param part Where they go.
void writeParts(PartWriter& part)
{
    part.begin("parts/open-xy.control.json");
    sdkProjectKept(&part, saving.path);
    endPart(part, 1);
#ifdef OPXY_MULTI_LFO
    // While they are off, what the project was loaded with.
    unsigned char* const copies = multi_lfo::saveBuffer(saving.project);
    const u32 bytes = copies ? multi_lfo::save(copies) : 0;
    part.begin("parts/open-xy.lfo-copies.json");
    if (bytes) {
        part.mod(kLfoMod.id, multi_lfo::enabled());
        part.bytes("copies", copies, bytes);
    }
    endPart(part, bytes ? multi_lfo::sectionVersion(copies, bytes) : 0);
    multi_lfo::saveDone();
#endif
    part.begin("parts/open-xy.locks.json");
    sdkProjectLocksWrite(saving.project, &part);
    endPart(part, 1);
    part.begin("parts/open-xy.master-filter.json");
    writeMaster(part);
    endPart(part, 2);
    part.begin("parts/open-xy.players.json");
    sdkProjectPlayersWrite(&part);
    endPart(part, 1);
}
/// Write what follows stock's project.
/// @return Whether all of the file was written.
bool writeRest()
{
    zip.end();
    ProjectMods& mods = modMemory.next();
    mods.shorten(0);
    sdk_machine_tables(); // a save may come before startup has built them
    mods.useNumbers(saving.project, idOf);
    PartWriter part(zip, mods);
    writeParts(part);
    nameMods(mods, modMemory.open());
    return mods.writeTo(part) && zip.finish();
}
/// Whether nobody asked for a save at this moment: of the workspace, and an autosave.
/// @param path Its path.
/// @return True when it is one of those.
bool isAutomatic(const char* path)
{
    return same(path, kWorkspace) || startsWith(path, "/fat32/autosave/");
}
} // namespace
} // namespace opxy::platform::project_file

namespace file = opxy::platform::project_file;
using opxy::platform::stock;

void sdkProjectCopy(void* to, void* from, u32 bytes)
{
    // A lock that goes meanwhile makes the copy useless, which takes an edit of a held step in
    // the tenth of a second that a copy takes. The save fails if that happens every time.
    static constexpr u32 kTries = 8;
    static constexpr opxy::platform::Address kMemcpy = 0x040201c4; // in the boot ROM
    file::locksTaken = false;
    for (u32 i = 0; i < kTries && !file::locksTaken; ++i) {
        const u32 before = sdkProjectLocksCopying();
        stock<void*(void*, const void*, u32)>(kMemcpy)(to, from, bytes);
        file::locksTaken = !sdkProjectLocksCopied(from, before);
    }
}

void* sdkProjectCreate(const char* path, const char* mode)
{
    file::Path& partial = file::saving.partial;
    partial = file::Path(path);
    file::Path second(path);
    second.dropEnding(file::kPartial);
    second.put(file::kSecondPartial);
    // The second can have the project's own data too, when the power went in the middle of its
    // rename. Under the first's name it is left alone like the first.
    if (!file::isThere(path) && file::isThere(second.text())) {
        file::renameFile(second.text(), path);
    }
    if (file::isThere(path)) {
        partial = second;
    }
    file::saving.file = partial.whole() ? file::openFile(partial.text(), mode) : nullptr;
    file::zip.start(file::saving.file);
    file::zip.begin("project.xy");
    return file::saving.file;
}

u32 sdkProjectWrite(const void* data, u32 size, u32 count, void*)
{
    file::zip.write(data, size * count);
    return count;
}

opxy::i32 sdkProjectClose(void*)
{
    return 0;
}

opxy::i32 sdkProjectRename(const char* from, const char* to)
{
    const bool written = file::writeRest();
    const bool closed = file::saving.file && file::closeFile(file::saving.file);
    const char* const partial = file::saving.partial.text();
    const bool whole =
        written && closed && file::isWhole(partial, file::buffer, sizeof file::buffer);
    if (whole && !file::same(partial, from)) {
        // The older one can have the project's own data, so nothing may come between these two.
        file::removeFile(to);
        file::removeFile(from);
    }
    file::saving.done = whole && file::renameFile(partial, to);
    if (file::saving.done) {
        file::modMemory.swap();
    } else if (!whole || file::isThere(to)) {
        file::removeFile(partial);
    } // else the card stopped between its two steps of a rename, and this is all there is (recover)
    return 0;
}

u32 sdkProjectSave(void* project, const char* path)
{
    // One notice for a series of failures nobody asked for: they come again and again.
    static bool told;
    if (file::same(path, file::kStockWorkspace)) {
        path = file::kWorkspace;
    }
    const bool workspace = file::same(path, file::kWorkspace);
    const bool blocked = workspace && file::workspaceBlocked && file::isThere(path);
    file::saving = {project, path, nullptr, {}, false};
    if (file::locksTaken && !blocked && file::endsWith(path, file::kEnding)) {
        stock<u32(void*, const char*)>(OPXY_STOCK(8d599074))(project, path);
    }
    const bool automatic = file::isAutomatic(path);
    if (file::saving.done) {
        told = told && !automatic;
        return 1;
    }
    if (!automatic || !told) {
        file::notify(file::kNotSaved);
    }
    told = told || automatic;
    return 0;
}
