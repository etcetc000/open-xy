/// @file
// The third send (ThirdSend.cpp, docs/abi-1.2.1.md#third-send): its effect list, which
// third_send_table.cpp (generated) holds, and the entry points the shared aux controller
// handlers and the send pages reach it through.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {

/// An effect the third send can run: its effect ID, availability, list label, and default controls.
struct ThirdSendEffect {
    const char* id;    ///< Link-time effect ID (an absolute symbol for collection effects).
    int (*ready)();    ///< Availability check (null for stock's; unselected kit effects return 0).
    const char* label; ///< List label (1..15 printable characters).
    i32 defaults[8];   ///< Eight default controls in Q31.
    /// @brief Effect number decoded from `id`.
    /// @return Effect number.
    u32 number() const
    {
        return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(id));
    }
    /// @brief Whether this build includes the effect.
    /// @return True when present.
    bool available() const
    {
        return !ready || ready() == 1;
    }
};
/// Maximum number of effects in the third send list (`tooling.adapters.THIRD_SEND_LIMIT`).
const u32 kThirdSendLimit = 32;
/// Aux 5's track index (stock index 12; `docs/abi-1.2.1.md#third-send`).
const u32 kThirdSendTrack = static_cast<u32>(hardware::AuxId::ExternalAudio);
/// Track words holding the third send effect's eight controls; its shift row is word 36.
const u8 kThirdSendWords[8] = {4, 5, 6, 37, 49, 50, 53, 54};

/// Shared hook callbacks for the aux controller's sites, the send pages, and the mixer
/// (`AuxTracks.cpp`, `AuxMenu.cpp`, `SynthControls.cpp`, `MasterFilterStock.cpp`). Null in a
/// build without it.
struct ThirdSendHooks {
    i32 (*page)();                                ///< 8c08f540: page M1 shows on send, or -1.
    u32 (*key)(u32 controller, const u32* event); ///< 8c08fd30: always 0; stock goes on.
    u32 (*shiftTrack)(u32 controller, u32 track); ///< 8c08f610: 1 if Shift+track key taken.
    bool (*shiftM1)();                            ///< 8c08f6ec: true if Shift+M1 taken.
    u32 (*turn)(u32 controller, u32 encoder, u32 event); ///< 8c08fa14: 1 if encoder turn taken.
    u32 (*own)();                                        ///< Effect whose own page M1 shows, or 0.
    const char* (*title)(u32 index);                     ///< Stock FX page caption, or null.
    /// 8c093888, shared with the master processor: 1 when it took the mixer's turn.
    u32 (*mixerTurn)(void* controller, u32 position, const i32* event);
};
/// @brief Whether Aux 5 is currently on send (`ThirdSend.cpp`).
/// @return True while Aux 5's Input is on send.
bool thirdSendOnSend();
/// @brief Handle a mixer encoder turn for FX III (`ThirdSendMarks.cpp`).
/// @param controller Mixer controller object.
/// @param position Encoder position (0..3).
/// @param event Raw encoder event.
/// @return 1 when taken by the third send, 0 to pass to stock.
u32 thirdSendMixerTurn(void* controller, u32 position, const i32* event);
} // namespace platform
} // namespace opxy

extern "C" {
/// @return Active third-send hook table, or null when unlinked.
extern const opxy::platform::ThirdSendHooks* sdk_third_send __asm__("sdk_third_send");
/// @brief Register the third-send hook table at startup.
void sdkThirdSendStartup() __asm__("sdk_third_send_startup");
/// @return List of stock and collection effects available on the third send.
extern const opxy::platform::ThirdSendEffect
    sdk_third_send_effects[] __asm__("sdk_third_send_effects");
/// @return Number of entries in `sdk_third_send_effects`.
extern const opxy::u32 sdk_third_send_effect_count __asm__("sdk_third_send_effect_count");
/// @return Relocated effect record table address (`tooling/stock_tables.py`).
extern const opxy::u32 sdk_third_send_records __asm__("sdk_third_send_records");
/// @return Byte stride of each relocated effect record.
extern const opxy::u32 sdk_third_send_record_bytes __asm__("sdk_third_send_record_bytes");
/// @return Total number of relocated effect records.
extern const opxy::u32 sdk_third_send_record_count __asm__("sdk_third_send_record_count");
/// @return Maximum scratch buffer size an effect may request (`tooling/definitions.py`).
extern const opxy::u32 sdk_third_send_buffer_limit __asm__("sdk_third_send_buffer_limit");
}
