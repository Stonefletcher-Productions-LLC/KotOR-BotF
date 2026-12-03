/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstdint>
#include <vector>

namespace reone {

namespace game {

/**
 * KotOR's map "return" button (the Return to Hideout / Ebon Hawk / Transit
 * Back trip). The game data drives the trip itself: opening the menu runs
 * k_sup_guiopen, which calls SetReturnStrref to offer the button (or not) and
 * name it, and pressing it runs k_sup_gohawk, which heals the party, marks the
 * spot it left and starts the base module, or from the base starts the module
 * it came from at that mark (eval/spec/return_trip.md). These are the rules
 * around the script: when the button may be used, and whom the trip heals.
 * Pure functions, unit-tested apart from the game.
 */
namespace returntrip {

// dialog.tlk lines the map shows when it refuses travel (K1).
constexpr int kStrRefUnavailable = 38451;   // "That function is unavailable at this time."
constexpr int kStrRefRejoinParty = 38452;   // "You must rejoin your party first."
constexpr int kStrRefEnemiesNearby = 38462; // "That cannot be done while there are enemies nearby."

/** Why the map's travel (party selection and the return) is refused. */
enum class Refusal {
    None,
    Unescapable, // the area's ARE Unescapable flag (TLK 38451)
    PartyApart,  // a party member is away from the others (TLK 38452)
    EnemiesNear, // a hostile creature sees a party member (TLK 38462)
    NotOffered   // travel is open but the scripts turned the return off ("Transit Disabled": TLK 38451)
};

struct Situation {
    bool unescapable {false};
    bool partyTogether {true};
    bool enemySeesMember {false};
    /** SetReturnStrref's bShow, as the menu's opening script last set it. */
    bool offered {true};
};

/** The map's own order: the area, then the party, then enemies; the offer only matters once travel is open. */
Refusal travelRefusal(const Situation &situation);

/** The return's refusal: travel's, else NotOffered when the scripts turned it off. */
Refusal returnRefusal(const Situation &situation);

/** The TLK line the map shows for a refusal; 0 for none. */
int refusalStrRef(Refusal refusal);

/**
 * Whom the trip heals to full: every party member (k_sup_gohawk heals party
 * indices 0-2) and, in co-op, every player's character that is not one of them
 * (a stand-in). Party members first, each id once, no 0.
 */
std::vector<uint32_t> healTargets(const std::vector<uint32_t> &party, const std::vector<uint32_t> &players);

/** What the co-op host answers a guest's press. */
enum class HostAnswer {
    Start,       // a ready check for the trip starts (or the running one takes the press as Ready)
    HostOnly,    // the host option "Host-only transitions" is on
    Busy,        // the host is in a conversation, a movie, a load or another screen
    Refused      // travel is refused or the return is not offered (returnRefusal)
};

HostAnswer hostAnswer(bool hostOnlyTransitions, bool hostBusy, Refusal refusal);

} // namespace returntrip

} // namespace game

} // namespace reone
