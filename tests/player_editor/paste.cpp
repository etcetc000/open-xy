#include "Host.hpp"

int main()
{
    Editor editor{};
    Host h{};
    h.running = true;
    Target t{1, 2, 3, 1};
    auto run = [&](Command cmd, Result expected) {
        return same(editor.run(cmd, t, h, 77), expected);
    };
    auto paste = [&]() {
        return run(Command::Paste, Result::Pending) && editor.waiting;
    };
    auto tick = [&](Result expected) {
        editor.afterStep(h);
        editor.afterStep(h);
        return !editor.waiting && same(editor.result, expected);
    };

    h.pattern = phrase(kMaestro);
    h.pattern.player.count = 2;
    h.pattern.player.chord[0] = 0x64f96400;
    h.pattern.player.words[5] = 4321;
    const PlayerSettings copied = h.pattern.player;
    if (!run(Command::Copy, Result::Complete)) {
        return 1;
    }
    t.track = 15;
    h.pattern = phrase(kArpeggio);
    h.pattern.length = 360;
    h.pattern.quantize = 100;
    h.pattern.phrase.notes[0].position = 13;
    h.pattern.phrase.notes[0].flags = 1;
    const Pattern dest = h.pattern;
    h.failStage = true; // M3 must never rebuild the note list.
    if (!paste() || !(h.pattern == dest) || h.writes || !run(Command::Copy, Result::Pending) ||
        !run(Command::Paste, Result::Pending) || !run(Command::Flatten, Result::Pending)) {
        return 2;
    }
    editor.endHold();
    Pattern expected = dest;
    expected.player = copied;
    if (!tick(Result::Complete) || !(h.pattern == expected) || h.writes != 1 ||
        !run(Command::Paste, Result::Unchanged)) {
        return 3;
    }

    h.pattern = dest;
    if (!paste()) {
        return 4;
    }
    h.pattern.player.words[1] = 54;
    if (!tick(Result::Interrupted) || h.pattern.player.words[1] != 54) {
        return 5;
    }
    if (!paste()) {
        return 6;
    }
    h.recording = true;
    if (!tick(Result::Recording) || !run(Command::Paste, Result::Recording)) {
        return 7;
    }
    h.recording = false;
    if (!paste()) {
        return 8;
    }
    h.held = true;
    if (!tick(Result::KeysHeld) || !run(Command::Paste, Result::KeysHeld)) {
        return 9;
    }
    h.held = false;
    if (!paste()) {
        return 10;
    }
    h.moved = true;
    if (!tick(Result::Unchanged)) {
        return 11;
    }
    h.moved = false;
    h.micros = ~0u - 12;
    if (!paste()) {
        return 12;
    }
    h.micros += 500000;
    if (!tick(Result::Interrupted) || !paste()) {
        return 13;
    }
    editor.cancel();
    if (!tick(Result::Unchanged) || h.writes != 1) {
        return 14;
    }

    // A same-type paste updates controls and the on/off switch. Include the Shift row.
    h.pattern = phrase(6);
    h.pattern.player.enabled = 0;
    h.pattern.player.shift[3] = 111;
    if (!run(Command::Copy, Result::Complete)) {
        return 15;
    }
    expected = dest;
    expected.player = h.pattern.player;
    h.pattern = dest;
    h.pattern.player.type = 6;
    if (!paste() || !tick(Result::Complete) || !(h.pattern == expected) || h.writes != 2 || h.noteWrites ||
        h.undoSnapshots || h.refreshes) {
        return 16;
    }

    // The pending paste has its own data. A failed paste keeps both sides of M4 Undo.
    h.pattern = dest;
    h.failStage = false;
    if (!run(Command::Flatten, Result::Pending) || !tick(Result::Complete) || !paste()) {
        return 17;
    }
    h.refuse = true;
    if (!tick(Result::Interrupted) || !editor.canUndo(t, 77)) {
        return 18;
    }
    h.refuse = false;
    if (!run(Command::Flatten, Result::Pending) || !tick(Result::Complete) || !(h.pattern == dest)) {
        return 19;
    }
    if (!run(Command::Flatten, Result::Pending) || !tick(Result::Complete) || !paste() ||
        !editor.canUndo(t, 77) || !tick(Result::Complete) || editor.canUndo(t, 77)) {
        return 20;
    }
    if (!(h.pattern.player == expected.player) || h.noteWrites != 3 || h.refreshes != 3 ||
        h.undoSnapshots != 2) {
        return 21;
    }
    h.pattern = phrase(6);
    h.pattern.player.missingShift = true;
    h.pattern.player.enabled = 0;
    h.pattern.quantize = 255;
    if (!run(Command::Copy, Result::CopyFailed) || !(editor.clipboard == expected.player) ||
        !run(Command::Flatten, Result::Pending) || !tick(Result::Complete)) {
        return 22;
    }
    if (!paste() || !tick(Result::Complete) || h.pattern.player.missingShift) {
        return 23;
    }
    struct BankHost : Host {
        bool accepts(u32 track, const PlayerSettings& src) const
        {
            return src.type != 6 || track < 8;
        }
    } banks;
    banks.pattern = phrase(kHold);
    if (!same(editor.run(Command::Paste, t, banks), Result::InstrumentOnly) || banks.writes) {
        return 24;
    }
    t.track = 7;
    if (!same(editor.run(Command::Paste, t, banks), Result::Complete) || banks.writes != 1) {
        return 25;
    }
    return 0;
}
