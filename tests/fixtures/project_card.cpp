// Projects on a card: the real units for saving, opening, names and history (project_stock.hpp, ProjectNames.cpp), with
// stock's own part of "save", its history and its copy as small doubles. tests/test_project_card.py runs it.
//
// project_card <card> <steps...>: a path under /fat32/ is in <card>/fat32. Environment: FAIL=n, FULL=1, LOSE=n and
// CUT=n, HALFWAY=1 as host_storage.hpp's; OPEN and STOCK_OPEN, which project op1.json says is open (ours, stock's). Steps:
//   mod <version>          the loader runs karplus from here on: or "off"
//   full <count>           so many mods more in the open project's data
//   engine <number>        the pattern's from here on
//   save <path> <text>     stock saves a project that holds <text>
//   save-open <text>       "save": stock's history copy, its save and its popup
//   rename <name> <text>   "rename" of the open project, which saves it first
//   save-as <name> <text>  "save as"
//   load <path>            prints the text and the engine number of its one pattern, or "refused"
//   history <path>         the version a history forgets
//   copy <from> <to>       stock duplicates a project that isn't open
//   name <name>            what "save as" makes of a typed name
//   number <name>          a taken name's next one
//   ending <text>          a history file's name or an autosave's
//   taken <path>, listed <ending>
//   row <path>             the file's text in the project list
//   refreshed <any>        whether the list reads the card again since the last time asked
//   next <name>            a folder's entry as a typed name is compared with it
// At the end: what the popup showed, "open:<path>", and "calls:<n>", the calls that changed the card.
#include "player_machines.hpp"
#include "project_master.hpp"
#define PROJECT_CONTROL
#define PROJECT_LOCKS
#define PROJECT_RECORDS
#include "project_stock.hpp"

using opxy::platform::Address;

