#include "Host.hpp"
#include <initializer_list>

int main()
{
    Host h{};
    Editor e{};
    Target t{1, 2, 3, 0};
    h.clock = {8, 1};
    h.pattern = phrase(6);
    h.pattern.player.shift[2] = 1234;
    h.pattern.player.words[3] = 0x7fffffff; // Never infer a hold switch from a custom control.
    if (!same(e.run(Command::Copy, t, h), Result::Complete)) {
        return 1;
    }
    h.pattern = phrase(kHold);
    if (!same(e.run(Command::Paste, t, h), Result::Complete) || h.pattern.player.type != 6 ||
        h.pattern.player.shift[2] != 1234) {
        return 2;
    }
    h.pattern.quantize = 255;
    h.pattern.length = 96;
    h.pattern.phrase.notes[0].position = 35;
    const Pattern source = h.pattern;
    auto& out = h.pattern.phrase;
    if (!same(e.run(Command::Flatten, t, h), Result::Complete) || out.count != 2 ||
        out.notes[0].position || out.notes[0].length != 96 || out.notes[1].position != 16 ||
        out.notes[1].length != 80 || out.notes[1].pitch != 67 || h.pattern.player.enabled ||
        h.pattern.quantize || h.pattern.length != 240) {
        return 3;
    }
    h.pattern = source;
    h.mode = 1;
    if (!same(e.run(Command::Flatten, t, h), Result::Complete) || out.count != 1 ||
        out.notes[0].position != 0 || out.notes[0].length != 96) {
        return 4;
    }
    h.pattern = source;
    h.mode = 2;
    if (!same(e.run(Command::Flatten, t, h), Result::Complete) || out.count != 3 ||
        out.notes[0].length != 32 || out.notes[1].length != 16 || out.notes[2].position != 32 ||
        out.notes[2].length != 64 || out.notes[2].pitch != 72) {
        return 5;
    }
    h.pattern = source;
    h.mode = 3;
    if (!same(e.run(Command::Flatten, t, h), Result::Interrupted) || !(h.pattern == source)) {
        return 6;
    }
    // A sparse 64-step pass at quarter speed exceeds the old 8,192-clock cutoff.
    h.mode = 0;
    h.clock = {8, 4};
    h.pattern.loop = 64 * 480;
    h.pattern.scale = 7;
    const Pattern longPass = h.pattern;
    if (!same(e.run(Command::Flatten, t, h, 71), Result::Complete) || out.count != 2 ||
        out.notes[0].length != 96 || out.notes[1].position != 4 ||
        !same(e.run(Command::Flatten, t, h, 71), Result::Complete) || !(h.pattern == longPass)) {
        return 7;
    }
    Dry d{};
    out.count = 0;
    d.reset(out, 480);
    player::Plan p{};
    p.count = 1;
    p.tones[0] = {58, 64, 0};
    d.plan(60, p, true, true);
    if (d.busy()) {
        return 8;
    }
    d.plan(60, p, false, false);
    d.tick();
    d.now = 8;
    p.count = 2;
    p.tones[1] = {62, 100, 0};
    d.plan(60, p, true, true);
    d.tick();
    d.now = 16;
    d.end(60);
    if (d.busy() || d.error || out.count != 2 || out.notes[0].length != 16 ||
        out.notes[1].length != 8 || out.notes[1].velocity != 100) {
        return 9;
    }
    // Eight roots can sound together. Ignore an excess root and its updates,
    // permit an in-place replacement, then reuse the next slot that opens.
    out.count = 0;
    d.reset(out, 480);
    p.count = 1;
    for (u32 i = 0; i < 9; ++i) {
        p.tones[0].pitch = 60 + i;
        d.plan(i, p, false, false);
    }
    d.tick();
    d.now = 8;
    p.tones[0].pitch = 72;
    d.plan(0, p, true, false);
    d.end(1);
    p.tones[0].pitch = 73;
    d.plan(8, p, true, true);
    d.tick();
    d.now = 16;
    p.tones[0].pitch = 74;
    d.plan(8, p, false, false);
    d.tick();
    d.now = 24;
    for (u32 i = 0; i < 9; ++i) {
        d.end(i);
    }
    if (d.error || d.busy() || out.count != 10 || out.notes[8].pitch != 72 ||
        out.notes[8].position != 8 || out.notes[9].pitch != 74 || out.notes[9].position != 16) {
        return 10;
    }
    d.reset(out, 480);
    p.count = 9;
    d.plan(1, p, false, false);
    if (!same(d.error, Result::InvalidPlayer)) {
        return 11;
    }
    out.count = 0;
    d.reset(out, 480);
    p.count = 1;
    p.tones[0] = {60, 90, 0};
    d.plan(60, p, false, false);
    d.plan(64, p, false, false);
    d.tick();
    d.now = 30;
    d.end(64);
    d.now = 60;
    d.plan(67, p, false, false);
    d.tick();
    d.now = 80;
    d.end(67);
    d.now = 150;
    d.end(60);
    if (d.error || out.count != 2 || out.notes[0].length != 60 || out.notes[1].position != 60 ||
        out.notes[1].length != 20) {
        return 20;
    }
    h.pattern = phrase(6);
    h.pattern.phrase.notes[0].position = 1800;
    h.pattern.phrase.notes[0].length = 480;
    h.clock = {8, 1};
    h.mode = 1;
    // A declined root keeps its full gate across loop zero unless it is retriggered.
    const Pattern passing = h.pattern;
    for (bool live : {false, true}) {
        h.running = live;
        for (bool repeat : {false, true}) {
            h.pattern = passing;
            if (repeat) {
                h.pattern.phrase.add({72, 40, 60, 80, 0, 0}, false);
            }
            const Pattern before = h.pattern;
            for (bool undo : {false, true}) {
                Result reply = e.run(Command::Flatten, t, h, 73);
                if (live) {
                    for (u32 i = 0; i < 64 && e.waiting; ++i) {
                        e.afterStep(h);
                    }
                    reply = e.result;
                }
                if (!same(reply, undo ? Result::Complete : Result::Complete)) {
                    return 21;
                }
                if (undo) {
                    if (!(h.pattern == before)) return 22;
                } else if (out.count != 1u + repeat || out.notes[repeat].position != 1800 ||
                           out.notes[repeat].length != (repeat ? 192u : 480u)) {
                    return 23;
                }
            }
        }
    }
    return 0;
}
