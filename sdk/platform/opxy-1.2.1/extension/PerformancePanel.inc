// Foreground focus, key ownership and deferred controls. Included by PerformanceStock.inc.
Panel focused;
// The input task can interrupt a Draw callback. Once a client has claimed
// M1-M4 and the four encoders, no edge of those controls belongs to stock.
// Publish only value types. Never retain a Surface, borrowed event, or pointer.
struct PanelInput {
    struct Event {
        u32 index;
        i32 first, second;
        bool turn, pressed, shift;
    };
    // One input producer can interrupt a panel callback. Only the producer
    // advances write, and only the foreground consumer advances read.
    static constexpr u32 slots = 25; // One spare slot distinguishes full from empty.
    Event events[slots];
    volatile u32 read, write;
    bool owns;
    volatile bool overflow;
    static u32 next(u32 i)
    {
        return i + 1 == slots ? 0 : i + 1;
    }
    bool pending() const
    {
        return read != write || overflow;
    }
    void clear()
    {
        read = write;
        overflow = false;
    }
    void queue(const Event& e)
    {
        const u32 at = write;
        const u32 end = next(at);
        if (end == read) {
            overflow = true;
            return;
        }
        events[at] = e;
        __atomic_signal_fence(__ATOMIC_RELEASE);
        write = end;
    }
} deferred;
Panel paired[256];
bool swallowed[256];
bool changing;
bool drawing;
#include "PerformanceDisplay.inc"
struct PendingTap {
    u32 at, track, page;
    bool down, ready;
    void input(const u32* e, bool enabled, bool plain)
    {
        const u32 code = e[0];
        if (e[1]) {
            *this = {};
            if (enabled && plain && !focused && code >= 14 && code < 22 && !word(kScreen) &&
                !shift_held() && byte(kSelectedTrack) < 8 && code == 14 + byte(kSelectedTrack)) {
                *this = {now(), byte(kSelectedTrack), word(kInstrumentPage) + 1, true, false};
            }
        } else if (down && code == 14 + track) {
            down = false;
            const auto t = now();
            ready = t - at < 150000 && !shift_held();
            at = t;
        }
    }
} tap;
u32 budget;
void span(i32 x, i32 y, u32 width, u8 shade)
{
#if defined(OPXY_MICROPHONE) || defined(OPXY_EDITOR)
    if (!drawing || retained::painting || x >= 480 || x < 0 || y < 0 || y >= 220 || !width) {
        return;
    }
    if (!budget) {
        retained::overflow = true;
        return;
    }
    --budget;
    if (width > 480 - u32(x)) {
        width = 480 - u32(x);
    }
    if (retained::used) {
        auto& last = retained::spans[retained::used - 1];
        if (last.x == x && last.width == width && last.y + last.height == y &&
            last.shade == shade) {
            ++last.height;
            return;
        }
    }
    if (retained::used == retained::capacity) {
        retained::overflow = true;
        return;
    }
    retained::spans[retained::used++] = {u16(x), u16(width), u8(y), 1, shade};
#else
    (void)x;
    (void)y;
    (void)width;
    (void)shade;
#endif
}
bool offer(Panel owner, const Input& input)
{
    if (!owner || changing) {
        return false;
    }
    changing = true;
    auto event = input;
    if (event.action != Action::Cancel) {
        const u32 page = word(kInstrumentPage);
        event.page = page < 4 ? page + 1 : 0;
    }
#ifdef OPXY_INSTRUMENT_INPUT
    event.instrumentHud = sdk_instrument_input.visible;
#endif
    if (event.action == Action::TrackTap) {
        event.page = input.page;
    }
    auto claim = owner(event);
    changing = false;
    if (claim == Claim::Done || claim == Claim::Dismiss || input.action == Action::Cancel) {
        if (focused == owner) {
            focused = nullptr;
            deferred.owns = false;
            deferred.clear();
        }
    } else if (claim == Claim::Focus || claim == Claim::FocusControls) {
        if (focused != owner) {
            deferred.clear();
        }
        deferred.owns = claim == Claim::FocusControls;
        focused = owner;
    }
    return claim != Claim::Pass && claim != Claim::Dismiss;
}
#ifdef OPXY_EDITOR
struct PendingTempo {
    Panel owner;
    u32 track, at, event[4];
    bool replaying;
    void reset(bool replay)
    {
        if (!owner) {
            return;
        }
        auto cb = owner;
        owner = nullptr;
        offer(cb, {Action::TempoCancel, track, 1});
        if (replay) {
            replaying = true;
            ::sdk_extensions_key(event);
            replaying = false;
        } else {
            swallowed[1] = true;
        }
    }
    void advance(u32 time)
    {
        if (!owner) {
            return;
        }
        if (!valid() || word(kScreen) || !byte(kInputEnabled) || byte(kSelectedTrack) != track) {
            reset(false);
        } else if (time - at >= 1000000u) {
            const auto cb = owner;
            if (offer(cb, {Action::TempoHold, track, 1, 0, 0, time, true, false})) {
                owner = nullptr;
                swallowed[1] = true;
            } else {
                reset(true);
            }
        }
    }
    bool handle(const u32* e, bool enabled)
    {
        if (replaying) {
            return false;
        }
        const u32 k = e[0];
        if (owner) {
            if (k == 1) {
                if (e[1]) {
                    return true;
                }
                advance(now());
                if (!owner) {
                    swallowed[1] = false;
                    return true;
                }
                reset(true);
                return false;
            }
            if (e[1] && !(k >= 26 && k <= 49)) {
                reset(true);
            }
        }
        if (k != 1 || !e[1] || !enabled || !valid() || word(kScreen) || shift_held() ||
            byte(kSelectedTrack) >= tracks || paired[1]) {
            return false;
        }
        track = byte(kSelectedTrack);
        at = now();
        for (u32 i = 0; const auto cb = panel(i); ++i) {
            if (focused && cb != focused) {
                continue;
            }
            if (!offer(cb, {Action::TempoBegin, track, 1, 0, 0, at, true, false})) {
                continue;
            }
            owner = cb;
            __builtin_memcpy(event, e, sizeof event);
            return true;
        }
        return false;
    }
} tempo;
#endif
void cancel()
{
#ifdef OPXY_EDITOR
    tempo.reset(false);
#endif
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
bool key(const u32* event, bool enabled, bool plain = true)
{
    if (!event || event[0] >= 256) {
        return false;
    }
    const u32 code = event[0];
    if (swallowed[code]) {
        if (!event[1]) {
            swallowed[code] = false;
        }
        return true;
    }
    if (focused && deferred.owns && code >= 6 && code <= 13 && enabled && valid() &&
        !word(kScreen) && (drawing || deferred.pending())) {
        auto& pending = paired[code];
        if (!event[1] && !pending) {
            return false;
        }
        if (pending && pending != focused) {
            return false;
        }
        if (bool(event[1]) != bool(pending)) {
            pending = event[1] ? focused : nullptr;
            deferred.queue({code, 0, 0, false, event[1] != 0, shift_held()});
        }
        return true;
    }
    if (changing) {
        return false;
    }
#ifdef OPXY_EDITOR
    if (tempo.handle(event, enabled)) {
        return true;
    }
#endif
    tap.input(event, enabled, plain);
    Panel& owner = paired[code];
    if (!enabled || !valid()) {
        const bool took = owner;
        cancel();
        if (!event[1]) {
            swallowed[code] = false;
        }
        return took;
    }
    const Input action{Action::Key, byte(kSelectedTrack), code,        0, 0,
                       now(),       event[1] != 0,        shift_held()};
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
    }
    if (!focused && !owner) {
        for (u32 i = 0; const auto cb = panel(i); ++i) {
            if (offer(cb, action)) {
                owner = cb;
                break;
            }
        }
    }
    return owner != nullptr;
}
void flushInputs()
{
    if (changing || drawing || !focused || !deferred.owns) {
        return;
    }
    if (deferred.overflow || !valid() || state.selected >= tracks ||
        state.selected != byte(kSelectedTrack) || word(kScreen) || !byte(kInputEnabled)) {
        cancel();
        return;
    }
    // Snapshot one bounded batch. Keep the current slot reserved through
    // the callback so that intervening input stays ordered for the next tick.
    const u32 end = deferred.write;
    __atomic_signal_fence(__ATOMIC_ACQUIRE);
    const auto owner = focused;
    while (deferred.read != end && !deferred.overflow) {
        const u32 at = deferred.read;
        const auto e = deferred.events[at];
        offer(owner, {e.turn ? Action::Turn : Action::Key, state.selected, e.index, e.first,
                      e.second, state.micros, e.pressed, e.shift});
        if (focused != owner || !deferred.owns) {
            deferred.clear();
            return;
        }
        __atomic_signal_fence(__ATOMIC_RELEASE);
        deferred.read = PanelInput::next(at);
    }
}
