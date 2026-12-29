/// @file
/// @brief Private adapter for the Drum Synth extension's instrument slot.
#pragma once
#include "DrumlineVoice.hpp"

namespace drumsynth {
/// Decode the extension's model control from its Q31 position.
/// @param value Model position, clamped to the Q31 control range.
/// @return Index in the ten playable models, 0 through 9.
opxy::u32 modelOf(opxy::i32 value);
/// Map the control choice to the corresponding OS family.
/// @param choice Index returned by modelOf.
/// @return Drumline model index, skipping the unused FM slap family.
opxy::u32 stockModel(opxy::u32 choice);
/// Apply extension tuning, modulation and variation to the current block.
/// @tparam Patch Platform parameter block for a single Drumline model.
/// @param parameters Borrowed controls for this block.
/// @return Fully populated model settings, including Q30 tuning.
template <typename Patch> Patch makePatch(opxy::Parameters parameters);

/// One stock renderer per voice. The SDK zeroes storage before initialize.
struct Voice {
    /// Audio-thread state for one sounding note.
    opxy::stock_drumline::Voice drum;
};
/// No shared audio data.
struct Shared {};

/// Scale a phase increment by the Q30 model tuning, saturating at full scale.
/// @param increment Phase step in units of 2^32 per cycle.
/// @param factorQ30 Model pitch multiplier with unity at 1 << 30.
/// @return Scaled increment up to 0x7fffffff.
inline opxy::u32 tuned(opxy::u32 increment, opxy::i32 factorQ30)
{
    return opxy::stock_drumline::tuned(increment, factorQ30);
}
/// Read the extension's patch for this block, including its random pitch switch.
/// @param parameters Borrowed controls for this block.
/// @return The model settings for the renderer.
inline opxy::stock_drumline::Patch patch(opxy::Parameters parameters)
{
    return makePatch<opxy::stock_drumline::Patch>(parameters);
}
/// GUI only. Keep the declared controls except for the model-specific final pair.
/// @param index Zero-based position on M1.
/// @return Borrowed model label or nullptr to use the declared title.
inline const char* parameterTitle(opxy::u32 index)
{
    if (index != 2 && index != 3) {
        return nullptr;
    }
    const auto model = modelOf(opxy::stock_drumline::selectedWord(0));
    return opxy::stock_drumline::controlName(stockModel(model), index);
}
/// Construct one voice before its first note on the audio thread.
/// @param voice State of this audio slot.
inline void initialize(Voice& voice, Shared&, opxy::u32)
{
    opxy::stock_drumline::construct(voice.drum);
}
/// Begin a new hit on this slot.
/// @param voice State of this audio slot.
inline void start(Voice& voice, Shared&, opxy::u32)
{
    opxy::stock_drumline::start(voice.drum);
}
/// Stop repeats and apply the gate on key-up.
/// @param voice State of this audio slot.
inline void release(Voice& voice, Shared&, opxy::u32)
{
    opxy::stock_drumline::noteOff(voice.drum);
}
/// Close the stock handle before a slot is reused.
/// @param voice State of this audio slot.
inline void destroy(Voice& voice, Shared&, opxy::u32)
{
    opxy::stock_drumline::end(voice.drum);
}
/// Render one mono Q31 block with the instrument's pitch buffer.
/// @param voice State of this audio slot.
/// @param output Destination for 64 mono samples.
/// @param parameters Live model and envelope controls.
/// @param pitch Per-sample phase increments for this note.
inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters parameters, opxy::Pitch pitch)
{
    opxy::stock_drumline::render(voice.drum, patch(parameters), output, parameters, pitch);
}
} // namespace drumsynth
