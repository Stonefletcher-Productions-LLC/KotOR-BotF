/* Copyright (c) 2026 The reone project contributors */

// Guest control (playtest 2026-10-22, eval/spec/coop_playtest_1022.md rows
// 1, 2/3, 12, 13): a guest's movement keys steer its creature directly on
// the host, and input with nothing to drive says so instead of vanishing.
// Protocol 28: the guest moves its own creature at once with the host's own
// movement code, and the host's states put it right (cooppredict.h).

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

constexpr float kNoControlNoticeEvery = 5.0f;
/** After the host refuses the keys it says "held" this long, so a guest between two refusals does not predict. */
constexpr float kSteerHeldSeconds = 0.25f;

cooppredict::Input steerInput(const Steer &steer) {
    cooppredict::Input input;
    input.seq = steer.seq;
    input.tick = steer.tick;
    input.moving = steer.moving;
    input.facing = steer.facing;
    input.run = steer.run;
    input.reliableSeq = steer.reliableSeq;
    return input;
}

float finiteSpeed(float speed) {
    return std::isfinite(speed) ? std::clamp(speed, 0.0f, 1000.0f) : 0.0f;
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
    // In seq order, and never ahead of the start or stop sent before it
    // (cooppredict::SteerOrder).
    switch (client.steerOrder.take(steer.seq, steer.reliableSeq)) {
    case cooppredict::SteerOrder::Take::Yes:
        break;
    case cooppredict::SteerOrder::Take::Stale:
        // An older one arriving late is spent.
        ++client.steersDropped;
        ++client.steersStale;
        return;
    case cooppredict::SteerOrder::Take::Early:
        // Overtook a start or stop in retransmit: as lost, until that is in.
        ++client.steersDropped;
        ++client.steersEarly;
        return;
    }
    if (steer.generation != _generation) {
        ++client.steersDropped;
        ++client.steersStale;
        return;
    }
    uint64_t tick = _game.tickCount();
    if (client.steerSeen && steer.seq <= client.steer.seq) {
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
        client.steerTimeline.stop();
        return;
    }
    client.steer = steer;
    client.steer.actor = controlled;
    client.steerSeen = true;
    if (steer.moving) {
        client.steerTick = tick;
    }
    auto input = steerInput(steer);
    if (input.tick == 0) {
        // No input tick (a tool, a test): from the next step.
        input.tick = client.steerTimeline.active() ? client.steerTimeline.cursor() : 0;
    }
    client.steerTimeline.receive(input, hostSteerNow());
}

uint64_t CoopSession::hostSteerNow() const {
    // The host's ticks, with the ones a frame hitch dropped: the time the
    // guest's input ticks are measured against (HostSteerTimeline::budget).
    return _game.tickCount() + _game._simClock.droppedSteps();
}

