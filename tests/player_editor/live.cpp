#include "Host.hpp"

int main()
{
    Target t{1, 2, 3, 15};
    Editor editor{};
    Host h{};
    h.pattern = phrase(kArpeggio);
    const Pattern old = h.pattern;
    h.running = true;
    auto run = [&]() {
        return editor.run(Command::Flatten, t, h);
    };
    auto tick = [&](Result expected) {
        for (int i = 0; i < 100 && editor.waiting; ++i) {
            editor.afterStep(h);
        }
        bool ok = !editor.waiting && same(editor.result, expected);
        editor.result = Result::Pending;
        return ok;
    };
    if (run() || !(h.pattern == old) || h.writes || !editor.waiting ||
        !same(editor.run(Command::Copy, t, h), Result::Pending)) {
        return 1;
    }
    if (!tick(Result::Complete) || h.writes != 1 || h.refreshes != 1 || h.pattern.player.enabled ||
        h.pattern.phrase.count != 2) {
        return 2;
    }

    h.pattern = old;
    if (run()) {
        return 3;
    }
    h.pattern.length = 48;
    if (!tick(Result::Interrupted) || h.pattern.length != 48) {
        return 4;
    }
    if (run()) {
        return 5;
    }
    h.recording = true;
    if (!tick(Result::Recording) || !same(run(), Result::Recording)) {
        return 6;
    }
    h.recording = false;
    if (run()) {
        return 7;
    }
    h.moved = true;
    if (!tick(Result::Unchanged)) {
        return 8;
    }
    h.moved = false;
    if (run()) {
        return 9;
    }
    h.running = false;
    if (!tick(Result::Unchanged)) {
        return 10;
    }
    h.running = true;
    if (run()) {
        return 11;
    }
    h.held = true;
    if (!tick(Result::KeysHeld) || !same(run(), Result::KeysHeld)) {
        return 12;
    }
    h.held = false;
    h.micros = ~0u - 30;
    if (run()) {
        return 13;
    }
    h.micros += 500000;
    editor.cancelStale(h);
    if (!tick(Result::Interrupted)) {
        return 14;
    }
    h.failStage = true;
    if (run() || !tick(Result::RenderFailed) || h.writes != 1 || h.refreshes != 1) {
        return 15;
    }
    h.failStage = false;
    h.pattern = phrase(6);
    h.clock = {8, 1};
    if (run() || !tick(Result::Complete) || h.writes != 2 || h.refreshes != 2) {
        return 16;
    }
    h.pattern = phrase(0);
    h.pattern.quantize = 100;
    if (run() || !tick(Result::Complete) || h.pattern.quantize || h.writes != 3 || h.refreshes != 3) {
        return 17;
    }
    return 0;
}
