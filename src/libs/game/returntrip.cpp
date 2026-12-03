/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/returntrip.h"

#include <algorithm>

namespace reone {

namespace game {

namespace returntrip {

Refusal travelRefusal(const Situation &situation) {
    if (situation.unescapable) {
        return Refusal::Unescapable;
    }
    if (!situation.partyTogether) {
        return Refusal::PartyApart;
    }
    if (situation.enemySeesMember) {
        return Refusal::EnemiesNear;
    }
    return Refusal::None;
}

Refusal returnRefusal(const Situation &situation) {
    Refusal travel = travelRefusal(situation);
    if (travel != Refusal::None) {
        return travel;
    }
    return situation.offered ? Refusal::None : Refusal::NotOffered;
}

int refusalStrRef(Refusal refusal) {
    switch (refusal) {
    case Refusal::Unescapable:
    case Refusal::NotOffered:
        return kStrRefUnavailable;
    case Refusal::PartyApart:
        return kStrRefRejoinParty;
    case Refusal::EnemiesNear:
        return kStrRefEnemiesNearby;
    default:
        return 0;
    }
}

std::vector<uint32_t> healTargets(const std::vector<uint32_t> &party, const std::vector<uint32_t> &players) {
    std::vector<uint32_t> targets;
    auto add = [&targets](uint32_t id) {
        if (id != 0 && std::find(targets.begin(), targets.end(), id) == targets.end()) {
            targets.push_back(id);
        }
    };
    for (uint32_t id : party) {
        add(id);
    }
    for (uint32_t id : players) {
        add(id);
    }
    return targets;
}

HostAnswer hostAnswer(bool hostOnlyTransitions, bool hostBusy, Refusal refusal) {
    if (hostOnlyTransitions) {
        return HostAnswer::HostOnly;
    }
    if (hostBusy) {
        return HostAnswer::Busy;
    }
    return refusal == Refusal::None ? HostAnswer::Start : HostAnswer::Refused;
}

} // namespace returntrip

} // namespace game

} // namespace reone
