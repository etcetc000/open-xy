/// @file

// The settled detector the voice adapters share (voice.cpp.in in builds with idle, and
// any adapter that has to refuse it). An engine may define `bool settled(const Voice&,
// const Shared&)` in its namespace: true once nothing can make its voice louder again
// (no excitation, burst or event still to come, controls latched), so it may go once
// its output has stayed below the project's idle threshold, relative to the note's own
// peak, for idle_cut::kHold blocks (idle_cut.hpp). Argument-dependent lookup finds it;
// an engine without one is never asked.
#pragma once
namespace sdk_settles {
/// Fallback used when a build omits the optional service.
struct Absent {};
/// @brief Resolve settled for retiring silent voices.
/// @return Computed absent for this operation.
template <class V, class S> Absent settled(const V&, const S&) { return Absent(); }
/// @brief Resolve make for retiring silent voices.
/// @return Reference into the active retiring silent voices state.
template <class T> T& make();
/// Compare the fields required for reuse under this profile.
template <class A, class B> struct same {
    static const bool value = false; /**< Word associated with the selected slot. */
};
/// Compare the fields required for reuse under this profile.
template <class A> struct same<A, A> {
    static const bool value = true; /**< Word associated with the selected slot. */
};
/// Compile-time dispatch for an optional callback with an exact signature.
template <class V, class S> struct has {
    /// Word associated with the selected slot.
    static const bool value = !same<decltype(settled(make<const V>(), make<const S>())), Absent>::value;
};
/// @brief Word associated with the selected slot.
/// @return Always false in this implementation.
inline bool value(Absent) { return false; }
/// @brief Word associated with the selected slot.
/// @param v Input to the current conversion.
/// @return Whether the value check succeeded.
template <class R> bool value(R v) { return static_cast<bool>(v); }
/// @brief Check the query condition for retiring silent voices.
/// @param voice Read-only v borrowed for this call.
/// @param state Read-only s borrowed for this call.
/// @return True when `value(settled(voice, state))`.
template <class V, class S> bool query(const V& voice, const S& state) { return value(settled(voice, state)); }
}
