// The pattern_notes capability's pure part (pattern_notes.hpp): which pad note
// names which track and pattern on each page and track bank, which notes are
// not grid cells, which arrow control changes select which page or bank, the
// drum volume slider mapping, the keys page layout, and the mute flag toggle.
#include <cstdio>
#include <cstdlib>
#include "PatternNotes.hpp"

using namespace opxy;
namespace pn = opxy::platform::pattern_notes;
namespace pc = opxy::platform::pattern_cc;

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
bool taken(u32 note, u32 page, u32 expected_track, u32 expected_pattern) {
    u32 track = 0xffffffff, pattern = 0xffffffff;
    if (!pn::request_for(note, page, track, pattern)) return false;
    return track == expected_track && pattern == expected_pattern;
}
bool taken_bank(u32 note, u32 page, u32 bank, u32 expected_track, u32 expected_pattern) {
    u32 track = 0xffffffff, pattern = 0xffffffff;
    if (!pn::request_for_bank(note, page, bank, track, pattern)) return false;
    return track == expected_track && pattern == expected_pattern;
}
}

int main() {
    // Page 0: top-left is track 0, pattern 0; bottom-right is track 7, pattern 7.
    require(taken(81, 0, 0, 0), "note 81 on page 0 is not track 1 pattern 1");
    require(taken(88, 0, 7, 0), "note 88 on page 0 is not track 8 pattern 1");
    require(taken(11, 0, 0, 7), "note 11 on page 0 is not track 1 pattern 8");
    require(taken(18, 0, 7, 7), "note 18 on page 0 is not track 8 pattern 8");
    // Page 1: the same pads are patterns 9 to 16.
    require(taken(81, 1, 0, 8), "note 81 on page 1 is not track 1 pattern 9");
    require(taken(88, 1, 7, 8), "note 88 on page 1 is not track 8 pattern 9");
    require(taken(11, 1, 0, 15), "note 11 on page 1 is not track 1 pattern 16");
    require(taken(18, 1, 7, 15), "note 18 on page 1 is not track 8 pattern 16");
    // Every grid cell names its own column and row on both pages and banks.
    for (u32 bank = 0; bank < pn::kTrackBanks; ++bank)
        for (u32 page = 0; page < pn::kPages; ++page)
            for (u32 row = 0; row < 8; ++row)
                for (u32 column = 0; column < 8; ++column)
                    require(taken_bank((7 - row) * 10 + column + 11, page, bank,
                                       bank * 8 + column, page * 8 + row),
                            "a grid cell named the wrong pattern or track");
    // Bank 1 is tracks 9 to 16, in the same columns.
    require(taken_bank(81, 0, 1, 8, 0), "bank 1 top-left is not track 9 pattern 1");
    require(taken_bank(88, 0, 1, 15, 0), "bank 1 top-right is not track 16 pattern 1");
    require(taken_bank(11, 1, 1, 8, 15), "bank 1 bottom-left is not track 9 pattern 16");
    require(taken_bank(18, 1, 1, 15, 15), "bank 1 bottom-right is not track 16 pattern 16");
    {
        u32 track = 0x1234, pattern = 0x5678;
        require(!pn::request_for_bank(81, 0, pn::kTrackBanks, track, pattern),
                "an invalid bank was taken");
        require(track == 0x1234 && pattern == 0x5678, "an invalid bank wrote an output");
    }
    // Notes outside the grid and invalid pages take nothing and leave the
    // outputs alone.
    const u32 outside[] = {0, 10, 19, 20, 29, 79, 80, 89, 90, 91, 99, 100, 127};
    for (u32 page = 0; page < pn::kPages; ++page) {
        for (u32 note : outside) {
            u32 track = 0x1234, pattern = 0x5678;
            require(!pn::request_for(note, page, track, pattern), "a note outside the grid was taken");
            require(track == 0x1234 && pattern == 0x5678, "a refused note wrote an output");
        }
    }
    for (u32 page = pn::kPages; page < pn::kPages + 3; ++page) {
        u32 track = 0x1234, pattern = 0x5678;
        require(!pn::request_for(81, page, track, pattern), "an invalid page was taken");
        require(track == 0x1234 && pattern == 0x5678, "an invalid page wrote an output");
    }
    // Arrows: up selects page 0 (patterns 1 to 8) and down page 1 (patterns 9
    // to 16) on a press; a release (value 0) and every other control keep the
    // page.
    require(pn::page_after(pn::kArrowUp, 127, 1) == 0, "up arrow did not select page 0");
    require(pn::page_after(pn::kArrowDown, 127, 0) == 1, "down arrow did not select page 1");
    require(pn::page_after(pn::kArrowUp, 0, 0) == 0, "up arrow release changed the page");
    require(pn::page_after(pn::kArrowDown, 0, 1) == 1, "down arrow release changed the page");
    require(pn::page_after(93, 127, 0) == 0, "left arrow changed the page");
    require(pn::page_after(94, 127, 1) == 1, "right arrow changed the page");
    require(pn::page_after(95, 127, 0) == 0, "Session button changed the page");
    // Left and Right arrows select track banks 1 to 8 and 9 to 16; releases,
    // page arrows and every other control keep the bank.
    require(pn::bank_after(pn::kArrowRight, 127, 0) == 1, "right arrow did not select bank 1");
    require(pn::bank_after(pn::kArrowLeft, 127, 1) == 0, "left arrow did not select bank 0");
    require(pn::bank_after(pn::kArrowRight, 0, 0) == 0, "right arrow release changed the bank");
    require(pn::bank_after(pn::kArrowLeft, 0, 1) == 1, "left arrow release changed the bank");
    require(pn::bank_after(pn::kArrowUp, 127, 1) == 1, "up arrow changed the bank");
    require(pn::bank_after(pn::kArrowDown, 127, 0) == 0, "down arrow changed the bank");
    require(pn::bank_after(pn::kSession, 127, 1) == 1, "Session changed the bank");
    // Grid cells: column from units, row_up from tens (0 is the bottom row).
    for (u32 row = 0; row < 8; ++row)
        for (u32 column = 0; column < 8; ++column) {
            u32 c = 0xffffffff, r = 0xffffffff;
            require(pn::grid_cell((7 - row) * 10 + column + 11, c, r) && c == column && r == 7 - row,
                    "a grid cell named the wrong pad");
        }
    {
        u32 c = 1, r = 1;
        require(!pn::grid_cell(10, c, r) && !pn::grid_cell(89, c, r),
                "a note outside the grid was taken");
    }
    // Mode buttons: Session selects Pattern view on release from every mode;
    // the Drums/Scene button (96) selects Scene
    // mode, Keys selects Keys mode and User selects settings; releases and
    // every other control keep the mode.
    require(pn::mode_after(95, 127, pn::kModeKeys) == pn::kModeKeys,
            "Session press changed the mode");
    require(pn::mode_after(95, 127, pn::kModePatterns) == pn::kModePatterns,
            "Session press in Pattern view changed the mode");
    require(pn::mode_after(95, 127, pn::kModePerformance) == pn::kModePerformance,
            "Session press in Performance view changed the mode");
    require(pn::session_release_mode(pn::kModeKeys) == pn::kModePatterns,
            "Session release did not select Pattern view");
    require(pn::session_release_mode(pn::kModePatterns) == pn::kModePatterns,
            "Session release in Pattern view opened Performance mode");
    require(pn::session_release_mode(pn::kModePerformance) == pn::kModePatterns,
            "Session release in Performance mode did not return to Pattern view");
    require(pn::mode_after(96, 127, pn::kModePatterns) == pn::kModeScenes,
            "Drums did not select Scene mode");
    require(pn::mode_after(97, 127, pn::kModePatterns) == pn::kModeKeys,
            "Keys did not select Keys mode");
    require(pn::mode_after(98, 127, pn::kModePatterns) == pn::kModeSettings,
            "User did not select settings mode");
    require(pn::kScene == 96 && pn::kUser == 98 && pn::kModes == 5 &&
            pn::kModePerformance == 4,
            "mode constants moved");
    require(pn::mode_after(95, 0, pn::kModeKeys) == pn::kModeKeys,
            "Session release changed the mode");
    require(pn::mode_after(96, 0, pn::kModeKeys) == pn::kModeKeys,
            "Scene release changed the mode");
    require(pn::mode_after(97, 0, pn::kModePatterns) == pn::kModePatterns,
            "Keys release changed the mode");
    require(pn::mode_after(98, 0, pn::kModePatterns) == pn::kModePatterns,
            "User release changed the mode");
    // User settings layout: white keys on row_up 6, black keys directly above
    // their naturals on row_up 7, Brain top-right, chromatic and the seven modes
    // on row_up 5. Launch quantization is row_up 2 column 0 with new pattern
    // length next to it, scene launch quantization and scene order are row_up 2
    // columns 3 and 4.
    {
        static const u32 white[7] = {0, 2, 4, 5, 7, 9, 11};
        for (u32 c = 0; c < 7; ++c) {
            u32 pitch = 99;
            require(pn::settings_root_cell(c, 6, pitch) && pitch == white[c],
                    "a white key named the wrong pitch");
        }
        u32 pitch = 99;
        require(!pn::settings_root_cell(7, 6, pitch), "a cell right of the white keys was taken");
        static const u32 black_col[5] = {0, 1, 3, 4, 5};
        static const u32 black_pitch[5] = {1, 3, 6, 8, 10};
        for (u32 i = 0; i < 5; ++i) {
            require(pn::settings_root_cell(black_col[i], 7, pitch) && pitch == black_pitch[i],
                    "a black key named the wrong pitch");
        }
        require(!pn::settings_root_cell(2, 7, pitch) && !pn::settings_root_cell(6, 7, pitch) &&
                !pn::settings_root_cell(7, 7, pitch), "a gap in the black keys was taken");
        require(pn::settings_brain_cell(7, 7), "Brain is not top-right");
        require(!pn::settings_brain_cell(6, 7), "Brain was taken twice");
        require(pn::settings_custom_cell(0, 4), "custom is not below chromatic");
        require(!pn::settings_custom_cell(7, 6) && !pn::settings_custom_cell(7, 7) &&
                !pn::settings_custom_cell(6, 4),
                "custom moves or overlaps another pad");
        u32 slot = 99;
        for (u32 c = 1; c <= 7; ++c)
            require(pn::settings_custom_slot_cell(c, 4, slot) && slot == c - 1,
                    "a custom scale slot named the wrong slot");
        require(!pn::settings_custom_slot_cell(0, 4, slot) &&
                !pn::settings_custom_slot_cell(1, 5, slot) &&
                !pn::settings_custom_slot_cell(8, 4, slot),
                "a cell outside the custom scale slots was taken");
        static const u32 modes[8] = {0, 1, 4, 5, 6, 7, 2, 8};
        u32 scale = 99;
        for (u32 c = 0; c < 8; ++c)
            require(pn::settings_scale_cell(c, 5, scale) && scale == modes[c],
                    "a scale pad named the wrong scale");
        require(!pn::settings_scale_cell(0, 4, scale), "row 4 has a scale pad");
        require(pn::kSettingsGroupColumns == 2 && pn::kSettingsGroupRows == 3 &&
                pn::kSettingsGroups >= 3, "the 2x3 page-setting groups moved");
        require(pn::settings_quant_cell(0, 2) &&
                !pn::settings_quant_cell(1, 2) &&
                !pn::settings_quant_cell(0, 3), "the launch quantization button moved");
        require(pn::settings_new_pattern_length_cell(1, 2) &&
                !pn::settings_new_pattern_length_cell(0, 2) &&
                !pn::settings_new_pattern_length_cell(1, 1),
                "new pattern length is not next to launch quantization");
        require(pn::settings_long_press_cell(2, 2) &&
                !pn::settings_long_press_cell(1, 2) &&
                !pn::settings_long_press_cell(2, 3),
                "long press setting is not row 6 column 3");
        require(pn::settings_scene_quant_cell(3, 2) &&
                !pn::settings_scene_quant_cell(4, 2) &&
                !pn::settings_scene_quant_cell(0, 1),
                "scene launch quantization is not row 6 column 4");
        require(pn::settings_scene_order_cell(4, 2) &&
                !pn::settings_scene_order_cell(3, 2) &&
                !pn::settings_scene_order_cell(1, 1),
                "scene order is not row 6 column 5");
        // The old bottom-left Launch XY enable key and the old default Keys
        // layout pad at row 6 column 7 are gone.
        for (u32 row_up = 0; row_up < pn::kSettingsGroupRows; ++row_up)
            for (u32 column = 0; column < 8; ++column) {
                const bool known =
                    (column == 0 && row_up == 2) || (column == 1 && row_up == 2) ||
                    (column == 2 && row_up == 2) ||
                    (column == 3 && row_up == 2) || (column == 4 && row_up == 2);
                if (known) continue;
                require(!pn::settings_quant_cell(column, row_up) &&
                        !pn::settings_new_pattern_length_cell(column, row_up) &&
                        !pn::settings_long_press_cell(column, row_up) &&
                        !pn::settings_scene_quant_cell(column, row_up) &&
                        !pn::settings_scene_order_cell(column, row_up),
                        "a page-setting cell outside the controls has a control");
            }
    }
    // Scene mode pad mapping: bottom four rows show 32 scenes per page
    // (page * 32 + scene), descending starts scene 0 at row_up 3 and ascending
    // starts scene 0 at row_up 0; Left/Right step pages 0..3 and clamp. Top
    // four rows are the 32 song slots: row_up 7 is slot 0, row_up 4 is slot 31.
    {
        u32 scene = 99;
        require(pn::scene_for_pad(0, 3, pc::kSceneDescending, 0, scene) && scene == 0,
                "descending top-left is not scene 0");
        require(pn::scene_for_pad(7, 3, pc::kSceneDescending, 0, scene) && scene == 7,
                "descending top-right is not scene 7");
        require(pn::scene_for_pad(0, 2, pc::kSceneDescending, 0, scene) && scene == 8,
                "descending second row left is not scene 8");
        require(pn::scene_for_pad(0, 0, pc::kSceneDescending, 0, scene) && scene == 24,
                "descending bottom-left is not scene 24");
        require(pn::scene_for_pad(7, 0, pc::kSceneDescending, 0, scene) && scene == 31,
                "descending bottom-right is not scene 31");
        require(pn::scene_for_pad(0, 0, pc::kSceneAscending, 0, scene) && scene == 0,
                "ascending bottom-left is not scene 0");
        require(pn::scene_for_pad(7, 0, pc::kSceneAscending, 0, scene) && scene == 7,
                "ascending bottom-right is not scene 7");
        require(pn::scene_for_pad(0, 3, pc::kSceneAscending, 0, scene) && scene == 24,
                "ascending top-left is not scene 24");
        require(pn::scene_for_pad(7, 3, pc::kSceneAscending, 0, scene) && scene == 31,
                "ascending top-right is not scene 31");
        require(pn::scene_for_pad(0, 3, pc::kSceneDescending, 1, scene) && scene == 32,
                "page 1 top-left is not scene 32");
        require(pn::scene_for_pad(2, 3, pc::kSceneDescending, 3, scene) && scene == 98,
                "page 3 top third is not scene 98");
        require(!pn::scene_for_pad(8, 0, 0, 0, scene) &&
                !pn::scene_for_pad(0, 4, 0, 0, scene) &&
                !pn::scene_for_pad(0, 0, 2, 0, scene) &&
                !pn::scene_for_pad(0, 0, 0, 4, scene) &&
                !pn::scene_for_pad(3, 3, 0, 3, scene),
                "an invalid scene pad was taken");
        u32 page = pn::scene_page_step(0, 1);
        require(page == 1 && pn::scene_page_step(1, 1) == 2 &&
                pn::scene_page_step(2, 1) == 3 &&
                pn::scene_page_step(3, 1) == 3 &&
                pn::scene_page_step(0, -1) == 0 &&
                pn::scene_page_step(2, -1) == 1 &&
                pn::scene_page_step(1, 0) == 1,
                "scene page stepping or clamp is wrong");
        for (u32 order = 0; order < 2; ++order) {
            bool seen[64] = {};
            for (u32 row_up = 0; row_up < 4; ++row_up)
                for (u32 column = 0; column < 8; ++column) {
                    require(pn::scene_for_pad(column, row_up, order, 0, scene) &&
                                scene < 32,
                            "a scene pad named an out-of-range scene");
                    require(!seen[scene], "two scene pads named the same scene");
                    seen[scene] = true;
                }
        }
        u32 slot = 99;
        require(pn::song_slot_cell(0, 7, slot) && slot == 0 &&
                pn::song_slot_cell(7, 7, slot) && slot == 7 &&
                pn::song_slot_cell(0, 6, slot) && slot == 8 &&
                pn::song_slot_cell(0, 4, slot) && slot == 24 &&
                pn::song_slot_cell(7, 4, slot) && slot == 31 &&
                !pn::song_slot_cell(0, 3, slot) &&
                !pn::song_slot_cell(8, 7, slot),
                "song slot mapping is wrong");
        require(pn::scene_led_state(false, false) == 0 &&
                pn::scene_led_state(true, false) == 0,
                "an unused scene was lit");
        require(pn::scene_led_state(true, true) ==
                    (1u | pn::kLedSceneUsed | pn::kLedSceneCurrent) &&
                pn::scene_led_state(false, true) ==
                    (1u | pn::kLedSceneUsed),
                "a used scene has the wrong LED state");
        require(pn::kLedSongSlot == 512 && pn::kLedSongPlayhead == 1024 &&
                pn::kLedSongNext == 2048 && pn::kScenePageSize == 32 &&
                pn::kSceneUiPages == 4 && pn::kSceneSongSlots == 32,
                "scene/song LED or page constants moved");
    }
    require(pn::mode_after(91, 127, pn::kModePatterns) == pn::kModePatterns,
            "an arrow changed the mode");
    // Keys mode chromatic layout: root bottom-left, +1 semitone right, +5 up.
    require(pn::key_note_mask(0, 0, 0, pc::scale_mask(pc::kScaleChromatic)) == 48, "bottom-left is not root C");
    require(pn::key_note_mask(1, 0, 0, pc::scale_mask(pc::kScaleChromatic)) == 49, "right of root is not C#");
    require(pn::key_note_mask(0, 1, 0, pc::scale_mask(pc::kScaleChromatic)) == 53, "the row above is not a fourth");
    require(pn::key_note_mask(7, 0, 0, pc::scale_mask(pc::kScaleChromatic)) == 55, "the row end is not G");
    require(pn::key_note_mask(0, 0, 11, pc::scale_mask(pc::kScaleChromatic)) == 59, "root B is not 59");
    require(pn::key_note_mask(7, 7, 11, pc::scale_mask(pc::kScaleChromatic)) == 101, "top-right chromatic note moved");
    // Major and minor layouts move by scale degrees: +1 degree right, +3 degrees
    // up, so each row starts on the 4th scale degree above the root (C -> F).
    require(pn::key_note_mask(0, 0, 0, pc::scale_mask(pc::kScaleMajor)) == 48, "major root is not C");
    require(pn::key_note_mask(1, 0, 0, pc::scale_mask(pc::kScaleMajor)) == 50, "major next degree is not D");
    require(pn::key_note_mask(7, 0, 0, pc::scale_mask(pc::kScaleMajor)) == 60, "major octave is not C");
    require(pn::key_note_mask(0, 1, 0, pc::scale_mask(pc::kScaleMajor)) == 53, "major row above is not the fourth F");
    require(pn::key_note_mask(1, 0, 0, pc::scale_mask(pc::kScaleMinor)) == 50, "minor second is not D");
    require(pn::key_note_mask(2, 0, 0, pc::scale_mask(pc::kScaleMinor)) == 51, "minor third is not Eb");
    require(pn::key_note_mask(0, 1, 0, pc::scale_mask(pc::kScaleMinor)) == 53, "minor row above is not the fourth F");
    require(pn::key_note_mask(7, 7, 11, pc::scale_mask(pc::kScaleMinor)) == 107, "top-right minor note moved");
    // Brain's stored triple: parent root C, key D, major parent -> D dorian.
    {
        u32 root = 99, mask = 0, mode = 99;
        require(pn::brain_mode(0, 2, 0, root, mask, mode), "D dorian was rejected");
        require(root == 2 && mode == 1 && mask == 0x6adu, "D dorian has the wrong notes");
        require(pn::key_note_mask(0, 0, root, mask) == 50, "Brain D dorian root is not D");
        require(pn::key_note_mask(1, 0, root, mask) == 52, "Brain D dorian second is not E");
        require(pn::key_note_mask(2, 0, root, mask) == 53, "Brain D dorian third is not F");
        require(pn::key_note_mask(0, 1, root, mask) == 55, "Brain D dorian row above is not G");
        require(pn::brain_mode(0, 7, 0, root, mask, mode), "G mixolydian was rejected");
        require(root == 7 && mode == 4 && mask == 0x6b5u, "G mixolydian has the wrong notes");
        require(pn::brain_mode(0, 9, 0, root, mask, mode), "A aeolian was rejected");
        require(root == 9 && mode == 5 && mask == 0x5adu, "A aeolian has the wrong notes");
        require(pn::brain_mode(9, 11, 1, root, mask, mode), "minor-family mode was rejected");
        require(root == 11 && mode == 1, "minor-family mode index is wrong");
        require(!pn::brain_mode(0, 1, 0, root, mask, mode), "a key outside its parent was accepted");
    }
    // Octave shift: +/-12 semitones, clamped to MIDI range and mode range.
    require(pn::key_note_mask(0, 0, 0, pc::scale_mask(pc::kScaleMajor), 1) == 60, "octave up is not +12");
    require(pn::key_note_mask(0, 0, 0, pc::scale_mask(pc::kScaleMajor), -1) == 36, "octave down is not -12");
    require(pn::key_note_mask(7, 7, 11, pc::scale_mask(pc::kScaleMinor), 2) > 127u, "out-of-range note was accepted");
    require(pn::octave_after(pn::kArrowUp, 127, 0) == 1, "up arrow did not raise an octave");
    require(pn::octave_after(pn::kArrowDown, 127, 0) == -1, "down arrow did not lower an octave");
    require(pn::octave_after(pn::kArrowUp, 0, 0) == 0, "up arrow release changed the octave");
    require(pn::octave_after(pn::kArrowUp, 127, pn::kOctaveMax) == pn::kOctaveMax,
            "octave up passed its limit");
    require(pn::octave_after(pn::kArrowDown, 127, pn::kOctaveMin) == pn::kOctaveMin,
            "octave down passed its limit");
    // Each Keys track has its own octave; track 3 starts one octave down.
    require(pn::default_key_octave(pn::kDefaultOctaveTrack) == -1,
            "track 3 does not start an octave down");
    require(pn::default_key_octave(0) == 0 && pn::default_key_octave(1) == 0 &&
            pn::default_key_octave(3) == 0 && pn::default_key_octave(7) == 0,
            "a track other than track 3 changed its default octave");
    require(pn::pitch_in_mask(48, 0, pc::scale_mask(pc::kScaleMajor)),
            "C is not in C major");
    require(!pn::pitch_in_mask(49, 0, pc::scale_mask(pc::kScaleMajor)),
            "C# was accepted in C major");
    require(pn::pitch_in_mask(50, 2, 0x6adu), "D is not in D dorian");
    require(!pn::pitch_in_mask(51, 2, 0x6adu), "D# was accepted in D dorian");
    require(!pn::pitch_in_mask(48, 12, 0x0ab5u), "an invalid root was accepted");
    // Launchpad control CCs: the right column 19..89, arrows 91..94 and mode
    // buttons 95..98. Other CCs (including pattern_cc 108..123) pass through.
    for (u32 number = 19; number <= 89; number += 10) {
        require(pn::right_column_cc(number) && pn::launchpad_cc(number),
                "a right-column CC was not a Launchpad control");
    }
    require(!pn::right_column_cc(20) && !pn::launchpad_cc(20),
            "a non-column CC was taken as a Launchpad control");
    for (u32 number = 91; number <= 98; ++number)
        require(!pn::right_column_cc(number) && pn::launchpad_cc(number),
                "an arrow or mode CC was not a Launchpad control");
    require(!pn::launchpad_cc(18) && !pn::launchpad_cc(99) &&
            !pn::launchpad_cc(108) && !pn::launchpad_cc(123),
            "a non-Launchpad CC was consumed");
    // Pattern and Keys view track-column buttons: bars 1 to 4 are top four (89..59),
    // send 1/2 are 49/39, mixer is 29 and the purple scene save button is 19.
    for (u32 bars = 1; bars <= pn::kPatternLengthBars; ++bars) {
        u32 got = 99;
        require(pn::pattern_length_bar(99 - 10 * bars, got) && got == bars,
                "a track-column bar button selected the wrong length");
    }
    {
        u32 got = 99;
        require(!pn::pattern_length_bar(49, got) && !pn::pattern_length_bar(39, got),
                "a send button acted as a length button");
        require(pn::kPatternMixerCc == 29 && pn::kPatternSend1Cc == 49 &&
                pn::kPatternSend2Cc == 39 && pn::kPatternShiftPadCc == 19,
                "the track-column CC numbers are wrong");
    }
    // Fader buttons: send 1 (CC 49), send 2 (CC 39) and mixer (CC 29). A
    // press selects only its fader mode; a matching release ends it; other
    // releases and unrelated buttons do not change it. A send restore is
    // allowed only while the same project is still loaded.
    {
        require(pn::fader_mode_for_cc(49) == pn::kPatternSendModeFx1,
                "CC 49 is not the FX I send button");
        require(pn::fader_mode_for_cc(39) == pn::kPatternSendModeFx2,
                "CC 39 is not the FX II send button");
        require(pn::fader_mode_for_cc(29) == pn::kPatternSendModeVolume,
                "CC 29 is not the mixer button");
        require(pn::fader_mode_for_cc(19) == pn::kPatternSendModeOff &&
                pn::fader_mode_for_cc(89) == pn::kPatternSendModeOff,
                "a non-fader button selected a fader mode");
        require(pn::fader_toggle_after(pn::kPatternSendModeOff, 29) == pn::kPatternSendModeVolume,
                "mixer tap did not open volume faders");
        require(pn::fader_toggle_after(pn::kPatternSendModeVolume, 29) == pn::kPatternSendModeOff,
                "mixer tap did not close volume faders");
        require(pn::fader_toggle_after(pn::kPatternSendModeOff, 49) == pn::kPatternSendModeFx1 &&
                pn::fader_toggle_after(pn::kPatternSendModeFx1, 49) == pn::kPatternSendModeOff,
                "send 1 tap failed");
        require(pn::fader_toggle_after(pn::kPatternSendModeOff, 39) == pn::kPatternSendModeFx2 &&
                pn::fader_toggle_after(pn::kPatternSendModeFx2, 39) == pn::kPatternSendModeOff,
                "send 2 tap failed");
        require(pn::fader_toggle_after(pn::kPatternSendModeFx1, 39) == pn::kPatternSendModeFx2,
                "a second fader button did not switch page");
        require(pn::fader_toggle_after(pn::kPatternSendModeFx1, 19) == pn::kPatternSendModeFx1,
                "pattern select changed the fader page");
        require(pn::fader_restore_allowed(0x1000, 7, 0x1000, 7) &&
                !pn::fader_restore_allowed(0x2000, 7, 0x1000, 7) &&
                !pn::fader_restore_allowed(0x1000, 8, 0x1000, 7) &&
                !pn::fader_restore_allowed(0, 0, 0, 0),
                "send restore guard allowed a changed project or generation");
        require(pn::pattern_send_level_word(0) == 0 &&
                static_cast<u32>(pn::pattern_send_level_word(7)) == 0x7fffffffu,
                "send fader endpoints are not 0 and full scale");
        for (u32 level = 0; level < pn::kPatternSendLevels; ++level)
            require(pn::pattern_send_fader_row(
                        static_cast<u32>(pn::pattern_send_level_word(level))) == level,
                    "a send fader row did not round trip");
        require(pn::pattern_send_fader_row(0xffffffffu) == 7,
                "an above-full-scale send did not clamp to the top row");
        require(pn::pattern_send_fader_row(1) == 0,
                "a near-zero send did not map to the bottom row");
    }
    // Full-height volume faders: stock track parameter 41 uses all eight rows,
    // row_up 0 (bottom) is 0 gain (off), row_up 5 (third from top) is the stock
    // default volume and row_up 7 (top) is maximum volume. All eight rows round
    // trip through the linear Q31 values.
    {
        require(pn::kPatternVolumeParam == 41, "track volume parameter moved");
        require(pn::kPatternVolumeRowMute == 0, "volume off row is not the bottom row");
        require(pn::kPatternVolumeLevels == 8, "volume fader row count moved");
        require(pn::pattern_volume_level_word(0) == 0,
                "bottom volume row is not 0 gain");
        require(static_cast<u32>(pn::pattern_volume_level_word(5)) ==
                    static_cast<u32>((5ull * 0x7fffffffu) / 7u),
                "third row from the top is not its linear level");
        require(static_cast<u32>(pn::pattern_volume_level_word(1)) ==
                    static_cast<u32>(0x7fffffffu / 7u),
                "seventh row from the top is not one seventh");
        require(static_cast<u32>(pn::pattern_volume_level_word(7)) == 0x7fffffffu,
                "top volume row is not maximum volume");
        require(pn::pattern_volume_fader_row(0x5a6703dfu) == 5,
                "stock default volume is not on the third row from the top");
        for (u32 row_up = 0; row_up < pn::kPatternVolumeLevels; ++row_up)
            require(pn::pattern_volume_fader_row(
                        static_cast<u32>(pn::pattern_volume_level_word(row_up))) == row_up,
                    "a volume fader row did not round trip");
        require(pn::pattern_volume_fader_row(0) == 0,
                "a zero volume did not map to the bottom row");
        require(pn::pattern_volume_fader_row(1) == 0,
                "a near-zero volume did not map to the bottom row");
        require(pn::pattern_volume_fader_row(0xffffffffu) == 7,
                "an above-maximum volume did not clamp to the top row");
    }
    // Drum samples are MIDI 53 to 76 in a 6-column by 4-row box.
    for (u32 row = 0; row < pn::kDrumRows; ++row)
        for (u32 column = 0; column < pn::kDrumColumns; ++column) {
            u32 note = 0;
            require(pn::drum_cell(column, row, note) && note == 53 + row * 6 + column,
                    "a drum cell named the wrong note");
        }
    {
        u32 note = 0;
        require(!pn::drum_cell(6, 0, note) && !pn::drum_cell(0, 4, note),
                "a cell outside the drum box was taken");
    }
    // Performance mode: the 24 punch-in FX fill the bottom three rows in two
    // 4x3 groups: columns 0..3 are drum effects 53..64, columns 4..7 are
    // instrument effects 65..76, left to right and top row first.
    {
        bool seen[24] = {};
        for (u32 row_up = 0; row_up < pn::kPerformanceRows; ++row_up)
            for (u32 column = 0; column < 8; ++column) {
                u32 note = 0;
                require(pn::performance_cell(column, row_up, note),
                        "a performance cell was not taken");
                const bool instrument = column >= 4;
                const u32 expected = (instrument ? 65u : 53u) +
                    (pn::kPerformanceRows - 1u - row_up) * 4u +
                    (instrument ? column - 4u : column);
                require(note == expected, "a performance cell named the wrong note");
                require(!seen[note - 53], "two performance pads named the same note");
                seen[note - 53] = true;
            }
        for (u32 i = 0; i < 24; ++i)
            require(seen[i], "a performance effect was missing");
        u32 note = 0;
        require(pn::performance_cell(0, 2, note) && note == 53 &&
                pn::performance_cell(3, 2, note) && note == 56 &&
                pn::performance_cell(4, 2, note) && note == 65 &&
                pn::performance_cell(7, 2, note) && note == 68 &&
                pn::performance_cell(0, 0, note) && note == 61 &&
                pn::performance_cell(4, 0, note) && note == 73,
                "performance group order is wrong");
        require(!pn::performance_cell(0, 3, note) &&
                !pn::performance_cell(8, 0, note),
                "a pad outside the performance rows was taken");
        // The three rows above the punch-in FX are tape keys MIDI 53..76,
        // bottom row lowest, left to right.
        for (u32 row_up = 3; row_up < 6; ++row_up)
            for (u32 column = 0; column < 8; ++column) {
                u32 tape_note = 0;
                require(pn::performance_tape_cell(column, row_up, tape_note),
                        "a tape key cell was not taken");
                require(tape_note == 53u + (row_up - 3u) * 8u + column,
                        "a tape key cell named the wrong note");
                require(!pn::performance_cell(column, row_up, note),
                        "a tape key cell was taken as a punch effect");
            }
        require(pn::performance_tape_cell(0, 3, note) && note == 53 &&
                pn::performance_tape_cell(7, 3, note) && note == 60 &&
                pn::performance_tape_cell(0, 5, note) && note == 69 &&
                pn::performance_tape_cell(7, 5, note) && note == 76,
                "tape key order is wrong");
        require(!pn::performance_tape_cell(0, 2, note) &&
                !pn::performance_tape_cell(0, 6, note),
                "a pad outside the tape rows was taken as a tape key");
        // The top two rows set Send 1 (top row) or Send 2 (second row) to
        // maximum for tracks 1 to 8 while held.
        i32 send_word = 0;
        require(pn::performance_send_cell(0, 6, send_word) &&
                send_word == 0x7fffffff &&
                pn::performance_send_cell(7, 7, send_word) &&
                send_word == 0x7fffffff &&
                pn::performance_send_cell_track(7, 7, send_word) &&
                send_word == 0x7fffffff,
                "performance send rows named the wrong level");
        require(!pn::performance_send_cell(0, 5, send_word) &&
                !pn::performance_send_cell(0, 8, send_word),
                "a pad outside the send rows was taken as a send");
    }
    // Hybrid Keys layout: a 6x6 note grid at the bottom-left, dim amber Clear
    // notes and Clear parameters pads and the red Undo pad in column 7 (row_up
    // 4, 3 and 5), three green pitch bend pads in column 7 rows 6 to 8
    // (row_up 2 up, 1 center no-op, 0 down), the top-left arpeggiator page
    // (default) and filter page, with no top-left bar pads.
    // The arpeggiator page has toggle in column 1 row 1, hold in column 1 row
    // 2, rate down/up in column 2, type pads in column 3 and range pads in
    // column 4.
    {
        require(pn::kHybridGridColumns == 6 && pn::kHybridGridRows == 6,
                "the hybrid grid is not 6x6");
        for (u32 row_up = 0; row_up < 8; ++row_up)
            for (u32 column = 0; column < 8; ++column)
                require(pn::hybrid_grid_cell(column, row_up) ==
                            (column < 6 && row_up < 6),
                        "a hybrid grid cell is in the wrong place");
        bool up = false;
        require(pn::hybrid_bend_cell(6, 0, up) && !up,
                "the bottom hybrid pitch bend pad is not down");
        require(pn::hybrid_bend_cell(6, 2, up) && up,
                "the upper hybrid pitch bend pad is not up");
        require(!pn::hybrid_bend_cell(6, 1, up),
                "the middle pitch bend pad row must be inert");
        require(!pn::hybrid_bend_cell(5, 0, up) && !pn::hybrid_bend_cell(7, 0, up) &&
                !pn::hybrid_bend_cell(6, 3, up) &&
                !pn::hybrid_bend_cell(6, 4, up),
                "a cell outside the pitch bend pads was taken");
        require(pn::hybrid_arp_toggle_cell(0, 7) &&
                !pn::hybrid_arp_toggle_cell(1, 7) &&
                !pn::hybrid_arp_toggle_cell(0, 6),
                "the hybrid arpeggiator toggle moved");
        require(pn::hybrid_arp_hold_cell(0, 6) &&
                !pn::hybrid_arp_hold_cell(0, 7) &&
                !pn::hybrid_arp_hold_cell(1, 6),
                "the hybrid arpeggiator hold pad moved");
        struct ControlCell { u32 column, row_up; pn::ArpControl control; };
        const ControlCell controls[] = {
            {1, 7, pn::kArpRateUp}, {1, 6, pn::kArpRateDown},
            {2, 7, pn::kArpTypeUp}, {2, 6, pn::kArpTypeDown},
            {3, 7, pn::kArpOctaveUp}, {3, 6, pn::kArpOctaveDown}
        };
        for (const ControlCell& cell : controls) {
            pn::ArpControl control = pn::kArpControlCount;
            require(pn::hybrid_arp_control_cell(cell.column, cell.row_up, control) &&
                        control == cell.control,
                    "a hybrid arpeggiator step pad is in the wrong cell");
        }
        {
            pn::ArpControl control = pn::kArpControlCount;
            require(!pn::hybrid_arp_control_cell(0, 7, control) &&
                    !pn::hybrid_arp_control_cell(4, 6, control) &&
                    !pn::hybrid_arp_control_cell(1, 5, control) &&
                    !pn::hybrid_arp_control_cell(2, 0, control),
                    "a cell outside the hybrid arpeggiator step pads was taken");
        }
        // SNAPSHOT page: two 2x4 groups across rows 6 and 7, all eight columns.
        // The left group holds 7 parameter snapshots and a yellow modulator at
        // row_up 6 column 3; the right group holds 7 filter snapshots (tracks
        // 1..8 only) and a light blue-green modulator at row_up 6 column 7.
        require(pn::kSnapshotColumns == 4 && pn::kSnapshotRows == 2 &&
                pn::kSnapshotSlots == 7 && pn::kSnapshotFilterTracks == 8 &&
                pn::kSnapshotSynthParams == 8 &&
                pn::kSnapshotFilterBank == 0 && pn::kSnapshotParameterBank == 1,
                "snapshot geometry constants moved");
        require(pn::kLedSnapshotTransition == 2097152 &&
                pn::kLedSeqStep != pn::kLedSnapshotTransition &&
                pn::kLedSeqPlaying == 8 &&
                opxy::pattern_notes::kLedSnapshotTransition == 2097152,
                "transition or 64-step LED flag moved");
        u32 bank = 99, slot = 99;
        require(pn::hybrid_snapshot_cell(0, 7, bank, slot) &&
                bank == pn::kSnapshotParameterBank && slot == 0 &&
                pn::hybrid_snapshot_cell(3, 7, bank, slot) &&
                bank == pn::kSnapshotParameterBank && slot == 3 &&
                pn::hybrid_snapshot_cell(0, 6, bank, slot) &&
                bank == pn::kSnapshotParameterBank && slot == 4 &&
                pn::hybrid_snapshot_cell(2, 6, bank, slot) &&
                bank == pn::kSnapshotParameterBank && slot == 6 &&
                pn::hybrid_snapshot_cell(4, 7, bank, slot) &&
                bank == pn::kSnapshotFilterBank && slot == 0 &&
                pn::hybrid_snapshot_cell(7, 7, bank, slot) &&
                bank == pn::kSnapshotFilterBank && slot == 3 &&
                pn::hybrid_snapshot_cell(4, 6, bank, slot) &&
                bank == pn::kSnapshotFilterBank && slot == 4 &&
                pn::hybrid_snapshot_cell(6, 6, bank, slot) &&
                bank == pn::kSnapshotFilterBank && slot == 6 &&
                !pn::hybrid_snapshot_cell(3, 6, bank, slot) &&
                !pn::hybrid_snapshot_cell(7, 6, bank, slot) &&
                !pn::hybrid_snapshot_cell(0, 5, bank, slot) &&
                !pn::hybrid_snapshot_cell(8, 7, bank, slot) &&
                !pn::hybrid_snapshot_cell(8, 6, bank, slot) &&
                !pn::hybrid_snapshot_cell(0, 1, bank, slot),
                "a snapshot pad is in the wrong cell");
        require(pn::hybrid_snapshot_modulator_cell(3, 6, bank) &&
                bank == pn::kSnapshotParameterBank &&
                pn::hybrid_snapshot_modulator_cell(7, 6, bank) &&
                bank == pn::kSnapshotFilterBank &&
                !pn::hybrid_snapshot_modulator_cell(3, 7, bank) &&
                !pn::hybrid_snapshot_modulator_cell(7, 7, bank) &&
                !pn::hybrid_snapshot_modulator_cell(4, 6, bank) &&
                !pn::hybrid_snapshot_modulator_cell(3, 5, bank),
                "a snapshot modulator is in the wrong cell");
        require(pn::seq_page_bar(0, 7) == 1 && pn::seq_page_bar(0, 6) == 1 &&
                pn::seq_page_bar(0, 5) == 2 && pn::seq_page_bar(0, 4) == 2 &&
                pn::seq_page_bar(0, 3) == 3 && pn::seq_page_bar(0, 2) == 3 &&
                pn::seq_page_bar(0, 1) == 4 && pn::seq_page_bar(0, 0) == 4 &&
                pn::seq_page_bar(1, 7) == 5 && pn::seq_page_bar(1, 0) == 8 &&
                pn::seq_page_step(0, 7) == 0 && pn::seq_page_step(7, 7) == 7 &&
                pn::seq_page_step(0, 6) == 8 && pn::seq_page_step(7, 6) == 15 &&
                pn::seq_page_step(5, 5) == 5 && pn::seq_page_step(5, 4) == 13,
                "a 64-step page cell is in the wrong place");
        require(pn::keys_corner_step(pn::kKeysCornerArp, 1) ==
                    pn::kKeysCornerSnapshot &&
                pn::keys_corner_step(pn::kKeysCornerSnapshot, 1) ==
                    pn::kKeysCornerBars,
                "snapshot page corner mapping is wrong");
        require(pn::kFilterFirstParam == 16 && pn::kFilterParamCount == 4 &&
                pn::kFilterCutoffParam == 16 && pn::kFilterResonanceParam == 17 &&
                pn::kFilterEnvelopeParam == 18 && pn::kFilterKeyParam == 19,
                "filter snapshot parameter layout is wrong");
        require(pn::kMorphTickUs == 20000,
                "snapshot transition tick constant moved");
        require(pn::kLedSnapshotMorphA == 67108864 &&
                pn::kLedSnapshotMorphB == 134217728 &&
                pn::kLedSnapshotParameter == 32,
                "snapshot LED flags moved");
        require(pn::keys_corner_step(pn::kKeysCornerBars, 1) == pn::kKeysCornerArp &&
                pn::keys_corner_step(pn::kKeysCornerArp, 1) == pn::kKeysCornerSnapshot &&
                pn::keys_corner_step(pn::kKeysCornerSnapshot, 1) == pn::kKeysCornerBars &&
                pn::keys_corner_step(pn::kKeysCornerBars, -1) == pn::kKeysCornerSnapshot &&
                pn::keys_corner_step(pn::kKeysCornerSnapshot, -1) == pn::kKeysCornerArp &&
                pn::keys_corner_step(pn::kKeysCornerArp, -1) == pn::kKeysCornerBars &&
                pn::keys_corner_step(pn::kKeysCornerArp, 0) == pn::kKeysCornerArp &&
                pn::keys_corner_step(77, 1) == pn::kKeysCornerBars,
                "top-corner page stepping is wrong");
        require(pn::kRightModePrimary == 0 && pn::kRightModeRows == 1 &&
                pn::kRightModeTracks == 2 && pn::kPatternSeqCc == 69 &&
                pn::kPatternShiftPadCc == 19,
                "right-column mode or 64-step page constants moved");
        {
            u32 bar = 0;
            require(pn::hybrid_bar_cell(0, 7, bar) && bar == 1 &&
                    pn::hybrid_bar_cell(3, 7, bar) && bar == 4 &&
                    pn::hybrid_bar_cell(0, 6, bar) && bar == 5 &&
                    pn::hybrid_bar_cell(3, 6, bar) && bar == 8 &&
                    !pn::hybrid_bar_cell(4, 7, bar) &&
                    !pn::hybrid_bar_cell(4, 6, bar) &&
                    !pn::hybrid_bar_cell(7, 7, bar) &&
                    !pn::hybrid_bar_cell(8, 7, bar) &&
                    !pn::hybrid_bar_cell(0, 5, bar) &&
                    !pn::hybrid_bar_cell(0, 4, bar),
                    "bar-length page cells are wrong");
        }
        {
            struct ControlCell { u32 column, row_up; pn::ArpControl control; };
            (void)sizeof(ControlCell);
        }
        require(pn::hybrid_clear_notes_cell(5, 6) &&
                pn::hybrid_clear_params_cell(6, 6) &&
                pn::hybrid_double_cell(4, 6) &&
                pn::hybrid_undo_cell(6, 5) &&
                !pn::hybrid_undo_cell(6, 4) &&
                !pn::hybrid_undo_cell(6, 6) &&
                !pn::hybrid_undo_cell(5, 5) &&
                !pn::hybrid_clear_notes_cell(6, 4) &&
                !pn::hybrid_clear_params_cell(6, 3) &&
                !pn::hybrid_clear_notes_cell(6, 3) &&
                !pn::hybrid_clear_params_cell(6, 4) &&
                !pn::hybrid_clear_notes_cell(6, 6) &&
                !pn::hybrid_clear_params_cell(5, 6) &&
                !pn::hybrid_double_cell(5, 6) &&
                !pn::hybrid_double_cell(4, 7) &&
                !pn::hybrid_double_cell(5, 7) &&
                !pn::hybrid_double_cell(6, 7) &&
                !pn::hybrid_clear_notes_cell(4, 7) &&
                !pn::hybrid_clear_params_cell(4, 6),
                "the Clear, Double and Undo pads are in the wrong cells");
        require(pn::arp_step_index(0, pn::kArpSpeedChoices, false) == pn::kArpSpeedChoices - 1 &&
                pn::arp_step_index(0, pn::kArpSpeedChoices, true) == 1 &&
                pn::arp_step_index(pn::kArpSpeedChoices - 1, pn::kArpSpeedChoices, true) == 0 &&
                pn::arp_step_index(2, pn::kArpPatternChoices, false) == 1,
                "arpeggiator step direction or wrap is wrong");
        // Arpeggiator option words round trip for speed (9), pattern (6) and
        // range (4). The stock defaults put speed at index 2 and range at 0.
        const u32 arp_choices[3] = {pn::kArpSpeedChoices, pn::kArpPatternChoices,
                                    pn::kArpRangeChoices};
        for (u32 slot = 0; slot < 3; ++slot)
            for (u32 index = 0; index < arp_choices[slot]; ++index)
                require(pn::arp_option_index(
                            pn::arp_option_word(index, arp_choices[slot]),
                            arp_choices[slot]) == index,
                        "an arpeggiator option word did not round trip");
        require(pn::arp_option_index(static_cast<i32>(8000u << 16),
                                     pn::kArpSpeedChoices) == 2,
                "the default arpeggiator speed is not index 2");
        require(pn::arp_option_index(0, pn::kArpPatternChoices) == 0 &&
                pn::arp_option_index(0, pn::kArpRangeChoices) == 0,
                "the default arpeggiator pattern or range moved");
    }
    // Drum page velocity pads: a column of five green pads in column 7 rows
    // 1..5 (column 6, row_up 0..4), top = 127 maximum and bottom = 1 very low.
    {
        u32 level = 99;
        for (u32 row_up = 0; row_up < pn::kDrumVelocityPads; ++row_up)
            require(pn::drum_velocity_cell(6, row_up, level) && level == row_up,
                    "a drum velocity pad named the wrong level");
        require(!pn::drum_velocity_cell(5, 0, level) &&
                !pn::drum_velocity_cell(7, 1, level) &&
                !pn::drum_velocity_cell(6, 5, level) &&
                !pn::drum_velocity_cell(6, 7, level),
                "a cell outside the five drum velocity pads was taken");
        require(pn::drum_velocity_value(0) == 1 &&
                pn::drum_velocity_value(1) == 32 &&
                pn::drum_velocity_value(2) == 64 &&
                pn::drum_velocity_value(3) == 96 &&
                pn::drum_velocity_value(4) == 127,
                "drum velocity pads do not map top to bottom as 127..1");
        require(pn::kDrumVelocityDefaultLevel == 3 &&
                pn::drum_velocity_value(pn::kDrumVelocityDefaultLevel) == 96,
                "the default drum hit velocity is not 96");
        const u32 rows[pn::kDrumVelocityPads] = {0, 1, 4, 5, 7};
        for (u32 i = 0; i < pn::kDrumVelocityPads; ++i) {
            require(pn::drum_velocity_fader_row(i) == rows[i],
                    "a drum velocity column 8 row moved");
            require(pn::drum_velocity_level_for_row(rows[i]) == i,
                    "a drum velocity column 8 row did not map to its level");
        }
    }
    for (u32 row_up = 1; row_up < 4; ++row_up) {
        u32 note = 0;
        require(!pn::drum_cell(7, row_up, note) && !pn::volume_muted(note),
                "column 7 still holds drum pads");
    }
    require(pn::volume_muted(pn::kVolumeMutedDb) && !pn::volume_muted(0),
            "muted state is wrong");
    require(pn::key_note_mask(8, 0, 0, pc::scale_mask(pc::kScaleChromatic)) == 0xffffffffu, "a column outside was taken");
    require(pn::key_note_mask(0, 0, 12, pc::scale_mask(pc::kScaleChromatic)) == 0xffffffffu, "root brain is not a pitch class");
    require(!pc::valid_scale(pc::kScaleChoices), "a scale outside was accepted");
    require(pn::key_note_mask(0, 0, 0, 0x6adu, 0) == 48, "Brain mask root is not C");
    require(pn::key_note_mask(0, 0, 0, 0x0) == 48, "chromatic mask root is not C");
    // Custom masks can hold any number of scale notes, with root bit 0 on.
    require(pn::key_note_mask(0, 0, 0, 0x0001) == 48 &&
            pn::key_note_mask(1, 0, 0, 0x0001) == 60 &&
            pn::key_note_mask(0, 1, 0, 0x0001) == 84,
            "one-note custom mask did not repeat the root by octaves");
    require(pn::key_note_mask(0, 0, 0, 0x000b) == 48 &&
            pn::key_note_mask(1, 0, 0, 0x000b) == 49 &&
            pn::key_note_mask(2, 0, 0, 0x000b) == 51 &&
            pn::key_note_mask(3, 0, 0, 0x000b) == 60,
            "three-note custom mask did not follow its degrees");
    require(pn::key_note_mask(0, 0, 5, 0x0841) == 53 &&
            pn::key_note_mask(1, 0, 5, 0x0841) == 59 &&
            pn::key_note_mask(2, 0, 5, 0x0841) == 64,
            "sparse custom mask relative to root F is wrong");
    require(pn::key_note_mask(0, 0, 0, 0x0ffe) == 0xffffffffu,
            "a custom mask without the root bit was accepted");
    // Mute: bit 0x02 marks a muted track; toggling writes 2 or 0 as stock does.
    require(pn::is_muted(2) && pn::is_muted(3), "the mute bit was not read");
    require(!pn::is_muted(0) && !pn::is_muted(1), "a clear mute bit was read as muted");
    require(pn::mute_after(0) == 2 && pn::mute_after(1) == 2, "unmuted did not mute with 2");
    require(pn::mute_after(2) == 0 && pn::mute_after(3) == 0, "muted did not clear to 0");
    {
        require(pn::keys_velocity_value(0) == 16 &&
                pn::keys_velocity_value(3) == 64 &&
                pn::keys_velocity_value(7) == 127 &&
                pn::keys_velocity_value(9) == 127,
                "velocity column 8 levels are wrong");
    }
    std::printf("ok\n");
    return 0;
}
