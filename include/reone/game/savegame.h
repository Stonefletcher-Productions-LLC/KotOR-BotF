/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <functional>
#include <optional>
#include <string>

#include "reone/graphics/types.h"

#include "modulesnapshot.h"
#include "saveslotpublisher.h"
#include "savewidesnapshot.h"

namespace reone {
namespace game {

class Game;

enum class SaveKind {
    Manual,
    Quick,
    Auto,
    Developer,
    Checkpoint, // the area checkpoint (CO-OP_DESIGN.md "Party wipe"), slot kAreaCheckpointSlot
};

/** The "Area checkpoint" slot: written on every area entry, overwriting itself. */
constexpr uint32_t kAreaCheckpointSlot = 999999;

enum class SaveEligibilityReason {
    None,
    NoPlayableSession,
    ReconstructionIncomplete,
    NoModule,
    NoArea,
    NoPlayer,
    TransitionInProgress,
    SaveInProgress,
    NotStableExecutionPoint,
    InvalidSlot,
};

enum class SaveStatus {
    Accepted,
    Busy,
    NotAllowed,
    SnapshotFailure,
    SerializationFailure,
    PublicationFailure,
    DurableSuccess,
    DurableSuccessCleanupPending,
    Cancelled,
    InternalExecutionFailure,
};

struct SaveRequest {
    SaveKind kind {SaveKind::Manual};
    uint32_t slot {0};
    std::string displayName;
    bool captureScreenshot {true};
    uint64_t requestId {0};
};

/** Per-phase wall-clock timings for one save request, in milliseconds. */
struct SaveTimings {
    float captureMs {0.0f};         // main-thread snapshot and package capture
    float screenshotMs {0.0f};      // screenshot capture (part of captureMs)
    float moduleSnapshotMs {0.0f};  // active module snapshot (part of captureMs)
    float saveWideMs {0.0f};        // save-wide snapshot (part of captureMs)
    float prepareTargetMs {0.0f};   // target slot resolution and loose passthrough reads
    SaveSlotPublishTimings publish; // outer encode, write, verify, commit, cleanup
    float workerMs {0.0f};          // total worker/publish duration
    float adoptMs {0.0f};           // main-thread adoption and finalization
    bool async {false};             // true when publication ran on a worker thread
};

struct SaveResult {
    SaveStatus status {SaveStatus::NotAllowed};
    SaveEligibilityReason reason {SaveEligibilityReason::None};
    SaveSlotPublishError publicationError {SaveSlotPublishError::None};
    std::string message;
    std::optional<resource::SaveSlotDescriptor> publishedSlot;
    bool durable {false};
    bool cleanupPending {false};
    uint64_t requestId {0};
    SaveKind kind {SaveKind::Manual};
    uint32_t slot {0};
    std::string displayName;
    SaveTimings timings;
};

/** Narrow synchronous seams for deterministic orchestration tests. */
struct SaveOrchestrationSeams {
    std::function<ModuleSnapshotResult(const Game &, const std::string &)>
        captureModule;
    std::function<SaveWideSnapshotResult(const Game &, SaveMetadataInput)>
        captureSaveWide;
    std::function<SaveSlotPublishResult(SaveSlotPackageInput)> publish;
    std::function<std::optional<ByteBuffer>()> captureScreenshot;
    std::function<uint64_t()> timestamp;
    /** Test/diagnostic observer called once for each accepted request. */
    std::function<void(const SaveRequest &, const SaveResult &)> terminalResult;
};

/** Center-crop and nearest-resample a bottom-left-origin image to Screen.tga. */
ByteBuffer encodeSaveScreenshot(
    uint32_t width,
    uint32_t height,
    graphics::PixelFormat format,
    const ByteBuffer &pixels);

} // namespace game
} // namespace reone
