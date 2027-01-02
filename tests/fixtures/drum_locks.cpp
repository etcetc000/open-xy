// Per-hit locks at note start (DrumLocks.cpp): the two hooks inside a host
// model of stock 1.2.1's note start. Note start calls the pad payload builder
// 8d5ad660 (hooked at 8d595b50), which fills the eight payload words from the
// played pad's record as stock does for Drumline (8d5ad6ec..8d5ad74a) and
// publishes them through 8d5ad194 (hooked at 8d5ad776), after the track's
// changed live words (8d5acb9c). The step's locks are the handles' (the real
// pool, LockPool.hpp, behind a double of LockHandles.cpp's calls): the step hook
// notes a step's handle for its note, which note start takes once.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Stock.hpp"
#include "DrumLocks.hpp"
#include "DrumLockStore.hpp"
#include "LockPool.hpp"
#include "Drumline.hpp"
// Built without a drumline_page extension: the generated startup's accessor answers null.
const void* sdk_drumline_get() { return nullptr; }
#include "SynthControls.hpp"
// The runtime's synth Shift row (SynthControls.cpp): no synth here.
bool sdk_synth_shift_engine(opxy::u32) { return false; }
bool sdk_synth_shift_present() { return false; }
void sdk_synth_shift_play(opxy::u32, opxy::u32, opxy::u32, const opxy::i32*) {}
// The generated startup's answer for the loader's slots: the one engine whose machine is not active.
static opxy::u32 waiting = 0;
extern "C" int sdk_engine_waiting(opxy::u32) __asm__("sdk_engine_waiting");
int sdk_engine_waiting(opxy::u32 engine) { return engine == waiting; }

extern "C" {
opxy::u32 sdk_drum_lock_note(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)
    __asm__("sdk_drum_lock_note");
opxy::u32 sdk_drum_lock_publish(opxy::u32, opxy::u32, opxy::u32, opxy::i32*) __asm__("sdk_drum_lock_publish");
}

