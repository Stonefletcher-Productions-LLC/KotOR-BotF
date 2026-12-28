/* Copyright (c) 2026 The reone project contributors */

// Game's co-op seams (eval/spec/coop_net.md): the client tick, the harness
// commands, and starting a session from the command line.

#include <algorithm>
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"

#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

#include <boost/algorithm/string.hpp>
#include <boost/json.hpp>

#include "reone/game/coopmodes.h"
#include "reone/game/coopsession.h"
#include "reone/game/cooppreparation.h"
#include "reone/game/location.h"
#include "reone/game/action/jumptolocation.h"
#include "reone/resource/director.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/ingame.h"
#include "reone/game/gui/ingame/options.h"
#include "reone/game/gui/mainmenu.h"
#include "reone/game/gui/upgrade.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/room.h"
#include "reone/game/script/runner.h"
#include "reone/net/bytes.h"
#include "reone/net/fingerprint.h"
#include "reone/net/joincode.h"
#include "reone/net/portmapping.h"
#include "reone/net/transport.h"
#include "reone/system/frameperf.h"
#include "reone/system/logger.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/logutil.h"
#include "reone/system/randomutil.h"
#include "reone/system/threadutil.h"

namespace reone {

namespace game {

std::shared_ptr<Creature> Game::viewedCreature() const {
    return _party.getLeader();
}

std::shared_ptr<Creature> Game::viewedPartyMember(int index) const {
    return _party.getMember(index);
}

void Game::setCoopSession(std::shared_ptr<CoopSession> session) {
    if (_coopPortMapping) {
        _coopPortMapping->stop();
    }
    _coopHostPort = 0;
    _coopInternetIpv6.clear();
    _coopInternetLan.clear();
    _coop = std::move(session);
    if (_coop && _coop->isHost()) {
        // Hosting can start after a save/module has already loaded.
        _coop->onModuleStructureLoaded();
    }
    restoreCoopLootFromSave();
}

void Game::restoreCoopLootFromSave() {
    if (!_coop || !_coop->isHost()) {
        return;
    }
    auto source = _services.resource.director.saveSlotDescriptor();
    _coop->restorePartyPreferences({});
    if (!source) {
        return;
    }
    {
        std::ifstream file(source->directory / CoopSession::kPartyPreferencesFile, std::ios::binary);
        // Bounded optional metadata, never a source of join authorization.
        std::string preferences;
        char ch;
        while (preferences.size() <= 16384 && file.get(ch)) preferences.push_back(ch);
        if (preferences.size() > 16384 || !_coop->restorePartyPreferences(preferences)) {
            warn("Co-op: ignoring invalid saved party preferences");
        }
    }
    // A save from before the ledger existed has no such file: an empty ledger.
    auto path = source->directory / CoopLootLedger::kSaveFileName;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return;
    }
    std::string text;
    try {
        std::ifstream file(path, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    } catch (const std::exception &e) {
        warn("Co-op: cannot read the saved loot ledger: " + std::string(e.what()));
        return;
    }
    std::string error;
    if (!_coop->lootLedger().deserialize(text, error)) {
        warn("Co-op: ignoring the saved loot ledger: " + error);
    }
}

/** Recorder lines (one a second) between commits of the file's size. */
static constexpr int kCoopRecordLinesPerSync = 5;

/**
 * The tester's recorder file, written by a thread of its own. A line a second
 * is no work in itself, but a write, a flush and the reopen that commits the
 * file's size to the directory (Windows records it only then: a playtester saw
 * the recording at 0 bytes for minutes) wait on the disk, and a disk another
 * process scans or copies waits long: the co-op recording's reopens on the
 * main thread cost frames up to 775 ms in one playtest. A line is complete
 * before it is handed over here, so only the file's own work leaves the frame.
 */
class CoopRecorder {
public:
    explicit CoopRecorder(std::filesystem::path path) :
        _path(std::move(path)) {
        std::error_code ec;
        if (_path.has_parent_path()) {
            std::filesystem::create_directories(_path.parent_path(), ec);
        }
        _file.open(_path, std::ios::app);
        if (!_file) {
            return;
        }
        _opened = true;
        _thread = startThread("coop-record", [this] {
            run();
        });
    }

    ~CoopRecorder() {
        {
            std::lock_guard<std::mutex> lock {_mutex};
            _stopping = true;
        }
        _work.notify_all();
        if (_thread.joinable()) {
            _thread.join();
        }
    }

    CoopRecorder(const CoopRecorder &) = delete;
    CoopRecorder &operator=(const CoopRecorder &) = delete;

    /** Whether the file could be opened at all. */
    bool good() const { return _opened; }
    const std::filesystem::path &path() const { return _path; }

    /** Hands a whole line over; the writer thread adds the newline and writes it. */
    void write(std::string line) {
        std::lock_guard<std::mutex> lock {_mutex};
        if (_failed || _stopping) {
            return;
        }
        _lines.push_back(std::move(line));
        _work.notify_one();
    }

    /** Whether the writer stopped on a write error since this was last asked (once). */
    bool takeFailure() {
        std::lock_guard<std::mutex> lock {_mutex};
        return std::exchange(_failed, false);
    }

    /** Waits until every line handed over is written and the file committed. */
    void flush() {
        std::unique_lock<std::mutex> lock {_mutex};
        if (_failed || _stopping) {
            return;
        }
        _commitWanted = true;
        _work.notify_one();
        _done.wait(lock, [this] {
            return (_lines.empty() && !_busy && !_commitWanted) || _failed;
        });
    }

private:
    void run() {
        std::unique_lock<std::mutex> lock {_mutex};
        for (;;) {
            _work.wait(lock, [this] {
                return _stopping || _failed || !_lines.empty() || _commitWanted;
            });
            if (_failed) {
                break; // nothing more reaches the file
            }
            if (!_lines.empty()) {
                auto line = std::move(_lines.front());
                _lines.pop_front();
                _busy = true;
                lock.unlock();
                const bool written = writeLine(line);
                lock.lock();
                _failed = _failed || !written;
                _busy = false;
                _done.notify_all();
                continue;
            }
            if (_commitWanted) {
                _commitWanted = false;
                _busy = true;
                lock.unlock();
                const bool committed = commit();
                lock.lock();
                _failed = _failed || !committed;
                _busy = false;
                _done.notify_all();
                continue;
            }
            if (_stopping) {
                break; // drained, and the last commit done
            }
        }
        // Closing here leaves every line on disk with its size in the listing.
        _busy = true;
        lock.unlock();
        _file.close();
        lock.lock();
        _busy = false;
        _done.notify_all();
    }

    /** Writes one line and commits now and then; false when the file stopped taking it. */
    bool writeLine(const std::string &line) {
        _file << line << '\n';
        _file.flush();
        if (!_file) {
            return false;
        }
        if (++_unsynced >= kCoopRecordLinesPerSync) {
            return commit();
        }
        return true;
    }

    /** Closes and reopens the file, so a listing shows what has been written. */
    bool commit() {
        _unsynced = 0;
        _file.close();
        _file.open(_path, std::ios::app);
        return static_cast<bool>(_file);
    }

