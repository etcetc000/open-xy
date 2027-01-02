// The frame task receives stock's own display buffer, then adds the indicators.
#include <Stock.hpp>
#include <MultiLfo.hpp>
#include <MultiLfoDots.cpp>
#include "multi_lfo_switch.hpp"
using namespace opxy;
using namespace opxy::platform;
namespace ml = opxy::platform::multi_lfo;
namespace dots = ml::dots;
#define CHECK(x) do { if (!(x)) return __LINE__; } while (false)
namespace {
u32 page, screen, tab, selected, loading, project = 1, drawn, reads, active = 1;
u32 buffer = 0x10000, drawing = buffer, other = 0x60000;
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
u32 ml::holder(u32, u32 c) { return slots[c]; }
const ml::Settings& ml::get(u32, u32 c) { return controls[c]; }
Address opxy::platform::host_stock_address(Address id) {
    switch (id) {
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
    case 0xa0024: return reinterpret_cast<Address>(&active);
    case 0x10000: return reinterpret_cast<Address>(pixels);
    default: __builtin_trap();
    }
}
int main() {
    tab = 3;
    // All instrument pages and Aux, each selection and every enable mask.
    // Missing bindings for waveform, Amount and playback state are deliberate.
    constexpr dots::Pixel kOffWhite = 0xce79; // Stock #CDCDCD in RGB565.
    const u32 kinds[] = {0, 1, 2, 3, 6, 0};
    for (page = 26; page <= 31; ++page) {
        screen = page == 31;
        selected = screen ? 15 : 2;
        for (u32 front = 0; front < 4; ++front) {
            for (u32 mask = 0; mask < 16; ++mask) {
                active = (mask >> front) & 1;
                for (u32 c = 0; c < 3; ++c) {
                    slots[c] = (front + 3 - c) % 4;
                    controls[c] = {(mask >> slots[c]) & 1, kinds[page - 26], {}};
                    controls[c].words[1] = c ? -0x40000000 : 0;
                }
                CHECK(ml::sdkLfoDots(buffer) == 123);
                for (u32 i = 0; i < 4; ++i) {
                    const auto* center = pixels + dots::kOrigin + 30 * i;
                    const bool on = mask & (1u << i);
                    CHECK(center[0] == (on ? kOffWhite : 0));
                    CHECK(center[5] == (on ? kOffWhite : dots::gray(150)));
                    CHECK(center[6] == dots::gray(on ? 102 : 74)); // Rim at 127/256 coverage.
                    CHECK(center[10] == (front == i ? kOffWhite : 0));
                }
            }
        }
        for (u32 i = 0; i < 480 * 256; ++i) {
            if (!pixels[i]) continue;
            const u32 x = 479 - i / 256, y = i % 256;
            CHECK(x >= 19 && x <= 41 && y >= 55 && y <= 167);
        }
    }
    CHECK(drawn == 6 * 4 * 16);
    slots[1] = slots[0];
    CHECK(ml::sdkLfoDots(buffer) == 123);
    for (auto pixel : pixels) CHECK(!pixel);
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
