/// @file
/// @brief Experimental GUI-only preset pairs and project identity for unique AUX controllers.
#pragma once
#include <opxy/core/Span.hpp>
#include <opxy/core/Types.hpp>

namespace opxy {
namespace detail {
struct StorageAccess;
}
inline namespace v2 {
namespace track_control {
/// One registered instrument row. A zero count means there are no Shift fields.
struct ProjectRow {
    u32 engine;     ///< Engine ID in the selected pattern.
    u8 count;       ///< Number of mapped positions, up to eight.
    u8 choices[8];  ///< Zero for continuous, one for absent, otherwise enum size.
    u8 defaults[8]; ///< Unpacked initial field values.
};

/// Copy this identity while capturing a scene. Serialize only the public data.
/// The internal lifetime check belongs to this project and cannot be restored from disk.
class ProjectSelection {
public:
    u32 scene{};          ///< Current zero-based song scene.
    u32 hostPattern{};    ///< Current zero-based AUX pattern.
    u32 patterns[8]{};    ///< Zero-based physical instrument patterns.
    u32 filters[8]{};     ///< Current filter model IDs.
    ProjectRow rows[8]{}; ///< Current instrument schemas.
    /// @param other Another capture from the GUI.
    /// @return True across song scenes on the same uninterrupted AUX assignment.
    [[nodiscard]] bool sameAssignment(const ProjectSelection& other) const
    {
        return assignment_ && check_ && other.check_ && host_ == other.host_ &&
               assignment_ == other.assignment_ && generation_ == other.generation_;
    }

    /// GUI only. A renewed assignment may recover project data, never old edit rights.
    /// @param old Earlier GUI selection.
    /// @return True on return to the same project and host with a fresh assignment.
    [[nodiscard]] bool resumes(const ProjectSelection& old) const
    {
        return lifetime_ && lifetime_ == old.lifetime_ && host_ == old.host_ &&
               assignment_ != old.assignment_ && old.check_ && current();
    }
    /// Read-only indication of the stock project swap, never an authorization.
    /// @param old Earlier GUI selection.
    /// @return Whether the stock project generation changed.
    [[nodiscard]] bool generationChanged(const ProjectSelection& old) const
    {
        return generation_ != old.generation_;
    }

    /// @return Whether this selection is still current. GUI and control_save only. No file I/O.
    [[nodiscard]] bool current() const
    {
        return check_ && check_(*this);
    }

private:
    friend struct opxy::detail::StorageAccess;
    u32 host_{};       ///< AUX track index.
    u32 assignment_{}; ///< Lifetime of this continuous binding.
    u32 lifetime_{};   ///< GUI-local project identity, independent of temporary edit rights.
    u32 generation_{}; ///< Active project generation.
    /// GUI-side identity validator, never stored on disk.
    bool (*check_)(const ProjectSelection&){};
};

/// One pair of copies in the controller's registered namespace. No caller-supplied path.
struct PresetKey {
    u32 slot;          ///< Zero-based slot, 0 to 98.
    char bank[3];      ///< Two lowercase letters and a terminating zero.
    char extension[4]; ///< Three lowercase letters and a terminating zero.
};

/// Outcome of a synchronous GUI operation. A failed write may have reached disk.
enum class PresetResult : u8 {
    Ok,           ///< Completed. Writes also passed readback.
    Invalid,      ///< Invalid key, copy or buffer.
    Expired,      ///< No permission or changed assignment, project, scene or model.
    Busy,         ///< Already scanned or no outstanding save in this callback.
    Unavailable,  ///< Read-only open failed. Stock does not distinguish absent and inaccessible.
    TooLarge,     ///< File exceeds the destination range.
    IoError,      ///< Open, close or transfer failed.
    Changed,      ///< Pair changed since the save scan.
    VerifyFailed, ///< Stored bytes differ from the requested write.
};

/// Results for the two copies. Only inspect bytes from a successful read.
struct PresetPair {
    PresetResult status;    ///< Operation status. Check each copy even on success.
    PresetResult copies[2]; ///< Individual read outcomes.
    u32 bytes[2];           ///< Bytes read for each successful copy.
};

/// Read-only never creates files. Prepare may create empty files without truncation.
enum class PresetIntent : u8 {
    Read,    ///< Leave missing files untouched.
    Prepare, ///< Check both paths for a possible save.
};

/// One explicit user action per GUI control callback. No use from audio, draw or sequencer code.
class PresetStorage {
public:
    static constexpr u32 kLimit = 8192; ///< Maximum payload per copy in bytes.
    /// @param out Receives project and engine identities. Does not read any files.
    /// @return True when the snapshot can be used. May be called while muted.
    [[nodiscard]] bool capture(ProjectSelection& out) const
    {
        return capture_ && capture_(token_, out);
    }
    /// @param project Current controller identity from capture().
    /// @param key Slot and format owned by the controller.
    /// @param a,b Separate nonempty scratch buffers of equal capacity, up to 8 KiB each.
    /// @param intent Only Prepare permits a subsequent write in this callback.
    /// @return Completion and lengths. Validate the machine format before selecting either copy.
    [[nodiscard]] PresetPair scan(const ProjectSelection& project, PresetKey key, core::Span<u8> a,
                                  core::Span<u8> b, PresetIntent intent) const
    {
        return scan_ ? scan_(token_, project, key, a, b, intent)
                     : PresetPair{PresetResult::Expired, {}, {}};
    }
    /// @param project Identity used for the scan.
    /// @param copy Destination 0 or 1. The machine selects the inactive copy.
    /// @param data Replacement bytes, at most the scanned capacity. Borrowed only for this call.
    /// @return Completion after rechecking both files and reading back the destination.
    [[nodiscard]] PresetResult write(const ProjectSelection& project, u32 copy,
                                     core::Span<const u8> data) const
    {
        return write_ ? write_(token_, project, copy, data) : PresetResult::Expired;
    }

private:
    friend struct opxy::detail::StorageAccess;
    /// Controller callback lifetime.
    u32 token_{};
    /// Obtain one consistent assignment snapshot.
    bool (*capture_)(u32, ProjectSelection&){};
    /// Read both copies in this callback.
    PresetPair (*scan_)(u32, const ProjectSelection&, PresetKey, core::Span<u8>, core::Span<u8>,
                        PresetIntent){};
    /// Commit a prepared replacement.
    PresetResult (*write_)(u32, const ProjectSelection&, u32, core::Span<const u8>){};
};
} // namespace track_control
} // namespace v2
} // namespace opxy
