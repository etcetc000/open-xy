/// @file

// Shared GUI dispatch; each extension owns its typed retained display instance.
#include "MasterProcessor.hpp"
namespace opxy { namespace platform { namespace master_processor {
/// @brief Retained output for the current repaint.
/// @param elapsed Time since the previous update.
void frame(i32 elapsed) { if(const auto* e=registration(visible_menu().type))e->display->frame(elapsed,visible_menu().values,visible_menu().shown); }
/// @brief Notify a GUI-only parameter reset.
/// @param slot Slot within the owning table.
void parameter_reset(u32 slot) {if(const auto* e=registration(visible_menu().type))e->display->parameterReset(slot);}
/// @brief Reset project during master-bus processing.
void reset_project() {for(u32 i=1;i<=max_processors;++i)if(const auto* e=registration(i))e->display->reset();}
}}}
