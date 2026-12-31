/// @file
/// @brief Optional synth note hook, shared by native and preview adapters.
#pragma once

#include <opxy/core/TypeTraits.hpp>
#include <opxy/types.hpp>

/// Compile-time detection of a machine's optional note hook.
namespace sdk_voice_hook {
/// Hide unrelated global functions declared before this header. ADL still searches the
/// namespaces of the underlying Voice and Shared types, not those of their aliases.
/// Leave this declaration undefined: deleting it makes Blackfin GCC 8 discard valid hooks.
void note();

/// @return A reference for unevaluated callback expressions only.
template <class T> T& argument();

/// @brief Detect a callable note by argument-dependent lookup, without a viable fallback.
/// @return True when the machine accepts the three arguments.
template <class V, class S, class = decltype(note(argument<V>(), argument<S>(), opxy::u32{}))>
constexpr bool viable(int)
{
    return true;
}

/// @return False when substitution removed the first overload.
template <class V, class S> constexpr bool viable(long)
{
    return false;
}

/// @return True if the callback also accepts the mutable word used at dispatch.
template <class V, class S,
          class = decltype(note(argument<V>(), argument<S>(), argument<opxy::u32>()))>
constexpr bool viableLvalue(int)
{
    return true;
}

/// @return False when the mutable word cannot bind to the velocity parameter.
template <class V, class S> constexpr bool viableLvalue(long)
{
    return false;
}

/// @return Whether to retain a velocity for this machine's notes.
template <class V, class S> constexpr bool declared()
{
    // A reference-only hook is a signature error, not an absent hook.
    return viable<V, S>(0) || viableLvalue<V, S>(0);
}
} // namespace sdk_voice_hook

/// Per-onset velocity handling for synth adapters.
namespace sdk_voice_note {
/// Full-scale note-on when the caller has no velocity.
constexpr opxy::u32 kFullVelocity = 127;

/// @brief Clamp a supplied strike without wrapping or truncating the raw word.
/// @param velocity Raw note-on word, before narrowing to the adapter's storage.
/// @return A strike in the range 1..127. Only an omitted velocity defaults to full scale.
constexpr opxy::u32 clampVelocity(opxy::u32 velocity)
{
    return velocity < 1u ? 1u : velocity > kFullVelocity ? kFullVelocity : velocity;
}

/// Distinguishes an implicit conversion from the machine's `void` hook.
struct Fallback {};

/// @brief An exact machine overload wins over this template. A near miss that needs a
/// conversion selects it instead, which the assertion in call() diagnoses.
/// @param voice The machine's initialized voice.
/// @param shared The machine's shared state.
/// @param velocity Note-on velocity in stock units.
/// @return A type marker for overload resolution only. This function is never called.
template <class V, class S> Fallback note(V& voice, S& shared, opxy::u32 velocity);

/// @brief Deliver each onset before start, after initialize for a new voice. Audio thread only.
/// @param voice The machine's initialized voice.
/// @param shared The machine's shared state.
/// @param velocity Note-on velocity, 1..127. Use full velocity when no value is available.
template <class V, class S> void call(V& voice, S& shared, opxy::u32 velocity = kFullVelocity)
{
#if defined(OPXY_SYNTH_VELOCITY)
    static_assert(sdk_voice_hook::declared<V, S>(),
                  "synthVelocity requires void note(Voice&, Shared&, opxy::u32)");
    if constexpr (sdk_voice_hook::declared<V, S>()) {
        using Result = decltype(note(voice, shared, velocity));
        // A const reference accepts both ordinary forms, but not a volatile word.
        // Probe it without reading or qualifying the actual velocity.
        using Word = volatile opxy::u32;
        using ByValue = decltype(note(voice, shared, sdk_voice_hook::argument<Word>()));
        // A by-value overload can also beat the fallback, but only changes a copy.
        // Neither state argument may bind to a const object.
        constexpr bool kMutableState =
            !sdk_voice_hook::declared<const V, S>() && !sdk_voice_hook::declared<V, const S>();
        constexpr bool kBothForms =
            sdk_voice_hook::viable<V, S>(0) && sdk_voice_hook::viableLvalue<V, S>(0);
        static_assert(
            kBothForms && kMutableState && opxy::core::IsSame<Result, void>::kValue &&
                opxy::core::IsSame<ByValue, void>::kValue,
            "note must be void note(Voice&, Shared&, opxy::u32) in the machine namespace");
        note(voice, shared, velocity);
    }
#else
    (void)voice;
    (void)shared;
    (void)velocity;
#endif
}
} // namespace sdk_voice_note
