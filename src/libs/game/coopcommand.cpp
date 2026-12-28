/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/coopcommand.h"
#include "reone/game/coopcontrol_policy.h"
#include "reone/game/coopsession.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>

#include <boost/algorithm/string.hpp>
#include <glm/gtx/intersect.hpp>

#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/movetolocation.h"
#include "reone/game/action/opendoor.h"
#include "reone/game/action/switchweapons.h"
#include "reone/game/action/unlockobject.h"
#include "reone/game/action/useskill.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/castspell.h"
#include "reone/game/combat.h"
#include "reone/game/contextaction.h"
#include "reone/game/d20/spells.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/script/runner.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/pathfinder.h"
#include "reone/game/reputes.h"
#include "reone/game/stealth.h"
#include "reone/resource/dialog.h"
#include "reone/resource/provider/dialogs.h"
#include "reone/resource/provider/scripts.h"
#include "reone/script/program.h"
#include "reone/script/routine.h"
#include "reone/script/routines.h"
#include "reone/scene/collision.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/system/logutil.h"

using namespace reone::net;
using reone::resource::Dialog;

namespace reone {

namespace game {

// What the co-op scans found in each script and dialogue, by resref. A resref
// names different content in K1 and K2 and from one module to the next, so
// the answers belong to one game and the module it has loaded.
struct CoopScriptAnalysis {
    std::map<std::string, bool> dialogOffers;
    std::map<std::string, bool> opensScreen;
    std::map<std::string, CoopBench> bench;
    std::map<std::string, bool> startsScene;
    std::map<std::string, bool> leavesModule;
    std::map<std::string, std::set<std::string>> namedTags;
    std::map<std::string, bool> changesStory;
    std::set<std::string> ambientWalks;
};

CoopScriptAnalysis &Game::coopScriptAnalysis() {
    if (!_coopScriptAnalysis) {
        _coopScriptAnalysis = std::make_shared<CoopScriptAnalysis>();
    }
    return *_coopScriptAnalysis;
}

namespace {

/** Screens on which the world runs and a player may act (menus do not pause co-op). */
bool acceptsInput(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::InGame:
    case Game::Screen::InGameMenu:
    case Game::Screen::Container:
    case Game::Screen::Store:
    case Game::Screen::Upgrade:
    case Game::Screen::UpgradeSelection: // upstream's workbench and lab (#449)
    case Game::Screen::LabStation:
        return true;
    default:
        return false;
    }
}

bool inArea(const Area &area, const Object &object) {
    const auto &objects = area.objects();
    return std::any_of(objects.begin(), objects.end(), [&object](const auto &candidate) {
        return candidate.get() == &object;
    });
}

float distance2d(const glm::vec3 &a, const glm::vec3 &b) {
    return glm::distance(glm::vec2(a), glm::vec2(b));
}


template <class List>
auto findItemSpell(const List &list, const std::string &which) {
    return std::find_if(list.begin(), list.end(), [&which](const auto &entry) {
        return entry.first && (boost::iequals(entry.first->tag(), which) || boost::iequals(entry.first->blueprintResRef(), which));
    });
}

/** The item and the spell it casts, from the healing or attacking slot. */
bool resolveItemSpell(const Creature &actor, const std::string &which,
                      std::shared_ptr<Item> &item, std::shared_ptr<Spell> &spell);

bool mayUseInventoryItem(Game &game, const Creature &actor, const std::shared_ptr<Item> &item, bool shared) {
    if (!item || !item->isRuntimeLive()) {
        return false;
    }
    auto holds = [&item](const Object &owner) {
        const auto &items = owner.items();
        return std::find(items.begin(), items.end(), item) != items.end();
    };
    if (holds(actor)) {
        return true;
    }
    if (!shared) {
        return false;
    }
    auto &party = game.party();
    auto owner = party.sharedItemHolder(actor);
    auto *coop = game.coop();
    // Story stand-ins can also draw from the campaign's bag.
    if (!owner && !party.isMember(actor) && (!coop || !coop->pairedMode())) {
        owner = party.actualPlayer();
    }
    return owner && holds(*owner);
}

/**
 * An item by its host id: the actor's own, or one in the shared party
 * inventory (design item 4, Story Mode) for the party's creatures and the
 * players' stand-ins. It must have an Activate Item power.
 */
bool resolveItemById(Game &game, const Creature &actor, uint32_t itemId, bool shared,
                     std::shared_ptr<Item> &item, std::shared_ptr<Spell> &spell) {
    item = game.getObjectById<Item>(itemId);
    if (!item || !item->isRuntimeLive()) {
        return false;
    }
    // Worn items use the action bar's restrictions and stay equipped.
    const bool worn = wearsActivatableItem(actor, *item);
    if (worn) {
        if (!isLeaderUsableItem(actor, *item, LeaderUsableFlags::healing | LeaderUsableFlags::self)) {
            return false;
        }
    } else if (!mayUseInventoryItem(game, actor, item, shared)) {
        return false;
    } else {
        // Droid utilities and shields and forearm bands work only while worn (the bar's rule).
        switch (item->itemType()) {
        case Item::kDroidUtilityItemType:
        case Item::kDroidShieldItemType:
        case Item::kForearmBandsItemType:
            return false;
        default:
            break;
        }
    }
    auto type = item->activateSpell();
    spell = type ? game.services().game.spells.get(*type) : nullptr;
    return spell != nullptr;
}

bool resolveItemSpell(const Creature &actor, const std::string &which,
                      std::shared_ptr<Item> &item, std::shared_ptr<Spell> &spell) {
    if (which.empty()) {
        return false;
    }
    // The pack's healing and attacking items, then the defensive ones (stims,
    // shields) and what is worn on the arms and belt.
    auto &party = actor.game().party();
    for (auto kind : {ItemAttributes::Kind::Healing, ItemAttributes::Kind::Attacking}) {
        const auto &list = actor.itemAttributes().spells(kind);
        auto it = findItemSpell(list, which);
        if (it != list.end()) {
            item = it->first;
            spell = it->second;
            return true;
        }
    }
    {
        const auto &list = actor.itemAttributes().defensiveSpells();
        auto it = findItemSpell(list, which);
        // An unworn forearm band, droid utility or droid shield is not usable (isLeaderUsableItem).
        if (it != list.end() && isLeaderUsableItem(actor, *it->first, LeaderUsableFlags::healing | LeaderUsableFlags::self)) {
            item = it->first;
            spell = it->second;
            return true;
        }
    }
    for (auto kind : {ItemAttributes::Kind::Defensive, ItemAttributes::Kind::Healing, ItemAttributes::Kind::Attacking}) {
        auto worn = party.wornItemSpells(actor, kind);
        auto it = findItemSpell(worn, which);
        if (it != worn.end() && isLeaderUsableItem(actor, *it->first, LeaderUsableFlags::healing | LeaderUsableFlags::self)) {
            item = it->first;
            spell = it->second;
            return true;
        }
    }
    return false;
}

constexpr float kMoveSnapStep = 0.25f;
constexpr int kMoveSnapDirections = 16;

/** The point a guest's walk goes to in \p area (coopWalkTarget from the actor). */
std::optional<glm::vec3> snapMoveTarget(Area &area, const Creature &actor, const glm::vec3 &point) {
    return coopWalkTarget(area.pathfinder(), actor.position(), point);
}

std::optional<glm::vec3> floorUnder(Game &game, ServicesView &services, const glm::vec3 &point, float actorZ) {
    auto &sceneGraph = services.scene.graphs.get(kSceneMain);
    scene::Collision collision;
    glm::vec3 nearProbe(point.x, point.y, actorZ + 1.0f);
    glm::vec3 topProbe(point.x, point.y, actorZ + scene::kElevationTestZ);
    if (sceneGraph.testElevation(nearProbe, collision) || sceneGraph.testElevation(topProbe, collision)) {
        return glm::vec3(point.x, point.y, collision.intersection.z);
    }
    return std::nullopt;
}

bool isFormRow(int32_t id) {
    return id >= static_cast<int32_t>(SpellType::FormSaberIShiiCho) && id <= static_cast<int32_t>(SpellType::FormForceIVMastery);
}

bool isPartyBehavior(int32_t style) {
    switch (static_cast<NPCAIStyle>(style)) {
    case NPCAIStyle::PartyAggro:
    case NPCAIStyle::PartyRanged:
    case NPCAIStyle::PartyStationary:
    case NPCAIStyle::PartySupport:
        return true;
    default:
        return false;
    }
}

/**
 * A mode the action bar selects at once: a form (UsePower with a form row),
 * an implant mode or a behaviour (SelectMode). As upstream's bar, it takes
 * effect whatever the creature's state, so it is checked before the
 * commandable and script checks. nullopt: not a mode command.
 */
std::optional<CommandReject> modeReject(Game &game, const net::Command &command, const Creature &actor, const Area &area) {
    if (command.type == CommandType::UsePower && isFormRow(command.param)) {
        // Upstream's form menu offers nothing while the area restricts the player.
        if (area.playerRestrictMode() || !actor.attributes().hasSpell(static_cast<SpellType>(command.param))) {
            return CommandReject::PowerUnavailable;
        }
        return CommandReject::None;
    }
    if (command.type != CommandType::SelectMode) {
        return std::nullopt;
    }
    if (command.item == "implant") {
        if (!actor.attributes().hasFeat(FeatType::ImplantSwitching)) {
            return CommandReject::FeatUnavailable;
        }
        bool known = std::any_of(kImplantModes.begin(), kImplantModes.end(), [&command](const ImplantMode &mode) {
            return mode.mode == command.param;
        });
        return known ? CommandReject::None : CommandReject::PointInvalid;
    }
    if (command.item == "behavior") {
        return isPartyBehavior(command.param) ? CommandReject::None : CommandReject::PointInvalid;
    }
    return CommandReject::NotSupported;
}

// A player's attack order, as upstream's Game::sendAttack gives it (without
// its TSL party join, which is the host's leader's). A feat goes on the round
// with the attack entry, as the target menu sends the host's leader's.
void queuePlayerAttack(Game &game, Creature &actor, const std::shared_ptr<Object> &target,
                       FeatType feat = FeatType::Invalid) {
    if (auto action = game.combat().scheduleAttack(actor, target, feat)) {
        action->setUserAction(true);
    }
}

// A guest's attack or combat feat from the target menu, inside the menu's
// wrapper as giveContextOrder gives the host's leader one. Out of combat mode
// the creature's pending round entries and actions go and it enters combat
// mode against the hostile; in combat mode the order joins the entries
// already pending, up to the round's four, so a guest queues attacks and
// feats as the host does. Clearing on every order kept only the last pick, and
// a bare UseFeatAction outside the round never showed in the queue and lost
// to the round's own plain attack.
void queueGuestCombatOrder(Game &game, Creature &actor, const std::shared_ptr<Object> &target, FeatType feat) {
    const bool pending = game.combat().awaitsRoundEnd(actor, std::nullopt);
    if (!actor.partyCombatMode()) {
        if (!pending) {
            game.combat().removeAllScheduled(actor);
            actor.clearAllActions();
        }
        actor.setPartyCombatMode(true);
    } else if (!pending && !actor.actions().empty() &&
               actor.actions().front()->type() == ActionType::FollowLeader &&
               !actor.actions().front()->isUserAction() && !actor.actions().front()->locked()) {
        // K1 appends its round dispatcher. A passive follow never finishes.
        actor.removeActionsOfType(ActionType::FollowLeader);
    }
    // The automatically repeated attack is a fallback. Don't make a new
    // player order wait a whole round behind it. Leave swings already
    // dispatched and all deliberate queue entries alone.
    SmallVector<Combat::PendingEntry, 4> entries;
    game.combat().pendingScheduled(actor, entries);
    if (entries.size() == 1 && entries.front().command) {
        auto *attack = dyn_cast<AttackObjectAction>(&entries.front().command->get());
        if (attack && attack->isPendingRoundContinuation() && game.combat().removeLastScheduled(actor)) {
            actor.setAttemptedAttackTarget(target->id());
        }
    }
    queuePlayerAttack(game, actor, target, feat);
}

// Whether the target menu offers the bash (its attack entry) on a door or
// placeable, as Module::getContextActions decides for the host's leader: none
// while the area restricts the player; a door by canBashDoor; a placeable when
// locked, selectable, not destroyed and not plot (Module's canBashPlaceable),
// and while the player character is down a companion bashes a container only
// when it allows the party.
bool coopBashOffered(Game &game, const Area &area, const Creature &actor, const Object &target) {
    if (area.playerRestrictMode()) {
        return false;
    }
    if (target.type() == ObjectType::Door) {
        return canBashDoor(static_cast<const Door &>(target));
    }
    if (target.type() != ObjectType::Placeable) {
        return false;
    }
    auto &placeable = static_cast<const Placeable &>(target);
    if (!placeable.isLocked() || !placeable.isSelectable() || placeable.isDead() || placeable.plotFlag()) {
        return false;
    }
    auto player = game.party().player();
    return !(placeable.hasInventory() && !placeable.isPartyInteract() && player && player.get() != &actor &&
             player->isTemporarilyDead());
}

// A guest's bash from the target menu, inside the menu's wrapper as
// giveContextOrder gives the host's leader one (Game::prepareMenuBash without
// its tutorial window, which is the host's screen): out of combat mode the
// creature's pending round entries and actions go but it does not enter
// combat mode, a door's bash first drops every order, and the attack goes on
// the round as Game::sendAttack gives it.
void queueGuestBash(Game &game, Creature &actor, const std::shared_ptr<Object> &target) {
    if (target->type() == ObjectType::Door) {
        game.combat().clearAllOrders(actor);
    }
    if (!actor.partyCombatMode()) {
        game.combat().removeAllScheduled(actor);
        game.combat().clearActions(actor);
    }
    queuePlayerAttack(game, actor, target);
}

} // namespace

net::CommandReject validateCoopCommand(
    Game &game,
    const net::Command &command,
    uint32_t controlledId,
    CoopCommandTargets &targets,
    bool standIn,
    bool ownItemsOnly) {

    targets = CoopCommandTargets();
    if (controlledId == 0) {
        return CommandReject::NoSlot;
    }
    if (command.actor != controlledId) {
        return CommandReject::NotControlled;
    }
    auto module = game.module();
    // A workbench's own talk on the host is one player's screen, not a scene: the others play on.
    if (!module || !module->area() || game.movie() ||
        (!acceptsInput(game.currentScreen()) && !game.isPairedPersonalMenu() && !coopPersonalConversation(game))) {
        return CommandReject::Busy;
    }
    auto &area = *module->area();
    auto actor = game.getObjectById<Creature>(controlledId);
    // Upstream never marks a party member dead: a downed one is temporarily dead.
    if (!actor || !actor->isRuntimeLive() || actor->isDead() || actor->isTemporarilyDead() || !inArea(area, *actor) ||
        !(standIn || game.party().isMember(*actor))) {
        return CommandReject::ActorUnavailable;
    }
    if (auto mode = modeReject(game, command, *actor, area)) {
        if (*mode == CommandReject::None) {
            targets.actor = actor;
        }
        return *mode;
    }
    if (!actor->isCommandable()) {
        // A script took the creature for a scene (SetCommandable FALSE).
        return CommandReject::Busy;
    }
    if (coopScriptHoldsCreature(game, *actor)) {
        // A script is moving the creature (a door's jump, a conversation it
        // must start, an animation): as in single player, nothing the player
        // does cuts it short. Input is taken again once the sequence is done.
        return CommandReject::Busy;
    }
    targets.actor = actor;

    auto resolveTarget = [&](bool required) -> CommandReject {
        if (command.target == 0) {
            return required ? CommandReject::TargetInvalid : CommandReject::None;
        }
        auto target = game.getObjectById(command.target);
        if (!target || !target->isRuntimeLive() || !inArea(area, *target)) {
            return CommandReject::TargetInvalid;
        }
        if (distance2d(actor->position(), target->position()) > kCoopMaxCommandRange) {
            return CommandReject::TargetTooFar;
        }
        targets.target = std::move(target);
        return CommandReject::None;
    };

    switch (command.type) {
    case CommandType::Cancel:
        // param 0: clear the queue; 1: Cancel Combat; 2: clear the queued action.
        return command.param >= 0 && command.param <= 2 ? CommandReject::None : CommandReject::PointInvalid;

    case CommandType::SwitchWeapons:
        return CommandReject::None;

    case CommandType::SelectMode:
        return CommandReject::NotSupported; // modeReject answered it

    case CommandType::AutoCombat:
        return command.param == 0 || command.param == 1 ? CommandReject::None : CommandReject::PointInvalid;

    case CommandType::Stealth: {
        // A player toggles Stealth Mode for its own character; the host
        // checks the rules (eval/spec/stealth.md). Leaving is always allowed.
        if (command.param != 0 && command.param != 1) {
            return CommandReject::PointInvalid;
        }
        if (command.param == 1 && !actor->isStealthed()) {
            switch (game.stealthRefusal(*actor)) {
            case stealth::Refusal::None:
            case stealth::Refusal::NeedSolo: // the host's own leader only
                return CommandReject::None;
            case stealth::Refusal::InCombat:
                return CommandReject::StealthInCombat;
            default:
                return CommandReject::StealthUnavailable;
            }
        }
        return CommandReject::None;
    }

    case CommandType::SetMine: {
        std::shared_ptr<Item> item;
        std::shared_ptr<Spell> spell;
        bool shared = !ownItemsOnly && (standIn || game.party().isMember(*actor) || game.party().sharedItemHolder(*actor));
        item = command.param > 0 ? game.getObjectById<Item>(static_cast<uint32_t>(command.param)) : nullptr;
        if (!mayUseInventoryItem(game, *actor, item, shared) || !item->isMineKit()) {
            return CommandReject::ItemUnavailable;
        }
        glm::vec3 point(command.point.x, command.point.y, command.point.z);
        if (distance2d(actor->position(), point) > 5.0f) {
            return CommandReject::PointInvalid;
        }
        return CommandReject::None;
    }

    case CommandType::MoveTo: {
        glm::vec3 point(command.point.x, command.point.y, command.point.z);
        if (distance2d(actor->position(), point) > kCoopMaxCommandRange) {
            return CommandReject::PointInvalid;
        }
        if (!snapMoveTarget(area, *actor, point)) {
            info("Co-op: refused a walk to (" + std::to_string(point.x) + ", " + std::to_string(point.y) +
                 "): no walkable ground within " + std::to_string(kCoopMoveSnapRadius) + " m");
            return CommandReject::PointInvalid;
        }
        return CommandReject::None;
    }

    case CommandType::Attack: {
        auto reason = resolveTarget(true);
        if (reason != CommandReject::None) {
            return reason;
        }
        auto creature = std::dynamic_pointer_cast<Creature>(targets.target);
        if (!creature) {
            // The target menu's attack entry on a locked door or placeable is
            // its bash (playtest 2026-12-06: a guest's bash on a Taris door
            // was refused as target_invalid).
            return coopBashOffered(game, area, *actor, *targets.target) ? CommandReject::None : CommandReject::TargetInvalid;
        }
        if (creature == actor || creature->isDead() || game.party().isMember(*creature) || creature->isPuppet()) {
            return CommandReject::TargetInvalid;
        }
        return CommandReject::None;
    }

    case CommandType::OpenDoor:
    case CommandType::UseObject: {
        auto reason = resolveTarget(true);
        if (reason != CommandReject::None) {
            return reason;
        }
        if (auto door = std::dynamic_pointer_cast<Door>(targets.target)) {
            if (door->isStatic()) {
                return CommandReject::TargetInvalid;
            }
            // An area exit: the whole party's ready check (design item 8).
            if (!door->linkedToModule().empty() && door->getOnOpen().empty()) {
                targets.use = CoopUse::Transition;
            }
            return CommandReject::None;
        }
        if (command.type == CommandType::OpenDoor) {
            return CommandReject::TargetInvalid;
        }
        auto talk = [&](const Object &object) {
            // Design, "Store and minigame prompts": the host leads
            // conversations; a store or minigame NPC offers its own prompt.
            if (coopDialogOffersStoreOrMinigame(game, object.conversation())) {
                return CommandReject::StoreUnavailable;
            }
            return CommandReject::HostLeadsConversation;
        };
        if (auto creature = std::dynamic_pointer_cast<Creature>(targets.target)) {
            if (creature->isDead()) {
                if (auto *coop = game.coop(); coop && coop->pairedMode() &&
                    (game.party().isMember(*creature) || coop->pairedGuestInventoryOwner(creature->id()))) {
                    return CommandReject::TargetInvalid;
                }
                // Loot on the body (design items 14-15).
                bool loot = std::any_of(creature->items().begin(), creature->items().end(), [](const auto &item) {
                    return item && item->isDropable();
                });
                if (!loot) {
                    return CommandReject::TargetInvalid;
                }
                targets.use = CoopUse::Container;
                return CommandReject::None;
            }
            if (!game.party().isMember(*creature) && game.services().game.reputes.getIsEnemy(*actor, *creature)) {
                return CommandReject::None; // using a hostile is attacking it
            }
            if (!creature->conversation().empty()) {
                return talk(*creature);
            }
            return CommandReject::NotSupported;
        }
        if (auto placeable = std::dynamic_pointer_cast<Placeable>(targets.target)) {
            if (placeable->hasInventory()) {
                if (placeable->isLocked()) {
                    return CommandReject::TargetInvalid; // open it with Security first
                }
                targets.use = CoopUse::Container;
                return CommandReject::None;
            }
            // A workbench or lab opens a screen on whoever runs its script: the host's. A guest
            // gets its own bench view instead (the script is not run for it). Checked before
            // the conversation: K1's Taris workbench talks once before it opens the screen.
            if (placeable->isUsable() && !placeable->getOnUsed().empty() &&
                coopScriptBench(game, placeable->getOnUsed()) != CoopBench::None) {
                targets.use = CoopUse::Bench;
                return CommandReject::None;
            }
            if (!placeable->conversation().empty()) {
                return talk(*placeable);
            }
            // A console with no conversation (the terminal design): its
            // OnUsed script decides whether it is a story use.
            if (placeable->isUsable() && !placeable->getOnUsed().empty()) {
                if (coopScriptOpensScreen(game, placeable->getOnUsed())) {
                    return CommandReject::NotSupported;
                }
                targets.use = CoopUse::Placeable;
                targets.story = coopScriptChangesStory(game, placeable->getOnUsed());
                return CommandReject::None;
            }
        }
        return CommandReject::NotSupported;
    }

    case CommandType::UseItem: {
        std::shared_ptr<Item> item;
        std::shared_ptr<Spell> spell;
        // Free Mode guests use only their own items (ownItemsOnly); Paired Mode
        // guests' characters draw on the party's shared inventory.
        bool shared = !ownItemsOnly && (standIn || game.party().isMember(*actor) || game.party().sharedItemHolder(*actor));
        bool found = command.param > 0 ? resolveItemById(game, *actor, static_cast<uint32_t>(command.param), shared, item, spell)
                                       : resolveItemSpell(*actor, command.item, item, spell);
        if (!found) {
            return CommandReject::ItemUnavailable;
        }
        return resolveTarget(false);
    }

    case CommandType::UseFeat: {
        if (command.param < 0 || !actor->attributes().hasFeat(static_cast<FeatType>(command.param))) {
            return CommandReject::FeatUnavailable;
        }
        auto reason = resolveTarget(true);
        if (reason != CommandReject::None) {
            return reason;
        }
        auto creature = std::dynamic_pointer_cast<Creature>(targets.target);
        if (!creature || creature->isDead()) {
            return CommandReject::TargetInvalid;
        }
        return CommandReject::None;
    }

    case CommandType::UsePower: {
        if (command.param < 0 || !actor->attributes().hasSpell(static_cast<SpellType>(command.param)) ||
            !game.services().game.spells.get(static_cast<SpellType>(command.param))) {
            return CommandReject::PowerUnavailable;
        }
        return resolveTarget(false);
    }

    case CommandType::UseSkill: {
        // The skills a target menu offers on an object: open a lock, slice
        // or repair, set or recover a mine. Rolls and outcomes are the host's.
        auto skill = static_cast<SkillType>(command.param);
        if (skill != SkillType::Security && skill != SkillType::ComputerUse && skill != SkillType::Repair &&
            skill != SkillType::Demolitions) {
            return CommandReject::SkillUnavailable;
        }
        auto reason = resolveTarget(true);
        if (reason != CommandReject::None) {
            return reason;
        }
        auto type = targets.target->type();
        if (type == ObjectType::Trigger) {
            // Older clients send disarm as a skill. Apply the same visibility
            // check as the explicit mine command.
            auto trap = std::static_pointer_cast<Trigger>(targets.target);
            if (skill != SkillType::Demolitions || !trap->isTrap() ||
                !(trap->isTrapDetectedByParty() || trap->isTrapDetectedBy(*actor))) {
                return CommandReject::TargetInvalid;
            }
        } else if (type != ObjectType::Door && type != ObjectType::Placeable) {
            return CommandReject::TargetInvalid;
        }
        return CommandReject::None;
    }

    case CommandType::DisarmTrap: {
        // The target menu's direct "Disarm Trap" item (as opposed to
        // selecting the Demolitions skill first, which is CommandType::UseSkill).
        auto reason = resolveTarget(true);
        if (reason != CommandReject::None) {
            return reason;
        }
        auto trap = std::dynamic_pointer_cast<Trigger>(targets.target);
        const bool recover = command.param == static_cast<int>(SubSkill::RecoverTrap);
        if ((!recover && command.param != 0) || !trap || !trap->isTrap() ||
            !(trap->isTrapDetectedByParty() || trap->isTrapDetectedBy(*actor) ||
              (recover && !trap->isTrapHostileTo(*actor)))) {
            return CommandReject::TargetInvalid;
        }
        return CommandReject::None;
    }
    }
    return CommandReject::NotSupported;
}

void executeCoopCommand(Game &game, const net::Command &command, const CoopCommandTargets &targets) {
    auto &actor = targets.actor;
    if (!actor) {
        return;
    }
    switch (command.type) {
    case CommandType::Cancel:
        if (command.param == 1) {
            actor->cancelCombatNow(); // Cancel Combat: the queue and combat mode
        } else if (command.param == 2) {
            actor->cancelLastQueuedAction();
        } else {
            actor->clearAllActions();
        }
        break;

    case CommandType::SwitchWeapons:
        // The guest's creature is its player's controlled one: out of combat its
        // queue goes first, as upstream clears the leader's (Combat::
        // clearControlledActions), and the swap is made at once. A request the
        // cooldown or restrict mode refuses leaves the queue as it is.
        if (!actor->isDead() && !game.isConversationActive() && !actor->isInCombat() &&
            !game.combat().hasScheduled(*actor) && !actor->isSwitchWeaponsRequestRefused()) {
            actor->clearAllActions(true);
        }
        requestWeaponSwitch(game, *actor);
        break;

    case CommandType::AutoCombat:
        game.setAutoCombat(*actor, command.param == 1);
        break;

    case CommandType::Stealth:
        game.requestStealth(*actor, command.param == 1, Game::StealthAsk::NoPrompt);
        break;

    case CommandType::SetMine: {
        auto item = game.getObjectById<Item>(static_cast<uint32_t>(command.param));
        if (item) {
            // Upstream's mine set (UseSkillAction Demolitions with the kit),
            // at the guest's chosen spot (checked within reach): the setter
            // walks up to it and the mine goes there, as OLD's SetTrapAction.
            glm::vec3 point(command.point.x, command.point.y, command.point.z);
            if (auto floor = floorUnder(game, game.services(), point, actor->position().z)) {
                point = *floor;
            }
            auto action = game.newAction<UseSkillAction>(SkillType::Demolitions, actor, 0, item);
            action->setMinePoint(point);
            action->setUserAction(true);
            actor->addAction(std::move(action));
        }
        break;
    }

    case CommandType::MoveTo: {
        glm::vec3 point(command.point.x, command.point.y, command.point.z);
        if (auto module = game.module(); module && module->area()) {
            if (auto snapped = snapMoveTarget(*module->area(), *actor, point)) {
                point = *snapped;
            }
        }
        // The floor at the walk's own height (a raised or lowered floor the
        // target resolved to), not at the walker's.
        if (auto floor = floorUnder(game, game.services(), point, point.z)) {
            point = *floor;
        }
        // As a player click: drop what the creature was doing, then walk.
        // The walk is the player's order, as every other guest order is: the
        // AI's fight-back (idle engage, an auto-combat round) waits until it
        // has run, and it ends Cancel Combat's hold.
        actor->clearAllActions();
        auto walk = game.newAction<MoveToLocationAction>(std::make_shared<Location>(point, actor->getFacing()), command.run);
        walk->setUserAction(true);
        actor->addAction(std::move(walk));
        break;
    }

    case CommandType::Attack: {
        // As upstream's own attack order (Game::sendAttack): an entry on the
        // creature's round, a player's, then the round's dispatcher. A bare
        // AttackObjectAction sat behind the round, and a scene's ActionAttack
        // given a moment later (end_room3's end on the Endar Spire) was
        // dispatched in front of it: the guest's pick was never fought.
        // A re-send of the foe the creature is already after, with its orders
        // still queued, changes nothing: clearing and queueing again restarted
        // the walk to it every time (a guest client re-sent "attack 4733"
        // about every 90 ticks in g35_vulkar while its Carth stood at a door).
        if (targets.target && actor->getAttemptedAttackTarget() == targets.target->id() &&
            (game.combat().hasScheduled(*actor) || game.combat().awaitsRoundEnd(*actor, std::nullopt) ||
             (!actor->actions().empty() && actor->actions().front()->type() == ActionType::AttackObject))) {
            break;
        }
        if (targets.target && targets.target->type() != ObjectType::Creature) {
            queueGuestBash(game, *actor, targets.target);
            break;
        }
        queueGuestCombatOrder(game, *actor, targets.target, FeatType::Invalid);
        break;
    }

    case CommandType::OpenDoor:
    case CommandType::UseObject: {
        if (targets.use != CoopUse::Normal) {
            break; // containers and exits: the session carries them out
        }
        if (auto door = std::dynamic_pointer_cast<Door>(targets.target)) {
            if (!door->isOpen()) {
                actor->clearAllActions();
                auto open = game.newAction<OpenDoorAction>(door);
                open->setUserAction(true); // the player's order, as MoveTo
                actor->addAction(std::move(open));
            }
            break;
        }
        if (auto creature = std::dynamic_pointer_cast<Creature>(targets.target)) {
            actor->clearAllActions();
            queuePlayerAttack(game, *actor, creature);
        }
        break;
    }

    case CommandType::UseItem: {
        std::shared_ptr<Item> item;
        std::shared_ptr<Spell> spell;
        bool found = command.param > 0 ? resolveItemById(game, *actor, static_cast<uint32_t>(command.param), true, item, spell)
                                       : resolveItemSpell(*actor, command.item, item, spell);
        if (!found) {
            break;
        }
        std::shared_ptr<Object> target = targets.target ? targets.target : std::static_pointer_cast<Object>(actor);
        // A worn shield from the action bar must enter the wearer's combat
        // round, just like a local menu use. A bare cast can sit behind an
        // endless follow or the attack dispatcher and never take effect.
        if (target == actor && wearsActivatableItem(*actor, *item)) {
            if (!actor->partyCombatMode()) {
                game.combat().removeAllScheduled(*actor);
                game.combat().clearActions(*actor);
            }
            game.useMenuItem(*actor, item, item->spellProperty(spell->type), actor, menuItemLocation(*actor, *actor));
            break;
        }
        auto action = game.newAction<CastSpellAtObjectAction>(spell, target, std::optional<std::shared_ptr<Item>>(item));
        action->setUserAction(true);
        actor->addAction(std::move(action));
        break;
    }

    case CommandType::UseFeat:
        // Critical Strike, Flurry, Power Attack and the rest: an entry on the
        // round that carries the feat (Combat::scheduleAttack), as the host's
        // own menu pick (Game::sendAttack with the feat).
        queueGuestCombatOrder(game, *actor, targets.target, static_cast<FeatType>(command.param));
        break;

    case CommandType::SelectMode:
        // As the bar does for the host's leader (ActionBar::handleMouseButtonDown).
        if (command.item == "implant") {
            actor->switchImplantMode(command.param);
        } else if (command.item == "behavior") {
            actor->setAIStyle(static_cast<NPCAIStyle>(command.param));
        }
        break;

    case CommandType::UsePower: {
        if (isFormRow(command.param)) {
            // A form takes effect at once, as the bar's form entry.
            actor->setCurrentForm(static_cast<CombatForm>(command.param));
            break;
        }
        auto spell = game.services().game.spells.get(static_cast<SpellType>(command.param));
        if (!spell) {
            break;
        }
        std::shared_ptr<Object> target = targets.target ? targets.target : std::static_pointer_cast<Object>(actor);
        auto action = game.newAction<CastSpellAtObjectAction>(spell, target, std::nullopt);
        action->setUserAction(true);
        actor->addAction(std::move(action));
        break;
    }

    case CommandType::UseSkill: {
        // As the target menu does for the host's leader (SelectionOverlay,
        // Creature::useSkill): the guest's order clears what its creature was
        // doing unless it is busy (attacking, casting), so a skill never waits
        // behind a walk or a FollowLeader that does not end.
        // Security works at the lock with upstream's UnlockObjectAction (#425).
        actor->clearOrdersUnlessBusy();
        const auto skill = static_cast<SkillType>(command.param);
        std::shared_ptr<Action> action;
        if (skill == SkillType::Security) {
            action = game.newAction<UnlockObjectAction>(targets.target);
        } else {
            action = game.newAction<UseSkillAction>(skill, targets.target);
        }
        action->setUserAction(true);
        actor->addAction(std::move(action));
        break;
    }

    case CommandType::DisarmTrap: {
        // As the target menu's direct disarm item does (SelectionOverlay).
        // Keep the chosen Demolitions sub-skill (disable or recover). It clears
        // what the creature was doing unless it is busy, as above.
        actor->clearOrdersUnlessBusy();
        auto action = game.newAction<UseSkillAction>(SkillType::Demolitions, targets.target, command.param);
        action->setUserAction(true);
        actor->addAction(std::move(action));
        break;
    }
    }
}

bool coopDialogOffersStoreOrMinigame(Game &game, const std::string &dialogResRef) {
    // Routine numbers of the K1 script table (nwscript): OpenStore 378,
    // PlayPazaak 364, StartNewModule 509.
    static constexpr int kOpenStore = 378;
    static constexpr int kPlayPazaak = 364;
    static constexpr int kStartNewModule = 509;
    auto &cache = game.coopScriptAnalysis().dialogOffers;
    if (dialogResRef.empty()) {
        return false;
    }
    auto key = boost::to_lower_copy(dialogResRef);
    auto cached = cache.find(key);
    if (cached != cache.end()) {
        return cached->second;
    }
    bool offers = false;
    try {
        auto dialog = game.services().resource.dialogs.get(key);
        std::set<std::string> scripts;
        if (dialog) {
            for (const auto *nodes : {&dialog->entries, &dialog->replies}) {
                for (const auto &node : *nodes) {
                    if (!node.script.empty()) {
                        scripts.insert(boost::to_lower_copy(node.script));
                    }
                    if (!node.script2.empty()) {
                        scripts.insert(boost::to_lower_copy(node.script2));
                    }
                }
            }
        }
        for (const auto &name : scripts) {
            auto program = game.services().resource.scripts.get(name);
            if (!program) {
                continue;
            }
            bool minigameModule = false;
            for (const auto &instruction : program->instructions()) {
                if (instruction.type == script::InstructionType::CONSTS) {
                    auto value = boost::to_lower_copy(instruction.strValue);
                    minigameModule = minigameModule || (value.size() > 2 && value.compare(value.size() - 2, 2, "mg") == 0);
                } else if (instruction.type == script::InstructionType::ACTION) {
                    if (instruction.routine == kOpenStore || instruction.routine == kPlayPazaak ||
                        (instruction.routine == kStartNewModule && minigameModule)) {
                        offers = true;
                        break;
                    }
                }
            }
            if (offers) {
                break;
            }
        }
    } catch (const std::exception &) {
        offers = false;
    }
    cache[key] = offers;
    return offers;
}

bool coopDialogReaches(
    const Dialog &dialog,
    const std::function<bool(const std::string &, const Dialog::EntryReplyLink::ConditionParams &)> &condition,
    const std::function<bool(const Dialog::EntryReply &)> &isTarget) {
    auto active = [&](const Dialog::EntryReplyLink &link) {
        std::optional<bool> first;
        std::optional<bool> second;
        if (!link.active.empty()) {
            first = condition(link.active, link.params) != link.notActive;
        }
        if (!link.active2.empty()) {
            second = condition(link.active2, link.params2) != link.notActive2;
        }
        if (first && second) {
            return link.logic == 1 ? (*first || *second) : (*first && *second);
        }
        return first ? *first : second ? *second : true;
    };
    auto firstActive = [&](const std::vector<Dialog::EntryReplyLink> &links) {
        for (const auto &link : links) {
            if (active(link)) {
                return link.index >= 0 && link.index < static_cast<int>(dialog.entries.size()) ? link.index : -1;
            }
        }
        return -1;
    };
    // Conditions are taken as fixed for the walk, so an entry seen once
    // leads nowhere new the second time.
    std::set<int> seen;
    std::vector<int> pending;
    if (int start = firstActive(dialog.startEntries); start >= 0) {
        pending.push_back(start);
    }
    while (!pending.empty()) {
        int index = pending.back();
        pending.pop_back();
        if (!seen.insert(index).second) {
            continue;
        }
        const auto &entry = dialog.entries[index];
        if (isTarget(entry)) {
            return true;
        }
        for (const auto &link : entry.replies) {
            if (link.index < 0 || link.index >= static_cast<int>(dialog.replies.size()) || !active(link)) {
                continue;
            }
            const auto &reply = dialog.replies[link.index];
            if (isTarget(reply)) {
                return true;
            }
            if (int next = firstActive(reply.entries); next >= 0) {
                pending.push_back(next);
            }
        }
    }
    return false;
}

bool coopDialogReachesOffer(Game &game, const Object &npc, OfferKind kind) {
    if (kind != OfferKind::Store && kind != OfferKind::Pazaak) {
        return true;
    }
    if (npc.conversation().empty()) {
        return false;
    }
    int routine = game.routines().getIndexByName(kind == OfferKind::Store ? "OpenStore" : "PlayPazaak");
    try {
        auto dialog = game.services().resource.dialogs.get(boost::to_lower_copy(npc.conversation()));
        if (!dialog) {
            return false;
        }
        std::map<std::string, bool> opens;
        auto scriptOpens = [&](const std::string &name) {
            if (name.empty()) {
                return false;
            }
            auto key = boost::to_lower_copy(name);
            auto known = opens.find(key);
            if (known != opens.end()) {
                return known->second;
            }
            bool found = false;
            if (auto program = game.services().resource.scripts.get(key)) {
                for (const auto &instruction : program->instructions()) {
                    if (instruction.type == script::InstructionType::ACTION && instruction.routine == routine) {
                        found = true;
                        break;
                    }
                }
            }
            opens[key] = found;
            return found;
        };
        uint32_t caller = npc.id();
        auto condition = [&](const std::string &script, const Dialog::EntryReplyLink::ConditionParams &params) {
            // As Conversation::evaluateCondition: the NPC is OBJECT_SELF.
            static const script::ArgKind kParams[] {script::ArgKind::ScriptParam1, script::ArgKind::ScriptParam2,
                                                    script::ArgKind::ScriptParam3, script::ArgKind::ScriptParam4,
                                                    script::ArgKind::ScriptParam5};
            std::vector<script::Argument> args;
            args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(caller));
            for (size_t i = 0; i < params.ints.size(); ++i) {
                args.emplace_back(kParams[i], script::Variable::ofInt(params.ints[i]));
            }
            args.emplace_back(script::ArgKind::ScriptStringParam, script::Variable::ofString(params.str));
            return game.scriptRunner().run(boost::to_lower_copy(script), args) != 0;
        };
        return coopDialogReaches(
            *dialog, condition, [&](const Dialog::EntryReply &node) { return scriptOpens(node.script) || scriptOpens(node.script2); });
    } catch (const std::exception &) {
        return false;
    }
}

