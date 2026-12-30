#include "Host.hpp"

int main()
{
    Host h{};
    Renderer r{};
    auto p = phrase(0);
    Pattern result{};
    auto render = [&](Result expected = Result::Pending) {
        return same(r.render(h, p, result), expected);
    };
    auto& out = result.phrase;
    auto& n = p.phrase.notes[0];
    if (!render(Result::Unchanged)) {
        return 1;
    }
    n.position = -120;
    n.flags = 1;
    p.phrase.add({499, 744, 64, 99, 0, 0}, false);
    p.phrase.add({1840, 75, 72, 66, 0, 0}, false);
    p.length = 420;
    p.quantize = 127;
    if (!render() || out.count != 3 || out.notes[0].position != -60 || out.notes[0].length != 420 ||
        out.notes[0].flags != 1 || out.notes[1].position != 489 || out.notes[1].length != 744 ||
        out.notes[2].position != 1880 || out.notes[2].length != 75) {
        return 2;
    }
    p.quantize = 255;
    if (!render() || out.notes[0].position || out.notes[1].position || out.notes[1].pitch != 72 ||
        out.notes[2].position != 480 || result.loop != p.loop || result.scale != p.scale ||
        result.length != 240 || result.quantize) {
        return 3;
    }
    p = phrase(kHold);
    n.position = 240;
    p.phrase.add({240, 60, 67, 127, 0, 0}, false);
    p.phrase.add({960, 480, 56, 100, 0, 0}, false);
    if (!render() || out.count != 3 || out.notes[0].length != 720 || out.notes[1].length != 720 ||
        out.notes[2].length != 1200 || result.player.enabled) {
        return 4;
    }
    p = phrase(kArpeggio);
    n.position = 15;
    p.quantize = 255;
    p.length = 480;
    p.phrase.add({21, 240, 64, 81, 0, 0}, false);
    if (!render() || out.count != 4) {
        return 5;
    }
    for (u32 i = 0; i < 4; ++i) {
        auto a = out.notes[i];
        if (a.position != static_cast<i32>(120 * i) || a.length != 60 ||
            a.pitch != (i % 2 ? 64 : 60) || a.velocity != (i % 2 ? 81 : 100)) {
            return 6;
        }
    }
    p = phrase(kArpeggio);
    n.position = 1800;
    n.length = 360;
    if (!render() || out.count != 3 || out.notes[0].position != 0 || out.notes[1].position != 120 ||
        out.notes[2].position != 1800) {
        return 7;
    }
    n.position = 0;
    n.length = 1920;
    h.clock = {16, 1};
    if (!render() || out.count != 120 || out.notes[0].length != 16) {
        return 8;
    }
    h.clock = {15, 1};
    if (!render(Result::Capacity)) {
        return 9;
    }
    h.clock = {640, 3};
    if (!render() || out.count != 9 || out.notes[1].position != 213 ||
        out.notes[2].position != 427 || out.notes[3].position != 640) {
        return 10;
    }
    p = phrase(kMaestro);
    h.clock = {8, 1};
    n.position = 5;
    n.length = 34;
    if (!render() || out.count != 2 || out.notes[0].position != 8 || out.notes[0].length != 31 ||
        out.notes[1].pitch != 64 || out.notes[1].position != 24 || out.notes[1].length != 15) {
        return 11;
    }
    n.position = 1912;
    n.length = 48;
    if (!render() || out.count != 3 || out.notes[0].pitch != 64 || out.notes[0].position != 8 ||
        out.notes[2].pitch != 60 || out.notes[2].position != 1912) {
        return 12;
    }
    h.voices = 9;
    if (!render(Result::InvalidPlayer)) {
        return 13;
    }
    n.flags = 2;
    if (!render(Result::Unreadable)) {
        return 14;
    }
    n.flags = 0;
    n.velocity = 0;
    if (!render(Result::Unreadable)) {
        return 15;
    }
    p = phrase(kArpeggio);
    p.player.words[0] = 0xffffffff;
    if (!render(Result::Unsupported)) {
        return 16;
    }
    p = phrase(kArpeggio);
    p.phrase.count = 0;
    if (!render(Result::Unchanged)) {
        return 17;
    }
    p = phrase(kArpeggio);
    h.clock = {120, 32};
    p.loop = 64 * 480;
    n.position = p.loop - 60;
    n.length = 60;
    if (!render() || out.count != 16 || h.visits > 18) {
        return 18;
    }
    p = phrase(kArpeggio);
    h.clock = {120, 1};
    n.position = 15;
    n.length = 5;
    if (!render(Result::Unchanged)) {
        return 19;
    }
    p = phrase(kArpeggio);
    h.highNotes = 1;
    if (!render() || out.count != 1 || out.notes[0].position != 120) {
        return 20;
    }
    h.highNotes = 2;
    if (!render() || out.count || result.player.enabled || result.quantize) {
        return 21;
    }
    h.highNotes = 0;
    h.arpError = Result::InvalidPlayer;
    if (!render(Result::InvalidPlayer)) {
        return 22;
    }
    h.arpError = Result::Pending;
    h.silent = true;
    if (!render(Result::InvalidPlayer)) {
        return 23;
    }
    p = phrase(0);
    p.quantize = 255;
    n.position = 8;
    n.length = 48;
    p.phrase.add({110, 72, 60, 75, 0, 0}, false);
    if (!render() || out.count != 1 || out.notes[0].position != 0 || out.notes[0].length != 72 ||
        out.notes[0].velocity != 100) {
        return 24;
    }
    // Retrigger between clocks. The long first note must not resume after the short one.
    h.silent = false;
    p = phrase(kArpeggio);
    n.length = 960;
    p.phrase.add({190, 145, 60, 43, 0, 0}, false);
    if (!render() || out.count != 3 || out.notes[0].velocity != 100 ||
        out.notes[1].velocity != 100 || out.notes[2].position != 240 ||
        out.notes[2].velocity != 43 || r.roots.notes[0].length != 190 ||
        r.roots.notes[1].length != 145 || n.length != 960) {
        return 25;
    }
    // Equal onsets after BAR quantization merge across other pitches. Resolve ties first.
    p = phrase(kArpeggio);
    p.quantize = 255;
    n.position = 3;
    n.length = 120;
    n.velocity = 40;
    n.flags = 4;
    p.phrase.add({9, 360, 64, 72, 0, 0}, false);
    p.phrase.add({14, 120, 60, 90, 0, 0}, false);
    p.phrase.add({480, 120, 60, 58, 0, 0}, false);
    if (!render() || r.roots.count != 3 || r.roots.notes[0].length != 480 ||
        r.roots.notes[0].velocity != 90 || r.roots.notes[1].length != 360 || out.count != 5 ||
        out.notes[1].pitch != 64 || out.notes[3].velocity != 90 || out.notes[4].velocity != 58) {
        return 26;
    }
    // A negative pickup moves to the end of the loop and stops at the next matching onset.
    p = phrase(kArpeggio);
    n.position = -120;
    n.length = 720;
    p.phrase.add({120, 120, 60, 53, 0, 0}, false);
    if (!render() || r.roots.notes[1].length != 240 || out.count != 3 ||
        out.notes[0].position != 0 || out.notes[0].velocity != 100 ||
        out.notes[1].position != 120 || out.notes[1].velocity != 53 ||
        out.notes[2].position != 1800 || out.notes[2].velocity != 100) {
        return 27;
    }
    // Simultaneous duplicates count as one held key. Keep the distinct-pitch limit.
    p = phrase(kArpeggio);
    for (u32 i = 1; i < 24; ++i) {
        p.phrase.add({0, 120, static_cast<u8>(60 + i), 80, 0, 0}, false);
    }
    p.phrase.add({0, 360, 60, 30, 0, 0}, false);
    if (!render() || r.roots.count != 24 || out.count != 3 || out.notes[2].velocity != 100) {
        return 28;
    }
    p.phrase.add({0, 120, 84, 80, 0, 0}, false);
    if (!render() || out.count != 3 || out.notes[0].pitch != 60) {
        return 29;
    }
    // Fill the arp, then reject a long note that starts and loses its slot between ticks.
    // A fresh onset at the release time is accepted. The rejected note must never enter late.
    p = phrase(kArpeggio);
    p.phrase.count = 0;
    for (u32 i = 0; i < 24; ++i) {
        p.phrase.add({0, 90, static_cast<u8>(36 + i), 80, 0, 0}, false);
    }
    p.phrase.add({60, 720, 84, 80, 0, 0}, false);
    p.phrase.add({90, 100, 85, 91, 0, 0}, false);
    p.phrase.add({360, 120, 84, 107, 0, 0}, false);
    if (!render() || out.count != 3 || out.notes[1].pitch != 85 || out.notes[2].pitch != 84 ||
        out.notes[2].velocity != 107 || out.notes[2].position != 360) {
        return 30;
    }
    // Carry-in occupies all slots until tick 120. A skipped press at zero stays silent.
    // The first key sounds at 1800 after the long rest. The second follows at loop zero.
    p = phrase(kArpeggio);
    n.pitch = 105;
    n.length = 600;
    p.phrase.add({120, 120, 112, 74, 0, 0}, false);
    for (u32 i = 0; i < 24; ++i) {
        p.phrase.add({1800, 240, static_cast<u8>(48 + i), 80, 0, 0}, false);
    }
    if (!render() || out.count != 3 || out.notes[0].pitch != 49 || out.notes[1].pitch != 112 ||
        out.notes[2].position != 1800 || out.notes[2].pitch != 48) {
        return 31;
    }
    // A note turned away late in the preceding pass cannot sound as a wrapped tail.
    p = phrase(kArpeggio);
    p.phrase.count = 0;
    for (u32 i = 0; i < 24; ++i) {
        p.phrase.add({1680, 180, static_cast<u8>(48 + i), 80, 0, 0}, false);
    }
    p.phrase.add({1800, 480, 105, 80, 0, 0}, false);
    if (!render() || out.count != 2 || out.notes[0].position != 1680 ||
        out.notes[1].position != 1800) {
        return 32;
    }
    // Test the complete unsigned pitch byte read from a Maestro voice. With project
    // transpose at zero the no-note marker is the only byte that produces no note.
    struct SingleTone : Host {
        u8 key = 0;
        u32 tone(u32, u8& pitch, u8& velocity)
        {
            pitch = key;
            velocity = 80;
            return 0;
        }
    } single;
    single.voices = 1;
    p = phrase(kMaestro);
    for (u32 key = 0; key < 255; ++key) {
        single.key = static_cast<u8>(key);
        if (r.render(single, p, result) || out.count != 1 ||
            out.notes[0].pitch != single.playbackPitch(key) || out.notes[0].velocity != 80) {
            return 33;
        }
    }
    single.key = 255;
    if (!same(r.render(single, p, result), Result::Unchanged) || out.count) {
        return 34;
    }
    // Transpose stays live. Storing 121 here would transpose the note twice.
    single.key = 128;
    single.projectTranspose = 5;
    if (r.render(single, p, result) || out.count != 1 || out.notes[0].pitch != 116 ||
        single.playbackPitch(out.notes[0].pitch) != 121) {
        return 35;
    }
    single.projectTranspose = -1;
    if (!same(r.render(single, p, result), Result::InvalidPlayer)) {
        return 36;
    }
    // A rate slower than the loop must not write a gate the next render would reject.
    p = phrase(kArpeggio);
    p.loop = n.length = 480;
    h.gateTicks = 1920;
    h.clock = {1920, 1};
    if (!render() || out.count != 1 || out.notes[0].length != 480) {
        return 37;
    }
    p = result;
    p.player.enabled = 1;
    if (!render() || out.count != 1 || out.notes[0].length != 480) {
        return 38;
    }
    // A triplet pulse at 320 has only 160 ticks before this same pitch returns.
    h.clock = {320, 1};
    h.gateTicks = 320;
    if (!render() || out.count != 2 || out.notes[0].length != 320 ||
        out.notes[1].position != 320 || out.notes[1].length != 160) {
        return 39;
    }
    // Quantized Hold unisons become one held note. Keep the louder velocity.
    p = phrase(kHold);
    p.quantize = 255;
    p.phrase.add({10, 100, 60, 112, 0, 0}, false);
    if (!render() || out.count != 1 || out.notes[0].velocity != 112 ||
        out.notes[0].length != p.loop) {
        return 40;
    }
    h.voices = 1;
    h.clock = {8, 1};
    p = phrase(kMaestro);
    for (u32 i = 1; i < 9; ++i) {
        p.phrase.add({0, 240, static_cast<u8>(60 + i), 72, 0, 0}, false);
    }
    p.phrase.add({480, 240, 70, 81, 0, 0}, false);
    if (!render() || out.count != 9 || out.notes[7].pitch != 67 || out.notes[8].pitch != 70) {
        return 41;
    }
    p = phrase(kMaestro);
    n.length = 160;
    p.phrase.add({1800, 420, 60, 92, 0, 0}, false);
    if (!render() || out.count != 2 || out.notes[1].length != 120) {
        return 42;
    }
    // A tail may still ring past zero if there is no matching retrigger.
    p.phrase.notes[1].pitch = 61;
    if (!render() || out.notes[1].length != 420) {
        return 43;
    }
    // A full preceding chord leaves no room for another root at zero.
    p = phrase(kMaestro);
    for (u32 i = 0; i < 8; ++i) {
        p.phrase.add({1800, 240, static_cast<u8>(65 + i), 90, 0, 0}, false);
    }
    if (!render() || out.count != 8 || out.notes[0].pitch != 65) {
        return 44;
    }
    // Eight slots released between clocks are unavailable until the next step.
    p = phrase(kMaestro);
    p.phrase.count = 0;
    for (u32 i = 0; i < 8; ++i) {
        p.phrase.add({0, 10, static_cast<u8>(55 + i), 87, 0, 0}, false);
    }
    p.phrase.add({12, 50, 70, 97, 0, 0}, false);
    p.phrase.add({24, 50, 71, 91, 0, 0}, false);
    if (!render() || out.count != 9 || out.notes[8].pitch != 71) {
        return 45;
    }
    return 0;
}
