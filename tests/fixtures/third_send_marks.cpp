// Execute FX III's names and its mixer send (third_send_marks.cpp) against stock boundary
// doubles: the overlay client over the Input page, the send popup and the mixer, the Input
// page's icon, the mixer's Shift + encoder 1 and its send bars.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <third_send_marks.cpp>

namespace {
using opxy::i32;
using opxy::u32;
using opxy::platform::Address;
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
}

// The third send's own state (third_send.cpp): on send, and the saved bypass.
bool host_on_send = true, host_bypassed;
bool opxy::platform::third_send_on_send() { return host_on_send; }
bool opxy::third_send::bypassed() { return host_bypassed; }

// The core clock and stock's own mixer turn (what the third send leaves to it).
u32 host_cycles;
u32 sdk_benchmark_cycles() { return host_cycles; }
u32 host_stock_mixer_turns, host_stock_mixer_position;
void sdk_third_send_stock_mixer_turn(void*, u32 position, const i32*) {
    ++host_stock_mixer_turns;
    host_stock_mixer_position = position;
}

namespace {
unsigned char host_selected = 3, host_mask_byte;
u32 host_mixer_mode;
u32 host_selected_page = 81, host_covering_page = 81;
// Stock's nodes, at 0x91000000 (0x100 bytes each): the popup's row 0, the mixer's Aux 5
// header, the eight columns' I / II squares, and the Input page's main out icons.
unsigned char host_nodes[0x1400];
const u32 kRow0 = 0x91000000, kHeader = 0x91000100, kSquares0 = 0x91000200, kIcons = 0x91000a00;
u32 host_popup_row0 = kRow0, host_mixer_header = kHeader;
u32 host_squares[8], host_palette[8];
unsigned char* node(u32 address) { return host_nodes + (address - 0x91000000); }

// The overlay's groups.
unsigned char host_marks[4][0x100], host_columns[8][0x100];
const char* const host_mark_ids[4] = {"fx3_input", "fx3_input_off", "fx3_send", "fx3_mixer"};
void* host_find_mark(const char* id) {
    for (u32 i = 0; i < 4; ++i)
        if (!std::strcmp(id, host_mark_ids[i])) return host_marks[i];
    for (u32 k = 0; k < 8; ++k) {
        char column[16];
        std::snprintf(column, sizeof column, "fx3_mix%u", k);
        if (!std::strcmp(id, column)) return host_columns[k];
    }
    return nullptr;
}
// Stock's find by name, which the overlay's bind (find_node) and the Input page's bind both
// use: the page's groups by name, the overlay's from the overlay.
Address host_find(Address page, const char* id, u32 flags) {
    for (u32 slot = 0; slot < 2; ++slot)
        if (!std::strcmp(id, slot ? "inputs_inactive" : "inputs")) return 0x92000000 + 0x100 * slot;
    require(static_cast<u32>(page) == 0x1234 && flags == 1, "Marks found elsewhere");
    return reinterpret_cast<Address>(host_find_mark(id));
}
// The Input page's groups (found by name; the page is stock's): each lists five children,
// main out's fifth, in a child list at the group's +0x48..+0x4c.
u32 host_groups[2][4];       // the group's +0x48 and +0x4c words, at offset 0
u32 host_children[2][5];
u32 host_icons_called;
u32 host_icons_stock() { ++host_icons_called; return 7; }

i32 host_mark_matrix[9];
void* host_matrix_node;
void host_set_matrix(void* target, const i32* matrix) {
    host_matrix_node = target;
    for (u32 i = 0; i < 9; ++i) host_mark_matrix[i] = matrix[i];
}

// The project: each track's FX III send and engine; the mixer's edits and stamp.
u32 host_sends[8], host_engines[8], host_edit_tracks, host_edit_index, host_stamped, host_stamps;
u32 host_send(u32 project, u32 track, u32 index, u32) {
    require(project == 0x86bd027c && track < 8 && index == 20, "Wrong send read");
    return host_sends[track];
}
u32 host_engine(u32 track) {
    require(track < 8, "Engine of a non-instrument track");
    return host_engines[track];
}
u32 host_edit(u32 project, u32 track, u32 index, u32) {
    require(project == 0x86bd027c && track < 8, "Wrong edit");
    host_edit_tracks |= 1u << track;
    host_edit_index = index;
    return 1;
}
void host_stamp(u32 at) { host_stamped = at; ++host_stamps; }

// Stock's send bars and its raster line.
u32 host_stock_bars, host_stock_bars_track;
void host_bars(void*, i32 track) { ++host_stock_bars; host_stock_bars_track = static_cast<u32>(track); }
u32 host_lines, host_line_x0, host_line_x1, host_line_colour;
i32 host_line_top, host_line_bottom;
void host_line(u32 x, i32 top, u32 bottom, u32* colour) {
    if (!host_lines) host_line_x0 = x;
    ++host_lines;
    host_line_x1 = x; host_line_top = top; host_line_bottom = static_cast<i32>(bottom); host_line_colour = *colour;
}
}

Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x840a0534) return reinterpret_cast<Address>(&host_selected);
    if (address == 0x8400b60a) return reinterpret_cast<Address>(&host_mask_byte);
    if (address == 0x8400b97c) return reinterpret_cast<Address>(&host_mixer_mode);
    if (address == 0x84039230) return reinterpret_cast<Address>(&host_selected_page);
    if (address == 0x84039234) return reinterpret_cast<Address>(&host_covering_page);
    if (address == 0x84eb4868 + 0x28) return reinterpret_cast<Address>(&host_popup_row0);
    if (address == 0x84eb56ac + 0xa8) return reinterpret_cast<Address>(&host_mixer_header);
    if (address >= 0x84eb56ac + 0x58 && address < 0x84eb56ac + 0x58 + sizeof(host_squares))
        return reinterpret_cast<Address>(host_squares) + address - (0x84eb56ac + 0x58);
    if (address >= 0x84eb3abc && address < 0x84eb3abc + sizeof(host_palette))
        return reinterpret_cast<Address>(host_palette) + address - 0x84eb3abc;
    if (address >= 0x91000000 && address < 0x91000000 + sizeof(host_nodes))
        return reinterpret_cast<Address>(host_nodes) + address - 0x91000000;
    if (address >= 0x92000000 && address < 0x92000200) {
        const u32 slot = (address - 0x92000000) / 0x100, offset = address & 0xff;
        require(offset == 0x48 || offset == 0x4c, "Group read outside its child list");
        return reinterpret_cast<Address>(&host_groups[slot][offset == 0x48 ? 0 : 1]);
    }
    if (address >= 0x93000000 && address < 0x93000000 + sizeof(host_children))
        return reinterpret_cast<Address>(host_children) + address - 0x93000000;
    if (address == 0x8d520308) return reinterpret_cast<Address>(&host_find);
    if (address == 0x8d585370) return reinterpret_cast<Address>(&host_icons_stock);
    if (address == 0x8d58781c) return reinterpret_cast<Address>(&host_engine);
    if (address == 0x8d5ac9dc) return reinterpret_cast<Address>(&host_send);
    if (address == 0x8d5ad5bc) return reinterpret_cast<Address>(&host_edit);
    if (address == 0x8d5be3a0) return reinterpret_cast<Address>(&host_stamp);
    if (address == 0x8d5f06a6) return reinterpret_cast<Address>(&host_set_matrix);
    if (address == 0x8d545b3a) return reinterpret_cast<Address>(&host_bars);
    if (address == 0x8d545a84) return reinterpret_cast<Address>(&host_line);
    std::fprintf(stderr, "Unmapped stock address %#lx\n", static_cast<unsigned long>(address));
    std::abort();
}

