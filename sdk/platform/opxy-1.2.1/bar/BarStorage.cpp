// Shared playback projection and per-pattern companion storage.
#include "BarEdit.hpp"
#include "Stock.hpp"
using namespace opxy;
using namespace opxy::platform;
using bar_dense::Image;
using opxy::platform::notes::Container;

extern "C" {
u32 sdkBarDenseLoad(u8*, const char*) __asm__("sdk_bar_dense_load");
void* sdkBarDenseClock(void*) __asm__("sdk_bar_dense_clock");
}

namespace {
/// Playback and editing state for a single track.
struct Probe {
    /// Combined playback image.
    Image image;
    /// Snapshot of notes parked outside the stock editor.
    bar_edit::State edit;
    /// Note list the snapshot belongs to.
    const Container* owner;
    /// Whether the list was examined.
    bool checked;
};
/// State for one pending or active project.
struct ProjectBank {
    /// Project identity used for matching the bank.
    const u8* project;
    /// Per-instrument playback views.
    Probe tracks[8];
    /// Forget the project and all its views.
    void clear()
    {
        for (auto& track : tracks) {
            track.owner = nullptr;
            track.edit.enabled = false;
            track.edit.count = 0;
            track.checked = false;
        }
    }
};
/// Separate banks for pending and playing projects.
ProjectBank banks[2]; // Pending and playing projects have separate views.
/// @param project Project identity to match.
/// @return Existing bank or null if absent.
ProjectBank* findBank(const void* project)
{
    for (auto& bank : banks) {
        if (bank.project == project) {
            return &bank;
        }
    }
    return nullptr;
}
/// @param project Project to inspect.
/// @param track Instrument index.
/// @return Address of the selected pattern or null if unavailable.
u8* trackPattern(void* project, unsigned track)
{
    return static_cast<u8*>(project) + 0xd7c + static_cast<__SIZE_TYPE__>(track) * 0x53f44;
}

} // namespace

u32 sdkBarDenseLoad(u8* project, const char* path)
{
    // Stock deserializes into its pending buffer. An address reused for
    // another song must lose its old view, also on a failed/partial load.
    ProjectBank* dest = nullptr;
    const Address active = word(OPXY_STOCK(840a0524));
    for (auto& probe : banks) {
        if (probe.project == project) {
            dest = &probe;
            break;
        }
        if (!dest && reinterpret_cast<Address>(probe.project) != active) {
            dest = &probe;
        }
        if (!probe.project) {
            dest = &probe;
        }
    }
    if (dest) {
        dest->clear();
    }
    const u32 ok = stock<u32(void*, const char*)>(OPXY_STOCK(8d599b10))(project, path);
    if (ok && project && dest && reinterpret_cast<Address>(project) != active) {
        dest->project = project;
    }
    return ok;
}

void* sdkBarDenseClock(void* clock)
{
    auto* src = stock<Container*(void*)>(OPXY_STOCK(8d5ab800))(clock);
    auto* bank = findBank(reinterpret_cast<const void*>(word(OPXY_STOCK(840a0524))));
    if (!src || !bank || word(OPXY_STOCK(840a0528))) {
        return src;
    }
    for (auto& p : bank->tracks) {
        if (!p.owner || p.owner != src) {
            continue;
        }
        if (p.edit.enabled) {
            if (!p.edit.count) {
                return src;
            }
            if (!p.checked || !bar_edit::current(p.image, *src, p.edit)) {
                p.checked = bar_edit::projectView(p.image, *src, p.edit);
                if (!p.checked) {
                    return src;
                }
            }
            return &p.image;
        }
        return src;
    }
    return src;
}

bool barEditPage(unsigned track, unsigned page, Container* selected)
{
    if (track >= 8) {
        return false;
    }
    const Address active = word(OPXY_STOCK(840a0524));
    if (!selected || !active) {
        return false;
    }
    // An ordinary eight-bar, single-pattern instrument track can opt in when it fills.
    // Page presses in other layouts do not assign or reuse pattern storage.
    auto* project = reinterpret_cast<u8*>(active);
    auto* pattern = trackPattern(project, track);
    if (selected != reinterpret_cast<Container*>(pattern + 0x457c)) {
        return false;
    }
    ProjectBank* bank = findBank(project);
    if (!bank && !word(OPXY_STOCK(840a0528))) {
        for (auto& candidate : banks) {
            if (!candidate.project) {
                candidate.project = project;
                bank = &candidate;
                break;
            }
        }
    }
    Probe* owner = bank ? &bank->tracks[track] : nullptr;
    if (owner && !owner->owner && selected->count == 120 && pattern[0] == 128 &&
        *reinterpret_cast<const u32*>(pattern + 0x53f40) == 1 && bar_dense::clearable(*selected)) {
        owner->owner = selected;
        owner->edit.count = 0;
        owner->edit.limit = 120;
        owner->edit.enabled = true;
        owner->checked = false;
    }
    if (!owner || !owner->edit.enabled || owner->owner != selected) {
        return false;
    }
    // A dev.8 take keeps its original layout until a full bank needs more room.
    if (owner->edit.limit == 1 && owner->edit.count == 1 && selected->count == 120 &&
        !bar_edit::onPage(owner->edit.parked[0], page) && bar_dense::clearable(*selected)) {
        owner->edit.limit = 120;
    }
    if (!bar_edit::select(owner->edit, *selected, page, owner->image)) {
        return false;
    }
    owner->checked = false;
    return true;
}

