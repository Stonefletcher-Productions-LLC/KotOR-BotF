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

/**
 * The K2 systems merge, game rules (eval/spec/k2_merge.md): K2 feat
 * effects, the prestige classes, Force forms and the level-50 table.
 */

#include <gtest/gtest.h>

#include "reone/game/d20/k2feats.h"

using namespace reone;
using namespace reone::game;

TEST(K2Feats, class_skill_feats) {
    EXPECT_EQ(static_cast<FeatType>(183), k2feats::classSkillFeat(SkillType::Awareness));
    EXPECT_EQ(static_cast<FeatType>(189), k2feats::classSkillFeat(SkillType::TreatInjury));
    EXPECT_EQ(FeatType::Invalid, k2feats::classSkillFeat(SkillType::Persuade));
}
