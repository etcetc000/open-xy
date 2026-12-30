/// @file

#include "Lfo.hpp"
#include "Stock.hpp"

namespace opxy { namespace platform { namespace lfo {
/// @brief Resolve GUI engine for the shared modulation page.
/// @param track Zero-based stock track index.
/// @return Layout identifier for this selection.
u32 gui_engine(u32 track) { return track_engine(track); }
/// @brief Resolve audio engine for the shared modulation page.
/// @param track Zero-based stock track index.
/// @return The encoded result `word(0x11b01d48 + track * 4)`.
u32 audio_engine(u32 track) { return word(0x11b01d48 + track * 4); }
/// @brief Discriminator selecting the registered implementation.
/// @param track Zero-based stock track index.
/// @return Type in the representation used by the shared modulation page.
u32 type(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d587920))(track); }
/// @brief Stock track index for this operation.
/// @return Index of the track currently selected in the UI.
u32 selected_track() { return stock<u32()>(OPXY_STOCK(8d4d6f14))(); }
/// @brief Resolve animate for the shared modulation page.
/// @param controller Active controller borrowed from stock.
/// @param position Offset in the current sequence.
/// @param target Requested destination of the operation.
/// @param duration Length of the transition in processing steps.
/// @return Animate in the representation used by the shared modulation page.
u32 animate(u32 controller, u32 position, i32 target, u32 duration) {
    return stock<u32(u32, u32, i32, u32)>(OPXY_STOCK(8d602114))(controller, position, target, duration);
}
/// @brief Display string borrowed from the registration record.
/// @param group Family of related entries.
/// @param slot Slot within the owning table.
/// @param flag Bit or state controlling this operation.
/// @return Pointer into the storage used for the shared modulation page.
const char* name(u32 group, u32 slot, u32 flag) {
    return stock<const char*(u32, u32, u32)>(OPXY_STOCK(8d4d7f88))(group, slot, flag);
}
/// @brief Show the current record for the shared modulation page.
/// @param widget Stock display object bound to this page.
void show(u32 widget) { *reinterpret_cast<volatile u8*>(widget + 0x5c) = 0; }
/// @brief Resolve group value for the shared modulation page.
/// @param track Zero-based stock track index.
/// @return Group value in the representation used by the shared modulation page.
u32 group_value(u32 track) {
    return stock<u32(u32, u32, u32)>(OPXY_STOCK(8d5ac910))(OPXY_STOCK(86bd027c), track, 26);
}
/// @brief Module word the page shows: a held step's lock, or the live word.
/// @param track Zero-based stock track index.
/// @return Q31 control word 26.
i32 shown_module(u32 track) {
    return stock<i32(u32, u32, u32)>(OPXY_STOCK(8d5ac93c))(OPXY_STOCK(86bd027c), track, 26);
}
/// @brief Advance the shared modulation page for one service pass.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @param event Incoming event borrowed until return.
/// @return Step in the representation used by the shared modulation page.
i32 step(u32 track, u32 index, i32 value, const i32* event) {
    return stock<i32(u32, u32, i32, const i32*)>(OPXY_STOCK(8d5ad2e8))(track, index, value, event);
}
/// @brief Word associated with the selected slot.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Value in the representation used by the shared modulation page.
i32 value(u32 project, u32 track, u32 index) {
    return stock<i32(u32, u32, u32)>(OPXY_STOCK(8d5ac910))(project, track, index);
}
/// @brief Publish the current record for the shared modulation page.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @return Publish in the representation used by the shared modulation page.
u32 publish(u32 project, u32 track, u32 index, i32 value) {
    return set_parameter(project, track, index, value);
}
/// @brief Handle modulation slot during the shared modulation page.
/// @param index Zero-based position in the selected table.
void modulation_slot(u32 index) {
    // 11a04250 stores the destination here; 11a04618 loads it for the
    // existing 8d4d68b8 publication. Keep stock's timing and amount intact.
    *at<volatile u32>(OPXY_STOCK(84047950)) = index;
}
/// @brief Handle modulate during the shared modulation page.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param amount Signed amount applied to the selected control.
void modulate(u32 project, u32 track, u32 index, i32 amount) {
    stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d518ec4))(project, track, index, amount);
}
}}}
