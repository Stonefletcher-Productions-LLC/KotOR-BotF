/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#pragma once

#include <algorithm>

namespace reone {

namespace game {

/**
 * Fork override (eval/spec/regeneration.md, owner decision 2026-09-24; diverges from upstream #357 on purpose):
 * K1's regeneration.2da has healthregen 0.0 in both rows, which read literally switches K1 hit point
 * regeneration off. Where the table is zero, K1 regenerates as K2 does: (base + 0.3 * CON modifier + 0.1 *
 * healing skill) / 6 hit points per second, base 1.0 out of combat and 0.0 in combat (CON 14, Treat Injury 4:
 * 0.333 HP/s). The --regen-rate option scales the out-of-combat rate only. Never negative.
 */
inline float k1FallbackHitPointsPerSecond(bool inCombat, int constitutionModifier, int healingSkill, float regenRate) {
    constexpr float kOutOfCombatBase = 1.0f;
    constexpr float kInCombatBase = 0.0f;
    constexpr float kConstitutionBonus = 0.3f;
    constexpr float kSkillBonus = 0.1f;
    constexpr float kSecondsPerHitPoint = 6.0f;
    float base = (inCombat ? kInCombatBase : kOutOfCombatBase) + kConstitutionBonus * static_cast<float>(constitutionModifier) +
                 kSkillBonus * static_cast<float>(healingSkill);
    if (!inCombat) {
        base *= regenRate;
    }
    return std::max(0.0f, base / kSecondsPerHitPoint);
}

} // namespace game

} // namespace reone
