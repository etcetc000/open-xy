/// @file
#pragma once
#include <opxy/parameters/ParameterDescriptor.hpp>
#include <opxy/text/TextBuilder.hpp>

namespace opxy::parameters {
/// A custom or absent control leaves the caller in charge of the caption.
/// @param p Descriptor of the saved slot being formatted.
/// @param word 32-bit value in the host representation.
/// @param out Caller-owned destination.
/// @param capacity Storage available to the caller, including any terminator.
/// @return True if the SDK supplied the caption for this slot.
inline bool caption(const ParameterDescriptor& p, i32 word, char* out, u32 capacity)
{
    text::TextBuilder text(out, capacity);
    const NormalizedValue value(word);
    switch (p.caption) {
        case Caption::Stock00to99:
            text.append00to99(value.to00to99());
            break;
        case Caption::EnumLabel:
            text.append(p.choices[value.toChoice(p.count)]);
            break;
        case Caption::Division:
            text.appendDivision(music::fromControl(word));
            break;
        case Caption::Custom:
            return false;
        default:
            text.appendDecimal(p.mapped(value), p.precision, p.alwaysSign);
            if (p.caption == Caption::ValueWithUnit) {
                text.append(p.suffix);
            }
    }
    return true;
}
/// @brief Format the descriptor caption into bounded caller storage.
/// @param slot Saved parameter position.
/// @param word 32-bit value in the host representation.
/// @param out Caller-owned destination.
/// @return True if the SDK supplied the caption for this slot.
template <const auto& Parameters> bool format(u32 slot, i32 word, char* out)
{
    return slot < Parameters.kCount && caption(Parameters[slot], word, out, 16);
}
} // namespace opxy::parameters
