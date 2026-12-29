/// @file
/// @brief GUI entry points for stock voice screens and labels. Never called by audio.
#include "Stock.hpp"
#include "StockVoice.hpp"
using opxy::i32;
using opxy::u32;
using opxy::platform::stock;
namespace {
/// Stock Drumline M2 fallback when a custom screen is unavailable.
const u32 kDrumlinePage = 9;
/// Filter mode selection on the envelope page.
OPXY_STOCK_AT(kM2Toggle, 8400dfe0);
} // namespace
// The page the instrument page choice's M2 case shows for engine
// (stock_drumline_hooks.s): for a ready drumline-voice synth, its own M2 page
// while that is ready, else Drumline's (9, dbox_t2); 0 for stock's choice. Stock's
// M2 controls go on editing the track's words 8..11, which both pages show.
opxy::u32 sdkDrumlinePageChoice(opxy::u32 engine) __asm__("sdk_drumline_page_choice");
/// Select the active envelope screen for this engine.
/// @param engine Registered engine ID.
/// @return Ready page number, or zero to defer to stock.
opxy::u32 sdkDrumlinePageChoice(opxy::u32 engine)
{
    for (u32 i = 0; i < sdk_synth_control_count; ++i) {
        const opxy::platform::SynthControls& m = sdk_synth_controls[i];
        if (m.engine() == engine && !m.effect) {
            // An encoder click on M2 flips the page's toggle word; while it is set
            // stock goes on to its amp and filter envelope pages (24, 25), as it
            // does for Drumline, whose page also shows only while the word is 0.
            if (!synthExtras(m).stockDrumline || m.ready() != 1 ||
                *opxy::platform::at<const volatile u32>(kM2Toggle)) {
                return 0;
            }
            const u32 own = synthExtras(m).envelopePage ? synthExtras(m).envelopePage() : 0;
            return own ? own : kDrumlinePage;
        }
    }
    return 0;
}

// At startup on the GUI role, after every other screen (startup.cpp.in), each
// drumline-voice synth's own M2 page registers, taking a page slot no other holds.
// Not gated on the synth's ready(): that also needs its screen to have been built,
// which happens only once the page is first shown, never during startup.
void sdkStockVoiceStartup() __asm__("sdk_stock_voice_startup");
/// Register custom M2 pages after the primary screens.
void sdkStockVoiceStartup()
{
    for (u32 i = 0; i < sdk_synth_control_count; ++i) {
        const opxy::platform::SynthControls& m = sdk_synth_controls[i];
        if (!m.effect && synthExtras(m).stockDrumline && synthExtras(m).envelopeRegister) {
            synthExtras(m).envelopeRegister();
        }
    }
}

// For the compositor (sdk_screen_owned): 1 when page is a ready synth's own M2
// page, 2 when it is one whose synth is not ready, 0 when it is no M2 page.
int sdkStockVoicePageOwned(u32 page) __asm__("sdk_stock_voice_page_owned");
/// Check if a ready custom M2 page owns this screen.
/// @param page Page number to check.
/// @return One for a ready custom M2 page, otherwise zero.
int sdkStockVoicePageOwned(u32 page)
{
    if (!page) {
        return 0;
    }
    for (u32 i = 0; i < sdk_synth_control_count; ++i) {
        const opxy::platform::SynthControls& m = sdk_synth_controls[i];
        if (!m.effect && synthExtras(m).stockDrumline && synthExtras(m).envelopePage &&
            page == synthExtras(m).envelopePage()) {
            return m.ready() == 1 ? 1 : 2;
        }
    }
    return 0;
}

/// Whether stock's envelope page treats engine as a drum engine in filter mode
/// (stock_drumline_hooks.s): a ready drumline-voice synth is, as Drumline is, so
/// its filter envelope shows alone. Any other engine as a trackEnvelope kit's handler for
/// the same call says (drum_track_envelope.cpp, weak: 0 in a build without such a kit),
/// else as stock's 8d5b79f0 does.
/// @param engine Registered engine ID.
/// @return Nonzero for a kit with its own track envelope.
extern "C" opxy::u32 sdkTrackEnvelopeDrum(opxy::u32 engine) __asm__("sdk_track_envelope_drum")
    __attribute__((weak));
opxy::u32 sdkDrumlineEnvelopeClassify(opxy::u32 engine) __asm__("sdk_drumline_envelope_classify");
/// Classify both track-envelope kits and stock voices for the shared hook.
/// @param engine Registered engine ID.
/// @return Stock-compatible drum classification.
opxy::u32 sdkDrumlineEnvelopeClassify(opxy::u32 engine)
{
    for (u32 i = 0; i < sdk_synth_control_count; ++i) {
        const opxy::platform::SynthControls& m = sdk_synth_controls[i];
        if (m.engine() == engine && !m.effect && synthExtras(m).stockDrumline && m.ready() == 1) {
            return 1;
        }
    }
    if (sdkTrackEnvelopeDrum) {
        return sdkTrackEnvelopeDrum(engine);
    }
    return stock<u32(u32)>(OPXY_STOCK(8d5b79f0))(engine);
}

// The name stock drumline gives model's control: its per-model record (116 bytes
// from 0x8404ceec, the model's name then, at +96, its four controls' names).
const char* sdkDrumlineControlName(u32 model, u32 control) __asm__("sdk_drumline_control_name");
/// Resolve the model-specific encoder label.
/// @param model Stock family index below models.
/// @param control Zero-based model control, 0 to 3.
/// @return Stock title or null.
const char* sdkDrumlineControlName(u32 model, u32 control)
{
    if (model >= 11 || control >= 4) {
        return nullptr;
    }
    return *reinterpret_cast<const char* const*>(
        OPXY_STOCK(8404ceec) + 116 * static_cast<opxy::platform::Address>(model) + 96 +
        4 * static_cast<opxy::platform::Address>(control));
}

// The selected track's word at index as its pages show it: stock's displayed
// value 8d5ac9dc(project, track, index, 1), which is a held step's lock, else the
// live value while playing (its locks as they play) or the base value, so names
// chosen from it follow a locked model as the model's own value does.
opxy::i32 sdkDrumlineSelectedWord(u32 index) __asm__("sdk_drumline_selected_word");
/// Read the active GUI value including a held step lock.
/// @param index Zero-based control slot, 0 to 7.
/// @return Visible parameter word, or zero.
opxy::i32 sdkDrumlineSelectedWord(u32 index)
{
    return stock<i32(u32, u32, u32, u32)>(OPXY_STOCK(8d5ac9dc))(
        OPXY_STOCK(86bd027c), opxy::platform::selected_track(), index, 1);
}
