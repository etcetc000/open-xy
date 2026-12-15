// What the dev mod reads and writes in the stock 1.2.1 OS, by address. The dev mod is a tool for
// one OS release: an extension for others names no stock address (Open-XY's docs/extensions.md).
// Each address is a pointer here, so host tests point it at their own memory.
#pragma once
#include <opxy/extension.hpp>

namespace opxy { namespace extensions { namespace opxy_dev {
// The MIDI router (its pointer at 0x840706cc): 8 port records of 0x6c bytes from +4, each in use when
// its first word is not 0, with the port's id at +4 and its flags at +0x2c. The computer's USB MIDI
// port is 0xa5bd0000 (8d4d0cbc); USB host devices are 0xa5b00000, Bluetooth 0xb1ennnnn. Flag bit 3 is
// remote mode: the port's MIDI goes to the UI as keys and knobs (8d58ec48) instead of to the tracks.
// Stock's SysEx 0x70 sets and clears it (8d576f26).
const u32 midi_ports = 8, midi_port_first = 4, midi_port_bytes = 0x6c, midi_port_flags = 0x2c;
const u32 usb_port = 0xa5bd0000, remote_bit = 1u << 3;

// A track object (8d587708, tracks 0..15): its engine, or on the sends (14, 15) its effect, at +0x18, and
// the eight parameter words its pages show and turn at +0x3864 (8d5ad5bc).
const u32 track_engine = 0x18, track_values = 0x3864;
// Stock's string (28 bytes): its characters inline while the capacity is below 16, else at the address in
// the first word of text.
struct StockString { u32 allocator; char text[16]; u32 length, capacity; };
// The list stock's browser shows (screen 9, its object at 0x0801f0ec, set up by 8c0a0b90): the catalog at
// +0x10 holds the rows (a vector: begin +4, end +8) of 72 bytes, each starting with its name; the list's
// scroller at +0x98 holds the highlight at +0x10 in steps of +0x0c.
const u32 list_screen = 9, browser_catalog = 0x10, browser_step = 0xa4, browser_position = 0xa8;
const u32 row_bytes = 72;

struct Stock {
    volatile u8* const* midi;            // 0x840706cc
    const volatile u8* selected_track;   // 0x840a0534, 0..15
    const volatile u32* screen;          // 0x8400b9d0: the controller on screen (8c094178)
    const volatile u32* instrument_page; // 0x080238bc: M1..M4 as 0..3 on tracks 1..8
    const volatile u32* aux_page;        // 0x0801eae4: M1..M4 as 0..3 on the auxiliary tracks
    const volatile u8* shift;            // 0x0803be9c (8d51f184)
    // 0x08037bb6: voices playing in bits 0..4 and the limit in bits 5..9 (8d4db2e0), the developer
    // readout's "v n/m" (8d51ebfe).
    const volatile u16* voices;
    const u8* (*track)(u32 track);         // 8d587708
    u32 (*engine_valid)(u32 id);           // 8d50534e
    const char* (*engine_name)(u32 id);    // 8d505334: the engine record's name
    u32 (*effect_valid)(u32 id);           // 8d5052fc
    const char* (*effect_name)(u32 id);    // 8d5052ac
    u32 (*player_type)(u32 track);         // as stock's 8d57efb8 tests it (extension.cpp)
    const char* (*player_name)(u32 type);  // 8d5bddd8
    // Writes the name the project screen shows (8d4e19d8), at most `most` characters; returns how many.
    u32 (*project_name)(char* out, u32 most);
    const u8* browser;                     // 0x0801f0ec
    const u8* (*at)(u32 address);          // an address the OS stored, as a pointer
    void (*patch)(u32 track);              // 8d4df5f4: queues the track's patch for SysEx 0x72
    const volatile u32* project;           // 0x840a0524: the project (pattern.hpp)
    void (*select_pattern)(u32 track, u32 pattern);  // 8d585c34: the current scene's pattern for a track
};
extern Stock stock;

inline u32 load(const u8* at) { return at[0] | at[1] << 8 | at[2] << 16 | static_cast<u32>(at[3]) << 24; }
// A stock string's characters: inline below 16 bytes of capacity, else where its first word points.
inline const char* characters(const StockString& s) {
    return s.capacity >= 16 ? reinterpret_cast<const char*>(stock.at(load(reinterpret_cast<const u8*>(s.text))))
                            : s.text;
}
}}}