net::OwnSteerAck CoopSession::hostOwnSteerAck(const HostClient &client) const {
    net::OwnSteerAck own;
    own.seq = client.steerTimeline.ackSeq();
    own.tick = client.steerTimeline.ackTick();
    cooppredict::AckState state = cooppredict::AckState::Idle;
    if (client.steerSteppedLastTick) {
        state = cooppredict::AckState::Steering;
    } else if (_game.tickCount() < client.steerHeldUntil) {
        state = cooppredict::AckState::Held;
    }
    own.state = static_cast<uint8_t>(state);
    if (uint32_t controlled = hostControlledId(client)) {
        if (auto creature = _game.getObjectById<Creature>(controlled)) {
            // The speeds a steering step goes at (hostApplySteering), so the
            // guest's prediction covers what the host does.
            own.walkSpeed = finiteSpeed(creature->walkSpeed());
            own.runSpeed = creature->isRunLimited() ? own.walkSpeed : finiteSpeed(creature->runSpeed());
        }
    }
    return own;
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
    const uint64_t now = hostSteerNow();
    for (auto &[connection, client] : _clients) {
        if (!client.welcomed || !client.steerSeen) {
            continue;
        }
        uint32_t controlled = hostControlledId(client);
        if (client.steer.moving && tick > client.steerTick + timeout) {
            // The updates stopped coming (a lost link, a frozen client): stop.
            // If they come again, the ticks between go under the keys held.
            client.steer.moving = false;
            client.steerTimeline.timeout();
        }
        const auto heldUntil = tick + static_cast<uint64_t>(std::ceil(kSteerHeldSeconds * static_cast<float>(_game.tickRate())));
        bool moved = false;
        bool stepped = false;
        if (client.steerTimeline.busy() && controlled && client.steer.actor == controlled && !_game.isPaused()) {
            // The same checks a command gets: the player's own live creature,
            // in the area, with no conversation, cutscene or load running.
            Command probe;
            probe.type = CommandType::Cancel;
            probe.actor = controlled;
            CoopCommandTargets targets;
            bool own = controlled != 0 && controlled == client.guestId;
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
                const bool canMove = (actor->effectAIStateMask() & Creature::kAIStateMove) != 0;
                // Driven as the host's keys drive its leader (driveLeader):
                // past friends (canPassThrough), slid along walls and the
                // edges of ground it cannot walk on, never stepped onto it.
                // Unlike the leader in TSL it pushes no one aside
                // (canPushAside is the leader's), and nor does the client's
                // prediction. The steps go in the client's input-tick order
                // (cooppredict.h); the client steps its own creature the
                // same way, ahead of us.
                cooppredict::FunctionBody body(
                    [&]() { return cooppredict::Pose {actor->position(), actor->getFacing()}; },
                    [&](const cooppredict::Pose &pose) {
                        actor->setPosition(pose.position);
                        actor->setFacing(pose.facing);
                        area.determineObjectRoom(*actor);
                    },
                    [&](const cooppredict::Input &input) {
                        const bool run = input.run && !actor->isRunLimited();
                        const glm::vec3 origin = actor->position();
                        switch (steerCreature(_game, area, actor, input.facing, (run ? actor->runSpeed() : actor->walkSpeed()) * dt)) {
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
                        // Into or out of a trigger, an encounter or an area
                        // of effect: never taken back (its OnEnter ran).
                        return area.stepCrossesOccupancy(origin, actor->position());
                    });
                // A rewind re-checks the steps it would take back against the
                // area as it is now (an area of effect or a mine created since).
                body.setCrosses([&](const cooppredict::Pose &from, const cooppredict::Pose &to) {
                    return area.stepCrossesOccupancy(from.position, to.position);
                });
                // The host may have made this creature its party leader (story
                // mode: a dialogue's character switch, a leader's death, the
                // party screen): its steps wrote the leader's trail, and are
                // never taken back.
                body.setRewindable(_game.party().getLeader() != actor);
                auto result = client.steerTimeline.tick(body, canMove, now);
                if (result.refused) {
                    ++client.steerRewindsRefused;
                }
                if (result.kept) {
                    ++client.steerRewindsKept;
                }
                client.steerRewound += static_cast<uint64_t>(result.rewound);
                client.steerSkipped += static_cast<uint64_t>(result.skipped);
                if (result.steps > 1 + result.rewound) {
                    ++client.steerCatchUps;
                }
                if (!canMove || result.held) {
                    client.steerHeldUntil = heldUntil; // paralysed: the host owns it
                }
                stepped = result.steps > 0;
                moved = client.steerTimeline.active();
                if (moved) {
                    const bool run = client.steerTimeline.current().run && !actor->isRunLimited();
                    actor->setMovementType(run ? Creature::MovementType::Run : Creature::MovementType::Walk);
                }
                if (result.steps > 0 || result.held) {
                    ++client.steerTicks; // a tick it went under steering (held still when paralysed)
                }
            } else if (reason != CommandReject::None) {
                ++client.steerRefused[commandRejectName(reason)];
                client.steer.moving = false;
                client.steerTimeline.stop();
                client.steerHeldUntil = heldUntil;
            } else if (targets.actor) {
                auto &a = *targets.actor;
                // Held mid-swing, knocked down or restricted: the inputs are
                // spent without a step, and the guest hears "held".
                cooppredict::FunctionBody still([&]() { return cooppredict::Pose {a.position(), a.getFacing()}; },
                                                [](const cooppredict::Pose &) {}, [](const cooppredict::Input &) { return false; });
                client.steerTimeline.tick(still, false, now);
                client.steerHeldUntil = heldUntil;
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
        } else if (client.steerTimeline.busy()) {
            ++client.steerRefused[!controlled ? "no_creature" : (_game.isPaused() ? "paused" : "stale_actor")];
            if (_game.isPaused()) {
                // The inputs are spent as their ticks go by, without a step:
                // after the pause the creature does not walk off the keys
                // held during it.
                client.steerHeldUntil = heldUntil;
                cooppredict::FunctionBody still([]() { return cooppredict::Pose(); }, [](const cooppredict::Pose &) {},
                                                [](const cooppredict::Input &) { return false; });
                client.steerTimeline.tick(still, false, now);
            } else {
                client.steerTimeline.stop();
            }
        }
        if (!moved && client.steerApplied && controlled) {
            if (auto creature = _game.getObjectById<Creature>(controlled); creature && creature->actions().empty()) {
                creature->setMovementType(Creature::MovementType::None);
            }
        }
        client.steerApplied = moved;
        client.steerSteppedLastTick = stepped;
    }
}

// Client

bool CoopSession::clientSendSteer(bool moving, float facing, bool run, bool reliable, bool startOrStop) {
    if (!isClient() || _clientState != ClientState::Joined || !_hostConnection || !_transport) {
        return false;
    }
    Steer steer;
    steer.seq = ++_steerSeq;
    steer.generation = _module.generation;
    steer.actor = controlledHostId();
    steer.moving = moving;
    steer.facing = std::remainder(facing, 2.0f * glm::pi<float>());
    steer.run = run;
    // Each steer names the newest start or stop sent (reliably): the host
    // takes it only once that one is in (cooppredict::SteerOrder), so a
    // keepalive that overtook a stop and a start never steps ticks this side
    // stood still. Not a change: a keepalive carries all the keys, so one
    // that overtook a change still says where they are now (and the change,
    // arriving after it, is spent).
    const uint32_t namedBefore = _steerReliableSeq;
    if (reliable && startOrStop) {
        _steerReliableSeq = steer.seq;
    }
    steer.reliableSeq = _steerReliableSeq;
    // The input tick it applies from, here and on the host (GuestInputs).
    auto input = steerInput(steer);
    _guestInputs.schedule(input, _inputTick);
    steer.tick = input.tick;
    // Starts, changes and stops go reliably; a keepalive is superseded by
    // the next one anyway.
    if (!_transport->send(_hostConnection, encode(steer), reliable ? SendMode::Reliable : SendMode::Unreliable) && reliable &&
        startOrStop) {
        // Never sent (the send buffer full): the steers after it must not
        // name it, or the host would hold them back until the next start or
        // stop. The keepalives that follow carry the keys.
        _steerReliableSeq = namedBefore;
    }
    _steerFacing = steer.facing; // as sent: the prediction steps with what the host steps with
    _steerRun = run;
    _steerTimer = 0.0f;
    ++_steerCommands;
    return true;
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
    // a direction and walk/run, then a stop. Protocol 28: this side steps its
    // own creature the same way (GuestPredictor), and the host's states put
    // it right.
    _noControlNoticeTimer = std::max(0.0f, _noControlNoticeTimer - dt);
    auto module = _game.module();
    clientResolveControlled();
    uint32_t controlled = controlledHostId();
    auto actor = controlled ? localObjectForHost(controlled) : nullptr;
    float facing = 0.0f;
    bool walk = false;
    // Not while the host plays a movie: its ticks stand still meanwhile, and
    // keys held through it would pile up a run the host never steps (it
    // skips them, HostSteerTimeline). A stop goes when it starts.
    bool keys = clientSteerInGame() && !_world.movie && module->hasPlayer() && module->player().requestedMove(facing, walk);
    if (keys && !std::isfinite(facing)) {
        // A camera with no facing yet: the host's decode refuses a steer
        // that says so, and a start it never got would hold back the
        // keepalives after it. The facing last sent.
        facing = _steerFacing;
    }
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
    bool changed = false;
    switch (coopSteerSendDue(input)) {
    case SteerSend::Stop:
        _steering = false;
        changed = clientSendSteer(false, _steerFacing, _steerRun, true, true);
        break;
    case SteerSend::Start:
        _steering = true;
        changed = clientSendSteer(true, facing, !walk, true, true);
        break;
    case SteerSend::Change:
        // Reliably: a turn or a walk/run lost (and the keepalives after it)
        // put the host's creature metres from the guest's.
        changed = clientSendSteer(true, facing, !walk, true);
        break;
    case SteerSend::Keepalive:
        // (A keepalive carries the small turns below kSteerFacingStep.)
        changed = clientSendSteer(true, facing, !walk, false);
        break;
    case SteerSend::None:
        break;
    }
    if (changed) {
        // Shown in this frame: the step in progress, under the new input.
        clientPredictLookAhead(true, _game.tickAlpha());
    }
}

void CoopSession::clientSteerFrame(float frameSeconds) {
    if (isClient()) {
        clientSteer(frameSeconds);
    }
}

std::shared_ptr<Creature> CoopSession::clientSteeredCreature() {
    uint32_t controlled = controlledHostId();
    return controlled ? std::dynamic_pointer_cast<Creature>(localObjectForHost(controlled)) : nullptr;
}

bool CoopSession::clientSteerInGame() const {
    auto module = _game.module();
    return module && _moduleLoaded && _game.currentScreen() == Game::Screen::InGame && !_world.paused &&
           _clientState == ClientState::Joined;
}

const char *CoopSession::clientPredictBlocker() const {
    // The host owns the movement in a scene, a conversation, a movie, a
    // pause or a menu: shown where the host has it.
    if (!clientSteerInGame() || _world.movie) {
        return "not_in_game";
    }
    if (_welcome.tickRate != _game.tickRate()) {
        return "tick_rate"; // the input ticks would not line up with the host's
    }
    if (!_applied) {
        return "no_state";
    }
    if (_stallHold.holding()) {
        // No host state for over two seconds (a stalled link), or the host
        // still catching up after one (cooppredict::StallHold).
        return "stalled";
    }
    return nullptr;
}

void CoopSession::clientPredictTick(float dt) {
    if (!isClient()) {
        return;
    }
    // One input tick a client tick: the input in force now (sent between
    // the last tick and this one, or before) is this tick's step, here and
    // on the host. The input ticks keep to the clock: the ticks a frame
    // hitch dropped are steps on the host too, so they are counted and
    // stepped here; while a movie plays (clientTick then runs each frame)
    // they go by at the tick rate.
    uint64_t ticks = 1;
    if (_game._movie) {
        const float step = _game.tickSeconds();
        _predictMovieSeconds += dt;
        ticks = step > 0.0f ? static_cast<uint64_t>(_predictMovieSeconds / step) : 0;
        _predictMovieSeconds -= static_cast<float>(ticks) * step;
        dt = step;
    } else {
        _predictMovieSeconds = 0.0f;
        const uint64_t dropped = _game._simClock.droppedSteps();
        if (_predictDroppedKnown && dropped > _predictDropped) {
            ticks += dropped - _predictDropped;
        }
        _predictDropped = dropped;
        _predictDroppedKnown = true;
    }
    // A stalled link, and the host's catch-up after it, hold the prediction:
    // counted in input ticks (not frames), and only a stall while this side
    // steers. The host's movie, a pause, a menu or the first-state hold
    // (#275) send no new states either; nothing is predicted there, and the
    // first key after one is not held back.
    {
        const uint32_t newest = _recon.empty() ? 0 : _recon.rbegin()->first;
        const bool arrived = newest != 0 && newest != _stallSeenTick;
        _stallSeenTick = newest;
        if (_world.movie || _game._movie || !clientSteerInGame() || !_applied) {
            _stallHold.reset();
        } else {
            const uint32_t ackTick = !_recon.empty() && _recon.rbegin()->second ? _recon.rbegin()->second->own.tick : 0;
            _stallHold.tick(_inputTick + 1, arrived, ackTick, static_cast<uint32_t>(std::min<uint64_t>(ticks, UINT32_MAX)), _steering);
        }
    }
    // More than the history holds is counted, not stepped (a correction follows).
    const uint64_t counted = ticks > cooppredict::GuestPredictor::kMaxHistory ? ticks - cooppredict::GuestPredictor::kMaxHistory : 0;
    _inputTick += static_cast<uint32_t>(counted);
    for (uint64_t i = counted; i < ticks; ++i) {
        ++_inputTick;
        _predictor.advance(dt);
        auto input = _guestInputs.at(_inputTick);
        input.tick = _inputTick; // the tick it is stepped at (the history goes by it)
        _guestInputs.advance(_inputTick);
        clientPredictStep(input);
    }
}

void CoopSession::clientPredictStep(const cooppredict::Input &input) {
    if (_module.generation != _predictGeneration || controlledHostId() != _predictOwner) {
        if (_module.generation != _predictGeneration) {
            _predictor.reset("module");
        } else {
            clientPredictRelease(_predictOwner, "new_creature");
        }
        _predictGeneration = _module.generation;
        _predictOwner = controlledHostId();
        _predictAckTick = 0;
    }
    auto creature = clientSteeredCreature();
    auto module = _game.module();
    if (!creature || !module || !module->area()) {
        if (_predictor.active()) {
            _predictor.reset("no_creature");
        }
        return;
    }
    const char *why = clientPredictBlocker();
    auto body = clientPredictBody(creature);
    if (!_predictor.active() && !input.moving) {
        // Nothing to step: only its reason.
        _predictor.tick(body, input, why == nullptr, why ? why : "idle", clientHostOwnPose(*creature));
        return;
    }
    auto others = clientSaveOthers();
    {
        Area::QuietSteps quiet(*module->area());
        _predictor.tick(body, input, why == nullptr, why ? why : "on", clientHostOwnPose(*creature));
    }
    clientRestoreOthers(others);
}

glm::vec3 CoopSession::clientPredictShown(uint32_t hostId, const glm::vec3 &fallback, float t) const {
    auto replica = _replicas.find(hostId);
    if (replica == _replicas.end()) {
        return fallback;
    }
    if (replica->second.tracked && replica->second.presented) {
        // A creature switched to this tick was still on its playback track
        // (#277) and is drawn where the track left it, the playback delay
        // behind its newest state: taken over from there, not from the
        // state, or it jumps by that delay as it starts.
        return replica->second.framePosition;
    }
    // Where present() draws it from the host's states.
    const auto &from = replica->second.previousPosition;
    const auto &to = replica->second.state.position;
    return glm::vec3(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t);
}

void CoopSession::clientPredictLookAhead(bool retarget, float alpha) {
    auto creature = clientSteeredCreature();
    auto module = _game.module();
    if (!creature || !module || !module->area() || _module.generation != _predictGeneration ||
        controlledHostId() != _predictOwner) {
        return;
    }
    const auto next = _guestInputs.at(_inputTick + 1);
    const auto latest = _guestInputs.latest();
    const bool allowed = clientPredictBlocker() == nullptr;
    // Where it is drawn now: a start takes over from there.
    const glm::vec3 shown = clientPredictShown(controlledHostId(), creature->position(), retarget ? alpha : 0.0f);
    auto body = clientPredictBody(creature);
    const auto run = [&]() {
        if (retarget) {
            _predictor.retarget(body, next, latest, allowed, alpha, shown);
        } else {
            _predictor.lookAhead(body, next, latest, allowed, shown);
        }
    };
    if (!next.moving || !allowed) {
        run(); // no step: nothing in the world moves
        return;
    }
    // A trial step: the creature and whoever it pushed go back after.
    auto others = clientSaveOthers();
    {
        Area::QuietSteps quiet(*module->area());
        run();
    }
    clientRestoreOthers(others);
}

cooppredict::FunctionBody CoopSession::clientPredictBody(const std::shared_ptr<Creature> &creature) {
    auto module = _game.module();
    std::shared_ptr<Area> area = module ? module->area() : nullptr;
    return cooppredict::FunctionBody(
        [creature]() { return cooppredict::Pose {creature->position(), creature->getFacing()}; },
        [creature, area](const cooppredict::Pose &pose) {
            creature->setPosition(pose.position);
            creature->setFacing(pose.facing);
            if (area) {
                area->determineObjectRoom(*creature);
            }
        },
        [this, creature, area](const cooppredict::Input &input) {
            if (!area) {
                return false;
            }
            // The host's speeds (its effects and encumbrance), as its last state said.
            float speed;
            if (_predictor.haveSpeeds()) {
                speed = input.run ? _predictor.runSpeed() : _predictor.walkSpeed();
            } else {
                speed = input.run && !creature->isRunLimited() ? creature->runSpeed() : creature->walkSpeed();
            }
            steerCreature(_game, *area, creature, input.facing, speed * _game.tickSeconds());
            return false; // the host's steps set triggers off; these never do (Area::QuietSteps)
        });
}

CoopSession::SavedPositions CoopSession::clientSaveOthers() const {
    // A predicted step pushes a companion aside as the host's step does; the
    // host's state says where it went, so here it goes back.
    SavedPositions saved;
    for (const auto &[id, replica] : _replicas) {
        if (id == controlledHostId() || !replica.localId || replica.state.type != static_cast<uint8_t>(ObjectType::Creature)) {
            continue;
        }
        if (auto creature = _game.getObjectById<Creature>(replica.localId)) {
            saved.emplace_back(creature, creature->position());
        }
    }
    return saved;
}

void CoopSession::clientRestoreOthers(const SavedPositions &saved) {
    auto module = _game.module();
    for (const auto &[creature, position] : saved) {
        if (creature->position() != position) {
            creature->setPosition(position);
            if (module && module->area()) {
                module->area()->determineObjectRoom(*creature);
            }
        }
    }
}

cooppredict::Pose CoopSession::clientHostOwnPose(const Creature &creature) const {
    return clientHostPoseOf(controlledHostId(), creature);
}

void CoopSession::clientPredictRelease(uint32_t hostId, const char *why) {
    // Left at its predicted place, a creature switched away from mid-run
    // stood there, a round trip ahead of the host, until the host moved it
    // again.
    if (_predictor.drawing() && hostId) {
        if (auto creature = std::dynamic_pointer_cast<Creature>(localObjectForHost(hostId))) {
            const auto pose = clientHostPoseOf(hostId, *creature);
            creature->setPosition(pose.position);
            creature->setFacing(pose.facing);
            if (auto module = _game.module(); module && module->area()) {
                module->area()->determineObjectRoom(*creature);
            }
        }
    }
    _predictor.reset(why);
}

cooppredict::Pose CoopSession::clientHostPoseOf(uint32_t hostId, const Creature &creature) const {
    auto replica = _replicas.find(hostId);
    if (replica == _replicas.end() || !replica->second.localId) {
        return cooppredict::Pose {creature.position(), creature.getFacing()};
    }
    const auto &state = replica->second.state;
    return cooppredict::Pose {glm::vec3(state.position.x, state.position.y, state.position.z), state.facing};
}

void CoopSession::clientApplyOwnState() {
    uint32_t id = controlledHostId();
    if (id != _ownId) {
        _ownId = id;
        _ownTick = 0;
    }
    if (!id || !_moduleLoaded || !_applied || _recon.empty()) {
        return;
    }
    // The newest state received, ahead of the jitter buffer: the player sees
    // its own creature as soon as the host's answer to its keys arrives.
    // While the prediction runs it shows the creature's place itself; the
    // state still lands, for its clip and for the reconcile.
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
    // The .jsonl's prediction line: the last whole second.
    _predictSecondTimer += dt;
    if (_predictSecondTimer >= 1.0f) {
        _predictSecondTimer = 0.0f;
        const auto &now = _predictor.stats();
        const auto &was = _predictSecondStart;
        _predictSecond.reconciles = now.reconciles - was.reconciles;
        _predictSecond.kept = now.kept - was.kept;
        _predictSecond.corrections = now.corrections - was.corrections;
        _predictSecond.snaps = now.snaps - was.snaps;
        _predictSecond.replayed = now.replayed - was.replayed;
        _predictSecond.waited = now.waited - was.waited;
        _predictSecond.blocked = now.blocked - was.blocked;
        _predictSecond.starts = now.starts - was.starts;
        _predictSecond.ends = now.ends - was.ends;
        _predictSecond.correctionSum = now.correctionSum - was.correctionSum;
        _predictSecond.correctionMax = _predictSecondMax;
        _predictSecondMax = 0.0f;
        _predictSecondStart = now;
        _predictWhyChangesSecond = _predictor.whyChanges() - _predictWhyChangesStart;
        _predictWhyChangesStart = _predictor.whyChanges();
    }
    if (_recon.empty()) {
        return;
    }
    // The host's word on this player's steering, ahead of the jitter buffer.
    const auto &newest = _recon.rbegin()->second;
    if (!newest || newest->tick <= _predictAckTick) {
        return;
    }
    _predictAckTick = newest->tick;
    uint32_t id = controlledHostId();
    auto state = id ? newest->entities.find(id) : newest->entities.end();
    auto replica = _replicas.find(id);
    auto module = _game.module();
    if (state == newest->entities.end() || replica == _replicas.end() || !replica->second.localId || !module ||
        !module->area()) {
        return;
    }
    auto creature = _game.getObjectById<Creature>(replica->second.localId);
    if (!creature) {
        return;
    }
    cooppredict::OwnAck ack;
    ack.seq = newest->own.seq;
    ack.tick = newest->own.tick;
    ack.state = static_cast<cooppredict::AckState>(newest->own.state);
    ack.runSpeed = newest->own.runSpeed;
    ack.walkSpeed = newest->own.walkSpeed;
    const auto &p = state->second.position;
    ack.pose = cooppredict::Pose {glm::vec3(p.x, p.y, p.z), state->second.facing};
    const auto corrections = _predictor.stats().corrections;
    auto others = clientSaveOthers();
    auto body = clientPredictBody(creature);
    cooppredict::Reconciled result;
    {
        Area::QuietSteps quiet(*module->area());
        result = _predictor.reconcile(body, ack);
    }
    clientRestoreOthers(others);
    if (result == cooppredict::Reconciled::Corrected && _predictor.stats().corrections > corrections) {
        // The size of this one: the running maximum only says the largest yet.
        const float size = static_cast<float>(_predictor.stats().correctionSum - _predictLastSum);
        _predictSecondMax = std::max(_predictSecondMax, size);
    }
    _predictLastSum = _predictor.stats().correctionSum;
}

} // namespace game

} // namespace reone
