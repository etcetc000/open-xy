/// @file
/// @brief Projects are saved as `.openxy`: the names of new ones, their history, and what counts as
/// a project (docs/project-file.md).
//
// Stock 1.2.1 has the ending `.xy` as a text in each function that makes, looks for or lists a
// name. Each call that gets it goes through here. What a file on the card already has as its ending
// stays: only a save writes the new one.
#include "ProjectNames.hpp"

#include "ProjectBackup.hpp"
#include "ProjectJson.hpp"
#include "ProjectZipReader.hpp"
#include "StockString.hpp"

using opxy::i32;
using opxy::u32;

namespace opxy::platform::project_file {
bool workspaceBlocked;
Path renamedTo;

namespace {
/// The history copy that the running save has made, or nothing.
Path copied;

/// A path or name with another ending.
/// @param text It, with the ending `from`.
/// @param from Its ending.
/// @param to The other.
/// @return It with the other, or as it is when it ends otherwise.
Path withEnding(const char* text, const char* from, const char* to)
{
    Path path(text);
    if (path.whole() && path.dropEnding(from)) {
        path.put(to);
    }
    return path;
}
/// Whether a project is there, whichever ending it has.
/// @param name Its path without the ending.
/// @return True when its name is taken.
bool taken(const Path& name)
{
    return isThere(name, kEnding) || isThere(name, kStockEnding);
}
/// Copy a file. Stock's own copy doesn't say when the card is full.
/// @param from Its path.
/// @param to The copy's.
/// @param stay What stock's copy takes third.
/// @return False when there is no whole copy; none is left then.
bool copyFile(const char* from, const char* to, u32 stay)
{
    const bool copied =
        stock<u32(const char*, const char*, u32)>(OPXY_STOCK(8c040a6c))(from, to, stay) != 0;
    if (copied && sizeOf(from) == sizeOf(to)) {
        return true;
    }
    removeFile(to);
    return false;
}
/// Characters of the number of a save.
constexpr u32 kStampDigits = 8;
/// Find the number of the save in what track control keeps (docs/projects.md, `home-stamp`),
/// written as every writer does.
/// @param line What stands before it, from the line's end on.
/// @param read Gives the next bytes: called with memory and its size, answers how many.
/// @return Where its 8 digits start, or 0 when there are none: another program can write a shorter
/// one.
template <class Read> u32 findStamp(const char* line, Read read)
{
    char bytes[256];
    u32 matched = 0;
    u32 digits = 0;
    u32 at = 0;
    while (const u32 count = read(bytes, sizeof bytes)) {
        for (u32 i = 0; i < count; ++i, ++at) {
            const char c = bytes[i];
            if (line[matched]) {
                matched = c == line[matched] ? matched + 1 : c == line[0] ? 1 : 0;
            } else if (digits == kStampDigits) {
                return c == '"' ? at - digits : 0;
            } else if (project_json::isDigit(c) || (c >= 'a' && c <= 'f')) {
                ++digits;
            } else {
                return 0;
            }
        }
    }
    return 0;
}
/// Give a copy that was just made a number of its own, so that a machine can tell it from an
/// earlier copy of the same save, whatever their names were.
/// @param path A project file, or the companion of a project of Open-XY up to 0.9.
/// @return False when it failed, and the file may be damaged. One without a number stays as it is.
bool stampCopy(const char* path)
{
    File* const file = openFile(path, "r+b");
    if (!file) {
        return false;
    }
    __UINT64_TYPE__ now = stock<__UINT64_TYPE__(u32, u32)>(OPXY_STOCK(8d5be290))(0, 0);
    const u32 stamp = crc32(crc32(0, path, lengthOf(path)), &now, sizeof now);
    char digits[kStampDigits];
    for (u32 i = 0; i < kStampDigits; ++i) {
        digits[i] = "0123456789abcdef"[stamp >> (28 - 4 * i) & 15];
    }
    bool good = true;
    if (endsWith(path, kEnding)) {
        ZipReader zip(file, project_json::chunk, project_json::kChunkBytes);
        // One that isn't whole is left for the opening to refuse.
        if (zip.open() && zip.find("parts/open-xy.control.json") == ZipReader::Found::Ready) {
            const u32 at = findStamp("\n  \"home-stamp\": \"", [&](char* to, u32 bytes) {
                return zip.read(to, bytes);
            });
            good = !zip.failed() && (!at || zip.replace(at, digits, kStampDigits));
        }
    } else {
        const u32 at = findStamp("\n      \"home-stamp\": \"", [&](char* to, u32 bytes) {
            return stock<u32(void*, u32, u32, File*)>(OPXY_STOCK(8fed05bc))(to, 1, bytes, file);
        });
        good = !at || (seekTo(file, at) && writeTo(digits, kStampDigits, 1, file) == 1);
    }
    return closeFile(file) && good;
}
/// The file of a project that stock knows by a path with our ending: a copy it has just made of one
/// with its own ending has that too.
/// @param path The path.
/// @return The file's.
Path onCard(const char* path)
{
    const Path stocks = withEnding(path, kEnding, kStockEnding);
    return !isThere(path) && isThere(stocks.text()) ? stocks : Path(path);
}
/// Whether a path is a project of stock's or of Open-XY up to 0.9 that a save moves to "backups".
/// @param path The path.
/// @return False for one that is there already, a factory project, an autosave and the workspace.
bool isOld(const char* path)
{
    return startsWith(path, "/fat32/projects/") && endsWith(path, kStockEnding) &&
           !isWithin(path, kBackups) && !same(path, kStockWorkspace);
}
/// Say which project is open.
/// @param path Its path.
void setOpenPath(const Path& path)
{
    StockString text = {};
    stock<void(StockString*, const char*)>(OPXY_STOCK(8c041788))(&text, path.text());
    setOpenProject(text);
    text.free();
}
/// Give the open project the name it will be saved under. One from "backups" becomes a new one of
/// the user's, as stock does it for an autosave. An old one gets our ending. Not inline, so that
/// its paths are off the file thread's stack when the save comes.
/// When the power went after the move to "backups", its old path can still be the open one: then it
/// goes on as the new file.
/// @param path Its path.
[[gnu::noinline]] void nameOpenProject(const char* path)
{
    if (isWithin(path, kBackups)) {
        StockString name = {};
        stock<void(StockString*)>(OPXY_STOCK(8d4e19d8))(&name);
        StockString to = {};
        stock<void(StockString*, const StockString*)>(OPXY_STOCK(8d573acc))(&to, &name);
        setOpenProject(to);
        to.free();
        name.free();
    } else if (isOld(path)) {
        Path to(path);
        to.dropEnding(kStockEnding);
        if (isThere(path) && isThere(to, kEnding)) {
            to = freeName(to, taken);
        }
        to.put(kEnding);
        if (to.whole()) {
            setOpenPath(to);
        }
    }
}
/// Find the path that "rename" gives the open project: the typed name in its folder. Stock looked
/// for the name before the project got the path it is saved under, which may be in another folder.
/// @param name The name.
[[gnu::noinline]] void findNewName(const char* name)
{
    StockString open = openProject();
    const Path from(open.chars());
    open.free();
    Path to = from;
    to.drop(lengthOf(nameOf(from.text())));
    to.put(name);
    Path own = from;
    own.dropEnding(kEnding);
    // "Song" for "song": the card finds the project itself under the new name.
    if (lengthOf(own.text()) != lengthOf(to.text()) || !isWithin(own.text(), to.text())) {
        to = freeName(to, taken);
    }
    to.put(kEnding);
    if (to.whole()) {
        renamedTo = to;
    }
}
/// Give the open project, which has just been saved, that name.
[[gnu::noinline]] void renameOpenProject()
{
    StockString open = openProject();
    const Path from(open.chars());
    open.free();
    if (*renamedTo.text() && renameFile(from.text(), renamedTo.text())) {
        renameFile(historyOf(from.text()).text(), historyOf(renamedTo.text()).text());
        setOpenPath(renamedTo);
    }
}
/// The project list reads the card again when it is next shown.
void refreshList()
{
    stock<void()>(OPXY_STOCK(8d56e2a0))();
}
/// Stock's result of the last named save.
/// @return Whether it went well.
bool savedWell()
{
    return byte(OPXY_STOCK(8406f47c)) != 0;
}
/// Finish a save that was cut off after the old file was gone: replacing one takes the card two
/// steps.
/// @param path The project file.
void recover(const char* path)
{
    // The second name is there only when the first was older.
    static constexpr const char* kEndings[] = {kSecondPartial, kPartial};
    for (const char* const ending : kEndings) {
        const Path partial(path, ending);
        if (endsWith(path, kEnding) && partial.whole() && !isThere(path) &&
            isWhole(partial.text(), project_json::chunk, project_json::kChunkBytes)) {
            renameFile(partial.text(), path);
        }
    }
}
/// Take over which project is open from the entry that stock and Open-XY up to 0.9 use, or give it
/// a new name.
void takeOpenProject()
{
    struct Json {
        u32 words[3];
    } value = {};
    stock<void(Json*, u32)>(OPXY_STOCK(8c0555c0))(&value, 0);
    stock<void(u32, const char*, const char*, Json*)>(OPXY_STOCK(8d4e11a8))(
        0, "global", "active_project_path", &value);
    StockString path = {};
    stock<void(StockString*, Json*)>(OPXY_STOCK(8c054252))(&path, &value);
    stock<void(Json*)>(OPXY_STOCK(8c053fc0))(&value);
    if (path.length) {
        setOpenProject(path);
    } else {
        Path name = freeName(Path(kUserFolder, "unnamed"), taken);
        name.put(kEnding);
        setOpenPath(name);
    }
    path.free();
}
} // namespace

Path toLoad(const char* path)
{
    if (!same(path, kStockWorkspace)) {
        return onCard(path);
    }
    recover(kWorkspace);
    const bool ours = isThere(kWorkspace);
    StockString open = openProject();
    recover(open.chars());
    // A first start that was cut off can have saved the workspace and not yet the name.
    if (!ours || !open.length) {
        takeOpenProject();
    }
    open.free();
    return Path(ours ? kWorkspace : path);
}

void keepAside(const char* path)
{
    if (!same(path, kWorkspace) || !isThere(path)) {
        return;
    }
    Path to = freeName(Path(kUserFolder, "workspace"), taken);
    to.put(kEnding);
    workspaceBlocked = !to.whole() || !copyFile(path, to.text(), 0);
}
} // namespace opxy::platform::project_file

