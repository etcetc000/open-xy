#include "player_ui_clock.hpp"
#include <cassert>
#include <cstdio>

using opxy::platform::PlayerUiClock;

int main() {
    PlayerUiClock clock{};
    assert(clock.read(0, 0).frame == 0);
    assert(!clock.read(0, 0).focused);
    assert(clock.read(0, 0).focus_epoch == 0);

    // A compositor frame has no dependency on BPM, transport or held notes.
    for (unsigned i = 0; i < 120; ++i) clock.advance(false, 7, 99);
    assert(clock.frame == 120 && clock.focus_epoch == 0);

    clock.advance(true, 0, 9);
    auto first = clock.read(0, 9);
    assert(first.focused && first.frame == 121 && first.focus_epoch == 1);
    assert(!clock.read(1, 9).focused && !clock.read(0, 10).focused);
    for (unsigned i = 0; i < 16; ++i) clock.advance(true, 0, 9);
    auto later = clock.read(0, 9);
    assert(later.frame - first.frame == 16 && later.focus_epoch == first.focus_epoch);

    // A departure and return invalidates pending gestures even when the reader
    // never observed the intermediate unfocused snapshot.
    clock.advance(false, 0, 9);
    assert(!clock.read(0, 9).focused);
    clock.advance(true, 0, 9);
    assert(clock.read(0, 9).focus_epoch == later.focus_epoch + 2);
    const auto epoch = clock.focus_epoch;
    clock.advance(true, 1, 9);
    assert(!clock.read(0, 9).focused && clock.read(1, 9).focused);
    assert(clock.focus_epoch == epoch + 1);
    clock.advance(true, 1, 10);
    assert(!clock.read(1, 9).focused && clock.read(1, 10).focused);
    assert(clock.focus_epoch == epoch + 2);

    // A rebuild of a different track cannot invalidate the active gesture.
    clock.invalidate(0);
    assert(clock.focus_epoch == epoch + 2);
    clock.invalidate(1);
    assert(!clock.read(1, 10).focused && clock.focus_epoch == epoch + 3);
    clock.advance(true, 1, 10);
    assert(clock.read(1, 10).focused && clock.focus_epoch == epoch + 4);
    clock.advance(true, 8, 10);
    assert(!clock.read(8, 10).focused && !clock.read(1, 10).focused);

    // Unsigned subtraction gives elapsed frames across a rollover.
    clock.frame = 0xfffffffeu;
    clock.focus_epoch = 0xffffffffu;
    auto before = clock.read(2, 11);
    clock.advance(true, 2, 11);
    assert(clock.focus_epoch == 0 && clock.read(2, 11).focused);
    clock.advance(true, 2, 11);
    auto after = clock.read(2, 11);
    assert(after.frame == 0 && after.frame - before.frame == 2);
    assert(after.focus_epoch != before.focus_epoch);
    // Native publication samples the existing compositor clock, not a second
    // timer. A rebuild can be noticed even when no unfocused frame was drawn.
    opxy::platform::PlayerUiPublication publication{};
    publication.observe(100, true, 2, 12, 5);
    auto selected = publication.clock.read(2, 12);
    assert(selected.focused && selected.frame == 100);
    publication.observe(101, true, 2, 12, 5);
    assert(publication.clock.focus_epoch == selected.focus_epoch);
    publication.observe(102, true, 2, 12, 6);
    assert(publication.clock.read(2, 12).focused);
    assert(publication.clock.focus_epoch != selected.focus_epoch);
    auto rebuilt = publication.clock.focus_epoch;
    publication.observe(103, true, 3, 12, 6);
    assert(publication.clock.focus_epoch != rebuilt);
    assert(!publication.clock.read(2, 12).focused);
    publication.observe(104, false, 3, 12, 6);
    assert(!publication.clock.read(3, 12).focused);
    publication.observe(0xffffffffu, true, 3, 12, 0xffffffffu);
    auto wrapping = publication.clock.read(3, 12);
    publication.observe(0, true, 3, 12, 0);
    assert(publication.clock.frame - wrapping.frame == 1);
    assert(publication.clock.focus_epoch != wrapping.focus_epoch);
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
    using opxy::platform::player_ui_stamp;
    using opxy::platform::player_ui_due;
    assert(!player_ui_due(player_ui_stamp(1, 0), player_ui_stamp(2, 0)));
    assert(player_ui_due(player_ui_stamp(1, 0), player_ui_stamp(1, 1)));
    assert(!player_ui_due(player_ui_stamp(1, 1), player_ui_stamp(1, 1)));
    assert(player_ui_due(player_ui_stamp(1, 1), player_ui_stamp(2, 1)));
    assert(player_ui_due(player_ui_stamp(2, 1), player_ui_stamp(2, 0)));
    assert(!player_ui_due(player_ui_stamp(2, 0), player_ui_stamp(3, 0)));
    assert(player_ui_due(player_ui_stamp(0xffffffffu, 1), player_ui_stamp(0, 1)));
    assert(player_ui_due(player_ui_stamp(0x7fffffffu, 1), player_ui_stamp(0x80000000u, 1)));
    std::puts("PASS: frame clock, focus transitions, rebuilds and rollover");
}
