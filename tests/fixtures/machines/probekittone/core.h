#pragma once
#include <opxy/audio.hpp>

namespace probekittone {
// ratio: the voice's tone offset as a Q16 rate ratio (opxy/tone.hpp), 65536 unmoved.
struct Voice { opxy::u32 phase, ratio; };
// State shared by every voice; empty when voices share nothing.
struct Shared {};
}
namespace probekittone {
void drum_defaults(opxy::u32 key, opxy::u8* model, opxy::u8* controls);
void drum_select(Voice&, Shared&, opxy::u32 owner, opxy::u32 model);
const char* model_name(opxy::u32 model);
const char* parameter_name(opxy::u32 model, opxy::u32 slot);
opxy::u32 parameter_count(opxy::u32 model);
}
