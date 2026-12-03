/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "reone/game/d20/attributes.h"
#include "reone/game/d20/skills.h"
#include "reone/game/types.h"

namespace reone {

namespace game {

class Creature;
class CreatureClass;
class Game;
class IFeats;
class ISpells;

/**
 * Automatic level-ups (eval/spec/companion_standins.md, "Auto-level").
 *
 * K1 has no scripted level-up for party members: the level-up screens'
 * Recommended buttons and the "Auto Level Up" gameplay option both take the
 * picks the class data orders. This is that routine, with no screen:
 *
 * - every fourth level one ability point, to classes.2da primaryabil (else
 *   the ability the class's default spread favours most);
 * - skill points max(1, (skillpointbase + INT modifier) / 2), spent in the
 *   order of skills.2da <skillstable>_reco, class skills at one point a rank
 *   and others at two, ranks capped at level + 3 (half for cross-class);
 * - as many feats as featgain.2da <featgain>_reg grants for the new class
 *   level, in the order of feat.2da <featstable>_recom, each a candidate
 *   given the ones before;
 * - as many powers as classpowergain.2da grants, in the order of spells.2da
 *   light_recom (dark_recom for a dark-side character);
 * - then the class level itself, the feats the class grants at it
 *   (feat.2da <featstable>_granted), the hit die and the force die.
 *
 * The picks are deterministic: the same attributes give the same level.
 */
struct AutoLevelPicks {
    ClassType clazz {ClassType::Invalid};
    int ability {-1};                // Ability raised by one, -1 for none
    std::map<SkillType, int> skills; // ranks added
    int skillPoints {0};             // points the level had
    int skillPointsLeft {0};         // points no recommended skill could take
    int featChoices {0};
    std::vector<FeatType> feats;
    int powerChoices {0};
    std::vector<SpellType> powers;
};

/** The ability a class raises every fourth level. */
Ability autoLevelAbility(const CreatureClass &clazz);

/**
 * The next level's picks in the class, from attributes before the level. A
 * feat.2da or spells.2da row \p hiddenRow answers true for is never picked:
 * autoLevelCreature passes Game::hidesK2Row, as the level-up screens hide the
 * K2 merge's rows with k2_content_in_k1 off.
 */
AutoLevelPicks autoLevelPicks(
    const IFeats &feats,
    const ISpells &spells,
    const CreatureClass &clazz,
    const CreatureAttributes &attributes,
    bool darkSide,
    const std::function<bool(const std::string &, int)> &hiddenRow = {});

/** The attributes after the level the picks make (the class level added, its granted feats). */
CreatureAttributes applyAutoLevelPicks(
    CreatureClass &clazz,
    const CreatureAttributes &attributes,
    const AutoLevelPicks &picks);

/**
 * Levels a creature up in its effective class until its level reaches
 * targetLevel, as the level-up screen's finish does (hit die, force die).
 * Returns the levels added.
 */
/**
 * Upstream's refusals (#584, #591) for a creature levelled automatically, as
 * an autoLevelPicks hiddenRow answer: a "skills" row the creature may not
 * raise (canRaiseSkill), a "spells" row it is kept from (ISpells::isPickDenied
 * unless it levels as the player character).
 */
bool autoLevelRefuses(const ISkills &skills, const LevellingCreature &creature, bool tsl, const std::string &table, int row);

int autoLevelCreature(Game &game, Creature &creature, int targetLevel);

/**
 * Every companion in the party with a level pending takes it (and any further
 * ones) by our routine; the player character still levels through the
 * screen. Returns the levels added. Options > Gameplay > Auto Level Up NPCs
 * (CB_LEVELUP) now runs upstream's Party::levelUpByItself instead; this stays
 * for tests of the routine.
 */
int autoLevelPartyCompanions(Game &game);

} // namespace game

} // namespace reone
