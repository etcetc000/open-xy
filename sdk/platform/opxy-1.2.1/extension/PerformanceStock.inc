// Compiled in ExtensionStock.cpp. All client code runs outside the audio ISR except
// the two read-only microphone callbacks. The original sender never re-enters us.
#ifdef OPXY_PANEL
#include <opxy/ui/Drawing.hpp>

#include "../display/ExtendedRetained.hpp"
#include "../runtime/Registration.hpp"
#endif
namespace opxy::platform::performance {
namespace {
constexpr u32 attack = 0x98, release = 0x99, clear = 0xa7;
constexpr u32 tracks = 8, keys = 128;
struct Packet {
    void* queue;
    u32 type;
    const u8* bytes;
    u32 size, flags, source, destination;
};
using Sender = u32(void*, u32, const u8*, u32, u32, u32, u32);
void* queue()
{
    return at<void>(OPXY_STOCK(841460b4));
}
u32 forward(const Packet& p)
{
    return stock_whole<Sender, 0x11a00ec0>()(p.queue, p.type, p.bytes, p.size, p.flags, p.source,
                                             p.destination);
}
void submit(u32 type, const u8* data, u32 size)
{
    forward({queue(), type, data, size, 0, 255, 255});
}
u32 now()
{
    Wide stamp{};
    stock<void(Wide*)>(OPXY_STOCK(8d5be3a0))(&stamp);
    return u32(stamp);
}
struct Provenance {
    u32 track, note;
    Source source;
};
Provenance live;
struct Origin {
    Provenance previous;
    Origin(u32 t, u32 k, u32 source, const void* event) : previous(live)
    {
        live = {t, k, source != 1 ? Source::Unknown : event ? Source::Midi : Source::Keyboard};
    }
    ~Origin()
    {
        live = previous;
    }
};
struct Bits {
    u32 words[tracks][4];
    bool has(u32 t, u32 k) const
    {
        return words[t][k / 32] & (1u << (k % 32));
    }
    void set(u32 t, u32 k, bool on)
    {
        auto& w = words[t][k / 32];
        const u32 b = 1u << (k % 32);
        if (on) {
            w |= b;
        } else {
            w &= ~b;
        }
    }
    void forget(u32 t)
    {
        for (auto& w : words[t]) {
            w = 0;
        }
    }
};
enum class Scope : u8 {
    Idle,
    Router,
    Observer,
    Audition,
    Input,
    Closing,
};
Scope current;
struct Guard {
    Scope previous;
    explicit Guard(Scope next) : previous(current)
    {
        current = next;
    }
    ~Guard()
    {
        current = previous;
    }
};
Frame state{};
u32 project;
Bits routed, previewed, replaced;
bool read(Frame& f, u32& id)
{
    if (word(OPXY_STOCK(840a0528))) {
        return false;
    }
    id = word(OPXY_STOCK(840a0524));
    if (!id) {
        return false;
    }
    const u32 scene = byte(id + 6), links = byte(id + 12);
    if (scene >= 100) {
        return false;
    }
    f.generation = word(OPXY_STOCK(840a0538));
    const u32 row = id + 0x98 + 33 * scene;
    for (u32 t = 0; t < tracks; ++t) {
        const u32 count = word(id + 0x54cbc + t * 0x53f44);
        const u32 base = byte(row + t), slot = (links & (1u << t)) ? byte(id + 14 + t) : base;
        if (count > 16 || (count && (slot >= count || base >= count))) {
            return false;
        }
        f.slots[t] = count ? u8(slot) : 0;
        if (byte(row + t + 16) & 2) {
            f.muted |= u8(1u << t);
        }
    }
#if defined(OPXY_EDITOR) && defined(OPXY_ROUTE) && defined(OPXY_PROJECTRECORD)
    // Resolve the editor's pattern protection at GUI rate or on a slot change.
    bool changed = !project || id != project || f.generation != state.generation;
    for (u32 t = 0; t < tracks; ++t) {
        changed |= state.slots[t] != f.slots[t];
    }
    if (!changed) {
        f.printed = state.printed;
    } else {
        for (u32 i = 0; i < 4; ++i) {
            const char* key = nullptr;
            auto get = projectRecord(i, key);
            if (!get) {
                break;
            }
            if (auto protectedTracks = get().protectedTracks) {
                f.printed |= protectedTracks(f.slots);
            }
        }
    }
#endif
    const auto clock = audio_transport();
    f.position96 = clock.ticks96;
    f.playing = clock.playing;
    f.bpm10 = clock.playing && clock.bpm_x10 ? clock.bpm_x10 : project_bpm_x10();
    f.selected = u8(byte(kSelectedTrack));
    f.micros = now();
#ifdef OPXY_ROUTE
    f.voiceTicks = sdk_voice_ticks();
#endif
    return !word(OPXY_STOCK(840a0528)) && word(OPXY_STOCK(840a0524)) == id &&
           word(OPXY_STOCK(840a0538)) == f.generation && byte(id + 6) == scene &&
           byte(id + 12) == links;
}
void notify(const Gate* gate)
{
    if (auto cb = observe()) {
        Guard guard(Scope::Observer);
        cb(state, gate);
    }
}
bool output(const Gate& g, bool preview)
{
    if (current != (preview ? Scope::Audition : Scope::Router) || g.track >= tracks ||
        g.key >= keys) {
        return false;
    }
    Bits& owned = preview ? previewed : routed;
    const bool on = g.kind == Kind::Attack;
    alignas(4) u8 bytes[20] = {g.track, g.key, g.release};
    u32 size = 3;
    if (on) {
        if (state.stop || !g.velocity || g.velocity >= 128 || (state.muted & (1u << g.track)) ||
            routed.has(g.track, g.key) || previewed.has(g.track, g.key)) {
            return false;
        }
        size = 8;
        for (u32 i = 0; i < 4; ++i) {
            bytes[2 + i] = u8(g.expression >> (8 * i));
        }
        bytes[2] = g.velocity;
        bytes[6] = g.manual;
        bytes[7] = g.fifth;
        if (g.group.identity) {
#ifdef OPXY_ROUTE
            const auto& group = g.group;
            if (preview || group.source >= tracks || u8(group.ramp) > 6) {
                return false;
            }
            size = gain::encode(bytes, {group.identity, group.source, g.track, u8(group.ramp), 0},
                                group.age);
#else
            return false;
#endif
        }
    } else if (g.kind != Kind::Release || !owned.has(g.track, g.key)) {
        return false;
    }
    owned.set(g.track, g.key, on);
    submit(on ? attack : release, bytes, size);
    if (!preview) {
        Gate copy = g;
        copy.source = Source::Generated;
        if (on) {
            copy.expression = (g.expression & 0xffffff00u) | g.velocity;
        }
        notify(&copy);
    }
    return true;
}
bool send(const Gate& g)
{
    return output(g, false);
}
[[maybe_unused]] bool audition(const Gate& g)
{
    return output(g, true);
}
bool fade(u8 destination, Group group)
{
    if (current != Scope::Router || destination >= tracks || !group.identity ||
        group.source >= tracks || !u8(group.ramp) || u8(group.ramp) > 6) {
        return false;
    }
    alignas(4) u8 bytes[13] = {'H',
                               'K',
                               1,
                               group.source,
                               'F',
                               0,
                               0,
                               0,
                               0,
                               destination,
                               u8(group.ramp),
                               u8(group.age),
                               u8(group.age >> 8)};
    for (u32 i = 0; i < 4; ++i) {
        bytes[5 + i] = u8(group.identity >> (8 * i));
    }
    submit(0xb5, bytes, sizeof bytes);
    return true;
}
constexpr ::opxy::performance::Output terminal{send, fade};
void drain(u32 t)
{
    for (u32 i = 0; i < 4; ++i) {
        if (!(routed.words[t][i] | previewed.words[t][i])) {
            continue;
        }
        for (u32 k = i * 32; k < (i + 1) * 32; ++k) {
            bool normal = routed.has(t, k);
            if (!normal && !previewed.has(t, k)) {
                continue;
            }
            alignas(4) const u8 off[] = {u8(t), u8(k), 0};
            submit(release, off, 3);
            if (normal) {
                Gate g{};
                g.track = u8(t);
                g.key = u8(k);
                g.kind = Kind::Release;
                g.source = Source::Generated;
                notify(&g);
            }
        }
    }
    routed.forget(t);
    previewed.forget(t);
}
bool valid()
{
    return project && !word(OPXY_STOCK(840a0528)) && word(OPXY_STOCK(840a0524)) == project &&
           word(OPXY_STOCK(840a0538)) == state.generation;
}
u32 dispatch(u32 expected, const Packet& p)
{
    const auto* b = p.bytes;
    if ((current != Scope::Idle && current != Scope::Input) || p.type != expected || !b ||
        p.queue != queue() ||
        p.size != (expected == attack    ? 8u
                   : expected == release ? 3u
                                         : 1u) ||
        b[0] >= tracks || (expected != clear && b[1] >= keys) ||
        (expected == attack && b[2] >= 128) || !valid()) {
        return forward(p);
    }
    Guard guard(Scope::Router);
    Gate g{};
    g.track = b[0];
    g.kind = expected == clear ? Kind::Clear : expected == attack ? Kind::Attack : Kind::Release;
    if (expected != clear) {
        g.key = b[1];
        if (live.track == g.track && live.note == g.key) {
            g.source = live.source;
        }
        if (expected == attack) {
            g.velocity = b[2];
            g.manual = b[6];
            g.fifth = b[7];
            for (u32 i = 0; i < 4; ++i) {
                g.expression |= u32(b[2 + i]) << (8 * i);
            }
        } else {
            g.release = b[2];
        }
    }
    const auto transform = route();
    const bool consumed = transform && transform(state, &g, terminal);
    if (expected == clear) {
        drain(g.track);
        replaced.forget(g.track);
    } else if (expected == attack) {
        replaced.set(g.track, g.key, consumed);
        if (consumed) {
            return 0;
        }
    } else if (replaced.has(g.track, g.key)) {
        replaced.set(g.track, g.key, false);
        return 0;
    }
    const auto result = forward(p);
    notify(&g);
    return result;
}
#if defined(OPXY_EDITOR) || defined(OPXY_MICROPHONE)
bool idleStorage()
{
    const auto flags = OPXY_STOCK(860c9b39);
    return !state.playing && !byte(flags) && !byte(flags + 1) && !byte(flags + 2) &&
           !byte(flags + 3);
}
bool fixedFile(const char* path, void* data, u32 size, bool write)
{
    auto file =
        stock<void*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, write ? "wb" : "rb");
    if (!file) {
        return false;
    }
    u32 done =
        write ? stock<u32(const void*, u32, u32, void*)>(OPXY_STOCK(8fed0780))(data, 1, size, file)
              : stock<u32(void*, u32, u32, void*)>(OPXY_STOCK(8fed05bc))(data, 1, size, file);
    return !stock<int(void*)>(OPXY_STOCK(8fed00ae))(file) && done == size;
}
#endif
#ifdef OPXY_EDITOR
bool editorSettings(u32 slot, void* data, bool write)
{
    if (current != Scope::Audition || slot > 1 || !data || !idleStorage() || !valid()) {
        return false;
    }
    const char* path = slot ? "/fat32/print-player-b.cfg" : "/fat32/print-player-a.cfg";
    return fixedFile(path, data, 6, write);
}
#endif
#ifdef OPXY_MICROPHONE
enum class Path : u8 {
    Empty,
    Direct,
    Player,
};
Path held[tracks][keys];
u32 count;
bool hold(u32 track, u32 key, u32 velocity)
{
    if (current != Scope::Input || track >= tracks || key >= keys || velocity >= 128 || !valid()) {
        return false;
    }
    Path& ref = held[track][key];
    if (velocity) {
        if (state.stop || ref != Path::Empty || count == 32 || (state.muted & (1u << track))) {
            return false;
        }
        const bool player = stock<u32(u32)>(kPlayerOn)(track) != 0;
        if (player && byte(OPXY_STOCK(860c9b24)) >= 32) {
            return false;
        }
        ref = player ? Path::Player : Path::Direct;
        ++count;
    } else if (ref == Path::Empty) {
        return false;
    }
    const Path path = ref;
    if (!velocity) {
        ref = Path::Empty;
        --count;
    }
    Origin origin(track, key, 1, nullptr);
    live.source = Source::Input;
    if (path == Path::Direct) {
        alignas(4) const u8 bytes[8] = {u8(track), u8(key), u8(velocity)};
        const u32 type = velocity ? attack : release;
        dispatch(type, {queue(), type, bytes, velocity ? 8u : 3u, 0, 255, 255});
    } else {
        constexpr u32 flags = (1u << 1) | (1u << 3);
        if (velocity) {
            const Wide stamp = stock<Wide(u32)>(OPXY_STOCK(8d59357c))(kController);
            using On = void(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, const void*);
            stock<On>(OPXY_STOCK(8d595738))(kController, track, key, 0xf0, 0, velocity, 0, 1,
                                            u32(stamp), u32(stamp >> 32), flags, nullptr);
        } else {
            using Off = void(u32, u32, u32, u32, u32, const void*);
            stock<Off>(OPXY_STOCK(8d595420))(kController, track, key, 1, flags, nullptr);
        }
    }
    return true;
}
void releaseInput(u32 t)
{
    if (!count) {
        return;
    }
    Guard guard(Scope::Input);
    for (u32 k = 0; k < keys; ++k) {
        if (held[t][k] != Path::Empty && !hold(t, k, 0)) {
            held[t][k] = Path::Empty;
            --count;
        }
    }
}
bool availableKey(u32 t, u32 k)
{
    return current == Scope::Input && t < tracks && k < keys && !state.stop && valid() &&
           !(state.muted & (1u << t)) && held[t][k] == Path::Empty && count < 32 &&
           (!stock<u32(u32)>(kPlayerOn)(t) || byte(OPXY_STOCK(860c9b24)) < 32);
}
bool moveKey(u32 t, u32 from, u32 to, u32 v)
{
    if (!v || v >= 128 || from >= keys || !availableKey(t, to) || held[t][from] == Path::Empty) {
        return false;
    }
    if (held[t][from] == Path::Direct && !stock<u32(u32)>(kPlayerOn)(t)) {
        state.moveTrack = u8(t + 1);
        state.before = u8(from);
        state.after = u8(to);
    }
    const bool ok = hold(t, from, 0) && hold(t, to, v);
    state.moveTrack = state.before = state.after = 0;
    return ok;
}
int lowest(u32 t)
{
    if (current != Scope::Input || t >= tracks || !valid()) {
        return -1;
    }
    auto octave = stock<i32(u32)>(OPXY_STOCK(8d58f65c))(t);
    return octave >= -4 && octave <= 4 ? 53 + 12 * int(octave) : -1;
}
bool settings(u32 slot, void* data, u32 size, bool write)
{
    if (current != Scope::Input || slot > 1 || !data || size != 157 || !idleStorage() || !valid()) {
        return false;
    }
    const char* path = slot ? "/fat32/liminal-mic-b.cfg" : "/fat32/liminal-mic-a.cfg";
    return fixedFile(path, data, size, write);
}
bool piano(u32 t, u32 k, u32 velocity)
{
    if (current != Scope::Idle || t >= tracks || k >= keys || velocity >= 128 || !valid()) {
        return false;
    }
    auto owner = microphone();
    if (!owner) {
        return false;
    }
    Guard lock(Scope::Input);
    if (auto learn = owner().piano; learn && learn(t, k, velocity)) {
        return true;
    }
    if (velocity && held[t][k] != Path::Empty) {
        hold(t, k, 0);
    }
    return false;
}
bool internal;
#endif
#ifdef OPXY_PANEL
#include "PerformancePanel.inc"
#endif
#include "PerformanceTransport.inc"
extern "C" {
Sender sdk_perf_attack __asm__("sdk_perf_attack");
Sender sdk_perf_release __asm__("sdk_perf_release");
Sender sdk_perf_clear __asm__("sdk_perf_clear");
u32 sdk_perf_attack(void* q, u32 t, const u8* b, u32 n, u32 f, u32 s, u32 d)
{
    return dispatch(attack, {q, t, b, n, f, s, d});
}
u32 sdk_perf_release(void* q, u32 t, const u8* b, u32 n, u32 f, u32 s, u32 d)
{
    return dispatch(release, {q, t, b, n, f, s, d});
}
u32 sdk_perf_clear(void* q, u32 t, const u8* b, u32 n, u32 f, u32 s, u32 d)
{
    return dispatch(clear, {q, t, b, n, f, s, d});
}
#ifdef OPXY_MICROPHONE
u32 sdk_perf_lane() __asm__("sdk_perf_lane");
void sdk_perf_mic(u32, const i32*) __asm__("sdk_perf_mic");
u32 sdk_perf_lane()
{
    const u32 lane = stock<u32()>(OPXY_STOCK(8d4db364))();
    internal = lane == 0;
    return lane;
}
void sdk_perf_mic(u32 source, const i32* data)
{
    const bool pass = internal && data;
    internal = false;
    if (source == 14) {
        if (auto provider = microphone()) {
            const auto& api = provider();
            if (api.block && api.armed && api.armed()) {
                auto ms = stock<Wide(u32, u32)>(OPXY_STOCK(8d5be290))(0, 0);
                api.block(pass ? data : nullptr, word(0x08034f68), word(0x08034f6c), u32(ms));
            }
        }
    }
    stock<void(u32, const i32*)>(OPXY_STOCK(8d51a3c8))(source, data);
}
#endif
}
} // namespace opxy::platform::performance
