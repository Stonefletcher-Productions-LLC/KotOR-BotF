/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <glm/vec2.hpp>

#include "reone/game/types.h"

namespace reone {

namespace game {

class Creature;
class Game;

/** Whether the leader's loss of command indicates a scene for other players. */
bool coopLeaderHeldForScene(const Creature &leader);

/**
 * Co-op stand-ins (CO-OP_DESIGN.md item 12, eval/spec/coop_standins.md).
 *
 * When the story leaves a player without a companion (a solo section, or
 * the story takes theirs away), the host gives that player a stand-in: a
 * copy of the character the party is down to. It is a follower outside the
 * party table, as K2's puppets are, so scripts that count or check the
 * party still see the solo character alone.
 */

/** What stand-ins do in a section. */
enum class CoopStandInRule {
    Play, // stand-ins spawn beside the solo character and fight
    Watch // no stand-ins: the player watches until a companion is free
};

struct CoopStandInSection {
    const char *module; // module resref, lower case
    CoopStandInRule rule;
    const char *reason;
    // The duel ring of a hub (Taris Upper City cantina): only the refereed
    // fight is one-on-one, inside a ring the party cannot walk into. Watch
    // keeps stand-ins out of the whole module; a Paired Mode guest's own
    // character plays the hub and stays outside the ring for the duel.
    bool ring {false};
};

/** The per-section rules table (sections not listed play). */
const std::vector<CoopStandInSection> &coopStandInSections();

/** The rule for a module; Play when the module is not listed. */
CoopStandInRule coopStandInRule(const std::string &module);

const char *coopStandInRuleName(CoopStandInRule rule);

/** Is the module a hub whose Watch rule is for its duel ring only (CoopStandInSection::ring)? */
bool coopStandInDuelRing(const std::string &module);

/**
 * The policy point for a story-solo section: what a guest plays while a script
 * has handed the host's control to another character (SwitchPlayerCharacter:
 * K1's T3-M4 escape on the Leviathan, K2's T3 prologue). The guest is never
 * given the character the host now controls (CoopSession::hostUpdateSlots).
 *
 * Watch (the safe default until the owner rules otherwise): no stand-in; the
 * guest has no character of its own and watches, following the host's
 * character. A companion the script puts in the party is still handed out.
 * Play: a stand-in, a copy of the character in control, joins it.
 */
CoopStandInRule coopSwitchedControlRule();

/**
 * Template field of a stand-in: "@standin:<appearance>:<gender>:<source host id>",
 * and since protocol 12 ":<template>" after it when the stand-in was built from
 * a creature template (a companion copy, a character of the place).
 */
constexpr const char *kStandInPrefix = "@standin:";

std::string coopStandInResRef(int appearance, int gender, uint32_t sourceHostId, const std::string &templ = std::string());

/** False for anything that is not a well-formed stand-in template field. */
bool parseCoopStandInResRef(const std::string &resref, int &appearance, int &gender, uint32_t &sourceHostId,
                            std::string *templ = nullptr);

/** A creature template name as the template field carries it: 1-16 of a-z, 0-9 and _. */
bool isCoopTemplateName(const std::string &templ);

/**
 * Template fields only a host from before John Shepard's removal sends (the
 * wire is unchanged, protocol 27): his ambient cameo, which a client ignores,
 * and the Story Mode generic character, which a client builds as a plain
 * stand-in of the player with the look the host sends.
 */
constexpr const char *kRetiredCoopCameoTemplate = "coop_shepard_cam";
constexpr const char *kRetiredCoopShepardTemplate = "coop_shepard";

/** Whether the stand-in template field is an older host's John Shepard cameo. */
bool isRetiredCoopCameoResRef(const std::string &resref);

/** The name tag of a stand-in built from a template: "HK-47 (John)". */
std::string coopStandInLabel(const std::string &creatureName, const std::string &playerName);

/**
 * Where to try placing stand-in number index (0 for the first player's)
 * beside a solo character facing the given way: offsets in metres, best
 * first, behind and to the side so the stand-in never blocks the way ahead.
 */
std::vector<glm::vec2> coopStandInOffsets(float facing, int index);

/**
 * How far a point on the ground is from an outline on the ground (world xy,
 * in vertex order): 0 inside it, else the distance to its nearest edge.
 * Heights are left out on purpose: an exit on a ramp lies above the floor a
 * creature stands on in front of it.
 */
float coopDistanceToOutline(const std::vector<glm::vec2> &outline, const glm::vec2 &point);

/**
 * How far from an exit a stand-in or a guest's character is placed: the
 * circumradius of the hexagon a walker goes round a creature by
 * (Creature::plotPathAroundCreature, both personal spaces and
 * kAvoidanceSpace from its centre to each edge). A walk into the exit that
 * ends within it ends at the creature, short of the exit.
 */
float coopExitClearance(float placedSpace, float leaderSpace);

/** What is known of a spot offered for a stand-in or a guest's character. */
struct CoopSpotFacts {
    bool landed {false};        // Area::landObject found ground for it
    bool insideExit {false};    // inside an exit (Trigger::isIn)
    float exitDistance {1e9f};  // to the nearest exit's outline on the ground (coopDistanceToOutline)
};

/**
 * Which of the spots offered, best first, a stand-in or a guest's character
 * takes: the first that landed and keeps the clearance from every exit; else
 * the first that landed outside every exit; else none (-1: the leader's own
 * spot). A spot by an exit's mouth stands between the party and the exit, as
 * a stand-in on the Ebon Hawk's ramp foot held the leader short of
 * ebn12_ebonexit for good (co-op side gate tat_worthy).
 */
int coopPickPlacementSpot(const std::vector<CoopSpotFacts> &spots, float clearance);

} // namespace game

} // namespace reone