bool coopScriptOpensScreen(Game &game, const std::string &script) {
    auto &cache = game.coopScriptAnalysis().opensScreen;
    auto key = boost::to_lower_copy(script);
    auto cached = cache.find(key);
    if (cached != cache.end()) {
        return cached->second;
    }
    bool opens = false;
    try {
        if (auto program = game.services().resource.scripts.get(key)) {
            auto &routines = game.routines();
            for (const auto &instruction : program->instructions()) {
                if (instruction.type == script::InstructionType::ACTION && instruction.routine >= 0 &&
                    instruction.routine < routines.getNumRoutines()) {
                    const auto &name = routines.get(instruction.routine).name();
                    if (name == "ShowUpgradeScreen" || name == "OpenStore" || name == "ShowPartySelectionGUI" ||
                        name == "ShowGalaxyMap" || name == "PlayPazaak") {
                        opens = true;
                        break;
                    }
                }
            }
        }
    } catch (const std::exception &) {
        opens = false;
    }
    cache[key] = opens;
    return opens;
}

CoopBench coopScriptBench(Game &game, const std::string &script) {
    auto &cache = game.coopScriptAnalysis().bench;
    auto key = boost::to_lower_copy(script);
    auto cached = cache.find(key);
    if (cached != cache.end()) {
        return cached->second;
    }
    CoopBench bench = CoopBench::None;
    try {
        if (auto program = game.services().resource.scripts.get(key)) {
            auto &routines = game.routines();
            for (const auto &instruction : program->instructions()) {
                if (instruction.type == script::InstructionType::ACTION && instruction.routine >= 0 &&
                    instruction.routine < routines.getNumRoutines()) {
                    const auto &name = routines.get(instruction.routine).name();
                    if (name == "ShowUpgradeScreen") {
                        bench = CoopBench::Workbench;
                        break;
                    }
                    if (name == "ShowChemicalUpgradeScreen") {
                        bench = CoopBench::Lab;
                        break;
                    }
                }
            }
        }
    } catch (const std::exception &) {
        bench = CoopBench::None;
    }
    cache[key] = bench;
    return bench;
}