    std::filesystem::path _path;
    std::ofstream _file;
    bool _opened {false};
    std::thread _thread;
    std::mutex _mutex;
    std::condition_variable _work;
    std::condition_variable _done;
    std::deque<std::string> _lines;
    bool _stopping {false};    // the recorder is going away: drain and close
    bool _busy {false};        // the writer is in the file, off the lock
    bool _commitWanted {false}; // flush() asked for the file to be committed
    bool _failed {false};
    int _unsynced {0};
};

void Game::setCoopRecordPath(const std::filesystem::path &path) {
    auto recorder = std::make_shared<CoopRecorder>(path);
    if (!recorder->good()) {
        warn("Co-op: cannot write the recorder file " + path.string());
        return;
    }
    _coopRecord = std::move(recorder);
    info("Co-op: recording state to " + path.string());
}

void Game::flushCoopRecord() {
    if (_coopRecord) {
        _coopRecord->flush();
    }
}

/**
 * What the room view shows, for the co-op recording: where it is looked from,
 * the room under that point and whether it is the area's own, the room shown
 * around, the rooms set visible, and any room drawn otherwise than it was set.
 */
static boost::json::object roomViewJson(const Area &area, const scene::ISceneGraph &graph) {
    auto rounded = [](const glm::vec3 &p) {
        return boost::json::array {std::round(p.x * 100) / 100, std::round(p.y * 100) / 100, std::round(p.z * 100) / 100};
    };
    boost::json::object result;
    const auto position = area.roomViewPosition();
    result["view"] = position ? boost::json::value(rounded(*position)) : boost::json::value(nullptr);
    // The room found under that point now, and whether it is one of this
    // area's own (see Area::updateRoomVisibility).
    if (position) {
        auto walkmesh = graph.findRoomWalkmesh(*position);
        const auto *found = walkmesh ? dynamic_cast<const Room *>(walkmesh->user()) : nullptr;
        result["under"] = found ? boost::json::value(found->name()) : boost::json::value(nullptr);
        if (found) {
            bool own = false;
            for (const auto &[name, room] : area.rooms()) {
                own = own || room.get() == found;
            }
            result["underOwn"] = own;
        }
    }
    const Room *shown = area.shownRoom();
    result["shown"] = shown ? boost::json::value(shown->name()) : boost::json::value(nullptr);
    result["culling"] = area.cullsRooms();
    // The rooms set visible, and those of them whose part that hiding hides
    // is not enabled in the scene (or set hidden and enabled): a room drawn
    // otherwise than it was set.
    boost::json::array visible;
    boost::json::array mismatched;
    boost::json::array animationRoots;
    for (const auto &[name, room] : area.rooms()) {
        if (room->isVisible()) {
            visible.push_back(boost::json::value(name));
        }
        if (room->model() && room->isVisible() != room->staticPartShown()) {
            mismatched.push_back(boost::json::value(name));
        }
        if (room->hasAnimationRoot()) {
            animationRoots.push_back(boost::json::value(name));
        }
    }
    result["visible"] = std::move(visible);
    result["mismatched"] = std::move(mismatched);
    result["animationRoots"] = std::move(animationRoots);
    if (shown && shown->model()) {
        result["shownCulled"] = shown->model()->isCulled();
        // A wall can be present yet blended. Sample the bound materials in
        // the room under the viewer once per recording tick, outside rendering.
        boost::json::array blends;
        std::set<const graphics::Texture *> seen;
        auto collect = [&](auto &self, const scene::SceneNode &node) -> void {
            if (!node.isEnabled() || blends.size() >= 16) {
                return;
            }
            if (node.type() == scene::SceneNodeType::Mesh) {
                const auto &mesh = static_cast<const scene::MeshSceneNode &>(node);
                if (auto tex = mesh.blendedRoomTexture(); tex && seen.insert(tex).second) {
                    const auto &data = *mesh.modelNode().mesh();
                    blends.emplace_back(boost::json::object {
                        {"node", mesh.modelNode().name()}, {"texture", tex->name()},
                        {"format", static_cast<int>(tex->pixelFormat())}, {"alpha", mesh.effectiveAlpha()},
                        {"hint", data.transparency}, {"lightmap", data.lightmap},
                        {"envmap", tex->features().envmapTexture}, {"shiny", tex->features().bumpyShinyTexture}});
                }
            }
            for (auto child : node.children()) {
                self(self, *child);
            }
        };
        collect(collect, *shown->model());
        result["blended"] = std::move(blends);
    }
    return result;
}

void Game::recordCoopState(float frameTime) {
    _coopRecordClock += frameTime;
    if (_coopRecordClock < _coopRecordNext) {
        return;
    }
    _coopRecordNext = _coopRecordClock + 1.0;
    boost::json::object line;
    line["t"] = std::round(_coopRecordClock * 10.0) / 10.0;
    line["frame"] = _frameCount;
    line["tick"] = _tickCount;
    line["screen"] = static_cast<int>(_screen);
    line["paused"] = _paused;
    line["module"] = _module ? boost::json::value(_module->name()) : boost::json::value(nullptr);
    boost::json::array party;
    for (const auto &member : _party.members()) {
        if (!member.creature) {
            continue;
        }
        const auto &p = member.creature->position();
        party.push_back(boost::json::object {{"tag", member.creature->tag()},
                                             {"pos", boost::json::array {std::round(p.x * 100) / 100, std::round(p.y * 100) / 100, std::round(p.z * 100) / 100}},
                                             {"hp", member.creature->currentHitPoints()},
                                             {"leader", member.creature == _party.getLeader()}});
    }
    line["party"] = std::move(party);
    if (_module && _module->area()) {
        line["rooms"] = roomViewJson(*_module->area(), _services.scene.graphs.get(kSceneMain));
    }
    // Where the frames since the last line spent their time (mean and longest
    // per frame, milliseconds): a stutter shows which part misses v-sync.
    {
        const auto perf = frameperf::takeBreakdown();
        auto meanMax = [](const frameperf::MeanMax &value) {
            return boost::json::array {std::round(value.meanMs * 100.0) / 100.0, std::round(value.maxMs * 100.0) / 100.0};
        };
        line["perf"] = boost::json::object {{"frames", perf.frames},
                                            {"loadFrames", perf.loadFrames},
                                            {"ticks", perf.ticks},
                                            {"frame", meanMax(perf.frame)},
                                            {"sim", meanMax(perf.sim)},
                                            {"coop", meanMax(perf.coop)},
                                            {"present", meanMax(perf.present)},
                                            {"render", meanMax(perf.render)},
                                            {"swap", meanMax(perf.swap)},
                                            // Finer parts (2026-12-06): which co-op work, the model
                                            // animation in "sim", synchronous loads, the deliberate
                                            // wait of a window without focus, and what goes with a
                                            // long swap.
                                            {"coopNet", meanMax(perf.coopNet)},
                                            {"coopTick", meanMax(perf.coopTick)},
                                            {"coopBind", meanMax(perf.coopBind)},
                                            {"animation", meanMax(perf.animation)},
                                            {"resource", meanMax(perf.resource)},
                                            {"pace", meanMax(perf.pace)},
                                            {"unfocusedFrames", perf.unfocusedFrames},
                                            {"textureUploads", perf.textureUploads}};
    }
    if (_coop) {
        // The route is a long detailed status the line drops: the recorder
        // does not ask for it (statusJson(false)).
        line["coop"] = _coop->statusJson(false);
    }
    // The writer thread appends, flushes and commits this line, so no file
    // work waits in the frame.
    _coopRecord->write(boost::json::serialize(line));
    if (_coopRecord->takeFailure()) {
        warn("Co-op: cannot write the recorder file " + _coopRecord->path().string() + "; recording stops");
        _coopRecord.reset();
    }
}

void Game::setCoopDefaults(const CoopLaunch &launch) {
    _coopDefaults = std::make_shared<CoopLaunch>(launch);
    _coopDefaults->role = CoopRole::None;
}

const CoopLaunch &Game::coopDefaults() const {
    static const CoopLaunch none;
    return _coopDefaults ? *_coopDefaults : none;
}

bool Game::startCoopHost(std::string &error, const std::string &mode) {
    if (_coop) {
        error = "a co-op session is already running";
        return false;
    }
    CoopLaunch launch = coopDefaults();
    launch.role = CoopRole::Host;
    if (!mode.empty()) {
        launch.mode = coopPlayerHostMode(mode); // "story" from an older caller hosts Host Co-op
    }
    if (launch.service.empty() && launch.port == 0) {
        launch.port = 27015; // no join-code service configured: direct ip:port only
    }
    return beginCoopSession(launch, error);
}

bool Game::startCoopJoin(const std::string &entry, std::string &error) {
    if (_coop) {
        error = "a co-op session is already running";
        return false;
    }
    CoopLaunch launch = coopDefaults();
    launch.role = CoopRole::Client;
    launch.port = 0;
    launch.mode.clear(); // a joiner from the Co-op screen plays the host's mode
    const auto normalizedInvite = net::normalizePeerInvite(entry);
    const auto &codeOrAddress = normalizedInvite.empty() ? entry : normalizedInvite;
    if (net::hasPeerInvitePrefix(codeOrAddress)) {
        if (net::peerInviteAddresses(codeOrAddress).empty()) {
            error = "The invite is invalid. Ask the host to copy it again.";
            return false;
        }
        launch.address = codeOrAddress;
    } else if (net::looksLikeAddress(codeOrAddress)) {
        launch.address = codeOrAddress;
    } else {
        launch.code = net::normalizeJoinCode(codeOrAddress);
        if (launch.code.empty()) {
            error = "Paste a BoTF invite, enter an address, or enter a join code such as K7QM-4TXR.";
            return false;
        }
        if (launch.service.empty()) {
            error = "No co-op service is set up (coop-server in reone.cfg), so join codes cannot be used.";
            return false;
        }
    }
    return beginCoopSession(launch, error);
}

bool Game::beginCoopSession(const CoopLaunch &launch, std::string &error) {
    if (_coop || _coopPreparation) {
        error = _coop ? "a co-op session is already running" : "co-op files are already being prepared (cancel or wait)";
        return false;
    }
    if (launch.dedicated || launch.role == CoopRole::None ||
        (coopPlayerHostMode(launch.mode) != "paired" && !(launch.role == CoopRole::Client && launch.mode.empty()))) {
        error = "Bonds of the Force supports two-player campaign co-op (--coop-mode paired)";
        return false;
    }
    auto rootError = _services.resource.director.coopResourceRootError();
    if (!rootError.empty()) {
        error = "Cannot start co-op: " + rootError +
                ". Use the standard installation resource roots; external roots are not yet supported.";
        _coopPreparationError = error;
        return false;
    }
    _coopPreparationError.clear();
    _coopPreparedFiles.reset();
    _coopQuickReconnect = false; // Quick reconnect sets it again once its own start is under way
    auto gamePath = launch.gamePath;
    auto executablePath = launch.executablePath;
    try {
        // The initialized resource service is authoritative. A configured K2
        // path used only for HUD presentation must not enable gameplay parity.
        auto k2Path = coopK2GameplayPath(_services.resource.k2Merge != nullptr, options().game.k2Path);
        // Store optional per-file fingerprint caches in the engine's working
        // directory (never inside the player's game install directory).
        std::error_code cwdEc;
        auto cacheDir = std::filesystem::current_path(cwdEc);
        auto k1CachePath = cwdEc ? std::filesystem::path {} : (cacheDir / "coop-fingerprint-k1.cache");
        auto k2CachePath = cwdEc ? std::filesystem::path {} : (cacheDir / "coop-fingerprint-k2.cache");
        // Only path values cross the thread boundary. Resource caches, Game,
        // transport setup and all session callbacks stay on the main thread.
        _coopPreparation = std::make_shared<CoopPreparation>(
            [gamePath, k2Path, executablePath, k1CachePath, k2CachePath](const CoopPreparation::Progress &progress,
                                                                    const CoopPreparation::FileVerified &fileVerified,
                                                                    const CoopPreparation::PhaseChanged &phaseChanged) {
                CoopPreparedFiles result;
                phaseChanged(CoopPreparation::Phase::Engine);
                auto executableHash = net::hashFile(executablePath, progress);
                if (!progress(0)) {
                    result.cancelled = true;
                    return result;
                }
                if (!executableHash) {
                    result.error = "Cannot read the engine executable for the co-op build identity.";
                    return result;
                }
                char build[64];
                std::snprintf(build, sizeof(build), "reone-coop/p%u/%016llx", static_cast<unsigned>(net::kProtocolVersion),
                              static_cast<unsigned long long>(executableHash));
                result.build = build;
                phaseChanged(CoopPreparation::Phase::K1);
                result.k1 = net::fingerprintInstall(gamePath, progress, k1CachePath, fileVerified);
                if (!progress(0)) {
                    result.cancelled = true;
                    return result;
                }
                if (!result.k1.present) {
                    result.error = "Cannot fingerprint the game resources. Check for unreadable files or case-colliding resource names.";
                    return result;
                }
                if (!k2Path.empty()) {
                    phaseChanged(CoopPreparation::Phase::K2);
                    result.k2 = net::fingerprintInstall(k2Path, progress, k2CachePath, fileVerified);
                    if (!progress(0)) {
                        result.cancelled = true;
                        return result;
                    }
                    if (!result.k2.present) {
                        result.error = "Cannot fingerprint the KotOR II resources. Check for unreadable files or case-colliding resource names.";
                    }
                }
                return result;
            });
        _coopPendingLaunch = std::make_shared<CoopLaunch>(launch);
        _coopPreparationStarted = std::chrono::steady_clock::now();
        info("Co-op: preparing file fingerprints in the background; cancel with coopleave");
        return true;
    } catch (const std::exception &e) {
        shutdownCoopPreparation();
        error = "Cannot prepare co-op files: " + std::string(e.what());
        _coopPreparationError = error;
        return false;
    }
}

namespace {

// Takes the phase from the caller so one poll never labels counters with a
// phase that a concurrent transition already replaced.
std::string coopPreparationSummary(const CoopPreparation &preparation, CoopPreparation::Phase phase) {
    if (preparation.cancelled()) {
        return "Cancelling file verification...";
    }
    const auto mib = std::to_string(preparation.bytes() / (1024 * 1024));
    switch (phase) {
    case CoopPreparation::Phase::Engine:
        // One executable is read here, so a file count would stay at zero.
        return "Checking the engine build... " + mib + " MiB read. You can cancel before connecting.";
    case CoopPreparation::Phase::K1:
    case CoopPreparation::Phase::K2: {
        const auto cached = preparation.cacheHits();
        const char *which = phase == CoopPreparation::Phase::K1 ? "K1" : "K2";
        return std::string("Verifying installed ") + which + " game files... " +
               std::to_string(preparation.filesVerified()) + " files checked" +
               (cached ? ", " + std::to_string(cached) + " from cache" : std::string()) + ", " + mib +
               " MiB read. You can cancel before connecting.";
    }
    default:
        return "Preparing file verification... You can cancel before connecting.";
    }
}

} // namespace

std::string Game::coopPreparationText() const {
    if (!_coopPreparation) {
        return _coopPreparationError;
    }
    return coopPreparationSummary(*_coopPreparation, _coopPreparation->phase());
}

std::string Game::coopPreparationTarget() const {
    if (!_coopPreparation || !_coopPendingLaunch || _coopPendingLaunch->role != CoopRole::Client) {
        return std::string();
    }
    const auto &launch = *_coopPendingLaunch;
    if (!launch.code.empty()) {
        return "the game with code " + net::displayJoinCode(launch.code);
    }
    if (launch.address.empty()) {
        return "the host";
    }
    // An invite holds several addresses; the first names the host well enough.
    auto addresses = net::hasPeerInvitePrefix(launch.address) ? net::peerInviteAddresses(launch.address) : std::vector<std::string>();
    return "the host at " + (addresses.empty() ? launch.address : addresses.front());
}

std::vector<std::string> Game::coopStatusLines(bool hudNoticeVisible) const {
    std::vector<std::string> lines;
    const double clock = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (coopQuickReconnecting() && !(_coopPreparation && _coopPreparation->cancelled())) {
        // Quick reconnect: one line until the host welcomes us back; the file
        // check, when it takes a while, says how far it is below.
        lines.push_back("Reconnecting to the host" + coopProgressDots(clock));
        if (!_coopPreparation) {
            return lines;
        }
    }
    if (_coopPreparation) {
        // The check of the installed files runs before the guest connects:
        // minutes on a first join, with nothing else on screen meanwhile.
        if (_coopPreparation->cancelled()) {
            lines.push_back("Cancelling the co-op file check" + coopProgressDots(clock));
        } else {
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - _coopPreparationStarted).count();
            lines.push_back(coopPreparingLine(_coopPreparation->filesVerified(), _coopPreparation->bytes(), seconds));
        }
        return lines;
    }
    if (!_coop || _coop->dedicated()) {
        return lines;
    }
    if (_coop->isHost()) {
        return _coop->hostJoiningLines();
    }
    auto line = coopClientLine(_coop->clientStage(), _coop->usesGuestCharacters(), clock);
    if (!line.empty()) {
        lines.push_back(std::move(line));
    }
    // Notices go to the HUD's bubble; where it is not on screen (another
    // screen, a black fade) they are shown here too, a few seconds each.
    static constexpr double kNoticeSeconds = 6.0;
    if (!hudNoticeVisible && !_coop->lastNotice().empty() && _coop->lastNoticeSeconds() < kNoticeSeconds) {
        lines.push_back(_coop->lastNotice());
    }
    return lines;
}

bool Game::coopMenuOpen() const {
    if (_mainMenu && _mainMenu->coopMenu() && _mainMenu->coopMenu()->isOpen()) {
        return true;
    }
    return _inGame && _inGame->optionsMenu() && _inGame->optionsMenu()->coopMenu() && _inGame->optionsMenu()->coopMenu()->isOpen();
}

void Game::pollCoopPreparation() {
    if (_coopQuickReconnect && !_coopPreparation &&
        (!_coop || !_coop->isClient() ||
         (_coop->joinProgress() != CoopSession::JoinProgress::Connecting && _coop->joinProgress() != CoopSession::JoinProgress::Failed))) {
        // Welcomed back (or the session went): the reconnect is over. A
        // failed join keeps the flag until the Co-op screen has told why.
        if (_coop && _coop->isClient()) {
            info("Co-op: quick reconnect: the host welcomed us back");
        }
        _coopQuickReconnect = false;
    }
    if (!_coopPreparation) {
        return;
    }
    auto prepared = _coopPreparation->take();
    if (!prepared) {
        return;
    }
    auto launch = std::move(_coopPendingLaunch);
    _coopPreparation.reset(); // worker is complete; no blocking join here
    const bool quick = std::exchange(_coopQuickReconnect, false);
    if (prepared->cancelled || !launch || _coop) {
        info("Co-op: file preparation cancelled");
        return;
    }
    if (!prepared->error.empty()) {
        _coopPreparationError = (quick ? "Quick reconnect failed: " : "") + prepared->error;
        warn("Co-op: " + _coopPreparationError);
        return;
    }
    _coopPreparedFiles = std::make_shared<CoopPreparedFiles>(std::move(*prepared));
    std::string error;
    try {
        if (!startCoopSession(*this, *launch, error)) {
            _coopPreparationError = (quick ? "Quick reconnect failed: " : "") + error;
            warn("Co-op: startup failed: " + error);
        } else {
            auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - _coopPreparationStarted).count();
            info("Co-op: file preparation and session startup completed in " + std::to_string(seconds) + " seconds");
            // Still reconnecting until the host welcomes this new connection.
            _coopQuickReconnect = quick;
        }
    } catch (const std::exception &e) {
        _coopPreparationError = (quick ? "Quick reconnect failed: " : "") + std::string(e.what());
        warn("Co-op: startup failed: " + std::string(e.what()));
    }
    // The live session owns its immutable fingerprints for reconnect. A new
    // user-initiated session rehashes content; no metadata-only cache is used.
    _coopPreparedFiles.reset();
}

