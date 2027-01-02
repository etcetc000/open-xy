// Compiled in ExtensionStock.cpp. All client code runs outside the audio ISR except
// the two read-only microphone callbacks. The original sender never re-enters us.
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
Frame state;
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
    const auto clock = audio_transport();
    f.position96 = clock.ticks96;
    f.playing = clock.playing;
    f.bpm10 = clock.playing && clock.bpm_x10 ? clock.bpm_x10 : project_bpm_x10();
    f.selected = u8(selected_track());
    f.micros = now();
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
bool internal;
#endif
#ifdef OPXY_PANEL
Panel focused;
Panel paired[256];
bool swallowed[256];
bool changing;
bool drawing;
u32 budget;
void span(i32 x, i32 y, u32 width, u8 shade)
{
    if (!drawing || !budget || x >= 480 || x < 0 || y < 0 || y >= 220 || !width) {
        return;
    }
    --budget;
    if (width > 480 - u32(x)) {
        width = 480 - u32(x);
    }
    i32 a[] = {1024 * x, 1024 * y}, b[] = {1024 * (x + i32(width) - 1), 1024 * y};
    const u32 ink = 0xff000000u + 0x10101u * shade;
    stock<void(i32*, i32*, const u32*)>(OPXY_STOCK(8d51f97e))(a, b, &ink);
}
bool offer(Panel owner, const Input& input)
{
    if (!owner || changing) {
        return false;
    }
    changing = true;
    auto event = input;
    if (event.action != Action::Cancel) {
        const u32 page = word(0x080238bc);
        event.page = page < 4 ? page + 1 : 0;
    }
    auto claim = owner(event);
    changing = false;
    if (claim == Claim::Done || input.action == Action::Cancel) {
        focused = nullptr;
    } else if (claim == Claim::Focus) {
        focused = owner;
    }
    return claim != Claim::Pass;
}
void cancel()
{
    const Input event{Action::Cancel};
    const auto active = focused;
    if (active) {
        offer(active, event);
    }
    for (u32 code = 0; code < 256; ++code) {
        const auto owner = paired[code];
        if (!owner) {
            continue;
        }
        if (owner != active) {
            offer(owner, event);
        }
        for (u32 i = code; i < 256; ++i) {
            if (paired[i] == owner) {
                swallowed[i] = true;
                paired[i] = nullptr;
            }
        }
    }
}
bool key(const u32* event, bool enabled)
{
    if (!event || event[0] >= 256 || changing) {
        return false;
    }
    const u32 code = event[0];
    if (swallowed[code]) {
        if (!event[1]) {
            swallowed[code] = false;
        }
        return true;
    }
    Panel& owner = paired[code];
    if (!enabled || !valid()) {
        const bool took = owner;
        cancel();
        if (!event[1]) {
            swallowed[code] = false;
        }
        return took;
    }
    const Input action{Action::Key, selected_track(), code,        0, 0,
                       now(),       event[1] != 0,    shift_held()};
    if (owner) {
        const auto saved = owner;
        if (!action.pressed) {
            owner = nullptr;
            offer(saved, action);
        }
        return true;
    }
    if (!action.pressed) {
        return false;
    }
    if (focused) {
        const auto saved = focused;
        if (offer(saved, action)) {
            owner = saved;
        }
    } else {
        for (u32 i = 0; const auto cb = panel(i); ++i) {
            if (offer(cb, action)) {
                owner = cb;
                break;
            }
        }
    }
    return owner != nullptr;
}
#endif
void close()
{
    state.stop = true;
#ifdef OPXY_PANEL
    cancel();
#endif
#ifdef OPXY_EDITOR
    copies::reset();
#endif
    {
        Guard guard(Scope::Router);
        if (auto cb = route()) {
            cb(state, nullptr, terminal);
        }
    }
    for (u32 t = 0; t < tracks; ++t) {
#ifdef OPXY_MICROPHONE
        releaseInput(t);
#endif
        drain(t);
        replaced.forget(t);
    }
    notify(nullptr);
    project = 0;
}
void tick(u32 delta, bool stop, bool update)
{
    if (current != Scope::Idle) {
        return;
    }
    Guard guard(Scope::Closing);
    Frame next{};
    u32 id{};
    const bool available = !stop && read(next, id);
    if (project && (!available || id != project || state.generation != next.generation)) {
        close();
    }
    if (!available) {
        return;
    }
    const auto muted = next.muted & ~state.muted;
    project = id;
    state = next;
    state.delta1920 = delta;
    state.update = update;
    for (u32 t = 0; t < tracks; ++t) {
        if (muted & (1u << t)) {
#ifdef OPXY_MICROPHONE
            releaseInput(t);
#endif
            drain(t);
        }
    }
    {
        Guard lock(Scope::Router);
        if (auto cb = route()) {
            cb(state, nullptr, terminal);
        }
    }
    notify(nullptr);
    if (!update) {
        return;
    }
#ifdef OPXY_PANEL
    if (focused) {
        if (word(kScreen) || !byte(kInputEnabled) || state.selected >= tracks) {
            cancel();
        } else {
            offer(focused,
                  {Action::Frame, state.selected, 0, 0, 0, state.micros, false, shift_held()});
        }
    }
#endif
#ifdef OPXY_MICROPHONE
    pollMicrophone();
    if (auto provider = microphone()) {
        const auto& api = provider();
        Guard in(Scope::Input);
        if (api.update) {
            api.update(state, hold);
        }
    }
#endif
#ifdef OPXY_EDITOR
    if (auto edit = editor()) {
        Guard out(Scope::Audition);
        constexpr Copies api{copies::pin, copies::commit, copies::undo, audition};
        copies::editing = true;
        edit(state, api);
        copies::editing = false;
    }
#endif
}
} // namespace
#ifdef OPXY_PROJECTRECORD
void clearLive()
{
    if (project && current == Scope::Idle) {
        Guard holdGuard(Scope::Closing);
        close();
    }
}
#endif
#ifdef OPXY_PANEL
void draw()
{
    if (!focused || !valid() || changing || drawing) {
        return;
    }
    const u32 track = byte(kSelectedTrack), page = word(0x080238bc);
    if (word(kScreen) || !byte(kInputEnabled) || track >= tracks || page >= 4) {
        cancel();
        return;
    }
    const Surface target{span, page + 1};
    budget = 4096;
    drawing = true;
    offer(focused, {Action::Draw, track, 0, 0, 0, now(), false, shift_held(), &target});
    drawing = false;
}
#ifndef OPXY_BAR_EDITING
extern "C" void sdk_perf_finish_frame(u32) __asm__("sdk_perf_finish_frame");
void sdk_perf_finish_frame(u32 mode)
{
    draw();
    stock<void(u32)>(OPXY_STOCK(8d51f3a8))(mode);
}
#endif
bool turn(u32 track, u32 index, const i32* v, bool shift)
{
    if (!focused || !valid() || word(kScreen) || !byte(kInputEnabled) || !v || (!v[0] && !v[1]) ||
        (index >= 24 && (index < 32 || index >= 36))) {
        return false;
    }
    return offer(focused, {Action::Turn, track, index, v[0], v[1], now(), false, shift});
}
#endif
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
            if (auto block = provider().block) {
                block(pass ? data : nullptr, word(0x08034f68), word(0x08034f6c));
            }
        }
    }
    stock<void(u32, const i32*)>(OPXY_STOCK(8d51a3c8))(source, data);
}
#endif
}
} // namespace opxy::platform::performance
