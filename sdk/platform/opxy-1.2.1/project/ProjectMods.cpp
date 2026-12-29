/// @file
/// @brief The mods of a project: reading, remembering, translating and writing them.
#include "ProjectMods.hpp"

#include "ProjectPaths.hpp"

namespace opxy::platform::project_file {
namespace {
/// The first track's block in a project.
constexpr u32 kTrackBlocks = 0xd7c;
/// Bytes from one track's block to the next.
constexpr u32 kTrackStride = 0x53f44;
/// Bytes from one pattern to the next.
constexpr u32 kPatternStride = 0x53f4;
/// The word in a track's block that counts its patterns.
constexpr u32 kPatternCount = 0x53f40;
/// The word in a pattern that holds its engine or effect number.
constexpr u32 kMachineWord = 0x18;
/// The word in a pattern that holds its note player's type.
constexpr u32 kPlayerWord = 0x34;
/// Tracks of a project.
constexpr u32 kProjectTracks = 16;
/// Patterns of a track, at most.
constexpr u32 kTrackPatterns = 16;
/// The CV track, the one aux track whose patterns can hold an engine number (AuxTracks.cpp).
constexpr u32 kCvTrack = 11;
/// The first send track. Send tracks hold effect numbers.
constexpr u32 kFirstSend = 14;

/// Compare two mods as a file lists them: by ID, then kind.
/// @param mod A mod.
/// @param kind The other's kind.
/// @param id The other's ID.
/// @return Below 0 when the mod comes first, 0 when they are the same.
i32 order(const ProjectMod& mod, ModKind kind, const char* id)
{
    const i32 ids = compare(mod.id, id);
    return ids ? ids : static_cast<i32>(mod.kind) - static_cast<i32>(kind);
}
/// What stands in for a mod this firmware doesn't have: stock's own choice, which it can play.
/// @param kind The mod's kind.
/// @return Its number: Prism, no effect or Arpeggio.
u32 standIn(ModKind kind)
{
    static constexpr u32 kPrism = 18;
    static constexpr u32 kArpeggio = 2;
    return kind == ModKind::Engine ? kPrism : kind == ModKind::Player ? kArpeggio : 0;
}
/// Copy a name or version.
/// @param to Receives it. One too long is cut between two characters.
/// @param text It, or null.
void copyName(char (&to)[kNameBytes + 1], const char* text)
{
    u32 length = text ? lengthOf(text) : 0;
    if (length > kNameBytes) {
        length = kNameBytes;
        while ((static_cast<unsigned char>(text[length]) & 0xc0) == 0x80) {
            --length;
        }
    }
    for (u32 i = 0; i < length; ++i) {
        to[i] = text[i];
    }
    to[length] = 0;
}
/// Go over the numbers of mods in a project's patterns.
/// @param project Stock's project buffer.
/// @param use Called with what each stands for and the number, which it may change.
template <class Use> void eachNumber(void* project, Use use)
{
    auto* block = static_cast<unsigned char*>(project) + kTrackBlocks;
    for (u32 track = 0; track < kProjectTracks; ++track, block += kTrackStride) {
        const u32 patterns = *reinterpret_cast<const u32*>(block + kPatternCount);
        unsigned char* pattern = block;
        for (u32 k = 0; k < patterns && k < kTrackPatterns; ++k) {
            u32& machine = *reinterpret_cast<u32*>(pattern + kMachineWord);
            if (track >= kFirstSend) {
                use(ModKind::Effect, machine);
            } else if (track < 8 || track == kCvTrack) {
                use(ModKind::Engine, machine);
            }
            use(ModKind::Player, *reinterpret_cast<u32*>(pattern + kPlayerWord));
            pattern += kPatternStride;
        }
    }
}
} // namespace

bool isModId(const char* text, u32 length)
{
    const auto letter = [](char c) {
        return c >= 'a' && c <= 'z';
    };
    if (!length || length > kModIdBytes || !letter(text[0])) {
        return false;
    }
    for (u32 i = 1; i < length; ++i) {
        const char c = text[i];
        if (!letter(c) && !(c >= '0' && c <= '9') && c != '_' && c != '-' && c != '.') {
            return false;
        }
    }
    return true;
}

ProjectMods::Read ProjectMods::read(project_json::Parser& p)
{
    using project_json::Text;
    bool schema = false;
    bool versioned = false;
    bool listed = false;
    u32 version = 0;
    const bool json = p.object([&](const Text& key) {
        if (key.is("schema")) {
            Text text;
            const bool read = p.text(text);
            schema = text.is("open-xy.project");
            return read;
        }
        if (key.is("schema_version")) {
            return p.natural(version, versioned);
        }
        if (!key.is("mods")) {
            return p.skip();
        }
        shorten(0);
        listed = p.peek() == '[';
        return listed ? p.array([&] {
            return readMod(p, listed);
        })
                      : p.skip();
    });
    if (!json || !p.end() || !schema || !versioned || !version) {
        return Read::Broken;
    }
    return version > 1 ? Read::Newer : listed ? Read::Whole : Read::Broken;
}

bool ProjectMods::grow()
{
    if (!mods_) {
        mods_ = first_;
        room_ = kFirstRoom;
        return true;
    }
    // Stock's application heap: its mutex, then its pool. Asked like this, a full one answers null
    // instead of halting.
    static constexpr u32 kHeap = 0x08036aa4;
    if (!word(kHeap)) {
        return false;
    }
    const u32 room = 2 * room_;
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(word(kHeap), -1);
    auto* const mods = static_cast<ProjectMod*>(stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(
        word(kHeap + 4), room * static_cast<u32>(sizeof(ProjectMod))));
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(word(kHeap), 0, 0, 0);
    if (!mods) {
        return false;
    }
    for (u32 i = 0; i < count_; ++i) {
        mods[i] = mods_[i];
    }
    if (mods_ != first_) {
        stock<void(void*)>(OPXY_STOCK(8d4d2910))(mods_);
    }
    mods_ = mods;
    room_ = room;
    return true;
}

ProjectMod* ProjectMods::add(ModKind kind, u32 number, const char* id, u32 length)
{
    if (count_ == room_ && !grow()) {
        full_ = true;
        return nullptr;
    }
    ProjectMod& mod = mods_[count_++];
    mod = {};
    mod.number = number;
    mod.kind = kind;
    mod.wrote = true;
    for (u32 i = 0; i < length; ++i) {
        mod.id[i] = id[i];
    }
    return &mod;
}

void ProjectMods::use(ModKind kind, u32 number, const char* id)
{
    u32 at = count_;
    while (at && order(mods_[at - 1], kind, id) > 0) {
        --at;
    }
    if (at && !order(mods_[at - 1], kind, id)) {
        return;
    }
    if (const ProjectMod* const added = add(kind, number, id, lengthOf(id))) {
        const ProjectMod mod = *added;
        for (u32 i = count_ - 1; i > at; --i) {
            mods_[i] = mods_[i - 1];
        }
        mods_[at] = mod;
    }
}

void ProjectMods::useNumbers(void* project, const char* (*idOf)(ModKind kind, u32 number))
{
    eachNumber(project, [&](ModKind kind, u32& number) {
        if (const char* const id = idOf(kind, number)) {
            use(kind, number, id);
        }
    });
}

void ProjectMods::wrote(const char* id, bool itself)
{
    if (!find(id)) {
        use(ModKind::None, 0, id);
    }
    for (ProjectMod& mod : *this) {
        if (same(mod.id, id)) {
            mod.wrote = mod.wrote && itself;
        }
    }
}

void ProjectMods::call(ProjectMod& mod, const char* name, const char* version)
{
    copyName(mod.name, name);
    copyName(mod.version, version);
}

bool ProjectMods::writeTo(PartWriter& part) const
{
    part.begin("openxy.json");
    part.openList("mods");
    for (u32 i = 0; i < count_; ++i) {
        const ProjectMod& mod = mods_[i];
        part.open(nullptr);
        if (mod.kind == ModKind::Effect || mod.kind == ModKind::Engine) {
            part.number(keyOf(mod.kind), mod.number);
        }
        part.text("id", mod.id);
        if (mod.name[0]) {
            part.text("name", mod.name);
        }
        if (mod.kind == ModKind::Player) {
            part.number(keyOf(mod.kind), mod.number);
        }
        if (mod.version[0]) {
            part.text("version", mod.version);
        }
        part.close();
    }
    if (!part.close()) {
        part.value("mods", "[]");
    }
    part.text("schema", "open-xy.project");
    part.number("schema_version", 1);
    part.text("written_by", releaseVersion);
    part.end();
    return !full_;
}

void ProjectMods::addPlayers(const void* project,
                             const project_json::Text (&players)[kPlayerTracks])
{
    const auto* const bytes = static_cast<const unsigned char*>(project);
    const __SIZE_TYPE__ scene = bytes[6];
    const unsigned char* const current = bytes + 0x98 + scene * 33; // its tracks' patterns
    const unsigned char* block = bytes + kTrackBlocks;
    u32 types[kPlayerTracks] = {};
    for (u32 track = 0; track < kPlayerTracks; ++track, block += kTrackStride) {
        const __SIZE_TYPE__ pattern = current[track];
        if (players[track].length &&
            pattern < *reinterpret_cast<const u32*>(block + kPatternCount)) {
            const u32 type =
                *reinterpret_cast<const u32*>(block + pattern * kPatternStride + kPlayerWord);
            types[track] = type < kFirstPlayerType ? 0 : type;
        }
    }
    for (u32 track = 0; track < kPlayerTracks; ++track) {
        bool certain = types[track] != 0;
        for (u32 other = 0; other < kPlayerTracks; ++other) {
            const bool sameType = types[other] == types[track];
            if (types[other] && (sameType != players[track].is(players[other].bytes) ||
                                 (sameType && other < track))) { // one is enough
                certain = false;
            }
        }
        if (certain) {
            add(ModKind::Player, types[track], players[track].bytes, players[track].length);
        }
    }
}

bool ProjectMods::translate(void* project, const NumbersHere& numbers)
{
    bool whole = true;
    eachNumber(project, [&](ModKind kind, u32& number) {
        whole = translate(kind, number, numbers) && whole;
    });
    return whole;
}

bool ProjectMods::translate(ModKind kind, u32& number, const NumbersHere& numbers)
{
    if (kind == ModKind::Player && number < kFirstPlayerType) {
        return true;
    }
    ProjectMod* mod = nullptr;
    bool certain = true;
    for (u32 i = 0; i < count_; ++i) {
        if (mods_[i].kind == kind && mods_[i].number == number) {
            certain = !mod; // a number that two mods claim, as an old companion can, is neither's
            mod = &mods_[i];
        }
    }
    if (!mod) {
        const u32 known = numbers.unlisted ? numbers.unlisted(kind, number) : 0;
        if (!known && number < kFirstModNumber) {
            return true;
        }
        // From there on it was a mod's in another session, and is another's in this one.
        number = known ? known : standIn(kind);
        return known != 0;
    }
    if (certain && !mod->here) {
        mod->here = numbers.of(kind, mod->id);
    }
    const bool here = certain && mod->here;
    number = here ? mod->here : standIn(kind);
    return here;
}

const ProjectMod* ProjectMods::find(const char* id) const
{
    for (u32 i = 0; i < count_; ++i) {
        if (same(id, mods_[i].id)) {
            return &mods_[i];
        }
    }
    return nullptr;
}

bool ProjectMods::readMod(project_json::Parser& p, bool& good)
{
    using project_json::Text;
    if (p.peek() != '{') {
        good = false;
        return p.skip();
    }
    static Text id;
    static Text name;
    static Text version;
    id.length = name.length = version.length = 0;
    u32 numbers[4] = {};
    bool given[4] = {};
    bool valid = true;
    const bool json = p.object([&](const Text& key) {
        for (const ModKind kind : kNumbered) {
            if (key.is(keyOf(kind))) {
                const u32 k = static_cast<u32>(kind);
                bool ok = false;
                given[k] = true;
                const bool read = p.natural(numbers[k], ok);
                valid = valid && ok && numbers[k] <= 0x7fffffff;
                return read;
            }
        }
        Text* const text = key.is("id")        ? &id
                           : key.is("name")    ? &name
                           : key.is("version") ? &version
                                               : nullptr;
        return text ? p.text(*text) : p.skip();
    });
    ModKind kind = ModKind::None;
    for (const ModKind k : kNumbered) {
        if (given[static_cast<u32>(k)]) {
            valid = valid && kind == ModKind::None;
            kind = k;
        }
    }
    const u32 number = numbers[static_cast<u32>(kind)];
    valid = valid && isModId(id.bytes, id.length);
    for (const ProjectMod& other : *this) {
        valid = valid && !(other.kind == kind &&
                           (id.is(other.id) || (kind != ModKind::None && other.number == number)));
    }
    if (valid) {
        ProjectMod* const mod = add(kind, number, id.bytes, id.length);
        if (mod) {
            call(*mod, name.length ? name.bytes : nullptr,
                 version.length ? version.bytes : nullptr);
        }
        valid = mod != nullptr;
    }
    good = good && valid;
    return json;
}
} // namespace opxy::platform::project_file