void Game::shutdownCoopPreparation() {
    if (_coopPreparation) {
        _coopPreparation->cancel();
        _coopPreparation.reset(); // shutdown waits only for cooperative worker cleanup
    }
    _coopPendingLaunch.reset();
    _coopPreparedFiles.reset();
}

void Game::endCoopSession() {
    if (_coopPreparation) {
        _coopPreparation->cancel();
        _coopPendingLaunch.reset(); // a late completion cannot open a session
    }
    _coopPreparationError.clear();
    _coopQuickReconnect = false;
    if (!_coop) {
        return;
    }
    bool client = _coop->isClient();
    if (client) {
        endCreditSequence();
    }
    if (_coopPortMapping) {
        _coopPortMapping->stop();
    }
    _coopHostPort = 0;
    _coopInternetIpv6.clear();
    _coopInternetLan.clear();
    _coop->removePairedGuests();
    _coop.reset();
    info("Co-op: session closed");
    if (client && _module) {
        // The world was the host's: nothing of it is ours to keep playing.
        openMainMenu();
    }
}

bool Game::canQuickReconnect() const {
    // A host that said goodbye has no game to go back to.
    return _coop && _coop->isClient() && !_coop->hostEnded() && _coopJoinTarget && !_coopPreparation;
}

bool Game::quickReconnectCoop(std::string &error) {
    if (!_coop || !_coop->isClient()) {
        error = "Quick reconnect is for a guest in a co-op session.";
        return false;
    }
    if (!_coopJoinTarget) {
        error = "This game does not know how it joined the host. Leave and join again.";
        return false;
    }
    // The same target, service and player name: the rejoin token saved for
    // them (coop_rejoin.json) proves this is the same player, so the host
    // gives back the seat, the paired character and the companion without
    // asking, and the saved paired character is used without the choice.
    CoopLaunch launch = *_coopJoinTarget;
    info("Co-op: quick reconnect: leaving the session to join " +
         (launch.code.empty() ? "the host at " + launch.address : "the game with code " + net::displayJoinCode(launch.code)) + " again");
    // A clean leave: the host is told goodbye, takes the character out of its
    // world and keeps its record for the token. The world here was the host's,
    // so it goes, and the next join loads the host's afresh.
    endCoopSession();
    if (!beginCoopSession(launch, error)) {
        error = "Quick reconnect failed: " + error;
        _coopPreparationError = error;
        warn("Co-op: " + error);
        return false;
    }
    _coopQuickReconnect = true;
    if (_mainMenu && _screen == Screen::MainMenu) {
        // The progress, and a failure's reason with the join box, on the Co-op screen.
        _mainMenu->openCoop();
    }
    return true;
}

void Game::processCoopSessionRequest() {
    const auto request = _coopSessionRequest;
    _coopSessionRequest = CoopSessionRequest::None;
    switch (request) {
    case CoopSessionRequest::Leave:
        endCoopSession();
        break;
    case CoopSessionRequest::QuickReconnect: {
        std::string error;
        if (!quickReconnectCoop(error) && _mainMenu && _screen == Screen::MainMenu) {
            // The reason, with the join box, on the main menu's Co-op screen
            // (quickReconnectCoop keeps it as the preparation error).
            _mainMenu->openCoop();
        }
        break;
    }
    case CoopSessionRequest::None:
        break;
    }
}

