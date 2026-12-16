// The third send's capability (docs/extensions.md#third-send): Aux 5's Input gains a send
// position, above main out, on which the track runs every track's aux send through a send
// effect, as FX I and II run theirs. The SDK owns every firmware site: the audio path, the
// effect host, the effect's controls and saved choice, and stock's FX and Input pages on Aux 5.
// One extension per build supplies its controls: what Aux 5's gestures do while its Input is on
// send. On send the keyboard and the octave keys play the last instrument track, as they do
// on FX I and II. The send is always FX III: its list's title and FX page badge are the SDK's.
// Experimental and source-level, as the other extension interfaces.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace third_send {

// Aux 5's gestures while its Input is on send, on the main board (the aux controller).
const u32 shift_m1 = 0;         // Shift + M1, on any of the track's pages
const u32 shift_track_key = 1;  // Shift + Aux 5's track key
const u32 m1_again = 2;         // M1 while M1's page is already up (arriving on it shows the effect)
const u32 encoder1_press = 3;   // encoder 1's press while the Input page is up
const u32 track_key_again = 4;  // Aux 5's track key while Aux 5 is selected and M1's page is up
const u32 gesture_count = 5;

// The two pages M1 shows on send: the chosen effect's (its own page, or stock's FX page) and
// stock's Input page, whose first encoder leaves send.
const u32 effect_page = 0, input_page = 1;

// ---------------------------------------------------------------- the extension supplies this
struct Controls {
    // A gesture (above); true when it took it. A gesture it leaves goes on as it would without
    // the capability: to stock, or to the SDK's other owners on Aux 5 (live input's page, the
    // input monitor's choice). Null takes no gesture.
    bool (*gesture)(u32 gesture);
};

// ---------------------------------------------------------------- the SDK offers these
// Main board, from gesture() or any later GUI-side callback; each acts on the current project.
u32 effect_count();                  // the effects this build lists: stock's send effects, then the collection's
const char* effect_label(u32 index); // as FX I and II's list names it, or null past effect_count()
u32 chosen();                        // the chosen effect's index; 0 (stock's delay) until one is chosen
bool choose(u32 index);              // chooses it, its controls at their defaults, saved with the project
bool open_list();                    // stock's list of the effects, titled "fx III", on chosen(); a pick choose()s and shows effect_page
bool bypassed();                     // the send is off: the track returns silence
void bypass(bool on);                // saved with the project, beside the choice
u32 page();                          // effect_page or input_page
void show(u32 page);                 // M1's page on send, from its next frame

}}
