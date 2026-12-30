/// @file
// Opening projects (docs/project-file.md, docs/projects.md).
//
// Stock opens every project, the workspace included, through load_project (8d5890b0). That reads
// the file into the project buffer that isn't in use with one call of deserialize(project, path)
// (8d599b10, from 8d58913e), then checks it and makes it pending. This unit takes that call's
// place. The numbers of mods in the patterns become this firmware's before stock's check, which
// would turn a player type nobody has into Arpeggio.
//
// A mod that isn't here gets a number from the loader, which keeps its place and what the project
// has for it (loadable/LoadMissing.hpp). Without the loader, stock's own machine stands in.
//
// An `.openxy` is checked first, and stock's reader then gets the file at its project
// (sdkProjectOpen). Its parts are read last: staging players lets go of what the open project has
// for them, so a file that can't be opened must not get that far. An `.xy` loads as on stock, and
// then its companion is looked for. The loader is asked what a number means that none lists, and
// those it doesn't know stay as saved.
#include "CompanionReader.hpp"
#include "MachineRecord.hpp"
#include "ProjectCompanion.hpp"
#include "ProjectNames.hpp"

using opxy::u32;

/// Stock's deserialize, with what mods and Open-XY's features keep.
/// @param project The project buffer, which nothing reads yet.
/// @param path The project's path.
/// @return 0 when it can't be opened.
extern "C" u32 sdkProjectLoad(void* project, const char* path) __asm__("sdk_project_load");
/// Stock's reader opens its file here (8d590d7c).
/// @param path The path.
/// @param mode How.
/// @return The file.
extern "C" void* sdkProjectOpen(const char* path, const char* mode) __asm__("sdk_project_open");
/// Give track control machines what the loaded project holds for them: generated in startup.cpp.
/// @param section The document at open-xy.control (Parser), or null for none.
/// @param path The project's path.
/// @return Whether all of it was taken.
extern "C" u32 sdkProjectLoaded(void* section, const char* path) __asm__("sdk_project_loaded");
/// The machine ID of this build's next player that has one (PlayerMachines.cpp).
/// @param index Where to look from in the player table, 0 at first. It moves past the player.
/// @param type Set to its type.
/// @return The ID, or null past the last. kit_absent, which answers null, in a build without them.
extern "C" const char* sdkPlayerMachine(u32* index, u32* type) __asm__("sdk_player_machine");
/// Show what is waiting, once a GUI frame (SynthControls.cpp sdk_send_refresh).
extern "C" void sdkProjectNoticeFrame() __asm__("sdk_project_notice_frame");

/// What the numbers in the project loaded last meant (ProjectCompanion.hpp).
u32 sdk_companion_outcome;

unsigned char opxy::platform::project_json::chunk[kChunkBytes];

