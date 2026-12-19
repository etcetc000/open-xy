/// @file

#include "checkpoint_control.hpp"

/// @brief Check whether the active controller allows scene checkpoints.
/// @return Pointer into the storage used for scene snapshots and single-step undo.
extern "C" const opxy::platform::checkpoint::Support* sdk_checkpoint_control_support() {
    namespace cp = opxy::platform::checkpoint;
    static const cp::Support support = {cp::kept::save, cp::kept::matches, cp::kept::validate, cp::kept::load};
    return &support;
}
