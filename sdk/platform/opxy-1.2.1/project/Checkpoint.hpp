/// @file

#pragma once
#include <opxy/extension.hpp>

namespace opxy { namespace platform { namespace checkpoint {
/// Non-owning reference valid only while its project remains active.
struct PatternRef {
    u32 track, /**< Stock track index for this operation. */
        index; /**< Zero-based position within the valid prefix. */
};
/// Services the active firmware profile makes available.
struct Support {
    /// Dispatch save through the registration for scene snapshots and single-step undo.
    bool (*save)(u8*, u32&, u32, const PatternRef*, u32);
    /// Dispatch matches through the registration for scene snapshots and single-step undo.
    bool (*matches)(const u8*, u32, const PatternRef*, u32);
    /// Reject a snapshot that no longer matches the current project.
    bool (*validate)(const u8*, u32);
    /// Dispatch load through the registration for scene snapshots and single-step undo.
    void (*load)(const u8*, u32);
};
/// @brief Resolve support for scene snapshots and single-step undo.
/// @return Reference into the active scene snapshots and single-step undo state.
const Support& support();
/// @brief Check the sample engine condition for scene snapshots and single-step undo.
/// @return Layout identifier for this selection.
bool sample_engine(u32);
// GUI/controller role only, through the extension runtime's granted action.
void sync();
extensions::CheckpointResult command(extensions::CheckpointCommand);
}}}

namespace opxy { namespace platform { struct CheckpointBackend; }}
extern "C" const opxy::platform::CheckpointBackend* sdk_checkpoint_backend() __asm__("sdk_checkpoint_backend");
extern "C" const opxy::platform::checkpoint::Support* sdk_checkpoint_control_support() __asm__("sdk_checkpoint_control_support");