namespace file = opxy::platform::project_file;
using opxy::platform::stock;
using opxy::platform::StockString;

extern "C" {
/// Stock adds `.xy` to a name (8c041b1c): in "save as", the check of a typed name and the first
/// free name.
/// @param out The new string.
/// @param name The name.
/// @param ending Stock's ending, not used.
/// @return What stock's returns.
void* sdkProjectName(StockString* out, const StockString* name,
                     const char* ending) __asm__("sdk_project_name");
/// Stock makes a string (8c041788) of a history file's name or an autosave's ending.
/// @param out The string.
/// @param text The text, which ends with `.xy`.
/// @return What stock's returns.
void* sdkProjectEnding(StockString* out, const char* text) __asm__("sdk_project_ending");
/// Stock adds " 2.xy" to a name that is taken (8c050bbe).
/// @param name The name.
/// @param text What it adds.
/// @return What stock's returns.
void* sdkProjectNumber(StockString* name, const char* text) __asm__("sdk_project_number");
/// Stock asks whether a new project's path is free (8c040c24).
/// @param path It.
/// @return Not 0 when a project has the name, with either ending.
u32 sdkProjectTaken(const char* path) __asm__("sdk_project_taken");
/// Stock reads the next file of a folder (8c0be6a4), to compare it with a typed name.
/// @param folder The folder.
/// @return The entry, a stock project's with our ending.
unsigned char* sdkProjectNext(void* folder) __asm__("sdk_project_next");
/// The project list compares a file's ending with `.xy` (8c09f680).
/// @param ending The file's.
/// @param text `.xy`.
/// @return 1 when the file is a project.
u32 sdkProjectListed(const StockString* ending, const char* text) __asm__("sdk_project_listed");
/// Stock takes the ending off a file's name (8c04162e), for its row in the project list.
/// @param out The row's text.
/// @param name The file's name. In stock's caller the next string is its path.
/// @param from 0.
/// @param count The characters without the ending.
/// @return What stock's returns.
void* sdkProjectRow(StockString* out, const StockString* name, u32 from,
                    u32 count) __asm__("sdk_project_row");
/// Stock deletes the oldest version in a history (8c0409c4), by a name it makes of the number.
/// @param path It.
/// @return 0.
i32 sdkProjectForget(const char* path) __asm__("sdk_project_forget");
/// Stock copies a project to its history before a save (8c040a6c).
/// @param from The project.
/// @param to The version.
/// @param stay What stock's copy takes third.
/// @return Not 0 when it went well.
u32 sdkProjectRemember(const char* from, const char* to, u32 stay) __asm__("sdk_project_remember");
/// Stock duplicates a project that isn't open (8c040a6c).
/// @param from The project.
/// @param to The new one's path, with our ending.
/// @param stay What stock's copy takes third.
/// @return Not 0 when it went well.
u32 sdkProjectDuplicate(const char* from, const char* to,
                        u32 stay) __asm__("sdk_project_duplicate");
/// Stock hands "save" (8d574804) to its file thread (8d4dd728).
/// @param name,argument,job,done What stock's call takes: the last two are what runs there and what
/// runs on the main thread afterwards.
void sdkProjectQueue(void* name, u32 argument, void (*job)(void*),
                     void (*done)()) __asm__("sdk_project_queue");
/// Stock saves the open project (8d574804): in that job, and as a part of "save as".
/// @param job Stock's argument.
void sdkProjectSaveOpen(void* job) __asm__("sdk_project_save_open");
/// Stock's job for "rename" (8d572878), which this takes the place of: save the open project, and
/// give its file and its history the typed name. Stock's own deletes a project that has the new
/// name.
/// @param job Stock's argument.
void sdkProjectRenameOpen(void* job) __asm__("sdk_project_rename_open");
/// Stock shows that "save" is done (8d54a224).
void sdkProjectTick() __asm__("sdk_project_tick");
}

