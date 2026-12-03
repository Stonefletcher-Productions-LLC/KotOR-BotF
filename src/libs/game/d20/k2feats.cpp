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

#include "reone/game/d20/k2feats.h"

namespace reone {

namespace game {

namespace k2feats {

// K2 feat.2da rows (the merge keeps K2's indices for them).
static constexpr int kStealthRun = 197;

static bool has(const HasFeat &hasFeat, int feat) {
    return hasFeat && hasFeat(static_cast<FeatType>(feat));
}

FeatType classSkillFeat(SkillType skill) {
    switch (skill) {
    case SkillType::Awareness:
        return static_cast<FeatType>(183);
    case SkillType::ComputerUse:
        return static_cast<FeatType>(184);
    case SkillType::Demolitions:
        return static_cast<FeatType>(185);
    case SkillType::Repair:
        return static_cast<FeatType>(186);
    case SkillType::Security:
        return static_cast<FeatType>(187);
    case SkillType::Stealth:
        return static_cast<FeatType>(188);
    case SkillType::TreatInjury:
        return static_cast<FeatType>(189);
    default:
        return FeatType::Invalid;
    }
}

bool hasStealthRun(const HasFeat &hasFeat) {
    return has(hasFeat, kStealthRun);
}

} // namespace k2feats

} // namespace game

} // namespace reone
