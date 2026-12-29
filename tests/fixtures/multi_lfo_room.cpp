// Four LFOs without memory of its own, as a loader base has it: off until an extension's file
// brings some. And one task at a time has the state, the sequencer without waiting.
#include <cstdlib>
#include <MultiLfoState.cpp>
#include "multi_lfo_patterns.hpp"
namespace ml = opxy::platform::multi_lfo;
using namespace opxy;
using namespace opxy::platform;
namespace {
ml::Settings front;
u32 sent, reads;
}
void ml::send(u32, i32) { ++sent; }
void ml::readStock(u32, Settings& out) { ++reads; out = front; }
void ml::readAudioFront(u32, Settings& out) { out = front; }
void ml::loadStock(u32, const Settings& s) { front = s; }
#define CHECK(x) do { if (!(x)) return __LINE__; } while (false)
int main() {
    int project;
    ml::testView.project = &project;
    ml::testView.count[2] = 2;
    ml::PatternView seen;
    // Off: nothing is kept, sent, saved or received, whatever stock calls.
    CHECK(!ml::enabled() && !ml::any() && !ml::saveBuffer() && !ml::checkpoint(0) && !ml::save(nullptr));
    ml::clear();
    ml::tick();
    ml::loadBegin();
    ml::loadByte(1);
    ml::loadEnd(5, true, &project);
    ml::step(2, 0);
    ml::refreshTrack(2);
    ml::soundClipboard(2, 0, false);
    unsigned char row[ml::track_bytes] = {};
    ml::importSound(2, row);
    CHECK(!ml::patternClipboard(2, 0, false) && !ml::show(2, 1) && !ml::shown(2));
    CHECK(!ml::receive(ml::message_begin, 0) && !ml::receiveFrame(row, sizeof row));
    CHECK(!sent && !reads && !ml::frameCount && !ml::gates[2].produced && ml::patternView(seen));
    // The memory must be whole and aligned, and is one extension's.
    unsigned char* const at = static_cast<unsigned char*>(std::calloc(2, lfo_room_bytes));
    CHECK(!ml::bring(at, sizeof(ml::Room) - 1, nullptr) && !ml::bring(at + 1, lfo_room_bytes, nullptr) && !ml::enabled());
    CHECK(ml::bring(at, lfo_room_bytes, nullptr) && ml::enabled());
    CHECK(!ml::bring(at + lfo_room_bytes, lfo_room_bytes, nullptr));
    ml::bring(nullptr, 0, at + lfo_room_bytes);  // another's never turns it off
    CHECK(ml::enabled() && ml::checkpoint(2) && !ml::checkpoint(3));
    ml::tick();
    CHECK(ml::show(2, 1) && ml::shown(2) == 1);
    ml::tick();
    // A hidden lock at step 4, on the slot that holds LFO 1.
    const ml::Field lock = {4 << 5 | 1, 77};
    CHECK(ml::room->automation.replace(ml::rowId(2, 0), &lock, 1));
    // The sequencer reaches the step while another task has the state: it neither waits nor
    // touches it, and that task runs the step as it gives the state back.
    CHECK(ml::takeTurn() && !ml::takeTurn());
    const u32 frames = ml::frameCount;
    ml::step(2, 4 * 480);
    CHECK(!ml::testSleeps && ml::frameCount == frames && !ml::locked && ml::late == 4);
    ml::tick();  // nor does the main loop, which comes round again
    CHECK(ml::frameCount == frames);
    ml::endTurn();
    CHECK(!ml::late && ml::locked == 4 && ml::frameCount == frames + 1);
    CHECK(ml::effective[2][0].words[1] == 77 << 16);
    // Two tracks' steps, and the last position of one.
    ml::testView.count[3] = 1;
    CHECK(ml::takeTurn());
    ml::step(2, 4 * 480);
    ml::step(3, 480);
    ml::step(2, 5 * 480);
    ml::endTurn();
    CHECK(!ml::late && !ml::locked && ml::takeTurn());
    // A task that may wait sleeps until the state is free, and gives up in the end.
    ml::testSleep = [] { if (ml::testSleeps == 3) ml::endTurn(); };
    static unsigned char bank[ml::save_bytes];
    CHECK(ml::save(bank) && ml::testSleeps == 3);
    CHECK(ml::takeTurn());
    ml::testSleep = nullptr;
    CHECK(!ml::save(bank) && ml::testSleeps == 3 + ml::Turn::longest);
    ml::endTurn();
    CHECK(ml::save(bank));
    // Given back, it is off again.
    ml::bring(nullptr, 0, at);
    CHECK(!ml::enabled() && !ml::save(bank));
    ml::tick();
    std::free(at);
    return 0;
}