namespace {
const char* number(unsigned n) { return reinterpret_cast<const char*>(static_cast<Address>(n)); }
opxy::platform::CompanionMachine rows[8] = {
    {"karplus", number(41), number(90), false}, {"strings", number(42), number(91), false}, {"wordy", number(43), number(92), false}};
void add_row(u32 pool, const char* id, u32 at) {  // a mod the loader keeps
    static u32 count = 3;
    if (count == 7) std::abort();
    rows[count++] = {id, number(at), number(93), pool == 1};
}

// Built in.
opxy::platform::NamedRecord built_in(u32 row, const char* name, const char* version) {
    opxy::platform::NamedRecord record = {};
    record.companion = &rows[row];
    record.name = name;
    record.version = version;
    return record;
}
const std::string wordy_name = std::string(63, 'n') + "\u00e9 and more", wordy_version(70, '1');
const opxy::platform::NamedRecord strings = built_in(1, "Strings", "2.0.0"),
                                  wordy = built_in(2, wordy_name.c_str(), wordy_version.c_str());
const opxy::platform::ExtensionMod extension_mods[] = {{"test.eq", "Test EQ", "1.1.0"}, {"own.eq", "Own EQ", nullptr}, {}};
bool staged;
u32 more;  // mods with data beside the pattern's
std::string wrote, held;  // a mod that writes its data, and one whose data is only held

// The project: one pattern on the first track, and a text.
alignas(8) unsigned char project[0x54076c];
std::string text;
u32& patterns() { return *reinterpret_cast<u32*>(project + 0xd7c + 0x53f40); }
u32& engine() { return *reinterpret_cast<u32*>(project + 0xd7c + 0x18); }
u32* send() { return reinterpret_cast<u32*>(project + 0xd7c + 14 * 0x53f44); }  // its first send's pattern, which the file doesn't have
std::string project_bytes(void*) { return std::string(reinterpret_cast<const char*>(&engine()), 4) + text; }
u32 read_project(void*, std::FILE* file) {
    u32 length = 0;
    patterns() = 1;
    if (std::fread(&engine(), 4, 1, file) != 1) return 0;
    text.clear();
    for (int c; length++ < 4000 && (c = std::fgetc(file)) != EOF && c != '.';) text += static_cast<char>(c);
    return 1;
}
const char* loaded;  // the version of karplus
bool stopped;        // it has run with this project
u32 running(u32 number, const char* id, const char** name, const char** version) {
    if (first_missing() && number >= first_missing()) {
        *name = missing[number - first_missing()].name;
        *version = missing[number - first_missing()].version;
        return 3;
    }
    *name = "Karplus";
    *version = loaded;
    return !loaded || std::strcmp(id, "karplus") ? 0 : stopped ? 2 : 1;
}

// ---- What stock does ----
unsigned char saved;
void* job;
void append(StockString* to, const std::string& all) { project_stock::set_string(to, all.c_str()); }
void* add_ending(StockString* out, const StockString* name, const char* ending) {
    append(out, std::string(name->chars()) + ending);
    return out;
}
void* add(StockString* to, const char* more) {
    const std::string all = to->chars() + std::string(more);
    append(to, all);
    return to;
}
// The open project's name (8d4e19d8), and a free path among the user's projects for a name (8d573acc).
void* active_name(StockString* out) {
    const std::string& path = project_stock::open_path;
    const auto slash = path.rfind('/');
    append(out, path.substr(slash + 1, path.rfind('.') - slash - 1));
    return out;
}
void* free_name(StockString* out, const StockString* name) {
    const std::string base = "/fat32/projects/user/" + std::string(name->chars());
    StockString made;
    project_stock::set_string(&made, base.c_str());
    sdkProjectName(out, &made, ".xy");
    for (int number = 1; sdkProjectTaken(out->chars()); ++number) append(out, base + " " + std::to_string(number) + ".openxy");
    return out;
}
StockString typed;
bool refreshed;
void refresh_list() { refreshed = true; }
void* part_of(StockString* out, const StockString* all, u32 from, u32 count) {
    append(out, std::string(all->chars()).substr(from, count));
    return out;
}
// Stock's copy says that it went well when the card was full, or its last write failed.
u32 copy(const char* from, const char* to, u32) {
    void* const in = host_storage::open(from, "rb");
    if (!in) return 0;
    void* const out = host_storage::open(to, "wb");
    if (!out) {
        host_storage::close(in);
        return 0;
    }
    char bytes[64];
    while (const u32 n = host_storage::read(bytes, 1, sizeof bytes, in)) host_storage::write(bytes, 1, n, out);
    host_storage::close(in);
    if (host_storage::close(out)) std::fclose(std::fopen(host_storage::real(to).c_str(), "wb"));
    return 1;
}
// "save" (8d574804): a copy in the song's history, then the save (8d585e98).
void save_open(void* given) {
    if (given != job) std::abort();
    saved = 0;
    if (project_stock::open_path.rfind("/fat32/autosave/", 0) == 0) {
        StockString name, to;
        active_name(&name);
        free_name(&to, &name);
        project_stock::open_path = to.chars();
    }
    const std::string path = project_stock::open_path;
    if (host_storage::exists(path.c_str())) {
        const auto slash = path.rfind('/');
        const std::string history = path.substr(0, slash) + "/backups", folder = history + path.substr(slash);
        host_storage::make_folder(history.c_str(), 0);
        host_storage::make_folder(folder.c_str(), 0);
        char last[16];
        for (int i = 0;; ++i) {
            std::snprintf(last, sizeof last, "%04d.xy", i);
            StockString name;
            sdkProjectEnding(&name, last);
            const std::string version = folder + "/" + name.chars();
            if (host_storage::exists(version.c_str())) continue;
            if (!sdkProjectRemember(path.c_str(), version.c_str(), 0)) return;
            break;
        }
    }
    saved = project_stock::save_open(project, path.c_str()) != 0;
}
void saved_popup() { std::printf("popup:saved\n"); }
void queue(void*, u32, void (*run)(void*), void (*done)()) {
    run(job);
    done();
}
struct {
    unsigned char head[11];
    char name[245];
} entry;
unsigned char* next_file(void*) { return entry.head; }
StockString string(const char* from) {
    StockString made;
    project_stock::set_string(&made, from);
    return made;
}
}  // namespace
const opxy::platform::CompanionMachine* sdk_companion_machines = rows;
const opxy::platform::NamedRecord* const sdk_machine_records[] = {&strings, &wordy};
const u32 sdk_machine_record_count = 2;
void sdkProjectKept(void* given, const char*) {
    auto& part = *static_cast<opxy::platform::project_file::PartWriter*>(given);
    for (u32 i = 0; i < more; ++i) part.mod(("mod" + std::to_string(i)).c_str(), true);
    if (!wrote.empty()) part.mod(wrote.c_str(), true);
    if (!held.empty()) part.mod(held.c_str(), false);
}
u32 sdkProjectLoaded(void*, const char*) { return 0; }
// The step locks' service, for whether it is left with something of a file that wasn't opened.
void sdkProjectLocksBegin() { staged = false; }
void sdkProjectLocksByte(u32) { staged = true; }
u32 sdkProjectLocksLoaded(void*, u32) { return staged; }
u32 sdkProjectLocksCopying() { return 0; }
u32 sdkProjectLocksCopied(void*, u32) { return 0; }
void sdkProjectLocksWrite(void*, void*) {}

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8c041b1c: return reinterpret_cast<Address>(&add_ending);
    case 0x8c04162e: return reinterpret_cast<Address>(&part_of);
    case 0x8c050bbe: return reinterpret_cast<Address>(&add);
    case 0x8c040a6c: return reinterpret_cast<Address>(&copy);
    case 0x8d574804: return reinterpret_cast<Address>(&save_open);
    case 0x8d54a224: return reinterpret_cast<Address>(&saved_popup);
    case 0x8d4dd728: return reinterpret_cast<Address>(&queue);
    case 0x8c0be6a4: return reinterpret_cast<Address>(&next_file);
    case 0x8d4e19d8: return reinterpret_cast<Address>(&active_name);
    case 0x8d573acc: return reinterpret_cast<Address>(&free_name);
    case 0x8d56e2a0: return reinterpret_cast<Address>(&refresh_list);
    case 0x84ebaae4: return reinterpret_cast<Address>(&typed);
    case 0x8406f47c: return reinterpret_cast<Address>(&saved);
    }
    if (const Address at = project_stock::at(address)) return at;
    std::abort();
}

