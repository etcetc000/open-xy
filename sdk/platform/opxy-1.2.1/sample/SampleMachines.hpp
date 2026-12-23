/// @file

// The collection's sample machines as one generated table (SampleCallbacks.cpp)
// and the ownership lookup every sample hook uses.
#pragma once
#include <opxy/sample_engine.hpp>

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
// Each track's keyboard octave as last stored or looked up on the GUI
// (DrumControlsStock.cpp); audio maps drum notes with it instead of calling
// GUI project getters.
/// @return Linker-supplied address for sample voice playback.
extern volatile opxy::i32 sdk_track_octaves[8] __asm__("sdk_track_octaves");
}

namespace opxy { namespace platform {
/// @brief Resolve sample page for sample voice playback.
/// @param engine Firmware engine assigned by this layout.
/// @return Sample page in the representation used by sample voice playback.
inline u32 sample_page(u32 engine) {
    const SampleMachine* m = sdk_sample_machine(engine);
    return m ? m->page : 0;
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
/// @brief Whether any registered machine of the collection analyzes samples.
/// @return Whether the any sample analysis check succeeded.
inline bool any_sample_analysis() {
    for (u32 i = 0; i < sdk_sample_machine_count; ++i)
        if (sdk_sample_machines[i].analysis_budget && sdk_sample_machines[i].ready() == 1) return true;
    return false;
}
}}