bool coopPersonalConversation(Game &game) {
    // K1's Taris workbench talks once (a tutorial) before its OnUsed script opens the upgrade
    // screen: that talk belongs to the player at the bench, like the screen after it.
    auto placeable = std::dynamic_pointer_cast<Placeable>(game.conversationOwner());
    return placeable && !placeable->getOnUsed().empty() && coopScriptBench(game, placeable->getOnUsed()) != CoopBench::None;
}

namespace {

bool scriptStartsScene(Game &game, const std::string &script, int depth) {
    auto &cache = game.coopScriptAnalysis().startsScene;
    auto key = boost::to_lower_copy(script);
    if (key.empty() || depth > 3) {
        return false;
    }
    auto cached = cache.find(key);
    if (cached != cache.end()) {
        return cached->second;
    }
    cache[key] = false; // a script that executes itself ends here
    bool scene = false;
    try {
        if (auto program = game.services().resource.scripts.get(key)) {
            auto &routines = game.routines();
            std::string lastString;
            for (const auto &instruction : program->instructions()) {
                if (instruction.type == script::InstructionType::CONSTS) {
                    lastString = instruction.strValue;
                    continue;
                }
                if (instruction.type != script::InstructionType::ACTION || instruction.routine < 0 ||
                    instruction.routine >= routines.getNumRoutines()) {
                    continue;
                }
                const auto &name = routines.get(instruction.routine).name();
                if (name == "ActionStartConversation" || name == "BeginConversation" || name == "PlayMovie") {
                    scene = true;
                    break;
                }
                // ExecuteScript(sScript, ...): sScript is pushed last, so a literal is the string just before it.
                if (name == "ExecuteScript" && !lastString.empty() && scriptStartsScene(game, lastString, depth + 1)) {
                    scene = true;
                    break;
                }
            }
        }
    } catch (const std::exception &) {
        scene = false;
    }
    cache[key] = scene;
    return scene;
}

bool scriptLeavesModule(Game &game, const std::string &script, int depth) {
    auto &cache = game.coopScriptAnalysis().leavesModule;
    auto key = boost::to_lower_copy(script);
    if (key.empty() || depth > 3) {
        return false;
    }
    auto cached = cache.find(key);
    if (cached != cache.end()) {
        return cached->second;
    }
    cache[key] = false; // a script that executes itself ends here
    bool leaves = false;
    try {
        if (auto program = game.services().resource.scripts.get(key)) {
            auto &routines = game.routines();
            std::string lastString;
            for (const auto &instruction : program->instructions()) {
                if (instruction.type == script::InstructionType::CONSTS) {
                    lastString = instruction.strValue;
                    continue;
                }
                if (instruction.type != script::InstructionType::ACTION || instruction.routine < 0 ||
                    instruction.routine >= routines.getNumRoutines()) {
                    continue;
                }
                const auto &name = routines.get(instruction.routine).name();
                if (name == "StartNewModule") {
                    leaves = true;
                    break;
                }
                // ExecuteScript(sScript, ...) and ShowPartySelectionGUI(sExitScript, ...): the
                // script's name is pushed last, so a literal is the string just before the call.
                if ((name == "ExecuteScript" || name == "ShowPartySelectionGUI") && !lastString.empty() &&
                    scriptLeavesModule(game, lastString, depth + 1)) {
                    leaves = true;
                    break;
                }
            }
        }
    } catch (const std::exception &) {
        leaves = false;
    }
    cache[key] = leaves;
    return leaves;
}

} // namespace

