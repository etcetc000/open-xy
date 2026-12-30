/// @file

#include "Lfo.hpp"
#include "LfoAmp.hpp"

namespace {
using namespace opxy;
using namespace opxy::platform;
/// @brief Registration matched by the current firmware assignment.
/// @param engine Firmware engine assigned by this layout.
/// @return Borrowed pointer, null if no matching record is available.
const LfoMachine* machine(u32 engine) {
    for (u32 i = 0; i < sdk_lfo_machine_count; ++i) {
        const LfoMachine& m = sdk_lfo_machines[i];
        if (static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(m.id)) == engine)
            return m.parameters > 4 && m.parameters <= parameter_slots && m.ready() == 1 ? &m : nullptr;
    }
    return nullptr;
}
/// @brief Resolve extended for the shared modulation page.
/// @param engine Firmware engine assigned by this layout.
/// @return Extended in the representation used by the shared modulation page.
u32 extended(u32 engine) {
    const LfoMachine* m = machine(engine);
    return m ? m->parameters : 0;
}
/// @brief Number of entries required by the current selection.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Extent available to the caller for the shared modulation page.
u32 target_count(u32 track, u32 index) {
    if (track >= 8 || (index != 27 && index != 31)) return 0;
    const u32 kind = lfo::type(track);
    if (!(((kind == 1 || kind == 3) && index == 27) || (kind == 2 && index == 31))) return 0;
    const u32 count = extended(lfo::gui_engine(track));
    if (!count) return 0;
    const u32 value = lfo::group_value(track);
    const u32 group = kind == 3 ? value >> 29 : ((value >> 8) * 6) >> 24;
    return group == 0 ? count : 0;
}
/// @brief Check the extra icon condition for the shared modulation page.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @return Whether the extra icon check succeeded.
bool extra_icon(u32 group, u32 slot) {
    if (group != 0 || slot < page_controls || slot >= parameter_slots) return false;
    const u32 track = lfo::selected_track();
    return track < 8 && extended(lfo::gui_engine(track));
}
/// Track word selecting an LFO's module.
constexpr u32 module_index = 26;
/// @brief Detents an encoder event moves, as stock counts them: accelerated turns double.
/// @param event Incoming event borrowed until return.
/// @return Signed movement, bounded before multiplying so a bad event cannot overflow.
i32 detents(const i32* event) {
    i32 delta = event[1];
    if (delta > 8) delta = 8;
    if (delta < -8) delta = -8;
    return delta * (event[2] > 0 ? 2 : 1);
}
/// @brief Whether the track's LFO is one the SDK gives AMP.
/// @param track Zero-based stock track index.
/// @return True for a Value or Random LFO on an instrument track.
bool amp_offered(u32 track) {
    if (track >= 8) return false;
    const u32 kind = lfo::type(track);
    return kind == 1 || kind == 2;
}
/// @brief Whether a track word is such an LFO's destination.
/// @param track Zero-based stock track index.
/// @param index Track word being edited.
/// @return True for word 27 of a Value LFO and word 31 of a Random LFO.
bool amp_destination(u32 track, u32 index) {
    if (track >= 8 || (index != 27 && index != 31)) return false;
    const u32 kind = lfo::type(track);
    return (kind == 1 && index == 27) || (kind == 2 && index == 31);
}
/// @brief Slot a Value or Random page shows for AMP's destination.
/// @param group Destination group shown.
/// @param slot Stock slot 0..3 of the destination word.
/// @return The slot audio uses, which the page names and points its knob icon at.
u32 amp_slot(u32 group, u32 slot) {
    if (group != lfo_amp::kGroup || slot >= page_controls) return slot;
    return amp_offered(lfo::selected_track()) ? lfo_amp::used(slot) : slot;
}
}

// All four stock display callers use this result to choose eight positions
// instead of dividing the decoded selector by two. Stock's function always
// returns zero; keep that result outside an owned engine's destination group.
/// @brief All four stock display callers use this result to choose eight positions instead of dividing the
///     decoded selector by two.
/// @param track Zero-based stock track index.
/// @param group Family of related entries.
/// @return One for the extended parameter group, zero for stock range.
u32 sdk_lfo_range(u32 track, u32 group, u32) {
    return track < 8 && group == 0 && extended(lfo::gui_engine(track)) ? 1 : 0;
}

