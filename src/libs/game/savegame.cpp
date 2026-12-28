/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/game.h"
#include "reone/game/coopsession.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>

#include "reone/game/object/module.h"
#include "reone/game/portraits.h"
#include "reone/game/savedgame.h"
#include "reone/graphics/context.h"
#include "reone/graphics/format/tgawriter.h"
#include "reone/resource/director.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/parser/gff/are.h"
#include "reone/resource/parser/gff/ifo.h"
#include "reone/resource/parser/gff/nfo.h"
#include "reone/system/exception/validation.h"
#include "reone/system/fileutil.h"
#include "reone/system/frameperf.h"
#include "reone/system/logger.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/fileinput.h"
#include "reone/system/threadpool.h"

namespace reone {
namespace game {

namespace {

/**
 * A co-op host's module snapshot leaves out what co-op adds to the world:
 * stand-ins are removed and scaled enemies carry their base hit points while
 * it is taken (CoopSession::beginModuleSnapshot). No session: nothing.
 */
class CoopSnapshotScope {
public:
    explicit CoopSnapshotScope(CoopSession *coop) :
        _coop(coop) {
        if (_coop) {
            _coop->beginModuleSnapshot();
        }
    }
    ~CoopSnapshotScope() { end(); }
    void end() {
        if (_coop) {
            _coop->endModuleSnapshot();
            _coop = nullptr;
        }
    }

private:
    CoopSession *_coop;
};

} // namespace

ByteBuffer encodeSaveScreenshot(
    uint32_t width,
    uint32_t height,
    graphics::PixelFormat format,
    const ByteBuffer &pixels) {
    size_t channels;
    bool bgr = false;
    // A scene drawn with HDR effects (some areas' lighting) keeps its output
    // in a float target; its pixels read back as 32-bit floats (the engine
    // keeps every 16F texture's CPU copy as GL_FLOAT), 0..1 on screen.
    bool floats = false;
    switch (format) {
    case graphics::PixelFormat::RGB8: channels = 3; break;
    case graphics::PixelFormat::BGR8: channels = 3; bgr = true; break;
    case graphics::PixelFormat::RGBA8: channels = 4; break;
    case graphics::PixelFormat::BGRA8: channels = 4; bgr = true; break;
    case graphics::PixelFormat::RGB16F: channels = 3; floats = true; break;
    case graphics::PixelFormat::RGBA16F: channels = 4; floats = true; break;
    default:
        throw ValidationException("save screenshot source must be 8-bit or float RGB(A)");
    }
    const size_t channelBytes = floats ? sizeof(float) : 1;
    if (width == 0 || height == 0 ||
        static_cast<uint64_t>(width) * height * channels * channelBytes != pixels.size()) {
        throw ValidationException("save screenshot source dimensions do not match its pixels");
    }

    constexpr uint32_t kPreviewSize = 256;
    const uint32_t crop = std::min(width, height);
    const uint32_t cropX = (width - crop) / 2;
    const uint32_t cropY = (height - crop) / 2;
    ByteBuffer preview(static_cast<size_t>(kPreviewSize) * kPreviewSize * 3);
    for (uint32_t y = 0; y < kPreviewSize; ++y) {
        const uint32_t sourceY = cropY + static_cast<uint32_t>(
            (static_cast<uint64_t>(2 * y + 1) * crop) / (2 * kPreviewSize));
        for (uint32_t x = 0; x < kPreviewSize; ++x) {
            const uint32_t sourceX = cropX + static_cast<uint32_t>(
                (static_cast<uint64_t>(2 * x + 1) * crop) / (2 * kPreviewSize));
            const size_t source =
                (static_cast<size_t>(sourceY) * width + sourceX) * channels;
            const size_t target =
                (static_cast<size_t>(y) * kPreviewSize + x) * 3;
            auto channel = [&](size_t index) -> char {
                if (!floats) {
                    return pixels[source + index];
                }
                float stored;
                std::memcpy(&stored, &pixels[(source + index) * sizeof(float)], sizeof(float));
                const float value = std::isfinite(stored) ? std::clamp(stored, 0.0f, 1.0f) : 0.0f;
                return static_cast<char>(static_cast<uint8_t>(std::lround(value * 255.0f)));
            };
            preview[target] = channel(bgr ? 2 : 0);
            preview[target + 1] = channel(1);
            preview[target + 2] = channel(bgr ? 0 : 2);
        }
    }
    return graphics::TgaWriter(
               kPreviewSize, kPreviewSize, graphics::PixelFormat::RGB8,
               std::move(preview), graphics::TgaOrigin::BottomLeft)
        .toBytes();
}

std::optional<ByteBuffer> Game::captureSaveScreenshot() {
    if (!_lastRenderedSceneOutput) {
        return std::nullopt;
    }
    auto &texture = *_lastRenderedSceneOutput;
    // Texture readback operates on the currently bound GL texture. The prior
    // frame's GUI rendering leaves an unrelated texture bound, so explicitly
    // bind the retained clean scene output before transferring its pixels.
    _services.graphics.context.bindTexture(texture);
    texture.flushGPUToCPU();
    if (texture.layers().empty() || !texture.layers().front().pixels) {
        return std::nullopt;
    }
    return encodeSaveScreenshot(
        static_cast<uint32_t>(texture.width()),
        static_cast<uint32_t>(texture.height()),
        texture.pixelFormat(), *texture.layers().front().pixels);
}

namespace {

constexpr uint32_t kQuickSaveSlot = 0;
constexpr uint32_t kAutoSaveSlot = 1;
// Played time after the last save or load before an autosave is due.
constexpr double kAutosaveIntervalSeconds = 15.0 * 60.0;
constexpr uint32_t kMaxSemanticSlot = 999999;
constexpr uint64_t kFileTimeEpochOffset = 116444736000000000ULL;
constexpr uint64_t kFileTimeTicksPerSecond = 10000000ULL;
constexpr int64_t kSecondsPerMinute = 60;
constexpr int64_t kSecondsPerHour = 3600;
constexpr int64_t kSecondsPerDay = 86400;

// The days from 1 January 1970 to a date in the proleptic Gregorian calendar.
int64_t daysFromCivil(int64_t year, int64_t month, int64_t day) {
    static constexpr int64_t kDaysFromMarchOfYear0To1970 = 719468;
    static constexpr int64_t kDaysPerEra = 146097;
    // Years counted from March, so a leap day ends the year.
    year -= month <= 2 ? 1 : 0;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const int64_t yearOfEra = year - era * 400;
    const int64_t dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * kDaysPerEra + dayOfEra - kDaysFromMarchOfYear0To1970;
}

// A save's timestamp holds local time. It is counted in 64 bits from the
// calendar fields of the local time; when the local time can't be had, from
// the time in UTC.
uint64_t currentFileTime() {
    auto now = std::chrono::system_clock::now();
    auto seconds = std::chrono::time_point_cast<std::chrono::seconds>(now);
    auto subsecondTicks = std::chrono::duration_cast<
        std::chrono::duration<uint64_t, std::ratio<1, kFileTimeTicksPerSecond>>>(now - seconds);
    auto time = std::chrono::system_clock::to_time_t(now);
    std::tm local {};
#ifdef _WIN32
    const bool converted = localtime_s(&local, &time) == 0;
#else
    const bool converted = localtime_r(&time, &local) != nullptr;
#endif
    const int64_t localSeconds = converted
                                     ? daysFromCivil(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * kSecondsPerDay +
                                           local.tm_hour * kSecondsPerHour + local.tm_min * kSecondsPerMinute + local.tm_sec
                                     : static_cast<int64_t>(time);
    return kFileTimeEpochOffset +
           static_cast<uint64_t>(localSeconds) * kFileTimeTicksPerSecond +
           subsecondTicks.count();
}

std::string safeDisplayName(std::string name, uint32_t slot) {
    if (name.empty()) {
        name = "Game" + std::to_string(slot);
    }
    for (char &ch : name) {
        auto uch = static_cast<unsigned char>(ch);
        if (uch < 32 || std::string_view("<>:\"/\\|?*").find(ch) !=
                            std::string_view::npos) {
            ch = '_';
        }
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
        name.pop_back();
    }
    if (name.empty()) {
        name = "Game" + std::to_string(slot);
    }
    if (name.size() > 64) {
        name.resize(64);
    }
    return name;
}

bool isManagedLooseFile(std::string name) {
    boost::to_lower(name);
    static const std::set<std::string> managed {
        "savegame.sav", "globalvars.res", "partytable.res", "savenfo.res",
        "screen.tga", "pifo.ifo"};
    return managed.count(name) != 0 || name.find(".save-") != std::string::npos;
}

ByteBuffer readLooseFile(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) {
        throw std::runtime_error("Unable to open loose save resource: " + path.string());
    }
    auto end = stream.tellg();
    if (end < 0) {
        throw std::runtime_error("Unable to size loose save resource: " + path.string());
    }
    ByteBuffer result(static_cast<size_t>(end));
    stream.seekg(0, std::ios::beg);
    if (!result.empty() &&
        !stream.read(reinterpret_cast<char *>(result.data()), result.size())) {
        throw std::runtime_error("Unable to read loose save resource: " + path.string());
    }
    return result;
}

const char *saveStatusName(SaveStatus status) {
    switch (status) {
    case SaveStatus::Accepted: return "Accepted";
    case SaveStatus::Busy: return "Busy";
    case SaveStatus::NotAllowed: return "NotAllowed";
    case SaveStatus::SnapshotFailure: return "SnapshotFailure";
    case SaveStatus::SerializationFailure: return "SerializationFailure";
    case SaveStatus::PublicationFailure: return "PublicationFailure";
    case SaveStatus::DurableSuccess: return "DurableSuccess";
    case SaveStatus::DurableSuccessCleanupPending:
        return "DurableSuccessCleanupPending";
    case SaveStatus::Cancelled: return "Cancelled";
    case SaveStatus::InternalExecutionFailure:
        return "InternalExecutionFailure";
    }
    return "Unknown";
}

const char *saveKindName(SaveKind kind) {
    switch (kind) {
    case SaveKind::Manual: return "Manual";
    case SaveKind::Quick: return "Quick";
    case SaveKind::Auto: return "Auto";
    case SaveKind::Developer: return "Developer";
    case SaveKind::Checkpoint: return "Checkpoint";
    }
    return "Unknown";
}

float elapsedMillis(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<float, std::milli>(
               std::chrono::steady_clock::now() - start)
        .count();
}

std::string formatSaveTimings(const SaveTimings &timings) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(1)
        << "mode=" << (timings.async ? "async" : "sync")
        << " capture=" << timings.captureMs << "ms"
        << " (screen=" << timings.screenshotMs << "ms"
        << " module=" << timings.moduleSnapshotMs << "ms"
        << " wide=" << timings.saveWideMs << "ms)"
        << " worker=" << timings.workerMs << "ms"
        << " (prep=" << timings.prepareTargetMs << "ms"
        << " validate=" << timings.publish.validateInputMs << "ms"
        << " recover=" << timings.publish.recoverMs << "ms"
        << " encode=" << timings.publish.encodeMs << "ms"
        << " write=" << timings.publish.writeMs << "ms"
        << " verifyCand=" << timings.publish.verifyCandidateMs << "ms"
        << " commit=" << timings.publish.commitMs << "ms"
        << " verifyPub=" << timings.publish.verifyPublishedMs << "ms"
        << " cleanup=" << timings.publish.cleanupMs << "ms)"
        << " adopt=" << timings.adoptMs << "ms";
    return out.str();
}

std::optional<uint32_t> parseSaveSlotPrefix(const std::string &name) {
    if (name.size() < 6 ||
        !std::all_of(name.begin(), name.begin() + 6,
                     [](unsigned char ch) { return std::isdigit(ch) != 0; }) ||
        (name.size() > 6 && name[6] != ' ')) {
        return std::nullopt;
    }
    try {
        auto value = std::stoul(name.substr(0, 6));
        if (value > kMaxSemanticSlot) {
            return std::nullopt;
        }
        return static_cast<uint32_t>(value);
    } catch (const std::exception &) {
        return std::nullopt;
    }
}

bool isCompleteSaveSlotDirectory(const std::filesystem::path &directory) {
    auto archive = directory / "SAVEGAME.sav";
    auto nfoPath = directory / "savenfo.res";
    if (!std::filesystem::is_regular_file(archive) ||
        !std::filesystem::is_regular_file(nfoPath)) {
        return false;
    }
    try {
        FileInputStream nfoStream(nfoPath);
        resource::GffReader reader(nfoStream);
        reader.load();
        (void)resource::parseNFO(*reader.root());
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

resource::SaveSlotDescriptor resolveSaveTarget(
    const std::filesystem::path &gamePath,
    const SaveRequest &request) {
    std::ostringstream prefix;
    prefix << std::setw(6) << std::setfill('0') << request.slot;
    auto saves = savedGamesDirectory(gamePath);
    // A save keeps the user-entered title in SAVEGAMENAME. Manual directory
    // suffixes use the allocation sequence after reserved quick/autosave slots.
    // Existing exact slot directories are retained below for overwrite identity.
    auto suffix = request.slot == kAreaCheckpointSlot ? std::string("AREACHECKPOINT")
                  : request.slot >= 2               ? "Game" + std::to_string(request.slot - 1)
                                                    : request.displayName;
    auto directory = saves / (prefix.str() + " - " + suffix);
    // Durable storage identity is the numeric slot. Reuse an existing complete slot
    // even if its directory suffix differs from the newly entered display
    // name; the authoritative user-facing name lives in savenfo.res.
    if (std::filesystem::is_directory(saves)) {
        std::optional<std::filesystem::path> bestDirectory;
        std::filesystem::file_time_type bestModified {};
        for (const auto &entry : std::filesystem::directory_iterator(saves)) {
            auto status = entry.symlink_status();
            if (std::filesystem::is_symlink(status) ||
                !std::filesystem::is_directory(status)) {
                continue;
            }
            auto slot = parseSaveSlotPrefix(entry.path().filename().string());
            if (!slot || *slot != request.slot) {
                continue;
            }
            if (!isCompleteSaveSlotDirectory(entry.path())) {
                continue;
            }
            std::error_code ec;
            auto modified = std::filesystem::last_write_time(entry.path(), ec);
            if (ec) {
                continue;
            }
            if (!bestDirectory || modified > bestModified ||
                (modified == bestModified &&
                 entry.path().string() < bestDirectory->string())) {
                bestModified = modified;
                bestDirectory = entry.path();
            }
        }
        if (bestDirectory) {
            directory = *bestDirectory;
        }
    }
    return {directory, directory / "SAVEGAME.sav"};
}

std::map<std::string, ByteBuffer> readLooseSavePassthrough(
    const std::optional<resource::SaveSlotDescriptor> &source) {
    std::map<std::string, ByteBuffer> result;
    if (!source || !std::filesystem::is_directory(source->directory)) {
        return result;
    }
    for (const auto &entry : std::filesystem::directory_iterator(source->directory)) {
        auto status = entry.symlink_status();
        if (std::filesystem::is_symlink(status) ||
            !std::filesystem::is_regular_file(status)) {
            continue;
        }
        auto name = entry.path().filename().string();
        if (!isSafePathComponent(name) || isManagedLooseFile(name)) {
            continue;
        }
        result.emplace(name, readLooseFile(entry.path()));
    }
    return result;
}

} // namespace

struct Game::AsyncSaveState {
    struct Job {
        SaveRequest request;
        std::filesystem::path gamePath;
        std::optional<resource::SaveSlotDescriptor> sourceSlot;
        bool isCoopHost {false};
        std::string coopPartyPreferences;
        std::optional<std::string> coopLootLedger;

        std::shared_ptr<const resource::SaveWorkingState> capturedWorkingState;
        uint64_t capturedSessionGeneration {0};
        bool adoptPublished {true};

        SaveSlotPackageInput package;
        std::function<SaveSlotPublishResult(SaveSlotPackageInput)> publishFn;

        SaveTimings timings;
    };

    struct Outcome {
        bool preparationFailed {false};
        std::string preparationError;
        bool threwException {false};
        std::string exceptionMessage;
        SaveSlotPublishResult published;
        float prepareTargetMs {0.0f};
        float workerMs {0.0f};
    };

    Job job;
    Outcome outcome;
    std::mutex mutex;
    std::condition_variable finishedCv;
    bool finished {false};

    static Outcome runPublishJob(Job &job) noexcept {
        Outcome outcome;
        const auto workerStart = std::chrono::steady_clock::now();
        try {
            try {
                const auto prepStart = std::chrono::steady_clock::now();
                job.package.target = resolveSaveTarget(job.gamePath, job.request);
                job.package.loosePassthrough = readLooseSavePassthrough(job.sourceSlot);
                if (job.isCoopHost) {
                    if (!job.coopPartyPreferences.empty()) {
                        job.package.loosePassthrough[CoopSession::kPartyPreferencesFile] =
                            ByteBuffer(job.coopPartyPreferences.begin(),
                                       job.coopPartyPreferences.end());
                    } else {
                        job.package.loosePassthrough.erase(CoopSession::kPartyPreferencesFile);
                    }
                    if (job.coopLootLedger) {
                        job.package.loosePassthrough[CoopLootLedger::kSaveFileName] =
                            ByteBuffer(job.coopLootLedger->begin(),
                                       job.coopLootLedger->end());
                    } else {
                        job.package.loosePassthrough.erase(CoopLootLedger::kSaveFileName);
                    }
                }
                std::filesystem::create_directories(
                    job.package.target.directory.parent_path());
                outcome.prepareTargetMs = elapsedMillis(prepStart);
            } catch (const std::exception &e) {
                outcome.preparationFailed = true;
                outcome.preparationError = e.what();
                outcome.workerMs = elapsedMillis(workerStart);
                return outcome;
            }

            outcome.published = job.publishFn
                                    ? job.publishFn(std::move(job.package))
                                    : SaveSlotPublisher().publish(std::move(job.package));
        } catch (const std::exception &e) {
            outcome.threwException = true;
            outcome.exceptionMessage = e.what();
        } catch (...) {
            outcome.threwException = true;
            outcome.exceptionMessage = "Unknown save execution exception";
        }
        outcome.workerMs = elapsedMillis(workerStart);
        return outcome;
    }

    /**
     * Guarantees a waiting drainAsyncSave() wakes up even if the thread pool
     * discards a queued task during abnormal teardown without running it.
     */
    struct CompletionGuard {
        std::shared_ptr<AsyncSaveState> state;
        bool armed {true};

        explicit CompletionGuard(std::shared_ptr<AsyncSaveState> target) :
            state(std::move(target)) {
        }

        ~CompletionGuard() {
            if (!armed || !state) {
                return;
            }
            bool notified = false;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (!state->finished) {
                    state->outcome.threwException = true;
                    state->outcome.exceptionMessage =
                        "Background save task was discarded before execution";
                    state->finished = true;
                    notified = true;
                }
            }
            if (notified) {
                state->finishedCv.notify_all();
            }
        }
    };
};

SaveEligibilityReason Game::saveEligibility(bool requireStablePoint) const {
    if (_saveInProgress || _asyncSave) return SaveEligibilityReason::SaveInProgress;
    if (_transitionInProgress) return SaveEligibilityReason::TransitionInProgress;
    if (!_runtimeSessionPlayable) {
        return _module ? SaveEligibilityReason::ReconstructionIncomplete
                       : SaveEligibilityReason::NoPlayableSession;
    }
    if (!_module) return SaveEligibilityReason::NoModule;
    if (!_module->area()) return SaveEligibilityReason::NoArea;
    if (!_party.player() || !_party.actualPlayer()) return SaveEligibilityReason::NoPlayer;
    if (requireStablePoint && !_atStableSavePoint) {
        return SaveEligibilityReason::NotStableExecutionPoint;
    }
    return SaveEligibilityReason::None;
}

SaveResult Game::requestSave(SaveRequest request) {
    if (request.kind == SaveKind::Quick) {
        request.slot = kQuickSaveSlot;
        request.displayName = "QUICKSAVE";
    } else if (request.kind == SaveKind::Auto) {
        request.slot = kAutoSaveSlot;
        request.displayName = "AUTOSAVE";
    } else if (request.kind == SaveKind::Checkpoint) {
        request.slot = kAreaCheckpointSlot;
        request.displayName = "Area checkpoint";
        request.captureScreenshot = false;
    }
    if (request.slot > kMaxSemanticSlot) {
        return {SaveStatus::NotAllowed, SaveEligibilityReason::InvalidSlot,
                SaveSlotPublishError::None, "Save slot is outside 0..999999"};
    }
    request.displayName = safeDisplayName(std::move(request.displayName), request.slot);
    if (_coop && _coop->isClient()) {
        // Co-op (design item 6): only the host saves; a client's world is a view.
        return {SaveStatus::NotAllowed, SaveEligibilityReason::NoPlayableSession,
                SaveSlotPublishError::None, "Only the host saves in co-op"};
    }
    if (_pendingSave || _saveInProgress || _asyncSave) {
        return {SaveStatus::Busy, SaveEligibilityReason::SaveInProgress,
                SaveSlotPublishError::None, "Another save request is pending"};
    }
    auto reason = saveEligibility(false);
    if (reason != SaveEligibilityReason::None) {
        return {reason == SaveEligibilityReason::SaveInProgress
                    ? SaveStatus::Busy : SaveStatus::NotAllowed,
                reason, SaveSlotPublishError::None,
                "The runtime is not at an eligible playable save state"};
    }
    request.requestId = _nextSaveRequestId++;
    _pendingSave = std::move(request);
    SaveResult result;
    result.status = SaveStatus::Accepted;
    result.requestId = _pendingSave->requestId;
    result.kind = _pendingSave->kind;
    result.slot = _pendingSave->slot;
    result.displayName = _pendingSave->displayName;
    result.message = "Save request #" + std::to_string(result.requestId) +
                     " accepted for the next stable frame boundary";
    _lastSaveResult = result;
    info("Save request #" + std::to_string(result.requestId) +
         " accepted: kind=" + saveKindName(result.kind) +
         " slot=" + std::to_string(result.slot) +
         " name=\"" + result.displayName + "\"");
    return result;
}

SaveResult Game::requestManualSave(uint32_t slot, std::string displayName) {
    return requestSave({SaveKind::Manual, slot, std::move(displayName), true});
}

SaveResult Game::requestQuickSave() {
    return requestSave({SaveKind::Quick, kQuickSaveSlot, "QUICKSAVE", true});
}

SaveResult Game::requestAutoSave() {
    return requestSave({SaveKind::Auto, kAutoSaveSlot, "AUTOSAVE", true});
}

void Game::processPendingSave() {
    pollAsyncSave();
    if (!_pendingSave || _asyncSave) return;
    auto request = std::move(*_pendingSave);
    _pendingSave.reset();
    _atStableSavePoint = true;
    info("Save request #" + std::to_string(request.requestId) +
         " executing at stable frame: slot=" + std::to_string(request.slot) +
         " name=\"" + request.displayName + "\"");
    std::optional<SaveResult> result;
    try {
        result = startSave(request);
    } catch (const std::exception &e) {
        SaveResult failed;
        failed.status = SaveStatus::InternalExecutionFailure;
        failed.message =
            std::string("Unexpected save execution exception: ") + e.what();
        result = std::move(failed);
    } catch (...) {
        SaveResult failed;
        failed.status = SaveStatus::InternalExecutionFailure;
        failed.message = "Unknown save execution exception";
        result = std::move(failed);
    }
    _atStableSavePoint = false;
    if (result) {
        finalizeSaveRequest(request, std::move(*result));
    }
}

void Game::pollAsyncSave() {
    if (!_asyncSave) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(_asyncSave->mutex);
        if (!_asyncSave->finished) {
            return;
        }
    }
    frameperf::Scope perfScope(frameperf::Phase::SimSave);
    auto state = std::move(_asyncSave);
    _asyncSave.reset();
    auto result = completeAsyncSave(*state, /*async=*/true, /*allowAdopt=*/true);
    finalizeSaveRequest(state->job.request, std::move(result));
}

void Game::drainAsyncSave() {
    drainAsyncSave(/*allowAdopt=*/true, /*finalize=*/true);
}

void Game::drainAsyncSave(bool allowAdopt, bool finalize) {
    if (!_asyncSave) {
        return;
    }
    auto state = std::move(_asyncSave);
    _asyncSave.reset();
    {
        std::unique_lock<std::mutex> lock(state->mutex);
        state->finishedCv.wait(lock, [&state]() { return state->finished; });
    }
    if (!finalize) {
        if (state->outcome.threwException) {
            warn("Background save #" + std::to_string(state->job.request.requestId) +
                 " failed during shutdown: " + state->outcome.exceptionMessage);
        } else if (state->outcome.preparationFailed) {
            warn("Background save #" + std::to_string(state->job.request.requestId) +
                 " failed preparation during shutdown: " + state->outcome.preparationError);
        } else if (!state->outcome.published) {
            warn("Background save #" + std::to_string(state->job.request.requestId) +
                 " failed publication during shutdown: " + state->outcome.published.message);
        }
        return;
    }
    auto result = completeAsyncSave(*state, /*async=*/true, allowAdopt);
    finalizeSaveRequest(state->job.request, std::move(result));
}

bool Game::hasAsyncCheckpoint() const {
    return _asyncSave && _asyncSave->job.request.kind == SaveKind::Checkpoint;
}

void Game::finalizeSaveRequest(const SaveRequest &request, SaveResult result) {
    result.requestId = request.requestId;
    result.kind = request.kind;
    result.slot = request.slot;
    result.displayName = request.displayName;
    _lastSaveResult = std::move(result);

    auto summary = "Save request #" + std::to_string(request.requestId) +
                   " terminal: status=" + saveStatusName(_lastSaveResult->status) +
                   " slot=" + std::to_string(request.slot) +
                   " name=\"" + request.displayName + "\" message=" +
                   _lastSaveResult->message;
    if (_lastSaveResult->durable) {
        info(summary);
    } else {
        warn(summary);
    }
    if (_lastSaveResult->durable ||
        _lastSaveResult->timings.captureMs > 0.0f ||
        _lastSaveResult->timings.workerMs > 0.0f) {
        info("Save request #" + std::to_string(request.requestId) +
             " timings: " + formatSaveTimings(_lastSaveResult->timings));
    }

    if (request.kind == SaveKind::Developer) {
        std::string consoleText = "Save #" + std::to_string(request.requestId);
        if (_lastSaveResult->status == SaveStatus::DurableSuccess) {
            consoleText += " completed";
        } else if (_lastSaveResult->status ==
                   SaveStatus::DurableSuccessCleanupPending) {
            consoleText += " completed with cleanup warning";
        } else if (_lastSaveResult->status == SaveStatus::Cancelled) {
            consoleText += " cancelled";
        } else {
            consoleText += " failed (";
            consoleText += saveStatusName(_lastSaveResult->status);
            consoleText += ")";
        }
        consoleText += ": slot " + std::to_string(request.slot) + " \"" +
                       request.displayName + "\"";
        if (!_lastSaveResult->message.empty()) {
            consoleText += " - " + _lastSaveResult->message;
        }
        try {
            _console.printLine(consoleText);
        } catch (const std::exception &e) {
            warn("Unable to publish developer save result: " + std::string(e.what()));
        }
    }
    if (_saveSeams.terminalResult) {
        try {
            _saveSeams.terminalResult(request, *_lastSaveResult);
        } catch (const std::exception &e) {
            warn("Save terminal observer failed: " + std::string(e.what()));
        }
    }
}

SaveMetadataInput Game::buildSaveMetadata(const SaveRequest &request) const {
    SaveMetadataInput metadata;
    metadata.displayName = request.displayName;
    metadata.saveNumber = request.slot;
    metadata.timestamp = _saveSeams.timestamp
                             ? _saveSeams.timestamp()
                             : currentFileTime();
    metadata.cheatUsed = _cheatUsed ? 1 : 0;

    auto shadow = _saveResourceShadows.find({SaveResourceKind::Nfo, {}});
    if (shadow) {
        const auto &nfo = shadow->record();
        metadata.gameplayHint = static_cast<uint8_t>(nfo.getUint("GAMEPLAYHINT"));
        metadata.storyHint = static_cast<uint8_t>(nfo.getUint("STORYHINT"));
        metadata.liveContent = static_cast<uint8_t>(nfo.getUint("LIVECONTENT"));
        for (size_t i = 0; i < metadata.storyHints.size(); ++i) {
            metadata.storyHints[i] = static_cast<uint8_t>(
                nfo.getUint("STORYHINT" + std::to_string(i)));
        }
        for (size_t i = 0; i < metadata.liveContentNames.size(); ++i) {
            metadata.liveContentNames[i] = nfo.getString(
                "LIVE" + std::to_string(i + 1));
        }
        for (size_t i = 0; i < metadata.portraits.size(); ++i) {
            metadata.portraits[i] = nfo.getString(
                "PORTRAIT" + std::to_string(i));
        }
    }

    // A save shows each member's portrait for its good/evil; a portrait ID
    // that names no row gives the creature's own portrait resref.
    auto livePortrait = [](const std::shared_ptr<Creature> &creature) {
        return creature ? creature->portraitResRefForGoodEvil() : std::string();
    };
    for (size_t i = 0; i < metadata.portraits.size(); ++i) {
        auto creature = i < _party.members().size()
                            ? _party.members()[i].creature
                            : nullptr;
        if (!creature && i == 0) creature = _party.actualPlayer();
        auto portrait = livePortrait(creature);
        if (!portrait.empty()) metadata.portraits[i] = std::move(portrait);
    }
    return metadata;
}

SaveResult Game::completeAsyncSave(
    AsyncSaveState &state,
    bool async,
    bool allowAdopt) {
    const auto adoptStart = std::chrono::steady_clock::now();
    const auto &job = state.job;
    auto &outcome = state.outcome;

    SaveTimings timings = job.timings;
    timings.prepareTargetMs = outcome.prepareTargetMs;
    timings.publish = outcome.published.timings;
    timings.workerMs = outcome.workerMs;
    timings.async = async;

    auto finishResult = [&](SaveResult result) {
        timings.adoptMs = elapsedMillis(adoptStart);
        result.timings = timings;
        return result;
    };

    if (outcome.threwException) {
        SaveResult result;
        result.status = SaveStatus::InternalExecutionFailure;
        result.message =
            "Unexpected save execution exception: " + outcome.exceptionMessage;
        return finishResult(std::move(result));
    }
    if (outcome.preparationFailed) {
        return finishResult(
            {SaveStatus::SerializationFailure, SaveEligibilityReason::None,
             SaveSlotPublishError::None, outcome.preparationError});
    }

    auto &published = outcome.published;
    if (!published) {
        return finishResult(
            {SaveStatus::PublicationFailure, SaveEligibilityReason::None,
             published.error, published.message, published.publishedSlot,
             published.durable, published.cleanupPending});
    }

    const bool sameSession =
        _runtimeSessionGeneration == job.capturedSessionGeneration;

    // An autosave written on the way into a module leaves the session on the
    // working state the transition goes on to adopt. For an async save, adopt
    // the published detached state only if nothing mutated the live committed
    // working state (for example saveRosterRecord) while the worker ran.
    if (job.adoptPublished && allowAdopt && sameSession) {
        auto currentCommitted =
            _services.resource.director.committedSaveWorkingState();
        if (currentCommitted == job.capturedWorkingState) {
            info("Save request #" + std::to_string(job.request.requestId) +
                 " E3f complete; adopting detached committed state");
            _services.resource.director.adoptPublishedSave(
                *published.publishedSlot, published.committedWorkingState);
            info("Save request #" + std::to_string(job.request.requestId) + " adopted");
        } else {
            info("Save request #" + std::to_string(job.request.requestId) +
                 " E3f complete; keeping newer committed working state");
        }
    }

    if (sameSession) {
        _saveNames = _services.resource.director.saveNames();
        // Area checkpoints exist for party-wipe retry and do not reset the
        // autosave interval.
        if (job.request.kind != SaveKind::Checkpoint) {
            _secondsSinceSave = 0.0;
            _lastSaveClock = std::chrono::steady_clock::now();
        }
    }

    SaveResult result;
    result.status = published.cleanupPending
                        ? SaveStatus::DurableSuccessCleanupPending
                        : SaveStatus::DurableSuccess;
    result.publicationError = published.error;
    result.message = published.message;
    result.publishedSlot = published.publishedSlot;
    result.durable = true;
    result.cleanupPending = published.cleanupPending;
    return finishResult(std::move(result));
}

std::optional<SaveResult> Game::startSave(SaveRequest request) {
    auto reason = saveEligibility(true);
    if (reason != SaveEligibilityReason::None) {
        return SaveResult {SaveStatus::NotAllowed, reason, SaveSlotPublishError::None,
                           "Save execution did not reach an eligible stable point"};
    }
    auto committed = _services.resource.director.committedSaveWorkingState();
    if (!committed) {
        return SaveResult {SaveStatus::SerializationFailure,
                           SaveEligibilityReason::ReconstructionIncomplete,
                           SaveSlotPublishError::None,
                           "The playable session has no committed save working state"};
    }

    // A module left out of saved games stores nothing of itself: a load
    // builds it afresh and starts the party at its entry.
    std::optional<TemplateWorldSave> templateWorld;
    if (!_services.resource.director.moduleSaveRules(_module->name()).includeInSave) {
        const auto &area = *_module->area();
        TemplateWorldSave world;
        world.moduleName = _module->name();
        world.areaName = area.name();
        world.areaDisplayName =
            area.localizedName().empty() ? area.name() : area.localizedName();
        world.pauseDay = worldTimeDay();
        world.pauseTime = worldTimeOfDay();
        templateWorld = std::move(world);
    }
    return startSavePublication(
        request, std::move(committed), std::move(templateWorld),
        /*adoptPublished=*/true, /*allowAsync=*/true);
}

std::optional<SaveResult> Game::startSavePublication(
    const SaveRequest &request,
    std::shared_ptr<const resource::SaveWorkingState> workingState,
    std::optional<TemplateWorldSave> templateWorld,
    bool adoptPublished,
    bool allowAsync) {
    if (_coop && _coop->isClient()) {
        // Every save slot write ends here, an entry autosave included: a
        // co-op guest never writes the host's game into its own saves (#175).
        // Its character lives in its guest file (CoopSession::clientSaveGuest).
        return SaveResult {SaveStatus::NotAllowed, SaveEligibilityReason::NoPlayableSession,
                           SaveSlotPublishError::None, "Only the host saves in co-op"};
    }
    _saveInProgress = true;
    struct Guard {
        bool &value;
        ~Guard() { value = false; }
    } guard {_saveInProgress};

    const auto captureStart = std::chrono::steady_clock::now();
    SaveTimings timings;

    std::optional<ByteBuffer> screenshot;
    if (request.captureScreenshot && _saveSeams.captureScreenshot) {
        const auto screenStart = std::chrono::steady_clock::now();
        try {
            screenshot = _saveSeams.captureScreenshot();
        } catch (const std::exception &e) {
            warn("Save screenshot capture failed: " + std::string(e.what()));
        }
        timings.screenshotMs = elapsedMillis(screenStart);
    }

    std::optional<SavedModuleSnapshot> currentModule;
    if (!templateWorld) {
        const auto moduleStart = std::chrono::steady_clock::now();
        CoopSnapshotScope coopScope(_coop.get()); // co-op: no stand-ins, base enemy hit points
        auto moduleResult = _saveSeams.captureModule
                                ? _saveSeams.captureModule(*this, _module->name())
                                : ModuleSnapshotBuilder(*this, _module->name())
                                      .dropUnsaveableNpcActions()
                                      .build();
        coopScope.end();
        timings.moduleSnapshotMs = elapsedMillis(moduleStart);
        if (!moduleResult) {
            timings.captureMs = elapsedMillis(captureStart);
            SaveResult failed {SaveStatus::SnapshotFailure, SaveEligibilityReason::None,
                               SaveSlotPublishError::None, moduleResult.message};
            failed.timings = timings;
            return failed;
        }
        currentModule = std::move(*moduleResult.snapshot);
    }
    info("Save request #" + std::to_string(request.requestId) +
         " E3d complete; serializing save-wide state");
    const auto wideStart = std::chrono::steady_clock::now();
    auto metadata = buildSaveMetadata(request);
    metadata.templateWorld = std::move(templateWorld);
    auto wideResult = _saveSeams.captureSaveWide
                          ? _saveSeams.captureSaveWide(*this, metadata)
                          : SaveWideSnapshotBuilder(*this, metadata).build();
    timings.saveWideMs = elapsedMillis(wideStart);
    if (!wideResult) {
        timings.captureMs = elapsedMillis(captureStart);
        SaveResult failed {SaveStatus::SerializationFailure, SaveEligibilityReason::None,
                           SaveSlotPublishError::None, wideResult.message};
        failed.timings = timings;
        return failed;
    }
    info("Save request #" + std::to_string(request.requestId) +
         " E3e complete; preparing durable publication");

    auto state = std::make_shared<AsyncSaveState>();
    auto &job = state->job;
    job.request = request;
    job.gamePath = _path;
    job.sourceSlot = _services.resource.director.saveSlotDescriptor();
    if (_coop && _coop->isHost()) {
        job.isCoopHost = true;
        job.coopPartyPreferences = _coop->serializePartyPreferences();
        // The host's loot ledger travels with the save; an empty one writes nothing.
        if (_coop->lootLedger().size() > 0) {
            job.coopLootLedger = _coop->lootLedger().serialize();
        }
    }
    job.capturedWorkingState = workingState;
    job.capturedSessionGeneration = _runtimeSessionGeneration;
    job.adoptPublished = adoptPublished;
    job.package.committedWorkingState = std::move(workingState);
    job.package.currentModule = std::move(currentModule);
    job.package.saveWide = std::move(*wideResult.snapshot);
    job.package.screenshot = std::move(screenshot);
    job.publishFn = _saveSeams.publish;
    timings.captureMs = elapsedMillis(captureStart);
    job.timings = timings;

    if (allowAsync) {
        auto completion = std::make_shared<AsyncSaveState::CompletionGuard>(state);
        auto task = _services.system.threadPool.enqueue(
            [state, completion](const std::atomic_bool &) {
                auto outcome = AsyncSaveState::runPublishJob(state->job);
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    state->outcome = std::move(outcome);
                    state->finished = true;
                }
                state->finishedCv.notify_all();
            });
        if (task) {
            _asyncSave = std::move(state);
            return std::nullopt;
        }
        completion->armed = false;
    }