bool Game::coopQuickReconnecting() const {
    if (!_coopQuickReconnect) {
        return false;
    }
    if (_coopPreparation) {
        return true;
    }
    if (!_coop || !_coop->isClient()) {
        return false;
    }
    return _coop->joinProgress() == CoopSession::JoinProgress::Connecting;
}

bool Game::coopQuickReconnectFailed() const {
    return _coopQuickReconnect && !_coopPreparation && _coop && _coop->isClient() &&
           _coop->joinProgress() == CoopSession::JoinProgress::Failed;
}

void Game::requestInternetInvite() {
    if (!_coop || !_coop->isHost() || !_coopHostPort) {
        return;
    }
    if (!_coopPortMapping) {
        _coopPortMapping = std::make_shared<net::PortMapping>();
    }
    auto local = net::localPeerInvites(_coopHostPort);
    _coopInternetIpv6 = std::move(local.globalIpv6);
    _coopInternetLan = std::move(local.lan);
    // "BOTF-[address]:port": the firewall pinhole is for that address.
    std::string ipv6Address;
    const auto open = _coopInternetIpv6.find('[');
    const auto close = _coopInternetIpv6.find(']');
    if (open != std::string::npos && close != std::string::npos && close > open) {
        ipv6Address = _coopInternetIpv6.substr(open + 1, close - open - 1);
    }
    // What the invite will offer, for bug reports: the router's mapping and
    // the pinhole report their own outcome (PortMapping).
    std::string lan;
    for (const auto &entry : _coopInternetLan) {
        lan += (lan.empty() ? "" : ", ") + entry;
    }
    info("Co-op invite: host port " + std::to_string(_coopHostPort) + "; IPv6: " +
         (_coopInternetIpv6.empty() ? std::string("none (no global IPv6 address)") : _coopInternetIpv6) + "; LAN: " +
         (lan.empty() ? std::string("none") : lan));
    _coopPortMapping->start(_coopHostPort, ipv6Address);
}

std::string Game::internetInvite() const {
    if (!_coopHostPort || !_coopPortMapping || _coopPortMapping->discovering()) {
        return {};
    }
    return net::combinePeerInvites(_coopInternetIpv6, _coopPortMapping->invite(), _coopInternetLan);
}

std::string Game::internetInviteStatus() const {
    if (!_coopPortMapping) return {};
    if (!_coopInternetIpv6.empty() && !internetInvite().empty() && _coopPortMapping->invite().empty()) {
        if (_coopPortMapping->ipv6Pinhole()) {
            return "IPv6 invite ready. The router opened its IPv6 firewall for the game.";
        }
        return "IPv6 invite ready. If your friend cannot connect, try a Tailscale invite.";
    }
    return _coopPortMapping->status();
}

void Game::tickCoopClient(float dt, bool applyPose) {
    // No scripts, no actions, no combat, no dice: the host decides. What is
    // left is what a viewer needs: screens, module loads the host started,
    // the replicated state for this tick, and model animation.
    updateCameraType();
    processPendingScreens();
    if (!_nextModule.empty()) {
        loadNextModule();
    }
    // Backstop of updateDialogLocks, which only the host runs: a guest's
    // conversation under way is one of its own (an info-only terminal), so
    // it has an owner while one runs or holds its admission. None for the
    // grace is a path that skipped its finish: say so and let the clicks go.
    {
        static constexpr float kClientDialogLockGraceSeconds = 5.0f;
        const bool dialogOwned = isConversationActive() || _globalFade.dialogPending();
        _ownerlessDialogSeconds = _dialogUnderWay && !dialogOwned ? _ownerlessDialogSeconds + dt : 0.0f;
        if (_ownerlessDialogSeconds >= kClientDialogLockGraceSeconds) {
            warn("Game: DIALOG LOCK: a conversation was under way on this guest with no owner for " +
                 std::to_string(_ownerlessDialogSeconds) + " s; released");
            _ownerlessDialogSeconds = 0.0f;
            setDialogUnderWay(false);
            ++_dialogLockReleases;
        }
    }
    {
        frameperf::Scope coopScope(frameperf::Phase::Coop);
        frameperf::Scope tickScope(frameperf::Phase::CoopTick);
        _coop->clientTick(dt);
    }
    if (_miniGame && _miniGameReplica && !_movie) {
        tickMiniGameReplica(dt);
    }
    if (!_movie && getActiveCamera()) {
        auto &sceneGraph = _services.scene.graphs.get(kSceneMain);
        // The host's tactical pause freezes the scene here too.
        sceneGraph.setUpdateRoots(!_paused);
        // Timed as on the host: a guest's tick is little else, and without it
        // a crowded area's cost showed only as "sim" on its hitch lines.
        frameperf::Scope perfScope(frameperf::Phase::SimAnimation);
        const bool applyModelPose = applyPose || static_cast<bool>(_miniGame);
        sceneGraph.updateModelRoots(dt, applyModelPose);
    }
}

namespace {

std::string compact(const boost::json::value &value) {
    return boost::json::serialize(value);
}

float parseFloat(const ConsoleArgs &args, size_t index, const char *name) {
    auto value = args.get<float>(index);
    if (!value) {
        throw std::runtime_error(std::string("expected a number for ") + name);
    }
    return *value;
}

} // namespace