// 8d540afa, 8d543280: the Value and Random pages decode the module word into
// two frame locals just before their range call, one of six positions and
// position / 2 as the group. The rest of the page reads those locals.
// LfoIcon.cpp draws the icon neither page has at the seventh position.
/// @brief Answer the Value and Random pages' range call, after making them show AMP.
/// @param track Zero-based stock track index.
/// @param group Group the page decoded, 0..2.
/// @param flag Firmware state to preserve when forwarding.
/// @param module Module word the page shows, a held step's lock included.
/// @param shown_group The page's group local. AMP writes stock's volume group.
/// @param position The page's module position local, 0..5. AMP writes 6.
/// @return Result of sdk_lfo_range for the shown group.
u32 sdk_lfo_module(u32 track, u32 group, u32 flag, i32 module, u32* shown_group, u32* position) {
    if (track < 8 && lfo_amp::selected(module)) {
        *shown_group = group = lfo_amp::kGroup;
        *position = lfo_amp::kEntries;
    }
    return sdk_lfo_range(track, group, flag);
}

// Stock scrolls a strip containing four knob icons by -spacing * slot.
// The three callers pass their already-decoded group and full destination;
// only the icon scroll follows the assigned encoder. Retained destinations
// beyond the machine's count resolve to its last slot, matching audio.
/// @brief Stock scrolls a strip containing four knob icons by -spacing * slot.
/// @param controller Active controller borrowed from stock.
/// @param position Offset in the current sequence.
/// @param target Requested destination of the operation.
/// @param duration Length of the transition in processing steps.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @return Result of requesting the stock slide animation.
u32 sdk_lfo_icon_slide(u32 controller, u32 position, i32 target, u32 duration, u32 group, u32 slot) {
    if (extra_icon(group, slot))
        target = (target / static_cast<i32>(slot)) * static_cast<i32>(sdk_lfo_icon_slot(slot, 1));
    else if (amp_slot(group, slot) != slot) // AMP's fourth slot shows pan's icon.
        target = (target / static_cast<i32>(slot)) * static_cast<i32>(lfo_amp::used(slot));
    return lfo::animate(controller, position, target, duration);
}

/// @brief Map the current target to an artwork position.
/// @param slot Slot within the owning table.
/// @param enabled Whether this feature participates in the update.
/// @return Physical control associated with the target's on-screen icon.
u32 sdk_lfo_icon_slot(u32 slot, u32 enabled) {
    if (!enabled || slot < page_controls || slot >= parameter_slots) return slot;
    const u32 track = lfo::selected_track();
    const LfoMachine* m = track < 8 ? machine(lfo::gui_engine(track)) : nullptr;
    return m ? m->controls[slot < m->parameters ? slot : m->parameters - 1] : slot;
}

/// @brief Resolve the modulation target's name for the active page.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @param flag Bit or state controlling this operation.
/// @return Pointer into the storage used for the shared modulation page.
const char* sdk_lfo_label(u32 group, u32 slot, u32 flag) {
    if (group == 0 && slot < parameter_slots) {
        const u32 track = lfo::selected_track();
        const u32 count = track < 8 ? extended(lfo::gui_engine(track)) : 0;
        if (count && slot >= count) slot = count - 1;
    }
    return lfo::name(group, amp_slot(group, slot), flag);
}

// 8c0b2d54: the instrument controller's encoder-click path publishes after
// its own four-way cycle, bypassing the turn quantizer. Read the unchanged
// selector and cycle its full slot before delegating the original publication.
// On a Value or Random LFO the module's cycle includes AMP, whose destination
// cycles volume, pitch and pan. A click goes by the live module word.
/// @brief 8c0b2d54: the instrument controller's encoder-click path publishes after its own four-way cycle,
///     bypassing the turn quantizer.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @return Result of publishing the new target.
u32 sdk_lfo_cycle(u32 project, u32 track, u32 index, i32 value) {
    const u32 count = target_count(track, index);
    if (count) {
        const i32 current = lfo::value(project, track, index);
        const u32 slot = current < 0 ? 0 : static_cast<u32>(current) >> 28;
        const u32 next = slot + 1 < count ? slot + 1 : 0;
        value = static_cast<i32>((next << 28) + 0x08000000u);
    } else if (index == module_index && amp_offered(track)) {
        value = lfo_amp::clickModule(lfo::value(project, track, index), value);
    } else if (amp_destination(track, index) &&
               lfo_amp::selected(static_cast<i32>(lfo::group_value(track)))) {
        value = lfo_amp::clickSlot(lfo::value(project, track, index));
    }
    return lfo::publish(project, track, index, value);
}

