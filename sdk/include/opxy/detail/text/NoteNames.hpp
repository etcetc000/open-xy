/// @file

#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::text {
#ifdef OPXY_LINK_SDK_TABLES
extern const char note_names[2][12][3];
#else
/// Fixed storage for note names in note names.
static const char note_names[2][12][3] = {
#include <opxy/detail/text/note_names.inc>
};
#endif
} // namespace opxy::text