namespace {
using namespace opxy;
using namespace opxy::platform;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

const u32 kProject = 0x86bd027c, kLive = kProject + 0x4080;
const u32 kTrack = 2;
i32 live[8 * 58];
// The track's 24 pad entries, 0x80 bytes each, the record first (8d58926c finds
// slot k at the track object + 0x394c + k * 0x80).
i32 records[24][32];
// The track's engine as 8d58781c answers it: the last note's.
u32 engine_now = 41;
u32 engine_of(u32 track) { CHECK(track == kTrack); return engine_now; }
Address object_of(u32 track) { CHECK(track == kTrack); return reinterpret_cast<Address>(records) - 0x394c; }
i32 payload[8], published[8];
u32 publications, published_track, built, flushes, flushed_at;

int ready() { return 1; }
// Key 53's default is model 1, every control 30 + its slot.
void defaults(u32 key, u8* model, u8* controls) {
    *model = static_cast<u8>((key - 53) % 3);
    for (u32 i = 0; i < 8; ++i) controls[i] = static_cast<u8>(30 + i);
}
const char* label(u32, u32) { return "control"; }
const char* name(u32) { return "model"; }
u32 count(u32) { return 8; }

void* region(u32 track, u32 key, u32* scratch, u32 nearest) {
    CHECK(track == kTrack && key >= 53 && key < 77 && !nearest);
    *scratch = key - 53;
    return records[key - 53];
}
u32 canonical(u32, u32 key) { return key; }
// 8d5ad604: whole dB to Q27 gain, 0 dB unity.
i32 gain(i32 db) { return static_cast<i32>(std::pow(10.0, db / 20.0) / 16.0 * 2147483648.0); }
void flush(u32 project, u32 track) {
    CHECK(project == kProject && track == kTrack);
    ++flushes;
    flushed_at = publications;
}
u32 publish(u32 project, u32 track, u32, i32* words) {
    CHECK(project == kProject && words == payload);
    std::memcpy(published, words, sizeof(published));
    published_track = track;
    return ++publications;
}
// 8d5ad660 for a Drumline pad (the kit's alias), as stock fills 0x86bd025c.
u32 builder(u32 project, u32 track, u32 key, u32 engine, u32, u32, u32) {
    CHECK(project == kProject && engine >= 34);
    u32 scratch;
    const i32* record = static_cast<const i32*>(region(track, key, &scratch, 0));
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(record);
    const u32 type = bytes[24] & 15, group = bytes[24] >> 4;
    payload[0] = static_cast<i32>((6 * type + group) * 0x01f07c1fu + 0x00f83e0fu);
    for (u32 i = 1; i < 5; ++i) payload[i] = record[i];
    payload[5] = static_cast<signed char>(bytes[0x1e]) * 0x00a3d70a + 0x40000000;
    payload[6] = record[5] > 0 ? record[5] : 0;
    payload[7] = gain(static_cast<signed char>(bytes[0x1d]));
    ++built;
    return sdk_drum_lock_publish(project, track, 0, payload);   // its call at 8d5ad776
}
// The handles' double: one pool, and the handle the step hook noted by track.
step_locks::Pool pool;
u32 noted[8];
bool fresh[8];
u32 takes;
const u32 kHandle = 7;
// The sequencer's step note: its step's handle noted for its note start, which
// then runs; a live note runs with none noted.
void note(u32 engine, u32 key, bool sequenced = true) {
    if (sequenced) noted[kTrack] = kHandle, fresh[kTrack] = true;
    engine_now = engine;
    sdk_drum_lock_note(kProject, kTrack, key, engine, 0, 0, 0);
}
// A step's locks for `key` (or every key the step plays): PAN, LEVEL, the pad
// controls, FX I and FX II, each 0 for none.
void lock(i32 level, i32 filter, i32 srr, i32 fx1 = 0, i32 fx2 = 0, i32 pan = 0, u32 key = step_locks::kStepWide) {
    const i32 values[kHitFields] = {pan, level, filter, srr, fx1, fx2};
    for (u32 f = 0; f < kHitFields; ++f) {
        if (values[f]) CHECK(pool.set(kHandle, key, f, values[f]));
        else pool.erase(kHandle, key, f);
    }
}
void unlock() { pool.free(kHandle); }
unsigned char* bytes(u32 key) { return reinterpret_cast<unsigned char*>(records[key - 53]); }
}

extern "C" {
// Engine 41: padMix with FILTER (5 bits, signed) and SRR (4); 40: padMix
// without pad controls; 34: a kit without padMix.
static const u8 pad_bits[] = {5, 4};
static const char* const pad_labels[] = {"FILTER", "SRR"};
static const DrumMachine sdk_drum_machines_rows[] = {
    {reinterpret_cast<const char*>(34), ready, 3, defaults, label, name, count},
    {reinterpret_cast<const char*>(40), ready, 3, defaults, label, name, count, 0, nullptr, nullptr, 1},
    {reinterpret_cast<const char*>(41), ready, 3, defaults, label, name, count, 0, nullptr, nullptr, 1,
     2, pad_bits, 1, pad_labels, nullptr}
};
const DrumMachine* sdk_drum_machines = sdk_drum_machines_rows;
u32 sdk_drum_machine_count = 3;
u8 sdk_drum_possible[256] = {};
u8* sdk_mod_marks = nullptr;
u32 sdk_mod_mark_count = 0;
}

u32 opxy::platform::step_locks::take_step(u32 track) {
    ++takes;
    if (track >= 8 || !fresh[track]) return 0;
    fresh[track] = false;
    return noted[track];
}
u32 opxy::platform::step_locks::handle_fields(u32 handle, u32 key, i32* values) { return pool.fields(handle, key, values); }

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8d5ad660: return reinterpret_cast<Address>(&builder);
    case 0x8d5ad194: return reinterpret_cast<Address>(&publish);
    case 0x8d5acb9c: return reinterpret_cast<Address>(&flush);
    case 0x8d5ad604: return reinterpret_cast<Address>(&gain);
    case 0x8d58926c: return reinterpret_cast<Address>(&region);
    case 0x8d589210: return reinterpret_cast<Address>(&canonical);
    case 0x8d58781c: return reinterpret_cast<Address>(&engine_of);
    case 0x8d587708: return reinterpret_cast<Address>(&object_of);
    default:
        if (address >= kLive && address < kLive + sizeof(live)) return reinterpret_cast<Address>(live) + (address - kLive);
        if (address >= reinterpret_cast<Address>(records) && address < reinterpret_cast<Address>(records) + sizeof(records))
            return address;
        std::abort();
    }
}

