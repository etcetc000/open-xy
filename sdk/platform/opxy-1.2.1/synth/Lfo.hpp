/// @file

// Stock LFO engine destinations. The stored selector has eight equal Q31
// buckets; stock folds them into four for ordinary instrument engines.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform {
/// Registered controller for the shared modulation page.
struct LfoMachine {
    /// Stable lookup key within the owning registry.
    const char* id;
    /// Record ownership only: safe on the audio role.
    int (*ready)();
    /// Controls that can receive modulation.
    u32 parameters;
    /// The words delivered with the current callback.
    u8 controls[parameter_slots];
};
// Stock boundaries, supplied separately so the routing is host-testable.
namespace lfo {
u32 gui_engine(u32 track);
u32 audio_engine(u32 track);
u32 type(u32 track);
u32 group_value(u32 track);
i32 shown_module(u32 track);
u32 selected_track();
u32 animate(u32 controller, u32 position, i32 target, u32 duration);
const char* name(u32 group, u32 slot, u32 flag);
void show(u32 widget);
i32 step(u32 track, u32 index, i32 value, const i32* event);
i32 value(u32 project, u32 track, u32 index);
u32 publish(u32 project, u32 track, u32 index, i32 value);
void modulation_slot(u32 index);
void modulate(u32 project, u32 track, u32 index, i32 amount);
}
}}

extern "C" {
// The table startup builds from the selected machines' records (MachineTables.cpp).
/// @return Linker-supplied address for the shared modulation page.
extern const opxy::platform::LfoMachine* sdk_lfo_machines __asm__("sdk_lfo_machines");
/// @return Linker-supplied address for the shared modulation page.
extern opxy::u32 sdk_lfo_machine_count __asm__("sdk_lfo_machine_count");
/// @brief Determine the permitted control range for the modulation destination.
/// @param track Zero-based stock track index.
/// @param group Family of related entries.
/// @param stock_flag Firmware state to preserve when forwarding.
/// @return One for the extended parameter group, zero for stock range.
opxy::u32 sdk_lfo_range(opxy::u32 track, opxy::u32 group, opxy::u32 stock_flag) __asm__("sdk_lfo_range");
/// @brief Answer the Value and Random pages' range call, after making them show AMP.
/// @param track Zero-based stock track index.
/// @param group Group the page decoded, 0..2.
/// @param flag Firmware state to preserve when forwarding.
/// @param module Module word the page shows, a held step's lock included.
/// @param shown_group The page's group local. AMP writes stock's volume group.
/// @param position The page's module position local, 0..5. AMP writes 6.
/// @return Result of sdk_lfo_range for the shown group.
opxy::u32 sdk_lfo_module(opxy::u32 track, opxy::u32 group, opxy::u32 flag, opxy::i32 module,
                         opxy::u32* shown_group, opxy::u32* position) __asm__("sdk_lfo_module");
/// @brief Map the current target to an artwork position.
/// @param slot Slot within the owning table.
/// @param enabled Whether this feature participates in the update.
/// @return Physical control associated with the target's on-screen icon.
opxy::u32 sdk_lfo_icon_slot(opxy::u32 slot, opxy::u32 enabled) __asm__("sdk_lfo_icon_slot");
/// @brief Resolve the modulation target's name for the active page.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @param flag Bit or state controlling this operation.
/// @return Pointer into the storage used for the shared modulation page.
const char* sdk_lfo_label(opxy::u32 group, opxy::u32 slot, opxy::u32 flag) __asm__("sdk_lfo_label");
/// @brief Move to another eligible modulation destination.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @return Result of publishing the new target.
opxy::u32 sdk_lfo_cycle(opxy::u32 project, opxy::u32 track, opxy::u32 index, opxy::i32 value) __asm__("sdk_lfo_cycle");
/// @brief Advance through the modulation choices in encoder direction.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @param event Incoming event borrowed until return.
/// @return Control word for the newly selected target.
opxy::i32 sdk_lfo_step(opxy::u32 track, opxy::u32 index, opxy::i32 value, const opxy::i32* event) __asm__("sdk_lfo_step");
/// @brief Apply the current modulation to the selected control word.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param amount Signed amount applied to the selected control.
/// @param selector_q23 Selected position with 23 fractional bits.
void sdk_lfo_modulate(opxy::u32 project, opxy::u32 track, opxy::u32 index,
                      opxy::i32 amount, opxy::u32 selector_q23) __asm__("sdk_lfo_modulate");
/// @brief Complete a Value LFO's block for pitch, on the audio role: a square holds its
///     level, a saw keeps moving.
/// @param samples One block. Stock has written the first sample, or all of them for a sine.
/// @param phase The LFO's phase after this block.
/// @param shape Shape word (28): sine, square, falling saw, rising saw.
void sdk_lfo_fill(opxy::i32* samples, opxy::u32 phase, opxy::i32 shape) __asm__("sdk_lfo_fill");
/// @brief Move the selection indicator between modulation targets.
/// @param controller Active controller borrowed from stock.
/// @param position Offset in the current sequence.
/// @param target Requested destination of the operation.
/// @param duration Length of the transition in processing steps.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @return Result of requesting the stock slide animation.
opxy::u32 sdk_lfo_icon_slide(opxy::u32 controller, opxy::u32 position, opxy::i32 target,
                            opxy::u32 duration, opxy::u32 group, opxy::u32 slot) __asm__("sdk_lfo_icon_slide");
/// @brief Look up the artwork label for the current modulation destination.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @param flag Bit or state controlling this operation.
/// @param widget Stock display object bound to this page.
/// @return Pointer into the storage used for the shared modulation page.
const char* sdk_lfo_element_label(opxy::u32 group, opxy::u32 slot, opxy::u32 flag,
                                  opxy::u32 widget) __asm__("sdk_lfo_element_label");
}
