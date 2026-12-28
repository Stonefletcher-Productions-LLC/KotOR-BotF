/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

// "Smarter companions" (C13): the snapshot the brain decides on, and the
// actions its decision queues. Behaviour notes: eval/spec/c13_companions.md.

#include "reone/game/companionbrain.h"
#include "reone/game/castspell.h"

#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/followleader.h"
#include "reone/game/action/movetopoint.h"
#include "reone/game/action/usetalentonobject.h"
#include "reone/game/combat.h"
#include "reone/game/coopcontrol_policy.h"
#include "reone/game/coopsession.h"
#include "reone/game/d20/feat.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/spell.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/effect.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/game/talent.h"
#include "reone/system/logutil.h"
#include "reone/system/randomutil.h"

namespace reone {

namespace game {

namespace companion {

namespace {

constexpr float kShortRange = 10.0f;    // an area power with a range this short is centred on the caster
// A mine trigger's half size (upstream trigger.cpp) plus a margin.
constexpr float kMineRadius = 2.0f + 0.5f;
constexpr int kPartyStyleDefensive = 1;
constexpr int kPartyStylePassive = 2;
constexpr int kMaxPrerequisiteDepth = 8;

bool isDroid(const Creature &creature) {
    return creature.racialType() == RacialType::Droid;
}

bool wieldsRanged(const Creature &creature) {
    auto weapon = creature.getEquippedItem(InventorySlots::rightWeapon);
    return weapon && weapon->isRanged();
}

/** The first spell of a power's prerequisite line (Force Armor -> Force Aura). */
int prerequisiteRoot(ISpells &spells, const Spell &spell) {
    int root = static_cast<int>(spell.type);
    const Spell *current = &spell;
    std::shared_ptr<Spell> holder;
    for (int depth = 0; depth < kMaxPrerequisiteDepth && !current->prerequisites.empty(); ++depth) {
        root = static_cast<int>(current->prerequisites.front());
        holder = spells.get(current->prerequisites.front());
        if (!holder) {
            break;
        }
        current = holder.get();
    }
    return root;
}

SpellTraits traitsOf(const Spell &spell, bool fromItem) {
    return describeSpell(spell.category, spell.hostile, fromItem, spell.label, spell.itemTargeting, spell.maxCR);
}

std::string familyOf(ISpells &spells, const Spell &spell, const SpellTraits &traits) {
    return spellFamily(traits, spell.label, prerequisiteRoot(spells, spell));
}

bool isDisabled(const Creature &creature) {
    for (EffectType type : {EffectType::Stunned, EffectType::Paralyze, EffectType::DroidStun,
                            EffectType::Horrified, EffectType::Entangle, EffectType::Sleep,
                            EffectType::Dazed, EffectType::Choke, EffectType::CutSceneStunned,
                            EffectType::CutSceneParalyze, EffectType::CutSceneHorrified}) {
        if (creature.hasEffect(type)) {
            return true;
        }
    }
    return false;
}

void fillActor(Actor &actor, const Creature &creature, ISpells &spells) {
    actor.id = creature.id();
    actor.position = creature.position();
    actor.hitPoints = creature.currentHitPoints();
    actor.maxHitPoints = creature.maxHitPoints();
    actor.droid = isDroid(creature);
    actor.ranged = wieldsRanged(creature);
    actor.level = std::max(1, creature.attributes().getAggregateLevel());
    actor.boss = creature.plotFlag() || creature.isMinOneHP();
    auto target = creature.getAttackTarget();
    actor.target = target ? target->id() : 0;
    for (const auto &effect : creature.effects()) {
        if (effect.spellId != std::numeric_limits<uint32_t>::max()) {
            actor.activeSpells.push_back(static_cast<int>(effect.spellId));
        }
    }
    std::sort(actor.activeSpells.begin(), actor.activeSpells.end());
    actor.activeSpells.erase(std::unique(actor.activeSpells.begin(), actor.activeSpells.end()), actor.activeSpells.end());
    for (int id : actor.activeSpells) {
        auto spell = spells.get(static_cast<SpellType>(id));
        if (spell) {
            actor.activeFamilies.push_back(familyOf(spells, *spell, traitsOf(*spell, isItemLabel(spell->label))));
        }
    }
    std::sort(actor.activeFamilies.begin(), actor.activeFamilies.end());
    actor.activeFamilies.erase(std::unique(actor.activeFamilies.begin(), actor.activeFamilies.end()), actor.activeFamilies.end());
    if (creature.effects().empty()) {
        return;
    }
    actor.disabled = isDisabled(creature);
    actor.poisoned = creature.hasEffect(EffectType::Poison);
    actor.shielded = creature.hasEffect(EffectType::ForceShield);
    actor.forceResistant = creature.hasEffect(EffectType::ForceResistanceIncrease);
    actor.immuneStun = creature.hasEffectImmunity(ImmunityType::Stun) ||
                       creature.hasEffectImmunity(ImmunityType::Paralysis) ||
                       creature.hasEffectImmunity(ImmunityType::MindSpells);
    actor.immunePoison = creature.hasEffectImmunity(ImmunityType::Poison);
}

void classifyCaster(Actor &actor, const Creature &creature, ISpells &spells) {
    for (SpellType type : creature.attributes().spells()) {
        auto spell = spells.get(type);
        if (!spell) {
            continue;
        }
        actor.caster = true;
        if (!spell->hostile && ((spell->category >> 8) & 0x4)) {
            actor.healer = true;
        }
    }
}

std::optional<Talent> spellTalent(const Creature &creature, ISpells &spells, const Spell &spell, const Item *item) {
    SpellTraits traits = traitsOf(spell, item != nullptr);
    if (!traits.role) {
        return std::nullopt;
    }
    Talent talent;
    talent.role = *traits.role;
    talent.type = TalentType::Spell;
    talent.id = static_cast<int>(spell.type);
    talent.item = item ? item->id() : 0;
    talent.forceCost = item ? 0 : creature.adjustedSpellForcePointCost(spell, true);
    talent.exclusion = spell.exclusion;
    talent.rank = spell.maxCR;
    talent.itemKind = traits.itemKind;
    talent.grenade = traits.grenade;
    talent.effects = traits.effects;
    talent.rare = traits.rare;
    talent.droidItem = traits.droidItem;
    talent.family = familyOf(spells, spell, traits);
    talent.value = item ? static_cast<int>(item->templateCost()) : 0;
    bool area = ((spell.category >> 12) & 0xf) == 2;
    switch (talent.role) {
    case TalentRole::Heal:
    case TalentRole::Buff:
    case TalentRole::Cure:
        if (item) {
            talent.selfOnly = true; // stims and shields on oneself; kits on whoever is matched
        } else if (area) {
            talent.onCaster = true;
            talent.radius = kAreaHealRadius;
        } else if (spell.range <= 0.0f) {
            talent.selfOnly = true;
        }
        break;
    case TalentRole::AttackArea:
        talent.onCaster = spell.range > 0.0f && spell.range <= kShortRange;
        talent.radius = kAreaPowerRadius;
        break;
    case TalentRole::Grenade:
        talent.radius = traits.radius > 0.0f ? traits.radius : kGrenadeRadius;
        break;
    default:
        break;
    }
    return talent;
}

/**
 * The talents of a companion: known powers it can afford, the usable items
 * it carries or the party shares, and its attack feats. A co-op guest in
 * Free Mode draws only on its own pack; everyone else on the shared party
 * inventory too. Plot items are never offered, and a droid's utilities and
 * shields only from its own equipment slots.
 */
void collectTalents(CompanionView &view, Game &game, const Creature &creature, ServicesView &services) {
    auto &spells = services.game.spells;
    for (SpellType type : creature.attributes().spells()) {
        auto spell = spells.get(type);
        if (!spell || !creature.canPaySpellForcePointCost(*spell)) {
            continue;
        }
        if (auto talent = spellTalent(creature, spells, *spell, nullptr)) {
            view.talents.push_back(*talent);
        }
    }
    std::map<int, size_t> itemTalent; // spell id -> index in view.talents
    std::set<int> skipped;
    auto offerItem = [&](const std::shared_ptr<Item> &item, bool equipped) {
        // Same three-second combat cooldown as manual use. Item effects
        // need not carry a spell id while their script is still resolving.
        if (creature.isItemUseCoolingDown()) {
            return;
        }
        auto type = item ? item->activateSpell() : std::nullopt;
        // A cached activation spell can outlive its charges or an upgrade.
        // Check each copy before pooling it with the other usable items.
        if (!type || item->plotFlag() || item->itemType() == Item::kSecuritySpikeItemType ||
            !item->spellProperty(*type)) {
            return;
        }
        auto usableFromSlot = [equipped](const Talent &talent) {
            return equipped || (!talent.droidItem && talent.itemKind != ItemKind::Shield);
        };
        int id = static_cast<int>(*type);
        if (auto found = itemTalent.find(id); found != itemTalent.end()) {
            auto &talent = view.talents[found->second];
            if (usableFromSlot(talent)) {
                talent.count += std::max(1, item->stackSize());
            }
            return;
        }
        if (skipped.count(id)) {
            return;
        }
        auto spell = spells.get(*type);
        if (!spell) {
            return;
        }
        auto talent = spellTalent(creature, spells, *spell, item.get());
        if (!talent || !usableFromSlot(*talent)) {
            skipped.insert(id);
            return;
        }
        talent->count = std::max(1, item->stackSize());
        itemTalent.emplace(id, view.talents.size());
        view.talents.push_back(*talent);
    };
    for (const auto &[slot, item] : creature.equipment()) {
        offerItem(item, true);
    }
    for (const auto &item : creature.items()) {
        offerItem(item, false);
    }
    auto *coop = game.coop();
    bool ownPackOnly = coop && coop->freeMode() && coop->isPlayerControlled(creature.id());
    // A party member's pack is the shared party inventory the player holds.
    auto owner = ownPackOnly ? nullptr : game.party().sharedItemHolder(creature);
    if (owner) {
        for (const auto &item : owner->items()) {
            offerItem(item, false);
        }
    }
    auto &feats = services.game.feats;
    auto attackFeats = selectAttackFeats(
        creature.attributes().feats(), view.self.ranged,
        [&feats](FeatType type) { return feats.get(type); });
    for (FeatType type : attackFeats) {
        auto feat = feats.get(type);
        if (!feat || feat->category == 0) {
            continue;
        }
        Talent talent;
        talent.role = TalentRole::AttackFeat;
        talent.type = TalentType::Feat;
        talent.id = static_cast<int>(type);
        talent.rangedFeat = feat->useType == 1;
        talent.rank = feat->maxCR;
        view.talents.push_back(talent);
    }
}

void collectHazards(CompanionView &view, Game &game, const Creature &creature, Area &area) {
    for (const auto &object : area.getObjectsByType(ObjectType::Trigger)) {
        auto trigger = std::static_pointer_cast<Trigger>(object);
        if (!trigger->isTrap() || !(trigger->isTrapDetectedByParty() || trigger->isTrapDetectedBy(creature))) {
            continue;
        }
        if (game.party().isMember(trigger->trapCreatorId())) {
            continue; // the party's own mines
        }
        view.hazards.push_back(Hazard {trigger->trapCenter(), kMineRadius});
    }
    // Area-effect clouds are not simulated as objects yet; the brain takes
    // them as hazards once they are.
}

bool partyMemberId(Game &game, uint32_t id) {
    for (const auto &member : game.party().members()) {
        if (member.creature && member.creature->id() == id) {
            return true;
        }
    }
    return false;
}

/**
 * What the rest of the party is about to do this round: the items queued
 * in their casts, and who they are giving a kit or cure to. Two companions
 * deciding in one round then do not both reach for the last shield, or
 * both medpac the same ally.
 */
void collectClaims(CompanionView &view, Game &game, ISpells &spells) {
    for (const auto &ally : view.allies) {
        auto other = game.getObjectById<Creature>(ally.id);
        if (!other) {
            continue;
        }
        for (const auto &action : other->actions()) {
            const CastSpellAtObjectAction *cast = nullptr;
            if (auto use = dyn_cast<UseTalentOnObjectAction>(action.get())) {
                cast = use->subAction() ? dyn_cast<CastSpellAtObjectAction>(use->subAction().get()) : nullptr;
            } else {
                cast = dyn_cast<CastSpellAtObjectAction>(action.get());
            }
            if (!cast || !cast->item() || !*cast->item()) {
                continue;
            }
            view.claimedItems.push_back((*cast->item())->id());
            const auto &spell = cast->spell();
            if (spell && cast->target() && !spell->hostile) {
                auto traits = traitsOf(*spell, true);
                if (traits.role == TalentRole::Heal || traits.role == TalentRole::Cure) {
                    view.tended.push_back(cast->target()->id());
                }
            }
        }
    }
    for (auto *ids : {&view.claimedItems, &view.tended}) {
        std::sort(ids->begin(), ids->end());
        ids->erase(std::unique(ids->begin(), ids->end()), ids->end());
    }
}

/** A medpac, kit or anti-toxin given to someone else: the retail script treats OBJECT_SELF. */
bool givenItem(const Decision &decision, uint32_t self) {
    return decision.talent.item != 0 && decision.target != self &&
           (decision.talent.role == TalentRole::Heal || decision.talent.role == TalentRole::Cure);
}

} // namespace

bool usesBrain(Game &game, const Creature &creature) {
    // The rule is the control policy's (coopcontrol::mayBrainAct).
    auto facts = coopcontrol::observe(game, creature);
    facts.genericRoundScript = isGenericCombatScript(creature.getOnEndRound());
    facts.partyMember = partyMemberId(game, creature.id());
    // When a guest switches to their companion the guest main is a puppet,
    // outside Party, with no heartbeat or generic round script to drive it.
    auto *coop = game.coop();
    if (!facts.partyMember && !facts.guestControlled && creature.isPuppet() &&
        coop && coop->pairedFollowLeader(creature.id())) {
        facts.partyMember = true;
        facts.genericRoundScript = facts.genericRoundScript || creature.getOnEndRound().empty();
    }
    return coopcontrol::mayBrainAct(facts, coopcontrol::observeWorld(game));
}

void runCompanionBrainRound(Game &game, Creature &creature, uint32_t visibleAttacker) {
    // Never replace a swing that has left the ordinary action queue but
    // still has impacts to deliver through the combat round.
    if (game.combat().awaitsRoundEnd(creature, std::nullopt)) {
        return;
    }
    auto &services = game.services();
    auto &spells = services.game.spells;
    auto module = game.module();
    auto area = module ? module->area() : nullptr;
    if (!area) {
        return;
    }
    CompanionView view;
    fillActor(view.self, creature, spells);
    view.forcePoints = creature.currentForce();
    view.stealthed = creature.isStealthed() || creature.hasEffect(EffectType::Invisibility) ||
                     creature.hasEffect(EffectType::ImprovedInvisibility);
    int style = game.party().aiStyle();
    view.hold = game.party().isSoloMode() || style == kPartyStyleDefensive;
    view.passive = style == kPartyStylePassive;
    // Ours (dropped from upstream's creature): the right-hand weapon's
    // range, at least the default melee range.
    view.attackRange = 2.0f;
    if (auto weapon = creature.getEquippedItem(InventorySlots::rightWeapon); weapon && weapon->attackRange() > view.attackRange) {
        view.attackRange = weapon->attackRange();
    }
    if (auto weapon = creature.getEquippedItem(InventorySlots::rightWeapon); weapon && weapon->isRanged()) {
        view.preferredDistance = weapon->preferredAttackDistance();
    }
    view.mayReposition = !creature.brainRepositioned();
    auto *coop = game.coop();
    view.reserveGrenadesForPlayers = coop && (coop->isHost() || coop->isClient());
    auto partner = coop ? coop->pairedFollowLeader(creature.id()) : nullptr;
    auto leader = partner ? partner : game.party().getLeader();
    if (leader) {
        view.leaderPosition = leader->position();
        auto target = leader->getAttackTarget();
        view.leaderTarget = target ? target->id() : leader->getAttemptedAttackTarget();
    } else {
        view.leaderPosition = creature.position();
    }
    view.followLeader = followsLeaderWithoutTarget(
        game.party().isInCombat() || (partner && partner->isInCombat()), game.party().isSoloMode(),
        partner || coopcontrol::mayFollowLeader(coopcontrol::observe(game, creature)), leader && leader.get() != &creature);

    auto guest = coop ? coop->pairedGuestMain() : nullptr;
    auto attackTarget = [](const Creature &actor) {
        auto target = actor.getAttackTarget();
        return target ? target->id() : actor.getAttemptedAttackTarget();
    };
    std::set<uint32_t> partyTargets;
    if (guest) {
        partyTargets.insert(attackTarget(creature));
    }
    auto addAlly = [&](const std::shared_ptr<Creature> &ally) {
        if (!ally || ally->id() == creature.id()) {
            return;
        }
        if (ally->isDead() || ally->isTemporarilyDead()) { // upstream: a downed member is not isDead
            ++view.partyDown;
            return;
        }
        if (guest) {
            partyTargets.insert(attackTarget(*ally));
        }
        Actor actor;
        fillActor(actor, *ally, spells);
        view.allies.push_back(std::move(actor));
    };
    for (const auto &member : game.party().members()) {
        addAlly(member.creature);
    }
    // The guest's main character lives outside the story party. All
    // companions need its position and health for friendly fire and aid,
    // even when they follow the host or the guest controls a companion.
    if (guest && !game.party().isMember(*guest) && guest->sharesSpatialArea(creature)) {
        addAlly(guest);
    }
    std::sort(view.allies.begin(), view.allies.end(), [](const Actor &a, const Actor &b) { return a.id < b.id; });

    // Enemies the companion or its leader sees.
    std::set<uint32_t> known;
    if (visibleAttacker != 0) {
        known.insert(visibleAttacker);
    }
    for (const Creature *observer : {&creature, leader.get()}) {
        if (!observer) {
            continue;
        }
        for (const auto &[id, reference] : observer->perception().seen) {
            known.insert(id);
        }
    }
    const float knownRange = knownEnemyRange(game.party().isInCombat() || visibleAttacker != 0, game.party().isSoloMode());
    for (uint32_t id : known) {
        auto other = game.getObjectById<Creature>(id);
        if (!other || other->isDead() || !services.game.reputes.getIsEnemy(creature, *other)) {
            continue;
        }
        if (glm::distance(other->position(), creature.position()) > knownRange) {
            continue;
        }
        // Keep the same encounter when the paired follower switches from
        // idle engagement to its own tactics, including its leader's sightings.
        if (guest) {
            const auto victim = attackTarget(*other);
            const bool attackingParty = victim == creature.id() || std::any_of(view.allies.begin(), view.allies.end(),
                [victim](const Actor &ally) { return victim == ally.id; });
            if ((!attackingParty && !partyTargets.count(id)) || other->isTemporarilyDead() || other->isStageProp() ||
                !other->sharesSpatialArea(creature) || creature.perception().isInvisible(id) ||
                (other->isStealthed() && !creature.perception().sees(id)) || !area->isObjectSeen(creature, *other)) {
                continue;
            }
        }
        Actor actor;
        fillActor(actor, *other, spells);
        classifyCaster(actor, *other, spells);
        view.enemies.push_back(std::move(actor));
    }
    collectTalents(view, game, creature, services);
    collectHazards(view, game, creature, *area);
    collectClaims(view, game, spells);

    Decision decision = decide(view, [](int min, int max) {
        return gameplayRandom().uniformInt(min, max);
    });
    creature.setBrainRepositioned(decision.moveFirst.has_value());

    // Only ever printed with the option on.
    info(LogChannel::Global, "Companion brain: %s -> %s target=%u talent=%d move=%d hp=%d/%d talents=%u allies=%u enemies=%u",
         creature.tag(), decision.reason, decision.target,
         (decision.kind == DecisionKind::TalentOnObject ? decision.talent.id : -1),
         (decision.moveFirst ? 1 : 0), view.self.hitPoints, view.self.maxHitPoints,
         view.talents.size(), view.allies.size(), view.enemies.size());
    if (decision.kind == DecisionKind::None && !decision.moveFirst) {
        return;
    }
    creature.setBrainFollowBack(decision.kind == DecisionKind::FollowLeader);
    if (decision.kind == DecisionKind::FollowLeader) {
        // Retail k_ai_master: ClearAllActions, then ActionFollowLeader. A
        // follow already under way is left to run.
        auto current = creature.getCurrentAction();
        if (current && current->type() == ActionType::FollowLeader) {
            return;
        }
        creature.clearAllActions();
        creature.addAction(game.newAction<FollowLeaderAction>());
        return;
    }
    creature.clearAllActions();
    if (decision.moveFirst) {
        creature.addAction(game.newAction<MoveToPointAction>(*decision.moveFirst));
    }
    auto target = decision.target != 0 ? game.getObjectById(decision.target) : nullptr;
    switch (decision.kind) {
    case DecisionKind::Attack:
        if (target) {
            creature.addAction(game.newAction<AttackObjectAction>(target));
        }
        break;
    case DecisionKind::TalentOnObject:
        if (!target) {
            break;
        }
        if (givenItem(decision, creature.id())) {
            // The companion walks to the ally and uses the item through
            // upstream's item use (the item's own property, the ally's spot
            // as the command location, as Game::useMenuItem gives a party
            // item on another member). The retail item script (k_sup_healing)
            // heals or cures OBJECT_SELF, so the impact runs as the ally.
            auto spell = spells.get(static_cast<SpellType>(decision.talent.id));
            auto item = game.getObjectById<Item>(decision.talent.item);
            auto property = item && spell ? item->spellProperty(spell->type) : std::nullopt;
            if (spell && item && property) {
                auto cast = game.newAction<CastSpellAtObjectAction>(
                    std::move(spell), target, std::optional<std::shared_ptr<Item>>(item), /*cheat=*/false,
                    ProjectilePathType::Default, /*instantSpell=*/false, property);
                cast->setCommandLocation(menuItemLocation(creature, *target));
                cast->setImpactCaller(target->id());
                creature.addAction(std::move(cast));
            }
            break;
        }
        {
            auto talent = decision.talent.item != 0
                              ? std::make_shared<game::Talent>(decision.talent.type, decision.talent.id, 0, decision.talent.item)
                              : std::make_shared<game::Talent>(decision.talent.type, decision.talent.id);
            creature.addAction(game.newAction<UseTalentOnObjectAction>(std::move(talent), std::move(target), creature));
        }
        break;
    default:
        break;
    }
}

} // namespace companion

} // namespace game

} // namespace reone