int main(int argc, char** argv) {
    const auto setting = [](const char* name) {
        const char* const value = std::getenv(name);
        return std::string(value ? value : "");
    };
    host_storage::root = argc > 1 ? argv[1] : "";
    host_storage::fail_at = std::atoi(setting("FAIL").c_str());
    host_storage::full = !setting("FULL").empty();
    host_storage::lose_at = std::atoi(setting("LOSE").c_str());
    host_storage::cut_at = std::atoi(setting("CUT").c_str());
    host_storage::halfway = !setting("HALFWAY").empty();
    project_stock::open_path = setting("OPEN");
    project_stock::stock_path = setting("STOCK_OPEN");
    project_stock::write = project_bytes;
    project_stock::read = read_project;
    project_loader_mod = running;
    project_extension_mods = extension_mods;
    mod_missing = add_row;
    patterns() = 1;
    engine() = 41;
    for (int i = 2; i < argc; ++i) {
        const std::string step = argv[i];
        const char* const first = i + 1 < argc ? argv[++i] : "";
        if (step == "save") {
            text = std::string(argv[++i]) + ".";
            std::printf("%s\n", project_stock::save_open(project, first) ? "saved" : "failed");
        } else if (step == "save-open") {
            text = std::string(first) + ".";
            sdkProjectQueue(nullptr, 0, nullptr, sdkProjectTick);
        } else if (step == "rename" || step == "save-as") {
            text = std::string(argv[++i]) + ".";
            project_stock::set_string(&typed, first);
            if (step == "rename") {
                sdkProjectRenameOpen(job);
            } else {
                std::string& open = project_stock::open_path;
                open = open.substr(0, open.rfind('/') + 1) + first + ".openxy";
                sdkProjectSaveOpen(job);
            }
        } else if (step == "load") {
            if (sdkProjectLoad(project, first)) std::printf("%s number %u\n", text.c_str(), engine());
            else std::printf(staged ? "refused, staged\n" : "refused\n");
        } else if (step == "mod") {
            stopped = !std::strcmp(first, "stops");
            if (!stopped) loaded = std::strcmp(first, "off") ? first : nullptr;
        } else if (step == "writes") {
            wrote = first;
        } else if (step == "holds") {
            held = first;
        } else if (step == "engine") {
            engine() = static_cast<u32>(std::atoi(first));
        } else if (step == "effect") {
            send()[0x18 / 4] = static_cast<u32>(std::atoi(first));
            send()[0x53f40 / 4] = 1;
        } else if (step == "full") {
            more = static_cast<u32>(std::atoi(first));
        } else if (step == "heap") {
            host_heap::full = !std::strcmp(first, "full");
        } else if (step == "history") {
            sdkProjectForget(first);
        } else if (step == "copy") {
            std::printf("%s\n", sdkProjectDuplicate(first, argv[++i], 0) ? "copied" : "failed");
        } else if (step == "remember") {
            std::printf("%s\n", sdkProjectRemember(first, argv[++i], 0) ? "copied" : "failed");
        } else if (step == "name" || step == "number" || step == "ending") {
            StockString out = string(first);
            const StockString name = string(first);
            if (step == "name") sdkProjectName(&out, &name, ".xy");
            else if (step == "number") sdkProjectNumber(&out, " 2.xy");
            else sdkProjectEnding(&out, first);
            std::printf("%s\n", out.chars());
        } else if (step == "taken") {
            std::printf("%u\n", sdkProjectTaken(first));
        } else if (step == "listed") {
            const StockString ending = string(first);
            std::printf("%u\n", sdkProjectListed(&ending, ".xy"));
        } else if (step == "row") {
            const std::string path = first, name = path.substr(path.rfind('/') + 1);
            const StockString strings[] = {string(name.c_str()), string(first)};
            StockString out = string("");
            sdkProjectRow(&out, strings, 0, static_cast<u32>(name.rfind('.')));
            std::printf("%s\n", out.chars());
        } else if (step == "refreshed") {
            std::printf("%d\n", refreshed);
            refreshed = false;
        } else if (step == "next") {
            std::snprintf(entry.name, sizeof entry.name, "%s", first);
            sdkProjectNext(nullptr);
            std::printf("%s\n", entry.name);
        } else {
            return 2;
        }
        sdkProjectNoticeFrame();
    }
    if (host_storage::left_open) return 3;
    std::printf("open:%s\ncalls:%d\n", project_stock::open_path.c_str(), host_storage::calls);
    return 0;
}
