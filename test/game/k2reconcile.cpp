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

// K2 reconciliation batch: behaviour that now follows KotOR 2 where K1's was
// unknown. The notes these pin are in the eval/spec entries marked
// "K2 behaviour".

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/game.h"
#include "reone/game/modulesnapshot.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/savedruntime.h"
#include "reone/game/scripteventqueue.h"
#include "reone/game/script/routines.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/gff.h"
#include "reone/script/executioncontext.h"
#include "reone/script/program.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

TEST(K2EventQueue, saved_form_uses_the_retail_event_types) {
    Event userDefined(1001);
    auto saved = savedScriptEventOf(userDefined);
    EXPECT_EQ(kSavedScriptEventUserDefined, saved.type);
    EXPECT_EQ((std::vector<int32_t> {1001}), saved.integers);

    Event spell(0, {21, 1}, {}, {}, {});
    spell.setKind(EventKind::SpellCastAt);
    saved = savedScriptEventOf(spell);
    EXPECT_EQ(kSavedScriptEventSpellCastAt, saved.type);
    EXPECT_EQ((std::vector<int32_t> {21, 1}), saved.integers);
}

// --- Per-object light fading (K2 behaviour) ------------------------------------

#include "reone/scene/objectlights.h"

TEST(K2ObjectLights, fading_lights_fade_in_and_out_of_an_objects_set) {
    using reone::scene::ObjectLightSlot;
    int fadingLight = 0;
    int plainLight = 0;
    int newcomer = 0;
    auto isFading = [&](const void *key) { return key == &fadingLight; };
    std::vector<ObjectLightSlot> slots;

    reone::scene::updateObjectLightSlots(slots, {&fadingLight, &plainLight}, isFading, 0.1f, 2);
    ASSERT_EQ(2u, slots.size());
    EXPECT_FLOAT_EQ(0.0f, slots[0].weight); // joins at 0
    reone::scene::updateObjectLightSlots(slots, {&fadingLight, &plainLight}, isFading, 0.1f, 2);
    EXPECT_NEAR(0.3f, slots[0].weight, 1e-5f); // 3.0 per second
    EXPECT_FLOAT_EQ(1.0f, slots[1].weight); // not fading: full at once

    // Both leave the wanted set; a newcomer waits while the fading light
    // still holds its place.
    reone::scene::updateObjectLightSlots(slots, {&newcomer}, isFading, 0.05f, 2);
    ASSERT_EQ(2u, slots.size());
    EXPECT_EQ(&fadingLight, slots[0].key);
    EXPECT_NEAR(0.15f, slots[0].weight, 1e-5f);
    EXPECT_EQ(&newcomer, slots[1].key);
    reone::scene::updateObjectLightSlots(slots, {&newcomer}, isFading, 0.1f, 2);
    ASSERT_EQ(1u, slots.size());
    EXPECT_EQ(&newcomer, slots[0].key);
    EXPECT_FLOAT_EQ(1.0f, slots[0].weight);
}