void Game::initCoopConsole() {
    _console.registerCommand("netstatus", "print the co-op session state as one line of JSON", [this](const ConsoleArgs &) {
        if (!_coop) {
            boost::json::object status {{"role", "none"}};
            if (_coopPreparation) {
                status["state"] = _coopPreparation->cancelled() ? "cancelling" : "preparing";
                // Read the phase before the counters it labels.
                const auto phase = _coopPreparation->phase();
                status["phase"] = CoopPreparation::phaseName(phase);
                status["bytesHashed"] = _coopPreparation->bytes();
                status["filesVerified"] = _coopPreparation->filesVerified();
                status["filesFromCache"] = _coopPreparation->cacheHits();
                status["progress"] = coopPreparationSummary(*_coopPreparation, phase);
            } else if (!_coopPreparationError.empty()) {
                status["state"] = "failed";
                status["error"] = _coopPreparationError;
            }
            _console.printLine(compact(status));
            return;
        }
        _console.printLine(compact(_coop->statusJson()));
    });
    // The Co-op screen's buttons, for the harness (a headless engine has no screen to click).
    _console.registerCommand("coophost", "co-op: host from the menus, as the Co-op screen's Host does (a join code with coop-server)", [this](const ConsoleArgs &) {
        std::string error;
        if (!startCoopHost(error)) {
            throw std::runtime_error(error);
        }
        _console.printLine("coop preparing host; poll netstatus until role=host");
    });
    _console.registerCommand("coopjoin", "co-op: join by code or ip:port, as the Co-op screen's Connect does: coopjoin <code|ip:port>", [this](const ConsoleArgs &args) {
        auto target = args[1];
        if (!target) {
            throw std::runtime_error("Usage: coopjoin <code|ip:port>");
        }
        std::string error;
        if (!startCoopJoin(std::string(*target), error)) {
            throw std::runtime_error(error);
        }
        _console.printLine("coop preparing join; poll netstatus until the session connects");
    });
    _console.registerCommand("coopleave", "co-op: leave the session", [this](const ConsoleArgs &) {
        endCoopSession();
        _console.printLine("coop left");
    });
    _console.registerCommand("coopdrop", "co-op client test: cut the connection without a goodbye, as a network drop does", [this](const ConsoleArgs &) {
        if (!_coop || !_coop->isClient()) {
            throw std::runtime_error("not a co-op client");
        }
        _coop->simulateDrop();
        _console.printLine("coop dropped");
    });
    _console.registerCommand("coopscreen", "co-op: what the Co-op screen shows, as one line of JSON", [this](const ConsoleArgs &) {
        CoopMenu *menu = _mainMenu ? _mainMenu->coopMenu() : nullptr;
        if ((!menu || !menu->isOpen()) && _inGame && _inGame->optionsMenu()) {
            menu = _inGame->optionsMenu()->coopMenu();
        }
        boost::json::object screen;
        screen["open"] = menu && menu->isOpen();
        screen["text"] = menu ? menu->statusText() : std::string();
        _console.printLine(compact(screen));
    });
    _console.registerCommand("checkpoint", "write the area checkpoint now (area entry does this)", [this](const ConsoleArgs &) {
        requestAreaCheckpoint();
        _console.printLine("checkpoint requested");
    });
    _console.registerCommand("defeatchoice", "party wipe: pick a death-screen choice: defeatchoice <retry|last|load|menu>", [this](const ConsoleArgs &args) {
        auto choice = args[1];
        if (!choice) {
            throw std::runtime_error("Usage: defeatchoice <retry|last|load|menu>");
        }
        std::string name(*choice);
        if (name != "retry" && name != "last" && name != "load" && name != "menu") {
            throw std::runtime_error("defeatchoice: retry, last, load or menu");
        }
        bool done = chooseDefeatOption(name);
        _console.printLine("defeatchoice " + name + (done ? " ok" : " unavailable") +
                           (canRetryArea() ? " checkpoint=1" : " checkpoint=0"));
    });
    _console.registerCommand("coopcode", "co-op host: print the join code as one line of JSON", [this](const ConsoleArgs &) {
        if (!_coop) {
            throw std::runtime_error("no co-op session");
        }
        auto online = _coop->onlineStatus();
        boost::json::object code;
        code["online"] = online.online;
        code["state"] = online.state;
        code["code"] = online.code.empty() ? std::string() : net::displayJoinCode(online.code);
        code["error"] = online.error;
        _console.printLine(compact(code));
    });
    _console.registerCommand("coopinternetinvite", "co-op host: request or inspect a temporary router mapping: coopinternetinvite <start|status>", [this](const ConsoleArgs &args) {
        if (!_coop || !_coop->isHost() || !_coopHostPort) {
            throw std::runtime_error("Internet invites require a direct co-op host");
        }
        const auto action = args[1];
        if (!action || (*action != "start" && *action != "status")) {
            throw std::runtime_error("Usage: coopinternetinvite <start|status>");
        }
        if (*action == "start") {
            requestInternetInvite();
        }
        boost::json::object result;
        result["status"] = internetInviteStatus();
        result["invite"] = internetInvite();
        _console.printLine(compact(result));
    });
    _console.registerCommand("coopreissue", "co-op host: a new join code (the old one stops working)", [this](const ConsoleArgs &) {
        if (!_coop || !_coop->isHost()) {
            throw std::runtime_error("not a co-op host");
        }
        _coop->reissueCode();
        _console.printLine("coop reissue requested");
    });
    _console.registerCommand("coopscenejump", "co-op host (harness): fade out and jump the leader as a scene script does: coopscenejump x y [fade=1]", [this](const ConsoleArgs &args) {
        if (!_coop || !_coop->isHost()) {
            throw std::runtime_error("not a co-op host");
        }
        if (args.size() < 3 || args.size() > 4) {
            throw std::runtime_error("Usage: coopscenejump x y [fade=1]");
        }
        auto leader = _party.getLeader();
        if (!leader) {
            throw std::runtime_error("no leader");
        }
        float x = args.get<float>(1).value();
        float y = args.get<float>(2).value();
        if (args.size() < 4 || args.get<int>(3).value_or(1) != 0) {
            // SetGlobalFadeOut(0, 0) then SetGlobalFadeIn(0, 0.5), as k_pend_door18 starts.
            _globalFade.request(GlobalFade::Direction::Out, 0.0f, 0.0f, glm::vec3(0.0f), GlobalFade::Source::Script);
            _globalFade.request(GlobalFade::Direction::In, 0.0f, 0.5f, glm::vec3(0.0f), GlobalFade::Source::Script);
        }
        // The script's own action (ActionJumpToLocation on the leader), on top of its queue.
        auto location = std::make_shared<Location>(glm::vec3(x, y, leader->position().z), leader->getFacing());
        leader->addActionOnTop(newAction<JumpToLocationAction>(std::move(location)));
        _console.printLine("coop scene jump queued for " + leader->tag());
    });
    _console.registerCommand("coopapprove", "co-op host: answer a join request: coopapprove <client id> [1|0]", [this](const ConsoleArgs &args) {
        if (!_coop || !_coop->isHost()) {
            throw std::runtime_error("not a co-op host");
        }
        auto id = args.get<int>(1);
        if (!id) {
            throw std::runtime_error("Usage: coopapprove <client id> [1|0]");
        }
        bool accept = args.size() < 3 || args.get<int>(2).value_or(1) != 0;
        if (!_coop->answerJoin(static_cast<uint32_t>(*id), accept)) {
            throw std::runtime_error("no pending join request from client " + std::to_string(*id));
        }
        _console.printLine(std::string("coop join ") + (accept ? "accepted" : "declined"));
    });
    _console.registerCommand("coopdump", "co-op client: print the replicated objects as one line of JSON", [this](const ConsoleArgs &) {
        if (!_coop) {
            throw std::runtime_error("no co-op session");
        }
        _console.printLine(compact(_coop->dumpJson()));
    });

    auto clientSession = [this]() -> CoopSession & {
        if (!_coop || !_coop->isClient()) {
            throw std::runtime_error("not a co-op client");
        }
        return *_coop;
    };
    auto submit = [this, clientSession](net::Command command, const std::string &what) {
        auto &session = clientSession();
        if (!session.controlledHostId()) {
            throw std::runtime_error("no companion is assigned yet");
        }
        uint32_t seq = session.submitCommand(command);
        if (!seq) {
            throw std::runtime_error("not connected to a host");
        }
        _console.printLine("coop " + what + " seq=" + std::to_string(seq) + " actor=" + std::to_string(session.controlledHostId()) +
                           " target=" + std::to_string(command.target));
    };
    auto target = [clientSession](const ConsoleArgs &args, size_t index) -> uint32_t {
        auto arg = args[index];
        if (!arg) {
            throw std::runtime_error("expected a target: a host id or a tag");
        }
        uint32_t id = clientSession().resolveHostId(std::string(*arg));
        if (!id) {
            throw std::runtime_error("no replicated object " + std::string(*arg));
        }
        return id;
    };

    _console.registerCommand("coopmove", "co-op client: walk the controlled creature to a point: coopmove x y [run=1]", [=](const ConsoleArgs &args) {
        if (args.size() < 3 || args.size() > 4) {
            throw std::runtime_error("Usage: coopmove x y [run=1]");
        }
        net::Command command;
        command.type = net::CommandType::MoveTo;
        command.point = {parseFloat(args, 1, "x"), parseFloat(args, 2, "y"), 0.0f};
        command.run = args.size() < 4 || args[3].value() != "0";
        if (auto actor = clientSession().localObjectForHost(clientSession().controlledHostId())) {
            command.point.z = actor->position().z;
            // The picked ground's own height, as the host's moveto finds it:
            // the walkable floor under (x, y) nearest the creature's level,
            // so a point on a raised or lowered floor names that floor.
            if (_module && _module->area()) {
                if (auto z = walkmeshElevationAt(_module->area()->pathfinder().uni,
                                                 glm::vec2(command.point.x, command.point.y), command.point.z)) {
                    command.point.z = *z;
                }
            }
        }
        submit(command, "move_to");
    });
    _console.registerCommand("coopattack", "co-op client: attack a creature: coopattack <host id|tag>", [=](const ConsoleArgs &args) {
        net::Command command;
        command.type = net::CommandType::Attack;
        command.target = target(args, 1);
        submit(command, "attack");
    });
    _console.registerCommand("coopuse", "co-op client: use an object as a click does: coopuse <host id|tag>", [=](const ConsoleArgs &args) {
        net::Command command;
        command.type = net::CommandType::UseObject;
        command.target = target(args, 1);
        submit(command, "use_object");
    });
    _console.registerCommand("coopdoor", "co-op client: open a door: coopdoor <host id|tag>", [=](const ConsoleArgs &args) {
        net::Command command;
        command.type = net::CommandType::OpenDoor;
        command.target = target(args, 1);
        submit(command, "open_door");
    });
    _console.registerCommand("coopcancel", "co-op client: clear the controlled creature's actions", [=](const ConsoleArgs &) {
        net::Command command;
        command.type = net::CommandType::Cancel;
        submit(command, "cancel");
    });
    _console.registerCommand("coopitem", "co-op client: use an item: coopitem <item tag|template> [host id|tag]", [=](const ConsoleArgs &args) {
        if (args.size() < 2) {
            throw std::runtime_error("Usage: coopitem <item> [target]");
        }
        net::Command command;
        command.type = net::CommandType::UseItem;
        command.item = std::string(*args[1]).substr(0, 32);
        command.target = args.size() > 2 ? target(args, 2) : 0;
        submit(command, "use_item");
    });
    _console.registerCommand("coopfeat", "co-op client: use a feat: coopfeat <feat id> <host id|tag>", [=](const ConsoleArgs &args) {
        auto feat = args.get<int>(1);
        if (!feat || args.size() != 3) {
            throw std::runtime_error("Usage: coopfeat <feat id> <target>");
        }
        net::Command command;
        command.type = net::CommandType::UseFeat;
        command.param = *feat;
        command.target = target(args, 2);
        submit(command, "use_feat");
    });
    _console.registerCommand("cooppower", "co-op client: use a Force power: cooppower <spell id> [host id|tag]", [=](const ConsoleArgs &args) {
        auto spell = args.get<int>(1);
        if (!spell) {
            throw std::runtime_error("Usage: cooppower <spell id> [target]");
        }
        net::Command command;
        command.type = net::CommandType::UsePower;
        command.param = *spell;
        command.target = args.size() > 2 ? target(args, 2) : 0;
        submit(command, "use_power");
    });
    _console.registerCommand("coopmode", "co-op client: select an implant mode or behaviour: coopmode <implant|behavior> <value> (a form is cooppower <form row>)", [=](const ConsoleArgs &args) {
        auto kind = args[1];
        auto value = args.get<int>(2);
        std::string which = kind ? boost::to_lower_copy(std::string(*kind)) : std::string();
        if ((which != "implant" && which != "behavior") || !value || args.size() != 3) {
            throw std::runtime_error("Usage: coopmode <implant|behavior> <value>");
        }
        net::Command command;
        command.type = net::CommandType::SelectMode;
        command.param = *value;
        command.item = which;
        submit(command, "select_mode");
    });
    _console.registerCommand("coopstealth", "co-op client: ask the host for Stealth Mode, as the Stealth key does: coopstealth <1|0>", [=](const ConsoleArgs &args) {
        auto on = args.get<int>(1);
        if (args.size() != 2 || !on || (*on != 0 && *on != 1)) {
            throw std::runtime_error("Usage: coopstealth <1|0>");
        }
        net::Command command;
        command.type = net::CommandType::Stealth;
        command.param = *on;
        submit(command, "stealth");
    });
    _console.registerCommand("coopskill", "co-op client: use a skill on an object: coopskill <security|computeruse|repair|demolitions> <host id|tag>", [=](const ConsoleArgs &args) {
        static const std::map<std::string, int> kSkills {
            {"computeruse", 0}, {"demolitions", 1}, {"repair", 5}, {"security", 6}};
        auto name = args[1];
        auto skill = name ? kSkills.find(boost::to_lower_copy(std::string(*name))) : kSkills.end();
        if (skill == kSkills.end() || args.size() != 3) {
            throw std::runtime_error("Usage: coopskill <security|computeruse|repair|demolitions> <target>");
        }
        net::Command command;
        command.type = net::CommandType::UseSkill;
        command.param = skill->second;
        command.target = target(args, 2);
        submit(command, "use_skill");
    });
    auto anySession = [this]() -> CoopSession & {
        if (!_coop) {
            throw std::runtime_error("no co-op session");
        }
        return *_coop;
    };
    _console.registerCommand("coopready", "co-op: answer the area-exit ready check: coopready [1|0]", [=](const ConsoleArgs &args) {
        bool ready = args.size() < 2 || args[1].value() != "0";
        if (!anySession().answerReady(ready)) {
            throw std::runtime_error("no ready check is running");
        }
        _console.printLine(std::string("coop ready=") + (ready ? "1" : "0"));
    });
    // Text chat and pings (coopchatsession.cpp)
    auto sayLine = [=](const ConsoleArgs &args, net::ChatChannel channel, const char *usage) {
        std::string text;
        for (size_t i = 1; i < args.size(); ++i) {
            text += (i > 1 ? " " : "") + std::string(*args[i]);
        }
        if (text.empty()) {
            throw std::runtime_error(usage);
        }
        if (!anySession().chatSay(text, channel)) {
            throw std::runtime_error("the line was not sent");
        }
        _console.printLine("coop said");
    };
    _console.registerCommand("coopsay", "co-op: say a line to everyone: coopsay <text>", [=](const ConsoleArgs &args) {
        sayLine(args, net::ChatChannel::All, "Usage: coopsay <text>");
    });
    _console.registerCommand("coopteam", "co-op: say a line to your team (Free Mode): coopteam <text>", [=](const ConsoleArgs &args) {
        sayLine(args, net::ChatChannel::Team, "Usage: coopteam <text>");
    });
    _console.registerCommand("cooppingat", "co-op: ping for everyone: cooppingat [<object tag>|<x> <y> <z>] (default: where you stand)", [=](const ConsoleArgs &args) {
        auto &session = anySession();
        glm::vec3 point(0.0f);
        uint32_t objectId = 0;
        if (auto player = _party.player()) {
            point = player->position();
        }
        if (args.size() == 4) {
            point = glm::vec3(parseFloat(args, 1, "x"), parseFloat(args, 2, "y"), parseFloat(args, 3, "z"));
        } else if (args.size() == 2) {
            std::shared_ptr<Object> object = _module && _module->area() ? _module->area()->getObjectByTag(std::string(*args[1])) : nullptr;
            if (!object) {
                throw std::runtime_error("no object with that tag");
            }
            objectId = object->id();
            point = object->position();
        } else if (args.size() != 1) {
            throw std::runtime_error("Usage: cooppingat [<object tag>|<x> <y> <z>]");
        }
        if (!session.pingAt(point, objectId)) {
            throw std::runtime_error("the ping was not sent");
        }
        _console.printLine("coop pinged");
    });
    _console.registerCommand("coopmute", "co-op host: stop a player chatting and pinging: coopmute <player name>", [=](const ConsoleArgs &args) {
        if (args.size() < 2 || !anySession().chatMute(std::string(*args[1]), true)) {
            throw std::runtime_error("Usage (host only): coopmute <player name>");
        }
        _console.printLine("coop muted " + std::string(*args[1]));
    });
    _console.registerCommand("coopunmute", "co-op host: let a muted player chat again: coopunmute <player name>", [=](const ConsoleArgs &args) {
        if (args.size() < 2 || !anySession().chatMute(std::string(*args[1]), false)) {
            throw std::runtime_error("that player is not muted (host only): coopunmute <player name>");
        }
        _console.printLine("coop unmuted " + std::string(*args[1]));
    });
    _console.registerCommand("coopchat", "co-op: print the last chat lines: coopchat [<lines>]", [=](const ConsoleArgs &args) {
        const auto &lines = anySession().chatLog().lines();
        size_t count = std::min<size_t>(lines.size(), args.size() > 1 ? args.get<int>(1).value_or(10) : 10);
        for (size_t i = lines.size() - count; i < lines.size(); ++i) {
            _console.printLine(lines[i].name + ": " + lines[i].text);
        }
    });
    _console.registerCommand("coopforce","co-op host: move the party now, whoever is ready", [=](const ConsoleArgs &) {
        if (!anySession().forceTransition()) {
            throw std::runtime_error("no ready check is running");
        }
        _console.printLine("coop forced");
    });
    _console.registerCommand("cooppause", "co-op: pause or resume for everyone: cooppause [1|0]", [=](const ConsoleArgs &args) {
        auto &session = anySession();
        bool pause = args.size() < 2 || args[1].value() != "0";
        if (session.isClient()) {
            uint32_t seq = session.submitRequest(net::CommandType::Pause, 0, pause ? 1 : 0);
            if (!seq) {
                throw std::runtime_error("not connected to a host");
            }
            _console.printLine("coop pause seq=" + std::to_string(seq));
            return;
        }
        if (pause != isPaused() && !session.handlePauseKey()) {
            setPaused(pause);
        }
        _console.printLine(std::string("coop paused=") + (isPaused() ? "1" : "0"));
    });
    _console.registerCommand("cooptake", "co-op client: take from the open container: cooptake [all|<host item id>]", [=](const ConsoleArgs &args) {
        auto &session = clientSession();
        auto container = session.statusJson().at("viewing").as_uint64();
        if (!container) {
            throw std::runtime_error("no container is open");
        }
        int32_t item = 0;
        if (args.size() > 1 && args[1].value() != "all") {
            auto id = args.get<int>(1);
            if (!id) {
                throw std::runtime_error("Usage: cooptake [all|<host item id>]");
            }
            item = *id;
        }
        uint32_t seq = session.submitRequest(net::CommandType::TakeItem, static_cast<uint32_t>(container), item);
        _console.printLine("coop take seq=" + std::to_string(seq) + " container=" + std::to_string(container));
    });
    _console.registerCommand("coopclose", "co-op client: close the open container screen", [=](const ConsoleArgs &) {
        if (!clientSession().clientContainerClose()) {
            throw std::runtime_error("not a co-op client");
        }
        _console.printLine("coop closed");
    });
    _console.registerCommand("cooppick", "co-op client: pick a free companion: cooppick <tag>", [=](const ConsoleArgs &args) {
        if (args.size() != 2) {
            throw std::runtime_error("Usage: cooppick <tag>");
        }
        uint32_t seq = clientSession().submitRequest(net::CommandType::PickSlot, 0, 0, std::string(*args[1]));
        _console.printLine("coop pick seq=" + std::to_string(seq));
    });
    // Co-op completeness: the client's own inventory, equipment and level-up,
    // through the same calls its action bar, equipment and level-up screens make.
    auto sharedItem = [this](const std::string &which) -> std::shared_ptr<Item> {
        auto player = _party.player();
        if (!player) {
            return nullptr;
        }
        for (const auto &item : player->items()) {
            if (item && (boost::iequals(item->blueprintResRef(), which) || boost::iequals(item->tag(), which))) {
                return item;
            }
        }
        // What the controlled creature wears on an arm or the belt, as the bar offers it.
        if (auto leader = _party.getLeader()) {
            for (const auto &[slot, item] : leader->equipment()) {
                if (item && isWornActivationSlot(slot) &&
                    (boost::iequals(item->blueprintResRef(), which) || boost::iequals(item->tag(), which))) {
                    return item;
                }
            }
        }
        return nullptr;
    };
    _console.registerCommand("coopuseitem", "co-op client: use a shared inventory item as the action bar does: coopuseitem <template|tag> [host id|tag]", [=](const ConsoleArgs &args) {
        if (args.size() < 2) {
            throw std::runtime_error("Usage: coopuseitem <item> [target]");
        }
        auto &session = clientSession();
        auto item = sharedItem(std::string(*args[1]));
        if (!item) {
            throw std::runtime_error("no shared inventory item " + std::string(*args[1]));
        }
        uint32_t targetId = args.size() > 2 ? target(args, 2) : 0;
        session.clientUseItem(item, targetId);
        _console.printLine("coop use_item host_item=" + std::to_string(session.clientHostItemId(item->id())));
    });
    _console.registerCommand("areamusic", "the current area's music and ambient settings through upstream's Area setters, as the music routines set them: areamusic <day|night|battle|delay|music|ambient|ambientnight|ambientvolume|ambientplay> <value>", [=](const ConsoleArgs &args) {
        auto value = args.get<int>(2);
        if (args.size() != 3 || !value) {
            throw std::runtime_error("Usage: areamusic <setting> <value>");
        }
        if (!_module || !_module->area()) {
            throw std::runtime_error("no area");
        }
        auto &area = *_module->area();
        const std::string setting = boost::to_lower_copy(std::string(*args[1]));
        if (setting == "day") {
            area.setMusicDayTrack(*value, false);
        } else if (setting == "night") {
            area.setMusicNightTrack(*value, false);
        } else if (setting == "battle") {
            area.setBattleMusicTrack(*value);
        } else if (setting == "delay") {
            area.setMusicDelay(*value);
        } else if (setting == "music") {
            area.playMusic(*value != 0);
        } else if (setting == "ambient") {
            area.setAmbientSoundDayTrack(*value);
        } else if (setting == "ambientnight") {
            area.setAmbientSoundNightTrack(*value);
        } else if (setting == "ambientvolume") {
            area.setAmbientSoundDayVolume(*value);
        } else if (setting == "ambientplay") {
            area.playAmbientSound(*value != 0);
        } else {
            throw std::runtime_error("unknown setting " + setting);
        }
        const auto &audio = area.ambientAudio();
        _console.printLine("areamusic day=" + std::to_string(audio.musicDay) + " night=" + std::to_string(audio.musicNight) +
                           " battle=" + std::to_string(audio.musicBattle) + " ambient=" + std::to_string(audio.ambientSoundDay) +
                           " volume=" + std::to_string(audio.ambientSoundDayVolume));
    });
    _console.registerCommand("coopmine", "co-op client: set a mine from the shared inventory at a point, as the mines slot does: coopmine <template|tag> <x> <y> [z]", [=](const ConsoleArgs &args) {
        auto x = args.get<float>(2);
        auto y = args.get<float>(3);
        if (args.size() < 4 || args.size() > 5 || !x || !y) {
            throw std::runtime_error("Usage: coopmine <item> <x> <y> [z]");
        }
        auto &session = clientSession();
        auto item = sharedItem(std::string(*args[1]));
        if (!item) {
            throw std::runtime_error("no shared inventory item " + std::string(*args[1]));
        }
        auto leader = _party.getLeader();
        float z = args.size() == 5 && args.get<float>(4) ? *args.get<float>(4) : (leader ? leader->position().z : 0.0f);
        net::Command command;
        command.type = net::CommandType::SetMine;
        command.param = static_cast<int32_t>(session.clientHostItemId(item->id()));
        command.point = {*x, *y, z};
        submit(command, "set_mine");
    });
    _console.registerCommand("coopequip", "co-op client: equip a shared inventory item on the companion as the equipment screen does: coopequip <template|tag|none> <slot>", [=](const ConsoleArgs &args) {
        auto slot = args.get<int>(2);
        if (args.size() != 3 || !slot) {
            throw std::runtime_error("Usage: coopequip <item|none> <slot>");
        }
        auto &session = clientSession();
        std::shared_ptr<Item> item;
        if (!boost::iequals(std::string(*args[1]), "none")) {
            item = sharedItem(std::string(*args[1]));
            if (!item) {
                throw std::runtime_error("no shared inventory item " + std::string(*args[1]));
            }
        }
        session.clientEquip(item, *slot);
        _console.printLine("coop equip slot=" + std::to_string(*slot) + " host_item=" + std::to_string(item ? session.clientHostItemId(item->id()) : 0));
    });
    _console.registerCommand("cooplevelup", "co-op client: level up the companion through the level-up screens (Recommended): cooplevelup", [=](const ConsoleArgs &) {
        auto &session = clientSession();
        auto member = std::dynamic_pointer_cast<Creature>(session.localObjectForHost(session.controlledHostId()));
        if (!member) {
            throw std::runtime_error("no companion");
        }
        if (!session.clientMayLevelUp()) {
            throw std::runtime_error("no level-up allowed now");
        }
        auto outcome = levelUpThroughScreen(member, true);
        _console.printLine("coop levelup " + (outcome.empty() ? std::string("(screens did not run)") : outcome));
    });
    _console.registerCommand("coophandover", "co-op host: hand a terminal or console to a player: coophandover <client id> <object id|tag> [1|0]", [this](const ConsoleArgs &args) {
        if (!_coop || !_coop->isHost()) {
            throw std::runtime_error("not a co-op host");
        }
        auto client = args.get<int>(1);
        if (!client || args.size() < 3) {
            throw std::runtime_error("Usage: coophandover <client id> <object id|tag> [1|0]");
        }
        std::string which(*args[2]);
        std::shared_ptr<Object> object;
        if (std::all_of(which.begin(), which.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
            object = getObjectById(static_cast<uint32_t>(std::stoul(which)));
        } else if (_module && _module->area()) {
            object = _module->area()->getObjectByTag(which);
        }
        if (!object) {
            throw std::runtime_error("no object " + which);
        }
        bool on = args.size() < 4 || args.get<int>(3).value_or(1) != 0;
        if (!_coop->handOver(static_cast<uint32_t>(*client), object->id(), on)) {
            throw std::runtime_error("no client " + std::to_string(*client));
        }
        _console.printLine("coop handover " + std::string(on ? "on " : "off ") + std::to_string(object->id()));
    });
    // Minigames
    _console.registerCommand("mganim", "swoop race: what an animation of the player's models drives, and the animations played lately: mganim [name]", [this](const ConsoleArgs &args) {
        std::string recent;
        for (const auto &name : _swoopRace.recentAnimations()) {
            recent += (recent.empty() ? "\"" : ",\"") + name + "\"";
        }
        std::string described = _swoopRace.describeAnimation(args.size() > 1 ? std::string(*args[1]) : std::string());
        _console.printLine("{\"recent\":[" + recent + "],\"engineSound\":\"" + _swoopRace.engineSound() + "\",\"animation\":" + described + "}");
    });
    _console.registerCommand("coopmg", "co-op: the running minigame's co-op side (owner, inputs, the client's playback) as JSON", [this](const ConsoleArgs &) {
        if (!_coop) {
            _console.printLine("{\"role\":\"none\"}");
            return;
        }
        _console.printLine(boost::json::serialize(_coop->miniGameJson()));
    });
    _console.registerCommand("coophandmg", "co-op host: hand the running minigame to a player, or take it back: coophandmg <client id> [1|0]", [this](const ConsoleArgs &args) {
        if (!_coop || !_coop->isHost()) {
            throw std::runtime_error("not a co-op host");
        }
        auto client = args.get<int>(1);
        if (!client) {
            throw std::runtime_error("Usage: coophandmg <client id> [1|0]");
        }
        bool on = args.size() < 3 || args.get<int>(2).value_or(1) != 0;
        if (!_coop->handMiniGame(static_cast<uint32_t>(*client), on)) {
            throw std::runtime_error("no minigame running, or no such player");
        }
        _console.printLine(std::string("coop minigame ") + (on ? "handed to " : "taken back from ") + std::to_string(*client));
    });
    _console.registerCommand("coopmgquit", "co-op client: let go of the minigame this player drives (the host plays it out)", [this](const ConsoleArgs &) {
        if (!_coop || !_coop->clientQuitMiniGame()) {
            throw std::runtime_error("not driving a minigame");
        }
        _console.printLine("coop minigame quit");
    });
    // Free Mode
    _console.registerCommand("coopnewguest", "co-op Free Mode client: make the guest character with quick character generation: coopnewguest [class slot 0-5] [name]", [=](const ConsoleArgs &args) {
        auto &session = clientSession();
        if (!session.clientNeedsGuest()) {
            throw std::runtime_error("no guest character is needed");
        }
        int slot = args.size() > 1 ? args.get<int>(1).value_or(2) : 2;
        std::string name = args.size() > 2 ? std::string(*args[2]) : std::string();
        if (!_charGen) {
            _charGen = tryLoadGUI<CharacterGeneration>();
        }
        if (!_charGen) {
            throw std::runtime_error("Character generation GUI is unavailable");
        }
        // The class buttons are set up when a creation starts, not when the
        // screen loads: a guest's creation starts here as a new game's does.
        _charGen->startCreation();
        _charGen->finishQuickForAutomation(slot, name);
        _console.printLine("coop guest " + session.guestPath().string());
    });
    auto storeItem = [this](bool buying, const std::string &which) -> std::shared_ptr<Item> {
        auto items = buying ? _storeSession.stock() : _storeSession.sellable();
        for (const auto &item : items) {
            if (item && (boost::iequals(item->blueprintResRef(), which) || boost::iequals(item->tag(), which))) {
                return item;
            }
        }
        return nullptr;
    };
    _console.registerCommand("coopbuy", "co-op client: buy from the open store as its Buy button does: coopbuy <template|tag>", [=](const ConsoleArgs &args) {
        if (args.size() != 2) {
            throw std::runtime_error("Usage: coopbuy <item>");
        }
        clientSession();
        auto item = storeItem(true, std::string(*args[1]));
        if (!item) {
            throw std::runtime_error("the store has no " + std::string(*args[1]));
        }
        auto result = _storeSession.buy(item);
        _console.printLine(std::string("coop buy ") + StoreSession::describe(result));
    });
    _console.registerCommand("coopsell", "co-op client: sell to the open store as its Sell button does: coopsell <template|tag>", [=](const ConsoleArgs &args) {
        if (args.size() != 2) {
            throw std::runtime_error("Usage: coopsell <item>");
        }
        clientSession();
        auto item = storeItem(false, std::string(*args[1]));
        if (!item) {
            throw std::runtime_error("nothing to sell called " + std::string(*args[1]));
        }
        auto result = _storeSession.sell(item);
        _console.printLine(std::string("coop sell ") + StoreSession::describe(result));
    });
    _console.registerCommand("coopbench", "co-op client: drive the workbench or lab screen as its buttons do: coopbench [state|item <template>|slot <n>|install <part template>|remove <slot>|assemble|craft <template>|break <template>|close|send remove|upgrade <item> <n>]", [=](const ConsoleArgs &args) {
        auto &session = clientSession();
        auto &screen = session.benchScreen();
        std::string verb = args.size() > 1 ? boost::to_lower_copy(std::string(*args[1])) : std::string("state");
        std::string what = args.size() > 2 ? std::string(*args[2]) : std::string();
        GuestBenchGUI *gui = _screen == Screen::Upgrade ? _upgrade.get() : nullptr;
        if (verb == "state") {
            boost::json::object root;
            root["screen"] = gui && gui->guest();
            root["open"] = screen.open();
            root["kind"] = screen.lab() ? "lab" : "workbench";
            root["page"] = gui ? static_cast<int>(gui->page()) : -1;
            root["rejection"] = screen.rejection();
            boost::json::array items;
            for (const auto &entry : screen.view().items) {
                boost::json::array slots;
                for (const auto &slot : entry.slots) {
                    slots.push_back(boost::json::value(slot.installedRow));
                }
                items.push_back(boost::json::object {{"id", entry.id}, {"resref", entry.resref}, {"upgrades", entry.upgrades},
                                              {"local", screen.localId(entry.id)}, {"slots", std::move(slots)}});
            }
            root["items"] = std::move(items);
            boost::json::array parts;
            for (const auto &entry : screen.view().parts) {
                parts.push_back(boost::json::value(entry.resref + "@" + std::to_string(entry.id)));
            }
            root["parts"] = std::move(parts);
            root["recipes"] = screen.recipes().size();
            root["breakdown"] = screen.breakdowns().size();
            if (gui && gui->bench().isEditing()) {
                boost::json::array staged;
                for (const auto &slot : gui->bench().slots()) {
                    staged.push_back(boost::json::value(slot.installedRow));
                }
                root["staged"] = std::move(staged);
            }
            _console.printLine(boost::json::serialize(root));
            return;
        }
        if (verb == "send") {
            // Test seam: a request as a stale screen would send it: send remove <item> <slot> | send upgrade <item> <part>.
            auto item = args.get<uint32_t>(3).value_or(0);
            auto value = args.get<int>(4).value_or(-1);
            bool sent = what == "remove"    ? session.clientBenchRemove(item, value)
                        : what == "upgrade" ? session.clientBenchUpgrade(item, static_cast<uint32_t>(std::max(0, value)))
                                            : false;
            _console.printLine(std::string("coop bench send ") + (sent ? "sent" : "refused"));
            return;
        }
        if (!gui || !gui->guest()) {
            throw std::runtime_error("no guest bench screen is open");
        }
        auto byTemplate = [](const std::vector<std::shared_ptr<Item>> &items, const std::string &which) -> std::shared_ptr<Item> {
            for (const auto &item : items) {
                if (item && (boost::iequals(item->blueprintResRef(), which) || boost::iequals(item->tag(), which))) {
                    return item;
                }
            }
            return nullptr;
        };
        if (verb == "item") {
            auto item = byTemplate(gui->bench().partyItems(UpgradeCategory::None), what);
            if (!item) {
                throw std::runtime_error("the bench has no " + what);
            }
            gui->openItem(item);
            _console.printLine("coop bench item " + what);
        } else if (verb == "install" || verb == "remove") {
            if (gui->page() != GuestBenchGUI::Page::Slots) {
                throw std::runtime_error("no item is open on the bench");
            }
            bool done = false;
            if (verb == "install") {
                // As double-clicking the part in the first slot that lists it.
                for (int i = 0; i < static_cast<int>(gui->bench().slots().size()) && !done; ++i) {
                    if (auto part = byTemplate(gui->bench().candidates(i), what)) {
                        gui->slotsPanel().selectSlot(i);
                        done = gui->bench().install(i, part);
                    }
                }
            } else {
                auto slot = args.get<int>(2).value_or(-1);
                gui->slotsPanel().selectSlot(std::max(0, slot));
                done = gui->bench().remove(slot);
            }
            gui->slotsPanel().refresh();
            _console.printLine(std::string("coop bench ") + verb + (done ? " staged" : " refused"));
        } else if (verb == "slot") {
            // A slot button on the slots page.
            if (gui->page() != GuestBenchGUI::Page::Slots) {
                throw std::runtime_error("no item is open on the bench");
            }
            gui->slotsPanel().selectSlot(std::max(0, args.get<int>(2).value_or(0)));
            _console.printLine("coop bench slot " + std::to_string(gui->slotsPanel().selectedSlot()));
        } else if (verb == "assemble") {
            if (gui->page() != GuestBenchGUI::Page::Slots) {
                throw std::runtime_error("no item is open on the bench");
            }
            bool sent = gui->assemble();
            _console.printLine(std::string("coop bench assemble ") + (sent ? "sent" : "nothing"));
        } else if (verb == "craft" || verb == "break") {
            auto mode = verb == "craft" ? GuestCraftingPanel::Mode::Create : GuestCraftingPanel::Mode::BreakDown;
            if (gui->page() != GuestBenchGUI::Page::Crafting || gui->craftingPanel().mode() != mode) {
                gui->openCrafting(mode);
            }
            int row = gui->craftingPanel().rowOf(what);
            if (row < 0) {
                throw std::runtime_error("the bench lists no " + what);
            }
            bool sent = gui->craftingPanel().activate(row);
            _console.printLine(std::string("coop bench ") + verb + (sent ? " sent" : " refused"));
        } else if (verb == "close") {
            gui->close();
            _console.printLine("coop bench closed");
        } else {
            throw std::runtime_error("Usage: coopbench [state|item|install|remove|assemble|craft|break|close]");
        }
    });
    _console.registerCommand("coopoffer", "co-op Free Mode client: answer the store or minigame prompt: coopoffer [1|0]", [=](const ConsoleArgs &args) {
        bool yes = args.size() < 2 || args.get<int>(1).value_or(1) != 0;
        if (!clientSession().clientAnswerOffer(yes)) {
            throw std::runtime_error("no prompt is open");
        }
        _console.printLine(std::string("coop offer ") + (yes ? "yes" : "no"));
    });
    _console.registerCommand("coopprompts", "co-op: show prompts in a headless run (screenshots): coopprompts [1|0]", [this](const ConsoleArgs &args) {
        if (!_coop) {
            throw std::runtime_error("no co-op session");
        }
        _coop->setForcePrompts(args.size() < 2 || args.get<int>(1).value_or(1) != 0);
        _console.printLine("coop prompts set");
    });
    _console.registerCommand("coopguestscreen", "co-op Free Mode client: open character generation for the guest character", [=](const ConsoleArgs &) {
        clientSession().clientOpenGuestCreation();
        _console.printLine("coop guest creation open");
    });
    _console.registerCommand("coopcredits", "co-op Free Mode host test seam: set a guest's credits: coopcredits <client id> <amount>", [this](const ConsoleArgs &args) {
        auto id = args.get<int>(1);
        auto amount = args.get<int>(2);
        if (!_coop || !_coop->isHost() || !id || !amount) {
            throw std::runtime_error("Usage (host): coopcredits <client id> <amount>");
        }
        if (!_coop->setGuestCredits(static_cast<uint32_t>(*id), *amount)) {
            throw std::runtime_error("no guest for client " + std::to_string(*id));
        }
        _console.printLine("coop credits " + std::to_string(*amount));
    });
    _console.registerCommand("coopresult", "co-op client: the host's answer to a command: coopresult <seq>", [=](const ConsoleArgs &args) {
        auto seq = args.get<uint32_t>(1);
        if (!seq) {
            throw std::runtime_error("Usage: coopresult <seq>");
        }
        auto *result = clientSession().commandResult(*seq);
        if (!result) {
            _console.printLine("{\"seq\":" + std::to_string(*seq) + ",\"pending\":true}");
            return;
        }
        _console.printLine("{\"seq\":" + std::to_string(result->seq) + ",\"accepted\":" + (result->accepted ? "true" : "false") +
                           ",\"reason\":\"" + net::commandRejectName(result->reason) + "\",\"hostTick\":" + std::to_string(result->hostTick) + "}");
    });
}

std::string coopBuildVersion(const std::filesystem::path &executable) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "reone-coop/p%u/%016llx", static_cast<unsigned>(net::kProtocolVersion),
                  static_cast<unsigned long long>(net::hashFile(executable)));
    return buffer;
}

