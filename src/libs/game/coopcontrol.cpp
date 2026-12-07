/* Copyright (c) 2026 The reone project contributors */

// Guest control (playtest 2026-10-22, eval/spec/coop_playtest_1022.md rows
// 1, 2/3, 12, 13): a guest's movement keys steer its creature directly on
// the host, the guest sees its own creature from the newest state the host
// sent (with a short, presentation-only prediction while the keys are held),
// and input with nothing to drive says so instead of vanishing.

#include "reone/system/portablemath.h"
#include "reone/game/coopcontrol_policy.h"
#include "reone/game/coopownmotion.h"
#include "reone/game/coopsession.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include <boost/format.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include "reone/game/action.h"
#include "reone/game/coopreplication.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/player.h"
#include "reone/system/logutil.h"

using namespace reone::net;

namespace reone {

namespace game {

namespace {

/** The look-ahead covers the round trip and the drawn delay, never further than this. */
constexpr float kMaxPredictionLead = 0.2f;
constexpr float kNoControlNoticeEvery = 5.0f;

glm::vec2 steerDirection(float facing) {
    return glm::vec2(-portable::sinf(facing), portable::cosf(facing));
}

} // namespace

const char *coopNoControlNotice(uint32_t controlled, bool hasActor) {
    if (hasActor) {
        return nullptr;
    }
    return controlled ? "Your character is on its way" : "You have no character to control yet";
}

// Host

void CoopSession::hostHandleSteer(HostClient &client, const Steer &steer) {
    ++client.steersReceived;
    if (steer.generation != _generation) {
        ++client.steersDropped;
        ++client.steersStale;
        return;
    }
    uint64_t tick = _game.tickCount();
    if (client.steerSeen && steer.seq <= client.steer.seq) {
        // Updates travel unreliably: an older one arriving late is spent.
        ++client.steersDropped;
        ++client.steersStale;
        return;
    }
    // Over the rate is counted, never dropped. A link that stalls delivers
    // seconds of updates at once: dropping those past the rate dropped the
    // newest direction, and with the window filled by that one tick every
    // keepalive of the next second went too, so the creature stopped on the
    // timeout with the keys still held (playtest 2026-12-06: 19 dropped after
    // a stall). Taking an update costs no more than dropping it, and the
    // newest seq wins either way.
    if (steer.moving && !client.steerLimiter.allow(tick, _game.tickRate(), kMaxSteersPerSecond)) {
        ++client.steersRateLimited;
    }
    uint32_t controlled = hostControlledId(client);
    bool mine = controlled != 0 && steer.actor == controlled;
    if (!mine && controlled != 0 && controlled == client.standIn &&
        std::find(client.pastStandIns.begin(), client.pastStandIns.end(), steer.actor) != client.pastStandIns.end()) {
        // Still naming the stand-in a conversation took away: the same
        // player's stand-in, back under a new id.
        mine = true;
    }
    if (!mine || steer.actor != controlled) {
        // Tell the client again which creature is its own (at most twice a second).
        if (tick >= client.slotResendTick + static_cast<uint64_t>(_game.tickRate() / 2) || client.slotResendTick == 0) {
            client.slotResendTick = tick;
            hostSendSlot(client, true);
        }
    }
    if (!mine) {
        ++client.steersDropped;
        ++client.steersForeign;
        client.steer.seq = steer.seq;
        client.steer.moving = false;
        client.steerSeen = true;
        return;
    }
    client.steer = steer;
    client.steer.actor = controlled;
    client.steerSeen = true;
    if (steer.moving) {
        client.steerTick = tick;
    }
}

/** Steered ticks in a row without a step before the character is moved to a free spot. */
static constexpr int kSteerStuckTicks = 15;
/** The furthest a stuck character is moved to free it; with no free spot that near it goes beside the leader. */
static constexpr float kSteerUnstickReach = 3.0f;
/**
 * A wall this much inside a character's personal space does not make it
 * stuck: one pushed against a crate stands a personal space from it.
 */
static constexpr float kSteerWedgedTolerance = 0.1f;

void CoopSession::hostApplySteering() {
    auto module = _game.module();
    if (!module || !module->area()) {
        return;
    }
    auto &area = *module->area();
    uint64_t tick = _game.tickCount();
    float dt = _game.tickSeconds();
    auto timeout = static_cast<uint64_t>(std::ceil(kSteerTimeoutSeconds * static_cast<float>(_game.tickRate())));
    for (auto &[connection, client] : _clients) {
        if (!client.welcomed || !client.steerSeen) {
            continue;
        }
        uint32_t controlled = hostControlledId(client);
        if (client.steer.moving && tick > client.steerTick + timeout) {
            // The updates stopped coming (a lost link, a frozen client): stop.
            client.steer.moving = false;
        }
        bool moved = false;
        if (client.steer.moving && controlled && client.steer.actor == controlled && !_game.isPaused()) {
            // The same checks a command gets: the player's own live creature,
            // in the area, with no conversation, cutscene or load running.
            Command probe;
            probe.type = CommandType::Cancel;
            probe.actor = controlled;
            CoopCommandTargets targets;
            bool own = controlled != 0 && (controlled == client.standIn || controlled == client.guestId);
            auto reason = validateCoopCommand(_game, probe, controlled, targets, own || ordinaryHub(),
                                              guestsOwnInventories());
            if (reason == CommandReject::None && hostGuestHeldForScene(client, controlled)) {
                reason = CommandReject::Busy; // Paired Mode: held still for the host's scene (#172)
            }
            coopcontrol::FrontAction front;
            if (targets.actor) {
                front.present = !targets.actor->actions().empty();
                front.userAction = front.present && targets.actor->actions().front()->isUserAction();
                front.movementRestricted = targets.actor->isMovementRestricted();
                front.knockedDown = targets.actor->isKnockedDown();
                front.heldPose = !targets.actor->getHeldPoseAnimation().empty();
            }
            if (reason == CommandReject::None && targets.actor && coopcontrol::steeringOverridesAction(front)) {
                // An attack the player did not order (the round's automatic
                // continuation, an idle engage) holds the creature mid-swing:
                // the player's keys win, as they would on its own machine.
                targets.actor->clearAllActions();
                targets.actor->setMovementRestricted(false);
                ++client.steerRefused["cancelled_auto_action"];
            }
            if (reason == CommandReject::None && targets.actor && !targets.actor->isMovementRestricted()) {
                // What the host's own keys do (Player::update): the creature's
                // own walk or run speed, so a client cannot ask for more.
                auto &actor = targets.actor;
                actor->noteDirectControl();
                actor->clearAllActions();
                actor->clearPath();
                // Driven as the host's keys drive its leader (driveLeader):
                // pushed past companions, slid along walls and the edges of
                // ground it cannot walk on, never stepped onto it.
                const bool run = client.steer.run && !actor->isRunLimited();
                if ((actor->effectAIStateMask() & Creature::kAIStateMove) != 0) {
                    const glm::vec2 dir {glm::normalize(steerDirection(client.steer.facing))};
                    actor->setFacing(-portable::atan2f(dir.x, dir.y));
                    switch (driveLeader(_game, area, actor, dir, (run ? actor->runSpeed() : actor->walkSpeed()) * dt)) {
                    case DriveStep::Turned:
                        ++client.steerTurned;
                        break;
                    case DriveStep::Stayed:
                        ++client.steerStayed;
                        if (++client.steerStayRun >= kSteerStuckTicks) {
                            // C: a character put down overlapping someone (a
                            // rejoin beside the host's leader) took no step
                            // until the other walked off, and one inside a
                            // placeable's or door's footprint (the cot in the
                            // Taris apartment) took none at all. It moves to
                            // the nearest spot clear of everyone and of
                            // furniture that joins the leader; with none
                            // near, beside the leader.
                            client.steerStayRun = 0;
                            const glm::vec3 from = actor->position();
                            if (!area.isFreeCreatureSpot(*actor, from, kSteerWedgedTolerance)) {
                                const auto leader = _game.party().getLeader();
                                const bool led = leader && leader != actor;
                                bool freed = hostMoveToFreeSpot(*actor, led ? leader->position() : from, kSteerUnstickReach);
                                if (!freed && led) {
                                    const float facing = actor->getFacing();
                                    freed = hostPlaceBesideLeader(*actor, *leader, 0, client.name + "'s character");
                                    if (!freed) {
                                        actor->setPosition(from); // nothing moves when no spot is found
                                        actor->setFacing(facing);
                                    }
                                }
                                if (freed && actor->position() != from) {
                                    const glm::vec3 free = actor->position();
                                    area.determineObjectRoom(*actor);
                                    ++client.steerUnstuck;
                                    info(LogChannel::Global, "Co-op: %s's character could not step from (%.2f, %.2f); moved to the free spot (%.2f, %.2f)",
                                         client.name, from.x, from.y, free.x, free.y);
                                }
                            }
                        }
                        break;
                    default:
                        client.steerStayRun = 0;
                        break;
                    }
                }
                actor->setMovementType(run ? Creature::MovementType::Run : Creature::MovementType::Walk);
                moved = true;
                ++client.steerTicks;
            } else if (reason != CommandReject::None) {
                ++client.steerRefused[commandRejectName(reason)];
                client.steer.moving = false;
            } else if (targets.actor) {
                auto &a = *targets.actor;
                a.noteDirectControl(); // held mid-swing: still the player's, not idle
                const char *why = a.isKnockedDown()                     ? "knocked_down"
                                  : !a.getHeldPoseAnimation().empty()   ? "held_pose"
                                  : !a.actions().empty()                ? "action_in_progress"
                                                                        : "restricted_or_stunned";
                std::string reasonText(why);
                if (!a.actions().empty()) {
                    reasonText += ":" + std::string(actionTypeName(a.actions().front()->type()));
                }
                if (client.steerRefused[reasonText] == 0) {
                    auto target = a.getAttackTarget();
                    info("Co-op: " + client.name + "'s steering waits on " + reasonText + (!a.actions().empty() && a.actions().front()->isUserAction() ? " (a player order)" : " (not a player order)") +
                         (target ? " at " + target->tag() : std::string()));
                }
                ++client.steerRefused[reasonText];
            }
        } else if (client.steer.moving) {
            ++client.steerRefused[!controlled ? "no_creature" : (_game.isPaused() ? "paused" : "stale_actor")];
        }
        if (!moved && client.steerApplied && controlled) {
            if (auto creature = _game.getObjectById<Creature>(controlled); creature && creature->actions().empty()) {
                creature->setMovementType(Creature::MovementType::None);
            }
        }
        client.steerApplied = moved;
    }
}

// Client

void CoopSession::clientSendSteer(bool moving, float facing, bool run, bool reliable) {
    if (!isClient() || _clientState != ClientState::Joined || !_hostConnection || !_transport) {
        return;
    }
    Steer steer;
    steer.seq = ++_steerSeq;
    steer.generation = _module.generation;
    steer.actor = controlledHostId();
    steer.moving = moving;
    steer.facing = std::remainder(facing, 2.0f * glm::pi<float>());
    steer.run = run;
    // Starts and stops go reliably; the updates in between are superseded
    // by the next one anyway (the host keeps the newest seq).
    _transport->send(_hostConnection, encode(steer), reliable ? SendMode::Reliable : SendMode::Unreliable);
    _steerFacing = facing;
    _steerRun = run;
    _steerTimer = 0.0f;
    ++_steerCommands;
}

void CoopSession::requestCompanionSwitch() {
    if (isClient() && pairedMode() && controlledHostId()) {
        submitRequest(CommandType::PickSlot, 0, 0);
    }
}

void CoopSession::clientResolveControlled() {
    // The stand-in is this player's whatever id the host gave it this time
    // (a conversation takes it away; it comes back as a new object). Its
    // tag is the stable name: coop_standin_<client id>. A guest's own
    // character (Free and Paired Mode) is coop_guest_<client id>.
    if ((_slot.status != SlotStatus::StandIn && _slot.status != SlotStatus::Guest) || !_welcome.clientId) {
        return;
    }
    if (_slot.creatureId) {
        if (auto local = std::dynamic_pointer_cast<Creature>(localObjectForHost(_slot.creatureId))) {
            // The HUD, camera and keys follow the local party's leader. A
            // presentation party that lost it (a scene's retired objects) left
            // the guest with only the minimap and with keys that moved no one
            // until the host's party changed; it is made again here.
            if (_moduleLoaded && _game.party().getLeader() != local && controlledHostId() == _slot.creatureId) {
                clientMirrorParty();
                if (_game.party().getLeader() == local) {
                    info("Co-op: this player's character was not the local leader; the party is mirrored again");
                }
            }
            return;
        }
    }
    std::string tag = (_slot.status == SlotStatus::StandIn ? "coop_standin_" : "coop_guest_") + std::to_string(_welcome.clientId);
    uint32_t found = 0;
    for (const auto &[id, replica] : _replicas) {
        if (replica.localId && replica.state.tag == tag && id > found && _game.getObjectById(replica.localId)) {
            found = id; // the newest one, should an old one still be on its way out
        }
    }
    // Only a newer one: the host numbers its objects upwards, and the slot
    // names the newest character it gave this player. An older replica with
    // the tag is one the host has dropped (a save rebuilds the guest's
    // character within a frame), whose removal is still in the jitter buffer
    // while the slot naming its successor came straight through. Taking it
    // back left the guest with two bodies (playtest 2026-12-06).
    if (found && found != _slot.creatureId && (!_slot.creatureId || found > _slot.creatureId)) {
        info(std::string("Co-op: the ") + (_slot.status == SlotStatus::StandIn ? "stand-in" : "guest character") + " is host id " +
             std::to_string(found) + " now (the slot said " + std::to_string(_slot.creatureId) + ")");
        _slot.creatureId = found;
        _lastSlotCreature = found;
        clientMirrorParty();
    }
}

void CoopSession::clientSteer(float dt) {
    // The movement keys (WASD, or the mouse-look walk) steer the player's
    // creature on the host directly, as the host's own keys steer its PC:
    // a direction and walk/run, then a stop. The client never moves the
    // creature in the world itself; it only draws a short prediction.
    _noControlNoticeTimer = std::max(0.0f, _noControlNoticeTimer - dt);
    auto module = _game.module();
    clientResolveControlled();
    uint32_t controlled = controlledHostId();
    auto actor = controlled ? localObjectForHost(controlled) : nullptr;
    float facing = 0.0f;
    bool walk = false;
    bool inGame = module && _moduleLoaded && _game.currentScreen() == Game::Screen::InGame && !_world.paused &&
                  _clientState == ClientState::Joined;
    bool keys = inGame && module->hasPlayer() && module->player().requestedMove(facing, walk);
    if (keys && !actor) {
        // Nothing to drive: say so rather than drop the input silently.
        ++_inputDropped;
        _inputDroppedWhy = controlled ? "not_arrived" : (_slot.status == SlotStatus::Waiting ? "waiting" : "no_slot");
        if (_noControlNoticeTimer <= 0.0f) {
            _noControlNoticeTimer = kNoControlNoticeEvery;
            showNotice(NoticeKind::Info, coopNoControlNotice(controlled, false));
        }
    }
    bool moving = keys && actor;
    // Per frame (Game::update), not per tick: a key going down or up, or a
    // turn, goes out in the frame it happens (at most one Steer a frame,
    // changes at most kSteerMinInterval apart), with a keepalive between.
    _steerTimer += dt;
    _steerHeld = moving ? _steerHeld + dt : 0.0f;
    SteerSendInput input;
    input.steering = _steering;
    input.keys = moving;
    input.facing = facing;
    input.run = !walk;
    input.sentFacing = _steerFacing;
    input.sentRun = _steerRun;
    input.sinceSent = _steerTimer;
    switch (coopSteerSendDue(input)) {
    case SteerSend::Stop:
        _steering = false;
        clientSendSteer(false, _steerFacing, _steerRun, true);
        break;
    case SteerSend::Start:
        _steering = true;
        clientSendSteer(true, facing, !walk, true);
        break;
    case SteerSend::Change:
    case SteerSend::Keepalive:
        clientSendSteer(true, facing, !walk, false);
        break;
    case SteerSend::None:
        break;
    }
}

void CoopSession::clientSteerFrame(float frameSeconds) {
    if (isClient()) {
        clientSteer(frameSeconds);
    }
}

void CoopSession::clientApplyOwnState() {
    uint32_t id = controlledHostId();
    if (id != _ownId) {
        _ownId = id;
        _ownTick = 0;
        _ownSpeed = 0.0f;
        _ownSpeedTick = 0;
        _ownMotion.reset();
        _ownMotionFed = 0;
        _ownMotionOn = false;
    }
    if (!id || !_moduleLoaded || !_applied || _recon.empty()) {
        return;
    }
    // Every state of it received since the last tick, for the drawn motion
    // (CoopOwnMotion plays them evenly; the newest alone came 0x or 2x a tick).
    for (auto it = _recon.upper_bound(_ownMotionFed); it != _recon.end(); ++it) {
        _ownMotionFed = it->first;
        if (!it->second) {
            continue;
        }
        auto state = it->second->entities.find(id);
        if (state != it->second->entities.end()) {
            const auto &p = state->second.position;
            _ownMotion.addState(it->first, glm::vec3(p.x, p.y, p.z), state->second.facing);
        }
    }
    // The newest state received, ahead of the jitter buffer: the creature
    // itself (what the world and the host's answers see) stands where the
    // host last put it. How it is drawn is CoopOwnMotion's, in present().
    const auto &newest = _recon.rbegin()->second;
    uint32_t shown = std::max(_ownTick, _appliedTick);
    if (!newest || newest->tick <= shown) {
        return;
    }
    auto state = newest->entities.find(id);
    auto replica = _replicas.find(id);
    if (state == newest->entities.end() || replica == _replicas.end() || !replica->second.localId) {
        return;
    }
    uint16_t fields = exactDiffEntity(replica->second.state, state->second) & (kFieldPosition | kFieldFacing | kFieldAnim);
    if (fields) {
        EntityRecord record;
        record.fields = fields;
        record.state = state->second;
        record.state.id = id;
        clientApplyEntity(record);
    }
    _ownTick = newest->tick;
    ++_ownEarly;
}

void CoopSession::clientUpdatePrediction(float dt) {
    uint32_t id = controlledHostId();
    auto replica = id ? _replicas.find(id) : _replicas.end();
    auto creature = replica != _replicas.end() && replica->second.localId
                        ? _game.getObjectById<Creature>(replica->second.localId)
                        : nullptr;
    // How fast the host actually moves it, from the states shown.
    uint32_t shownTick = std::max(_ownTick, _appliedTick);
    if (creature && shownTick > _ownSpeedTick) {
        const auto &p = replica->second.state.position;
        if (_ownSpeedTick) {
            float seconds = static_cast<float>(shownTick - _ownSpeedTick) * _game.tickSeconds();
            float v = seconds > 0.0f ? glm::length(glm::vec2(p.x - _ownSpeedFrom.x, p.y - _ownSpeedFrom.y)) / seconds : 0.0f;
            _ownSpeed += (v - _ownSpeed) * 0.5f;
        }
        _ownSpeedFrom = p;
        _ownSpeedTick = shownTick;
    }
    glm::vec2 target(0.0f);
    bool steering = creature && _steering;
    if (steering) {
        float speed = _steerRun ? creature->runSpeed() : creature->walkSpeed();
        int ping = _transport && _hostConnection ? _transport->pingMs(_hostConnection) : -1;
        // The round trip, and the ticks the drawn states run behind the newest.
        float lead = std::clamp((ping > 0 ? ping / 1000.0f : 0.0f) + _ownMotion.delayTicks() * _game.tickSeconds(), 0.0f,
                                kMaxPredictionLead);
        // Blocked on the host (a wall, a door): nothing to run ahead of.
        bool blocked = _steerHeld > lead + 0.2f && _ownSpeed < 0.3f * speed;
        if (!blocked) {
            target = steerDirection(_steerFacing) * speed * lead;
        }
    }
    // Keyboard steering draws from CoopOwnMotion; click-to-move and standing
    // still draw from the newest state as before. It hands back only once
    // the two agree, and takes over from the newest state, so neither
    // switch shows.
    bool engage = creature && steering && !_ownMotionOn;
    if (engage && !_ownMotion.settled()) {
        _ownMotion.restart();
    }
    _ownMotion.tick(dt, steering, target);
    if (!creature || !_ownMotion.valid()) {
        _ownMotionOn = false;
    } else if (engage) {
        _ownMotionOn = true;
    } else if (_ownMotionOn && !steering && _ownMotion.settled()) {
        _ownMotionOn = false;
    }
    clientNoteOwnMotion();
}

void CoopSession::clientNoteOwnMotion() {
    // Diagnostics: a summary a second, read by the status line (ownMotion).
    auto &stats = _ownStats;
    ++stats.ticks;
    auto replica = _ownId ? _replicas.find(_ownId) : _replicas.end();
    if (_steering) {
        ++stats.steerTicks;
        uint32_t states = _ownMotion.statesThisTick();
        if (states == 0) {
            ++stats.noState;
        } else if (states >= 2) {
            ++stats.multiState;
        }
        if (replica != _replicas.end() && _ownRawLastValid) {
            // What was drawn before: the newest state, a step per tick.
            const auto &p = replica->second.state.position;
            float step = glm::length(glm::vec2(p.x - _ownRawLast.x, p.y - _ownRawLast.y));
            stats.rawMin = stats.rawTicks ? std::min(stats.rawMin, step) : step;
            stats.rawMax = stats.rawTicks ? std::max(stats.rawMax, step) : step;
            stats.rawSum += step;
            ++stats.rawTicks;
        }
        float lead = glm::length(_ownMotion.lead());
        stats.leadMax = std::max(stats.leadMax, lead);
        stats.leadSum += lead;
        ++stats.leadTicks;
    }
    stats.pullBackMax = std::max(stats.pullBackMax, _ownMotion.pullBack());
    if (replica != _replicas.end()) {
        _ownRawLast = replica->second.state.position;
        _ownRawLastValid = true;
    } else {
        _ownRawLastValid = false;
    }
    if (stats.ticks >= static_cast<uint32_t>(std::max(1, _game.tickRate()))) {
        stats.starved = _ownMotion.starvedTicks();
        stats.snaps = _ownMotion.snaps();
        stats.delay = _ownMotion.delayTicks();
        _ownStatsLast = stats;
        _ownStatsValid = true;
        stats = OwnMotionStats();
    }
}

} // namespace game

} // namespace reone
