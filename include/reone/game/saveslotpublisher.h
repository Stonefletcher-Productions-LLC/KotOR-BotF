/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "modulesnapshot.h"
#include "savewidesnapshot.h"
#include "reone/resource/saveworkingstate.h"

namespace reone {
namespace game {

enum class SaveSlotPublishError {
    None,
    InvalidInput,
    Busy,
    CompositionFailure,
    PackagingFailure,
    CandidateWriteFailure,
    CandidateValidationFailure,
    TransactionFailure,
    PublishedValidationFailure,
    ReopenFailure,
    CleanupFailure,
    RecoveryFailure,
};

/** Stable seams used by failure-injection tests and diagnostic harnesses. */
enum class SaveSlotPublishCheckpoint {
    AfterOuterPackaging,
    DuringCandidateWrite,
    BeforeCandidateValidation,
    AfterCandidateValidation,
    AfterTargetBackup,
    AfterTargetPublish,
    CorruptPublishedTarget,
    BeforeBackupCleanup,
};

using SaveSlotFailureInjector =
    std::function<bool(SaveSlotPublishCheckpoint checkpoint)>;

struct SaveSlotManifestEntry {
    std::string filename;
    uintmax_t size {0};
    std::string digest;
};

struct SaveSlotManifest {
    std::vector<SaveSlotManifestEntry> files;
    size_t outerResourceCount {0};
    size_t nestedModuleCount {0};
    resource::ResourceId activeModule;
    resource::GameID gameId {resource::GameID::KotOR};
    bool screenshotPresent {false};
};

struct SaveSlotPackageInput {
    std::shared_ptr<const resource::SaveWorkingState> committedWorkingState;
    /**
     * The current module's state. None for a save that holds no state for
     * the module it names, whose metadata carries AUTOSAVEPARAMS instead.
     */
    std::optional<SavedModuleSnapshot> currentModule;
    SaveWideSnapshot saveWide;
    resource::SaveSlotDescriptor target;
    std::optional<ByteBuffer> screenshot;

    /**
     * Explicit, already-discovered loose files which are safe to retain.
     * E3f never discovers or copies loose files from either source or target.
     */
    std::map<std::string, ByteBuffer> loosePassthrough;

    SaveSlotFailureInjector failureInjector;

    /** Test-only crash simulation: leave a valid marker and sibling artifacts. */
    bool leaveRecoveryStateOnInjectedFailure {false};
};

/**
 * Milliseconds a durable publication spent in each of its parts, in order.
 * Filled for a publication that reached a durable slot.
 */
struct SaveSlotPublishTimings {
    float validateInputMs {0.0f};   // the prepared input checked against itself
    float recoverMs {0.0f};         // an interrupted earlier transaction put right
    float encodeMs {0.0f};          // the outer archive composed and packaged
    float writeMs {0.0f};           // candidate files written, flushed and closed
    float verifyCandidateMs {0.0f}; // candidate files read back and validated
    float commitMs {0.0f};          // transaction markers and the directory renames
    float verifyPublishedMs {0.0f}; // the published slot reopened and validated
    float cleanupMs {0.0f};         // the backup and the marker removed

    float totalMs() const {
        return validateInputMs + recoverMs + encodeMs + writeMs +
               verifyCandidateMs + commitMs + verifyPublishedMs + cleanupMs;
    }
};

struct SaveSlotPublishResult {
    SaveSlotPublishError error {SaveSlotPublishError::None};
    std::string message;
    std::optional<resource::SaveSlotDescriptor> publishedSlot;
    std::shared_ptr<const resource::SaveWorkingState> committedWorkingState;
    SaveSlotManifest manifest;
    SaveSlotPublishTimings timings;
    bool durable {false};
    bool cleanupPending {false};

    explicit operator bool() const {
        return durable && static_cast<bool>(committedWorkingState);
    }
};

/**
 * Synchronous durable save-slot publisher.
 *
 * Snapshot capture, packaging, validation, publication, and runtime adoption
 * remain separate operations. This class mutates slot files only; it never
 * mutates Game, a runtime session, or the caller's committed state.
 * File streams are flushed and closed before validation. The current portable
 * stream abstraction does not claim a physical-device cache flush.
 *
 * A publication reads only its input, which it owns, and the immutable
 * committed state the input shares, so it may run on any one thread while the
 * simulation goes on (Game runs it on a worker). Publications of different
 * targets may overlap; a second one of the same target reports Busy.
 */
class SaveSlotPublisher {
public:
    SaveSlotPublishResult publish(SaveSlotPackageInput input) const noexcept;

    /** Recover one interrupted transaction identified by the target slot. */
    SaveSlotPublishResult recover(
        const resource::SaveSlotDescriptor &target) const noexcept;
};

} // namespace game
} // namespace reone