bool coopScriptLeavesModule(Game &game, const std::string &script) {
    return scriptLeavesModule(game, script, 0);
}

bool coopScriptStartsScene(Game &game, const std::string &script) {
    return scriptStartsScene(game, script, 0);
}

bool coopScriptNamesTag(Game &game, const std::string &script, const std::string &tag) {
    auto &cache = game.coopScriptAnalysis().namedTags;
    auto key = boost::to_lower_copy(script);
    auto want = boost::to_lower_copy(tag);
    if (key.empty() || want.empty()) {
        return false;
    }
    auto it = cache.find(key);
    if (it == cache.end()) {
        std::set<std::string> strings;
        try {
            if (auto program = game.services().resource.scripts.get(key)) {
                for (const auto &instruction : program->instructions()) {
                    if (instruction.type == script::InstructionType::CONSTS && !instruction.strValue.empty()) {
                        strings.insert(boost::to_lower_copy(instruction.strValue));
                    }
                }
            }
        } catch (const std::exception &) {
        }
        it = cache.emplace(key, std::move(strings)).first;
    }
    return it->second.count(want) != 0;
}

bool coopScriptHoldsCreature(Game &game, const Creature &creature) {
    // The rule is the control policy's (coopcontrol::scriptHoldsCreature):
    // NoClicksFor, or a story script's sequence younger than the hold limit.
    coopcontrol::CreatureFacts facts;
    coopcontrol::observeScriptHold(game, creature, facts);
    return coopcontrol::scriptHoldsCreature(facts, coopcontrol::observeWorld(game));
}