namespace opxy::platform::project_file {
ModMemory modMemory;

namespace {
/// The file stock's reader gets when it opens its path.
File* handed;

/// The loader's word for a kind.
/// @param kind The kind, not None.
/// @return What sdkLoaderNumber calls its pool.
u32 poolOf(ModKind kind)
{
    return kind == ModKind::Engine ? 0 : kind == ModKind::Effect ? 1 : 2;
}
/// This firmware's number for one that a project from before project files doesn't explain.
/// @param kind What it stands for.
/// @param number It.
/// @return It, or 0 when no mod here had it.
u32 unlistedHere(ModKind kind, u32 number)
{
    return sdkLoaderUnlisted(poolOf(kind), number);
}
/// Change a project's numbers to this firmware's.
/// @param project The project buffer.
/// @param mods Its mods.
/// @param complete Whether they are all it uses.
void translate(void* project, ProjectMods& mods, bool complete)
{
    const NumbersHere numbers = {numberHere, complete ? nullptr : unlistedHere};
    sections.leftOut = !mods.translate(project, numbers) || sections.leftOut;
}
/// Stock's deserialize.
/// @param project The project buffer.
/// @param path The file's path.
/// @return Whether it could read it.
bool deserialize(void* project, const char* path)
{
    return stock<u32(void*, const char*)>(OPXY_STOCK(8d599b10))(project, path) != 0;
}

/// Read the parts, for the services to stage.
/// @param zip The file.
/// @return False when one is damaged.
bool readParts(ZipReader& zip)
{
    return zip.eachName([&](const char* entry) {
        static constexpr char kFolder[] = "parts/";
        Path name(entry);
        if (!startsWith(entry, kFolder) || !name.dropEnding(".json")) {
            return true;
        }
        const bool ready = zip.find(entry) == ZipReader::Found::Ready;
        Parser p{project_json::Source(zip)};
        u32 version = 0;
        bool ours = false;
        bool read = false;
        if (!knownSection(p, name.text() + sizeof kFolder - 1, true, version, ours, read)) {
            sections.leftOut = true;
            return true;
        }
        sections.leftOut = sections.leftOut || !ours;
        return ready && !zip.failed();
    });
}
/// Read the parts of a project that stock has loaded.
/// @param path The file.
/// @return False when one is damaged.
bool readParts(const char* path)
{
    File* const file = openFile(path, "rb");
    if (!file) {
        return false;
    }
    ZipReader zip(file, project_json::chunk, project_json::kChunkBytes);
    const bool read = zip.open() && readParts(zip);
    closeFile(file);
    return read;
}
/// Check a project file, read its mods, and go to stock's own part of it.
/// @param zip The file.
/// @return Null, or why it can't be opened.
const char* readFile(ZipReader& zip)
{
    if (!zip.open() || zip.find("openxy.json") != ZipReader::Found::Ready) {
        return kCantOpen;
    }
    Parser p{project_json::Source(zip)};
    const ProjectMods::Read read = modMemory.next().read(p);
    if (read != ProjectMods::Read::Whole || zip.failed()) {
        return read == ProjectMods::Read::Newer ? kTooNew : kCantOpen;
    }
    return zip.find("project.xy") == ZipReader::Found::Ready ? nullptr : kCantOpen;
}
/// Let the control service read its part, now that the project is loaded.
/// @param path The file.
void loadControl(const char* path)
{
    File* const file = sections.control ? openFile(path, "rb") : nullptr;
    ZipReader zip(file, project_json::chunk, project_json::kChunkBytes);
    if (file && zip.open() && zip.find("parts/open-xy.control.json") == ZipReader::Found::Ready) {
        Parser p{project_json::Source(zip)};
        if (!sdkProjectLoaded(&p, path)) {
            sections.leftOut = true;
        }
    } else {
        sdkProjectLoaded(nullptr, path);
        sections.leftOut = sections.leftOut || sections.control;
    }
    if (file) {
        closeFile(file);
    }
}
/// Open a project file.
/// @param project The project buffer.
/// @param path The file.
/// @return Null, or why it can't be opened.
const char* loadFile(void* project, const char* path)
{
    File* const file = openFile(path, "rb");
    if (!file) {
        return kCantOpen;
    }
    ZipReader zip(file, project_json::chunk, project_json::kChunkBytes);
    if (const char* const why = readFile(zip)) {
        closeFile(file);
        return why;
    }
    handed = file; // stock's reader closes it
    const bool loaded = deserialize(project, path);
    if (handed) {
        closeFile(handed);
        handed = nullptr;
    }
    if (!loaded || !readParts(path)) {
        return kCantOpen;
    }
    sdk_companion_outcome = 2;
    translate(project, modMemory.next(), true);
    publishSections(project);
    loadControl(path);
    modMemory.swap();
    return nullptr;
}

/// Let the control service read its section of a companion.
/// @param from The companion.
/// @param path The project.
void loadControl(const Path& from, const char* path)
{
    File* const file = sections.control ? openFile(from.text(), "rb") : nullptr;
    bool found = false;
    if (file) {
        Parser p{project_json::Source(file, companion::kMostBytes)};
        p.object([&](const Text& key) {
            if (!key.is("sections")) {
                return p.skip();
            }
            return p.object([&](const Text& name) {
                if (found || !name.is("open-xy.control")) {
                    return p.skip();
                }
                found = true;
                const bool whole = sdkProjectLoaded(&p, path) != 0;
                sections.leftOut = sections.leftOut || !whole;
                return whole;
            });
        });
        closeFile(file);
    }
    if (!found) {
        sdkProjectLoaded(nullptr, path);
    }
}
/// Apply the companion of a project that stock has loaded, if there is one for it.
/// @param project The project buffer.
/// @param path The project.
void loadCompanion(void* project, const char* path)
{
    Path from(path);
    ProjectMods& mods = modMemory.next();
    mods.shorten(0);
    const bool found = from.whole() && companion::find(path, from, mods);
    if (!found) {
        beginSections(); // forget what one for another save has said
    }
    sdk_companion_outcome = !found ? 0 : companion::contents.machines ? 2 : 1;
    if (sdk_companion_outcome != 2) {
        mods.shorten(0); // for another OS version, its numbers too
    } else if (!companion::contents.types && sections.players) {
        mods.addPlayers(project, sections.named); // from before 0.9.0
    }
    translate(project, mods, false);
    publishSections(project);
    loadControl(companion::beside(from.text(), ".oxy"), path);
    modMemory.swap();
}

/// What the GUI is to show next.
const char* volatile notice;
/// Frames it has waited.
u32 noticeWait;
/// Frames a notice waits at most for stock's own popup, such as "saved", to go.
constexpr u32 kNoticeWait = 300;
} // namespace

u32 numberHere(ModKind kind, const char* id, const char* name)
{
    if (kind == ModKind::Player) {
        u32 type = 0;
        u32 i = 0;
        while (const char* const here = sdkPlayerMachine(&i, &type)) {
            if (type < kFirstModNumber && same(here, id)) {
                return type;
            }
        }
        return sdkLoaderNumber(poolOf(kind), id, name);
    }
    for (const CompanionMachine* m = sdk_companion_machines; m->id; ++m) {
        const u32 number = static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(m->number));
        if (number && number < kFirstModNumber && m->effect == (kind == ModKind::Effect) &&
            same(m->id, id)) {
            return number;
        }
    }
    return sdkLoaderNumber(poolOf(kind), id, name);
}

