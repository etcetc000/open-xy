#include "Host.hpp"

int main()
{
    Editor editor{};
    Host h{};
    Target t{1, 2, 3, 4};
    auto run = [&](Command cmd, Result msg) {
        return same(editor.run(cmd, t, h), msg);
    };
    h.pattern = phrase(kMaestro);
    auto& p = h.pattern.player;
    p.count = 3;
    for (u32 i = 0; i < 8; ++i) {
        p.words[i] = i * 123;
        p.chord[i] = 0x64076400 + i;
    }
    const PlayerSettings original = p;
    if (!run(Command::Paste, Result::Unchanged)) {
        return 1;
    }
    h.running = true;
    if (!run(Command::Copy, Result::Complete) || !run(Command::Flatten, Result::Pending) || !editor.waiting) {
        return 2;
    }
    editor.cancel();
    if (!same(editor.result, Result::Unchanged) || h.writes) {
        return 14;
    }
    editor.result = Result::Pending;
    t.track = 2;
    h.pattern = phrase(kHold);
    h.pattern.length = 120;
    h.pattern.quantize = 128;
    const auto old = h.pattern;
    if (!run(Command::Paste, Result::Pending) || !editor.waiting || h.writes) {
        return 3;
    }
    h.running = false;
    editor.afterStep(h);
    if (!same(editor.result, Result::Unchanged) || h.writes) return 17;
    if (!run(Command::Paste, Result::Complete) || h.writes != 1 || h.noteWrites) {
        return 4;
    }
    Pattern pasted = old;
    pasted.player = original;
    if (!(pasted == h.pattern) || !run(Command::Paste, Result::Unchanged)) {
        return 5;
    }
    h.refuse = true;
    if (!run(Command::Flatten, Result::Interrupted) || !(h.pattern == pasted)) {
        return 6;
    }
    h.refuse = false;
    h.clock = {8, 1};
    if (!run(Command::Flatten, Result::Complete) || h.noteWrites != 1) {
        return 7;
    }
    const Pattern flat = h.pattern;
    if (flat.player.enabled || flat.phrase.count != 3 || flat.length != 240 || flat.quantize) {
        return 8;
    }
    if (!run(Command::Flatten, Result::Unchanged) || !run(Command::Copy, Result::Complete)) {
        return 9;
    }
    h.pattern = old;
    if (!run(Command::Paste, Result::Complete) || h.pattern.player.enabled ||
        !(h.pattern.phrase == old.phrase) || h.pattern.length != old.length ||
        h.pattern.quantize != old.quantize) {
        return 10;
    }
    h.pattern = phrase(kArpeggio);
    h.clock = {8, 1};
    h.pattern.phrase.notes[0].length = h.pattern.loop;
    const auto full = h.pattern;
    if (!run(Command::Flatten, Result::Capacity) || !(h.pattern == full) || h.writes != 3) {
        return 11;
    }
    h.pattern = phrase(7);
    if (!run(Command::Paste, Result::Unsupported) || !run(Command::Copy, Result::CopyFailed) ||
        !run(Command::Flatten, Result::Unsupported)) {
        return 12;
    }
    h.pattern = phrase(kHold);
    for (t.track = 8; t.track < 16; ++t.track) {
        if (!run(Command::Copy, Result::Complete)) return 15;
        h.pattern = phrase(kMaestro);
        if (!run(Command::Paste, Result::Complete) || h.pattern.player.type != kHold ||
            !run(Command::Flatten, Result::Complete)) return 16;
        h.pattern = phrase(kHold);
    }
    if (!run(Command::Copy, Result::Unreadable)) {
        return 13;
    }
    return 0;
}
