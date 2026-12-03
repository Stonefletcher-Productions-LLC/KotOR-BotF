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

#pragma once

#include "../types.h"

#include <functional>

namespace reone {

namespace game {

/**
 * The K2 feats the K2 systems merge appends to K1's feat.2da that upstream's
 * rules do not cover (eval/spec/k2_merge.md, "Feat effects"): the class
 * skill feats and Stealth Run. Their combat effects are upstream's TSL rules,
 * opened to K1 by k2_content_in_k1 (content_toggles.md).
 */
namespace k2feats {

using HasFeat = std::function<bool(FeatType)>;

/// The Class Skill: <skill> feat that makes a skill a class skill, or Invalid.
FeatType classSkillFeat(SkillType skill);

/// Stealth Run: the creature may run in stealth mode.
bool hasStealthRun(const HasFeat &hasFeat);

} // namespace k2feats

} // namespace game

} // namespace reone
