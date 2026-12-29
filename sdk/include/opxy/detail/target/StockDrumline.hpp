/// @file
/// @brief Device entry points and a silent host implementation for stock Drumline voices.
#pragma once
#include <opxy/synth/StockDrumline.hpp>

#if defined(__bfin__)
extern "C" {
void sdkDrumlineConstruct(opxy::stock_drumline::Voice*) __asm__("sdk_drumline_construct");
void sdkDrumlineStart(opxy::stock_drumline::Voice*) __asm__("sdk_drumline_start");
void sdkDrumlineNoteOff(opxy::stock_drumline::Voice*) __asm__("sdk_drumline_note_off");
void sdkDrumlineEnd(opxy::stock_drumline::Voice*) __asm__("sdk_drumline_end");
const char* sdkDrumlineControlName(opxy::u32, opxy::u32) __asm__("sdk_drumline_control_name");
opxy::i32 sdkDrumlineSelectedWord(opxy::u32) __asm__("sdk_drumline_selected_word");
void sdkDrumlineRender(opxy::stock_drumline::Voice*, const opxy::stock_drumline::Patch*, opxy::i32*,
                       const opxy::i32*, const opxy::u32*) __asm__("sdk_drumline_render");
}
namespace opxy {
namespace stock_drumline {
inline void construct(Voice& voice)
{
    sdkDrumlineConstruct(&voice);
}
inline void start(Voice& voice)
{
    sdkDrumlineStart(&voice);
}
inline void noteOff(Voice& voice)
{
    sdkDrumlineNoteOff(&voice);
}
inline void end(Voice& voice)
{
    sdkDrumlineEnd(&voice);
}
inline const char* controlName(u32 model, u32 control)
{
    return sdkDrumlineControlName(model, control);
}
inline i32 selectedWord(u32 index)
{
    return sdkDrumlineSelectedWord(index);
}
inline void render(Voice& voice, const Patch& patch, i32* output, const i32* parameters,
                   const u32* increments)
{
    sdkDrumlineRender(&voice, &patch, output, parameters, increments);
}
} // namespace stock_drumline
} // namespace opxy
#else
// Host builds: no firmware, so silence.
namespace opxy {
namespace stock_drumline {
inline void construct(Voice& voice)
{
    for (u32 i = 0; i < kObjectWords; ++i) {
        voice.words[i] = 0;
    }
}
inline void start(Voice& voice)
{
    (void)voice;
}
inline void noteOff(Voice& voice)
{
    (void)voice;
}
inline void end(Voice& voice)
{
    (void)voice;
}
inline const char* controlName(u32 model, u32 control)
{
    (void)model;
    (void)control;
    return nullptr;
}
inline i32 selectedWord(u32 index)
{
    (void)index;
    return 0;
}
inline void render(Voice& voice, const Patch& patch, i32* output, const i32* parameters,
                   const u32* increments)
{
    (void)voice;
    (void)patch;
    (void)parameters;
    (void)increments;
    for (u32 i = 0; i < block_frames; ++i) {
        output[i] = 0;
    }
}
} // namespace stock_drumline
} // namespace opxy
#endif