    // Synchronous fallback (unit tests with MockThreadPool or explicit sync publish):
    // pause sound while blocking the simulation thread on disk I/O.
    applySoundMode();
    state->outcome = AsyncSaveState::runPublishJob(state->job);
    return completeAsyncSave(*state, /*async=*/false, /*allowAdopt=*/true);
}

SaveResult Game::publishSave(
    const SaveRequest &request,
    std::shared_ptr<const resource::SaveWorkingState> workingState,
    std::optional<TemplateWorldSave> templateWorld,
    bool adoptPublished) {
    return *startSavePublication(
        request, std::move(workingState), std::move(templateWorld),
        adoptPublished, /*allowAsync=*/false);
}

// Entering a module can discard the saved state of a group of modules, each
// of which is then built afresh when next entered.
std::set<std::string> Game::modulesDiscardedOnEntering(const std::string &destination) {
    std::set<std::string> discarded;
    auto &director = _services.resource.director;
    if (auto group = director.moduleSaveRules(destination).deleteSaveGroupOnEnter) {
        for (auto &module : director.saveGroupModules(*group)) {
            discarded.insert(std::move(module));
        }
    }
    return discarded;
}

std::shared_ptr<const resource::SaveWorkingState>
Game::prepareCurrentModuleWorkingState(const std::string &destination) {
    auto committed = _services.resource.director.committedSaveWorkingState();
    if (!committed || !_module) {
        error("Module transition has no committed save working state");
        return nullptr;
    }
    auto &director = _services.resource.director;
    try {
        auto candidate = resource::SaveWorkingStateCandidate::fromCommitted(
            std::move(committed));

        const auto discarded = modulesDiscardedOnEntering(destination);

        // A module left out of saved games, or one the destination discards,
        // is not stored as it is left, so entering it again builds it afresh.
        // A second host transition can arrive before this guest's first
        // snapshot (e.g. hangar -> movie -> turret). Its intermediate
        // replica is not playable or authoritative. Keep the committed
        // archive instead of blocking the next load on a partial world.
        const bool unfinishedReplica = _coop && _coop->isClient() && !_runtimeSessionPlayable;
        if (!unfinishedReplica && director.moduleSaveRules(_module->name()).includeInSave &&
            discarded.count(boost::to_lower_copy(_module->name())) == 0) {
            CoopSnapshotScope coopScope(_coop.get()); // co-op: no stand-ins, base enemy hit points
            auto captured = _saveSeams.captureModule
                                ? _saveSeams.captureModule(*this, _module->name())
                                : ModuleSnapshotBuilder(*this, _module->name())
                                      .dropUnsaveableNpcActions()
                                      .build();
            coopScope.end();
            if (!captured) {
                error("Unable to snapshot source module for transition: " + captured.message);
                return nullptr;
            }
            candidate.replaceModule(
                captured.snapshot->target,
                captured.snapshot->archiveBytes,
                resource::ResourceId(
                    captured.snapshot->target.resRef, resource::ResType::Rsv));
        }

        // Every bound NPC/PUP record is refreshed as the creature stands when
        // the module is left. Keep those detached snapshots in the same
        // candidate as the source module: a rejected transition changes
        // neither, while a committed transition adopts both together.
        const size_t npcCount = isTSL() ? Party::kK2NpcCount
                                        : Party::kK1NpcCount;
        for (size_t npc = 0; npc < npcCount; ++npc) {
            auto creature = _party.rosterCreature(
                {RosterKind::Npc, static_cast<int>(npc)});
            if (!creature) continue;
            candidate.put(
                {"availnpc" + std::to_string(npc), resource::ResType::Utc},
                SaveWideSnapshotBuilder::availableNpcRecord(*this, *creature));
        }
        if (isTSL()) {
            for (size_t puppet = 0; puppet < Party::kMaxPuppetCount; ++puppet) {
                auto creature = _party.rosterCreature(
                    {RosterKind::Puppet, static_cast<int>(puppet)});
                if (!creature) continue;
                candidate.put(
                    {"availpup" + std::to_string(puppet), resource::ResType::Utc},
                    SaveWideSnapshotBuilder::availableNpcRecord(*this, *creature));
            }
        }

        for (const auto &module : discarded) {
            candidate.erase({module, resource::ResType::Sav});
            candidate.erase({module, resource::ResType::Rsv});
        }

        auto validation = candidate.validate();
        if (!validation) {
            error("Unable to validate transition working state: " +
                  validation.errors.front());
            return nullptr;
        }
        return candidate.freeze();
    } catch (const std::exception &e) {
        error("Unable to prepare transition working state: " + std::string(e.what()));
        return nullptr;
    }
}

