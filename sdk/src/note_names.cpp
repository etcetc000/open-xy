#ifndef OPXY_LINK_SDK_TABLES
#define OPXY_LINK_SDK_TABLES
#endif
#include <opxy/detail/text/note_names.hpp>

namespace opxy::text {
const char note_names[2][12][3] = {
#include <opxy/detail/text/note_names.inc>
};
} // namespace opxy::text