void notify(const char* text)
{
    notice = text;
}
} // namespace opxy::platform::project_file

namespace file = opxy::platform::project_file;
using opxy::platform::stock;

void* sdkProjectOpen(const char* path, const char* mode)
{
    if (file::File* const handed = file::handed) {
        file::handed = nullptr;
        return handed;
    }
    return file::openFile(path, mode);
}

u32 sdkProjectLoad(void* project, const char* path)
{
    // A project may load before startup has built the machine tables. Stock's reader already asks
    // for this selection's players.
    sdk_machine_tables();
    opxy::platform::master_processor::clear_pending();
    file::beginSections();
    const file::Path here = file::toLoad(path);
    const char* why = nullptr;
    bool loaded = false;
    if (file::endsWith(here.text(), file::kEnding)) {
        why = file::loadFile(project, here.text());
        loaded = !why;
    } else {
        loaded = file::deserialize(project, here.text());
        if (loaded) {
            file::loadCompanion(project, here.text());
        }
    }
    if (!loaded) {
        file::beginSections();
#ifdef OPXY_MULTI_LFO
        opxy::platform::multi_lfo::loadEnd(0, false, project);
#endif
        // Stock opens a duplicate also when there was no room for it, which has been said by then.
        if (why && file::isThere(here.text())) {
            file::notify(why);
        }
        file::keepAside(here.text());
    } else if (file::sections.leftOut) {
        file::notify(file::kLeftOut);
        file::keepAside(here.text());
    }
    return loaded ? 1 : 0;
}

void sdkProjectNoticeFrame()
{
    const char* const text = file::notice;
    if (!text) {
        return;
    }
    if (stock<int()>(OPXY_STOCK(8d5492b0))() && ++file::noticeWait < file::kNoticeWait) {
        return;
    }
    file::notice = nullptr;
    file::noticeWait = 0;
    // As ExtensionStock.cpp extension_notify. The fourth argument is the seconds as binary32, 2.0.
    static constexpr u32 kTwoSeconds = 0x40000000;
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(text, 1, 0, kTwoSeconds);
}
