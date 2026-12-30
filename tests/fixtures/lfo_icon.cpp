// Draw the Value and Random LFO pages through the real icon code, with stock's page
// renderer, artwork and lookup replaced by recorders.
#include <LfoIcon.cpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#define require(v) do { if (!(v)) { std::fprintf(stderr, "line %d\n", __LINE__); std::exit(1); } } while (0)
using namespace opxy;
using namespace opxy::platform::lfo_icon;
namespace {
// Not the identity, so a draw that ignored stock's matrix would show.
const i32 unit[9] = {1024, 1, 2, 3, 1024, 4, 5, 6, 1024};
int element_art, page_art;
Page element, page;
Node tile, filter, envelope, engine, title, dots, targets;
Node* tiles[] = {&tile, &filter, &envelope, &engine, &title};
bool has_dots;
u32 selected;
i32 module;
char events[16];
u32 count;
Context seen_tile, seen_dots;

void note(char event) { require(count < sizeof(events) - 1); events[count++] = event; events[count] = 0; }
void start() { count = 0; events[0] = 0; seen_tile = seen_dots = Context(); }
void node_draw(Node* node, const Context* context) {
    if (node == &tile) { note('T'); seen_tile = *context; }
    else { require(node == &dots); note('D'); seen_dots = *context; }
}
void node_forget(Node* node) { require(node == &tile); note('f'); }
void page_draw(Page* drawn, u32 layer) { require(drawn == &page && layer == 7); note('P'); }
void* lookup(void* where, const char* id, u32 optional) {
    require(where == &page && !std::strcmp(id, "dots") && optional == 1);
    return has_dots ? &dots : nullptr;
}
const Methods methods = {{}, node_draw, {}, node_forget};

void check_tile(i32 top) {
    require(!std::strcmp(events, "PfTfD"));
    require(seen_tile.document == &element_art && seen_dots.document == &page_art);
    require(!seen_tile.x && !seen_tile.y && seen_tile.layer == 7 && seen_dots.layer == 7);
    for (u32 i = 0; i < 9; ++i) {
        require(seen_dots.matrix[i] == unit[i]);
        require(seen_tile.matrix[i] == unit[i] + (i == 7 ? (top - 260) * 1024 : 0));
    }
}
void value(i32 strip) { start(); page.strip = strip; drawValuePage(&page, 7); }
void random_page(i32 word) { start(); module = word; drawRandomPage(&page, 7); }
}
namespace opxy { namespace platform {
Address host_stock_address(Address a) {
    switch (a) {
    case 0x8d51fe1c: return reinterpret_cast<Address>(&page_draw);
    case 0x8d520308: return reinterpret_cast<Address>(&lookup);
    case 0x0803bf34: return reinterpret_cast<Address>(unit);
    case 0x84eb4d04: return reinterpret_cast<Address>(&element);
    default: std::abort();
    }
}
namespace lfo {
u32 selected_track() { return selected; }
i32 shown_module(u32 track) { require(track == selected && track < 8); return module; }
}
}}

int main() {
    const i32 amp = 0x5d800000;
    for (Node* node : {&tile, &filter, &envelope, &engine, &title, &dots, &targets}) node->methods = &methods;
    targets.begin = tiles;
    targets.end = tiles + 5;
    has_dots = true;

    // Stock's artwork may not be there yet, on either page.
    value(-360 * 1024);
    require(!std::strcmp(events, "P"));
    page.document = &page_art;
    value(-360 * 1024);
    require(!std::strcmp(events, "P"));
    element.document = &element_art;
    value(-360 * 1024);
    require(!std::strcmp(events, "P"));
    element.targets = &targets;

    // Value: AMP rests where every module does, and follows the strip on its way there.
    value(-360 * 1024);
    check_tile(80);
    value(-300 * 1024);
    check_tile(140); // Below the last filter tile.
    value(-330 * 1024);
    check_tile(110);
    value(-240 * 1024);
    check_tile(200); // Its top 22 lines.
    for (i32 position = 0; position < 4; ++position) {
        value(-60 * 1024 * position);
        require(!std::strcmp(events, "P"));
    }
    value(-218 * 1024);
    require(!std::strcmp(events, "P")); // The first line below the screen.
    value(-218 * 1024 - 1);
    require(!std::strcmp(events, "PfTfD"));

    // Random: one place, and only with AMP.
    random_page(amp);
    check_tile(50);
    random_page(amp | 0xffff);
    check_tile(50);
    random_page(0x5d7fffff);
    require(!std::strcmp(events, "P"));
    random_page(0);
    require(!std::strcmp(events, "P"));
    selected = 8;
    random_page(amp);
    require(!std::strcmp(events, "P"));
    selected = 3;

    // A page without dots, and artwork this code does not know.
    has_dots = false;
    random_page(amp);
    require(!std::strcmp(events, "PfTf"));
    has_dots = true;
    targets.end = tiles + 4;
    random_page(amp);
    require(!std::strcmp(events, "P"));
    return 0;
}
