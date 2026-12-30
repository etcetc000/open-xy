#include "Host.hpp"

int main()
{
    Target t{1, 2, 3, 15};
    Host h{};
    constexpr u32 kHoldUs = 300000;
    Menu strip{};
    strip.holdUs = kHoldUs;
    Editor editor{};
    Result receipt{};
    const u32 m4 = kM1 + 3;
    auto key = [&](u32 code, bool pressed) {
        const u32 event[]{code, pressed, 0, h.micros};
        receipt = Result::Pending;
        strip.route(
            event, t, true, true, true, h.micros,
            [](const u32*) {
            },
            [&](u32 index) {
                if (!index) return;
                const auto cmd = static_cast<Command>(index);
                receipt = editor.run(cmd, strip.target, h, strip.hold());
            });
        if (!strip.hold()) {
            editor.endHold();
        }
    };
    auto open = [&]() {
        key(kPlayer, true);
        h.micros += kHoldUs;
    };
    auto tap = [&](u32 code, Result expected) {
        key(code, true);
        const bool ok = same(receipt, expected);
        key(code, false);
        return ok;
    };
    auto label = [&](bool expected) {
        return editor.canUndo(t, strip.hold()) == expected;
    };
    auto tick = [&](Result expected) {
        editor.afterStep(h);
        editor.afterStep(h);
        return same(editor.result, expected) && !editor.waiting;
    };

    h.pattern = phrase(kArpeggio);
    h.pattern.length = 360;
    h.pattern.quantize = 255;
    h.pattern.phrase.notes[0].position = 43;
    h.pattern.phrase.notes[0].flags = 1;
    h.pattern.player.words[2] = 123;
    const Pattern original = h.pattern;
    open();
    const u32 first = strip.hold();
    if (!first || !strip.visible(h.micros) || !label(false)) {
        return 1;
    }
    key(m4, true);
    if (!same(receipt, Result::Complete) || !label(true) || h.pattern.player.enabled ||
        h.pattern.quantize || h.pattern.length != 240 || h.pattern.phrase.count != 3) {
        return 2;
    }
    key(m4, true); // Auto-repeat must never reverse a successful print.
    key(m4, false);
    if (h.writes != 1 || !label(true) || !tap(kM1, Result::Pending)) {
        return 3;
    }
    if (!tap(kM1 + 1, Result::Complete) || !tap(kM1 + 2, Result::Unchanged) || !label(true)) {
        return 4;
    }
    if (!tap(m4, Result::Complete) || !label(false) || !(h.pattern == original) || h.writes != 2 ||
        h.undoSnapshots != 1 || editor.clipboard.enabled) {
        return 5;
    }

    // A fresh hold on the very same pattern has no access to the previous print.
    if (!tap(m4, Result::Complete)) {
        return 6;
    }
    key(kPlayer, false);
    open();
    if (!strip.hold() || strip.hold() == first || !label(false) || !tap(m4, Result::Unchanged) ||
        h.writes != 3) {
        return 7;
    }
    h.pattern = original;
    h.refuse = true;
    if (!tap(m4, Result::Interrupted) || !label(false) || !(h.pattern == original)) {
        return 8;
    }
    h.refuse = false;
    if (!tap(m4, Result::Complete)) {
        return 9;
    }
    h.pattern.player.words[0] = 777;
    if (!tap(m4, Result::Interrupted) || !label(false) || h.pattern.player.words[0] != 777) {
        return 10;
    }

    // Copy before flatten and paste afterwards. An actual paste supersedes Undo.
    h.pattern = original;
    if (!tap(kM1 + 1, Result::Complete) || !tap(m4, Result::Complete) || !tap(kM1 + 2, Result::Complete) ||
        !label(false)) {
        return 11;
    }
    h.pattern = original;
    if (!tap(m4, Result::Complete)) {
        return 12;
    }
    --t.track;
    const u32 writes = h.writes;
    if (label(true) || !tap(m4, Result::Pending) || strip.hold() || h.writes != writes) {
        return 13;
    }
    key(kPlayer, false);

    // Undo accepts an explicit second press during playback, even before a frame.
    open();
    h.pattern = original;
    h.running = true;
    if (!tap(m4, Result::Pending) || !label(false) || !tap(m4, Result::Pending) ||
        !(h.pattern == original) || !tick(Result::Complete) || !label(true)) {
        return 14;
    }
    if (!tap(m4, Result::Pending) || !tap(m4, Result::Pending) || h.pattern.player.enabled) {
        return 15;
    }
    key(kPlayer, false);
    if (!tick(Result::Complete) || !(h.pattern == original) || h.refreshes != 2 || h.writes != writes + 2 ||
        !label(false)) {
        return 16;
    }
    open();
    if (!tap(m4, Result::Pending)) {
        return 17;
    }
    key(kPlayer, false);
    open();
    if (!tick(Result::Complete) || !label(false) || !tap(m4, Result::Unchanged)) {
        return 18;
    }
    h.pattern = original;
    if (!tap(m4, Result::Pending) || !tick(Result::Complete)) {
        return 19;
    }
    h.failStage = true;
    if (!tap(m4, Result::Pending) || !tick(Result::RenderFailed) || !label(true)) {
        return 20;
    }
    h.failStage = false;
    if (!tap(m4, Result::Pending)) {
        return 21;
    }
    h.recording = true;
    if (!tick(Result::Recording) || !label(true) || h.pattern.player.enabled) {
        return 22;
    }
    h.recording = false;
    if (!tap(m4, Result::Pending)) {
        return 23;
    }
    h.micros += 500000;
    if (!tick(Result::Interrupted) || h.pattern.player.enabled) {
        return 24;
    }
    if (!tap(m4, Result::Pending)) {
        return 25;
    }
    h.pattern.phrase.notes[0].velocity = 12;
    if (!tick(Result::Interrupted) || h.pattern.phrase.notes[0].velocity != 12 ||
        h.pattern.player.enabled || h.refreshes != 4 || !label(false)) {
        return 26;
    }
    key(kPlayer, false);

    h.running = false;
    t.track = 0;
    open();
    for (u32 type = kArpeggio; type <= 6; ++type) {
        if (type == 5) {
            continue;
        }
        h.pattern = phrase(type);
        h.pattern.quantize = 48;
        h.pattern.length = 336;
        if (type == kArpeggio) {
            h.pattern.player.enabled = 0; // BAR only.
        }
        if (type == kMaestro) {
            h.pattern.player.chord[0] = 0x64f96400;
            h.pattern.player.count = 2;
        }
        if (type == 6) {
            h.pattern.player.shift[2] = 112233;
        }
        const Pattern before = h.pattern;
        if (!tap(m4, Result::Complete) || !label(true) || h.pattern.player.enabled) {
            return 27;
        }
        h.mode = 1; // A new custom press would fail. Undo must not run the player.
        if (!tap(m4, Result::Complete) || !(h.pattern == before) || !label(false)) {
            return 28;
        }
        h.mode = 0;
    }
    return 0;
}
