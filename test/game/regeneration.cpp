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

// Natural hit point and force point regeneration (eval/spec/regeneration.md).

#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/effect/fpregenmodifier.h"
#include "reone/game/effect/temporaryforcepoints.h"
#include "reone/game/effect/temporaryhitpoints.h"
#include "reone/game/effect/vpregenmodifier.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/resource/2da.h"

// Retired (testaudit): our Regeneration pass (Game::regeneration(), RegenerationRules) is gone;
// natural regeneration is upstream's Creature::updateRegeneration (party members only, rates from
// the combat tables). The 20 tests are in 041fcd3dc:test/game/regeneration.cpp:
//   RegenerationTest.out_of_combat_a_bare_party_member_gains_one_hit_point_per_six_seconds
//   RegenerationTest.constitution_and_healing_skill_raise_the_hit_point_rate
//   RegenerationTest.the_pure_rate_matches_the_k2_rule
//   RegenerationTest.in_combat_a_bare_party_member_gains_no_hit_points
//   RegenerationTest.only_party_members_regenerate_naturally
//   RegenerationTest.the_disable_flag_stops_hit_points
//   RegenerationTest.hit_points_stop_at_the_maximum
//   RegenerationTest.the_dead_do_not_regenerate
//   RegenerationTest.temporary_hit_points_do_not_count_against_the_cap
//   RegenerationTest.the_rate_option_multiplies_out_of_combat_regeneration
//   RegenerationTest.the_rate_option_does_not_touch_in_combat_regeneration
//   RegenerationTest.k1_force_points_refill_in_ninety_seconds_out_of_combat
//   RegenerationTest.k1_force_points_do_not_regenerate_in_combat
//   RegenerationTest.force_regeneration_stops_at_maximum_plus_the_temporary_pool
//   RegenerationTest.fp_regen_modifier_effects_speed_force_regeneration
//   RegenerationTest.k2_force_points_regenerate_at_a_tenth_in_combat
//   RegenerationTest.vp_regen_modifier_effects_double_hit_point_regeneration
//   RegenerationTest.fractional_accumulation_is_exact_and_repeatable
//   RegenerationTest.k1_table_force_values_are_read_and_zero_health_keeps_the_defaults
//   RegenerationTest.k2_table_values_are_read_by_row_label
// The --regen-rate option (GameOptions::regenRate) scales upstream's out-of-combat HP and FP rates
// (Creature::updateK1*/update*Regeneration); eval/probes/regen_probe.py measures it.

// Fork override (k1regen.h): K1's zero healthregen table means K2's rule, scaled by --regen-rate out of combat.
#include "reone/game/k1regen.h"

TEST(K1RegenOverride, out_of_combat_matches_the_spec_figure) {
    // CON 14 (+2), Treat Injury 4: (1.0 + 0.6 + 0.4) / 6 = 0.333 HP per second.
    EXPECT_NEAR(1.0f / 3.0f, reone::game::k1FallbackHitPointsPerSecond(false, 2, 4, 1.0f), 1e-5f);
    // A bare member: one point every six seconds.
    EXPECT_NEAR(1.0f / 6.0f, reone::game::k1FallbackHitPointsPerSecond(false, 0, 0, 1.0f), 1e-6f);
}

TEST(K1RegenOverride, the_rate_option_scales_out_of_combat_only) {
    EXPECT_NEAR(2.0f / 3.0f, reone::game::k1FallbackHitPointsPerSecond(false, 2, 4, 2.0f), 1e-5f);
    EXPECT_EQ(0.0f, reone::game::k1FallbackHitPointsPerSecond(false, 0, 0, 0.0f));
    // In combat the flat base is zero and the option does not apply; CON and skill still count (K2 rule).
    EXPECT_NEAR(1.0f / 6.0f, reone::game::k1FallbackHitPointsPerSecond(true, 2, 4, 2.0f), 1e-5f);
    EXPECT_EQ(0.0f, reone::game::k1FallbackHitPointsPerSecond(true, 0, 0, 1.0f));
    EXPECT_EQ(0.0f, reone::game::k1FallbackHitPointsPerSecond(false, -5, 0, 1.0f));
}
