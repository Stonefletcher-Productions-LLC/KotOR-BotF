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

// The abilities step of character creation and level-up. A level-up step has one point; it buys +1 on any ability,
// whatever the score (the point-buy scale and the 18 ceiling are character creation's).

#include <gtest/gtest.h>

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "reone/game/gui/chargen/abilities.h"

using namespace reone::game;

TEST(CharGenAbilities, creation_uses_the_point_buy_scale_and_18_ceiling) {
    EXPECT_EQ(1, abilityPlusCost(0, false));
    EXPECT_EQ(2, abilityPlusCost(2, false));
    EXPECT_EQ(3, abilityPlusCost(4, false));
    EXPECT_TRUE(abilityPlusShown(17, 3, 3, false));
    EXPECT_FALSE(abilityPlusShown(18, 30, 3, false));
    EXPECT_FALSE(abilityPlusShown(14, 1, 2, false));
    EXPECT_TRUE(abilityMinusShown(9, 9, false));
    EXPECT_FALSE(abilityMinusShown(8, 12, false));
}

TEST(CharGenAbilities, level_up_point_raises_a_high_score) {
    // A STR 16 Soldier at level 4: modifier +3, one point. Before, the plus button cost 3 and stayed hidden.
    int cost = abilityPlusCost(3, true);
    EXPECT_EQ(1, cost);
    EXPECT_TRUE(abilityPlusShown(16, 1, cost, true));
    EXPECT_TRUE(abilityPlusShown(18, 1, abilityPlusCost(4, true), true));
    EXPECT_FALSE(abilityPlusShown(16, 0, cost, true));
}

TEST(CharGenAbilities, level_up_minus_only_takes_back_this_step) {
    EXPECT_FALSE(abilityMinusShown(16, 16, true));
    EXPECT_TRUE(abilityMinusShown(17, 16, true));
}