void Game::advancePlayedTime(float dt) {
    if (dt <= 0.0f) return;
    _secondsSinceSave += dt;
    _playedTimeFraction += dt;
    auto whole = static_cast<uint32_t>(std::floor(_playedTimeFraction));
    if (whole == 0) return;
    _playedTimeFraction -= whole;
    // Only the played-seconds number changes. Handing the whole record back
    // would also reset live party state (such as solo mode) from the last save.
    _party.addPlayedSeconds(whole);
}

bool Game::autosavesOnEntering(const std::string &module) {
    if (_coop && _coop->isClient()) {
        // Co-op (design item 6): only the host saves. A guest's world is a
        // view of the host's game, and its own character is kept in its
        // guest file, so a guest never autosaves the host's world (#175).
        return false;
    }
    const bool due = _secondsSinceSave >= kAutosaveIntervalSeconds;
    switch (_services.resource.director.moduleSaveRules(module).autosaveOnEnter) {
    case resource::ModuleAutosave::Always:
        return true;
    case resource::ModuleAutosave::WhenEnabledAndDue:
        return due && autoSave();
    case resource::ModuleAutosave::WhenDue:
        return due;
    case resource::ModuleAutosave::Never:
        return false;
    }
    return false;
}

void Game::writeEntryAutosave(
    const PreparedDestinationModule &destination,
    const std::string &entry,
    std::shared_ptr<const resource::SaveWorkingState> workingState) {
    auto ifo = resource::generated::parseIFO(*destination.ifo);
    auto are = resource::generated::parseARE(*destination.are);
    TemplateWorldSave world;
    world.moduleName = destination.name;
    world.areaName = ifo.Mod_Entry_Area;
    world.areaDisplayName = _services.resource.strings.getText(are.Name.first);
    if (world.areaDisplayName.empty()) {
        world.areaDisplayName = world.areaName;
    }
    world.startWaypoint = entry.empty() ? "*" : entry;
    // Recorded for the autosave's own load; this transition's loading screen
    // keeps the music it already had.
    world.loadMusic = loadMusicForModule(destination.name);
    world.pauseDay = worldTimeDay();
    world.pauseTime = worldTimeOfDay();

    SaveRequest request {SaveKind::Auto, kAutoSaveSlot, "AUTOSAVE", false};
    request.requestId = _nextSaveRequestId++;
    request.displayName = safeDisplayName(std::move(request.displayName), request.slot);
    info("Autosave on entering '" + destination.name + "'");
    std::optional<SaveResult> result;
    try {
        result = startSavePublication(
            request, std::move(workingState), std::move(world),
            /*adoptPublished=*/false, /*allowAsync=*/true);
    } catch (const std::exception &e) {
        SaveResult failed;
        failed.status = SaveStatus::InternalExecutionFailure;
        failed.message = std::string("Unexpected autosave exception: ") + e.what();
        result = std::move(failed);
    }
    // A failed autosave is reported; the transition goes on.
    if (result) {
        finalizeSaveRequest(request, std::move(*result));
    }
}

} // namespace game
} // namespace reone
