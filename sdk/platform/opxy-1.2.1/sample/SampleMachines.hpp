/// @file

// The collection's sample machines as one generated table (SampleCallbacks.cpp)
// and the ownership lookup every sample hook uses.
#pragma once
#include <opxy/sample_engine.hpp>
#include "../drum/DrumMachines.hpp"

namespace opxy { namespace platform {
/// @brief Ask a fixed-size machine how many words the sample needs.
/// @param size Machine sizing callback.
/// @param sample Retained source sample.
/// @return Requested storage in 32-bit words, or zero to decline.
inline u32 size_analysis(u32 (*size)(const SampleView&), const SampleView& sample, u32) {
    return size(sample);
}
/// @brief Let a machine omit optional data when memory is limited.
/// @param size Machine sizing callback.
/// @param sample Retained source sample.
/// @param available Whole words still available within both limits.
/// @return Requested storage in 32-bit words, or zero to decline.
inline u32 size_analysis(u32 (*size)(const SampleView&, u32), const SampleView& sample, u32 available) {
    return size(sample, available);
}

// One sample machine: its identity, readiness check and declared callbacks.
// A callback a machine does not declare is null. The table holds the selected
// machines' rows, copied from their records at startup (MachineTables.cpp).
/// One sample machine: its identity, readiness check and declared callbacks.
struct SampleMachine {
    /// Absolute symbol: the engine ID, supplied at link time.
    const char* engine_id;
    /// Stock sample page, 2 or 7: what the machine is, never renumbered.
    u32 page;
    /// The producer has completed its update.
    int (*ready)();
    // padSettings
    /// Dispatch defaults through the registration for sample voice playback.
    PadSettings (*defaults)();
    /// Dispatch assign through the registration for sample voice playback.
    PadSettings (*assign)(const SampleAssignment*);
    // drumControls
    /// Control values captured for this callback.
    void (*control)(PadSettings*, const DrumControl*);
    /// Dispatch panel through the registration for sample voice playback.
    void (*panel)(PadSettings, const SampleRegion*, const i32*, DrumPanel*);
    // sampleAnalysis: one preparation at a time per machine
    /// Bytes of stock heap its cached analyses may hold.
    u32 analysis_budget;
    /// Dispatch analysis words through the registration for sample voice playback.
    u32 (*analysis_words)(const SampleView*, u32 available_words);
    /// Dispatch prepare begin through the registration for sample voice playback.
    u32 (*prepare_begin)(const SampleView*, u32*, u32);
    /// Dispatch prepare step through the registration for sample voice playback.
    u32 (*prepare_step)(u32, u32*);
    /// Dispatch prepared through the registration for sample voice playback.
    u32 (*prepared)(SampleAnalysis*);
    /// SliceTiming: source-frame clock for a frozen machine audition.
    void (*slice_clock)(const SampleSlice*, SampleSliceRate*);
    /// @brief Firmware machine number in the current selection.
    /// @return Engine in the representation used by sample voice playback.
    u32 engine() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(engine_id)); }
    /// Deliver Shift presses on encoders 1 and 4. Older files leave both options zero.
    u8 extra_shift_presses;
    /// Mask of unshifted clicks to deliver on release instead of press.
    u8 release_mask;
};
}}

extern "C" {
// The table startup builds from the selected machines' records (MachineTables.cpp).
/// @return Linker-supplied address for sample voice playback.
extern const opxy::platform::SampleMachine* sdk_sample_machines __asm__("sdk_sample_machines");
/// @return Linker-supplied address for sample voice playback.
extern opxy::u32 sdk_sample_machine_count __asm__("sdk_sample_machine_count");
// The machine registered as `engine`, when its stock record and name are still
// ours; null for stock, absent and conflicting registrations.
const opxy::platform::SampleMachine* sdk_sample_machine(opxy::u32 engine) __asm__("sdk_sample_machine");
// The stock engine a track's engine number plays as on the sampler pages (documented in SampleMachines.cpp).
opxy::u32 sdk_sample_alias(opxy::u32 engine) __asm__("sdk_sample_alias");
/// @brief Paste stock's copied pad onto a track's key.
/// @param track The track.
/// @param key The key.
/// @return Nonzero when something was pasted.
opxy::u32 sdk_sample_pad_paste(opxy::u32 track, opxy::u32 key) __asm__("sdk_sample_pad_paste");
// Each track's keyboard octave as last stored or looked up on the GUI
// (DrumControlsStock.cpp); audio maps drum notes with it instead of calling
// GUI project getters.
/// @return Linker-supplied address for sample voice playback.
extern volatile opxy::i32 sdk_track_octaves[8] __asm__("sdk_track_octaves");
}

namespace opxy { namespace platform {
/// @brief Resolve sample page for sample voice playback. A loadable engine has its page on the GUI processor
///     whether or not it is loaded, so stock treats its track and its samples the same.
/// @param engine Firmware engine assigned by this layout.
/// @return Sample page in the representation used by sample voice playback.
inline u32 sample_page(u32 engine) {
    const SampleMachine* m = sdk_sample_machine(engine);
    const u32 marks = !m && engine < 256 ? sdk_drum_possible[engine] : 0;
    return m ? m->page : marks & (kSampleKeys | kSampleOwn) ? 2 : marks & kSamplePads ? 7 : 0;
}
/// @brief Check the pad settings condition for sample voice playback.
/// @param engine Firmware engine assigned by this layout.
/// @return Whether the pad settings check succeeded.
inline bool pad_settings(u32 engine) {
    const SampleMachine* m = sdk_sample_machine(engine);
    return m && m->assign;
}
/// @brief Check the drum controls condition for sample voice playback.
/// @param engine Firmware engine assigned by this layout.
/// @return Whether the drum controls check succeeded.
inline bool drum_controls(u32 engine) {
    const SampleMachine* m = sdk_sample_machine(engine);
    return m && m->control;
}
/// @brief Check the sample analysis condition for sample voice playback.
/// @param engine Firmware engine assigned by this layout.
/// @return Whether the sample analysis check succeeded.
inline bool sample_analysis(u32 engine) {
    const SampleMachine* m = sdk_sample_machine(engine);
    return m && m->analysis_budget;
}
}}
