// Reuse the full restore/swap suite with poisoned SRAM and the real boot
// storage selection. Stock.hpp maps absolute addresses into two host arrays.
#define OPXY_MULTI_LFO_FAST 1
#define OPXY_L2_DATA 1
#define main run_lfo_cases
#include "multi_lfo.cpp"
#undef main
#include <initializer_list>
#include <cstdlib>
#include <cstring>

namespace {
alignas(32) unsigned char l1[32768], l2[24 * 1024 + 32];
}

namespace opxy { namespace platform {
Address host_stock_address(Address a) {
    if (a >= 0x11900000 && a < 0x11908000) return reinterpret_cast<Address>(l1 + (a - 0x11900000));
    if (a == l2_loader::data::kFloor) return reinterpret_cast<Address>(l2);
    std::abort();
}
}}

#ifdef OPXY_TEST_LFO_FILE
void* ml::keepBlock(u32 bytes) { return std::malloc(bytes); }
void ml::giveBlock(void* block) { std::free(block); }
#endif

// Independent arithmetic for the stock helpers: use the sign-extended top
// byte of the product and its next bit. Cover every possible 24-bit input.
static int check_routes() {
    for (u32 engine = 0; engine < 64; ++engine) {
        for (u32 filter = 0; filter <= 19; ++filter) {
            CHECK(ml::stock_lfo::lateFilter(engine, filter) ==
                  (engine == 3 || engine == 4 || filter == 18));
        }
    }
    ml::Settings s = {};
    for (u32 type : {0u, 6u}) {
        s.type = type;
        CHECK(ml::possiblePasses(s.type, s.words) == 0x1010);
    }
    for (u32 type : {1u, 2u}) {
        s.type = type;
        for (u32 w = 0; w < 0x1000000; ++w) {
            s.words[2] = static_cast<i32>((w << 8) | 0xffu);
            const u32 x = (w ^ 0x800000u) * 6u - 0x3000000u;
            const i32 r = static_cast<i32>((x >> 24) ^ 128u) - 128;
            const bool amp = (w >> 8) == 0x5d80; // volume, pitch or pan, after each voice
            const u32 base = amp || r >= 3 ? 0x10 : (x & 0x800000) ? 0x100 : 1;
            const u32 expected = 0x1000 | base | (r == 2 && !amp ? 0x10000 : 0);
            s.words[3] = s.words[7] = 0;
            CHECK(ml::possiblePasses(s.type, s.words) == expected);
            s.words[type == 2 ? 7 : 3] = 0x60000000;
            CHECK(ml::possiblePasses(s.type, s.words) == (expected | (r == 0 ? 0x100u : 0u)));
        }
    }
    s.type = 3;
    for (int a = -4; a < 4; ++a) for (int b = -4; b < 4; ++b) for (int c = -4; c < 4; ++c) {
        s.words[0] = a * 0x20000000;
        s.words[2] = b * 0x20000000;
        s.words[3] = c * 0x20000000;
        const int r = b == 3 ? c + 3 : b;
        u32 expected = 0x1000 | (r >= 3 ? 0x10 : a == 2 ? 1 : 0x100);
        if (r == 0 && c == 3) expected |= 0x100;
        if (r == 2) expected |= 0x10000;
        CHECK(ml::possiblePasses(s.type, s.words) == expected);
    }
    return 0;
}

int main() {
    CHECK(check_routes() == 0);
    std::memset(l1, 0xa5, sizeof(l1));
    std::memset(l2, 0xa5, sizeof(l2));
    CHECK(!sdk_multi_lfo_l2_base);
    alignas(4) unsigned char first[ml::state_bytes] = {};
    auto* entry = ml::find(reinterpret_cast<Address>(first), true, 0);
    CHECK(entry && entry->state == ml::fallback[entry - ml::owned].state);
    *entry = ml::Owned{};
    namespace data = l2_loader::data;
    static data::Data pool = {};
    pool.ready = 1;
#ifdef OPXY_TEST_LFO_FILE
    // Startup precedes file registration. Absent, refused and rolled-back files cost no L2.
    CHECK(!ml::enabled());
    sdkLfoReserve(&pool);
    ml::filesReady();
    CHECK(!pool.lfo_reserved && !sdk_multi_lfo_l2_base);
    sdkLfoReserve(&pool);
    CHECK(ml::turnOn(&pool, nullptr));
    ml::turnOff(&pool);
    ml::filesReady();
    CHECK(!pool.lfo_reserved && !sdk_multi_lfo_l2_base);
    // An unavailable pool or an existing effect wins. No stale offer is retried.
    for (bool busy : {false, true}) {
        pool.ready = busy ? 1 : 0;
        pool.region[0].state = busy ? data::kFile : data::kFree;
        sdkLfoReserve(&pool);
        CHECK(ml::turnOn(&pool, nullptr));
        ml::filesReady();
        pool.ready = 1;
        pool.region[0].state = data::kFree;
        ml::filesReady();
        CHECK(!pool.lfo_reserved && !sdk_multi_lfo_l2_base);
        ml::turnOff(&pool);
    }
    sdkLfoReserve(&pool);
    CHECK(!pool.lfo_reserved && !sdk_multi_lfo_l2_base);
    CHECK(ml::turnOn(&pool, nullptr));
    ml::filesReady();
    // The rest of the host suite plays both roles in the same process.
    static ml::Room gui;
    ml::room = &gui;
#else
    sdkLfoReserve(&pool);
#endif
    CHECK(pool.lfo_reserved && sdk_multi_lfo_l2_base == data::kFloor);
    CHECK(data::buffer_floor(pool) == data::kFloor + 24 * 1024);
    for (u32 n = 0; n < 16; ++n) {
        const auto& g = ml::gates[n];
        CHECK(!g.active && !g.produced && !g.consumed && !g.routes);
    }
    for (u32 n = 0; n < ml::kStates; ++n) CHECK(!ml::owned[n].key);
    for (auto b : l2) CHECK(b == 0xa5);
    CHECK(run_lfo_cases() == 0);
    auto* current = ml::find(voice(), false, 2);
    CHECK(current && current->state == reinterpret_cast<ml::Row*>(l2)[current - ml::owned].state);
    CHECK(ml::depth == 0);
    for (u32 n = 0; n < 96; ++n)
        CHECK(ml::saveWord(n % 8, n % 3, n % 58, -1000 - static_cast<i32>(n)));
    CHECK(!ml::saveWord(0, 0, 1, 99));
    for (int n = 95; n >= 0; --n) {
        ml::putBack(n % 8, n % 3);
        CHECK(ml::depth == static_cast<u32>(n) && trackWords[n % 8][n % 58] == -1000 - n);
    }
    for (u32 n = 0; n < sizeof(l1); ++n)
        if (!(n >= 0x59a8 && n < 0x5b28) && !(n >= 0x7ec0 && n < 0x7f80))
            CHECK(l1[n] == 0xa5);
    for (u32 n = sizeof(ml::fallback); n < sizeof(l2); ++n) CHECK(l2[n] == 0xa5);
    return 0;
}
