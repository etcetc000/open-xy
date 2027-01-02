#include "PlayerUiClock.hpp"
#include <cassert>
#include <cstdio>

using opxy::platform::PlayerUiClock;

int main() {
    PlayerUiClock clock{};
    assert(clock.read(0, 0).frame == 0);
    assert(!clock.read(0, 0).focused);
    assert(clock.read(0, 0).focusEpoch == 0);

    // A compositor frame has no dependency on BPM, transport or held notes.
    for (unsigned i = 0; i < 120; ++i) clock.advance(false, 7, 99);
    assert(clock.frame == 120 && clock.focusEpoch == 0);

    clock.advance(true, 0, 9);
    auto first = clock.read(0, 9);
    assert(first.focused && first.frame == 121 && first.focusEpoch == 1);
    assert(!clock.read(1, 9).focused && !clock.read(0, 10).focused);
    for (unsigned i = 0; i < 16; ++i) clock.advance(true, 0, 9);
    auto later = clock.read(0, 9);
    assert(later.frame - first.frame == 16 && later.focusEpoch == first.focusEpoch);

    // A departure and return invalidates pending gestures even when the reader
    // never observed the intermediate unfocused snapshot.
    clock.advance(false, 0, 9);
    assert(!clock.read(0, 9).focused);
    clock.advance(true, 0, 9);
    assert(clock.read(0, 9).focusEpoch == later.focusEpoch + 2);
    const auto epoch = clock.focusEpoch;
    clock.advance(true, 1, 9);
    assert(!clock.read(0, 9).focused && clock.read(1, 9).focused);
    assert(clock.focusEpoch == epoch + 1);
    clock.advance(true, 1, 10);
    assert(!clock.read(1, 9).focused && clock.read(1, 10).focused);
    assert(clock.focusEpoch == epoch + 2);

    // A rebuild of a different track cannot invalidate the active gesture.
    clock.invalidate(0);
    assert(clock.focusEpoch == epoch + 2);
    clock.invalidate(1);
    assert(!clock.read(1, 10).focused && clock.focusEpoch == epoch + 3);
    clock.advance(true, 1, 10);
    assert(clock.read(1, 10).focused && clock.focusEpoch == epoch + 4);
    clock.advance(true, 8, 10);
    assert(!clock.read(8, 10).focused && !clock.read(1, 10).focused);

    // Unsigned subtraction gives elapsed frames across a rollover.
    clock.frame = 0xfffffffeu;
    clock.focusEpoch = 0xffffffffu;
    auto before = clock.read(2, 11);
    clock.advance(true, 2, 11);
    assert(clock.focusEpoch == 0 && clock.read(2, 11).focused);
    clock.advance(true, 2, 11);
    auto after = clock.read(2, 11);
    assert(after.frame == 0 && after.frame - before.frame == 2);
    assert(after.focusEpoch != before.focusEpoch);
    // Native publication samples the existing compositor clock, not a second
    // timer. A rebuild can be noticed even when no unfocused frame was drawn.
    opxy::platform::PlayerUiPublication publication{};
    publication.observe(100, true, 2, 12, 5);
    auto selected = publication.clock.read(2, 12);
    assert(selected.focused && selected.frame == 100);
    publication.observe(101, true, 2, 12, 5);
    assert(publication.clock.focusEpoch == selected.focusEpoch);
    publication.observe(102, true, 2, 12, 6);
    assert(publication.clock.read(2, 12).focused);
    assert(publication.clock.focusEpoch != selected.focusEpoch);
    auto rebuilt = publication.clock.focusEpoch;
    publication.observe(103, true, 3, 12, 6);
    assert(publication.clock.focusEpoch != rebuilt);
    assert(!publication.clock.read(2, 12).focused);
    publication.observe(104, false, 3, 12, 6);
    assert(!publication.clock.read(3, 12).focused);
    publication.observe(0xffffffffu, true, 3, 12, 0xffffffffu);
    auto wrapping = publication.clock.read(3, 12);
    publication.observe(0, true, 3, 12, 0);
    assert(publication.clock.frame - wrapping.frame == 1);
    assert(publication.clock.focusEpoch != wrapping.focusEpoch);
    opxy::platform::PlayerUiMailbox mailbox{};
    mailbox.publish(publication);
    auto sample = mailbox.read(3, 12, 0);
    assert(sample.focused && sample.frame == 0);
    assert(!mailbox.read(3, 12, 1).focused);  // factory rebuilt
    assert(!mailbox.read(2, 12, 0).focused);
    assert(!mailbox.read(3, 13, 0).focused);
    ++mailbox.sequence;  // GUI was preempted halfway through publication
    assert(!mailbox.read(3, 12, 0).focused);
    ++mailbox.sequence;
    mailbox.sequence = 0xfffffffeu;
    mailbox.publish(publication);
    assert(mailbox.sequence == 0 && mailbox.read(3, 12, 0).focused);
    using opxy::platform::playerUiStamp;
    using opxy::platform::playerUiDue;
    assert(!playerUiDue(playerUiStamp(1, 0), playerUiStamp(2, 0)));
    assert(playerUiDue(playerUiStamp(1, 0), playerUiStamp(1, 1)));
    assert(!playerUiDue(playerUiStamp(1, 1), playerUiStamp(1, 1)));
    assert(playerUiDue(playerUiStamp(1, 1), playerUiStamp(2, 1)));
    assert(playerUiDue(playerUiStamp(2, 1), playerUiStamp(2, 0)));
    assert(!playerUiDue(playerUiStamp(2, 0), playerUiStamp(3, 0)));
    assert(playerUiDue(playerUiStamp(0xffffffffu, 1), playerUiStamp(0, 1)));
    assert(playerUiDue(playerUiStamp(0x7fffffffu, 1), playerUiStamp(0x80000000u, 1)));
    std::puts("PASS: frame clock, focus transitions, rebuilds and rollover");
}
