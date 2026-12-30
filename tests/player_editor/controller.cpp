/// Exercise the SDK controller with different bindings, including M1 as an action.
#include "Host.hpp"
#include "PlayerCommands.hpp"

#include <cassert>
#include <cstring>

namespace {
constexpr api::Strip active{{{"render", api::Operation::Render, true},
                             {"copy", api::Operation::Copy, true},
                             {"paste", api::Operation::Paste, true},
                             {"disabled", api::Operation::Copy, false}}};
constexpr api::Strip undo{{{"restore", api::Operation::Undo, true}, {}, {}, {}}};
constexpr api::Strip disabled{{{"render", api::Operation::Render, false}, {}, {}, {}}};
constexpr api::Controls owner{
    275000,
    [](bool enabled, bool reversing) { return reversing ? &undo : enabled ? &active : &disabled; },
    [](Result r) -> const char* { return r == Result::Recording ? "recording" : nullptr; }};

struct Bridge : Host {
    Target target{1, 2, 3, 0};
    bool present = true;
    bool page = false;
    const api::Strip* frame = nullptr;
    unsigned notifications = 0;

    const api::Controls* bindings() const { return present ? &owner : nullptr; }
    Target selection(bool* here) const {
        *here = page;
        return target;
    }
    bool draw(bool visible, u32 elapsed, const api::Strip& view) {
        assert(elapsed <= 52);
        frame = visible ? &view : nullptr;
        return visible;
    }
    void notify(const char* text) {
        assert(!strcmp(text, "recording"));
        ++notifications;
    }
};

void check(u32 track, bool running)
{
    Controller<Bridge> c{};
    auto& host = c.adapter;
    host.target.track = track;
    host.running = running;
    host.pattern = phrase(kHold);
    const Pattern source = host.pattern;
    auto key = [&](u32 code, bool down) {
        const u32 event[]{code, down, 0, host.micros};
        return c.holdKey(event, true, true, [](const u32*) { assert(false); });
    };
    auto paint = [&](u32 elapsed) {
        host.micros += elapsed;
        c.holdController();
        c.frame();
    };
    auto chord = [&](u32 slot) {
        assert(key(kM1 + slot, true));
        assert(key(kM1 + slot, true));
        assert(key(kM1 + slot, false));
    };

    host.present = false;
    assert(!key(kPlayer, true) && !key(kPlayer, false));
    host.present = true;
    assert(!key(kPlayer, true));
    host.page = true;
    paint(owner.holdUs - 1);
    assert(!host.frame);
    paint(1);
    assert(host.frame == &active);
    chord(3);
    assert(!c.editor.copied);
    chord(1);
    assert(c.editor.copied);
    host.recording = true;
    chord(0);
    assert(host.notifications == 1 && !host.writes);
    host.recording = false;
    chord(0);
    assert(c.editor.waiting == running);
    c.holdTick();
    paint(16000);
    assert(host.writes == 1 && host.frame == &undo && !host.pattern.player.enabled);
    chord(0);
    c.holdTick();
    paint(16000);
    assert(host.writes == 2 && host.frame == &active && host.pattern == source);
    if (running) {
        chord(0);
        c.input(track, 60, 90);
        c.holdTick();
        assert(!c.editor.waiting && host.writes == 2 && host.pattern == source);
    }
    assert(!key(kPlayer, false));
    paint(16000);
    assert(!host.frame && !c.editor.undoReady);
    host.pattern.player.enabled = 0;
    assert(key(kPlayer, true));
    paint(owner.holdUs);
    assert(host.frame == &disabled);
    chord(0);
    assert(!c.editor.waiting && host.writes == 2 && host.notifications == 1);
    assert(key(kPlayer, false));
}
} // namespace

int main()
{
    for (u32 track = 0; track < kTrackCount; ++track) {
        check(track, false);
        check(track, true);
    }
}