namespace {
const opxy::platform::overlay::Client& client = sdk_third_send_marks;
const i32 kEvent[3] = {0, 1, 0};
unsigned char controller[0x100];
bool lit(u32 i) { return host_marks[i][0x5c] != 0; }
bool only(i32 which) {
    for (u32 i = 0; i < 4; ++i)
        if (lit(i) != (static_cast<i32>(i) == which)) return false;
    return true;
}
void frame() { client.frame(client.wanted()); }

void names() {
    client.bind(reinterpret_cast<void*>(0x1234));
    host_selected_page = 63; host_covering_page = 81;
    require(client.wanted(), "Input page name not wanted");
    frame();
    require(only(0), "Input page shows FX III, light");
    host_bypassed = true;
    frame();
    require(only(1), "Bypassed: FX III in dark grey");
    host_bypassed = false;
    host_covering_page = 12;  // a list over the page
    require(!client.wanted(), "Name over a covering list");
    frame();
    require(only(-1), "Hidden names stayed lit");
    // The send popup over an instrument's filter page: row 0, following its slide.
    host_selected_page = 3; host_covering_page = 22;
    node(kRow0)[0x5c] = 0;
    require(!client.wanted(), "Popup name with row 0 hidden (aux tracks)");
    node(kRow0)[0x5c] = 1;
    const i32 slide = -14 * 1024;
    std::memcpy(node(kRow0) + 4 + 7 * 4, &slide, 4);
    frame();
    require(only(2) && host_matrix_node == host_marks[2] && host_mark_matrix[7] == slide &&
            host_mark_matrix[0] == 1024 && host_mark_matrix[4] == 1024 && host_mark_matrix[6] == 0,
            "Popup name doesn't follow row 0");
    // The mixer: Aux 5's header while stock shows it.
    host_selected_page = 32; host_covering_page = 81;
    node(kHeader)[0x5c] = 0;
    require(!client.wanted(), "Mixer name without Aux 5's header");
    node(kHeader)[0x5c] = 1;
    frame();
    require(only(3), "Mixer shows FX III");
    // Off send, nothing.
    host_on_send = false;
    require(!client.wanted(), "A name off send");
    frame();
    require(only(-1), "Names stayed off send");
    host_on_send = true;
    node(kHeader)[0x5c] = 0;
}

void icons() {
    for (u32 slot = 0; slot < 2; ++slot) {
        for (u32 i = 0; i < 5; ++i) host_children[slot][i] = kIcons + 0x100 * (5 * slot + i);
        const u32 list = 0x93000000 + slot * 20;
        host_groups[slot][0] = list; host_groups[slot][1] = list + 20;
    }
    require(sdk_third_send_find_inputs(0x5678, "inputs", 1) == 0x92000000 &&
            sdk_third_send_find_inactive(0x5678, "inputs_inactive", 1) == 0x92000100, "Groups not passed back");
    for (u32 i = 0; i < 10; ++i) node(kIcons + 0x100 * i)[0x5c] = 1;
    require(sdk_third_send_icons() == 7 && host_icons_called == 1, "Stock's call not made");
    require(!node(kIcons + 0x100 * 4)[0x5c] && !node(kIcons + 0x100 * 9)[0x5c] && node(kIcons + 0x100 * 3)[0x5c] &&
            node(kIcons + 0x100 * 8)[0x5c], "Main out's icon not hidden on send, or another hidden");
    host_on_send = false;
    node(kIcons + 0x100 * 4)[0x5c] = 1;
    sdk_third_send_icons();
    require(node(kIcons + 0x100 * 4)[0x5c], "Main out's icon hidden off send");
    host_on_send = true;
}

void mixer() {
    host_selected_page = 32; host_covering_page = 81;
    for (u32 k = 0; k < 8; ++k) {
        host_squares[k] = kSquares0 + 0x100 * k;
        host_palette[k] = 0xff000010u + k;
    }
    host_cycles = 1000;
    // Plain encoder 1 is stock's; Shift + encoder 1 (position 4) sets the selected track's
    // FX III send, word 20, and leaves stock in its send view.
    sdk_third_send_mixer_turn(controller, 0, kEvent);
    require(host_stock_mixer_turns == 1 && host_edit_tracks == 0, "Plain encoder 1 isn't stock's");
    sdk_third_send_mixer_turn(controller, 4, kEvent);
    require(host_stock_mixer_turns == 1 && host_edit_tracks == 1u << 3 && host_edit_index == 20 &&
            host_mixer_mode == 1 && host_stamps == 1 && host_stamped == 0x0801ec70,
            "Shift + encoder 1 didn't set track 4's FX III send and leave stock in its send view");
    require(client.wanted(), "FX III's view not wanted");

    // Stock's frame: track 4's bars are FX III's, its I / II squares hidden and their pointer a
    // stand-in until the overlay's frame.
    host_sends[3] = 0x40000000u;  // half
    unsigned char* squares3 = node(kSquares0 + 0x300);
    squares3[0x5c] = 1;
    sdk_third_send_selected_bars(nullptr, 3);
    require(host_stock_bars == 0 && host_lines == 60 && host_line_x0 == 180 && host_line_x1 == 239 &&
            host_line_top == 215 - 93 && host_line_bottom == 220 && host_line_colour == host_palette[1],
            "FX III's bar not the column, from 215 - 187 * send to 220, in FX I's colour");
    require(squares3[0x5c] == 0 && host_squares[3] != kSquares0 + 0x300, "I / II squares not hidden and moved");
    client.frame(true);
    for (u32 k = 0; k < 8; ++k) require((host_columns[k][0x5c] != 0) == (k == 3), "Wrong column lit");
    require(host_squares[3] == kSquares0 + 0x300, "The overlay's frame didn't put the squares back");
    // The first two columns take the palette's seventh colour, as stock's FX I; a column's next
    // call puts its squares back first.
    host_lines = 0;
    sdk_third_send_masked_bars(nullptr, 1);
    require(host_lines == 60 && host_line_x0 == 60 && host_line_colour == host_palette[6], "Column 2's colour");
    sdk_third_send_masked_bars(nullptr, 1);
    require(host_squares[1] != kSquares0 + 0x100 && host_stock_bars == 0, "Column 2's squares");
    client.frame(true);
    require(host_squares[1] == kSquares0 + 0x100, "Column 2's squares not put back");
    // Not a column (the master's): stock's.
    sdk_third_send_selected_bars(nullptr, 8);
    require(host_stock_bars == 1 && host_stock_bars_track == 8, "A non-column's bars not stock's");
    // With something over the mixer the overlay doesn't draw, so the pointer never moves.
    host_covering_page = 12;
    sdk_third_send_selected_bars(nullptr, 3);
    require(host_stock_bars == 2 && host_squares[3] == kSquares0 + 0x300, "Bars moved the pointer under a cover");
    host_covering_page = 81;

    // Tracks edited together: each, but not a MIDI one.
    host_mask_byte = 0x05 | 0x40; host_engines[6] = 29; host_edit_tracks = 0;
    sdk_third_send_mixer_turn(controller, 4, kEvent);
    require(host_edit_tracks == 0x05, "Masked tracks, MIDI skipped");
    frame();
    require(host_columns[0][0x5c] && host_columns[2][0x5c] && host_columns[6][0x5c] && !host_columns[3][0x5c],
            "Masked columns lit");
    host_lines = 0;
    sdk_third_send_masked_bars(nullptr, 6);
    require(host_lines == 60 && host_line_top == 215, "A MIDI column's FX III bar isn't empty");
    frame();
    host_mask_byte = 0; host_engines[6] = 0;

    // Another encoder (stock's, with its I and II squares) puts FX III's away at once.
    sdk_third_send_mixer_turn(controller, 1, kEvent);
    require(!client.wanted(), "FX III's view stayed over stock's");
    sdk_third_send_mixer_turn(controller, 4, kEvent);
    require(client.wanted(), "Shift + encoder 1 again");
    // 1.5 s later it goes, though another page was up meanwhile, and stays gone when the 32-bit
    // clock comes round again.
    host_selected_page = 63;
    host_cycles = 1000 + 600000000;
    require(client.wanted(), "The Input page's name");
    host_cycles = 1000 + 100;  // after the wrap, near the old turn's time
    host_selected_page = 32;
    require(!client.wanted(), "FX III's view came back after the clock wrapped");
    frame();
    for (u32 k = 0; k < 8; ++k) require(!host_columns[k][0x5c], "A column stayed lit");
    host_lines = 0;
    const u32 stock_bars = host_stock_bars;
    sdk_third_send_selected_bars(nullptr, 3);
    require(host_stock_bars == stock_bars + 1 && host_lines == 0 && host_squares[3] == kSquares0 + 0x300,
            "Stock's bars after 1.5 s");

    // Off send, on an aux track or the mixer's other pages, Shift + encoder 1 is stock's.
    const u32 turns = host_stock_mixer_turns;
    host_on_send = false;
    sdk_third_send_mixer_turn(controller, 4, kEvent);
    require(host_stock_mixer_turns == turns + 1 && host_stock_mixer_position == 4, "Off send not stock's");
    host_on_send = true; host_selected = 9;
    sdk_third_send_mixer_turn(controller, 4, kEvent);
    require(host_stock_mixer_turns == turns + 2, "Aux track not stock's");
    host_selected = 3; controller[0x88] = 1;
    sdk_third_send_mixer_turn(controller, 4, kEvent);
    require(host_stock_mixer_turns == turns + 3, "Other mixer page not stock's");
    // The shared handler's question: the same answer, without stock's own turn.
    require(opxy::platform::third_send_mixer_turn(controller, 4, kEvent) == 0 && host_stock_mixer_turns == turns + 3,
            "The master processor's question went on to stock");
    controller[0x88] = 0;
    require(opxy::platform::third_send_mixer_turn(controller, 4, kEvent) == 1, "The master processor's question");
}
}

int main() {
    names();
    icons();
    mixer();
    return 0;
}
