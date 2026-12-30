// The frame task receives stock's own display buffer, then adds the indicators.
#include <Stock.hpp>
#include <MultiLfo.hpp>
#include <MultiLfoDots.cpp>
#include "multi_lfo_switch.hpp"
#include <cstring>
using namespace opxy;
using namespace opxy::platform;
namespace ml = opxy::platform::multi_lfo;
namespace dots = ml::dots;
#define CHECK(x) do { if (!(x)) return __LINE__; } while (false)
namespace {
u32 page, screen, tab, selected, loading, project = 1, drawn, reads, active = 1;
u32 buffer = 0x10000, drawing = buffer, other = 0x60000;
u32 screens[81];
const u32* screenSlots() { return screens; }
u8 barPainted;
bool paintBar;
u32 freeKernel = 128 << 10, parses, spaces, labels;
u32 clockUs, bindings;
void clockMicros(u32* out) { out[0] = clockUs; out[1] = 0; }
struct TextLeaf {
    u32 vtable;
    u8 padding[0x64];
    u8 rgba[4];
} leaf{0x840c5158, {}, {75, 75, 75, 255}};
void* findHeading(void* page, const char* id, u32 optional) {
    if (static_cast<ml::caption::Page*>(page)->svg != &buffer || std::strcmp(id, "heading") ||
        !optional || ++bindings != 1) __builtin_trap();
    return &leaf;
}
const void* parse(char* text) {
    const char* xml = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"480\" height=\"220\" "
        "viewBox=\"0 0 480 220\"><text id=\"heading\" transform=\"matrix(1 0 0 1 437 45)\" fill=\"#4B4B4B\" "
        "font-family=\"UniversNextPro-Light\" font-size=\"10px\">lfo</text></svg>";
    if (std::strcmp(text, xml)) __builtin_trap();
    *text = 0;
    ++parses;
    return &buffer;
}
void spacing(const void* doc) {
    if (doc != &buffer || ++spaces != parses) __builtin_trap();
}
void nativeLabel(ml::caption::Page* base, u32 flags) {
    if (base->svg != &buffer || flags || !spaces) __builtin_trap();
    ++labels;
}
ml::Settings controls[3];
u32 slots[] = {3, 0, 2};
alignas(4) dots::Pixel pixels[480 * 256];
u32 paint(u32 b) {
    if (b != buffer) __builtin_trap();
    ++drawn;
    barPainted = paintBar;
    for (auto& p : pixels) p = paintBar ? 0x1234 : 0;
    return 123;
}
u32 current(u32 t) {
    if (t != selected) __builtin_trap();
    ++reads;
    return 0xa0000;
}
}
bool alternate;
bool ml::drawPage(u32, const extensions::LfoCanvas& c) {
    if (!alternate) return false;
    c.fill(c.context, 478, 220, ~0u, ~0u, 255);
    c.fill(c.context, ~0u, 0, 4, 4, 255);
    c.fill(c.context, 0, 222, 4, 4, 255);
    return true;
}
u32 ml::holder(u32, u32 c) { return slots[c]; }
const ml::Settings& ml::get(u32, u32 c) { return controls[c]; }
Address opxy::platform::host_stock_address(Address id) {
    switch (id) {
    case 0x8d520308: return reinterpret_cast<Address>(&findHeading);
    case 0x8d5be3a0: return reinterpret_cast<Address>(&clockMicros);
    case 0x11800044: return reinterpret_cast<Address>(&freeKernel);
    case 0x8d5f2160: return reinterpret_cast<Address>(&parse);
    case 0x8d521028: return reinterpret_cast<Address>(&spacing);
    case 0x8d51fe1c: return reinterpret_cast<Address>(&nativeLabel);
    case 0x8d51e918: return reinterpret_cast<Address>(&paint);
    case 0x8d52077c: return reinterpret_cast<Address>(&screenSlots);
    case 0xb0014: return reinterpret_cast<Address>(&barPainted);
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
    ml::drawCaption(437,45,"bad<");
    ml::drawCaption(437,45,"excessive");
    ml::drawCaption(480,45,"lfo");
    ml::prepareCaption();
    CHECK(!parses && !labels);
    // Even a first visit on Duck uses the common resting gray. Switching
    // pages must never reparse the label or skip the first frame on a new page.
    page = 30;
    ml::drawCaption(437,45,"lfo");
    freeKernel = 64 << 10;
    ml::prepareCaption();
    CHECK(!parses && !labels);
    freeKernel *= 2;
    ml::prepareCaption();
    for (page = 26; page <= 31; ++page) {
        const u32 before = labels;
        ml::prepareCaption();
        ml::drawCaption(438,45,"lfo");
        ml::drawCaption(437,45,"lf");
        CHECK(parses == 1 && spaces == 1 && labels == before);
        ml::drawCaption(437,45,"lfo");
        ml::drawCaption(437,45,"lfo");
        CHECK(labels == before + 2);
    }
    CHECK(labels == 12 && parses == 1 && bindings == 1);
    // Time continues across wrap and between screen draws. A new press restarts the hold.
    const auto shade = [](u32 t, u32 us, bool press, u8 level) {
        clockUs += us;
        ml::captionActivity(t, press);
        ml::drawCaption(437,45,"lfo");
        return leaf.rgba[0] == level && leaf.rgba[1] == level &&
               leaf.rgba[2] == level && leaf.rgba[3] == 255;
    };
    clockUs = ~0u - 300000;
    CHECK(shade(0, 0, false, 75) && shade(0, 0, true, 205));
    CHECK(shade(0, 1000000, false, 205) && shade(0, 250000, false, 140));
    CHECK(shade(0, 0, true, 205) && shade(0, 1250000, false, 140));
    CHECK(shade(0, 250000, false, 75) && shade(0, 0, true, 205));
    CHECK(shade(8, 0, false, 75) && shade(8, 0, true, 205));
    CHECK(shade(ml::tracks, 0, false, 75));
    CHECK(parses == 1 && bindings == 1 && spaces == 1);
    // Exercise the menu clear and the two extreme, reversed single-pixel writes.
    for (auto& p : pixels) p = 0x5aa5;
    for (u32 pass = 0; pass < 2; ++pass) {
        const u8 ink = pass ? 0 : 205;
        dots::fill(pixels, 0, 0, pass ? 480 : ~0u, pass ? 222 : ~0u, ink);
        dots::fill(pixels, 0, 0, 1, 1, 75);
        dots::fill(pixels, 479, 221, 1, 1, 150);
        dots::fill(pixels, 480, 0, 1, 1, 255);
        dots::fill(pixels, 0, 222, 1, 1, 255);
        for (u32 i = 0; i < 480 * 256; ++i) {
            const auto expected = i == 479 * 256 ? dots::gray(75) : i == 221 ? dots::gray(150)
                                : i % 256 >= 222 ? 0x5aa5 : dots::gray(ink);
            CHECK(pixels[i] == expected);
        }
    }
    tab = 3;
    // All instrument pages and Aux, each selection and every enable mask.
    // Missing bindings for waveform, Amount and playback state are deliberate.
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
                    CHECK(center[0] == ((mask & (1u << i)) ? 0xffff : 0));
                    CHECK(center[5] && bool(center[10]) == (front == i));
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
    // A tap can leave Bar on top for several paints after M4 regains
    // ownership. Stock sets and clears the flag during the wrapped paint.
    screens[73] = 0xb0000;
    const u32 durations[] = {1, 9};
    alternate = true;
    for (page = 26; page <= 31; ++page) {
        screen = page == 31;
        selected = screen ? 15 : 2;
        for (u32 duration : durations) {
            const u32 start = reads;
            paintBar = true;
            for (u32 i = 0; i < duration; ++i) {
                CHECK(ml::sdkLfoDots(buffer) == 123);
                CHECK(reads == start);
                for (auto pixel : pixels) CHECK(pixel == 0x1234);
            }
            paintBar = false;
            CHECK(ml::sdkLfoDots(buffer) == 123);
            CHECK(reads == start + 1 && pixels[220]);
        }
    }
    page = 31;
    CHECK(ml::sdkLfoDots(buffer) == 123);
    for (u32 i = 0; i < 480 * 256; ++i) {
        CHECK(bool(pixels[i]) == (i / 256 < 2 && i % 256 >= 220 && i % 256 < 222));
    }
    alternate = false;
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
