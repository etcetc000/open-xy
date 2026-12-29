// The frame task receives stock's own display buffer, then adds the indicators.
#include <Stock.hpp>
#include <MultiLfo.hpp>
namespace opxy { namespace platform { namespace multi_lfo {
#include <MultiLfoDots.hpp>
}}}
using namespace opxy;
using namespace opxy::platform;
namespace ml = opxy::platform::multi_lfo;
namespace dots = ml::dots;
#define CHECK(x) do { if (!(x)) return __LINE__; } while (false)
namespace {
u32 page, screen, tab, selected, loading, project = 1, drawn, reads, active = 1, kind;
u32 buffer = 0x10000, drawing = buffer, other = 0x60000, amount = 0x40000000, volume;
ml::Settings controls[3];
u32 slots[] = {3, 0, 2};
alignas(4) dots::Pixel pixels[480 * 256];
u32 paint(u32 b) {
    if (b != buffer) __builtin_trap();
    ++drawn;
    for (auto& p : pixels) p = 0;
    return 123;
}
u32 current(u32 t) {
    if (t != selected) __builtin_trap();
    ++reads;
    return 0xa0000;
}
}
u32 live, samples[3], wave, target;
bool ml::playing() { return false; }
u32 ml::dotReading(u32, u32 slot) { return samples[slot]; }
u32 ml::holder(u32, u32 c) { return slots[c]; }
const ml::Settings& ml::displaySettings(u32, u32 c) { return controls[c]; }
Address opxy::platform::host_stock_address(Address id) {
    switch (id) {
    case 0x08037bb6: return reinterpret_cast<Address>(&live);
    case 0x080376e4 + 22 * 4: return reinterpret_cast<Address>(&wave);
    case 0x080376e4 + 23 * 4: return reinterpret_cast<Address>(&target);
    case 0x8d51e918: return reinterpret_cast<Address>(&paint);
    case 0x8d587708: return reinterpret_cast<Address>(&current);
    case 0x84053434: return reinterpret_cast<Address>(&page);
    case kScreen: return reinterpret_cast<Address>(&screen);
    case kSelectedTrack: return reinterpret_cast<Address>(&selected);
    case 0x0801eae4:
    case 0x080238bc: return reinterpret_cast<Address>(&tab);
    case 0x08035d44: return reinterpret_cast<Address>(&drawing);
    case 0x84017a60: return reinterpret_cast<Address>(&buffer);
    case 0x84017a64: return reinterpret_cast<Address>(&other);
    case 0x840a0524: return reinterpret_cast<Address>(&project);
    case 0x840a0528: return reinterpret_cast<Address>(&loading);
    case 0xa0020: return reinterpret_cast<Address>(&kind);
    case 0xa0024: return reinterpret_cast<Address>(&active);
    case 0xa3864 + 25 * 4: return reinterpret_cast<Address>(&amount);
    case 0xa3864 + 26 * 4: return reinterpret_cast<Address>(&volume);
    case 0x10000: return reinterpret_cast<Address>(pixels);
    default: __builtin_trap();
    }
}
int main() {
    ml::Settings test = {1, 0, {0, 0, 0x7fffffff}};
    CHECK(dots::intensity(test, true) == 255 && dots::intensity(test, false) == 72);
    test.type = 2;
    for (u32 i = 0, last = 0; i <= 32768; ++i) {
        test.words[1] = static_cast<i32>(0u - (i << 16));
        const u32 v = dots::intensity(test, true);
        CHECK(last <= v && v >= 72 && v <= 255);
        if (i < 32768) {
            test.words[1] = static_cast<i32>(i << 16);
            CHECK(dots::intensity(test, true) == v);
        } else CHECK(v == 255);
        last = v;
    }
    tab = 3;
    controls[0] = {1, 0, {0, 0, 0x7fffffff}};
    controls[2] = {1, 6, {0, 0}};
    for (page = 26; page <= 31; ++page) {
        screen = page == 31;
        selected = screen ? 15 : 2;
        kind = page == 30 ? 6 : page - 26;
        CHECK(ml::sdkLfoDots(buffer) == 123 && drawn == page - 25);
        const auto* c = pixels + dots::origin;
        CHECK(!c[0] && c[5] && !c[10]);
        CHECK(c[30] == dots::gray(164) && c[40]);
        CHECK(c[60] == dots::gray(72) && !c[70]);
        CHECK(c[90] == dots::gray(screen ? 72 : 255) && !c[100]);
        for (u32 i = 0; i < 480 * 256; ++i) {
            if (!pixels[i]) continue;
            const u32 x = 479 - i / 256, y = i % 256;
            CHECK(x >= 19 && x <= 41 && y >= 55 && y <= 167);
        }
    }
    CHECK(dots::pulse(-4096, 4095) == 72 && dots::pulse(4095, 4095) == 255);
    CHECK(dots::pulse(-4096, -4096) == 255 && dots::pulse(4095, -4096) == 72);
    CHECK(dots::pulse(4095, 0) == 72);
    live = 1;
    screen = 0;
    selected = 2;
    page = 27;
    kind = 1;
    wave = 0x80000000;
    target = 0x17fff;
    samples[2] = 0x7ff80000u | (4095u << 6) | 1u;
    CHECK(dots::draw(buffer));
    CHECK(pixels[dots::origin + 30] == dots::gray(164));
    CHECK(pixels[dots::origin + 60] == dots::gray(255));
    wave = 0x7fffffff;
    CHECK(dots::draw(buffer) && pixels[dots::origin + 30] == dots::gray(255));
    wave = 0x80000000;
    CHECK(dots::draw(buffer) && pixels[dots::origin + 30] == dots::gray(72));
    for (u32 i = 0; i < 120; ++i) CHECK(dots::draw(buffer));
    CHECK(pixels[dots::origin + 30] == dots::gray(164));
    // Random's destination gain may be zero throughout a short note.
    // Both the selected and background dots must still follow their own waves.
    kind = 2;
    page = 28;
    target = 0x10000;
    controls[2] = {1, 2, {0, 0x7fffffff}};
    samples[2] = 0x80000001u;
    CHECK(dots::draw(buffer));
    wave = 0x7fffffff;
    CHECK(dots::draw(buffer));
    CHECK(pixels[dots::origin + 30] == dots::gray(164) && pixels[dots::origin + 40]);
    CHECK(pixels[dots::origin + 60] == dots::gray(72));
    samples[2] = 0x7ff80001u;
    wave = 0x80000000;
    CHECK(dots::draw(buffer));
    CHECK(pixels[dots::origin + 30] == dots::gray(72));
    CHECK(pixels[dots::origin + 60] == dots::gray(255));
    CHECK(dots::liveLevel(controls[2], false, 4095, 0) == 72);
    live = 0;
    samples[2] = 0;
    screen = 1;
    selected = 15;
    active = 0;
    page = 31;
    CHECK(ml::sdkLfoDots(buffer) == 123 && !pixels[dots::origin + 30] && pixels[dots::origin + 40]);
    const u32 before = reads;
    for (page = 0; page < 100; ++page)
        if (page != 31) CHECK(!dots::draw(buffer));
    page = 31;
    tab = 2;
    CHECK(!dots::draw(buffer));
    tab = 3;
    loading = 1;
    CHECK(!dots::draw(buffer));
    loading = 0;
    screen = 4;
    CHECK(!dots::draw(buffer));
    screen = 1;
    CHECK(!dots::draw(other));
    selected = 16;
    CHECK(!dots::draw(buffer) && reads == before);
    return 0;
}