bool coopScriptChangesStory(Game &game, const std::string &script) {
    // Script table routines that change what the story or the world holds.
    // Reads (Get*, Is*), sounds, animations, camera and text do not.
    static const std::set<std::string> changes {
        "SetGlobalNumber", "SetGlobalBoolean", "SetGlobalString", "SetGlobalLocation", "SetGlobalFadeIn",
        "SetLocalInt", "SetLocalFloat", "SetLocalString", "SetLocalObject", "SetLocalLocation",
        "SetLocalNumber", "SetLocalBoolean", "DeleteLocalInt", "DeleteLocalFloat", "DeleteLocalString",
        "CreateObject", "DestroyObject", "CreateItemOnObject", "GiveItem", "ActionGiveItem", "ActionTakeItem",
        "ActionPickUpItem", "ActionPutDownItem", "ActionEquipItem", "ActionUnequipItem",
        "GiveXPToCreature", "SetXP", "GiveGoldToCreature", "TakeGoldFromCreature",
        "StartNewModule", "SetLocked", "ActionOpenDoor", "ActionCloseDoor", "ActionLockObject", "ActionUnlockObject",
        "SetPlotFlag", "ChangeFaction", "ChangeToStandardFaction", "SetCommandable", "ApplyEffectToObject",
        "ApplyEffectAtLocation", "AddJournalQuestEntry", "RemoveJournalQuestEntry", "AddPartyMember",
        "RemovePartyMember", "RemoveFromParty", "SetPartyLeader", "AddAvailableNPCByTemplate",
        "AddAvailableNPCByObject", "RemoveAvailableNPC", "SetNPCSelectability", "ShowPartySelectionGUI",
        "ActionStartConversation", "BeginConversation", "ExecuteScript", "SignalEvent", "AssignCommand",
        "SetTransitionTarget", "SetAreaUnescapable", "SetMapPinEnabled", "SetPlanetAvailable", "SetPlanetSelectable",
        "AwardStealthXP", "SetTrapDisabled", "SetPlaceableIllumination", "ActionCastSpellAtObject",
        "ActionCastSpellAtLocation", "ActionAttack", "SetIsDestroyable", "SetMinOneHP", "SetMaxHitPoints",
        "ChangeObjectAppearance", "AddBonusForcePoints", "SetPlayerRestrictMode", "SetSoloMode", "PlayMovie",
        "ShowGalaxyMap", "SetFacing", "JumpToLocation", "JumpToObject", "ActionJumpToObject", "ActionJumpToLocation"};
    auto &cache = game.coopScriptAnalysis().changesStory;
    auto key = boost::to_lower_copy(script);
    if (key.empty()) {
        return false;
    }
    auto cached = cache.find(key);
    if (cached != cache.end()) {
        return cached->second;
    }
    bool story = false;
    try {
        auto program = game.services().resource.scripts.get(key);
        if (!program) {
            story = true; // unknown: the host keeps it
        } else {
            // An NPC walking to a tagged object (e.g. k_ptar_sithwalk) uses
            // AssignCommand too. Only relax the walk-in rule, never the
            // story check used for clicking objects or opening conversations.
            auto &routines = game.routines();
            bool ambient = true;
            bool walk = false;
            for (const auto &instruction : program->instructions()) {
                if (instruction.type != script::InstructionType::ACTION) {
                    continue;
                }
                if (instruction.routine < 0 || instruction.routine >= routines.getNumRoutines()) {
                    ambient = false;
                    story = true;
                    break;
                }
                const auto &name = routines.get(instruction.routine).name();
                walk = walk || name == "ActionMoveToObject";
                ambient = ambient && (name == "GetObjectByTag" || name == "GetIsObjectValid" ||
                                      name == "ActionMoveToObject" || name == "AssignCommand");
                story = story || changes.count(name);
                if (story && !ambient) break;
            }
            if (ambient && walk) {
                game.coopScriptAnalysis().ambientWalks.insert(key);
            }
        }
    } catch (const std::exception &) {
        story = true;
    }
    cache[key] = story;
    return story;
}

