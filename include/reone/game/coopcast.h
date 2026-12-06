/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "reone/game/types.h"

namespace reone {

namespace game {

/**
 * Who a Story Mode guest plays when no companion of the party is free
 * (eval/spec/companion_standins.md). The host decides, for each guest, once
 * per module visit:
 *
 * 1. a real companion of the party nobody controls: the slot system
 *    (CoopSession::hostUpdateSlots) hands it over, as before;
 * 2. a copy of a roster companion who plausibly fits the area: never one
 *    present in the module as an NPC, already in the party, played by another
 *    guest, or whose story clashes with the place (the clash table);
 *    preferring a role the party lacks;
 * 3. else (no companion fits, or no table entry: K2, or a module the tables
 *    do not know) a copy of the solo character, as stand-ins were before.
 *
 * Owner 2026-12-06: the generic character John Shepard was removed; where he
 * stood in (the Endar Spire, a planet whose companions are all taken) the
 * guest plays the copy of the solo character.
 *
 * The tables name template resrefs only; the templates are read from the
 * player's install when the stand-in is built.
 */

/** What a party member is good for (classes.2da row). */
enum class CoopPartyRole {
    Tank,   // soldier, Jedi Guardian, combat droid: takes the hits
    Caster, // Jedi Consular and Sentinel: the Force
    Scout   // scout, scoundrel, expert droid: security, computers, repair
};

const char *coopPartyRoleName(CoopPartyRole role);

CoopPartyRole coopClassRole(ClassType clazz);

enum class CoopCastKind {
    None,    // no decision yet
    Copy,    // a copy of a roster companion
    Clone    // a copy of the solo character (no companion fits, or no table entry)
};

const char *coopCastKindName(CoopCastKind kind);

/** One K1 companion. */
struct CoopRosterEntry {
    int npc;               // party table row (AddAvailableNPCByTemplate)
    const char *templ;     // the companion's template
    const char *name;      // first name, as FirstName holds it
    const char *key;       // lower-case fragment of the tags/templates of its NPC versions in modules
    ClassType clazz;       // the template's class
    // Gear its template lacks that the companion carries in play (equipped
    // only into an empty slot): the slot and the item template.
    int kitSlot;
    const char *kitItem;
};

const std::vector<CoopRosterEntry> &coopRoster();
const CoopRosterEntry *coopRosterEntry(int npc);

/** The companions who fit a planet, in preference order, and its gear tier. */
struct CoopPlanet {
    const char *prefix; // module resref prefix, lower case
    const char *name;
    int tier;           // 0 Endar Spire and Taris .. 3 the end game
    std::vector<int> companions;
};

const std::vector<CoopPlanet> &coopPlanets();
const CoopPlanet *coopPlanetFor(const std::string &module);

/**
 * A companion whose story clashes with modules starting with prefix: always
 * (global empty), or while the global boolean has the given value.
 */
struct CoopClash {
    int npc;
    const char *prefix;
    const char *global;
    bool value;
    const char *reason;
};

const std::vector<CoopClash> &coopClashes();

/** What the host knows when it decides. */
struct CoopCastInput {
    std::string module;
    std::set<int> partyNpcs;    // companions in the party now
    std::set<int> takenNpcs;    // copies other guests play
    std::set<int> presentNpcs;  // companions present in the module as NPCs
    std::set<CoopPartyRole> partyRoles; // roles of the party and the other guests' characters
    std::function<bool(const std::string &)> globalBoolean;
};

struct CoopCastChoice {
    CoopCastKind kind {CoopCastKind::None};
    int npc {-1};
    std::string templ; // the companion's template
    std::string name;  // the companion's name
    const char *planet {nullptr};
    ClassType clazz {ClassType::Invalid};
    CoopPartyRole role {CoopPartyRole::Tank};
    int tier {0};
    std::string reason;
    std::vector<std::pair<std::string, std::string>> skipped; // companion, why not
};

/** Why a roster companion cannot be copied here, or empty when it can. */
std::string coopCopyExclusion(const CoopCastInput &input, int npc);

/** The decision for one guest (steps 2-3 above). Deterministic. */
CoopCastChoice chooseCoopCast(const CoopCastInput &input);

/**
 * Gear tiers: for a base item type, the item template at each tier. An item
 * of a listed template below the planet's tier is swapped for the tier's
 * one; items the table does not list are kept.
 */
struct CoopGearLine {
    int baseItem; // baseitems.2da row
    const char *label;
    std::vector<const char *> tiers;
};

const std::vector<CoopGearLine> &coopGearLines();

/** The template to wear instead of current at the tier, or empty to keep it. */
std::string coopTieredItem(int baseItem, const std::string &current, int tier);

} // namespace game

} // namespace reone
