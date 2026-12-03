/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/stealth.h"

#include <algorithm>
#include <cmath>

#include <boost/algorithm/string.hpp>

namespace reone {

namespace game {

namespace stealth {

bool isStealthUnitBaseItem(const std::string &label, int itemType) {
    if (!label.empty()) {
        return boost::iequals(label, kStealthUnitLabel);
    }
    return itemType == kStealthUnitItemType;
}

Refusal entryRefusal(const EntryInputs &inputs) {
    if (!inputs.alive) {
        return Refusal::Unavailable;
    }
    if (inputs.inCombat) {
        return Refusal::InCombat;
    }
    if (!inputs.stealthUnitEquipped || inputs.stealthRanks <= 0) {
        return Refusal::Requirements;
    }
    if (inputs.leaderWithFollowers && !inputs.soloMode) {
        return Refusal::NeedSolo;
    }
    return Refusal::None;
}

int refusalStrRef(Refusal refusal) {
    switch (refusal) {
    case Refusal::InCombat:
        return kStrRefInCombat;
    case Refusal::Requirements:
        return kStrRefRequirements;
    case Refusal::NeedSolo:
        return kStrRefNeedSolo;
    default:
        return -1;
    }
}

bool mayRun(bool stealthed, bool hasStealthRunFeat) {
    return !stealthed || hasStealthRunFeat;
}

int poolAfterDetection(int current, int decrement, bool enabled) {
    if (!enabled) {
        return current;
    }
    return std::max(0, current - std::max(0, decrement));
}

} // namespace stealth

} // namespace game

} // namespace reone