void* sdkProjectName(StockString* out, const StockString* name, const char* /*ending*/)
{
    return stock<void*(StockString*, const StockString*, const char*)>(OPXY_STOCK(8c041b1c))(
        out, name, file::kEnding);
}

void* sdkProjectEnding(StockString* out, const char* text)
{
    const file::Path ours = file::withEnding(text, file::kStockEnding, file::kEnding);
    return stock<void*(StockString*, const char*)>(OPXY_STOCK(8c041788))(out, ours.text());
}

void* sdkProjectNumber(StockString* name, const char* text)
{
    const file::Path ours = file::withEnding(text, file::kStockEnding, file::kEnding);
    return stock<void*(StockString*, const char*)>(OPXY_STOCK(8c050bbe))(name, ours.text());
}

u32 sdkProjectTaken(const char* path)
{
    file::Path name(path);
    name.dropEnding(file::kEnding);
    return file::taken(name) ? 1 : 0;
}

unsigned char* sdkProjectNext(void* folder)
{
    auto* const entry = stock<unsigned char*(void*)>(OPXY_STOCK(8c0be6a4))(folder);
    if (!entry) {
        return nullptr;
    }
    static constexpr u32 kName = 0xb;
    // The entry is stock's own to change until the next one. One with a longer name than fits here
    // is no name that can be typed.
    static constexpr u32 kLongest = 128;
    auto* const name = reinterpret_cast<char*>(entry + kName);
    if (file::lengthOf(name) < kLongest) {
        const file::Path ours = file::withEnding(name, file::kStockEnding, file::kEnding);
        for (u32 i = 0; i <= file::lengthOf(ours.text()); ++i) {
            name[i] = ours.text()[i];
        }
    }
    return entry;
}

