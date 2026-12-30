/// @file

// Stock OS 1.2.1 side of the analysis progress overlay: the GUI frame hook
// and the stock popup it shares with other notifications. GUI role only; no
// audio caller enters these. Device-only: the host fixture supplies doubles.
#include "SampleMachines.hpp"
#include "Stock.hpp"

extern "C" {
/// Check for releases of plain encoder clicks on the active drum page.
void sdk_sample_pad_clicks() __asm__("sdk_sample_pad_clicks");
/// @brief Service pending sample preparation and assignment notifications.
void sdk_sample_gui_tick() __asm__("sdk_sample_gui_tick");
/// @brief Refresh the preparation status while the sample page is visible.
/// @return Return value preserved from the original frame handler.
opxy::u32 sdk_sample_progress_frame(opxy::u32) __asm__("sdk_sample_progress_frame");
int sdk_sample_progress_context() __asm__("sdk_sample_progress_context");
int sdk_sample_popup_active() __asm__("sdk_sample_popup_active");
int sdk_sample_popup_matches(const char*, unsigned) __asm__("sdk_sample_popup_matches");
void sdk_sample_popup_publish(const char*, unsigned) __asm__("sdk_sample_popup_publish");
}

namespace {
/// Local name for `__UINT32_TYPE__` in sample audition and loading feedback.
using opxy::u32;
using namespace opxy::platform;
/// @brief Size of the payload in bytes.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for sample audition and loading feedback.
const volatile unsigned char* bytes(u32 address) { return reinterpret_cast<const volatile unsigned char*>(address); }
/// Bytes: shown, persistent.
OPXY_STOCK_AT(kPopupState, 840579dc);
/// Stock string: +4 inline data or pointer, +20 size, +24 capacity.
OPXY_STOCK_AT(kPopupText, 84eb5bc4);
}

/// @brief 8d51ea08: once per GUI frame, before stock draws it.
/// @param frame Display or processing frame owned by the caller.
/// @return Return value preserved from the original frame handler.
u32 sdk_sample_progress_frame(u32 frame) {
    sdk_sample_gui_tick();
    sdk_sample_pad_clicks();
    return stock<u32(u32)>(OPXY_STOCK(8d5213f4))(frame);
}
/// @brief Only an analysis machine on the selected track, outside the sample browser, may notify.
/// @return Context used to associate the popup with its active sample.
int sdk_sample_progress_context() {
    if (word(kScreen) == kSampleBrowserScreen) return 0;
    const u32 track = byte(kSelectedTrack);
    return track < kTracks && sample_analysis(track_engine(track));
}
/// @brief Check whether the current notification belongs to sample preparation.
/// @return Whether the progress popup is currently visible.
int sdk_sample_popup_active() { return stock<int()>(OPXY_STOCK(8d5492b0))(); }
/// @brief A shared popup is ours only while it shows exactly our last text, transiently.
/// @return Whether the popup belongs to the supplied sample operation.
int sdk_sample_popup_matches(const char* text, unsigned length) {
    const volatile unsigned char* state = bytes(kPopupState);
    if (state[0] != 1 || state[1] != 0) return 0;
    const u32 capacity = word(kPopupText + 24);
    if (word(kPopupText + 20) != length || capacity < length) return 0;
    const volatile unsigned char* current =
        capacity < 16 ? bytes(kPopupText + 4) : reinterpret_cast<const volatile unsigned char*>(word(kPopupText + 4));
    if (!current) return 0;
    for (unsigned i = 0; i <= length; ++i)
        if (current[i] != static_cast<unsigned char>(text[i])) return 0;
    return 1;
}
/// @brief Stock takes the duration as binary32 bits in its fourth argument; no floating point here.
void sdk_sample_popup_publish(const char* text, unsigned seconds_bits) {
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(text, 1, 0, seconds_bits);
}