std::shared_ptr<CoopSession> startCoopSession(Game &game, const CoopLaunch &launch, std::string &error) {
    // Main-thread finalization only. Production entry points enqueue the file
    // worker through Game::beginCoopSession instead of hashing in this function.
    if (!game._coopPreparedFiles) {
        error = "co-op file preparation has not completed; use beginCoopSession";
        return nullptr;
    }
    if (launch.role == CoopRole::None) {
        return nullptr;
    }
    // Two-player only (issue #245): Host Co-op (Paired Mode) is the one mode.
    // "story" (Host Three-Player, from an older caller) hosts it too.
    const std::string mode = coopPlayerHostMode(launch.mode);
    if (mode != "paired" && !(launch.role == CoopRole::Client && mode.empty())) {
        error = "--coop-mode must be paired";
        return nullptr;
    }
    CoopConfig config;
    config.role = launch.role;
    config.mode = mode;
    config.maxClients = 1; // one guest
    config.password = launch.password;
    config.playerName = launch.playerName.empty() ? std::string(launch.role == CoopRole::Host ? "Host" : "Player") : launch.playerName;
    config.hostOnlyTransitions = launch.hostOnlyTransitions;
    config.hostOnlyScenes = launch.hostOnlyScenes;
    config.noPause = launch.noPause;
    config.pauseCooldown = launch.pauseCooldown;
    config.enemyScaling = launch.enemyScaling;
    config.build = game._coopPreparedFiles->build;
    // Bring your own files: only fingerprints cross the wire.
    config.k1 = game._coopPreparedFiles->k1;
    config.k2 = game._coopPreparedFiles->k2;
    info("Co-op: build " + config.build + "; K1 " + net::describeFingerprint(config.k1) +
         (config.k2.present ? "; K2 " + net::describeFingerprint(config.k2) : std::string()));

    // Sharing logs with the host (cooplogshare.h): a host keeps what its guests
    // send beside the executable, as it keeps its saves; a guest streams the log
    // this game writes, while its player's answer to the prompt is yes.
    if (launch.role == CoopRole::Host) {
        std::error_code ec;
        auto root = !launch.executablePath.empty() ? launch.executablePath.parent_path() : std::filesystem::current_path(ec);
        config.logInbox = coopLogSessionFolder(root);
    } else if (const auto &log = Logger::instance.filename()) {
        std::error_code ec;
        config.logFile = std::filesystem::absolute(*log, ec);
    }
    if (launch.role == CoopRole::Client && !game.options().game.configurationPath.empty()) {
        config.rejoinStore = game.options().game.configurationPath.parent_path() / "coop_rejoin.json";
        const auto inviteAddresses = net::peerInviteAddresses(launch.address);
        const auto &address = inviteAddresses.size() == 1 ? inviteAddresses.front() : launch.address;
        config.sessionKey = !launch.code.empty() ? "code:" + launch.code : "addr:" + address;
    }
    config.askToJoin = launch.askToJoin < 0 ? !game.options().graphics.headless : launch.askToJoin == 1;
    if (config.dedicated) {
        config.askToJoin = false; // nobody at the host to press Accept
    }

    net::OnlineConfig online;
    online.service = launch.service;
    online.relayOnly = launch.relayOnly;
    // The same way in again after a drop (reconnect): a code is resolved anew.
    CoopTransportFactory open;
    if (launch.role == CoopRole::Host) {
        open = [launch, online, max = config.maxClients](std::string &error) {
            return launch.service.empty() ? net::createHostTransport(launch.port, max, error)
                                          : net::createOnlineHostTransport(launch.port, max, online, error);
        };
    } else if (!launch.code.empty()) {
        if (launch.service.empty()) {
            error = "joining by code needs a join-code service (--coop-server)";
            return nullptr;
        }
        open = [code = launch.code, online](std::string &error) { return net::createCodeClientTransport(code, online, error); };
    } else {
        // Resolve direct host:port addresses once on initial connect so
        // automatic reconnect attempts reuse the numeric endpoint instead of
        // blocking the game thread on getaddrinfo during network blips.
        std::string resolvedAddress = launch.address;
        if (net::peerInviteAddresses(launch.address).empty()) {
            if (auto resolved = net::resolveEndpointAddress(launch.address)) {
                resolvedAddress = *resolved;
            }
        }
        open = [address = std::move(resolvedAddress)](std::string &error) { return net::createClientTransport(address, error); };
    }
    auto transport = open(error);
    if (!transport) {
        return nullptr;
    }
    auto session = std::make_shared<CoopSession>(game, std::move(config), std::move(transport));
    if (launch.role == CoopRole::Client) {
        session->setReconnect(open);
        // Kept for Quick reconnect: the same way in, as the same player.
        game._coopJoinTarget = std::make_shared<CoopLaunch>(launch);
    } else {
        game._coopJoinTarget.reset();
    }
    game.setCoopSession(session);
    if (launch.role == CoopRole::Host && launch.service.empty()) {
        game._coopHostPort = launch.port;
    }
    return session;
}

} // namespace game

} // namespace reone