bool coopTriggerChangesStory(Game &game, const std::string &script) {
    return coopScriptChangesStory(game, script) &&
           !game.coopScriptAnalysis().ambientWalks.count(boost::to_lower_copy(script));
}

std::vector<float> coopWalkableHeightsAt(const Pathfinder &pathfinder, float x, float y) {
    std::vector<float> heights;
    const Uniwalk &uni = pathfinder.uni;
    const glm::vec3 down(0.0f, 0.0f, -1.0f);
    for (const Uniroom &room : uni.rooms) {
        if (x > room.max.x || y > room.max.y || x < room.min.x || y < room.min.y) {
            continue;
        }
        const glm::vec3 top(x, y, room.max.z + 1.0f);
        for (uint32_t i = room.begin; i < room.end && i < uni.faces.size(); ++i) {
            const uint32_t *v = uni.faces[i].vertices;
            glm::vec2 bary(0.0f);
            float distance = 0.0f;
            if (glm::intersectRayTriangle(top, down, uni.vertices[v[0]], uni.vertices[v[1]], uni.vertices[v[2]], bary, distance)) {
                heights.push_back(top.z - distance);
            }
        }
    }
    std::sort(heights.begin(), heights.end());
    // Faces that share an edge both answer for a point on it: one height each.
    heights.erase(std::unique(heights.begin(), heights.end(), [](float a, float b) { return std::fabs(a - b) < 0.01f; }),
                  heights.end());
    return heights;
}

