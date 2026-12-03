/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstdint>
#include <string>

namespace reone {

namespace game {

/**
 * Stealth Mode rules (eval/spec/stealth.md). Pure functions, so every rule
 * is unit-tested apart from the game. The numbers the game data states are
 * marked with their source; the rest are engine choices the spec lists.
 */
namespace stealth {

// dialog.tlk lines both games ship (K1 and K2 share these row numbers).
constexpr int kStrRefInCombat = 1452;          // "You cannot enter stealth mode while in combat."
constexpr int kStrRefActivated = 1464;         // "Stealth Mode Activated (Run Disabled)"
constexpr int kStrRefDeactivated = 1465;       // "Stealth Mode Deactivated (Run Enabled)"
constexpr int kStrRefActive = 37253;           // "Stealth mode active." (K2 Stealth Run: running stays on)
constexpr int kStrRefNeedSolo = 37890;         // "To use Stealth, you must turn Solo Mode on. ..."
constexpr int kStrRefSoloOffEndsStealth = 37892; // "Turning off Solo Mode will take you out of Stealth Mode. ..."
constexpr int kStrRefRequirements = 38062;     // "Stealth Mode requires points in the Stealth skill and an equipped stealth field generator."

/// The visual a stealthed creature wears: visualeffects.2da VFX_DUR_STEALTH_FIELD (progfx 1426).
constexpr int kStealthFieldVisual = 8002;

/// baseitems.2da: the stealth units' row label and item type (row 88 in both games).
constexpr const char *kStealthUnitLabel = "Stealth_Unit";
constexpr int kStealthUnitItemType = 44;

/// An item is a stealth unit by its base item row: the label, or the item type when the label is gone.
bool isStealthUnitBaseItem(const std::string &label, int itemType);

/// Why a creature may not enter Stealth Mode now.
enum class Refusal {
    None,
    Unavailable,  // dead, or not a creature that can act
    InCombat,     // TLK 1452
    Requirements, // TLK 38062: no stealth unit equipped, or no paid points in Stealth
    NeedSolo      // TLK 37890: the leader with followers, solo mode off
};

struct EntryInputs {
    bool alive {true};
    bool inCombat {false};
    bool stealthUnitEquipped {false};
    int stealthRanks {0}; // paid points (base skill rank, without ability or item bonuses)
    bool leaderWithFollowers {false}; // the host's leader, with AI party members who would follow
    bool soloMode {false};
};

/**
 * Entry check, in the order the player meets the reasons: combat first,
 * then the unit and the skill (both are named by one TLK line), then solo
 * mode, which the UI offers to turn on.
 */
Refusal entryRefusal(const EntryInputs &inputs);

/// TLK row that explains a refusal, -1 for none.
int refusalStrRef(Refusal refusal);

/// Running while stealthed: only with K2's Stealth Run feat (FEAT_STEALTH_RUN 197).
bool mayRun(bool stealthed, bool hasStealthRunFeat);

/**
 * The area's stealth XP after a detection: lowered by the decrement
 * (ARE StealthXPLoss), never below 0. Only while stealth XP is enabled.
 */
int poolAfterDetection(int current, int decrement, bool enabled);

} // namespace stealth

} // namespace game

} // namespace reone