u32 sdkProjectListed(const StockString* ending, const char* /*text*/)
{
    const char* const its = ending->chars();
    return file::same(its, file::kEnding) || file::same(its, file::kStockEnding) ? 1 : 0;
}

void* sdkProjectRow(StockString* out, const StockString* name, u32 from, u32 count)
{
    file::Path path(name[1].chars());
    if (path.dropEnding(file::kStockEnding) && file::isThere(path, file::kEnding)) {
        count = name->length;
    }
    return stock<void*(StockString*, const StockString*, u32, u32)>(OPXY_STOCK(8c04162e))(
        out, name, from, count);
}

i32 sdkProjectForget(const char* path)
{
    file::removeFile(path);
    file::removeFile(file::withEnding(path, file::kEnding, file::kStockEnding).text());
    return 0;
}

u32 sdkProjectRemember(const char* from, const char* to, u32 stay)
{
    const file::Path copy(to);
    if (!copy.whole() || !file::copyFile(from, to, stay)) {
        return 0;
    }
    file::copied = copy;
    return 1;
}

u32 sdkProjectDuplicate(const char* from, const char* to, u32 stay)
{
    if (file::endsWith(from, file::kEnding)) {
        if (file::copyFile(from, to, stay)) {
            if (file::stampCopy(to)) {
                return 1;
            }
            file::removeFile(to);
        }
        file::notify(file::kNotSaved);
        return 0;
    }
    // Stock's project stays one, with what Open-XY up to 0.9 kept beside it.
    static constexpr const char* kFiles[] = {file::kCompanionEnding, file::kPlayersEnding,
                                             file::kStockEnding};
    file::Path song(from);
    song.dropEnding(file::kStockEnding);
    const bool players = file::hasPlayersFile(song);
    for (const char* const ending : kFiles) {
        const file::Path source(song.text(), ending);
        const file::Path copy = file::withEnding(to, file::kEnding, ending);
        if (!file::isThere(source.text()) || (ending == file::kPlayersEnding && !players)) {
            continue;
        }
        if (!file::copyFile(source.text(), copy.text(), stay) ||
            (ending == kFiles[0] && !file::stampCopy(copy.text()))) {
            for (const char* const made : kFiles) {
                file::removeFile(file::withEnding(to, file::kEnding, made).text());
            }
            file::notify(file::kNotSaved);
            return 0;
        }
    }
    return 1;
}