// Printing adds a second pattern. An extended bank needs the one-pattern layout
// to restore its parked rows. Keep ordinary tracks and empty banks eligible.
extern "C" bool sdkBarHasParked(const void*, unsigned) __asm__("sdk_bar_has_parked");
bool sdkBarHasParked(const void* project, unsigned track)
{
    if (!project || track >= 8) {
        return false;
    }
    const auto* bank = findBank(project);
    if (!bank) {
        return false;
    }
    const auto& p = bank->tracks[track];
    return p.owner && p.edit.enabled && p.edit.count != 0;
}

// Return the row count, or -1 for a project without an edit bank.
int barEditSaved(void* project, u8* out, unsigned* limit = nullptr, unsigned track = 3)
{
    ProjectBank* bank = findBank(project);
    if (!bank || !project || track >= 8) {
        return -1;
    }
    const Probe& p = bank->tracks[track];
    if (!p.edit.enabled || !p.owner) {
        return -1;
    }
    if (limit) {
        *limit = p.edit.limit;
    }
    for (unsigned i = 0; i < p.edit.count; ++i) {
        const u8* row = reinterpret_cast<const u8*>(&p.edit.parked[i]);
        for (unsigned j = 0; j < 11; ++j) {
            out[i * 12 + j] = row[j];
        }
        out[i * 12 + 11] = 0;
    }
    return int(p.edit.count);
}
void barEditLoaded(void* project, const u8* bytes, unsigned length, unsigned limit = 1,
                   unsigned track = 3)
{
    if (!project || track >= 8 || (limit != 1 && limit != 120) || length % 12 ||
        length > limit * 12) {
        return;
    }
    auto* pattern = trackPattern(project, track);
    if (*reinterpret_cast<const u32*>(pattern + 0x53f40) != 1 || pattern[0] != 128) {
        return;
    }
    auto* c = reinterpret_cast<Container*>(pattern + 0x457c);
    bool used[120];
    if (!bar_dense::valid(*c, used)) {
        return;
    }
    int previous = -1;
    for (unsigned pos = 0; pos < length; pos += 12) {
        bar_dense::Note note{};
        __builtin_memcpy(&note, bytes + pos, 12);
        if (!bar_edit::supported(note) || note.padding || note.position < previous) {
            return;
        }
        previous = note.position;
    }
    ProjectBank* bank = findBank(project);
    if (!bank) {
        return;
    }
    Probe& p = bank->tracks[track];
    if (length) {
        __builtin_memcpy(p.edit.parked, bytes, length);
    }
    p.edit.count = length / 12;
    p.edit.limit = limit;
    p.edit.enabled = true;
    p.owner = c;
    p.checked = false;
}
extern "C" void sdkBarForgetActive() __asm__("sdk_bar_forget_active");
void sdkBarForgetActive()
{
    if (word(OPXY_STOCK(840a0528))) {
        return;
    }
    const Address active = word(OPXY_STOCK(840a0524));
    auto* bank = findBank(reinterpret_cast<const void*>(active));
    if (bank) {
        bank->clear();
    }
}

// Both project initializers reach this first slot-constructor call only after
// the stock loading guard. Preserve the original five constructor arguments.
extern "C" u32 sdkBarNewSlots(u32, u32, u32, u32, u32) __asm__("sdk_bar_new_slots");
u32 sdkBarNewSlots(u32 a, u32 b, u32 c, u32 d, u32 e)
{
    sdkBarForgetActive();
    return stock<u32(u32, u32, u32, u32, u32)>(OPXY_STOCK(8fed52b4))(a, b, c, d, e);
}

namespace bar_display {
// GUI readers supply separate storage. Never publish their snapshot into the
// scheduler cache or exchange editor slots while the transport is running.
const Container* snapshot(unsigned track, const Container* resident, Image& storage)
{
    if (!resident || track >= 8 || word(OPXY_STOCK(840a0528))) {
        return resident;
    }
    const auto* active = reinterpret_cast<const void*>(word(OPXY_STOCK(840a0524)));
    const ProjectBank* bank = active ? findBank(active) : nullptr;
    if (!bank) {
        return resident;
    }
    const Probe& p = bank->tracks[track];
    if (p.owner != resident || !p.edit.enabled || !p.edit.count ||
        p.edit.count > opxy::platform::notes::capacity) {
        return resident;
    }
    bool used[opxy::platform::notes::capacity];
    if (!bar_dense::valid(*resident, used)) {
        return resident;
    }
    for (unsigned n = 0; n < p.edit.count; ++n) {
        storage.more[n].note = p.edit.parked[n];
    }
    bar_dense::merge(storage, *resident, p.edit.count);
    return &storage.base;
}
} // namespace bar_display
