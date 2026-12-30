// Exercise selection -> stored Q31 value -> audio destination with the real
// routing code. Boundary doubles fail if the audio path asks a GUI getter.
#include "Lfo.hpp"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#define require(v) do { if (!(v)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)
using namespace opxy;
using namespace opxy::platform;
static int ownership = 1;
static int ready() { return ownership; }
static const LfoMachine sdk_lfo_machines_rows[] = {
    {reinterpret_cast<const char*>(40), ready, 4, {0, 1, 2, 3}},
    {reinterpret_cast<const char*>(41), ready, 5, {0, 1, 2, 3, 3}}, // Braids shares white.
    {reinterpret_cast<const char*>(42), ready, 6, {0, 1, 2, 3, 2, 2}},
    {reinterpret_cast<const char*>(43), ready, 7, {0, 1, 2, 3, 1, 0, 2}},
    {reinterpret_cast<const char*>(44), ready, 8, {0, 1, 2, 3, 0, 1, 2, 3}},
};
const LfoMachine* sdk_lfo_machines = sdk_lfo_machines_rows;
u32 sdk_lfo_machine_count = 5;
static u32 engine, kind, group, routed, gui_reads, delegated, expected_track;
static i32 amount;
static i32 icon_target;
static u32 named_group, named_slot, named_flag, shown_widget;
static bool audio;
static i32 stored, published;
static u32 value_reads, publications;
static u32 telemetry_slot, telemetry_writes;
static i32 shown;
namespace opxy { namespace platform { namespace lfo {
u32 gui_engine(u32 track) { require(!audio && track == expected_track); ++gui_reads; return engine; }
u32 audio_engine(u32 track) { require(audio && track == expected_track); return engine; }
u32 type(u32 track) { require(!audio && track == expected_track); return kind; }
u32 group_value(u32 track) { require(!audio && track == expected_track); return group; }
i32 shown_module(u32 track) { require(!audio && track == expected_track); return shown; }
u32 selected_track() { require(!audio); return expected_track; }
u32 animate(u32 controller, u32 position, i32 target, u32 duration) {
    require(!audio && controller == 101 && position == 102 && duration == 153);
    icon_target = target;
    return 103;
}
const char* name(u32 group, u32 slot, u32 flag) {
    require(!audio);
    named_group = group; named_slot = slot; named_flag = flag;
    return "slot name";
}
void show(u32 widget) { require(!audio); shown_widget = widget; }
i32 step(u32, u32, i32 value, const i32*) { ++delegated; return value; }
i32 value(u32 project, u32 track, u32 index) {
    require(!audio && project == 123 && track == expected_track &&
            (index == 26 || index == (kind == 2 ? 31u : 27u)));
    ++value_reads;
    return stored;
}
u32 publish(u32 project, u32 track, u32, i32 value) {
    require(!audio && project == 123 && track == expected_track);
    ++publications; published = value;
    return 456;
}
void modulation_slot(u32 index) {
    require(audio);
    telemetry_slot = index;
    ++telemetry_writes;
}
void modulate(u32 project, u32 track, u32 index, i32 value) {
    require(audio && project == 123 && track == expected_track);
    routed = index; amount = value;
}
}}}
static void route(u32 track, i32 value, u32 expected) {
    audio = true;
    const u32 before = gui_reads;
    const u32 writes = telemetry_writes;
    const u32 stock_slot = static_cast<u32>(value) >> 29;
    telemetry_slot = stock_slot; // the stock store immediately before the hook
    sdk_lfo_modulate(123, track, static_cast<u32>(value) >> 29, -1234, static_cast<u32>(value) >> 8);
    require(routed == expected && amount == -1234 && gui_reads == before);
    require(telemetry_slot == expected);
    const bool owned = track < 8 && engine >= 41 && engine <= 44 && ownership == 1;
    require(telemetry_writes == writes + (owned ? 1 : 0));
    // Stock packs the slot into the high word, and the GUI matches it against
    // raw parameter slots before the engine page maps them to shown encoders.
    const u32 packed = (telemetry_slot << 16) | 0x1234;
    for (u32 slot = 0; slot < 8; ++slot)
        require((slot == (packed >> 16)) == (slot == expected));
    audio = false;
}
// AMP on Value and Random: one entry after the module's six, with volume, pitch and pan.
static void check_amp() {
    constexpr i32 amp = 0x5d800000, volume = 0x10000000, pitch = 0x30000000, pan = 0x50000000;
    const i32 up[] = {0, 1, 0}, down[] = {0, -1, 0}, still[] = {0, 0, 0}, fast_down[] = {0, -1, 1};
    const i32 fast_up[] = {0, 1, 1}, huge[] = {0, 0x7fffffff, 1}, negative[] = {0, (-2147483647 - 1), 1};
    const auto centre = [](i32 at, i32 count) { return 0x7fffffff / count * at + 0x7fffffff / count / 2; };
    ownership = 1;
    for (u32 track = 0; track < 8; ++track) for (u32 id : {2u, 44u}) for (u32 lfo_type : {1u, 2u}) {
        expected_track = track; engine = id; kind = lfo_type;
        const u32 target = kind == 2 ? 31 : 27;
        // Turns: stock keeps all its twelve positions. AMP is one detent past the last.
        shown = 0; group = 0;
        for (i32 at = 0; at < 12; ++at) for (const i32* event : {up, down, still, fast_up, fast_down}) {
            const i32 value = centre(at, 12);
            const bool past = at + event[1] * (event[2] ? 2 : 1) >= 12;
            const u32 calls = delegated;
            require(sdk_lfo_step(track, 26, value, event) == (past ? amp : value));
            require(delegated == calls + (past ? 0 : 1));
        }
        const u32 calls = delegated;
        require(sdk_lfo_step(track, 26, 0, huge) == amp);
        require(sdk_lfo_step(track, 26, amp, up) == amp && sdk_lfo_step(track, 26, amp, still) == amp);
        require(sdk_lfo_step(track, 26, amp | 0xffff, down) == centre(11, 12));
        require(sdk_lfo_step(track, 26, amp, fast_down) == centre(10, 12));
        require(sdk_lfo_step(track, 26, amp, negative) == centre(0, 12));
        require(delegated == calls);
        sdk_lfo_step(track, 26, amp, nullptr);
        require(delegated == calls + 1);
        // Clicks: the caller has already chosen stock's next entry.
        for (i32 at = 0; at < 6; ++at) {
            const i32 next = centre((at + 1) % 6, 6);
            stored = centre(at, 6);
            require(sdk_lfo_cycle(123, track, 26, next) == 456 && published == (at == 5 ? amp : next));
        }
        stored = amp;
        sdk_lfo_cycle(123, track, 26, centre(5, 6));
        require(published == centre(0, 6));
        // Destination: volume, pitch and pan only, also from a slot another module left.
        // A turn follows the module shown, so a held step's lock counts; a click the live one.
        shown = amp;
        for (i32 value : {0, volume, 0x30000000, 0x3fffffff, 0x40000000, pan, 0x70000000, 0x7fffffff}) {
            const int at = value < 0x20000000 ? 0 : value < 0x40000000 ? 1 : 2;
            const i32 words[] = {volume, pitch, pan};
            const u32 before = delegated;
            require(sdk_lfo_step(track, target, value, up) == words[at < 2 ? at + 1 : 2]);
            require(sdk_lfo_step(track, target, value, huge) == pan);
            require(sdk_lfo_step(track, target, value, fast_up) == pan);
            require(sdk_lfo_step(track, target, value, down) == words[at > 0 ? at - 1 : 0]);
            require(sdk_lfo_step(track, target, value, fast_down) == volume);
            require(sdk_lfo_step(track, target, value, negative) == volume);
            require(sdk_lfo_step(track, target, value, still) == words[at]);
            require(delegated == before);
            stored = value; group = amp;
            sdk_lfo_cycle(123, track, target, 123);
            require(published == words[(at + 1) % 3]);
            group = centre(2, 6);
            sdk_lfo_cycle(123, track, target, 123);
            require(published == 123);
        }
        // Only the LFO's own destination word, and only while AMP is on.
        const u32 before = delegated;
        sdk_lfo_step(track, target == 27 ? 31 : 27, volume, up);
        sdk_lfo_step(track, 28, volume, up);
        shown = centre(4, 12);
        sdk_lfo_step(track, target, volume, up);
        require(delegated == before + 3);
        // Pages: stock decodes AMP as filter. The page's locals say AMP, past the six icons.
        u32 page_group = 2, position = 4;
        require(sdk_lfo_module(track, 2, 1, amp, &page_group, &position) == 0);
        require(page_group == 3 && position == 6);
        for (i32 at = 0; at < 6; ++at) {
            page_group = static_cast<u32>(at) / 2; position = static_cast<u32>(at);
            const u32 result = sdk_lfo_module(track, page_group, 1, centre(at, 6), &page_group, &position);
            require(result == sdk_lfo_range(track, static_cast<u32>(at) / 2, 1));
            require(page_group == static_cast<u32>(at) / 2 && position == static_cast<u32>(at));
        }
        for (u32 slot = 0; slot < 4; ++slot) {
            sdk_lfo_label(3, slot, 1);
            require(named_group == 3 && named_slot == (slot < 3 ? slot : 2) && named_flag == 1);
            sdk_lfo_icon_slide(101, 102, -1000 * static_cast<i32>(slot), 153, 3, slot);
            require(icon_target == (slot < 3 ? -1000 * static_cast<i32>(slot) : -2000));
        }
    }
    // Element keeps its own AMP module, pitch included, and every other type stock's turns.
    for (u32 other : {0u, 3u, 4u, 5u, 6u, 7u}) {
        kind = other; shown = amp; group = amp; stored = centre(5, 6);
        const u32 before = delegated;
        sdk_lfo_step(expected_track, 26, centre(11, 12), up);
        sdk_lfo_step(expected_track, 27, volume, up);
        sdk_lfo_step(expected_track, 31, volume, up);
        require(delegated == before + 3);
        sdk_lfo_cycle(123, expected_track, 26, 123);
        require(published == 123);
        for (u32 slot = 0; slot < 4; ++slot) {
            sdk_lfo_element_label(3, slot, 1, 104);
            require(named_group == 3 && named_slot == slot);
            sdk_lfo_icon_slide(101, 102, -1000 * static_cast<i32>(slot), 153, 3, slot);
            require(icon_target == -1000 * static_cast<i32>(slot));
        }
    }
    for (u32 track : {8u, 14u, 15u, 0xffffffffu}) {
        expected_track = track; kind = 1; shown = amp; group = amp;
        const u32 before = delegated;
        sdk_lfo_step(track, 26, centre(11, 12), up);
        sdk_lfo_step(track, 27, volume, up);
        require(delegated == before + 2);
        sdk_lfo_cycle(123, track, 26, 123);
        require(published == 123);
        u32 page_group = 2, position = 4;
        sdk_lfo_module(track, 2, 1, amp, &page_group, &position);
        require(page_group == 2 && position == 4);
    }
    shown = 0; group = 0; stored = 0;
}
// Stock's first sample of a Value LFO's square and saws, for the phase a block begins with.
static i32 first_sample(u32 shape, u32 phase) {
    const u32 top = phase >> 16;
    const u32 level = shape == 1 ? (top & 0x8000 ? 0x8000 : 0x7fff)
                                 : shape == 2 ? (0xffff - top) >> 1 : 0x7fff - ((0xffff - top) >> 1);
    return static_cast<i32>(level << 16);
}
// Pitch reads a whole block. What stock leaves out has to continue its first sample.
static void check_fill() {
    const i32 stale = 0x5a5a5a5a;
    u32 seed = 1;
    for (u32 shape = 0; shape < 8; ++shape) for (int n = 0; n < 20000; ++n) {
        seed = seed * 1664525u + 1013904223u;
        const u32 phase = n < 4 ? static_cast<u32>(n) * 0x7fffffffu : seed;
        // Stock advances the phase 64 steps a block and saturates the product.
        u32 rate = (seed ^ (seed >> 13)) >> (1 + n % 24);
        const u32 moved = rate >= 0x2000000u ? 0x7fffffffu : rate << 6;
        rate = moved >> 6;
        i32 block[66];
        for (i32& sample : block) sample = stale;
        if (shape >= 1 && shape <= 3) block[1] = first_sample(shape, phase);
        const i32 first = block[1];
        sdk_lfo_fill(block + 1, phase + moved, static_cast<i32>(shape << 29 | (seed & 0x1fffffff)));
        require(block[0] == stale && block[65] == stale && block[1] == first);
        for (u32 i = 1; i < 64; ++i) {
            const i32 sample = block[1 + i];
            if (shape == 0 || shape > 3) { require(sample == stale); continue; }
            if (shape == 1) { require(sample == first); continue; }
            // The saw at that sample's own phase, to within the 15 bits stock's sample keeps.
            const u32 at = phase + rate * i;
            const u32 exact = (shape == 2 ? ~at : at) >> 1;
            const u32 off = (static_cast<u32>(sample) - exact) & 0x7fffffffu;
            require(sample >= 0 && (off <= 0x10040u || off >= 0x7fffffffu - 0x10040u));
        }
    }
}
int main() {
    check_amp();
    check_fill();
    const i32 up[] = {0, 1, 0}, down[] = {0, -1, 0};
    for (u32 track = 0; track < 8; ++track) {
        expected_track = track;
        for (u32 count = 5; count <= 8; ++count) {
            engine = 36 + count;
            for (u32 lfo_type : {1u, 2u, 3u}) {
                kind = lfo_type; group = 0;
                const u32 index = kind == 2 ? 31 : 27;
                require(sdk_lfo_range(track, 0, 0) == 1);
                require(sdk_lfo_range(track, 1, 1) == 0);
                i32 value = 0;
                for (u32 slot = 0; slot < count; ++slot) {
                    if (slot) value = sdk_lfo_step(track, index, value, up);
                    require(static_cast<u32>(value) >> 28 == slot);
                    route(track, value, slot);
                    require(sdk_lfo_icon_slide(101, 102, -13312 * static_cast<i32>(slot), 153, 0, slot) == 103);
                    const u32 control = sdk_lfo_machines[count - 4].controls[slot];
                    require(icon_target == -13312 * static_cast<i32>(control));
                    require(sdk_lfo_icon_slot(slot, 1) == control);
                    require(sdk_lfo_icon_slot(slot, 0) == slot);
                    stored = value;
                    const u32 reads = value_reads, writes = publications;
                    require(sdk_lfo_cycle(123, track, index, 0x70000000) == 456);
                    require(value_reads == reads + 1 && publications == writes + 1);
                    require(static_cast<u32>(published) == (((slot + 1) % count) << 28) + 0x08000000u);
                    route(track, published, (slot + 1) % count);
                    shown_widget = 0;
                    require(sdk_lfo_element_label(0, slot, 1, 104) != nullptr);
                    require(named_group == 0 && named_slot == slot && named_flag == 1);
                    require(sdk_lfo_label(0, slot, 1) != nullptr && named_slot == slot);
                    require(shown_widget == (slot >= 4 ? 104u : 0u));
                }
                value = sdk_lfo_step(track, index, value, up);
                require(static_cast<u32>(value) >> 28 == count - 1);
                for (u32 slot = count - 1; slot > 0; --slot) {
                    value = sdk_lfo_step(track, index, value, down);
                    require(static_cast<u32>(value) >> 28 == slot - 1);
                    route(track, value, slot - 1);
                }
                require(static_cast<u32>(sdk_lfo_step(track, index, value, down)) >> 28 == 0);
                const i32 fast[] = {0, 1, 1}, huge[] = {0, 0x7fffffff, 1}, negative[] = {0, (-2147483647 - 1), 1};
                require(static_cast<u32>(sdk_lfo_step(track, index, 0, fast)) >> 28 == 2);
                require(static_cast<u32>(sdk_lfo_step(track, index, 0, huge)) >> 28 == count - 1);
                require(static_cast<u32>(sdk_lfo_step(track, index, 0x7fffffff, negative)) >> 28 == 0);
                route(track, 0x7fffffff, count - 1); // a saved destination from a larger machine
                stored = 0x7fffffff;
                sdk_lfo_cycle(123, track, index, 123);
                require(published == 0x08000000); // recover an out-of-range saved slot
                const u32 calls = delegated;
                sdk_lfo_step(track, index == 27 ? 31 : 27, 123, up);
                sdk_lfo_step(track, index, 123, nullptr);
                group = 0x7fffffff;
                sdk_lfo_step(track, index, 123, up);
                require(delegated == calls + 3);
                const u32 reads = value_reads;
                sdk_lfo_cycle(123, track, index, 123);
                require(published == 123 && value_reads == reads);
                group = 0;
                sdk_lfo_cycle(123, track, index == 27 ? 31 : 27, 123);
                require(published == 123 && value_reads == reads);
            }
        }
    }
    expected_track = 0; group = 0; kind = 1;
    for (u32 id : {2u, 3u, 18u, 33u, 40u, 44u, 62u}) {
        engine = id;
        for (int state : {0, 1, 2, -1}) {
            ownership = state;
            const bool owned = id == 44 && state == 1;
            require(sdk_lfo_range(0, 0, 1) == static_cast<u32>(owned));
            const u32 calls = delegated;
            sdk_lfo_step(0, 27, 0, up);
            require(delegated == calls + (owned ? 0 : 1));
            stored = 0x78000000;
            const u32 reads = value_reads;
            sdk_lfo_cycle(123, 0, 27, 123);
            require(published == (owned ? 0x08000000 : 123) && value_reads == reads + (owned ? 1 : 0));
            route(0, 0x78000000, owned ? 7 : 3);
            sdk_lfo_icon_slide(101, 102, -7000, 153, 0, 7);
            require(icon_target == (owned ? -3000 : -7000));
            shown_widget = 0;
            sdk_lfo_element_label(0, 7, 1, 104);
            require(shown_widget == (owned ? 104u : 0u) && named_slot == 7);
        }
    }
    engine = 44; ownership = 1;
    for (u32 other_group : {1u, 2u, 3u, 0xffffffffu}) {
        sdk_lfo_icon_slide(101, 102, -7000, 153, other_group, 7);
        require(icon_target == -7000);
        shown_widget = 0;
        sdk_lfo_element_label(other_group, 7, 0, 104);
        require(shown_widget == 0 && named_group == other_group && named_slot == 7 && named_flag == 0);
    }
    // Retained selectors from a larger machine must name, animate and
    // modulate the same last declared slot on the new machine.
    for (u32 count = 5; count <= 7; ++count) {
        engine = 36 + count;
        const u32 last = count - 1;
        const u32 control = sdk_lfo_machines[count - 4].controls[last];
        for (u32 slot = count; slot < 8; ++slot) {
            require(sdk_lfo_icon_slot(slot, 1) == control);
            sdk_lfo_icon_slide(101, 102, -1000 * static_cast<i32>(slot), 153, 0, slot);
            require(icon_target == -1000 * static_cast<i32>(control));
            shown_widget = 0;
            sdk_lfo_element_label(0, slot, 1, 104);
            require(shown_widget == 104 && named_slot == last);
            sdk_lfo_label(0, slot, 1);
            require(named_slot == last);
            route(0, static_cast<i32>((slot << 28) + 0x08000000u), last);
        }
    }
    engine = 41;
    for (u32 slot : {8u, 0xffffffffu}) {
        require(sdk_lfo_icon_slot(slot, 1) == slot);
        sdk_lfo_icon_slide(101, 102, -7000, 153, 0, slot);
        require(icon_target == -7000);
        shown_widget = 0;
        sdk_lfo_element_label(0, slot, 1, 104);
        require(shown_widget == 0 && named_slot == slot);
        sdk_lfo_label(0, slot, 1);
        require(named_slot == slot);
    }
    engine = 44;
    for (u32 other : {0u, 4u, 5u, 6u, 7u}) {
        kind = other;
        const u32 calls = delegated;
        sdk_lfo_step(0, 27, 123, up); sdk_lfo_step(0, 31, 123, up);
        require(delegated == calls + 2);
        const u32 reads = value_reads;
        sdk_lfo_cycle(123, 0, 27, 123); sdk_lfo_cycle(123, 0, 31, 123);
        require(published == 123 && value_reads == reads);
    }
    for (u32 track : {8u, 10u, 14u, 15u, 0xffffffffu}) {
        expected_track = track;
        require(sdk_lfo_range(track, 0, 0) == 0);
        const u32 calls = delegated;
        sdk_lfo_step(track, 27, 123, up);
        require(delegated == calls + 1);
        const u32 reads = value_reads;
        sdk_lfo_cycle(123, track, 27, 123);
        require(published == 123 && value_reads == reads);
        route(track, 0x78000000, 3);
        sdk_lfo_icon_slide(101, 102, -7000, 153, 0, 7);
        require(icon_target == -7000);
    }
}