std::optional<glm::vec3> coopWalkTarget(const Pathfinder &pathfinder, const glm::vec3 &from, const glm::vec3 &point) {
    if (pathfinder.uni.regions.empty() || !pathExists(pathfinder, from, from)) {
        return point;
    }
    // (x, y) at the sent height, then on each floor under it, nearest first.
    auto reachableAt = [&](float x, float y) -> std::optional<glm::vec3> {
        glm::vec3 sent(x, y, point.z);
        if (pathExists(pathfinder, from, sent)) {
            return sent;
        }
        auto heights = coopWalkableHeightsAt(pathfinder, x, y);
        std::stable_sort(heights.begin(), heights.end(), [&](float a, float b) {
            return std::fabs(a - point.z) < std::fabs(b - point.z);
        });
        for (float z : heights) {
            glm::vec3 floor(x, y, z);
            if (pathExists(pathfinder, from, floor)) {
                return floor;
            }
        }
        return std::nullopt;
    };
    if (auto hit = reachableAt(point.x, point.y)) {
        return hit;
    }
    for (float radius = kMoveSnapStep; radius <= kCoopMoveSnapRadius + 1e-4f; radius += kMoveSnapStep) {
        for (int i = 0; i < kMoveSnapDirections; ++i) {
            float angle = i * glm::two_pi<float>() / kMoveSnapDirections;
            if (auto hit = reachableAt(point.x + radius * std::sin(angle), point.y + radius * std::cos(angle))) {
                return hit;
            }
        }
    }
    return std::nullopt;
}

bool CoopRateLimiter::allow(uint64_t tick, int tickRate, int perSecond) {
    uint64_t window = static_cast<uint64_t>(std::max(1, tickRate));
    while (!_ticks.empty() && _ticks.front() + window <= tick) {
        _ticks.pop_front();
    }
    if (static_cast<int>(_ticks.size()) >= perSecond) {
        return false;
    }
    _ticks.push_back(tick);
    return true;
}

} // namespace game

} // namespace reone
