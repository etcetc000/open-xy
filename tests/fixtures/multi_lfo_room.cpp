// Four LFOs without memory of its own, as a loader base has it: off until an extension's file
// turns it on. And one task at a time has the state, the sequencer without waiting.
#include <cstdlib>
#include <cstring>
#include <MultiLfoState.cpp>
#include "multi_lfo_patterns.hpp"
namespace ml = opxy::platform::multi_lfo;
using namespace opxy;
using namespace opxy::platform;
namespace {
ml::Settings front;
u32 sent, reads, blocks;
bool heapFull;
}
void* ml::keepBlock(u32 bytes) { return heapFull ? nullptr : (++blocks, std::malloc(bytes)); }
void ml::giveBlock(void* block) { --blocks; std::free(block); }
void ml::send(u32, i32) { ++sent; }
void ml::readStock(u32, Settings& out) { ++reads; out = front; }
void ml::readAudioFront(u32, Settings& out) { out = front; }
void ml::loadStock(u32, const Settings& s) { front = s; }
#define CHECK(x) do { if (!(x)) return __LINE__; } while (false)
int main() {
    int project = 0;
    ml::testView.project = &project;
    ml::testView.count[2] = 2;
    ml::PatternView seen;
    // Off: nothing is kept, sent, saved or received, whatever stock calls.
    CHECK(!ml::enabled() && !ml::any() && !ml::saveBuffer(&project) && !ml::checkpoint(0) && !ml::save(nullptr));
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
    // It keeps a project's section as it was read, for the next save, when that is whole.
    unsigned char bankBytes[ml::mask_bytes + ml::track_bytes] = {4};
    const auto read = [&](u32 bytes, u32 version, bool loaded) {
        ml::loadBegin();
        for (u32 i = 0; i < bytes; ++i) ml::loadByte(i < sizeof bankBytes ? bankBytes[i] : 0);
        ml::loadEnd(version, loaded, &project);
    };
    unsigned char* const rowBytes = bankBytes + ml::mask_bytes;
    rowBytes[0] = 1;
    rowBytes[1] = 0, rowBytes[1 + 34] = 2, rowBytes[1 + 68] = 3;
    read(sizeof bankBytes, 4, true);
    CHECK(blocks == 1 && ml::any() && ml::saveBuffer(&project) && ml::save(ml::saveBuffer(&project)) == sizeof bankBytes);
    CHECK(!std::memcmp(ml::saveBuffer(&project), bankBytes, sizeof bankBytes) && ml::sectionVersion(ml::saveBuffer(&project), sizeof bankBytes) == 4);
    read(sizeof bankBytes, 4, false);  // a load that failed: the open project keeps its own
    CHECK(blocks == 1 && ml::save(ml::saveBuffer(&project)) == sizeof bankBytes);
    read(ml::v1_bytes, 1, true);
    CHECK(blocks == 1 && ml::save(ml::saveBuffer(&project)) == ml::v1_bytes && ml::sectionVersion(ml::saveBuffer(&project), ml::v1_bytes) == 1);
    read(sizeof bankBytes - 1, 4, true);  // not whole, and one without a section
    CHECK(!blocks && !ml::any());
    read(sizeof bankBytes, 4, true);
    read(0, 0, true);
    CHECK(!blocks && !ml::saveBuffer(&project));
    read(sizeof bankBytes, 4, true);
    // Stock refuses the next project after it was read: the open one keeps its own.
    int refused = 0;
    const auto buffer = [&](const void* p) { unsigned char* b = ml::saveBuffer(p); const u32 n = b ? ml::save(b) : 0; ml::saveDone(); return n; };
    const auto readInto = [&](const void* p, u32 bytes, u32 version) {
        ml::loadBegin();
        for (u32 i = 0; i < bytes; ++i) ml::loadByte(i < sizeof bankBytes ? bankBytes[i] : 0);
        ml::loadEnd(version, true, p);
    };
    readInto(&refused, ml::v1_bytes, 1);
    CHECK(blocks == 2 && buffer(&project) == sizeof bankBytes && blocks == 1);
    // Else its own replaces it.
    readInto(&refused, ml::v1_bytes, 1);
    CHECK(blocks == 2 && buffer(&refused) == ml::v1_bytes && blocks == 1);
    read(sizeof bankBytes, 4, true);
    CHECK(blocks == 2 && buffer(&project) == sizeof bankBytes && blocks == 1);
    // A new project while the companion is written: the bytes stay until it is.
    unsigned char* const held = ml::saveBuffer(&project);
    ml::clear();
    CHECK(blocks == 1 && ml::save(held) == sizeof bankBytes && held[0] == 4);
    ml::saveDone();
    CHECK(!blocks && !ml::any() && !buffer(&project));
    read(sizeof bankBytes, 4, true);
    ml::clear();  // a new project
    CHECK(!blocks && !ml::any());
    heapFull = true;
    read(sizeof bankBytes, 4, true);
    CHECK(!blocks && !ml::any());
    heapFull = false;
    CHECK(!ml::room && !ml::enabled());
    // The audio processor has it on without memory.
    CHECK(ml::turnOn(&sent, nullptr) && ml::enabled() && !ml::checkpoint(0));
    CHECK(!ml::receiveFrame(row, sizeof row));
    ml::turnOff(&sent);
    // Only one extension turns it on, and only that one off.
    unsigned char* const at = static_cast<unsigned char*>(std::calloc(1, lfo_room_bytes));
    CHECK(!ml::enabled() && ml::turnOn(&sent, at) && ml::enabled() && !ml::turnOn(&reads, at));
    ml::turnOff(&reads);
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
    // A task that may wait sleeps until the state is free.
    ml::testSleep = [] { if (ml::testSleeps == 3) ml::endTurn(); };
    static unsigned char bank[ml::save_bytes];
    CHECK(ml::save(bank) && ml::testSleeps == 3);
    // One a person waits for gives up; one that would lose data does not.
    ml::testSleep = nullptr;
    CHECK(ml::takeTurn());
    ml::testSleeps = 0;
    CHECK(!ml::Turn(ml::Turn::Short) && ml::testSleeps == ml::Turn::Short && !ml::Turn(ml::Turn::Never));
    ml::testSleep = [] { if (ml::testSleeps == 1000) ml::endTurn(); };
    CHECK(ml::save(bank) && ml::testSleeps == 1000);
    ml::testSleep = nullptr;
    // A pattern change the sequencer brings meanwhile is sent as the state is given back.
    ml::testView.count[2] = 2;
    ml::testView.current[2] = 0;
    ml::tick();
    ml::tick();
    const ml::Settings running = {1, 0, {9}};
    CHECK(ml::show(2, 2) && ml::set(2, 0, running) && ml::takeTurn());
    ml::testView.current[2] = 1;
    const u32 before = ml::frameCount;
    ml::refreshTrack(2);
    CHECK(ml::frameCount == before && ml::lateRefresh == 4);
    ml::endTurn();
    CHECK(!ml::lateRefresh && ml::frameCount == before + 1);
    // A copy stock made while the LFOs could not follow: its paste brings none, not an earlier copy's.
    ml::testView.current[2] = 0;
    ml::tick();
    ml::tick();
    CHECK(ml::patternClipboard(2, 0, false) && ml::patternClipboard(2, 1, true) && ml::validOrder(ml::room->rows[2][1].data));
    ml::missedPattern = true;
    CHECK(ml::patternClipboard(2, 1, true) && !ml::validOrder(ml::room->rows[2][1].data) && !ml::missedPattern);
    ml::soundClipboard(2, 0, false);
    ml::missedSound = true;
    ml::soundClipboard(3, 0, true);
    CHECK(!ml::shown(3) && !ml::missedSound);
    ml::soundClipboard(2, 0, false);
    ml::soundClipboard(3, 0, true);
    CHECK(ml::shown(3) == 2);
    // Given back, it is off again.
    ml::turnOff(&sent);
    CHECK(!ml::enabled() && !ml::save(bank));
    ml::tick();
    std::free(at);
    return 0;
}