// Element additionally hides its strip when slot > 3, before naming the
// destination. Restore visibility for extended destinations, including a
// retained selector that now resolves to the machine's last declared slot.
/// @brief Element additionally hides its strip when slot > 3, before naming the destination.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @param flag Bit or state controlling this operation.
/// @param widget Stock display object bound to this page.
/// @return Pointer into the storage used for the shared modulation page.
const char* sdk_lfo_element_label(u32 group, u32 slot, u32 flag, u32 widget) {
    if (extra_icon(group, slot)) lfo::show(widget);
    return sdk_lfo_label(group, slot, flag);
}

/// @brief Advance through the modulation choices in encoder direction.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @param event Incoming event borrowed until return.
/// @return Control word for the newly selected target.
i32 sdk_lfo_step(u32 track, u32 index, i32 value, const i32* event) {
    // The module shown decides, ahead of the engine's slots: a held step may lock
    // AMP on a track whose live LFO targets an engine with eight.
    if (event && amp_destination(track, index) && lfo_amp::selected(lfo::shown_module(track)))
        return lfo_amp::turnSlot(value, detents(event));
    const u32 count = event ? target_count(track, index) : 0;
    if (count) {
        i32 slot = value < 0 ? 0 : static_cast<u32>(value) >> 28;
        if (slot >= static_cast<i32>(count)) slot = count - 1;
        slot += detents(event);
        if (slot < 0) slot = 0;
        if (slot >= static_cast<i32>(count)) slot = count - 1;
        return static_cast<i32>((static_cast<u32>(slot) << 28) + 0x08000000u);
    }
    if (event && index == module_index && amp_offered(track)) {
        // Stock steps its own twelve positions. AMP is one detent past the last.
        const i32 next = lfo_amp::position(value) + detents(event);
        if (next >= lfo_amp::kPositions || lfo_amp::selected(value)) return lfo_amp::moduleAt(next);
    }
    return lfo::step(track, index, value, event);
}

// Only the engine-group modulation call is hooked. The caller keeps the
// original selector >> 8 in R4; its R2 has already lost the third slot bit.
// Read the audio engine table, never the GUI/project getters, on this path.
/// @brief Only the engine-group modulation call is hooked.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param amount Signed amount applied to the selected control.
/// @param selector_q23 Selected position with 23 fractional bits.
void sdk_lfo_modulate(u32 project, u32 track, u32 index, i32 amount, u32 selector_q23) {
    const u32 count = track < 8 ? extended(lfo::audio_engine(track)) : 0;
    if (count) {
        index = selector_q23 >> 20;
        if (index >= count) index = count - 1;
        // Stock saved the folded slot before this call. Its later telemetry
        // publication must name the same full slot as the audio modulation.
        lfo::modulation_slot(index);
    }
    lfo::modulate(project, track, index, amount);
}

// 11a0439a: pitch is the one destination that reads all of the LFO's block.
// Value's sine writes every sample, as Random does. Its square and saws write
// the first alone, since stock never gives a Value LFO pitch.
/// @brief Complete a Value LFO's block for pitch, on the audio role: a square holds its
///     level, a saw keeps moving.
/// @param samples One block. Stock has written the first sample, or all of them for a sine.
/// @param phase The LFO's phase after this block.
/// @param shape Shape word (28): sine, square, falling saw, rising saw.
void sdk_lfo_fill(i32* samples, u32 phase, i32 shape) {
    const u32 frames = hardware::kBlockFrames;
    const u32 kind = static_cast<u32>(shape) >> 29;
    if (kind == 1) {
        for (u32 i = 1; i < frames; ++i) samples[i] = samples[0];
    } else if (kind == 2 || kind == 3) {
        // The first sample holds the top 15 bits of the phase the block began with.
        const u32 flip = kind == 2 ? 0xffffffffu : 0;
        u32 at = ((static_cast<u32>(samples[0]) << 1) ^ flip) & 0xfffe0000u;
        const u32 step = (phase - at) / frames;
        for (u32 i = 1; i < frames; ++i) {
            at += step;
            samples[i] = static_cast<i32>((at ^ flip) >> 1);
        }
    }
}
