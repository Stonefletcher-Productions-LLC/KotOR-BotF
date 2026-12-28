/* Copyright (c) 2026 The reone project contributors */

// Free Mode guests in the host's scenes, and the factions every guest sees
// (docs/guest_scenes.md).
//
// Scenes: a script that jumps the host's leader in a shared scene (a
// conversation, a cutscene, a fade it started) takes the guests standing in
// the area along, to free spots around the leader's destination, on the same
// tick and so under the same fade. When a scene ends, a guest the leader can
// no longer be reached from (behind a door the scene sealed) is brought to the
// leader. Guests that left for the scene come back beside the leader anyway.
//
// Factions: a guest's client runs no scripts, so the host replicates each
// creature's faction (EntityState::faction) and its reputation table
// (ReputationTable); the client's own hostility tests then agree with the
// host's for the guest's character.

#include "reone/game/coopsession.h"

#include <algorithm>

#include <boost/format.hpp>
#include <glm/gtx/norm.hpp>

#include "reone/game/coopstandin.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/pathfinder.h"
#include "reone/game/reputes.h"
#include "reone/system/logutil.h"

using namespace reone::net;

namespace reone {

namespace game {

namespace {

/** A jump this soon after a scene was running still belongs to it (a fade-out, then the move, then the dialog). */
constexpr float kSceneJumpSeconds = 3.0f;
/** Scripted moves shorter than this stage a scene in place; they are not travel. */
constexpr float kMinTravelJump = 2.0f;
/** Ticks between checking the host's reputation table for changes. */
constexpr uint64_t kReputationCheckTicks = 10;
/** A conversation starting this soon after a module load waits for guests still loading it, at most this long. */
constexpr float kConversationHoldSeconds = 10.0f;
/** A held conversation waits while a join prompt is up (the host answering), at most this long in all. */
constexpr float kConversationHoldForPromptSeconds = 60.0f;

/** A leader this far from where it stood when a player's character went away was moved by the scene: the party goes with it. */
constexpr float kPartyMovedDistance = 4.0f;
/** A remembered spot the walkmesh moves a character further than this from is no longer the spot. */
constexpr float kAwaySpotSlack = 1.5f;
/** A spot for a character going with a scene is looked for this far round where it is asked. */
constexpr float kSceneSpotReach = 10.0f;
/** A character a scene left where it does not fit moves to a free spot this near, else beside the leader. */
constexpr float kSettleReach = 3.0f;
/** A wall this much inside a character's personal space does not make its spot one it does not fit on. */
constexpr float kSettleWallTolerance = 0.1f;

/** Can a character standing at from walk to to? Same walkmesh region, and no closed locked door between them when a plan can be made. */
bool reachable(Area &area, const glm::vec3 &from, const glm::vec3 &to) {
    auto &pathfinder = area.pathfinder();
    if (pathfinder.uni.regions.empty()) {
        return true; // no walkmesh to ask (a test area)
    }
    if (!pathExists(pathfinder, from, to)) {
        return false;
    }
    area.refreshPathBarriers();
    bool slot = std::any_of(pathfinder.paths.begin(), pathfinder.paths.end(), [](const AStarPath &path) { return !path.active; });
    if (!slot) {
        return true;
    }
    if (auto path = createPath(pathfinder, from, to)) {
        releasePath(pathfinder, *path);
        return true;
    }
    return false;
}

} // namespace

bool CoopSession::hostGuestsStayOutsideRing() const {
    auto module = _game.module();
    return pairedMode() && module && coopStandInDuelRing(module->name());
}

bool CoopSession::hostSharedScene() const {
    // A workbench's own talk is the host's personal screen, not a scene.
    bool personal = coopPersonalConversation(_game);
    if (_game._movie || (!personal && _game.isConversationActive())) {
        return true;
    }
    if (_game._globalFade.opacity() > 0.0f || _game._globalFade.fading() || _game._globalFade.dialogPending()) {
        return true;
    }
    auto leader = _game.party().getLeader();
    return leader && ((leader->isInConversation() && !personal) || coopLeaderHeldForScene(*leader));
}

void CoopSession::hostUpdateScenes() {
    if (_inModuleSnapshot) {
        return;
    }
    bool on = hostSharedScene();
    if (on) {
        _sceneTick = _game.tickCount();
    }
    if (_sceneWasOn && !on) {
        if (auto leader = _game.party().getLeader()) {
            hostPullAlongSealedGuests(*leader);
        }
    }
    _sceneWasOn = on;
}

void CoopSession::onScriptedJump(const Object &actor, const glm::vec3 &from, const glm::vec3 &to) {
    if (!isHost() || !usesGuestCharacters() || _inModuleSnapshot) {
        return;
    }
    auto leader = _game.party().getLeader();
    if (!leader || leader->id() != actor.id()) {
        // Scripts move "the party" member by member; the leader's jump moves the guests.
        return;
    }
    if (glm::distance2(glm::vec2(from), glm::vec2(to)) < kMinTravelJump * kMinTravelJump) {
        return;
    }
    uint64_t grace = static_cast<uint64_t>(kSceneJumpSeconds * static_cast<float>(std::max(1, _game.tickRate())));
    bool recent = _sceneTick != 0 && _game.tickCount() <= _sceneTick + grace;
    bool scene = hostSharedScene();
    size_t present = std::count_if(_clients.begin(), _clients.end(), [](const auto &entry) { return entry.second.guestId != 0; });
    info("Co-op: a script jumps the leader to (" + std::to_string(to.x) + ", " + std::to_string(to.y) + ")" +
         (scene ? " in a scene" : recent ? " just after a scene" : " in free play") + "; " + std::to_string(present) +
         " guest characters in the world");
    if (!scene && !recent) {
        return;
    }
    if (hostGuestsStayOutsideRing()) {
        // The duel's scene puts the leader into the ring; the guest's
        // character watches from the cantina floor.
        info("Co-op: the guests' characters stay outside " + _game.module()->name() + "'s duel ring");
        return;
    }
    hostMoveGuestsWith(*leader, to);
}

void CoopSession::hostMoveGuestsWith(const Creature &leader, const glm::vec3 &destination) {
    auto module = _game.module();
    if (!module || !module->area()) {
        return;
    }
    auto &area = *module->area();
    int index = 0;
    for (auto &[connection, client] : _clients) {
        auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
        if (!creature || !creature->isRuntimeLive()) {
            continue;
        }
        // The stand-ins' formation around the leader, each spot made free of
        // other creatures; a spot the destination does not join (the far side
        // of a wall) is passed over for one around the destination itself,
        // and so is one in an exit's mouth (the Ebon Hawk's ramp foot after a
        // cutscene), as for a stand-in placed beside the leader.
        glm::vec3 spot = hostSceneSpot(area, *creature, leader, destination, index, /*anchorFirst=*/false,
                                       client.name + "'s character");
        ++index;
        creature->clearAllActions();
        creature->setPosition(spot);
        creature->setFacing(leader.getFacing());
        creature->snapPresentation();
        area.determineObjectRoom(*creature);
        ++_guestSceneJumps;
        info("Co-op: " + client.name + "'s character goes with the scene to (" + std::to_string(spot.x) + ", " +
             std::to_string(spot.y) + ")");
    }
}

glm::vec3 CoopSession::hostSceneSpot(Area &area, Creature &creature, const Creature &leader, const glm::vec3 &anchor,
                                     int index, bool anchorFirst, const std::string &who) {
    // Every spot is clear of furniture, doors and creatures, with a way to
    // the anchor (hostFreeSpotNear).
    const glm::vec3 nearest = hostFreeSpotNear(area, creature, anchor, anchor, kSceneSpotReach).value_or(anchor);
    const auto exits = hostAreaExits(area);
    const float clearance = coopExitClearance(creature.creaturePersonalSpace(), leader.creaturePersonalSpace());
    // A test area has no walkmesh to ask: every spot joins.
    const Pathfinder &pathfinder = area.pathfinder();
    const bool anyWay = pathfinder.uni.regions.empty();
    std::vector<glm::vec3> positions;
    std::vector<CoopSpotFacts> spots;
    std::vector<const Trigger *> nearestExits;
    auto offer = [&](const glm::vec3 &position, bool joined) {
        const Trigger *exit = nullptr;
        CoopSpotFacts spot = hostSpotExitFacts(exits, position, exit);
        spot.landed = joined;
        positions.push_back(position);
        spots.push_back(spot);
        nearestExits.push_back(exit);
    };
    if (anchorFirst) {
        offer(nearest, true);
    }
    for (const auto &offset : coopStandInOffsets(leader.getFacing(), index)) {
        const glm::vec3 asked = anchor + glm::vec3(offset, 0.0f);
        const auto candidate = hostFreeSpotNear(area, creature, asked, anchor, kSceneSpotReach);
        offer(candidate.value_or(asked), candidate && (anyWay || pathExists(pathfinder, anchor, *candidate)));
    }
    const int pick = coopPickPlacementSpot(spots, clearance);
    logPassedOverSpots(who, positions, spots, nearestExits, pick, clearance);
    return pick < 0 ? nearest : positions[pick];
}

void CoopSession::hostSettleGuestAfterScene(HostClient &client, Creature &creature, const Creature &leader, int index) {
    const auto away = client.away;
    client.away = HostClient::AwaySpot();
    auto module = _game.module();
    if (!module || !module->area() || creature.isDead() || &creature == &leader) {
        return;
    }
    auto &area = *module->area();
    const glm::vec3 from = creature.position();
    // A cinematic can walk the party through a gate, then close it just
    // after control returns. The path is still open at the end of the scene.
    // Apply the same travel rule as for a despawned guest, unless the scene
    // already brought this character along or deliberately staged a duel.
    const bool traveled = client.hiddenForScene && away.valid && !hostGuestsStayOutsideRing() &&
                          glm::distance(glm::vec2(leader.position()), glm::vec2(away.leader)) > kPartyMovedDistance &&
                          glm::distance(glm::vec2(from), glm::vec2(leader.position())) > kPartyMovedDistance;
    if (traveled) {
        auto spot = hostSceneSpot(area, creature, leader, leader.position(), index, true, client.name + "'s character");
        creature.setPosition(spot);
        creature.setFacing(leader.getFacing());
        creature.snapPresentation();
        area.determineObjectRoom(creature);
        client.steerStayRun = 0;
        ++_guestsPulledAlong;
        info("Co-op: the cinematic moved the party; " + client.name + "'s character rejoins the leader");
        return;
    }
    if (area.isFreeCreatureSpot(creature, from, kSettleWallTolerance)) {
        return;
    }
    const float facing = creature.getFacing();
    if (!hostMoveToFreeSpot(creature, leader.position(), kSettleReach) &&
        !hostPlaceBesideLeader(creature, leader, index, client.name + "'s character")) {
        creature.setPosition(from); // nothing moves when no spot is found
        creature.setFacing(facing);
        info(LogChannel::Global, "Co-op: %s's character does not fit at (%.2f, %.2f) after the scene, and no free spot was found",
             client.name, from.x, from.y);
        return;
    }
    const glm::vec3 to = creature.position();
    creature.clearAllActions();
    creature.snapPresentation();
    area.determineObjectRoom(creature);
    client.steerStayRun = 0;
    ++_guestsSettled;
    info(LogChannel::Global, "Co-op: %s's character did not fit at (%.2f, %.2f) after the scene; moved to the free spot (%.2f, %.2f)",
         client.name, from.x, from.y, to.x, to.y);
}

void CoopSession::hostPullAlongSealedGuests(const Creature &leader) {
    auto module = _game.module();
    if (!module || !module->area() || !usesGuestCharacters()) {
        return;
    }
    if (hostGuestsStayOutsideRing()) {
        return; // the duel ring seals the leader in on purpose: nobody is brought along
    }
    auto &area = *module->area();
    area.refreshPathBarriers();
    auto &pathfinder = area.pathfinder();
    int index = 0;
    for (auto &[connection, client] : _clients) {
        auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
        if (!creature || !creature->isRuntimeLive() || creature->isDead()) {
            continue;
        }
        if (glm::distance2(creature->position(), leader.position()) < kMinTravelJump * kMinTravelJump) {
            continue;
        }
        // Planning honours closed locked doors (path barriers): no plan from
        // the guest to the leader is a guest sealed away.
        bool slot = std::any_of(pathfinder.paths.begin(), pathfinder.paths.end(), [](const AStarPath &path) { return !path.active; });
        if (!slot) {
            continue;
        }
        if (auto path = createPath(pathfinder, creature->position(), leader.position())) {
            releasePath(pathfinder, *path);
            continue;
        }
        // The free spot nearest the leader, unless it lies in an exit's mouth.
        glm::vec3 spot = hostSceneSpot(area, *creature, leader, leader.position(), index++, /*anchorFirst=*/true,
                                       client.name + "'s character");
        creature->clearAllActions();
        creature->setPosition(spot);
        creature->setFacing(leader.getFacing());
        creature->snapPresentation();
        area.determineObjectRoom(*creature);
        ++_guestsPulledAlong;
        info("Co-op: " + client.name + "'s character could not reach the leader after the scene; brought along");
    }
}

bool CoopSession::hostGuestsLoading() const {
    return std::any_of(_clients.begin(), _clients.end(), [this](const auto &entry) {
        const auto &client = entry.second;
        return client.welcomed && client.moduleGeneration == _generation && client.loadedGeneration != _generation;
    });
}

bool CoopSession::holdConversation(const std::shared_ptr<Object> &owner, const std::string &resRef,
                                   const GlobalFade::DialogTicket &admission) {
    if (!isHost() || _releasingConversation || !hasHostModule()) {
        return false;
    }
    auto now = std::chrono::steady_clock::now();
    std::chrono::duration<float> sinceLoad = now - _moduleChangedAt;
    if (sinceLoad.count() > kConversationHoldSeconds) {
        return false; // not a module's opening conversation: a slow guest catches up as it can
    }
    // A join request still in line holds it too: the conversation would hold
    // the prompt back until it ends (upstream's speaker now walks up first,
    // #383, so the scene can start after every guest has loaded).
    if (!hostGuestsLoading() && _joinQueue.empty()) {
        // An opening conversation with every player in already: nothing to
        // wait for (statusJson "openingsAllLoaded"; a fast guest's load beats
        // a slow host frame).
        if (!_heldConversation.active) {
            ++_openingsAllLoaded;
        }
        return false;
    }
    if (auto placeable = std::dynamic_pointer_cast<Placeable>(owner);
        placeable && !placeable->getOnUsed().empty() && coopScriptBench(_game, placeable->getOnUsed()) != CoopBench::None) {
        return false; // a workbench's own talk is nobody else's
    }
    bool first = !_heldConversation.active;
    _heldConversation.active = true;
    _heldConversation.hadOwner = owner != nullptr;
    _heldConversation.owner = owner;
    _heldConversation.resRef = resRef;
    _heldConversation.admission = admission;
    if (first) {
        _heldConversation.since = now;
        ++_conversationsHeld;
    }
    info("Co-op: conversation " + resRef + " waits for players still loading " + _game.module()->name());
    return true;
}

bool CoopSession::openingConversationPending() const {
    // Upstream's speaker walks up before it talks (#383): the dialog is under
    // way, not yet active. holdConversation will hold it while a join request
    // waits, so a prompt may show meanwhile.
    if (!isHost() || !_game.isDialogUnderWay() || _game.isConversationActive()) {
        return false;
    }
    std::chrono::duration<float> sinceLoad = std::chrono::steady_clock::now() - _moduleChangedAt;
    return sinceLoad.count() <= kConversationHoldSeconds;
}

void CoopSession::hostKeepOpeningThroughMovie() {
    // The crawl plays for about two minutes after end_m01aa loads. Counted
    // against the window, Trask's opening conversation was not held, and a
    // join request from character creation got no prompt until it ended.
    if (!isHost() || !_game.movie() || !hasHostModule()) {
        return;
    }
    auto now = std::chrono::steady_clock::now();
    std::chrono::duration<float> sinceLoad = now - _moduleChangedAt;
    if (sinceLoad.count() <= kConversationHoldSeconds) {
        _moduleChangedAt = now;
    }
}

void CoopSession::hostSendMovieChange() {
    // R: a movie holds the host's ticks, and the next of back-to-back movies
    // (a module's transition list, a queue) starts from the frame, not a
    // tick. No snapshot told the guests, which held the first movie's last
    // picture until the module changed. A tick with nothing simulated in it
    // carries the change, since snapshots are numbered by tick;
    // hostResendSnapshots, next in pollNetwork, is what sends it.
    if (!isHost() || !_game._movie || !hasHostModule()) {
        return;
    }
    const uint32_t tick = static_cast<uint32_t>(_game.tickCount());
    bool behind = false;
    bool tickSent = false;
    for (const auto &[connection, client] : _clients) {
        if (!client.welcomed || client.moduleGeneration != _generation) {
            continue;
        }
        // A guest welcomed while the movie plays has no state of this visit at
        // all (the welcome cleared its history): it has never heard which
        // movie plays, and the held ticks bring no snapshot to tell it.
        const bool heard = !client.history.empty() && client.history.back().world.movie &&
                           client.history.back().world.movieName == _hostMovieName;
        if (!heard) {
            behind = true;
            tickSent = tickSent || (!client.history.empty() && client.history.back().tick >= tick);
        }
    }
    if (!behind) {
        return;
    }
    if (tickSent) {
        ++_game._tickCount; // once: a held snapshot goes later at this tick
        info("Co-op: the host's movie " + _hostMovieName + " goes to the guests at tick " +
             std::to_string(_game.tickCount()));
    }
}

void CoopSession::hostUpdateHeldConversation() {
    if (!_heldConversation.active) {
        return;
    }
    std::chrono::duration<float> waited = std::chrono::steady_clock::now() - _heldConversation.since;
    // Not while a join prompt is up: the conversation would take it down
    // unanswered, and a joiner it waits for loads only once accepted.
    bool answering = _joinQueue.keepsConversationHeld(waited.count(), kConversationHoldForPromptSeconds) ||
                     (!_joinQueue.empty() && waited.count() < kConversationHoldForPromptSeconds);
    bool timedOut = waited.count() >= kConversationHoldSeconds && !answering;
    if ((hostGuestsLoading() || answering) && !timedOut) {
        if (answering && !_heldConversation.waitedForPrompt) {
            _heldConversation.waitedForPrompt = true;
            info("Co-op: conversation " + _heldConversation.resRef + " waits for the host's answer to the join prompt");
        }
        return;
    }
    auto held = std::move(_heldConversation);
    _heldConversation = HeldConversation();
    auto owner = held.owner.lock();
    if (held.hadOwner && (!owner || !owner->isRuntimeLive())) {
        info("Co-op: the held conversation " + held.resRef + " lost its owner; dropped");
        // Its admission goes with it. Nothing else under way (a conversation
        // running, or another admission pending): the player's clicks open
        // again, as for a start refused below.
        _game.globalFade().finishDialog(held.admission);
        if (!_game.isConversationActive() && !_game.globalFade().dialogPending()) {
            _game.setDialogUnderWay(false);
        }
        return;
    }
    info("Co-op: conversation " + held.resRef + (timedOut ? " starts: a player is still loading after " : " starts: every player has loaded, after ") +
         std::to_string(waited.count()) + " s");
    _releasingConversation = true;
    const bool started = _game.startDialog(owner, held.resRef, held.admission);
    _releasingConversation = false;
    // A start refused for an admission no longer current (one that failed
    // let go of the conversation itself) leaves it under way with no owner
    // when nothing else runs or is pending.
    if (!started && !_game.isConversationActive() && !_game.globalFade().dialogPending()) {
        info("Co-op: the held conversation " + held.resRef + " did not start; the conversation is no longer under way");
        _game.setDialogUnderWay(false);
    }
}

void CoopSession::hostRememberAwaySpot(HostClient &client, const Creature &creature) {
    auto leader = _game.party().getLeader();
    if (!leader || creature.isDead()) {
        client.away = HostClient::AwaySpot();
        return;
    }
    client.away.valid = true;
    client.away.position = creature.position();
    client.away.facing = creature.getFacing();
    client.away.leader = leader->position();
}

bool CoopSession::hostPlaceAtAwaySpot(HostClient &client, Creature &creature, const Creature &leader) {
    auto away = client.away;
    client.away = HostClient::AwaySpot();
    auto module = _game.module();
    if (!away.valid || !module || !module->area()) {
        return false;
    }
    auto &area = *module->area();
    if (glm::distance(glm::vec2(leader.position()), glm::vec2(away.leader)) > kPartyMovedDistance) {
        info("Co-op: the scene moved the party; " + client.name + "'s character comes back beside the leader");
        return false;
    }
    creature.setPosition(away.position);
    if (!area.landObject(creature) ||
        glm::distance(glm::vec2(creature.position()), glm::vec2(away.position)) > kAwaySpotSlack) {
        info("Co-op: " + client.name + "'s spot is no longer walkable; back beside the leader");
        return false;
    }
    // Still a spot it fits on: a save or a scene may bring it back to one it
    // was put on inside furniture, or that someone has taken since.
    const auto free = hostFreeSpotNear(area, creature, creature.position(), leader.position(), kAwaySpotSlack);
    if (!free) {
        info("Co-op: " + client.name + "'s spot is taken or inside furniture; back beside the leader");
        return false;
    }
    glm::vec3 spot = *free;
    if (!reachable(area, spot, leader.position())) {
        info("Co-op: " + client.name + "'s spot is cut off from the leader now; back beside the leader");
        return false;
    }
    creature.setPosition(spot);
    creature.setFacing(away.facing);
    ++_guestsReturned;
    info("Co-op: " + client.name + "'s character comes back where it stood (" + std::to_string(spot.x) + ", " +
         std::to_string(spot.y) + ")");
    return true;
}

void CoopSession::hostSendReputation() {
    uint64_t tick = _game.tickCount();
    bool due = _reputationBytes.empty() || tick >= _reputationCheckTick + kReputationCheckTicks;
    if (due) {
        _reputationCheckTick = tick;
        auto state = _game._services.game.reputes.state();
        ReputationTable table;
        size_t count = std::min(state.values.size(), kMaxFactions);
        table.values.assign(count, std::vector<uint8_t>(count, 50));
        for (size_t source = 0; source < count; ++source) {
            const auto &row = state.values[source];
            for (size_t target = 0; target < count && target < row.size(); ++target) {
                table.values[source][target] = static_cast<uint8_t>(std::clamp(row[target], 0, 100));
            }
        }
        _reputationBytes = encode(table);
    }
    for (auto &[connection, client] : _clients) {
        if (client.welcomed && client.reputationSent != _reputationBytes) {
            client.reputationSent = _reputationBytes;
            send(connection, _reputationBytes);
        }
    }
}

void CoopSession::clientApplyReputation() {
    if (!isClient() || !_hostReputation) {
        return;
    }
    const auto &values = _hostReputation->values;
    auto &reputes = _game._services.game.reputes;
    auto state = reputes.state();
    // Cell against cell. Asked through getReputation, a standing toward the
    // player's faction is read from the other side's row, so the tables never
    // compared equal and this one was built and put in place again every
    // second of the session (596 times in ten minutes, playtest 2026-12-06).
    bool same = state.values.size() >= values.size();
    for (size_t source = 0; source < values.size() && same; ++source) {
        const auto &row = state.values[source];
        if (row.size() < values.size()) {
            same = false;
            break;
        }
        for (size_t target = 0; target < values.size(); ++target) {
            if (row[target] != values[source][target]) {
                same = false;
                break;
            }
        }
    }
    if (same) {
        return;
    }
    size_t count = std::max(values.size(), state.values.size());
    state.values.resize(count);
    for (size_t source = 0; source < count; ++source) {
        state.values[source].resize(count, 50);
        if (source < values.size()) {
            for (size_t target = 0; target < values.size(); ++target) {
                state.values[source][target] = values[source][target];
            }
        }
    }
    while (state.factions.size() < count) {
        state.factions.push_back({});
    }
    while (state.labels.size() < count) {
        state.labels.emplace_back();
    }
    reputes.replace(std::move(state));
    ++_reputationTablesApplied;
}

} // namespace game

} // namespace reone
