/// @file
#pragma once
#include <opxy/ui/AudioTransport.hpp>
namespace opxy {
namespace draw {
// GUI-frame physical encoder activity. A zero mask is meaningful only when
// available == 1. Never inferred from parameter differences or note gates.
/// Per-frame activity bits for the four physical knobs.
struct EncoderActivity {
    /// True when the host supplied this snapshot.
    u32 available;
    /// One bit per physical encoder, starting with the leftmost.
    u32 mask;
    /// @brief Reject activity records with unsupported mask bits.
    /// @return True when the supplied record fits the declared bounds.
    OPXY_ALWAYS_INLINE bool valid() const
    {
        return available <= 1 && mask < 16 && (available || !mask);
    }
    /// @brief Check activity for a physical encoder before page mapping.
    /// @param physical Encoder index, zero through three.
    /// @return True when the specified physical encoder was active.
    OPXY_ALWAYS_INLINE bool active(u32 physical) const
    {
        return available == 1 && physical < 4 && (mask & (1u << physical));
    }
};
/// Display record extended with a physical encoder mask.
template <class Base> struct WithEncoderActivity : Base {
    /// Physical encoder activity before page and Shift mapping.
    EncoderActivity encoders;
};
/// Snapshot layout with the optional physical knob mask.
typedef WithEncoderActivity<Input> EncoderInput;
/// Snapshot layout with the optional physical knob mask.
typedef WithEncoderActivity<AudioInput> EncoderAudioInput;
/// Snapshot layout with the optional physical knob mask.
typedef WithEncoderActivity<TelemetryInput> EncoderTelemetryInput;
static_assert(sizeof(EncoderInput) == sizeof(Input) + 8 &&
                  sizeof(EncoderAudioInput) == sizeof(AudioInput) + 8 &&
                  sizeof(EncoderTelemetryInput) == sizeof(TelemetryInput) + 8,
              "Encoder drawing input layout");
} // namespace draw
} // namespace opxy
