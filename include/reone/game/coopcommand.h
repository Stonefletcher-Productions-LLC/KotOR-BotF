/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec3.hpp>

#include "reone/net/protocol.h"
#include "reone/resource/dialog.h"

namespace reone {

namespace game {

class Creature;
class Game;
class Object;
struct Pathfinder;

/** How far, in metres, a command may reach from the actor. */
constexpr float kCoopMaxCommandRange = 60.0f;
/** Commands a client may send per second of simulation. */
constexpr int kCoopMaxCommandsPerSecond = 15;

/** What a use of an object turns out to be; the session carries out the last two. */
enum class CoopUse {
    Normal,     // an action queued on the creature (executeCoopCommand)
    Container,  // walk there, then the client opens its own container screen
    Transition, // an area exit: the ready check
    Placeable,  // a placeable with no conversation (a console): walk there and use it
    Bench       // a workbench or lab station: walk there, then the guest's bench view opens
};

/** What a validated command acts on. */
struct CoopCommandTargets {
    std::shared_ptr<Creature> actor;
    std::shared_ptr<Object> target;
    CoopUse use {CoopUse::Normal};
    bool story {false}; // a placeable use that changes story state (the terminal design)
};

/**
 * Does this compiled script change story state: set globals or locals,
 * change objects (doors, creatures, placeables), give or take items, XP or
 * credits, touch the party or the journal, or start a module? Read from its
 * ACTION instructions (routine names from the script table), never run.
 * Anything unknown counts as story. Cached per script.
 */
bool coopScriptChangesStory(Game &game, const std::string &script);
bool coopTriggerChangesStory(Game &game, const std::string &script);

/** Does this compiled script open a screen (workbench, store, party selection, galaxy map, Pazaak)? */
bool coopScriptOpensScreen(Game &game, const std::string &script);

/** Which bench screen a compiled script opens: ShowUpgradeScreen is a workbench, ShowChemicalUpgradeScreen a lab. */
enum class CoopBench {
    None,
    Workbench,
    Lab
};

CoopBench coopScriptBench(Game &game, const std::string &script);

/**
 * Is the conversation on the screen one player's own, not a shared scene? A workbench's or
 * lab's talk before its screen (K1's Taris workbench tutorial): its owner is a placeable whose
 * OnUsed script opens a bench. Other players are neither removed, moved nor held for it.
 */
bool coopPersonalConversation(Game &game);

/**
 * Does this compiled script start a conversation or a cutscene (ActionStartConversation,
 * BeginConversation, PlayMovie, or ExecuteScript of a literal script that does)? Read from
 * its ACTION instructions, never run. Cached per script.
 */
bool coopScriptStartsScene(Game &game, const std::string &script);
/**
 * Whether a script takes the party to another module: it calls StartNewModule,
 * or names a script that does in ExecuteScript or as the party selection's
 * exit script (ShowPartySelectionGUI: the Ebon Hawk's ramp, k_pebn_leavhawk).
 */
bool coopScriptLeavesModule(Game &game, const std::string &script);

/**
 * Does this compiled script name the tag (a string constant, any case)? A door,
 * trigger or placeable script that tests GetTag(GetEnteringObject()) == "t3m4"
 * or compares with GetObjectByTag("end_trask") is about that creature. Cached.
 */
bool coopScriptNamesTag(Game &game, const std::string &script, const std::string &tag);

/** How long one script action at the front of a player's creature holds its player's input at most. */
constexpr float kCoopScriptHoldSeconds = 20.0f;

/**
 * Is a script driving this player's creature (eval/spec/guest_npc_scripts.md)?
 * Its player's input waits while it is: the queue holds a script's sequence
 * (a move, jump, door, animation, conversation, wait), or NoClicksFor runs.
 * One script action holding the front for longer than kCoopScriptHoldSeconds
 * (a looping animation left on) no longer holds.
 */
bool coopScriptHoldsCreature(Game &game, const Creature &creature);

/**
 * Does any node of this dialog open a store, start Pazaak or load a
 * minigame module (a "*mg" module)? Read from the action scripts' compiled
 * code, never run. Cached per dialog.
 */
bool coopDialogOffersStoreOrMinigame(Game &game, const std::string &dialogResRef);

/**
 * Would the retail conversation reach a node isTarget accepts? Walks it as
 * Conversation does: the first active start entry, every active reply of an
 * entry (the player may pick any), then the first active entry after a
 * reply. A link is active as Conversation::isLinkActive has it (Active and
 * Active2, their Not flags and Logic); condition evaluates one Active
 * script. No action script runs.
 */
bool coopDialogReaches(
    const resource::Dialog &dialog,
    const std::function<bool(const std::string &, const resource::Dialog::EntryReplyLink::ConditionParams &)> &condition,
    const std::function<bool(const resource::Dialog::EntryReply &)> &isTarget);

/**
 * On the host, as the game stands now: would npc's conversation reach the
 * node whose action script opens a store (OfferKind::Store: OpenStore) or
 * starts Pazaak (OfferKind::Pazaak: PlayPazaak)? The Active conditions run
 * (StartingConditional, caller the NPC); the action scripts never do.
 * Other kinds are always reachable.
 */
bool coopDialogReachesOffer(Game &game, const Object &npc, net::OfferKind kind);

/**
 * Check one client command against the creature that client controls.
 *
 * The host is the authority: a client may only drive its own creature, only
 * while it is alive and in the current area, only at targets that exist in
 * that area within reach, and only with items, feats and powers that
 * creature actually has. Story state the host owns (a conversation or a
 * cutscene in progress, a load) blocks input for everyone. A stand-in
 * (standIn, design item 12) is the player's creature though it is not in
 * the party.
 */
net::CommandReject validateCoopCommand(
    Game &game,
    const net::Command &command,
    uint32_t controlledId,
    CoopCommandTargets &targets,
    bool standIn = false,
    bool ownItemsOnly = false);

/**
 * Queue a validated command as the normal action a player's input queues:
 * the same actions Module::onObjectClick and the action bar queue. Uses the
 * session carries out itself (containers, exits) are left alone.
 */
/** A guest's walk to a point off the walkmesh is moved to the nearest walkable point within this far (metres). */
constexpr float kCoopMoveSnapRadius = 2.0f;

/**
 * The point a guest's walk to \p point goes to, from \p from. A walk names a
 * floor by (x, y); its z is the height the guest picked, or the guest
 * creature's own height from a client that sends no picked height. Tried in
 * turn, the first one the walkmesh joins to \p from wins:
 *   1. (x, y) at the sent z, then (x, y) on each walkable floor under it,
 *      nearest the sent z first (a raised or lowered floor of the same area);
 *   2. the same around (x, y), ring by ring out to kCoopMoveSnapRadius.
 * The z of a floor hit is that floor's height. nullopt: nothing reachable that
 * near. No walkmesh to ask, or \p from off it, leaves the point as it is.
 */
std::optional<glm::vec3> coopWalkTarget(const Pathfinder &pathfinder, const glm::vec3 &from, const glm::vec3 &point);

/** Heights of the walkable faces under (x, y), every room, lowest first. */
std::vector<float> coopWalkableHeightsAt(const Pathfinder &pathfinder, float x, float y);

void executeCoopCommand(Game &game, const net::Command &command, const CoopCommandTargets &targets);

/** A sliding one-second window over simulation ticks. */
class CoopRateLimiter {
public:
    bool allow(uint64_t tick, int tickRate, int perSecond = kCoopMaxCommandsPerSecond);

private:
    std::deque<uint64_t> _ticks;
};

} // namespace game

} // namespace reone