void sdkProjectQueue(void* name, u32 argument, void (* /*job*/)(void*), void (*done)())
{
    stock<void(void*, u32, void (*)(void*), void (*)())>(OPXY_STOCK(8d4dd728))(
        name, argument, sdkProjectSaveOpen, done);
}

namespace {
/// Save the open project under the name it is to have.
/// @param job Stock's argument.
/// @param name The name that "rename" gives it afterwards, or null.
void saveOpen(void* job, const char* name)
{
    file::copied = {};
    file::renamedTo = {};
    StockString was = opxy::platform::openProject();
    const file::Path old = file::onCard(was.chars());
    file::nameOpenProject(old.text());
    if (name) {
        file::findNewName(name);
    }
    stock<void(void*)>(OPXY_STOCK(8d574804))(job);
    if (!file::savedWell()) {
        if (*file::copied.text()) {
            file::removeFile(file::copied.text());
        }
        opxy::platform::setOpenProject(was);
        file::notify(file::kNotSaved);
    } else if (file::isOld(old.text()) && file::isThere(old.text())) {
        file::moveToBackups(old.text());
        file::refreshList();
    }
    was.free();
}
} // namespace

void sdkProjectSaveOpen(void* job)
{
    saveOpen(job, nullptr);
}

void sdkProjectRenameOpen(void* job)
{
    // NOLINTNEXTLINE(performance-no-int-to-ptr) What was typed is in a string of stock's.
    saveOpen(job, opxy::platform::at<const StockString>(OPXY_STOCK(84ebaae4))->chars());
    if (file::savedWell()) {
        file::renameOpenProject();
    }
    file::renamedTo = {};
    file::refreshList();
}

void sdkProjectTick()
{
    if (file::savedWell()) {
        stock<void()>(OPXY_STOCK(8d54a224))();
    }
}