int main() {
    // A pattern's locks are kept for a padMix kit, and for a loadable machine that is not active.
    CHECK(step_locks::pattern_client(41) && !step_locks::pattern_client(77));
    waiting = 77;
    CHECK(step_locks::pattern_client(77) && !step_locks::pattern_client(78));
    waiting = 0;
    pool.clear();
    // Key 53: set up (type 7, choke group mute1, the set-up value in its pad
    // word's low half), pan 70, level -6 dB, FILTER -3, SRR 9, FX I code 5, FX II 6.
    const u8 stored[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(drum_pack(2, stored, records[0] + 1));
    bytes(53)[24] = drum_mark(0x20);
    bytes(53)[0x1e] = 70;
    bytes(53)[0x1d] = static_cast<unsigned char>(-6);
    records[0][5] = static_cast<i32>(((32u - 3u) << 16) | (9u << 21) | (5u << 25) | (6u << 28) | kDrumPadReady);
    // Key 54: unmarked, a stock Drumline pad (type 3, group 4) with stock's own
    // values in its words and its pad word.
    for (u32 i = 1; i < 5; ++i) records[1][i] = 0x0abc0000 * static_cast<i32>(i);
    bytes(54)[24] = 0x43;
    bytes(54)[0x1e] = static_cast<unsigned char>(-20);
    records[1][5] = 0x7a5a1234;

    // No lock: the payload is stock's. The track's changed live words go out
    // first (8d5acb9c), ahead of the note's payload.
    note(41, 53);
    i32 base[8];
    std::memcpy(base, published, sizeof(base));
    CHECK(publications == 1 && built == 1 && published_track == kTrack && drum_marked_q31(base[0]));
    CHECK(base[5] == drum_pan_word(70) && base[7] == gain(-6));
    // Its sends ride in word 0's low bits (drum_send_carry): its old codes, exactly,
    // and stock's model bin above them.
    const u32 old56 = drum_send_pair(drum_send_index_of_code(5), drum_send_index_of_code(6));
    const i32 stock_word0 = static_cast<i32>((6 * 7 + 2) * 0x01f07c1fu + 0x00f83e0fu);
    CHECK(drum_send_codes(base) == old56 && (base[0] >> 16) == (stock_word0 >> 16));
    CHECK(flushes == 1 && flushed_at == 0);

    // A step's locks: each into its word, clamped to the field. PAN is an
    // offset in the pool like the rest, folded into word 5.
    lock(-10, 31, -15, 0, 0, 50);
    note(41, 53);
    CHECK(published[5] == drum_pan_word(100));                         // 70 + 50, at the right end
    CHECK(published[7] == gain(-16));                                  // -6 - 10
    CHECK(drum_field_get(published[6], 16, 5, true) == 15);            // -3 + 31, at the top
    CHECK(drum_field_get(published[6], 21, 4, false) == 0);            // 9 - 15, at the bottom
    CHECK((published[6] & ~static_cast<i32>(0x1ffu << 16)) == (base[6] & ~static_cast<i32>(0x1ffu << 16)));  // sends, the mark
    CHECK(!std::memcmp(published, base, 5 * sizeof(i32)));            // the model and its controls
    lock(10, -5, 3, 0, 0, -50);
    note(41, 53);
    CHECK(published[5] == drum_pan_word(20) && published[7] == gain(0));   // a cut never becomes a boost
    CHECK(drum_field_get(published[6], 16, 5, true) == -8 && drum_field_get(published[6], 21, 4, false) == 12);
    lock(-30, 0, 0);
    note(41, 53);
    CHECK(published[7] == gain(-30) && published[6] == base[6] && published[5] == base[5]);
    // A stored boost plays at 0 dB: an offset cuts from there.
    bytes(53)[0x1d] = 12;
    lock(-3, 0, 0);
    note(41, 53);
    CHECK(published[7] == gain(-3) && published[5] == base[5]);
    bytes(53)[0x1d] = static_cast<unsigned char>(-6);

    // Per-hit sends: an override of the key's send in word 0, in SDK 1.10's form
    // (1 + an old code: 1 TRK, 2..8) or SDK 1.15's (kDrumSendLockBase + an index);
    // the other send, word 6 and the pad controls stay the key's.
    lock(0, 0, 0, 1, 0);
    note(41, 53);
    CHECK(drum_send_codes(published) == drum_send_pair(0, drum_send_index_of_code(6)) && published[6] == base[6]);
    lock(0, 0, 0, 8, 2);
    note(41, 53);
    CHECK(drum_send_codes(published) == drum_send_pair(drum_send_index_of_code(7), drum_send_index_of_code(1)));
    CHECK(published[7] == base[7] && published[6] == base[6]);
    lock(0, 0, 0, drum_send_lock_of(drum_send_index_of_amount(37)), drum_send_lock_of(0));
    note(41, 53);
    CHECK(drum_send_codes(published) == drum_send_pair(drum_send_index_of_amount(37), 0));
    CHECK((published[0] >> 16) == (base[0] >> 16) && published[6] == base[6]);
    // A key's own amount: its byte (FX I +0x19, FX II +0x1b) with its code the
    // amount's nearest step. A byte the code doesn't match is stale: the code wins.
    unlock();
    bytes(53)[0x19] = static_cast<unsigned char>(drum_send_index_of_amount(37));
    bytes(53)[0x1b] = static_cast<unsigned char>(drum_send_index_of_amount(99));
    note(41, 53);
    CHECK(drum_send_codes(published) == old56);
    records[0][5] = drum_send_store(drum_send_store(records[0][5], 0, drum_send_shadow(37)), 1, drum_send_shadow(99));
    CHECK(drum_send_shadow(37) == 3 && drum_send_shadow(99) == 7);
    note(41, 53);
    CHECK(drum_send_codes(published) == drum_send_pair(drum_send_index_of_amount(37), drum_send_index_of_amount(99)));
    lock(0, 0, 0, 0, 1);
    note(41, 53);
    CHECK(drum_send_codes(published) == drum_send_pair(drum_send_index_of_amount(37), 0));
    unlock();
    bytes(53)[0x19] = bytes(53)[0x1b] = 0;
    records[0][5] = static_cast<i32>(((32u - 3u) << 16) | (9u << 21) | (5u << 25) | (6u << 28) | kDrumPadReady);
    note(41, 53);
    CHECK(!std::memcmp(published, base, sizeof(base)));

    // A step-wide lock: every key the step plays gets it on its own pad.
    lock(-2, 0, 0);
    note(41, 53);
    CHECK(published[7] == gain(-8));
    note(41, 54);
    CHECK(published[7] == gain(-2));
    // Per key: key 53's own locks win field by field; key 54 keeps the step's.
    lock(-12, 0, 0, 0, 0, 10, 53);
    note(41, 53);
    CHECK(published[7] == gain(-18) && published[5] == drum_pan_word(80));
    note(41, 54);
    CHECK(published[7] == gain(-2) && published[5] == drum_pan_word(-20));
    unlock();

    // An unmarked pad: a level, pad-control or send lock gives the payload a
    // set-up key's form: the key's defaults packed, stock's choke group kept,
    // the pad word the set-up value with every field neutral and 0 dB, before
    // the lock. It plays as before, plus the lock. A PAN lock needs none.
    unlock();
    lock(0, 0, 0, 0, 0, 10);
    note(41, 54);
    CHECK(!drum_marked_q31(published[0]) && published[1] == records[1][1] && published[6] == 0x7a5a1234);
    CHECK(published[5] == drum_pan_word(-10));
    unlock();
    lock(-2, 0, 0);
    note(41, 54);
    CHECK(drum_marked_q31(published[0]) && published[6] == static_cast<i32>(kDrumPadReady) && published[7] == gain(-2));
    unlock();
    lock(0, -4, 2, 0, 3);
    note(41, 54);
    CHECK(drum_marked_q31(published[0]) && (published[0] & ~0x7f7f) == (drum_marked_word(0x43) & ~0x7f7f));
    u8 model = 99, controls[8];
    CHECK(drum_unpack(published + 1, &model, controls) && model == 1);
    for (u32 i = 0; i < 8; ++i) CHECK(controls[i] == 30 + i);
    CHECK(drum_field_get(published[6], 16, 5, true) == -4 && drum_field_get(published[6], 21, 4, false) == 2);
    CHECK(drum_send_codes(published) == drum_send_pair(0, drum_send_index_of_code(2)) && drum_pad_ready(published[6]) &&
          published[7] == gain(0));
    CHECK(records[1][1] == 0x0abc0000 && bytes(54)[24] == 0x43);       // the record itself is untouched
    // A key an SDK 1.9 kit marked but never set up (key 55): stock's default
    // kit's level and pad word play as 0 dB and neutral; its locks start there,
    // its stored words stay.
    const u8 old_controls[8] = {9, 9, 9, 9, 9, 9, 9, 9};
    CHECK(drum_pack(3, old_controls, records[2] + 1));
    bytes(55)[24] = drum_mark(0x10);
    bytes(55)[0x1d] = static_cast<unsigned char>(-5);
    records[2][5] = 0x26660000;
    unlock();
    lock(-4, 3, 0, 0, 2);
    note(41, 55);
    CHECK(!std::memcmp(published + 1, records[2] + 1, 4 * sizeof(i32)) && published[7] == gain(-4));
    CHECK(drum_field_get(published[6], 16, 5, true) == 3 && drum_field_get(published[6], 21, 4, false) == 0);
    CHECK(drum_send_codes(published) == drum_send_pair(0, drum_send_index_of_code(1)) && drum_pad_ready(published[6]));

    // A note played live takes no step: the key's own values.
    unlock();
    lock(-10, 5, 5, 0, 0, 30);
    note(41, 53, false);
    CHECK(!std::memcmp(published, base, sizeof(base)));
    // The step's handle is taken once: a second note start without a step
    // note before it plays none.
    note(41, 53);
    CHECK(published[7] == gain(-16));
    sdk_drum_lock_note(kProject, kTrack, 53, 41, 0, 0, 0);
    CHECK(!std::memcmp(published, base, sizeof(base)));
    // Values outside what the kit locks count as none (a pool from elsewhere).
    unlock();
    CHECK(pool.set(kHandle, step_locks::kStepWide, kHitLevel, -31) && pool.set(kHandle, step_locks::kStepWide, kHitSend1, 9));
    note(41, 53);
    CHECK(!std::memcmp(published, base, sizeof(base)));
    unlock();
    // A padMix kit without pad controls: their locks offset nothing.
    lock(0, 31, 15);
    note(40, 53);
    CHECK(!std::memcmp(published, base, sizeof(base)));
    // A kit without padMix: stock's payload, no flush of ours, nothing taken.
    const u32 flushed = flushes, taken = takes;
    lock(-10, 3, 3, 5, 5);
    note(34, 53);
    CHECK(!std::memcmp(published + 1, base + 1, 7 * sizeof(i32)) && published[0] == stock_word0 &&
          flushes == flushed && takes == taken);
    // Every other caller of the builder (the per-key editor, its previews)
    // publishes the key's own values.
    unlock();
    engine_now = 41;
    lock(-5, 3, 3, 4);
    std::memcpy(payload, base, sizeof(payload));
    payload[0] = stock_word0;   // as the builder fills it: the hook carries the key's sends
    sdk_drum_lock_publish(kProject, kTrack, 0, payload);
    CHECK(!std::memcmp(published, base, sizeof(base)));
    // And a note's locks end with its own publication.
    note(41, 53);
    CHECK(published[7] == gain(-11));
    std::memcpy(payload, base, sizeof(payload));
    sdk_drum_lock_publish(kProject, kTrack, 0, payload);
    CHECK(!std::memcmp(published, base, sizeof(base)));
    std::puts("note start locks ok");
    return 0;
}
